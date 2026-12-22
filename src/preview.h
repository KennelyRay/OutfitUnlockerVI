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

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace wu::preview {

void init(HMODULE module);  // script thread, after the checks: registers the fiber, recovers a preview left by a reload
void tick();                // main script loop, every frame: holds saves while needed, restores when the game gets busy
void onUnload();            // ViceHook's unload handler (it can't wait): keeps the saves held across a reload

// Ask for a preview of ITEM on the player (restoring any other preview first). "" when it was queued, else why not.
std::string request(uint32_t item);
void restore(const char* why);  // put the player's own outfit back (no-op when nothing is previewed)
// Hold to compare, called every frame with whether the compare button is held: while it is, the player's own outfit is
// on (the preview stays: previewing() is 0 meanwhile); let go, and the previewed item goes back on.
void compare(bool hold);
bool comparing();

// Looks (looks.cpp): what the player wears now, piece by piece with the game's own keys (script thread; empty when it
// can't be read), and putting a saved look on in the fiber. WEARLOOK: "" when it was queued, else why not. Only pieces
// LEAD owns go on, plus hair, face and body looks and outfit-only pieces, and pieces the game's item table doesn't list
// as clothing; the rest are left out, their slot as it was, and named in the result.
struct WornPiece {
    uint32_t item = 0, category = 0;
    bool hasKey = false;
    std::array<uint8_t, 12> key{};
};
std::vector<WornPiece> wornNow();
std::string wearLook(int lead, const std::vector<WornPiece>& pieces, const std::string& name);

bool active();        // a preview is on or being made or undone
bool working();       // the fiber is putting a piece on or taking it off
uint32_t target();    // the item previewed or being previewed, 0 for none
// The line the menu shows about the preview ("" for none), and a message (a failure, a restore) with a sequence
// number that changes each time there's a new one.
std::string statusLine();
const std::string& message(int* seq, bool* warn, const char** title = nullptr);  // TITLE: "Preview" or "Looks"

// Stage 5 hooks. PREVIEWING: the item on the body now (0 while none, or while the fiber works). COMMIT: the previewed
// ITEM stays on (after it was unlocked and "Unlock and wear" was chosen): the saved look is let go, the saves are let go.
// FALSE when ITEM isn't the one on the body. LASTRESTOREOK: the last restore put the look back exactly.
uint32_t previewing();
bool commit(uint32_t item, const char* why = "unlocked and worn");
bool lastRestoreOk();

}  // namespace wu::preview
