#pragma once

#include "CompanionTeamRules.h"

namespace b21teams::revive {
using companionteam::Role;

constexpr bool Included(Role role, bool owned, bool includeVanilla)
{
    return !owned && (role == Role::Light || (includeVanilla && (role == Role::Lead || role == Role::Dogmeat)));
}

// Persisted in B21_Teams_av_Care. The perk offers HELP UP only at 1.
enum class Care { None, Available, Treated };

constexpr Care Next(Care previous, bool downed, bool survivalCombat, bool available)
{
    if (previous == Care::Treated && survivalCombat) return Care::Treated;
    if (!downed && previous == Care::Available && survivalCombat) return Care::Treated;
    return downed && available ? Care::Available : Care::None;
}

constexpr bool SelfRecovery(int elapsedSeconds, int delay, bool inCombat)
{
    return !inCombat && elapsedSeconds >= delay;
}

constexpr float RecoveryAdjustment(float before, float maximum, float after)
{
    return std::max({1.0F, before, maximum * .30F}) - after;
}
}
