// The player's own item lists, kept by the mod in mods\VertixWardrobe (never in the game's save): favourites
// (favourites.txt) and the last 20 items previewed (recent.txt). One item key per line; deleting a file empties its list.
// Script thread only.
#pragma once
#include <cstdint>
#include <vector>

namespace wu::lists {

void load();  // menu::init: reads both files (logged)

bool favourite(uint32_t item);
bool toggleFavourite(uint32_t item);  // the new state; the file is written at once
const std::vector<uint32_t>& favourites();

void addRecent(uint32_t item);  // to the front (moved there if listed), 20 at most; written at once
const std::vector<uint32_t>& recent();  // newest first
int recentRank(uint32_t item);  // 0 newest, -1 not listed

uint32_t version();  // changes whenever either list does

}  // namespace wu::lists
