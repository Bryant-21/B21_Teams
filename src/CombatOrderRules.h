#pragma once

#include "CompanionTeamRules.h"

namespace b21teams::combatorders {
// TeamScript only orders an attack on an outsider who is currently hostile.
enum class Side : std::int32_t { Outsider = -1, Excluded, Team, Vanilla, Friendly };

struct Combatant {
    std::optional<companionteam::Role> member;
    bool teammate{}, playerFaction{}, civilian{}, protectedActor{};
    int toPlayer{}, fromPlayer{};
};

constexpr Side Classify(const Combatant& actor)
{
    using companionteam::Role;
    if (actor.protectedActor || actor.member == Role::Parallel || (!actor.member && actor.teammate)) return Side::Excluded;
    if (actor.toPlayer == 1 || actor.fromPlayer == 1)
        return actor.member || actor.playerFaction ? Side::Excluded : Side::Outsider;
    if (actor.member) return *actor.member == Role::Light ? Side::Team : Side::Vanilla;
    if (actor.playerFaction || actor.civilian || actor.toPlayer > 1 || actor.fromPlayer > 1) return Side::Friendly;
    return Side::Outsider;
}
}
