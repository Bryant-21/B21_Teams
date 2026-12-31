#include "pch.h"
#include "Parked.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "TeamRoster.h"
#include "UiText.h"

#include "fusionframework/CoSave.h"
#include <RE/B/BGSQuestObjective.h>
#include <algorithm>
#include <array>
#include <mutex>

namespace b21teams::parked {
namespace {
constexpr std::uint32_t kRecord = 'HOME';
constexpr std::size_t kMarkers = 64;
constexpr std::size_t kFirstHome = companionteam::kMaxSlots;
using Homes = std::array<std::uint32_t, kMarkers - kFirstHome>;
RE::TESQuest* tracker{};
RE::TESFaction* disallowed{};
std::mutex mutex;
Homes homes{};
// Only who was away when the player asked: someone dismissed later gets no marker until they ask again.
std::vector<std::uint32_t> finding;

void TrackHome(std::monostate, RE::Actor* who)
{
    // Tracked whether or not the player is looking for them: Fusion Map shows these members (api mapMembers).
    if (!who) return;
    std::lock_guard lock(mutex);
    const auto id = who->GetFormID();
    if (std::ranges::find(homes, id) != homes.end()) return;
    if (const auto free = std::ranges::find(homes, 0U); free != homes.end()) *free = id;
    else spdlog::warn("companion team: no free home marker for {:08X}", id);
}

bool Home(RE::Actor* who)
{
    // The last roster can still list a just-dismissed actor. SendHome clears the teammate bit before TrackHome.
    return who && !who->IsDead(true) && !who->IsDisabled() && !(who->niFlags.flags & (1U << 26)) &&
        !api::Owns(who) && !(disallowed && who->IsInFaction(disallowed)) && !companionteam::LeftPermanently(*who);
}

void Save(const F4SE::SerializationInterface* serial)
{
    std::lock_guard lock(mutex);
    if (homes != Homes{} && !serial->WriteRecord(kRecord, 1, homes.data(), sizeof(homes)))
        spdlog::error("companion team: home marker co-save write failed");
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kRecord) return false;
    Homes saved{};
    if (version != 1 || length != sizeof(saved) || serial->ReadRecordData(saved) != sizeof(saved)) {
        spdlog::warn("companion team: unreadable home marker co-save");
        return true;
    }
    for (auto& id : saved)
        if (id) id = serial->ResolveFormID(id).value_or(0);
    std::lock_guard lock(mutex);
    homes = saved;
    return true;
}

std::array<RE::Actor*, kMarkers> Away()
{
    std::array<RE::Actor*, kMarkers> away{};
    for (const auto& member : team::Members()) {
        if (member.role != companionteam::Role::Light) continue;
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        if (actor && !api::Owns(actor) && companionteam::Holding(*actor, member.role)) away[member.slot] = actor;
    }
    Homes snapshot;
    {
        std::lock_guard lock(mutex);
        snapshot = homes;
    }
    for (std::size_t i = 0; i < snapshot.size(); ++i) {
        if (!snapshot[i]) continue;
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(snapshot[i]);
        if (Home(actor)) away[i + kFirstHome] = actor;
        else {
            std::lock_guard lock(mutex);
            if (homes[i] == snapshot[i]) homes[i] = 0;
        }
    }
    return away;
}
}

void Install()
{
    // A save can precede the marker quest's asynchronous startup or its next alias update.
    fusionframework::cosave::Add({.save = Save, .load = Load, .revert = Clear});
}

void ApplyText()
{
    tracker = forms::LookupForm<RE::TESQuest>(0x000920, "B21_Teams.esp");
    disallowed = forms::LookupForm<RE::TESFaction>(0x075D56, "Fallout4.esm");
    if (!tracker) return;
    tracker->fullName = i18n::Text("Find team members");
    for (auto* objective : tracker->objectives)
        if (objective)
            objective->displayText = i18n::Format("Locate {}", std::format("<Alias=Parked{}>", objective->index - 1));
}

void Bind(RE::BSScript::IVirtualMachine* vm)
{
    vm->BindNativeMethod("B21:B21_Teams_Native", "TrackHome", TrackHome);
}

void Clear()
{
    std::lock_guard lock(mutex);
    homes = {};
    finding.clear();
}

bool Finding()
{
    std::lock_guard lock(mutex);
    return !finding.empty();
}

bool AnyToFind()
{
    return std::ranges::any_of(Away(), [](auto* actor) { return actor != nullptr; });
}

void ToggleFind()
{
    const auto away = Away();
    std::lock_guard lock(mutex);
    if (!finding.empty()) {
        finding.clear();
        return;
    }
    for (auto* actor : away)
        if (actor) finding.push_back(actor->GetFormID());
}

std::vector<std::uint32_t> SentHome()
{
    Homes snapshot;
    {
        std::lock_guard lock(mutex);
        snapshot = homes;
    }
    std::vector<std::uint32_t> found;
    for (const auto id : snapshot)
        if (id && Home(RE::TESForm::GetFormByID<RE::Actor>(id))) found.push_back(id);
    return found;
}

void Update()
{
    if (!tracker) return;
    auto wanted = Away();
    {
        std::lock_guard lock(mutex);
        std::erase_if(finding, [&](auto id) {
            return std::ranges::none_of(wanted, [id](auto* actor) { return actor && actor->GetFormID() == id; });
        });
        for (auto*& actor : wanted)
            if (actor && !std::ranges::contains(finding, actor->GetFormID())) actor = nullptr;
    }

    if (!(tracker->data.flags & static_cast<unsigned>(RE::QuestFlag::kEnabled))) {
        if (std::ranges::any_of(wanted, [](auto* actor) { return actor != nullptr; }))
            companionteam::Dispatch("StartParked");
        return;
    }
    for (const auto* objective : tracker->objectives) {
        if (!objective || !objective->index || objective->index > wanted.size()) continue;
        const int slot = objective->index - 1;
        const auto current = tracker->GetAliasedRef(slot).get();
        const bool displayed = objective->state == 1;
        if (!wanted[slot]) {
            if (current || displayed) companionteam::Dispatch("ClearParked", nullptr, nullptr, slot);
        } else if (!displayed || wanted[slot] != current.get()) {
            companionteam::Dispatch("ShowParked", wanted[slot], nullptr, slot);
        }
    }
}
}
