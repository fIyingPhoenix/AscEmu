/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotCombat.hpp"
#include "BotMgr.hpp"
#include "BotRoutine.hpp"
#include "BotWorld.hpp"

#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Creatures/CreatureDefines.hpp"
#include "Objects/Units/Creatures/Summons/SummonDefines.hpp"
#include "Objects/Units/Creatures/Summons/Summon.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Spell/Definitions/AuraEffects.hpp"
#include "Spell/Definitions/PowerType.hpp"
#include "Spell/Definitions/SpellCastTargetFlags.hpp"
#include "Spell/Definitions/SpellEffectTarget.hpp"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/Definitions/SpellFamily.hpp"
#include "Spell/Definitions/SpellMechanics.hpp"
#include "Spell/Spell.hpp"
#include "Spell/SpellAura.hpp"
#include "Spell/SpellCastTargets.hpp"
#include "Spell/SpellDefines.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>

using namespace Bots;

namespace
{
    constexpr float HealRange = 40.0f;
    constexpr float BuffRange = 30.0f;
    constexpr float AreaRange = 10.0f;          // enemies this close to the victim are hit by an area spell
    constexpr float AroundCasterRange = 8.0f;
    constexpr float RangeSlack = 3.0f;          // distances are between the centres, the core adds the sizes

    constexpr uint32_t LongCooldown = 30000;    // ms, from here on a spell is a cooldown and not a buff
    constexpr uint32_t BuffDuration = 30000;    // ms, an aura that lasts shorter is not kept up
    constexpr size_t MaxPerCategory = 8;

    constexpr float TankWatchRange = 30.0f;     // a tank sees a creature that is on a member this far away

    constexpr uint8_t UpkeepHealBelow = 80;
    constexpr int32_t TankHealBias = 25;        // percent of health a tank counts lower than it is for a healer
    constexpr uint8_t TankSafeAbove = 70;       // ... while it is below this: above it everybody else who is hurt comes first
    constexpr int32_t SelfHealBias = 10;        // ... and the healer itself
    constexpr uint8_t NoDotsBelow = 20;

    constexpr size_t MinRoutineSpells = 2;      // a bot that knows fewer spells of its routine fights without it
    constexpr uint32_t RoutineIdle = 8000;      // ms without a cast of the routine, then any attack is good
    constexpr uint32_t RoutineAttempts = 6;     // casts the core may refuse, runes are only known to it
    constexpr int32_t StackRefresh = 5000;      // ms, a stack that ends sooner is renewed
    constexpr float TotemRange = 20.0f;         // a totem further away is put down again

    /// a time of Util::getMSTime() is reached, also when the counter wrapped around
    bool isReached(uint32_t now, uint32_t at)
    {
        return static_cast<int32_t>(now - at) >= 0;
    }

    /// what is the same for every spell of one decision
    struct Turn
    {
        uint32_t now = 0;
        uint32_t formMask = 0;
        uint32_t attempts = 3;      // casts the core may refuse before the decision ends
        bool moving = false;
        bool mayStop = true;        // stops walking for a spell with a cast time
        bool halted = false;        // stopped walking, the cast comes with the next decision
        bool urgent = false;        // a heal: a spell the core refused is tried again soon
    };

    Turn makeTurn(Player& bot)
    {
        Turn turn;
        turn.now = Util::getMSTime();
        turn.moving = !bot.movespline->Finalized();

        const uint8_t form = bot.getShapeShiftForm();
        turn.formMask = form == FORM_NORMAL ? 0 : 1u << (form - 1);
        return turn;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Sorting the spells

    bool isSingleEnemyTarget(uint32_t target)
    {
        switch (target)
        {
            case EFF_TARGET_SINGLE_ENEMY:
            case EFF_TARGET_CURRENT_SELECTION:
            case EFF_TARGET_SELECTED_ENEMY_CHANNELED:
                return true;
            default:
                return false;
        }
    }

    bool isAreaEnemyTarget(uint32_t target)
    {
        switch (target)
        {
            case EFF_TARGET_ALL_ENEMY_IN_AREA:
            case EFF_TARGET_ALL_ENEMY_IN_AREA_INSTANT:
            case EFF_TARGET_IN_FRONT_OF_CASTER:
            case EFF_TARGET_ALL_ENEMY_IN_AREA_CHANNELED:
            case EFF_TARGET_CONE_IN_FRONT:
                return true;
            default:
                return false;
        }
    }

    bool isSingleFriendTarget(uint32_t target)
    {
        switch (target)
        {
            case EFF_TARGET_SINGLE_FRIEND:
            case EFF_TARGET_SINGLE_PARTY:
            case EFF_TARGET_PARTY_MEMBER:
            case EFF_TARGET_DUEL:               // anybody, friend or enemy
                return true;
            default:
                return false;
        }
    }

    bool isGroupTarget(uint32_t target)
    {
        switch (target)
        {
            case EFF_TARGET_ALL_PARTY_AROUND_CASTER:
            case EFF_TARGET_ALL_PARTY_IN_AREA_CHANNELED:
            case EFF_TARGET_ALL_FRIENDLY_IN_AREA:
            case EFF_TARGET_ALL_TARGETABLE_AROUND_LOCATION_IN_RADIUS_OVER_TIME:
            case EFF_TARGET_ALL_PARTY_IN_AREA:
            case EFF_TARGET_ALL_PARTY:
            case EFF_TARGET_CHAIN:
            case EFF_TARGET_ALL_RAID:
            case EFF_TARGET_AREAEFFECT_PARTY_AND_CLASS:
            case EFF_TARGET_CUSTOM_PARTY_INJURED_MULTI:
                return true;
            default:
                return false;
        }
    }

    /// travel, professions, pets of other kinds, things that move the bot: not for a fight
    bool isUnwantedEffect(uint32_t effect)
    {
        switch (effect)
        {
            case SPELL_EFFECT_PORTAL_TELEPORT:
            case SPELL_EFFECT_TELEPORT_UNITS:
            case SPELL_EFFECT_TELEPORT_UNITS_FACE_CASTER:
            case SPELL_EFFECT_BIND:
            case SPELL_EFFECT_PORTAL:
            case SPELL_EFFECT_RITUAL_BASE:
            case SPELL_EFFECT_RITUAL_SPECIALIZE:
            case SPELL_EFFECT_RITUAL_ACTIVATE_PORTAL:
            case SPELL_EFFECT_QUEST_COMPLETE:
            case SPELL_EFFECT_CREATE_ITEM:
            case SPELL_EFFECT_CREATE_ITEM2:
            case SPELL_EFFECT_SUMMON:
            case SPELL_EFFECT_SUMMON_GUARDIAN:
            case SPELL_EFFECT_SUMMON_OBJECT:
            case SPELL_EFFECT_SUMMON_OBJECT_WILD:
            case SPELL_EFFECT_SUMMON_OBJECT_SLOT1:
            case SPELL_EFFECT_SUMMON_OBJECT_SLOT2:
            case SPELL_EFFECT_SUMMON_OBJECT_SLOT3:
            case SPELL_EFFECT_SUMMON_OBJECT_SLOT4:
            case SPELL_EFFECT_SUMMON_MULTIPLE_TOTEMS:
            case SPELL_EFFECT_DESTROY_ALL_TOTEMS:
            case SPELL_EFFECT_SUMMON_PLAYER:
            case SPELL_EFFECT_SUMMON_DEAD_PET:
            case SPELL_EFFECT_TAMECREATURE:
            case SPELL_EFFECT_FEED_PET:
            case SPELL_EFFECT_DISMISS_PET:
            case SPELL_EFFECT_LEARN_SPELL:
            case SPELL_EFFECT_LEARN_PET_SPELL:
            case SPELL_EFFECT_LEARN_SPEC:
            case SPELL_EFFECT_ACTIVATE_SPEC:
            case SPELL_EFFECT_UNTRAIN_TALENTS:
            case SPELL_EFFECT_USE_GLYPH:
            case SPELL_EFFECT_SKILL:
            case SPELL_EFFECT_SKILL_STEP:
            case SPELL_EFFECT_TRADE_SKILL:
            case SPELL_EFFECT_PROFICIENCY:
            case SPELL_EFFECT_LANGUAGE:
            case SPELL_EFFECT_OPEN_LOCK:
            case SPELL_EFFECT_OPEN_LOCK_ITEM:
            case SPELL_EFFECT_ENCHANT_ITEM:
            case SPELL_EFFECT_ENCHANT_ITEM_TEMPORARY:
            case SPELL_EFFECT_ENCHANT_HELD_ITEM:
            case SPELL_EFFECT_TRANSFORM_ITEM:
            case SPELL_EFFECT_ADD_SOCKET:
            case SPELL_EFFECT_DISENCHANT:
            case SPELL_EFFECT_PROSPECTING:
            case SPELL_EFFECT_MILLING:
            case SPELL_EFFECT_SKINNING:
            case SPELL_EFFECT_PICKPOCKET:
            case SPELL_EFFECT_DISTRACT:
            case SPELL_EFFECT_STEALTH:
            case SPELL_EFFECT_SANCTUARY:
            case SPELL_EFFECT_ADD_FARSIGHT:
            case SPELL_EFFECT_BIND_SIGHT:
            case SPELL_EFFECT_DUEL:
            case SPELL_EFFECT_STUCK:
            case SPELL_EFFECT_SELF_RESURRECT:
            case SPELL_EFFECT_SEND_EVENT:
            case SPELL_EFFECT_POWER_FUNNEL:
            case SPELL_EFFECT_SPELL_STEAL:
            case SPELL_EFFECT_LEAP:
            case SPELL_EFFECT_LEAP_41:
            case SPELL_EFFECT_CHARGE:
            case SPELL_EFFECT_PULL:
            case SPELL_EFFECT_PLAYER_PULL:
                return true;
            default:
                return false;
        }
    }

    bool isUnwantedAura(uint32_t aura)
    {
        switch (aura)
        {
            case SPELL_AURA_BIND_SIGHT:
            case SPELL_AURA_MOD_POSSESS:
            case SPELL_AURA_MOD_POSSESS_PET:
            case SPELL_AURA_MOD_CHARM:
            case SPELL_AURA_MOD_STEALTH:
            case SPELL_AURA_MOD_INVISIBILITY:
            case SPELL_AURA_FEIGN_DEATH:
            case SPELL_AURA_FAR_SIGHT:
            case SPELL_AURA_MOUNTED:
            case SPELL_AURA_MOD_INCREASE_MOUNTED_SPEED:
            case SPELL_AURA_TRACK_CREATURES:
            case SPELL_AURA_TRACK_RESOURCES:
            case SPELL_AURA_TRACK_STEALTHED:
            case SPELL_AURA_TRANSFORM:
            case SPELL_AURA_PERIODIC_HEALTH_FUNNEL:
            case SPELL_AURA_GHOST:
            case SPELL_AURA_FLY:
                return true;
            default:
                return false;
        }
    }

    /// loss of control that the next hit ends: the bot would end it itself
    bool isBreakableControl(uint32_t mechanic, uint32_t aura)
    {
        switch (mechanic)
        {
            case MECHANIC_CHARMED:
            case MECHANIC_DISORIENTED:
            case MECHANIC_FLEEING:
            case MECHANIC_ASLEEP:
            case MECHANIC_INCAPACIPATED:
            case MECHANIC_POLYMORPHED:
            case MECHANIC_BANISHED:
            case MECHANIC_SHACKLED:
            case MECHANIC_SEDUCED:
            case MECHANIC_TURNED:
            case MECHANIC_HORRIFIED:
            case MECHANIC_SAPPED:
                return true;
            default:
                break;
        }

        return aura == SPELL_AURA_MOD_CONFUSE || aura == SPELL_AURA_MOD_FEAR || aura == SPELL_AURA_MOD_PACIFY;
    }

    bool isLastingControl(uint32_t mechanic, uint32_t aura)
    {
        if (mechanic == MECHANIC_STUNNED || mechanic == MECHANIC_SILENCED)
            return true;

        return aura == SPELL_AURA_MOD_STUN || aura == SPELL_AURA_MOD_SILENCE || aura == SPELL_AURA_MOD_PACIFY_SILENCE;
    }

    bool isAbsorbOrImmunity(uint32_t aura)
    {
        switch (aura)
        {
            case SPELL_AURA_SCHOOL_ABSORB:
            case SPELL_AURA_MANA_SHIELD:
            case SPELL_AURA_SCHOOL_IMMUNITY:
            case SPELL_AURA_DAMAGE_IMMUNITY:
                return true;
            default:
                return false;
        }
    }

    bool isMitigation(uint32_t aura, int32_t basePoints)
    {
        switch (aura)
        {
            case SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN:
                return basePoints < 0;
            case SPELL_AURA_MOD_DODGE_PERCENT:
            case SPELL_AURA_MOD_PARRY_PERCENT:
            case SPELL_AURA_MOD_BLOCK_PERCENT:
            case SPELL_AURA_MOD_INCREASE_HEALTH:
            case SPELL_AURA_MOD_INCREASE_HEALTH_2:
            case SPELL_AURA_MOD_INCREASE_HEALTH_PERCENT:
                return true;
            default:
                return false;
        }
    }

    bool isDamageIncrease(uint32_t aura)
    {
        switch (aura)
        {
            case SPELL_AURA_MOD_DAMAGE_DONE:
            case SPELL_AURA_MOD_DAMAGE_PERCENT_DONE:
            case SPELL_AURA_MOD_CRIT_PERCENT:
            case SPELL_AURA_MOD_CASTING_SPEED:
            case SPELL_AURA_MOD_ATTACK_POWER:
            case SPELL_AURA_MOD_ATTACK_POWER_PCT:
            case SPELL_AURA_MOD_RANGED_ATTACK_POWER:
            case SPELL_AURA_MOD_HASTE:
            case SPELL_AURA_MOD_RANGED_HASTE:
            case SPELL_AURA_MELEE_SLOW_PCT:
                return true;
            default:
                return false;
        }
    }

    /// what the record of a spell says, over all its effects
    struct Traits
    {
        bool directDamage = false;
        bool periodicDamage = false;
        bool directHeal = false;
        bool periodicHeal = false;
        bool singleEnemy = false;
        bool areaEnemy = false;
        bool aroundCaster = false;
        bool singleFriend = false;
        bool group = false;
        bool areaAura = false;
        bool chain = false;
        bool appliesAura = false;
        bool breakableControl = false;
        bool lastingControl = false;
        bool onlySlows = true;          // every aura of it is a slow
        bool absorb = false;
        bool mitigation = false;
        bool damageIncrease = false;
        bool raisesThreat = false;
        int32_t healPoints = 0;
        int32_t form = 0;
    };

    /// false: the bot does not use this spell
    bool classify(SpellInfo const& spell, SpellCategory& category, BookSpell& entry)
    {
        // needs a situation the bot does not bring about
        if ((spell.getAttributes() & ATTRIBUTES_REQ_STEALTH) != 0 || (spell.getAttributesExB() & ATTRIBUTESEXB_REQ_BEHIND_TARGET) != 0)
            return false;

        Traits traits;
        bool resurrects = false;
        bool summonsPet = false;
        bool interrupts = false;
        bool taunts = false;
        bool changesForm = false;
        bool dispels = false;
        bool threatens = false;

        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            const uint32_t effect = spell.getEffect(i);
            if (effect == SPELL_EFFECT_NULL)
                continue;

            if (isUnwantedEffect(effect))
                return false;

            const uint32_t targetA = spell.getEffectImplicitTargetA(i);
            const uint32_t targetB = spell.getEffectImplicitTargetB(i);
            const uint32_t aura = spell.doesEffectApplyAura(i) ? spell.getEffectApplyAuraName(i) : static_cast<uint32_t>(SPELL_AURA_NONE);

            if (isUnwantedAura(aura))
                return false;

            traits.singleEnemy = traits.singleEnemy || isSingleEnemyTarget(targetA) || isSingleEnemyTarget(targetB);
            traits.areaEnemy = traits.areaEnemy || isAreaEnemyTarget(targetA) || isAreaEnemyTarget(targetB);
            traits.singleFriend = traits.singleFriend || isSingleFriendTarget(targetA) || isSingleFriendTarget(targetB);
            traits.group = traits.group || isGroupTarget(targetA) || isGroupTarget(targetB);
            traits.chain = traits.chain || spell.getEffectChainTarget(i) > 1;

            if (targetA == EFF_TARGET_ALL_ENEMIES_AROUND_CASTER || targetB == EFF_TARGET_ALL_ENEMIES_AROUND_CASTER)
            {
                traits.areaEnemy = true;
                traits.aroundCaster = true;
            }

            switch (effect)
            {
                case SPELL_EFFECT_RESURRECT:
                case SPELL_EFFECT_RESURRECT_FLAT:
                    resurrects = true;
                    break;
                case SPELL_EFFECT_SUMMON_PET:
                    summonsPet = true;
                    break;
                case SPELL_EFFECT_INTERRUPT_CAST:
                    interrupts = true;
                    break;
                case SPELL_EFFECT_ATTACK_ME:
                    taunts = true;
                    break;
                case SPELL_EFFECT_DISPEL:
                    dispels = true;
                    break;
                case SPELL_EFFECT_THREAT:
                    threatens = true;
                    break;
                case SPELL_EFFECT_HEALTH_LEECH:
                    traits.directDamage = true;
                    break;
                case SPELL_EFFECT_PERSISTENT_AREA_AURA:
                    // rain of fire and the like: the damage is in the aura
                    if (aura == SPELL_AURA_PERIODIC_DAMAGE)
                        traits.areaEnemy = true;
                    break;
                case SPELL_EFFECT_APPLY_GROUP_AREA_AURA:
                case SPELL_EFFECT_APPLY_RAID_AREA_AURA:
                    traits.areaAura = true;
                    break;
                default:
                    break;
            }

            if (spell.isDamagingEffect(i))
                traits.directDamage = true;

            if (spell.isHealingEffect(i))
            {
                traits.directHeal = true;
                traits.healPoints = std::max(traits.healPoints, spell.getEffectBasePoints(i));
            }

            if (aura == SPELL_AURA_NONE)
                continue;

            traits.appliesAura = true;

            const uint32_t effectMechanic = spell.getEffectMechanic(i) != MECHANIC_NONE ? spell.getEffectMechanic(i) : spell.getMechanicsType();
            traits.breakableControl = traits.breakableControl || isBreakableControl(effectMechanic, aura);
            traits.lastingControl = traits.lastingControl || isLastingControl(effectMechanic, aura);

            if (aura != SPELL_AURA_MOD_DECREASE_SPEED)
                traits.onlySlows = false;

            const int32_t basePoints = spell.getEffectBasePoints(i);
            traits.absorb = traits.absorb || isAbsorbOrImmunity(aura);
            traits.mitigation = traits.mitigation || isMitigation(aura, basePoints);
            traits.damageIncrease = traits.damageIncrease || (isDamageIncrease(aura) && basePoints >= 0);

            switch (aura)
            {
                case SPELL_AURA_PERIODIC_DAMAGE:
                case SPELL_AURA_PERIODIC_LEECH:
                case SPELL_AURA_PERIODIC_DAMAGE_PERCENT:
                    traits.periodicDamage = true;
                    break;
                case SPELL_AURA_PERIODIC_HEAL:
                    traits.periodicHeal = true;
                    traits.healPoints = std::max(traits.healPoints, basePoints);
                    break;
                case SPELL_AURA_MOD_TAUNT:
                    taunts = true;
                    break;
                case SPELL_AURA_MOD_SHAPESHIFT:
                    changesForm = true;
                    traits.form = spell.getEffectMiscValue(i);
                    break;
                case SPELL_AURA_MOD_THREAT:
                    traits.raisesThreat = basePoints > 0;
                    break;
                default:
                    break;
            }
        }

        entry.needsComboPoints = (spell.getAttributesEx() & (ATTRIBUTESEX_REQ_COMBO_POINTS1 | ATTRIBUTESEX_REQ_COMBO_POINTS2)) != 0;
        entry.atDestination = (spell.getTargets() & TARGET_FLAG_DEST_LOCATION) != 0;

        const bool hostile = traits.singleEnemy || traits.areaEnemy;
        const bool damaging = traits.directDamage || traits.periodicDamage;
        const bool healing = traits.directHeal || traits.periodicHeal;

        if (resurrects)
        {
            category = SpellCategory::Resurrect;
            return true;
        }

        if (summonsPet)
        {
            category = SpellCategory::PetSummon;
            return true;
        }

        if (interrupts)
        {
            category = SpellCategory::Interrupt;
            return true;
        }

        if (taunts)
        {
            category = SpellCategory::Taunt;
            return true;
        }

        if (changesForm)
        {
            category = SpellCategory::Stance;
            entry.value = traits.form;
            entry.selfOnly = true;
            return true;
        }

        if (dispels)
        {
            // the dispels for enemies are left out
            if (traits.singleEnemy || traits.areaEnemy || !traits.singleFriend)
                return false;

            category = SpellCategory::Dispel;
            return true;
        }

        if (healing && !damaging)
        {
            entry.value = traits.healPoints;
            entry.selfOnly = !traits.singleFriend && !traits.group;
            entry.partyWide = traits.group;

            if (traits.group)
                category = SpellCategory::GroupHeal;
            else if (traits.directHeal)
                category = SpellCategory::Heal;
            else
                category = SpellCategory::HealOverTime;
            return true;
        }

        if (hostile)
        {
            // it would end with the next hit of the bot
            if (traits.breakableControl && !traits.directDamage)
                return false;

            if (damaging)
            {
                if (traits.areaEnemy || traits.chain)
                {
                    category = SpellCategory::AreaDamage;
                    entry.aroundCaster = !entry.atDestination && !traits.singleEnemy;
                }
                else if (traits.periodicDamage && !spell.isChanneled())
                {
                    category = SpellCategory::DamageOverTime;
                }
                else
                {
                    category = SpellCategory::Damage;
                }
                return true;
            }

            if (traits.lastingControl)
            {
                category = SpellCategory::Control;
                return true;
            }

            if (threatens)
            {
                category = SpellCategory::Threat;
                return true;
            }

            if (!traits.appliesAura || traits.onlySlows)
                return false;

            category = SpellCategory::Debuff;
            entry.aroundCaster = traits.aroundCaster && !traits.singleEnemy;
            return true;
        }

        if (damaging || !traits.appliesAura)
            return false;

        // an aura on the bot or on a friend
        const uint32_t cooldown = std::max(spell.getRecoveryTime(), spell.getCategoryRecoveryTime());

        if (traits.absorb || (traits.mitigation && cooldown >= LongCooldown))
        {
            category = SpellCategory::Defensive;
            return true;
        }

        if (traits.damageIncrease && cooldown >= LongCooldown)
        {
            category = SpellCategory::Offensive;
            return true;
        }

        if (cooldown >= LongCooldown)
            return false;

        // no duration: it stays until it is taken off
        const uint32_t duration = spell.getSpellDefaultDuration(nullptr);
        if (duration != 0 && duration < BuffDuration)
            return false;

        entry.tankOnly = traits.raisesThreat;

        if (traits.singleFriend)
        {
            category = SpellCategory::GroupBuff;
        }
        else if (traits.group && !traits.areaAura)
        {
            category = SpellCategory::GroupBuff;
            entry.partyWide = true;
        }
        else
        {
            // also the auras that reach the party from the bot
            category = SpellCategory::SelfBuff;
            entry.selfOnly = true;
        }
        return true;
    }

    /// the bot knows a higher rank of the same spell
    bool knowsHigherRank(SpellSet const& known, SpellInfo const& spell)
    {
        SpellRankInfo const* rank = spell.getRankInfo();
        for (uint32_t step = 0; rank != nullptr && step < 40; ++step)
        {
            SpellInfo const* next = rank->getNextSpell();
            if (next == nullptr)
                return false;

            if (known.find(next->getId()) != known.end())
                return true;

            rank = next->getRankInfo();
        }

        return false;
    }

    bool isForFriends(SpellCategory category)
    {
        switch (category)
        {
            case SpellCategory::Heal:
            case SpellCategory::HealOverTime:
            case SpellCategory::GroupHeal:
            case SpellCategory::SelfBuff:
            case SpellCategory::GroupBuff:
            case SpellCategory::Stance:
            case SpellCategory::Defensive:
            case SpellCategory::Offensive:
            case SpellCategory::Dispel:
            case SpellCategory::Resurrect:
            case SpellCategory::PetSummon:
                return true;
            default:
                return false;
        }
    }

    uint32_t levelOf(SpellInfo const& spell)
    {
        return std::max(spell.getSpellLevel(), spell.getBaseLevel());
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Casting

    /// everything that is known without asking the core to cast
    bool isReady(Player& bot, BookSpell const& entry, Turn const& turn)
    {
        if (entry.skip || !isReached(turn.now, entry.retryAt))
            return false;

        SpellInfo const* spell = entry.spell;

        if (const uint32_t forms = spell->getRequiredShapeShift(); forms != 0 && (forms & turn.formMask) == 0)
            return false;

        if (entry.needsComboPoints && bot.getComboPoints() < 3)
            return false;

        if (bot.hasSpellGlobalCooldown(spell) || bot.hasSpellOnCooldown(spell))
            return false;

        // The power the spell is paid with, which is not always the one the bot shows (a druid
        // in a form). Runes and health are left to the core.
        const PowerType powerType = spell->getPowerType();
        if (powerType == POWER_TYPE_MANA || powerType == POWER_TYPE_RAGE || powerType == POWER_TYPE_FOCUS ||
            powerType == POWER_TYPE_ENERGY || powerType == POWER_TYPE_RUNIC_POWER)
        {
            uint32_t cost = spell->getManaCost();
            if (powerType == POWER_TYPE_MANA)
                cost += bot.getBaseMana() * spell->getManaCostPercentage() / 100;

            if (cost != 0 && bot.getPower(powerType) < cost)
                return false;
        }

        return true;
    }

    bool isInRange(BookSpell const& entry, float distance)
    {
        return entry.range <= 0.0f || distance <= entry.range + RangeSlack;
    }

    /// Asks the core to cast. `lock`: ms the spell is left alone after a cast that worked.
    bool tryCast(Player& bot, BookSpell& entry, Unit& target, Turn& turn, uint32_t lock)
    {
        if (turn.halted || turn.attempts == 0)
            return false;

        // stand still first, the cast comes with the next decision
        if (turn.moving && entry.castTime != 0)
        {
            if (turn.mayStop)
            {
                bot.stopMoving();
                turn.halted = true;
            }
            return false;
        }

        --turn.attempts;

        SpellCastResult result;
        if (entry.atDestination)
        {
            // on the ground under the target, the way the core casts with a list of targets
            SpellCastTargets targets;
            targets.addTargetMask(TARGET_FLAG_DEST_LOCATION);
            targets.setDestination(target.GetPosition());

            Spell* spell = sSpellMgr.newSpell(&bot, entry.spell, false, nullptr);
            result = spell->prepare(&targets);
        }
        else
        {
            result = bot.castSpell(&target, entry.spell, false);
        }

        if (result == SPELL_CAST_SUCCESS)
        {
            entry.castAt = turn.now;
            entry.castOnce = true;
            entry.fails = 0;
            entry.retryAt = turn.now + lock;
            return true;
        }


        switch (result)
        {
            case SPELL_FAILED_MOVING:
                bot.stopMoving();
                turn.halted = true;
                break;
            case SPELL_FAILED_STUNNED:
            case SPELL_FAILED_SILENCED:
            case SPELL_FAILED_PACIFIED:
            case SPELL_FAILED_FLEEING:
            case SPELL_FAILED_CONFUSED:
            case SPELL_FAILED_CHARMED:
            case SPELL_FAILED_POSSESSED:
            case SPELL_FAILED_PREVENTED_BY_MECHANIC:
            case SPELL_FAILED_INTERRUPTED:
            case SPELL_FAILED_CASTER_DEAD:
                // The bot cannot cast at all right now. That says nothing about the spell: no
                // other one is tried in this decision, and none is held back for it.
                turn.attempts = 0;
                break;
            case SPELL_FAILED_NOT_STANDING:
                bot.setStandState(STANDSTATE_STAND);
                turn.attempts = 0;
                break;
            case SPELL_FAILED_SPELL_IN_PROGRESS:
                turn.halted = true;
                break;
            case SPELL_FAILED_NOT_READY:
            case SPELL_FAILED_NO_POWER:
                entry.retryAt = turn.now + 1000;
                break;
            case SPELL_FAILED_OUT_OF_RANGE:
            case SPELL_FAILED_LINE_OF_SIGHT:
            case SPELL_FAILED_UNIT_NOT_INFRONT:
                entry.retryAt = turn.now + 1500;
                break;
            case SPELL_FAILED_REAGENTS:
                entry.retryAt = turn.now + 300000;
                break;
            default:
                // Something the record does not tell (a state of the target, a weapon, a form).
                // Every refusal doubles the wait, so a spell that never works costs next to nothing.
                // (a heal is never held back for long: somebody dies while it waits)
                entry.retryAt = turn.now + (turn.urgent ? 1000u : 2000u << std::min<uint8_t>(entry.fails, 6));
                if (entry.fails < 255)
                    ++entry.fails;
                break;
        }

        return false;
    }

    /// the first spell of the list that is ready and that the core accepts
    bool castFirst(Player& bot, std::vector<BookSpell>& list, Unit& target, Turn& turn, uint32_t lock)
    {
        if (list.empty() || turn.halted)
            return false;

        const bool onSelf = &target == &bot;
        const float distance = onSelf ? 0.0f : bot.CalcDistance(&target);

        for (BookSpell& entry : list)
        {
            if (entry.selfOnly && !onSelf)
                continue;

            if (!isReady(bot, entry, turn) || !isInRange(entry, distance))
                continue;

            if (tryCast(bot, entry, target, turn, lock))
                return true;

            if (turn.halted || turn.attempts == 0)
                break;
        }

        return false;
    }

    /// like castFirst, for spells that leave an aura of the bot on the target: only when it is not there
    bool castMissing(Player& bot, std::vector<BookSpell>& list, Unit& target, Turn& turn, uint32_t lock, bool ownAuraOnly)
    {
        if (list.empty() || turn.halted)
            return false;

        const bool onSelf = &target == &bot;
        const float distance = onSelf ? 0.0f : bot.CalcDistance(&target);
        const uint64_t casterGuid = ownAuraOnly ? bot.getGuid() : 0;

        for (BookSpell& entry : list)
        {
            if (entry.selfOnly && !onSelf)
                continue;

            if (!isReady(bot, entry, turn))
                continue;

            if (entry.aroundCaster ? distance > AroundCasterRange : !isInRange(entry, distance))
                continue;

            if (target.hasAurasWithId(entry.spell->getId(), casterGuid))
                continue;

            if (tryCast(bot, entry, target, turn, lock))
                return true;

            if (turn.halted || turn.attempts == 0)
                break;
        }

        return false;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Stance and buffs

    /// how much the bot wants a form in its role, 0: not at all
    uint32_t formScore(int32_t form, CombatRole role, bool inParty)
    {
        switch (role)
        {
            case CombatRole::Tank:
                if (form == FORM_DIREBEAR || form == FORM_DEFENSIVESTANCE)
                    return 3;
                if (form == FORM_BEAR)
                    return 2;
                return 0;

            case CombatRole::Healer:
                return form == FORM_TREE ? 3 : 0;

            default:
                if (form == FORM_MOONKIN)
                    return 3;
                // alone the bot has to be able to heal itself
                if (form == FORM_SHADOW)
                    return inParty ? 3 : 0;
                if (form == FORM_BATTLESTANCE)
                    return 2;
                return 0;
        }
    }

    bool keepStance(Player& bot, BotState& state, Turn& turn)
    {
        std::vector<BookSpell>& stances = state.book.of(SpellCategory::Stance);
        if (stances.empty())
            return false;

        const bool inParty = !state.partyGuids.empty();
        const int32_t current = bot.getShapeShiftForm();

        BookSpell* wanted = nullptr;
        uint32_t wantedScore = 0;
        for (BookSpell& entry : stances)
        {
            const uint32_t score = formScore(entry.value, state.combatRole, inParty);
            if (score > wantedScore)
            {
                wantedScore = score;
                wanted = &entry;
            }
        }

        if (wanted == nullptr)
        {
            // in a form of another role (the party changed): out of it, the spells of the new role need that
            if (current == FORM_BEAR || current == FORM_DIREBEAR || current == FORM_MOONKIN || current == FORM_TREE || current == FORM_SHADOW)
                bot.removeAllAurasByAuraEffect(SPELL_AURA_MOD_SHAPESHIFT);
            return false;
        }

        if (current == wanted->value)
            return false;

        // the form the bot is in is as good as the one that was found
        if (current != FORM_NORMAL && formScore(current, state.combatRole, inParty) >= wantedScore)
            return false;

        // a form is left before another one is taken, the required form does not count here
        if (wanted->skip || !isReached(turn.now, wanted->retryAt) || bot.hasSpellGlobalCooldown(wanted->spell) || bot.hasSpellOnCooldown(wanted->spell))
            return false;

        return tryCast(bot, *wanted, bot, turn, 3000);
    }

    /// The buffs the bot keeps on itself. A buff that is gone right after it was cast was pushed
    /// out by the next one (two auras, two armors) or does not show under its own id: it is
    /// left out from then on, so the bot does not swap its buffs for ever.
    bool keepBuffs(Player& bot, BotState& state, std::vector<BookSpell>& list, Turn& turn)
    {
        for (BookSpell& entry : list)
        {
            if (entry.skip || (entry.tankOnly && state.combatRole != CombatRole::Tank))
                continue;

            if (bot.hasAurasWithId(entry.spell->getId()))
                continue;

            if (entry.castOnce && turn.now - entry.castAt < 12000)
            {
                entry.skip = true;
                continue;
            }

            if (!isReady(bot, entry, turn))
                continue;

            if (tryCast(bot, entry, bot, turn, 4000))
                return true;

            if (turn.halted || turn.attempts == 0)
                break;
        }

        return false;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Healing

    /// the heal with the shortest cast time that is ready
    bool castQuickHeal(Player& bot, std::vector<BookSpell>& heals, Unit& target, Turn& turn)
    {
        const bool onSelf = &target == &bot;
        const float distance = onSelf ? 0.0f : bot.CalcDistance(&target);

        BookSpell* quickest = nullptr;
        for (BookSpell& entry : heals)
        {
            if (entry.selfOnly && !onSelf)
                continue;

            if (!isReady(bot, entry, turn) || !isInRange(entry, distance))
                continue;

            if (quickest == nullptr || entry.castTime < quickest->castTime)
                quickest = &entry;
        }

        return quickest != nullptr && tryCast(bot, *quickest, target, turn, 0);
    }

    bool healTarget(Player& bot, SpellBook& book, Unit& target, uint8_t healthPct, Turn& turn)
    {
        // the strongest heal when it is urgent
        if (healthPct < worldConfig.bots.bigHealAtPercent && castFirst(bot, book.of(SpellCategory::Heal), target, turn, 0))
            return true;

        if (castMissing(bot, book.of(SpellCategory::HealOverTime), target, turn, 3000, true))
            return true;

        if (castQuickHeal(bot, book.of(SpellCategory::Heal), target, turn))
            return true;

        // a healer without a heal for one target
        return healthPct < worldConfig.bots.bigHealAtPercent && castFirst(bot, book.of(SpellCategory::GroupHeal), target, turn, 0);
    }

    enum class HealResult : uint8_t
    {
        Nobody,             // nobody needs a heal
        Waiting,            // somebody does, no heal could be cast in this decision
        Cast
    };

    /// The healer looks at its party, itself included. The tank comes first, then the healer
    /// itself, then whoever has the least health. Several healers share the members out by
    /// their guid, so that not all of them heal the same one: a member of another healer is
    /// healed only when it is close to death.
    HealResult healParty(Player& bot, BotState& state, Turn& turn, uint8_t healBelow)
    {
        const uint64_t ownGuid = bot.getGuid();
        turn.urgent = true;

        // every healer comes to the same order on its own
        uint32_t healers = 1;
        uint32_t ownIndex = 0;
        for (const uint64_t guid : state.healerGuids)
        {
            ++healers;
            if (guid < ownGuid)
                ++ownIndex;
        }

        const uint8_t ownPct = bot.getHealthPct();
        uint32_t hurt = ownPct < worldConfig.bots.groupHealAtPercent ? 1 : 0;

        Player* lowest = nullptr;
        uint8_t lowestPct = 100;
        int32_t lowestScore = 1000;
        if (ownPct < healBelow)
        {
            lowest = &bot;
            lowestPct = ownPct;
            lowestScore = static_cast<int32_t>(ownPct) - SelfHealBias;
        }

        for (const uint64_t guid : state.partyGuids)
        {
            Player* member = bot.getWorldMapPlayer(guid);
            if (member == nullptr || !member->IsInWorld() || !member->isAlive() || bot.CalcDistance(member) > HealRange)
                continue;

            const uint8_t healthPct = member->getHealthPct();
            if (healthPct < worldConfig.bots.groupHealAtPercent)
                ++hurt;

            if (healthPct >= healBelow)
                continue;

            // a player the bots follow is healed like a tank
            const bool isTank = guid == state.tankGuid || guid == state.escortGuid;
            const bool isOwn = healers == 1 || (isTank ? ownIndex == 0 : static_cast<uint32_t>(guid & 0xFFFFFFFFu) % healers == ownIndex);
            if (!isOwn && healthPct >= worldConfig.bots.bigHealAtPercent)
                continue;

            const int32_t score = static_cast<int32_t>(healthPct) - (isTank && healthPct < TankSafeAbove ? TankHealBias : 0);
            if (score < lowestScore)
            {
                lowestScore = score;
                lowestPct = healthPct;
                lowest = member;
            }
        }

        if (lowest == nullptr)
            return HealResult::Nobody;

        // one check of the line of sight per decision: for the one that gets the heal
        if (lowest != &bot && !bot.IsWithinLOSInMap(lowest))
        {
            if (ownPct >= healBelow)
                return HealResult::Waiting;

            lowest = &bot;
            lowestPct = ownPct;
        }

        if (hurt >= 3 && castFirst(bot, state.book.of(SpellCategory::GroupHeal), *lowest, turn, 0))
            return HealResult::Cast;

        return healTarget(bot, state.book, *lowest, lowestPct, turn) ? HealResult::Cast : HealResult::Waiting;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // The enemies around the victim

    bool isPartyGuid(BotState const& state, uint64_t guid)
    {
        return std::find(state.partyGuids.begin(), state.partyGuids.end(), guid) != state.partyGuids.end();
    }

    /// Counts the creatures that fight the party next to the victim and remembers one that is
    /// on a member and not on the bot, one that is on a healer first. Now and then, the result
    /// is kept in the state.
    void scanEnemies(Player& bot, BotState& state, Unit& victim, uint32_t now)
    {
        state.enemyScanAt = now + 1500;
        state.enemyCount = 0;
        state.looseGuid = 0;
        state.looseOnHealer = false;

        // a tank looks further than its victim: a creature that runs to the healer is its business
        const bool isTank = state.combatRole == CombatRole::Tank;

        thread_local std::vector<Creature*> s_around;
        s_around.clear();
        if (isTank)
            bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), TankWatchRange, s_around);
        else
            bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(victim.GetPosition(), AreaRange, s_around);

        const uint64_t ownGuid = bot.getGuid();
        uint32_t looseHealth = 0;

        for (Creature* creature : s_around)
        {
            if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet() || !creature->isInCombat())
                continue;

            const uint64_t targetGuid = creature->getTargetGuid();
            if (targetGuid == 0)
                continue;

            const bool onMember = targetGuid != ownGuid && isPartyGuid(state, targetGuid);
            if (targetGuid != ownGuid && !onMember)
                continue;

            if (!bot.isValidAttackableTarget(creature))
                continue;

            if (!isTank || creature->CalcDistance(&victim) <= AreaRange)
                ++state.enemyCount;

            // (a second tank leaves to the first one what that one holds)
            if (!onMember || targetGuid == state.tankGuid)
                continue;

            const bool onHealer = std::find(state.healerGuids.begin(), state.healerGuids.end(), targetGuid) != state.healerGuids.end();
            // one on a healer first, then the one that hits hardest: the one with the most health
            const uint32_t health = creature->getMaxHealth();
            if (state.looseGuid == 0 || (onHealer && !state.looseOnHealer) || (onHealer == state.looseOnHealer && health > looseHealth))
            {
                state.looseGuid = creature->getGuid();
                state.looseOnHealer = onHealer;
                looseHealth = health;
            }
        }
    }

    bool isStrongEnemy(Player& bot, Unit& victim)
    {
        if (victim.isPlayer())
            return true;

        if (victim.isCreature())
        {
            CreatureProperties const* properties = static_cast<Creature&>(victim).GetCreatureProperties();
            if (properties != nullptr && properties->Rank != 0)
                return true;
        }

        return victim.getHealth() > bot.getMaxHealth() + bot.getMaxHealth() / 2;
    }

    /// the tank taunts the creature that is on a member of the party
    bool tauntLoose(Player& bot, BotState& state, Unit const& victim, Turn& turn)
    {
        if (state.looseGuid == 0 || state.looseGuid == victim.getGuid())
            return false;

        Unit* loose = bot.getWorldMapUnit(state.looseGuid);
        if (loose == nullptr || !loose->isAlive() || loose->getTargetGuid() == bot.getGuid() || !bot.isValidAttackableTarget(loose))
        {
            state.looseGuid = 0;
            state.looseOnHealer = false;
            return false;
        }

        if (!castFirst(bot, state.book.of(SpellCategory::Taunt), *loose, turn, 0))
            return false;

        state.looseGuid = 0;
        state.looseOnHealer = false;
        return true;
    }

    bool tankActs(Player& bot, BotState& state, Unit& victim, Turn& turn, bool hasRoutine)
    {
        SpellBook& book = state.book;
        const uint64_t ownGuid = bot.getGuid();

        if (book.has(SpellCategory::Taunt))
        {
            // a creature on a healer comes before everything else
            if (state.looseOnHealer && tauntLoose(bot, state, victim, turn))
                return true;

            // the victim is on somebody else (a second tank leaves it to the first one)
            const uint64_t victimTarget = victim.getTargetGuid();
            if (victim.isCreature() && victim.isInCombat() && victimTarget != 0 && victimTarget != ownGuid && victimTarget != state.tankGuid &&
                castFirst(bot, book.of(SpellCategory::Taunt), victim, turn, 0))
                return true;

            // another creature is on a member of the party
            if (!state.looseOnHealer && tauntLoose(bot, state, victim, turn))
                return true;
        }

        // the routine has these in their place
        return !hasRoutine && castFirst(bot, book.of(SpellCategory::Threat), victim, turn, 0);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // The routine of the class

    /// the highest rank of a spell the bot knows, nullptr: none
    SpellInfo const* findKnownRank(SpellSet const& known, uint32_t spellId)
    {
        SpellInfo const* spell = sSpellMgr.getSpellInfo(spellId);
        if (spell == nullptr)
            return nullptr;

        SpellInfo const* best = known.find(spellId) != known.end() ? spell : nullptr;

        SpellRankInfo const* rank = spell->getRankInfo();
        for (uint32_t step = 0; rank != nullptr && step < 40; ++step)
        {
            SpellInfo const* next = rank->getNextSpell();
            if (next == nullptr)
                break;

            if (known.find(next->getId()) != known.end())
                best = next;

            rank = next->getRankInfo();
        }

        return best;
    }

    void buildRoutine(Player& bot, SpellBook& book, CombatRole role)
    {
        book.routine.clear();
        book.routineRole = role;
        book.routineCastAt = Util::getMSTime();

        if (!worldConfig.bots.routines)
            return;

        SpellSet const& known = bot.getSpellSet();
        for (RoutineStep const& step : findRoutine(bot.getClass(), role))
        {
            if (step.replacedBy != 0 && findKnownRank(known, step.replacedBy) != nullptr)
                continue;

            SpellInfo const* spell = findKnownRank(known, step.spellId);
            if (spell == nullptr || spell->isPassive())
                continue;

            RoutineSpell routineSpell;
            routineSpell.step = &step;

            BookSpell& entry = routineSpell.entry;
            entry.spell = spell;
            entry.range = spell->getMaxRange(step.isOnSelf, &bot);
            entry.castTime = getCastTime(sSpellCastTimesStore.lookupEntry(spell->getCastingTimeIndex()));
            if (spell->isChanneled() && entry.castTime == 0)
                entry.castTime = 1;
            entry.retryAt = book.routineCastAt;
            entry.atDestination = (spell->getTargets() & TARGET_FLAG_DEST_LOCATION) != 0;
            entry.selfOnly = step.isOnSelf;
            // it hits around the bot or in front of it
            entry.aroundCaster = !step.isOnSelf && !entry.atDestination && entry.range <= 0.0f;

            book.routine.push_back(routineSpell);
        }

        const auto isAttack = [](RoutineSpell const& routineSpell) { return !routineSpell.step->isOnSelf; };
        const size_t attacks = static_cast<size_t>(std::count_if(book.routine.begin(), book.routine.end(), isAttack));
        if (attacks < MinRoutineSpells)
        {
            book.routine.clear();
            return;
        }

        // what the routine keeps on the bot (a seal) is not pushed out by a buff of the same kind
        for (RoutineSpell const& routineSpell : book.routine)
        {
            if (routineSpell.step->selfStacks == 0 || !routineSpell.step->isOnSelf)
                continue;

            const uint32_t kind = routineSpell.entry.spell->getCustom_BGR_one_buff_on_target();
            for (BookSpell& buff : book.of(SpellCategory::SelfBuff))
            {
                if (buff.spell == routineSpell.entry.spell || (buff.spell->getCustom_BGR_one_buff_on_target() & kind) != 0)
                    buff.skip = true;
            }
        }
    }

    /// the aura of a step is there, with enough stacks and for long enough
    bool isKept(Unit const& target, RoutineStep const& step, SpellInfo const& spell, uint8_t stacks, uint64_t casterGuid)
    {
        Aura const* aura = target.getAuraWithId(spell.getId(), casterGuid);
        if (aura == nullptr && step.auraId != 0)
            aura = target.getAuraWithId(step.auraId, casterGuid);

        if (aura == nullptr)
            return false;

        if (stacks <= 1)
            return true;

        const int32_t timeLeft = aura->getTimeLeft();
        return aura->getStackCount() >= stacks && (timeLeft < 0 || timeLeft > StackRefresh);
    }

    /// what is asked about the fight once for all steps
    struct FightView
    {
        float distance = 0.0f;
        uint8_t victimPct = 100;
        uint8_t healthPct = 100;
        uint8_t powerPct = 100;
        uint32_t enemyCount = 0;    // 0 while the pack is left to the tank
        bool isStrong = false;
    };

    bool isStepDue(Player& bot, Unit& victim, RoutineSpell const& routineSpell, FightView const& view)
    {
        RoutineStep const& step = *routineSpell.step;
        BookSpell const& entry = routineSpell.entry;

        if (view.victimPct >= step.victimBelow || view.victimPct < step.victimAbove)
            return false;

        if (view.healthPct >= step.healthBelow || view.healthPct < step.healthAbove)
            return false;

        if (view.powerPct >= step.powerBelow || view.powerPct < step.powerAbove)
            return false;

        if (view.enemyCount < step.enemyCount || (step.strongOnly && !view.isStrong))
            return false;

        if (step.comboPoints != 0 && bot.getComboPoints() < step.comboPoints)
            return false;

        if (step.resourceAmount != 0 && bot.getPower(static_cast<PowerType>(step.resourceType)) < step.resourceAmount)
            return false;

        if (!step.isOnSelf && (entry.aroundCaster ? view.distance > AroundCasterRange : !isInRange(entry, view.distance)))
            return false;

        if (step.procId != 0)
        {
            Aura const* proc = bot.getAuraWithId(step.procId);
            if (proc == nullptr)
                return false;

            // an aura shows what it has left either as stacks or as charges
            if (step.procStacks > 1 && std::max<uint32_t>(proc->getStackCount(), proc->getCharges()) < step.procStacks)
                return false;
        }

        if (step.selfStacks != 0 && isKept(bot, step, *entry.spell, step.selfStacks, 0))
            return false;

        if (step.victimStacks != 0)
        {
            // it would not run its time on one that is nearly dead
            if (view.victimPct < NoDotsBelow && !view.isStrong)
                return false;

            if (isKept(victim, step, *entry.spell, step.victimStacks, step.anyCaster ? 0 : bot.getGuid()))
                return false;
        }

        if (step.totemSlot != 0)
        {
            TotemSummon const* totem = bot.getTotem(static_cast<SummonSlot>(step.totemSlot));
            if (totem != nullptr && bot.CalcDistance(totem) < TotemRange)
                return false;
        }

        return true;
    }

    /// The first step that is due. While the bot walks first the ones without a cast time, then
    /// it stands still for the best one.
    bool castRoutine(Player& bot, SpellBook& book, Unit& victim, FightView const& view, Turn& turn)
    {
        turn.attempts = std::max(turn.attempts, RoutineAttempts);

        for (uint32_t pass = turn.moving ? 0 : 1; pass < 2; ++pass)
        {
            for (RoutineSpell& routineSpell : book.routine)
            {
                BookSpell& entry = routineSpell.entry;
                if (pass == 0 && entry.castTime != 0)
                    continue;

                if (!isReady(bot, entry, turn) || !isStepDue(bot, victim, routineSpell, view))
                    continue;

                // an aura shows only when the spell arrives, a strike waits for the next swing
                uint32_t lock = 0;
                if (routineSpell.step->victimStacks == 1)
                    lock = 4000;
                else if (entry.spell->isOnNextMeleeAttack())
                    lock = 2500;

                Unit& target = routineSpell.step->isOnSelf ? static_cast<Unit&>(bot) : victim;
                if (tryCast(bot, entry, target, turn, lock))
                {
                    book.routineCastAt = turn.now;
                    return true;
                }

                if (turn.halted || turn.attempts == 0)
                    return false;
            }
        }

        return false;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// Public

bool Bots::canTank(uint8_t playerClass)
{
    return playerClass == WARRIOR || playerClass == PALADIN || playerClass == DEATHKNIGHT || playerClass == DRUID;
}

bool Bots::isBoss(Unit& unit)
{
    if (!unit.isCreature())
        return false;

    // (The boss of a dungeon is an elite like the creatures around it: what makes it one is
    // that an encounter of its instance ends with it. The boss mark of the creature data is
    // on creatures of every kind and says nothing.)
    CreatureProperties const* properties = static_cast<Creature&>(unit).GetCreatureProperties();
    return properties != nullptr && (properties->Rank == static_cast<uint32_t>(ELITE_WORLDBOSS) || BotWorld::isEncounterBoss(unit.getEntry()));
}

bool Bots::canHeal(uint8_t playerClass)
{
    return playerClass == PRIEST || playerClass == PALADIN || playerClass == SHAMAN || playerClass == DRUID;
}

void Bots::buildSpellBook(Player& bot, SpellBook& book)
{
    book.level = bot.getLevel();
    book.routine.clear();
    for (std::vector<BookSpell>& list : book.spells)
        list.clear();

    const uint32_t now = Util::getMSTime();
    SpellSet const& known = bot.getSpellSet();

    for (const uint32_t spellId : known)
    {
        SpellInfo const* spell = sSpellMgr.getSpellInfo(spellId);
        if (spell == nullptr || spell->isPassive() || spell->isProfession())
            continue;

        // the attack and shoot "spells" belong to the swing timer and need the right weapon
        if (spell->hasEffect(SPELL_EFFECT_ATTACK) || spell->isRangedAutoRepeat())
            continue;

        // spells of a class only: no racials, no mounts, nothing from items
        if (spell->getSpellFamilyName() == SPELLFAMILY_GENERIC)
            continue;

        // a character knows every rank it learned: the highest one is the one it uses
        if (knowsHigherRank(known, *spell))
            continue;

        BookSpell entry;
        SpellCategory category = SpellCategory::Damage;
        if (!classify(*spell, category, entry))
            continue;

        entry.spell = spell;
        entry.range = spell->getMaxRange(isForFriends(category), &bot);
        entry.castTime = getCastTime(sSpellCastTimesStore.lookupEntry(spell->getCastingTimeIndex()));
        // a channeled spell is cast standing, like one with a cast time
        if (spell->isChanneled() && entry.castTime == 0)
            entry.castTime = 1;
        entry.retryAt = now;

        book.of(category).push_back(entry);
    }

    // the same order on every run: the spells of the highest level first, heals by their amount
    const auto byLevel = [](BookSpell const& left, BookSpell const& right)
    {
        const uint32_t leftLevel = levelOf(*left.spell);
        const uint32_t rightLevel = levelOf(*right.spell);
        if (leftLevel != rightLevel)
            return leftLevel > rightLevel;

        return left.spell->getId() > right.spell->getId();
    };

    const auto byAmount = [](BookSpell const& left, BookSpell const& right)
    {
        if (left.value != right.value)
            return left.value > right.value;

        return left.spell->getId() > right.spell->getId();
    };

    for (size_t index = 0; index < book.spells.size(); ++index)
    {
        std::vector<BookSpell>& list = book.spells[index];
        if (list.empty())
            continue;

        const SpellCategory category = static_cast<SpellCategory>(index);
        if (category == SpellCategory::Heal || category == SpellCategory::GroupHeal)
            std::sort(list.begin(), list.end(), byAmount);
        else
            std::sort(list.begin(), list.end(), byLevel);

        // one of every kind that the core allows once on a target (seals, aspects, armors, curses)
        uint32_t kinds = 0;
        size_t kept = 0;
        for (size_t read = 0; read < list.size() && kept < MaxPerCategory; ++read)
        {
            const uint32_t kind = list[read].spell->getCustom_BGR_one_buff_on_target();
            if ((kinds & kind) != 0)
                continue;

            kinds |= kind;
            if (kept != read)
                list[kept] = list[read];
            ++kept;
        }
        list.resize(kept);
    }

    buildRoutine(bot, book, book.routineRole);
}

bool Bots::hasRangedAttack(SpellBook const& book)
{
    const auto reachesFar = [](BookSpell const& entry) { return entry.range > 15.0f; };

    std::vector<BookSpell> const& damage = book.of(SpellCategory::Damage);
    std::vector<BookSpell> const& overTime = book.of(SpellCategory::DamageOverTime);
    return std::any_of(damage.begin(), damage.end(), reachesFar) || std::any_of(overTime.begin(), overTime.end(), reachesFar);
}

bool Bots::castInFight(Player& bot, BotState& state, Unit& victim)
{
    SpellBook& book = state.book;
    Turn turn = makeTurn(bot);

    if (!state.clockSet)
    {
        state.clockSet = true;
        state.buffCheckAt = turn.now;
        state.enemyScanAt = turn.now;
    }

    const uint8_t healthPct = bot.getHealthPct();
    const CombatRole role = state.combatRole;

    if (book.routineRole != role)
    {
        // the seal of the old role is a buff again
        for (BookSpell& buff : book.of(SpellCategory::SelfBuff))
            buff.skip = false;

        buildRoutine(bot, book, role);
    }

    // a. in danger: a defensive cooldown. A tank earlier than the others, and earlier still
    // when a boss or a whole pack is on it (the count is the one of the last look around).
    uint8_t dangerBelow = worldConfig.bots.emergencyAtPercent;
    if (role == CombatRole::Tank)
    {
        uint8_t tankBelow = 45;
        if (Bots::isBoss(victim))
            tankBelow = 70;
        else if (state.enemyCount >= 3 && isStrongEnemy(bot, victim))
            tankBelow = 60;

        dangerBelow = std::max(dangerBelow, tankBelow);
    }

    if (healthPct < dangerBelow)
    {
        if (castFirst(bot, book.of(SpellCategory::Defensive), bot, turn, 0))
            return true;
    }

    // b. heals: the healer for the party, everybody else for itself
    if (role == CombatRole::Healer)
    {
        // out of a form of another role first: a heal cannot be cast in it
        if (bot.getShapeShiftForm() != FORM_NORMAL && keepStance(bot, state, turn))
            return true;

        const HealResult healed = healParty(bot, state, turn, worldConfig.bots.healAtPercent);
        turn.urgent = false;
        if (healed == HealResult::Cast)
            return true;

        // somebody is hurt and the heal is not ready: nothing else is cast, the next spell is the heal
        if (healed == HealResult::Waiting)
            return false;
    }
    else if (healthPct < worldConfig.bots.selfHealAtPercent)
    {
        if (healTarget(bot, book, bot, healthPct, turn))
            return true;
    }

    if (turn.halted)
        return false;

    const float distance = bot.CalcDistance(&victim);

    // c. the victim casts: interrupt it, or stun it
    if (victim.isCastingSpell() && (book.has(SpellCategory::Interrupt) || book.has(SpellCategory::Control)))
    {
        if (castFirst(bot, book.of(SpellCategory::Interrupt), victim, turn, 0))
            return true;

        if (castFirst(bot, book.of(SpellCategory::Control), victim, turn, 0))
            return true;
    }

    if (isReached(turn.now, state.enemyScanAt))
        scanEnemies(bot, state, victim, turn.now);

    // d. the tank keeps the creatures on itself
    if (role == CombatRole::Tank && tankActs(bot, state, victim, turn, !book.routine.empty()))
        return true;

    // e. stance and buffs, now and then
    if (isReached(turn.now, state.buffCheckAt))
    {
        state.buffCheckAt = turn.now + 4000;

        if (keepStance(bot, state, turn))
            return true;

        if (keepBuffs(bot, state, book.of(SpellCategory::SelfBuff), turn))
            return true;
    }

    if (turn.halted)
        return false;

    // a healer keeps its power for heals when it runs low
    if (role == CombatRole::Healer && bot.getPowerType() == POWER_TYPE_MANA && bot.getPowerPct(POWER_TYPE_MANA) < 40)
        return false;

    // f. three or more enemies together: area damage. In a party with a tank not in the first
    // seconds of a fight: the tank needs them to get the whole pack on itself. The tank
    // itself from two enemies on: what it hits with it stays on it.
    const bool tankHoldsPack = role == CombatRole::Tank || state.tankGuid == 0 ||
        turn.now - state.fightStartedAt >= worldConfig.bots.threatSeconds * 1000;

    // The routine of the class has its own order for the rest. A fight that just began counts as
    // a cast, and when nothing of it could be cast for a while the bot uses what it has.
    if (!book.routine.empty())
    {
        if (isReached(state.fightStartedAt, book.routineCastAt))
            book.routineCastAt = state.fightStartedAt;

        FightView view;
        view.distance = distance;
        view.victimPct = victim.getHealthPct();
        view.healthPct = healthPct;
        view.powerPct = static_cast<uint8_t>(std::min<uint32_t>(bot.getPowerPct(bot.getPowerType()), 100));
        view.enemyCount = tankHoldsPack ? state.enemyCount : 0;
        view.isStrong = isStrongEnemy(bot, victim);

        if (view.isStrong && distance < 40.0f && castFirst(bot, book.of(SpellCategory::Offensive), bot, turn, 0))
            return true;

        if (castRoutine(bot, book, victim, view, turn))
            return true;

        if (turn.halted || turn.attempts == 0 || turn.now - book.routineCastAt < RoutineIdle)
            return false;
    }

    if (state.enemyCount >= (role == CombatRole::Tank ? 2u : 3u) && tankHoldsPack)
    {
        for (BookSpell& entry : book.of(SpellCategory::AreaDamage))
        {
            if (!isReady(bot, entry, turn))
                continue;

            if (entry.aroundCaster ? distance > AroundCasterRange : !isInRange(entry, distance))
                continue;

            if (tryCast(bot, entry, victim, turn, 0))
                return true;

            if (turn.halted || turn.attempts == 0)
                break;
        }
    }

    // g. cooldowns for a fight that lasts
    if (book.has(SpellCategory::Offensive) && isStrongEnemy(bot, victim) && distance < 40.0f)
    {
        if (castFirst(bot, book.of(SpellCategory::Offensive), bot, turn, 0))
            return true;
    }

    // h. damage over time and debuffs that are not on the victim, not on one that is nearly dead
    if (victim.getHealthPct() >= NoDotsBelow)
    {
        if (castMissing(bot, book.of(SpellCategory::DamageOverTime), victim, turn, 4000, true))
            return true;

        if (isStrongEnemy(bot, victim) && castMissing(bot, book.of(SpellCategory::Debuff), victim, turn, 4000, true))
            return true;
    }

    // i. direct damage: while walking what needs no cast time, the best that is ready otherwise
    std::vector<BookSpell>& damage = book.of(SpellCategory::Damage);
    for (BookSpell& entry : damage)
    {
        if (turn.moving && entry.castTime != 0)
            continue;

        if (!isReady(bot, entry, turn) || !isInRange(entry, distance))
            continue;

        // a strike that waits for the next swing is not asked for again before that swing
        if (tryCast(bot, entry, victim, turn, entry.spell->isOnNextMeleeAttack() ? 2500 : 0))
            return true;

        if (turn.halted || turn.attempts == 0)
            return false;
    }

    // walking and nothing without a cast time: stand still for the best one
    if (turn.moving)
    {
        if (castFirst(bot, damage, victim, turn, 0))
            return true;

        if (turn.halted)
            return false;
    }

    // nothing else: a damage over time spell again, an area spell on one enemy
    if (victim.getHealthPct() >= NoDotsBelow && castFirst(bot, book.of(SpellCategory::DamageOverTime), victim, turn, 4000))
        return true;

    if (damage.empty() && state.enemyCount < 3)
    {
        for (BookSpell& entry : book.of(SpellCategory::AreaDamage))
        {
            if (!isReady(bot, entry, turn))
                continue;

            if (entry.aroundCaster ? distance > AroundCasterRange : !isInRange(entry, distance))
                continue;

            if (tryCast(bot, entry, victim, turn, 0))
                return true;

            if (turn.halted || turn.attempts == 0)
                break;
        }
    }

    return false;
}

UpkeepResult Bots::castUpkeep(Player& bot, BotState& state)
{
    SpellBook& book = state.book;
    if (book.level == 0 || bot.isCastingSpell())
        return UpkeepResult::Nothing;

    Turn turn = makeTurn(bot);
    turn.attempts = 2;
    // a buff is not worth stopping for, it is cast when the bot stands
    turn.mayStop = false;

    if (keepStance(bot, state, turn))
        return UpkeepResult::Cast;

    if (keepBuffs(bot, state, book.of(SpellCategory::SelfBuff), turn))
        return UpkeepResult::Cast;

    if (keepBuffs(bot, state, book.of(SpellCategory::GroupBuff), turn))
        return UpkeepResult::Cast;

    if (book.has(SpellCategory::PetSummon) && bot.getPet() == nullptr)
    {
        if (castFirst(bot, book.of(SpellCategory::PetSummon), bot, turn, 30000))
            return UpkeepResult::Cast;
    }

    // heals and a resurrection are worth it
    turn.mayStop = true;

    if (state.combatRole == CombatRole::Healer)
    {
        const HealResult healed = healParty(bot, state, turn, UpkeepHealBelow);
        turn.urgent = false;
        if (healed == HealResult::Cast)
            return UpkeepResult::Cast;
    }
    else if (const uint8_t healthPct = bot.getHealthPct(); healthPct < worldConfig.bots.healAtPercent)
    {
        if (healTarget(bot, book, bot, healthPct, turn))
            return UpkeepResult::Cast;
    }

    if (turn.halted)
        return UpkeepResult::Waiting;

    const bool givesBuffs = book.has(SpellCategory::GroupBuff);
    const bool resurrects = book.has(SpellCategory::Resurrect);
    if (!givesBuffs && !resurrects)
        return UpkeepResult::Nothing;

    for (const uint64_t guid : state.partyGuids)
    {
        Player* member = bot.getWorldMapPlayer(guid);
        if (member == nullptr || !member->IsInWorld() || bot.CalcDistance(member) > BuffRange)
            continue;

        if (!member->isAlive())
        {
            if (resurrects && castFirst(bot, book.of(SpellCategory::Resurrect), *member, turn, 15000))
                return UpkeepResult::Cast;
        }
        else if (givesBuffs)
        {
            turn.mayStop = false;
            for (BookSpell& entry : book.of(SpellCategory::GroupBuff))
            {
                // the cast on the bot itself reached the party
                if (entry.skip || entry.partyWide || (entry.tankOnly && state.combatRole != CombatRole::Tank))
                    continue;

                if (member->hasAurasWithId(entry.spell->getId()) || !isReady(bot, entry, turn))
                    continue;

                // the time of the last cast is kept for the buff on the bot itself, see keepBuffs()
                const uint32_t ownCastAt = entry.castAt;
                const bool ownCastOnce = entry.castOnce;
                if (tryCast(bot, entry, *member, turn, 3000))
                {
                    entry.castAt = ownCastAt;
                    entry.castOnce = ownCastOnce;
                    return UpkeepResult::Cast;
                }

                if (turn.attempts == 0)
                    break;
            }
            turn.mayStop = true;
        }

        if (turn.halted)
            return UpkeepResult::Waiting;

        if (turn.attempts == 0)
            break;
    }

    return UpkeepResult::Nothing;
}

UpkeepResult Bots::castGroupHeal(Player& bot, BotState& state)
{
    if (state.book.level == 0 || bot.isCastingSpell())
        return UpkeepResult::Nothing;

    Turn turn = makeTurn(bot);

    // out of a form of another role first: a heal cannot be cast in it
    if (bot.getShapeShiftForm() != FORM_NORMAL && keepStance(bot, state, turn))
        return UpkeepResult::Cast;

    // in a fight at the health the settings give, between two fights everybody is filled up
    const HealResult healed = healParty(bot, state, turn, bot.isInCombat() ? worldConfig.bots.healAtPercent : std::max(UpkeepHealBelow, worldConfig.bots.healAtPercent));
    if (healed == HealResult::Cast)
        return UpkeepResult::Cast;

    return turn.halted ? UpkeepResult::Waiting : UpkeepResult::Nothing;
}

bool Bots::hasResurrectorNear(Player& bot, BotState const& state)
{
    for (const uint64_t guid : state.partyGuids)
    {
        Player* member = bot.getWorldMapPlayer(guid);
        if (member == nullptr || !member->IsInWorld() || !member->isAlive() || bot.CalcDistance(member) > HealRange)
            continue;

        WorldSession* session = member->getSession();
        BotState const* memberState = session != nullptr ? session->getBotState() : nullptr;
        if (memberState != nullptr && memberState->book.has(SpellCategory::Resurrect))
            return true;
    }

    return false;
}
