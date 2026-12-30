/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Logging/Logger.hpp"
#include "Storage/WDB/WDBStores.hpp"
#include "Server/Packets/CmsgDismissCritter.h"
#include "Server/Packets/CmsgPetLearnTalent.h"
#include "Server/Packets/CmsgLearnPreviewTalentsPet.h"
#include "Server/Packets/CmsgPetStopAttack.h"
#include "Server/Packets/CmsgPetCancelAura.h"
#include "Server/Packets/CmsgPetSpellAutocast.h"
#include "Server/Packets/CmsgPetUnlearn.h"
#include "Server/Packets/CmsgPetRename.h"
#include "Server/Packets/CmsgPetSetAction.h"
#include "Server/Packets/CmsgStableSwapPet.h"
#include "Server/Packets/CmsgSetPetSlot.h"
#include "Server/Packets/SmsgPetSlotUpdated.h"
#include "Server/Packets/CmsgUnstablePet.h"
#include "Server/Packets/CmsgPetNameQuery.h"
#include "Server/Packets/CmsgPetAction.h"
#include "Server/Packets/SmsgStableResult.h"
#include "Server/Packets/SmsgPetNameQuery.h"
#include "Server/Packets/SmsgPetActionSound.h"
#include "Server/WorldSession.h"
#include "Objects/Units/Creatures/Pet.h"
#include "Objects/Units/Creatures/Summons/SummonHandler.hpp"
#include "Map/Management/MapMgr.hpp"
#include "Movement/MovementDefines.h"
#include "Movement/MovementManager.h"
#include "Objects/Units/Creatures/Vehicle.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Server/Packets/SmsgPetLearnedSpell.h"
#include "Objects/Units/ThreatHandler.h"
#include "Objects/Units/Creatures/AIInterface.h"
#include "Objects/Units/Creatures/AIEvents.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/DatabaseDefinition.hpp"
#include "Server/EventMgr.h"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Spell/SpellTarget.h"
#include "Storage/WDB/WDBStructures.hpp"

#include <limits>

using namespace AscEmu::Packets;

namespace
{
    /// Teaches the pet a talent up to the given rank (0 is the first rank). The talent has to be one of the
    /// tree of the pet's family, its requirements have to be met and the pet needs a point for every new rank.
    bool learnPetTalentRank(Pet& pet, uint32_t talentId, uint32_t talentRank)
    {
        const auto talentEntry = sTalentStore.lookupEntry(talentId);
        if (talentEntry == nullptr)
            return false;

        if (talentRank >= talentEntry->rankId.size() || talentEntry->rankId[talentRank] == 0)
            return false;

        const auto family = sCreatureFamilyStore.lookupEntry(pet.GetCreatureProperties()->Family);
        if (family == nullptr || family->talentTree < 0 || family->talentTree >= 32)
            return false;

        const auto talentTab = sTalentTabStore.lookupEntry(talentEntry->talentTree);
        if (talentTab == nullptr || !(talentTab->PetTalentMask & (1U << static_cast<uint32_t>(family->talentTree))))
            return false;

        // every rank the pet does not have yet costs one point
        uint32_t knownRanks = 0;
        for (uint32_t i = 0; i < talentEntry->rankId.size(); ++i)
        {
            if (talentEntry->rankId[i] != 0 && pet.hasSpell(talentEntry->rankId[i]))
                knownRanks = i + 1;
        }

        if (talentRank < knownRanks)
            return false;

        const uint32_t cost = talentRank + 1 - knownRanks;
        if (pet.getPetTalentPoints() < cost)
            return false;

        if (talentEntry->dependsOn > 0)
        {
            const auto requiredTalent = sTalentStore.lookupEntry(talentEntry->dependsOn);
            if (requiredTalent == nullptr)
                return false;

            bool hasRequiredRank = false;
            for (uint32_t i = 0; i < requiredTalent->rankId.size(); ++i)
            {
                if (i >= talentEntry->dependsOnRank && requiredTalent->rankId[i] != 0 && pet.hasSpell(requiredTalent->rankId[i]))
                {
                    hasRequiredRank = true;
                    break;
                }
            }

            if (!hasRequiredRank)
                return false;
        }

        if (pet.getSpentTalentPoints() < talentEntry->row * 3)
            return false;

        const auto spellInfo = sSpellMgr.getSpellInfo(talentEntry->rankId[talentRank]);
        if (spellInfo == nullptr)
            return false;

        pet.addSpell(spellInfo);
        pet.setPetTalentPoints(static_cast<uint8_t>(pet.getPetTalentPoints() - cost));
        return true;
    }
}

void WorldSession::handlePetStopAttack(WorldPacket& recvPacket)
{
    CmsgPetStopAttack srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const uint64_t unitGuid = srlPacket.guid.getRawGuid();

    // only the own pet or the own charmed unit takes the order
    Unit* unit = nullptr;
    Pet* pet = _player->getWorldMapPet(unitGuid);
    if (pet != nullptr && pet->getPlayerOwner() == _player)
        unit = pet;
    else if (_player->getCharmGuid() != 0 && _player->getCharmGuid() == unitGuid)
        unit = _player->getWorldMapUnit(unitGuid);

    if (unit == nullptr || !unit->isAlive() || unit->getAIInterface() == nullptr)
        return;

    auto* const unitAi = unit->getAIInterface();
    if (unit != pet)
    {
        unitAi->attackStop();
        return;
    }

    unitAi->setPetOwner(_player);

    // the pet drops its target and everything it was angry at, its stay or follow order stays as it is
    unitAi->combatStop();
    unitAi->attackStop();

    if (pet->getPetAction() == PET_ACTION_FOLLOW)
        unitAi->handleEvent(EVENT_FOLLOWOWNER, nullptr, 0);
}

void WorldSession::handleRequestPetInfo(WorldPacket& /*recvPacket*/)
{
    // the client asks again for the action bar of its pet or of the unit it controls, e.g. after its interface was loaded anew
    if (auto* const pet = _player->getPet())
    {
        pet->sendSpellsToController(_player, pet->getTimeLeft());
        return;
    }

    const uint64_t charmGuid = _player->getCharmGuid();
    if (charmGuid == 0)
        return;

    if (auto* const charmedCreature = _player->getWorldMapCreature(charmGuid))
        charmedCreature->sendSpellsToController(_player, 0);
}

void WorldSession::handleLearnPreviewTalentsPet(WorldPacket& recvPacket)
{
    CmsgLearnPreviewTalentsPet srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto pet = _player->getPet();
    if (pet == nullptr || srlPacket.guid.getRawGuid() != pet->getGuid())
        return;

    for (const auto& [talentId, talentRank] : srlPacket.talents)
    {
        if (!learnPetTalentRank(*pet, talentId, talentRank))
            sLogger.debugOpcode("WorldSession::handleLearnPreviewTalentsPet: pet of {} can not learn rank {} of talent {}.", _player->getName(), talentRank + 1, talentId);
    }

    pet->SendTalentsToOwner();
}

void WorldSession::handlePetAction(WorldPacket& recvPacket)
{
    CmsgPetAction srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    if (srlPacket.guid.isUnit())
    {
        const auto creature = _player->getWorldMapCreature(srlPacket.guid.getRawGuid());
        if (creature == nullptr)
            return;

        if (srlPacket.buttonData.parts.state == PET_SPELL_STATE_SET_ACTION)
        {
            switch (srlPacket.buttonData.parts.spellId)
            {
                case PET_ACTION_ATTACK:
                {
                    if (!sEventMgr.HasEvent(_player, EVENT_PLAYER_CHARM_ATTACK))
                    {
                        uint32_t timer = creature->getBaseAttackTime(MELEE);
                        if (timer == 0)
                            timer = 2000;

                        sEventMgr.AddEvent(_player, &Player::eventCharmAttack, EVENT_PLAYER_CHARM_ATTACK, timer, 0, EVENT_FLAG_DO_NOT_EXECUTE_IN_WORLD_CONTEXT);
                        _player->eventCharmAttack();
                    }
                } break;
                default:
                break;
            }
        }
        return;
    }

    const auto pet = _player->getWorldMapPet(srlPacket.guid.getRawGuid());
    if (pet == nullptr)
        return;

    Unit* unitTarget = nullptr;
    if (srlPacket.buttonData.parts.state & PET_SPELL_STATE_DEFAULT || (srlPacket.buttonData.parts.state == PET_SPELL_STATE_SET_ACTION && srlPacket.buttonData.parts.spellId == PET_ACTION_ATTACK))
    {
        unitTarget = _player->getWorldMapUnit(srlPacket.targetguid);
        if (unitTarget == nullptr)
            unitTarget = pet;
    }

    // Intentionally create a copy of guardians to avoid invalid iterators later
    const std::vector<Summon*> summons = _player->getSummonInterface()->getSummons();
    bool alive_summon = false;
    for (auto itr = summons.cbegin(); itr != summons.cend();)
    {
        const auto guardian = (*itr);
        ++itr;

        if (!guardian->isPet())
            continue;

        const auto summonedPet = dynamic_cast<Pet*>(guardian);
        if (summonedPet == nullptr)
            continue;

        if (!summonedPet->isAlive())
            continue;

        alive_summon = true;
        const uint64_t summonedPetGuid = summonedPet->getGuid();
        switch (srlPacket.buttonData.parts.state)
        {
            case PET_SPELL_STATE_SET_ACTION:
            {
                summonedPet->setPetAction(static_cast<PetCommands>(srlPacket.buttonData.parts.spellId));
                switch (srlPacket.buttonData.parts.spellId)
                {
                    case PET_ACTION_ATTACK:
                    {
                        if (!summonedPet->getAIInterface()->canOwnerAttackUnit(unitTarget))
                        {
                            summonedPet->sendActionFeedback(PET_FEEDBACK_CANT_ATTACK_TARGET);
                            return;
                        }

                        summonedPet->getAIInterface()->setPetOwner(_player);
                        summonedPet->getMovementManager()->remove(FOLLOW_MOTION_TYPE);
                        summonedPet->getAIInterface()->attackStartUnsafe(unitTarget);
                    }
                    break;
                    case PET_ACTION_FOLLOW:
                    {
                        summonedPet->getAIInterface()->enterEvadeMode();
                    }
                    break;
                    case PET_ACTION_STAY:
                    {
                        summonedPet->getMovementManager()->remove(FOLLOW_MOTION_TYPE);
                    }
                    break;
                    case PET_ACTION_DISMISS:
                    {
                        summonedPet->abandonPet();
                    }
                    break;
                }
            }
            break;

            case PET_SPELL_STATE_PASSIVE:
            case PET_SPELL_STATE_DEFAULT:
            case PET_SPELL_STATE_AUTOCAST:
            {
                const auto spellInfo = sSpellMgr.getSpellInfo(srlPacket.buttonData.parts.spellId);
                if (spellInfo == nullptr || spellInfo->isPassive())
                    return;

                if (!summonedPet->hasSpell(spellInfo->getId()))
                    return;

                // If spell is autocasted check cooldown from ai spell data
                // TODO: pet cooldowns are not saved for non autocasted spells!
                auto* const aiSpell = summonedPet->getAIInterface()->getAISpell(spellInfo->getId());
                if (aiSpell != nullptr)
                {
                    if (!aiSpell->mCooldownTimer->isTimePassed())
                    {
                        summonedPet->sendPetCastFailed(srlPacket.buttonData.parts.spellId, SPELL_FAILED_NOT_READY);
                        return;
                    }
                }

                // Check target for hostile spells
                const auto spellTargetMask = spellInfo->getRequiredTargetMask(true);
                if (spellTargetMask & SPELL_TARGET_REQUIRE_ATTACKABLE && !(spellTargetMask & SPELL_TARGET_REQUIRE_FRIENDLY))
                {
                    if (!summonedPet->getAIInterface()->canOwnerAttackUnit(unitTarget))
                    {
                        summonedPet->sendActionFeedback(PET_FEEDBACK_CANT_ATTACK_TARGET);
                        return;
                    }
                }

                SpellCastResult castResult = SPELL_FAILED_ERROR;
                if (aiSpell != nullptr)
                {
                    // TODO: target cannot be changed?
                    castResult = summonedPet->getAIInterface()->castAISpell(aiSpell);
                }
                else
                {
                    castResult = summonedPet->castSpell(unitTarget, spellInfo);
                }

                if (castResult != SPELL_CAST_SUCCESS)
                {
                    summonedPet->sendPetCastFailed(spellInfo->getId(), castResult);
                    return;
                }

                if (spellTargetMask & SPELL_TARGET_REQUIRE_ATTACKABLE && !(spellTargetMask & SPELL_TARGET_REQUIRE_FRIENDLY))
                {
                    summonedPet->getAIInterface()->onHostileAction(unitTarget, nullptr, true);
                }
            }
            break;
            case PET_SPELL_STATE_SET_REACT:
            {
                // If set to passive pet should stop attacking and return to owner
                if (srlPacket.buttonData.parts.spellId == REACT_PASSIVE)
                    summonedPet->getAIInterface()->enterEvadeMode();

                summonedPet->getAIInterface()->setReactState(ReactStates(srlPacket.buttonData.parts.spellId));
            }
            break;
            default:
                sLogger.debug("WARNING: Unknown pet action received. State = {}, Spell = {}", static_cast<uint32_t>(srlPacket.buttonData.parts.state), static_cast<uint32_t>(srlPacket.buttonData.parts.spellId));
            break;
        }

        SmsgPetActionSound managedPacket(summonedPetGuid, 1);
        sendManagedPacket(managedPacket);
    }

    if (!alive_summon)
        pet->sendActionFeedback(PET_FEEDBACK_PET_DEAD);
}

void WorldSession::handlePetNameQuery(WorldPacket& recvPacket)
{
    CmsgPetNameQuery srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto pet = _player->getWorldMapPet(srlPacket.guid.getRawGuid());
    if (pet == nullptr)
        return;

    SmsgPetNameQuery managedPacket(srlPacket.petNumber, pet->getName(), pet->getPetNameTimestamp(), 0);
    managedPacket.petGuid = srlPacket.guid;
    sendManagedPacket(managedPacket);
}

void WorldSession::handleStablePet(WorldPacket& /*recvPacket*/)
{
    // Get current pet or first active pet
    std::optional<uint8_t> petId = std::nullopt;
    if (const auto* pet = _player->getPet())
    {
        if (pet->isHunterPet())
            petId = pet->getPetId();
    }
    else
    {
        for (const auto& [slot, id] : _player->getPetCachedSlotMap())
        {
            if (slot >= PET_SLOT_MAX_ACTIVE_SLOT)
                break;

            const auto petCache = _player->getPetCache(id);
            if (petCache == nullptr || petCache->type != PET_TYPE_HUNTER)
                continue;

            petId = id;
            break;
        }
    }

    if (!petId.has_value())
    {
        SmsgStableResult managedPacket(PetStableResult::Error);
        sendManagedPacket(managedPacket);
        return;
    }

    const auto foundSlot = _player->findFreeStablePetSlot();

    // Check if player has a free stable slot
    if (!foundSlot.has_value())
    {
        SmsgStableResult managedPacket(PetStableResult::Error);
        sendManagedPacket(managedPacket);
        return;
    }

    if (!_player->tryPutPetToSlot(petId.value(), foundSlot.value()))
        return;

    SmsgStableResult managedPacket(PetStableResult::StableSuccess);
    sendManagedPacket(managedPacket);
}

static void performStableSlotSwap(Player* player, uint8_t petNumber)
{
    std::optional<uint8_t> currentPetSlot = std::nullopt;
    for (const auto& [slot, petId] : player->getPetCachedSlotMap())
    {
        if (slot >= PET_SLOT_MAX_ACTIVE_SLOT)
            break;

        // Get current pet's slot or first active pet's slot
        if (const auto* currentPet = player->getPet())
        {
            if (petId == currentPet->getPetId() && currentPet->isHunterPet())
            {
                currentPetSlot = slot;
                break;
            }
        }
        else
        {
            const auto petCache = player->getPetCache(petId);
            if (petCache == nullptr || petCache->type != PET_TYPE_HUNTER)
                continue;

            currentPetSlot = slot;
            break;
        }
    }

    if (!currentPetSlot.has_value())
    {
        SmsgStableResult managedPacket(PetStableResult::Error);
        player->getSession()->sendManagedPacket(managedPacket);
        return;
    }

    if (!player->tryPutPetToSlot(petNumber, currentPetSlot.value()))
        return;

    SmsgStableResult managedPacket(PetStableResult::UnstableSuccess);
    player->getSession()->sendManagedPacket(managedPacket);
}

void WorldSession::handleUnstablePet(WorldPacket& recvPacket)
{
    CmsgUnstablePet srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    // Check if player is actually performing a swap
    const auto foundSlot = _player->findFreeActivePetSlot();
    if (!foundSlot.has_value())
    {
        // Client sends unstable packet instead of swap packet if current pet is dismissed and player starts from stable slot
        performStableSlotSwap(_player, static_cast<uint8_t>(srlPacket.petNumber));
        return;
    }
    else
    {
        if (!_player->tryPutPetToSlot(static_cast<uint8_t>(srlPacket.petNumber), foundSlot.value()))
            return;

        // If pet is taken from first stable slot, client automatically shifts next pet in stables to this first slot
        // Pre-cata pet slots do not actually exist but we must update our serverside pet slots
        for (uint8_t i = PET_SLOT_FIRST_STABLE_SLOT; i < PET_SLOT_LAST_STABLE_SLOT; ++i)
        {
            if (_player->getStableSlotCount() <= (i - PET_SLOT_FIRST_STABLE_SLOT))
                break;

            if (!_player->hasPetInSlot(i))
            {
                // Found empty slot, check if there is pet in next slot and move it to this slot
                const auto nextPetId = _player->getPetIdFromSlot(i + 1);
                if (nextPetId.has_value())
                    _player->tryPutPetToSlot(nextPetId.value(), i);
            }
        }
    }

    // Summon unstabled pet if pet is alive and player is able to summon it
    if (!_player->isPetRequiringTemporaryUnsummon())
    {
        if (const auto petCache = _player->getPetCache(static_cast<uint8_t>(srlPacket.petNumber)))
        {
            if (petCache->alive)
                _player->_spawnPet(petCache);
        }
    }

    SmsgStableResult managedPacket(PetStableResult::UnstableSuccess);
    sendManagedPacket(managedPacket);
}

void WorldSession::handleStableSwapPet(WorldPacket& recvPacket)
{
    CmsgStableSwapPet srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    // Pet number in packet is always the pet that is in stables
    performStableSlotSwap(_player, static_cast<uint8_t>(srlPacket.petNumber));
}

void WorldSession::handleSetPetSlot(WorldPacket& recvPacket)
{
    CmsgSetPetSlot srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto sendError = [this]()
    {
        SmsgStableResult managedPacket(PetStableResult::Error);
        sendManagedPacket(managedPacket);
    };

    if (!_player->isAlive() || _player->getClass() != HUNTER)
    {
        sendError();
        return;
    }

    // the stable window is opened by a stable master
    const auto* stableMaster = _player->getWorldMapCreature(srlPacket.stableMasterGuid.getRawGuid());
    if (stableMaster == nullptr || !stableMaster->isStableMaster())
    {
        sendError();
        return;
    }

    if (srlPacket.petNumber > std::numeric_limits<uint8_t>::max() || srlPacket.slot >= PET_SLOT_LAST_STABLE_SLOT)
    {
        sendError();
        return;
    }

    const auto petId = static_cast<uint8_t>(srlPacket.petNumber);
    const auto* petCache = _player->getPetCache(petId);
    if (petCache == nullptr || petCache->type != PET_TYPE_HUNTER)
    {
        sendError();
        return;
    }

    // a dead pet stays where it is
    if (const auto* currentPet = _player->getPet())
    {
        if (currentPet->getPetId() == petId && !currentPet->isAlive())
        {
            sendError();
            return;
        }
    }

    const uint8_t oldSlot = petCache->slot;
    const auto swappedPetId = _player->getPetIdFromSlot(srlPacket.slot);

    // sends the reason itself when the pet cannot be moved
    if (!_player->tryPutPetToSlot(petId, srlPacket.slot))
        return;

    SmsgPetSlotUpdated slotPacket(petId, srlPacket.slot, swappedPetId.value_or(0), oldSlot);
    sendManagedPacket(slotPacket);

    SmsgStableResult resultPacket(PetStableResult::StableSuccess);
    sendManagedPacket(resultPacket);
}

void WorldSession::handleBuyStableSlot(WorldPacket& /*recvPacket*/)
{
    uint32_t stable_cost = 0;

    // the price table ends with 3.x
    const auto stableSlotPrices = sStableSlotPricesStore.lookupEntry(_player->getStableSlotCount() + 1);

    if (stableSlotPrices != nullptr)
        stable_cost = stableSlotPrices->price;

    if (!_player->hasEnoughCoinage(stable_cost))
    {
        SmsgStableResult managedPacket(PetStableResult::NotEnoughMoney);
        sendManagedPacket(managedPacket);
        return;
    }

    _player->modCoinage(-static_cast<int32_t>(stable_cost));

    SmsgStableResult managedPacket(PetStableResult::BuySuccess);
    sendManagedPacket(managedPacket);

    _player->m_stableSlotCount++;
}

void WorldSession::handlePetSetActionOpcode(WorldPacket& recvPacket)
{
    CmsgPetSetAction srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    if (srlPacket.srcSlot >= PET_MAX_ACTION_BAR_SLOT || srlPacket.dstSlot >= PET_MAX_ACTION_BAR_SLOT)
        return;

    auto* const pet = _player->getPet();
    if (pet == nullptr)
        return;

    // Prevent removing action or react button from bar
    if (srlPacket.srcButton.parts.state & PET_SPELL_STATE_NOT_SPELL && srlPacket.dstButton.raw == 0)
        return;

    const auto handleButton = [pet](uint32_t slot, PetActionButtonData const& button) -> void
    {
        if (button.parts.state == PET_SPELL_STATE_PASSIVE || button.parts.state == PET_SPELL_STATE_DEFAULT || button.parts.state == PET_SPELL_STATE_AUTOCAST)
        {
            if (button.parts.spellId == 0)
            {
                // Emptied a slot
                pet->setActionBarSlot(static_cast<uint8_t>(slot), 0, 0);
                return;
            }

            if (!pet->hasSpell(button.parts.spellId))
                return;

            // Updates actionbar as well
            pet->setSpellState(button.parts.spellId, button.parts.state, slot);
        }
        else
        {
            // Client seems to send sometimes weird data or packet structure is still not correct
            if (button.parts.state != PET_SPELL_STATE_SET_REACT && button.parts.state != PET_SPELL_STATE_SET_ACTION)
                pet->setActionBarSlot(static_cast<uint8_t>(slot), 0, 0);
            else
                pet->setActionBarSlot(static_cast<uint8_t>(slot), button.parts.spellId, button.parts.state);
        }
    };

    handleButton(srlPacket.srcSlot, srlPacket.srcButton);
    // Handle swap case
    if (srlPacket.dstButton.raw != 0)
        handleButton(srlPacket.dstSlot, srlPacket.dstButton);
}

void WorldSession::handlePetRename(WorldPacket& recvPacket)
{
    CmsgPetRename srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto pet = _player->getPet();
    if (pet == nullptr)
        return;

    // Mop identifies the pet by petNumber instead of sending its guid
    if (!_socket->getClientProtocol().isMop() && pet->getGuid() != srlPacket.guid.getRawGuid())
        return;

    const std::string newName = CharacterDatabase.escapeString(srlPacket.name);

    pet->rename(newName);

    pet->setSheathType(SHEATH_STATE_MELEE);
    // 1.x keeps the rename permission in the unit flags
    if (WoW::isServerExpansionAtLeast(WoW::Expansion::_TBC))
        pet->removePetFlags(PET_FLAG_CAN_BE_RENAMED);
    else
        pet->removeUnitFlags(UNIT_FLAG_PET_CAN_BE_RENAMED);

    if (pet->getPlayerOwner() != nullptr)
    {
        if (pet->getPlayerOwner()->isPvpFlagSet())
            pet->setPvpFlag();
        else
            pet->removePvpFlag();

        if (pet->getPlayerOwner()->isFfaPvpFlagSet())
            pet->setFfaPvpFlag();
        else
            pet->removeFfaPvpFlag();

        if (pet->getPlayerOwner()->isSanctuaryFlagSet())
            pet->setSanctuaryFlag();
        else
            pet->removeSanctuaryFlag();
    }
}

void WorldSession::handlePetAbandon(WorldPacket& /*recvPacket*/)
{
    const auto pet = _player->getPet();
    if (pet == nullptr)
        return;

    pet->abandonPet();
}

void WorldSession::handlePetUnlearn(WorldPacket& recvPacket)
{
    CmsgPetUnlearn srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto pet = _player->getPet();
    if (pet == nullptr || pet->getGuid() != srlPacket.guid.getRawGuid())
        return;

    // 5.x resets for free
    if (!WoW::isServerExpansionAtLeast(WoW::Expansion::_Mop))
    {
        const uint32_t untrainCost = pet->getUntrainCost();
        if (!_player->hasEnoughCoinage(untrainCost))
        {
            sendBuyFailed(_player->getGuid(), 0, 2);
            return;
        }
        _player->modCoinage(-static_cast<int32_t>(untrainCost));
    }

    pet->WipeTalents();

    // pet talent points exist in 3.x and 4.x
    if (WoW::isServerExpansionBetween(WoW::Expansion::_WotLK, WoW::Expansion::_Cata))
    {
        pet->setPetTalentPoints(pet->getTotalTalentPoints());
        pet->SendTalentsToOwner();
    }
}

void WorldSession::handlePetSpellAutocast(WorldPacket& recvPacket)
{
    CmsgPetSpellAutocast srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto pet = _player->getPet();
    if (pet == nullptr)
        return;

    const auto spellInfo = sSpellMgr.getSpellInfo(srlPacket.spellId);
    if (spellInfo == nullptr)
        return;

    if (!pet->hasSpell(spellInfo->getId()))
        return;

    pet->setSpellState(srlPacket.spellId, srlPacket.state > 0 ? PET_SPELL_STATE_AUTOCAST : PET_SPELL_STATE_DEFAULT);
}

void WorldSession::handlePetCancelAura(WorldPacket& recvPacket)
{
    CmsgPetCancelAura srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto spellInfo = sSpellMgr.getSpellInfo(srlPacket.spellId);
    if (spellInfo != nullptr && spellInfo->getAttributes() & static_cast<uint32_t>(ATTRIBUTES_CANT_CANCEL))
        return;

    const auto creature = _player->getWorldMapCreature(srlPacket.guid.getRawGuid());
    if (creature != nullptr && (creature->getPlayerOwner() == _player || (_player->getVehicleKit() && _player->getVehicleKit()->isControler(_player))))
        creature->removeAllAurasById(srlPacket.spellId);
}

void WorldSession::handlePetLearnTalent(WorldPacket& recvPacket)
{
    CmsgPetLearnTalent srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto pet = _player->getPet();
    if (pet == nullptr)
        return;

    // 4.x checks the pet the client names
    if (WoW::isServerExpansionAtLeast(WoW::Expansion::_Cata) && srlPacket.guid != pet->getGuid())
        return;

    learnPetTalentRank(*pet, srlPacket.talentId, srlPacket.talentCol);

    pet->SendTalentsToOwner();
}

void WorldSession::handleDismissCritter(WorldPacket& recvPacket)
{
    CmsgDismissCritter srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    if (_player->getCritterGuid() == 0)
    {
        sLogger.failure("Player {} sent dismiss companion packet, but player has no companion", _player->getGuidLow());
        return;
    }

    if (_player->getCritterGuid() != srlPacket.guid.getRawGuid())
    {
        sLogger.failure("Player {} sent dismiss companion packet, but it doesn't match player's companion", _player->getGuidLow());
        return;
    }

    const auto unit = _player->getWorldMapUnit(srlPacket.guid.getRawGuid());
    if (unit != nullptr)
        unit->destroy();

    _player->setCritterGuid(0);
}
