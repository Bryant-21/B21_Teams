#include "pch.h"
#include "ControlActions.h"
#include "Control.h"
#include "GameIDs.h"
#include "fusionframework/InputHandlers.h"

#include <string_view>
#include <utility>

namespace b21teams::control {
namespace {
using Action = RE::DEFAULT_OBJECT;

// Keep a button captured through its release, even when the hold itself ended control.
struct Press {
    bool held{};

    bool Consume(RE::ButtonEvent& event)
    {
        if (event.QJustPressed()) held = false;
        if (!Active() && !held) return false;
        held = event.QPressed();
        event.handled = RE::InputEvent::HANDLED_RESULT::kStop;
        return true;
    }
};

Press primary, secondary, ready, melee, activate;
struct Attacks {
    std::uint32_t actor{};
    bool firing{};
    Action releaseAim{};
} attacks;
RE::HighProcessData* heldWeapon{};

bool Usable(RE::Actor& actor)
{
    return &actor != RE::PlayerCharacter::GetSingleton() && actor.currentProcess && actor.Get3D() &&
        !actor.IsDisabled() && !actor.IsDeleted() && !actor.IsDead(false);
}

bool Perform(RE::Actor& actor, Action type)
{
    // The index overload resolves the default action inside the game. AE has no standalone manager getter.
    static REL::Relocation<bool(RE::Actor*, std::uint32_t, RE::TESObjectREFR*)> perform{ids::Control::PerformAction};
    return perform(&actor, static_cast<std::uint32_t>(type), nullptr);
}

bool Drawn(RE::Actor& actor)
{
    // An idle NPC otherwise starts holstering during the draw animation.
    if (auto* high = actor.currentProcess->high; high && !high->weaponAlertDrawn) {
        high->weaponAlertDrawn = true;
        heldWeapon = high;
    }
    if (actor.weaponState == RE::WEAPON_STATE::kDrawn) return true;
    if (actor.weaponState == RE::WEAPON_STATE::kSheathed) actor.DrawWeaponMagicHands(true);
    return false;
}

bool Attack(void*, RE::ButtonEvent& event)
{
    const std::string_view name = event.strUserEvent.c_str();
    const bool fire = name == "PrimaryAttack";
    if (!fire && name != "SecondaryAttack") {
        if (!Active()) return false;
        EndActions(Actor().get());
        return true;
    }
    if (!(fire ? primary : secondary).Consume(event)) return false;
    // The press that draws the weapon keeps trying to aim while it is held.
    const bool aiming = !fire && event.QPressed() && attacks.releaseAim == Action{};
    if (event.QHeldDown() && !aiming) return true;
    auto actor = Actor();
    if (!actor || !Usable(*actor)) return true;
    if (attacks.actor != actor->GetFormID()) attacks = {actor->GetFormID()};
    if (!event.QPressed()) {
        if (fire && std::exchange(attacks.firing, false)) Perform(*actor, Action::kActionRightRelease);
        if (!fire && attacks.releaseAim != Action{}) Perform(*actor, std::exchange(attacks.releaseAim, Action{}));
        return true;
    }
    if (event.disabled || (!event.QJustPressed() && !aiming) || !Drawn(*actor)) return true;

    // Vanilla picks the attack from the player's weapon, which may differ from the companion's.
    static REL::Relocation<Action(RE::Actor*)> attack{ids::Control::GetAttackAction};
    const auto action = attack(actor.get());
    if (fire) {
        attacks.firing = Perform(*actor, action) && action != Action::kActionFireSingle;
    } else {
        const bool block = action == Action::kActionRightAttack;
        if (Perform(*actor, block ? Action::kActionLeftAttack : Action::kActionSighted))
            attacks.releaseAim = block ? Action::kActionLeftRelease : Action::kActionSightedRelease;
    }
    return true;
}

bool ReadyWeapon(void*, RE::ButtonEvent& event)
{
    if (!ready.Consume(event)) return false;
    if (!Active() || event.disabled) return true;
    if (event.QHeldDown(1.0F) || event.QReleased(1.0F)) {
        SwitchPressed();
    } else if (event.QReleased()) {
        auto actor = Actor();
        if (!actor || !Usable(*actor)) return true;
        const bool drawn = Drawn(*actor);
        const bool started = drawn && Perform(*actor, Action::kActionReload);
        // TEMP reload probe: remove once reloading is confirmed in game.
        spdlog::info("reload probe: {:08X} drawn {} reload started {} weapon state {} gun state {}", actor->GetFormID(), drawn,
            started, static_cast<int>(actor->weaponState), static_cast<int>(actor->gunState));
    }
    return true;
}

bool MeleeThrow(void*, RE::ButtonEvent& event)
{
    return melee.Consume(event);
}

bool Activate(void*, RE::ButtonEvent& event)
{
    if (!activate.Consume(event)) return false;
    if (Active() && !event.disabled && event.QJustPressed() && LookingAtPlayer()) SwitchPressed();
    return true;
}

class ViewInput final : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton &&
            (Active() || pov.held || zoomIn.held || zoomOut.held);
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        // The takeover layer disables vanilla POV and zoom. The raw name still honors remapped controls.
        const std::string_view name = event->QRawUserEvent().c_str();
        Press* press;
        if (name == "TogglePOV") press = &pov;
        else if (name == "ZoomIn") press = &zoomIn;
        else if (name == "ZoomOut") press = &zoomOut;
        else return;
        auto& taken = *const_cast<RE::ButtonEvent*>(event);
        if (!press->Consume(taken)) return;
        taken.disabled = true;
        if (press == &pov && taken.QJustPressed()) ToggleView();
    }

private:
    Press pov, zoomIn, zoomOut;
};
}

void EndActions(RE::Actor* actor)
{
    auto* high = std::exchange(heldWeapon, nullptr);
    const auto held = std::exchange(attacks, Attacks{});
    if (!actor) return;
    if (high && actor->currentProcess && actor->currentProcess->high == high) high->weaponAlertDrawn = false;
    if (held.actor != actor->GetFormID() || !Usable(*actor)) return;
    if (held.firing) {
        // Releasing a charged shot would fire it after the player gave up control.
        Perform(*actor, Action::kActionRightInterrupt);
        actor->ClearAttackStates();
    }
    if (held.releaseAim != Action{}) Perform(*actor, held.releaseAim);
}

bool InstallActions()
{
    using namespace fusionframework::input;
    static ViewInput view;
    RegisterFront(&view);
    // Run before the order-zero player spell and weapon handlers.
    return AddButtonHandler(Button::kAttackBlock, -100, Attack) &&
        AddButtonHandler(Button::kReadyWeapon, -100, ReadyWeapon) &&
        AddButtonHandler(Button::kMeleeThrow, -100, MeleeThrow) &&
        AddButtonHandler(Button::kActivate, -100, Activate);
}
}
