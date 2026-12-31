#include "pch.h"
#include "CombatOrders.h"
#include "Api.h"
#include "CombatOrderRules.h"
#include "TeamRoster.h"

namespace b21teams::combatorders {
namespace {
std::vector<RE::TESObjectREFR*> NearbyCombatants(std::monostate)
{
    std::vector<RE::TESObjectREFR*> actors;
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* world = RE::TES::GetSingleton();
    if (!world || !player || !player->GetParentCell()) return actors;
    actors.push_back(player);
    constexpr float radius = 4000.0F;
    world->ForEachReferenceInRange(player, radius, [&](RE::TESObjectREFR* ref) {
        auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
        if (actor && actor != player && actor->IsInCombat() && !actor->IsDead(true) && !actor->IsDisabled())
            actors.push_back(actor);
        return RE::BSContainer::ForEachResult::kContinue;
    });
    // A vendor fleeing a companion may not have entered combat.
    for (std::size_t i = 0, count = actors.size(); i < count; ++i) {
        const auto target = actors[i]->As<RE::Actor>()->currentCombatTarget.get();
        if (target && target->GetPosition().GetSquaredDistance(player->GetPosition()) <= radius * radius &&
            std::ranges::find(actors, target.get()) == actors.end()) actors.push_back(target.get());
    }
    return actors;
}

bool Vendor(RE::Actor& actor)
{
    if (actor.vendorFaction) return true;
    // The vendor cache can be empty outside business hours.
    const auto* npc = actor.GetNPC();
    return npc && std::ranges::any_of(npc->factions, [&](const RE::FACTION_RANK& entry) {
        return entry.faction && (entry.faction->data.flags & 0x4000) && actor.IsInFaction(entry.faction);
    });
}

std::int32_t CombatSide(std::monostate, RE::Actor* actor, std::int32_t toPlayer, std::int32_t fromPlayer, bool teammate)
{
    static auto* brawl = forms::LookupForm<RE::TESFaction>(0x0AC06B, "Fallout4.esm");
    static auto* playerFaction = forms::LookupForm<RE::TESFaction>(0x01C21C, "Fallout4.esm");
    static auto* workshop = forms::LookupForm<RE::TESFaction>(0x0337F3, "Fallout4.esm");
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* cell = player ? player->GetParentCell() : nullptr;
    const auto* other = actor ? actor->GetParentCell() : nullptr;
    if (!cell || !other || !brawl || !playerFaction || !workshop || actor->GetCurrentScene() ||
        actor->IsInFaction(brawl) || actor->IsDisabled() || actor->IsDead(true) || actor->GetGhost() ||
        (cell->IsInterior() ? other != cell : other->IsInterior() || other->worldSpace != cell->worldSpace))
        return std::to_underlying(Side::Excluded);
    if (actor == player) return std::to_underlying(Side::Team);
    const auto members = team::Members();
    const auto found = std::ranges::find(members, actor->GetFormID(), &team::Member::formID);
    const auto role = found == members.end() ? std::nullopt : std::optional{found->role};
    return std::to_underlying(Classify({role, teammate, actor->IsInFaction(playerFaction),
        actor->IsInFaction(workshop) || Vendor(*actor), api::Owns(actor), toPlayer, fromPlayer}));
}
}

void Bind(RE::BSScript::IVirtualMachine* vm)
{
    constexpr auto script = "B21:B21_Teams_Native";
    vm->BindNativeMethod(script, "NearbyCombatants", NearbyCombatants, false);
    vm->BindNativeMethod(script, "CombatSide", CombatSide, false);
}
}
