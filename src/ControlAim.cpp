#include "pch.h"
#include "ControlAim.h"
#include "GameIDs.h"
#include "fusionframework/Hooks.h"

#include <array>
#include <cmath>
#include <mutex>
#include <optional>

namespace b21teams::control {
namespace {
struct Aim {
    RE::Actor* member{};
    RE::NiPoint3 point, forward;
};
// The gun-aim modifier reads this from the animation threads.
std::mutex lock;
Aim aim;
float nextReady{};

std::optional<Aim> AimOf(const RE::TESObjectREFR* actor)
{
    std::scoped_lock guard{lock};
    return actor && aim.member == actor ? std::optional{aim} : std::nullopt;
}

using LookAtFn = bool (*)(RE::Actor*, RE::NiPoint3*);
using LaunchFn = bool (*)(RE::ProjectileLaunchData*);
LookAtFn originalLookAt{};
LaunchFn originalLaunch{};

// Only AI code gives an NPC the point its gun turns to, so a driven member would keep aiming straight ahead.
bool LookAtTarget(RE::Actor* actor, RE::NiPoint3* point)
{
    const auto held = AimOf(actor);
    if (!held) return originalLookAt(actor, point);
    *point = held->point;
    return true;
}

// In active combat the engine sends an NPC's shot to its combat target instead of along the gun.
bool Launch(RE::ProjectileLaunchData* data)
{
    if (!originalLaunch(data)) return false;
    if (const auto held = AimOf(data->shooter)) {
        auto to = held->point - data->origin;
        if (to.Dot(held->forward) <= 0) to = held->forward;
        data->zAngle = std::atan2(to.x, to.y);
        data->xAngle = -std::atan2(to.z, std::hypot(to.x, to.y));
    }
    return true;
}

std::optional<float> HitDistance(RE::TESObjectCELL& cell, const RE::NiPoint3& from, const RE::NiPoint3& to)
{
    using enum RE::COL_LAYER;
    RE::bhkPickData pick;
    pick.SetStartEnd(from, to);
    pick.allowFailedPicks = false;
    pick.customCollideLayers = 0;
    for (const auto layer : {kStatic, kAnimStatic, kTransparent, kClutter, kClutterLarge, kWeapon, kBiped, kBipedNoCC,
             kDeadBip, kTrees, kProps, kTerrain, kGround})
        pick.customCollideLayers |= 1ULL << std::to_underlying(layer);
    (void)cell.Pick(pick);
    // The fraction is over the ray's Havok length, kept in direction.w.
    const float length = pick.castQuery.m_ray.m_direction.w;
    if (pick.pickFailed || !pick.result.hitResult.val() || !std::isfinite(length) || length <= 0) return std::nullopt;
    const float fraction = pick.result.fraction.val() / length;
    if (!std::isfinite(fraction) || fraction < 0 || fraction > 1) return std::nullopt;
    const auto ray = to - from;
    return fraction * std::sqrt(ray.Dot(ray));
}
}

bool InstallAim()
{
    const std::array hooks{
        fusionframework::hooks::Hook{ids::Control::GetLookAtTarget, reinterpret_cast<void*>(&LookAtTarget),
            reinterpret_cast<void**>(&originalLookAt)},
        fusionframework::hooks::Hook{ids::Control::SetOriginAndDirection, reinterpret_cast<void*>(&Launch),
            reinterpret_cast<void**>(&originalLaunch)}};
    return fusionframework::hooks::Install(hooks, "team control aim");
}

void UpdateAim(RE::Actor& member, const RE::NiAVObject& camera)
{
    constexpr float kReach = 10000.0F, kPastMember = 40.0F;
    const auto& row = camera.world.rotate.entry[1];
    const RE::NiPoint3 forward{row.x, row.y, row.z};
    const auto eye = camera.world.translate;
    // Start beyond the member, so neither they nor anything between them and the chase camera is aimed at.
    const float depth = std::max(0.0F, (member.GetPosition() - eye).Dot(forward)) + kPastMember;
    const auto from = eye + forward * depth;
    auto* cell = member.GetParentCell();
    const auto hit = cell && cell->GetbhkWorld() ? HitDistance(*cell, from, from + forward * kReach) : std::nullopt;
    std::scoped_lock guard{lock};
    aim = {&member, from + forward * hit.value_or(kReach), forward};
}

void ReadyGun(RE::Actor& member, float delta)
{
    using enum RE::GUN_STATE;
    if ((nextReady -= delta) > 0) return;
    const auto state = member.gunState;
    if (member.weaponState != RE::WEAPON_STATE::kDrawn || (state != kDrawn && state != kRelaxed && state != kBlocked && state != kAlert))
        return;
    // Out of combat an NPC lowers a drawn gun. The engine's own "use weapon" package raises it with this call, which
    // does nothing when the gun is already up. The pause lets the raise finish before it is asked for again.
    nextReady = 0.5F;
    constexpr std::uint32_t kReady = 5;
    static REL::Relocation<bool(RE::Actor*, std::uint32_t)> change{ids::Control::ChangeGunState};
    change(&member, kReady);
}

void ClearAim()
{
    std::scoped_lock guard{lock};
    aim = {};
    nextReady = 0;
}
}
