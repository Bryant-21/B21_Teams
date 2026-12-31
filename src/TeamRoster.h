#pragma once

#include "CompanionTeamRules.h"

#include <cstdint>
#include <vector>

namespace b21teams::team {
struct Member {
    std::uint32_t formID{};
    // What the registered tag provider (B21Teams_Hooks::tags) returned at the last refresh.
    std::uint32_t tags{};
    companionteam::Role role{companionteam::Role::Parallel};
    int slot{-1};
};
void Install();
void BeforeLoad();
void OnGameLoaded();
std::vector<Member> Members();
bool HasMembers();
bool IsMember(std::uint32_t formID);
// Read straight from the team quest, so it includes dead or disabled occupants the roster leaves out.
companionteam::SlotFills LightFills();
}
