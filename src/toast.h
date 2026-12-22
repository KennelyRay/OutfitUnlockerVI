// VertixWardrobe's own notifications: small one-line cards in a corner of the screen that stack and leave on their
// own. Drawn by the plugin's main loop every frame, menu open or not. [notify] in VertixWardrobe.ini sets whether they
// show, their size, how long they stay (results 2 s, failures 4 s by default) and the corner. Every notification is
// also written to the log in full, since the card shows one line and cuts the rest with "...".
#pragma once
#include <string>

namespace wu::toast {

enum class Kind { Info, Success, Warn, Error };

// Any fiber of the plugin. TITLE is the headline ("Unlocked", "Not unlocked"); DETAIL follows it on the same line,
// dimmer ("Army Sweatshirt", "the game refused the grant"). The same title and detail again while it is still shown
// restarts its time instead of stacking a copy. How long it stays comes from [notify] by kind: Warn and Error use
// the failure time.
void push(Kind kind, std::string title, std::string detail = {});
// Keys inside a DETAIL: keyToken("END") is drawn as a keycap, padToken("RB") as the game's own button icon (padicons
// names). The log, and a card too narrow for them, get their names as text.
std::string keyToken(const std::string& name);
std::string padToken(const std::string& name);
void draw();   // script thread, every frame
void clear();  // the plugin unloads

}  // namespace wu::toast
