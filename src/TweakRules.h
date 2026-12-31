#pragma once

#include "CompanionTeamRules.h"

#include <algorithm>
#include <cstdint>
#include <optional>

namespace b21teams::tweaks {
using companionteam::Role;

inline constexpr float kPackMuleCapacity = 2000.0F;

enum class Tweak : std::uint8_t { Protect, Mortal, State, Kills };

// Protect: the ammo and fall hooks, which only skip a cost. Mortal and State change what the actor keeps (essential
// flag, keywords, friendly-hit flag, carry weight, draw and armor orders), so a member another mod manages is left to
// that mod. Parallel followers belong to their own follower system; only their kills are counted.
constexpr bool Applies(Tweak tweak, Role role, bool owned)
{
    if (tweak == Tweak::Kills) return true;
    if (role == Role::Parallel) return false;
    return tweak == Tweak::Protect || !owned;
}

// The permanent carry weight modifier the team keeps on a member. `current` includes the `applied` amount; the pack
// mule raises what the member would have without it to kPackMuleCapacity, and the light-member bonus goes on top.
constexpr float CarryTarget(float current, float applied, float bonus, bool packMule)
{
    const float own = current - applied;
    return bonus + (packMule ? std::max(0.0F, kPackMuleCapacity - own) : 0.0F);
}

// Below half a unit the top-up is noise from the float sum, not a change.
constexpr bool CarryChanged(float desired, float applied)
{
    return desired - applied > 0.5F || applied - desired > 0.5F;
}

enum class Edge : std::uint8_t { None, On, Off };

// The player's draw or power armor state: an order goes out on a change only, never on the first sample after a load.
struct EdgeWatch {
    std::optional<bool> last;

    Edge Sample(bool now)
    {
        const auto before = last;
        last = now;
        if (!before || *before == now) return Edge::None;
        return now ? Edge::On : Edge::Off;
    }
};
}
