#include "pch.h"
#include "CompanionTeam.h"
#include "Api.h"
#include "GameplayInput.h"
#include "Formation.h"
#include "Control.h"
#include "GameIDs.h"
#include "Settings.h"
#include "UiText.h"
#include "TeamRoster.h"
#include "TeamOptions.h"
#include "TeamOrders.h"
#include "CombatOrders.h"
#include "Outfits.h"
#include "OutsideFollowers.h"
#include "OwnHome.h"
#include "Parked.h"
#include "Revive.h"
#include "Tweaks.h"
#include "VehicleOrders.h"

#include "fusionframework/Api.h"
#include "fusionframework/contracts/B21Vehicles.h"
#include <RE/P/PositionPlayerEvent.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <vector>

namespace b21teams::companionteam {
namespace {
using VM = RE::BSScript::IVirtualMachine;
using Clock = std::chrono::steady_clock;
using ObjectRefs = std::vector<RE::TESObjectREFR*>;
constexpr auto kScript = "B21:B21_Teams_Native";
constexpr auto kTeamScript = "B21:B21_Teams_TeamScript";
constexpr auto kPlugin = "B21_Teams.esp";
constexpr std::string_view kHeldBy = "$B21_Teams_HeldBy";
constexpr std::uint32_t kPendingTag = 'PEND';
constexpr auto kDefaultIgnore = "00797B:otm06_remnantcompanion.esm,00797C:otm06_remnantcompanion.esm";

struct Config {
    bool multiple{true};
    int slots{kMaxSlots};
    TeamOptions options;
    std::optional<std::string> ignoreText;
    std::set<std::uint32_t> ignored;
};

std::mutex mutex;
Config config;
Clock::time_point nextRead{};
PendingBook book;
RE::TESQuest* lightQuest{};
std::atomic_bool ready{}, replaced{}, loaded{}, teamBound{}, listening{};
std::atomic_uint64_t generation{};
std::atomic<double> arrivalArmedAt{}, landedAt{};
// Set by CatchUpOnDraw: the Unstick calls it sends may move the lead and Dogmeat and run with distance catch-up off.
std::atomic<double> drawnAt{};
RE::TESFaction* disallowed{};
RE::ActorValueInfo *teamWaiting{}, *followerState{};
RE::TESGlobal* waitCommand{};
RE::PlayerCharacter* watchedPlayer{};
// Main thread only (AfterRoster and OnGameLoaded).
std::uint32_t lastLead{};
SlotFills lastFills{};
std::map<std::uint32_t, Clock::time_point> sentHome;
std::map<std::uint32_t, std::uint32_t> lightPackages;
Clock::time_point nextUpdate{}, nextDistanceCheck{}, nextRestore{};
int refreshesOff{};
std::map<std::uint32_t, double> lastMove;

// The plugin is not localized; the Papyrus side passes these keys too.
std::string_view Text(std::string_view key)
{
    static constexpr std::pair<std::string_view, std::string_view> kTexts[]{
        {"$B21_Teams_FullLeaves", "Team full. <Name> leaves the team."},
        {"$B21_Teams_CantLead", "<Name> can't lead the team."},
        {"$B21_Teams_OwnSystem", "<Name> uses their own follower system."},
        {kHeldBy, "<Name> is managed by <Mod>, not by Teams."},
        {"$B21_Teams_NowLeads", "<Name> now leads the team."},
        {"$B21_Teams_TookOverUCF",
            "Your Unlimited Companion Framework companions joined the team. Save, then UCF can be removed."},
        {"$B21_Teams_FullStaysUCF", "Team full. <Name> stays with Unlimited Companion Framework."},
        {"$B21_Teams_LeadAfterUCF", "Choose the lead after removing Unlimited Companion Framework."},
        {"$B21_Teams_MultipleOff", "Multiple companions is off."},
        {"$B21_Teams_Joined", "<Name> joined the team."},
        {"$B21_Teams_NotJoined", "<Name> can't join: already on the team, no room, or dead."},
        {"$B21_Teams_NotInstalled", "That companion's DLC is not installed."},
        {"$B21_Teams_CountJoined", "Joined the team: <Count>"},
        {"$B21_Teams_CountMaxAffinity", "Full affinity: <Count>"},
        {"$B21_Teams_NeedStim", "You need a Stimpak to help <Name>."},
        {"$B21_Teams_NeedRepair", "You need a robot repair kit to help <Name>."},
        {"$B21_Teams_OutfitSaved", "Saved <Name>'s outfit."},
        {"$B21_Teams_OutfitEmpty", "No outfit saved for <Name>."},
        {"$B21_Teams_OutfitUnavailable", "<Name> can't change outfits right now."},
        {"$B21_Teams_ArmorUnavailable", "That power armor frame is occupied, owned by someone else, or out of reach."},
        {"$B21_Teams_ArmorRefused", "<Name> can't use that power armor right now."},
        {"$B21_Teams_ArmorNone", "No eligible team member or free power armor frame nearby."},
        {"$B21_Teams_ArmorBusy", "Power armor orders are already in progress."},
        {"$B21_Teams_ArmorStuck", "<Name> couldn't get out of their power armor."},
        {"$B21_Teams_ArmorFar", "<Name> is too far away to leave their power armor."},
        {"$B21_Teams_ArmorStory", "<Name> doesn't take that power armor off."},
        {"$B21_Teams_Busy", "<Name> is busy right now."},
        {"$B21_Teams_TargetLost", "No hostile target in sight."},
        {"$B21_Teams_NoSettlementHere", "You are not in one of your settlements."},
        {"$B21_Teams_CantRecruit", "<Name> can't join the team right now."},
    };
    for (const auto& [name, text] : kTexts)
        if (name == key) return text;
    return key;
}

double Now() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

// The engine runs the first qualifying package of the highest-priority alias; a light companion ran
// WorkshopSandboxRelaxation20x4 over the priority-90 slot's follow package in game, so log what it holds.
void LogAliasPackages(const RE::Actor& actor)
{
    auto* aliases = actor.extraList ? actor.extraList->GetByType<RE::ExtraAliasInstanceArray>() : nullptr;
    if (!aliases) {
        spdlog::info("companion team:   {:08X} is in no quest alias", actor.GetFormID());
        return;
    }
    RE::BSAutoReadLock guard{aliases->aliasArrayLock};
    for (const auto& instance : aliases->aliasArray) {
        std::string packages;
        if (instance.instancedPackages)
            for (const auto* package : *instance.instancedPackages)
                packages += std::format(" {:08X}", package ? package->GetFormID() : 0);
        spdlog::info("companion team:   {:08X} alias {:08X}#{} priority {}:{}", actor.GetFormID(),
            instance.quest ? instance.quest->GetFormID() : 0, instance.alias ? instance.alias->aliasID : 0,
            instance.quest ? static_cast<int>(instance.quest->data.priority) : 0,
            packages.empty() ? " no packages" : packages);
    }
}

// The quest, other than the game's Followers and the team, that makes this actor follow the player, also while they wait.
RE::TESQuest* Holder(RE::Actor& actor)
{
    constexpr std::uint32_t kPlayerFollower = 0x10;  // the package flag "treat as player follower"
    static auto* followers = forms::LookupForm<RE::TESQuest>(0x0289E4, "Fallout4.esm");
    const auto* process = actor.currentProcess;
    const auto* package = process ? process->currentPackage.package : nullptr;
    if (package && package->ownerQuest && package->ownerQuest != followers && package->ownerQuest != lightQuest &&
        process->followTarget.get().get() == RE::PlayerCharacter::GetSingleton())
        return package->ownerQuest;
    auto* aliases = actor.extraList ? actor.extraList->GetByType<RE::ExtraAliasInstanceArray>() : nullptr;
    if (!aliases) return nullptr;
    RE::BSAutoReadLock guard{aliases->aliasArrayLock};
    for (const auto& instance : aliases->aliasArray)
        if (instance.quest && instance.quest != followers && instance.quest != lightQuest && instance.instancedPackages &&
            std::ranges::any_of(*instance.instancedPackages,
                [](const auto* held) { return held && (held->data.packFlags & kPlayerFollower); }))
            return instance.quest;
    return nullptr;
}

std::string HolderFile(RE::Actor& actor)
{
    const auto* quest = Holder(actor);
    const auto* file = quest ? quest->GetFile(0) : nullptr;
    const auto* base = actor.GetNPC();
    if (!file || GameFile(file->GetFilename()) || (base && base->GetFile(0) == file)) return {};
    return std::string{file->GetFilename()};
}

// Re-read at most once a second, so MOD SETTINGS changes apply without a reload. The INI is parsed outside the
// mutex: the swap guard asks from a VM thread inside its latent-native detour. Call before taking the mutex.
void Refresh()
{
    const auto now = Clock::now();
    {
        std::lock_guard lock(mutex);
        if (now < nextRead) return;
        nextRead = now + std::chrono::seconds(1);
    }
    const auto ini = settings::Load();
    const bool multiple = ini.GetBool("Companions", "bMultipleCompanions", true);
    const auto number = [&](const char* section, const char* key, int fallback, int low, int high) {
        return static_cast<int>(std::clamp<std::int64_t>(ini.GetInt(section, key, fallback), low, high));
    };
    const int slots = SlotCount(multiple, number("Companions", "iLightCompanionSlots", kMaxSlots, 1, kMaxSlots));
    TeamOptions options;
    options.teamOrders = ini.GetBool("Commands", "bTeamOrders", true);
    options.powerArmorOrders = ini.GetBool("Commands", "bPowerArmorOrders", true);
    options.companionInterjections = ini.GetBool("Companions", "bCompanionInterjections", false);
    options.unstickMembers = ini.GetBool("Companions", "bUnstickMembers", true);
    options.unstickLead = ini.GetBool("Companions", "bUnstickLead", false);
    options.unstickDistance = number("Companions", "iUnstickDistance", 3000, 1000, 8000);
    options.followDistance = ini.GetString("Companions", "sFollowDistance", "medium");
    const auto pattern = ini.GetString("Companions", "sFormation", "normal");
    if (std::ranges::contains(formation::kValues, pattern)) options.formation = pattern;
    options.affinityMode = ini.GetString("Companions", "sAffinityMode", "normal");
    options.staggerFollow = ini.GetBool("Companions", "bStaggerFollow", true);
    options.memberCarryBonus = number("Companions", "iMemberCarryBonus", 0, 0, 500);
    options.reviveMembers = ini.GetBool("Care", "bReviveMembers", true);
    options.reviveLead = ini.GetBool("Care", "bReviveLead", false);
    options.reviveUsesItems = ini.GetBool("Care", "bReviveUsesItems", false);
    options.reviveLowHealth = ini.GetBool("Care", "bReviveLowHealth", false);
    options.selfReviveSeconds = number("Care", "iSelfReviveSeconds", 20, 1, 120);
    options.memberOutfits = ini.GetBool("Outfits", "bMemberOutfits", false);
    options.autoSwitchOutfits = ini.GetBool("Outfits", "bAutoSwitchOutfits", true);
    options.hideHelmetOutOfCombat = ini.GetBool("Outfits", "bHideHelmetOutOfCombat", false);
    options.sendHomeChoice = ini.GetBool("Commands", "bSendHomeChoice", false);
    options.betaTeamControl = ini.GetBool("Commands", "betaTeamControl", false);
    options.recruitSettlers = ini.GetBool("Companions", "bRecruitSettlers", true);
    options.unlimitedAmmo = ini.GetBool("Tweaks", "bUnlimitedAmmo", false);
    options.noPowerArmorDamage = ini.GetBool("Tweaks", "bNoPowerArmorDamage", false);
    options.noFallDamage = ini.GetBool("Tweaks", "bNoFallDamage", false);
    options.friendlyFire = ini.GetBool("Tweaks", "bFriendlyFire", false);
    options.mortalMembers = ini.GetBool("Tweaks", "bMortalMembers", false);
    options.packMule = ini.GetBool("Tweaks", "bPackMule", false);
    options.syncWeaponDraw = ini.GetBool("Tweaks", "bSyncWeaponDraw", false);
    options.catchUpOnDraw = ini.GetBool("Tweaks", "bCatchUpOnDraw", false);
    options.syncPowerArmor = ini.GetBool("Tweaks", "bSyncPowerArmor", false);
    options.killTracker = ini.GetBool("Tweaks", "bKillTracker", false);
    auto text = ini.GetString("Companions", "sTeamIgnore", kDefaultIgnore);
    std::lock_guard lock(mutex);
    config.multiple = multiple;
    config.slots = slots;
    config.options = std::move(options);
    if (text != config.ignoreText) {
        std::vector<std::string> errors;
        config.ignored.clear();
        // Entries for plugins that aren't loaded resolve to 0 and are dropped.
        for (const auto& key : ParseList(text, errors))
            if (const auto id = forms::LookupFormID(key.id, key.plugin)) config.ignored.insert(id);
        for (const auto& error : errors) spdlog::warn("companion team: sTeamIgnore: skipped bad entry '{}'", error);
        config.ignoreText = std::move(text);
    }
}

// Each suppressed dismissal is handed to TeamScript on the team quest. If another mod's script replaced it, the dismissed
// companion would be kept from vanilla with nobody to take them back, so the team stays off.
bool TeamScriptBound()
{
    auto* game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    if (!vm || !lightQuest) return false;
    auto& handles = vm->GetObjectHandlePolicy();
    const auto handle = handles.GetHandleForObject(RE::BSScript::GetVMTypeID<RE::TESQuest>(), lightQuest);
    RE::BSTSmartPointer<RE::BSScript::Object> object;
    if (handle == handles.EmptyHandle() || !vm->FindBoundObject(handle, kTeamScript, false, object, false) || !object)
        return false;
    // An older loose PEX can shadow the archive and reject the lead's TEAM action.
    for (auto* type = object->GetTypeInfo(); type && type->Valid(); type = type->GetParent()) {
        const auto* functions = type->GetMemberFuncIter();
        for (std::uint32_t i = 0; functions && i < type->GetNumMemberFuncs(); ++i)
            if (functions[i].func && _stricmp(functions[i].func->GetName().c_str(), "SyncInteraction") == 0) return true;
    }
    return false;
}

struct Dismissed final : RE::IMessageBoxCallback {
    void operator()(std::uint8_t) override {}
};

// Main thread, once a session. Without the team the base game sends the last companion away, and only the log said why.
void WarnOff(std::string text)
{
    static bool warned{};
    Refresh();
    {
        std::lock_guard lock(mutex);
        if (warned || !config.multiple) return;
    }
    warned = true;
    F4SE::GetTaskInterface()->AddUITask([text = std::move(text)] {
        if (auto* manager = RE::MessageMenuManager::GetSingleton())
            manager->Create("", text.c_str(), new Dismissed, RE::WARNING_TYPES::kDefault, "OK");
    });
}

// Main thread.
void CheckTeamScript(bool loading = false)
{
    const bool bound = TeamScriptBound();
    if (bound != teamBound.exchange(bound) || (loading && ready && !bound)) {
        if (bound) spdlog::info("companion team: TeamScript bound on the team quest");
        else spdlog::error("companion team: missing or outdated TeamScript on the team quest; multiple companions off");
    }
}

bool Same(const RE::BSFixedString& text, std::string_view expected)
{
    const std::string_view value{text.c_str()};
    return value.size() == expected.size() && _strnicmp(value.data(), expected.data(), value.size()) == 0;
}

// UCF's copy of FollowersScript adds EXT_GetVersion; the swap guard assumes vanilla's.
bool FollowersReplaced()
{
    auto* game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
    if (!vm || !vm->GetScriptObjectType(RE::BSFixedString{"FollowersScript"}, type) || !type) return false;
    const auto* functions = type->GetMemberFuncIter();
    for (std::uint32_t i = 0; functions && i < type->GetNumMemberFuncs(); ++i)
        if (functions[i].func && Same(functions[i].func->GetName(), "EXT_GetVersion")) return true;
    return false;
}

std::int32_t TakePending(std::monostate, RE::Actor* actor)
{
    if (!actor) return 0;
    std::lock_guard lock(mutex);
    return std::to_underlying(book.Take(actor->GetFormID(), Now()));
}

} // namespace

TeamOptions Options()
{
    Refresh();
    std::lock_guard lock(mutex);
    return config.options;
}

void Dispatch(const char* function, RE::Actor* actor, RE::TESObjectREFR* target, int value)
{
    auto* game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    if (!vm || !lightQuest || !loaded) return;
    const auto handle = vm->GetObjectHandlePolicy().GetHandleForObject(RE::BSScript::GetVMTypeID<RE::TESQuest>(), lightQuest);
    std::vector<RE::BSScript::Variable> values;
    if (actor && !papyrus::PackForm(*vm, RE::BSScript::GetVMTypeID<RE::Actor>(), actor, values.emplace_back())) return;
    if (target && !papyrus::PackForm(*vm, RE::BSScript::GetVMTypeID<RE::TESObjectREFR>(), target, values.emplace_back())) return;
    if (value >= 0) values.emplace_back() = static_cast<std::int32_t>(value);
    vm->DispatchMethodCall(handle, kTeamScript, function, [values](RE::BSScrapArray<RE::BSScript::Variable>& out) {
        out.assign(values.begin(), values.end());
        return true;
    }, RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>{});
}

// Inexact match, so scripts that extend CompanionActorScript (modded companions) count too.
RE::BSTSmartPointer<RE::BSScript::Object> BoundScript(RE::Actor& actor, const char* script)
{
    RE::BSTSmartPointer<RE::BSScript::Object> object;
    auto* game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    if (!vm) return object;
    auto& handles = vm->GetObjectHandlePolicy();
    const auto handle = handles.GetHandleForObject(RE::BSScript::GetVMTypeID<RE::Actor>(), &actor);
    if (handle == handles.EmptyHandle() || !vm->FindBoundObject(handle, script, false, object, false)) object.reset();
    return object;
}

bool IsDog(RE::Actor& actor) { return static_cast<bool>(BoundScript(actor, "DogmeatActorScript")); }

const RE::BSScript::Variable* ScriptVariable(const RE::BSScript::Object& object, const char* name)
{
    for (auto* type = object.GetTypeInfo(); type && type->Valid(); type = type->GetParent()) {
        const auto* variables = type->GetVariableIter();
        const auto* parent = type->GetParent();
        const auto offset = parent ? parent->GetVariableCount() : 0;
        for (std::uint32_t i = 0; i < type->GetNumVariables(); ++i)
            if (variables[i].name == name) return &object.variables[offset + i];
    }
    return nullptr;
}

// Vanilla DismissCompanion skips non-leads, so a light companion who leaves for good is only visible here.
bool LeftPermanently(RE::Actor& actor)
{
    const auto object = BoundScript(actor, "CompanionActorScript");
    const auto* left = object ? ScriptVariable(*object, "HasLeftPlayerPermanently") : nullptr;
    return left && left->is<bool>() && RE::BSScript::get<bool>(*left);
}

namespace {
bool QuestLocked(const RE::Actor& actor)
{
    using Flag = RE::BGSBaseAlias::FLAGS;
    auto* aliases = actor.extraList ? actor.extraList->GetByType<RE::ExtraAliasInstanceArray>() : nullptr;
    if (!aliases) return false;
    RE::BSAutoReadLock guard{aliases->aliasArrayLock};
    return std::ranges::any_of(aliases->aliasArray, [](const auto& instance) {
        return instance.quest != lightQuest && instance.alias &&
            instance.alias->flags.any(Flag::kEssential, Flag::kQuestObject);
    });
}
}

bool Recruitable(RE::Actor& actor)
{
    static auto* settlers = forms::LookupForm<RE::TESFaction>(0x0337F3, "Fallout4.esm");  // WorkshopNPCFaction
    static auto* companions = forms::LookupForm<RE::TESFaction>(0x0A1B85, "Fallout4.esm");  // HasBeenCompanionFaction
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || &actor == player) return false;
    const RecruitFacts facts{
        .enabled = Enabled() && Options().recruitSettlers,
        .settler = settlers && actor.IsInFaction(settlers),
        .member = team::IsMember(actor.GetFormID()) || (actor.niFlags.flags & (1U << 26)),
        .companion = static_cast<bool>(BoundScript(actor, "CompanionActorScript")) ||
            (companions && actor.IsInFaction(companions)),
        .child = actor.IsChild(),
        .hostile = actor.GetHostileToActor(player),
        .dead = actor.IsDead(true) || actor.IsDisabled(),
        .scene = actor.GetCurrentScene() != nullptr,
        .questLocked = QuestLocked(actor),
        .disallowed = disallowed && actor.IsInFaction(disallowed),
        .owned = api::Owns(&actor),
    };
    return CanRecruit(facts);
}

namespace {
bool Waiting(RE::Actor& actor, Role role)
{
    if (role == Role::Parallel && outside::Runs(actor)) return outside::Waiting(actor);
    if (role == Role::Light) return teamWaiting && actor.GetActorValue(*teamWaiting) == 1.0F;
    return followerState && waitCommand && actor.GetActorValue(*followerState) == waitCommand->value;
}

bool InPlayersSpace(const RE::Actor& actor, const RE::TESObjectCELL& cell)
{
    const auto* other = actor.GetParentCell();
    return other && (cell.IsInterior() ? other == &cell : cell.worldSpace && !other->IsInterior() && other->worldSpace == cell.worldSpace);
}

ObjectRefs CatchUpTargets(std::monostate, std::vector<RE::Actor*> followers)
{
    ObjectRefs targets;
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* cell = player ? player->GetParentCell() : nullptr;
    if (!cell || !Enabled()) return targets;
    // A roster member turned down in the first pass (a waiting light companion) stays turned down.
    std::vector<RE::Actor*> considered;
    const auto consider = [&](RE::Actor* actor, Role role) {
        if (!actor || actor == player || std::ranges::find(considered, actor) != considered.end()) return;
        considered.push_back(actor);
        const CatchUpFacts facts{role, Waiting(*actor, role), std::ranges::find(followers, actor) != followers.end(),
            InPlayersSpace(*actor, *cell), actor->IsDead(true), actor->IsDisabled(), InVehicle(*actor)};
        if (ShouldCatchUp(facts)) targets.push_back(actor);
    };
    for (const auto& member : team::Members()) consider(RE::TESForm::GetFormByID<RE::Actor>(member.formID), member.role);
    for (auto* follower : followers) {
        const auto* base = follower ? follower->GetNPC() : nullptr;
        if (follower && !IsIgnored(follower->GetFormID(), base ? base->GetFormID() : 0)) consider(follower, Role::Parallel);
    }
    return targets;
}
}

namespace {
// Right after a swap the roster still shows the old role, so the script checks the live aliases itself.
ObjectRefs StrandedMembers(std::monostate)
{
    static auto* companions = forms::LookupForm<RE::TESFaction>(0x0A1B85, "Fallout4.esm");  // HasBeenCompanionFaction
    ObjectRefs stranded;
    for (const auto& member : team::Members()) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        if (!actor) continue;
        const bool dog = IsDog(*actor);
        // A story scene may need a companion where they are; the timed check takes them afterwards.
        if (!dog && actor->GetCurrentScene()) continue;
        const StrandedFacts facts{
            .companion = dog || BoundScript(*actor, "CompanionActorScript"),
            .teammate = (actor->niFlags.flags & (1U << 26)) != 0,
            .wasCompanion = companions && actor->IsInFaction(companions),
            .owned = api::Owns(actor),
            .held = Holder(*actor) != nullptr,
        };
        if (Stranded(facts)) stranded.push_back(actor);
    }
    return stranded;
}
}

RE::NiPointer<RE::TESObjectREFR> Crosshair()
{
    static REL::Relocation<void**> caster{ids::ViewCaster::Singleton};
    static REL::Relocation<RE::ObjectRefHandle* (*)(void*, RE::ObjectRefHandle*)> pick{ids::ViewCaster::QActivatePickRef};
    if (!*caster) return {};
    RE::ObjectRefHandle handle;
    return pick(*caster, &handle)->get();
}

namespace {
void OrdersKeyPressed()
{
    if (control::Active() || !loaded || !teamBound || !Options().teamOrders) return;
    const auto reference = Crosshair();
    static auto* armor = forms::LookupForm<RE::BGSKeyword>(0x03430B, "Fallout4.esm");
    const bool rollover = reference && (team::IsMember(reference->GetFormID()) || (armor && reference->HasKeyword(armor)) || vehicleorders::Offered(reference.get()));
    if (!gameplayinput::Available(nullptr, false, rollover)) return;
    Dispatch("OrdersAt", nullptr, reference ? reference.get() : RE::PlayerCharacter::GetSingleton());
}

void LeadUnderCrosshair()
{
    const auto reference = Crosshair();
    auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
    TargetFacts facts;
    if (actor) {
        const auto members = team::Members();
        const auto member = std::ranges::find(members, actor->GetFormID(), &team::Member::formID);
        facts = {member != members.end(), member != members.end() ? member->role : Role::Parallel,
            static_cast<bool>(BoundScript(*actor, "CompanionActorScript")), api::Owns(actor) || outside::Runs(*actor),
            actor->IsDead(false), disallowed && actor->IsInFaction(disallowed)};
    }
    switch (ClassifyTarget(facts)) {
    case Target::MakeLead: Dispatch("MakeLead", actor); break;
    case Target::Ally: Notice("$B21_Teams_CantLead", actor->GetFormID()); break;
    case Target::OwnSystem: Notice("$B21_Teams_OwnSystem", actor->GetFormID()); break;
    default: break;
    }
}

void LeadKeyPressed()
{
    if (loaded && gameplayinput::Available() && Enabled()) LeadUnderCrosshair();
}

// Fires after every completed player positioning. One that ExpectArrival announced brings the team along at once.
class Arrival : public RE::BSTEventSink<RE::PositionPlayerEvent> {
    RE::BSEventNotifyControl ProcessEvent(const RE::PositionPlayerEvent& event,
        RE::BSTEventSource<RE::PositionPlayerEvent>*) override
    {
        if (event.type != RE::PositionPlayerEvent::kFinishPositionPlayer || !loaded)
            return RE::BSEventNotifyControl::kContinue;
        if (!ArrivalExpected(arrivalArmedAt.exchange(0.0), Now()) || !Enabled()) {
            landedAt = Now();
            return RE::BSEventNotifyControl::kContinue;
        }
        const auto epoch = generation.load();
        if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask([epoch] {
            if (generation == epoch) Dispatch("CatchUp");
        });
        return RE::BSEventNotifyControl::kContinue;
    }
} arrival;

void SyncLight(RE::Actor& actor, int slot, const TeamOptions& options, bool forming = false)
{
    static auto* profile = forms::LookupForm<RE::ActorValueInfo>(0x81C, kPlugin);
    tweaks::SyncCarry(actor, slot < 0 ? 0.0F :
        tweaks::CarryTarget(actor, static_cast<float>(options.memberCarryBonus), options.packMule));
    if (slot < 0 || options.formation == "normal") formation::Release(actor);
    const float radius = forming ? static_cast<float>(formation::kFollowProfile) :
        slot < 0 || DriveState(actor) || InVehicle(actor) ? 0.0F :
        static_cast<float>(FollowProfile(options.followDistance, options.staggerFollow, slot));
    if (profile && actor.GetBaseActorValue(*profile) != radius) {
        actor.SetBaseActorValue(*profile, radius);
        if (slot >= 0) Dispatch("RefreshFollow", &actor);
    }
}

bool Distant(RE::Actor& actor, Role role, RE::PlayerCharacter& player, const TeamOptions& options, bool claim, bool ordered = false)
{
    const auto* cell = player.GetParentCell();
    if (!cell || role == Role::Parallel || actor.IsDead(true) || actor.IsDisabled() || revive::Downed(actor) ||
        control::Active()) return false;
    const auto diff = actor.GetPosition() - player.GetPosition();
    if (!ordered && role == Role::Light && options.formation != "normal" &&
        formation::NearTarget(actor, options.unstickDistance)) return false;
    const bool busy = Waiting(actor, role) || actor.GetCurrentScene() || actor.IsInCombat() || InVehicle(actor) ||
                      DriveState(actor) || actor.DoGetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal;
    const auto now = Now();
    const auto owned = api::Owns(&actor);
    std::lock_guard lock(mutex);
    auto& last = lastMove[actor.GetFormID()];
    if (!CanUnstick(role, options.unstickLead, owned, InPlayersSpace(actor, *cell), busy, diff.Dot(diff),
        options.unstickDistance, last ? now - last : 10.0)) return false;
    if (claim) last = now;
    return true;
}

bool ClaimMove(std::monostate, RE::Actor* actor, bool ordered)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !actor || !loaded || !Enabled()) return false;
    auto options = Options();
    const bool drawn = Now() - drawnAt.load() < 3.0;
    if (!ordered && !options.unstickMembers && !drawn) return false;
    if (drawn) options.unstickLead = true;
    for (const auto& member : team::Members())
        if (member.formID == actor->GetFormID() && (!ordered || member.role == Role::Light))
            return Distant(*actor, member.role, *player, options, true, ordered);
    return false;
}

// CompanionChange doesn't tell: SetCompanion only overwrites its alias when the newcomer is already in
// CurrentCompanionFaction, and a removed follower mod sends nothing. A swap in progress looks the same for a moment.
void KeepStranded(bool enabled)
{
    static int seconds{};
    const auto members = team::Members();
    const bool any = enabled && std::ranges::any_of(StrandedMembers({}), [&](const auto* who) {
        const auto found = std::ranges::find(members, who->GetFormID(), &team::Member::formID);
        return found != members.end() && found->role == Role::Parallel;
    });
    if (!any) {
        seconds = 0;
        return;
    }
    if (++seconds % 5 == 0) Dispatch("KeepStrandedNow");
}

void LogParallel(const std::vector<team::Member>& members)
{
    static std::map<std::uint32_t, std::string> seen;
    for (const auto& member : members) {
        auto* actor = member.role == Role::Parallel ? RE::TESForm::GetFormByID<RE::Actor>(member.formID) : nullptr;
        if (!actor) continue;
        auto holder = HolderFile(*actor);
        const auto found = seen.find(member.formID);
        if (found != seen.end() && found->second == holder) continue;
        spdlog::info("companion team: {:08X} {} follows outside the team ({})", member.formID, actor->GetDisplayFullName(),
            holder.empty() ? "no other mod found" : holder);
        LogAliasPackages(*actor);
        seen[member.formID] = std::move(holder);
    }
}

void UpdateMembers(const std::vector<team::Member>& members, const SlotFills& fills, RE::PlayerCharacter& player, Clock::time_point now)
{
    const auto options = Options();
    const bool tick = now >= nextUpdate;
    if (!tick && options.formation == "normal") return;
    if (tick) nextUpdate = now + std::chrono::seconds(1);
    const bool check = options.unstickMembers && now >= nextDistanceCheck;
    if (check) nextDistanceCheck = now + std::chrono::seconds(3);
    const bool enabled = Enabled();
    static auto* interaction = forms::LookupForm<RE::BGSPerk>(0x000801, kPlugin);
    if (tick && interaction && (player.GetPerkRank(interaction) > 0) != enabled) Dispatch("SyncInteraction");
    // The RECRUIT activate choice reads it, as a perk condition can't read the TOML.
    static auto* recruit = forms::LookupForm<RE::TESGlobal>(0x00082E, kPlugin);
    if (recruit) recruit->value = enabled && options.recruitSettlers ? 1.0F : 0.0F;
    const auto controlled = control::Actor();
    auto& leader = controlled ? *controlled : static_cast<RE::Actor&>(player);
    const bool form = enabled && options.formation != "normal" && !leader.IsInCombat() &&
        !leader.IsSwimming() && !leader.GetCurrentScene() && !InVehicle(leader) &&
        leader.GetParentCell() && !leader.GetParentCell()->IsInterior();
    if (!form) formation::Reset();
    int rank = 0;
    for (int slot = 0; slot < kMaxSlots; ++slot) {
        const auto id = fills[slot];
        auto* actor = id ? RE::TESForm::GetFormByID<RE::Actor>(id) : nullptr;
        if (!actor) continue;
        const auto found = std::ranges::find(members, id, &team::Member::formID);
        const bool managed = enabled && found != members.end() && found->role == Role::Light && !api::Owns(actor);
        const bool forming = managed && form && actor != &leader && formation::Position(*actor, leader, options, rank);
        SyncLight(*actor, managed ? slot : -1, options, forming);
    }
    if (!tick) return;
    if (enabled && check) {
        for (const auto& member : members)
            if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
                actor && Distant(*actor, member.role, player, options, false)) Dispatch("Unstick", actor);
    }
    KeepStranded(enabled);
    LogParallel(members);
    revive::Update();
    outfits::Update();
    parked::Update();
}

// The game's own "get into that power armor" command: with Papyrus PathToReference followers hardly move, and a frame
// that a script activates for an NPC does nothing. Without a frame it ends the command.
void GetInFrame(std::monostate, RE::Actor* actor, RE::TESObjectREFR* frame)
{
    if (!actor || !actor->currentProcess || !actor->currentProcess->high) return;
    if (frame) {
        static REL::Relocation<void(RE::Actor*, RE::TESObjectREFR*, RE::COMMAND_TYPE)> command{ids::Command::InitiateFavorPackage};
        command(actor, frame, RE::COMMAND_TYPE::kEnter);
        return;
    }
    static REL::Relocation<bool(RE::Actor*)> commanded{ids::Formation::GetCommandState};
    if (commanded(actor)) return;
    actor->currentProcess->SetCommandType(RE::COMMAND_TYPE::kNone);
    actor->currentProcess->high->doingCommand = false;
}

bool Bind(VM* vm)
{
    revive::Bind(vm);
    outfits::Bind(vm);
    parked::Bind(vm);
    ownhome::Bind(vm);
    combatorders::Bind(vm);
    orders::Bind(vm);
    outside::Bind(vm);
    vm->BindNativeMethod(kScript, "InVehicle", +[](std::monostate, RE::Actor* actor) { return actor && InVehicle(*actor); });
    vm->BindNativeMethod(kScript, "Downed", +[](std::monostate, RE::Actor* actor) { return actor && revive::Downed(*actor); });
    vm->BindNativeMethod(kScript, "PowerArmorOrders", +[](std::monostate) { return Options().powerArmorOrders; });
    vm->BindNativeMethod(kScript, "GetInFrame", GetInFrame, false);
    vm->BindNativeMethod(kScript, "TakesOrders", +[](std::monostate, RE::TESObjectREFR* ref) { return vehicleorders::Offered(ref); }, false);
    vm->BindNativeMethod(kScript, "OrderAboard", +[](std::monostate, RE::Actor* actor, RE::TESObjectREFR* vehicle) {
        return actor && vehicle && vehicleorders::OrderAboard(*actor, *vehicle);
    }, false);
    vm->BindNativeMethod(kScript, "ClaimMove", ClaimMove, false);
    vm->BindNativeMethod(kScript, "ClearLight", +[](std::monostate, RE::Actor* actor) {
        if (actor) SyncLight(*actor, -1, {});
    }, false);
    vm->BindNativeMethod(kScript, "Enabled", +[](std::monostate) { return Enabled(); });
    vm->BindNativeMethod(kScript, "CompanionEventsReady", +[](std::monostate) {
        if (loaded && !listening.exchange(true)) spdlog::info("companion team: CompanionChange listener registered");
    });
    vm->BindNativeMethod(kScript, "Slots", +[](std::monostate) { return static_cast<std::int32_t>(Slots()); });
    // UCF's SetCompanion adds the companion to its own slots instead of making them lead.
    vm->BindNativeMethod(kScript, "LeadBlocked", +[](std::monostate) { return replaced.load(); });
    vm->BindNativeMethod(kScript, "TakePending", TakePending);
    vm->BindNativeMethod(kScript, "Notice", +[](std::monostate, std::string key, RE::Actor* actor) {
        Notice(std::move(key), actor ? actor->GetFormID() : 0);
    });
    vm->BindNativeMethod(kScript, "NoticeCount", +[](std::monostate, std::string key, std::int32_t count) {
        if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask([key = std::move(key), count] {
            auto text = i18n::Text(Text(key));
            if (const auto at = text.find("<Count>"); at != std::string::npos) text.replace(at, 7, std::to_string(count));
            RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, true, false);
        });
    });
    vm->BindNativeMethod(kScript, "CatchUpTargets", CatchUpTargets);
    vm->BindNativeMethod(kScript, "StrandedMembers", StrandedMembers);
    vm->BindNativeMethod(kScript, "ExpectArrival", +[](std::monostate) { ExpectArrival(); });
    vm->BindNativeMethod(kScript, "IsOwned", +[](std::monostate, RE::Actor* actor) { return api::Owns(actor); });
    vm->BindNativeMethod(kScript, "CanRecruit", +[](std::monostate, RE::Actor* actor) { return actor && Recruitable(*actor); });
    return true;
}
}

bool Enabled()
{
    if (!ready || !teamBound) return false;
    Refresh();
    std::lock_guard lock(mutex);
    return config.multiple;
}

bool GuardEnabled()
{
    return listening && !replaced && Enabled();
}

int Slots()
{
    if (!ready || !teamBound) return 1;
    Refresh();
    std::lock_guard lock(mutex);
    return config.slots;
}

bool IsIgnored(std::uint32_t reference, std::uint32_t base)
{
    Refresh();
    std::lock_guard lock(mutex);
    const auto& ignored = config.ignored;
    return ignored.contains(reference) || (base && ignored.contains(base));
}

void RecordPending(std::uint32_t actor, Pending pending)
{
    std::lock_guard lock(mutex);
    book.Record(actor, pending, Now());
}

void Notice(std::string key, std::uint32_t actor)
{
    spdlog::info("companion team: notice {} ({:08X})", key, actor);
    auto* tasks = F4SE::GetTaskInterface();
    if (!tasks) return;
    tasks->AddTask([key = std::move(key), actor] {
        std::string text{i18n::Text(Text(key))};
        auto* who = actor ? RE::TESForm::GetFormByID<RE::Actor>(actor) : nullptr;
        const char* name = who ? who->GetDisplayFullName() : nullptr;
        if (key == "$B21_Teams_OwnSystem" && who)
            if (const auto mod = HolderFile(*who); !mod.empty()) {
                text = i18n::Text(Text(kHeldBy));
                if (const auto at = text.find("<Mod>"); at != std::string::npos) text.replace(at, 5, mod);
            }
        if (const auto at = text.find("<Name>"); at != std::string::npos) text.replace(at, 6, name ? name : "");
        RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, true, false);
    });
}

void AfterRoster()
{
    if (!loaded) return;
    // Before the team script checks: the tweaks work for the lead and Dogmeat without the multiple-companion team.
    tweaks::Update(team::Members());
    if (!teamBound) CheckTeamScript();
    // A roster refresh comes four times a second while the game runs: one minute for Papyrus to start the script.
    if (!(teamBound && listening) && ++refreshesOff == 240)
        WarnOff(i18n::Text("Teams is off, so each new companion sends the last one away. Its script is missing or an old copy replaces it: install Teams again and delete old copies in Data/Scripts/B21."));
    if (!teamBound) return;
    // Papyrus can drop calls at PostLoadGame even with a bound script. Wait for its registration acknowledgment.
    if (!listening) {
        const auto now = Clock::now();
        if (now >= nextRestore) {
            if (nextRestore != Clock::time_point{}) spdlog::warn("companion team: retrying Restore after missing registration");
            nextRestore = now + std::chrono::seconds(5);
            Dispatch("Restore");
        }
        return;
    }
    const auto members = team::Members();
    const auto lead = std::ranges::find(members, Role::Lead, &team::Member::role);
    const auto leadID = lead != members.end() ? lead->formID : 0;
    if (AnnounceLead(lastLead, leadID, Enabled())) Notice("$B21_Teams_NowLeads", leadID);
    // A swap can show an empty lead slot for one refresh; keep the last real lead across it.
    if (leadID) lastLead = leadID;
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* cell = player ? player->GetParentCell() : nullptr;
    if (const auto landed = landedAt.load(); landed > 0.0 && cell && Enabled()) {
        const bool arrived = std::ranges::any_of(members, [&](const team::Member& member) {
            auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
            return actor && member.role != Role::Parallel && !Waiting(*actor, member.role) && InPlayersSpace(*actor, *cell);
        });
        if (StragglersDue(landed, Now(), arrived) && landedAt.exchange(0.0) > 0.0) {
            for (const auto& member : members)
                if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID); actor && !InPlayersSpace(*actor, *cell))
                    spdlog::info("companion team: {:08X} did not come through with the player", member.formID);
            Dispatch("CatchUp");
        }
    }
    const auto fills = team::LightFills();
    if (fills != lastFills) {
        for (int slot = 0; slot < kMaxSlots; ++slot)
            if (const auto i = static_cast<std::size_t>(slot); fills[i] != lastFills[i])
                spdlog::info("companion team: slot {} {:08X} -> {:08X}", slot, lastFills[i], fills[i]);
        lastFills = fills;
    }
    const auto count = Slots();
    const bool switchedOff = !Enabled();
    const auto now = Clock::now();
    if (player && cell && !player->IsDead(false)) UpdateMembers(members, fills, *player, now);
    for (int slot = 0; slot < kMaxSlots; ++slot) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(fills[static_cast<std::size_t>(slot)]);
        if (!actor) continue;
        // A vanilla companion in a light slot walked away in game; log what drives them.
        const auto* package = actor->currentProcess ? actor->currentProcess->currentPackage.package : nullptr;
        const auto packageID = package ? package->GetFormID() : 0;
        if (auto& seen = lightPackages[actor->GetFormID()]; seen != packageID) {
            seen = packageID;
            spdlog::info("companion team: slot {} {:08X} runs package {:08X}", slot, actor->GetFormID(), packageID);
            LogAliasPackages(*actor);
        }
        const bool ally = api::Owns(actor);
        // IsDead(false) also counts an essential companion who is only down, and the team sent them home.
        const SlotHealth health{actor->IsDead(true), actor->IsDisabled(), disallowed && actor->IsInFaction(disallowed),
            LeftPermanently(*actor), slot >= count, switchedOff, ally};
        if (!MustLeave(health)) continue;
        auto& last = sentHome[actor->GetFormID()];
        if (now < last + std::chrono::seconds(5)) continue;
        last = now;
        spdlog::info("companion team: slot {} {:08X} leaves (dead {}, disabled {}, disallowed {}, left {}, beyond count {}, "
                     "switched off {})", slot, actor->GetFormID(), health.dead, health.disabled, health.disallowed,
                     health.leftPermanently, health.beyondCount, health.switchedOff);
        if (ally) api::Release(actor);
        else Dispatch("SendHome", actor);
    }
}

void CatchUpOnDraw()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !loaded || !Enabled()) return;
    drawnAt = Now();
    auto options = Options();
    options.unstickLead = true;
    for (const auto& member : team::Members())
        if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
            actor && Distant(*actor, member.role, *player, options, false)) Dispatch("Unstick", actor);
}

void ExpectArrival()
{
    arrivalArmedAt = Now();
}

void CancelArrival()
{
    arrivalArmedAt = 0.0;
}

bool RegisterPapyrus()
{
    auto* papyrus = F4SE::GetPapyrusInterface();
    return papyrus && F4SE::GetTaskInterface() && papyrus->Register(Bind);
}

void Install()
{
    static bool installed{};
    if (installed) return;
    installed = true;
    lightQuest = forms::LookupForm<RE::TESQuest>(0x000800, kPlugin);
    teamWaiting = forms::LookupForm<RE::ActorValueInfo>(0x000803, kPlugin);
    disallowed = forms::LookupForm<RE::TESFaction>(0x075D56, "Fallout4.esm");
    followerState = forms::LookupForm<RE::ActorValueInfo>(0x000344, "Fallout4.esm");
    waitCommand = forms::LookupForm<RE::TESGlobal>(0x02A107, "Fallout4.esm");
    ready = lightQuest && lightQuest->aliases.size() >= 2 * kMaxSlots && teamWaiting &&
        forms::LookupForm<RE::BGSKeyword>(0x000802, kPlugin) && forms::LookupForm<RE::ActorValueInfo>(0x81C, kPlugin);
    orders::Install();
    tweaks::Install();
    vehicleorders::Install();
    outside::Install();
    settings::RegisterHotkeys(forms::LookupForm<RE::BGSPerk>(0x000801, kPlugin), LeadKeyPressed, OrdersKeyPressed);
    if (ready) spdlog::info("companion team: ready");
    else spdlog::error("companion team: missing or outdated B21_Teams.esp, expected the 16-slot quest; multiple companions off");
}

void SavePending(const F4SE::SerializationInterface* serial)
{
    std::lock_guard lock(mutex);
    const auto live = book.Live(Now());
    if (live.empty()) return;
    if (!serial->OpenRecord(kPendingTag, 1)) {
        spdlog::error("companion team: co-save write failed");
        return;
    }
    for (const auto& [actor, pending] : live) {
        const auto value = std::to_underlying(pending);
        serial->WriteRecordData(&actor, sizeof(actor));
        serial->WriteRecordData(&value, sizeof(value));
    }
}

bool LoadPending(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kPendingTag) return false;
    constexpr std::uint32_t kEntry = sizeof(std::uint32_t) + sizeof(std::int32_t);
    if (version != 1 || length % kEntry) {
        spdlog::warn("companion team: unreadable pending record (version {}, {} bytes)", version, length);
        return true;
    }
    std::lock_guard lock(mutex);
    for (std::uint32_t read = 0; read < length; read += kEntry) {
        std::uint32_t saved{};
        std::int32_t value{};
        if (serial->ReadRecordData(&saved, sizeof(saved)) != sizeof(saved) ||
            serial->ReadRecordData(&value, sizeof(value)) != sizeof(value)) break;
        const auto actor = serial->ResolveFormID(saved);
        if (value < 1 || value > 3 || !actor) continue;
        book.Record(*actor, static_cast<Pending>(value), Now());
    }
    return true;
}

void RevertPending()
{
    std::lock_guard lock(mutex);
    book.Clear();
}

void BeforeLoad()
{
    loaded = false;
    listening = false;
    ++generation;
    orders::Clear();
    formation::Reset();
    revive::Clear();
    outfits::Clear();
    parked::Clear();
    tweaks::BeforeLoad();
    nextUpdate = nextDistanceCheck = {};
    arrivalArmedAt = 0.0;
    landedAt = 0.0;
    std::lock_guard lock(mutex);
    lastMove.clear();
    book.Clear();
}

void OnGameLoaded()
{
    ++generation;
    listening = false;
    nextRestore = {};
    refreshesOff = 0;
    loaded = ready.load();
    CheckTeamScript(true);
    if (!ready)
        WarnOff(i18n::Text("Teams is off, so each new companion sends the last one away. B21_Teams.esp is missing, disabled or from another version: enable it in your mod manager, or install Teams again."));
    lastLead = 0;
    lastFills = {};
    sentHome.clear();
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (watchedPlayer != player) {
        if (watchedPlayer) static_cast<RE::BSTEventSource<RE::PositionPlayerEvent>*>(watchedPlayer)->UnregisterSink(&arrival);
        watchedPlayer = player;
        if (player) static_cast<RE::BSTEventSource<RE::PositionPlayerEvent>*>(player)->RegisterSink(&arrival);
    }
    // Mod managers and manual installs leave these behind, and a loose script wins over the game's own.
    for (const char* script : {"FollowersScript", "CompanionActorScript", "DogmeatActorScript"}) {
        std::error_code error;
        if (std::filesystem::exists(std::format("Data/Scripts/{}.pex", script), error))
            spdlog::warn("companion team: a loose Data/Scripts/{}.pex replaces the game's own; if recruiting misbehaves, find "
                         "the mod it belongs to", script);
    }
    if (!replaced && FollowersReplaced()) {
        replaced = true;
        spdlog::warn("companion team: FollowersScript is Unlimited Companion Framework's (EXT_GetVersion); the swap "
                     "guard is off and TeamScript takes over UCF's companions");
    }
}
namespace {
const B21Vehicles_Api* Vehicles()
{
    static const auto* vehicles = fusionframework::api::Find<B21Vehicles_Api>(kB21VehiclesApi);
    return FUSIONFRAMEWORK_API_HAS(vehicles, riding) ? vehicles : nullptr;
}

// Without B21_Vehicles' API (a build before it), "seated with the drive order" stands for driving: it seats its NPC
// drivers as furniture, so a member with the order sitting on a chair reads as driving there.
bool SeatedDriver(RE::Actor& actor, bool ordered)
{
    return ordered && actor.DoGetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSitting;
}
}

int DriveState(RE::Actor& actor)
{
    static auto* drives = forms::LookupForm<RE::ActorValueInfo>(0x000811, "B21_Teams.esp");
    const bool ordered = drives && actor.GetActorValue(*drives) == 1.0F;
    bool driving = false;
    if (const auto* vehicles = Vehicles()) {
        B21Vehicles_Riding riding{};
        driving = vehicles->riding(actor.GetFormID(), &riding) && riding.seat == B21Vehicles_Driver;
    } else {
        driving = SeatedDriver(actor, ordered);
    }
    return driving ? 2 : ordered ? 1 : 0;
}

bool Holding(RE::Actor& actor, Role role) { return Waiting(actor, role); }

bool InVehicle(RE::Actor& actor)
{
    if (const auto* vehicles = Vehicles()) return vehicles->riding(actor.GetFormID(), nullptr);
    return DriveState(actor) == 2;
}
}
