#pragma once

#include "CompanionTeamRules.h"

namespace b21teams::control {
constexpr float kRange = 3000.0F;

constexpr float ViewYaw(float yaw, float rotation, bool screenSpace)
{
    return screenSpace ? rotation : yaw + rotation;
}

constexpr bool NeedsPath(float distanceSquared, float movedSquared, bool following, bool complete)
{
    return distanceSquared > 220.0F * 220.0F && (!following || movedSquared > 80.0F * 80.0F || complete);
}

constexpr bool InRange(bool interior, bool sameCell, bool sameWorld, float distanceSquared)
{
    return (interior ? sameCell : sameWorld) && distanceSquared <= kRange * kRange;
}

constexpr bool CanDrive(companionteam::Role role, bool owned, bool teammate, bool commanded)
{
    using companionteam::Role;
    return (role == Role::Lead || role == Role::Light) && !owned && teammate && !commanded;
}
}
