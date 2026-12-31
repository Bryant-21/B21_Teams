#pragma once
// Engine-free rules of the Fallout 4 perks team members lend (tests/companion-team/PerkShareTests.cpp).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace b21teams::perkshare {
struct FormKey {
    std::uint32_t id;
    const char* plugin;
};

// Each companion's fitting perk-chart perk, by base NPC: the chain's first rank. A member missing here (a modded
// companion) gets a random chart perk, kept per companion in the co-save.
struct ChartPerk {
    FormKey npc, perk;
};
inline constexpr ChartPerk kChartPerks[]{
    {{0x079249, "Fallout4.esm"}, {0x01DAFE, "Fallout4.esm"}},      // Cait: Iron Fist
    {{0x0179FF, "Fallout4.esm"}, {0x065E65, "Fallout4.esm"}},      // Codsworth: Scrapper
    {{0x027686, "Fallout4.esm"}, {0x04C926, "Fallout4.esm"}},      // Curie: Medic
    {{0x027683, "Fallout4.esm"}, {0x04B254, "Fallout4.esm"}},      // Danse: Armorer
    {{0x045AC9, "Fallout4.esm"}, {0x04C935, "Fallout4.esm"}},      // Deacon: Sneak
    {{0x01D15C, "Fallout4.esm"}, {0x04B26D, "Fallout4.esm"}},      // Dogmeat: Attack Dog
    {{0x022613, "Fallout4.esm"}, {0x0E36FF, "Fallout4.esm"}},      // Hancock: Chemist
    {{0x02740E, "Fallout4.esm"}, {0x04A0B6, "Fallout4.esm"}},      // MacCready: Rifleman
    {{0x002F24, "Fallout4.esm"}, {0x052403, "Fallout4.esm"}},      // Nick Valentine: Hacker
    {{0x002F1E, "Fallout4.esm"}, {0x04A09F, "Fallout4.esm"}},      // Piper: Gunslinger
    {{0x019FD9, "Fallout4.esm"}, {0x04D88D, "Fallout4.esm"}},      // Preston Garvey: Local Leader
    {{0x027682, "Fallout4.esm"}, {0x04A0B5, "Fallout4.esm"}},      // Strong: Big Leagues
    {{0x0BBEE6, "Fallout4.esm"}, {0x0264D9, "Fallout4.esm"}},      // X6-88: Science!
    {{0x00FD5A, "DLCRobot.esm"}, {0x04D889, "Fallout4.esm"}},      // Ada: Robotics Expert
    {{0x006E5B, "DLCCoast.esm"}, {0x0E36F9, "Fallout4.esm"}},      // Old Longfellow: Aquaboy
    {{0x00881D, "DLCNukaWorld.esm"}, {0x1D02B5, "Fallout4.esm"}},  // Gage: Intimidation
    // The unique settlement merchants ([Companions] bRecruitSettlers), by their trade.
    {{0x18AF90, "Fallout4.esm"}, {0x04A0CF, "Fallout4.esm"}},      // Doc Anderson, doctor: Lifegiver
    {{0x036D6F, "Fallout4.esm"}, {0x1D2461, "Fallout4.esm"}},      // Anne Hargraves, clothier and radio actress: Inspirational
    {{0x192356, "Fallout4.esm"}, {0x04A0B9, "Fallout4.esm"}},      // Ron Staples, bartender: Lead Belly
    {{0x03EFF2, "Fallout4.esm"}, {0x04A0B0, "Fallout4.esm"}},      // Trader Rylee, general goods: Scrounger
    {{0x02F2A6, "Fallout4.esm"}, {0x04A0DA, "Fallout4.esm"}},      // Smiling Larry, weapons: Gun Nut
    {{0x10D567, "Fallout4.esm"}, {0x04A0AB, "Fallout4.esm"}},      // The Scribe, armor: Toughness
    {{0x02A82A, "Fallout4.esm"}, {0x1D246F, "Fallout4.esm"}},      // Tina De Luca, Vault 81 engineer: Nuclear Physicist
    {{0x031FB3, "Fallout4.esm"}, {0x1D2456, "Fallout4.esm"}},      // Vault-Tec rep (ghoul), salesman: Cap Collector
};

// bShareGamePerks: a character whose perk system (fusionframework::perksystem id) runs that game's perks, own or
// beside, is lent a perk of the game's plugin instead.
struct GamePlugin {
    const char* system;
    const char* plugin;
};
inline constexpr GamePlugin kGamePlugins[]{{"legends", "FNV.esm"}, {"skyrim", "Skyrim.esm"}};

// Converted companions keep their source base FormIDs; FO3 perks live in FNV.esm. Creature companions (Rex, ED-E,
// Lily, Fawkes, RL-3, Dogmeat) are converted under new IDs and get a random pick.
inline constexpr ChartPerk kGamePerks[]{
    {{0x092BD2, "FNV.esm"}, {0x031DB4, "FNV.esm"}},     // Boone: Sniper
    {{0x0E32AA, "FNV.esm"}, {0x14609F, "FNV.esm"}},     // Veronica: Piercing Strike
    {{0x133FDD, "FNV.esm"}, {0x138562, "FNV.esm"}},     // Cass: Cowboy
    {{0x10C767, "FNV.esm"}, {0x165789, "FNV.esm"}},     // Arcade: Laser Commander
    {{0x0E60EF, "FNV.esm"}, {0x094EBB, "FNV.esm"}},     // Raul: Gunslinger
    {{0x0156F6, "FO3.esm"}, {0x099828, "FNV.esm"}},     // Charon: Commando
    {{0x027F65, "FO3.esm"}, {0x031DE0, "FNV.esm"}},     // Butch: Toughness
    {{0x0156A2, "FO3.esm"}, {0x165447, "FNV.esm"}},     // Clover: Unstoppable Force
    {{0x000A71, "FO3.esm"}, {0x094EBA, "FNV.esm"}},     // Jericho: Bloody Mess
    {{0x0156E5, "FO3.esm"}, {0x044CAF, "FNV.esm"}},     // Star Paladin Cross: Concentrated Fire
    {{0x0A2C8E, "Skyrim.esm"}, {0x0BCCAE, "Skyrim.esm"}},  // Lydia: Shield Wall
    {{0x01A696, "Skyrim.esm"}, {0x0BABED, "Skyrim.esm"}},  // Aela: Overdraw
    {{0x01A692, "Skyrim.esm"}, {0x0BABE8, "Skyrim.esm"}},  // Farkas: Barbarian
    {{0x01A694, "Skyrim.esm"}, {0x0BABE8, "Skyrim.esm"}},  // Vilkas: Barbarian
    {{0x01336B, "Skyrim.esm"}, {0x0BABE4, "Skyrim.esm"}},  // Mjoll: Armsman
    {{0x0918E2, "Skyrim.esm"}, {0x0BCD2A, "Skyrim.esm"}},  // Uthgerd: Juggernaut
};

// One rank of a perk chain: on the player, set aside by a perk system that owns the chart, or neither.
enum class Held : std::uint8_t { None, Owned, SetAside };

// `add`/`remove`: the rank to give or take; `lent`: the rank Teams holds afterwards.
struct Step {
    std::optional<std::size_t> add, remove, lent;
    bool operator==(const Step&) const = default;
};

// Ranks the player holds count as theirs, the lent one excepted; set-aside ranks too, so a lend never lands on a
// rank a perk system will give back. `keep`: the lent rank became the player's own (affinity perk earned).
constexpr Step Plan(std::span<const Held> chain, std::optional<std::size_t> lent, bool wanted, bool keep)
{
    if (lent && (*lent >= chain.size() || chain[*lent] != Held::Owned || keep)) lent.reset();
    std::size_t held{};
    for (const auto rank : chain) held += rank != Held::None;
    const bool want = wanted && held - (lent ? 1 : 0) < chain.size();
    if (want == lent.has_value()) return {std::nullopt, std::nullopt, lent};
    if (want) {
        for (std::size_t i = 0; i < chain.size(); ++i)
            if (chain[i] == Held::None) return {i, std::nullopt, i};
        return {};
    }
    // Ranks above the lent one were bought later: give back the highest, so the player's ranks stay unbroken.
    auto top = *lent;
    for (auto i = top + 1; i < chain.size(); ++i)
        if (chain[i] == Held::Owned) top = i;
    return {std::nullopt, top, std::nullopt};
}
}
