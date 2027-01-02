/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotFishing.hpp"
#include "BotMgr.hpp"

#include "Management/ItemInterface.h"
#include "Management/ObjectMgr.hpp"
#include "Map/Management/TerrainMgr.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/GameObject.h"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Spell/Definitions/SpellEffectTarget.hpp"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace Bots;

namespace
{
    constexpr uint32_t MoveIdFishing = 0xB078;

    constexpr uint32_t WalkTime = 40000;        // ms to get to the shore
    constexpr uint32_t TaskTime = 10000;        // ms the map has to run a task
    constexpr uint32_t BobberTime = 35000;      // ms a bobber floats at most
    constexpr uint32_t ReactionMin = 400;       // ms from the splash to the click
    constexpr uint32_t ReactionMax = 1600;
    constexpr uint32_t MaxFailures = 3;

    constexpr uint32_t Rays = 16;               // directions a bot looks for water in
    constexpr float RayStep = 4.0f;             // yards between two looks at the ground
    constexpr float MaxSlope = 8.0f;            // yards up or down from one look to the next
    constexpr float MinDepth = 1.0f;            // yards of water under a bobber
    constexpr float ShoreReach = 2.0f;          // the bot stands on its place
    constexpr float NoGround = -5000.0f;

    /// wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    uint32_t nextTimeIn()
    {
        const uint32_t every = worldConfig.bots.fishingEveryMinutes * 60000;
        return every / 2 + Util::getRandomUInt(every);
    }

    /// the spell that throws a bobber into the water
    SpellInfo const* findFishingSpell(Player const& bot)
    {
        SpellInfo const* best = nullptr;
        for (const uint32_t spellId : bot.getSpellSet())
        {
            SpellInfo const* spell = sSpellMgr.getSpellInfo(spellId);
            if (spell == nullptr || spell->isPassive() || (best != nullptr && best->getId() > spellId))
                continue;

            if (spell->getEffect(0) == SPELL_EFFECT_SUMMON_OBJECT && spell->getEffectImplicitTargetA(0) == EFF_TARGET_SELF_FISHING)
                best = spell;
        }

        return best;
    }

    bool isPole(Item const* item)
    {
        ItemProperties const* properties = item != nullptr ? item->getItemProperties() : nullptr;
        return properties != nullptr && properties->Class == ITEM_CLASS_WEAPON && properties->SubClass == ITEM_SUBCLASS_WEAPON_FISHING_POLE;
    }

    /// water with fish in it, deep enough. ground: what is below the place
    bool isFishable(Player& bot, float x, float y, float fromHeight, float& ground)
    {
        ground = bot.getMapHeight(LocationVector(x, y, fromHeight, 0.0f));
        if (ground < NoGround)
            return false;

        LiquidData liquid{};
        const ZLiquidStatus status = bot.getWorldMap()->getLiquidStatus(bot.GetPhase(), LocationVector(x, y, ground, 0.0f), MAP_LIQUID_TYPE_WATER | MAP_LIQUID_TYPE_OCEAN, &liquid, bot.getCollisionHeight());
        return status != LIQUID_MAP_NO_WATER && liquid.level > ground + MinDepth;
    }

    int8_t backpackSlotOf(ItemInterface& items, uint64_t guid)
    {
        for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        {
            Item const* item = items.GetInventoryItem(slot);
            if (guid == 0 ? item == nullptr : item != nullptr && item->getGuid() == guid)
                return static_cast<int8_t>(slot);
        }

        return ITEM_NO_SLOT_AVAILABLE;
    }
}

BotFishing& BotFishing::getInstance()
{
    static BotFishing mInstance;
    return mInstance;
}

// A shore from which a bobber lands in water wherever the cast puts it, in a zone with fish.
// The bot looks around it in all directions, as a player does.
bool BotFishing::findShore(Player& bot, SpellInfo const& spell, LocationVector& shore)
{
    if (bot.isInWater())
        return false;

    const LocationVector own = bot.GetPosition();
    const float minRange = spell.getMinRange(true);
    const float maxRange = std::max(minRange + 1.0f, spell.getMaxRange(true));
    const float firstAngle = Util::getRandomFloat(0.0f, 2.0f * std::numbers::pi_v<float>);

    for (uint32_t ray = 0; ray < Rays; ++ray)
    {
        const float angle = firstAngle + static_cast<float>(ray) * 2.0f * std::numbers::pi_v<float> / static_cast<float>(Rays);
        const float stepX = std::cos(angle);
        const float stepY = std::sin(angle);

        LocationVector land = own;
        for (float distance = RayStep; distance <= worldConfig.bots.fishingSearchRange; distance += RayStep)
        {
            const float x = own.x + stepX * distance;
            const float y = own.y + stepY * distance;
            float ground = 0.0f;
            const bool isWater = isFishable(bot, x, y, land.z + 6.0f, ground);

            // a cliff or a hole is no shore to walk to
            if (ground < NoGround || std::fabs(ground - land.z) > MaxSlope)
                break;

            if (!isWater)
            {
                land = LocationVector(x, y, ground, 0.0f);
                continue;
            }

            // the bobber lands up to 17.5 degrees to the left or to the right
            bool isAllWater = true;
            for (const float side : { -0.31f, 0.0f, 0.31f })
            {
                for (const float reach : { minRange, (minRange + maxRange) / 2.0f, maxRange })
                {
                    float bottom = 0.0f;
                    if (isAllWater && !isFishable(bot, land.x + std::cos(angle + side) * reach, land.y + std::sin(angle + side) * reach, land.z + 6.0f, bottom))
                        isAllWater = false;
                }
            }
            if (!isAllWater)
                break;

            uint32_t zone = 0;
            uint32_t area = 0;
            bot.getWorldMap()->getZoneAndAreaId(bot.GetPhase(), zone, area, LocationVector(x, y, ground, 0.0f));
            if (sMySQLStore.getFishingZone(area) == nullptr && sMySQLStore.getFishingZone(zone) == nullptr)
                break;

            shore = land;
            shore.o = angle >= 2.0f * std::numbers::pi_v<float> ? angle - 2.0f * std::numbers::pi_v<float> : angle;
            return true;
        }
    }

    return false;
}

// The pole takes both hands: what is in them goes into the backpack for as long.
bool BotFishing::takePole(Player& bot, FishingState& fishing)
{
    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return false;

    Item* mainHand = items->GetInventoryItem(EQUIPMENT_SLOT_MAINHAND);
    if (isPole(mainHand))
        return true;

    int8_t poleSlot = ITEM_NO_SLOT_AVAILABLE;
    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        if (isPole(items->GetInventoryItem(slot)))
            poleSlot = static_cast<int8_t>(slot);
    }
    if (poleSlot == ITEM_NO_SLOT_AVAILABLE)
        return false;

    Item* pole = items->GetInventoryItem(poleSlot);
    if (items->CanEquipItemInSlot2(INVENTORY_SLOT_NOT_SET, EQUIPMENT_SLOT_MAINHAND, pole, true, true) != 0)
        return false;

    if (Item const* offHand = items->GetInventoryItem(EQUIPMENT_SLOT_OFFHAND))
    {
        const int8_t freeSlot = backpackSlotOf(*items, 0);
        if (freeSlot == ITEM_NO_SLOT_AVAILABLE)
            return false;

        fishing.offHandGuid = offHand->getGuid();
        items->SwapItemSlots(EQUIPMENT_SLOT_OFFHAND, freeSlot);
    }

    fishing.weaponGuid = mainHand != nullptr ? mainHand->getGuid() : 0;
    items->SwapItemSlots(poleSlot, EQUIPMENT_SLOT_MAINHAND);
    return isPole(items->GetInventoryItem(EQUIPMENT_SLOT_MAINHAND));
}

void BotFishing::takeWeapon(Player& bot, FishingState& fishing)
{
    ItemInterface* items = bot.getItemInterface();
    if (items != nullptr)
    {
        if (fishing.weaponGuid != 0)
        {
            if (const int8_t slot = backpackSlotOf(*items, fishing.weaponGuid); slot != ITEM_NO_SLOT_AVAILABLE)
                items->SwapItemSlots(slot, EQUIPMENT_SLOT_MAINHAND);
        }
        else if (isPole(items->GetInventoryItem(EQUIPMENT_SLOT_MAINHAND)))
        {
            if (const int8_t slot = backpackSlotOf(*items, 0); slot != ITEM_NO_SLOT_AVAILABLE)
                items->SwapItemSlots(EQUIPMENT_SLOT_MAINHAND, slot);
        }

        if (fishing.offHandGuid != 0)
        {
            if (const int8_t slot = backpackSlotOf(*items, fishing.offHandGuid); slot != ITEM_NO_SLOT_AVAILABLE)
                items->SwapItemSlots(slot, EQUIPMENT_SLOT_OFFHAND);
        }
    }

    fishing.weaponGuid = 0;
    fishing.offHandGuid = 0;
}

bool BotFishing::begin(Player& bot, BotState& state)
{
    SpellInfo const* spell = findFishingSpell(bot);
    if (spell == nullptr)
        return false;

    // who learns nothing more at its level fishes less often
    if (bot.getSkillLineCurrent(SKILL_FISHING, false) >= bot.getSkillLineMax(SKILL_FISHING) && Util::getRandomUInt(99) >= worldConfig.bots.fishingAtMaxPercent)
        return false;

    FishingState& fishing = state.fishing;
    if (!findShore(bot, *spell, fishing.shore))
        return false;

    fishing.stage = FishingStage::ToWater;
    fishing.stageUntil = Util::getMSTime() + WalkTime;
    fishing.failures = 0;
    fishing.castsLeft = worldConfig.bots.fishingCastsMin + Util::getRandomUInt(worldConfig.bots.fishingCastsMax - worldConfig.bots.fishingCastsMin);

    sBotMgr.setSitting(bot, state, false);
    if (!bot.movespline->Finalized())
        bot.stopMoving();
    return true;
}

void BotFishing::end(Player& bot, BotState& state)
{
    FishingState& fishing = state.fishing;
    fishing.stage = FishingStage::None;
    fishing.nextAt = Util::getMSTime() + nextTimeIn();

    if (bot.isCastingSpell())
        bot.interruptSpell();

    takeWeapon(bot, fishing);
}

bool BotFishing::step(Player& bot, BotState& state, bool mayStart)
{
    FishingState& fishing = state.fishing;
    const uint32_t now = Util::getMSTime();

    if (fishing.stage == FishingStage::None)
    {
        if (!mayStart || !worldConfig.bots.fishingEnabled || !worldConfig.bots.professionsEnabled || !state.profession.hasSecondary || !bot.hasSkillLine(SKILL_FISHING))
            return false;

        // not all bots at the same time
        if (fishing.nextAt == 0)
        {
            fishing.nextAt = now + nextTimeIn();
            return false;
        }

        if (!isReached(now, fishing.nextAt) || !bot.isAlive() || bot.isInCombat() || state.targetGuid != 0 || state.lootGuid != 0 || state.finderStage != 0
            || state.profession.stage != GatherStage::None || bot.getGroup() != nullptr || bot.isCastingSpell() || !bot.movespline->Finalized())
        {
            return false;
        }

        fishing.nextAt = now + nextTimeIn();
        return begin(bot, state);
    }

    if (!bot.isAlive() || bot.isInCombat() || bot.getGroup() != nullptr || isReached(now, fishing.stageUntil))
    {
        end(bot, state);
        return false;
    }

    // its better equipment waits: the pole stays in its hands
    state.gearTimer = std::max<uint32_t>(state.gearTimer, 5000);

    switch (fishing.stage)
    {
        case FishingStage::ToWater:
        {
            if (bot.GetPosition().getExactDist2dSq(fishing.shore) > ShoreReach * ShoreReach)
            {
                if (sBotWalk.approach(bot, state.shortWalk, BotWalk::keyOf(fishing.shore), fishing.shore, MoveIdFishing, bot.movespline->Finalized()) != WalkStep::Blocked)
                    return true;

                end(bot, state);
                return false;
            }

            if (!bot.movespline->Finalized())
                return true;

            if (!takePole(bot, fishing))
            {
                end(bot, state);
                return false;
            }

            sBotMgr.setMounted(bot, state, false);
            bot.setFacing(fishing.shore.o);
            fishing.stage = FishingStage::Ready;
            fishing.stageUntil = now + TaskTime;
            return true;
        }
        case FishingStage::Ready:
        {
            if (bot.isCastingSpell())
                return true;

            if (fishing.castsLeft == 0 || fishing.failures >= MaxFailures)
            {
                end(bot, state);
                return false;
            }

            --fishing.castsLeft;
            fishing.stage = FishingStage::StartCast;
            fishing.stageUntil = now + TaskTime;
            queueTask(bot, FishingStage::StartCast);
            return true;
        }
        case FishingStage::Waiting:
        {
            const uint64_t bobberGuid = bot.getChannelObjectGuid();
            GameObject const* bobber = bobberGuid != 0 ? bot.getWorldMapGameObject(bobberGuid) : nullptr;
            if (bobber == nullptr)
            {
                // (it escaped, or the cast was broken off)
                if (!bot.isCastingSpell())
                {
                    ++fishing.failures;
                    fishing.stage = FishingStage::Ready;
                    fishing.stageUntil = now + TaskTime;
                }
                return true;
            }

            if (bobber->getLootState() == GO_READY)
            {
                fishing.stage = FishingStage::Hooked;
                fishing.clickAt = now + ReactionMin + Util::getRandomUInt(ReactionMax - ReactionMin);
            }
            return true;
        }
        case FishingStage::Hooked:
        {
            if (!isReached(now, fishing.clickAt))
                return true;

            fishing.stage = FishingStage::Click;
            fishing.stageUntil = now + TaskTime;
            queueTask(bot, FishingStage::Click);
            return true;
        }
        default:
            return true;
    }
}

void BotFishing::queueTask(Player& bot, FishingStage stage) const
{
    WorldMap* map = bot.getWorldMap();
    const uint32_t guidLow = bot.getGuidLow();

    map->queueMapTask([map, guidLow, stage]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || player->getSession() == nullptr)
            return;

        BotState* state = player->getSession()->getBotState();
        if (state == nullptr || state->fishing.stage != stage)
            return;

        if (stage == FishingStage::StartCast)
            sBotFishing.cast(*player, state->fishing);
        else
            sBotFishing.click(*player, *state);
    });
}

void BotFishing::cast(Player& bot, FishingState& fishing) const
{
    const uint32_t now = Util::getMSTime();
    SpellInfo const* spell = findFishingSpell(bot);

    if (spell == nullptr || bot.castSpell(&bot, spell, false) != SPELL_CAST_SUCCESS)
    {
        ++fishing.failures;
        fishing.stage = FishingStage::Ready;
        fishing.stageUntil = now + TaskTime;
        return;
    }

    fishing.stage = FishingStage::Waiting;
    fishing.stageUntil = now + BobberTime;
}

// What the client does when the player clicks the bobber and then takes everything.
void BotFishing::click(Player& bot, BotState& state)
{
    FishingState& fishing = state.fishing;
    fishing.stage = FishingStage::Ready;
    fishing.stageUntil = Util::getMSTime() + TaskTime;

    GameObject* bobber = bot.getWorldMapGameObject(bot.getChannelObjectGuid());
    if (bobber == nullptr || bobber->getLootState() != GO_READY)
    {
        ++fishing.failures;
        return;
    }

    fishing.failures = 0;
    bobber->onUse(&bot);

    // the bobber, or the school of fish it floats in
    const uint64_t lootGuid = bot.getLootGuid();
    GameObject* source = lootGuid != 0 ? bot.getWorldMapGameObject(lootGuid) : nullptr;
    if (source == nullptr || !source->IsLootable())
        return;

    sBotProfession.takeItems(bot, state, static_cast<GameObject_Lootable*>(source)->loot);
    sBotMgr.releaseLoot(bot, lootGuid);
    m_caught.fetch_add(1, std::memory_order_relaxed);
}
