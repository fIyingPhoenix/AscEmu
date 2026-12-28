/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotMgr.hpp"

#include "Logging/Logger.hpp"
#include "Management/Loot/Loot.hpp"
#include "Management/ObjectMgr.hpp"
#include "Map/Management/MapMgr.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Network/WorldPacket.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/DatabaseDefinition.hpp"
#include "Server/World.h"
#include "Server/WorldSession.h"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Utilities/Random.hpp"
#include "Utilities/Strings.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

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

    constexpr float SearchRange = 30.0f;
    constexpr float LeashRange = 60.0f;
    constexpr float HomeRange = 50.0f;
    constexpr float CasterRange = 20.0f;

    constexpr uint32_t MoveIdChase = 0xB071;
    constexpr uint32_t MoveIdWander = 0xB072;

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

        // a bot that was online when the server stopped would be refused at its next login
        CharacterDatabase.execute("UPDATE characters SET online = 0 WHERE acct >= %u", BotAccountBase);

        if (auto result = CharacterDatabase.query("SELECT guid, acct FROM characters WHERE acct >= %u ORDER BY acct", BotAccountBase))
        {
            do
            {
                const auto* fields = result->fetch();
                const uint32_t guidLow = fields[0].asUint32();
                const uint32_t accountId = fields[1].asUint32();

                const uint32_t index = accountId - BotAccountBase;
                if (index >= MaxBots)
                    continue;

                if (m_records.size() <= index)
                    m_records.resize(index + 1);

                // one character per bot account
                if (m_records[index].guidLow == 0)
                {
                    m_records[index].accountId = accountId;
                    m_records[index].guidLow = guidLow;
                }
            } while (result->nextRow());
        }

        for (uint32_t i = 0; i < m_records.size(); ++i)
            m_records[i].accountId = BotAccountBase + i;

        uint32_t known = 0;
        for (const Record& record : m_records)
            known += record.guidLow != 0 ? 1 : 0;

        if (known != 0 || autoSpawn != 0)
            sLogger.info("TestBots : {} bot characters in the database, {} are started now", known, autoSpawn);

        m_logging = autoSpawn != 0;
    }

    if (autoSpawn != 0)
        requestBots(autoSpawn);
}

void BotMgr::requestBots(uint32_t count)
{
    m_logging = true;
    m_requested += std::min(count, Bots::MaxBots);
}

uint32_t BotMgr::addBots(uint32_t count)
{
    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    if (m_stopped || !m_initialized)
        return 0;

    uint32_t started = 0;
    uint32_t delay = 500;

    const auto startOne = [this, &started, &delay](Record& record)
    {
        // the session of the last run of this bot may still be logging out
        if (sWorld.getSessionByAccountId(record.accountId) != nullptr)
            return;

        record.loginDelay = delay;
        record.loginWait = 0;
        record.loginRequested = false;
        startSession(record);

        delay += 20;
        ++started;
    };

    for (Record& record : m_records)
    {
        if (started >= count)
            break;

        if (record.session == nullptr && record.guidLow != 0)
            startOne(record);
    }

    // not enough characters: new ones. Their rows are written by the database threads, so the
    // login waits a few seconds.
    for (uint32_t index = 0; index < MaxBots && started < count; ++index)
    {
        if (index >= m_records.size())
        {
            m_records.resize(index + 1);
            m_records[index].accountId = BotAccountBase + index;
        }

        Record& record = m_records[index];
        if (record.session != nullptr || record.guidLow != 0)
            continue;

        if (sWorld.getSessionByAccountId(record.accountId) != nullptr)
            continue;

        const uint32_t before = started;
        startOne(record);
        if (started == before)
            continue;

        if (!createCharacter(record, index))
        {
            record.session->SetLogoutTimer(1);
            record.session = nullptr;
            --started;
            continue;
        }

        record.loginDelay += 5000;
    }

    return started;
}

void BotMgr::startSession(Record& record)
{
    auto session = std::make_unique<WorldSession>(record.accountId, "TESTBOT" + std::to_string(record.accountId - BotAccountBase), nullptr);
    WorldSession* raw = session.get();

    raw->setBotState(std::make_unique<BotState>());
    raw->SetAccountFlags(0);
    raw->LoadSecurity("0");
    raw->m_lastPing = static_cast<uint32_t>(UNIXTIME);
    for (uint8_t i = 0; i < 8; ++i)
        raw->SetAccountData(i, nullptr, true, 0);

    sWorld.addGlobalSession(raw);
    sWorld.addSession(std::move(session));

    record.session = raw;
}

bool BotMgr::createCharacter(Record& record, uint32_t index)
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

        newPlayer->setSession(record.session);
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

        newPlayer->m_isReadyToBeRemoved = true;
        delete newPlayer;
        return true;
    }

    sLogger.failure("TestBots : no race and class of the bot list can be created on this realm");
    return false;
}

uint32_t BotMgr::removeBots(uint32_t count)
{
    std::lock_guard<std::recursive_mutex> guard(m_mutex);

    uint32_t removed = 0;
    for (auto itr = m_records.rbegin(); itr != m_records.rend(); ++itr)
    {
        if (count != 0 && removed >= count)
            break;

        if (itr->session == nullptr)
            continue;

        // the thread that updates the session logs the character out and deletes the session
        itr->session->SetLogoutTimer(1);
        itr->session = nullptr;
        itr->loginRequested = false;
        ++removed;
    }

    return removed;
}

void BotMgr::onSessionDestroyed(WorldSession const* session)
{
    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    for (Record& record : m_records)
    {
        if (record.session == session)
        {
            record.session = nullptr;
            record.loginRequested = false;
        }
    }
}

void BotMgr::shutdown()
{
    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    m_stopped = true;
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

    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        if (m_stopped || !m_initialized)
            return;

        for (Record& record : m_records)
        {
            WorldSession* session = record.session;
            if (session == nullptr || record.guidLow == 0)
                continue;

            if (!record.loginRequested)
            {
                if (record.loginDelay > diff)
                {
                    record.loginDelay -= diff;
                    continue;
                }

                record.loginDelay = 0;
                record.loginRequested = true;
                record.loginWait = 0;

                if (session->GetPlayer() == nullptr && session->m_loggingInPlayer == nullptr && sObjectMgr.getPlayer(record.guidLow) == nullptr)
                    session->continuePlayerLogin(record.guidLow);

                continue;
            }

            Player* player = session->GetPlayer();
            if (player == nullptr)
            {
                // the login did not get through (the character row was not written yet): again
                if (session->m_loggingInPlayer == nullptr)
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

            // A change of map or layer waits for the client to say that it has loaded the new
            // world. A bot has no client. Between two maps the session belongs to the world
            // thread, which is this one.
            if (session->IsGlobalUpdateOwner() && !player->IsInWorld() && player->isTransferPending() &&
                player->getTeleportState() == Player::TeleportState::PENDING_ACK)
            {
                WorldPacket noData;
                session->handleMoveWorldportAckOpcode(noData);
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
        sLogger.info("TestBots : {} bots, {} in world, kills {}, casts {}, looted items {}, looted copper {}, deaths {}, walks {}",
            totals.bots, totals.inWorld, totals.kills, totals.casts, totals.lootedItems, totals.lootedCopper, totals.deaths, totals.walks);

        // how long the maps with players need for one pass of their loop
        std::vector<MapMgr::MapLoad> loads = sMapMgr.takeMapLoads();
        std::erase_if(loads, [](MapMgr::MapLoad const& load) { return load.players == 0 || load.updates == 0; });
        std::sort(loads.begin(), loads.end(), [](MapMgr::MapLoad const& left, MapMgr::MapLoad const& right) { return left.avgMs > right.avgMs; });

        if (!loads.empty())
        {
            float sum = 0.0f;
            float highest = 0.0f;
            for (const MapMgr::MapLoad& load : loads)
            {
                sum += load.avgMs;
                highest = std::max(highest, load.maxMs);
            }

            sLogger.info("TestBots : load maps={} avgMs={:.2f} worstAvgMs={:.2f} maxMs={:.1f}", loads.size(), sum / static_cast<float>(loads.size()), loads.front().avgMs, highest);

            for (size_t i = 0; i < loads.size() && i < 4; ++i)
                sLogger.info("TestBots : map {} instance {}: {} players, update avg {:.2f} ms, max {:.1f} ms, {} updates",
                    loads[i].mapId, loads[i].instanceId, loads[i].players, loads[i].avgMs, loads[i].maxMs, loads[i].updates);
        }
    }
}

Totals BotMgr::getTotals() const
{
    Totals totals;
    totals.kills = m_kills.load();
    totals.casts = m_casts.load();
    totals.lootedItems = m_lootedItems.load();
    totals.lootedCopper = m_lootedCopper.load();
    totals.deaths = m_deaths.load();
    totals.walks = m_walks.load();

    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    for (const Record& record : m_records)
    {
        if (record.session == nullptr)
            continue;

        ++totals.bots;
        if (BotState const* state = record.session->getBotState(); state != nullptr && state->lastUpdate.load() + 5 >= static_cast<uint32_t>(UNIXTIME))
            ++totals.inWorld;
    }

    return totals;
}

std::vector<std::string> BotMgr::describeDistribution() const
{
    std::map<std::pair<uint32_t, int32_t>, uint32_t> perMap;

    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        for (const Record& record : m_records)
        {
            if (record.session == nullptr)
                continue;

            if (BotState const* state = record.session->getBotState(); state != nullptr && state->lastUpdate.load() + 5 >= static_cast<uint32_t>(UNIXTIME))
                ++perMap[{ state->mapId.load(), state->instanceId.load() }];
        }
    }

    std::vector<std::string> lines;
    for (const auto& [where, count] : perMap)
        lines.push_back("map " + std::to_string(where.first) + " instance " + std::to_string(where.second) + ": " + std::to_string(count) + " bots");

    return lines;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread: what a bot does

void BotMgr::updateBot(Player& bot, BotState& state, uint32_t diff)
{
    if (!bot.IsInWorld() || bot.getSession() == nullptr)
        return;

    state.mapId = bot.GetMapId();
    state.instanceId = bot.GetInstanceID();
    state.lastUpdate = static_cast<uint32_t>(UNIXTIME);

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

    if (!state.hasHome)
    {
        state.home = bot.GetPosition();
        state.hasHome = true;
    }

    // dead: wait a moment, then stand up where it fell
    if (bot.isDead())
    {
        if (state.deadTimer == 0)
        {
            ++m_deaths;
            bot.eventAttackStop();
            state.targetGuid = 0;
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

    if (state.spellLevel != bot.getLevel())
        rebuildSpells(bot, state);

    // low on health: a healing spell on itself, when it has one
    if (bot.getHealthPct() < 40 && state.healTimer == 0 && !bot.isCastingSpell())
    {
        for (SpellInfo const* spell : state.healSpells)
        {
            if (bot.castSpell(&bot, spell, false) == SPELL_CAST_SUCCESS)
            {
                ++m_casts;
                state.healTimer = 6000;
                return;
            }
        }
        state.healTimer = 2000;
    }

    Unit* victim = state.targetGuid != 0 ? bot.getWorldMapUnit(state.targetGuid) : nullptr;
    if (victim != nullptr && victim->isDead())
    {
        if (victim->isCreature() && victim->isTaggedByPlayerOrItsGroup(&bot))
        {
            ++m_kills;
            if (static_cast<Creature*>(victim)->HasLootForPlayer(&bot))
            {
                state.lootGuid = victim->getGuid();
                state.lootTimer = 15000;
            }
        }
        victim = nullptr;
    }
    else if (victim != nullptr && (!bot.isValidAttackableTarget(victim) || bot.CalcDistance(victim) > LeashRange))
    {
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
            return;

        victim = findTarget(bot);
        if (victim != nullptr)
            state.targetGuid = victim->getGuid();
    }

    if (victim != nullptr)
    {
        fight(bot, state, *victim);
        return;
    }

    wander(bot, state);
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

    // the same order on every run
    const auto byId = [](SpellInfo const* left, SpellInfo const* right) { return left->getId() < right->getId(); };
    std::sort(state.attackSpells.begin(), state.attackSpells.end(), byId);
    std::sort(state.healSpells.begin(), state.healSpells.end(), byId);
}

Unit* BotMgr::findTarget(Player& bot) const
{
    thread_local std::vector<Creature*> s_creatures;
    s_creatures.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), SearchRange, s_creatures);

    struct Candidate
    {
        Creature* creature;
        float score;
    };
    thread_local std::vector<Candidate> s_candidates;
    s_candidates.clear();

    const uint64_t ownGuid = bot.getGuid();
    const uint32_t ownLevel = bot.getLevel();
    bool attacked = false;

    for (Creature* creature : s_creatures)
    {
        if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet())
            continue;

        const bool attacksBot = creature->getTargetGuid() == ownGuid && creature->isInCombat();

        if (!attacksBot)
        {
            CreatureProperties const* properties = creature->GetCreatureProperties();
            if (properties == nullptr || properties->Type == UNIT_TYPE_CRITTER)
                continue;

            if (creature->getLevel() > ownLevel + 2)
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

        s_candidates.push_back({ creature, score });
    }

    // hurt and left alone: rest first
    if (!attacked && bot.getHealthPct() < 50)
        return nullptr;

    std::sort(s_candidates.begin(), s_candidates.end(), [](Candidate const& left, Candidate const& right) { return left.score < right.score; });

    uint32_t checked = 0;
    for (const Candidate& candidate : s_candidates)
    {
        if (candidate.score < 0.0f || bot.IsWithinLOSInMap(candidate.creature))
            return candidate.creature;

        if (++checked >= 3)
            break;
    }

    return nullptr;
}

void BotMgr::moveNear(Player& bot, BotState& state, Unit const& target, float distance)
{
    if (state.moveTimer != 0)
        return;

    state.moveTimer = 1000;

    const LocationVector own = bot.GetPosition();
    const LocationVector there = target.GetPosition();

    float dirX = own.x - there.x;
    float dirY = own.y - there.y;
    const float length = std::sqrt(dirX * dirX + dirY * dirY);
    if (length < 0.1f)
        return;

    dirX /= length;
    dirY /= length;

    const float stopAt = std::min(distance, length);
    bot.getMovementManager()->movePoint(MoveIdChase, there.x + dirX * stopAt, there.y + dirY * stopAt, there.z, true);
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
        if (distance > CasterRange + 5.0f || !bot.IsWithinLOSInMap(&victim))
            moveNear(bot, state, victim, CasterRange - 5.0f);
    }
    else if (!bot.canReachWithAttack(&victim))
    {
        moveNear(bot, state, victim, 1.5f);
    }
}

bool BotMgr::tryLoot(Player& bot, BotState& state)
{
    Creature* corpse = bot.getWorldMapCreature(state.lootGuid);
    if (corpse == nullptr || corpse->isAlive() || state.lootTimer == 0 || !corpse->HasLootForPlayer(&bot))
    {
        state.lootGuid = 0;
        return false;
    }

    if (bot.CalcDistance(corpse) > 4.5f)
    {
        moveNear(bot, state, *corpse, 1.5f);
        return true;
    }

    WorldSession* session = bot.getSession();
    const uint64_t corpseGuid = corpse->getGuid();

    // what a client does with its loot window: open, take the money, take every item, close
    bot.sendLoot(corpseGuid, LOOT_CORPSE, bot.GetMapId());

    Loot& loot = corpse->loot;
    if (loot.gold != 0)
    {
        m_lootedCopper += loot.gold;

        WorldPacket noData;
        session->handleLootMoneyOpcode(noData);
    }

    const uint8_t slots = loot.getMaxSlotInLootFor(&bot);
    for (uint8_t slot = 0; slot < slots; ++slot)
    {
        if (bot.storeNewLootItem(slot, &loot) != nullptr)
            ++m_lootedItems;
    }

    session->doLootRelease(WoWGuid(corpseGuid));

    state.lootGuid = 0;
    return true;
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

    bot.getMovementManager()->movePoint(MoveIdWander, destination.x, destination.y, ground, true);
    ++m_walks;
}
