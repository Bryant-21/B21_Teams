#pragma once

#include <array>
#include <cstdint>

// Followers another mod runs, whom the player still orders from the TEAM menu and Team orders. They keep that mod's
// packages, factions, affinity and dialogue: an order only moves the switch their own dialogue and commands move.
namespace b21teams::outside {
struct Follower {
    const char* plugin;
    // Local ids in `plugin`. All of these must match, else the follower counts as one we do not know.
    std::uint32_t actor, base;
    const char* script;
    // In this faction while they travel with the player.
    std::uint32_t hired;
    // 1: they wait, 0: they follow.
    std::uint32_t waits;
    const char* waitsName;
    // Setting `dismissStage` sends them home as their own talk does.
    std::uint32_t quest;
    const char* questName;
    std::int32_t dismissStage;
};

inline constexpr std::array kFollowers{
    Follower{"llamaCompanionHeatherv2.esp", 0x00D157, 0x00AB33, "llama_:llama_HeatherActorScript", 0x0357EA,
        0x0C27AF, "llamaWaitToggle", 0x00C9BA, "llamaCOMHeatherCore", 90},
};

// TeamScript.OutsideOrder's kinds: B21Teams_Order and the member page's own actions.
enum Kind { Follow = 0, Wait = 1, Come = 2, Attack = 3, ExitArmor = 8, Command = 10, Trade = 11, Home = 13 };

// Everything else (lead, outfits, getting into armor, vehicles, revive, affinity, taking control) needs a team slot or
// would work against the other mod's scripts.
constexpr bool Takes(int action, bool toThemAlone)
{
    switch (action) {
    case Follow:
    case Wait:
    case Come:
    case Attack:
    case ExitArmor:
        return true;
    case Command:
    case Trade:
    case Home:
        return toThemAlone;
    default:
        return false;
    }
}
}
