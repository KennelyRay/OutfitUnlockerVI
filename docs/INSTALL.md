# Installing VertixWardrobe 0.13.1

You need:

- GTA VI Xbox Series build **1.0.2.1**, on VODKA or Vodka-RDNA.
- **ViceHook 0.29.2 or newer**, installed with its `install.bat`. Download it only from `github.com/0x000NULL/vicehook/releases`. The 0.29.2 zip's SHA-256 is `b259d1b9e0b840665075d0ab5bfd0a53a9cb8e09b28ffa24d266009676b8dd56`.

The runner's `mods` folder is the one beside `vodka.exe`, or the folder set in `LARP_MODS_DIR`. ViceHook's installer puts `ViceHook.dll` there.

**vicerpf (optional).** ViceHook's `install.bat` copies the zip's `vicerpf\` folder to `%LOCALAPPDATA%\ViceHook\vicerpf`. If you copied `ViceHook.dll` by hand, copy that folder too. The mod asks it for item ids and for names of items Kerosene's list doesn't have. The English names themselves come with the mod.

**ViSE is not ViceHook.** ViSE ships its own `ViceHook.dll`, a stand-in for an older ViceHook. It doesn't have the functions this mod needs, and Windows refuses to load the mod with it. Use the real ViceHook 0.29.2.

## VODKA (skuza-oss/vodka)

1. Close the game. VODKA's README says: "Close the game before switching mods on or off."
2. Copy everything from `dist\mods\` into VODKA's `mods` folder, so you have:
   ```
   mods\ViceHook.dll                          (from ViceHook)
   mods\VertixWardrobe.asi
   mods\VertixWardrobe.manifest.ini
   mods\VertixWardrobe\VertixWardrobe.ini
   ```
   VODKA's launcher can open the folder for you: **Mods → Folders → Open folder**.
3. Start the game and load your story save. After a few seconds a card says **"Ready: F11 or RB + D-pad up opens the wardrobe"**.

## Vodka-RDNA (VGLALALA/vodka-rdna)

1. Close the game.
2. Copy the same files into the `mods` folder beside Vodka-RDNA's `vodka.exe`. Vodka-RDNA leaves `.asi` files beside `vicehook.dll` to ViceHook.
3. On a Ryzen 9000 CPU, the launcher may start `vodka-znver5.exe`. It uses the same `mods` folder, and the mod recognises it as Vodka-RDNA.
4. Start the game and load your save, as above.

## Upgrading from Wardrobe Unlocker (0.6.x)

The mod is now called VertixWardrobe. With the game closed:

1. Delete `mods\WardrobeUnlocker.asi` and `mods\WardrobeUnlocker.manifest.ini`. If you leave them, two copies of the mod load.
2. Copy `VertixWardrobe.asi` and `VertixWardrobe.manifest.ini` into `mods\`.
3. Leave the `mods\WardrobeUnlocker\` folder. On first start, the mod renames it to `mods\VertixWardrobe\` and its ini to `VertixWardrobe.ini`, so your menu key, save backups and `unlocks.txt` carry over. The log then says `Moved the old mods\WardrobeUnlocker folder ...`. If a `mods\VertixWardrobe\` folder already exists, nothing is moved.

**Optional: the blur behind the menu.** The menu and its notifications blur the game behind them only when ViceHook draws in the game's frame (`ViceHook.ini`, `[overlay]` `in_frame=1`). This is a ViceHook setting that applies to every plugin, and I haven't tried it on your setup. Without it, the panels are a dark, nearly opaque glass and look the same otherwise.

## Files the mod writes

All of them are in `mods\VertixWardrobe\`:

| File | What it is |
|---|---|
| `VertixWardrobe.log` | This run's log. The previous run's log is kept as `VertixWardrobe.old.log`. Important lines also go to `ViceHook.log`. |
| `VertixWardrobe.ini` | Settings (see the comments in the file). |
| `probe\` | Only with `[debug] dump_catalog=1`: the game's catalogues and your owned-item list. These are read from your own game. |
| `unlocks.txt` | Each item this mod unlocked, with its state (pending, saved, lost). Each start checks that the game still has them and logs `Unlock check:` lines. Nothing is re-applied from it, and deleting it changes nothing in the game. |
| `backups\<date-time>\` | A copy of your saves, made before the first unlock of each game session, with a `RESTORE.txt`. |
| `preview-restore.txt` | Only during a preview: the outfit to put back if the plugin reloads. Deleted afterwards. |

## Removing it

Close the game, then delete `mods\VertixWardrobe.asi` and `mods\VertixWardrobe.manifest.ini`. Keep the `mods\VertixWardrobe\` folder if you want the save backups and the log; otherwise delete it too.

Items the mod unlocked stay: they are in the game's own wardrobe and in your save.

## Save backup and restore

Before the first unlock of each game session, the mod copies your saves to `mods\VertixWardrobe\backups\<date-time>\`. If the copy fails, it doesn't unlock anything. The Status tab's **Save backup** row and a `Unlock: saves backed up ...` line in the log say where the copy went.

Where the saves are: the runner's save folder, then `<user id>\saves`. On Vodka-RDNA that is usually
`%APPDATA%\app.vglalala.vodka-rdna\data\<user id>\saves`; on VODKA, see the `Runner: save folder` lines in the log.
Each backup has a `RESTORE.txt` that names the folders it copied.

To restore a backup:

1. Close the game completely. Close the runner's launcher too.
2. Open the save folder named in the backup's `RESTORE.txt` (for example `...\data\<user id>\saves`).
3. Rename that `saves` folder to `saves.before-restore`, so nothing is lost.
4. Copy the backup's `<n>-<user id>\saves` folder into the user folder (for example `...\data\<user id>\`), so it becomes the new `saves` folder.
5. Start the game and load your save. Items unlocked after that backup are gone, and everything else is as it was when the backup was made.

To undo a restore, put `saves.before-restore` back the same way.
