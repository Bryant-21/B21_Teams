#include "pch.h"
#include "CompanionSwapGuard.h"
#include "Affinity.h"
#include "CompanionTeamRules.h"
#include "CompanionTeam.h"
#include "TeamRoster.h"
#include "GameIDs.h"

#include "fusionframework/Hooks.h"

#include <array>
#include <atomic>
#include <chrono>
#include <format>
#include <mutex>

namespace b21teams::companionswap {
namespace {
using VM = RE::BSScript::IVirtualMachine;
using MenuEx = bool (*)(VM*, std::uint32_t, RE::TESObjectREFR*, RE::BGSKeyword*, RE::BGSMessage*, RE::BGSLocation*,
    RE::BGSListForm*, RE::BGSListForm*, bool, bool, bool, bool, bool);
using Show = bool (*)(VM*, std::uint32_t, RE::BGSMessage*, float, float, float, float, float, float, float, float, float);
MenuEx originalMenu{};
Show originalShow{};
std::array<const RE::BGSMessage*, 3> dismissMessages{};
RE::TESQuest* followers{};

// Every vanilla companion pickup scene whose goodbye phases test CA_InterjectionDistance.
constexpr std::array<std::pair<RE::TESFormID, std::string_view>, 14> kPickupScenes{{{0x0F2540, "Fallout4.esm"},
    {0x0F9D09, "Fallout4.esm"}, {0x0FD101, "Fallout4.esm"}, {0x127037, "Fallout4.esm"}, {0x162EFD, "Fallout4.esm"},
    {0x10FDEF, "Fallout4.esm"}, {0x14DD43, "Fallout4.esm"}, {0x121548, "Fallout4.esm"}, {0x10BD59, "Fallout4.esm"},
    {0x0F78BF, "Fallout4.esm"}, {0x11CE28, "Fallout4.esm"}, {0x12CE85, "Fallout4.esm"}, {0x01550F, "DLCCoast.esm"},
    {0x03F889, "DLCNukaWorld.esm"}}};
std::vector<RE::TESFormID> pickupScenes;
RE::TESGlobal* interjection{};
float interjectionOriginal{};
std::mutex sceneMutex;
RE::TESFormID quietScene{};
float quietRestore{};

bool Same(const RE::BSFixedString& text, std::string_view expected)
{
    const std::string_view value{text.c_str()};
    return value.size() == expected.size() && _strnicmp(value.data(), expected.data(), value.size()) == 0;
}

// CommonLib's UnpackVariable reports an error for an unloaded handle; a stack read must stay silent instead.
RE::Actor* ActorIn(VM& vm, const RE::BSScript::Variable& value)
{
    if (!value.is<RE::BSScript::Object>()) return nullptr;
    const auto object = RE::BSScript::get<RE::BSScript::Object>(value);
    if (!object) return nullptr;
    const auto& handles = vm.GetObjectHandlePolicy();
    const auto handle = object->GetHandle();
    if (!handles.IsHandleLoaded(handle)) return nullptr;
    return static_cast<RE::Actor*>(handles.GetObjectForHandle(RE::BSScript::GetVMTypeID<RE::Actor>(), handle));
}

RE::Actor* Argument(VM& vm, const RE::BSScript::StackFrame& frame, std::string_view name)
{
    const auto& function = frame.owningFunction;
    const auto page = frame.GetPageForFrame();
    for (std::uint32_t index = 0; index < function->GetParamCount() && index < frame.size; ++index) {
        RE::BSFixedString parameter;
        RE::BSScript::TypeInfo type;
        function->GetParam(index, parameter, type);
        if (Same(parameter, name)) return ActorIn(vm, frame.GetStackFrameVariable(index, page));
    }
    return nullptr;
}

std::uint32_t AliasedID(RE::TESQuest* quest, std::uint32_t alias)
{
    RE::ObjectRefHandle handle;
    if (quest) handle = quest->GetAliasedRef(alias);
    const auto reference = handle.get();
    return reference ? reference->GetFormID() : 0;
}

// DismissDogmeatCompanion has no actor parameter; it dismisses whoever holds Followers alias 5.
std::uint32_t DogmeatID() { return AliasedID(followers, 5); }

struct Reading {
    bool readable{};
    companionteam::SwapContext context;
};

Reading Read(VM* vm, std::uint32_t stackID)
{
    Reading reading;
    RE::BSTSmartPointer<RE::BSScript::Stack> stack;
    if (!vm || !static_cast<RE::BSScript::Internal::VirtualMachine*>(vm)->GetStackByID(stackID, stack) || !stack)
        return reading;
    reading.readable = true;
    auto& context = reading.context;
    bool dismissal{};
    for (auto* frame = stack->top; frame; frame = frame->previousFrame) {
        const auto& function = frame->owningFunction;
        if (!function || !Same(function->GetObjectTypeName(), "FollowersScript")) continue;
        const auto& name = function->GetName();
        if (!dismissal && Same(name, "DismissCompanion")) {
            dismissal = true;
            const auto* actor = Argument(*vm, *frame, "CompanionToDismiss");
            context.dismissedActor = actor ? actor->GetFormID() : 0;
        } else if (!dismissal && Same(name, "DismissDogmeatCompanion")) {
            dismissal = true;
            context.dismissed = companionteam::Dismissed::Dogmeat;
            context.dismissedActor = DogmeatID();
        } else if (Same(name, "SetCompanion") || Same(name, "SetDogmeatCompanion")) {
            context.insideSetCall = true;
            context.dogmeatCall = Same(name, "SetDogmeatCompanion");
            const auto* actor = Argument(*vm, *frame, context.dogmeatCall ? "DogmeatRef" : "ActorToMakeCompanion");
            context.newcomer = actor ? actor->GetFormID() : 0;
            break;
        }
    }
    return reading;
}

void Log(std::string_view native, const Reading& reading)
{
    static std::atomic_bool warned{};
    if (!reading.readable) {
        if (!warned.exchange(true)) spdlog::warn("companion swap guard: {}: Papyrus stack unreadable; vanilla runs", native);
        return;
    }
    const auto& context = reading.context;
    if (!context.insideSetCall && !context.dismissedActor) return;
    spdlog::info("companion swap guard: {}: set={} dogmeatCall={} newcomer={:08X} dismissed={} {:08X}", native,
        context.insideSetCall, context.dogmeatCall, context.newcomer,
        context.dismissed == companionteam::Dismissed::Dogmeat ? "dogmeat" : "companion", context.dismissedActor);
}

// A latent native that returns true has only "started"; the dismissing script resumes when it gets its value.
void Complete(VM* vm, std::uint32_t stack, bool message)
{
    F4SE::GetTaskInterface()->AddTask([vm, stack, message] {
        if (!vm->IsWaitingOnLatent(stack)) {
            spdlog::warn("companion swap guard: stack {} no longer waits on the suppressed call; nothing to complete",
                stack);
            return;
        }
        RE::BSScript::Variable value;
        if (message) RE::BSScript::PackVariable(value, std::int32_t{0});
        vm->ReturnFromLatent(stack, value);
    });
}

// One dismissal reaches both the picker and the message; tell the player once.
void TeamFull(std::uint32_t actor)
{
    static std::mutex mutex;
    static std::uint32_t last{};
    static std::chrono::steady_clock::time_point until{};
    const auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard lock(mutex);
        if (actor == last && now < until) return;
        last = actor;
        until = now + std::chrono::seconds(10);
    }
    companionteam::Notice("$B21_Teams_FullLeaves", actor);
}

// True when the guard has taken the call over: vanilla's picker or message must not run.
bool Suppress(VM* vm, std::uint32_t stack, std::string_view native, bool message)
{
    auto reading = Read(vm, stack);
    Log(native, reading);
    auto& context = reading.context;
    if (!reading.readable || !context.dismissedActor) return false;
    if (context.insideSetCall && F4SE::GetTaskInterface()) {
        context.enabled = companionteam::GuardEnabled();
        context.slots = companionteam::Slots();
        context.fills = team::LightFills();
    }
    // A real dismissal supersedes an earlier swap whose event never arrived.
    const auto pending = companionteam::PendingFor(context);
    companionteam::RecordPending(context.dismissedActor, pending);
    if (pending == companionteam::Pending::None) {
        if (companionteam::DecideSwap(context) == companionteam::Swap::TeamFull) TeamFull(context.dismissedActor);
        return false;
    }
    spdlog::info("companion swap guard: {}: suppressed for {:08X}, pending {}", native, context.dismissedActor,
        std::to_underlying(pending));
    Complete(vm, stack, message);
    return true;
}

bool OpenMenuEx(VM* vm, std::uint32_t stack, RE::TESObjectREFR* self, RE::BGSKeyword* action, RE::BGSMessage* confirm,
    RE::BGSLocation* highlight, RE::BGSListForm* include, RE::BGSListForm* exclude, bool zeroPopulation,
    bool ownedOnly, bool noHeader, bool vassals, bool reserved)
{
    if (Suppress(vm, stack, "settlement picker", false)) return true;
    return originalMenu(vm, stack, self, action, confirm, highlight, include, exclude, zeroPopulation, ownedOnly,
        noHeader, vassals, reserved);
}

bool ShowMessage(VM* vm, std::uint32_t stack, RE::BGSMessage* self, float a1, float a2, float a3, float a4,
    float a5, float a6, float a7, float a8, float a9)
{
    if (self && std::ranges::find(dismissMessages, self) != dismissMessages.end() &&
        Suppress(vm, stack, "dismiss message", true)) return true;
    auto* shown = affinity::Shown(vm, stack, self);
    if (self && !shown) {
        Complete(vm, stack, true);
        return true;
    }
    return originalShow(vm, stack, shown, a1, a2, a3, a4, a5, a6, a7, a8, a9);
}

// Pickup scenes play before SetCompanion, so neither hook above sees them. Their goodbye phases (old lead in alias 1,
// Dogmeat in alias 2) start only within CA_InterjectionDistance, so the scene runs with that distance out of reach.
class PickupScenes : public RE::BSTEventSink<RE::TESSceneEvent> {
    RE::BSEventNotifyControl ProcessEvent(const RE::TESSceneEvent& event, RE::BSTEventSource<RE::TESSceneEvent>*) override
    {
        if (!interjection || std::ranges::find(pickupScenes, event.sceneFormID) == pickupScenes.end())
            return RE::BSEventNotifyControl::kContinue;
        std::lock_guard lock(sceneMutex);
        if (event.eventType == RE::TESSceneEvent::EventType::kEnd) {
            if (quietScene == event.sceneFormID) {
                interjection->value = quietRestore;
                quietScene = 0;
            }
            return RE::BSEventNotifyControl::kContinue;
        }
        if (quietScene) return RE::BSEventNotifyControl::kContinue;
        const auto* scene = RE::TESForm::GetFormByID<RE::BGSScene>(event.sceneFormID);
        const companionteam::PickupFacts facts{companionteam::GuardEnabled(), AliasedID(scene ? scene->parentQuest : nullptr, 0),
            AliasedID(followers, 0), DogmeatID(), team::LightFills(), companionteam::Slots()};
        if (!companionteam::QuietPickup(facts)) return RE::BSEventNotifyControl::kContinue;
        quietScene = event.sceneFormID;
        quietRestore = interjection->value;
        interjection->value = companionteam::kQuietInterjection;
        spdlog::info("companion swap guard: pickup scene {:08X} for {:08X} runs without goodbyes (lead {:08X}, dogmeat {:08X})",
            event.sceneFormID, facts.recruit, facts.lead, facts.dogmeat);
        return RE::BSEventNotifyControl::kContinue;
    }
} pickupWatch;

template <class F>
bool Hook(REL::VariantID id, F detour, F& original, std::string_view name)
{
    return fusionframework::hooks::Install(
        {id, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(&original)},
        std::format("companion swap guard {}", name));
}
}

void Install()
{
    if (originalMenu || originalShow) return;
    followers = forms::LookupForm<RE::TESQuest>(0x0289E4, "Fallout4.esm");
    dismissMessages = {forms::LookupForm<RE::BGSMessage>(0x078592, "Fallout4.esm"),
        forms::LookupForm<RE::BGSMessage>(0x1643D2, "Fallout4.esm"),
        forms::LookupForm<RE::BGSMessage>(0x2486EB, "Fallout4.esm")};
    for (const auto& [id, plugin] : kPickupScenes)
        if (const auto scene = forms::LookupFormID(id, plugin)) pickupScenes.push_back(scene);
    interjection = forms::LookupForm<RE::TESGlobal>(0x16650C, "Fallout4.esm");
    // Read before any save loads, so this is the plugins' value.
    if (interjection) interjectionOriginal = interjection->value;
    if (auto* scenes = RE::TESSceneEvent::GetEventSource(); scenes && interjection) scenes->RegisterSink(&pickupWatch);
    const bool menu = Hook(ids::CompanionSwap::OpenWorkshopSettlementMenuEx, &OpenMenuEx, originalMenu, "settlement picker");
    const bool show = Hook(ids::CompanionSwap::MessageShow, &ShowMessage, originalShow, "Message.Show");
    spdlog::info("companion swap guard: active (picker hook {}, message hook {}, {} pickup scenes)", menu, show,
        pickupScenes.size());
}

void OnGameLoaded()
{
    if (!interjection) return;
    std::lock_guard lock(sceneMutex);
    quietScene = 0;
    const auto saved = interjection->value;
    interjection->value = companionteam::InterjectionAfterLoad(saved, interjectionOriginal);
    if (interjection->value != saved)
        spdlog::info("companion swap guard: the save was made during a quiet pickup scene; interjection distance back to {}",
            interjection->value);
}
}
