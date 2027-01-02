/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotBattle.hpp"
#include "BotMgr.hpp"

#include "Logging/Logger.hpp"
#include "Management/Battleground/Battleground.hpp"
#include "Management/Battleground/BattlegroundDefines.hpp"
#include "Management/Battleground/BattlegroundMgr.hpp"
#include "Management/ObjectMgr.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/GameObject.h"
#include "Objects/GameObjectProperties.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Spell/Definitions/LockTypes.hpp"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/Spell.hpp"
#include "Spell/SpellCastTargets.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/WDB/WDBStores.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>

using namespace Bots;

namespace
{
    constexpr float TeamRange = 50.0f;              // yards around a healer in which it knows its side
    constexpr uint32_t TeamTime = 2500;             // ms between two looks at who is there
    constexpr uint32_t MoveIdBattle = 0xB079;

    constexpr uint32_t LookTime = 1000;         // ms between two looks at the battleground
    constexpr uint32_t UseRetry = 3000;         // ms until an object is used again
    constexpr uint32_t ReportTime = 3000;       // ms until a mark is reported again that a carrier stands on
    constexpr uint32_t DemandTime = 15000;      // ms between two looks at the queues
    constexpr uint32_t TurnTime = 1200;         // seconds until the next battleground is played
    constexpr uint32_t MarkTime = 8000;         // ms a carrier tries one of several places for its flag

    constexpr float WholeMap = 3000.0f;         // yards
    constexpr float DroppedRange = 50.0f;       // ... to a dropped flag that is fetched
    constexpr float HuntRange = 60.0f;          // ... to a carrier of the other side everybody hunts
    constexpr float EnemyRange = 30.0f;         // ... to an enemy it fights on its way
    constexpr float UseDistance = 4.0f;
    constexpr float MarkSize = 6.0f;            // a larger mark is an exit or a whole room
    constexpr float TowerRange = 40.0f;         // ... from a tower to the place where a flag is brought

    /// wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    float flatDistance(LocationVector const& from, LocationVector const& to)
    {
        return std::hypot(from.x - to.x, from.y - to.y);
    }

    uint32_t otherTeam(uint32_t team)
    {
        return team == TEAM_ALLIANCE ? TEAM_HORDE : TEAM_ALLIANCE;
    }

    /// The same bots do the same work for a whole battleground.
    uint32_t slotOf(Player const& bot)
    {
        return (bot.getGuidLow() * 2654435761u) >> 12;
    }

    /// opened slowly with a bar, as the banners and some flags are
    bool hasSlowLock(GameObject const& object)
    {
        const auto* lock = object.getLockId() != 0 ? sLockStore.lookupEntry(object.getLockId()) : nullptr;
        for (uint8_t i = 0; lock != nullptr && i < LOCK_NUM_CASES; ++i)
        {
            if (lock->locktype[i] == LOCK_KEY_SKILL && lock->lockmisc[i] == LOCKTYPE_SLOW_OPEN)
                return true;
        }

        return false;
    }

    /// the one that carries a flag for a team, when it does
    Player* carrierOf(Player& bot, Battleground const& battleground, uint32_t team)
    {
        const uint64_t guid = battleground.GetFlagHolderGUID(team);
        Player* carrier = guid != 0 ? bot.getWorldMap()->getPlayer(WoWGuid(guid)) : nullptr;

        // (where there is one flag for both sides the same player is the answer for both)
        return carrier != nullptr && carrier->IsInWorld() && carrier->isAlive() && static_cast<uint32_t>(carrier->getTeam()) == team ? carrier : nullptr;
    }

    void setGoal(BattleState& battle, BattleGoal goal, uint64_t guid, LocationVector const& place, float radius)
    {
        if (battle.guid != guid)
            battle.uses = 0;

        battle.goal = goal;
        battle.guid = guid;
        battle.place = place;
        battle.radius = radius;
    }
}

BotBattle& BotBattle::getInstance()
{
    static BotBattle mInstance;
    return mInstance;
}

void BotBattle::build()
{
    for (const uint32_t type : { BattlegroundDef::TYPE_ALTERAC_VALLEY, BattlegroundDef::TYPE_WARSONG_GULCH, BattlegroundDef::TYPE_ARATHI_BASIN,
        BattlegroundDef::TYPE_EYE_OF_THE_STORM, BattlegroundDef::TYPE_ISLE_OF_CONQUEST, BattlegroundDef::TYPE_TWIN_PEAKS, BattlegroundDef::TYPE_BATTLE_FOR_GILNEAS_CITY })
    {
        if (const uint32_t mapId = sBattlegroundManager.getMapForBattlegroundType(type); mapId != 0)
            m_marks[mapId];
    }

    // The flag spots and the runes are small circles. The exits are boxes or larger ones, a bot
    // that stands in one of them is not sent out of the battleground.
    for (auto const& trigger : sAreaTriggerStore | std::views::values)
    {
        if (trigger.boxRadius <= 0.0f || trigger.boxRadius > MarkSize)
            continue;

        if (const auto marks = m_marks.find(trigger.mapId); marks != m_marks.end())
            marks->second.push_back({ trigger.id, LocationVector(trigger.x, trigger.y, trigger.z, 0.0f), trigger.boxRadius });
    }

    // what a client casts on a banner: of several the slowest
    uint32_t longest = 0;
    for (const auto& [id, spellInfo] : *sSpellMgr.getSpellInfoMap())
    {
        bool opens = false;
        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
            opens |= spellInfo->getEffect(i) == SPELL_EFFECT_OPEN_LOCK && spellInfo->getEffectMiscValue(i) == LOCKTYPE_SLOW_OPEN;

        if (!opens || spellInfo->getReagent(0) > 0 || spellInfo->getTotem(0) != 0)
            continue;

        const uint32_t castTime = getCastTime(sSpellCastTimesStore.lookupEntry(spellInfo->getCastingTimeIndex()));
        if (m_openSpell == nullptr || castTime > longest || (castTime == longest && id < m_openSpell->getId()))
        {
            longest = castTime;
            m_openSpell = spellInfo.get();
        }
    }

    size_t marks = 0;
    for (const auto& [mapId, list] : m_marks)
        marks += list.size();

    sLogger.info("TestBots : battlegrounds: {} maps, {} marks, banners are opened with spell {}", m_marks.size(), marks,
        m_openSpell != nullptr ? m_openSpell->getId() : 0);
}

uint32_t BotBattle::wantedByPlayers(Player& bot)
{
    if (!worldConfig.bots.battleFollowPlayers)
        return 0;

    const uint32_t now = Util::getMSTime();
    const uint32_t levelGroup = bot.getLevelGrouping();
    {
        std::lock_guard lock(m_mutex);
        Demand& demand = m_demand[levelGroup];
        if (demand.nextLook != 0 && !isReached(now, demand.nextLook))
            return demand.type;

        demand.nextLook = std::max<uint32_t>(now + DemandTime, 1);
    }

    uint32_t wanted = 0;
    for (const auto& [type, guidLow] : sBattlegroundManager.getQueuedPlayers(levelGroup))
    {
        Player* player = type != BattlegroundDef::TYPE_RANDOM ? sObjectMgr.getPlayer(guidLow) : nullptr;
        if (player != nullptr && player->getSession() != nullptr && !player->getSession()->isBot())
        {
            wanted = type;
            break;
        }
    }

    std::lock_guard lock(m_mutex);
    m_demand[levelGroup].type = wanted;
    return wanted;
}

uint32_t BotBattle::pickType(Player& bot)
{
    if (const uint32_t wanted = wantedByPlayers(bot); wanted != 0)
        return wanted;

    // all bots the same one, so that it fills. Only what this build has: a player that asks
    // for another one is disconnected.
    thread_local std::vector<uint32_t> s_types;
    s_types.clear();
    for (const uint32_t type : { BattlegroundDef::TYPE_WARSONG_GULCH, BattlegroundDef::TYPE_ARATHI_BASIN, BattlegroundDef::TYPE_EYE_OF_THE_STORM })
    {
        if (sBattlegroundManager.isValidBattlegroundType(type) && (type != BattlegroundDef::TYPE_EYE_OF_THE_STORM || WoW::isServerExpansionAtLeast(WoW::Expansion::_TBC)))
            s_types.push_back(type);
    }

    return s_types.empty() ? 0 : s_types[(static_cast<uint32_t>(UNIXTIME) / TurnTime) % s_types.size()];
}

bool BotBattle::isQueueWrong(Player& bot, BotState const& state)
{
    const uint32_t wanted = wantedByPlayers(bot);
    return wanted != 0 && wanted != state.battle.queuedType;
}

bool BotBattle::isWatched(Player& bot)
{
    thread_local std::vector<Player*> s_players;
    s_players.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Player>(bot.GetPosition(), WholeMap, s_players);

    return std::any_of(s_players.begin(), s_players.end(), [](Player const* player)
    {
        return player != nullptr && player->IsInWorld() && player->getSession() != nullptr && !player->getSession()->isBot();
    });
}

bool BotBattle::isHealer(Player const& bot)
{
    // (other bits than the ones that choose its work)
    return Bots::canHeal(bot.getClass()) && ((bot.getGuidLow() * 2246822519u) >> 16) % 100 < worldConfig.bots.battleHealerPercent;
}

void BotBattle::gatherTeam(Player& bot, BotState& state)
{
    thread_local std::vector<Player*> s_players;
    s_players.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Player>(bot.GetPosition(), TeamRange, s_players);

    state.partyGuids.clear();
    state.healerGuids.clear();
    for (Player const* player : s_players)
    {
        if (player == nullptr || player == &bot || !player->IsInWorld() || player->getTeam() != bot.getTeam())
            continue;

        state.partyGuids.push_back(player->getGuid());

        // what the healers share among them; a player heals whom it likes
        if (player->getSession() != nullptr && player->getSession()->getBotState() != nullptr && isHealer(*player))
            state.healerGuids.push_back(player->getGuid());
    }
}

void BotBattle::step(Player& bot, BotState& state, Battleground& battleground)
{
    BattleState& battle = state.battle;
    const uint32_t now = Util::getMSTime();
    const LocationVector own = bot.GetPosition();

    if (state.combatRole == CombatRole::Healer && !BotSocial::isWithPlayer(state) && (battle.teamAt == 0 || isReached(now, battle.teamAt)))
    {
        battle.teamAt = std::max<uint32_t>(now + TeamTime, 1);
        gatherTeam(bot, state);
    }

    const bool isCarrier = bot.hasBgFlag() || battleground.GetFlagHolderGUID(bot.getTeam()) == bot.getGuid();
    reportMarks(bot, battle, isCarrier);

    // the bar of a banner
    if (bot.isCastingSpell() && !bot.isInCombat() && battle.goal == BattleGoal::Use)
        return;

    if (battle.lookAt == 0 || isReached(now, battle.lookAt) || isCarrier != (battle.goal == BattleGoal::Carry))
    {
        battle.lookAt = std::max<uint32_t>(now + LookTime, 1);
        look(bot, state, battleground);
    }

    // a flag is carried home, whoever hits the bot on the way
    if (battle.goal == BattleGoal::Carry && flatDistance(own, battle.place) > battle.radius)
    {
        if (state.targetGuid != 0)
        {
            state.targetGuid = 0;
            bot.eventAttackStop();
            bot.setTargetGuid(0);
        }

        moveTo(bot, state, battle.place, false);
        return;
    }

    if (battle.goal == BattleGoal::Hunt)
    {
        Player* prey = bot.getWorldMap()->getPlayer(WoWGuid(battle.guid));
        if (prey != nullptr && prey->isAlive() && state.targetGuid != battle.guid && bot.isValidAttackableTarget(prey) && bot.CalcDistance(prey) < EnemyRange)
            state.targetGuid = battle.guid;
    }

    if (state.targetGuid == 0)
    {
        if (Player* enemy = sBotMgr.findEnemyPlayer(bot, battle.goal == BattleGoal::Carry ? 10.0f : EnemyRange))
            state.targetGuid = enemy->getGuid();
    }

    if (sBotMgr.grindStep(bot, state, false, true))
        return;

    switch (battle.goal)
    {
        case BattleGoal::Use:
        {
            GameObject* object = bot.getWorldMap()->getGameObject(WoWGuid(battle.guid));
            if (object == nullptr || !object->IsInWorld())
            {
                battle.lookAt = 0;
                return;
            }

            if (own.getExactDist(object->GetPosition()) > UseDistance)
                moveTo(bot, state, object->GetPosition(), true);
            else if (battle.useAt == 0 || isReached(now, battle.useAt))
                use(bot, state, *object);
            return;
        }
        case BattleGoal::Hunt:
        case BattleGoal::Escort:
        {
            if (Player const* player = bot.getWorldMap()->getPlayer(WoWGuid(battle.guid)))
            {
                if (bot.CalcDistance(player) > battle.radius)
                    moveTo(bot, state, player->GetPosition(), true);
            }
            return;
        }
        case BattleGoal::Place:
        case BattleGoal::Carry:
        {
            if (flatDistance(own, battle.place) > battle.radius)
            {
                moveTo(bot, state, battle.place, battle.goal == BattleGoal::Place);
                return;
            }

            if (battle.goal == BattleGoal::Place)
            {
                sBotMgr.setMounted(bot, state, false);
                state.home = battle.place;
                sBotMgr.wander(bot, state);
            }
            return;
        }
        default:
            break;
    }

    // nothing to take here: to where the other side is
    if (Player const* enemy = sBotMgr.findEnemyPlayer(bot, WholeMap))
        moveTo(bot, state, enemy->GetPosition(), true);
    else
        sBotMgr.wander(bot, state);
}

void BotBattle::look(Player& bot, BotState& state, Battleground& battleground)
{
    BattleState& battle = state.battle;

    thread_local std::vector<GameObject*> s_objects;
    s_objects.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<GameObject>(bot.GetPosition(), WholeMap, s_objects);

    // only what belongs to the battleground
    std::erase_if(s_objects, [](GameObject const* object)
    {
        if (object == nullptr || !object->IsInWorld())
            return true;

        const uint8_t type = object->getGoType();
        return type != GAMEOBJECT_TYPE_FLAGSTAND && type != GAMEOBJECT_TYPE_FLAGDROP && type != GAMEOBJECT_TYPE_CAPTURE_POINT && !hasSlowLock(*object);
    });

    battle.goal = BattleGoal::None;
    if (!lookForFlag(bot, battle, battleground, s_objects))
        lookForBase(bot, battle, battleground, s_objects);

    if (battle.goal == BattleGoal::None)
        battle.guid = 0;
}

LocationVector BotBattle::homeOf(Player& bot, Battleground& battleground, uint32_t team) const
{
    {
        std::lock_guard lock(m_mutex);
        if (const auto stands = m_stands.find(bot.GetMapId()); stands != m_stands.end() && stands->second[team].x != 0.0f)
            return stands->second[team];
    }

    return battleground.GetStartingCoords(team);
}

// True: it has something to do with a flag.
bool BotBattle::lookForFlag(Player& bot, BattleState& battle, Battleground& battleground, std::vector<GameObject*> const& objects)
{
    const auto team = static_cast<uint32_t>(bot.getTeam());
    const uint32_t enemies = otherTeam(team);
    const LocationVector own = bot.GetPosition();
    const LocationVector ownStart = battleground.GetStartingCoords(team);
    const LocationVector enemyStart = battleground.GetStartingCoords(enemies);

    bool hasTowers = false;
    bool hasFlag = false;
    GameObject* dropped = nullptr;
    GameObject* stand = nullptr;        // with a flag this bot may take
    for (GameObject* object : objects)
    {
        const uint8_t type = object->getGoType();
        hasTowers |= type == GAMEOBJECT_TYPE_CAPTURE_POINT;
        hasFlag |= type == GAMEOBJECT_TYPE_FLAGSTAND || type == GAMEOBJECT_TYPE_FLAGDROP;

        if (type == GAMEOBJECT_TYPE_FLAGDROP && !(object->getFlags() & GO_FLAG_NONSELECTABLE)
            && own.getExactDist(object->GetPosition()) < DroppedRange
            && (dropped == nullptr || own.getExactDist(object->GetPosition()) < own.getExactDist(dropped->GetPosition())))
        {
            dropped = object;
        }
    }

    Player const* friendly = carrierOf(bot, battleground, team);
    Player const* hostile = carrierOf(bot, battleground, enemies);
    if (!hasFlag && friendly == nullptr && hostile == nullptr)
        return false;

    for (GameObject* object : objects)
    {
        if (object->getGoType() != GAMEOBJECT_TYPE_FLAGSTAND)
            continue;

        // one flag in the middle for both, or one for each side: whose it is says the nearer start
        if (hasTowers)
        {
            stand = object;
            continue;
        }

        const uint32_t owner = flatDistance(object->GetPosition(), ownStart) < flatDistance(object->GetPosition(), enemyStart) ? team : enemies;
        if (owner == enemies)
            stand = object;

        std::lock_guard lock(m_mutex);
        m_stands[bot.GetMapId()][owner] = object->GetPosition();
    }

    const uint32_t now = Util::getMSTime();
    if (bot.hasBgFlag() || friendly == &bot)
    {
        if (!hasTowers)
        {
            // it waits there when the own flag is away, and brings it in when that is back
            setGoal(battle, BattleGoal::Carry, 0, homeOf(bot, battleground, team), 1.5f);
            return true;
        }

        // to the nearest own tower, and there from mark to mark until the right one is found
        GameObject const* tower = nullptr;
        for (GameObject const* object : objects)
        {
            if (object->getGoType() == GAMEOBJECT_TYPE_CAPTURE_POINT && battleground.getControlPointOwner(*object) == static_cast<int32_t>(team)
                && (tower == nullptr || flatDistance(own, object->GetPosition()) < flatDistance(own, tower->GetPosition())))
            {
                tower = object;
            }
        }
        if (tower == nullptr)
        {
            setGoal(battle, BattleGoal::Carry, 0, ownStart, 20.0f);
            return true;
        }

        thread_local std::vector<LocationVector> s_places;
        s_places.clear();
        if (const auto marks = m_marks.find(bot.GetMapId()); marks != m_marks.end())
        {
            for (Mark const& mark : marks->second)
            {
                const bool isKnown = std::any_of(s_places.begin(), s_places.end(), [&mark](LocationVector const& place) { return flatDistance(place, mark.place) < 2.0f; });
                if (!isKnown && flatDistance(mark.place, tower->GetPosition()) < TowerRange)
                    s_places.push_back(mark.place);
            }
        }

        LocationVector place = tower->GetPosition();
        if (!s_places.empty())
            place = s_places[flatDistance(own, place) < TowerRange ? now / MarkTime % s_places.size() : 0];

        setGoal(battle, BattleGoal::Carry, 0, place, 1.5f);
        return true;
    }

    if (dropped != nullptr)
    {
        setGoal(battle, BattleGoal::Use, dropped->getGuid(), dropped->GetPosition(), UseDistance);
        return true;
    }

    // where there are towers too, one of five runs for the flag
    const uint32_t slot = slotOf(bot);
    const bool isRunner = hasTowers ? slot % 5 == 0 : slot % 10 < 4;
    const bool isGuard = !hasTowers && slot % 10 >= 7;

    if (hostile != nullptr && (bot.CalcDistance(hostile) < HuntRange || isGuard || (isRunner && friendly == nullptr && stand == nullptr) || (!hasTowers && !isRunner && friendly == nullptr)))
    {
        setGoal(battle, BattleGoal::Hunt, hostile->getGuid(), hostile->GetPosition(), 3.0f);
        return true;
    }

    if (hasTowers && !isRunner)
        return false;

    if (friendly != nullptr && !isGuard)
    {
        setGoal(battle, BattleGoal::Escort, friendly->getGuid(), friendly->GetPosition(), 8.0f);
        return true;
    }

    if (isGuard)
    {
        setGoal(battle, BattleGoal::Place, 0, homeOf(bot, battleground, team), 15.0f);
        return true;
    }

    if (stand != nullptr)
    {
        setGoal(battle, BattleGoal::Use, stand->getGuid(), stand->GetPosition(), UseDistance);
        return true;
    }

    if (hasTowers)
        return false;

    // it was brought in a moment ago and comes back to its stand
    setGoal(battle, BattleGoal::Place, 0, homeOf(bot, battleground, enemies), 20.0f);
    return true;
}

void BotBattle::lookForBase(Player& bot, BattleState& battle, Battleground& battleground, std::vector<GameObject*> const& objects) const
{
    const auto team = static_cast<int32_t>(bot.getTeam());

    thread_local std::vector<GameObject*> s_taken;
    thread_local std::vector<GameObject*> s_open;
    s_taken.clear();
    s_open.clear();

    for (GameObject* object : objects)
    {
        const uint8_t type = object->getGoType();
        if (type == GAMEOBJECT_TYPE_FLAGSTAND || type == GAMEOBJECT_TYPE_FLAGDROP)
            continue;

        // A banner has the faction of the side that may open it: one that is hostile to the bot
        // belongs to its own side already, be it taken or about to be.
        const bool isOwn = type == GAMEOBJECT_TYPE_CAPTURE_POINT ? battleground.getControlPointOwner(*object) == team : bot.isHostileTo(object);
        (isOwn ? s_taken : s_open).push_back(object);
    }

    // (a banner gets a new guid and entry when it changes hands, its place stays)
    const auto byPlace = [](GameObject const* left, GameObject const* right)
    {
        return left->GetPositionX() != right->GetPositionX() ? left->GetPositionX() < right->GetPositionX() : left->GetPositionY() < right->GetPositionY();
    };
    std::sort(s_taken.begin(), s_taken.end(), byPlace);
    std::sort(s_open.begin(), s_open.end(), byPlace);

    const uint32_t slot = slotOf(bot);
    const bool isGuard = slot % 3 == 2;
    if (!s_open.empty() && (!isGuard || s_taken.empty()))
    {
        GameObject const* object = s_open[slot / 3 % s_open.size()];

        // a tower is taken by standing at it
        if (object->getGoType() == GAMEOBJECT_TYPE_CAPTURE_POINT)
            setGoal(battle, BattleGoal::Place, object->getGuid(), object->GetPosition(), 10.0f);
        else
            setGoal(battle, BattleGoal::Use, object->getGuid(), object->GetPosition(), UseDistance);
    }
    else if (!s_taken.empty())
    {
        GameObject const* object = s_taken[slot / 3 % s_taken.size()];
        setGoal(battle, BattleGoal::Place, object->getGuid(), object->GetPosition(), 12.0f);
    }
}

// What a client tells the server when its player walks over a mark. A carrier that stands at
// the place for its flag tells it again, the own flag may have come back in the meantime.
void BotBattle::reportMarks(Player& bot, BattleState& battle, bool isCarrier)
{
    const auto marks = m_marks.find(bot.GetMapId());
    if (marks == m_marks.end() || !bot.isAlive())
        return;

    const uint32_t now = Util::getMSTime();
    const LocationVector own = bot.GetPosition();
    bool isOnMark = false;

    for (Mark const& mark : marks->second)
    {
        if (own.getExactDist(mark.place) > mark.radius)
            continue;

        isOnMark = true;
        if (battle.isOnMark && (!isCarrier || !isReached(now, battle.reportAt)))
            continue;

        if (isCarrier)
            m_brought.fetch_add(1, std::memory_order_relaxed);

        // (not in the update of the bot: the end of a battleground takes players out of the map)
        WorldMap* map = bot.getWorldMap();
        map->queueMapTask([map, guidLow = bot.getGuidLow(), id = mark.id]()
        {
            Player* player = sObjectMgr.getPlayer(guidLow);
            if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || !player->isAlive())
                return;

            if (Battleground* current = player->getBattleground(); current != nullptr && current->hasStarted() && !current->hasEnded())
                current->HookOnAreaTrigger(player, id);
        });
    }

    if (isOnMark && (!battle.isOnMark || isReached(now, battle.reportAt)))
        battle.reportAt = now + ReportTime;

    battle.isOnMark = isOnMark;
}

void BotBattle::use(Player& bot, BotState& state, GameObject& object)
{
    BattleState& battle = state.battle;
    battle.useAt = std::max<uint32_t>(Util::getMSTime() + UseRetry, 1);

    sBotMgr.setMounted(bot, state, false);
    sBotMgr.setSitting(bot, state, false);
    if (!bot.movespline->Finalized())
        bot.stopMoving();

    // (the flag of some battlegrounds is taken with a click, of others with the spell of its lock)
    const uint8_t tries = battle.uses++;
    const bool isFlag = object.getGoType() == GAMEOBJECT_TYPE_FLAGSTAND || object.getGoType() == GAMEOBJECT_TYPE_FLAGDROP;
    const bool isLocked = hasSlowLock(object);
    if (isLocked && m_openSpell != nullptr && (!isFlag || tries % 2 == 1))
    {
        Spell* spell = sSpellMgr.newSpell(&bot, m_openSpell, false, nullptr);
        if (spell == nullptr)
            return;

        SpellCastTargets targets;
        targets.setGameObjectTarget(object.getGuid());
        if (spell->prepare(&targets) == SPELL_CAST_SUCCESS)
            m_banners.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    if (!isFlag)
        return;

    m_flags.fetch_add(1, std::memory_order_relaxed);
    WorldMap* map = bot.getWorldMap();
    map->queueMapTask([map, guidLow = bot.getGuidLow(), guid = object.getGuid()]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || !player->isAlive())
            return;

        Battleground* current = player->getBattleground();
        if (current == nullptr || !current->hasStarted() || current->hasEnded())
            return;

        GameObject* flag = map->getGameObject(WoWGuid(guid));
        if (flag != nullptr && flag->IsInWorld() && player->GetPosition().getExactDist(flag->GetPosition()) < UseDistance * 2.0f)
            flag->onUse(player);
    });
}

// Never with a teleport: in a battleground everybody walks.
void BotBattle::moveTo(Player& bot, BotState& state, LocationVector const& place, bool mayRide)
{
    if (!bot.movespline->Finalized() || state.moveTimer != 0)
    {
        BotWalk::keep(state.walk);
        return;
    }

    if (mayRide)
        sBotMgr.rideTo(bot, state, place);

    if (bot.isCastingSpell())
        return;

    state.moveTimer = 400;
    sBotMgr.setSitting(bot, state, false);

    if (worldConfig.bots.roads && sBotWalk.step(bot, state.walk, place, MoveIdBattle) == WalkStep::Busy)
        return;

    if (BotWalk::walkToward(bot, place, MoveIdBattle))
        return;

    // no ground known here: a few steps in that direction
    const LocationVector own = bot.GetPosition();
    const float distance = std::max(1.0f, flatDistance(own, place));
    const float length = std::min(distance, 20.0f);
    const float x = own.x + (place.x - own.x) / distance * length;
    const float y = own.y + (place.y - own.y) / distance * length;
    const float ground = bot.getMapHeight(LocationVector(x, y, own.z + 6.0f, 0.0f));
    bot.getMovementManager()->movePoint(MoveIdBattle, x, y, ground > -5000.0f ? ground : own.z, true);
}

BattleTotals BotBattle::getTotals() const
{
    BattleTotals totals;
    totals.banners = m_banners.load();
    totals.flags = m_flags.load();
    totals.brought = m_brought.load();
    return totals;
}
