/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotTraining.hpp"
#include "BotMgr.hpp"
#include "BotProfession.hpp"
#include "BotUpkeep.hpp"
#include "BotWorld.hpp"

#include "Logging/Logger.hpp"
#include "Management/ObjectMgr.hpp"
#include "Management/Skill.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Creatures/CreatureDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>

using namespace Bots;

namespace
{
    constexpr uint32_t LookEvery = 90000;       // ms between two looks for something to learn
    constexpr float TalkRange = 30.0f;          // yards around the bot in which it talks to somebody
    constexpr uint32_t MaxPasses = 12;          // ranks of a spell that are bought one after the other

    /// wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    /// The skill a lesson gives or raises, or the one it asks for. 0: none
    uint16_t skillOf(TrainerSpell const& lesson)
    {
        for (SpellInfo const* spell : { lesson.castRealSpell, lesson.learnSpell, lesson.castSpell })
        {
            for (uint8_t i = 0; spell != nullptr && i < MAX_SPELL_EFFECTS; ++i)
            {
                if ((spell->getEffect(i) == SPELL_EFFECT_SKILL || spell->getEffect(i) == SPELL_EFFECT_SKILL_STEP) && spell->getEffectMiscValue(i) > 0)
                    return static_cast<uint16_t>(spell->getEffectMiscValue(i));
            }
        }

        if (lesson.castSpell != nullptr)
        {
            for (const auto& [skillLine, step] : sSpellMgr.getExtraSkillSteps(lesson.castSpell->getId()))
                return static_cast<uint16_t>(skillLine);
        }

        return lesson.requiredSkillLine;
    }

    /// what it may spend on lessons, a part stays for the next repair
    uint64_t budgetOf(Player& bot)
    {
        return bot.getCoinage() * (100 - worldConfig.bots.moneyReservePercent) / 100;
    }
}

BotTraining& BotTraining::getInstance()
{
    static BotTraining mInstance;
    return mInstance;
}

void BotTraining::build(BotWorld const& world)
{
    if (!worldConfig.bots.trainerTrips)
        return;

    for (SpawnRef const& spawn : world.creatureSpawns())
    {
        if (spawn.friendly == 0)
            continue;

        const Spot spot = { spawn.entry, spawn.mapId, spawn.pos, spawn.friendly, sObjectMgr.getTrainer(spawn.entry) };

        auto const* spells = spot.trainer != nullptr && spot.trainer->spellset_id != 0 ? sObjectMgr.getTrainerSpellSetById(spot.trainer->spellset_id) : nullptr;
        if (spells != nullptr)
        {
            const auto [known, isNew] = m_sets.try_emplace(spot.trainer->spellset_id);
            LessonSet& set = known->second;
            if (isNew)
            {
                set.classId = spot.trainer->RequiredClass;
                for (TrainerSpell const& spell : *spells)
                {
                    const Lesson lesson = { &spell, skillOf(spell) };
                    set.lessons.push_back(lesson);
                    if (lesson.skill != 0 && std::find(set.skills.begin(), set.skills.end(), lesson.skill) == set.skills.end())
                        set.skills.push_back(lesson.skill);
                }
            }
            set.spots.push_back(spot);
        }

        if (auto const* offers = sObjectMgr.getVendorList(spawn.entry); offers != nullptr && worldConfig.bots.earnedProgress)
        {
            for (CreatureItem const& offer : *offers)
            {
                if (offer.extended_cost == nullptr && offer.max_amount == 0 && sBotUpkeep.isMountItem(offer.itemid))
                    m_mountVendors[offer.itemid].push_back(spot);
            }
        }
    }

    size_t spots = 0;
    for (auto const& [id, set] : m_sets)
        spots += set.spots.size();

    sLogger.info("TestBots : training: {} trainers with {} lists of spells, {} mounts with a vendor", spots, m_sets.size(), m_mountVendors.size());
}

bool BotTraining::Wishes::contains(uint16_t skill) const
{
    return skill != 0 && std::find(skills.begin(), skills.end(), skill) != skills.end();
}

BotTraining::Wishes BotTraining::wishesOf(Player& bot)
{
    Wishes wishes;
    if (!worldConfig.bots.earnedProgress)
        return wishes;

    size_t count = 0;
    if (worldConfig.bots.mounted && worldConfig.bots.realMounts)
        wishes.skills[count++] = SKILL_RIDING;

    for (const uint16_t skill : sBotProfession.wantedSkills(bot))
    {
        if (skill != 0 && count < MaxSkills)
            wishes.skills[count++] = skill;
    }

    return wishes;
}

bool BotTraining::isFor(Player const& bot, LessonSet const& set, Wishes const& wishes)
{
    if (set.classId != 0)
        return set.classId == bot.getClass();

    return std::any_of(set.skills.begin(), set.skills.end(), [&wishes](uint16_t skill) { return wishes.contains(skill); });
}

bool BotTraining::isWanted(Player& bot, LessonSet const& set, Lesson const& lesson, Wishes const& wishes)
{
    // whatever its class teaches, or what belongs to a skill it has chosen
    if (set.classId != 0 ? lesson.spell->isPrimaryProfession : !wishes.contains(lesson.skill))
        return false;

    // no place left for another profession
    if (lesson.spell->isPrimaryProfession && !bot.hasSkillLine(lesson.skill) && bot.getFreePrimaryProfessionPoints() == 0)
        return false;

    return lesson.spell->cost <= budgetOf(bot) && bot.getSession()->trainerGetSpellStatus(lesson.spell) == TRAINER_SPELL_GREEN;
}

BotTraining::Spot const* BotTraining::findNearest(Player& bot, BotState const& state, std::vector<Spot> const& spots)
{
    const LocationVector own = bot.GetPosition();
    const float range = worldConfig.bots.trainerRange;
    const uint32_t now = Util::getMSTime();

    Spot const* found = nullptr;
    float best = range * range;
    for (Spot const& spot : spots)
    {
        if (spot.mapId != bot.GetMapId() || (spot.teams & state.plan.teamBit) == 0)
            continue;

        const float distance = own.getExactDist2dSq(spot.place);
        if (distance >= best || BotWalk::isClosed(state.walk, spot.mapId, spot.place))
            continue;

        if (state.goals.memory.isClosed(GoalKind::Train, spot.entry, bot.getLevel(), now) || state.goals.memory.isClosed(GoalKind::BuyMount, spot.entry, bot.getLevel(), now))
            continue;

        best = distance;
        found = &spot;
    }

    return found;
}

LessonTrip const& BotTraining::findTrip(Player& bot, BotState& state)
{
    TrainingState& training = state.training;
    const uint32_t now = Util::getMSTime();

    // (with a new level at once)
    if (m_sets.empty() || bot.getSession() == nullptr || (training.lookAt != 0 && training.lookLevel == bot.getLevel() && !isReached(now, training.lookAt)))
        return training.trip;

    training.lookAt = std::max<uint32_t>(now + LookEvery, 1);
    training.lookLevel = bot.getLevel();
    training.trip = LessonTrip{};

    if (worldConfig.bots.earnedProgress)
        sBotUpkeep.refreshMounts(bot, state);

    const Wishes wishes = wishesOf(bot);
    const LocationVector own = bot.GetPosition();
    float best = 0.0f;
    for (auto const& [id, set] : m_sets)
    {
        if (!isFor(bot, set, wishes))
            continue;

        const auto count = static_cast<uint32_t>(std::count_if(set.lessons.begin(), set.lessons.end(), [&](Lesson const& lesson) { return isWanted(bot, set, lesson, wishes); }));
        if (count == 0)
            continue;

        Spot const* spot = findNearest(bot, state, set.spots);
        if (spot == nullptr || !bot.canTrainAt(spot->trainer))
            continue;

        // its class first, then the nearest
        const float distance = own.getExactDist2d(spot->place) * (set.classId != 0 ? 0.25f : 1.0f);
        if (training.trip.entry == 0 || distance < best)
        {
            best = distance;
            training.trip = { spot->place, spot->entry, count, false };
        }
    }

    // it can ride: now a mount
    if (training.trip.entry == 0 && !m_mountVendors.empty())
    {
        for (const uint32_t item : sBotUpkeep.findMountsToBuy(bot, budgetOf(bot)))
        {
            const auto vendors = m_mountVendors.find(item);
            Spot const* spot = vendors != m_mountVendors.end() ? findNearest(bot, state, vendors->second) : nullptr;
            if (spot == nullptr)
                continue;

            const float distance = own.getExactDist2d(spot->place);
            if (training.trip.entry == 0 || distance < best)
            {
                best = distance;
                training.trip = { spot->place, spot->entry, 1, true };
            }
        }
    }

    return training.trip;
}

// One after the other: a rank asks for the one before it, and every one of them leaves less money.
uint32_t BotTraining::learnFrom(Player& bot, Creature& trainer, Wishes const& wishes)
{
    Trainer const* teaches = trainer.GetTrainer();
    const auto known = teaches != nullptr ? m_sets.find(teaches->spellset_id) : m_sets.end();
    if (known == m_sets.end() || !isFor(bot, known->second, wishes) || !bot.canTrainAt(teaches))
        return 0;

    uint32_t learned = 0;
    for (uint32_t pass = 0; pass < MaxPasses; ++pass)
    {
        const uint32_t before = learned;
        for (Lesson const& lesson : known->second.lessons)
        {
            if (!isWanted(bot, known->second, lesson, wishes))
                continue;

            const uint64_t money = bot.getCoinage();
            bot.getSession()->learnFromTrainer(trainer, *lesson.spell);

            // it can still be bought: the lesson did not work, and is not paid for again and again
            if (bot.getSession()->trainerGetSpellStatus(lesson.spell) == TRAINER_SPELL_GREEN)
            {
                sLogger.debug("TestBots : {} has learned nothing from lesson {} of trainer {}", bot.getGuidLow(), lesson.spell->getTaughtSpell() != nullptr ? lesson.spell->getTaughtSpell()->getId() : 0, trainer.getEntry());
                return learned;
            }

            ++learned;
            m_spentCopper.fetch_add(money - std::min<uint64_t>(money, bot.getCoinage()), std::memory_order_relaxed);
        }

        if (learned == before)
            break;
    }

    return learned;
}

uint32_t BotTraining::learnNear(Player& bot, BotState& state)
{
    if (m_sets.empty() || bot.getSession() == nullptr || bot.isInCombat() || !bot.isAlive())
        return 0;

    thread_local std::vector<Creature*> s_around;
    s_around.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), TalkRange, s_around);

    const Wishes wishes = wishesOf(bot);
    uint32_t learned = 0;
    for (Creature* creature : s_around)
    {
        if (creature != nullptr && creature->IsInWorld() && creature->isAlive() && creature->isTrainer() && !creature->isHostileTo(&bot))
            learned += learnFrom(bot, *creature, wishes);
    }

    if (learned != 0)
    {
        m_lessons.fetch_add(learned, std::memory_order_relaxed);

        // its spells are sorted again, and its professions looked at
        state.spellLevel = 0;
        state.book.level = 0;
        if (worldConfig.bots.earnedProgress)
            sBotProfession.prepare(bot, state);
    }

    uint32_t mounts = 0;
    if (worldConfig.bots.earnedProgress)
    {
        for (Creature* creature : s_around)
        {
            if (creature != nullptr && creature->IsInWorld() && creature->isAlive() && creature->isVendor() && !creature->isHostileTo(&bot))
                mounts += sBotUpkeep.buyMount(bot, state, *creature, budgetOf(bot)) ? 1 : 0;
        }
        m_mounts.fetch_add(mounts, std::memory_order_relaxed);
    }

    if (learned + mounts != 0)
        state.training = TrainingState{};

    return learned + mounts;
}

TrainingTotals BotTraining::getTotals() const
{
    return { m_trips.load(), m_lessons.load(), m_spentCopper.load(), m_mounts.load() };
}
