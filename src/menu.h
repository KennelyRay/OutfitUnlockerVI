// The in-game menu: ViceHook's 2D overlay, opened and closed with the configured key (F11) or pad combo.
// While it is open, the mod is the top input owner, so the game gets no keyboard, mouse, d-pad, A or B.
#pragma once
#include <windows.h>

namespace wu::menu {

void init(HMODULE module);
void onKey(DWORD vk, bool down, bool wasDown);  // from the keyboard handler (script thread)
void tick();                                    // every frame, from the main script fiber
void close();
bool isOpen();

}  // namespace wu::menu
