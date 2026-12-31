# Team API

Your mod can use these companion team features.

- Check who is on the team and whether the team is enabled.
- Bring the team along when your mod moves the player.
- Add your own followers to the team and choose which orders they accept.
- Write a line and a level on each companion's HUD row.

An F4SE plugin uses a small table of functions. A Papyrus script uses two scripts. Your mod doesn't need B21 Teams as a
master, and works the same when a player doesn't have it.

You don't need any of this for an ordinary companion. If yours uses the game's own companion system
(`CompanionActorScript`, `FollowersScript.SetCompanion`), they join the team by themselves.

## From an F4SE plugin

Your plugin needs [Fusion Framework](https://github.com/Bryant-21/fusion-framework-fo4): its readme says how to add it to
a project. The table is declared in `fusionframework/contracts/B21Teams.h`.

This is a complete example. It logs who is on the team after each load:

```cpp
#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>

#include "fusionframework/Api.h"
#include "fusionframework/contracts/B21Teams.h"

#include <algorithm>
#include <array>

namespace {
const B21Teams_Api* teams{};

void LogTeam()
{
    if (!FUSIONFRAMEWORK_API_HAS(teams, members)) return;
    std::array<B21Teams_Member, 32> team{};
    const auto count = teams->members(team.data(), static_cast<std::uint32_t>(team.size()));
    for (std::size_t i = 0; i < std::min<std::size_t>(count, team.size()); ++i)
        spdlog::info("{:08X} is on the team, role {}", team[i].formID, team[i].role);
}
}

// Call this from your F4SE message listener.
void OnF4SEMessage(F4SE::MessagingInterface::Message* message)
{
    if (message->type == F4SE::MessagingInterface::kGameDataReady)
        teams = fusionframework::api::Find<B21Teams_Api>(kB21TeamsApi);
    // A task, so that B21 Teams has read the loaded game first.
    if (message->type == F4SE::MessagingInterface::kPostLoadGame)
        if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask(LogTeam);
}
```

Look the table up at `kGameDataReady`, not earlier. `Find` returns null when B21 Teams isn't installed. Check each
function with `FUSIONFRAMEWORK_API_HAS` before you call it: the macro also handles the null table, and an older B21 Teams
that lacks a function added later.

### The functions

| Function | What it does |
|---|---|
| `enabled()` | True when the player has Multiple companions on and the team works. |
| `isMember(formID)` | Is this actor on the team? Takes the FormID of the placed actor, not of the NPC record. |
| `hasMembers()` | Is anyone on the team? |
| `members(out, capacity)` | Copies up to `capacity` members and returns how many there are. Pass `nullptr, 0` to only count. |
| `expectArrival()` | Call it right before your mod moves the player. See below. |
| `cancelArrival()` | Takes that back, if the move didn't happen. |
| `registerHooks(hooks)` | Registers your own members, team orders and HUD text. See below. |
| `setGuest(guest)` | Shows a row after the members' for something that follows the player but is not an actor: its `id` (your reference's FormID), `name`, `health` (0 to 1, below 0 hides it) and a 128 by 128 RGBA picture (`nullptr` keeps the last one). Call again to update it; any thread. Check it with `FUSIONFRAMEWORK_API_HAS(teams, setGuest)`. |
| `removeGuest(id)` | Takes that row away. |
| `mapMembers(out, capacity)` | `members` plus those sent home, each a `B21Teams_MapMember`: `formID`, `role` and `place` (`B21Teams_Following`, `B21Teams_Waiting` or `B21Teams_Home`). Copies like `members`; any thread. Fusion Map draws these. |
| `portrait(formID, rgba)` | Copies the member's team HUD portrait, already cut to the player's portrait shape, as 128 by 128 straight-alpha RGBA into `rgba` (`nullptr` only asks) and returns its revision, which changes with the picture; 0 when there is none (portraits off, or none drawn yet). Any thread. |

`isMember`, `hasMembers` and `members` may be called from any thread. The list is refreshed four times a second, and
stands still while a menu pauses the game. They also answer when Multiple companions is off: the list then holds the
game's one companion, Dogmeat and other mods' followers.

A member has a `formID`, a `role`, a `slot` (0 to 15 for `B21Teams_Light`, otherwise -1) and the `tags` your hook gave it.

| Role | Who |
|---|---|
| `B21Teams_Lead` | The lead: the game's own companion. |
| `B21Teams_Dogmeat` | Dogmeat. |
| `B21Teams_Light` | Someone in one of the team's slots. |
| `B21Teams_Parallel` | A follower from a mod with a system of its own. They show on the HUD; the team doesn't manage them. |

### Moving the player

Companions don't follow when a mod moves the player with `MoveTo` or a similar function. Announce the move:

```cpp
if (FUSIONFRAMEWORK_API_HAS(teams, expectArrival)) teams->expectArrival();
// now move the player
```

When the player arrives, everyone who was following is moved to them. Companions you told to wait, and those in a
scene, stay where they are. The call counts for the next move only, and for two minutes at most. If the move fails, call
`cancelArrival()`. Nothing happens when Multiple companions is off.

### Hooks

```cpp
std::uint32_t Tags(RE::Actor* actor) { return actor->IsInCombat() ? 1u : 0u; }

void HudRow(std::uint32_t formID, B21Teams_HudRow* row)
{
    strcpy_s(row->subtitle, formID == 0x00002F1F ? "Reporter" : "");
    row->level = 0;
}

const B21Teams_Hooks hooks{sizeof(B21Teams_Hooks), Tags, nullptr, nullptr, HudRow, nullptr};

// after Find
if (FUSIONFRAMEWORK_API_HAS(teams, registerHooks)) teams->registerHooks(&hooks);
```

Any hook may be null. Keep the table in a global or static variable for as long as the game runs.

| Hook | When it runs | What it does |
|---|---|---|
| `tags(actor)` | Main thread, four times a second per member | Returns bits of your choice. You read them back in `members`. |
| `owns(actor)` | Main thread and Papyrus | Returns true for members your mod manages. See the next section. |
| `release(actor)` | Main thread | One of your members must leave. See the next section. |
| `hudRow(formID, row)` | Twice a second per member, not always on the main thread | Fills `subtitle` (UTF-8, up to 127 bytes, empty for none), `level` (0 hides it) and `levelUp`. |
| `order(actor, kind, target)` | Main thread, for members claimed by `owns` | Handle a team order or ignore it. Check the target before using it. |

Keep them short, and don't wait for anything in them.

**Only one mod's hooks are used at a time.** Registering replaces the hooks of the mod that registered before, and
nothing tells you. If you only want to read the team, don't register any.

## Followers of your own

Your mod can put its followers in the team's slots, where they follow, catch up and wait as companions do. This takes
the `owns` and `release` hooks from a plugin, and Papyrus to add them.

1. `owns` returns true for your followers, for example by a keyword you give them.
2. Your script adds them with `AddToPool(who, False)`. It returns False when the team is full.
3. Your own dialogue or menu handles them from there: they get no TEAM prompt and can't be the lead.
   If they live in settlements and carry an activate choice of yours, set `B21_Teams_av_OwnMenu` (`000804`) to 1 on them:
   RECRUIT then stays away, which would hide your choice.
4. `release` is called when one has to leave: they died, or the player lowered the number of slots or turned Multiple
   companions off and their slot is gone. Call `ReleaseSlot`, then do what your mod does when a follower goes home. Until you empty the slot,
   `release` is called again every five seconds.

With Multiple companions off there is still one slot. Only a follower that `owns` claims can stay in it.

`order` opts your followers into team orders. Older and shorter hook tables keep their existing behavior.
The `B21Teams_Order` values are `B21Teams_Follow`, `B21Teams_Wait`, `B21Teams_Come`, `B21Teams_Attack`,
`B21Teams_Stop`, `B21Teams_CombatClothes`, `B21Teams_TownClothes`, `B21Teams_EnterArmor` and `B21Teams_ExitArmor`.
Ignore any you don't support. The optional `target` identifies the actor for an attack. If your action runs later,
check that the member is still in your care and that the target is still valid.

`ReleaseSlot` only empties the slot. Call `SetPlayerTeammate(False)` on the follower yourself.

## From Papyrus

Two scripts come with B21 Teams. To compile against them, copy their sources from
[`Scripts/Source/User/B21`](../Scripts/Source/User/B21) to the same folder of yours. Don't ship those files.

`B21:B21_Teams_Native` has global functions:

| Function | What it does |
|---|---|
| `Bool Enabled()` | True when Multiple companions is on and the team works. |
| `Int Slots()` | How many slots there are now, 1 to 16. |
| `ExpectArrival()` | Call it right before you move the player, as above. |

`B21:B21_Teams_TeamScript` is on the quest `000800` in `B21_Teams.esp`:

| Function | What it does |
|---|---|
| `Bool AddToPool(Actor who, Bool canDoFavor)` | Puts an actor in a free slot and makes them a teammate. `canDoFavor` lets the player give them orders. False when the team is full or they are dead. |
| `Int SlotOf(Actor who)` | Their slot, 0 to 15, or -1. |
| `Bool IsInPool(Actor who)` | Are they in a slot? |
| `Int FreeSlot()` | The first free slot, or -1. |
| `SetWaiting(Actor who, Bool waiting)`, `Bool IsWaiting(Actor who)` | Wait here, or follow. |
| `SendHome(Actor who)` | Dismisses a companion who is in a slot. Does nothing for followers that `owns` claims. |
| `ReleaseSlot(Int slot)` | Empties a slot and leaves the rest to you. |

The lead and Dogmeat aren't in a slot: `SlotOf` returns -1 for them.

This script moves the player and brings the team along:

```papyrus
Scriptname MyMod_Teleport extends ObjectReference

ObjectReference Property Destination Auto Const Mandatory

Event OnActivate(ObjectReference akActionRef)
    If akActionRef == Game.GetPlayer()
        If Game.IsPluginInstalled("B21_Teams.esp")
            B21:B21_Teams_Native.ExpectArrival()
        EndIf
        akActionRef.MoveTo(Destination)
    EndIf
EndEvent
```

And this puts a follower in a slot:

```papyrus
Scriptname MyMod_Follower extends Actor

Bool Function JoinTeam()
    If !Game.IsPluginInstalled("B21_Teams.esp")
        Return False
    EndIf
    B21:B21_Teams_TeamScript team = Game.GetFormFromFile(0x000800, "B21_Teams.esp") as B21:B21_Teams_TeamScript
    Return team && team.AddToPool(Self, False)
EndFunction
```

Without B21 Teams these scripts don't exist, and a function that uses them can fail. If your mod must also work without
it, keep these calls in functions that do nothing else.

## It doesn't work

`B21_Teams.log`, in `Documents\My Games\Fallout4\F4SE`, logs each slot as it fills and empties.

| What you see | Why |
|---|---|
| `Find` returns null | Called before `kGameDataReady`, or B21 Teams isn't installed. |
| Your hooks never run | Another mod registered after yours. The log has a `hooks registered` line for each. |
| The team doesn't come along | Multiple companions is off, they were told to wait, or more than two minutes passed between `expectArrival` and the move. |
| `AddToPool` returns False | No free slot, or the actor is dead. |
| A follower of yours gets a TEAM prompt | `owns` returned false when they were added. |
