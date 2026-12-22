// The game's own controller button icons, drawn from ViceHook's gameAtlas: the 38 shapes of the player's own
// input_icons.gfx (Main_Button_<n>), which vicerpf copies out of the game folder. Which number is which button was read
// from that file (each shape drawn and looked at; the file names them by number only). The atlas takes a few seconds
// to make the first time: until then, or if it fails, nothing is drawn here and the caller draws its own keycap.
#pragma once
#include <string>

namespace wu::padicons {

enum class Btn { A, B, X, Y, LB, RB, LT, RT, DpadUp, DpadDown, DpadLeft, DpadRight, DpadUpDown, DpadLeftRight,
                 LStick, RStick, LStickClick, RStickClick, RStickUpDown, Menu, View };

// The button a name stands for: ViceHook-style names as [menu] pad_combo takes them ("A", "RB", "DPAD_UP", "LS",
// "MENU", "VIEW", ...) and the menu's own ("DPAD_UD", "DPAD_LR", "RS_UD"). FALSE for a name that is no button.
bool fromName(const std::string& name, Btn& out);
// Short text for the button, for a keycap while its icon can't be drawn ("A", "RB", the arrows).
std::string fallbackText(Btn b);

// Call once per frame from the draw callback: asks ViceHook for the atlas until it is ready or has failed (logged).
void tick();
bool ready();
// The icon's width when drawn H tall (0 while it can't be drawn), and drawing it with its left edge at X, centred on
// CY: the width drawn, 0 when nothing was.
float width(Btn b, float h);
float draw(Btn b, float x, float cy, float h, float opacity = 1.f);

}  // namespace wu::padicons
