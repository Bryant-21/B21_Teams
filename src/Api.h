#pragma once

#include "fusionframework/contracts/B21Teams.h"

#include <cstdint>

// The B21_Teams table (fusionframework/contracts/B21Teams.h) and the hooks another mod registered through it.
namespace b21teams::api {
// At plugin load.
void Publish();
std::uint32_t Tags(RE::Actor* actor);
bool Owns(RE::Actor* actor);
// Main thread.
void Release(RE::Actor* actor);
void Order(RE::Actor* actor, std::int32_t kind, RE::TESObjectREFR* target);
// False when no mod fills rows.
bool HudRow(std::uint32_t formID, B21Teams_HudRow& out);
}
