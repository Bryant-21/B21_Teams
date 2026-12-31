#include "pch.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "Parked.h"
#include "PerkShare.h"
#include "StatusHUDCompanions.h"
#include "TeamRoster.h"

#include "fusionframework/Api.h"

#include <algorithm>
#include <atomic>

namespace b21teams::api {
namespace {
std::atomic<const B21Teams_Hooks*> registered{};

// A hooks table registered by an older caller may end before a field.
#define B21TEAMS_HOOK(field)     ([] { const auto* hooks = registered.load(); return FUSIONFRAMEWORK_API_HAS(hooks, field) ? hooks->field : nullptr; }())

std::uint32_t CopyMembers(B21Teams_Member* out, std::uint32_t capacity)
{
    const auto members = team::Members();
    for (std::uint32_t i = 0; out && i < capacity && i < members.size(); ++i) {
        const auto& member = members[i];
        out[i] = {member.formID, member.tags, static_cast<std::int32_t>(member.role), member.slot};
    }
    return static_cast<std::uint32_t>(members.size());
}

std::uint32_t CopyMapMembers(B21Teams_MapMember* out, std::uint32_t capacity)
{
    std::vector<B21Teams_MapMember> found;
    for (const auto& member : team::Members()) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        const bool waiting = actor && companionteam::Holding(*actor, member.role);
        found.push_back({member.formID, static_cast<std::int32_t>(member.role), waiting ? B21Teams_Waiting : B21Teams_Following});
    }
    for (const auto id : parked::SentHome())
        if (std::ranges::none_of(found, [id](const auto& member) { return member.formID == id; }))
            found.push_back({id, B21Teams_Light, B21Teams_Home});
    for (std::uint32_t i = 0; out && i < capacity && i < found.size(); ++i) out[i] = found[i];
    return static_cast<std::uint32_t>(found.size());
}

const B21Teams_Api table{
    sizeof(B21Teams_Api),
    [] { return companionteam::Enabled(); },
    [](std::uint32_t formID) { return team::IsMember(formID); },
    [] { return team::HasMembers(); },
    CopyMembers,
    [] { companionteam::ExpectArrival(); },
    [] { companionteam::CancelArrival(); },
    [](const B21Teams_Hooks* hooks) {
        registered = hooks;
        spdlog::info("companion team: hooks registered (size {})", hooks ? hooks->size : 0);
    },
    perkshare::LentRanks,
    [](const B21Teams_Guest* guest) {
        if (guest && FUSIONFRAMEWORK_API_HAS(guest, rgba)) statushud::companions::SetGuest(guest->id, guest->name ? guest->name : "", guest->health, guest->rgba);
    },
    [](std::uint32_t id) { statushud::companions::RemoveGuest(id); },
    CopyMapMembers,
    statushud::companions::Portrait,
};
}

void Publish()
{
    fusionframework::api::Publish(kB21TeamsApi, &table);
}

std::uint32_t Tags(RE::Actor* actor)
{
    const auto tags = B21TEAMS_HOOK(tags);
    return tags && actor ? tags(actor) : 0;
}

bool Owns(RE::Actor* actor)
{
    const auto owns = B21TEAMS_HOOK(owns);
    return owns && actor && owns(actor);
}

void Release(RE::Actor* actor)
{
    if (const auto release = B21TEAMS_HOOK(release); release && actor) release(actor);
}

void Order(RE::Actor* actor, std::int32_t kind, RE::TESObjectREFR* target)
{
    if (const auto order = B21TEAMS_HOOK(order); order && actor) order(actor, kind, target);
}

bool HudRow(std::uint32_t formID, B21Teams_HudRow& out)
{
    const auto hudRow = B21TEAMS_HOOK(hudRow);
    if (!hudRow) return false;
    out = {};
    hudRow(formID, &out);
    out.subtitle[sizeof(out.subtitle) - 1] = '\0';
    return true;
}
}
