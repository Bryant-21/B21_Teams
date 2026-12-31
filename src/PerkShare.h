#pragma once

#include <cstdint>
#include <string>

// [Companions] bShareFo4Perks: lead, light and Dogmeat members lend the player their affinity perk and a perk-chart
// perk (PerkShareRules.h) while on the team. bShareGamePerks: a Skyrim or FNV/FO3 character is lent a perk of that game.
namespace b21teams::perkshare {
// Main thread, after each roster refresh: lends and gives back ranks.
void Refresh();
// "Gift of Gab · Local Leader 2": what `actor` lends now; empty for nothing. Any thread.
std::string Subtitle(std::uint32_t actor);
// B21Teams_Api::lentRanks: 1 while a lend is held on this perk form. Any thread.
std::uint8_t LentRanks(std::uint32_t perk);
// Co-save handlers: the ranks Teams holds and the random picks of modded companions.
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}
