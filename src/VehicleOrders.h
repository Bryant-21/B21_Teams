#pragma once

#include <cstdint>

// Orders into one vehicle (B21_Vehicles' orderAboard): Command mode's prompt and activation, and what the menus offer.
// Without B21_Vehicles, or with one that has no such orders, nothing is offered. Main thread.
namespace b21teams::vehicleorders {
void Install();
bool Available();
bool Offered(const RE::TESObjectREFR* ref);
// On their way to the vehicle the player ordered them into, or in it.
bool Ordered(std::uint32_t actor);
bool OrderAboard(RE::Actor& actor, RE::TESObjectREFR& vehicle);
}
