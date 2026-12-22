// Stage 2 (the Mall Rats outfit): "Capture current outfit" in Settings > Diagnostics. Read only: it writes what the
// character wears now, piece by piece, to the log and to mods\VertixWardrobe\captures\capture-<time>-<lead>.txt:
//  - each piece's item, the slot it is worn in, its name, its full 12-byte asset key, whether the game counts it as
//    owned (in the wardrobe; itemCount), what the game's own lists say about it (item table, awards, unlock flags) and
//    Kerosene's flags; and the key the preview would have guessed for it, next to the real one
//  - the 8 "Outfit Slot" items (Outfits & Uniforms; likely the game's Saved Outfits slots): owned or not
//  - the Mall Rats pieces as known so far (gtafits and Kerosene's list), worn or not, owned or not, in the game's lists
//  - what changed against the previous capture of the same character this session, slot by slot
// It changes nothing in the game, so it also works during a mission (the menu opens there); only an online session
// stops it.
#pragma once

namespace wu::capture {

void start(void* module);  // HMODULE; runs in a script fiber of its own. Ignored while one is running.
bool running();

}  // namespace wu::capture
