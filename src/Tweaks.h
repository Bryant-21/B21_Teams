#pragma once

#include "TeamRoster.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace b21teams::tweaks {
// kGameDataReady: the ammo, damage, fall and essential hooks and the kill counter.
void Install();
// Main thread, after each roster refresh: applies the follower tweaks and takes back what a member who left, or a
// tweak turned off, still carries.
void Update(const std::vector<team::Member>& members);
void BeforeLoad();
// The permanent carry weight modifier (pack mule plus `bonus`) and the one that writes it, shared with the light slots.
float CarryTarget(RE::Actor& actor, float bonus, bool packMule);
void SyncCarry(RE::Actor& actor, float desired);
// Kills counted for `actor` while the kill tracker was on; empty while it is off.
std::optional<std::uint32_t> Kills(std::uint32_t actor);

void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}
