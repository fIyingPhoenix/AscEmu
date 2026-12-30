/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Management/LFG/PremadeGroupDefines.hpp"

namespace PremadeGroup
{
    namespace
    {
        /// The features one client version can be served
        struct FeatureRow
        {
            bool list;
            bool search;
            bool apply;
            bool invite;
            bool status;
        };

        constexpr FeatureRow NO_FEATURE = { false, false, false, false, false };

        /// A feature is on only where every message it needs has a known layout:
        /// List:   list, change and delist a group, the answer and the state of the own group
        /// Search: the search and its answer; the status and the update of a search are sent where they are known
        /// Apply:  apply and cancel, the answer and the state of an application
        /// Invite: invite, decline, the answer to an invitation and the list of applications
        /// Status: the two requests without payload and the blacklist
        constexpr FeatureRow getFeatureRow(WoW::Expansion expansion)
        {
            switch (expansion)
            {
                //                                             list   search apply  invite status
                case WoW::Expansion::_WoD:          return { false, false, false, false, true };
                case WoW::Expansion::_Legion:       return { true,  true,  true,  true,  true };
                case WoW::Expansion::_BfA:          return { true,  true,  true,  true,  true };
                case WoW::Expansion::_Shadowlands:  return { false, false, false, false, true };
                case WoW::Expansion::_Dragonflight: return { false, false, false, false, true };
                case WoW::Expansion::_TheWarWithin: return { false, false, false, false, true };
                case WoW::Expansion::_Midnight:     return { false, false, false, false, true };
                // The search and its answer have a known layout, but nobody can list a group here and the
                // groups of other clients are listed for activities this client does not have.
                case WoW::Expansion::_WoWForever:   return { false, false, false, false, true };
                default:                            return NO_FEATURE;
            }
        }
    }

    bool isSupported(WoW::ClientProtocol const& protocol, Feature feature)
    {
        const FeatureRow row = getFeatureRow(protocol.expansion);
        switch (feature)
        {
            case Feature::List:     return row.list;
            case Feature::Search:   return row.search;
            case Feature::Apply:    return row.apply;
            case Feature::Invite:   return row.invite;
            case Feature::Status:   return row.status;
        }

        return false;
    }
}
