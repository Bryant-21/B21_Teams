#include "pch.h"
#include "fusionframework/PlayerUpdate.h"
#include "TeamRoster.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "OutsideFollowers.h"
#include "PerkShare.h"
#include <chrono>
#include <map>
#include <mutex>

namespace b21teams::team {
namespace {
std::mutex mutex;
std::vector<Member> members;
RE::TESQuest *followers{}, *lightCompanion{};
bool installed{}, loaded{};
float refreshSeconds{};

// Main thread only.
std::map<std::uint32_t, double> petFollowed;

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

bool FollowsAsPet(RE::Actor& actor, RE::PlayerCharacter* player)
{
    static auto* person = forms::LookupForm<RE::BGSKeyword>(0x013794, "Fallout4.esm");  // ActorTypeNPC
    const bool follows = actor.currentProcess && actor.currentProcess->followTarget.get().get() == player;
    if (!follows && !petFollowed.contains(actor.GetFormID())) return false;
    if (actor.GetGhost() || !companionteam::Pet({true, person && actor.HasKeyword(person), actor.GetHostileToActor(player)}))
        return false;
    if (follows) petFollowed[actor.GetFormID()] = Now();
    return companionteam::PetStays(petFollowed[actor.GetFormID()], Now());
}

bool PlayerTeammate(RE::Actor& actor, RE::PlayerCharacter* player, bool known)
{
    // Quests also flag unrecruited actors as teammates; verified members survive waiting or unloading.
    if (!(actor.niFlags.flags & (1U << 26))) return FollowsAsPet(actor, player);
    if (actor.GetGhost()) return false;
    return known || actor.boolFlags.any(RE::Actor::BOOL_FLAGS::kCanDoFavor) ||
        (actor.currentProcess && actor.currentProcess->followTarget.get().get() == player);
}

void AddMember(std::vector<Member>& next, RE::Actor* actor, RE::PlayerCharacter* player, companionteam::Role role, int slot)
{
    if (!actor || actor == player || actor->IsDead(true) || actor->IsDisabled()) return;
    const auto id = actor->GetFormID();
    const auto* base = actor->GetNPC();
    if (companionteam::IsIgnored(id, base ? base->GetFormID() : 0) ||
        std::ranges::any_of(next, [id](const Member& member) { return member.formID == id; })) return;
    next.push_back({id, api::Tags(actor), role, slot});
}

void AddAlias(std::vector<Member>& next, RE::TESQuest* quest, unsigned alias, RE::PlayerCharacter* player,
    companionteam::Role role, int slot)
{
    if (!quest || !(quest->data.flags & static_cast<unsigned>(RE::QuestFlag::kEnabled))) return;
    const auto handle = quest->GetAliasedRef(alias);
    const auto reference = handle.get();
    AddMember(next, reference ? reference->As<RE::Actor>() : nullptr, player, role, slot);
}

void Refresh(RE::PlayerCharacter* player)
{
    using companionteam::Role;
    std::vector<Member> next;
    if (player && !player->IsDead(false)) {
        AddAlias(next, followers, 0, player, Role::Lead, -1);
        AddAlias(next, followers, 5, player, Role::Dogmeat, -1);
        for (int slot = 0; slot < companionteam::kMaxSlots; ++slot)
            AddAlias(next, lightCompanion, companionteam::FollowerAlias(slot), player, Role::Light, slot);
        // Before the teammate checks, which leave out a ghost: Heather is one while her stealth setting keeps her out of a fight.
        for (auto* actor : outside::Hired()) AddMember(next, actor, player, Role::Parallel, -1);
        for (const auto& member : Members())
            if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID); actor && PlayerTeammate(*actor, player, true))
                AddMember(next, actor, player, Role::Parallel, -1);
        if (auto* world = RE::TES::GetSingleton()) {
            world->ForEachReference([&](RE::TESObjectREFR* reference) {
                auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
                if (actor && PlayerTeammate(*actor, player, false)) AddMember(next, actor, player, Role::Parallel, -1);
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }
        companionteam::SortRows(next);
    }
    std::lock_guard lock(mutex);
    members = std::move(next);
}

void SeedRoster(RE::PlayerCharacter* player)
{
    std::vector<std::uint32_t> actors;
    {
        const auto& [forms, lock] = RE::TESForm::GetAllForms();
        RE::BSAutoReadLock guard{lock};
        if (forms)
            for (const auto& [id, form] : *forms)
                if (form && form->Is(RE::Actor::FORM_ID)) actors.push_back(id);
    }
    std::vector<Member> next;
    if (player && !player->IsDead(false))
        for (auto id : actors)
            if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id); actor && PlayerTeammate(*actor, player, false))
                AddMember(next, actor, player, companionteam::Role::Parallel, -1);
    std::lock_guard lock(mutex);
    members = std::move(next);
}

void Update(RE::PlayerCharacter* player, float delta)
{
    if (!loaded || !std::isfinite(delta) || delta <= 0 || delta > 1) return;
    if (auto* ui = RE::UI::GetSingleton(); ui && (ui->menuMode || ui->itemMenuMode.load_unchecked())) return;
    if (auto* main = RE::Main::GetSingleton(); main && (!main->gameActive || main->freezeTime)) return;
    refreshSeconds -= delta;
    if (refreshSeconds <= 0) {
        Refresh(player);
        companionteam::AfterRoster();
        perkshare::Refresh();
        refreshSeconds = .25F;
    }
}
}

std::vector<Member> Members()
{
    std::lock_guard lock(mutex);
    return members;
}
bool HasMembers()
{
    std::lock_guard lock(mutex);
    return !members.empty();
}
bool IsMember(std::uint32_t id)
{
    std::lock_guard lock(mutex);
    return std::ranges::any_of(members, [id](const Member& member) { return member.formID == id; });
}
companionteam::SlotFills LightFills()
{
    companionteam::SlotFills fills{};
    for (int slot = 0; lightCompanion && slot < companionteam::kMaxSlots; ++slot) {
        const auto handle = lightCompanion->GetAliasedRef(companionteam::FollowerAlias(slot));
        if (const auto reference = handle.get()) fills[static_cast<std::size_t>(slot)] = reference->GetFormID();
    }
    return fills;
}
void BeforeLoad()
{
    loaded = false;
    petFollowed.clear();
    std::lock_guard lock(mutex);
    members.clear();
    refreshSeconds = 0;
}
void OnGameLoaded()
{
    BeforeLoad();
    loaded = installed;
    if (loaded) {
        auto* player = RE::PlayerCharacter::GetSingleton();
        SeedRoster(player);
        Refresh(player);
    }
}
void Install()
{
    if (installed) return;
    followers = forms::LookupForm<RE::TESQuest>(0x0289E4, "Fallout4.esm");
    lightCompanion = forms::LookupForm<RE::TESQuest>(0x000800, "B21_Teams.esp");
    if (lightCompanion && lightCompanion->aliases.size() < 2 * companionteam::kMaxSlots) lightCompanion = nullptr;
    fusionframework::player::OnUpdate(500, Update);
    installed = true;
    spdlog::info("companion team: roster ready; team quest {}", lightCompanion != nullptr);
}
}
