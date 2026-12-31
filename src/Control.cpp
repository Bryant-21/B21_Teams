#include "pch.h"
#include "Control.h"
#include "ControlActions.h"
#include "ControlAim.h"
#include "ControlArms.h"
#include "ControlHead.h"
#include "ControlRules.h"
#include "Formation.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "GameIDs.h"
#include "GameplayInput.h"
#include "Revive.h"
#include "TeamRoster.h"
#include "UiText.h"
#include "fusionframework/CrosshairPick.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/PlayerUpdate.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>

namespace b21teams::control {
static void Begin(RE::Actor& who);

namespace {
using companionteam::Role;
RE::ActorHandle target, fromMenu;
RE::BSTSmartPointer<RE::BSInputEnableLayer> layer;
bool restoreFirst{}, wasWaiting{}, installed{}, firstPerson{};
std::atomic_bool active{}, toggleRequested{};
RE::NiPoint2 savedRotation{};
float lookPitch{}, lookYaw{};
bool following{};
float nextPath{};
RE::NiPoint3 lastGoal{};

// Fallout applies Vertibird zoom to every non-player camera target.
struct CameraDistance {
    RE::Setting* setting{};
    float original{}, applied{};

    void Match(const char* vehicle, const char* onFoot)
    {
        auto* normal = RE::GetINISetting(onFoot);
        setting = normal ? RE::GetINISetting(vehicle) : nullptr;
        if (!setting) return;
        original = setting->GetFloat();
        applied = normal->GetFloat() + 165.0F;
        setting->SetFloat(applied);
    }

    void Restore()
    {
        if (setting && setting->GetFloat() == applied) setting->SetFloat(original);
        setting = nullptr;
    }
} nearest, farthest;

using UpdateFn = void (*)(RE::ThirdPersonState*, RE::BSTSmartPointer<RE::TESCameraState>&);
using LookFn = void (*)(RE::ThirdPersonState*, const RE::NiPoint2&);
UpdateFn previousUpdate{};
LookFn previousLook{};
std::atomic_bool playerPicked{};
std::atomic_uint castSkips{}, assistSkips{};
float playerPickedFor{};

RE::TESObjectREFR* PickReference(RE::TESObjectREFR* reference, fusionframework::crosshair::Cast cast)
{
    if (!active || !reference || cast != fusionframework::crosshair::Cast::kActivate) return reference;
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (reference == player) {
        playerPicked = true;
        return reference;
    }
    // The activate pick drops the player, so the driven member is passed off as the player.
    if (reference != Actor().get()) return reference;
    ++castSkips;
    return player;
}

using AtADistanceFn = bool (*)(RE::PlayerCharacter*, RE::TESObjectREFR*);
AtADistanceFn originalAtADistance{};

// With nothing under the cast, the pick falls back to the aim-assist actor if this accepts it.
bool AtADistance(RE::PlayerCharacter* player, RE::TESObjectREFR* reference)
{
    if (active && reference && reference == Actor().get()) {
        ++assistSkips;
        return false;
    }
    return originalAtADistance(player, reference);
}

// TEMP pick probe: remove once the driven member is confirmed untargetable in game.
void ProbePick(const RE::Actor& actor)
{
    static std::chrono::steady_clock::time_point last;
    const auto now = std::chrono::steady_clock::now();
    if (now - last < std::chrono::seconds(1)) return;
    last = now;
    const auto cast = castSkips.exchange(0), assist = assistSkips.exchange(0);
    const auto picked = companionteam::Crosshair();
    if (picked.get() == &actor || cast || assist)
        spdlog::info("pick probe: member still picked {}, skipped from the cast {} and from aim assist {} times",
            picked.get() == &actor, cast, assist);
}

void InstallPick()
{
    fusionframework::hooks::Install({ids::Control::CanActivateAtADistance, reinterpret_cast<void*>(&AtADistance),
                                        reinterpret_cast<void**>(&originalAtADistance)},
        "team control pick");
    if (!fusionframework::crosshair::AddFilter(50, PickReference))
        spdlog::warn("team control: no crosshair pick; the controlled member stays targetable");
}

RE::PlayerCamera* OwnedCamera(RE::ThirdPersonState* state)
{
    if (!Active()) return nullptr;
    auto* camera = RE::PlayerCamera::GetSingleton();
    return camera && camera->currentState.get() == state && camera->cameraTarget == target ? camera : nullptr;
}

void Look(RE::ThirdPersonState* state, const RE::NiPoint2& input)
{
    if (!OwnedCamera(state)) return previousLook(state, input);
    const bool absolute = state->wasUsingScreenSpaceLastFrame;
    state->freeRotation = {absolute ? lookYaw : 0.0F, lookPitch};
    previousLook(state, input);
    auto actor = Actor();
    if (!actor) return;
    // Drawing the player's weapon disables free rotation, even for an NPC camera target.
    if (state->freeRotationEnabled) {
        lookYaw = ViewYaw(lookYaw, state->freeRotation.x, absolute);
    } else {
        static auto* speed = RE::GetINISetting("fFreeRotationSpeed:Camera");
        if (speed) {
            const float rate = speed->GetFloat() * RE::BSTimer::GetSingleton()->realTimeDelta;
            lookYaw += input.x * rate;
            state->freeRotation.y = lookPitch - input.y * rate;
        }
    }
    if (firstPerson || !absolute || actor->GetWeaponMagicDrawn()) {
        actor->SetHeading(lookYaw);
        lookYaw = actor->GetHeading();
    }
    state->freeRotation.x = absolute ? lookYaw : 0.0F;
    state->currentYaw = state->targetYaw = lookYaw;
    static REL::Relocation<void(RE::Actor*, float)> setLooking{ids::Control::SetLooking};
    setLooking(actor.get(), state->freeRotation.y);
    state->freeRotation.y = lookPitch = actor->data.angle.x;
}

// TEMP camera probe: remove once the first-person camera position is confirmed in game.
void ProbeCamera(std::chrono::steady_clock::time_point& last, const char* stage, RE::Actor* actor,
    const RE::NiPoint3& engine, const RE::NiAVObject* node)
{
    const auto now = std::chrono::steady_clock::now();
    if (now - last < std::chrono::seconds(1)) return;
    last = now;
    static REL::Relocation<float(const RE::Actor*)> height{ids::Control::EyeLevel};
    auto* root = actor ? actor->Get3D(false) : nullptr;
    const auto* head = root ? root->GetObjectByName(RE::BSFixedString("HEAD")) : nullptr;
    const auto* render = RE::Main::WorldRootCamera();
    const RE::NiPoint3 zero{}, feet = root ? root->world.translate : zero, eye = head ? head->world.translate : zero,
        placed = node ? node->world.translate : zero, drawn = render ? render->world.translate : zero;
    spdlog::info("camera probe [{}]: engine ({:.0f} {:.0f} {:.0f}) root node ({:.0f} {:.0f} {:.0f}) render camera "
                 "({:.0f} {:.0f} {:.0f}) actor feet ({:.0f} {:.0f} {:.0f}) HEAD ({:.0f} {:.0f} {:.0f}) eye level {:.1f} "
                 "heading {:.2f}",
        stage, engine.x, engine.y, engine.z, placed.x, placed.y, placed.z, drawn.x, drawn.y, drawn.z, feet.x, feet.y,
        feet.z, eye.x, eye.y, eye.z, actor ? height(actor) : 0.0F, actor ? actor->GetHeading() : 0.0F);
}

void UpdateView(RE::ThirdPersonState* state, RE::BSTSmartPointer<RE::TESCameraState>& next)
{
    if (!OwnedCamera(state)) return previousUpdate(state, next);
    // Camera-node offsets use the player skeleton and can pull the camera back to the player's body.
    static auto* animations = RE::GetINISetting("bApplyCameraNodeAnimations:Camera");
    const bool animated = animations && animations->GetBinary();
    if (animated) animations->SetBinary(false);
    previousUpdate(state, next);
    if (animated) animations->SetBinary(true);
    if (!firstPerson) {
        auto* camera = OwnedCamera(state);
        if (auto actor = Actor(); actor && camera && camera->cameraRoot) UpdateAim(*actor, *camera->cameraRoot);
        return;
    }
    static std::chrono::steady_clock::time_point skipped, placed;
    const auto engine = state->translation;
    auto* camera = OwnedCamera(state);
    auto actor = Actor();
    if (!camera || !camera->cameraRoot || (next && next.get() != state))
        return ProbeCamera(skipped, camera ? (camera->cameraRoot ? "skipped: next state" : "skipped: no root") : "skipped: not owned",
            actor.get(), engine, camera ? camera->cameraRoot.get() : nullptr);
    auto* root = actor ? actor->Get3D(false) : nullptr;
    if (!root) return ProbeCamera(skipped, "skipped: no 3D", actor.get(), engine, camera->cameraRoot.get());
    auto* node = camera->cameraRoot.get();
    // The head runs up to a metre ahead of the actor's root while moving or aiming, so the eyes follow the HEAD bone.
    static const RE::BSFixedString headName("HEAD");
    if (const auto* head = root->GetObjectByName(headName)) {
        constexpr float kAhead = 6.0F;
        state->translation = head->world.translate;
        state->translation.x += kAhead * std::sin(lookYaw);
        state->translation.y += kAhead * std::cos(lookYaw);
    } else {
        static REL::Relocation<float(const RE::Actor*)> height{ids::Control::EyeLevel};
        state->translation = root->world.translate;
        state->translation.z += height(actor.get());
    }
    node->local.translate = state->translation;
    HideHead(*actor);
    RE::NiUpdateData update{};
    node->Update(update);
    UpdateAim(*actor, *node);
    PlaceArms(*node);
    ProbeCamera(placed, "placed", actor.get(), engine, node);
}

// Robots, super mutants and creatures have no first-person view; humans, ghouls and synths do.
bool HasEyeView(RE::Actor& actor)
{
    static const std::array kinds{forms::LookupForm<RE::BGSKeyword>(0x02CB72, "Fallout4.esm"),
        forms::LookupForm<RE::BGSKeyword>(0x0EAFB7, "Fallout4.esm"), forms::LookupForm<RE::BGSKeyword>(0x10C3CE, "Fallout4.esm")};
    return std::ranges::any_of(kinds, [&](auto* kind) { return kind && actor.HasKeyword(kind); });
}

bool Driven(RE::Actor& actor)
{
    static REL::Relocation<bool(RE::MovementControllerNPC*)> get{ids::Control::Driven};
    return actor.movementController && get(actor.movementController.get());
}

void Drive(RE::Actor& actor, bool enable)
{
    static REL::Relocation<void(RE::MovementControllerNPC*)> manual{ids::Control::SetControlsDriven};
    static REL::Relocation<void(RE::MovementControllerNPC*)> ai{ids::Control::SetAIDriven};
    if (auto* movement = actor.movementController.get()) (enable ? manual : ai)(movement);
}

void CameraTarget(RE::PlayerCamera& camera, RE::Actor& actor)
{
    static REL::Relocation<void(RE::PlayerCamera*, RE::Actor*)> set{ids::Control::SetCameraTarget};
    set(&camera, &actor);
}

bool Restrict(bool on)
{
    auto* input = RE::BSInputEnableManager::GetSingleton();
    if (on && (!input || !input->AllocateNewLayer(layer, "B21_Teams") || !layer)) return false;
    if (input && layer) {
        using Flag = RE::UserEvents::USER_EVENT_FLAG;
        using Other = RE::OtherInputEvents::OTHER_EVENT_FLAG;
        constexpr auto script = RE::UserEvents::SENDER_ID::kScript;
        for (auto flag : {Flag::kMenu, Flag::kPOVSwitch, Flag::kWheelZoom, Flag::kVATS})
            input->EnableUserEvent(layer->layerID, flag, !on, script);
        for (auto flag : {Other::kFavorites, Other::kJournalTabs, Other::kFastTravel})
            input->EnableOtherEvent(layer->layerID, flag, !on, script);
    }
    if (!on) layer.reset();
    return true;
}

bool Scripted(const RE::PlayerCharacter& player)
{
    return player.aiControlledPackage || player.aiControlledFromPos || player.aiControlledToPos;
}

bool Ready(RE::Actor& who)
{
    return who.movementController && who.Get3D() && !who.IsDead(false) && !who.IsDisabled() && !who.IsDeleted() &&
        !revive::Downed(who) && !who.GetCurrentScene() && !companionteam::InVehicle(who) &&
        who.DoGetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal;
}

bool Nearby(RE::Actor& who, RE::PlayerCharacter& player)
{
    const auto* here = player.GetParentCell();
    const auto* there = who.GetParentCell();
    const auto delta = who.GetPosition() - player.GetPosition();
    return here && there && InRange(here->IsInterior(), here == there,
        !there->IsInterior() && here->worldSpace && here->worldSpace == there->worldSpace, delta.Dot(delta));
}

Role CurrentRole(RE::Actor& who)
{
    const auto members = team::Members();
    const auto found = std::ranges::find(members, who.GetFormID(), &team::Member::formID);
    return found == members.end() ? Role::Parallel : found->role;
}

bool Eligible(RE::Actor& who, Role role)
{
    static REL::Relocation<bool(RE::Actor*)> commanded{ids::Formation::GetCommandState};
    return Ready(who) && (who.niFlags.flags & 2u) && !companionteam::DriveState(who) &&
        CanDrive(role, api::Owns(&who), (who.niFlags.flags & (1u << 26)) != 0, commanded(&who));
}

void Return(bool hold)
{
    auto actor = Actor();
    auto* player = RE::PlayerCharacter::GetSingleton();
    const bool wait = hold || wasWaiting;
    Stop();
    if (wait && actor && player && Ready(*actor)) companionteam::Dispatch("MemberOrder", actor.get(), player, 1);
}

void StopFollowing(RE::PlayerCharacter* player)
{
    if (following && player && !Scripted(*player) && !Driven(*player) && player->movementController &&
        player->actorMover && player->GetCurrentActorMover() == player->actorMover)
        player->ClearPath();
    following = false;
    nextPath = 0;
}

void Follow(RE::PlayerCharacter& player, RE::Actor& leader, float delta)
{
    if (delta <= 0 || (nextPath -= delta) > 0 || !player.actorMover || player.GetCurrentActorMover() != player.actorMover) return;
    nextPath = 0.35F;
    const auto goal = leader.GetPosition();
    const auto offset = goal - player.GetPosition();
    const auto moved = goal - lastGoal;
    const float distanceSquared = offset.Dot(offset);
    if (following && distanceSquared < 150.0F * 150.0F) {
        StopFollowing(&player);
    } else if (NeedsPath(distanceSquared, moved.Dot(moved), following, following && player.IsPathingComplete())) {
        player.SetPathfindingGoal(&leader, 130.0F);
        following = true;
        lastGoal = goal;
    }
}

void Update(RE::PlayerCharacter* player, float delta)
{
    // The paused orders menu releases its input layer asynchronously.
    if (fromMenu && delta > 0) {
        auto selected = fromMenu.get();
        fromMenu.reset();
        if (selected) Begin(*selected);
        return;
    }
    if (!target) return;
    auto actor = Actor();
    auto* camera = RE::PlayerCamera::GetSingleton();
    auto* ui = RE::UI::GetSingleton();
    if (!companionteam::Options().betaTeamControl || !player || !actor || !Ready(*player) || Scripted(*player) || Driven(*player) || !Driven(*actor) ||
        !camera || camera->pipboyMode || camera->cameraTarget != target || !camera->QCameraEquals(RE::CameraState::k3rdPerson) ||
        !ui || ui->menuMode || ui->itemMenuMode.load_unchecked() || !companionteam::Enabled() ||
        !Eligible(*actor, CurrentRole(*actor))) {
        Stop();
    } else if (!Nearby(*actor, *player)) {
        Stop();
        RE::SendHUDMessage::ShowHUDMessage(i18n::Text("Too far from your character. Control returned.").c_str(), nullptr, true, false);
    } else {
        if (toggleRequested.exchange(false) && HasEyeView(*actor)) {
            firstPerson = !firstPerson;
            if (!firstPerson) {
                RestoreHead();
                HideArms();
            }
        }
        if (firstPerson) MirrorWeapon(*actor);
        ReadyGun(*actor, delta);
        ProbePick(*actor);
        if (playerPicked.exchange(false)) {
            if (playerPickedFor <= 0)
                RE::SendHUDMessage::ShowHUDMessage(i18n::Text("Activate to return to your character.").c_str(), nullptr, true, false);
            playerPickedFor = 0.25F;
        } else {
            playerPickedFor -= delta;
        }
        Follow(*player, *actor, delta);
    }
}
}

bool Active() { return active.load(); }

bool LookingAtPlayer() { return Active() && playerPickedFor > 0; }

void ToggleView()
{
    if (Active()) toggleRequested = true;
}

RE::NiPointer<RE::Actor> Actor()
{
    return target ? target.get() : nullptr;
}

void Stop()
{
    fromMenu.reset();
    if (!target) return;
    auto actor = Actor();
    const auto handle = target;
    active = false;
    toggleRequested = false;
    playerPicked = false;
    playerPickedFor = 0;
    ClearAim();
    RestoreHead();
    HideArms();
    target.reset();
    formation::Reset();
    nearest.Restore();
    farthest.Restore();
    EndActions(actor.get());
    if (actor && Driven(*actor)) Drive(*actor, false);
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* camera = RE::PlayerCamera::GetSingleton();
    StopFollowing(player);
    if (player && !Scripted(*player) && !Driven(*player)) Drive(*player, true);
    Restrict(false);
    if (player && camera && camera->cameraTarget == handle) {
        CameraTarget(*camera, *player);
        if (auto third = camera->GetState<RE::ThirdPersonState>()) third->freeRotation = savedRotation;
        if (restoreFirst && camera->QCameraEquals(RE::CameraState::k3rdPerson)) {
            static REL::Relocation<void(RE::PlayerCamera*)> first{ids::Control::FirstPerson};
            first(camera);
        } else if (camera->QCameraEquals(RE::CameraState::k3rdPerson)) {
            camera->SetState(camera->GetState<RE::ThirdPersonState>().get());
        }
    }
    spdlog::info("team control: returned to player from {:08X}", actor ? actor->GetFormID() : 0);
}

void AfterMenu(RE::Actor& who)
{
    if (!target) fromMenu = RE::BSPointerHandleManagerInterface<RE::Actor>::GetHandle(&who);
}

static void Begin(RE::Actor& who)
{
    if (target) return;
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* camera = RE::PlayerCamera::GetSingleton();
    const auto role = CurrentRole(who);
    const auto next = RE::BSPointerHandleManagerInterface<RE::Actor>::GetHandle(&who);
    if (!installed || !next || !player || !camera || !companionteam::Enabled() || !Ready(*player) || Scripted(*player) ||
        !Driven(*player) || !Eligible(who, role) || Driven(who) || !Nearby(who, *player) || camera->pipboyMode ||
        camera->cameraTarget != RE::PlayerCharacter::GetPlayerHandle() ||
        !(camera->QCameraEquals(RE::CameraState::kFirstPerson) || camera->QCameraEquals(RE::CameraState::k3rdPerson)) ||
        !gameplayinput::Available(nullptr, false, true) || !Restrict(true)) {
        companionteam::Notice("$B21_Teams_Busy", who.GetFormID());
        return;
    }
    target = next;
    formation::Reset();
    wasWaiting = companionteam::Holding(who, role);
    restoreFirst = camera->QCameraEquals(RE::CameraState::kFirstPerson);
    firstPerson = restoreFirst && HasEyeView(who);
    auto state = camera->GetState<RE::ThirdPersonState>();
    savedRotation = state->freeRotation;
    Drive(*player, false);
    Drive(who, true);
    nearest.Match("fVertibirdVanityModeMinDist:Camera", "fVanityModeMinDist:Camera");
    farthest.Match("fVertibirdVanityModeMaxDist:Camera", "fVanityModeMaxDist:Camera");
    CameraTarget(*camera, who);
    if (restoreFirst) {
        static REL::Relocation<void(RE::PlayerCamera*)> third{ids::Control::ThirdPerson};
        third(camera);
    } else {
        camera->SetState(state.get());
    }
    if (!Driven(who) || Driven(*player) || camera->cameraTarget != target || !camera->QCameraEquals(RE::CameraState::k3rdPerson)) {
        Stop();
        companionteam::Notice("$B21_Teams_Busy", who.GetFormID());
        return;
    }
    lookPitch = who.data.angle.x;
    state->freeRotation = {0.0F, lookPitch};
    state->currentYaw = state->targetYaw = lookYaw = who.data.angle.z;
    active = true;
    spdlog::info("team control: controlling {:08X}, waiting {}, first person {}", who.GetFormID(), wasWaiting, restoreFirst);
    RE::SendHUDMessage::ShowHUDMessage(i18n::Text("Hold Reload to return to your character.").c_str(), nullptr, true, false);
}

void SwitchPressed()
{
    if (target) Return(false);
    else if (!companionteam::Options().betaTeamControl) return;
    else if (const auto ref = companionteam::Crosshair())
        if (auto* actor = ref->As<RE::Actor>(); actor && team::IsMember(actor->GetFormID())) Begin(*actor);
}

void HoldPressed()
{
    if (target) Return(true);
}

void Install()
{
    if (previousUpdate) return;
    installed = InstallActions();
    InstallPick();
    InstallAim();
    InstallArms();
    REL::Relocation<std::uintptr_t> third{RE::VTABLE::ThirdPersonState[0]};
    previousLook = reinterpret_cast<const LookFn*>(third.address())[0x15];
    previousUpdate = reinterpret_cast<const UpdateFn*>(third.address())[0x0B];
    third.write_vfunc(0x15, &Look);
    third.write_vfunc(0x0B, &UpdateView);
    fusionframework::player::BeforeUpdate(490, Update);
}
}
