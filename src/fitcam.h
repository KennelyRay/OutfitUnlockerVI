// The fitting-room camera: while an item is previewed, a scripted camera in front of the character shows them on the
// right of the screen, beside the menu, framed for the item: a close-up on the body part it is worn on (face, neck,
// wrist, hand, legs, feet), the upper body, or the whole body. The player turns it with Left/Right (or the d-pad, or the
// right stick) and zooms with the mouse wheel or the right stick: zooming out passes through the upper body to the
// whole body.
//
// Unverified (2026-12-22): ViceHook's native list names the CAM natives "corroborated" (from the code's layout, not
// checked in game), and their arguments are read as GTA V's. "DEFAULT_SCRIPTED_CAMERA" is the camera name ViceMenu
// uses on this build. So the camera checks itself: 15 frames after it starts, the game's final rendered camera
// position must be where this camera is. If it isn't, the camera is taken down for the session, the log says why,
// and the preview uses the game's own camera (forced to third person with ViceHook's cameraViewModeSet).
// The close-ups read bones with GET_PED_BONE_COORDS (corroborated) by bone tags from ViceHook's documented formula;
// the bone names other than SKEL_HEAD are GTA V's and unverified. Each read is checked (height, distance from the
// character) and a fixed point is used instead when it fails; the log reports each close-up's bones once.
#pragma once
#include <cstdint>
#include <string>

namespace wu::fitcam {

enum class Frame { Face, Neck, LeftHand, RightHand, Legs, Feet, Upper, Full };

Frame frameFor(uint32_t item);  // from the item's category: watches the left wrist, rings and bracelets the right hand, ...
const char* frameName(Frame f);

// Script thread. START turns the view on (or reframes it for a new item); STOP puts the game's camera back.
void start(Frame frame);
void stop(const char* why);
void tick();      // every frame: follows the character, reads the stick and wheel, runs the self-check
void onUnload();  // ViceHook's unload handler: natives work there, so the camera is taken down at once

void orbit(float degrees);  // turn the view around the character
bool on();
bool usingCamera();          // on, with the scripted camera (not the game camera)
Frame current();
void settingChanged();       // the Settings toggle: forget an earlier failure, apply now
// A notice for the menu (the camera failed its check, ...), with a sequence number that changes for each new one.
const std::string& notice(int* seq);

}  // namespace wu::fitcam
