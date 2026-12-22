# VertixWardrobe: Stage 1 research report and design

Status: research complete. Updated 2026-12-22 with the player's decisions (section 0) and the runner licensing review (section 3.7).

## 0. Decisions from the player (2026-12-22)

| # | Decision | Effect on the design |
|---|---|---|
| 1 | ViceHook works on both VODKA and Vodka-RDNA (tested by the player). | Test T1 is done. The runner is still logged at start. |
| 2 | Unlock scope: only items the game lets you **buy**, or get from **encounters** and **looting**. No temporary items. | The catalog keeps only items that some game award or shop grants. Mission-only, NPC-only and made-up items are left out. Candidate signals, all to be tested in stage 3: the shop lists (`shopItems`, `catalogGet("shopitem")`), `UNLOCK::_UNLOCK_IS_LOOTABLE` (guide), and the buy-award data (`_ITEMDATABASE_FILLOUT_BUY_AWARD_*`, guide). |
| 3 | Add a **"Legit Unlock"** setting: when on, an unlock costs the item's store price, as if bought. | See section 4.1. The setting exists from stage 2 (saved in the ini). Charging happens from stage 5. |
| 4 | Game version is **1.0.2.1**. | Matches the only build the tools support. |
| 5 | The menu key is **F11**. | Default `key=F11`. Both runners also read F11, but only to dismiss a performance alert that is on screen, so this is harmless. The controller default is RB + d-pad up. |

Every claim below has a source tag:

- **[V]** Verified: read verbatim in the project's own docs or source.
- **[S]** Read only in a summary of a long page. Probably right, but check it.
- **[U]** Unverified: my inference. Each one has a test in section 9.

I invented no native names, hashes or offsets. Every one below is quoted from the ViceHook native database, the ViceHook docs or Kerosene's source.

---

## 1. Environment facts

| Item | Finding | Tag |
|---|---|---|
| Game build | Every tool supports exactly one build: **Xbox Series 1.0.2.1** (`game_scarlett_master.exe`, PE timestamp `1794606036`). Your prompt still has the `[GAME BUILD]` placeholder. Confirm you are on 1.0.2.1. | V |
| ViceHook | Upstream is `github.com/0x000NULL/vicehook`. Latest is **0.29.2**, released 2026-12-22. MIT; native DB CC BY 4.0. `Kabosune/vicehook` is a stale fork with no releases, so don't use it. Check the zip SHA-256 `b259d1b9…8dd56` with `gh attestation verify`. | V |
| VODKA | `skuza-oss/vodka`, GPL-3.0. Loads `.dll`/`.asi` from `mods\` beside `vodka.exe`. "ViceHook manages nearby ASI files." Fake VODKA builds are circulating, so check SHA256SUMS. | V |
| Vodka-RDNA | `VGLALALA/vodka-rdna`, GPL-3.0. Latest stable is v1.4.2; v1.5.0-pre.2 is a pre-release. Same `mods\` folder. ".asi files beside ViceHook (`vicehook.dll`) are left to it." It may launch **`vodka-znver5.exe`** on Ryzen 9000. | V |
| ViceHook on Vodka-RDNA | **Not tested by ViceHook.** Its docs never mention AMD, RDNA or vodka-rdna, and every test rig is NVIDIA. Two pieces of indirect evidence: the vodka-rdna README expects ViceHook, and Kerosene's larp zip (which bundles ViceHook) lists vodka-rdna as supported. Stage 2 confirms it. | U |
| Saves on disk | VODKA uses `%LOCALAPPDATA%\larp\data`, or a `data\` folder beside the exe. Vodka-RDNA's README gives both `%APPDATA%\app.vglalala.vodka-rdna\data` and `%LOCALAPPDATA%\larp\data`, which conflict. `vodka.exe config` prints the active path. Neither runner documents save file names or format. | V |
| Entitlements | **Neither runner mentions DLC, editions, add-ons or Store licensing.** | V |
| Online | ViceHook: "Nothing in it touches online play." Neither runner documents game online support. | V |

## 2. How the reference mods work, and their licenses

| Mod | License | Loader | Can we reuse code? |
|---|---|---|---|
| **Kerosene** (`ACDevkit/Kerosene`) | MIT | ViceHook | Yes, with the copyright notice kept. |
| **Wardrobe Studio** (`SirReborn/wardrobe-studio`) | "All rights reserved… source-available" | ViceHook or VISE | **No.** We may read it, but not reuse its code or data. |
| **VISE** | Not checked in detail | Its own loader | Not needed. ViceHook hosts VISE plugins. |

What they teach:

- **Kerosene** walks the game's own inventory tree [V, `src/wardrobe.cpp`]:
  - `_INVENTORY_GET_INVENTORY_ID_FROM_PED` `0x5C09919CEC2DCB5D`
  - `INVENTORY_GET_GUID_FROM_ITEMID` `0xE7A37576779202C1`
  - `INVENTORY_GET_INVENTORY_ITEM` `0x3B546F7668FF1710`
  - `_INVENTORY_GET_INVENTORY_ITEM_CHILD` `0xD4C7C4BB3265B7A0`

  The tree has one character node per lead (item `0x4F31C2D3`; Jason `0x072B3FF4`, Lucia `0xD058819F`). Each character node has a wardrobe child. Each record holds GUID, item, slot, worn flag and child count. **This is the game's real ownership data**, and it lives in the save.
- Kerosene's own known-limits doc is the most important finding [V]: *"a piece the game won't add to their wardrobe (most unowned ones) is worn on the live look only, so a safe house, a respawn, a mission or Put Clothes Back takes it off again."* That is a shadow unlock, and Kerosene accepts it. **We must not.**
- **Wardrobe Studio** adds new items to the game's tables. Its README says: *"If you play and save without Wardrobe Studio, the added pieces leave that save."* ViceHook confirms the reason [V]: *"A made item does not survive a save and a load: the game drops an item it doesn't know when it loads."* So **only items that already exist in the base game can be permanently owned.** We never create items.

## 3. Your research questions

### 3.1 How items are identified, named and categorized

- **ID:** a 32-bit joaat hash of the item id. `itemCount` takes this key and `wardrobeItems` returns it [V]. Worn pieces also carry a 12-byte asset key (item, gender, pack) used for equipping [V, Kerosene `metaped.cpp`].
- **Name:**
  - `catalogGet(kind, …)` returns JSON with `key`, `label` and `name` "in the language the game shows now". The doc doesn't list the `kind` values. [V; kinds U]
  - `textLabelGet(label, …)` resolves a label hash [V].
  - If neither gives a name, we show the hex ID.
- **Category:** `pedWorn` returns a category, "the slot it is worn in" [V]. Kerosene groups 6,311 catalog items into 43 categories with male and female titles [V/S]. We derive categories from the game's slot field at runtime and map them to display groups (Tops, Bottoms, …).
- **Character:** Kerosene tags each item with a gender, plus a fallback for untagged items. Jason is male and Lucia is female [V]. A few items may fit both.

### 3.2 Where ownership is stored

- Per character, in the inventory tree under that lead's character node, in the wardrobe child [V].
- It is written to the game save in the runner's `data` folder [V that the folder exists; U for the exact file].
- Jason and Lucia have **separate** wardrobes [V].

### 3.3 Native, or a save/memory change?

There are three candidate paths that write real ownership. All three are ViceHook exports wrapping the game's own transaction code, so none edits the save file or raw memory.

| Path | How | Persistence evidence | Use? |
|---|---|---|---|
| **A. Grant an existing game award** that contains the item | `itemAwardGrant(award)` / Lua `vh.item_award` | Docs [V]: *"It stays with the save, and a reload or uninstall doesn't take it back."* | **Primary.** This is how the game itself hands out clothing. |
| **B. A zero-cost purchase transaction** | Kerosene's `wallet::addItems` ("the game's purchase transaction, no price") | Not documented for clothing [U] | Fallback, only if stage 5 proves it persists. |
| **C. A mod-made award for an existing item** | `awardAdd` + `itemAwardGrant` (0.29.2) | The award is session-only. Whether the *granted item* survives without the mod is unknown [U]. | Only if stage 5 proves it persists. |

Not allowed, by your rules:

- `itemInfoAdd` (made items get dropped on load)
- equipping only (`pedWornEquip`)
- a mod-side list re-applied at launch

Also ruled out: `VI_GIVE_ITEM_TO_PED_ASYNC`. Kerosene says it "only reaches the weapon inventory" [V].

**Consequence:** an item gets "Unlock" only if we can find an award or transaction that grants it. Otherwise the menu marks it **"Can't be permanently unlocked"** and says why. Kerosene's experience suggests this may apply to many items. Stage 3 will show the real proportion.

### 3.4 Does the game reset ownership?

| Case | Finding | Tag |
|---|---|---|
| Items unknown to the game | Dropped on load | V |
| Game items in the inventory tree | Nothing found says the game removes them | U |
| Wardrobe Studio's "the game may dress your character again after load" | Concerns the **worn** outfit, not ownership | V |
| Missions and safehouses | Re-dress the character (worn look) | V |
| Award unlock flags (`_ITEMDATABASE_FILLOUT_AWARD_UNLOCK_FLAG` `0x35D6BF6472FD66B7`) | Might be re-checked on load, for example against story progress or entitlement | S / U |

The stage 5 test (unlock, save, remove the mod, restart, mission, switch) is the only real proof.

### 3.5 Lua or C++?

**Recommendation: a C++ `.asi`.**

The functions we need (`wardrobeItems`, `outfitSave`/`outfitApply`, `giveItem`, `presentRegister`, memory reads of the inventory records) are documented only for C++. Lua's `vh.mem_read` is capped at 4 KB a call and is read-only [S]. Lua is also capped at 2,000 items a page [V], which is too few for a catalog of thousands. C++ lets us draw our own virtualised list with `drawRect`/`drawText` and render only the visible rows.

### 3.6 Ultimate Edition items

- **Contents (fan data, not official):**
  - About 194 clothing items: 84 for Jason, 103 for Lucia, 7 for both. Mostly sold at **Stock 305** (Stockyard), which opens only with that edition.
  - Separately, the **Vintage Vice City Pack** is a pre-order bonus, not part of the Ultimate Edition: a pastel linen suit (Jason) and a red sequin mini dress (Lucia). gtafits.com says the game files tag it as a pre-order award.

  We won't hardcode this list. Membership comes from the game's own award and unlock-flag data at runtime.
- **How the game checks it:** **unknown.**
  - The native DB has no ENTITLEMENT, EDITION or PURCHASE natives in the parts read. Only about 45% of the page was read verbatim, and the rest is unnamed hashes.
  - The candidates are the award unlock flags and `ITEMDATABASE_IS_BUYABLE_AWARD_VALID` (`0xC05BDDEBB318ACDF`) [S].
  - Whether these flags check an edition at all is unproven [U].
- **Rule (your spec):** we use only the game's own answer, never spoof it, and treat "can't determine" as not owned. The same rule excludes the pre-order pack and any other paid content.

### 3.7 Do the runners pass ownership through?

**No. Neither runner contacts the Microsoft Store.** [V]

The source is `crates/larp-hle/src/modules/xstore.rs` and `xpackage.rs`, which are the same in both repos:

| Licensing call | What the runner answers |
|---|---|
| Game licence | Always "active, full, not trial" |
| Add-on licence query | `E_NOTIMPL` |
| Entitled products | Empty: "The user owns no add-ons" |
| Associated products, purchase | A network error |
| Package enumeration and mount | "none installed" / refused |
| **Durable licence** | "Owned" **only for ids in the `LARP_OWNED` environment variable**, which the player sets. The source names `9PN4LLBR8RCH` as "the Ultimate Edition Upgrade". |

**What this means:**

1. Under these runners, the game's answer depends on the path the game uses. If it uses the durable-licence path, the answer is whatever `LARP_OWNED` declares. If it uses any other path, the answer is always "not owned". No path verifies a purchase.
2. VertixWardrobe **never sets or suggests a value for `LARP_OWNED`, and never changes what the game or the runner answers.** It reads only the game's own result.
3. It logs whether `LARP_OWNED` lists the upgrade id, as context for diagnosis only, and never uses it to decide.
4. Until the game's own check is identified (stage 3), the result is **Unknown, so treated as not owned**. Ultimate Edition items stay hidden and uncounted, and the log says why.

The in-game test T5 still compares the game's answer for an Ultimate Edition award with its answer for a free one.

## 4. Proposed design

```
VertixWardrobe.asi  (C++20, x64, links ViceHook.lib, ViceHook >= 0.29.2)
├─ core/      Startup gates: build check, ViceHook version check (getHookFeature for every export used), online check
├─ runner/    THE ONLY runner-specific code: detect VODKA vs Vodka-RDNA (exe name incl. vodka-znver5.exe),
│             locate the data/save folder, save-file timestamp watcher
├─ game/      Wrappers for natives and exports, each with an expected-result check; inventory tree reader (Kerosene method, MIT)
├─ catalog/   Builds the catalog once per session → cached to catalog_cache.bin (keyed by build + language)
├─ ownership/ Read ownership from the tree; find a grant path (award A / B / C); grant; read back
├─ entitle/   Ultimate Edition and paid-content detection → Owned / NotOwned / Unknown (Unknown = NotOwned + logged reason)
├─ preview/   Snapshot the outfit (outfitSave + pedWornKeys, incl. hair/accessories) → try on → restore
├─ save/      holdGameSaves around a grant; backup before the first unlock; watch for the save → Pending save → Unlocked
├─ guard/     Blocks actions during missions (mission events/getFlowState), switches (IS_PLAYER_SWITCH_IN_PROGRESS [S]),
│             loading screens (DLC::GET_IS_LOADING_SCREEN_ACTIVE [V]), fades, and cutscenes (no native found yet [U])
└─ ui/        Own renderer: draws only visible rows, live search over a pre-lowercased index, filters, two tabs, counts
```

Key behaviours:

- **Hotkey:** **F11**, as you asked; it was PageUp in the first draft. The controller default is **RB + d-pad up**. ViceMenu uses RB + d-pad right and Kerosene uses RB + d-pad left. [U: test T8 checks it in game.] Both are configurable.

  Never bound by default:

  | Keys | Used by |
  |---|---|
  | F5–F11 | Both runners |
  | F2, F3, F4, F12 | Kerosene under VODKA |
  | F4 | ViceMenu |
  | `` ` `` and Insert | ViceHook |
  | `[` `]`, U, O, 7–0 | VODKA |
  | Alt+Enter | Both runners |

  At startup we register with `inputClaim` and log any conflict it reports. While the menu is open, game input is blocked with `blockGameInput` every frame.
- **Unlock flow:**
  1. Run the guards.
  2. Check the Ultimate Edition / paid gate.
  3. Back up the save before the first unlock.
  4. Pause autosaves with `holdGameSaves`.
  5. Grant.
  6. **Read ownership back from the tree.** If it isn't there, report failure and never claim success.
  7. Release the save hold.
  8. Show **Pending save** and prompt you to save. ViceHook's save events don't see pause-menu saves, so the runner module watches the save file's timestamp.
  9. Show **Unlocked**.
- **Character:** an unlock targets the **active** character only. Unlocking the other lead requires switching to them. Writing into an inactive lead's node is untested, so v1 won't do it.
- **Unsupported build, missing export, or online detected:** unlocking is disabled, the reason is logged and shown, and nothing crashes.
- **Files:** `VertixWardrobe.ini` (config), `VertixWardrobe.log`, `catalog_cache.bin`, and `backups\<timestamp>\`, all in `mods\VertixWardrobe\`.

### 4.1 Legit Unlock (decision 3)

**Setting.** `[unlock] legit_unlock=0|1` in the ini, and a toggle on the Settings tab. It is off by default.

**Price.** The price is the game's own acquire cost for the item's buy award. The candidate natives are guide-tagged, so stage 3 must verify them before use:

- `_ITEMDATABASE_FILLOUT_BUY_AWARD_ACQUIRE_COSTS` `0x8985F65D4AD1DF09`
- `_ITEMDATABASE_GET_ACQUIRE_COST` `0x985DA88A988D57C3`

The menu shows the price before you confirm. **An item with no readable price can't be legit-unlocked.** If an item is only obtainable from looting or encounters, the menu says so ("not sold anywhere: turn Legit Unlock off to unlock it free"). We never guess a price.

**Payment.** ViceHook's `moneyAdd(VH_MONEY_WALLET, -price)` takes the money "the way the game takes it", and returns FALSE when the wallet has less. The money comes from the **current character's cash**, which is `moneyGet(VH_MONEY_WALLET)`. The bank is not used, because ViceHook can't take money out of the bank yet.

**Order.** The steps run in this order so you can never lose money without getting the item:

1. Check that cash ≥ price.
2. Charge.
3. Grant the item.
4. Read ownership back.
5. If the grant failed, refund with `moneyAdd(+price)`, check that the cash is back, and report the exact outcome. A refund that fails is reported as a failure and never hidden.

**Award sets.** An award can contain several pieces (ViceHook: "an award gives a set of pieces"). If the only grant path for an item also gives other pieces, the menu lists them before you confirm. With Legit Unlock on, the price is the total of every piece you don't own yet.

### 4.2 Stage 3 findings: telling paid items apart, and the game's own Ultimate Edition answer

Source: the Octane mod, a Kerosene fork, MIT, © 2026 Nihtmaere (`src/unlocks.cpp` and Octane-Classic `research/unlocks/NOTES.md`). It is static analysis of build 1.0.2.1. Octane's author ran the unlock-table part in game. The award-catalog part is **not** checked in game yet [U].

**Paid content is defined by the game's own awards:**

| Award | What it does | Paid group |
|---|---|---|
| `370622CB` | Locks 304 wardrobe pieces: the stock of Stock 305, Electric Fang Tattoo and Sara's Unisex Salon | Ultimate Edition |
| `001414A1` | Unlocks 302 of those pieces | Ultimate Edition |
| `90EE1CD2`, `612037F0` (and `EF8FEB56`, named only in the notes) | 12 pieces in an 80s style | Pre-order pack |

**Unlocks aren't saved.** On each save load, the game rebuilds its unlock table from the awards the player holds. So the game's verdict on the edition shows in the unlock flags of exactly those items.

**Rule** (`src/entitlement.cpp`):

| What the game reports | Result |
|---|---|
| ≥ 90 % of the group's items unlocked | **Owned** |
| All of them locked | **Not owned** |
| Anything in between, or anything unreadable | **Unknown**, which counts as not owned |

A control check comes first: at least 100 ordinary items must read as unlocked, otherwise the flag bit isn't trusted.

**Never granted.** The mod never grants these awards and never changes unlock flags. Octane does change unlock flags; this mod copies only Octane's *reading* code.

**If the paid lists can't be read:** every award-locked item is hidden (684 in Kerosene's data). That hides more than strictly necessary, but never too little.

**Scope (decision 2) as built.** An item is kept when at least one of these holds:

- **Shop:** Kerosene says some shop sells it, or the game's unlock flags mark it purchasable.
- **Award:** some non-paid game award hands it out (encounters, challenges, story rewards that stay).
- **Loot:** the unlock flags mark it lootable.

Left out: items Kerosene marks "never unlocked", and items with no shop, award or loot source.

**Ownership** is the game's `wardrobeItems()` for the active player, read again each second while the menu is open. The game answers only for the lead being played. The other lead's wardrobe is the last one read this session, and the menu says how old it is. Nothing about ownership is stored by the mod.

## 5. Code reuse plan

- **Kerosene (MIT):** the inventory-tree walk and record offsets, the gender tagging, and the runner key exclusions. Credited in `THIRD-PARTY.md`.
- **ViceHook SDK (MIT) and natives.h (CC BY 4.0):** linked, credited.
- **Wardrobe Studio:** no reuse.
- **Game data:** we ship no catalog or names. Everything is read from your game at runtime.

## 6. Risks, in order

1. **Many items may have no persistent grant path.** That would be the honest result, and those items get marked "Can't be permanently unlocked".
2. **We can't detect the Ultimate Edition** if the runners stub licensing. Then those items stay hidden.
3. **Saves are only half observable.** No documented "request a save" call exists; `_QUEUE_SAVEGAME_OPERATION` is guide-tagged with ops 0 and 1, meaning unknown.
4. **No cutscene native has been found yet.**
5. **ViceHook is untested on Vodka-RDNA.**
6. **ViceHook 0.29.2 is a day old.** `wardrobeItems`, `awardAdd` and `pedWornEquip` are new in it.

## 7. Save backup and restore (draft)

**Backup.** Before the first unlock of a session, the mod copies the runner's whole save folder to `mods\VertixWardrobe\backups\<yyyyMMdd-HHmmss>\` and logs the path.

**Restore.**

1. Close the game.
2. Run `vodka.exe config` to find the active data folder.
3. Copy that folder somewhere safe, so nothing is lost if you change your mind.
4. Copy the backup's contents over the data folder.
5. Start the game.

### 7.1 Stage 5 decisions (2026-12-22)

- **Unlock path: C, a one-item award per item** (`awardAdd(joaat("wardrobe_unlocker_<item>"), item, like)` then `itemAwardGrant`). The game's own grant puts exactly that one item in the active character's wardrobe. Path A (granting the game's own award that lists the item) was not chosen: an award lists about 24 items on average (6,203 items over 263 awards), and granting one may complete a challenge for good (Octane's notes). LIKE is the item itself when a free game award lists it; otherwise it is a free item of the same category and fit.
- **Readback:** `itemCount` ≥ 1 and the item in `wardrobeItems`. Otherwise the item is marked "Can't be permanently unlocked", with the reason.
- **Save:** `VI_START_FREE_ROAM_AUTOSAVE` (verified-descriptive). "Pending save" until ViceHook's `save_done` event or a newer `SARC*` file in the save folder; then "Unlocked". `_QUEUE_SAVEGAME_OPERATION` is not used.
- **Journal:** `unlocks.txt` records each unlock. Each start checks those items are still owned, and nothing is re-applied from it.
- **Legit Unlock:** refused for now. No verified price reader exists, and the acquire-cost natives are guide-named and take a buffer of unknown layout.
- **Backup:** the backup copies only `<user id>\saves` (about 1.5 MB on the test machine). The restore steps are in INSTALL.md.

## 8. Stages after this one

- **Stage 2:** the plugin loads on both runners, the menu opens, the log works, and the log reports the Ultimate Edition result (Owned / NotOwned / Unknown + reason). The runner-licensing source review happens here.
- **Stages 3–6:** as in your plan. **Stage 5 is a hard gate:** nothing past it until one item per character survives mod removal and a restart.

## 9. In-game tests for the unverified points

Stage 2 ships these as a read-only **probe mode** (`[debug] probe=1`). Results go to the log; nothing is written to the game.

| # | Confirms | Test |
|---|---|---|
| T1 | ViceHook runs on Vodka-RDNA | Start the game on Vodka-RDNA. `ViceHook.log` shows "Xbox Series 1.0.2.1" and our "loaded" line. |
| T2 | The inventory tree reader | The log prints Jason's wardrobe count for one category. Compare it with the in-game wardrobe. |
| T3 | Catalog sources | The probe calls `catalogGet` for each candidate kind and logs which return clothing, plus the label resolution rate. |
| T4 | Grant paths | For 20 owned and 20 locked items, log the awards that contain each one (via the ITEMDATABASE award natives). |
| T5 | Ultimate Edition detection | For an item sold at Stock 305 and a base-game item, log the unlock flag and `IS_BUYABLE_AWARD_VALID`. Then visit Stock 305 and note whether it is open. |
| T6 | Save detection | Save from the pause menu. The log should show the save file and its new timestamp. |
| T7 | Online and state checks | The log shows online-check results, mission events and the switch flag during a character switch. |
| T8 | Hotkeys | Press PageUp and LB + d-pad up in free roam on each runner. Nothing else should react. |
