#include "pch.h"
#include "Affinity.h"
#include "TeamOptions.h"
#include "TeamRoster.h"

#include <array>
#include <map>
#include <mutex>

namespace b21teams::affinity {
namespace {
using namespace RE::BSScript;
using Native = NF_util::NativeFunctionBase;
using Dispatch = bool (*)(const Native*, Variable&, Internal::VirtualMachine&, std::uint32_t, Variable&, const StackFrame&);
using Record = std::array<std::uint32_t, 2>;
constexpr std::uint32_t kRecord = 'AFFN';
constexpr std::size_t kMarshallAndDispatch = 0x16;
std::mutex mutex;
std::map<std::uint32_t, Mode> chosen;
Dispatch original{};
// A copy of Actor.IsDead's vtable; [0] is the RTTI locator MSVC keeps in front of it.
std::array<void*, kMarshallAndDispatch + 2> table{};

// UnpackVariable reports an error for an unloaded handle; a stack read must stay silent instead.
template <class T>
T* FormIn(IVirtualMachine& vm, const Variable* value)
{
    if (!value || !value->is<Object>()) return nullptr;
    const auto object = get<Object>(*value);
    if (!object) return nullptr;
    const auto& handles = vm.GetObjectHandlePolicy();
    const auto handle = object->GetHandle();
    if (!handles.IsHandleLoaded(handle)) return nullptr;
    return static_cast<T*>(handles.GetObjectForHandle(GetVMTypeID<T>(), handle));
}

const Variable* Member(const Variable& value, const char* name)
{
    if (!value.is<Struct>()) return nullptr;
    const auto data = get<Struct>(value);
    if (!data || !data->type) return nullptr;
    const auto& names = data->type->varNameIndexMap;
    const auto it = names.find(RE::BSFixedString{name});
    return it == names.end() ? nullptr : &data->variables[it->second];
}

// Dogmeat has no CompanionActorScript, and parallel followers belong to their own mod.
Mode ModeOf(const RE::Actor* actor)
{
    if (!actor) return Mode::Normal;
    const auto id = actor->GetFormID();
    const auto roster = team::Members();
    const auto it = std::ranges::find(roster, id, &team::Member::formID);
    if (it == roster.end() || (it->role != companionteam::Role::Lead && it->role != companionteam::Role::Light))
        return Mode::Normal;
    return Effective(Own(id), TeamDefault());
}

// ModAffinity's first native call is IsDead(), before it reads Amount: reshape Amount there.
void Reshape(Internal::VirtualMachine& vm, const StackFrame& frame)
{
    static const RE::BSFixedString modAffinity{"ModAffinity"};
    const auto* call = frame.previousFrame;
    if (!call || !call->owningFunction || call->owningFunction->GetName() != modAffinity || !call->size) return;
    const auto* caller = call->previousFrame;
    if (!caller || !caller->owningFunction || !PlayerDriven(caller->owningFunction->GetName().c_str())) return;
    auto* actor = FormIn<RE::Actor>(vm, &call->self);
    const auto mode = ModeOf(actor);
    if (mode == Mode::Normal) return;
    auto& amount = call->GetStackFrameVariable(0, call->GetPageForFrame());
    if (!amount.is<float>()) return;
    const float before = get<float>(amount);
    amount = Adjust(mode, before);
    spdlog::info("affinity: {:08X} {} {} -> {}", actor->GetFormID(), kValues[std::to_underlying(mode)], before,
        get<float>(amount));
}

bool IsDead(const Native* function, Variable& self, Internal::VirtualMachine& vm, std::uint32_t stack, Variable& result,
    const StackFrame& frame)
{
    Reshape(vm, frame);
    return original(function, self, vm, stack, result, frame);
}

float Disposition(IVirtualMachine& vm, const Variable& event)
{
    const auto* global = FormIn<RE::TESGlobal>(vm, Member(event, "Disposition_Global"));
    return global ? global->value : 0.0F;
}

// The companion's own message for the opposite reaction: Loves for Hates, Likes for Dislikes.
RE::BGSMessage* Opposite(IVirtualMachine& vm, const Variable& self, float disposition)
{
    if (!self.is<Object>()) return nullptr;
    const auto object = get<Object>(self);
    const auto* events = object ? object->GetProperty("EventData_Array") : nullptr;
    if (!events || !events->is<Array>()) return nullptr;
    const auto list = get<Array>(*events);
    if (!list) return nullptr;
    for (const auto& entry : list->elements) {
        auto* message = FormIn<RE::BGSMessage>(vm, Member(entry, "Message_to_Display"));
        if (message && Disposition(vm, entry) == -disposition) return message;
    }
    return nullptr;
}
}

void Install()
{
    if (original) return;
    auto* game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    RE::BSTSmartPointer<ObjectTypeInfo> type;
    if (!vm || !vm->GetScriptObjectType("Actor", type) || !type) {
        spdlog::warn("affinity: no Actor script type; affinity modes stay off");
        return;
    }
    static const RE::BSFixedString isDead{"IsDead"};
    auto* functions = type->GetMemberFuncIter();
    for (std::uint32_t i = 0; i < type->GetNumMemberFuncs(); ++i) {
        auto* function = functions[i].func.get();
        if (!function || !function->GetIsNative() || function->GetName() != isDead) continue;
        // Only this function object gets the copy; every other native of its class keeps the game's vtable.
        auto*& vtable = *reinterpret_cast<void***>(function);
        std::copy_n(vtable - 1, table.size(), table.begin());
        original = reinterpret_cast<Dispatch>(table[1 + kMarshallAndDispatch]);
        table[1 + kMarshallAndDispatch] = reinterpret_cast<void*>(&IsDead);
        vtable = table.data() + 1;
        spdlog::info("affinity: modes active");
        return;
    }
    spdlog::warn("affinity: Actor.IsDead not found; affinity modes stay off");
}

RE::BGSMessage* Shown(IVirtualMachine* vm, std::uint32_t stackID, RE::BGSMessage* message)
{
    RE::BSTSmartPointer<Stack> stack;
    if (!vm || !message || !static_cast<Internal::VirtualMachine*>(vm)->GetStackByID(stackID, stack) || !stack)
        return message;
    const StackFrame* frame = stack->top;
    while (frame && frame->owningFunction && frame->owningFunction->GetIsNative()) frame = frame->previousFrame;
    static const RE::BSFixedString tryToShow{"TryToShowMessage"};
    if (!frame || !frame->owningFunction || frame->owningFunction->GetName() != tryToShow || !frame->size) return message;
    const auto mode = ModeOf(FormIn<RE::Actor>(*vm, &frame->self));
    if (mode == Mode::Normal) return message;
    const float disposition = Disposition(*vm, frame->GetStackFrameVariable(0, frame->GetPageForFrame()));
    switch (ForMessage(mode, disposition)) {
    case Note::Hide: return nullptr;
    // Without a matching message the reaction shown would be the wrong one, so none is.
    case Note::Opposite: return Opposite(*vm, frame->self, disposition);
    default: return message;
    }
}

std::optional<Mode> Own(std::uint32_t actor)
{
    std::lock_guard lock(mutex);
    const auto it = chosen.find(actor);
    return it == chosen.end() ? std::nullopt : std::optional{it->second};
}

void Choose(std::uint32_t actor, std::optional<Mode> mode)
{
    std::lock_guard lock(mutex);
    if (mode) chosen[actor] = *mode;
    else chosen.erase(actor);
}

Mode TeamDefault() { return Parse(companionteam::Options().affinityMode); }

void Save(const F4SE::SerializationInterface* serial)
{
    std::lock_guard lock(mutex);
    if (chosen.empty()) return;
    bool ok = serial->OpenRecord(kRecord, 1);
    for (const auto& [actor, mode] : chosen) ok = ok && serial->WriteRecordData(Record{actor, std::to_underlying(mode)});
    if (!ok) spdlog::error("affinity: co-save write failed");
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kRecord) return false;
    if (version != 1 || length % sizeof(Record)) {
        spdlog::warn("affinity: unreadable co-save (version {}, {} bytes)", version, length);
        return true;
    }
    std::map<std::uint32_t, Mode> saved;
    for (std::size_t offset = 0; offset < length; offset += sizeof(Record)) {
        Record record{};
        if (serial->ReadRecordData(&record, sizeof(record)) != sizeof(record)) return true;
        const auto actor = serial->ResolveFormID(record[0]);
        if (actor && record[1] < kValues.size()) saved[*actor] = static_cast<Mode>(record[1]);
    }
    std::lock_guard lock(mutex);
    chosen = std::move(saved);
    return true;
}

void Revert()
{
    std::lock_guard lock(mutex);
    chosen.clear();
}
}
