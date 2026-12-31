#pragma once

#include <array>

// First-person rig placement in the engine's own convention, free of game types so the logged frames can be replayed.
// A rotation's rows are the turned right, forward and up vectors. CommonLib's NiTransform operator* and Invert treat
// them as columns, so they must not be used here.
namespace b21teams::control {
using Vector = std::array<float, 3>;
using Rows = std::array<Vector, 3>;

struct Pose {
    Rows rotate;
    Vector translate;
};

constexpr float Dot(const Vector& a, const Vector& b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

constexpr Vector Into(const Rows& basis, const Vector& v)
{
    return {Dot(v, basis[0]), Dot(v, basis[1]), Dot(v, basis[2])};
}

constexpr Vector OutOf(const Rows& basis, const Vector& v)
{
    Vector out{};
    for (std::size_t i = 0; i < 3; ++i)
        for (std::size_t axis = 0; axis < 3; ++axis) out[axis] += v[i] * basis[i][axis];
    return out;
}

constexpr Vector Minus(const Vector& a, const Vector& b)
{
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

constexpr Pose UnderParent(const Pose& parent, const Pose& world)
{
    return {{Into(parent.rotate, world.rotate[0]), Into(parent.rotate, world.rotate[1]), Into(parent.rotate, world.rotate[2])},
        Into(parent.rotate, Minus(world.translate, parent.translate))};
}

// The world pose of the rig's root that turns it with the view and puts its camera bone on `origin`. The bone itself is
// mounted a quarter turn off the root, so aligning the bone with the view would point the arms at the ground.
constexpr Pose PlaceRig(const Pose& root, const Vector& bone, const Rows& view, const Vector& origin)
{
    return {view, Minus(origin, OutOf(view, Into(root.rotate, Minus(bone, root.translate))))};
}
}
