#include "holdcam.h"

#include <cmath>
#include <string>

#include "common.h"
#include "config.h"
#include "fitcam.h"
#include "game_state.h"
#include "gates.h"
#include "log.h"
#include "natives.h"

namespace wu::holdcam {
namespace {

enum class Check { Pending, Passed };

int g_cam = 0;
bool g_have = false;        // made (it may be waiting under the fitting-room camera)
bool g_rendering = false;   // the view is ours (made or taken back, not under the fitting-room camera)
bool g_under = false;       // the fitting-room camera renders over it
bool g_lastFitOn = false;
int g_wait = 0;             // frames before starting: the game camera settles after a view change
int g_moving = 0;           // frames in a row the player has been moving
int g_frames = 0;           // frames since it last took the view
Check g_check = Check::Pending;
Vector3 g_pos{}, g_rot{};
float g_fov = 50.f;

int g_fails = 0;            // failed checks this session; 3 turn it off for the session
bool g_offOpen = false;     // off until the menu closes
int g_retakes = 0;          // views taken back this menu open
std::string g_state = "off";  // the last state logged
int g_logLines = 0;

// diagnostics, once a second, menu open or not
ULONGLONG g_diagAt = 0;
int g_seenA = -1, g_seenB = -1, g_seenC = -1;

float angleApart(float a, float b) {
    float d = std::fmod(std::fabs(a - b), 360.f);
    return d > 180.f ? 360.f - d : d;
}
float apart(const Vector3& a, const Vector3& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

void note(const std::string& state) {  // logs each change of state, with its reason (at most 300 lines a session)
    if (state == g_state) return;
    g_state = state;
    if (++g_logLines <= 300) log::line("Hold camera: %s", state.c_str());
    else if (g_logLines == 301) log::line("Hold camera: (no more state lines this session)");
}

// Reasons to stand down at once. (Moving is counted separately: it has to last 10 frames.)
std::string hardReason() {
    if (!config::get().holdCamera) return "off ([debug] hold_camera=0)";
    if (g_fails >= 3) return "off for this session (3 failed checks)";
    if (g_offOpen) return "off until the menu closes";
    if (!gates::blockReason().empty()) return "the mod is disabled";
    const auto& s = game::sample();
    if (!s.playerValid) return "no player";
    if (const std::string busy = game::busyReason(s); !busy.empty()) return busy;
    if (!PLAYER::PLAYER_PED_ID().valid()) return "no player";
    return {};
}

// Takes it down. RENDER: give the view back to the game, if it is ours (switching script cameras off is global: a
// cutscene's or the fitting-room camera's view is left alone).
void drop(bool render, const std::string& why) {
    if (!g_have) return;
    if (render && CAM::IS_CAM_RENDERING(g_cam)) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(g_cam, FALSE);
    g_have = g_rendering = g_under = false;
    g_cam = 0;
    note("down: " + why);
}

void takeView(const char* why) {
    CAM::SET_CAM_ACTIVE(g_cam, TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    g_rendering = true;
    g_under = false;
    g_check = Check::Pending;
    g_frames = 0;
    note(std::string("holding: ") + why);
}

void make() {
    const Ped me = PLAYER::PLAYER_PED_ID();
    const bool onFoot = !PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE);
    const char* from = "the view as rendered";
    // In game (0.8.0, 2026-12-22) the idle camera set 0xE140157F368C1995 (ViceHook: IS_CINEMATIC_IDLE_CAM_RENDERING) and
    // not IS_CINEMATIC_CAM_RENDERING, so both are asked
    if (onFoot && (CAM::IS_CINEMATIC_CAM_RENDERING() || CAM::IS_CINEMATIC_IDLE_CAM_RENDERING())) {
        // a cinematic or the idle camera is already showing: bring the normal view back instead
        g_pos = CAM::GET_GAMEPLAY_CAM_COORD();
        g_rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
        g_fov = CAM::GET_GAMEPLAY_CAM_FOV();
        from = "the gameplay camera (a cinematic camera was showing)";
    } else {
        g_pos = CAM::GET_FINAL_RENDERED_CAM_COORD();
        g_rot = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
        g_fov = CAM::GET_FINAL_RENDERED_CAM_FOV();
        if (!(g_fov >= 5.f && g_fov <= 130.f)) g_fov = CAM::GET_GAMEPLAY_CAM_FOV();
        if (g_pos.x == 0.f && g_pos.y == 0.f && g_pos.z == 0.f) {
            g_pos = CAM::GET_GAMEPLAY_CAM_COORD();
            g_rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
            from = "the gameplay camera (the rendered view read as 0,0,0)";
        }
    }
    if (g_pos.x == 0.f && g_pos.y == 0.f && g_pos.z == 0.f) return;  // not read: try next frame
    if (!(g_fov >= 5.f && g_fov <= 130.f)) g_fov = 50.f;
    const int cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), g_pos, g_rot, g_fov, TRUE, 2);
    if (cam == -1 || !CAM::DOES_CAM_EXIST(cam)) {
        g_offOpen = true;
        g_fails++;
        log::important("Hold camera: the game made no camera (handle %d): off until the menu closes", cam);
        return;
    }
    g_cam = cam;
    g_have = true;
    g_retakes = 0;
    log::line("Hold camera: made from %s at (%.2f, %.2f, %.2f) rot (%.1f, %.1f, %.1f) fov %.1f, %s", from, g_pos.x, g_pos.y,
              g_pos.z, g_rot.x, g_rot.y, g_rot.z, g_fov, onFoot ? "on foot" : "in a vehicle");
    takeView("made");
}

void selfCheck() {
    if (g_check == Check::Passed || ++g_frames != 15) return;
    const Vector3 fin = CAM::GET_FINAL_RENDERED_CAM_COORD();
    const Vector3 rot = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    const float d = apart(fin, g_pos);
    const float turn = std::fmax(angleApart(rot.x, g_rot.x), angleApart(rot.z, g_rot.z));
    if (d > 0.25f || turn > 3.f) {
        g_fails++;
        g_offOpen = true;
        log::important("Hold camera: check after 15 frames failed: rendered (%.2f, %.2f, %.2f) rot (%.1f, %.1f), this camera "
                       "(%.2f, %.2f, %.2f) rot (%.1f, %.1f): %.2f m and %.1f degrees apart. Off until the menu closes "
                       "(%d of 3 failures this session)", fin.x, fin.y, fin.z, rot.x, rot.z, g_pos.x, g_pos.y, g_pos.z,
                       g_rot.x, g_rot.z, d, turn, g_fails);
        drop(true, "its check failed");
        return;
    }
    g_check = Check::Passed;
    if (g_logLines < 300) log::line("Hold camera: check passed (%.2f m, %.1f degrees from the view)", d, turn);
}

// Once a second while holding: is the view still this camera's? If something else has taken it (the idle camera, if a
// script camera doesn't outrank it on VI after all), log what is rendering and take it back (at most 5 times an open).
void watch() {
    if (g_check != Check::Passed || (g_frames++ % 60) != 0) return;
    const Vector3 fin = CAM::GET_FINAL_RENDERED_CAM_COORD();
    const float d = apart(fin, g_pos);
    if (d <= 0.25f) return;
    const BOOL ours = CAM::IS_CAM_RENDERING(g_cam);
    log::important("Hold camera: the view left it: rendered (%.2f, %.2f, %.2f), %.2f m away; this camera rendering %d; "
                   "IS_CINEMATIC_CAM_RENDERING %d; 0xE140157F368C1995 %d; 0x7A1B32DF74B52D9A %d", fin.x, fin.y, fin.z, d, ours,
                   CAM::IS_CINEMATIC_CAM_RENDERING(), CAM::IS_CINEMATIC_IDLE_CAM_RENDERING(),
                   CAM::IS_CINEMATIC_FIRST_PERSON_VEHICLE_INTERIOR_CAM_RENDERING());
    if (++g_retakes > 5) {
        g_offOpen = true;
        drop(true, "the view kept leaving it (5 times)");
        return;
    }
    takeView("took the view back");
}

// The idle-camera natives, logged when they change (menu open or not), so the log tells which one is the idle camera.
void diagnostics(bool menuOpen) {
    const ULONGLONG now = GetTickCount64();
    if (now - g_diagAt < 1000) return;
    g_diagAt = now;
    const int a = CAM::IS_CINEMATIC_IDLE_CAM_RENDERING() ? 1 : 0;                       // 0xE140157F368C1995
    const int b = CAM::IS_CINEMATIC_FIRST_PERSON_VEHICLE_INTERIOR_CAM_RENDERING() ? 1 : 0;  // 0x7A1B32DF74B52D9A
    const int c = CAM::IS_CINEMATIC_CAM_RENDERING() ? 1 : 0;
    if (a == g_seenA && b == g_seenB && c == g_seenC) return;
    const bool first = g_seenA < 0;
    g_seenA = a; g_seenB = b; g_seenC = c;
    if (first && !a && !b && !c) return;
    log::line("Camera natives (menu %s, hold camera %s): IS_CINEMATIC_CAM_RENDERING %d; 0xE140157F368C1995 (ViceHook: "
              "IS_CINEMATIC_IDLE_CAM_RENDERING, VISE: _IS_CLOCK_PAUSED) %d; 0x7A1B32DF74B52D9A (ViceHook: "
              "IS_CINEMATIC_FIRST_PERSON_VEHICLE_INTERIOR_CAM_RENDERING, VISE: IS_CINEMATIC_IDLE_CAM_RENDERING) %d",
              menuOpen ? "open" : "closed", g_rendering ? "holding" : "not holding", c, a, b);
}

}  // namespace

void tick(bool menuOpen) {
    diagnostics(menuOpen);
    if (!menuOpen) {
        if (g_have) drop(true, "menu closed");
        g_offOpen = false;
        g_wait = 0;
        g_moving = 0;
        g_under = false;
        g_lastFitOn = false;
        g_state = "off";
        return;
    }

    // The fitting-room camera: while it renders, this one waits under it, made; the frame it ends, this one takes the
    // view back (no gap for the idle camera). If the preview goes on with the game camera (third person), the view has
    // changed: start again from it.
    const bool fitOn = fitcam::on(), fitUsing = fitcam::usingCamera();
    if (fitUsing) {
        if (g_have && !g_under) {
            // made inactive, so the fitting-room camera (activated after it) is the one the game renders
            CAM::SET_CAM_ACTIVE(g_cam, FALSE);
            g_under = true;
            g_rendering = false;
            note("waiting under the fitting-room camera");
        }
        g_lastFitOn = fitOn;
        return;
    }
    if (g_under) {
        g_under = false;
        g_lastFitOn = fitOn;
        if (!fitOn && g_have) takeView("the fitting-room camera ended");
        else { drop(false, "the preview went on with the game camera"); g_wait = 15; }
    }
    if (fitOn != g_lastFitOn) {  // a preview with the game camera started or ended: the game changes its view
        g_lastFitOn = fitOn;
        drop(true, fitOn ? "a preview with the game camera started" : "a preview with the game camera ended");
        g_wait = 15;
    }

    if (const std::string why = hardReason(); !why.empty()) {
        if (g_have) drop(true, why);
        else note("not holding: " + why);
        if (g_wait < 15) g_wait = 15;
        return;
    }
    const Ped me = PLAYER::PLAYER_PED_ID();
    g_moving = ENTITY::GET_ENTITY_SPEED(me) > 0.5f ? g_moving + 1 : 0;
    if (g_moving >= 10) {  // moving for 10 frames in a row: a still camera would leave the player behind
        if (g_have) drop(true, "moving");
        else note("not holding: moving");
        if (g_wait < 15) g_wait = 15;
        return;
    }
    if (g_have) {
        if (!g_rendering) takeView("holding again");
        selfCheck();
        if (g_have) watch();
        return;
    }
    if (g_moving) return;
    if (g_wait > 0) { g_wait--; return; }
    make();
}

void onUnload() { drop(true, "plugin unloading"); }

}  // namespace wu::holdcam
