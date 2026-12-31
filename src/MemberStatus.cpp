#include "pch.h"
#include "MemberStatus.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "PerkShare.h"
#include "Tweaks.h"
#include "UiText.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace b21teams::memberstatus {
namespace {
std::string Tier(float current)
{
    const auto matches = [current](std::uint32_t id) {
        const auto* threshold = forms::LookupForm<RE::TESGlobal>(id, "Fallout4.esm");
        return threshold && current == threshold->value;
    };
    if (matches(0x04B1C4)) return i18n::Text("Infatuation");
    if (matches(0x04B1C5)) return i18n::Text("Admiration");
    if (matches(0x04B1C6)) return i18n::Text("Neutral");
    if (matches(0x04B1C7)) return i18n::Text("Disdain");
    if (matches(0x04B1C8)) return i18n::Text("Hatred");
    if (matches(0x0F75E1)) return i18n::Text("Friend");
    if (matches(0x0F75E2)) return i18n::Text("Confidant");
    return {};
}

std::string Affinity(RE::Actor& actor)
{
    using namespace RE::BSScript;
    static auto* affinity = forms::LookupForm<RE::ActorValueInfo>(0x0A1B80, "Fallout4.esm");
    static auto* threshold = forms::LookupForm<RE::ActorValueInfo>(0x0A1B81, "Fallout4.esm");
    const auto script = companionteam::BoundScript(actor, "CompanionActorScript");
    const auto* start = script && script->IsInitialized() ? script->GetProperty("StartingThreshold") : nullptr;
    if (!affinity || !start || !start->is<Object>() || !get<Object>(*start)) return i18n::Text("Not tracked");
    // CompanionActorScript gates threshold changes behind scenes and a margin around each boundary.
    const auto tier = threshold ? Tier(actor.GetActorValue(*threshold)) : std::string{};
    const auto score = std::format("{:.0f}", actor.GetActorValue(*affinity));
    return tier.empty() ? score : std::format("{} ({})", tier, score);
}
}

Lines Snapshot(RE::Actor& actor)
{
    const auto* values = RE::ActorValue::GetSingleton();
    if (!values) return {};
    const auto stat = [&actor](const RE::ActorValueInfo* av) {
        return av ? std::format("{:.0f}", actor.GetActorValue(*av)) : "-";
    };
    const auto pool = [&actor](const RE::ActorValueInfo* av) -> std::string {
        if (!av) return "-";
        const auto current = actor.GetActorValue(*av);
        const auto maximum = current - actor.GetModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, *av);
        return std::format("{:.0f} / {:.0f}", std::ceil(std::max(0.0F, current)), std::ceil(maximum));
    };
    static auto* bonus = forms::LookupForm<RE::ActorValueInfo>(0x00081D, "B21_Teams.esp");
    auto weight = std::format("{:.1f} / {}", actor.GetWeightInContainer(), stat(values->carryWeight));
    if (bonus && actor.GetActorValue(*bonus) > 0) weight += std::format(" (+{})", stat(bonus));

    B21Teams_HudRow extras{};
    api::HudRow(actor.GetFormID(), extras);
    Lines lines{
        {i18n::Text("Level"), std::to_string(extras.level > 0 ? extras.level : actor.GetLevel())},
        {i18n::Text("Affinity"), Affinity(actor)},
        {i18n::Text("Health"), pool(values->health)},
        {i18n::Text("Action points"), pool(values->actionPoints)},
        {i18n::Text("Carry weight"), std::move(weight)},
        {i18n::Text("Damage resistance"), stat(values->damageResistance)},
        {i18n::Text("Energy resistance"), stat(values->energyResistance)},
        {i18n::Text("Radiation resistance"), stat(values->radExposureResistance)},
        {i18n::Text("SPECIAL"), i18n::Format("S {}   P {}   E {}   C {}   I {}   A {}   L {}", stat(values->strength), stat(values->perception),
            stat(values->endurance), stat(values->charisma), stat(values->intelligence), stat(values->agility), stat(values->luck))},
    };
    if (const auto kills = tweaks::Kills(actor.GetFormID())) lines.emplace_back(i18n::Text("Kills"), std::to_string(*kills));
    if (auto lent = perkshare::Subtitle(actor.GetFormID()); !lent.empty()) lines.emplace_back(i18n::Text("Shared perks"), std::move(lent));
    if (extras.subtitle[0]) lines.emplace_back(i18n::Text("Shared card"), extras.subtitle);
    return lines;
}
}
