#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace b21teams::formation {
inline constexpr std::array<const char*, 5> kValues{"normal", "wedge", "cross", "line", "column"};
inline constexpr std::array<const char*, 5> kLabels{"Normal", "Wedge", "Cross", "Line abreast", "Double column"};
inline constexpr int kFollowProfile = 12;

struct Offset {
    float right, back;
};

constexpr Offset Station(std::string_view pattern, int rank)
{
    const float side = rank % 2 ? 1.0F : -1.0F;
    if (pattern == "wedge") {
        constexpr Offset wedge[]{
            {-1, 1}, {1, 1},
            {0, 2}, {-2, 2}, {2, 2},
            {-1, 3}, {1, 3}, {-3, 3}, {3, 3},
            {0, 4}, {-2, 4}, {2, 4}, {-4, 4}, {4, 4},
            {-1, 5}, {1, 5}
        };
        return wedge[rank];
    }
    if (pattern == "cross") {
        const float reach = 1.0F + rank / 4;
        return rank % 4 < 2 ? Offset{side * reach, 0} : Offset{0, side * reach};
    }
    if (pattern == "line") return {side * (1.0F + rank / 2 % 4), 1.0F + rank / 8};
    if (pattern == "column") return {side * 0.75F, 1.0F + rank / 2};
    return {};
}

constexpr float Spacing(std::string_view distance)
{
    return distance == "close" ? 144.0F : distance == "far" ? 224.0F : 184.0F;
}

struct Heading {
    float x{}, y{}, east{}, north{};
    bool valid{};

    void Track(float px, float py, float yaw)
    {
        const float dx = px - x, dy = py - y;
        const float distance = std::hypot(dx, dy);
        // Looking around while stationary should not send the squad circling the player.
        if (valid && distance < 40.0F) return;
        if (!valid || distance > 1024.0F) {
            east = std::sin(yaw);
            north = std::cos(yaw);
        } else {
            east = dx / distance;
            north = dy / distance;
        }
        x = px;
        y = py;
        valid = true;
    }

    std::array<float, 2> Target(Offset offset, float spacing) const
    {
        return {x + spacing * (north * offset.right - east * offset.back),
                y - spacing * (east * offset.right + north * offset.back)};
    }
};

inline bool OnGround(float dx, float dy, float dz)
{
    return dx * dx + dy * dy <= 32.0F * 32.0F && std::abs(dz) <= 96.0F;
}
}
