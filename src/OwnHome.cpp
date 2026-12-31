#include "pch.h"
#include "OwnHome.h"
#include "CompanionTeam.h"
#include "OwnHomeRules.h"
#include "UiText.h"

#include "fusionframework/CoSave.h"

#include <cstddef>
#include <format>
#include <map>
#include <mutex>
#include <utility>

namespace b21teams::ownhome {
namespace {
using Value = Scaleform::GFx::Value;
using Params = Scaleform::GFx::FunctionHandler::Params;
constexpr std::uint32_t kRecord = 'OWNH';

// Workshop_CaravanMenu keeps the request it was opened with; same offsets on OG, NG and AE.
struct Picker {
    std::byte menu[0xF8];
    RE::ObjectRefHandle actor;  // 0F8
    RE::BGSKeyword* action;     // 100
    std::byte pad108[0x10];
    RE::BGSLocation* current;   // 118, the settlement they live in
};
static_assert(offsetof(Picker, action) == 0x100 && offsetof(Picker, current) == 0x118);
// What its movie calls: populateCaravanList(rows) returns the row to select, onLocationConfirm(formID).
constexpr std::uintptr_t kPopulate = 0, kConfirm = 1;

REL::Relocation<void (*)(RE::IMenu*, const Params&)> original;
RE::TESFormID offered{};  // main thread only

std::mutex mutex;
std::map<RE::TESFormID, RE::TESFormID> seen;  // actor -> home

RE::BGSLocation* KnownHome(const RE::TESNPC& npc)
{
    // Danse can't go back to the Prydwen once the Brotherhood has cast him out: his own packages take him to the bunker.
    static const auto danse = forms::LookupFormID(0x027683, "Fallout4.esm");
    static const auto* exile = forms::LookupForm<RE::TESQuest>(0x01E5E7, "Fallout4.esm");
    if (npc.GetFormID() == danse && exile && exile->currentStage >= 10)
        return forms::LookupForm<RE::BGSLocation>(0x0D10A8, "Fallout4.esm");
    for (const auto& [companion, home] : kKnown)
        if (forms::LookupFormID(companion.id, companion.plugin) == npc.GetFormID())
            return forms::LookupForm<RE::BGSLocation>(home.id, home.plugin);
    return nullptr;
}

RE::BGSLocation* Home(RE::Actor& actor)
{
    auto script = companionteam::BoundScript(actor, "CompanionActorScript");
    if (!script) script = companionteam::BoundScript(actor, "DogmeatActorScript");
    const auto* value = script ? companionteam::ScriptVariable(*script, "::HomeLocation_var") : nullptr;
    auto* current = value && value->is<RE::BSScript::Object>() ? RE::BSScript::UnpackVariable<RE::BGSLocation>(*value) : nullptr;
    if (!current) return nullptr;
    static const auto* settlement = forms::LookupForm<RE::BGSKeyword>(0x083C9A, "Fallout4.esm");  // LocTypeWorkshopSettlement
    const bool settled = settlement && current->HasKeyword(settlement);
    const auto* npc = actor.GetNPC();
    std::lock_guard lock(mutex);
    if (!settled) seen[actor.GetFormID()] = current->GetFormID();
    const auto before = seen.find(actor.GetFormID());
    return Original(current, settled, npc ? KnownHome(*npc) : nullptr,
        before != seen.end() ? RE::TESForm::GetFormByID<RE::BGSLocation>(before->second) : nullptr);
}

RE::NiPointer<RE::Actor> Sent(const Picker& picker)
{
    const auto reference = picker.actor.get();
    return RE::NiPointer<RE::Actor>{reference ? reference->As<RE::Actor>() : nullptr};
}

void Offer(const Picker& picker, const Params& params)
{
    offered = 0;
    static const auto* settler = forms::LookupForm<RE::BGSKeyword>(0x12DDD1, "Fallout4.esm");    // WorkshopAssignHome
    static const auto* permanent = forms::LookupForm<RE::BGSKeyword>(0x14FC3B, "Fallout4.esm");  // ...PermanentActor
    const auto actor = Sent(picker);
    if (!actor || !picker.action || (picker.action != settler && picker.action != permanent) || !params.movie ||
        !params.retVal || params.argCount != 1 || !params.args[0].IsArray()) return;
    const auto* home = Home(*actor);
    if (!home) return;
    auto& rows = params.args[0];
    const auto count = rows.GetArraySize();
    for (std::uint32_t i = 0; i < count; ++i) {
        Value row, id;
        if (rows.GetElement(i, &row) && row.GetMember("formID", &id) && id.GetUInt() == home->GetFormID()) return;
    }
    Value row;
    params.movie->CreateObject(&row);
    if (!row.IsObject()) return;
    const auto text = std::format("{} ({})", i18n::Text("Their own home"), home->GetFullName());
    row.SetMember("text", Value{text.c_str()});
    row.SetMember("disabled", Value{false});
    row.SetMember("formID", Value{home->GetFormID()});
    if (!rows.PushBack(row)) return;
    for (auto i = count; i > 0; --i) {
        Value above;
        rows.GetElement(i - 1, &above);
        rows.SetElement(i, above);
    }
    rows.SetElement(0, row);
    *params.retVal = picker.current ? params.retVal->GetInt() + 1 : 0;
    offered = home->GetFormID();
}

void Call(RE::IMenu* menu, const Params& params)
{
    auto& picker = *reinterpret_cast<Picker*>(menu);
    const auto method = reinterpret_cast<std::uintptr_t>(params.userData) & 0xFFFFFFFF;
    if (method != kConfirm || !offered || params.argCount != 1 || params.args[0].GetUInt() != offered) {
        original(menu, params);
        if (method == kPopulate) Offer(picker, params);
        return;
    }
    // The waiting script still gets the place. The settler script must not take the pick for an assignment, which a home
    // that is also a settlement would be, so it is told an order it does not know.
    static auto* unknown = forms::LookupForm<RE::BGSKeyword>(0x000802, "B21_Teams.esp");
    const auto actor = Sent(picker);
    const auto action = std::exchange(picker.action, unknown);
    original(menu, params);
    picker.action = action;
    if (actor) {
        spdlog::info("companion team: {:08X} goes to their own home {:08X}", actor->GetFormID(), offered);
        companionteam::Dispatch("GoOwnHome", actor.get());
    }
}

void Save(const F4SE::SerializationInterface* serial)
{
    std::lock_guard lock(mutex);
    if (seen.empty()) return;
    std::vector<RE::TESFormID> ids;
    for (const auto& [actor, home] : seen) ids.insert(ids.end(), {actor, home});
    if (!serial->WriteRecord(kRecord, 1, ids.data(), static_cast<std::uint32_t>(ids.size() * sizeof(ids[0]))))
        spdlog::error("companion team: own home co-save write failed");
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kRecord) return false;
    std::vector<RE::TESFormID> ids(length / sizeof(RE::TESFormID));
    if (version != 1 || length % (2 * sizeof(RE::TESFormID)) || serial->ReadRecordData(ids.data(), length) != length) {
        spdlog::warn("companion team: unreadable own home co-save");
        return true;
    }
    std::lock_guard lock(mutex);
    for (std::size_t i = 0; i < ids.size(); i += 2) {
        const auto actor = serial->ResolveFormID(ids[i]).value_or(0), home = serial->ResolveFormID(ids[i + 1]).value_or(0);
        if (actor && home) seen[actor] = home;
    }
    return true;
}

void Revert()
{
    std::lock_guard lock(mutex);
    seen.clear();
}
}

void Install()
{
    REL::Relocation<std::uintptr_t> table{RE::VTABLE::Workshop_CaravanMenu[0]};
    original = table.write_vfunc(0x01, &Call);
}

void InstallCoSave() { fusionframework::cosave::Add({.save = Save, .load = Load, .revert = Revert}); }

void Bind(RE::BSScript::IVirtualMachine* vm)
{
    vm->BindNativeMethod("B21:B21_Teams_Native", "OwnHome",
        +[](std::monostate, RE::Actor* who) -> RE::BGSLocation* { return who ? Home(*who) : nullptr; });
}
}
