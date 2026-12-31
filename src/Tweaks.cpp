#include "pch.h"
#include "Tweaks.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "Control.h"
#include "GameIDs.h"
#include "Revive.h"
#include "TeamOptions.h"
#include "TeamOrders.h"
#include "TweakRules.h"

#include "fusionframework/ActorUpdate.h"
#include "fusionframework/Hooks.h"

#include <RE/T/TESDeathEvent.h>

#include <atomic>
#include <map>
#include <mutex>
#include <set>

namespace b21teams::tweaks {
namespace {
using ID = std::uint32_t;
constexpr ID kStateTag = 'TWKS';
constexpr ID kKillTag = 'KILL';
// What the team put on an actor that the actor keeps in the save, so it comes off after a load too.
enum Applied : ID { kArmorKeyword = 1, kCarry = 2, kReactsToHits = 4 };
// TESForm flag 0x100000, which Papyrus IgnoreFriendlyHits sets; joining the team sets it, leaving clears it.
constexpr std::uint32_t kIgnoreFriendlyHits = 1U << 20;

std::mutex mutex;
// Read by the hooks on any thread; written on the main thread under the mutex.
std::set<ID> protectedIDs, mortalIDs;
std::map<ID, ID> applied;
std::map<ID, std::uint32_t> kills;
std::atomic_bool unlimitedAmmo, noFallDamage, killTracker;

// Main thread only.
std::set<ID> mortal;
EdgeWatch drawn, inArmor;

RE::BGSKeyword* ArmorKeyword()
{
    static auto* keyword = forms::LookupForm<RE::BGSKeyword>(0x1EDF43, "Fallout4.esm");
    return keyword;
}

bool Covered(const std::set<ID>& ids, const RE::Actor& actor)
{
    std::lock_guard lock(mutex);
    return ids.contains(actor.GetFormID());
}

void BeforeAmmo(RE::Actor& actor, const RE::BGSObjectInstance*, std::uint32_t, std::uint32_t& shots)
{
    if (unlimitedAmmo && shots && Covered(protectedIDs, actor)) shots = 0;
}

using FallFn = float (*)(RE::Actor&, float, float);
FallFn originalFall{};
float CalcFallingDamage(RE::Actor& actor, float height, float velocity)
{
    if (noFallDamage && Covered(protectedIDs, actor)) return 0.0F;
    return originalFall(actor, height, velocity);
}

using EssentialFn = void (*)(RE::Actor*);
EssentialFn originalEssential{};
// The engine recomputes the bits on load, alias changes and kills; a mortal member keeps neither.
void CalculateEssentialProtected(RE::Actor* actor)
{
    originalEssential(actor);
    if (actor && Covered(mortalIDs, *actor))
        actor->boolFlags.reset(RE::Actor::BOOL_FLAGS::kEssential, RE::Actor::BOOL_FLAGS::kProtected);
}

void Recalculate(RE::Actor& actor)
{
    // Through the hooked entry, so the detour applies the current rule.
    static REL::Relocation<EssentialFn> calculate{ids::Tweaks::CalculateEssentialProtected};
    if (originalEssential && !actor.IsDead(true)) calculate(&actor);
}

class Deaths : public RE::BSTEventSink<RE::TESDeathEvent> {
    // Each kill sends a dying event and then a dead one (Papyrus OnDying, OnDeath); the dead one is counted.
    RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent& event, RE::BSTEventSource<RE::TESDeathEvent>*) override
    {
        const auto* killer = event.actorKiller.get();
        if (!killTracker || !event.dead || !killer || killer == RE::PlayerCharacter::GetSingleton() ||
            !team::IsMember(killer->GetFormID())) return RE::BSEventNotifyControl::kContinue;
        std::lock_guard lock(mutex);
        ++kills[killer->GetFormID()];
        return RE::BSEventNotifyControl::kContinue;
    }
} deaths;

void SetFlag(ID id, ID flag, bool on)
{
    std::lock_guard lock(mutex);
    auto& flags = applied[id];
    flags = on ? flags | flag : flags & ~flag;
    if (!flags) applied.erase(id);
}

ID Flags(ID id)
{
    std::lock_guard lock(mutex);
    const auto found = applied.find(id);
    return found == applied.end() ? 0 : found->second;
}

void SyncArmorKeyword(RE::Actor& actor, bool want)
{
    auto* keyword = ArmorKeyword();
    const auto id = actor.GetFormID();
    const bool ours = Flags(id) & kArmorKeyword;
    if (!keyword || want == ours) return;
    if (want) {
        // A keyword the actor already has is not ours to take away later.
        if (actor.HasKeyword(keyword)) return;
        actor.AddKeyword(keyword);
    } else {
        actor.RemoveKeyword(keyword);
    }
    SetFlag(id, kArmorKeyword, want);
}

// As the Papyrus native does it: the flag, then the change flag that saves it.
void SyncFriendlyHits(RE::Actor& actor, bool react)
{
    const auto id = actor.GetFormID();
    if (react == static_cast<bool>(Flags(id) & kReactsToHits)) return;
    if (react) {
        if (!(actor.formFlags & kIgnoreFriendlyHits)) return;
        actor.formFlags &= ~kIgnoreFriendlyHits;
    } else {
        actor.formFlags |= kIgnoreFriendlyHits;
    }
    actor.AddChange(1);
    SetFlag(id, kReactsToHits, react);
}

bool Free(RE::Actor& actor, Role role)
{
    return !actor.IsDead(true) && !actor.IsDisabled() && !revive::Downed(actor) && !actor.GetCurrentScene() &&
        !companionteam::InVehicle(actor) && !companionteam::DriveState(actor) && !companionteam::Holding(actor, role) &&
        actor.Get3D();
}

void Orders(const std::vector<team::Member>& members, const companionteam::TeamOptions& options)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return;
    const auto draw = drawn.Sample(player->GetWeaponMagicDrawn());
    const auto armor = inArmor.Sample(RE::PowerArmor::ActorInPowerArmor(*player));
    if (control::Active()) return;
    if (draw == Edge::On && options.catchUpOnDraw) companionteam::CatchUpOnDraw();
    if (draw != Edge::None && options.syncWeaponDraw) {
        for (const auto& member : members) {
            auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
            if (!actor || !Applies(Tweak::State, member.role, api::Owns(actor)) || !Free(*actor, member.role)) continue;
            // A member fighting keeps their weapon out.
            if (draw == Edge::Off && actor->IsInCombat()) continue;
            actor->DrawWeaponMagicHands(draw == Edge::On);
        }
    }
    if (armor != Edge::None && options.syncPowerArmor) orders::SyncArmor(armor == Edge::On);
}
}

float CarryTarget(RE::Actor& actor, float bonus, bool packMule)
{
    static auto* bonusValue = forms::LookupForm<RE::ActorValueInfo>(0x81D, "B21_Teams.esp");
    const auto* values = RE::ActorValue::GetSingleton();
    if (!bonusValue || !values || !values->carryWeight) return bonus;
    return tweaks::CarryTarget(actor.GetActorValue(*values->carryWeight), actor.GetBaseActorValue(*bonusValue), bonus, packMule);
}

void SyncCarry(RE::Actor& actor, float desired)
{
    static auto* bonusValue = forms::LookupForm<RE::ActorValueInfo>(0x81D, "B21_Teams.esp");
    const auto* values = RE::ActorValue::GetSingleton();
    if (!bonusValue || !values || !values->carryWeight) return;
    const float current = actor.GetBaseActorValue(*bonusValue);
    if (!CarryChanged(desired, current)) return;
    actor.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, *values->carryWeight, desired - current);
    actor.SetBaseActorValue(*bonusValue, desired);
}

void Update(const std::vector<team::Member>& members)
{
    const auto options = companionteam::Options();
    unlimitedAmmo = options.unlimitedAmmo;
    noFallDamage = options.noFallDamage;
    killTracker = options.killTracker;

    std::set<ID> protect, nextMortal, kept;
    for (const auto& member : members) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        if (!actor) continue;
        const bool owned = api::Owns(actor);
        if (Applies(Tweak::Protect, member.role, owned)) protect.insert(member.formID);
        if (options.mortalMembers && Applies(Tweak::Mortal, member.role, owned)) nextMortal.insert(member.formID);
        const bool state = Applies(Tweak::State, member.role, owned);
        if (!state) continue;
        kept.insert(member.formID);
        SyncArmorKeyword(*actor, options.noPowerArmorDamage);
        SyncFriendlyHits(*actor, options.friendlyFire);
        // Light slots carry their bonus and the pack mule in SyncLight; it takes the modifier back when they leave.
        if (member.role == Role::Light) {
            SetFlag(member.formID, kCarry, false);
        } else {
            const float desired = options.packMule ? CarryTarget(*actor, 0.0F, true) : 0.0F;
            SyncCarry(*actor, desired);
            SetFlag(member.formID, kCarry, desired > 0.0F);
        }
    }
    std::vector<ID> left;
    {
        std::lock_guard lock(mutex);
        protectedIDs = std::move(protect);
        mortalIDs = nextMortal;
        for (const auto& [id, flags] : applied)
            if (!kept.contains(id)) left.push_back(id);
    }
    for (const auto id : left) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id);
        if (!actor) continue;
        const auto flags = Flags(id);
        if (flags & kArmorKeyword) SyncArmorKeyword(*actor, false);
        if (flags & kCarry) {
            SyncCarry(*actor, 0.0F);
            SetFlag(id, kCarry, false);
        }
        // Leaving clears the flag itself (vanilla dismissal, SendHome), so nothing goes back.
        if (flags & kReactsToHits) SetFlag(id, kReactsToHits, false);
    }
    for (const auto id : nextMortal)
        if (!mortal.contains(id))
            if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id)) Recalculate(*actor);
    for (const auto id : mortal)
        if (!nextMortal.contains(id))
            if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id)) Recalculate(*actor);
    mortal = std::move(nextMortal);
    Orders(members, options);
}

std::optional<std::uint32_t> Kills(std::uint32_t actor)
{
    if (!killTracker) return std::nullopt;
    std::lock_guard lock(mutex);
    const auto found = kills.find(actor);
    return found == kills.end() ? 0 : found->second;
}

void BeforeLoad()
{
    // FinishLoadGame recomputes every actor's essential bits through the hook, so an empty set restores them.
    std::lock_guard lock(mutex);
    protectedIDs.clear();
    mortalIDs.clear();
    mortal.clear();
    drawn = {};
    inArmor = {};
}

void Install()
{
    static bool installed{};
    if (installed) return;
    installed = true;
    fusionframework::actors::BeforeAmmo(1000, &BeforeAmmo);
    const bool ammo = fusionframework::actors::Install();
    const bool fall = fusionframework::hooks::Install({ids::Tweaks::CalcFallingDamage, reinterpret_cast<void*>(&CalcFallingDamage),
        reinterpret_cast<void**>(&originalFall)}, "follower tweaks fall damage");
    const bool essential = fusionframework::hooks::Install({ids::Tweaks::CalculateEssentialProtected,
        reinterpret_cast<void*>(&CalculateEssentialProtected), reinterpret_cast<void**>(&originalEssential)},
        "follower tweaks mortality");
    if (!essential) originalEssential = nullptr;
    if (auto* source = RE::TESDeathEvent::GetEventSource()) source->RegisterSink(&deaths);
    spdlog::info("follower tweaks: ammo hook {}, fall hook {}, essential hook {}, armor keyword {}", ammo, fall, essential,
        ArmorKeyword() != nullptr);
}

void Save(const F4SE::SerializationInterface* serial)
{
    std::lock_guard lock(mutex);
    const auto write = [serial](ID tag, const std::map<ID, ID>& entries) {
        if (entries.empty()) return;
        if (!serial->OpenRecord(tag, 1)) {
            spdlog::error("follower tweaks: co-save write failed");
            return;
        }
        for (const auto& [id, value] : entries) {
            serial->WriteRecordData(&id, sizeof(id));
            serial->WriteRecordData(&value, sizeof(value));
        }
    };
    write(kStateTag, applied);
    write(kKillTag, kills);
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kStateTag && type != kKillTag) return false;
    constexpr std::uint32_t kEntry = 2 * sizeof(ID);
    if (version != 1 || length % kEntry) {
        spdlog::warn("follower tweaks: unreadable co-save record (version {}, {} bytes)", version, length);
        return true;
    }
    std::lock_guard lock(mutex);
    auto& entries = type == kStateTag ? applied : kills;
    for (std::uint32_t read = 0; read < length; read += kEntry) {
        ID saved{}, value{};
        if (serial->ReadRecordData(&saved, sizeof(saved)) != sizeof(saved) ||
            serial->ReadRecordData(&value, sizeof(value)) != sizeof(value)) break;
        if (const auto actor = serial->ResolveFormID(saved); actor && value) entries[*actor] = value;
    }
    return true;
}

void Revert()
{
    std::lock_guard lock(mutex);
    applied.clear();
    kills.clear();
}
}
