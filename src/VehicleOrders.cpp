#include "pch.h"
#include "VehicleOrders.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "GameIDs.h"
#include "TeamRoster.h"
#include "UiText.h"

#include "fusionframework/Api.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/contracts/B21Vehicles.h"

#include <array>

namespace b21teams::vehicleorders {
namespace {
const B21Vehicles_Api* Vehicles()
{
    static const auto* vehicles = fusionframework::api::Find<B21Vehicles_Api>(kB21VehiclesApi);
    return FUSIONFRAMEWORK_API_HAS(vehicles, orderedInto) ? vehicles : nullptr;
}

// The member the player is commanding, if the team may order them.
RE::NiPointer<RE::Actor> Commanded()
{
    const auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !player->actorDoingPlayerCommand) return {};
    const auto actor = player->actorDoingPlayerCommand.get();
    if (!actor || !companionteam::Enabled() || api::Owns(actor.get())) return {};
    const auto roster = team::Members();
    const auto found = std::ranges::find(roster, actor->GetFormID(), &team::Member::formID);
    using companionteam::Role;
    return found != roster.end() && (found->role == Role::Light || found->role == Role::Lead) ? actor : nullptr;
}

// Close to it, activating a vehicle in Command mode would seat the player.
using CloseEnoughFn = bool (*)(RE::PlayerCharacter*, const RE::TESObjectREFR*);
CloseEnoughFn originalCloseEnough{};
bool CloseEnough(RE::PlayerCharacter* player, const RE::TESObjectREFR* ref)
{
    if (ref && player->actorDoingPlayerCommand && Offered(ref) && Commanded()) return false;
    return originalCloseEnough(player, ref);
}

using CommandTextFn = const char* (*)(RE::COMMAND_TYPE, RE::TESObjectREFR*);
CommandTextFn originalCommandText{};
const char* CommandText(RE::COMMAND_TYPE type, RE::TESObjectREFR* ref)
{
    if (!Offered(ref) || !Commanded()) return originalCommandText(type, ref);
    static RE::BSFixedString text;
    text = i18n::Text("Get in").c_str();
    return text.c_str();
}

using FavorFn = void (*)(RE::Actor*, RE::TESObjectREFR*, RE::COMMAND_TYPE);
FavorFn originalFavor{};
void Favor(RE::Actor* actor, RE::TESObjectREFR* ref, RE::COMMAND_TYPE type)
{
    // B21_Vehicles walks those already ordered there with the same command.
    if (!Offered(ref) || Commanded().get() != actor || Vehicles()->orderedInto(actor->GetFormID()) == ref->GetFormID()) return originalFavor(actor, ref, type);
    spdlog::info("vehicle orders: {:08X} commanded into {:08X} (command {})", actor->GetFormID(), ref->GetFormID(), std::to_underlying(type));
    companionteam::Dispatch("OrderVehicle", actor, ref);
    // For the line with which they agree; OrderVehicle ends it.
    if (auto* process = actor->currentProcess; process && process->high) process->high->doingCommand = true;
}
}

bool Available() { return Vehicles() != nullptr; }

bool Offered(const RE::TESObjectREFR* ref)
{
    const auto* vehicles = Vehicles();
    return vehicles && ref && !ref->As<RE::Actor>() && vehicles->mayOrder(ref->GetFormID());
}

bool Ordered(std::uint32_t actor)
{
    const auto* vehicles = Vehicles();
    return vehicles && vehicles->orderedInto(actor) != 0;
}

bool OrderAboard(RE::Actor& actor, RE::TESObjectREFR& vehicle)
{
    return Offered(&vehicle) && Vehicles()->orderAboard(actor.GetFormID(), vehicle.GetFormID());
}

void Install()
{
    if (!Vehicles()) return;
    const std::array hooks{
        fusionframework::hooks::Hook{ids::Command::CloseEnoughForPlayerToActivate, reinterpret_cast<void*>(&CloseEnough),
            reinterpret_cast<void**>(&originalCloseEnough)},
        fusionframework::hooks::Hook{ids::Command::GetHUDTextForCommandOnTarget, reinterpret_cast<void*>(&CommandText),
            reinterpret_cast<void**>(&originalCommandText)},
        fusionframework::hooks::Hook{ids::Command::InitiateFavorPackage, reinterpret_cast<void*>(&Favor),
            reinterpret_cast<void**>(&originalFavor)}};
    fusionframework::hooks::Install(hooks, "vehicle orders");
}
}
