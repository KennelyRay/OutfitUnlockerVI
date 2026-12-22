// The hold camera: while the menu is open, a still scripted camera exactly where the view is, so the game's idle
// cinematic camera can't take over.
//
// Why it is needed (0.8.0, 2026-12-22): with the menu open, ViceHook's input owner takes the keyboard, mouse and pad
// before the game sees them, so the game gets no input and, as far as it knows, the player is idle. Neither native list
// for 1.0.2.1 (ViceHook's natives.h, VISE's profiles/natives.1.0.2.1.json) has a native that resets the idle timer
// (GTA V's INVALIDATE_IDLE_CAM): it can't be reset, once or every frame. A rendering script camera outranks the game's
// camera directors (GTA V behaviour; on VI the 0.7.1 log showed this camera rendering, 0.00 m from the view), so the
// idle camera can't show while one renders. 0.7.1's camera had gaps the idle camera came through: it stood down in any
// vehicle, while moving, for 15-20 frames around every fitting-room preview, and for the whole session after one failed
// check. Here:
//  - it holds in a vehicle too, once the vehicle is still; on foot or in a vehicle, it stands down only after the
//    player has been moving for 10 frames in a row (a nudge doesn't open a gap)
//  - it stays made under the fitting-room camera and takes the view back in the same frame the fitting-room camera
//    ends (no gap); after a preview that used the game camera (third person) it starts again from the new view
//  - it copies the view as rendered (GET_FINAL_RENDERED_CAM_*), so a vehicle's or first-person view matches too, except
//    on foot when a cinematic camera is already showing as the menu opens: then the gameplay camera, which brings the
//    normal view back
//  - a failed check turns it off until the menu closes; only three failures in a session turn it off for the session
//  - once a second it checks the view is still its own; if not, it logs what is rendering and takes the view back
//  - every stand-down and restart is logged with its reason
// It never runs with the menu closed: any way the menu closes (Esc, the menu key, an error, the plugin unloading), the
// next frame gives the view back to the game.
//
// Unverified (2026-12-22):
//  - GET_FINAL_RENDERED_CAM_ROT and GET_FINAL_RENDERED_CAM_FOV are "corroborated" in ViceHook's list; ROT read the
//    same as GET_GAMEPLAY_CAM_ROT in 0.7.1's check. FOV outside 5-130 falls back to GET_GAMEPLAY_CAM_FOV.
//  - Which native says "the idle camera is showing": ViceHook names 0xE140157F368C1995 IS_CINEMATIC_IDLE_CAM_RENDERING
//    and 0x7A1B32DF74B52D9A IS_CINEMATIC_FIRST_PERSON_VEHICLE_INTERIOR_CAM_RENDERING; VISE names 0x7A1B... the idle one
//    and 0xE140... CLOCK::_IS_CLOCK_PAUSED. Both are only logged (when they change), with IS_CINEMATIC_CAM_RENDERING
//    (both lists agree on it), menu open or not, so the log tells which one flips when the idle camera starts.
#pragma once

namespace wu::holdcam {

void tick(bool menuOpen);  // script thread, every frame, after fitcam::tick
void onUnload();           // ViceHook's unload handler: the camera is taken down at once

}  // namespace wu::holdcam
