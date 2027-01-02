/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotRoutine.hpp"

#include "Server/ClientProtocol.hpp"

using namespace Bots;

namespace
{
    std::span<Routine const> getRoutines()
    {
        switch (WoW::getContentExpansion(WoW::getServerExpansion()))
        {
            case WoW::Expansion::Unknown:
                return {};
            case WoW::Expansion::_Vanilla:
                return getVanillaRoutines();
            case WoW::Expansion::_TBC:
                return getTbcRoutines();
            case WoW::Expansion::_WotLK:
                return getWotlkRoutines();
            case WoW::Expansion::_Cata:
                return getCataRoutines();
            case WoW::Expansion::_Mop:
                return getMopRoutines();
            case WoW::Expansion::_WoD:
                return getWodRoutines();
            default:
                // the later ones kept most of these spells, what is gone is not known to the bot
                return getLegionRoutines();
        }
    }
}

std::span<RoutineStep const> Bots::findRoutine(uint8_t playerClass, CombatRole role)
{
    for (Routine const& routine : getRoutines())
    {
        if (routine.playerClass == playerClass && routine.role == role)
            return routine.steps;
    }

    return {};
}
