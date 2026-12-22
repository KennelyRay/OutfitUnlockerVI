# VertixWardrobe

A wardrobe menu for **GTA VI story mode**. Search every clothing item in the game, try it on your character, and unlock it for real: it goes into the game's own wardrobe and your save, exactly as if you had bought or found it.

A ViceHook plugin for the Xbox Series build **1.0.2.1**, on the VODKA and Vodka-RDNA runners. Unofficial and not affiliated with Rockstar Games or Take-Two. Story mode only: the mod switches itself off if it detects an online session.

![The Browse tab with an item selected, and the item panel on the right](docs/images/menu-browse.png)

**Version 0.15.0**

---

## Contents

- [What it does](#what-it-does)
- [Requirements](#requirements)
- [Installing](#installing)
- [Using the menu](#using-the-menu)
- [How unlocking works](#how-unlocking-works)
- [Settings](#settings)
- [Files the mod keeps](#files-the-mod-keeps)
- [Restoring a save backup](#restoring-a-save-backup)
- [Uninstalling](#uninstalling)
- [Limitations](#limitations)
- [Credits](#credits)
- [Building from source](#building-from-source)

---

## What it does

- **Browse the whole wardrobe.** Every item you can buy, loot or get from an encounter, for Jason and for Lucia, with live search (by name, item id or key) and filters for character, category and owned/locked.
- **Preview on your character.** Enter puts the item on. A fitting-room camera beside the menu shows it, close up for watches, rings, glasses and shoes. Moving off the item, Esc, or closing the menu puts your own outfit back exactly.
- **Unlock for real.** The game's own grant adds the item to the character's wardrobe. The mod then reads it back, backs up your saves first and has the game autosave. The item shows **Pending save** until the save is written, then **Owned**.
- **Legit Unlock** (optional): each unlock pays the item's store price from your cash, as if you bought it.
- **Item panel:** a picture of the item, its store price, whether you own it, and how you get it in the game (which store, loot, a reward, the story).
- **Quality of life:**
  - favourites (★);
  - recently previewed items;
  - sorting by name, price or owned/locked;
  - owned counts per category;
  - an item's colours grouped on one row;
  - an auto-turning camera;
  - the menu remembers where you were.
- **Controller and keyboard.** Every action works with both, and the footer shows the game's own button icons.

![The item panel: picture, price, status and how to get it](docs/images/item-panel.png)

## Requirements

| What | Version | Where |
|---|---|---|
| GTA VI | Xbox Series build **1.0.2.1** | Other builds: the mod loads, but unlocking stays off |
| A runner | **VODKA** or **Vodka-RDNA** | Also works when `vodka.exe` loads the LarpCity community `mods` folder with the real ViceHook (see below) |
| **ViceHook** | **0.29.2** or newer | [github.com/0x000NULL/vicehook/releases](https://github.com/0x000NULL/vicehook/releases). Install it with its `install.bat`. |
| vicerpf | comes with ViceHook | Installed by ViceHook's `install.bat` to `%LOCALAPPDATA%\ViceHook\vicerpf`. Used for item ids and the button icons. |

> **ViSE is not ViceHook.** ViSE ships its own `ViceHook.dll`, a stand-in for an older ViceHook that lacks functions this mod needs, so ViceHook refuses to load the mod there. Use the real ViceHook 0.29.2.

## Installing

1. **Close the game.**
2. Install **ViceHook 0.29.2** into your runner's `mods` folder with its `install.bat`. The `mods` folder is the one beside `vodka.exe`.
3. Download the VertixWardrobe release and copy the contents of its `mods` folder into your runner's `mods` folder, so you have:
   ```
   mods\ViceHook.dll                          (from ViceHook)
   mods\VertixWardrobe.asi
   mods\VertixWardrobe.manifest.ini
   mods\VertixWardrobe\VertixWardrobe.ini
   ```
   - **VODKA:** the launcher can open the folder for you: **Mods → Folders → Open folder**.
   - **Vodka-RDNA:** the `mods` folder beside `vodka.exe`. On a Ryzen 9000 CPU the launcher may start `vodka-znver5.exe`; it uses the same folder.
4. Start the game and load a **story** save. After a few seconds a card says **Ready: F11 or RB + D-pad up opens the wardrobe**.
5. *Optional:* the game's own icons for the menu's categories, tabs and character portraits. With the game closed, run this once for each `mods` folder you use:
   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\extract-icons.ps1 -Mods "C:\path\to\mods" -Game "C:\path\to\GTA VI\game"
   ```
   It reads them from your own game files with vicerpf into `mods\VertixWardrobe\icons\`. Without it, the menu draws its own shapes instead.

![The Ready card after loading a save](docs/images/ready-card.png)

More detail, including upgrading from the old "Wardrobe Unlocker" name, is in [docs/INSTALL.md](docs/INSTALL.md).

## Using the menu

Open and close it with **F11** (keyboard) or **hold RB + D-pad up** (controller). While it is open, the game doesn't receive your input.

| Action | Keyboard | Controller |
|---|---|---|
| Move | ↑ ↓ (hold to scroll faster) | D-pad up/down |
| Change a filter, switch tabs | ← → or Tab | D-pad left/right |
| Pick an item's colour | ← → on the item | D-pad left/right on the item |
| Preview, then the unlock options | Enter | A |
| Back / restore outfit / close | Esc | B |
| Star a favourite | Ctrl+D | Y |
| Search | type letters on the Browse tab | (keyboard only) |
| Compare with your own outfit | hold Delete while previewing | hold X while previewing |
| Turn the camera | Shift+← → | right stick |
| Zoom the camera | mouse wheel | right stick up/down |

### Tabs

- **Browse:** the whole catalogue with these rows:
  - **Search**: type to filter. Several words match in any order (`jacket tan`), colours work (`red`, `grey` or `gray`), and the matches are highlighted;
  - **Character** (Jason, Lucia or both);
  - **Category**, with how many you own (e.g. `12/40`);
  - **Show** (All, Locked, Unlocked, Favourites, Recently previewed);
  - the item count and **Sort** order.

  With one character chosen, an item both can wear says **Lucia owns it** (or Jason), and the item panel says since when, from the last time the mod read that character's wardrobe.
- **Unlocked:** what Jason and Lucia own, read from the game's wardrobe, by category.
- **Looks:** outfits you save from the menu. **Save what you're wearing** adds one (Look 1, Look 2...); Enter on a look offers **Wear it**, **Replace it** and **Delete it**, and the last two ask first. Wearing a look puts on only what that character owns, plus hair, makeup and tattoos; anything else is left out and named. Looks are kept in `looks.txt`, never in the game's save or its Saved Outfits.
- **Settings:** Legit Unlock, the camera, notifications, the menu key, colour grouping, and the menu's size, side and background.
- **Status:** the mod's checks (game build, ViceHook, runner, story mode, paid editions), the save folder, the backup and pending saves.

![The Browse filters: Character, Category with owned counts, Show and Sort](docs/images/browse-filters.png)

### Previewing and unlocking

1. Select an item and press **Enter / A**: it goes on your character, and the fitting-room camera shows it beside the menu.
2. Press **Enter / A** again for the options:
   - **Unlock** adds it to the wardrobe and puts your own outfit back;
   - **Unlock and wear** adds it and keeps it on;
   - **Cancel**.
   An item your character already owns offers **Wear it** instead: it stays on, and nothing is unlocked or paid. A hair, face or body look the game can't unlock (a hairstyle, tattoo, makeup and so on) offers **Apply haircut**, **Apply tattoo**, **Apply makeup** and so on: it stays on your character, the way a barber or tattoo parlour would put it on, but it is not added to the wardrobe. Both back up your saves first, like an unlock.
3. After an unlock, the row shows **PENDING SAVE** while the game autosaves, then **OWNED**. If no save happens within 90 seconds it shows **SAVE NEEDED**: save from the pause menu.

![Previewing an item with the fitting-room camera](docs/images/preview-camera.png)
![The unlock options](docs/images/unlock-options.png)

Previews and unlocks are blocked during missions, cutscenes, loading screens and character switches.

## How unlocking works

The game hands out clothing through **awards**, not by item key. For each unlock the mod:

1. **Checks** that you are in story mode, not in a mission or cutscene, playing the character the item fits, and that the item isn't paid content you don't own.
2. **Backs up your saves** (once per game session), to `mods\VertixWardrobe\backups\`. If the backup fails, nothing is unlocked.
3. With **Legit Unlock** on, **takes the store price** from your cash. Any failure after this gives the money back.
4. **Makes a one-item award** for the item, copied from the award of a similar item the game gives out, and has the game **grant it through its own transaction** (ViceHook's `awardAdd` and `itemAwardGrant`).
5. **Reads it back** from the game: the item count, then the character's wardrobe. If it isn't there, the mod says so; it never reports a false success.
6. **Asks the game to autosave.** The unlock is in your save once that save is written.

Nothing is faked: no memory edits, no list re-applied at launch, no "unlocked in the mod only". An unlocked item stays after a restart and after you remove the mod. At each start the mod checks that everything it unlocked is still owned, and logs it.

**Paid content.** Ultimate Edition items appear only if the game's own entitlement check says you own the edition; the mod never spoofs or bypasses it. Pre-order items you don't own are hidden.

## Settings

All of them are in the menu's **Settings** tab, and in `mods\VertixWardrobe\VertixWardrobe.ini`:

| Setting | Default | What it does |
|---|---|---|
| Legit Unlock | Off | Pay the store price for each unlock. Items no store sells are refused. |
| Fitting-room camera | On | A camera beside the menu during previews. Off: the game's camera, in third person. |
| Auto-turn | Off | The fitting-room camera turns slowly around your character. |
| Group colours | On | An item's colours share one row; ← → picks the colour. |
| Menu look: Size | 100% | 80% to 120%. |
| Menu look: Side | Left | Left or right. The item panel and the fitting-room camera follow it. |
| Menu look: Background | 100% | 40% to 100%: lower shows more of the game behind the menu. |
| Notifications | On | The small cards in a corner: position and size can be changed. |
| Menu key | F11 | Press Enter on it, then the new key. Pad combo: `[menu] pad_combo` in the ini. |
| Item pictures | On | `[pictures] download`: pictures from gtafits.com, downloaded the first time an item is shown, then kept. |

![The Settings tab](docs/images/settings.png)

## Files the mod keeps

Everything is in `mods\VertixWardrobe\`, never in the game's own files. Deleting any of them changes nothing in the game.

| File | What it is |
|---|---|
| `VertixWardrobe.ini` | Your settings |
| `VertixWardrobe.log` | The log of this run (the previous one is `VertixWardrobe.old.log`) |
| `backups\<date-time>\` | Copies of your saves, made before the first unlock of each session, each with a `RESTORE.txt` |
| `unlocks.txt` | What the mod unlocked, so each start can check the game still has it. Nothing is re-applied from it. |
| `favourites.txt`, `recent.txt`, `menu-state.ini` | Your favourites, recently previewed items and where the menu was |
| `looks.txt` | The looks saved in the Looks tab (you can rename one by editing its name here) |
| `owned-jason.txt`, `owned-lucia.txt` | The last wardrobe the mod read for each character, to show what the other one owns. Shown only, never used to unlock. |
| `pictures\` | Item pictures downloaded from gtafits.com |
| `icons\` | The game icons from `tools\extract-icons.ps1` (optional) |

## Restoring a save backup

1. Close the game and the runner's launcher.
2. Open the save folder named in the backup's `RESTORE.txt`. On Vodka-RDNA it is usually `%APPDATA%\app.vglalala.vodka-rdna\data\<user id>\saves`.
3. Rename that `saves` folder to `saves.before-restore`.
4. Copy the backup's `saves` folder in its place.
5. Start the game. Items unlocked after that backup are gone; everything else is as it was.

Full steps are in [docs/INSTALL.md](docs/INSTALL.md#save-backup-and-restore).

## Uninstalling

Close the game and delete `mods\VertixWardrobe.asi` and `mods\VertixWardrobe.manifest.ini`. Keep `mods\VertixWardrobe\` if you want the backups and the log.

Items you unlocked **stay**: they are in the game's wardrobe and your save.

## Limitations

- **Xbox Series build 1.0.2.1 only.** On another build the menu still opens, but unlocking is off, and the Status tab says why.
- **Outfit sets** (Outfits & Uniforms) can't be previewed: the game puts on pieces, not sets. They can still be unlocked.
- **Gloves** are an *experimental* unlock: the game never hands gloves out, so the mod borrows a watch's award. Check them in the wardrobe and after a restart.
- **Mission-only pieces** (marked *Outfit only*, such as the Mall Rats sports gloves) have no ownership record in the game. Wear them from the menu with **Keep it on**, then save an outfit at a clothing store.
- **Hair, tattoos and makeup** have no item picture (gtafits has none); the category icon shows instead.
- **ViceHook's camera functions** are only partly verified on this build. The fitting-room camera checks itself, and falls back to the game's camera if it doesn't work.

## Credits

- **[ViceHook](https://github.com/0x000NULL/vicehook)** (MIT): the plugin loader and game API, and **vicerpf** for reading the game's files.
- **Kerosene** (MIT, © 2026 ACDevkit and the Kerosene contributors): the wardrobe item names and categories.
- **LeonidaPedia:** the store prices and shop lists.
- **[gtafits.com](https://gtafits.com):** the item pictures, downloaded on your PC when first shown, never bundled.
- Button icons and menu icons are drawn from **your own game files** at run time.

Licences and details: [THIRD-PARTY.md](THIRD-PARTY.md).

---

## Building from source

You need the Visual Studio 2022 Build Tools with the C++ x64 tools (they include CMake), and an internet connection the first time.

```powershell
.\tools\fetch-sdk.ps1   # once: downloads ViceHook 0.29.2, checks its SHA-256, keeps only the SDK
.\build.ps1             # builds build\Release\VertixWardrobe.asi and stages dist\
```

`dist\mods\` is what goes into the runner's `mods` folder.

**Test without the game.** ViceHook's simulator, vhsim, runs the plugin with no game:

```powershell
cd build\vhsim
.\vhsim.exe ..\..\dist\mods\VertixWardrobe.asi --result PLAYER_PED_ID=7 --result DOES_ENTITY_EXIST=1 --ticks 2000 --key F11
```

| Path | What it is |
|---|---|
| `src/plugin.cpp` | Entry point and main loop |
| `src/menu.*`, `src/browse.*`, `src/unlocked.*` | The menu, the Browse tab and the Unlocked tab |
| `src/preview.*`, `src/fitcam.*` | Preview with exact restore, and the fitting-room camera |
| `src/unlock.*` | Unlocks, save backup and save detection |
| `src/catalog.*`, `src/gamedata.*`, `src/shopdata.*` | The item catalogue, ownership, and store prices |
| `src/gates.*`, `src/entitlement.*`, `src/runner.*` | Build, ViceHook, online and paid-edition checks; runner and save folder |
| `src/pictures.*`, `src/icons.*`, `src/padicons.*` | Item pictures, game icons and button icons |
| `docs/` | [Install](docs/INSTALL.md), [design notes](docs/01-research-and-design.md) |
