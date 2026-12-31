#include "pch.h"
#include "Revive.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "GameIDs.h"
#include "ReviveRules.h"
#include "TeamOptions.h"
#include "TeamRoster.h"

#include <atomic>
#include <cmath>
#include <map>

namespace b21teams::revive {
bool Downed(RE::Actor& actor)
{
    return actor.lifeState == static_cast<unsigned>(RE::ACTOR_LIFE_STATE::kBleedout) ||
           actor.lifeState == static_cast<unsigned>(RE::ACTOR_LIFE_STATE::kEssentialDown);
}

namespace {
struct Rescue {
    int seconds{}, retry{}, ticket{};
    std::uint32_t helper{};
};

// The helper's walk can outlive a rescue, a roster change or the loaded game.
std::map<std::uint32_t, Rescue> rescues;
int nextTicket{};
std::atomic_uint64_t generation{};

RE::ActorValueInfo* CareValue()
{
    static auto* value = forms::LookupForm<RE::ActorValueInfo>(0x000900, "B21_Teams.esp");
    return value;
}

Care State(RE::Actor& actor)
{
    return static_cast<Care>(static_cast<int>(actor.GetBaseActorValue(*CareValue())));
}

void Set(RE::Actor& actor, Care state)
{
    actor.SetBaseActorValue(*CareValue(), static_cast<float>(state));
}

bool Managed(RE::Actor& actor, Role role)
{
    const auto options = companionteam::Options();
    static auto* light = forms::LookupForm<RE::BGSKeyword>(0x000802, "B21_Teams.esp");
    return options.reviveMembers && companionteam::Enabled() &&
        (role != Role::Light || (light && actor.HasKeyword(light))) &&
        Included(role, api::Owns(&actor), options.reviveLead && companionteam::GuardEnabled());
}

float DistanceSquared(RE::Actor& a, RE::Actor& b)
{
    const auto delta = a.GetPosition() - b.GetPosition();
    return delta.Dot(delta);
}

bool Present(RE::Actor& actor, RE::Actor& player)
{
    const auto* here = player.GetParentCell();
    const auto* there = actor.GetParentCell();
    return here && there && (here == there ||
        (!here->IsInterior() && !there->IsInterior() && here->worldSpace == there->worldSpace)) &&
        actor.Get3D() && !actor.IsDisabled() && !actor.IsDead(true) && !actor.GetCurrentScene() &&
        !companionteam::InVehicle(actor);
}

bool Patient(RE::Actor& actor, RE::PlayerCharacter& player, Role role)
{
    if (!Downed(actor) || !Managed(actor, role) || !Present(actor, player)) return false;
    // Story scenes also use this flag. Only the Survival manager's own pending heal is safe to resolve.
    if (!actor.boolFlags.any(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery)) return true;
    static auto* pending = forms::LookupForm<RE::ActorValueInfo>(0x249F6D, "Fallout4.esm");
    return role != Role::Light && player.GetDifficultyLevel() == RE::DifficultyLevel::kTrueSurvival &&
        pending && actor.GetActorValue(*pending) > 0;
}

bool Helper(RE::Actor& actor, RE::Actor& player, Role role)
{
    return actor.lifeState == static_cast<unsigned>(RE::ACTOR_LIFE_STATE::kAlive) && !actor.IsInCombat() &&
        !actor.IsTalking() && actor.DoGetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal &&
        Managed(actor, role) && Present(actor, player) && !companionteam::Holding(actor, role) &&
        !companionteam::DriveState(actor);
}

Role CurrentRole(RE::Actor& actor)
{
    const auto roster = team::Members();
    const auto found = std::ranges::find(roster, actor.GetFormID(), &team::Member::formID);
    return found != roster.end() ? found->role : Role::Parallel;
}

bool CanAidMember(std::monostate, RE::Actor* who, RE::Actor* helper)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    return player && who && helper && CareValue() && State(*who) == Care::Available &&
        DistanceSquared(*who, *helper) <= 1500 * 1500 &&
        Patient(*who, *player, CurrentRole(*who)) && Helper(*helper, *player, CurrentRole(*helper));
}

bool NeedsRepair(RE::Actor& who)
{
    static auto* robot = forms::LookupForm<RE::BGSKeyword>(0x02CB73, "Fallout4.esm");
    static auto* repairable = forms::LookupForm<RE::BGSKeyword>(0x004F13, "DLCRobot.esm");
    return (robot && who.HasKeyword(robot)) || (repairable && who.HasKeyword(repairable));
}

RE::AlchemyItem* Supply(RE::Actor& who)
{
    static auto* kit = forms::LookupForm<RE::AlchemyItem>(0x004F12, "DLCRobot.esm");
    static auto* stim = forms::LookupForm<RE::AlchemyItem>(0x023736, "Fallout4.esm");
    return NeedsRepair(who) ? kit : stim;
}

bool UseSupply(RE::Actor& who, RE::Actor& source, bool manual)
{
    auto* item = Supply(who);
    const auto count = item ? source.GetInventoryObjectCount(item) : 0;
    if (!count) {
        if (manual) companionteam::Notice(NeedsRepair(who) ? "$B21_Teams_NeedRepair" : "$B21_Teams_NeedStim", who.GetFormID());
        return false;
    }
    RE::TESObjectREFR::RemoveItemData remove{item, 1};
    source.RemoveItem(remove);
    return source.GetInventoryObjectCount(item) < count;
}

void Recover(RE::Actor& who, RE::PlayerCharacter& player, bool manual)
{
    const auto* values = RE::ActorValue::GetSingleton();
    if (!values || !values->health) return;
    const auto& hp = *values->health;
    const float before = who.GetActorValue(hp);
    const float maximum = before - who.GetModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, hp);
    if (!Downed(who) || !std::isfinite(maximum) || maximum < 1.0F) return;
    if ((manual || companionteam::Options().reviveUsesItems) && !UseSupply(who, manual ? player : who, manual)) return;
    Set(who, Care::Treated);
    // HP alone only starts the essential-down timer. The vanilla Stimpak transition also restores collision and full HP.
    if (who.lifeState == static_cast<unsigned>(RE::ACTOR_LIFE_STATE::kEssentialDown)) {
        static REL::Relocation<void (*)(RE::Actor*, bool)> setDown{ids::Revive::SetEssentialDown};
        setDown(&who, false);
    } else if (who.lifeState == static_cast<unsigned>(RE::ACTOR_LIFE_STATE::kBleedout)) {
        who.SetLifeState(RE::ACTOR_LIFE_STATE::kAlive);
    }
    if (who.lifeState != static_cast<unsigned>(RE::ACTOR_LIFE_STATE::kAlive)) return;
    const float delta = RecoveryAdjustment(before, maximum, who.GetActorValue(hp));
    if (delta > 0) who.RestoreActorValue(hp, delta);
    // Lowered from the vanilla revive's full health only by choice; a dog's race never regenerates (HealRate 0).
    else if (delta < 0 && companionteam::Options().reviveLowHealth && !companionteam::IsDog(who)) who.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, hp, delta);
    if (CurrentRole(who) != Role::Light) {
        static auto* pending = forms::LookupForm<RE::ActorValueInfo>(0x249F6D, "Fallout4.esm");
        if (pending && who.GetActorValue(*pending) > 0) who.SetBaseActorValue(*pending, 0);
    } else if (manual) {
        companionteam::Dispatch("HealedTeammate", &who);
    }
}

void FinishAid(std::monostate, RE::Actor* who, RE::Actor* helper, int ticket)
{
    auto* tasks = F4SE::GetTaskInterface();
    if (!who || !helper || !tasks) return;
    tasks->AddTask([id = who->GetFormID(), aide = helper->GetFormID(), ticket, epoch = generation.load()] {
        if (epoch != generation) return;
        auto* patient = RE::TESForm::GetFormByID<RE::Actor>(id);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!patient || !player) return;
        if (ticket == 0) {
            if (aide == player->GetFormID() && CanHelp(*patient)) Recover(*patient, *player, true);
            return;
        }
        const auto found = rescues.find(id);
        if (found == rescues.end() || found->second.ticket != ticket || found->second.helper != aide) return;
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(aide);
        if (CanAidMember({}, patient, actor) && DistanceSquared(*patient, *actor) <= 180 * 180)
            Recover(*patient, *player, false);
    });
}
}

bool CanHelp(RE::Actor& actor)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    return player && !player->IsDead(false) && CareValue() && State(actor) == Care::Available &&
        Patient(actor, *player, CurrentRole(actor)) && DistanceSquared(actor, *player) <= 256 * 256;
}

void Update()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !CareValue()) return;
    const auto roster = team::Members();
    std::erase_if(rescues, [&](const auto& entry) {
        if (std::ranges::find(roster, entry.first, &team::Member::formID) != roster.end()) return false;
        if (auto* left = RE::TESForm::GetFormByID<RE::Actor>(entry.first)) Set(*left, Care::None);
        return true;
    });
    const auto options = companionteam::Options();
    const bool survival = player->GetDifficultyLevel() == RE::DifficultyLevel::kTrueSurvival;
    for (const auto& member : roster) {
        auto* who = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        if (!who) continue;
        const auto previous = State(*who);
        if (previous == Care::None && !Downed(*who)) continue;
        const bool combat = player->IsInCombat() || who->IsInCombat();
        const auto state = Next(previous, Downed(*who), survival && combat, Patient(*who, *player, member.role));
        if (previous != state) Set(*who, state);
        if (state == Care::None) {
            rescues.erase(member.formID);
            continue;
        }
        auto& rescue = rescues[member.formID];
        if (state == Care::Treated) {
            rescue = {};
            continue;
        }
        const auto recover = SelfRecovery(rescue.seconds++, options.selfReviveSeconds, combat);
        if (options.reviveUsesItems) {
            const auto* item = Supply(*who);
            if (!item || !who->GetInventoryObjectCount(item)) {
                rescue.helper = 0;
                continue;
            }
        }
        if (recover) {
            Recover(*who, *player, false);
            continue;
        }
        if (rescue.seconds < rescue.retry) continue;
        rescue.helper = 0;
        RE::Actor* nearest{};
        float best = 1500 * 1500;
        for (const auto& candidate : roster) {
            auto* actor = RE::TESForm::GetFormByID<RE::Actor>(candidate.formID);
            if (!actor || !Helper(*actor, *player, candidate.role)) continue;
            const float distance = DistanceSquared(*who, *actor);
            if (distance >= best || std::ranges::any_of(rescues, [&](const auto& entry) {
                return entry.first != member.formID && entry.second.helper == candidate.formID;
            })) continue;
            best = distance;
            nearest = actor;
        }
        if (!nearest) continue;
        rescue.helper = nearest->GetFormID();
        rescue.ticket = ++nextTicket;
        rescue.retry = rescue.seconds + 12;
        companionteam::Dispatch("AidMember", who, nearest, rescue.ticket);
    }
}

void Clear()
{
    ++generation;
    rescues.clear();
}

void Bind(RE::BSScript::IVirtualMachine* vm)
{
    vm->BindNativeMethod("B21:B21_Teams_Native", "CanAidMember", CanAidMember);
    vm->BindNativeMethod("B21:B21_Teams_Native", "FinishAid", FinishAid);
}
}
