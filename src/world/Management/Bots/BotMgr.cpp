/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotMgr.hpp"
#include "BotAuction.hpp"
#include "BotCombat.hpp"
#include "BotDungeonFinder.hpp"
#include "BotFood.hpp"
#include "BotGear.hpp"
#include "BotMemory.hpp"
#include "BotProfession.hpp"
#include "BotQuest.hpp"
#include "BotSocial.hpp"
#include "BotSurvival.hpp"
#include "BotTalents.hpp"
#include "BotTravel.hpp"
#include "BotWorld.hpp"

#include "Chat/ChatDefines.hpp"
#include "Logging/Logger.hpp"
#include "Management/Battleground/Battleground.hpp"
#include "Management/Battleground/BattlegroundDefines.hpp"
#include "Management/Battleground/BattlegroundMgr.hpp"
#include "Management/Group.h"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/Loot/Loot.hpp"
#include "Management/ObjectMgr.hpp"
#include "Map/Management/MapMgr.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/MovementDefines.h"
#include "Movement/MovementManager.h"
#include "Movement/PathGenerator.h"
#include "Movement/Spline/MoveSpline.h"
#include "Network/WorldPacket.hpp"
#include "Objects/DynamicObject.hpp"
#include "Objects/GameObject.h"
#include "Objects/GameObjectDefines.hpp"
#include "Objects/GameObjectProperties.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/AIInterface.h"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Creatures/Pet.h"
#include "Objects/Units/Creatures/CreatureDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/DatabaseDefinition.hpp"
#include "Server/Script/InstanceScript.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Spell/Definitions/AuraEffects.hpp"
#include "Spell/Definitions/PowerType.hpp"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/MySQLStructures.h"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Random.hpp"
#include "Utilities/Strings.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <random>

using namespace Bots;

namespace
{
    struct RaceClass
    {
        uint8_t race;
        uint8_t cls;
    };

    // combinations that exist in every client version, spread over all eight starting zones
    constexpr RaceClass Combos[] =
    {
        { RACE_HUMAN, WARRIOR },   { RACE_ORC, WARRIOR },     { RACE_DWARF, HUNTER },    { RACE_NIGHTELF, DRUID },
        { RACE_UNDEAD, MAGE },     { RACE_TAUREN, SHAMAN },   { RACE_GNOME, WARLOCK },   { RACE_TROLL, PRIEST },
        { RACE_HUMAN, MAGE },      { RACE_ORC, HUNTER },      { RACE_DWARF, PALADIN },   { RACE_NIGHTELF, HUNTER },
        { RACE_UNDEAD, WARLOCK },  { RACE_TAUREN, WARRIOR },  { RACE_GNOME, MAGE },      { RACE_TROLL, MAGE },
        { RACE_HUMAN, PRIEST },    { RACE_ORC, SHAMAN },      { RACE_DWARF, WARRIOR },   { RACE_NIGHTELF, PRIEST },
        { RACE_UNDEAD, PRIEST },   { RACE_TAUREN, DRUID },    { RACE_GNOME, ROGUE },     { RACE_TROLL, SHAMAN },
        { RACE_HUMAN, PALADIN },   { RACE_ORC, WARLOCK },     { RACE_DWARF, PRIEST },    { RACE_NIGHTELF, WARRIOR },
        { RACE_UNDEAD, ROGUE },    { RACE_TAUREN, HUNTER },   { RACE_GNOME, WARRIOR },   { RACE_TROLL, HUNTER },
        { RACE_HUMAN, WARLOCK },   { RACE_ORC, ROGUE },       { RACE_DWARF, ROGUE },     { RACE_NIGHTELF, ROGUE },
        { RACE_UNDEAD, WARRIOR },  { RACE_HUMAN, ROGUE },     { RACE_TROLL, WARRIOR },   { RACE_TROLL, ROGUE },
    };

    constexpr uint32_t ComboCount = static_cast<uint32_t>(sizeof(Combos) / sizeof(Combos[0]));

    constexpr float HomeRange = 50.0f;
    constexpr float LootReach = 4.5f;               // yards to a corpse

    constexpr uint32_t MoveIdChase = 0xB071;
    constexpr uint32_t MoveIdWander = 0xB072;
    constexpr uint32_t MoveIdTravel = 0xB073;

    constexpr uint32_t HearthDelay = 2000;        // ms after the cast in which the teleport has to come
    constexpr float HearthArrival = 200.0f;        // yards from its home within which a hearthstone has worked
    constexpr float ArriveHeight = 15.0f;          // yards above or below a place: another floor
    constexpr uint32_t MountDisplay = 2404;        // a brown horse
    constexpr uint32_t HearthstoneEntry = 6948;
    // better items a bot keeps in its backpack when it sells
    constexpr uint32_t MaxKeptUpgrades = 4;

    // a group in a dungeon
    constexpr uint32_t GroupLookTime = 1000;        // ms between two looks of the one who goes first at its group
    constexpr uint32_t GroupWaitLimit = 60000;      // ms it waits for a group that does not get ready
    constexpr uint32_t GroupFightLimit = 20000;     // ... and for a member that is in a fight the group does not see (what fights the group is fought, not waited for)
    constexpr uint32_t BehindWaitLimit = 8000;      // ... and for a member that is behind: one look back per pack, it is put next to the group if it does not come
    constexpr uint32_t InsideSummonAfter = 120000;  // ms a member is not in the dungeon of its party before it is called in
    constexpr float OnWayMargin = 8.0f;             // yards beyond its aggro range within which a pack stands in the way a group walks
    constexpr float WayAhead = 40.0f;               // yards of its way ahead that a group looks at for that
    constexpr uint32_t HealWaitLimit = 8000;        // ms a hurt member waits for the healer of its group before it eats
    constexpr float OnWayRange = 25.0f;             // yards beyond its aggro range within which a pack stands in the way of a group that goes for a boss
    constexpr uint32_t RouteDetourLimit = 90000;    // ms a group that walks may not come nearer to its place: the way goes around something
    constexpr uint32_t IncompleteLimit = 300000;    // ms after which a party that never gets complete goes out again
    constexpr float AheadRange = 150.0f;            // yards in which it looks for the next pack
    constexpr float RouteReach = 40.0f;             // yards around the bot in which a place of the way is done
    constexpr float RouteReachHeight = 12.0f;
    constexpr uint32_t RouteStallLimit = 20000;     // ms without coming nearer after which a place is left out
    constexpr uint32_t RaidMinMembers = 8;          // a raid group does not go on with fewer
    constexpr uint32_t AimFarEvery = 5000;          // ms between two questions whether a boss that is near in a straight line is near on the ground
    constexpr float RestedWipeRange = 30.0f;        // a pack this near to where the group wiped is begun rested
    constexpr float PatrolNearMargin = 15.0f;       // yards beyond its sight in which a creature that walks, off the way, is waited for
    constexpr uint32_t AimWalkLimit = 240000;       // ms a group walks toward one boss before it takes that for no way
    constexpr uint32_t AimWayEvery = 10000;         // ms of walking between two questions for the way that is left
    constexpr uint32_t AimAskEvery = 20000;         // ms between two questions for the ways to the bosses that had none
    constexpr size_t AimChoices = 8;                // bosses whose way is asked for when one is chosen
    constexpr uint8_t PullRepeatLimit = 3;          // a pull that ends without a fight this often is left out
    constexpr uint32_t TankFirstTime = 2000;        // ms the tank has a creature for itself
    constexpr uint8_t FleeToTankBelow = 35;         // health below which a member brings what hits it to the tank
    constexpr uint32_t BehindEvery = 3000;          // ms between two walks behind the victim
    constexpr float AheadHeight = 25.0f;            // ... and how far above or below
    constexpr size_t PullChoices = 5;               // nearest creatures whose company is counted
    constexpr float PatrolRange = 45.0f;            // yards in which a creature that walks is waited for
    constexpr uint32_t PatrolWaitLimit = 15000;     // ms
    constexpr float NearestBand = 15.0f;            // yards a pack may be further away than the nearest one and still be chosen
    constexpr float BigPack = 4.5f;                 // company of a pack that is too much for a group: more than four elites
    constexpr size_t PackChainLimit = 24;
    constexpr uint32_t MembersOutLimit = 150000;    // ms the leader waits for its party to come out before it resets the dungeon
    constexpr float PackRange = 12.0f;              // creatures this close to each other come together
    constexpr float PlaceTrouble = 60.0f;           // yards a place counts as further away where every fight of the groups before was lost
    constexpr float GroundSpotRange = 300.0f;       // a bot this near to the hunting ground it chose hunts there
    constexpr float PackPenalty = 6.0f;             // yards a pack counts as further away for each creature in it
    constexpr float GroupFightRange = 40.0f;        // yards in which a member helps against what fights the group
    constexpr uint32_t WalkLimit = 45000;           // ms on the way to one creature before another one is tried
    constexpr uint32_t PullLimit = 20000;           // ms a pull may take to reach its creature
    constexpr uint32_t StuckLimit = 180000;         // ms without a pull after which a party gives the dungeon up
    constexpr uint32_t ClearTime = 20000;           // ms with nothing left after which a party leaves
    constexpr uint32_t DungeonLootTime = 15000;     // ms in the dungeon after the last boss
    constexpr uint32_t GuideAwayLimit = 8000;       // ms after which a member follows the one who went out
    constexpr uint32_t GuideGoneLimit = 120000;     // ms a member waits for one who is not in the world
    constexpr uint32_t GuideWaitLimit = 300000;     // ms a member waits for the one who goes first to come in
    constexpr float FollowDistance = 8.0f;          // yards a member stays behind the one it follows
    constexpr float DeadNearRange = 60.0f;          // a dead bot looks this far for the living of its group
    constexpr uint32_t DeadInFightLimit = 180000;   // ms a dead bot waits for the end of the fight
    constexpr uint32_t WipeDelay = 3000;            // ms nobody is alive before the dead walk back in
    constexpr float WipeSpotRange = 80.0f;          // wipes this close to each other are wipes at the same place
    constexpr float GroundSearchRange = 30.0f;      // yards in which a bot looks for harmful areas on the ground
    constexpr uint32_t BackOffTime = 2500;          // ms a bot leaves a creature that turned to it to the tank
    constexpr uint32_t BackOffEvery = 10000;        // ... and not more often than this
    constexpr float HealerTankRange = 20.0f;        // yards a healer stays within its tank
    constexpr float HealerTankDistance = 12.0f;     // ... and how near it goes when it has to move
    constexpr float RangedTankRange = 20.0f;        // the same for who fights from a distance
    constexpr float RangedTankDistance = 12.0f;
    constexpr float AvoidRange = 60.0f;             // yards around a place the group leaves out
    constexpr float BossPlaceRange = 60.0f;         // yards from where a boss stands to where it may die
    constexpr uint32_t RestedPackSize = 4;                 // a pack of this many is begun rested, like a boss
    constexpr uint32_t SelfRiseEvery = 1800000;     // ms between two times a shaman comes back to life by itself
    constexpr uint32_t SelfRiseWait = 10000;        // ms the dead of a group wait for the one that comes back by itself
    constexpr uint32_t SelfRiseSpell = 20608;       // what a shaman knows that lets it
    constexpr uint32_t BossRestLimit = 45000;       // ms the group is waited for to be rested before a boss
    constexpr uint32_t ProgressLimit = 180000;      // ms without a pull and a step forward after which a group is stuck
    constexpr float DoorUseRange = 20.0f;           // yards in which a door or a lever in the way is used
    constexpr uint32_t DungeonPartyKeyBase = 2000000;   // keys of the dungeon parties that are put together by role

    constexpr uint32_t RaidPartyKeyBase = 3000000;      // ... and of the raid groups
    constexpr uint32_t WipeRestTime = 15000;        // ms a wiped group lies: what killed it goes home in that time
    constexpr float GatherRange = 60.0f;            // yards around the leader in which a member is at the door
    constexpr float FarBehind = 60.0f;              // yards behind the one it follows from which a member takes the long way, by road and on its mount
    constexpr float CatchUpNear = 25.0f;            // yards from its aim at which it looks where the other one is by now
    constexpr float CatchUpMoved = 60.0f;           // yards the other one has gone on until a way that was given up is tried again
    constexpr float PullMargin = 8.0f;              // yards before a creature sees the group at which it is pulled
    constexpr float RestMargin = 10.0f;             // yards outside of what a creature sees at which the group rests
    constexpr float CrumbStep = 15.0f;              // yards between two places a bot remembers of its way
    constexpr uint32_t RetreatLimit = 10000;        // ms a bot walks back for a place to rest
    constexpr float FleeChaseRange = 25.0f;         // yards from the tank up to which a creature that runs away is followed
    constexpr uint32_t BehindTankEvery = 3000;      // ms between two walks behind the tank
    constexpr uint32_t SummonAfter = 600000;        // ms a party waits at the door before it calls who is missing
    constexpr uint32_t SummonEvery = 60000;         // ... and between two calls
    constexpr uint32_t PullBackTime = 6000;         // ms a tank takes to bring a pack back to its group
    constexpr uint32_t RestPatience = 45000;        // ms of rest after which half of what was waited for is enough
    constexpr float PullBackReach = 35.0f;          // yards back on its way in which it looks for a place out of sight
    constexpr uint32_t StillFightingLimit = 15000;  // ms a fight without a creature to hit is still the same fight
    constexpr float BehindWaitRange = 40.0f;        // yards behind which a member is waited for: nearer it catches up during the pull
    constexpr uint32_t CensusEvery = 30000;         // ms between two looks of a bot at what it is counted as

    // what a bot is counted as in the counts of all bots (BotState::censusMask)
    constexpr uint16_t CensusPresent = 0x0001;
    constexpr uint16_t CensusNoFood = 0x0002;
    constexpr uint16_t CensusManaUser = 0x0004;
    constexpr uint16_t CensusNoDrink = 0x0008;
    constexpr uint16_t CensusDungeonTrip = 0x0010;  // a member of a dungeon group on its way to a vendor
    constexpr uint16_t CensusRaidTrip = 0x0020;
    constexpr uint16_t CensusDungeonLeader = 0x0040;    // the first of five bits of a leader of a dungeon group: forming,
                                                        // gathering at the door, hunting outside, on the way in, inside
    constexpr uint16_t CensusRaidLeader = 0x0800;       // the same five for a raid group

    constexpr float FoodAwayRange = 150.0f;         // yards from the door of its dungeon beyond which a member counts as away
    constexpr float FoodTripRange = 2500.0f;        // yards to a town that a bot of a group rides for food and drink
    constexpr float TownErrandRange = 2500.0f;      // yards to a town a bot goes to repair and to sell
    constexpr float FarErrandRange = 10000.0f;      // ... and one that is given nothing, and has to go to a town
    constexpr float ErrandWayFactor = 1.3f;         // a way is longer than the straight line
    constexpr uint32_t ErrandDangerLevels = 4;      // creatures that many levels above the bot make a way dangerous
    constexpr uint32_t FullBackpack = 12;           // used slots of the 16 from which on it wants to sell
    constexpr uint32_t HuntlessTime = 20000;        // ms without anything to hunt, then the bot goes to another hunting ground
    constexpr float ActivityYards = 20.0f;          // a bot on its way that came this much nearer has done something
    constexpr uint32_t FoodTripLimit = 300000;      // ms one way of that trip may take
    constexpr uint32_t FoodTripLook = 30000;        // ms between two looks of such a bot at what it carries
    constexpr float HealerFollowDistance = 14.0f;   // yards a healer stays behind the one it follows
    constexpr float BossFlankTurn = 1.9f;           // radians from behind the tank to where a boss does not hit what is in front of it

    // what a group in a dungeon spends its time with, for the statistics
    enum TimeKind : uint8_t
    {
        TimeFight,
        TimePull,
        TimeWalk,
        TimeRest,
        TimeWait,           // waits for a member that fights, or for a creature that walks by
        TimeOther,
        TimeWaitEating,     // waits for a member that eats or drinks
        TimeWaitDead,       // ... that is dead
        TimeWaitBehind,     // ... that is in the dungeon and not with the group
        TimeWaitAbsent,     // ... that is not in the dungeon
        TimeWalkRoute,      // walks to the next place of the dungeon (TimeWalk: to a pack it sees)
        TimeWaitPatrol,     // waits for a creature that walks by (TimeWait: for a member in a fight)
        TimeWalkBack,       // walks after a wipe, until its next fight: the way back from the entrance
        TimeWalkPlace,      // walks to a place that is not the one of a boss (TimeWalkRoute: to a boss)
        TimeRestWait,       // waits for a rested group before a boss or a big pack (TimeRest: eats itself)
        TimeKinds
    };

    // (for the log)
    constexpr const char* TimeNames[TimeKinds] = { "fights", "pulls", "walks to a pack", "eats", "waits for a member that fights", "does nothing", "waits for a member that rests",
        "waits for a dead member", "waits for a member behind", "waits for a member outside", "walks to a boss", "waits for a creature that walks by", "walks back after a wipe",
        "walks to a place", "waits for a rested group" };

    // With this class the group can still get its tanks and healers into its places. A class
    // that can do both fills what is missing, one member fills one role.
    bool fitsRoleParty(std::vector<uint8_t> const& classes, uint8_t added, uint32_t places, uint32_t tanksNeeded, uint32_t healersNeeded)
    {
        uint32_t tanks = 0;
        uint32_t healers = 0;
        uint32_t both = 0;
        const auto count = [&tanks, &healers, &both](uint8_t playerClass)
        {
            const bool tank = Bots::canTank(playerClass);
            const bool healer = Bots::canHeal(playerClass);
            if (tank && healer)
                ++both;
            else if (tank)
                ++tanks;
            else if (healer)
                ++healers;
        };

        count(added);
        for (const uint8_t playerClass : classes)
            count(playerClass);

        const uint32_t tanksShort = tanksNeeded > tanks + both ? tanksNeeded - tanks - both : 0;
        const uint32_t healersShort = healersNeeded > healers + both ? healersNeeded - healers - both : 0;
        const uint32_t able = tanks + healers + both;
        const uint32_t ableShort = tanksNeeded + healersNeeded > able ? tanksNeeded + healersNeeded - able : 0;
        const uint32_t missing = std::max(tanksShort + healersShort, ableShort);

        const size_t members = classes.size() + 1;
        return members <= places && places - members >= missing;
    }


    const char* const Phrases[] =
    {
        "anyone seen the quest giver around here?",
        "lfg, dps here",
        "how do i get to the flight master",
        "selling leather, whisper me",
        "is this mob bugged or is it me",
        "brb",
        "nice, new boots",
        "where does this drop?",
        "need one more for the elite quest",
        "anyone else lagging?",
        "ty",
        "gz!",
        "wts some greens, cheap",
        "which way to the inn",
    };

    Bots::BotWorld s_world;
    Bots::BotTravel s_travel;

    // "Botaaaab": letters only, one name per index
    std::string botName(uint32_t index)
    {
        std::string name = "Bot";
        char letters[5];
        for (int i = 4; i >= 0; --i)
        {
            letters[i] = static_cast<char>('a' + index % 26);
            index /= 26;
        }
        name.append(letters, 5);
        return name;
    }

    bool fightsFromRange(Player const& bot)
    {
        switch (bot.getClass())
        {
            case MAGE:
            case PRIEST:
            case WARLOCK:
            case SHAMAN:
            case DRUID:
                return true;
            default:
                return false;
        }
    }

    void countDown(uint32_t& timer, uint32_t diff)
    {
        timer = timer > diff ? timer - diff : 0;
    }

    float distance2d(LocationVector const& left, LocationVector const& right)
    {
        const float dx = left.x - right.x;
        const float dy = left.y - right.y;
        return std::sqrt(dx * dx + dy * dy);
    }

    bool containsGuid(std::vector<uint64_t> const& guids, uint64_t guid)
    {
        return std::find(guids.begin(), guids.end(), guid) != guids.end();
    }

    bool onContinent(Player& bot)
    {
        WorldMap* map = bot.getWorldMap();
        return map != nullptr && map->getBaseMap() != nullptr && map->getBaseMap()->isWorldMap();
    }

    // The leader is on a trip of its own, to a vendor: its party does not ride along. Only
    // read, and only of a leader on the map of the bot, which the same thread updates.
    bool isOnErrand(Player& leader)
    {
        WorldSession* session = leader.getSession();
        BotState const* leaderState = session != nullptr ? session->getBotState() : nullptr;
        return leaderState != nullptr && leaderState->food.tripStage != 0;
    }

    // The one who goes first waits for a rested group, before a boss or a big pack. Only read,
    // and only of a guide on the map of the bot, which the same thread updates.
    bool waitsForRested(Player& guide)
    {
        WorldSession* session = guide.getSession();
        BotState const* guideState = session != nullptr ? session->getBotState() : nullptr;
        return guideState != nullptr && guideState->restedPull;
    }

    // This member comes back to life by itself where it lies, as a shaman can now and then.
    // (read as above)
    bool canRiseItself(Player& player)
    {
        if (player.getClass() != SHAMAN || !player.hasSpell(SelfRiseSpell))
            return false;

        WorldSession* session = player.getSession();
        BotState const* own = session != nullptr ? session->getBotState() : nullptr;
        return own != nullptr && (own->selfRiseAt == 0 || Util::getMSTime() - own->selfRiseAt >= SelfRiseEvery);
    }

    // The creature fights the group of the bot: one of its members, or the pet of one.
    bool fightsGroup(Player& bot, BotState const& state, Creature& creature)
    {
        const uint64_t targetGuid = creature.getTargetGuid();
        if (targetGuid == 0)
            return false;

        if (targetGuid == bot.getGuid() || containsGuid(state.partyGuids, targetGuid))
            return true;

        Unit* target = bot.getWorldMapUnit(targetGuid);
        if (target == nullptr || !target->isPet())
            return false;

        Player const* owner = target->getPlayerOwner();
        return owner != nullptr && (owner == &bot || containsGuid(state.partyGuids, owner->getGuid()));
    }

    // how far a point is from the way between two others, on the ground
    float distanceToWay(LocationVector const& point, LocationVector const& from, LocationVector const& to)
    {
        const float wayX = to.x - from.x;
        const float wayY = to.y - from.y;
        const float lengthSq = wayX * wayX + wayY * wayY;

        float part = 0.0f;
        if (lengthSq > 0.01f)
            part = std::clamp(((point.x - from.x) * wayX + (point.y - from.y) * wayY) / lengthSq, 0.0f, 1.0f);

        const float dx = point.x - (from.x + wayX * part);
        const float dy = point.y - (from.y + wayY * part);
        return std::sqrt(dx * dx + dy * dy);
    }

    // The way on the ground from the bot to this place, in yards. `isWhole`: it gets there;
    // else the way ends before it, and what is left is counted twice in a straight line.
    // `isNone`: there is none at all. One question to the path finder, not asked at every look.
    float wayLength(Player& bot, Bots::RoutePoint const& point, bool& isWhole, bool& isNone)
    {
        PathGenerator path(&bot);
        path.calculatePath(point.x, point.y, point.z);

        const uint32_t type = static_cast<uint32_t>(path.getPathType());
        isNone = (type & PATHFIND_NOPATH) != 0;
        isWhole = !isNone && (type & (PATHFIND_INCOMPLETE | PATHFIND_SHORT)) == 0;

        const auto& points = path.getPath();
        float length = 0.0f;
        for (size_t i = 1; i < points.size(); ++i)
        {
            const float dx = points[i].x - points[i - 1].x;
            const float dy = points[i].y - points[i - 1].y;
            const float dz = points[i].z - points[i - 1].z;
            length += std::sqrt(dx * dx + dy * dy + dz * dz);
        }

        if (!isWhole && !points.empty())
        {
            const float dx = point.x - points.back().x;
            const float dy = point.y - points.back().y;
            length += 2.0f * std::sqrt(dx * dx + dy * dy);
        }

        return length;
    }

    // The healer of its group stands near and has mana to spare: a hurt member is healed
    // faster than it eats.
    bool hasHealerWithMana(Player& bot, BotState const& state)
    {
        for (const uint64_t guid : state.healerGuids)
        {
            Player* healer = bot.getWorldMapPlayer(guid);
            if (healer != nullptr && healer->IsInWorld() && healer->isAlive() && healer->getStandState() == STANDSTATE_STAND
                && healer->getPowerPct(POWER_TYPE_MANA) >= 60 && bot.CalcDistance(healer) < 40.0f)
                return true;
        }

        return false;
    }

    // The yards from which this creature attacks the bot when it sees it, by the rule of the
    // core. 0: it does not attack on its own.
    float aggroRangeOf(Creature& creature, Player& bot)
    {
        if (!creature.isHostileTo(&bot))
            return 0.0f;

        return creature.getAIInterface()->calcAggroRange(&bot);
    }

    // The direction that is behind a member for the others: away from what it fights, without
    // a fight against the way it looks.
    void backOf(Player& bot, Player& anchor, float& dirX, float& dirY)
    {
        dirX = -std::cos(anchor.GetOrientation());
        dirY = -std::sin(anchor.GetOrientation());

        if (!anchor.isInCombat() || anchor.getTargetGuid() == 0)
            return;

        Unit* enemy = bot.getWorldMapUnit(anchor.getTargetGuid());
        if (enemy == nullptr || !enemy->isAlive())
            return;

        const float awayX = anchor.GetPositionX() - enemy->GetPositionX();
        const float awayY = anchor.GetPositionY() - enemy->GetPositionY();
        const float length = std::sqrt(awayX * awayX + awayY * awayY);
        if (length < 0.5f)
            return;

        dirX = awayX / length;
        dirY = awayY / length;

        // A boss hits what stands in front of it, and behind the tank is in front of the
        // boss: to its side there, the bots to both sides.
        if (Bots::isBoss(*enemy))
        {
            const float turn = (bot.getGuidLow() & 1) != 0 ? BossFlankTurn : -BossFlankTurn;
            const float turnedX = dirX * std::cos(turn) - dirY * std::sin(turn);
            const float turnedY = dirX * std::sin(turn) + dirY * std::cos(turn);
            dirX = turnedX;
            dirY = turnedY;
        }
    }

    // The bot stands beside or in front of that member, where the next pack sees it first.
    bool isAheadOf(Player& bot, Player& anchor)
    {
        float dirX = 0.0f;
        float dirY = 0.0f;
        backOf(bot, anchor, dirX, dirY);

        const float ownX = bot.GetPositionX() - anchor.GetPositionX();
        const float ownY = bot.GetPositionY() - anchor.GetPositionY();
        const float length = std::sqrt(ownX * ownX + ownY * ownY);

        // (next to it is as good as behind it; behind is a wide cone, not a line)
        return length > 4.0f && dirX * ownX + dirY * ownY < 0.5f * length;
    }

    /// A member that found no way to its group: the others go on without it, but not without
    /// their healer. Read only, of a member on the map of the one who asks.
    bool isGivenUp(Player& member, bool isHealer)
    {
        BotState const* memberState = member.getSession() != nullptr ? member.getSession()->getBotState() : nullptr;
        return !isHealer && memberState != nullptr && memberState->isLeftBehind;
    }

    // ... and walks behind it, the bots next to each other and not on one spot.
    void moveBehind(Player& bot, BotState& state, Player& anchor, float distance)
    {
        const bool mayOrder = state.moveTimer == 0;
        if (mayOrder)
            state.moveTimer = 1000;

        float dirX = 0.0f;
        float dirY = 0.0f;
        backOf(bot, anchor, dirX, dirY);

        const float turn = (static_cast<float>(bot.getGuidLow() % 5) - 2.0f) * 0.3f;
        const float turnedX = dirX * std::cos(turn) - dirY * std::sin(turn);
        const float turnedY = dirX * std::sin(turn) + dirY * std::cos(turn);

        const LocationVector place(anchor.GetPositionX() + turnedX * distance, anchor.GetPositionY() + turnedY * distance, anchor.GetPositionZ(), 0.0f);
        const LocationVector there = anchor.GetPosition();
        sBotWalk.approach(bot, state.shortWalk, anchor.getGuid(), place, MoveIdChase, mayOrder, &there);
    }
}

namespace
{
    /// One of three dungeons for a new party: the one the groups before it did best in, see
    /// BotMemory.hpp. `first` when the memory knows nothing that tells them apart.
    DungeonSpot const* preferDungeon(DungeonSpot const& first, uint32_t seed)
    {
        std::mt19937 rng(seed * 69069u + 5u);
        const std::array<DungeonSpot const*, 3> spots = { &first, s_world.pickDungeon(rng), s_world.pickDungeon(rng) };

        std::array<float, 3> scores{};
        for (size_t i = 0; i < spots.size(); ++i)
            scores[i] = spots[i] != nullptr ? sBotMemory.dungeonScore(spots[i]->mapId, 0) : -1.0f;

        const size_t chosen = sBotMemory.choose(scores);
        return chosen < spots.size() && spots[chosen] != nullptr ? spots[chosen] : &first;
    }

    /// One of up to three places near the bot: the one where bots of its level kill most and
    /// die least, see BotMemory.hpp. The first one when the memory knows nothing of them.
    GrindSpot const* preferGround(Player& bot, uint32_t teamBit, std::mt19937& rng)
    {
        GrindSpot const* first = s_world.pickGrindNear(bot.GetMapId(), bot.GetPosition(), bot.getLevel(), teamBit, rng);
        // it has outgrown everything around it: further on
        if (first == nullptr)
            return s_world.nearestGrind(bot.GetMapId(), bot.GetPosition(), bot.getLevel(), teamBit);

        if (!sBotMemory.isEnabled())
            return first;

        const std::array<GrindSpot const*, 3> spots =
        {
            first,
            s_world.pickGrindNear(bot.GetMapId(), bot.GetPosition(), bot.getLevel(), teamBit, rng),
            s_world.pickGrindNear(bot.GetMapId(), bot.GetPosition(), bot.getLevel(), teamBit, rng)
        };

        const uint8_t band = Bots::BotMemory::levelBand(bot.getLevel());
        std::array<float, 3> scores{};
        for (size_t i = 0; i < spots.size(); ++i)
            scores[i] = spots[i] != nullptr ? sBotMemory.groundScore(Bots::BotMemory::groundKey(spots[i]->mapId, spots[i]->pos.x, spots[i]->pos.y), band) : -1.0f;

        const size_t chosen = sBotMemory.choose(scores);
        return chosen < spots.size() && spots[chosen] != nullptr ? spots[chosen] : first;
    }

    /// the hunting ground of a bot that hunts alone, as the memory knows it
    uint32_t groundKeyOf(Player& bot, BotState const& state)
    {
        const bool isAtSpot = state.hasGroundSpot && distance2d(state.home, state.groundSpot) < GroundSpotRange;
        const LocationVector& at = isAtSpot ? state.groundSpot : state.home;
        return Bots::BotMemory::groundKey(bot.GetMapId(), at.x, at.y);
    }
}

BotMgr& BotMgr::getInstance()
{
    static BotMgr mInstance;
    return mInstance;
}

//////////////////////////////////////////////////////////////////////////////////////////
// World thread: characters, sessions, logins

void BotMgr::initialize(uint32_t autoSpawn)
{
    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        if (m_initialized)
            return;

        m_initialized = true;
        m_realistic = worldConfig.bots.realistic;
        m_sessionMinutes = worldConfig.bots.sessionMinutes;
        m_levelCap = worldConfig.player.playerLevelCap != 0 ? worldConfig.player.playerLevelCap : 80;
        if (worldConfig.bots.maxLevel != 0)
            m_levelCap = std::min(m_levelCap, worldConfig.bots.maxLevel);
        setClassPlay(worldConfig.bots.classPlay);

        // a bot that was online when the server stopped would be refused at its next login
        CharacterDatabase.waitExecute("UPDATE characters SET online = 0 WHERE acct >= %u", BotAccountBase);

        if (auto result = CharacterDatabase.query("SELECT guid, acct, mapId, positionX, positionY, level FROM characters WHERE acct >= %u ORDER BY acct", BotAccountBase))
        {
            do
            {
                const auto* fields = result->fetch();
                const uint32_t guidLow = fields[0].asUint32();
                const uint32_t accountId = fields[1].asUint32();

                const uint32_t index = accountId - BotAccountBase;
                if (index >= worldConfig.bots.maxBots)
                    continue;

                if (m_records.size() <= index)
                    m_records.resize(index + 1);

                // one character per bot account
                if (m_records[index].guidLow == 0)
                {
                    Record& record = m_records[index];
                    record.accountId = accountId;
                    record.guidLow = guidLow;
                    record.savedKnown = true;
                    record.savedMap = fields[2].asUint32();
                    record.savedX = fields[3].asFloat();
                    record.savedY = fields[4].asFloat();
                    record.savedLevel = fields[5].asUint32();
                }
            } while (result->nextRow());
        }

        for (uint32_t i = 0; i < m_records.size(); ++i)
            m_records[i].accountId = BotAccountBase + i;

        uint32_t known = 0;
        for (const Record& record : m_records)
            known += record.guidLow != 0 ? 1 : 0;

        if (known != 0 || autoSpawn != 0)
            sLogger.info("TestBots : {} bot characters in the database, {} are started now ({} mode)", known, autoSpawn, m_realistic ? "realistic" : "simple");

        m_logging = autoSpawn != 0;
    }

    if (autoSpawn != 0)
        requestBots(autoSpawn);
}

void BotMgr::requestBots(uint32_t count)
{
    m_logging = true;
    m_requested += std::min(count, worldConfig.bots.maxBots);
}

uint32_t BotMgr::addBots(uint32_t count)
{
    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    if (m_stopped || !m_initialized)
        return 0;

    // what the bots have learned: read when the first bots are asked for (once, see start())
    {
        Bots::MemorySettings memory;
        memory.enabled = worldConfig.bots.memoryEnabled && m_realistic;
        memory.learnRate = worldConfig.bots.memoryLearnRate;
        memory.explorePercent = worldConfig.bots.memoryExplorePercent;
        memory.saveMinutes = worldConfig.bots.memorySaveMinutes;
        memory.reset = worldConfig.bots.memoryReset;
        sBotMemory.start(memory);
    }

    if (m_realistic && !s_world.isReady())
    {
        s_world.build(m_levelCap);
        if (!s_world.isReady())
            m_realistic = false;
        else if (worldConfig.bots.publicTransport)
            s_travel.build(s_world);

        if (s_world.isReady() && worldConfig.bots.roads)
            sBotWalk.build();

        if (s_world.isReady())
            sBotAuction.build(s_world);

        if (s_world.isReady() && worldConfig.bots.professionsEnabled)
            sBotProfession.build();

        // what the bots eat and drink
        if (s_world.isReady())
        {
            sBotFood.build();
            sBotSurvival.build();
            sBotUpkeep.build();
            sBotTraining.build(s_world);
            sBotBattle.build();
            s_world.keepFoodVendors([](uint32_t entry, uint32_t& foodLevel, uint32_t& drinkLevel) { return sBotFood.isSoldBy(entry, foodLevel, drinkLevel); });
        }

        // which quests a bot can do; the lists of all spawns were only kept for this
        if (s_world.isReady())
            sBotQuest.build(s_world, m_levelCap);

        s_world.releaseSpawnLists();
    }

    uint32_t started = 0;
    uint32_t delay = 500;

    const auto startOne = [this, &started, &delay](Record& record)
    {
        // the session of the last run of this bot may still be logging out
        if (sWorld.getSessionByAccountId(record.accountId) != nullptr)
            return;

        record.wanted = true;
        record.loginDelay = delay;
        record.loginWait = 0;
        record.loginRequested = false;
        record.restartIn = 0;
        startSession(record);

        delay += 20;
        ++started;
    };

    for (Record& record : m_records)
    {
        if (started >= count)
            break;

        if (!record.wanted && record.guidLow != 0)
            startOne(record);
    }

    // not enough characters: new ones. Their rows are written by the database threads, so the
    // login waits a few seconds.
    for (uint32_t index = 0; index < worldConfig.bots.maxBots && started < count; ++index)
    {
        if (index >= m_records.size())
        {
            m_records.resize(index + 1);
            m_records[index].accountId = BotAccountBase + index;
        }

        Record& record = m_records[index];
        if (record.wanted || record.guidLow != 0)
            continue;

        if (sWorld.getSessionByAccountId(record.accountId) != nullptr)
            continue;

        const uint32_t before = started;
        startOne(record);
        if (started == before)
            continue;

        WorldSession* session = nullptr;
        {
            std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
            session = record.session;
        }

        // the session is new and belongs to this thread until its character is in the world
        if (session == nullptr || !createCharacter(record, index, session))
        {
            std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
            if (record.session != nullptr)
                record.session->SetLogoutTimer(1);
            record.session = nullptr;
            record.wanted = false;
            --started;
            continue;
        }

        record.loginDelay += 5000;
    }

    return started;
}

void BotMgr::startSession(Record& record)
{
    const uint32_t index = record.accountId - BotAccountBase;

    auto session = std::make_unique<WorldSession>(record.accountId, "TESTBOT" + std::to_string(index), nullptr);
    WorldSession* raw = session.get();

    raw->setBotState(std::make_unique<BotState>());
    raw->SetAccountFlags(0);
    raw->LoadSecurity("0");
    raw->m_lastPing = static_cast<uint32_t>(UNIXTIME);
    for (uint8_t i = 0; i < 8; ++i)
        raw->SetAccountData(i, nullptr, true, 0);

    {
        std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
        record.session = raw;
    }

    record.countedLogin = false;

    sWorld.addGlobalSession(raw);
    sWorld.addSession(std::move(session));
}

bool BotMgr::createCharacter(Record& record, uint32_t index, WorldSession* session)
{
    std::string name = botName(index);
    if (sObjectMgr.getCachedCharacterInfoByName(name) != nullptr)
    {
        sLogger.failure("TestBots : the name {} is taken by a character that is not a bot", name);
        return false;
    }

    // the next combination when this client version does not have the first one
    for (uint32_t attempt = 0; attempt < ComboCount; ++attempt)
    {
        const RaceClass combo = Combos[(index + attempt) % ComboCount];

        Player* newPlayer = sObjectMgr.createPlayer(combo.cls);
        if (newPlayer == nullptr)
            continue;

        CharCreate create{};
        create.name = name;
        create._race = combo.race;
        create._class = combo.cls;
        create.gender = static_cast<uint8_t>(index % 2);

        newPlayer->setSession(session);
        if (!newPlayer->create(create))
        {
            newPlayer->m_isReadyToBeRemoved = true;
            delete newPlayer;
            continue;
        }

        newPlayer->unsetBanned();
        newPlayer->refreshCustomizationsFromLook();
        newPlayer->saveToDB(true);

        auto playerInfo = std::make_unique<CachedCharacterInfo>();
        playerInfo->guid = newPlayer->getGuidLow();
        playerInfo->name = newPlayer->getName();
        playerInfo->cl = newPlayer->getClass();
        playerInfo->race = newPlayer->getRace();
        playerInfo->gender = newPlayer->getGender();
        playerInfo->acct = record.accountId;
        playerInfo->m_Group = nullptr;
        playerInfo->subGroup = 0;
        playerInfo->team = newPlayer->getTeam();
        playerInfo->m_guild = 0;
        playerInfo->guildRank = GUILD_RANK_NONE;
        playerInfo->lastOnline = UNIXTIME;
        sObjectMgr.addCachedCharacterInfo(std::move(playerInfo));

        record.guidLow = newPlayer->getGuidLow();
        record.created = true;
        record.savedKnown = true;
        record.savedMap = newPlayer->GetMapId();
        record.savedX = newPlayer->GetPositionX();
        record.savedY = newPlayer->GetPositionY();
        record.savedLevel = newPlayer->getLevel();

        newPlayer->m_isReadyToBeRemoved = true;
        delete newPlayer;
        return true;
    }

    sLogger.failure("TestBots : no race and class of the bot list can be created on this realm");
    return false;
}

bool BotMgr::joinRoleParty(Record& record, DungeonSpot const& spot, bool raid, uint8_t playerClass)
{
    Plan& plan = record.plan;

    // a dungeon party: a tank, a healer and three more. A raid group: two and two of ten.
    const uint32_t places = raid ? std::max<uint32_t>(worldConfig.bots.raidSize, 1) : 5;
    const uint32_t tanksNeeded = raid && places >= 8 ? 2 : 1;
    const uint32_t healersNeeded = raid && places >= 8 ? 2 : 1;

    std::lock_guard<std::mutex> partyGuard(m_partyMutex);

    Party* own = nullptr;
    uint32_t ownKey = 0;
    bool isMember = false;
    for (auto& [key, party] : m_parties)
    {
        if (party.dungeon != nullptr && party.raid == raid && std::find(party.members.begin(), party.members.end(), record.guidLow) != party.members.end())
        {
            own = &party;
            ownKey = key;
            isMember = true;
            break;
        }
    }

    if (own == nullptr)
    {
        for (auto& [key, party] : m_parties)
        {
            if (party.dungeon != nullptr && party.raid == raid && party.teamBit == plan.teamBit && party.members.size() < places
                && fitsRoleParty(party.classes, playerClass, places, tanksNeeded, healersNeeded))
            {
                own = &party;
                ownKey = key;
                break;
            }
        }
    }

    uint32_t& parties = raid ? m_raidParties : m_dungeonParties;
    if (own == nullptr && parties < (raid ? worldConfig.bots.maxRaidParties : worldConfig.bots.maxDungeonParties))
    {
        ownKey = raid ? RaidPartyKeyBase + m_nextRaidParty++ : DungeonPartyKeyBase + m_nextDungeonParty++;
        own = &m_parties[ownKey];
        own->dungeon = &spot;
        own->raid = raid;
        own->teamBit = plan.teamBit;
        own->leaderGuid = record.guidLow;
        ++parties;
    }

    if (own == nullptr)
        return false;

    if (!isMember)
    {
        own->members.push_back(record.guidLow);
        own->classes.push_back(playerClass);
    }

    plan.partyKey = ownKey;
    plan.leaderGuid = own->leaderGuid;
    plan.role = raid ? Role::Raid : Role::Dungeon;
    plan.level = own->dungeon->level;
    plan.homeMap = own->dungeon->outsideMapId;
    plan.home = own->dungeon->outside;
    plan.dungeonMap = own->dungeon->mapId;
    plan.dungeonEntrance = own->dungeon->entrance;
    plan.hasDungeonDoor = own->dungeon->hasDoor;
    plan.dungeonDoor = own->dungeon->door;
    return true;
}

void BotMgr::makePlan(Record& record, uint32_t index)
{
    record.planned = true;
    record.plan = Plan{};

    CachedCharacterInfo const* info = sObjectMgr.getCachedCharacterInfo(record.guidLow);
    if (!m_realistic || info == nullptr)
        return;

    Plan& plan = record.plan;
    plan.teamBit = info->team == TEAM_ALLIANCE ? TeamBitAlliance : TeamBitHorde;

    // It earns everything: it goes on where it is, with the level it has.
    if (worldConfig.bots.earnedProgress)
    {
        plan.role = Role::Solo;
        plan.level = std::max<uint32_t>(record.savedLevel, 1);
        plan.homeMap = record.savedMap;
        plan.home = LocationVector(record.savedX, record.savedY, 0.0f, 0.0f);
        return;
    }

    // Bots.OnlyMaps: the continent of this bot, by turns
    const auto& onlyMaps = worldConfig.bots.onlyMaps;
    const int32_t wantMap = onlyMaps.empty() ? -1 : static_cast<int32_t>(onlyMaps[index % onlyMaps.size()]);
    const uint32_t team = info->team == TEAM_ALLIANCE ? 0 : 1;

    // twenty bots in a row can be the two raid groups (one per side) of a raid
    {
        const uint32_t raidBlock = index / 20;
        std::mt19937 raidRng(raidBlock * 97531u + 7u);
        DungeonSpot const* raid = raidRng() % 100 < worldConfig.bots.raidPercent ? s_world.pickRaid(raidRng) : nullptr;
        // class play: a raid group is put together by role like a dungeon party, see below
        if (raid != nullptr && worldConfig.bots.classPlay)
        {
            if (joinRoleParty(record, *raid, true, info->cl))
                return;
        }
        else if (raid != nullptr)
        {
            const uint32_t partyKey = 1000000 + raidBlock * 2 + team;

            std::lock_guard<std::mutex> partyGuard(m_partyMutex);
            Party& party = m_parties[partyKey];

            const bool isMember = std::find(party.members.begin(), party.members.end(), record.guidLow) != party.members.end();
            if (isMember || (party.members.size() < worldConfig.bots.raidSize && (!party.members.empty() || m_raidParties < worldConfig.bots.maxRaidParties)))
            {
                if (!isMember)
                {
                    if (party.members.empty())
                    {
                        party.leaderGuid = record.guidLow;
                        ++m_raidParties;
                    }

                    party.members.push_back(record.guidLow);
                }

                plan.role = Role::Raid;
                plan.partyKey = partyKey;
                plan.leaderGuid = party.leaderGuid;
                plan.level = raid->level;
                plan.homeMap = raid->outsideMapId;
                plan.home = raid->outside;
                plan.dungeonMap = raid->mapId;
                plan.dungeonEntrance = raid->entrance;
                plan.hasDungeonDoor = raid->hasDoor;
                plan.dungeonDoor = raid->door;
                return;
            }
        }
    }

    // ten bots in a row share a fate: a dungeon party, a hunting party, or each on its own
    const uint32_t block = index / 10;
    std::mt19937 blockRng(block * 2654435761u + 17u);
    const uint32_t blockRoll = blockRng() % 100;

    if (blockRoll < worldConfig.bots.dungeonPercent + worldConfig.bots.partyPercent)
    {
        const bool dungeonBlock = blockRoll < worldConfig.bots.dungeonPercent;
        DungeonSpot const* dungeon = dungeonBlock ? s_world.pickDungeon(blockRng) : nullptr;

        std::mt19937 teamRng(block * 40503u + team * 7919u + 3u);
        GrindSpot const* ground = dungeon == nullptr ? s_world.pickGrind(plan.teamBit, teamRng, onlyMaps.empty() ? -1 : static_cast<int32_t>(onlyMaps[block % onlyMaps.size()])) : nullptr;

        // Class play: a dungeon party is put together by role, from the bots of all blocks
        // that go to a dungeon. A bot joins a party of its side that has a place for its
        // class and goes where that party goes. A block alone has about five bots of a side,
        // of any class: too few for a tank, a healer and three more.
        // (a new one of these parties goes where the groups before it did best, see preferDungeon())
        if (dungeon != nullptr && worldConfig.bots.classPlay && joinRoleParty(record, *preferDungeon(*dungeon, block), false, info->cl))
            return;

        const uint32_t partyKey = block * 2 + team + 1;

        std::lock_guard<std::mutex> partyGuard(m_partyMutex);
        Party& party = m_parties[partyKey];

        const bool isMember = std::find(party.members.begin(), party.members.end(), record.guidLow) != party.members.end();
        const bool newDungeonParty = dungeon != nullptr && party.members.empty();

        if ((isMember || party.members.size() < 5) && (dungeon != nullptr || ground != nullptr) && !(newDungeonParty && m_dungeonParties >= worldConfig.bots.maxDungeonParties))
        {
            if (!isMember)
            {
                if (party.members.empty())
                {
                    party.leaderGuid = record.guidLow;
                    if (dungeon != nullptr)
                        ++m_dungeonParties;
                }

                party.members.push_back(record.guidLow);
            }

            plan.partyKey = partyKey;
            plan.leaderGuid = party.leaderGuid;

            if (dungeon != nullptr)
            {
                plan.role = Role::Dungeon;
                plan.level = dungeon->level;
                plan.homeMap = dungeon->outsideMapId;
                plan.home = dungeon->outside;
                plan.dungeonMap = dungeon->mapId;
                plan.dungeonEntrance = dungeon->entrance;
                plan.hasDungeonDoor = dungeon->hasDoor;
                plan.dungeonDoor = dungeon->door;
            }
            else
            {
                plan.role = Role::Party;
                plan.level = std::min(ground->level + 2, m_levelCap);
                plan.homeMap = ground->mapId;
                plan.home = ground->pos;
            }

            return;
        }
    }

    std::mt19937 rng(index * 2246822519u + 101u);

    // waits in a city for a battleground. Two level brackets, so that the queues fill.
    if (onlyMaps.empty() && rng() % 100 < worldConfig.bots.pvpPercent)
    {
        if (TownSpot const* city = s_world.pickCity(plan.teamBit, rng, wantMap); city != nullptr && !city->points.empty())
        {
            plan.role = Role::Pvp;
            plan.level = rng() % 2 == 0 ? m_levelCap : std::min<uint32_t>(m_levelCap, 75);
            plan.homeMap = city->mapId;
            plan.home = city->points[rng() % city->points.size()];
            plan.cityPoints = city->points;
            return;
        }
    }

    if (rng() % 100 < worldConfig.bots.cityPercent)
    {
        if (TownSpot const* city = s_world.pickCity(plan.teamBit, rng, wantMap); city != nullptr && !city->points.empty())
        {
            plan.role = Role::City;
            // half of the people in a city are at the top level
            plan.level = rng() % 2 == 0 ? m_levelCap : 10 + rng() % (m_levelCap > 10 ? m_levelCap - 9 : 1);
            plan.homeMap = city->mapId;
            plan.home = city->points[rng() % city->points.size()];
            plan.cityPoints = city->points;
            return;
        }
    }

    if (GrindSpot const* ground = s_world.pickGrind(plan.teamBit, rng, wantMap))
    {
        plan.role = Role::Solo;
        plan.level = std::min(ground->level + 2, m_levelCap);
        plan.homeMap = ground->mapId;
        plan.home = ground->pos;
    }
}

void BotMgr::placeCharacter(Record& record)
{
    record.placed = true;

    if (record.plan.role == Role::Simple || worldConfig.bots.earnedProgress)
        return;

    Plan const& plan = record.plan;

    if (record.savedKnown && record.savedMap == plan.homeMap)
    {
        const float dx = record.savedX - plan.home.x;
        const float dy = record.savedY - plan.home.y;
        if (dx * dx + dy * dy < 700.0f * 700.0f)
            return;
    }

    // A character that was played before logs in where it stood and travels to its place like
    // a player: by flight master, boat or zeppelin. A new one is put there, and so is one that
    // was saved in an instance. With Bots.OnlyMaps no bot ever is on another continent.
    //
    // A character whose level the plan changes by more than a few levels starts a new life (the
    // settings were changed): where it stood fits its old level, not the new one, and a
    // character of level 8 does not get out of Northrend alive. It is put to its place.
    const bool sameLife = record.savedLevel + 5 >= plan.level && plan.level + 5 >= record.savedLevel;
    if (worldConfig.bots.publicTransport && !record.created && record.savedKnown && sameLife)
    {
        const bool onContinentMap = record.savedMap == 0 || record.savedMap == 1 || record.savedMap == 530 || record.savedMap == 571;
        if (onContinentMap && (record.savedMap == plan.homeMap || worldConfig.bots.onlyMaps.empty()))
            return;
    }

    // The character is offline: it logs in where its row says. A login also puts it into a
    // layer, which a teleport after the login would not do.
    CharacterDatabase.waitExecute("UPDATE characters SET mapId = %u, positionX = %f, positionY = %f, positionZ = %f, instance_id = 0 WHERE guid = %u AND online = 0",
        plan.homeMap, plan.home.x, plan.home.y, plan.home.z + 0.5f, record.guidLow);
}

uint32_t BotMgr::sessionLength(Record const& record) const
{
    // a party stays together
    if (m_sessionMinutes == 0 || (record.plan.role != Role::Solo && record.plan.role != Role::City))
        return 0;

    const uint32_t base = m_sessionMinutes * 60000u;
    return base / 2 + Util::getRandomUInt(base);
}

uint32_t BotMgr::removeBots(uint32_t count)
{
    std::lock_guard<std::recursive_mutex> guard(m_mutex);

    uint32_t removed = 0;
    for (auto itr = m_records.rbegin(); itr != m_records.rend(); ++itr)
    {
        if (count != 0 && removed >= count)
            break;

        if (!itr->wanted)
            continue;

        itr->wanted = false;
        itr->loginRequested = false;
        ++removed;

        // the thread that updates the session logs the character out and deletes the session
        std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
        if (itr->session != nullptr)
            itr->session->SetLogoutTimer(1);
        itr->session = nullptr;
    }

    return removed;
}

uint32_t BotMgr::callBots(Player& caller, uint32_t count)
{
    if (count == 0 || !caller.IsInWorld())
        return 0;

    const uint32_t mapId = caller.GetMapId();
    const uint32_t instanceId = static_cast<uint32_t>(caller.GetInstanceID());
    const uint32_t level = caller.getLevel();
    const uint32_t teamBit = caller.getTeam() == TEAM_ALLIANCE ? TeamBitAlliance : TeamBitHorde;
    const LocationVector centre = caller.GetPosition();

    // Only bots that hunt alone and are of the team of the caller: a party, a raid or a
    // battleground group is not torn apart, and the other team would attack.
    std::vector<uint32_t> candidates;
    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        for (Record const& record : m_records)
        {
            if (record.wanted && record.planned && record.plan.role == Role::Solo && record.plan.teamBit == teamBit)
                candidates.push_back(record.guidLow);
        }
    }

    uint32_t called = 0;
    for (const uint32_t guidLow : candidates)
    {
        if (called >= count)
            break;

        Player* bot = sObjectMgr.getPlayer(guidLow);
        if (bot == nullptr || bot == &caller || !bot->IsInWorld())
            continue;

        WorldMap* map = bot->getWorldMap();
        if (map == nullptr)
            continue;

        // a place on the ground around the caller, the caller itself when there is none
        LocationVector target = centre;
        for (uint8_t attempt = 0; attempt < 4; ++attempt)
        {
            const float angle = Util::getRandomFloat(0.0f, 6.2831853f);
            const float distance = Util::getRandomFloat(4.0f, 40.0f);
            const LocationVector spot(centre.x + std::cos(angle) * distance, centre.y + std::sin(angle) * distance, centre.z + 3.0f, angle);
            const float ground = caller.getMapHeight(spot);
            if (ground > -5000.0f && std::fabs(ground - centre.z) <= 8.0f)
            {
                target = LocationVector(spot.x, spot.y, ground + 0.5f, angle);
                break;
            }
        }

        // the state of a bot belongs to the thread of its map
        map->queueMapTask([map, guidLow, mapId, instanceId, level, target]()
        {
            Player* player = sObjectMgr.getPlayer(guidLow);
            if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || !player->isAlive())
                return;

            // a bot in the air or on a ship finishes that first
            if (player->isOnTaxi() || player->isInFlight() || player->GetTransport() != nullptr)
                return;

            WorldSession* session = player->getSession();
            BotState* state = session != nullptr ? session->getBotState() : nullptr;
            if (state == nullptr)
                return;

            state->travel = TravelState{};
            state->plan.role = Role::Solo;
            state->plan.level = level;
            state->plan.homeMap = mapId;
            state->plan.home = target;
            state->home = target;
            state->hasHome = true;
            state->anchored = true;
            state->travelling = false;
            state->errand = 0;
            state->targetGuid = 0;
            // the level of the caller, with the spells and equipment for it
            state->prepared = false;

            player->safeTeleport(mapId, instanceId, target);
        });

        ++called;
    }

    return called;
}

void BotMgr::onSessionDestroyed(WorldSession const* session)
{
    // called with locks of the world held: only the session mutex here
    std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
    for (Record& record : m_records)
    {
        if (record.session == session)
        {
            // (it is gone: out of the counts of all bots)
            if (BotState* state = session->getBotState())
            {
                applyCensus(*state, 0, 0);
                applyLiveVisit(*state, false, 0, 0, 0);
                if (state->food.tripStage != 0 || state->food.soloTrip)
                    sBotFood.noteTripLogout();
            }

            record.session = nullptr;
        }
    }
}

void BotMgr::shutdown()
{
    sBotAuction.shutdown();
    sBotProfession.shutdown();
    sBotWalk.shutdown();

    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    m_stopped = true;

    std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
    for (Record& record : m_records)
        record.session = nullptr;
}

void BotMgr::update(uint32_t diff)
{
    bool writeLog = false;

    if (const uint32_t requested = m_requested.exchange(0); requested != 0)
    {
        const uint32_t started = addBots(requested);
        sLogger.info("TestBots : {} of {} requested bots started", started, requested);
    }

    // the auctions the bots bought, and what is on offer in the houses they visit
    sBotAuction.update(diff);

    // what the bots have learned is saved now and then
    sBotMemory.update(diff);

    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        if (m_stopped || !m_initialized)
            return;

        for (uint32_t index = 0; index < m_records.size(); ++index)
        {
            Record& record = m_records[index];
            if (!record.wanted || record.guidLow == 0)
                continue;

            // what the session is doing. A session that belongs to a map can be deleted by that
            // map at any time, so nothing of it is touched outside the lock. One that belongs to
            // the world (before the login, between two maps) is only deleted by this thread.
            WorldSession* session = nullptr;
            Player* player = nullptr;
            bool worldOwned = false;
            bool loggingIn = false;
            {
                std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
                session = record.session;
                if (session != nullptr)
                {
                    worldOwned = session->IsGlobalUpdateOwner();
                    player = session->GetPlayer();
                    loggingIn = session->m_loggingInPlayer != nullptr;
                }
            }

            // logged out for a while: back when the old session is gone
            if (session == nullptr)
            {
                if (record.restartIn > diff)
                {
                    record.restartIn -= diff;
                    continue;
                }

                if (sWorld.getSessionByAccountId(record.accountId) != nullptr)
                {
                    record.restartIn = 2000;
                    continue;
                }

                record.loginDelay = 3000;      // the save of the logout is written first
                record.loginWait = 0;
                record.loginRequested = false;
                record.restartIn = 0;
                startSession(record);
                continue;
            }

            if (!record.loginRequested)
            {
                if (record.loginDelay > diff)
                {
                    record.loginDelay -= diff;
                    continue;
                }

                if (!worldOwned)
                    continue;

                if (!record.planned)
                    makePlan(record, index);

                if (!record.placed)
                    placeCharacter(record);

                if (BotState* state = session->getBotState())
                    state->plan = record.plan;

                record.loginDelay = 0;
                record.loginRequested = true;
                record.loginWait = 0;
                record.sessionLeft = sessionLength(record);

                if (player == nullptr && !loggingIn && sObjectMgr.getPlayer(record.guidLow) == nullptr)
                    session->continuePlayerLogin(record.guidLow);

                continue;
            }

            if (player == nullptr)
            {
                // the login did not get through (the character row was not written yet): again
                if (!loggingIn)
                {
                    record.loginWait += diff;
                    if (record.loginWait >= 30000)
                    {
                        record.loginRequested = false;
                        record.loginDelay = 1000;
                    }
                }
                continue;
            }

            record.loginWait = 0;

            if (!record.countedLogin)
            {
                record.countedLogin = true;
                ++m_logins;
            }

            // A change of map or layer waits for the client to say that it has loaded the new
            // world. A bot has no client. Between two maps the session belongs to the world
            // thread, which is this one.
            if (worldOwned)
            {
                if (!player->IsInWorld() && player->isTransferPending() && player->getTeleportState() == Player::TeleportState::PENDING_ACK)
                {
                    WorldPacket noData;
                    session->handleMoveWorldportAckOpcode(noData);
                }
                continue;
            }

            // the end of a play session: out, and back after a break
            if (record.sessionLeft != 0)
            {
                if (record.sessionLeft > diff)
                {
                    record.sessionLeft -= diff;
                }
                // (not out of the queue of the dungeon finder or out of its dungeon: after it,
                // and not out of the group of a player)
                else if (!sBotDungeonFinder.isBusy(record.guidLow) && !sBotSocial.isBusy(record.guidLow))
                {
                    record.sessionLeft = 0;
                    record.restartIn = 30000 + Util::getRandomUInt(150000);
                    record.loginRequested = false;
                    ++m_logouts;

                    std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
                    if (record.session != nullptr)
                        record.session->SetLogoutTimer(1);
                    record.session = nullptr;
                }
            }
        }

        if (m_logging)
        {
            m_logTimer += diff;
            if (m_logTimer >= 30000)
            {
                m_logTimer = 0;
                writeLog = true;
            }
        }
    }

    if (writeLog)
    {
        const Totals totals = getTotals();
        sLogger.info("TestBots : {} bots, {} in world, kills {}, casts {}, looted items {}, looted copper {}, deaths {}, walks {}, flights {}, transport rides {}, portals {}, teleport fallbacks {}, finder joins {}, finder groups {}, finder dungeons {}, finder dungeons cleared {}, finder queued now {}",
            totals.bots, totals.inWorld, totals.kills, totals.casts, totals.lootedItems, totals.lootedCopper, totals.deaths, totals.walks,
            totals.flights, totals.transportRides, totals.portals, totals.teleportFallbacks, totals.finderJoins, totals.finderGroups, totals.finderDungeons, totals.finderCleared, totals.finderQueued);

        if (m_realistic && totals.pvp != 0)
            sLogger.info("TestBots : battlegrounds: banners opened {}, flags clicked {}, flags brought {}",
                totals.battle.banners, totals.battle.flags, totals.battle.brought);

        if (m_realistic)
            sLogger.info("TestBots : upkeep: mount spells {}, bags put on {}, trips for a repair {}, hearthstones {}, stacks to the bank {} and from it {}",
                totals.upkeep.mounted, totals.upkeep.bags, totals.upkeep.repairTrips, totals.upkeep.hearthstones, totals.upkeep.banked, totals.upkeep.unbanked);

        if (m_realistic && worldConfig.bots.trainerTrips)
            sLogger.info("TestBots : training: trips to a trainer {}, lessons {} for {} copper, mounts bought {} | errands that failed {}, bots that got nothing done {}",
                totals.training.trips, totals.training.lessons, totals.training.spentCopper, totals.training.mounts, totals.goalsFailed, totals.idleActivities);

        if (m_realistic && worldConfig.bots.roads)
            sLogger.info("TestBots : roads: ways found {}, no way {}, rides with an elevator {}, {} us for a search, the longest {} us",
                totals.walk.routes, totals.walk.noWay, totals.walk.rides, totals.walk.planMicroseconds / std::max<uint64_t>(1, totals.walk.searches), totals.walk.slowestPlan);

        if (m_realistic)
            sLogger.info("TestBots : walks: begun {}, arrived {} in {} s (expected {} s) | did not get ahead: to the side {}, way again {}, other way {}, back {} | given up: stood {}, walked around {}, took too long {}, short walks {}, catch-ups {}, swims {}, dives {}, up for air {}, flights on the own mount {}, landed {}, falls {} | flight masters learned {}",
                totals.walk.walks, totals.walk.arrived, totals.walk.actualSeconds, totals.walk.expectedSeconds, totals.walk.steered, totals.walk.replanned, totals.walk.avoided, totals.walk.retreated,
                totals.walk.standing, totals.walk.circling, totals.walk.tooLong, totals.walk.shortClosed, totals.catchUps, totals.swim.swims, totals.swim.dives, totals.swim.surfaced, totals.fly.flights, totals.fly.landed, totals.fly.falls, totals.learnedFlights);

        if (m_realistic && worldConfig.bots.auctionEnabled)
            sLogger.info("TestBots : auction house: auctions posted {}, auctions bought {}, mails taken {}", totals.auctionsPosted, totals.auctionsBought, totals.mailsTaken);

        if (m_realistic && worldConfig.bots.professionsEnabled)
            sLogger.info("TestBots : professions: nodes gathered {}, corpses skinned {}, items crafted {}", totals.nodesGathered, totals.corpsesSkinned, totals.itemsCrafted);

        if (worldConfig.bots.survivalEnabled)
            sLogger.info("TestBots : survival: health potions {}, mana potions {}, scrolls and elixirs {}, trinkets {}, racial abilities {}, broke free {}, ran away {} and lived {}",
                totals.survival.healthItems, totals.survival.manaItems, totals.survival.buffItems, totals.survival.trinkets, totals.survival.racials,
                totals.survival.breaks, totals.survival.flees, totals.survival.fleesSurvived);

        if (m_realistic && worldConfig.bots.humanEnabled)
            sLogger.info("TestBots : breaks {}, emotes answered {}, lines in a group with a player {} | duels accepted {}, declined {}, challenges of bots {} | fish caught {}", totals.human.breaks, totals.human.emotes, totals.human.partyLines,
                totals.duels.accepted, totals.duels.declined, totals.duels.challenges, totals.fishCaught);

        if (m_realistic)
            sLogger.info("TestBots : food: eaten {}, drunk {}, bought {}, conjured {}, given by members {}, trips to a vendor {}, rests without food {}, free rest steps {} | nothing to eat or to drink: no item {}, no money {}, on cooldown {}, item not usable {}",
                totals.food.eaten, totals.food.drunk, totals.food.bought, totals.food.conjured, totals.food.shared, totals.food.trips, totals.food.restsWithoutFood, totals.food.freeRestSteps,
                totals.food.noItem, totals.food.noMoney, totals.food.onCooldown, totals.food.notUsable);

        if (m_realistic)
        {
            const uint64_t tripsOver = totals.food.tripsArrived + totals.food.tripsGivenUp + totals.food.tripsLogout + totals.food.tripsReplaced;
            sLogger.info("TestBots : food trips ended otherwise: by the end of the session {}, replaced by another plan {}, still on the road {} | start items {}",
                totals.food.tripsLogout, totals.food.tripsReplaced, totals.food.trips > tripsOver ? totals.food.trips - tripsOver : 0, totals.food.startItems);

            const FinderTotals finder = sBotDungeonFinder.getTotals();
            sLogger.info("TestBots : finder: offers accepted {}, bots in a made group {}, entered the dungeon {}, not taken in {} | left a dungeon: finished {} groups, time limit {}, nothing fought {}, group gone {} bots",
                finder.accepted, finder.grouped, finder.entered, finder.notTakenIn, finder.dungeons, finder.leftTime, finder.leftIdle, finder.leftGroup);

            sLogger.info("TestBots : food trips: begun {}, arrived {}, given up on the road {} | at the vendor {} times: bought {}, no vendor in reach {}, vendor sells nothing for the level {}, no money {}, nothing went into the bags {} | items per buying visit {}",
                totals.food.trips, totals.food.tripsArrived, totals.food.tripsGivenUp, totals.food.visits, totals.food.visitsBought, totals.food.visitNoVendor,
                totals.food.visitNothing, totals.food.visitNoMoney, totals.food.visitBagsFull, totals.food.visitsBought != 0 ? totals.food.bought / totals.food.visitsBought : 0);
            sLogger.info("TestBots : bots without food now {} of {}, without drink now {} of {} mana users", totals.census[1], totals.census[0], totals.census[3], totals.census[2]);

            // (a leader counts for its group; bit 6 and bit 11 are the first of the five of a dungeon and of a raid group)
            for (size_t kind = 0; kind < 2; ++kind)
            {
                const size_t first = kind == 0 ? 6 : 11;
                const int64_t gathering = totals.census[first + 1];
                sLogger.info("TestBots : {} groups: forming {}, gathering at the door {}, hunting outside {}, on the way in {}, inside {}, members on a trip {}, waiting for {:.1f} members on average",
                    kind == 0 ? "dungeon" : "raid", totals.census[first], gathering, totals.census[first + 2], totals.census[first + 3], totals.census[first + 4],
                    totals.census[kind == 0 ? 4 : 5], gathering != 0 ? static_cast<double>(totals.gateMissing[kind]) / static_cast<double>(gathering) : 0.0);
            }
        }

        if (m_realistic && worldConfig.bots.dungeonEvents != 0)
            sLogger.info("TestBots : dungeon events: pressed {}, talked {}, creatures followed {}", totals.dungeonEvents.pressed, totals.dungeonEvents.talked, totals.dungeonEvents.escorts);

        if (m_realistic && worldConfig.bots.questsEnabled)
            sLogger.info("TestBots : quests: accepted {}, completed {}, abandoned {}, crates and plants emptied {}",
                totals.questsAccepted, totals.questsCompleted, totals.questsAbandoned, totals.questObjects);

        if (m_realistic && worldConfig.bots.socialAcceptInvites)
            sLogger.info("TestBots : players: invites accepted {}, invites declined {}, whisper commands {}", totals.invitesAccepted, totals.invitesDeclined, totals.whisperCommands);

        if (m_realistic)
        {
            const auto gaveUp = [&totals](GiveUp cause) { return totals.giveUps[static_cast<size_t>(cause)]; };
            sLogger.info("TestBots : dungeon give-ups: max wipes {}, nothing left {}, no way {}, incomplete party {}, guide gone {}, stuck {}, other {}",
                gaveUp(GiveUp::MaxWipes), gaveUp(GiveUp::NothingLeft), gaveUp(GiveUp::NoWay), gaveUp(GiveUp::Incomplete), gaveUp(GiveUp::GuideGone), gaveUp(GiveUp::Stuck), gaveUp(GiveUp::Other));
            sLogger.info("TestBots : dungeon wipes: at a boss {}, at trash {}, while walking {}", totals.wipesAtBoss, totals.wipesAtTrash, totals.wipesWalking);

            const uint64_t leftKnown = totals.leftNearSkipped + totals.leftWipeLimit + totals.leftNoPlace;
            sLogger.info("TestBots : left with bosses alive: after a wipe near a skipped place {}, wipe limit {}, no place left {}, other {}",
                totals.leftNearSkipped, totals.leftWipeLimit, totals.leftNoPlace, totals.dungeonsBossesLeft > leftKnown ? totals.dungeonsBossesLeft - leftKnown : 0);
            sLogger.info("TestBots : bosses per visit: finished visits killed {} of {} reachable, visits left with bosses alive killed {} of {} reachable",
                totals.finishedBossKills, totals.finishedBossKnown, totals.leftBossKills, totals.leftBossKnown);
            {
                const double ended = static_cast<double>(std::max<uint64_t>(totals.endedVisits[0], 1));
                const double running = static_cast<double>(std::max<int64_t>(totals.liveVisit[0], 1));
                sLogger.info("TestBots : visits ended: {}, average {:.1f} minutes, {:.1f} pulls, bosses killed {} of {} that stood there | visits running now: {}, average {:.1f} minutes, {:.1f} pulls, {:.1f} bosses killed",
                    totals.endedVisits[0], static_cast<double>(totals.endedVisits[1]) / 60000.0 / ended, static_cast<double>(totals.endedVisits[2]) / ended, totals.endedVisits[3], totals.endedVisits[4],
                    totals.liveVisit[0], static_cast<double>(totals.liveVisit[1]) / running, static_cast<double>(totals.liveVisit[2]) / running, static_cast<double>(totals.liveVisit[3]) / running);
            }

            sLogger.info("TestBots : boss wipes: first death tank {}, healer {}, damage {}", totals.bossFirstDeaths[0], totals.bossFirstDeaths[1], totals.bossFirstDeaths[2]);

            uint64_t groupTime = 0;
            for (const uint64_t part : totals.groupTime)
                groupTime += part;

            if (groupTime != 0)
            {
                const auto percent = [&totals, groupTime](size_t kind) { return totals.groupTime[kind] * 100 / groupTime; };
                const uint64_t waiting = totals.groupTime[TimeWaitPatrol] + totals.groupTime[TimeWait] + totals.groupTime[TimeWaitEating] + totals.groupTime[TimeWaitDead] + totals.groupTime[TimeWaitBehind] + totals.groupTime[TimeWaitAbsent];
                sLogger.info("TestBots : group time in dungeons: fighting {} %, pulling {} %, walking {} %, resting {} %, waiting for members {} %, other {} % of {} minutes (the time the one who goes first is dead is not in it)",
                    percent(TimeFight), percent(TimePull), (totals.groupTime[TimeWalk] + totals.groupTime[TimeWalkRoute] + totals.groupTime[TimeWalkBack] + totals.groupTime[TimeWalkPlace]) * 100 / groupTime, (totals.groupTime[TimeRest] + totals.groupTime[TimeRestWait]) * 100 / groupTime, waiting * 100 / groupTime, percent(TimeOther), groupTime / 60000);
                sLogger.info("TestBots : way to the bosses: taken {}, no path {}, not nearer while standing {}, not nearer while walking {}, boss given up with no place left {} | pulls on the way to a boss {}, pulls while everything is cleared {}, pulls that became a fight {}",
                    totals.aimStats[0], totals.aimStats[1], totals.aimStats[2], totals.aimStats[3], totals.aimStats[4], totals.pullStats[0], totals.pullStats[1], totals.pullStats[2]);
                sLogger.info("TestBots : walking in dungeons: toward a boss {} %, back after a wipe {} %, to a pack in sight {} %, to another place {} % of the group time (nobody walks to a member: the one who goes first waits), ways to a pack given up {}",
                    percent(TimeWalkRoute), percent(TimeWalkBack), percent(TimeWalk), percent(TimeWalkPlace), totals.walkSkips);
                sLogger.info("TestBots : pulls that ended without a fight: creature not reached in time {}, gone {}, dead {}, not to be seen or attacked {}, too far {}, other {} | the same pull begun again (not counted as a pull) {}, left out after that {}",
                    totals.pullEnds[0], totals.pullEnds[1], totals.pullEnds[2], totals.pullEnds[3], totals.pullEnds[4], totals.pullEnds[5], totals.pullEnds[6], totals.pullEnds[7]);
                sLogger.info("TestBots : walking speed of the one who goes first: toward a boss {} yards a minute, otherwise {} (a run is about 420), stood still in {} % of its walking time",
                    totals.walkMeasure[2] != 0 ? totals.walkMeasure[0] * 6000 / totals.walkMeasure[2] : 0, totals.walkMeasure[3] != 0 ? totals.walkMeasure[1] * 6000 / totals.walkMeasure[3] : 0,
                    totals.walkMeasure[2] + totals.walkMeasure[3] != 0 ? totals.walkMeasure[4] * 100 / (totals.walkMeasure[2] + totals.walkMeasure[3]) : 0);
                sLogger.info("TestBots : resting: the one who goes first eats {} %, the group is waited for to be rested {} % of the group time | seconds of that wait: before a boss {}, a pack of four or more {}, where the group wiped {}, where groups before wiped {}",
                    percent(TimeRest), percent(TimeRestWait), totals.restedWaits[0], totals.restedWaits[1], totals.restedWaits[2], totals.restedWaits[3]);
                sLogger.info("TestBots : seconds waited for a member that rests: it sits with a meal {}, sits with nothing to eat or drink {}, stands with low health {}, stands with low mana {}",
                    totals.eatWaits[0], totals.eatWaits[1], totals.eatWaits[2], totals.eatWaits[3]);
                sLogger.info("TestBots : aims ended: boss killed {}, came to its place {} (nothing to fight there {}), not nearer {}, walked four minutes {} | taken with a whole way {}, with a cut way {} | yards walked toward a boss {}, nearer to it by {} | seconds walked back: to rest {}, for a member behind {}",
                    totals.aimEnds[0], totals.aimEnds[1], totals.aimEnds[4], totals.aimEnds[2], totals.aimEnds[3], totals.aimEnds[5], totals.aimEnds[6], totals.walkMeasure[0] / 10, totals.aimGain / 10, totals.turnBacks[0], totals.turnBacks[1]);
                {
                    WalkSample sample;
                    {
                        std::lock_guard lock(m_sampleMutex);
                        sample = m_sample;
                    }

                    if (sample.guid != 0)
                    {
                        const uint32_t ago = (Util::getMSTime() - sample.at) / 1000;
                        sLogger.info("TestBots : one group: first one {}, map {}, minute {} of its visit, pulls {}, bosses killed {}, {} (seen {} s ago, in a fight: {}, waits {} s, member rests by cause {}), goes to place {} (boss {}), way {:.0f} yards, straight {:.0f}, stands at {:.0f} {:.0f} {:.0f}",
                            sample.guid, sample.mapId, sample.visitMs / 60000, sample.pulls, sample.kills, TimeNames[sample.doing < TimeKinds ? sample.doing : size_t{ TimeOther }], ago, sample.isInCombat ? 1 : 0, sample.waited / 1000, sample.eatCause,
                            sample.aim, sample.entry, sample.way, sample.straight, sample.x, sample.y, sample.z);
                    }
                }
                sLogger.info("TestBots : wipes after which a member came back to life by itself and nobody ran back: {}, not done as enemies stood too near: {}",
                    totals.selfRises[0], totals.selfRises[1]);
                sLogger.info("TestBots : waiting for members: eating {} %, dead {} %, behind {} %, not in the dungeon {} %, in a fight elsewhere {} %, for a creature that walks by {} % of the group time (resting is the one who goes first itself)",
                    percent(TimeWaitEating), percent(TimeWaitDead), percent(TimeWaitBehind), percent(TimeWaitAbsent), percent(TimeWait), percent(TimeWaitPatrol));
            }
        }

        if (m_realistic)
            sLogger.info("TestBots : dungeons: pulls {}, unplanned fights {}, wipes {}, bosses pulled {}, bosses killed {}, bosses not available {}, party dungeons finished {}, party dungeons left with bosses alive {}, party dungeons given up {}, places skipped {}",
                totals.pulls, totals.unplannedFights, totals.wipes, totals.bossPulls, totals.bossKills, totals.bossesNotAvailable, totals.dungeonsFinished, totals.dungeonsBossesLeft, totals.dungeonsGivenUp, totals.placesSkipped);

        if (m_realistic)
            sLogger.info("TestBots : unplanned fights: while resting {}, while walking {}, during a fight (adds) {} | first attacked: tank {}, healer {}, damage {}, pet {} | attacker: patrol {}, standing {} | members summoned {}",
                totals.unplannedResting, totals.unplannedWalking, totals.unplannedAdds, totals.firstTank, totals.firstHealer, totals.firstDamage, totals.firstPet, totals.attackerPatrol, totals.attackerStanding, totals.membersSummoned);

        if (m_realistic && sBotMemory.isEnabled())
            sLogger.info("{}", sBotMemory.describe());

        if (m_realistic)
            sLogger.info("TestBots : deaths solo={} city={} party={} dungeon={} raid={} pvp={} | on the way={}",
                m_deathsByRole[1].load(), m_deathsByRole[2].load(), m_deathsByRole[3].load(), m_deathsByRole[4].load(), m_deathsByRole[5].load(),
                m_deathsByRole[6].load(), m_deathsOnTheWay.load());

        if (m_realistic)
        {
            std::array<uint64_t, static_cast<size_t>(SoloTime::Count)> share{};
            uint64_t all = 0;
            for (size_t i = 0; i < share.size(); ++i)
            {
                share[i] = m_soloTime[i].exchange(0, std::memory_order_relaxed);
                all += share[i];
            }

            const auto percent = [&share, all](SoloTime kind) { return share[static_cast<size_t>(kind)] * 100 / std::max<uint64_t>(all, 1); };
            sLogger.info("TestBots : time of who hunts alone since the last line, percent: fights {}, walks to a creature or loot {}, rests {}, dead {}, runs away {}, errands {}, to another ground {}, quests {}, looks for something {}",
                percent(SoloTime::Fight), percent(SoloTime::Approach), percent(SoloTime::Rest), percent(SoloTime::Dead), percent(SoloTime::Running),
                percent(SoloTime::Errand), percent(SoloTime::Ground), percent(SoloTime::Quest), percent(SoloTime::Looking));
        }

        if (m_realistic)
            sLogger.info("TestBots : sessions: on a break {}, logging in, between maps or not updated for 5 seconds {}", totals.onBreak, totals.notUpdated);

        if (m_realistic)
            sLogger.info("TestBots : roles solo={} city={} party={} dungeon={} | journeys={} corpseRuns={} townVisits={} chats={} logins={} logouts={} parties={} dungeonEntries={}",
                totals.solo, totals.city, totals.party, totals.dungeon, totals.journeys, totals.corpseRuns, totals.townVisits, totals.chats, totals.logins, totals.logouts,
                totals.partiesFormed, totals.dungeonEntries);

        if (m_realistic)
        {
            // what would go over the network to the clients of the bots, in the last 30 seconds
            const double packetsPerSecond = static_cast<double>(totals.packets - m_lastPackets) / 30.0;
            const double megabitPerSecond = static_cast<double>(totals.packetBytes - m_lastPacketBytes) * 8.0 / 30.0 / 1000000.0;
            m_lastPackets = totals.packets;
            m_lastPacketBytes = totals.packetBytes;

            sLogger.info("TestBots : visibility check: {} units next to bots, {} of them not shown to the bot",
                m_visibilityChecked.exchange(0, std::memory_order_relaxed), m_visibilityMissing.exchange(0, std::memory_order_relaxed));

            sLogger.info("TestBots : more raid={} pvp={} bgQueues={} bgEntries={} pvpKills={} | net packetsPerSec={:.0f} mbitPerSec={:.1f}",
                totals.raid, totals.pvp, totals.bgQueues, totals.bgEntries, totals.pvpKills, packetsPerSecond, megabitPerSecond);
        }

        // how long the maps with players need for one pass of their loop
        std::vector<MapMgr::MapLoad> loads = sMapMgr.takeMapLoads();
        std::erase_if(loads, [](MapMgr::MapLoad const& load) { return load.players == 0 || load.updates == 0; });
        std::sort(loads.begin(), loads.end(), [](MapMgr::MapLoad const& left, MapMgr::MapLoad const& right) { return left.avgMs > right.avgMs; });

        if (!loads.empty())
        {
            float sum = 0.0f;
            float highest = 0.0f;
            uint32_t instances = 0;
            for (const MapMgr::MapLoad& load : loads)
            {
                sum += load.avgMs;
                highest = std::max(highest, load.maxMs);
                if (load.mapId != 0 && load.mapId != 1 && load.mapId != 530 && load.mapId != 571)
                    ++instances;
            }

            sLogger.info("TestBots : load maps={} avgMs={:.2f} worstAvgMs={:.2f} maxMs={:.1f} dungeonMaps={}", loads.size(), sum / static_cast<float>(loads.size()), loads.front().avgMs, highest, instances);

            for (size_t i = 0; i < loads.size() && i < 4; ++i)
            {
                sLogger.info("TestBots : map {} instance {}: {} players, update avg {:.2f} ms, max {:.1f} ms, {} updates",
                    loads[i].mapId, loads[i].instanceId, loads[i].players, loads[i].avgMs, loads[i].maxMs, loads[i].updates);

                // where the time of a pass goes, for the two fullest maps
                if (i < 2)
                {
                    const auto& ms = loads[i].stageMs;
                    sLogger.info("TestBots : stages map {}: players={:.1f} (botAI={:.1f} taskWork={:.1f} leftover={:.1f}) allMoves={:.1f} creatures={:.1f} (taskWork={:.1f} critical={:.1f} lockWait={:.1f} moves={:.1f} leftover={:.1f}) awareness={:.1f} visibility={:.1f} sessions={:.1f} objects={:.1f} pets={:.1f} pre={:.1f} tail={:.1f}",
                        loads[i].mapId, ms[3], ms[14], ms[16], ms[17], ms[15], ms[1], ms[9], ms[12], ms[13], ms[10], ms[11], ms[6], ms[7], ms[5], ms[2], ms[4], ms[0], ms[8]);
                }
            }
        }
    }
}

Totals BotMgr::getTotals() const
{
    Totals totals;
    for (size_t i = 0; i < totals.giveUps.size(); ++i)
        totals.giveUps[i] = m_giveUps[i].load();

    totals.wipesAtBoss = m_wipesAtBoss.load();
    totals.wipesAtTrash = m_wipesAtTrash.load();
    totals.wipesWalking = m_wipesWalking.load();
    totals.kills = m_kills.load();
    totals.casts = m_casts.load();
    totals.lootedItems = m_lootedItems.load();
    totals.lootedCopper = m_lootedCopper.load();
    totals.deaths = m_deaths.load();
    totals.walks = m_walks.load();
    totals.journeys = m_journeys.load();
    totals.corpseRuns = m_corpseRuns.load();
    totals.townVisits = m_townVisits.load();
    totals.chats = m_chats.load();
    totals.logins = m_logins.load();
    totals.logouts = m_logouts.load();
    totals.partiesFormed = m_partiesFormed.load();
    totals.dungeonEntries = m_dungeonEntries.load();
    totals.pulls = m_pulls.load();
    totals.unplannedFights = m_unplannedFights.load();
    totals.unplannedResting = m_unplannedResting.load();
    totals.unplannedWalking = m_unplannedWalking.load();
    totals.unplannedAdds = m_unplannedAdds.load();
    totals.firstTank = m_firstTank.load();
    totals.firstHealer = m_firstHealer.load();
    totals.firstDamage = m_firstDamage.load();
    totals.firstPet = m_firstPet.load();
    totals.attackerPatrol = m_attackerPatrol.load();
    totals.attackerStanding = m_attackerStanding.load();
    totals.membersSummoned = m_membersSummoned.load();
    totals.walkSkips = m_walkSkips.load();
    for (size_t i = 0; i < totals.eatWaits.size(); ++i)
    {
        totals.eatWaits[i] = m_eatWaits[i].load();
        totals.restedWaits[i] = m_restedWaits[i].load();
    }
    for (size_t i = 0; i < totals.aimEnds.size(); ++i)
        totals.aimEnds[i] = m_aimEnds[i].load();
    totals.aimGain = m_aimGain.load();
    totals.turnBacks[0] = m_turnBacks[0].load();
    totals.turnBacks[1] = m_turnBacks[1].load();
    for (size_t i = 0; i < totals.pullEnds.size(); ++i)
        totals.pullEnds[i] = m_pullEnds[i].load();
    for (size_t i = 0; i < totals.walkMeasure.size(); ++i)
        totals.walkMeasure[i] = m_walkMeasure[i].load();
    totals.selfRises[0] = m_selfRises[0].load();
    totals.selfRises[1] = m_selfRises[1].load();
    for (size_t i = 0; i < totals.aimStats.size(); ++i)
        totals.aimStats[i] = m_aimStats[i].load();
    for (size_t i = 0; i < totals.pullStats.size(); ++i)
        totals.pullStats[i] = m_pullStats[i].load();
    for (size_t i = 0; i < totals.liveVisit.size(); ++i)
        totals.liveVisit[i] = std::max<int64_t>(m_liveVisit[i].load(), 0);
    for (size_t i = 0; i < totals.endedVisits.size(); ++i)
        totals.endedVisits[i] = m_endedVisits[i].load();
    for (size_t i = 0; i < totals.census.size(); ++i)
        totals.census[i] = std::max<int64_t>(m_census[i].load(), 0);
    for (size_t i = 0; i < totals.gateMissing.size(); ++i)
        totals.gateMissing[i] = std::max<int64_t>(m_gateMissing[i].load(), 0);
    totals.wipes = m_wipes.load();
    totals.bossKills = m_bossKills.load();
    totals.dungeonsFinished = m_dungeonsFinished.load();
    totals.dungeonsGivenUp = m_dungeonsGivenUp.load();
    totals.bgQueues = m_bgQueues.load();
    totals.bgEntries = m_bgEntries.load();
    totals.pvpKills = m_pvpKills.load();
    totals.flights = s_travel.flights();
    totals.learnedFlights = s_travel.learned();
    totals.transportRides = s_travel.rides();
    totals.portals = s_travel.portals();
    totals.catchUps = m_catchUps.load();
    totals.teleportFallbacks = s_travel.fallbacks() + m_rescues.load();

    const FinderTotals finder = sBotDungeonFinder.getTotals();
    totals.finderJoins = finder.joins;
    totals.finderGroups = finder.groups;
    totals.finderDungeons = finder.dungeons;
    totals.finderCleared = finder.cleared;
    totals.finderQueued = finder.queued;
    totals.bossPulls = m_bossPulls.load();
    totals.bossesNotAvailable = m_bossesNotAvailable.load();
    totals.dungeonsBossesLeft = m_dungeonsBossesLeft.load();
    totals.leftNearSkipped = m_leftNearSkipped.load();
    totals.leftWipeLimit = m_leftWipeLimit.load();
    totals.leftNoPlace = m_leftNoPlace.load();
    totals.finishedBossKills = m_finishedBossKills.load();
    totals.finishedBossKnown = m_finishedBossKnown.load();
    totals.leftBossKills = m_leftBossKills.load();
    totals.leftBossKnown = m_leftBossKnown.load();
    for (size_t i = 0; i < totals.groupTime.size(); ++i)
        totals.groupTime[i] = m_groupTime[i].load();
    for (size_t i = 0; i < totals.bossFirstDeaths.size(); ++i)
        totals.bossFirstDeaths[i] = m_bossFirstDeaths[i].load();
    totals.placesSkipped = m_placesSkipped.load();

    const AuctionTotals auction = sBotAuction.getTotals();
    totals.auctionsPosted = auction.posted;
    totals.auctionsBought = auction.bought;
    totals.mailsTaken = auction.mails;

    totals.food = sBotFood.getTotals();
    totals.survival = sBotSurvival.getTotals();
    totals.human = sBotHuman.getTotals();
    totals.duels = sBotDuel.getTotals();
    totals.walk = sBotWalk.getTotals();
    totals.swim = sBotSwim.getTotals();
    totals.fly = sBotFly.getTotals();
    totals.fishCaught = sBotFishing.getCaught();
    totals.upkeep = sBotUpkeep.getTotals();
    totals.training = sBotTraining.getTotals();
    totals.goalsFailed = m_goalsFailed.load();
    totals.idleActivities = m_idleActivities.load();
    totals.battle = sBotBattle.getTotals();

    const ProfessionTotals profession = sBotProfession.getTotals();
    totals.nodesGathered = profession.gathered;
    totals.corpsesSkinned = profession.skinned;
    totals.itemsCrafted = profession.crafted;

    const QuestTotals quest = sBotQuest.getTotals();
    totals.questsAccepted = quest.accepted;
    totals.questsCompleted = quest.completed;
    totals.questsAbandoned = quest.abandoned;
    totals.questObjects = quest.handsUsed;
    totals.dungeonEvents = sBotDungeonEvent.getTotals();

    const SocialTotals social = sBotSocial.getTotals();
    totals.invitesAccepted = social.invitesAccepted;
    totals.invitesDeclined = social.invitesDeclined;
    totals.whisperCommands = social.commands;
    totals.packets = m_packets.load();
    totals.packetBytes = m_packetBytes.load();

    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
    for (const Record& record : m_records)
    {
        if (!record.wanted)
            continue;

        ++totals.bots;

        switch (record.plan.role)
        {
            case Role::Solo:    ++totals.solo; break;
            case Role::City:    ++totals.city; break;
            case Role::Party:   ++totals.party; break;
            case Role::Dungeon: ++totals.dungeon; break;
            case Role::Raid:    ++totals.raid; break;
            case Role::Pvp:     ++totals.pvp; break;
            default: break;
        }

        if (record.session == nullptr)
        {
            ++totals.onBreak;
            continue;
        }

        if (BotState const* state = record.session->getBotState(); state != nullptr && state->lastUpdate.load() + 5 >= now)
            ++totals.inWorld;
        else
            ++totals.notUpdated;
    }

    return totals;
}

std::vector<std::string> BotMgr::describeDistribution() const
{
    std::map<std::pair<uint32_t, int32_t>, uint32_t> perMap;
    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
        for (const Record& record : m_records)
        {
            if (record.session == nullptr)
                continue;

            if (BotState const* state = record.session->getBotState(); state != nullptr && state->lastUpdate.load() + 5 >= now)
                ++perMap[{ state->mapId.load(), state->instanceId.load() }];
        }
    }

    std::vector<std::string> lines;
    for (const auto& [where, count] : perMap)
    {
        lines.push_back("map " + std::to_string(where.first) + " instance " + std::to_string(where.second) + ": " + std::to_string(count) + " bots");
        if (lines.size() >= 40)
        {
            lines.push_back("... and " + std::to_string(perMap.size() - lines.size()) + " more maps");
            break;
        }
    }

    return lines;
}

BotMgr::Party BotMgr::partyOf(uint32_t partyKey) const
{
    std::lock_guard<std::mutex> partyGuard(m_partyMutex);
    const auto itr = m_parties.find(partyKey);
    return itr != m_parties.end() ? itr->second : Party{};
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread: what a bot does

void BotMgr::updateBot(Player& bot, BotState& state, uint32_t diff)
{
    if (!bot.IsInWorld() || bot.getSession() == nullptr || bot.getWorldMap() == nullptr)
        return;

    state.mapId = bot.GetMapId();
    state.instanceId = bot.GetInstanceID();
    state.lastUpdate = static_cast<uint32_t>(UNIXTIME);

    // the time of the decisions of the bots, for the load numbers of the map
    struct AiTimer
    {
        WorldMap* map;
        std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        ~AiTimer() { map->addStageMicros(WorldMap::STAGE_BOT_AI, static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count())); }
    } const aiTimer{ bot.getWorldMap() };

    // Self check of the visibility, now and then: everything that stands next to the bot and
    // that it may see has to be known to its client. The numbers go to the log.
    thread_local uint32_t s_visibilityCheck = 0;
    if (++s_visibilityCheck % 400 == 0 && bot.isAlive())
    {
        thread_local std::vector<Creature*> s_near;
        thread_local std::vector<Player*> s_nearPlayers;
        s_near.clear();
        s_nearPlayers.clear();
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), 60.0f, s_near);
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Player>(bot.GetPosition(), 60.0f, s_nearPlayers);

        uint32_t checked = 0;
        uint32_t missing = 0;
        const auto check = [&](Unit* unit)
        {
            if (unit == nullptr || unit == &bot || !unit->IsInWorld() || !bot.canSee(unit))
                return;

            ++checked;
            if (!bot.seesGuid(unit->GetNewGUID()))
                ++missing;
        };

        for (Creature* creature : s_near)
            check(creature);
        for (Player* player : s_nearPlayers)
            check(player);

        m_visibilityChecked.fetch_add(checked, std::memory_order_relaxed);
        m_visibilityMissing.fetch_add(missing, std::memory_order_relaxed);
    }

    countDown(state.wanderTimer, diff);
    countDown(state.moveTimer, diff);
    countDown(state.lootTimer, diff);
    countDown(state.healTimer, diff);

    if (state.thinkTimer > diff)
    {
        state.thinkTimer -= diff;
        return;
    }

    // not all bots in the same update
    const uint32_t thinkTime = 400 + Util::getRandomUInt(200);
    state.thinkTimer = thinkTime;

    // what players asked of the bot since its last decision, see BotSocial.hpp
    if (state.social.hasRequests.load(std::memory_order_relaxed) || !state.social.pending.empty())
        sBotSocial.handleRequests(bot, state);

    // Now and then, and right after it has looted, the bot looks for better equipment in its
    // backpack. In a fight the look is put off to the next think.
    countDown(state.gearTimer, thinkTime);
    if (state.gearTimer == 0 && worldConfig.bots.upgradeGear && bot.isAlive() && !bot.isInCombat())
    {
        state.gearTimer = worldConfig.bots.bagCheckSeconds * 1000 + Util::getRandomUInt(5000);
        Bots::upgradeGear(bot, state.combatRole);
    }

    // in the air
    if (sBotFly.step(bot, state))
        return;

    // in the water, and up for air
    if (sBotSwim.step(bot, state))
        return;

    if (state.plan.role == Role::Simple)
        updateSimple(bot, state, thinkTime);
    else
        updateRealistic(bot, state, thinkTime);
}

void BotMgr::updateSimple(Player& bot, BotState& state, uint32_t thinkTime)
{
    if (!state.hasHome)
    {
        state.home = bot.GetPosition();
        state.hasHome = true;
    }

    // dead: wait a moment, then stand up where it fell
    if (!bot.isAlive())
    {
        if (state.deadTimer == 0)
        {
            ++m_deaths;
            ++m_deathsByRole[static_cast<size_t>(state.plan.role)];
            bot.eventAttackStop();
            state.targetGuid = 0;
            closeLoot(bot, state);
            state.lootGuid = 0;
        }

        state.deadTimer += thinkTime;
        if (state.deadTimer >= 4000)
        {
            bot.setResurrect();
            state.deadTimer = 0;
        }
        return;
    }
    state.deadTimer = 0;

    if (grindStep(bot, state, true, false))
        return;

    wander(bot, state);
}

void BotMgr::updateRealistic(Player& bot, BotState& state, uint32_t thinkTime)
{
    countDown(state.homeTimer, thinkTime);
    countDown(state.travelTimer, thinkTime);
    countDown(state.errandTimer, thinkTime);
    countDown(state.bagTimer, thinkTime);
    countDown(state.chatTimer, thinkTime);
    countDown(state.idleTimer, thinkTime);
    countDown(state.partyTimer, thinkTime);
    countDown(state.enterTimer, thinkTime);
    countDown(state.roleTimer, thinkTime);
    countDown(state.upkeepTimer, thinkTime);
    countDown(state.groupTimer, thinkTime);
    countDown(state.groundTimer, thinkTime);
    countDown(state.dungeonPause, thinkTime);

    if (state.plan.role == Role::Solo)
        noteSoloTime(bot, state, thinkTime);

    if (handleDeath(bot, state, thinkTime))
    {
        // a journey starts over from where the bot comes back to life
        if (!state.hasHome && !bot.isOnTaxi())
            state.travel = TravelState{};

        return;
    }

    Plan const& plan = state.plan;

    updateCensus(bot, state);

    // once per session: the level of the place, the spells and equipment for it
    if (!state.prepared)
    {
        if (bot.isInCombat())
        {
            grindStep(bot, state, false, false);
            return;
        }

        const bool isEarned = worldConfig.bots.earnedProgress;
        if (!isEarned && bot.getLevel() != plan.level)
            s_world.prepareCharacter(bot, plan.level);

        // its professions, with the skill and the recipes of its level
        sBotProfession.prepare(bot, state);
        sBotUpkeep.prepare(bot, state);

        // logs in rested, whatever state it was saved in
        if (!isEarned)
        {
            bot.setHealth(bot.getMaxHealth());
            if (bot.getPowerType() == POWER_TYPE_MANA)
                bot.setPower(POWER_TYPE_MANA, bot.getMaxPower(POWER_TYPE_MANA));
        }

        state.prepared = true;
        state.talentKey = 0;
        state.gearKey = 0;
        state.spellLevel = 0;
        state.travelTimer = 120000 + Util::getRandomUInt(480000);
        state.chatTimer = 30000 + Util::getRandomUInt(600000);
        state.bagTimer = 30000;
    }

    // talents for its level and its role, before the equipment: some of it needs them
    sBotTalents.update(bot, state);

    // Equipment for its level, its class and its role: when it has none yet, and again when its
    // role or its kind of play changed. What it wears and what is as good stays.
    if (!worldConfig.bots.earnedProgress)
    {
        Bots::GearTier tier = Bots::GearTier::World;
        if (plan.role == Role::Raid)
            tier = Bots::GearTier::TopRaid;
        else if (plan.role == Role::Dungeon)
            tier = Bots::GearTier::Instance;

        const uint8_t gearKey = static_cast<uint8_t>(1 + static_cast<uint8_t>(state.combatRole) * 4 + static_cast<uint8_t>(tier));
        if (state.gearKey != gearKey && !bot.isInCombat())
        {
            const bool isFirst = state.gearKey == 0;
            state.gearKey = gearKey;
            s_world.equip(bot, state.combatRole, tier);

            // new equipment, more health: it starts rested, and with the money of its level
            if (isFirst)
            {
                sBotFood.giveStartMoney(bot);
                sBotFood.giveStartItems(bot);
                sBotSurvival.giveStartItems(bot);
                bot.setHealth(bot.getMaxHealth());
                if (bot.getPowerType() == POWER_TYPE_MANA)
                    bot.setPower(POWER_TYPE_MANA, bot.getMaxPower(POWER_TYPE_MANA));
            }
        }
    }

    // (a bot that is still on its way to its city does not queue: a battleground would take
    // it out of a flight or off a ship)
    if (plan.role == Role::Pvp && (state.hasHome || !worldConfig.bots.publicTransport) && updatePvp(bot, state, thinkTime))
        return;

    // not where it belongs (the first login of a character that was somewhere else)
    const bool inDungeon = (plan.role == Role::Dungeon || plan.role == Role::Raid) && bot.GetMapId() == plan.dungeonMap;
    if (!state.hasHome)
    {
        // a journey that has begun is made to its end: a flight passes over many places
        const bool onJourney = worldConfig.bots.publicTransport && s_travel.isActive(state.travel);
        if (inDungeon || worldConfig.bots.earnedProgress || (!onJourney && bot.GetMapId() == plan.homeMap && distance2d(bot.GetPosition(), plan.home) < 1500.0f))
        {
            state.travel = TravelState{};
            state.home = bot.GetPosition();
            state.hasHome = true;
        }
        else
        {
            goHome(bot, state, thinkTime);
            return;
        }
    }

    if (sBotDuel.step(bot, state))
        return;

    // the moment after a fight, or a dance with a player
    if (sBotHuman.pauseStep(bot, state))
        return;

    // Sits down to eat and drink like a player after a fight. Food gives back about four
    // percent of health and mana with every bite.
    //
    // A group in a dungeon goes on when everybody is rested: there a member sits down as soon
    // as it is below what the tank waits for, a healer with more of its mana left.
    const bool inGroup = inDungeon && isInDungeonGroup(bot, state);
    if (state.restedNext && bot.isInCombat())
        state.restedNext = false;

    if (state.wipeNoted && bot.isAlive())
        state.wipeNoted = false;

    // (one that hunts alone has nobody who heals it in the next fight)
    const bool isAlone = plan.role == Role::Solo && bot.getGroup() == nullptr;
    uint8_t restHealth = isAlone ? worldConfig.bots.soloHealthPercent : 60;
    uint8_t restMana = isAlone ? worldConfig.bots.soloManaPercent : 30;
    if (inGroup)
    {
        restHealth = std::max(restHealth, worldConfig.bots.pullHealthPercent);
        if (state.combatRole == CombatRole::Healer)
            restMana = std::max(restMana, worldConfig.bots.pullManaPercent);

        // The group has wiped: the next try is made rested, not just rested enough. Only the
        // next one: a group that eats itself full before every pack of the rest of its visit
        // pulls a fraction of what it could.
        if (state.restedNext)
        {
            restHealth = std::max<uint8_t>(restHealth, 95);
            restMana = std::max<uint8_t>(restMana, 90);
        }
        else if (!bot.isInCombat() && (bot.getHealthPct() < 90 || (bot.getPowerType() == POWER_TYPE_MANA && bot.getPowerPct(POWER_TYPE_MANA) < 85)))
        {
            // A boss, a big pack or the place of the last wipe is next: the one who goes first
            // waits for everybody to be rested, whatever its role, and so everybody rests.
            // (asked only by one that is below that)
            bool isRestedPull = state.restedPull;
            if (!state.leadsNow)
            {
                bool leads = false;
                Player* guide = dungeonGuide(bot, state, leads);
                isRestedPull = guide != nullptr && waitsForRested(*guide);
            }

            if (isRestedPull)
            {
                restHealth = std::max<uint8_t>(restHealth, 90);
                restMana = std::max<uint8_t>(restMana, 85);
            }
        }
    }

    if (bot.getHealthPct() >= restHealth)
        state.healWait = 0;

    if (state.sitting)
    {
        // the one it follows fights: up, the meal is over
        bool isCalled = false;
        if (inGroup && state.eating && !bot.isInCombat())
        {
            bool leads = false;
            Player* guide = dungeonGuide(bot, state, leads);
            isCalled = guide != nullptr && guide->isAlive() && guide->isInCombat();
        }

        if (!bot.isInCombat() && state.eating && !isCalled)
        {
            // It eats and drinks, see BotFood.hpp: the core gives health and mana while the
            // meal lasts. Nothing is set here.
            const bool usesMana = bot.getPowerType() == POWER_TYPE_MANA;
            // (in a group until it is over what the group pulls with, with a little to spare:
            // a meal that is eaten to its end costs the group half a minute per pack)
            const uint32_t fullHealth = inGroup ? std::min<uint32_t>(100, restHealth + 8u) : std::max<uint32_t>(90, restHealth);
            const uint32_t fullMana = inGroup ? std::min<uint32_t>(100, restMana + (restMana >= 85 ? 5u : 15u)) : std::max<uint32_t>(85, restMana);
            const bool wantsHealth = bot.getHealthPct() < fullHealth;
            const bool wantsMana = usesMana && bot.getPowerPct(POWER_TYPE_MANA) < fullMana;

            // Not for ever: one that has nothing to eat or drink gets up after a while when it
            // has half of what it sat down for, and so does not hold up its group.
            state.food.restTimer += thinkTime;
            const bool isPatient = state.food.restTimer < RestPatience || bot.getHealthPct() < restHealth / 2
                || (usesMana && bot.getPowerPct(POWER_TYPE_MANA) < restMana / 2);

            if ((wantsHealth || wantsMana) && isPatient)
            {
                sBotFood.restStep(bot, state, wantsHealth, wantsMana);

                if (inGroup && state.leadsNow)
                    m_groupTime[TimeRest] += thinkTime;
                return;
            }

            if (wantsHealth || wantsMana)
                state.food.restOver = true;
        }

        // a bot that sits in a city gets up when its pause is over
        if (!bot.isInCombat() && !state.eating && state.idleTimer != 0)
        {
            chatter(bot, state);
            return;
        }

        state.eating = false;
        state.retreatTimer = 0;
        state.food.restTimer = 0;
        state.food.noFoodCounted = false;
        state.food.causeCounted = 0;
        setSitting(bot, state, false);
    }
    else if (!bot.isInCombat() && state.targetGuid == 0
        && (!isAlone || state.lootGuid == 0)    // what it has killed first, then the meal
        && (bot.getHealthPct() < restHealth || (bot.getPowerType() == POWER_TYPE_MANA && bot.getPowerPct(POWER_TYPE_MANA) < restMana))
        && (!state.food.restOver || bot.getHealthPct() < restHealth / 2 || (bot.getPowerType() == POWER_TYPE_MANA && bot.getPowerPct(POWER_TYPE_MANA) < restMana / 2)))
    {
        // Only its health is low and the healer of its group has mana: the healer does it,
        // which is faster than a meal. For a moment, then it eats after all.
        const bool isManaLow = bot.getPowerType() == POWER_TYPE_MANA && bot.getPowerPct(POWER_TYPE_MANA) < restMana;
        if (inGroup && state.combatRole != CombatRole::Healer && !isManaLow && bot.getHealthPct() >= restHealth / 2
            && state.healWait < HealWaitLimit && hasHealerWithMana(bot, state))
        {
            state.healWait += thinkTime;
        }
        else
        {
            // in a dungeon not where the next pack sees it: back the way it came first
            if (inGroup && retreatToRest(bot, state, thinkTime))
                return;

            if (!bot.movespline->Finalized())
                bot.stopMoving();

            setMounted(bot, state, false);
            state.eating = true;
            setSitting(bot, state, true);
            return;
        }
    }

    // Between two fights: a mage makes water and food when it has run low, and hands some
    // to a member of its group that has none. Both look once in a while only.
    if (!bot.isInCombat() && state.targetGuid == 0 && !state.sitting)
    {
        if (sBotFood.conjureStep(bot, state))
            return;

        if (sBotFood.shareStep(bot, state))
            return;
    }

    if (isClassPlay())
    {
        if (state.roleTimer == 0)
        {
            state.roleTimer = 10000;
            updateCombatRole(bot, state);
        }

        // A healer heals whenever a member next to it is hurt: in a fight and outside of one,
        // with or without a victim of its own.
        if (state.combatRole == CombatRole::Healer && !state.partyGuids.empty() && !state.sitting && !state.mounted && !bot.isCastingSpell())
        {
            if (state.book.level != bot.getLevel())
                Bots::buildSpellBook(bot, state.book);

            const UpkeepResult healed = Bots::castGroupHeal(bot, state);
            if (healed == UpkeepResult::Cast)
            {
                ++m_casts;
                return;
            }

            // stands still now, the heal comes with the next decision
            if (healed == UpkeepResult::Waiting)
                return;
        }

        // a cast from the last look (a heal, a resurrection) is not walked out of
        if (!bot.isInCombat() && state.targetGuid == 0 && !state.sitting && bot.isCastingSpell())
            return;

        // between the fights: stance, buffs, pet, heals for the party, a resurrection
        if (state.upkeepTimer == 0 && !bot.isInCombat() && state.targetGuid == 0 && !state.sitting && !state.mounted)
        {
            state.upkeepTimer = 3000;

            if (state.book.level != bot.getLevel())
                Bots::buildSpellBook(bot, state.book);

            const UpkeepResult result = Bots::castUpkeep(bot, state);
            if (result == UpkeepResult::Cast)
            {
                ++m_casts;
                state.upkeepTimer = 1500;
                return;
            }

            // stands still now, the cast comes with the next decision
            if (result == UpkeepResult::Waiting)
            {
                state.upkeepTimer = 0;
                return;
            }
        }
    }

    // in the group of a player the bot goes where the player goes, see BotSocial.hpp
    if (sBotSocial.step(bot, state, thinkTime))
        return;

    // The dungeon finder: the queue, the offered group, the way in and out. In the dungeon
    // the plan of the bot is the plan of a dungeon party, see BotDungeonFinder.hpp.
    if (sBotDungeonFinder.step(bot, state, thinkTime))
        return;

    // who does not hunt alone buys its food and drink at a vendor too (a bot that hunts
    // alone does it where it sells, see updateSolo())
    if (plan.role != Role::Solo && foodTrip(bot, state))
        return;

    switch (plan.role)
    {
        case Role::Solo:
            updateSolo(bot, state, thinkTime, true);
            break;

        case Role::City:
        case Role::Pvp:
            updateCity(bot, state);
            break;

        case Role::Party:
            if (plan.leaderGuid == bot.getGuidLow())
            {
                if (state.partyTimer == 0)
                {
                    state.partyTimer = 10000;
                    formParty(bot, state);
                }
                updateSolo(bot, state, thinkTime, false);
            }
            else if (Player* leader = playerOnSameMap(bot, plan.leaderGuid); leader != nullptr && !isOnErrand(*leader))
            {
                updateMember(bot, state, *leader);
            }
            else
            {
                // the leader is not here (yet): hunt on the spot
                if (!grindStep(bot, state, true, false))
                    wander(bot, state);
            }
            break;

        case Role::Dungeon:
        case Role::Raid:
            if (plan.leaderGuid == bot.getGuidLow())
                updateDungeonLeader(bot, state, thinkTime);
            else
                updateDungeonMember(bot, state, thinkTime);
            break;

        default:
            break;
    }
}

bool BotMgr::handleDeath(Player& bot, BotState& state, uint32_t thinkTime)
{
    if (bot.isAlive())
    {
        state.deadTimer = 0;
        state.ghostTimer = 0;
        state.repopAsked = false;
        state.bgSpiritAsked = false;
        state.wipeSeen = 0;
        state.deadCalm = 0;
        return false;
    }

    // saved dead when the server stopped: up again, this is not a death of this run
    if (!state.prepared && state.deadTimer == 0)
    {
        bot.setResurrect();
        return true;
    }

    if (state.deadTimer == 0)
    {
        ++m_deaths;
        ++m_deathsByRole[static_cast<size_t>(state.plan.role)];
        if (!state.hasHome)
            ++m_deathsOnTheWay;
        noteSoloDeath(bot, state);

        // The first of its group to die in a fight with a boss: told when the group wipes there.
        state.diedFirstAtBoss = false;
        if (isInDungeonGroup(bot, state))
        {
            bool isFirst = true;
            for (const uint64_t guid : state.partyGuids)
            {
                Player* member = bot.getWorldMapPlayer(guid);
                if (member != nullptr && member->IsInWorld() && !member->isAlive())
                    isFirst = false;
            }

            if (isFirst)
            {
                thread_local std::vector<Creature*> s_around;
                s_around.clear();
                bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), GroupFightRange, s_around);
                for (Creature* creature : s_around)
                {
                    if (creature != nullptr && creature->IsInWorld() && creature->isAlive() && creature->isInCombat() && Bots::isBoss(*creature))
                        state.diedFirstAtBoss = true;
                }
            }
        }

        bot.eventAttackStop();
        state.targetGuid = 0;
        closeLoot(bot, state);
        state.lootGuid = 0;
        state.travelling = false;
        state.errand = 0;
        setMounted(bot, state, false);
        state.sitting = false;
    }

    state.deadTimer += thinkTime;

    // in a battleground: to the graveyard, where the spirit guide brings everybody back
    // every half minute
    if (Battleground* battleground = bot.getBattleground())
    {
        if (battleground->isArena())
            return true;

        if (!battleground->hasStarted() || battleground->hasEnded() || state.deadTimer > 75000)
        {
            if (state.deadTimer >= 5000)
                bot.setResurrect();
            return true;
        }

        if (bot.getDeathState() == JUST_DIED)
        {
            if (state.deadTimer >= 2000 && !state.repopAsked)
            {
                state.repopAsked = true;

                WorldMap* map = bot.getWorldMap();
                const uint32_t guidLow = bot.getGuidLow();
                map->queueMapTask([map, guidLow]()
                {
                    Player* player = sObjectMgr.getPlayer(guidLow);
                    if (player != nullptr && player->IsInWorld() && player->getWorldMap() == map && player->getDeathState() == JUST_DIED)
                        player->repopRequest();
                });
            }
            return true;
        }

        if (!state.bgSpiritAsked)
        {
            state.bgSpiritAsked = true;
            battleground->queueAtNearestSpiritGuide(&bot, nullptr);
        }
        return true;
    }

    // in the group of a player: it takes the resurrection of the player, its body waits for it
    if (sBotSocial.handleDeath(bot, state))
        return true;

    // Class play: a member of the party that stands next to the body casts its resurrection,
    // the bot takes it where it lies. Without one, or when it takes too long, as before.
    if (isClassPlay() && bot.getDeathState() == JUST_DIED)
    {
        if (bot.getResurrecterGuid() != 0)
        {
            // no place to be brought to was set with the offer
            bot.setResurrecterGuid(0);
            bot.resurrect();
            return true;
        }

        // a group in a dungeon: nobody stands up in the middle of the fight
        if (isInDungeonGroup(bot, state))
            return handleDungeonDeath(bot, state, thinkTime);

        if (state.deadTimer < 25000 && Bots::hasResurrectorNear(bot, state))
            return true;
    }

    // in a dungeon somebody of the party brings it back
    if (!onContinent(bot))
    {
        if (state.deadTimer >= 8000)
            bot.setResurrect();
        return true;
    }

    if (bot.getDeathState() == JUST_DIED)
    {
        if (state.deadTimer >= 3000 && !state.repopAsked)
        {
            // releases the spirit: a corpse stays and the ghost stands at the graveyard. It moves
            // the player, so it runs between two updates of the map.
            state.repopAsked = true;

            WorldMap* map = bot.getWorldMap();
            const uint32_t guidLow = bot.getGuidLow();
            map->queueMapTask([map, guidLow]()
            {
                Player* player = sObjectMgr.getPlayer(guidLow);
                if (player != nullptr && player->IsInWorld() && player->getWorldMap() == map && player->getDeathState() == JUST_DIED)
                    player->repopRequest();
            });
        }
        else if (state.deadTimer >= 30000)
        {
            bot.setResurrect();
        }
        return true;
    }

    // a ghost: back to the corpse
    if (state.ghostTimer == 0)
    {
        state.ghostLastPos = bot.GetPosition();
        state.ghostStuckTimer = 0;
    }

    state.ghostTimer += thinkTime;

    if (!bot.hasCorpseData() || bot.getCorpseMapId() != bot.GetMapId() || state.ghostTimer > 240000)
    {
        bot.setResurrect();
        return true;
    }

    const LocationVector corpse = bot.getCorpseLocation();
    if (distance2d(bot.GetPosition(), corpse) < 25.0f)
    {
        // the corpse can be taken back half a minute after the death
        if (state.ghostTimer >= 32000)
        {
            bot.resurrect();
            bot.setHealth(bot.getMaxHealth() / 4 * 3);
            ++m_corpseRuns;
        }
        return true;
    }

    travelStep(bot, state, corpse);

    // no way for the ghost (over water, into a building): as after the longest time for the way
    if (BotWalk::isClosed(state.walk, bot.GetMapId(), corpse) && !worldConfig.bots.teleportFallback)
    {
        bot.setResurrect();
        return true;
    }

    // a ghost that does not get ahead is put next to its corpse
    state.ghostStuckTimer += thinkTime;
    if (state.ghostStuckTimer >= 8000)
    {
        if (worldConfig.bots.teleportFallback && distance2d(bot.GetPosition(), state.ghostLastPos) < 5.0f)
            bot.teleport(corpse, bot.getWorldMap());

        state.ghostLastPos = bot.GetPosition();
        state.ghostStuckTimer = 0;
    }

    return true;
}

bool BotMgr::grindStep(Player& bot, BotState& state, bool searchNew, bool elitesToo)
{
    // attacked while it looted: the corpse is closed, it comes back to it after the fight
    if (bot.isInCombat())
        closeLoot(bot, state);

    if (state.spellLevel != bot.getLevel())
        rebuildSpells(bot, state);

    const bool classPlay = isClassPlay();
    if (classPlay && state.book.level != bot.getLevel())
        Bots::buildSpellBook(bot, state.book);

    // low on health: a healing spell on itself, when it has one (class play: see castInFight())
    if (!classPlay && bot.getHealthPct() < 40 && state.healTimer == 0 && !bot.isCastingSpell())
    {
        for (SpellInfo const* spell : state.healSpells)
        {
            if (bot.castSpell(&bot, spell, false) == SPELL_CAST_SUCCESS)
            {
                ++m_casts;
                state.healTimer = 6000;
                return true;
            }
        }
        state.healTimer = 2000;
    }

    // potions, trinkets, the abilities of its race, and away when the fight is lost
    if (sBotSurvival.step(bot, state))
    {
        setSitting(bot, state, false);
        if (classPlay)
            updatePet(bot, state, nullptr);
        return true;
    }

    Unit* victim = state.targetGuid != 0 ? bot.getWorldMapUnit(state.targetGuid) : nullptr;
    if (victim != nullptr && victim->isDead())
    {
        if (victim->isCreature() && victim->isTaggedByPlayerOrItsGroup(&bot))
        {
            ++m_kills;

            // (one that hunts alone: its memory is told of the fight and of the kill at its hunting ground)
            if (state.plan.role == Role::Solo)
            {
                ++state.goals.kills;
                noteSoloKill(bot, state, *static_cast<Creature*>(victim));
            }

            // (a boss a bot kills outside of a group that plays a dungeon; such a group
            // counts its bosses at one place, see findPull())
            if (Bots::isBoss(*victim) && !isInDungeonGroup(bot, state))
                ++m_bossKills;

            sBotProfession.onKill(bot, state, *static_cast<Creature*>(victim));
            if (static_cast<Creature*>(victim)->HasLootForPlayer(&bot))
            {
                state.lootGuid = victim->getGuid();
                state.lootTimer = 15000;
            }
        }
        else if (victim->isPlayer())
        {
            ++m_pvpKills;
        }
        victim = nullptr;
    }
    else if (victim != nullptr && (!bot.isValidAttackableTarget(victim) || bot.CalcDistance(victim) > worldConfig.bots.leashRange))
    {
        victim = nullptr;
    }
    else if (victim != nullptr && BotWalk::isClosed(state.shortWalk, victim->getGuid()))
    {
        // It did not get to it: on a ledge, behind a fence. What can hit the bot from there is
        // run from when it is alone, else it goes on with something else.
        if (victim->isInCombat() && victim->getTargetGuid() == bot.getGuid())
            sBotSurvival.runFromUnreachable(bot, state);
        victim = nullptr;
    }

    if (victim == nullptr && state.targetGuid != 0)
    {
        state.targetGuid = 0;
        bot.eventAttackStop();
        bot.setTargetGuid(0);
    }

    if (victim == nullptr)
    {
        if (state.lootGuid != 0 && !bot.isInCombat() && tryLoot(bot, state))
            return true;

        // a node on the way, the hide of what was killed: before the next creature
        if (!bot.isInCombat() && sBotProfession.gatherStep(bot, state))
        {
            setSitting(bot, state, false);
            setMounted(bot, state, false);
            return true;
        }

        // a group in a dungeon fights what fights the group, and nothing else (see leadDungeon())
        if (classPlay && !searchNew && isInDungeonGroup(bot, state))
            victim = findGroupTarget(bot, state);
        else
            victim = findTarget(bot, !searchNew, elitesToo);

        if (victim != nullptr)
            state.targetGuid = victim->getGuid();
    }

    if (classPlay)
        updatePet(bot, state, victim);

    if (victim == nullptr)
        return false;

    state.food.restOver = false;

    // out of what an enemy has put on the ground, in a dungeon and now and then
    if (classPlay && state.groundTimer == 0 && bot.isInCombat() && !onContinent(bot))
    {
        state.groundTimer = 1000;
        if (leaveGround(bot, state))
            return true;
    }

    // since when it fights this one: what the bots learn of a creature has the length of the fight
    if (state.memoryFightGuid != victim->getGuid())
    {
        state.memoryFightGuid = victim->getGuid();
        state.memoryFightAt = Util::getMSTime();
    }

    setSitting(bot, state, false);
    setMounted(bot, state, false);
    if (classPlay)
        fightClassPlay(bot, state, *victim);
    else
        fight(bot, state, *victim);
    return true;
}

void BotMgr::updateSolo(Player& bot, BotState& state, uint32_t thinkTime, bool errands)
{
    if (errands)
        watchActivity(bot, state, thinkTime);

    // (its way to a vendor was given up for something else)
    if (state.food.soloTrip && (state.errand != 1 || !state.travelling))
    {
        state.food.soloTrip = false;
        sBotFood.noteTripReplaced();
    }

    // now and then somebody is away from the keyboard
    if (errands && sBotHuman.breakStep(bot, state))
    {
        sBotDuel.challengeStep(bot, state);
        return;
    }

    // now and then it fishes where it is
    if (sBotFishing.step(bot, state, errands && !state.travelling && state.errand == 0))
        return;

    // Nothing to eat or to drink: to a vendor first. Asked before the next creature is picked
    // and before its quests, else a bot between many creatures never leaves and rests
    // without food for ever.
    if (errands && state.errand == 0 && !state.travelling && state.targetGuid == 0 && state.lootGuid == 0
        && !bot.isInCombat() && startFoodErrand(bot, state))
        return;

    // Broken equipment, full bags, a lesson: before the next creature too, for the same reason.
    if (errands && state.errand == 0 && !state.travelling && state.targetGuid == 0 && state.lootGuid == 0
        && !bot.isInCombat() && errandStep(bot, state))
        return;

    // Its quests: to the giver, to where the creatures of a quest live, to who takes the quest.
    // Asked before the next creature is picked, else a bot between many creatures never leaves.
    if (errands && state.errand == 0 && !state.travelling && !state.anchored && state.targetGuid == 0 && state.lootGuid == 0
        && !bot.isInCombat() && sBotQuest.step(bot, state))
        return;

    // on the road only what attacks is fought
    if (grindStep(bot, state, !state.travelling, false))
    {
        state.goals.huntless = 0;
        return;
    }

    if (state.travelling)
    {
        if (state.upkeep.isHearthing)
        {
            const uint32_t now = Util::getMSTime();
            const bool hasArrived = distance2d(bot.GetPosition(), state.travelTarget) <= HearthArrival;
            if (bot.isCastingSpell())
                state.upkeep.hearthCastAt = now;

            // (the teleport comes a moment after the end of the cast)
            if (!hasArrived && now - state.upkeep.hearthCastAt < HearthDelay)
                return;

            // Interrupted: it is still where it was. Not all the way home on foot, the next
            // look at its equipment tries again or picks the nearest town.
            state.upkeep.isHearthing = false;
            if (!hasArrived)
            {
                state.travelling = false;
                state.errand = 0;
                endGoal(bot, state, false);
                return;
            }
        }

        rideTo(bot, state, state.travelTarget);

        if (!travelStep(bot, state, state.travelTarget))
        {
            // No way there: it goes on with something else where it is. Its next plan leaves
            // the place out as long as it is closed.
            if (!BotWalk::isClosed(state.walk, bot.GetMapId(), state.travelTarget))
                return;

            if (state.food.soloTrip)
            {
                state.food.soloTrip = false;
                sBotFood.noteNoTown(state);
                sBotFood.noteTripGivenUp();
            }
            endGoal(bot, state, false);
            state.errand = 0;
            state.travelling = false;
            setMounted(bot, state, false);
            state.home = bot.GetPosition();
            state.groundSince = 0;
            return;
        }

        state.travelling = false;
        setMounted(bot, state, false);
        state.home = bot.GetPosition();
        state.groundSince = 0;

        if (state.errand == 1)
        {
            // It came for food: it stands at the vendor now and buys, before the auction
            // house and the mailbox take it away from it. (Once more after it has sold.)
            if (state.food.soloTrip)
            {
                state.food.soloTrip = false;
                sBotFood.noteTripArrived();
                sBotFood.buyNear(bot, state);
            }

            // It came for a lesson or a mount: it stands before the one who has it. Who came for
            // something else learns what there is to learn here too.
            const bool hasLearned = worldConfig.bots.trainerTrips && sBotTraining.learnNear(bot, state) != 0;
            const bool wantedLesson = state.goals.current == GoalKind::Train || state.goals.current == GoalKind::BuyMount;
            endGoal(bot, state, !wantedLesson || hasLearned);

            // its materials from the bank, when there is a banker
            sBotUpkeep.takeFromBank(bot, state);

            // in the town: a crafter works first, what it makes is sold with the rest
            state.errand = 4;
            sBotProfession.beginVisit(bot, state);
        }
        else
        {
            state.errand = 0;
            ++m_journeys;
        }
        return;
    }

    if (state.errand == 4)
    {
        if (sBotProfession.craftStep(bot, state))
            return;

        // the auction house and the mailbox when there are any, then sell, repair, look around
        if (!sBotAuction.beginVisit(bot, state))
            sellAndRepair(bot);

        ++m_townVisits;
        state.errand = 2;
        state.errandTimer = 20000 + Util::getRandomUInt(40000);
        return;
    }

    if (state.errand == 2)
    {
        // what the auction house did not take goes to the vendor
        if (state.auction.stage != AuctionStage::None)
        {
            if (sBotAuction.step(bot, state))
                return;

            sellAndRepair(bot);
        }

        if (state.errandTimer != 0)
        {
            chatter(bot, state);
            return;
        }

        // with the money of what it sold: food and drink from a vendor here, then a bag
        sBotFood.buyNear(bot, state);
        sBotUpkeep.visitTown(bot);
        sBotUpkeep.bringToBank(bot, state);

        state.errand = 3;
        state.travelling = true;
        state.travelTarget = state.huntingGround;
        return;
    }

    // nothing to hunt here, or not enough for all who hunt here: not for minutes
    // (the places of a quest change by themselves, see BotQuest::work())
    if (!state.anchored && !state.quest.atSite)
    {
        state.goals.huntless += thinkTime;
        if (state.goals.huntless >= HuntlessTime)
        {
            state.goals.huntless = 0;
            state.travelTimer = 0;
        }
    }

    // the creatures here are known by now: on to the next place
    if (state.travelTimer == 0 && !state.anchored)
    {
        state.travelTimer = 240000 + Util::getRandomUInt(480000);

        std::mt19937 rng(Util::getRandomUInt(0x7FFFFFFF));
        if (GrindSpot const* next = preferGround(bot, state.plan.teamBit, rng))
        {
            state.travelling = true;
            state.travelTarget = next->pos;
            state.hasGroundSpot = true;
            state.groundSpot = next->pos;
            return;
        }
    }

    chatter(bot, state);
    wander(bot, state);
}

void BotMgr::updateCity(Player& bot, BotState& state)
{
    if (sBotFishing.step(bot, state, !state.travelling && state.idleTimer == 0 && state.auction.stage == AuctionStage::None && state.profession.craft == CraftStage::None))
        return;

    if (grindStep(bot, state, false, false))
        return;

    if (state.travelling)
    {
        if (travelStep(bot, state, state.travelTarget))
        {
            state.travelling = false;
            state.idleTimer = 15000 + Util::getRandomUInt(75000);
            if (Util::getRandomUInt(4) == 0)
                setSitting(bot, state, true);
        }
        else if (BotWalk::isClosed(state.walk, bot.GetMapId(), state.travelTarget))
        {
            state.travelling = false;
            state.idleTimer = 5000;
        }
        return;
    }

    if (state.idleTimer != 0)
    {
        if (!sBotDuel.challengeStep(bot, state))
            chatter(bot, state);
        return;
    }

    // now and then a crafter makes something of what it has
    if (state.auction.stage == AuctionStage::None)
    {
        sBotProfession.beginCityVisit(bot, state);
        if (sBotProfession.craftStep(bot, state))
            return;
    }

    // now and then to the auction house and the mailbox of the city, then to a vendor
    if (state.auction.stage != AuctionStage::None || sBotAuction.beginCityVisit(bot, state))
    {
        if (sBotAuction.step(bot, state))
            return;

        sellAndRepair(bot);
    }

    if (state.plan.cityPoints.empty())
        return;

    // to the next vendor, trainer, banker: a few steps beside it
    const LocationVector& point = state.plan.cityPoints[Util::getRandomUInt(static_cast<uint32_t>(state.plan.cityPoints.size()) - 1)];
    state.travelTarget = LocationVector(point.x + Util::getRandomFloat(-4.0f, 4.0f), point.y + Util::getRandomFloat(-4.0f, 4.0f), point.z, 0.0f);
    state.travelling = true;
    setSitting(bot, state, false);
}

void BotMgr::updateMember(Player& bot, BotState& state, Player& leader)
{
    // what the leader fights is fought first
    // (class play: the tank already when the leader picked it, the leader waits for the tank)
    const bool goesFirst = isClassPlay() && state.combatRole == CombatRole::Tank;
    if (state.targetGuid == 0 && (leader.isInCombat() || goesFirst) && leader.getTargetGuid() != 0)
    {
        Unit* target = bot.getWorldMapUnit(leader.getTargetGuid());
        if (target != nullptr && target->isAlive() && bot.isValidAttackableTarget(target) && bot.CalcDistance(target) < worldConfig.bots.leashRange)
            state.targetGuid = target->getGuid();
    }

    if (grindStep(bot, state, false, true))
        return;

    const float distance = bot.CalcDistance(&leader);
    if (distance > FarBehind || BotWalk::isClosed(state.shortWalk, leader.getGuid()))
    {
        catchUp(bot, state, leader);
        return;
    }
    state.isCatchingUp = false;
    state.isLeftBehind = false;

    // rides when the leader rides, and stays on the mount beside it
    setMounted(bot, state, leader.isMounted() && (distance > 8.0f || state.mounted));

    // (the spell of the mount ends when it walks)
    if (bot.isCastingSpell())
        return;

    if (distance > 9.0f)
        moveNear(bot, state, leader, 4.0f);
    else
        chatter(bot, state);
}

// Far behind the one it follows, or the short way to it does not work: it goes after it like a
// player, by road, on its mount and around what is in the way. It is not put there, unless the
// owner of the server wants that (BotTravel, TeleportFallback).
void BotMgr::catchUp(Player& bot, BotState& state, Player& leader)
{
    LocationVector there = leader.GetPosition();
    const LocationVector own = bot.GetPosition();

    // over its head: to the ground below it
    if (leader.IsFlying() || leader.isOnTaxi())
    {
        const float ground = leader.getMapHeight(there, true, 500.0f);
        if (ground > -5000.0f)
            there.z = ground;
    }

    // The aim stays where it is while the other one goes on: with a new one at every look
    // nothing would notice that the bot does not get ahead.
    const float moved = distance2d(state.catchUpGoal, there);
    const bool isClosed = BotWalk::isClosed(state.walk, bot.GetMapId(), state.catchUpGoal);
    if (!state.isCatchingUp || state.catchUpMap != bot.GetMapId() || (isClosed && moved > CatchUpMoved)
        || (!isClosed && (distance2d(own, state.catchUpGoal) < CatchUpNear || moved > own.getExactDist(state.catchUpGoal) / 2.0f)))
    {
        if (!state.isCatchingUp)
            ++m_catchUps;

        state.isCatchingUp = true;
        state.catchUpMap = bot.GetMapId();
        state.catchUpGoal = there;
    }

    state.isLeftBehind = BotWalk::isClosed(state.walk, bot.GetMapId(), state.catchUpGoal);
    if (state.isLeftBehind)
        return;

    rideTo(bot, state, state.catchUpGoal);
    travelStep(bot, state, state.catchUpGoal);
}

void BotMgr::updateDungeonLeader(Player& bot, BotState& state, uint32_t thinkTime)
{
    Plan const& plan = state.plan;
    const bool inside = bot.GetMapId() == plan.dungeonMap;

    if (state.partyTimer == 0)
    {
        state.partyTimer = 10000;
        formParty(bot, state);
    }

    if (inside)
    {
        if (state.dungeonStage != 2)
        {
            state.dungeonStage = 2;
            state.home = bot.GetPosition();
            ++m_dungeonEntries;

            // The dungeon the party comes into has its last boss dead: it is an old one that
            // the reset did not make new (the party was bound to it when the server started,
            // a member was still inside, or it is a raid, which a leader cannot reset). Out
            // again and once more. After a few times the party stays outside and hunts there.
            if (isClassPlay())
            {
                if (isLastBossDead(bot))
                {
                    if (state.staleEntries < 255)
                        ++state.staleEntries;

                    state.dungeonClosed = state.staleEntries >= 3;
                    state.dungeonQuit = true;
                }
                else
                {
                    state.staleEntries = 0;
                }
            }
        }

        // class play: the group plays the dungeon together
        if (isClassPlay())
        {
            // it got in: the next time it comes it may try again
            state.dungeonTries = 0;
            playDungeon(bot, state, thinkTime);
            return;
        }

        if (grindStep(bot, state, true, true))
            return;

        // nothing left here: on to the next group of creatures
        thread_local std::vector<Creature*> s_ahead;
        s_ahead.clear();
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), 150.0f, s_ahead);

        Creature* next = nullptr;
        float nearest = 1000.0f;
        for (Creature* creature : s_ahead)
        {
            if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet() || !bot.isValidAttackableTarget(creature))
                continue;

            if (std::fabs(creature->GetPositionZ() - bot.GetPositionZ()) > 25.0f)
                continue;

            const float distance = bot.CalcDistance(creature);
            if (distance < nearest)
            {
                nearest = distance;
                next = creature;
            }
        }

        if (next != nullptr)
            travelStep(bot, state, next->GetPosition());

        return;
    }

    // outside
    if (state.dungeonStage == 2)
    {
        state.dungeonStage = 0;
        state.dungeonTimer = 0;

        // Out of a dungeon that is finished or given up: a pause, then the dungeon is reset
        // and the party starts over.
        if (state.dungeonQuit)
        {
            state.home = bot.GetPosition();
            state.dungeonPause = 60000 + Util::getRandomUInt(60000);
            state.dungeonReset = true;
        }

        clearDungeonVisit(state);
    }

    if (grindStep(bot, state, false, false))
        return;

    if (state.dungeonPause != 0)
    {
        chatter(bot, state);
        return;
    }

    if (state.dungeonReset)
    {
        // what the leader of a party does in the menu of its portrait
        state.dungeonReset = false;

        WorldPacket noData;
        bot.getSession()->handleResetInstanceOpcode(noData);
    }

    state.dungeonTimer += thinkTime;

    if (state.dungeonStage == 0)
    {
        // goes in with a party of three or more, or after a while with whoever came
        Group* group = bot.getGroup();
        const bool enough = group != nullptr && group->MemberCount() >= (plan.role == Role::Raid ? 6u : 3u);

        // Class play: a dungeon is for a party with a tank, a healer and at least two more, a
        // raid for a raid group. What is less hunts in front of the door until it is complete.
        if (isClassPlay())
        {
            const bool hasTank = state.combatRole == CombatRole::Tank || state.tankGuid != 0;
            const bool hasHealer = state.combatRole == CombatRole::Healer || !state.healerGuids.empty();
            // ... and all of them at the door: nobody goes in before, and waits inside for a
            // tank that is still on its way
            const uint32_t needed = plan.role == Role::Raid ? RaidMinMembers : 4u;
            uint32_t atDoor = 1;
            bool isTankAtDoor = state.tankGuid == 0;
            bool isHealerAtDoor = state.combatRole == CombatRole::Healer;
            for (const uint64_t guid : state.partyGuids)
            {
                // (one that is inside already counts: the leader that fell out goes back to its party)
                Player* member = sObjectMgr.getPlayer(static_cast<uint32_t>(WoWGuid(guid).getCounter()));
                if (member == nullptr || !member->IsInWorld())
                    continue;

                const bool isInside = member->GetMapId() == plan.dungeonMap;
                if (!isInside && (member->getWorldMap() != bot.getWorldMap() || !member->isAlive() || bot.CalcDistance(member) > GatherRange))
                    continue;

                ++atDoor;
                if (guid == state.tankGuid)
                    isTankAtDoor = true;
                if (std::find(state.healerGuids.begin(), state.healerGuids.end(), guid) != state.healerGuids.end())
                    isHealerAtDoor = true;
            }

            const bool isFit = group != nullptr && group->MemberCount() >= needed && hasTank && hasHealer && atDoor >= needed && isTankAtDoor && isHealerAtDoor;

            // (for the counts of all groups)
            state.gatePhase = group != nullptr && group->MemberCount() >= needed && hasTank && hasHealer ? 1 : 0;
            state.gateMissing = static_cast<uint8_t>(atDoor < needed ? needed - atDoor : (isFit ? 0u : 1u));

            if (!isFit)
            {
                // The party is complete and does not get together: one is on a long way, or
                // far away at its body. After ten minutes who is missing is called to the door.
                if (group != nullptr && group->MemberCount() >= needed && hasTank && hasHealer && state.dungeonTimer >= SummonAfter)
                    summonMembers(bot, state);

                if (state.dungeonTimer >= 90000 && !grindStep(bot, state, true, false))
                    wander(bot, state);
                else if (state.dungeonTimer < 90000)
                    chatter(bot, state);
                return;
            }
        }

        if ((enough && state.dungeonTimer >= 15000) || state.dungeonTimer >= 90000)
        {
            if (state.dungeonTries >= 3)
            {
                state.gatePhase = 2;
                // the dungeon does not take this party: it hunts outside like every other party
                if (!grindStep(bot, state, true, false))
                    wander(bot, state);
                return;
            }

            // Class play: a party always begins in a new dungeon. It is made new when nobody
            // of the party is inside any more (the core does not reset a map with players),
            // right before the leader goes in: also the first time, when the group can still
            // be bound to the dungeon of an earlier run.
            if (isClassPlay())
            {
                if (state.dungeonClosed)
                {
                    if (!grindStep(bot, state, true, false))
                        wander(bot, state);
                    return;
                }

                bool isSomebodyInside = false;
                for (const uint64_t guid : state.partyGuids)
                {
                    Player* member = sObjectMgr.getPlayer(static_cast<uint32_t>(WoWGuid(guid).getCounter()));
                    if (member != nullptr && member->IsInWorld() && member->GetMapId() == plan.dungeonMap)
                        isSomebodyInside = true;
                }

                if (isSomebodyInside && state.dungeonTimer < MembersOutLimit)
                {
                    chatter(bot, state);
                    return;
                }
            }

            // the last steps are made on foot, the party follows
            if (!walkToDoor(bot, state, thinkTime))
                return;

            if (isClassPlay())
            {
                // what the leader of a party does in the menu of its portrait
                WorldPacket noData;
                bot.getSession()->handleResetInstanceOpcode(noData);
            }

            state.doorTimer = 0;
            ++state.dungeonTries;
            state.dungeonStage = 1;
            state.dungeonTimer = 0;
            queueTeleport(bot, plan.dungeonMap, 0, plan.dungeonEntrance, true);
        }
        else
        {
            chatter(bot, state);
        }
        return;
    }

    // on the way in: when it did not work, it starts over
    if (state.dungeonTimer >= 60000)
    {
        state.dungeonStage = 0;
        state.dungeonTimer = 0;
    }
}

void BotMgr::updateDungeonMember(Player& bot, BotState& state, uint32_t thinkTime)
{
    Plan const& plan = state.plan;

    if (bot.GetMapId() != plan.dungeonMap)
    {
        clearDungeonVisit(state);
    }
    else if (isClassPlay())
    {
        // class play: the group plays the dungeon together
        playDungeon(bot, state, thinkTime);
        return;
    }

    // (a leader on its way to a vendor is not followed: the party stays at the door)
    if (Player* leader = playerOnSameMap(bot, plan.leaderGuid); leader != nullptr && !isOnErrand(*leader))
    {
        updateMember(bot, state, *leader);
        return;
    }

    if (grindStep(bot, state, false, bot.GetMapId() == plan.dungeonMap))
        return;

    // The leader went in: after it, into its instance. The leader is on another map, only
    // where it is gets read here.
    if (bot.GetMapId() != plan.dungeonMap && bot.getGroup() != nullptr && state.enterTimer == 0)
    {
        Player* leader = sObjectMgr.getPlayer(plan.leaderGuid);
        if (leader != nullptr && leader->IsInWorld() && leader->GetMapId() == plan.dungeonMap && leader->GetInstanceID() > 0)
        {
            if (!walkToDoor(bot, state, thinkTime))
                return;

            state.doorTimer = 0;
            state.enterTimer = 30000;
            queueTeleport(bot, plan.dungeonMap, static_cast<uint32_t>(leader->GetInstanceID()), plan.dungeonEntrance, true);
            return;
        }
    }

    chatter(bot, state);
}

//////////////////////////////////////////////////////////////////////////////////////////
// A group in a dungeon
//
// One member goes first: the tank, or the leader of a party without one. It pulls one pack
// at a time and only when the group is ready for it. Everybody else follows it, fights what
// it fights and never starts a fight. Every bot decides for itself from what it reads of
// the other members on its map (where they are, their health, their target), nothing is
// written into the state of another bot.

bool BotMgr::isDungeonForBots(uint32_t mapId)
{
    return s_world.hasDungeon(mapId);
}

void BotMgr::clearDungeonVisit(BotState& state)
{
    state.avoidCount = 0;
    state.groupTimer = 0;
    state.groupWait = 0;
    state.absentWaited = false;
    state.restedNext = false;
    state.clearTimer = 0;
    state.stuckTimer = 0;
    state.walkGuid = 0;
    state.walkTimer = 0;
    state.skipGuids.fill(0);
    state.skipNext = 0;
    state.isCatchingUp = false;
    state.isLeftBehind = false;
    state.guideSeen = false;
    state.guideAway = 0;
    state.wipeSeen = 0;
    state.deadCalm = 0;
    state.wipes = 0;
    state.hasWipeSpot = false;
    state.bossKills = 0;
    state.bossGuids.fill(0);
    state.routeKilled.fill(0);
    state.routeSeen.fill(0);
    state.bossPulled.fill(0);
    state.bossPulledNext = 0;
    state.pullAt = 0;
    state.pullBoss = false;
    state.progressTimer = 0;
    state.patrolNear = false;
    state.patrolWait = 0;
    state.routeMissing.fill(0);
    state.bossWait = 0;
    state.hasPulled = false;
    state.pullCounted = false;
    state.visitStartedAt = 0;
    state.visitWipes = 0;
    state.visitNoted = false;
    state.visitExplores = false;
    state.hasPullPlace = false;
    state.pullFought = false;
    state.pullSize = 0;
    state.routeDone.fill(0);
    state.dungeonEvent = {};
    state.routeTarget = 0xFFFF;
    state.routeTimer = 0;
    state.routeBest = 0.0f;
    state.routeAims = false;
    state.routeAim = 0xFFFF;
    state.aimArrived = 0xFFFF;
    state.aimFar = false;
    state.aimFarAskedAt = 0;
    state.aimLastFor = 0xFFFF;
    state.aimWalked = 0;
    state.aimAskedAt = 0;
    state.aimWay = 0.0f;
    state.aimWayBest = 0.0f;
    state.pullGuid = 0;
    state.pullUnfought = false;
    state.pullRepeats = 0;
    state.restedPull = false;
    state.aimBlocked = 0xFFFF;
    state.healWait = 0;
    state.visitPulls = 0;
    state.absentTimer = 0;
    state.dungeonQuit = false;
    state.leadWalking = false;
    state.addsCounted = false;
    state.pullBackArmed = false;
    state.pullBackUntil = 0;
    state.skippedWipes = 0;
    state.lastBossKilled = false;
    state.leadsNow = false;
    state.timeKind = TimeOther;
    state.crumbCount = 0;
    state.crumbNext = 0;
    state.retreatTimer = 0;
}

bool BotMgr::isInDungeonGroup(Player& bot, BotState const& state) const
{
    return isClassPlay() && (state.plan.role == Role::Dungeon || state.plan.role == Role::Raid)
        && bot.GetMapId() == state.plan.dungeonMap && !state.partyGuids.empty();
}

// Who the bot follows in its dungeon. `leads`: nobody, it goes first itself. Neither: the
// one it follows is not here.
Player* BotMgr::dungeonGuide(Player& bot, BotState const& state, bool& leads) const
{
    leads = false;

    // a player who tanks or leads is followed by every bot, no bot goes first
    if (state.escortGuid != 0)
    {
        Player* escort = bot.getWorldMapPlayer(state.escortGuid);
        return escort != nullptr && escort->IsInWorld() ? escort : nullptr;
    }

    if (state.tankGuid == 0)
    {
        // the tank, or the leader of a party that has none
        if (state.combatRole == CombatRole::Tank)
        {
            leads = true;
            return nullptr;
        }

        // (in a group of the dungeon finder every bot is its own leader: the lowest guid goes first)
        if (Bots::BotDungeonFinder::isInside(state))
        {
            uint64_t lowest = bot.getGuid();
            for (const uint64_t guid : state.partyGuids)
                lowest = std::min(lowest, guid);

            if (lowest == bot.getGuid())
            {
                leads = true;
                return nullptr;
            }

            Player* first = bot.getWorldMapPlayer(lowest);
            return first != nullptr && first->IsInWorld() ? first : nullptr;
        }

        if (state.plan.leaderGuid == bot.getGuidLow())
        {
            leads = true;
            return nullptr;
        }
    }
    else
    {
        Player* tank = bot.getWorldMapPlayer(state.tankGuid);
        if (tank != nullptr && tank->IsInWorld())
            return tank;

        // The tank is not here, not yet or not any more: nobody takes its place and nothing is
        // pulled without it. The others stay with the leader, the leader waits.
    }

    return playerOnSameMap(bot, state.plan.leaderGuid);
}

void BotMgr::playDungeon(Player& bot, BotState& state, uint32_t thinkTime)
{
    if (state.dungeonQuit)
    {
        quitDungeon(bot, state);
        return;
    }


    noteCrumb(bot, state);

    bool leads = false;
    Player* guide = dungeonGuide(bot, state, leads);
    state.leadsNow = leads;
    if (leads)
    {
        leadDungeon(bot, state, thinkTime);
        return;
    }

    if (guide != nullptr)
    {
        // (the leader it stays with until the tank has come in is not the one it follows)
        if (state.tankGuid == 0 || state.escortGuid != 0 || guide->getGuid() == state.tankGuid)
            state.guideSeen = true;

        state.guideAway = 0;
        state.finderIdle = 0;
        followInDungeon(bot, state, *guide, thinkTime);
        return;
    }

    // nobody to follow here: what fights the group is fought
    if (grindStep(bot, state, false, true))
        return;

    // Where the one it follows is. It was here and is on another map now: it has given the
    // dungeon up, the bot goes after it at once. It is not in the world (between two maps,
    // or its session has ended), or it has not come in yet: the bot waits for it for a while.
    // The one who gave up has counted that, the bot does not count it again.
    if (state.escortGuid == 0)
    {
        uint32_t guideLow = state.tankGuid != 0 ? static_cast<uint32_t>(WoWGuid(state.tankGuid).getCounter()) : state.plan.leaderGuid;
        if (state.tankGuid == 0 && Bots::BotDungeonFinder::isInside(state))
        {
            uint64_t lowest = bot.getGuid();
            for (const uint64_t guid : state.partyGuids)
                lowest = std::min(lowest, guid);

            guideLow = static_cast<uint32_t>(WoWGuid(lowest).getCounter());
        }

        // (the one it follows has counted its giving up itself when it went out)
        bool guideGaveUp = false;
        uint32_t limit = GuideWaitLimit;
        if (guideLow != bot.getGuidLow())
        {
            Player* away = sObjectMgr.getPlayer(guideLow);
            if (away == nullptr || !away->IsInWorld())
            {
                limit = GuideGoneLimit;
            }
            else if (state.guideSeen && away->getWorldMap() != bot.getWorldMap())
            {
                guideGaveUp = true;
                limit = GuideAwayLimit;
            }
        }

        state.guideAway += thinkTime;
        if (state.guideAway >= limit)
        {
            // it never came, or it is gone for good: one member counts that for the party
            if (!guideGaveUp)
            {
                bool isLowestHere = true;
                for (const uint64_t guid : state.partyGuids)
                {
                    Player* member = bot.getWorldMapPlayer(guid);
                    if (member != nullptr && member->IsInWorld() && guid < bot.getGuid())
                        isLowestHere = false;
                }

                if (isLowestHere)
                {
                    countGiveUp(GiveUp::GuideGone);
                    noteDungeonOutcome(bot, state, DungeonOutcome::GivenUp);
                }
            }

            state.dungeonQuit = true;
        }
    }

    chatter(bot, state);
}

void BotMgr::quitDungeon(Player& bot, BotState& state)
{
    // what attacks it on the way out is fought
    if (bot.isInCombat() && grindStep(bot, state, false, true))
        return;

    // a group of the dungeon finder is left the way the finder wants it
    if (Bots::BotDungeonFinder::isInside(state))
    {
        sBotDungeonFinder.abandon(bot, state);
        return;
    }

    // back in front of the door, asked for again when it did not work
    if (state.homeTimer != 0)
        return;

    state.homeTimer = 10000;
    state.enterTimer = 30000;
    queueTeleport(bot, state.plan.homeMap, 0, state.plan.home, false);
}

BotMgr::GroupNeed BotMgr::checkGroup(Player& bot, BotState const& state, bool rested, GroupWaitInfo* info) const
{
    // (after a wipe and before a boss the next fight is begun rested, see updateRealistic())
    const bool isRested = rested || state.restedNext;
    uint8_t pullHealth = isRested ? std::max<uint8_t>(worldConfig.bots.pullHealthPercent, 90) : worldConfig.bots.pullHealthPercent;
    uint8_t pullMana = isRested ? std::max<uint8_t>(worldConfig.bots.pullManaPercent, 85) : worldConfig.bots.pullManaPercent;

    // A drink gives its mana over half a minute, and somebody may have none: after a while
    // a member that has half of it counts as ready.
    if (state.groupWait >= RestPatience)
    {
        pullHealth /= 2;
        pullMana /= 2;
    }
    const float groupRange = worldConfig.bots.groupRange;

    GroupNeed need = GroupNeed::Ready;

    if (bot.getHealthPct() < pullHealth)
        need = GroupNeed::Rest;
    else if ((isRested || state.combatRole == CombatRole::Healer) && bot.getPowerType() == POWER_TYPE_MANA && bot.getPowerPct(POWER_TYPE_MANA) < pullMana)
        need = GroupNeed::Rest;

    // what the wait is counted as: the one who goes first rests itself, or it waits for a member
    uint8_t kind = need == GroupNeed::Rest ? TimeRest : TimeWait;
    bool isAbsent = false;
    bool isBehind = false;

    for (const uint64_t guid : state.partyGuids)
    {
        // a member that has not come in yet is waited for: nothing is pulled by a part of the party
        Player* member = bot.getWorldMapPlayer(guid);
        if (member == nullptr || !member->IsInWorld())
        {
            isAbsent = true;
            if (need < GroupNeed::Apart)
                need = GroupNeed::Apart;
            continue;
        }

        GroupNeed memberNeed = GroupNeed::Ready;
        if (!member->isAlive())
            memberNeed = GroupNeed::Dead;
        else if (member->isInCombat())
            memberNeed = GroupNeed::Fight;
        else if (member->getStandState() != STANDSTATE_STAND)
            memberNeed = GroupNeed::Rest;       // it sits and eats, wherever it does
        else if (bot.CalcDistance(member) > std::max(groupRange, BehindWaitRange) && !isGivenUp(*member, containsGuid(state.healerGuids, guid)))
            memberNeed = GroupNeed::Apart;      // (a few yards behind on the same way it catches up while the pack is pulled)
        else if (member->getHealthPct() < pullHealth)
            memberNeed = GroupNeed::Rest;
        else if (member->getPowerType() == POWER_TYPE_MANA && member->getPowerPct(POWER_TYPE_MANA) < pullMana && (isRested || containsGuid(state.healerGuids, guid)))
            memberNeed = GroupNeed::Rest;

        if (memberNeed == GroupNeed::Apart)
            isBehind = true;

        // (why it rests, for the log: read only, of a member on the map of the bot)
        if (memberNeed == GroupNeed::Rest && memberNeed > need && info != nullptr)
        {
            if (member->getStandState() != STANDSTATE_STAND)
            {
                WorldSession* session = member->getSession();
                BotState const* memberState = session != nullptr ? session->getBotState() : nullptr;
                info->eatCause = memberState != nullptr && memberState->food.noFoodCounted ? 1 : 0;
            }
            else
            {
                info->eatCause = member->getHealthPct() < pullHealth ? 2 : 3;
            }
        }

        if (memberNeed > need)
        {
            need = memberNeed;
            kind = memberNeed == GroupNeed::Rest ? TimeWaitEating : memberNeed == GroupNeed::Dead ? TimeWaitDead : TimeWait;
        }
    }

    // (the one who looks is in a fight itself, with something it does not get at right now)
    if (bot.isInCombat() && need < GroupNeed::Fight)
        need = GroupNeed::Fight;

    if (need == GroupNeed::Apart)
        kind = isBehind ? TimeWaitBehind : TimeWaitAbsent;
    else if (need == GroupNeed::Fight)
        kind = TimeWait;

    if (info != nullptr)
    {
        info->kind = kind;
        info->isAbsent = isAbsent;
    }

    return need;
}

// The next pack. Returns the creature the bot pulls now. When there is none it sees,
// `walkTo` is the creature the group walks to; both nullptr: nothing is left.
void BotMgr::countGiveUp(GiveUp cause)
{
    ++m_dungeonsGivenUp;
    ++m_giveUps[static_cast<size_t>(cause)];
}

void BotMgr::noteDungeonOutcome(Player& bot, BotState& state, DungeonOutcome outcome)
{
    if (state.visitNoted)
        return;

    state.visitNoted = true;

    // How many of the bosses on its way the group killed: those that stood there. One that
    // was not there for the group (it comes with an event, or not at all) is not one of them.
    if (outcome != DungeonOutcome::GivenUp)
    {
        uint64_t known = 0;
        if (Bots::DungeonRoute const* route = s_world.routeOf(bot.GetMapId()))
        {
            const size_t count = std::min(route->points.size(), Bots::DungeonRoute::Limit);
            for (size_t i = 0; i < count; ++i)
            {
                if (route->points[i].boss && (state.routeMissing[i / 64] & (uint64_t{ 1 } << (i % 64))) == 0)
                    ++known;
            }
        }

        known = std::max<uint64_t>(known, state.bossKills);
        if (outcome == DungeonOutcome::Finished)
        {
            m_finishedBossKills += state.bossKills;
            m_finishedBossKnown += known;
        }
        else
        {
            m_leftBossKills += state.bossKills;
            m_leftBossKnown += known;
        }
    }

    // what a visit comes to, for the statistics
    {
        uint64_t stood = 0;
        if (Bots::DungeonRoute const* route = s_world.routeOf(bot.GetMapId()))
        {
            const size_t count = std::min(route->points.size(), Bots::DungeonRoute::Limit);
            for (size_t i = 0; i < count; ++i)
            {
                if (route->points[i].boss && (state.routeMissing[i / 64] & (uint64_t{ 1 } << (i % 64))) == 0)
                    ++stood;
            }
        }

        ++m_endedVisits[0];
        m_endedVisits[1] += state.visitStartedAt != 0 ? Util::getMSTime() - state.visitStartedAt : 0u;
        m_endedVisits[2] += state.visitPulls;
        m_endedVisits[3] += state.bossKills;
        m_endedVisits[4] += std::max<uint64_t>(stood, state.bossKills);
    }

    WorldMap* map = bot.getWorldMap();
    const uint8_t difficulty = map != nullptr ? static_cast<uint8_t>(map->getDifficulty()) : uint8_t{ 0 };
    const uint32_t minutes = state.visitStartedAt != 0 ? (Util::getMSTime() - state.visitStartedAt) / 60000 : 0;
    sBotMemory.noteDungeonVisit(bot.GetMapId(), difficulty, outcome, state.visitWipes, minutes);
}

void BotMgr::noteSoloKill(Player& bot, BotState& state, Creature& victim) const
{
    if (!sBotMemory.isEnabled() || !onContinent(bot))
        return;

    const uint32_t now = Util::getMSTime();
    const uint32_t level = bot.getLevel();

    const uint32_t seconds = state.memoryFightGuid == victim.getGuid() ? (now - state.memoryFightAt) / 1000 : 0;
    sBotMemory.noteFight(victim.getEntry(), level, seconds, false);

    // its hunting ground: where it stays. Not the town of an errand, and not the road.
    if (!state.hasHome || state.errand != 0 || state.travelling)
        return;

    // the minutes since the last kill that was told come with this one
    uint32_t minutes = 0;
    if (state.groundSince == 0)
    {
        state.groundSince = now;
    }
    else
    {
        minutes = (now - state.groundSince) / 60000;
        state.groundSince += minutes * 60000;
    }

    sBotMemory.noteGround(groundKeyOf(bot, state), Bots::BotMemory::levelBand(level), 1, 0, minutes);
}

void BotMgr::noteSoloDeath(Player& bot, BotState& state) const
{
    if (!sBotMemory.isEnabled() || state.plan.role != Role::Solo || !onContinent(bot))
        return;

    const uint32_t level = bot.getLevel();

    // what it fought when it fell
    if (state.targetGuid != 0)
    {
        Unit* killer = bot.getWorldMapUnit(state.targetGuid);
        if (killer != nullptr && killer->isCreature())
        {
            const uint32_t seconds = state.memoryFightGuid == state.targetGuid ? (Util::getMSTime() - state.memoryFightAt) / 1000 : 0;
            sBotMemory.noteFight(killer->getEntry(), level, seconds, true);
        }
    }

    state.memoryFightGuid = 0;

    if (state.hasHome && state.errand == 0 && !state.travelling)
        sBotMemory.noteGround(groundKeyOf(bot, state), Bots::BotMemory::levelBand(level), 0, 1, 0);
}

void BotMgr::noteBossPull(BotState& state, uint64_t bossGuid)
{
    if (std::find(state.bossPulled.begin(), state.bossPulled.end(), bossGuid) != state.bossPulled.end())
        return;

    state.bossPulled[state.bossPulledNext % state.bossPulled.size()] = bossGuid;
    ++state.bossPulledNext;
    ++m_bossPulls;
}

bool BotMgr::openWay(Player& bot)
{
    // What a player does at a closed door: it uses the door, or the lever next to it. Only
    // what opens without a key: a door that is locked until a boss is dead stays closed.
    thread_local std::vector<GameObject*> s_objects;
    s_objects.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<GameObject>(bot.GetPosition(), DoorUseRange, s_objects);

    GameObject* found = nullptr;
    float nearest = 0.0f;
    for (GameObject* object : s_objects)
    {
        if (object == nullptr || !object->IsInWorld())
            continue;

        const uint8_t type = object->getGoType();
        if (type != GAMEOBJECT_TYPE_DOOR && type != GAMEOBJECT_TYPE_BUTTON)
            continue;

        if (object->getState() != GO_STATE_CLOSED || object->hasFlags(GO_FLAG_NONSELECTABLE | GO_FLAG_LOCKED | GO_FLAG_UNTARGETABLE | GO_FLAG_NOT_SELECTABLE))
            continue;

        GameObjectProperties const* properties = object->GetGameObjectProperties();
        if (properties == nullptr || properties->getLockId() != 0)
            continue;

        const float distance = distance2d(object->GetPosition(), bot.GetPosition());
        if (found == nullptr || distance < nearest)
        {
            found = object;
            nearest = distance;
        }
    }

    if (found == nullptr)
        return false;

    // the way the client asks for it, so that everything that hangs on the use happens
    WorldPacket packet;
    packet << uint64_t(found->getGuid());
    bot.getSession()->handleGameObjectUse(packet);
    return true;
}

void BotMgr::noteBossKill(Player& bot, BotState& state, Creature& boss)
{
    const uint64_t guid = boss.getGuid();
    if (std::find(state.bossGuids.begin(), state.bossGuids.end(), guid) != state.bossGuids.end())
        return;

    // (one that came into a fight the group began with something else)
    noteBossPull(state, guid);

    state.bossGuids[state.bossKills % state.bossGuids.size()] = guid;
    if (state.bossKills < 255)
        ++state.bossKills;

    ++m_bossKills;
    sBotMemory.noteKillAt(bot.GetMapId(), Bots::BotMemory::placeKey(boss.GetSpawnX(), boss.GetSpawnY()), true);

    // The boss the dungeon ends with, as the core knows it: with it dead the dungeon is
    // done, as it is for players. Asked here, for a kill the group has seen itself: the core
    // only keeps what is dead in a dungeon that has a script.
    if (WorldMap* map = bot.getWorldMap(); map != nullptr && map->getBaseMap() != nullptr)
    {
        if (DungeonEncounterList const* encounters = sObjectMgr.getDungeonEncounterList(map->getBaseMap()->getMapId(), static_cast<uint8_t>(map->getDifficulty())))
        {
            for (const auto& encounter : *encounters)
            {
                if (encounter != nullptr && encounter->lastEncounterDungeon != 0 && encounter->creditType == ENCOUNTER_CREDIT_KILL_CREATURE && encounter->creditEntry == boss.getEntry())
                    state.lastBossKilled = true;
            }
        }
    }

    // (read by a player of the group, when there is one)
    if (state.lastBossKilled)
        sBotHuman.say(bot, state, Bots::PartyLine::Farewell, 50);

    // its place on the way through the instance: the one where it stood
    Bots::DungeonRoute const* route = s_world.routeOf(bot.GetMapId());
    if (route == nullptr)
        return;

    const LocationVector stood(boss.GetSpawnX(), boss.GetSpawnY(), boss.GetPositionZ(), 0.0f);
    const size_t count = std::min(route->points.size(), Bots::DungeonRoute::Limit);
    for (size_t i = 0; i < count; ++i)
    {
        Bots::RoutePoint const& point = route->points[i];
        if (point.boss && distance2d(LocationVector(point.x, point.y, point.z, 0.0f), stood) < BossPlaceRange)
            state.routeKilled[i / 64] |= uint64_t{ 1 } << (i % 64);
    }
}

Creature* BotMgr::findPull(Player& bot, BotState& state, Creature*& walkTo)
{
    walkTo = nullptr;

    thread_local std::vector<Creature*> s_ahead;

    struct Pack
    {
        Creature* creature;
        float distance;
        float score;
        uint32_t size;      // creatures that come with it, itself included
        float aggro;        // yards from which it attacks the bot on its own
        bool onWay;         // the group fights it: it stands in its way, or the group clears everything
    };
    thread_local std::vector<Pack> s_packs;
    s_packs.clear();

    state.patrolNear = false;
    bool isPatrolNear = false;

    // A group on its way to a boss: the next yards of the way it walks, and the level of its
    // lowest member, which is the one a creature sees from furthest away.
    thread_local std::vector<LocationVector> s_way;
    s_way.clear();
    s_way.push_back(bot.GetPosition());
    float levelBonus = 0.0f;
    if (state.routeAims)
    {
        if (!bot.movespline->Finalized())
        {
            const auto& points = bot.movespline->_Spline().getPoints();
            const int32_t last = std::min<int32_t>(static_cast<int32_t>(bot.movespline->_Spline().last()), static_cast<int32_t>(points.size()) - 1);
            float left = WayAhead;
            for (int32_t i = std::max<int32_t>(bot.movespline->_currentSplineIdx() + 1, 0); i <= last && left > 0.0f; ++i)
            {
                const auto& point = points[static_cast<size_t>(i)];
                const LocationVector step(point.x, point.y, point.z, 0.0f);
                left -= distance2d(s_way.back(), step);
                s_way.push_back(step);
            }
        }

        uint32_t lowest = bot.getLevel();
        for (const uint64_t guid : state.partyGuids)
        {
            Player* member = bot.getWorldMapPlayer(guid);
            if (member != nullptr && member->IsInWorld())
                lowest = std::min<uint32_t>(lowest, member->getLevel());
        }

        levelBonus = static_cast<float>(bot.getLevel() - lowest);
    }

    // (what is further away is found on the way through the instance, see walkRoute())
    {
        s_ahead.clear();
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), AheadRange, s_ahead);

        for (Creature* creature : s_ahead)
        {
            if (creature == nullptr || !creature->IsInWorld() || creature->isPet())
                continue;

            // A boss the group has killed lies here: counted at this one place, by the one who
            // goes first, whoever saw it die. Its corpse stays long enough for that.
            if (!creature->isAlive())
            {
                if (Bots::isBoss(*creature) && creature->isTaggedByPlayerOrItsGroup(&bot))
                    noteBossKill(bot, state, *creature);
                continue;
            }

            CreatureProperties const* properties = creature->GetCreatureProperties();
            if (properties == nullptr || properties->Type == UNIT_TYPE_CRITTER || properties->isTriggerNpc)
                continue;

            if (std::fabs(creature->GetPositionZ() - bot.GetPositionZ()) > AheadHeight)
                continue;

            // the group found no way to it
            if (std::find(state.skipGuids.begin(), state.skipGuids.end(), creature->getGuid()) != state.skipGuids.end())
                continue;

            // where the group wiped too often
            bool isAvoided = false;
            for (uint8_t i = 0; i < state.avoidCount; ++i)
            {
                if (distance2d(creature->GetPosition(), state.avoidSpots[i]) < AvoidRange)
                    isAvoided = true;
            }

            if (isAvoided)
                continue;

            // (whether the bot sees it does not count here: it is far away. It is pulled when it is seen.)
            if (!bot.isValidAttackableTarget(creature, nullptr, false))
                continue;

            const float distance = bot.CalcDistance(creature);
            const float aggro = aggroRangeOf(*creature, bot);

            // A group on its way to a boss fights what stands in that way: what would see its
            // lowest member from the next yards of the way, with some yards to spare, what
            // fights already, and the boss. The rest of the dungeon is left standing.
            bool onWay = !state.routeAims || creature->isInCombat() || (distance <= RouteReach + OnWayRange && Bots::isBoss(*creature));
            if (!onWay)
            {
                const LocationVector there = creature->GetPosition();
                float wayDistance = distance2d(there, s_way.front());
                for (size_t k = 1; k < s_way.size(); ++k)
                    wayDistance = std::min(wayDistance, distanceToWay(there, s_way[k - 1], s_way[k]));

                onWay = wayDistance <= aggro + levelBonus + OnWayMargin;
            }

            s_packs.push_back({ creature, distance, distance, 1, aggro, onWay });

            // one that walks: where it is in a moment is not where it is now
            // (one off the way of a group that goes to a boss only when it is about to see the group)
            if (distance < PatrolRange && !creature->isInCombat() && !creature->movespline->Finalized() && (onWay || distance < aggro + PatrolNearMargin))
                isPatrolNear = true;
        }
    }

    if (s_packs.empty())
        return nullptr;

    // The nearest ones are looked at closer: what stands next to a creature or belongs to its
    // formation comes with it. A small pack is taken before a big one that is a little nearer.
    const size_t looked = std::min(s_packs.size(), PullChoices);
    const auto nearestEnd = s_packs.begin() + static_cast<std::ptrdiff_t>(looked);
    std::partial_sort(s_packs.begin(), nearestEnd, s_packs.end(), [](Pack const& left, Pack const& right) { return left.distance < right.distance; });

    // (the core: a creature that is attacked calls what stands within 8 to 10 yards of it, and
    // each of those calls again. So a pack is a chain, not a circle around one creature.)
    const float nearestDistance = s_packs.front().distance;

    thread_local std::vector<uint8_t> s_inPack;
    thread_local std::vector<size_t> s_chain;

    for (size_t i = 0; i < looked; ++i)
    {
        Pack& pack = s_packs[i];

        s_inPack.assign(s_packs.size(), 0);
        s_chain.clear();
        s_chain.push_back(i);
        s_inPack[i] = 1;

        // Where the fight will be: the creature comes for the bot when it sees it, they meet
        // half way. What sees the bot on its way there, or at that place, comes too. (The core:
        // twenty yards at the same level, one more for each level the creature is above the
        // bot, and half as much again for an elite. A wall in between is not looked for here.)
        const LocationVector own = bot.GetPosition();
        LocationVector fightAt = pack.creature->GetPosition();
        if (pack.distance > 1.0f)
        {
            const float part = std::min(pack.aggro, pack.distance) * 0.5f / pack.distance;
            fightAt.x += (own.x - fightAt.x) * part;
            fightAt.y += (own.y - fightAt.y) * part;
        }

        float company = 0.0f;
        for (size_t at = 0; at < s_chain.size() && s_chain.size() < PackChainLimit; ++at)
        {
            Creature* link = s_packs[s_chain[at]].creature;
            const auto* formation = link->getFormation();
            const bool isPulled = at == 0;

            for (size_t j = 0; j < s_packs.size(); ++j)
            {
                if (s_inPack[j] != 0)
                    continue;

                Creature* other = s_packs[j].creature;
                // (the core lets a creature call and see only what no wall hides: asked for the
                // few that are near enough, not for all)
                bool isTogether = formation != nullptr && other->getFormation() == formation;
                if (!isTogether && link->CalcDistance(other) < PackRange)
                    isTogether = link->IsWithinLOSInMap(other);

                if (!isTogether && isPulled && s_packs[j].aggro > 0.0f && !other->isInCombat() && distanceToWay(other->GetPosition(), own, fightAt) < s_packs[j].aggro)
                    isTogether = other->IsWithinLOSInMap(&bot) || other->IsWithinLOS(fightAt);

                if (!isTogether)
                    continue;

                s_inPack[j] = 1;
                s_chain.push_back(j);

                // an elite counts for more than a normal creature
                company += other->GetCreatureProperties()->Rank != 0 ? 1.5f : 1.0f;
            }
        }

        pack.size = static_cast<uint32_t>(s_chain.size());

        // (after a wipe the smaller pack counts for more: the group tries another one first)
        pack.score = pack.distance + PackPenalty * static_cast<float>(1 + std::min<uint8_t>(state.wipes, 3)) * company;

        // more than the group can take: only when nothing smaller is there
        if (company > BigPack)
            pack.score += 500.0f;

        // Not past the nearest pack to one behind it: on the way there the nearest one comes
        // anyway, into a group that walks.
        if (pack.distance > nearestDistance + NearestBand)
            pack.score += 1000.0f;
    }

    std::sort(s_packs.begin(), nearestEnd, [](Pack const& left, Pack const& right) { return left.score < right.score; });

    // pulled is what the bot sees and what is not on its way home
    // (the best three of those in its way: packs beside the way do not count among them, else
    // a group between many packs walks into the one in its way without ever pulling it)
    size_t tried = 0;
    for (size_t i = 0; i < looked && tried < 3; ++i)
    {
        Pack const& pack = s_packs[i];
        if (!pack.onWay)
            continue;

        ++tried;

        // (pulled before it sees the group: a creature that begins the fight itself begins it
        // with whoever stands nearest to it)
        if (pack.distance <= std::max(worldConfig.bots.searchRange, pack.aggro + PullMargin) && !pack.creature->isInEvadeMode() && bot.IsWithinLOSInMap(pack.creature)
            && bot.isValidAttackableTarget(pack.creature))
        {
            state.pullSize = static_cast<uint8_t>(std::min<uint32_t>(pack.size, 255));
            return pack.creature;
        }
    }

    // nothing to pull yet and something walks around here: it is waited for, see leadDungeon()
    state.patrolNear = isPatrolNear;

    for (size_t i = 0; i < looked; ++i)
    {
        if (s_packs[i].onWay)
        {
            walkTo = s_packs[i].creature;
            break;
        }
    }

    return nullptr;
}

// A creature that fights the group, for a bot that has no victim. Everybody comes to the
// same one: the one with the least health, so that the enemies fall one after the other.
// A second tank takes what is not on the first one, what is on a healer before the rest.
Unit* BotMgr::findGroupTarget(Player& bot, BotState const& state) const
{
    thread_local std::vector<Creature*> s_fighting;
    s_fighting.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), GroupFightRange, s_fighting);

    const uint64_t ownGuid = bot.getGuid();
    const bool isTank = state.combatRole == CombatRole::Tank;

    // everybody else fights what the tank fights, then what the tank holds
    uint64_t tankTarget = 0;
    if (!isTank && state.tankGuid != 0)
    {
        Player* tank = bot.getWorldMapPlayer(state.tankGuid);
        if (tank != nullptr && tank->IsInWorld() && tank->isAlive())
            tankTarget = tank->getTargetGuid();
    }

    Creature* best = nullptr;
    uint32_t bestTier = 0;
    uint32_t bestHealth = 0;

    for (Creature* creature : s_fighting)
    {
        if (creature != nullptr && BotWalk::isClosed(state.shortWalk, creature->getGuid()))
            continue;

        if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet() || !creature->isInCombat())
            continue;

        const uint64_t targetGuid = creature->getTargetGuid();
        if (!fightsGroup(bot, state, *creature))
            continue;

        if (!bot.isValidAttackableTarget(creature))
            continue;

        // A tank takes what is on somebody who is not a tank, on a healer first: that is how
        // it goes from one creature of a pack to the next.
        uint32_t tier = 2;
        if (isTank)
        {
            if (targetGuid != ownGuid && targetGuid != state.tankGuid)
                tier = containsGuid(state.healerGuids, targetGuid) ? 0 : 1;
        }
        else if (state.tankGuid != 0)
        {
            if (creature->getGuid() == tankTarget)
                tier = 0;
            else if (targetGuid == state.tankGuid)
                tier = 1;
        }

        // One that runs away comes back with what it finds: brought down first by who does
        // the damage. The tank does not run after it, it holds what stays.
        if (creature->hasUnitStateFlag(UNIT_STATE_FLEEING))
            tier = isTank ? 3u : 0u;

        const uint32_t health = creature->getHealth();
        const bool isBetter = best == nullptr || tier < bestTier
            || (tier == bestTier && (health < bestHealth || (health == bestHealth && creature->getGuid() < best->getGuid())));
        if (isBetter)
        {
            best = creature;
            bestTier = tier;
            bestHealth = health;
        }
    }

    return best;
}

// The last boss of the dungeon is dead, for a dungeon whose bosses the core knows.
bool BotMgr::isLastBossDead(Player& bot) const
{
    WorldMap* map = bot.getWorldMap();
    InstanceScript* script = map->getScript();
    if (script == nullptr || map->getBaseMap() == nullptr)
        return false;

    DungeonEncounterList const* encounters = sObjectMgr.getDungeonEncounterList(map->getBaseMap()->getMapId(), static_cast<uint8_t>(map->getDifficulty()));
    if (encounters == nullptr)
        return false;

    const uint32_t completed = script->getCompletedEncounterMask();
    for (const auto& encounter : *encounters)
    {
        if (encounter == nullptr || encounter->lastEncounterDungeon == 0 || encounter->dbcEntry == nullptr)
            continue;

        const uint32_t index = encounter->dbcEntry->encounterIndex;
        if (index < 32 && (completed & (1u << index)) != 0)
            return true;
    }

    return false;
}

void BotMgr::leadDungeon(Player& bot, BotState& state, uint32_t thinkTime)
{
    // A pull that does not get to its creature (no way to it) is given up, and the creature
    // is left out from then on.
    if (state.targetGuid != 0 && state.targetGuid == state.walkGuid && !bot.isInCombat())
    {
        state.walkTimer += thinkTime;
        if (state.walkTimer >= PullLimit)
        {
            state.skipGuids[state.skipNext % state.skipGuids.size()] = state.walkGuid;
            ++state.skipNext;
            state.walkGuid = 0;
            state.walkTimer = 0;
            state.targetGuid = 0;
            bot.eventAttackStop();
            bot.setTargetGuid(0);

            if (state.hasPullPlace && !state.pullFought)
            {
                ++m_pullEnds[0];
                state.hasPullPlace = false;
                state.pullUnfought = true;
            }
        }
    }

    // a fight that runs is fought to its end, nothing new is pulled into it
    if (grindStep(bot, state, false, true))
    {
        m_groupTime[bot.isInCombat() ? TimeFight : TimePull] += thinkTime;

        // a fight the group did not choose: something saw it on its way
        if (bot.isInCombat() && !state.pullCounted)
        {
            state.pullCounted = true;
            state.hasPulled = true;
            ++m_unplannedFights;
            noteUnplannedFight(bot, state);
        }

        if (state.hasPullPlace && bot.isInCombat())
        {
            if (!state.pullFought)
                ++m_pullStats[2];

            state.pullFought = true;

            // more came than the pack had: told once for the pull, looked for once a second
            if (!state.addsCounted && state.groupTimer == 0)
            {
                state.groupTimer = GroupLookTime;
                if (countGroupFight(bot, state) > state.pullSize)
                {
                    state.addsCounted = true;
                    ++m_unplannedAdds;
                }
            }
        }
        return;
    }

    // The fight with the pack the group chose is over and the one who goes first stands: won,
    // at that place. (A boss is told where it is counted, see noteBossKill(). A pull that never
    // came to a fight is neither won nor lost.)
    //
    // Nothing to hit and still in the fight: a creature of the pack is on its way, casts from
    // where it stands, or is on a pet. That is the same fight, not the end of it and not a new
    // one a moment later. (Not for ever: a bot can stay in a fight the core never ends.)
    const bool isStillFighting = bot.isInCombat() && state.pullCounted && Util::getMSTime() - state.lastFightAt < StillFightingLimit;
    if (!isStillFighting)
    {
        if (state.hasPullPlace)
        {
            if (state.pullFought && !state.pullBoss)
                sBotMemory.noteKillAt(bot.GetMapId(), state.pullPlace, false);

            // It never came to a fight: why, as far as it can be seen now. The next look
            // may choose the same creature again, see below.
            state.pullUnfought = !state.pullFought;
            if (!state.pullFought)
            {
                Unit* left = bot.getWorldMapUnit(state.pullGuid);
                size_t reason = 5;
                if (left == nullptr)
                    reason = 1;
                else if (!left->isAlive())
                    reason = 2;
                else if (!bot.isValidAttackableTarget(left))
                    reason = 3;
                else if (bot.CalcDistance(left) > worldConfig.bots.leashRange)
                    reason = 4;

                ++m_pullEnds[reason];
            }

            state.hasPullPlace = false;
            state.pullFought = false;
        }

        state.pullCounted = false;
    }

    // (what the group did at the last look is what it does until the next one)
    const size_t timeKind = state.timeKind;
    m_groupTime[timeKind < TimeKinds ? timeKind : size_t{ TimeOther }] += thinkTime;

    if (state.groupTimer != 0)
        return;

    state.groupTimer = GroupLookTime;

    const bool wasWalking = state.leadWalking;
    state.leadWalking = false;
    state.timeKind = TimeOther;

    // how far it came since the last look, when it walked then: measured, see the log
    {
        const LocationVector lookPos = bot.GetPosition();
        const uint32_t lookMs = Util::getMSTime();
        const uint32_t passed = lookMs - state.lookMs;
        const float moved = distance2d(lookPos, state.lookPos);
        if (wasWalking && passed <= 3 * GroupLookTime && moved < 100.0f)
        {
            const size_t which = timeKind == TimeWalkRoute ? 0 : 1;
            m_walkMeasure[which] += static_cast<uint64_t>(moved * 10.0f);
            m_walkMeasure[2 + which] += passed;
            if (moved < 1.0f)
                m_walkMeasure[4] += passed;
        }

        state.lookPos = lookPos;
        state.lookMs = lookMs;
    }

    noteWalkSample(bot, state, static_cast<uint8_t>(timeKind < TimeKinds ? timeKind : size_t{ TimeOther }));

    // a group of the dungeon finder is finished and left by the rules of the finder
    const bool isParty = !Bots::BotDungeonFinder::isInside(state);

    // The visit begins for the memory of the bots, see BotMemory.hpp. Whether it is played
    // without the memory is decided once: a group that changes its mind at every look gets nowhere.
    if (state.visitStartedAt == 0)
    {
        state.visitStartedAt = std::max<uint32_t>(Util::getMSTime(), 1);
        state.visitExplores = sBotMemory.explores();
    }

    // (the finder says when the dungeon of its group is done)
    if (!isParty && state.finderFinished)
        noteDungeonOutcome(bot, state, DungeonOutcome::Finished);

    // Nothing is pulled before the group is ready: who has not come in yet comes in, the dead
    // are brought back, who is far comes up, who is hurt eats. A group that does not get
    // ready is not waited for for ever, but a party with a healer never goes on without one.
    GroupWaitInfo waitInfo;
    const GroupNeed need = checkGroup(bot, state, false, &waitInfo);
    if (!waitInfo.isAbsent)
        state.absentWaited = false;

    // a member of the party that is not in the dungeon for two minutes is called in
    if (waitInfo.isAbsent && isParty)
    {
        state.absentTimer += GroupLookTime;
        if (state.absentTimer >= InsideSummonAfter)
            summonInside(bot, state);
    }
    else
    {
        state.absentTimer = 0;
    }

    if (need == GroupNeed::Ready)
    {
        state.groupWait = 0;
    }
    else
    {
        state.groupWait += GroupLookTime;

        bool goesAhead = state.groupWait >= (need == GroupNeed::Fight ? GroupFightLimit : waitInfo.kind == TimeWaitBehind ? BehindWaitLimit : GroupWaitLimit);

        // Who is not in the dungeon was waited for once. Not again before every pack: the
        // wait begins anew with every pull, and a member that is on its way for minutes would
        // cost the group a minute per pack.
        if (!goesAhead && waitInfo.kind == TimeWaitAbsent && state.absentWaited)
            goesAhead = true;

        // a raid is not fought by what is left of a raid group
        if (goesAhead && state.plan.role == Role::Raid)
        {
            uint32_t here = 1;
            for (const uint64_t guid : state.partyGuids)
            {
                Player* member = bot.getWorldMapPlayer(guid);
                if (member != nullptr && member->IsInWorld() && member->isAlive())
                    ++here;
            }

            goesAhead = here >= RaidMinMembers;
        }

        if (goesAhead && !state.healerGuids.empty() && state.combatRole != CombatRole::Healer)
        {
            goesAhead = false;
            for (const uint64_t guid : state.healerGuids)
            {
                Player* healer = bot.getWorldMapPlayer(guid);
                if (healer != nullptr && healer->IsInWorld() && healer->isAlive())
                {
                    goesAhead = true;
                    break;
                }
            }
        }

        if (goesAhead && waitInfo.isAbsent)
            state.absentWaited = true;

        if (!goesAhead)
        {
            state.timeKind = waitInfo.kind;
            if (waitInfo.kind == TimeWaitEating)
                ++m_eatWaits[waitInfo.eatCause < 4 ? waitInfo.eatCause : size_t{ 0 }];

            if (m_sampleGuid.load() == bot.getGuidLow())
            {
                std::lock_guard lock(m_sampleMutex);
                m_sample.eatCause = waitInfo.eatCause;
            }

            // It waits where no pack sees the group: where it stands when that is so, else
            // back the way it came. (Not away from its dead, and not out of a fight.)
            if ((need == GroupNeed::Rest || need == GroupNeed::Apart) && retreatToRest(bot, state, GroupLookTime))
            {
                ++m_turnBacks[need == GroupNeed::Rest ? 0 : 1];
                return;
            }

            // (it stops when it was on its way; a walk back of the look before is left alone)
            if (wasWalking && !bot.movespline->Finalized())
                bot.stopMoving();

            // a party that never gets complete goes out and starts over
            if (isParty && state.groupWait >= IncompleteLimit)
            {
                countGiveUp(GiveUp::Incomplete);
                noteDungeonOutcome(bot, state, DungeonOutcome::GivenUp);
                state.dungeonQuit = true;
            }
            return;
        }
    }

    // Where the group goes: to a boss, as long as one it knows of lives and it has a way there.
    // Then it fights only what stands in that way, see findPull(). With every boss it knows
    // of dead its visit is done, as with the last one of the dungeon.
    state.restedPull = false;
    state.routeAims = false;
    bool needsEvent = false;
    if (Bots::DungeonRoute const* route = s_world.routeOf(bot.GetMapId()))
    {
        bool isBossLeft = false;
        state.routeAims = chooseAim(bot, state, *route, isBossLeft);

        // (a boss that was not at its place can come with something the group does)
        needsEvent = !isBossLeft && route->bosses != 0 && sBotDungeonEvent.hasWork(state, *route);
        if (!isBossLeft && !needsEvent && route->bosses != 0 && state.bossKills != 0)
            state.lastBossKilled = true;
    }

    // the last boss is dead: a moment for the loot, then out
    // (a group of the dungeon finder too when it has seen that itself: the finder ends only a
    // dungeon whose encounters the core counts)
    if (state.lastBossKilled || (isParty && isLastBossDead(bot)))
    {
        state.clearTimer += GroupLookTime;
        if (state.clearTimer >= DungeonLootTime)
        {
            // (a dungeon that was finished before the party came in is not finished again:
            // only a boss the party has killed itself makes it one)
            // The other case is no give-up: the leader makes the dungeon new and the party
            // comes again, see updateDungeonLeader().
            if (state.bossKills != 0)
            {
                // (not twice: the finder may have ended the dungeon itself in this moment)
                if (isParty)
                    ++m_dungeonsFinished;
                else if (!state.finderFinished)
                    sBotDungeonFinder.countCleared();

                noteDungeonOutcome(bot, state, DungeonOutcome::Finished);
            }

            state.dungeonQuit = true;
        }
        return;
    }

    Creature* walkTo = nullptr;
    if (Creature* pull = findPull(bot, state, walkTo))
    {
        // a boss is not begun half rested: the group is waited for, for a while
        const bool isBossPull = Bots::isBoss(*pull);
        const uint32_t pullPlace = Bots::BotMemory::placeKey(pull->GetSpawnX(), pull->GetSpawnY());

        // ... and neither is a pack at a place where the groups before wiped again and again
        // ... nor a big pack, nor what stands where the group wiped last
        // (the pack it wiped at, not every pack of that part of the dungeon)
        const bool isWipePlace = state.hasWipeSpot && distance2d(pull->GetPosition(), state.wipeSpot) < RestedWipeRange;
        const bool needsRest = isBossPull || state.pullSize >= RestedPackSize || isWipePlace || (!state.visitExplores && sBotMemory.isDeadlyPlace(bot.GetMapId(), pullPlace));
        if (needsRest && state.bossWait < BossRestLimit && checkGroup(bot, state, true) != GroupNeed::Ready)
        {
            state.restedPull = true;
            state.bossWait += GroupLookTime;
            state.timeKind = TimeRestWait;
            ++m_restedWaits[isBossPull ? 0 : state.pullSize >= RestedPackSize ? 1 : isWipePlace ? 2 : 3];
            state.clearTimer = 0;
            state.finderIdle = 0;
            if (!bot.movespline->Finalized())
                bot.stopMoving();
            return;
        }

        // The same creature again after a pull of it that came to nothing: not a new pull, and
        // after a few of them it is left out like one there is no way to.
        const bool isRepeat = state.pullUnfought && state.pullGuid == pull->getGuid();
        if (!isRepeat)
        {
            state.pullRepeats = 0;
        }
        else if (++state.pullRepeats >= PullRepeatLimit)
        {
            state.skipGuids[state.skipNext % state.skipGuids.size()] = pull->getGuid();
            ++state.skipNext;
            state.pullRepeats = 0;
            state.pullUnfought = false;
            ++m_pullEnds[7];
            return;
        }

        state.pullGuid = pull->getGuid();
        state.pullUnfought = false;

        state.bossWait = 0;
        if (isBossPull)
        {
            noteBossPull(state, pull->getGuid());

            // The boss is at its place: should the group lose, that place is where it goes
            // again, not one it has been at and comes back to last.
            if (Bots::DungeonRoute const* route = s_world.routeOf(bot.GetMapId()))
            {
                const LocationVector stands(pull->GetSpawnX(), pull->GetSpawnY(), pull->GetPositionZ(), 0.0f);
                const size_t count = std::min(route->points.size(), Bots::DungeonRoute::Limit);
                for (size_t i = 0; i < count; ++i)
                {
                    Bots::RoutePoint const& point = route->points[i];
                    if (point.boss && distance2d(LocationVector(point.x, point.y, point.z, 0.0f), stands) < BossPlaceRange)
                        state.routeSeen[i / 64] &= ~(uint64_t{ 1 } << (i % 64));
                }
            }
        }

        state.pullAt = Util::getMSTime();
        state.pullBoss = isBossPull;
        state.progressTimer = 0;
        state.patrolWait = 0;
        state.addsCounted = false;
        state.retreatTimer = 0;
        state.pullFrom = bot.GetPosition();
        state.timeKind = TimePull;
        state.pullBackArmed = true;
        state.pullBackUntil = 0;

        state.targetGuid = pull->getGuid();
        state.groupWait = 0;
        state.clearTimer = 0;
        state.stuckTimer = 0;
        state.walkGuid = pull->getGuid();
        state.walkTimer = 0;
        state.pullCounted = true;
        state.hasPulled = true;
        if (isRepeat)
        {
            ++m_pullEnds[6];
        }
        else
        {
            ++m_pulls;
            if (state.visitPulls < 0xFFFF)
                ++state.visitPulls;
            ++m_pullStats[state.routeAims ? 0 : 1];
            sBotMemory.notePull(bot.GetMapId(), pullPlace, state.pullSize, isBossPull);
        }

        state.hasPullPlace = true;
        state.pullFought = false;
        state.pullPlace = pullPlace;
        return;
    }

    // A creature that walks is near: the group does not walk into its way. It is pulled when
    // it comes, or it has gone by in a moment.
    if (state.patrolNear && state.patrolWait < PatrolWaitLimit)
    {
        state.patrolWait += GroupLookTime;
        state.timeKind = TimeWaitPatrol;
        state.clearTimer = 0;
        state.finderIdle = 0;
        if (!bot.movespline->Finalized())
            bot.stopMoving();
        return;
    }

    if (!state.patrolNear)
        state.patrolWait = 0;

    if (walkTo != nullptr)
    {
        state.clearTimer = 0;
        state.stuckTimer += GroupLookTime;

        // no way to this one: the next look takes another one
        if (state.walkGuid != walkTo->getGuid())
        {
            state.walkGuid = walkTo->getGuid();
            state.walkTimer = 0;
        }

        state.walkTimer += GroupLookTime;
        if (state.walkTimer >= WalkLimit)
        {
            state.skipGuids[state.skipNext % state.skipGuids.size()] = state.walkGuid;
            ++state.skipNext;
            ++m_walkSkips;
            state.walkGuid = 0;
            state.walkTimer = 0;
        }

        if (isParty && state.stuckTimer >= StuckLimit)
        {
            countGiveUp(GiveUp::NoWay);
            noteDungeonOutcome(bot, state, state.bossKills != 0 ? DungeonOutcome::BossesLeft : DungeonOutcome::GivenUp);
            state.dungeonQuit = true;
            return;
        }

        // On the way a player would walk and not in a straight line: the next pack can stand
        // behind a wall. The look above stops the walk as soon as the group is not together.
        state.leadWalking = true;
        state.timeKind = state.restedNext ? TimeWalkBack : TimeWalk;
        // (given up: the next look takes another one)
        if (sBotWalk.approach(bot, state.shortWalk, walkTo->getGuid(), walkTo->GetPosition(), MoveIdTravel, bot.movespline->Finalized()) == WalkStep::Blocked)
            state.walkTimer = WalkLimit;
        return;
    }

    // A creature the group has talked to is on its way, or there is a lever to pull.
    Bots::DungeonRoute const* eventRoute = s_world.routeOf(bot.GetMapId());
    if (sBotDungeonEvent.follow(bot, state, eventRoute) || (needsEvent && eventRoute != nullptr && sBotDungeonEvent.step(bot, state, *eventRoute)))
    {
        state.leadWalking = true;
        state.timeKind = TimeWalk;
        state.clearTimer = 0;
        state.stuckTimer = 0;
        state.finderIdle = 0;
        return;
    }

    // Nothing alive around: on to the next place where the creatures of this instance stand.
    // They come into the world as the group gets near.
    if (Bots::DungeonRoute const* route = s_world.routeOf(bot.GetMapId()); route != nullptr && walkRoute(bot, state, *route))
    {
        state.leadWalking = true;
        state.timeKind = state.restedNext ? TimeWalkBack : state.routeAims ? TimeWalkRoute : TimeWalkPlace;
        state.clearTimer = 0;
        state.stuckTimer = 0;
        state.finderIdle = 0;

        // Place after place without a way to it, for minutes: the group is stuck. (A run that
        // goes on has no time limit.)
        state.progressTimer += GroupLookTime;
        if (state.progressTimer >= ProgressLimit && sBotDungeonEvent.step(bot, state, *route))
        {
            // (a door may be in the way: what opens it is looked for before the group gives up)
            return;
        }

        if (state.progressTimer >= ProgressLimit)
        {
            countGiveUp(GiveUp::Stuck);
            noteDungeonOutcome(bot, state, state.bossKills != 0 ? DungeonOutcome::BossesLeft : DungeonOutcome::GivenUp);
            state.dungeonQuit = true;
        }
        return;
    }

    if (eventRoute != nullptr && sBotDungeonEvent.step(bot, state, *eventRoute))
    {
        state.leadWalking = true;
        state.timeKind = TimeWalk;
        state.clearTimer = 0;
        state.finderIdle = 0;
        return;
    }

    // Nothing is left: the group has been everywhere. A dungeon in which a boss died is
    // finished, an empty one is left as it is.
    state.clearTimer += GroupLookTime;
    if (state.clearTimer >= ClearTime)
    {
        // (a group of the dungeon finder that the finder has not rewarded leaves it this way,
        // and has given it up)
        // Finished is a dungeon whose bosses the group has killed, all that are known of it. One
        // it leaves with a boss dead and others alive is counted as that, and one in which no
        // boss died is given up.
        bool isBossLeft = false;
        if (Bots::DungeonRoute const* route = s_world.routeOf(bot.GetMapId()))
        {
            const size_t count = std::min(route->points.size(), Bots::DungeonRoute::Limit);
            for (size_t i = 0; i < count; ++i)
            {
                const uint64_t bit = uint64_t{ 1 } << (i % 64);
                if (route->points[i].boss && ((state.routeKilled[i / 64] | state.routeMissing[i / 64]) & bit) == 0)
                    isBossLeft = true;
            }
        }

        // (bosses it left out after its wipes, or found no way to)
        if (isBossLeft)
        {
            ++m_dungeonsBossesLeft;
            if (state.avoidCount != 0)
                ++m_leftWipeLimit;
            else
                ++m_leftNoPlace;
        }
        else if (state.bossKills == 0)
            countGiveUp(GiveUp::NothingLeft);
        else if (isParty)
            ++m_dungeonsFinished;
        else
            sBotDungeonFinder.countCleared();

        noteDungeonOutcome(bot, state, isBossLeft ? DungeonOutcome::BossesLeft : state.bossKills == 0 ? DungeonOutcome::GivenUp : DungeonOutcome::Finished);
        state.dungeonQuit = true;
    }
}

// Where the group goes: to the boss it has chosen, until that one is dead, is not at its
// place or has no way. A new one is chosen by the length of the way to it on the ground,
// asked once for each of the nearest that are left: the nearest in a straight line can stand
// behind a wall, and one chosen anew at every look changes with every corner of the way.
// true: it has one to go to. `isBossLeft`: a boss it knows of is still to kill.
bool BotMgr::chooseAim(Player& bot, BotState& state, Bots::DungeonRoute const& route, bool& isBossLeft)
{
    isBossLeft = false;

    struct Choice
    {
        size_t index;
        float straight;
    };
    thread_local std::vector<Choice> s_choices;
    s_choices.clear();

    const LocationVector own = bot.GetPosition();
    const size_t count = std::min(route.points.size(), Bots::DungeonRoute::Limit);
    const uint32_t now = Util::getMSTime();

    // The boss whose place it came to: killed since, or not there to fight. (Counted apart
    // from the arrival: a group is at the place of a boss before it fights it.)
    if (state.aimArrived < count)
    {
        const size_t came = state.aimArrived;
        const uint64_t bit = uint64_t{ 1 } << (came % 64);
        if ((state.routeKilled[came / 64] & bit) != 0)
        {
            ++m_aimEnds[0];
            state.aimArrived = 0xFFFF;
        }
        else if (((state.routeDone[came / 64] | state.routeSeen[came / 64] | state.routeMissing[came / 64]) & bit) != 0)
        {
            ++m_aimEnds[4];
            state.aimArrived = 0xFFFF;
        }
    }

    bool keepsAim = false;
    for (size_t i = 0; i < count; ++i)
    {
        Bots::RoutePoint const& point = route.points[i];
        const uint64_t bit = uint64_t{ 1 } << (i % 64);
        if (!point.boss || ((state.routeKilled[i / 64] | state.routeMissing[i / 64]) & bit) != 0)
            continue;

        isBossLeft = true;
        if (((state.routeDone[i / 64] | state.routeSeen[i / 64]) & bit) != 0)
            continue;

        // (at its place: what is there is found by looking around, see findPull())
        const float dx = point.x - own.x;
        const float dy = point.y - own.y;
        const float flat = std::sqrt(dx * dx + dy * dy);
        const float height = std::fabs(point.z - own.z);
        if (flat < RouteReach && height < RouteReachHeight)
        {
            // Near in a straight line is not there: a wall or a floor can be in between. The
            // way on the ground says so, asked now and then while the group is this near.
            if (i != state.routeAim)
                continue;

            if (state.aimFarAskedAt == 0 || now - state.aimFarAskedAt >= AimFarEvery)
            {
                bool isWhole = false;
                bool isNone = false;
                state.aimWay = wayLength(bot, point, isWhole, isNone);
                state.aimFar = isWhole && state.aimWay > 2.0f * RouteReach;
                state.aimFarAskedAt = std::max<uint32_t>(now, 1);
            }

            if (!state.aimFar)
                continue;
        }
        else if (i == state.routeAim)
        {
            state.aimFar = false;
        }

        if (i == state.routeAim)
            keepsAim = true;
        else if (i != state.aimBlocked)
            s_choices.push_back({ i, flat + 3.0f * height });
    }

    if (keepsAim)
        return true;

    // the one it had is dead, or the group stands at its place
    if (state.routeAim < count)
    {
        const size_t had = state.routeAim;
        if ((state.routeKilled[had / 64] & (uint64_t{ 1 } << (had % 64))) != 0)
        {
            ++m_aimEnds[0];
        }
        else
        {
            ++m_aimEnds[1];
            state.aimArrived = static_cast<uint16_t>(had);
        }

        state.routeAim = 0xFFFF;
        state.aimFar = false;
        state.aimFarAskedAt = 0;
        state.aimAskedAt = 0;
    }

    if (s_choices.empty())
        return false;

    // (none of them had a way a moment ago)
    if (state.aimAskedAt != 0 && now - state.aimAskedAt < AimAskEvery)
        return false;

    state.aimAskedAt = std::max<uint32_t>(now, 1);

    const size_t asked = std::min(s_choices.size(), AimChoices);
    std::partial_sort(s_choices.begin(), s_choices.begin() + static_cast<std::ptrdiff_t>(asked), s_choices.end(), [](Choice const& left, Choice const& right) { return left.straight < right.straight; });

    // a way that gets there before one that ends before the boss, then the shorter one
    size_t best = count;
    float bestLength = 0.0f;
    bool bestIsWhole = false;
    for (size_t k = 0; k < asked; ++k)
    {
        bool isWhole = false;
        bool isNone = false;
        const float length = wayLength(bot, route.points[s_choices[k].index], isWhole, isNone);
        if (isNone)
            continue;

        if (best == count || (isWhole && !bestIsWhole) || (isWhole == bestIsWhole && length < bestLength))
        {
            best = s_choices[k].index;
            bestLength = length;
            bestIsWhole = isWhole;
        }
    }

    if (best != count)
    {
        state.routeAim = static_cast<uint16_t>(best);
        state.aimFar = false;
        state.aimFarAskedAt = 0;
        state.aimLastFor = 0xFFFF;
        state.aimWalked = 0;
        state.aimWay = bestLength;
        state.aimWayBest = bestIsWhole ? bestLength : 0.0f;
        ++m_aimStats[0];
        ++m_aimEnds[bestIsWhole ? 5 : 6];
        return true;
    }

    // No way to any of them: the nearest one is cleared toward, see walkRoute().
    if (state.aimBlocked >= count)
    {
        state.aimBlocked = static_cast<uint16_t>(s_choices.front().index);
        ++m_aimStats[1];
    }

    return false;
}

// One group is watched for the log: the first one that asks, and another one when that one
// has not looked for a while. What it writes is read by the thread that writes the log.
void BotMgr::noteWalkSample(Player& bot, BotState const& state, uint8_t doing)
{
    const uint32_t now = Util::getMSTime();
    const uint32_t own = bot.getGuidLow();
    const uint32_t watched = m_sampleGuid.load();
    if (watched != own)
    {
        if (watched != 0 && now - m_sampleSeen.load() < 30000)
            return;

        m_sampleGuid.store(own);
    }

    m_sampleSeen.store(now);

    WalkSample sample;
    sample.guid = own;
    sample.mapId = bot.GetMapId();
    sample.x = bot.GetPositionX();
    sample.y = bot.GetPositionY();
    sample.z = bot.GetPositionZ();
    sample.visitMs = state.visitStartedAt != 0 ? now - state.visitStartedAt : 0;
    sample.pulls = state.visitPulls;
    sample.kills = state.bossKills;
    sample.at = now;
    sample.waited = state.groupWait;
    sample.doing = doing;
    sample.isInCombat = bot.isInCombat();

    Bots::DungeonRoute const* route = s_world.routeOf(sample.mapId);
    if (route != nullptr && state.routeAim < route->points.size())
    {
        Bots::RoutePoint const& point = route->points[state.routeAim];
        sample.aim = state.routeAim;
        sample.entry = point.entry;
        sample.way = state.aimWay;
        sample.straight = std::sqrt((point.x - sample.x) * (point.x - sample.x) + (point.y - sample.y) * (point.y - sample.y));
    }

    std::lock_guard lock(m_sampleMutex);
    sample.eatCause = m_sample.eatCause;
    m_sample = sample;
}

bool BotMgr::walkRoute(Player& bot, BotState& state, Bots::DungeonRoute const& route)
{
    const LocationVector own = bot.GetPosition();
    const size_t count = std::min(route.points.size(), Bots::DungeonRoute::Limit);

    // the nearest place it has not been to, one on its own floor before one above or below
    size_t next = count;
    float nextMeasure = 0.0f;
    bool nextIsBack = false;
    size_t second = count;      // the one after it
    float secondMeasure = 0.0f;
    size_t aim = count;         // the nearest boss the group has not been to
    float aimMeasure = 0.0f;
    for (size_t i = 0; i < count; ++i)
    {
        uint64_t& bits = state.routeDone[i / 64];
        const uint64_t bit = uint64_t{ 1 } << (i % 64);
        if ((bits & bit) != 0)
            continue;

        Bots::RoutePoint const& point = route.points[i];
        const float dx = point.x - own.x;
        const float dy = point.y - own.y;
        const float flat = std::sqrt(dx * dx + dy * dy);
        const float height = std::fabs(point.z - own.z);

        // The place of a boss the group has not killed is not done by being there: the boss
        // can be one that comes with an event. The group goes on with the rest and comes back
        // to it last.
        // (the boss it goes to is not reached through a wall, see chooseAim())
        const bool isReached = flat < RouteReach && height < RouteReachHeight && !(i == state.routeAim && state.aimFar);
        const bool waitsForBoss = point.boss && (state.routeKilled[i / 64] & bit) == 0;

        // the bot is here and nothing is alive around it: done
        if (isReached && !waitsForBoss)
        {
            bits |= bit;
            state.progressTimer = 0;

            // (from here there may be a way to the boss that had none)
            state.aimBlocked = 0xFFFF;
            state.aimAskedAt = 0;
            continue;
        }

        const bool wasSeen = (state.routeSeen[i / 64] & bit) != 0;
        if (isReached && !wasSeen)
            state.routeSeen[i / 64] |= bit;

        const float measure = flat + 3.0f * height + (waitsForBoss && (wasSeen || isReached) ? 100000.0f : 0.0f);
        // (the boss it goes to is chosen in chooseAim(), and the one it clears toward)
        if (waitsForBoss && measure < 100000.0f && (i == state.routeAim || (state.routeAim >= count && i == state.aimBlocked)))
        {
            aim = i;
            aimMeasure = measure;
        }

        if (next == count || measure < nextMeasure)
        {
            second = next;
            secondMeasure = nextMeasure;
            next = i;
            nextMeasure = measure;
            nextIsBack = isReached && wasSeen;
        }
        else if (second == count || measure < secondMeasure)
        {
            second = i;
            secondMeasure = measure;
        }
    }

    // A group goes for the bosses: to the nearest one it has not been to, not to every place
    // where creatures stand. What it fights on the way is what stands in the way, see
    // findPull(). Only when no boss is left to go to it walks the other places, as before:
    // a boss that was not at its place can come with what happens there.
    //
    // A boss it finds no way to (a door that opens when what stands before it is dead, a way
    // over another floor) is not given up for that: the group clears toward it, the places
    // between itself and the boss first, and asks for the way again from every place it has
    // done. Only when no place is left the boss is.
    state.routeAims = false;
    if (aim != count)
    {
        if (aim != state.aimBlocked)
        {
            state.routeAims = true;
            next = aim;
            nextMeasure = aimMeasure;
            nextIsBack = false;
            second = count;

            // (how much nearer the walk brought it, for the log)
            const float gained = state.aimLast - aimMeasure;
            if (state.aimLastFor == aim && std::fabs(gained) < 50.0f)
                m_aimGain += static_cast<int64_t>(gained * 10.0f);

            state.aimLastFor = static_cast<uint16_t>(aim);
            state.aimLast = aimMeasure;

            // A walk that does not arrive: after minutes of it the boss is taken for one
            // without a way, whatever the single steps looked like.
            state.aimWalked += GroupLookTime;
            if (state.aimWalked >= AimWalkLimit)
            {
                state.aimBlocked = static_cast<uint16_t>(aim);
                state.routeAim = 0xFFFF;
                state.routeTarget = 0xFFFF;
                state.routeAims = false;
                state.aimAskedAt = 0;
                ++m_aimEnds[3];
                return true;
            }

            // Nearer is what has less way left, not what is nearer through a wall: asked now
            // and then, and a way that got shorter is progress like a shorter straight line.
            if (state.aimWalked % AimWayEvery == 0)
            {
                bool isWhole = false;
                bool isNone = false;
                state.aimWay = wayLength(bot, route.points[aim], isWhole, isNone);
                if (isWhole && (state.aimWayBest == 0.0f || state.aimWay + 5.0f < state.aimWayBest))
                {
                    state.aimWayBest = state.aimWay;
                    state.routeTimer = 0;
                    state.progressTimer = 0;
                }
            }
        }
        else
        {
            Bots::RoutePoint const& boss = route.points[aim];
            size_t toward = count;
            float towardMeasure = 0.0f;
            float towardOwn = 0.0f;
            for (size_t i = 0; i < count; ++i)
            {
                Bots::RoutePoint const& point = route.points[i];
                if (point.boss || (state.routeDone[i / 64] & (uint64_t{ 1 } << (i % 64))) != 0)
                    continue;

                const float fromOwn = std::sqrt((point.x - own.x) * (point.x - own.x) + (point.y - own.y) * (point.y - own.y)) + 3.0f * std::fabs(point.z - own.z);
                const float toBoss = std::sqrt((point.x - boss.x) * (point.x - boss.x) + (point.y - boss.y) * (point.y - boss.y)) + 3.0f * std::fabs(point.z - boss.z);
                if (toward == count || fromOwn + toBoss < towardMeasure)
                {
                    toward = i;
                    towardMeasure = fromOwn + toBoss;
                    towardOwn = fromOwn;
                }
            }

            if (toward == count)
            {
                state.routeDone[aim / 64] |= uint64_t{ 1 } << (aim % 64);
                state.aimBlocked = 0xFFFF;
                state.routeTarget = 0xFFFF;
                ++m_aimStats[4];
                return true;
            }

            next = toward;
            nextMeasure = towardOwn;
            nextIsBack = false;
            second = count;
        }
    }

    // Two places about as near: the one where the groups before fought with less trouble
    // first, see BotMemory.hpp. Two questions a look, for the two nearest. (Not for the place
    // of a boss the group only comes back to: that one stays last.)
    if (second != count && secondMeasure < 100000.0f && !state.visitExplores && sBotMemory.isEnabled())
    {
        const uint32_t mapId = bot.GetMapId();
        const float nextScore = sBotMemory.placeScore(mapId, Bots::BotMemory::placeKey(route.points[next].x, route.points[next].y));
        const float secondScore = sBotMemory.placeScore(mapId, Bots::BotMemory::placeKey(route.points[second].x, route.points[second].y));
        if (secondMeasure + PlaceTrouble * (1.0f - secondScore) < nextMeasure + PlaceTrouble * (1.0f - nextScore))
        {
            next = second;
            nextMeasure = secondMeasure;
            nextIsBack = false;
        }
    }

    // Back at the place of a boss, with everything else done, and still nothing to fight: this
    // boss is not there for the group. It does not stand between the group and a finished dungeon.
    if (next != count && nextIsBack)
    {
        const uint64_t bit = uint64_t{ 1 } << (next % 64);
        state.routeDone[next / 64] |= bit;
        state.routeMissing[next / 64] |= bit;
        state.routeTarget = 0xFFFF;
        ++m_bossesNotAvailable;
        return true;
    }

    if (next == count)
    {
        state.routeTarget = 0xFFFF;
        return false;
    }

    if (state.routeTarget != next)
    {
        state.routeTarget = static_cast<uint16_t>(next);
        state.routeTimer = 0;
        state.routeBest = nextMeasure;
    }
    else if (nextMeasure + 5.0f < state.routeBest)
    {
        state.routeBest = nextMeasure;
        state.routeTimer = 0;
        state.progressTimer = 0;
    }
    else
    {
        // It does not come nearer. A closed door in the way, or the lever for it: used once,
        // half way through the wait.
        if (state.routeTimer < RouteStallLimit / 2 && state.routeTimer + GroupLookTime >= RouteStallLimit / 2)
            openWay(bot);

        // No way to this place, the next look takes another one. (A group that walks is on
        // a way around something, which does not bring it nearer for a while.)
        state.routeTimer += GroupLookTime;
        if (state.routeTimer >= (bot.movespline->Finalized() ? RouteStallLimit : RouteDetourLimit))
        {
            // (the boss it goes for stays where the group wants to go, see above)
            if (state.routeAims)
            {
                state.aimBlocked = static_cast<uint16_t>(next);
                state.routeAim = 0xFFFF;
                state.aimAskedAt = 0;
                state.routeTarget = 0xFFFF;
                ++m_aimStats[bot.movespline->Finalized() ? 2 : 3];
                ++m_aimEnds[2];
                return true;
            }

            state.aimBlocked = 0xFFFF;
            state.routeDone[next / 64] |= uint64_t{ 1 } << (next % 64);
            state.routeTarget = 0xFFFF;
            return true;
        }
    }

    // on the way a player would walk
    // (the limits above leave the place out when it does not get there)
    Bots::RoutePoint const& point = route.points[next];
    const LocationVector place(point.x, point.y, point.z, 0.0f);
    sBotWalk.approach(bot, state.shortWalk, BotWalk::keyOf(place), place, MoveIdTravel, bot.movespline->Finalized());

    return true;
}

void BotMgr::followInDungeon(Player& bot, BotState& state, Player& guide, uint32_t /*thinkTime*/)
{
    // One victim at a time: the one that the member it follows fights. A creature that does
    // not fight yet is left alone, the bot does not start a fight. A tank picks its own.
    if (state.combatRole != CombatRole::Tank && guide.isAlive() && guide.isInCombat())
    {
        const uint64_t guideTarget = guide.getTargetGuid();
        if (guideTarget != 0 && guideTarget != state.targetGuid)
        {
            Unit* target = bot.getWorldMapUnit(guideTarget);
            if (target != nullptr && target->isAlive() && target->isInCombat() && bot.isValidAttackableTarget(target)
                && bot.CalcDistance(target) < worldConfig.bots.leashRange)
            {
                if (state.targetGuid != 0)
                    bot.eventAttackStop();

                state.targetGuid = guideTarget;
            }
        }
    }

    // A creature that runs away fetches the next pack: who does the damage brings it down
    // first, while it is near. Looked for once a second in a fight.
    if (state.combatRole == CombatRole::Damage && bot.isInCombat())
    {
        const uint32_t now = Util::getMSTime();
        if (now - state.fleeLookAt >= 1000)
        {
            state.fleeLookAt = now;

            thread_local std::vector<Creature*> s_running;
            s_running.clear();
            bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), FleeChaseRange, s_running);

            for (Creature* creature : s_running)
            {
                if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet() || !creature->hasUnitStateFlag(UNIT_STATE_FLEEING))
                    continue;

                if (creature->getGuid() == state.targetGuid || guide.CalcDistance(creature) > FleeChaseRange || !bot.isValidAttackableTarget(creature))
                    continue;

                if (state.targetGuid != 0)
                    bot.eventAttackStop();

                state.targetGuid = creature->getGuid();
                break;
            }
        }
    }

    if (grindStep(bot, state, false, true))
        return;

    // The one it follows goes for a pack: the others wait where they stand, it brings the
    // pack to them. (A player looks at many things it does not pull.)
    if (state.escortGuid == 0 && guide.isAlive() && !guide.isInCombat() && guide.getTargetGuid() != 0)
    {
        Unit* pulled = bot.getWorldMapUnit(guide.getTargetGuid());
        if (pulled != nullptr && pulled->isCreature() && pulled->isAlive() && !pulled->isInCombat() && bot.CalcDistance(&guide) < worldConfig.bots.leashRange)
        {
            if (!bot.movespline->Finalized())
                bot.stopMoving();
            return;
        }
    }

    // behind the one it follows, never ahead of it
    const float distance = bot.CalcDistance(&guide);
    if (distance > FarBehind || (distance > worldConfig.bots.groupRange && BotWalk::isClosed(state.shortWalk, guide.getGuid())))
    {
        // It came in late or came back to life: after the others, through what they have
        // cleared. The group waits for it. Not to a dead one: there the group died.
        if (guide.isAlive())
            catchUp(bot, state, guide);
        return;
    }
    state.isCatchingUp = false;
    state.isLeftBehind = false;

    // Behind it, seen from where it goes or from what it fights: beside it or ahead of it a
    // member stands where the next pack sees it before it sees the tank.
    // (a healer further back than the others: what sees the group sees the tank first)
    const bool isHealer = state.combatRole == CombatRole::Healer;
    if (distance > (isHealer ? HealerFollowDistance : FollowDistance) || (guide.isAlive() && isAheadOf(bot, guide)))
        moveBehind(bot, state, guide, isHealer ? 10.0f : 5.0f);
    else
        chatter(bot, state);
}

// A dead member of a group in a dungeon. true: the decision of the bot is made.
bool BotMgr::handleDungeonDeath(Player& bot, BotState& state, uint32_t thinkTime)
{
    // the way back in was asked for
    if (state.repopAsked)
    {
        if (state.deadTimer >= 240000)
            bot.setResurrect();
        return true;
    }

    // (the member with the lowest guid of those in the dungeon counts a wipe for all of them)
    bool isAliveNear = false;
    bool isFighting = false;
    bool isAlone = true;
    bool isLowestHere = true;
    for (const uint64_t guid : state.partyGuids)
    {
        Player* member = bot.getWorldMapPlayer(guid);
        if (member == nullptr || !member->IsInWorld())
            continue;

        isAlone = false;
        if (guid < bot.getGuid())
            isLowestHere = false;

        if (!member->isAlive() || bot.CalcDistance(member) > DeadNearRange)
            continue;

        isAliveNear = true;
        if (member->isInCombat())
            isFighting = true;
    }

    if (isAliveNear)
    {
        state.wipeSeen = 0;

        // the fight goes on without it
        if (isFighting && state.deadTimer < DeadInFightLimit)
        {
            state.deadCalm = 0;
            return true;
        }

        // The fight is over: a member that can do it brings the bot back (see castUpkeep()).
        // Without one, or when it takes too long, the bot gets up weak where it lies.
        state.deadCalm += thinkTime;
        if (state.deadCalm < (Bots::hasResurrectorNear(bot, state) ? 25000u : 6000u))
            return true;

        bot.resurrect();
        bot.setHealth(bot.getMaxHealth() / 3 + 1);
        if (bot.getPowerType() == POWER_TYPE_MANA)
            bot.setPower(POWER_TYPE_MANA, bot.getMaxPower(POWER_TYPE_MANA) / 3);
        return true;
    }

    // Nobody is left alive here: the group has wiped. Every member sees that for a moment
    // before the first one goes, so that all of them come to the same result.
    state.deadCalm = 0;
    state.wipeSeen += thinkTime;
    if (state.wipeSeen < WipeDelay || state.deadTimer < WipeRestTime)
        return true;

    // (a bot that died in the dungeon before anybody else came in has not wiped a group)
    // (counted once: the dead may lie here a little longer, see below)
    if (!isAlone && !state.wipeNoted)
    {
        state.wipeNoted = true;

        if (state.diedFirstAtBoss)
        {
            state.diedFirstAtBoss = false;
            ++m_bossFirstDeaths[state.combatRole == CombatRole::Tank ? 0 : state.combatRole == CombatRole::Healer ? 1 : 2];
        }

        const LocationVector fell = bot.GetPosition();
        if (state.hasWipeSpot && distance2d(fell, state.wipeSpot) < WipeSpotRange)
        {
            if (state.wipes < 255)
                ++state.wipes;
        }
        else
        {
            state.wipes = 1;
        }

        state.hasWipeSpot = true;
        state.wipeSpot = fell;
        state.restedNext = true;

        // one bot of the group counts for all of them
        if (isLowestHere)
            ++m_wipes;

        // too often at the same place: the group gives the dungeon up when it stands again
        // Too often at the same place. The one who goes first decides, the others go where
        // it goes: the place is left out and the group goes on with the rest of the dungeon.
        // (What stands behind a boss that is left out is found unreachable and left out too.)
        // Only when that has happened a few times the dungeon is given up.
        bool leads = false;
        const bool isGuide = dungeonGuide(bot, state, leads) == nullptr && leads;

        // wipes in a row after which the place is left out: fewer where the groups before wiped
        // again and again, see BotMemory.hpp
        uint32_t wipeLimit = worldConfig.bots.maxWipes;

        // What kind of fight it was: the one who goes first knows what it pulled.
        if (isGuide)
        {
            // what the memory is told: where the pack stood that the group chose, else where it fell
            const uint32_t wipePlace = state.hasPullPlace ? state.pullPlace : Bots::BotMemory::placeKey(fell.x, fell.y);
            sBotMemory.noteWipeAt(bot.GetMapId(), wipePlace);
            state.hasPullPlace = false;
            state.pullFought = false;
            if (state.visitWipes < 255)
                ++state.visitWipes;

            if (!state.visitExplores)
                wipeLimit = sBotMemory.wipeLimitAt(bot.GetMapId(), wipePlace, wipeLimit);

            // (a fight of its own, chosen or not, in the last minute: it lies here for some
            // seconds already. Without one it fell, drowned or died of something unknown.)
            const bool hadFight = state.lastFightAt != 0 && Util::getMSTime() - state.lastFightAt < 60000;
            const bool isChosen = state.pullAt != 0 && state.fightStartedAt - state.pullAt < 30000;
            bool isAtBoss = isChosen && state.pullBoss;
            if (!isAtBoss)
            {
                // (a boss that came into the fight)
                thread_local std::vector<Creature*> s_near;
                s_near.clear();
                bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(fell, GroupFightRange, s_near);
                for (Creature* creature : s_near)
                {
                    if (creature != nullptr && creature->IsInWorld() && creature->isAlive() && Bots::isBoss(*creature) && bot.isValidAttackableTarget(creature, nullptr, false))
                    {
                        isAtBoss = true;
                        noteBossPull(state, creature->getGuid());
                    }
                }
            }

            if (isAtBoss)
                ++m_wipesAtBoss;
            else if (isChosen || hadFight)
                ++m_wipesAtTrash;
            else
                ++m_wipesWalking;

            // a boss is tried twice at least, whatever the groups before made of it
            if (isAtBoss)
                wipeLimit = std::max<uint32_t>(wipeLimit, 2);

            // At a place the group has left out already: what stands there stands in its way.
            // Once that can be the way past it; the second time there is no way around it, and
            // the visit ends here, with what is behind it alive.
            bool isNearSkipped = false;
            for (uint8_t i = 0; i < state.avoidCount; ++i)
            {
                if (distance2d(fell, state.avoidSpots[i]) < AvoidRange)
                    isNearSkipped = true;
            }

            if (isNearSkipped && ++state.skippedWipes >= 2)
            {
                ++m_dungeonsBossesLeft;
                ++m_leftNearSkipped;
                noteDungeonOutcome(bot, state, DungeonOutcome::BossesLeft);
                state.dungeonQuit = true;
            }
        }

        if (state.wipes >= wipeLimit && isGuide && !state.dungeonQuit)
        {
            if (state.avoidCount < state.avoidSpots.size())
            {
                state.avoidSpots[state.avoidCount++] = fell;

                if (Bots::DungeonRoute const* route = s_world.routeOf(bot.GetMapId()))
                {
                    const size_t count = std::min(route->points.size(), Bots::DungeonRoute::Limit);
                    for (size_t i = 0; i < count; ++i)
                    {
                        Bots::RoutePoint const& point = route->points[i];
                        if (distance2d(LocationVector(point.x, point.y, point.z, 0.0f), fell) < AvoidRange)
                            state.routeDone[i / 64] |= uint64_t{ 1 } << (i % 64);
                    }
                }

                state.wipes = 0;
                state.hasWipeSpot = false;
                ++m_placesSkipped;
            }
            else
            {
                countGiveUp(GiveUp::MaxWipes);
                noteDungeonOutcome(bot, state, state.bossKills != 0 ? DungeonOutcome::BossesLeft : DungeonOutcome::GivenUp);
                state.dungeonQuit = true;
            }
        }
    }

    // One of the group comes back to life by itself where it lies and raises the others, so
    // nobody runs back. Not when what killed the group stands where it would get up.
    if (!isAlone && !state.dungeonQuit)
    {
        if (canRiseItself(bot))
        {
            state.selfRiseAt = std::max<uint32_t>(Util::getMSTime(), 1);

            thread_local std::vector<Creature*> s_around;
            s_around.clear();
            bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), GroupFightRange, s_around);

            bool isEnemyNear = false;
            for (Creature* creature : s_around)
            {
                if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet())
                    continue;

                const float aggro = aggroRangeOf(*creature, bot);
                if (aggro > 0.0f && bot.CalcDistance(creature) < aggro + 10.0f)
                    isEnemyNear = true;
            }

            ++m_selfRises[isEnemyNear ? 1 : 0];
            if (!isEnemyNear)
            {
                state.wipeSeen = 0;
                bot.resurrect();
                bot.setHealth(bot.getMaxHealth() / 5 + 1);
                if (bot.getPowerType() == POWER_TYPE_MANA)
                    bot.setPower(POWER_TYPE_MANA, bot.getMaxPower(POWER_TYPE_MANA) / 5);
                return true;
            }
        }
        else if (state.wipeSeen < WipeDelay + SelfRiseWait)
        {
            // (it looks at its next step, or has just got up and is seen at the next one)
            for (const uint64_t guid : state.partyGuids)
            {
                Player* member = bot.getWorldMapPlayer(guid);
                if (member != nullptr && member->IsInWorld() && !member->isAlive() && bot.CalcDistance(member) < DeadNearRange && canRiseItself(*member))
                    return true;
            }
        }
    }

    // What a player does after a wipe: release, run back and walk in again. The bot comes back
    // to life at the entrance, half rested. It is moved, so that runs between two updates of
    // the map.
    state.repopAsked = true;

    WorldMap* map = bot.getWorldMap();
    const uint32_t guidLow = bot.getGuidLow();
    const LocationVector entrance(state.plan.dungeonEntrance.x, state.plan.dungeonEntrance.y, state.plan.dungeonEntrance.z + 0.5f, state.plan.dungeonEntrance.o);

    map->queueMapTask([map, guidLow, entrance]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isAlive())
            return;

        player->teleport(entrance, map);
        player->resurrect();
        player->setHealth(player->getMaxHealth() / 2 + 1);
        if (player->getPowerType() == POWER_TYPE_MANA)
            player->setPower(POWER_TYPE_MANA, player->getMaxPower(POWER_TYPE_MANA) / 2);
    });

    return true;
}

// The bot stands in an area on the ground that an enemy made and that hurts: it walks out by
// the shortest way. true: it walks.
bool BotMgr::leaveGround(Player& bot, BotState& state)
{
    thread_local std::vector<DynamicObject*> s_areas;
    s_areas.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<DynamicObject>(bot.GetPosition(), GroundSearchRange, s_areas);

    const LocationVector own = bot.GetPosition();

    for (DynamicObject* area : s_areas)
    {
        if (area == nullptr || !area->IsInWorld())
            continue;

        const float radius = area->getRadius();
        const LocationVector centre = area->GetPosition();
        if (radius <= 0.0f || distance2d(own, centre) > radius + 0.5f || std::fabs(own.z - centre.z) > 8.0f)
            continue;

        Unit* caster = bot.getWorldMapUnit(area->getCasterGuid());
        if (caster == nullptr || caster->isPlayer() || !bot.isHostileTo(caster))
            continue;

        SpellInfo const* spell = sSpellMgr.getSpellInfo(area->getSpellId());
        if (spell == nullptr)
            continue;

        const bool isHarmful = spell->isDamagingSpell() || spell->hasEffectApplyAuraName(SPELL_AURA_PERIODIC_DAMAGE)
            || spell->hasEffectApplyAuraName(SPELL_AURA_PERIODIC_DAMAGE_PERCENT) || spell->hasEffectApplyAuraName(SPELL_AURA_PERIODIC_LEECH)
            || spell->hasEffectApplyAuraName(SPELL_AURA_PERIODIC_TRIGGER_SPELL);
        if (!isHarmful)
            continue;

        // away from the middle, a bot that stands in the middle goes backwards
        float dirX = own.x - centre.x;
        float dirY = own.y - centre.y;
        const float length = std::sqrt(dirX * dirX + dirY * dirY);
        if (length < 0.5f)
        {
            dirX = -std::cos(bot.GetOrientation());
            dirY = -std::sin(bot.GetOrientation());
        }
        else
        {
            dirX /= length;
            dirY /= length;
        }

        const float x = centre.x + dirX * (radius + 4.0f);
        const float y = centre.y + dirY * (radius + 4.0f);

        // no ground there, or a ledge: it stays and fights
        const float ground = bot.getMapHeight(LocationVector(x, y, own.z + 3.0f, 0.0f));
        if (ground < -5000.0f || std::fabs(ground - own.z) > 6.0f)
            return false;

        // (the fight does not call it back in at once)
        state.moveTimer = 1500;
        return BotWalk::walkToward(bot, LocationVector(x, y, ground, 0.0f), MoveIdChase);
    }

    return false;
}

bool BotMgr::updatePvp(Player& bot, BotState& state, uint32_t thinkTime)
{
    countDown(state.bgTimer, thinkTime);
    countDown(state.bgQueueTimer, thinkTime);

    WorldMap* map = bot.getWorldMap();
    const uint32_t guidLow = bot.getGuidLow();

    Battleground* battleground = bot.getBattleground();
    if (battleground == nullptr)
    {
        state.bgInside = 0;

        // The queue has a place: what a client answers with "enter battle". It takes the player
        // out of its map, so the map does it between two updates.
        if (bot.getPendingBattleground() != nullptr)
        {
            if (state.bgTimer == 0 && !bot.isInCombat())
            {
                state.bgTimer = 10000 + Util::getRandomUInt(10000);
                map->queueMapTask([map, guidLow]()
                {
                    Player* player = sObjectMgr.getPlayer(guidLow);
                    if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending())
                        return;

                    Battleground* pending = player->getPendingBattleground();
                    if (pending != nullptr && player->getBattleground() == nullptr)
                        pending->portPlayer(player);
                });
            }
            return false;
        }

        // in the city: into the queue, and again when it did not come up for a long time or when
        // a player waits for another one
        if ((state.bgQueueTimer == 0 || sBotBattle.isQueueWrong(bot, state)) && state.hasHome && onContinent(bot) && bot.isAlive())
        {
            state.bgQueueTimer = 300000 + Util::getRandomUInt(120000);

            const uint32_t type = sBotBattle.pickType(bot);
            state.battle.queuedType = type;
            if (type == 0)
                return false;

            sBattlegroundManager.removePlayerFromQueues(&bot);
            sBattlegroundManager.handleBattlegroundJoin(bot.getSession(), type, 0, false);
            ++m_bgQueues;
        }
        return false;
    }

    if (state.bgInside == 0)
    {
        ++m_bgEntries;
        state.bgTimer = 0;
        state.home = bot.GetPosition();
        state.travelling = false;
        state.eating = false;
        state.battle = BattleState{};
        setSitting(bot, state, false);
    }

    state.bgInside += thinkTime;

    // on a realm without world PvP the flag is taken away after a while
    if (!bot.isPvpFlagSet())
        bot.setPvpFlag();

    // Over, or long enough: out. Nobody is sent home when a battleground ends, a client leaves
    // with the button of the score board.
    // (the bots do not leave a player alone in it)
    const bool isTooLong = state.bgInside > 900000 && state.bgTimer == 0 && !BotBattle::isWatched(bot);
    if (battleground->hasEnded() || isTooLong)
    {
        if (state.bgTimer == 0 && (isTooLong || !bot.isInCombat()))
        {
            state.bgTimer = 20000;
            state.bgQueueTimer = 30000 + Util::getRandomUInt(60000);
            map->queueMapTask([map, guidLow]()
            {
                Player* player = sObjectMgr.getPlayer(guidLow);
                if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending())
                    return;

                if (Battleground* current = player->getBattleground())
                    current->removePlayer(player, false);
            });
        }
        return true;
    }

    if (!battleground->hasStarted())
    {
        chatter(bot, state);
        return true;
    }

    if (worldConfig.bots.battleObjectives)
    {
        sBotBattle.step(bot, state, *battleground);
        return true;
    }

    if (state.targetGuid == 0)
    {
        if (Player* enemy = findEnemyPlayer(bot, 45.0f))
            state.targetGuid = enemy->getGuid();
    }

    if (grindStep(bot, state, false, true))
        return true;

    // nobody here: to where the other side is
    if (Player* enemy = findEnemyPlayer(bot, 2500.0f))
        travelStep(bot, state, enemy->GetPosition());
    else
        wander(bot, state);

    return true;
}

Player* BotMgr::findEnemyPlayer(Player& bot, float range) const
{
    thread_local std::vector<Player*> s_players;
    s_players.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Player>(bot.GetPosition(), range, s_players);

    Player* nearest = nullptr;
    float nearestDistance = range + 1.0f;

    for (Player* player : s_players)
    {
        if (player == nullptr || player == &bot || !player->IsInWorld() || !player->isAlive() || player->getTeam() == bot.getTeam())
            continue;

        if (!bot.isValidAttackableTarget(player))
            continue;

        const float distance = bot.CalcDistance(player);
        if (distance < nearestDistance)
        {
            nearestDistance = distance;
            nearest = player;
        }
    }

    return nearest;
}

void BotMgr::formParty(Player& leader, BotState& state)
{
    const Party party = partyOf(state.plan.partyKey);
    if (party.leaderGuid != leader.getGuidLow())
        return;

    // The same steps as the handler of an accepted invitation. Like there, the member can be
    // on any map.
    for (const uint32_t memberGuid : party.members)
    {
        if (memberGuid == leader.getGuidLow())
            continue;

        Player* member = sObjectMgr.getPlayer(memberGuid);
        if (member == nullptr || !member->IsInWorld() || member->getGroup() != nullptr || member->getTeam() != leader.getTeam())
            continue;

        Group* group = leader.getGroup();
        if (group == nullptr)
        {
            group = sObjectMgr.createGroup();
            if (group == nullptr || !group->AddMember(leader.getPlayerInfo()))
                return;

            ++m_partiesFormed;
        }

        // more than five: a raid group. Once, it rebuilds the subgroups.
        if (state.plan.role == Role::Raid && !group->isRaidGroup())
            group->ExpandToRaid();

        if (group->IsFull())
            return;

        group->AddMember(member->getPlayerInfo());
    }
}

Player* BotMgr::playerOnSameMap(Player& bot, uint32_t guidLow) const
{
    Player* other = sObjectMgr.getPlayer(guidLow);
    if (other == nullptr || other == &bot || !other->IsInWorld() || other->getWorldMap() != bot.getWorldMap())
        return nullptr;

    return other;
}

void BotMgr::queueTeleport(Player& bot, uint32_t mapId, uint32_t instanceId, LocationVector const& position, bool intoInstance)
{
    // A change of map takes the player out of its map. That must not happen in the middle of
    // the update of that player, so the map does it before its next update.
    WorldMap* map = bot.getWorldMap();
    const uint32_t guidLow = bot.getGuidLow();
    const LocationVector target(position.x, position.y, position.z + 0.5f, position.o);

    map->queueMapTask([map, guidLow, mapId, instanceId, target, intoInstance]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || !player->isAlive() || player->isInCombat())
            return;

        if (intoInstance)
            player->setMapEntryPoint(mapId);

        player->safeTeleport(mapId, instanceId, target);
    });
}

void BotMgr::goHome(Player& bot, BotState& state, uint32_t thinkTime)
{
    Plan const& plan = state.plan;

    if (!worldConfig.bots.publicTransport)
    {
        if (state.homeTimer == 0 && !bot.isInCombat())
        {
            state.homeTimer = 60000;
            queueTeleport(bot, plan.homeMap, 0, plan.home, false);
        }
        return;
    }

    // a teleport was asked for and is on its way
    if (state.homeTimer != 0)
        return;

    // in the queue of the dungeon finder: it stays on the ground, the finder takes it from where
    // it stands and a flight or a ship would be cut off
    if (!bot.isOnTaxi() && bot.GetTransport() == nullptr && state.finderStage != 0)
        return;

    // what attacks it on the road is fought, but not in the air and not on a ship
    if (bot.isInCombat() && !bot.isOnTaxi() && !bot.isInFlight() && bot.GetTransport() == nullptr && grindStep(bot, state, false, false))
        return;

    TravelMeans means;
    if (state.travel.stage == TravelStage::None)
    {
        means.clock = getClock(bot, state);
        means.canHearth = worldConfig.bots.hearthBelowPercent != 0 && BotUpkeep::canGoHome(bot);
        means.hearthPlace = bot.getBindPosition();
    }

    // (a flight master takes ways around, its own flying mount does not)
    if (BotFly::canFly(bot, state))
    {
        means.clock.rideSpeed = bot.getSpeedRate(TYPE_FLY, false) * (1.0f + static_cast<float>(state.upkeep.flySpeed) / 100.0f);
        means.clock.mountTime = state.upkeep.flyCastTime;
    }

    switch (s_travel.step(bot, state.travel, plan.teamBit, plan.homeMap, plan.home, means, thinkTime))
    {
        case TravelStep::Arrived:
        {
            setMounted(bot, state, false);
            state.home = bot.GetPosition();
            state.hasHome = true;
            ++m_journeys;
            break;
        }
        case TravelStep::Walk:
        {
            rideTo(bot, state, state.travel.walkTarget);
            travelStep(bot, state, state.travel.walkTarget);
            state.travel.isWayClosed = !worldConfig.bots.teleportFallback && BotWalk::isClosed(state.walk, bot.GetMapId(), state.travel.walkTarget);
            break;
        }
        case TravelStep::Hearth:
        {
            setMounted(bot, state, false);
            sBotUpkeep.goHome(bot);
            break;
        }
        case TravelStep::Portal:
        {
            // What the server does for a player that walks into the area of a portal. The packet
            // handler itself reads from the connection of the client, which a bot does not have.
            setMounted(bot, state, false);
            if (const auto* trigger = sMySQLStore.getAreaTrigger(state.travel.triggerId))
                queueTeleport(bot, trigger->mapId, 0, LocationVector(trigger->x, trigger->y, trigger->z, trigger->o), true);
            break;
        }
        case TravelStep::Teleport:
        {
            setMounted(bot, state, false);
            state.homeTimer = 60000;
            queueTeleport(bot, plan.homeMap, 0, plan.home, false);
            break;
        }
        case TravelStep::Stuck:
        {
            // No way and no teleport: a bot that hunts alone takes a hunting ground of the
            // continent it is on, with the level of that ground. Any other bot stays.
            setMounted(bot, state, false);

            std::mt19937 rng(Util::getRandomUInt(0x7FFFFFFF));
            GrindSpot const* ground = plan.role == Role::Solo && onContinent(bot) ? s_world.pickGrind(plan.teamBit, rng, static_cast<int32_t>(bot.GetMapId())) : nullptr;
            if (ground != nullptr)
            {
                state.plan.homeMap = ground->mapId;
                state.plan.home = ground->pos;
                state.plan.level = std::min(ground->level + 2, m_levelCap);
                state.prepared = false;
            }
            else
            {
                state.home = bot.GetPosition();
                state.hasHome = true;
            }
            break;
        }
        default:
        {
            // it waits, flies or is on a ship
            setMounted(bot, state, false);
            break;
        }
    }
}

// The last steps to a dungeon are made on foot: to the door a player walks into. true: it
// stands there, or it gave the way up.
bool BotMgr::walkToDoor(Player& bot, BotState& state, uint32_t thinkTime)
{
    Plan const& plan = state.plan;
    if (!worldConfig.bots.publicTransport || !plan.hasDungeonDoor || bot.GetMapId() != plan.homeMap || state.doorTimer >= 45000)
        return true;

    state.doorTimer += thinkTime;
    return travelStep(bot, state, plan.dungeonDoor) || BotWalk::isClosed(state.walk, bot.GetMapId(), plan.dungeonDoor);
}

bool BotMgr::travelStep(Player& bot, BotState& state, LocationVector const& target)
{
    // (right below it, on another floor, it is not there)
    const LocationVector own = bot.GetPosition();
    if (distance2d(own, target) < 8.0f && std::fabs(own.z - target.z) < ArriveHeight)
    {
        sBotWalk.arrive(bot, state.walk, target);
        return true;
    }

    if (!bot.movespline->Finalized() || state.moveTimer != 0 || bot.isCastingSpell())
    {
        BotWalk::keep(bot, state.walk);
        return false;
    }

    state.moveTimer = 400;

    // over it, when that is faster
    if (sBotFly.begin(bot, state, target))
        return false;

    // The place is given up. A bot is not put there to get it free, unless the owner of the
    // server wants it: the callers look with BotWalk::isClosed() and do something else.
    if (sBotWalk.step(bot, state.walk, target, MoveIdTravel) == WalkStep::Blocked && worldConfig.bots.teleportFallback)
    {
        sLogger.debug("TestBots : {} is put at {:.0f} {:.0f} {:.0f}, it found no way there", bot.getName(), target.x, target.y, target.z);
        ++m_rescues;
        setMounted(bot, state, false);
        bot.teleport(target, bot.getWorldMap());
        bringPet(bot, target);
    }

    return false;
}

// A bot that is put somewhere on its map takes its pet along: a pet left behind
// runs after its owner through everything that stands between them.
void BotMgr::bringPet(Player& bot, const LocationVector& to) const
{
    Pet* pet = bot.getPet();
    if (pet == nullptr || !pet->IsInWorld() || pet->getWorldMap() != bot.getWorldMap())
        return;

    pet->stopMoving();
    pet->SetPosition(to);
}

// The pet of a bot in a group that plays a dungeon: it does nothing on its own. It is sent
// at the victim of its owner when that one fights the group already, and called back when
// the owner has no victim. A pet that picks its fights brings them to the group.
void BotMgr::updatePet(Player& bot, BotState const& state, Unit* victim) const
{
    Pet* pet = bot.getPet();
    if (pet == nullptr || !pet->IsInWorld() || !pet->isAlive() || pet->getWorldMap() != bot.getWorldMap())
        return;

    AIInterface* ai = pet->getAIInterface();
    if (ai == nullptr)
        return;

    // everywhere else as the core summons it: it defends its owner and itself
    if (!isInDungeonGroup(bot, state))
    {
        if (ai->getReactState() == REACT_PASSIVE)
            ai->setReactState(REACT_DEFENSIVE);
        return;
    }

    if (ai->getReactState() != REACT_PASSIVE)
        ai->setReactState(REACT_PASSIVE);

    if (victim == nullptr)
    {
        // what the button "follow" does
        if (ai->getCurrentTarget() != nullptr)
            ai->enterEvadeMode();
        return;
    }

    // not at a creature that does not fight yet: the first hit is the tank's
    if (!victim->isInCombat() || victim->getTargetGuid() == 0 || ai->getCurrentTarget() == victim || !ai->canOwnerAttackUnit(victim))
        return;

    // what the button "attack" does
    pet->getMovementManager()->remove(FOLLOW_MOTION_TYPE);
    ai->attackStartUnsafe(victim);
}

// A fight began that the group did not choose: what the group did, who was attacked, by what.
void BotMgr::noteUnplannedFight(Player& bot, BotState const& state)
{
    if (state.leadWalking)
        ++m_unplannedWalking;
    else
        ++m_unplannedResting;

    Unit* attacker = state.targetGuid != 0 ? bot.getWorldMapUnit(state.targetGuid) : nullptr;
    if (attacker == nullptr || !attacker->isCreature())
        return;

    const uint64_t attacked = attacker->getTargetGuid();
    if (attacked == bot.getGuid())
    {
        if (state.combatRole == CombatRole::Tank)
            ++m_firstTank;
        else if (state.combatRole == CombatRole::Healer)
            ++m_firstHealer;
        else
            ++m_firstDamage;
    }
    else if (attacked != 0 && attacked == state.tankGuid)
    {
        ++m_firstTank;
    }
    else if (containsGuid(state.healerGuids, attacked))
    {
        ++m_firstHealer;
    }
    else if (containsGuid(state.partyGuids, attacked))
    {
        ++m_firstDamage;
    }
    else if (Unit* other = attacked != 0 ? bot.getWorldMapUnit(attacked) : nullptr; other != nullptr && other->isPet())
    {
        ++m_firstPet;
    }

    // (what it does when nothing is there to fight: a way of its own, or its place)
    Creature* creature = static_cast<Creature*>(attacker);
    const MovementGeneratorType idle = creature->getMovementManager()->getCurrentMovementGeneratorType(MOTION_SLOT_DEFAULT);
    if (idle == WAYPOINT_MOTION_TYPE || idle == RANDOM_MOTION_TYPE || idle == FORMATION_MOTION_TYPE || creature->getWaypointPath() != 0)
        ++m_attackerPatrol;
    else
        ++m_attackerStanding;
}

// creatures that fight the group around the bot
uint32_t BotMgr::countGroupFight(Player& bot, BotState const& state) const
{
    thread_local std::vector<Creature*> s_fighting;
    s_fighting.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), GroupFightRange, s_fighting);

    uint32_t count = 0;
    for (Creature* creature : s_fighting)
    {
        if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet() || !creature->isInCombat())
            continue;

        if (fightsGroup(bot, state, *creature))
            ++count;
    }

    return count;
}

// The way of a bot through its dungeon, a place every few yards: the way back to where
// nothing stands. A bot that was put somewhere else begins a new way.
void BotMgr::noteCrumb(Player& bot, BotState& state) const
{
    if (!bot.isAlive() || bot.isInCombat())
        return;

    const LocationVector own = bot.GetPosition();
    if (state.crumbCount != 0)
    {
        const LocationVector& last = state.crumbs[(state.crumbNext + state.crumbs.size() - 1) % state.crumbs.size()];
        const float distance = distance2d(own, last);
        if (distance < CrumbStep)
            return;

        if (distance > 80.0f)
        {
            state.crumbCount = 0;
            state.crumbNext = 0;
        }
    }

    state.crumbs[state.crumbNext] = own;
    state.crumbNext = static_cast<uint8_t>((state.crumbNext + 1) % state.crumbs.size());
    if (state.crumbCount < state.crumbs.size())
        ++state.crumbCount;
}

// Before a rest in a dungeon: a creature that would see the bot from ten yards nearer stands
// too near (it walks a little, another one comes back to life there). The bot goes back the
// way it came, to the last place where that is not so. true: it walks there.
bool BotMgr::retreatToRest(Player& bot, BotState& state, uint32_t thinkTime)
{
    if (state.retreatTimer >= RetreatLimit || state.crumbCount == 0)
        return false;

    struct Threat
    {
        LocationVector at;
        float range;
    };
    thread_local std::vector<Creature*> s_near;
    thread_local std::vector<Threat> s_threats;
    s_near.clear();
    s_threats.clear();

    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), AIConstants::MaxAutomaticAggroRange + RestMargin, s_near);

    const LocationVector own = bot.GetPosition();
    bool isSeen = false;

    for (Creature* creature : s_near)
    {
        if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet() || creature->isInCombat())
            continue;

        CreatureProperties const* properties = creature->GetCreatureProperties();
        if (properties == nullptr || properties->Type == UNIT_TYPE_CRITTER || properties->isTriggerNpc)
            continue;

        if (std::fabs(creature->GetPositionZ() - own.z) > AheadHeight || !bot.isValidAttackableTarget(creature, nullptr, false))
            continue;

        const float aggro = aggroRangeOf(*creature, bot);
        if (aggro <= 0.0f)
            continue;

        const Threat threat{ creature->GetPosition(), aggro + RestMargin };
        if (distance2d(own, threat.at) < threat.range)
            isSeen = true;

        s_threats.push_back(threat);
    }

    if (!isSeen)
        return false;

    // the last place of its way that is far enough from all of them
    for (size_t back = 1; back <= state.crumbCount; ++back)
    {
        const LocationVector& crumb = state.crumbs[(state.crumbNext + state.crumbs.size() - back) % state.crumbs.size()];

        bool isSafe = true;
        for (Threat const& threat : s_threats)
        {
            if (distance2d(crumb, threat.at) < threat.range)
            {
                isSafe = false;
                break;
            }
        }

        if (!isSafe)
            continue;

        state.retreatTimer += std::max<uint32_t>(thinkTime, 1);
        setSitting(bot, state, false);
        sBotWalk.approach(bot, state.shortWalk, BotWalk::keyOf(crumb), crumb, MoveIdTravel, bot.movespline->Finalized());
        return true;
    }

    return false;
}

// What a meeting stone does: the members of the party that are not at the door are put
// there. Each one by its own map, between two updates, and only one that is alive and
// does not fight (see queueTeleport()).
void BotMgr::summonMembers(Player& bot, BotState& state)
{
    const uint32_t now = std::max<uint32_t>(Util::getMSTime(), 1);
    if (state.summonAt != 0 && now - state.summonAt < SummonEvery)
        return;

    state.summonAt = now;

    for (const uint64_t guid : state.partyGuids)
    {
        Player* member = sObjectMgr.getPlayer(static_cast<uint32_t>(WoWGuid(guid).getCounter()));
        if (member == nullptr || !member->IsInWorld() || !member->isAlive() || member->GetMapId() == state.plan.dungeonMap)
            continue;

        if (member->getWorldMap() == bot.getWorldMap() && bot.CalcDistance(member) <= GatherRange)
            continue;

        queueTeleport(*member, bot.GetMapId(), 0, bot.GetPosition(), false);
        ++m_membersSummoned;
    }
}

// A bot that hunts alone and has run low rides to the nearest vendor that sells what it
// needs for its level, the way it goes to a town with a full backpack. Looked at once in a
// while. true: it is on its way.
bool BotMgr::startFoodErrand(Player& bot, BotState& state)
{
    FoodState& food = state.food;
    const uint32_t now = Util::getMSTime();
    if (food.tripLookAt != 0 && now - food.tripLookAt < FoodTripLook)
        return false;

    food.tripLookAt = std::max<uint32_t>(now, 1);

    if (state.sitting || !state.hasHome || !onContinent(bot) || !sBotFood.needsShopping(bot, state))
        return false;

    bool wantsFood = false;
    bool wantsDrink = false;
    sBotFood.needs(bot, state, wantsFood, wantsDrink);

    FoodVendorSpot const* vendor = s_world.nearestFoodVendor(bot.GetMapId(), bot.GetPosition(), state.plan.teamBit, FoodTripRange, bot.getLevel(), wantsFood, wantsDrink);
    if (vendor == nullptr)
    {
        sBotFood.noteNoTown(state);
        return false;
    }

    food.soloTrip = true;
    sBotFood.noteTrip();

    state.errand = 1;
    state.huntingGround = state.home;
    state.travelling = true;
    state.travelTarget = vendor->pos;
    return true;
}

// How far a bot goes to a town.
static float getErrandRange()
{
    return worldConfig.bots.earnedProgress ? FarErrandRange : TownErrandRange;
}

// To the nearest town, and back to the hunting ground after it. False: there is none in reach.
bool BotMgr::startTownErrand(Player& bot, BotState& state)
{
    TownSpot const* town = s_world.nearestTown(bot.GetMapId(), bot.GetPosition(), state.plan.teamBit, getErrandRange());
    if (town == nullptr)
        return false;

    state.errand = 1;
    state.huntingGround = state.home;
    state.travelling = true;
    state.travelTarget = town->points.empty() ? town->pos : town->points[Util::getRandomUInt(static_cast<uint32_t>(town->points.size()) - 1)];
    return true;
}

// Once in a while: does it have to go somewhere. For food and drink it goes before that, see
// startFoodErrand(). true: it is on its way.
bool BotMgr::errandStep(Player& bot, BotState& state)
{
    if (state.bagTimer != 0)
        return false;

    state.bagTimer = 30000;

    const bool isBroken = BotUpkeep::needsRepair(bot);
    const bool isFull = usedBackpackSlots(bot) >= FullBackpack;
    if (!isBroken && !isFull && !worldConfig.bots.trainerTrips)
        return false;

    if (isBroken && sBotUpkeep.useHearthstone(bot))
    {
        sBotUpkeep.noteRepairTrip();
        state.goals.current = GoalKind::Repair;
        state.goals.target = 0;
        state.upkeep.isHearthing = true;
        state.upkeep.hearthCastAt = Util::getMSTime();
        state.errand = 1;
        state.huntingGround = state.home;
        state.travelling = true;
        state.travelTarget = bot.getBindPosition();
        return true;
    }

    if (startErrand(bot, state))
        return true;

    // no town in reach: the junk is thrown away
    if ((isBroken || isFull) && !worldConfig.bots.earnedProgress)
        sellAndRepair(bot);

    return false;
}

// What a bot that hunts alone spends its time with, for the log.
void BotMgr::noteSoloTime(Player& bot, BotState const& state, uint32_t thinkTime)
{
    SoloTime kind = SoloTime::Looking;
    if (!bot.isAlive())
        kind = SoloTime::Dead;
    else if (state.survival.fleeUntil != 0)
        kind = SoloTime::Running;
    else if (bot.isInCombat())
        kind = SoloTime::Fight;
    else if (state.sitting)
        kind = SoloTime::Rest;
    else if (state.targetGuid != 0 || state.lootGuid != 0)
        kind = SoloTime::Approach;
    else if (state.errand != 0)
        kind = SoloTime::Errand;
    else if (state.travelling || !state.hasHome)
        kind = SoloTime::Ground;
    else if (state.quest.heldCount != 0 || state.quest.hasGiver)
        kind = SoloTime::Quest;

    m_soloTime[static_cast<size_t>(kind)].fetch_add(thinkTime, std::memory_order_relaxed);
}

// What is worth a way the most: the repair of broken equipment, room in the bags, a lesson, a mount.
bool BotMgr::startErrand(Player& bot, BotState& state)
{
    const LocationVector own = bot.GetPosition();
    const uint32_t now = Util::getMSTime();
    const auto travelTime = [&bot, &own](LocationVector const& place)
    {
        return static_cast<uint32_t>(distance2d(own, place) * ErrandWayFactor / std::max(bot.getSpeedRate(TYPE_RUN, false), 1.0f) * 1000.0f);
    };
    const auto danger = [&](LocationVector const& place)
    {
        return s_world.leadsThroughDanger(bot.GetMapId(), own, place, bot.getLevel() + ErrandDangerLevels, state.plan.teamBit) ? 1.0f : 0.0f;
    };

    std::array<GoalOffer, 3> offers;
    if (TownSpot const* town = s_world.nearestTown(bot.GetMapId(), own, state.plan.teamBit, getErrandRange()))
    {
        const uint32_t key = static_cast<uint32_t>(static_cast<int32_t>(town->pos.x / 50.0f)) * 65599u + static_cast<uint32_t>(static_cast<int32_t>(town->pos.y / 50.0f));

        offers[0].kind = GoalKind::Repair;
        offers[0].target = key;
        offers[0].isPossible = BotUpkeep::needsRepair(bot);
        offers[0].benefit = 1.0f;
        offers[0].urgency = 1.0f - static_cast<float>(BotUpkeep::lowestDurability(bot)) / 200.0f;
        offers[0].travelTime = travelTime(town->pos);

        offers[1].kind = GoalKind::EmptyBags;
        offers[1].target = key;
        offers[1].isPossible = usedBackpackSlots(bot) >= FullBackpack;
        offers[1].benefit = 0.9f;
        offers[1].urgency = static_cast<float>(usedBackpackSlots(bot)) / 16.0f;
        offers[1].travelTime = offers[0].travelTime;
    }

    LessonTrip trip;
    if (worldConfig.bots.trainerTrips && onContinent(bot))
        trip = sBotTraining.findTrip(bot, state);

    offers[2].kind = trip.isMount ? GoalKind::BuyMount : GoalKind::Train;
    offers[2].target = trip.entry;
    offers[2].isPossible = trip.entry != 0;
    offers[2].benefit = trip.isMount ? 0.85f : 0.75f;
    offers[2].urgency = trip.isMount ? 1.0f : std::min(0.55f + static_cast<float>(trip.lessons) * 0.1f, 1.0f);
    offers[2].travelTime = travelTime(trip.place);
    if (offers[2].isPossible)
        offers[2].danger = danger(trip.place);

    const GoalChoice choice = chooseGoal(offers, state.goals.memory, bot.getLevel(), now);
    if (choice.index == SIZE_MAX)
        return false;

    GoalOffer const& chosen = offers[choice.index];
    if (chosen.kind == GoalKind::Train || chosen.kind == GoalKind::BuyMount)
    {
        state.errand = 1;
        state.huntingGround = state.home;
        state.travelling = true;
        state.travelTarget = trip.place;
        sBotTraining.noteTrip();
    }
    else
    {
        if (!startTownErrand(bot, state))
            return false;

        if (chosen.kind == GoalKind::Repair)
            sBotUpkeep.noteRepairTrip();
    }

    state.goals.current = chosen.kind;
    state.goals.target = chosen.target;
    state.goals.score = choice.score;
    return true;
}

// The errand is over. What did not work is left alone for a while, longer every time.
void BotMgr::endGoal(Player& bot, BotState& state, bool hasWorked)
{
    GoalState& goals = state.goals;
    if (goals.current == GoalKind::None)
        return;

    if (hasWorked)
    {
        goals.memory.succeed(goals.current, goals.target);
    }
    else
    {
        goals.memory.fail(goals.current, goals.target, GoalFailure::Retry, bot.getLevel(), Util::getMSTime());
        ++m_goalsFailed;
        state.training = TrainingState{};
    }

    goals.current = GoalKind::None;
}

// It hunts and kills nothing, or is on its way and does not come nearer: something else.
void BotMgr::watchActivity(Player& bot, BotState& state, uint32_t thinkTime)
{
    if (state.anchored || bot.isInCombat() || bot.isOnTaxi())
        return;

    // what it does, and how much of it is done
    const uint32_t activity = (state.travelling ? 1u : 0u) + state.errand * 2u;
    const uint64_t marker = state.travelling ? static_cast<uint64_t>(distance2d(bot.GetPosition(), state.travelTarget) / ActivityYards)
        : (uint64_t{ state.goals.kills } << 32 | (bot.getXp() ^ bot.getLevel() << 24));
    if (!state.goals.watch.update(activity, marker, thinkTime, worldConfig.bots.activityMinutes * 60000u))
        return;

    ++m_idleActivities;
    if (!state.travelling && state.errand == 0)
    {
        // nothing to hunt here
        state.travelTimer = 0;
        return;
    }

    endGoal(bot, state, false);
    if (state.food.soloTrip)
    {
        state.food.soloTrip = false;
        sBotFood.noteTripGivenUp();
    }

    // in a town: back to where it hunts
    if (!state.travelling)
    {
        state.auction.stage = AuctionStage::None;
        state.profession.craft = CraftStage::None;
        state.errand = 3;
        state.travelling = true;
        state.travelTarget = state.huntingGround;
        return;
    }

    state.errand = 0;
    state.travelling = false;
    setMounted(bot, state, false);
    state.home = bot.GetPosition();
    state.groundSince = 0;
}

// What the bot is right now, for the counts of all bots that the statistics print: every bot
// adds itself to them and takes itself out again when that changes. Looked at once in a while.
void BotMgr::updateCensus(Player& bot, BotState& state)
{
    const uint32_t now = Util::getMSTime();
    if (state.censusAt != 0 && now - state.censusAt < CensusEvery)
        return;

    state.censusAt = std::max<uint32_t>(now, 1);

    uint16_t mask = CensusPresent;
    uint8_t missing = 0;

    if (worldConfig.bots.eatAndDrink)
    {
        if (sBotFood.countOf(bot, 1) == 0)
            mask |= CensusNoFood;

        if (bot.getMaxPower(POWER_TYPE_MANA) != 0)
        {
            mask |= CensusManaUser;
            if (sBotFood.countOf(bot, 2) == 0)
                mask |= CensusNoDrink;
        }
    }

    Plan const& plan = state.plan;
    if (plan.role == Role::Dungeon || plan.role == Role::Raid)
    {
        const bool raid = plan.role == Role::Raid;
        if (state.food.tripStage != 0)
            mask |= raid ? CensusRaidTrip : CensusDungeonTrip;

        if (plan.leaderGuid == bot.getGuidLow())
        {
            // forming, gathering at the door, hunting outside, on the way in, inside
            uint32_t phase = std::min<uint32_t>(state.gatePhase, 2);
            if (bot.GetMapId() == plan.dungeonMap)
                phase = 4;
            else if (state.dungeonStage == 1)
                phase = 3;

            mask |= static_cast<uint16_t>((raid ? CensusRaidLeader : CensusDungeonLeader) << phase);
            if (phase == 1)
                missing = state.gateMissing;
        }
    }

    applyCensus(state, mask, missing);

    // the visit it leads, in the sums of the visits that run
    const bool runs = state.leadsNow && state.visitStartedAt != 0 && !state.visitNoted;
    applyLiveVisit(state, runs, runs ? (now - state.visitStartedAt) / 60000 : 0u, state.visitPulls, state.bossKills);
}

void BotMgr::applyLiveVisit(BotState& state, bool runs, uint32_t minutes, uint32_t pulls, uint32_t bosses)
{
    const std::array<uint32_t, 4> values = { runs ? 1u : 0u, runs ? minutes : 0u, runs ? pulls : 0u, runs ? bosses : 0u };
    for (size_t i = 0; i < values.size(); ++i)
    {
        if (values[i] != state.liveVisit[i])
        {
            m_liveVisit[i] += static_cast<int64_t>(values[i]) - static_cast<int64_t>(state.liveVisit[i]);
            state.liveVisit[i] = values[i];
        }
    }
}

// A member of the party is outside while the party is in its dungeon: it came out dead, or
// never came in. The one who goes first calls it in, to where it stands.
void BotMgr::summonInside(Player& bot, BotState& state)
{
    const uint32_t now = std::max<uint32_t>(Util::getMSTime(), 1);
    if (state.summonAt != 0 && now - state.summonAt < SummonEvery)
        return;

    state.summonAt = now;

    for (const uint64_t guid : state.partyGuids)
    {
        Player* member = sObjectMgr.getPlayer(static_cast<uint32_t>(WoWGuid(guid).getCounter()));
        if (member == nullptr || !member->IsInWorld() || !member->isAlive() || member->isOnTaxi() || member->GetMapId() == bot.GetMapId())
            continue;

        queueTeleport(*member, bot.GetMapId(), static_cast<uint32_t>(bot.GetInstanceID()), bot.GetPosition(), true);
        ++m_membersSummoned;
    }
}

void BotMgr::applyCensus(BotState& state, uint16_t mask, uint8_t missing)
{
    const uint16_t changed = static_cast<uint16_t>(state.censusMask ^ mask);
    for (size_t bit = 0; bit < m_census.size(); ++bit)
    {
        const uint16_t flag = static_cast<uint16_t>(1u << bit);
        if ((changed & flag) != 0)
            m_census[bit] += (mask & flag) != 0 ? 1 : -1;
    }

    // (the members a leader waits for at the door are in the sum of its kind of group)
    const uint16_t raidLeaderBits = static_cast<uint16_t>(CensusRaidLeader * 0x1F);
    if (state.censusMissing != 0)
        m_gateMissing[(state.censusMask & raidLeaderBits) != 0 ? 1 : 0] -= state.censusMissing;
    if (missing != 0)
        m_gateMissing[(mask & raidLeaderBits) != 0 ? 1 : 0] += missing;

    state.censusMask = mask;
    state.censusMissing = missing;
}

// A bot of a party, of a dungeon or raid group, or one that lives in a city gets its food and
// drink like a player: from a vendor. When it has run low, has the money and is not in an
// instance, it rides to the nearest vendor that sells what it needs, buys there and rides
// back to where it was. true: the step of the bot is used.
bool BotMgr::foodTrip(Player& bot, BotState& state)
{
    FoodState& food = state.food;
    const uint32_t now = Util::getMSTime();

    if (food.tripStage == 0)
    {
        if (food.tripLookAt != 0 && now - food.tripLookAt < FoodTripLook)
            return false;

        food.tripLookAt = std::max<uint32_t>(now, 1);

        // (not out of a fight, not on its way into the dungeon, and in an instance nobody sells anything)
        if (bot.isInCombat() || state.targetGuid != 0 || state.lootGuid != 0 || state.sitting || !state.hasHome || state.dungeonStage == 1 || !onContinent(bot))
            return false;

        if (!sBotFood.needsShopping(bot, state))
            return false;

        bool wantsFood = false;
        bool wantsDrink = false;
        sBotFood.needs(bot, state, wantsFood, wantsDrink);

        // A group stocks up before it sets out and after its visit. While one of it is in the
        // dungeon or the raid nobody rides off for food: who is inside stays, who is outside
        // goes in. There a bot has what it brought, what the mage of its group gives it and
        // what a sitting character gets back by itself.
        Plan const& plan = state.plan;
        if (plan.role == Role::Dungeon || plan.role == Role::Raid)
        {
            if (state.dungeonStage != 0)
                return false;

            // a group that gathers is not held up for a stock that is not used up yet: with
            // half of what makes it go left, the bot goes after the visit
            const uint32_t half = std::max<uint32_t>(worldConfig.bots.buyAtCount / 2, 1);
            if (!(wantsFood && food.foodHave < half) && !(wantsDrink && food.drinkHave < half))
                return false;

            Player* leader = plan.leaderGuid != bot.getGuidLow() ? sObjectMgr.getPlayer(plan.leaderGuid) : nullptr;
            if (leader != nullptr && leader->IsInWorld() && leader->GetMapId() == plan.dungeonMap)
                return false;

            // ... and not more than two of a group are away from the door at once. (Where
            // the others are is read, nothing else of them.)
            uint32_t away = 0;
            for (const uint64_t guid : state.partyGuids)
            {
                Player* member = sObjectMgr.getPlayer(static_cast<uint32_t>(WoWGuid(guid).getCounter()));
                if (member == nullptr || !member->IsInWorld())
                    continue;

                if (member->GetMapId() == plan.dungeonMap)
                    return false;

                if (member->GetMapId() != plan.homeMap || distance2d(member->GetPosition(), plan.home) > FoodAwayRange)
                    ++away;
            }

            if (away >= 2)
                return false;
        }

        FoodVendorSpot const* vendor = s_world.nearestFoodVendor(bot.GetMapId(), bot.GetPosition(), plan.teamBit, FoodTripRange, bot.getLevel(), wantsFood, wantsDrink);
        if (vendor == nullptr)
        {
            sBotFood.noteNoTown(state);
            return false;
        }

        food.tripStage = 1;
        food.tripTries = 0;
        food.tripMap = bot.GetMapId();
        food.tripBack = bot.GetPosition();
        food.tripTarget = vendor->pos;
        food.tripUntil = now + FoodTripLimit;
        food.tripDistance = distance2d(bot.GetPosition(), food.tripTarget);
        sBotFood.noteTrip();
    }

    const LocationVector target = food.tripStage == 1 ? food.tripTarget : food.tripBack;
    const float distance = distance2d(bot.GetPosition(), target);

    // Called away (to the door by its leader, to a graveyard, into an instance), or too long
    // on the road: the trip is over where the bot is now.
    if (bot.GetMapId() != food.tripMap || !onContinent(bot) || distance > food.tripDistance + 200.0f || static_cast<int32_t>(now - food.tripUntil) >= 0)
    {
        if (food.tripStage == 1)
        {
            sBotFood.noteNoTown(state);
            sBotFood.noteTripGivenUp();
        }

        food.tripStage = 0;
        setMounted(bot, state, false);
        return false;
    }

    food.tripDistance = std::min(food.tripDistance, distance);

    // on the road only what attacks is fought
    if (grindStep(bot, state, false, false))
        return true;

    rideTo(bot, state, target);
    if (!travelStep(bot, state, target))
    {
        // no way there, or none back: see above
        if (BotWalk::isClosed(state.walk, bot.GetMapId(), target))
            food.tripUntil = now;

        return true;
    }

    setMounted(bot, state, false);

    if (food.tripStage == 1)
    {
        // A bot of a group makes no other trips to a town: what it looted fills its bags,
        // and into full bags nothing is bought. It sells first, the vendor is here.
        sBotFood.noteTripArrived();
        sellAndRepair(bot);
        sBotFood.buyNear(bot, state);

        // one trip is what a group waits for: the next one is made after its visit, not before
        sBotFood.noteNoTown(state);

        food.tripStage = 2;
        food.tripUntil = now + FoodTripLimit;
        food.tripDistance = distance2d(bot.GetPosition(), food.tripBack);
        return true;
    }

    food.tripStage = 0;
    return false;
}

// How fast it is on its feet and on its mount, as the core moves it: with its auras, and with
// the cast of the mount.
TravelClock BotMgr::getClock(Player& bot, BotState const& state) const
{
    const float plainSpeed = bot.getSpeedRate(TYPE_RUN, false);
    const float currentSpeed = bot.getSpeedRate(TYPE_RUN, true);

    TravelClock clock;
    clock.minGain = worldConfig.bots.mountMinGain;
    if (BotSwim::isSwimming(bot))
    {
        clock.walkSpeed = bot.getSpeedRate(TYPE_SWIM, true);
        return clock;
    }

    if (state.mounted || bot.isMounted())
    {
        clock.walkSpeed = plainSpeed;
        clock.rideSpeed = currentSpeed;
        return clock;
    }

    clock.walkSpeed = currentSpeed;
    if (!worldConfig.bots.mounted || bot.isInCombat() || (!onContinent(bot) && bot.getBattleground() == nullptr))
        return clock;

    if (!worldConfig.bots.realMounts || !sBotUpkeep.hasMounts())
    {
        // (only a display, as if it had cast)
        if (bot.getLevel() >= 20 && !worldConfig.bots.earnedProgress)
        {
            clock.rideSpeed = plainSpeed * (bot.getLevel() >= 40 ? 2.0f : 1.6f);
            clock.mountTime = DefaultMountTime;
        }
        return clock;
    }

    SpellInfo const* spell = state.upkeep.mountSpell != 0 ? sSpellMgr.getSpellInfo(state.upkeep.mountSpell) : nullptr;
    if (spell != nullptr)
    {
        clock.rideSpeed = plainSpeed * (1.0f + static_cast<float>(state.upkeep.mountSpeed) / 100.0f);
        clock.mountTime = std::max<uint32_t>(getCastTime(sSpellCastTimesStore.lookupEntry(spell->getCastingTimeIndex())), 1);
    }
    return clock;
}

// On the mount when that gets it there sooner, with the time it takes to get on it.
void BotMgr::rideTo(Player& bot, BotState& state, LocationVector const& target)
{
    // (travelStep() gets it on its flying mount)
    if (sBotFly.isWorthIt(bot, state, target))
        return;

    if (getClock(bot, state).isRideFaster(BotWalk::getRemaining(bot, state.walk, target)))
        setMounted(bot, state, true);
}

void BotMgr::setMounted(Player& bot, BotState& state, bool mounted)
{
    // not in the air
    if (BotFly::isInAir(state.fly))
        return;

    const bool hasRealMount = worldConfig.bots.realMounts && sBotUpkeep.hasMounts();

    // what the core has taken from it (indoors, in water), or a cast that was finished in the meantime
    if (hasRealMount && !state.upkeep.hasPlainMount)
        state.mounted = bot.isMounted();

    if (state.mounted == mounted || (mounted && !worldConfig.bots.mounted))
        return;

    if (mounted)
    {
        if (bot.isInCombat() || (!onContinent(bot) && bot.getBattleground() == nullptr))
            return;

        if (hasRealMount)
        {
            state.mounted = sBotUpkeep.mount(bot, state) == MountStep::Sits;
            return;
        }

        if (bot.getLevel() < 20 || worldConfig.bots.earnedProgress)
            return;

        state.upkeep.hasPlainMount = true;
        bot.mount(MountDisplay);
        bot.setSpeedRate(TYPE_RUN, bot.getSpeedRate(TYPE_RUN, false) * (bot.getLevel() >= 40 ? 2.0f : 1.6f), true);
    }
    else
    {
        bot.dismount();
        if (state.upkeep.hasPlainMount)
            bot.setSpeedRate(TYPE_RUN, bot.getSpeedRate(TYPE_RUN, false), true);
        state.upkeep.hasPlainMount = false;
    }

    state.mounted = mounted;
}

void BotMgr::setSitting(Player& bot, BotState& state, bool sitting)
{
    if (state.sitting == sitting)
        return;

    bot.setStandState(sitting ? STANDSTATE_SIT : STANDSTATE_STAND);
    state.sitting = sitting;
}

void BotMgr::chatter(Player& bot, BotState& state)
{
    if (state.chatTimer != 0 || !worldConfig.bots.chatter)
        return;

    state.chatTimer = 180000 + Util::getRandomUInt(600000);

    constexpr uint32_t phraseCount = static_cast<uint32_t>(sizeof(Phrases) / sizeof(Phrases[0]));
    bot.sendChatMessage(CHAT_MSG_SAY, LANG_UNIVERSAL, Phrases[Util::getRandomUInt(phraseCount - 1)]);
    bot.emote(Util::getRandomUInt(1) == 0 ? EMOTE_ONESHOT_TALK : EMOTE_ONESHOT_WAVE);
    ++m_chats;
}

uint32_t BotMgr::usedBackpackSlots(Player& bot) const
{
    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return 0;

    uint32_t used = 0;
    uint32_t free = 0;
    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        if (items->GetInventoryItem(slot) != nullptr)
            ++used;
    }

    // as long as there is room in the other bags the backpack counts as that much emptier
    for (int16_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Item const* bag = items->GetInventoryItem(bagSlot);
        if (bag == nullptr || !bag->isContainer() || bag->getItemProperties() == nullptr)
            continue;

        for (uint32_t slot = 0; slot < bag->getItemProperties()->ContainerSlots; ++slot)
        {
            if (items->GetInventoryItem(bagSlot, static_cast<int16_t>(slot)) == nullptr)
                ++free;
        }
    }

    return used - std::min(used, free);
}

void BotMgr::sellAndRepair(Player& bot)
{
    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return;

    // what is better than the equipment is put on first, so that the old pieces are sold
    BotState const* state = worldConfig.bots.upgradeGear && bot.getSession() != nullptr ? bot.getSession()->getBotState() : nullptr;
    if (state != nullptr)
        Bots::upgradeGear(bot, state->combatRole);

    // A better item that could not be put on yet (the bot is in a fight, or the backpack had no
    // room for what it wears) is kept. Only a few, so that the backpack never stays full.
    uint32_t keptUpgrades = 0;

    // Food and drink the bot may use are kept, up to what it carries of them (see
    // BotFood.FoodCount): the rest of what it looted is sold like everything else.
    uint32_t foodHave = sBotFood.countOf(bot, 1);
    uint32_t drinkHave = sBotFood.countOf(bot, 2);

    // ... and what its recipes need
    BotState const* ownState = bot.getSession() != nullptr ? bot.getSession()->getBotState() : nullptr;
    StockList stock = ownState != nullptr ? sBotProfession.wantedMaterials(bot, *ownState) : StockList{};

    // ... and some of the potions, scrolls and elixirs it may use (see BotSurvival.KeepStacks)
    uint32_t keptPotions = 0;

    // everything else in the bags but the hearthstone goes to the vendor
    thread_local std::vector<std::pair<int16_t, int16_t>> s_places;
    s_places.clear();
    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        s_places.emplace_back(static_cast<int16_t>(INVENTORY_SLOT_NOT_SET), slot);
    for (int16_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Item const* bag = items->GetInventoryItem(bagSlot);
        if (bag == nullptr || !bag->isContainer() || bag->getItemProperties() == nullptr)
            continue;

        for (uint32_t slot = 0; slot < bag->getItemProperties()->ContainerSlots; ++slot)
            s_places.emplace_back(bagSlot, static_cast<int16_t>(slot));
    }

    for (auto const& [container, slot] : s_places)
    {
        Item* item = items->GetInventoryItem(container, slot);
        if (item == nullptr || item->getEntry() == HearthstoneEntry)
            continue;

        // a bag it can still put on
        if (worldConfig.bots.buyBags && item->isContainer())
            continue;

        // a mount it has paid for
        if (worldConfig.bots.earnedProgress && sBotUpkeep.isMountItem(item->getEntry()))
            continue;

        // what it shoots with
        if (bot.getAmmoId() != 0 && item->getEntry() == bot.getAmmoId())
            continue;

        // the pick, the knife, the hammer of its profession
        if (bot.getSession() != nullptr && bot.getSession()->getBotState() != nullptr && sBotProfession.isKeptTool(*bot.getSession()->getBotState(), item->getEntry()))
            continue;

        // what a quest of the bot asks for or gave it
        if (sBotQuest.keepsItem(bot, item->getEntry()))
            continue;

        if (sBotSurvival.keepsItem(bot, *item, keptPotions))
            continue;

        if (stock.keep(item->getEntry(), std::max<uint32_t>(1, item->getStackCount())))
            continue;

        if (const uint8_t kind = sBotFood.kindFor(bot, item->getEntry()); kind != 0)
        {
            uint32_t& have = kind == 1 ? foodHave : drinkHave;
            const uint32_t wanted = std::max<uint32_t>(kind == 1 ? worldConfig.bots.foodCount : worldConfig.bots.drinkCount, 20);
            if (have <= wanted)
                continue;

            have -= std::min(have, item->getStackCount());
        }

        if (state != nullptr && keptUpgrades < MaxKeptUpgrades && item->getItemProperties() != nullptr
            && Bots::isGearUpgrade(bot, state->combatRole, *item->getItemProperties()))
        {
            ++keptUpgrades;
            continue;
        }

        const uint32_t price = item->getSellPrice(item->getStackCount());
        if (price != 0)
            bot.modCoinage(price);

        items->SafeFullRemoveItemFromSlot(container, slot);
    }

    // the weapon first, should the money not do for everything
    if (Item* weapon = items->GetInventoryItem(EQUIPMENT_SLOT_MAINHAND))
        weapon->repairItem(&bot);

    for (int16_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (Item* item = items->GetInventoryItem(slot))
            item->repairItem(&bot);
    }
}

void BotMgr::rebuildSpells(Player& bot, BotState& state) const
{
    state.spellLevel = bot.getLevel();
    state.attackSpells.clear();
    state.healSpells.clear();
    state.spellCursor = 0;

    for (const uint32_t spellId : bot.getSpellSet())
    {
        SpellInfo const* spell = sSpellMgr.getSpellInfo(spellId);
        if (spell == nullptr || spell->isPassive() || spell->isProfession())
            continue;

        // the attack and shoot "spells" belong to the swing timer and need the right weapon
        if (spell->hasEffect(SPELL_EFFECT_ATTACK) || spell->isRangedAutoRepeat())
            continue;

        if (spell->isHealingSpell())
            state.healSpells.push_back(spell);
        else if (spell->isDamagingSpell())
            state.attackSpells.push_back(spell);
    }

    // the same order on every run, the highest (newest) spells first
    const auto byId = [](SpellInfo const* left, SpellInfo const* right) { return left->getId() > right->getId(); };
    std::sort(state.attackSpells.begin(), state.attackSpells.end(), byId);
    std::sort(state.healSpells.begin(), state.healSpells.end(), byId);

    // a character of level 80 knows every rank of every spell: the best dozen is what it uses
    if (state.attackSpells.size() > 12)
        state.attackSpells.resize(12);
    if (state.healSpells.size() > 4)
        state.healSpells.resize(4);

    // class play: the same spells by what they do
    if (isClassPlay())
        Bots::buildSpellBook(bot, state.book);
}

Unit* BotMgr::findTarget(Player& bot, bool onlyAttackers, bool elitesToo) const
{
    thread_local std::vector<Creature*> s_creatures;
    s_creatures.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), worldConfig.bots.searchRange, s_creatures);

    struct Candidate
    {
        Creature* creature;
        float score;
        bool forQuest;
    };
    thread_local std::vector<Candidate> s_candidates;
    s_candidates.clear();

    const uint64_t ownGuid = bot.getGuid();
    const uint32_t ownLevel = bot.getLevel();
    bool attacked = false;

    // what the quests of the bot ask for, see BotQuest.hpp
    QuestState const* quests = Bots::questTargetsOf(bot);

    // what its recipes ask for, see BotProfession.hpp
    BotState* anyState = bot.getSession() != nullptr ? bot.getSession()->getBotState() : nullptr;
    Bots::ShortWalk const* ownWalk = anyState != nullptr ? &anyState->shortWalk : nullptr;
    BotState* ownState = onlyAttackers ? nullptr : anyState;
    ProfessionState const* professions = nullptr;
    if (ownState != nullptr)
    {
        sBotProfession.updateMissing(bot, *ownState);
        professions = &ownState->profession;
    }

    for (Creature* creature : s_creatures)
    {
        if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet())
            continue;

        // no way to it a moment ago
        if (ownWalk != nullptr && BotWalk::isClosed(*ownWalk, creature->getGuid()))
            continue;

        const bool attacksBot = creature->getTargetGuid() == ownGuid && creature->isInCombat();
        const bool forQuest = quests != nullptr && Bots::isQuestTarget(*quests, creature->getEntry());

        if (!attacksBot)
        {
            if (onlyAttackers)
                continue;

            CreatureProperties const* properties = creature->GetCreatureProperties();
            if (properties == nullptr || properties->Type == UNIT_TYPE_CRITTER || properties->NPCFLags != 0)
                continue;

            if (!elitesToo && properties->Rank != 0)
                continue;

            // alone a player hunts what is at or below its own level, for a quest a little above it
            if (creature->getLevel() > ownLevel + (forQuest ? 2u : 0u))
                continue;

            // somebody else fights it
            if (creature->isTagged() && !creature->isTaggedByPlayerOrItsGroup(&bot))
                continue;

            if (std::fabs(creature->GetPositionZ() - bot.GetPositionZ()) > 12.0f)
                continue;
        }

        if (!bot.isValidAttackableTarget(creature))
            continue;

        float score = bot.CalcDistance(creature);
        if (attacksBot)
        {
            score -= 1000.0f;
            attacked = true;
        }
        else if (forQuest)
        {
            // a creature of a quest comes before one that only stands nearer
            score *= 0.2f;
        }
        else if (professions != nullptr && sBotProfession.dropsMissing(*professions, creature->getEntry()))
        {
            // ... and then one that drops what the bot needs for its craft
            score *= 0.5f;
        }

        s_candidates.push_back({ creature, score, forQuest });
    }

    // a creature that stands with others brings them along: the ones that stand alone first
    for (Candidate& candidate : s_candidates)
    {
        if (candidate.score < 0.0f)
            continue;

        uint32_t company = 0;
        for (const Candidate& other : s_candidates)
        {
            if (other.creature != candidate.creature && other.score >= 0.0f && candidate.creature->CalcDistance(other.creature) < 12.0f)
                ++company;
        }

        candidate.score += 15.0f * static_cast<float>(company);
    }

    // hurt and left alone: eat first
    if (!attacked && bot.getHealthPct() < 60)
        return nullptr;

    std::sort(s_candidates.begin(), s_candidates.end(), [](Candidate const& left, Candidate const& right) { return left.score < right.score; });

    // Alone, a creature that kills bots of this level far more often than the others do is
    // left where it is, see BotMemory.hpp: the next one is taken. Asked for the few that are
    // looked at here only. When nothing else is there the bot fights it all the same.
    const bool isAlone = bot.getGroup() == nullptr;
    Creature* avoided = nullptr;

    uint32_t checked = 0;
    for (const Candidate& candidate : s_candidates)
    {
        if (candidate.score < 0.0f)
            return candidate.creature;

        if (bot.IsWithinLOSInMap(candidate.creature))
        {
            if (!isAlone || candidate.forQuest || !sBotMemory.isDangerous(candidate.creature->getEntry(), ownLevel))
                return candidate.creature;

            if (avoided == nullptr)
                avoided = candidate.creature;
        }

        if (++checked >= 3)
            break;
    }

    return avoided;
}

// false: there is no way to it, it is left alone for a while.
bool BotMgr::moveNear(Player& bot, BotState& state, Unit const& target, float distance)
{
    const LocationVector own = bot.GetPosition();
    const LocationVector there = target.GetPosition();

    float dirX = own.x - there.x;
    float dirY = own.y - there.y;
    const float length = std::sqrt(dirX * dirX + dirY * dirY);
    if (length < 0.1f)
        return true;

    dirX /= length;
    dirY /= length;

    const bool mayOrder = state.moveTimer == 0;
    if (mayOrder)
        state.moveTimer = 1000;

    const float stopAt = std::min(distance, length);
    const LocationVector place(there.x + dirX * stopAt, there.y + dirY * stopAt, there.z, 0.0f);
    return sBotWalk.approach(bot, state.shortWalk, target.getGuid(), place, MoveIdChase, mayOrder, &there) != WalkStep::Blocked;
}

void BotMgr::fight(Player& bot, BotState& state, Unit& victim)
{
    if (bot.getTargetGuid() != victim.getGuid())
        bot.setTargetGuid(victim.getGuid());

    const bool moving = !bot.movespline->Finalized();
    const bool casting = bot.isCastingSpell();
    const float distance = bot.CalcDistance(&victim);

    // the spell and swing checks of the server use the orientation of the bot
    if (!casting && !bot.isInFront(&victim))
    {
        const float angle = bot.getAbsoluteAngle(&victim);
        if (moving)
            bot.SetOrientation(angle);
        else
            bot.setFacing(angle);
    }

    if (!bot.isAttacking())
    {
        bot.smsg_AttackStart(&victim);
        bot.eventAttackStart();
    }

    bool castSomething = false;
    if (!casting && !state.attackSpells.empty())
    {
        const uint32_t spellCount = static_cast<uint32_t>(state.attackSpells.size());
        for (uint32_t attempt = 0; attempt < std::min<uint32_t>(spellCount, 3); ++attempt)
        {
            SpellInfo const* spell = state.attackSpells[state.spellCursor % spellCount];
            ++state.spellCursor;

            const float range = spell->getMaxRange(false, &bot);
            if (range > 0.0f && distance > range + 3.0f)
                continue;

            const SpellCastResult result = bot.castSpell(&victim, spell, false);
            if (result == SPELL_CAST_SUCCESS)
            {
                ++m_casts;
                castSomething = true;
                break;
            }

            // stand still for the next try
            if (result == SPELL_FAILED_MOVING)
            {
                bot.stopMoving();
                break;
            }
        }
    }

    if (castSomething || casting)
        return;

    // a caster keeps its distance while it has power for spells, everybody else goes in
    const bool fromRange = fightsFromRange(bot) && !state.attackSpells.empty() && bot.getPowerPct(bot.getPowerType()) >= 15;
    if (fromRange)
    {
        if (distance > worldConfig.bots.casterRange + 5.0f || !bot.IsWithinLOSInMap(&victim))
            moveNear(bot, state, victim, bot.IsWithinLOSInMap(&victim) ? worldConfig.bots.casterRange - 5.0f : 1.5f);
    }
    else if (!bot.canReachWithAttack(&victim))
    {
        moveNear(bot, state, victim, 1.5f);
    }
}

void BotMgr::fightClassPlay(Player& bot, BotState& state, Unit& victim)
{
    if (bot.getTargetGuid() != victim.getGuid())
        bot.setTargetGuid(victim.getGuid());

    const CombatRole role = state.combatRole;
    const bool moving = !bot.movespline->Finalized();
    const bool casting = bot.isCastingSpell();
    const uint32_t now = Util::getMSTime();

    // A fight begins when the bot has not fought for a moment, and it has not begun while the
    // victim does not fight: the time of area damage is counted from here, see castInFight().
    if (now - state.lastFightAt > 4000 || (victim.isCreature() && !victim.isInCombat()))
        state.fightStartedAt = now;
    state.lastFightAt = now;

    // The pull: the pack has seen the tank, and the tank goes back to where its group stands.
    // To a place of its way that the creature does not see, when there is one near: then one
    // that casts comes too and does not stay in the middle of the next pack.
    if (role == CombatRole::Tank && state.pullBackArmed && victim.getGuid() == state.walkGuid && victim.isInCombat())
    {
        state.pullBackArmed = false;

        const LocationVector own = bot.GetPosition();
        if (distance2d(own, state.pullFrom) > 6.0f)
        {
            state.pullBackUntil = std::max<uint32_t>(now + PullBackTime, 1);

            for (size_t back = 1; back <= state.crumbCount; ++back)
            {
                const LocationVector& crumb = state.crumbs[(state.crumbNext + state.crumbs.size() - back) % state.crumbs.size()];
                const float away = distance2d(crumb, own);
                if (away > PullBackReach)
                    break;

                if (away > 8.0f && !victim.IsWithinLOS(crumb))
                {
                    state.pullFrom = crumb;
                    break;
                }
            }
        }
    }

    if (state.pullBackUntil != 0)
    {
        const float left = distance2d(bot.GetPosition(), state.pullFrom);
        const bool isOver = static_cast<int32_t>(state.pullBackUntil - now) <= 0 || victim.getGuid() != state.walkGuid;
        if (isOver || (left < 4.0f && bot.CalcDistance(&victim) < 8.0f))
        {
            state.pullBackUntil = 0;
        }
        else
        {
            // on its way, or there and the pack is still coming
            if (left >= 4.0f)
            {
                // (no way back to it: the fight is here)
                if (sBotWalk.approach(bot, state.shortWalk, BotWalk::keyOf(state.pullFrom), state.pullFrom, MoveIdChase, bot.movespline->Finalized()) == WalkStep::Blocked)
                    state.pullBackUntil = 0;
            }
            else if (!bot.isInFront(&victim))
            {
                bot.setFacing(bot.getAbsoluteAngle(&victim));
            }
            return;
        }
    }

    // The tank goes in first: everybody else leaves a creature that does not fight yet to it
    // for a few seconds.
    if (role != CombatRole::Tank && state.tankGuid != 0 && victim.isCreature() && !victim.isInCombat())
    {
        if (state.holdGuid != victim.getGuid())
        {
            state.holdGuid = victim.getGuid();
            state.holdUntil = now + 5000;
        }

        if (static_cast<int32_t>(state.holdUntil - now) > 0)
        {
            Player* tank = bot.getWorldMapPlayer(state.tankGuid);
            if (tank != nullptr && tank->IsInWorld() && tank->isAlive() && bot.CalcDistance(tank) < worldConfig.bots.leashRange)
                return;
        }
    }

    // ... and for a moment after the fight has begun: the first hit is the tank's.
    // (not the healer: what it casts first is a heal for who is hurt, see castInFight())
    if (role == CombatRole::Damage && state.tankGuid != 0 && victim.isCreature() && now - state.fightStartedAt < TankFirstTime && victim.getTargetGuid() != bot.getGuid())
    {
        Player* tank = bot.getWorldMapPlayer(state.tankGuid);
        if (tank != nullptr && tank->IsInWorld() && tank->isAlive() && bot.CalcDistance(tank) < worldConfig.bots.leashRange)
            return;
    }

    // ... and while the tank brings the pack: who does the damage waits where the group stands.
    if (role == CombatRole::Damage && state.tankGuid != 0 && victim.isCreature() && now - state.fightStartedAt < PullBackTime
        && victim.getTargetGuid() == state.tankGuid && isInDungeonGroup(bot, state))
    {
        Player* tank = bot.getWorldMapPlayer(state.tankGuid);
        if (tank != nullptr && tank->IsInWorld() && tank->isAlive() && tank->CalcDistance(&victim) > 10.0f && bot.CalcDistance(tank) < worldConfig.bots.leashRange)
            return;
    }

    // A creature the tank should hold has turned to the bot: the bot lets go of it for a
    // moment, so that the tank gets it back. Not again for a while: a tank that cannot hold it
    // does not stop the bot for ever.
    if (role == CombatRole::Damage && state.tankGuid != 0 && victim.isCreature() && victim.getTargetGuid() == bot.getGuid())
    {
        if (state.backOffGuid != victim.getGuid() || now - state.backOffAt >= BackOffEvery)
        {
            Player* tank = bot.getWorldMapPlayer(state.tankGuid);
            if (tank != nullptr && tank->IsInWorld() && tank->isAlive() && bot.CalcDistance(tank) < worldConfig.bots.leashRange)
            {
                state.backOffGuid = victim.getGuid();
                state.backOffAt = now;
            }
        }

        if (state.backOffGuid == victim.getGuid() && now - state.backOffAt < BackOffTime)
        {
            if (bot.isAttacking())
                bot.eventAttackStop();
            return;
        }
    }

    // the spell and swing checks of the server use the orientation of the bot (a heal needs
    // none, the healer looks at the victim for the damage it does when nobody is hurt)
    if (!casting && !bot.isInFront(&victim))
    {
        const float angle = bot.getAbsoluteAngle(&victim);
        if (moving)
            bot.SetOrientation(angle);
        else
            bot.setFacing(angle);
    }

    if (!bot.isAttacking())
    {
        bot.smsg_AttackStart(&victim);
        bot.eventAttackStart();
    }

    if (casting)
        return;

    if (Bots::castInFight(bot, state, victim))
    {
        ++m_casts;
        return;
    }

    // it stopped to cast, or a cast started that the core did not report as one
    if (bot.isCastingSpell())
        return;

    // A healer with a tank stays where it sees the tank and reaches it with a heal: it does
    // not walk to the victim, which stands in the middle of its pack.
    if (role == CombatRole::Healer && state.tankGuid != 0)
    {
        Player* tank = bot.getWorldMapPlayer(state.tankGuid);
        if (tank != nullptr && tank->IsInWorld() && tank->isAlive())
        {
            bool goesNearer = bot.CalcDistance(tank) > HealerTankRange;
            if (!goesNearer && now - state.sightCheckedAt >= 2000)
            {
                state.sightCheckedAt = now;
                goesNearer = !bot.IsWithinLOSInMap(tank);
            }

            // ... behind it, away from what it fights: beside the tank stands the next pack
            if (!goesNearer && now - state.behindAt >= BehindTankEvery && isAheadOf(bot, *tank))
                goesNearer = true;

            if (goesNearer)
            {
                state.behindAt = now;
                moveBehind(bot, state, *tank, HealerTankDistance);
            }
            return;
        }
    }

    // Hurt badly and hit by its victim: to the tank with it, where the tank takes it over
    // and the healer stands.
    if (role == CombatRole::Damage && state.tankGuid != 0 && victim.isCreature() && victim.getTargetGuid() == bot.getGuid() && bot.getHealthPct() < FleeToTankBelow)
    {
        Player* tank = bot.getWorldMapPlayer(state.tankGuid);
        if (tank != nullptr && tank->IsInWorld() && tank->isAlive() && bot.CalcDistance(tank) < worldConfig.bots.leashRange)
        {
            if (bot.CalcDistance(tank) > 6.0f)
                moveNear(bot, state, *tank, 3.0f);
            return;
        }
    }

    const float distance = bot.CalcDistance(&victim);

    // A healer stays back whatever happens, a tank goes in. Everybody else as before: a caster
    // keeps its distance while it has power for spells.
    bool fromRange = false;
    if (role == CombatRole::Healer)
        fromRange = true;
    else if (role != CombatRole::Tank)
        fromRange = fightsFromRange(bot) && Bots::hasRangedAttack(state.book) && bot.getPowerPct(bot.getPowerType()) >= 15;

    // Who fights from a distance stays with the tank: at its full range it stands alone, next
    // to the pack behind it, and what comes for it is far from the tank.
    if (fromRange && role == CombatRole::Damage && state.tankGuid != 0)
    {
        Player* tank = bot.getWorldMapPlayer(state.tankGuid);
        if (tank != nullptr && tank->IsInWorld() && tank->isAlive() && bot.CalcDistance(tank) < worldConfig.bots.leashRange)
        {
            // (too far from it, or beside it and in front of it: behind it)
            const bool isFar = bot.CalcDistance(tank) > RangedTankRange;
            if (isFar || (now - state.behindAt >= BehindTankEvery && isAheadOf(bot, *tank)))
            {
                state.behindAt = now;
                moveBehind(bot, state, *tank, RangedTankDistance);
                return;
            }
        }
    }

    // One that runs away is not followed into the next pack. The tank lets it go and takes
    // what stays, who fights next to it stops where the tank's reach ends. (From a distance
    // it is shot at as before.)
    if (!fromRange && victim.isCreature() && victim.hasUnitStateFlag(UNIT_STATE_FLEEING) && isInDungeonGroup(bot, state))
    {
        if (role == CombatRole::Tank && distance > 10.0f)
        {
            state.targetGuid = 0;
            bot.eventAttackStop();
            bot.setTargetGuid(0);
            return;
        }

        if (role == CombatRole::Damage && state.tankGuid != 0)
        {
            Player* tank = bot.getWorldMapPlayer(state.tankGuid);
            if (tank != nullptr && tank->IsInWorld() && tank->isAlive() && tank->CalcDistance(&victim) > FleeChaseRange)
            {
                if (!bot.movespline->Finalized())
                    bot.stopMoving();
                return;
            }
        }
    }

    if (fromRange)
    {
        if (distance > worldConfig.bots.casterRange + 5.0f || !bot.IsWithinLOSInMap(&victim))
            moveNear(bot, state, victim, bot.IsWithinLOSInMap(&victim) ? worldConfig.bots.casterRange - 5.0f : 1.5f);
    }
    else if (!bot.canReachWithAttack(&victim))
    {
        moveNear(bot, state, victim, 1.5f);
    }
    else if (role == CombatRole::Damage && state.tankGuid != 0 && victim.isCreature() && !moving && state.moveTimer == 0
        && victim.getTargetGuid() != bot.getGuid() && now - state.behindAt >= BehindEvery && victim.movespline->Finalized() && victim.isInFront(&bot))
    {
        // Next to the tank in front of the creature it is hit by everything the creature does
        // to what is in front of it: behind it.
        state.behindAt = now;
        state.moveTimer = 1000;

        const LocationVector there = victim.GetPosition();
        const float reach = std::max(1.0f, victim.getCombatReach() * 0.8f);
        const float angle = victim.GetOrientation() + 3.1415927f;
        BotWalk::walkToward(bot, LocationVector(there.x + std::cos(angle) * reach, there.y + std::sin(angle) * reach, there.z, 0.0f), MoveIdChase);
    }
}

void BotMgr::updateCombatRole(Player& bot, BotState& state)
{
    // a group of the dungeon finder: the finder gave the roles
    if (Bots::BotDungeonFinder::isInside(state))
    {
        sBotDungeonFinder.applyRoles(bot, state);
        return;
    }

    // the group of a player: its roles are kept up to date in BotSocial::step()
    if (Bots::BotSocial::isWithPlayer(state))
        return;

    state.partyGuids.clear();
    state.healerGuids.clear();
    state.tankGuid = 0;
    state.escortGuid = 0;
    state.countsForGroup = false;
    state.combatRole = CombatRole::Damage;

    // Who heals in a battleground is a healer in the city too: with the role its equipment
    // would change at every gate.
    if (state.plan.role == Role::Pvp && BotBattle::isHealer(bot))
    {
        state.combatRole = CombatRole::Healer;
        if (bot.getBattleground() != nullptr)
            BotBattle::gatherTeam(bot, state);
        return;
    }

    Group* group = bot.getGroup();
    if (group == nullptr || state.plan.partyKey == 0)
        return;

    // The members of the party that are logged in and in the group, like formParty() reads
    // them: they can be on any map. The lowest guid that can do it gets the role, so every
    // member comes to the same result on its own.
    struct Member
    {
        uint32_t guidLow;
        uint64_t guid;
        uint8_t playerClass;
    };
    thread_local std::vector<Member> s_members;
    s_members.clear();

    const uint32_t ownGuid = bot.getGuidLow();

    const Party party = partyOf(state.plan.partyKey);
    for (const uint32_t memberGuid : party.members)
    {
        if (memberGuid == ownGuid)
        {
            s_members.push_back({ memberGuid, bot.getGuid(), bot.getClass() });
            continue;
        }

        Player* member = sObjectMgr.getPlayer(memberGuid);
        if (member == nullptr || !member->IsInWorld() || member->getGroup() != group)
            continue;

        s_members.push_back({ memberGuid, member->getGuid(), member->getClass() });
        state.partyGuids.push_back(member->getGuid());

        if (s_members.size() >= 40)
            break;
    }

    if (s_members.size() < 2)
        return;

    std::sort(s_members.begin(), s_members.end(), [](Member const& left, Member const& right) { return left.guidLow < right.guidLow; });

    state.countsForGroup = s_members.front().guidLow == ownGuid;

    // one tank
    Member const* tank = nullptr;
    for (const Member& member : s_members)
    {
        if (Bots::canTank(member.playerClass))
        {
            tank = &member;
            break;
        }
    }

    // one healer for every five members
    uint32_t healers = (static_cast<uint32_t>(s_members.size()) + 4) / 5;

    // A raid has a second tank for what the first one does not hold, when enough members
    // that can heal are left without it.
    Member const* secondTank = nullptr;
    if (tank != nullptr && s_members.size() >= 8)
    {
        uint32_t canHealCount = 0;
        for (const Member& member : s_members)
        {
            if (&member != tank && Bots::canHeal(member.playerClass))
                ++canHealCount;
        }

        for (const Member& member : s_members)
        {
            if (&member == tank || !Bots::canTank(member.playerClass))
                continue;

            if (canHealCount - (Bots::canHeal(member.playerClass) ? 1u : 0u) >= healers)
            {
                secondTank = &member;
                break;
            }
        }
    }

    // (the second tank knows the first one, it leaves to it what that one holds)
    if (tank != nullptr && tank->guidLow != ownGuid)
        state.tankGuid = tank->guid;

    if ((tank != nullptr && tank->guidLow == ownGuid) || (secondTank != nullptr && secondTank->guidLow == ownGuid))
        state.combatRole = CombatRole::Tank;

    // every member knows the healers: the tank protects them, the healers share the members out
    for (const Member& member : s_members)
    {
        if (healers == 0)
            break;

        if (&member == tank || &member == secondTank || !Bots::canHeal(member.playerClass))
            continue;

        if (member.guidLow == ownGuid)
            state.combatRole = CombatRole::Healer;
        else
            state.healerGuids.push_back(member.guid);

        --healers;
    }
}

bool BotMgr::tryLoot(Player& bot, BotState& state)
{
    Creature* corpse = bot.getWorldMapCreature(state.lootGuid);
    if (corpse == nullptr || corpse->isAlive() || (state.lootTimer == 0 && state.lootOpenUntil == 0) || !corpse->HasLootForPlayer(&bot))
    {
        closeLoot(bot, state);
        state.lootGuid = 0;
        return false;
    }

    // (not on the run: to the corpse, and then it stands)
    const float distance = bot.CalcDistance(corpse);
    if (state.lootOpenUntil == 0 && (distance > LootReach || (distance > LootReach / 2.0f && !bot.movespline->Finalized())))
    {
        if (moveNear(bot, state, *corpse, 1.5f))
            return true;

        // no way to it
        state.lootGuid = 0;
        return false;
    }

    WorldSession* session = bot.getSession();
    const uint64_t corpseGuid = corpse->getGuid();

    // What a client does with its loot window: open, take the money, take every item, close. As
    // long as it is open everybody around sees the bot kneel: not all in the same moment.
    const uint32_t now = Util::getMSTime();
    if (state.lootOpenUntil == 0)
    {
        if (!bot.movespline->Finalized())
            bot.stopMoving();

        setSitting(bot, state, false);
        setMounted(bot, state, false);
        bot.setFacing(bot.getAbsoluteAngle(corpse->GetPosition()));
        bot.sendLoot(corpseGuid, LOOT_CORPSE, bot.GetMapId());
        state.lootOpenUntil = std::max<uint32_t>(now + getLootTime(), 1);
        return true;
    }

    if (static_cast<int32_t>(now - state.lootOpenUntil) < 0)
        return true;

    Loot& loot = corpse->loot;
    if (loot.gold != 0)
    {
        m_lootedCopper += loot.gold;

        WorldPacket noData;
        session->handleLootMoneyOpcode(noData);
    }

    // The party rolls for what is good enough (the loot window has just started the rolls):
    // the bot gives its answer, as the roll window of a client does. Need for what makes it
    // stronger, greed for the rest. The item goes to the winner when all have answered or
    // the time of the roll is over.
    if (bot.getGroup() != nullptr)
    {
        const bool needOnUpgrades = worldConfig.bots.upgradeGear && worldConfig.bots.needOnUpgrades;
        for (LootItem& lootItem : loot.items)
        {
            if (lootItem.roll == nullptr || lootItem.itemproto == nullptr)
                continue;

            // who cannot carry the item is not asked
            if (bot.getItemInterface()->CanReceiveItem(lootItem.itemproto, lootItem.count) != 0)
                continue;

            lootItem.playerRolled(&bot, Bots::lootRollChoice(bot, state.combatRole, *lootItem.itemproto, needOnUpgrades));
        }
    }

    bool lootedEquipment = false;
    const uint8_t slots = loot.getMaxSlotInLootFor(&bot);
    for (uint8_t slot = 0; slot < slots; ++slot)
    {
        if (Item const* looted = bot.storeNewLootItem(slot, &loot))
        {
            ++m_lootedItems;
            if (looted->getItemProperties() != nullptr && looted->getItemProperties()->InventoryType != INVTYPE_NON_EQUIP)
                lootedEquipment = true;
        }
    }

    // something to wear: the next think looks whether it is better than what the bot has
    if (lootedEquipment)
        state.gearTimer = 0;

    closeLoot(bot, state);
    state.lootGuid = 0;
    return true;
}

void BotMgr::closeLoot(Player& bot, BotState& state) const
{
    if (state.lootOpenUntil == 0)
        return;

    state.lootOpenUntil = 0;
    releaseLoot(bot, state.lootGuid);
}

uint32_t BotMgr::getLootTime()
{
    return 800 + Util::getRandomUInt(700);
}

void BotMgr::releaseLoot(Player& bot, uint64_t lootGuid) const
{
    if (WorldSession* session = bot.getSession())
        session->doLootRelease(WoWGuid(lootGuid));
}

void BotMgr::wander(Player& bot, BotState& state)
{
    if (state.wanderTimer != 0 || !bot.movespline->Finalized() || bot.isCastingSpell())
        return;

    state.wanderTimer = 3000 + Util::getRandomUInt(6000);

    const LocationVector own = bot.GetPosition();

    float angle = Util::getRandomFloat(6.2831853f);
    float distance = 6.0f + Util::getRandomFloat(12.0f);

    // too far from where it started: back in that direction
    const float homeX = state.home.x - own.x;
    const float homeY = state.home.y - own.y;
    if (homeX * homeX + homeY * homeY > HomeRange * HomeRange)
        angle = std::atan2(homeY, homeX);

    LocationVector destination(own.x + std::cos(angle) * distance, own.y + std::sin(angle) * distance, own.z + 3.0f, angle);

    const float ground = bot.getMapHeight(destination);
    // no ground there, or a cliff
    if (ground < -5000.0f || std::fabs(ground - own.z) > 6.0f)
        return;

    if (BotWalk::walkToward(bot, LocationVector(destination.x, destination.y, ground, 0.0f), MoveIdWander))
        ++m_walks;
}
