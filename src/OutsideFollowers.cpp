#include "pch.h"
#include "OutsideFollowers.h"
#include "CompanionTeam.h"
#include "OutsideFollowerRules.h"

#include <atomic>

namespace b21teams::outside {
namespace {
struct Known {
    std::uint32_t actor{};
    RE::TESNPC* base{};
    RE::TESFaction* hired{};
    RE::TESGlobal* waits{};
    // Their script is bound, which only shows once a game runs.
    std::atomic_bool confirmed{};
};
std::array<Known, kFollowers.size()> known;

bool Named(const RE::TESForm* form, const char* name)
{
    const char* actual = form ? form->GetFormEditorID() : nullptr;
    return actual && _stricmp(actual, name) == 0;
}

int Index(const RE::Actor& actor)
{
    for (std::size_t i = 0; i < known.size(); ++i) {
        const auto& entry = known[i];
        if (entry.actor && entry.actor == actor.GetFormID() && actor.GetNPC() == entry.base && actor.IsInFaction(entry.hired))
            return static_cast<int>(i);
    }
    return -1;
}

const Known* Find(const RE::Actor& actor)
{
    const int index = Index(actor);
    return index >= 0 && known[index].confirmed ? &known[index] : nullptr;
}
}

void Install()
{
    for (std::size_t i = 0; i < known.size(); ++i) {
        const auto& follower = kFollowers[i];
        auto& entry = known[i];
        const auto actor = forms::LookupFormID(follower.actor, follower.plugin);
        if (!actor) continue;
        entry.base = forms::LookupForm<RE::TESNPC>(follower.base, follower.plugin);
        entry.hired = forms::LookupForm<RE::TESFaction>(follower.hired, follower.plugin);
        entry.waits = forms::LookupForm<RE::TESGlobal>(follower.waits, follower.plugin);
        const auto* quest = forms::LookupForm<RE::TESQuest>(follower.quest, follower.plugin);
        const bool fits = entry.base && entry.hired && Named(entry.waits, follower.waitsName) && Named(quest, follower.questName);
        if (fits) entry.actor = actor;
        spdlog::info("companion team: {} {}", follower.plugin,
            fits ? "is known, its follower takes orders" : "is another version, its follower keeps to its own orders");
    }
}

std::vector<RE::Actor*> Hired()
{
    std::vector<RE::Actor*> hired;
    for (std::size_t i = 0; i < known.size(); ++i) {
        auto& entry = known[i];
        auto* actor = entry.actor ? RE::TESForm::GetFormByID<RE::Actor>(entry.actor) : nullptr;
        if (!actor || Index(*actor) < 0) continue;
        if (!entry.confirmed) entry.confirmed = static_cast<bool>(companionteam::BoundScript(*actor, kFollowers[i].script));
        if (entry.confirmed) hired.push_back(actor);
    }
    return hired;
}

bool Runs(const RE::Actor& actor) { return Find(actor) != nullptr; }

bool Waiting(const RE::Actor& actor)
{
    const auto* entry = Find(actor);
    return entry && entry->waits->value == 1.0F;
}

void Bind(RE::BSScript::IVirtualMachine* vm)
{
    constexpr auto kScript = "B21:B21_Teams_Native";
    vm->BindNativeMethod(kScript, "OutsideWaits", +[](std::monostate, RE::Actor* actor) -> RE::TESGlobal* {
        const auto* entry = actor ? Find(*actor) : nullptr;
        return entry ? entry->waits : nullptr;
    });
    // Not the quest itself: the VM refuses a native's return of a quest with scripts of its own ("Mismatched types").
    vm->BindNativeMethod(kScript, "OutsideQuestID", +[](std::monostate, RE::Actor* actor) -> std::int32_t {
        const int index = actor ? Index(*actor) : -1;
        return index >= 0 ? static_cast<std::int32_t>(kFollowers[index].quest) : 0;
    });
    vm->BindNativeMethod(kScript, "OutsidePlugin", +[](std::monostate, RE::Actor* actor) -> RE::BSFixedString {
        const int index = actor ? Index(*actor) : -1;
        return index >= 0 ? kFollowers[index].plugin : "";
    });
    vm->BindNativeMethod(kScript, "OutsideDismissStage", +[](std::monostate, RE::Actor* actor) -> std::int32_t {
        const int index = actor ? Index(*actor) : -1;
        return index >= 0 ? kFollowers[index].dismissStage : -1;
    });
}
}
