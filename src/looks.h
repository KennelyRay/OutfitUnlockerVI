// Looks: outfits saved in the menu (the Looks tab), kept in looks.txt in the data folder, never in the game's save and
// never in its Saved Outfits slots. Each look is the pieces a lead wore when it was saved, by their own worn keys.
// Wearing one (preview::wearLook) puts back only what that lead owns, plus the hair, face and body looks and outfit-only
// pieces the menu already lets you keep on; anything else is left out and named.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "preview.h"

namespace wu::looks {

struct Look {
    int lead = 0;     // 1 Jason, 2 Lucia
    uint64_t at = 0;  // FILETIME (UTC) it was saved or last replaced
    std::string name;
    std::vector<preview::WornPiece> pieces;
};

void load();  // reads looks.txt (once, at the start)
const std::vector<Look>& all();
std::string nextName(int lead);  // "Look 3": the first number that lead's looks don't use yet
bool add(Look look);             // FALSE when looks.txt couldn't be written (the look is kept for this session)
bool replace(size_t index, std::vector<preview::WornPiece> pieces);
bool remove(size_t index);
std::string when(uint64_t at);  // "Dec 23, 14:05", local time

}  // namespace wu::looks
