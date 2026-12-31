#include "pch.h"
#include "Formation.h"
#include "CompanionTeam.h"
#include "GameIDs.h"
#include "Revive.h"

namespace b21teams::formation {
namespace {
Heading heading;

RE::BGSKeyword* Link()
{
    static auto* link = forms::LookupForm<RE::BGSKeyword>(0x82C, "B21_Teams.esp");
    return link;
}

RE::TESObjectACTI* Marker()
{
    static auto* marker = forms::LookupForm<RE::TESObjectACTI>(0x805, "B21_Teams.esp");
    return marker;
}

bool Ground(RE::Actor& leader, RE::TESObjectCELL& cell, RE::NiPoint3& point)
{
    static REL::Relocation<void**> pathing{ids::Formation::PathingInstance};
    static REL::Relocation<RE::BSPathingLocation*(void*, RE::BSPathingLocation*, const RE::NiPoint3&, RE::TESObjectCELL*)>
        make{ids::Formation::MakeLocation};
    static REL::Relocation<bool(void*, RE::BSPathingLocation&, const RE::NiPoint3&, RE::BSPathingLocation*, void*)>
        trace{ids::Formation::CheckLineOfSight};
    if (!*pathing) return false;
    RE::BSPathingLocation origin{}, hit{};
    make(*pathing, &origin, leader.GetPosition(), &cell);
    if (!trace(*pathing, origin, point, &hit, nullptr)) return false;
    const auto delta = hit.location - point;
    if (!OnGround(delta.x, delta.y, delta.z)) return false;
    point = hit.location;
    return true;
}
}

void Reset()
{
    heading = {};
}

void Release(RE::Actor& actor)
{
    auto* marker = Link() ? actor.GetLinkedRef(Link()) : nullptr;
    if (!marker || marker->GetObjectReference() != Marker()) return;
    RE::NiPointer<RE::TESObjectREFR> keepAlive{marker};
    actor.SetLinkedRef(nullptr, Link());
    marker->Disable();
    marker->SetDelete(true);
}

bool NearTarget(RE::Actor& actor, int radius)
{
    static auto* profile = forms::LookupForm<RE::ActorValueInfo>(0x81C, "B21_Teams.esp");
    if (!profile || actor.GetBaseActorValue(*profile) != kFollowProfile) return false;
    auto* marker = Link() ? actor.GetLinkedRef(Link()) : nullptr;
    if (!marker || marker->GetObjectReference() != Marker() || marker->IsDeleted() || marker->IsDisabled() ||
        !marker->GetParentCell() || !actor.GetParentCell() ||
        marker->GetParentCell()->worldSpace != actor.GetParentCell()->worldSpace) return false;
    const auto delta = marker->GetPosition() - actor.GetPosition();
    return delta.Dot(delta) < static_cast<float>(radius * radius);
}

bool Position(RE::Actor& actor, RE::Actor& leader, const companionteam::TeamOptions& options, int& rank)
{
    auto* cell = leader.GetParentCell();
    auto* other = actor.GetParentCell();
    static REL::Relocation<bool(RE::Actor*)> commanded{ids::Formation::GetCommandState};
    if (!cell || cell->IsInterior() || !cell->worldSpace || !other || other->worldSpace != cell->worldSpace ||
        !Link() || !Marker() || !actor.Get3D() || actor.IsInCombat() || actor.GetCurrentScene() || actor.IsSwimming() ||
        actor.DoGetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal || commanded(&actor) || revive::Downed(actor) ||
        companionteam::Holding(actor, companionteam::Role::Light) || companionteam::DriveState(actor) ||
        companionteam::InVehicle(actor)) return false;

    const auto here = leader.GetPosition();
    heading.Track(here.x, here.y, leader.data.angle.z);
    const auto [x, y] = heading.Target(Station(options.formation, rank++), Spacing(options.followDistance));
    RE::NiPoint3 point{x, y, here.z};
    if (!Ground(leader, *cell, point)) return false;

    // The private linked reference follows the formation. The actor's wait alias stays at its hold point.
    if (auto* marker = actor.GetLinkedRef(Link())) {
        if (marker->GetObjectReference() != Marker()) return false;
        const auto* parent = marker->GetParentCell();
        if (parent && parent->worldSpace == cell->worldSpace && !marker->IsDeleted() && !marker->IsDisabled()) {
            const auto delta = point - marker->GetPosition();
            if (delta.Dot(delta) > 16.0F * 16.0F) marker->SetLocationOnReference(point);
            return true;
        }
        Release(actor);
    }
    RE::NEW_REFR_DATA create;
    create.object = Marker();
    create.location = point;
    create.direction = {};
    create.world = cell->worldSpace;
    create.forcePersist = true;
    create.clearStillLoadingFlag = true;
    auto marker = RE::TESDataHandler::GetSingleton()->CreateReferenceAtLocation(create).get();
    if (!marker) return false;
    actor.SetLinkedRef(marker.get(), Link());
    if (actor.GetLinkedRef(Link()) == marker.get()) return true;
    marker->Disable();
    marker->SetDelete(true);
    return false;
}
}
