#pragma once

#include <vector>

namespace b21teams::outside {
// Finds the followers of OutsideFollowerRules.h in the load order. At game data ready.
void Install();
// Main thread: those who travel with the player now.
std::vector<RE::Actor*> Hired();
// Travels with the player and takes our orders. False for everyone when the mod is missing or its records differ.
bool Runs(const RE::Actor& actor);
bool Waiting(const RE::Actor& actor);
void Bind(RE::BSScript::IVirtualMachine* vm);
}
