// Stage 5: real unlocks, written by the game into its own wardrobe and kept in the save.
//
// How an item is unlocked (ViceHook 0.29.2, docs/PLUGINS.md): the game hands clothing out through awards, never by key.
// awardAdd(newKey, item, like) makes a one-item award, a copy of the award of LIKE (the item itself when a game award
// lists it) cut down to ITEM; itemAwardGrant(newKey) then gives ITEM through the game's own grant transaction, which
// puts it in the active character's wardrobe. Nothing is equipped, no memory is poked, and no list is re-applied at
// launch. Unverified (2026-12-22): that the item stays after a save, a restart and the mod's removal. Stage 5's test
// is exactly that, and each start of the mod logs whether every item it unlocked is still owned.
//
// Order: back up the saves (first unlock of the session), grant, read ownership back from the game (itemCount, then
// the wardrobe list), then ask the game for its autosave. The item shows "Pending save" until a story save is written
// (ViceHook's save_done event, or a newer SARC save file in the save folder), then "Unlocked".
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>

namespace wu::unlock {

void init(HMODULE module);  // script thread, after preview::init: fiber, save events, the journal
void tick();                // main loop: save detection, the start-of-session ownership check

// "" when ITEM may be unlocked for the character played now, else why not (shown instead of the options).
std::string whyNot(uint32_t item);
// Queue an unlock of ITEM; WEAR keeps the previewed piece on afterwards. "" when queued, else why not.
std::string request(uint32_t item, bool wear);

bool working();
uint32_t target();  // the item being unlocked, 0 for none
// PendingSave: in the wardrobe, the autosave asked for. SaveNeeded: in the wardrobe, and no save came (the autosave
// couldn't be asked for, or 90 s passed): the player has to save.
enum class Mark { None, PendingSave, SaveNeeded, Unlocked, Cant };
Mark markOf(uint32_t item);       // what this session did with ITEM
const std::string& cantWhy(uint32_t item);
std::string statusLine();         // for the help box ("" for none)
const std::string& message(int* seq, bool* warn);
// For the Status tab.
std::string readiness();          // "Ready" or why not
// The session's save backup, made now if it isn't yet (Wear and Set, before a save can keep their look). FALSE and
// WHY when it couldn't be made. Script thread.
bool backupSaves(std::string& why);
std::string backupText();         // where the backup is, or that it is made before the first unlock
int unlockedThisSession();
int pendingSaves();      // unlocked this session, not in a save yet (SaveNeeded ones included)
int saveNeededCount();   // of those, the ones that need the player to save

}  // namespace wu::unlock
