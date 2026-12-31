# B21 Teams

Travel with a lead companion, Dogmeat and up to 16 more companions in Fallout 4. With Fusion HUD
each one gets a row on the HUD with a portrait, health and radiation. Want only the HUD, with your companions as they are
in the base game? Turn one setting off (see [Just the HUD](#just-the-hud)).

B21 Teams is an F4SE plugin (`B21_Teams.dll`) with a light plugin (`B21_Teams.esp`), which takes no load order slot.

## Requirements

- Fallout 4 Old Gen 1.10.163, Next Gen 1.10.984 or the latest Anniversary Edition (1.11.x).
- F4SE and Address Library, for your version of the game.
- [Fusion Framework](https://github.com/Bryant-21/fusion-framework-fo4) 4.1.0 or later.

Optional: [Fusion HUD](https://github.com/Bryant-21/fusion-hud-fo4) 3.0.0 or later, for the team's HUD rows in every HUD
style, placed with its layout editor. Without it B21 Teams draws simpler rows itself (portrait, name, health and
radiation): move them with **Move team rows** on its settings page.

Optional: [B21 Vehicles](https://github.com/Bryant-21/B21_Vehicles) 2.0.0 or later, for companions who
[drive](#companions-who-drive).

No DLC is needed.

## Install

Install the zip with your mod manager, or unpack it into `Data`, and enable `B21_Teams.esp`. You can do this in the middle
of a game.

## The team

- **Recruit someone** in dialogue, as always. They become your lead, and your old lead stays with you instead of going
  home. Dogmeat never takes anyone's place.
- **R > TEAM** opens stats and orders on the lead or a light member. For a downed member who can receive aid,
  R offers **Help up**. To talk to the lead, stand close, press **E** for **Command** and select **Talk** at the top.
- **TEAM > Command** opens the game's command mode for the lead or a light companion without making them lead. You can also ask them to
  wait or follow, trade gear, lead the team or go home. Followers managed by another mod keep their own menus.
- **The lead key** (K): aim at a companion and press it to make them the lead. There is no controller button until you set
  one.
- **Affinity** grows for the whole team. Turn on **Companions > Dialogue > Companion comments** in Teams
  settings to hear nearby companions take turns responding to your dialogue choices. Each needs a recorded
  response for that choice. Waiting companions stay quiet. The option starts off.
- **Team size** defaults to 16 companions besides the lead and Dogmeat. If you keep your settings file on upgrade, set
  **Light companion slots** to 16 to use every slot. When the team is full, the old lead goes home as in the base game.
- **Settlers** can join too: recruit a friendly adult settler (or a settlement merchant) into a light slot. They keep
  their settlement and job, and Send home walks them back.
- **Doors and fast travel:** if the game leaves some of the team behind, they join you about five seconds later.

## Giving orders

Press **Y** for **Team orders**. Change the key or bind a controller button under
**MOD SETTINGS > Fusion > Teams > Orders**. The controller button starts unbound.

The second prompt beside **E** (**TEAM**, **RECRUIT**, **Help up**) uses your Reload key. Under
**MOD SETTINGS > Fusion > Teams > Orders** give it a key and a controller button of its own. Every mod's second prompt then uses them.

Choose **Team orders > Formation** for a wedge, cross, line abreast or double column outdoors.
**Follow distance** changes the spacing. Select **Normal** for ordinary following.

To move one companion yourself, turn on **Take control (beta)** under Orders, then choose **R > TEAM > Take control**. Use **Toggle POV** to switch
between first and third person. First person puts the camera at the companion's eyes and uses their
own body and animations. Only humans, ghouls and synths have a first-person view. Synths show their own arms,
the others show yours holding a copy of the companion's weapon. Your character follows along with the team. Waiting members stay put.
Hold **Reload** for a second to return to your original view. You can also bind **Switch control**
and **Hold position** under Orders. Use **Hold position** to leave the companion where you put them.
Control returns if you stray too far. The team keeps its usual leader and combat stays in real time.

- Aim away from the team to tell everyone to follow, wait where they stand, come to you, or stop fighting.
  **Come to me** leaves waiting companions in place. **Stop fighting** calms friendly fire with teammates,
  settlers and vendors. It leaves fights involving real enemies alone.
- Aim at an enemy for **Attack my target**. Your current combat target also works.
- Aim at a companion for their menu and stats. With Fusion HUD you can also select a member under **Pip-Boy > STAT > TEAM**.
- Aim at a power armor frame, press the key and choose who should enter. **Exit power armor** gets everyone
  out, the lead and waiting members included, and says who can't and why. Group entry uses nearby free, unowned frames.

## Looking after the team

Under **Companions**, choose close, medium or far follow distance. Spacing varies by slot. A follower stuck
far behind can catch up in the same area. The carry weight bonus starts at zero.

Another free teammate can help a downed companion. They can also recover on their own once combat ends
and the delay has passed. Choose **Help up** to use one of your stimpaks or a robot repair kit.
**Find team members** marks companions you told to wait or sent home on the map.

Turn on **Member outfits** under **Outfits**, equip the gear on the companion, then open **TEAM > Outfits**
and save what they're wearing. Repeat for combat, town and home. Draw a weapon or enter combat to switch
to combat gear, enter a safe settlement or interior for town clothes, and send them home for the home set.
You can hide or show their helmet outside combat in the same menu.

## Companions who drive

With B21 Vehicles installed, the TEAM menu also has **Follow me in a vehicle**. There is nothing to turn on in either mod.

1. Pick it for each companion who should drive. They keep the order until you pick **Stop driving**, tell them to wait,
   make them the lead or send them home.
2. Leave a free vehicle for each of them near where you get on yours, within about 25 meters.
3. Get on your own and ride. They get on theirs and ride after you, and when you get off they pull up and get off too.

It works with cars, trucks, motorcycles and other things on wheels, for you and for them. It doesn't work with tanks,
mechs, hovercraft, boats and aircraft. A companion who gets stuck or falls far behind gets off and comes on foot, until
your next ride. Dogmeat doesn't drive: he rides with you.

You can also send a companion into one vehicle of your choice, a tank for example:

1. Choose **Command**, aim at the vehicle and activate it when the prompt says **Get in**. Or aim at the vehicle, open Team orders and
   pick who goes.
2. They walk there and take the wheel. If somebody is already driving, they take a gun, or else a seat.
3. They stay in it. They shoot at your enemies if it has a gun, and when you drive off in a ground vehicle they follow in it.

To get them out, open their TEAM menu and choose **Follow me on foot** or **Wait here**. A tank's main gun belongs to its driver. You get
a short message if they can't use the vehicle: it is a wreck, locked, empty, under water, taken, or something companions can't
drive, such as aircraft, boats, trains, walkers and hovercraft. This needs the Fusion Vehicles version released with this one or later.

Without B21 Vehicles the menu doesn't have this choice.

## Just the HUD

Set **Multiple companions** to off in **MOD SETTINGS > Fusion > Teams > Companions** or before you start.

```toml
[Companions]
bMultipleCompanions = false
```

in `Data/F4SE/Plugins/B21_Teams.toml`. You then have one companion and Dogmeat, swapped as in the base game, with no TEAM
prompt, and the lead key does nothing. The HUD still lists them, and followers from other mods. Companions you had
gathered with the setting on go home when you turn it off.

## The HUD

Each row shows a name, health and radiation, and when someone is down. A star marks the lead. Portraits are drawn from
the companion's face and gear a few seconds after they join, and again when you change their outfit. Style, shape, size,
framing, border and background are in the settings, and so is a compact look with portraits only. If a portrait can't be
drawn, the row keeps its name and health.

You can also use your own pictures: see [Companion pictures](docs/companion-pictures.md).
New to this? [Your own companion pictures](docs/CUSTOM_ICONS.md) walks you through it step by step.

## Settings

Open **MOD SETTINGS > Fusion > Teams** from the pause menu. Changes apply within a second.

The lead key (K) and a controller button for it are set there too, or on the Keybindings page.

The rest is in `Data/F4SE/Plugins/B21_Teams.toml`.

* Multiple companions (`[Companions] bMultipleCompanions = true`) - Off: companions work as in the base game.
* Light companion slots (`[Companions] iLightCompanionSlots = 16`) - How many companions besides the lead and Dogmeat, 1 to 16. Lowering it sends the extra ones home.
* Companion comments (`[Companions] bCompanionInterjections = false`) - Nearby companions take turns speaking their own recorded lines in conversations.
* Catch up distant members (`[Companions] bUnstickMembers = true`) - A companion left far behind in the same area is moved behind you.
* Catch-up distance (`[Companions] iUnstickDistance = 3000`) - In game units, 1000 to 8000. Also how far Come to me reaches.
* Catch up the lead and Dogmeat (`[Companions] bUnstickLead = false`)
* Follow distance (`[Companions] sFollowDistance = "medium"`) - `close`, `medium` or `far`, for companions on foot.
* Formation (`[Companions] sFormation = "normal"`) - `normal`, `wedge`, `cross`, `line` or `column`, outdoors.
* Affinity mode (`[Companions] sAffinityMode = "normal"`) - `normal`, `off`, `likes` or `flipped`: how what you do changes affinity. Each member can pick their own in the TEAM menu.
* Stagger by slot (`[Companions] bStaggerFollow = true`) - Each slot follows at a slightly different distance, so they spread out.
* Carry weight bonus (`[Companions] iMemberCarryBonus = 0`) - Extra carry weight for each light companion, 0 to 500.
* Recruit settlers (`[Companions] bRecruitSettlers = true`) - Friendly adult settlers and settlement merchants can join a light slot.
* Never team members (`[Companions] sTeamIgnore`) - Characters never counted as team members: `ObjectID:Plugin` of the NPC or the placed character, comma separated. It starts with two duplicates that the Daniel companion mod places.
* Companions share Fallout 4 perks (`[Companions] bShareFo4Perks = false`) - Each companion on the team lends you their companion perk (Piper: Gift of Gab) and one rank above yours of a fitting perk-chart perk (Nick: Hacker, Cait: Iron Fist; modded companions get a random one). Lent ranks go back when they leave the team; ranks you bought stay. Their HUD row shows what they lend. Works with Tales from Appalachia's perk cards too.
* That game's perks (`[Companions] bShareGamePerks = false`) - A Skyrim or Fallout New Vegas/Fallout 3 character (Northern Fables or Legends of the Wasteland running that game's perks) is lent a fitting perk of that game instead: Boone lends Sniper, Lydia Shield Wall, one rank above yours. Others get a random one.
* Team orders (`[Commands] bTeamOrders = true`) - The Team orders key (Y), changed under Orders.
* Power armor orders (`[Commands] bPowerArmorOrders = true`) - Aim Team orders at a frame to choose who enters it.
* Send home asks where (`[Commands] bSendHomeChoice = false`) - A settlement you pick, the member's own home, or the settlement you stand in.
* Take control (`[Commands] betaTeamControl = false`) - Beta. Play as a team member. First-person arms, aiming and reloading still have problems.
* Unlimited ammo (`[Tweaks] bUnlimitedAmmo = false`) - Members' shots use up no ammunition. The Tweaks apply to the lead, Dogmeat and light members.
* No power armor damage (`[Tweaks] bNoPowerArmorDamage = false`) - Their power armor pieces lose no condition.
* No fall damage (`[Tweaks] bNoFallDamage = false`)
* Friendly fire (`[Tweaks] bFriendlyFire = false`) - Members respond to your hits like anyone else you shoot.
* Mortal members (`[Tweaks] bMortalMembers = false`) - Members are not essential or protected and can die.
* Sync weapon draw (`[Tweaks] bSyncWeaponDraw = false`) - Members draw and holster when you do.
* Catch up on draw (`[Tweaks] bCatchUpOnDraw = false`) - Drawing your weapon brings distant members to your side.
* Sync power armor (`[Tweaks] bSyncPowerArmor = false`) - Members enter nearby free frames when you do, and exit when you do. Needs Power armor orders.
* Pack mule (`[Tweaks] bPackMule = false`) - Members carry up to 2000 before the carry weight bonus.
* Kill tracker (`[Tweaks] bKillTracker = false`) - Counts each member's kills, shown in their status and Pip-Boy STAT > TEAM.
* Revive downed members (`[Care] bReviveMembers = true`) - Teammates and you can help a downed companion up.
* Self-recovery delay (`[Care] iSelfReviveSeconds = 20`) - Seconds after combat before a downed companion gets up alone, 1 to 120.
* Use medical supplies (`[Care] bReviveUsesItems = false`) - Getting up alone costs the companion a stimpak or robot repair kit.
* Revive at low health (`[Care] bReviveLowHealth = false`) - Revived companions get up with 30% health instead of full health. Dogmeat always gets full health.
* Include the lead and Dogmeat (`[Care] bReviveLead = false`)
* Member outfits (`[Outfits] bMemberOutfits = false`) - Save combat, town and home outfits for each companion.
* Change outfits automatically (`[Outfits] bAutoSwitchOutfits = true`)
* Hide helmets outside combat (`[Outfits] bHideHelmetOutOfCombat = false`) - For companions without a choice of their own.
* Companion team HUD (`[HUD] bCompanionHUD = true`) - The team's rows.
* Face portraits (`[HUD] bCompanionPortraits = true`) - A portrait on each row.
* Portrait source (`[HUD] sCompanionPortraitSource = "rendered"`) - `rendered`, or pictures: `custom` or `random`. See [Companion pictures](docs/companion-pictures.md).
* Companion Status Enhanced icons (`[HUD] bCompanionCSEIcons = true`) - With Companion Status Enhanced or its Portraits Overhaul installed, its icons replace the portraits it has. Only your Custom pictures come first.
* Speaking icon (`[HUD] bCompanionSpeakingIcon = false`) - A speaker on the row of whoever is talking.
* Weapon icon (`[HUD] bCompanionWeaponIcon = true`) - A picture of each companion's weapon beside their row, like the weapon condition picture.
* Status icons (`[HUD] bCompanionStatusIcons = true`) - One icon on each row: downed, attacking, driving, riding, holding position or busy.
* Action point bar (`[HUD] bCompanionAPBar = false`) - A thin AP bar under each companion's health bar.
* Stimpak count (`[HUD] bCompanionStimpakCount = false`) - How many stimpaks each companion carries.
* Grenade count (`[HUD] bCompanionGrenadeCount = false`) - How many grenades and mines each companion carries.
* Compact (`[HUD] bCompanionCompactHUD = false`) - Portraits only, each with a health and radiation bar or ring.
* Portrait style (`[HUD] sCompanionPortraitStyle = "realistic"`) - `realistic`, `cartoon`, `hudtint`, `silhouette` or `greyscale`.
* Portrait shape (`[HUD] sCompanionPortraitShape = "rounded"`) - `square`, `rounded` or `circle`.
* Portrait size (`[HUD] iCompanionPortraitSize = 100`) - In percent: 50, 75, 100, 125, 150 or 200.
* Portrait framing (`[HUD] sCompanionPortraitFraming = "headshot"`) - `headshot` or `shoulders`.
* Face the camera (`[HUD] bCompanionPortraitFaceCamera = false`) - rendered portraits look straight at you.
* Portrait background (`[HUD] sCompanionPortraitBackground = "grey"`) - `none`, `grey`, `hud`, `solidgrey` or `solidhud`.
* Background opacity (`[HUD] iCompanionPortraitBackgroundOpacity = 100`) - The tile and its drop shadow, 0-100 percent.
* Portrait border (`[HUD] bCompanionPortraitBorder = true`) - An outline in the HUD color.
* Soft edges (`[HUD] bCompanionPortraitSoftBorder = false`) - The border fades outward instead of a hard line.
* Portrait shadow (`[HUD] bCompanionPortraitShadow = true`) - A drop shadow.

## Console

Cheats: they bring a companion to you and add them to the team, whether you have met them or not.

* `cqf B21_Teams_Quest RecruitAll` - Every companion of the base game and its DLC, until the team is full.
* `cqf B21_Teams_Quest RecruitAll 3` - At most three of them.
* `cqf B21_Teams_Quest RecruitPiper` - One of them. The others: `RecruitDogmeat`, `RecruitNick`, `RecruitPreston`,
  `RecruitCodsworth`, `RecruitCait`, `RecruitCurie`, `RecruitDanse`, `RecruitDeacon`, `RecruitHancock`, `RecruitMacCready`,
  `RecruitStrong`, `RecruitX6`, `RecruitAda`, `RecruitLongfellow` and `RecruitGage`.
* `cqf B21_Teams_Quest RecruitMerchants` - The eight unique settlement merchants, such as Doc Anderson and Smiling Larry.
* `cqf B21_Teams_Quest MaxAffinity` - Full affinity for the lead and every companion on the team. Their affinity talks
  come up as usual; a level that one of their quests still holds back stays locked.

## Compatibility

- **Modded companions** that use the game's companion system join the team. Those with a system of their own show on the
  HUD and keep their own menu.
- **Unlimited Companion Framework:** with Multiple companions on, the team takes over UCF's companions when you load a
  save, so that you can remove UCF. Until you do, you can't choose a new lead from the team. To keep using UCF, turn
  Multiple companions off *before* you first load your save. Step by step: [Moving from UCF](docs/ucf-migration.md).
- **Other mods that let you have several companions** (Amazing Follower Tweaks and the like): turn Multiple companions
  off and use B21 Teams for its HUD.

## Uninstalling

1. Turn Multiple companions off and wait a few seconds, until everyone but the lead and Dogmeat has gone home.
2. Save, quit, and remove the mod.

If you remove it with companions still on the team, they keep counting as followers but don't follow you properly. Recruit
each of them again to fix it.

## Languages

English, French, German, Italian, Spanish, Latin American Spanish, Polish, Brazilian Portuguese, Russian, Japanese,
Korean, Traditional Chinese and Simplified Chinese. They follow Fusion Framework's language.

## For mod authors

- [Companion pictures](docs/companion-pictures.md): make a picture pack. No code.
- [Team API](docs/team-api.md): find out who is on the team, add your own followers, bring the team along when your mod
  moves the player, or write on the HUD rows. Native and Papyrus.

## Building from source

Needs Visual Studio with C++23 and [xmake](https://xmake.io). Clone with submodules, then:

```
xmake f -p windows -a x64 -m releasedbg -y
xmake build B21_Teams
```

The DLL, its config and the translation tables are staged in `F4SE/Plugins`. The records of `B21_Teams.esp` are in `yaml`
and the Papyrus scripts in `Scripts/Source/User`. Take the built `.esp` and scripts from a release.

How AI tools were used: [AI_CONTRIBUTIONS.md](AI_CONTRIBUTIONS.md).

## License

Copyright (C) 2026 Bryant21

B21 Teams is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
version (`GPL-3.0-or-later`). See [LICENSE](LICENSE).
