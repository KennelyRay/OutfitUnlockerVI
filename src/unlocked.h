// The Unlocked tab: what Jason and Lucia own, read from the game's own wardrobe (items bought, looted or earned in the
// story count, not only the ones this mod unlocked), grouped by category with counts ("Hats & Caps: 12/48"). Enter on a
// category lists its owned items; Enter on an item previews it, as in Browse. Counts are rebuilt only when the
// ownership or the catalog changes, and only the rows on screen are built.
#pragma once
#include "ui.h"

namespace wu::unlocked {

void onMenuOpen();  // the character shown follows the lead being played
int count();
bool selectable(int i);
ui::Row row(int i);

}  // namespace wu::unlocked
