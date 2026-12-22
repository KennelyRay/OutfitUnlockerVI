// Pictures from the game's own UI store, drawn in the menu: ViceHook's createTexture("game-picture:<name>"), which loads a
// picture of the game's UI by its texture name, as it is (its own size and alpha). A picture the game hasn't got, or
// can't give yet, simply isn't drawn: the menu looks as it does without it. Which names exist was read from the
// player's own game files with vicerpf; each is checked again here, and the log says which ones loaded.
#pragma once
#include <string>

namespace wu::icons {

// Draws the picture NAME into X, Y, W, H (H <= 0: the picture's own aspect). FALSE while it loads or when the game
// has none by that name (then nothing is drawn, and the caller draws its own fallback).
bool draw(const std::string& name, float x, float y, float w, float h, float opacity = 1.f);
bool ready(const std::string& name);  // loaded and drawable now (starts the load)

}  // namespace wu::icons

namespace wu::icons {
// Script thread, each frame the menu is open: asks the game to keep the texture dictionaries these pictures are in
// loaded (pausemenu_textures, character_switch), until each answers. Logged once.
void requestDictionaries();
// A square picture of the game's, H tall, at X, Y (its width from the window's aspect). FALSE when not drawn.
bool square(const std::string& name, float x, float y, float h, float opacity = 1.f);
// The game's picture for a wardrobe category (Kerosene's category names), from the map's store and activity icons:
// the clothes store's T-shirt for tops, the shoe store's trainer, the barber's scissors, ... A category with no
// picture of its own gets the hanger. Never null.
const char* forCategory(const std::string& category);
}  // namespace wu::icons
