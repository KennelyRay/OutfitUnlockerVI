// Stage 4: preview an item on the player and put the player's own outfit back exactly.
//
// The look is saved whole with outfitSave (every piece, hair and accessories included) and also piece by piece with
// pedWornKeys, and written to preview-restore.txt. A preview puts one piece on with pedWornEquip. Restoring applies the
// saved outfit with outfitApply, checks the worn items against the saved list, and if they differ puts the pieces back
// one by one by their own keys. While a preview is on, the game's saves are held, so no save can keep the previewed look.
//
// The work runs in a script fiber of its own: pedWornEquip and outfitApply wait for the game to load assets (up to 6 s
// and 5 s), and the menu keeps drawing meanwhile.
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>

namespace wu::preview {

void init(HMODULE module);  // script thread, after the checks: registers the fiber, recovers a preview left by a reload
void tick();                // main script loop, every frame: holds saves while needed, restores when the game gets busy
void onUnload();            // ViceHook's unload handler (it can't wait): keeps the saves held across a reload

// Ask for a preview of ITEM on the player (restoring any other preview first). "" when it was queued, else why not.
std::string request(uint32_t item);
void restore(const char* why);  // put the player's own outfit back (no-op when nothing is previewed)

bool active();        // a preview is on or being made or undone
bool working();       // the fiber is putting a piece on or taking it off
uint32_t target();    // the item previewed or being previewed, 0 for none
// The line the menu shows about the preview ("" for none), and a message (a failure, a restore) with a sequence
// number that changes each time there's a new one.
std::string statusLine();
const std::string& message(int* seq, bool* warn);

// Stage 5 hooks. PREVIEWING: the item on the body now (0 while none, or while the fiber works). COMMIT: the previewed
// ITEM stays on (after it was unlocked and "Unlock and wear" was chosen): the saved look is let go, the saves are let go.
// FALSE when ITEM isn't the one on the body. LASTRESTOREOK: the last restore put the look back exactly.
uint32_t previewing();
bool commit(uint32_t item, const char* why = "unlocked and worn");
bool lastRestoreOk();

}  // namespace wu::preview
