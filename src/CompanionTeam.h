#pragma once

#include "CompanionTeamRules.h"

#include <cstdint>
#include <string>

namespace b21teams::companionteam {
void Install();
void BeforeLoad();
// Co-save handlers for the pending handover book.
void SavePending(const F4SE::SerializationInterface* serial);
bool LoadPending(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void RevertPending();
void OnGameLoaded();
bool RegisterPapyrus();
RE::NiPointer<RE::TESObjectREFR> Crosshair();
// Arguments are packed in order, omitting null references and a negative value.
void Dispatch(const char* function, RE::Actor* who = nullptr, RE::TESObjectREFR* target = nullptr, int value = -1);
// False while the plugin's records or TeamScript are missing, whatever the TOML says.
bool Enabled();
// Requires CompanionChange registration and vanilla FollowersScript. UCF's copy never dismisses on a swap, and the
// guard reads vanilla's stack shapes, so the guard stays out of it; the team takes UCF's companions instead.
bool GuardEnabled();
// 1 while Enabled() is false: the single light slot of a single-companion game.
int Slots();
bool LeftPermanently(RE::Actor& actor);
// [Companions] bRecruitSettlers: the RECRUIT choice and the Team orders entry take this settler.
bool Recruitable(RE::Actor& actor);
// sTeamIgnore names a placed actor or its base NPC.
bool IsIgnored(std::uint32_t reference, std::uint32_t base);
void RecordPending(std::uint32_t actor, Pending pending);
// <Name> in the translated text becomes the actor's name.
void Notice(std::string key, std::uint32_t actor);
// TeamRoster calls this on the main thread after each refresh: lead notice and the light-slot removal watch.
void AfterRoster();
// Runs DogmeatActorScript: any dog that can take the game's one dog alias.
bool IsDog(RE::Actor& actor);
// The actor's bound `script`, or a script extending it; null when none.
RE::BSTSmartPointer<RE::BSScript::Object> BoundScript(RE::Actor& actor, const char* script);
const RE::BSScript::Variable* ScriptVariable(const RE::BSScript::Object& object, const char* name);
// Lock-free; call right before a mod moves the player (respawn, raids) so the team catches up on arrival.
void ExpectArrival();
// The player drew their weapon: distant following members, the lead and Dogmeat included, move to the player.
void CatchUpOnDraw();
// For a move that failed to start.
void CancelArrival();
// 0: no drive order, 1: told to drive (B21_Teams_av_Drives, which only B21_Vehicles reads), 2: driving now.
int DriveState(RE::Actor& actor);
// In any seat of a B21_Vehicles vehicle (driver, passenger, gunner).
bool InVehicle(RE::Actor& actor);
// Told to wait: the team's own hold for a light companion, the follower wait command for the others.
bool Holding(RE::Actor& actor, Role role);
}
