# Companion pictures

B21 Teams can show a picture of your own on a companion's HUD row instead of the portrait it draws. A picture pack is a
folder with pictures and one text file. It needs no plugin and no code.

You need Fusion HUD, which draws the rows, and a text editor.

## Your first picture

1. Make this folder: `Data\F4SE\Plugins\B21_Teams_Icons\`. With a mod manager, make an empty mod and treat its folder as
   `Data`.
2. Put a picture of Piper in it, named `piper.png`.
3. Beside it, save this as `MyPictures.json`. Check that Windows didn't name it `MyPictures.json.txt`.

   ```json
   {
     "icons": [
       { "plugin": "Fallout4.esm", "formId": "0x002F1E", "icon": "piper.png", "_name": "Piper" }
     ]
   }
   ```

4. In game, open the pause menu, MOD SETTINGS, Fusion, Teams, and set **Portrait source** to **Custom**.
5. Recruit Piper. Her row shows your picture.

The folder is read again every five seconds, so you can change pictures and the list while the game runs.

To skip looking up FormIDs, copy `Data\F4SE\Plugins\B21_Teams_Icons_Generated_DoNotEdit.json` into the folder under a
new name. The game lists everyone who has been on your team in it. See [Your own companion pictures](CUSTOM_ICONS.md).

## The list

`icons` holds one entry per companion.

| Field | Needed | What it is |
|---|---|---|
| `plugin` | yes | The file that adds the companion's NPC record, with its extension. |
| `formId` | yes | The FormID of the **NPC** record, in quotes, as xEdit shows it. The load order digits at the front don't matter. |
| `icon` | yes | The picture, relative to the folder the list is in: `piper.png` or `MyPack/piper.png`. |
| `_name` | no | A note for you. The mod ignores it. |

Use the NPC record (NPC_), not the placed character (ACHR) that `prid` uses in the console.

The game's companions:

| Companion | plugin | formId |
|---|---|---|
| Cait | `Fallout4.esm` | `0x079249` |
| Codsworth | `Fallout4.esm` | `0x0179FF` |
| Curie | `Fallout4.esm` | `0x027686` |
| Danse | `Fallout4.esm` | `0x027683` |
| Deacon | `Fallout4.esm` | `0x045AC9` |
| Dogmeat | `Fallout4.esm` | `0x01D15C` |
| Hancock | `Fallout4.esm` | `0x022613` |
| MacCready | `Fallout4.esm` | `0x02740E` |
| Nick Valentine | `Fallout4.esm` | `0x002F24` |
| Piper | `Fallout4.esm` | `0x002F1E` |
| Preston Garvey | `Fallout4.esm` | `0x019FD9` |
| Strong | `Fallout4.esm` | `0x027682` |
| X6-88 | `Fallout4.esm` | `0x0BBEE6` |
| Ada | `DLCRobot.esm` | `0x00FD5A` |
| Old Longfellow | `DLCCoast.esm` | `0x006E5B` |
| Porter Gage | `DLCNukaWorld.esm` | `0x00881D` |

## The pictures

- PNG, JPG or BMP.
- They are fitted into a square of 128 x 128 pixels. A picture that isn't square keeps its shape and gets empty edges.
- Transparent parts stay transparent: the portrait background from the settings shows through.
- The portrait style, shape, border, shadow and background apply to pictures too. Pick **Realistic** to see the picture's
  own colors. Framing doesn't apply.

## Share a pack

- Name the list after your pack, and put the pictures in a folder of the same name, so that two packs don't overwrite each
  other's files:

  ```
  Data\F4SE\Plugins\B21_Teams_Icons\
    MyPack.json
    MyPack\piper.png
    MyPack\nick.png
  ```

  The entries then say `"icon": "MyPack/piper.png"`.
- All lists in the folder are used together, in alphabetical order. When two name the same companion, the later one wins.
- Only share pictures you may share.
- Tell players to set **Portrait source** to **Custom**.

## The other sources

| Portrait source | What it shows |
|---|---|
| **Rendered** | The portrait the mod draws. |
| **Custom** | Your lists, as above. |
| **Random** | A random picture from `B21_Teams\Icons\FO76\`, for each companion. |

That last folder isn't part of the mod. If you own Fallout 76 and converted it with BACUP, it holds that game's player
icons, copied from your own install. Any pictures you put there work.

A companion that a list misses gets a random picture from that folder too. Without the folder, the drawn portrait shows.
Random picks are kept in `B21_Teams_IconLedger.json`; delete a companion's entry for a new one.

## It doesn't work

`B21_Teams.log`, in `Documents\My Games\Fallout4\F4SE`, names every entry and picture it couldn't use.

| What you see | Why |
|---|---|
| Drawn portraits for everyone | Portrait source isn't Custom, or the file isn't valid JSON. The log says `not a list`. |
| A drawn portrait for one companion | The FormID is the placed character's, or the plugin's name is misspelled. This isn't in the log. |
| `skipped {...}` in the log | That entry lacks `plugin`, `formId` or `icon`, or one of them isn't text in quotes. |
| `could not read ...` in the log | The picture is damaged or not a PNG, JPG or BMP. |
| No picture and no portrait | Face portraits is off, or Fusion HUD isn't installed. |
