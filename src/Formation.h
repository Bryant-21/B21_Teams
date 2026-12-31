#pragma once

#include "FormationRules.h"
#include "TeamOptions.h"

namespace b21teams::formation {
void Reset();
bool Position(RE::Actor& actor, RE::Actor& leader, const companionteam::TeamOptions& options, int& rank);
bool NearTarget(RE::Actor& actor, int radius);
void Release(RE::Actor& actor);
}
