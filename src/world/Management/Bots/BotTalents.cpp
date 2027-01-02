/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotTalents.hpp"
#include "BotMgr.hpp"
#include "BotRoutine.hpp"

#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Server/ClientProtocol.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"

#include <algorithm>
#include <ranges>
#include <vector>

using namespace Bots;

namespace
{
    constexpr uint32_t PointsPerRow = 5;
    constexpr uint32_t LevelsPerRow = 15;       // from Pandaria on
    constexpr uint8_t MaxTalentRanks = 5;
    constexpr uint8_t TalentTabs = 3;
    constexpr uint8_t MaxSpecializations = 4;

    /// The tree of a class the routine of the role is written for, and its specialization.
    struct TalentPlan
    {
        uint8_t playerClass;
        CombatRole role;
        uint8_t tabPage;
        uint32_t specializationId;
    };

    constexpr TalentPlan talentPlans[] =
    {
        { WARRIOR, CombatRole::Damage, 0, 71 },         // Arms
        { WARRIOR, CombatRole::Tank, 2, 73 },           // Protection
        { PALADIN, CombatRole::Damage, 2, 70 },         // Retribution
        { PALADIN, CombatRole::Tank, 1, 66 },           // Protection
        { PALADIN, CombatRole::Healer, 0, 65 },         // Holy
        { HUNTER, CombatRole::Damage, 1, 254 },         // Marksmanship
        { ROGUE, CombatRole::Damage, 1, 260 },          // Combat, Outlaw
        { PRIEST, CombatRole::Damage, 2, 258 },         // Shadow
        { PRIEST, CombatRole::Healer, 1, 257 },         // Holy
        { DEATHKNIGHT, CombatRole::Damage, 1, 251 },    // Frost
        { DEATHKNIGHT, CombatRole::Tank, 0, 250 },      // Blood
        { SHAMAN, CombatRole::Damage, 0, 262 },         // Elemental
        { SHAMAN, CombatRole::Healer, 2, 264 },         // Restoration
        { MAGE, CombatRole::Damage, 2, 64 },            // Frost
        { WARLOCK, CombatRole::Damage, 0, 265 },        // Affliction
        { MONK, CombatRole::Damage, 2, 269 },           // Windwalker
        { DRUID, CombatRole::Damage, 0, 102 },          // Balance
        { DRUID, CombatRole::Tank, 1, 104 },            // Feral Combat, Guardian
        { DRUID, CombatRole::Healer, 2, 105 },          // Restoration
        { DEMONHUNTER, CombatRole::Damage, 0, 577 }     // Havoc
    };

    TalentPlan const* findPlan(uint8_t playerClass, CombatRole role)
    {
        for (TalentPlan const& plan : talentPlans)
        {
            if (plan.playerClass == playerClass && plan.role == role)
                return &plan;
        }

        return nullptr;
    }

    /// one talent of the class while the points are spent
    struct Candidate
    {
        WDB::Structures::TalentEntry const* talent = nullptr;
        uint8_t ranks = 0;
        uint8_t known = 0;
        bool isAbility = false;         // a spell to cast
        bool leadsToAbility = false;    // one below it asks for this one
        bool isRefused = false;
    };

    std::vector<Candidate> collectTalents(Player& bot, uint32_t tabId)
    {
        std::vector<Candidate> candidates;
        auto const& learned = bot.getActiveSpec().getTalents();

        for (auto const& talent : sTalentStore | std::views::values)
        {
            if (talent.talentTree != tabId)
                continue;

            Candidate candidate;
            candidate.talent = &talent;
            while (candidate.ranks < MaxTalentRanks && talent.rankId[candidate.ranks] != 0)
                ++candidate.ranks;

            if (candidate.ranks == 0)
                continue;

            if (const auto known = learned.find(talent.id); known != learned.end())
                candidate.known = static_cast<uint8_t>(known->second + 1);

            SpellInfo const* spell = sSpellMgr.getSpellInfo(talent.rankId[0]);
            candidate.isAbility = candidate.ranks == 1 && spell != nullptr && !spell->isPassive();
            candidates.push_back(candidate);
        }

        for (Candidate const& candidate : candidates)
        {
            if (!candidate.isAbility || candidate.talent->dependsOn == 0)
                continue;

            for (Candidate& other : candidates)
                other.leadsToAbility = other.leadsToAbility || other.talent->id == candidate.talent->dependsOn;
        }

        // the order of the store is not the same on every run
        std::sort(candidates.begin(), candidates.end(), [](Candidate const& left, Candidate const& right) { return left.talent->id < right.talent->id; });
        return candidates;
    }

    uint32_t countSpent(std::vector<Candidate> const& candidates)
    {
        uint32_t spent = 0;
        for (Candidate const& candidate : candidates)
            spent += candidate.known;

        return spent;
    }

    /// The next talent of a tree: a spell to cast first, then what such a spell asks for, then
    /// the lowest place the points have opened.
    Candidate* chooseTalent(std::vector<Candidate>& candidates, uint32_t spent)
    {
        Candidate* best = nullptr;
        uint32_t bestScore = 0;

        for (Candidate& candidate : candidates)
        {
            if (candidate.isRefused || candidate.known >= candidate.ranks || spent < candidate.talent->row * PointsPerRow)
                continue;

            if (candidate.talent->dependsOn != 0)
            {
                const auto isNeeded = [&candidate](Candidate const& other) { return other.talent->id == candidate.talent->dependsOn && other.known < other.ranks; };
                if (std::any_of(candidates.begin(), candidates.end(), isNeeded))
                    continue;
            }

            uint32_t score = 1 + candidate.talent->row;
            if (candidate.isAbility)
                score += 200;
            else if (candidate.leadsToAbility)
                score += 100;

            if (score > bestScore)
            {
                bestScore = score;
                best = &candidate;
            }
        }

        return best;
    }

    void spendPoints(Player& bot, uint32_t tabId)
    {
        std::vector<Candidate> candidates = collectTalents(bot, tabId);
        uint32_t spent = countSpent(candidates);

        while (bot.getActiveSpec().getTalentPoints() != 0)
        {
            Candidate* next = chooseTalent(candidates, spent);
            if (next == nullptr)
                break;

            const uint32_t pointsBefore = bot.getActiveSpec().getTalentPoints();
            bot.learnTalent(next->talent->id, next->known);

            if (bot.getActiveSpec().getTalentPoints() == pointsBefore)
            {
                // the core does not give it
                next->isRefused = true;
                continue;
            }

            ++next->known;
            ++spent;
        }
    }

    void learnTree(Player& bot, TalentPlan const& plan)
    {
        if (bot.getLevel() < 10)
            return;

        uint32_t const* tabs = getTalentTabPages(bot.getClass());
        const uint32_t mainTab = tabs[plan.tabPage];
        if (mainTab == 0)
            return;

        // the points are in the tree of another role
        uint32_t spentInMain = 0;
        uint32_t spentElsewhere = 0;
        for (const auto& [talentId, rank] : bot.getActiveSpec().getTalents())
        {
            auto const* talent = sTalentStore.lookupEntry(talentId);
            if (talent == nullptr)
                continue;

            (talent->talentTree == mainTab ? spentInMain : spentElsewhere) += rank + 1u;
        }

        // (who has to earn everything does not take points back, a trainer wants money for that)
        if (spentElsewhere > spentInMain && !worldConfig.bots.earnedProgress)
            bot.resetTalents();
        else
            bot.setInitialTalentPoints();

        spendPoints(bot, mainTab);

        // the spells that come with the choice of a tree, such as Mortal Strike
        if (WoW::isServerContentAtLeast(WoW::Expansion::_Cata))
        {
            for (uint32_t i = 0; i < sTalentTreePrimarySpellsStore.getNumRows(); ++i)
            {
                auto const* primary = sTalentTreePrimarySpellsStore.lookupEntry(i);
                if (primary != nullptr && primary->tabID == mainTab && sSpellMgr.getSpellInfo(primary->SpellID) != nullptr && !bot.hasSpell(primary->SpellID))
                    bot.addSpell(primary->SpellID);
            }
        }

        for (uint8_t page = 0; page < TalentTabs; ++page)
        {
            if (page != plan.tabPage && tabs[page] != 0)
                spendPoints(bot, tabs[page]);
        }
    }

    void learnSpecialization(Player& bot, TalentPlan const& plan, CombatRole role)
    {
        if (bot.getLevel() < 10)
            return;

        if (bot.getActiveSpec().getSpecializationId() == 0)
        {
            uint32_t const* specializations = getClassSpecializations(bot.getClass());
            for (uint8_t tab = 0; tab < MaxSpecializations; ++tab)
            {
                if (specializations[tab] == plan.specializationId)
                {
                    bot.setPrimaryTalentSpecialization(tab);
                    break;
                }
            }
        }

        for (RoutineStep const& step : findRoutine(bot.getClass(), role))
        {
            SpellInfo const* spell = sSpellMgr.getSpellInfo(step.spellId);
            if (spell == nullptr || bot.hasSpell(step.spellId))
                continue;

            const auto isSpellOfTalent = [&step](auto const& talent) { return talent.spellId == step.spellId; };
            const auto talents = sTalentStore | std::views::values;
            if (const auto talent = std::ranges::find_if(talents, isSpellOfTalent); talent != talents.end())
            {
                // one of every row, the core looks after that
                if (((*talent).row + 1) * LevelsPerRow <= bot.getLevel())
                    bot.learnTalent((*talent).id, 0);
                continue;
            }

            const uint32_t spellLevel = std::max(spell->getSpellLevel(), spell->getBaseLevel());
            if (spellLevel != 0 && spellLevel <= bot.getLevel())
                bot.addSpell(step.spellId);
        }
    }
}

BotTalents& BotTalents::getInstance()
{
    static BotTalents instance;
    return instance;
}

void BotTalents::update(Player& bot, BotState& state) const
{
    if (!worldConfig.bots.talents)
        return;

    const uint32_t key = bot.getLevel() * 4 + static_cast<uint32_t>(state.combatRole) + 1;
    if (state.talentKey == key || bot.isInCombat() || bot.isCastingSpell())
        return;

    state.talentKey = key;

    TalentPlan const* plan = findPlan(bot.getClass(), state.combatRole);
    if (plan == nullptr)
        return;

    if (WoW::isServerExpansionAtLeast(WoW::Expansion::_Mop))
        learnSpecialization(bot, *plan, state.combatRole);
    else if (WoW::isServerContentBefore(WoW::Expansion::_Mop))
        learnTree(bot, *plan);

    // the spells are sorted again
    state.spellLevel = 0;
    state.book.level = 0;
}
