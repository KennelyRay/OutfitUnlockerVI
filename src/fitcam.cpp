#include "fitcam.h"

#include <cmath>

#include "catalog.h"
#include "common.h"
#include "config.h"
#include "log.h"
#include "main.h"
#include "natives.h"

namespace wu::fitcam {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kAspect = 16.f / 9.f;
// Where the character stands, -1 left edge to 1 right edge: on the side away from the menu (Settings > Menu look), and
// further out when the menu is drawn bigger.
float screenX() {
    const Config& c = config::get();
    const float x = 0.40f + std::fmax(0.f, float(c.menuSize - 100) / 100.f) * 0.5f;
    return c.menuRight ? -x : x;
}

Vector3 vec(float x, float y, float z) {
    Vector3 v;
    v.x = x; v.y = y; v.z = z;
    return v;
}
float dist(const Vector3& a, const Vector3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
float dot(const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vector3 sub(const Vector3& a, const Vector3& b) { return vec(a.x - b.x, a.y - b.y, a.z - b.z); }
Vector3 lerp(const Vector3& a, const Vector3& b, float t) {
    return vec(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

// A framing: how far the camera stands from the point it looks at, how much higher than that point it is, its field
// of view, and where it stands around the character (degrees: 0 in front, positive towards the character's right).
struct Shot { float dist, lift, fov, yaw; };

// The point a close-up looks at: the mean of one or two bones, plus ADD, in the character's own space (x right,
// y forward, z up, around the ped's origin near the pelvis). FALLBACK is used when the bones can't be read or sit
// somewhere implausible: the point must be ZMIN..ZMAX high and within 1.4 m of the origin, but not on it (an unknown
// bone may read as the origin). Bone tags are the game's BONETAG as ViceHook documents it: (ElfHash of the upper-case
// name % 0xFE8F) + 0x170. The formula reproduces ViceHook's two documented values (SKEL_HEAD 0x5226, SKEL_R_FOREARM
// 0xD3AB); the other names are GTA V's skeleton names and unverified on VI: the log reports what each one read.
struct Focus {
    const char* name;
    int tagA, tagB;    // tagB 0: one bone
    float ax, ay, az;  // ADD
    float fx, fy, fz;  // FALLBACK
    float zMin, zMax;
};
struct Close { Focus focus; Shot shot; };

// Indexed by Frame (Face .. Feet). Upper and Full zoom in to the face.
const Close kClose[] = {
    {{"SKEL_Head", 0x5226, 0, 0.f, 0.02f, 0.05f, 0.f, 0.f, 0.62f, 0.30f, 1.00f}, {1.05f, 0.04f, 34.f, 0.f}},
    {{"SKEL_Neck_1", 0x2026, 0, 0.f, 0.07f, -0.10f, 0.f, 0.07f, 0.40f, 0.15f, 0.85f}, {0.80f, 0.08f, 34.f, 0.f}},
    {{"SKEL_L_Hand", 0x872E, 0, 0.f, 0.f, -0.02f, -0.24f, 0.02f, -0.08f, -0.75f, 0.75f}, {0.70f, 0.12f, 30.f, -75.f}},
    {{"SKEL_R_Hand", 0x590E, 0, 0.f, 0.f, -0.03f, 0.24f, 0.02f, -0.08f, -0.75f, 0.75f}, {0.70f, 0.12f, 30.f, 75.f}},
    {{"SKEL_L_Calf+SKEL_R_Calf", 0xD750, 0xA930, 0.f, 0.f, 0.18f, 0.f, 0.f, -0.35f, -0.85f, 0.10f},
     {1.75f, 0.25f, 40.f, 20.f}},
    {{"SKEL_L_Foot+SKEL_R_Foot", 0xB18E, 0x836E, 0.f, 0.06f, -0.02f, 0.f, 0.06f, -0.88f, -1.25f, -0.45f},
     {1.10f, 0.40f, 34.f, 25.f}},
};
constexpr int kCloseCount = int(sizeof(kClose) / sizeof(kClose[0]));

// The wider framings every zoom passes through, around fixed points (checked in game in 0.6.0).
constexpr Shot kUpperShot = {1.80f, 0.10f, 40.f, 0.f};
constexpr float kUpperZ = 0.30f;
constexpr Shot kFullShot = {3.10f, 0.20f, 45.f, 0.f};
constexpr float kFullZ = -0.05f;

enum class Check { Pending, Ok, Unknown };

bool g_on = false;
int g_cam = 0;             // CAM handle, 0 for none
bool g_haveCam = false;
Ped g_ped;
bool g_failed = false;     // the camera failed its check this session: the game camera is used instead
std::string g_failWhy;
bool g_forcedView = false; // cameraViewModeSet(0) is ours to give back
Check g_check = Check::Pending;
int g_frames = 0;
bool g_loggedAxes = false;
bool g_renderKnown = false;  // IS_CAM_RENDERING answered TRUE for this camera at the check: it can be asked at stop

Frame g_frame = Frame::Full;
float g_yaw = 0.f, g_yawWant = 0.f;    // degrees around the character, 0 in front
DWORD g_turnedAt = 0;  // when the player last turned the view (auto-turn waits 3 s after)
float g_zoom = 2.f, g_zoomWant = 2.f;  // 0 close-up .. 1 upper body .. 2 whole body
Vector3 g_focus;                       // the close-up point, smoothed, in the ped's space
bool g_haveFocus = false;
bool g_reported[kCloseCount] = {};     // the bone report is in the log for this close-up
bool g_boneFailed[kCloseCount] = {};   // this close-up's bones read implausibly at least once (logged once)
ULONGLONG g_lastTick = 0;
int g_lastWheel = 0;
bool g_haveWheel = false;
Vector3 g_lastPos;

std::string g_notice;
int g_noticeSeq = 0;
void notify(std::string s) { g_notice = std::move(s); g_noticeSeq++; }

int closeIndex(Frame f) {
    switch (f) {
    case Frame::Neck: return 1;
    case Frame::LeftHand: return 2;
    case Frame::RightHand: return 3;
    case Frame::Legs: return 4;
    case Frame::Feet: return 5;
    default: return 0;  // Face, Upper, Full
    }
}
float startZoom(Frame f) { return f == Frame::Upper ? 1.f : f == Frame::Full ? 2.f : 0.f; }
float startYaw(Frame f) { return kClose[closeIndex(f)].shot.yaw * (startZoom(f) == 0.f ? 1.f : 0.f); }

// The ped's axes in the world, from the offset native (checked in game): to turn a world point into the ped's space.
struct Axes { Vector3 o, x, y, z; };
Axes axesOf(Ped me) {
    Axes a;
    a.o = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, vec(0, 0, 0));
    a.x = sub(ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, vec(1, 0, 0)), a.o);
    a.y = sub(ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, vec(0, 1, 0)), a.o);
    a.z = sub(ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, vec(0, 0, 1)), a.o);
    return a;
}
Vector3 toLocal(const Axes& a, const Vector3& w) {
    const Vector3 d = sub(w, a.o);
    return vec(dot(d, a.x), dot(d, a.y), dot(d, a.z));
}

// One bone in the ped's space; false when it reads as nothing, the origin, or too far away.
bool boneLocal(Ped me, const Axes& a, int tag, Vector3& out) {
    const Vector3 w = PED::GET_PED_BONE_COORDS(me, tag, vec(0, 0, 0));
    if (w.x == 0.f && w.y == 0.f && w.z == 0.f) return false;
    out = toLocal(a, w);
    const float r = std::sqrt(dot(out, out));
    return r > 0.12f && r < 1.4f;
}

// The close-up point for this frame, in the ped's space: from the bones when they read plausibly, else the fallback.
Vector3 focusPoint(Ped me, int ci) {
    const Focus& f = kClose[ci].focus;
    const Vector3 fallback = vec(f.fx, f.fy, f.fz);
    const Axes a = axesOf(me);
    Vector3 pa, pb;
    bool ok = boneLocal(me, a, f.tagA, pa);
    if (ok && f.tagB) ok = boneLocal(me, a, f.tagB, pb);
    Vector3 p = fallback;
    if (ok) {
        p = f.tagB ? lerp(pa, pb, 0.5f) : pa;
        p = vec(p.x + f.ax, p.y + f.ay, p.z + f.az);
        ok = p.z >= f.zMin && p.z <= f.zMax;
    }
    if (!g_reported[ci]) {
        g_reported[ci] = true;
        const int ia = PED::GET_PED_BONE_INDEX(me, f.tagA);
        const int ib = f.tagB ? PED::GET_PED_BONE_INDEX(me, f.tagB) : 0;
        log::line("Camera: close-up on %s (tags %04X%s%s, bone index %d%s): point in the ped's space (%.2f, %.2f, %.2f): %s",
                  f.name, f.tagA, f.tagB ? "/" : "", f.tagB ? format("%04X", f.tagB).c_str() : "", ia,
                  f.tagB ? format("/%d", ib).c_str() : "", p.x, p.y, p.z,
                  ok ? "the bones are used" : "implausible or unreadable: the fixed point is used");
        if (!ok) g_boneFailed[ci] = true;
    } else if (!ok && !g_boneFailed[ci]) {
        g_boneFailed[ci] = true;
        log::line("Camera: %s read implausibly at (%.2f, %.2f, %.2f): the fixed point is used while it does", f.name, p.x, p.y,
                  p.z);
    }
    return ok ? p : fallback;
}

// The shot and the point it looks at for zoom Z (0 close-up, 1 upper body, 2 whole body).
void shotAt(float z, const Vector3& closePoint, const Shot& close, Shot& s, Vector3& target) {
    if (z < 0.f) z = 0.f;
    if (z > 2.f) z = 2.f;
    const Shot& a = z < 1.f ? close : kUpperShot;
    const Shot& b = z < 1.f ? kUpperShot : kFullShot;
    const Vector3 pa = z < 1.f ? closePoint : vec(0, 0, kUpperZ);
    const Vector3 pb = z < 1.f ? vec(0, 0, kUpperZ) : vec(0, 0, kFullZ);
    const float t = z < 1.f ? z : z - 1.f;
    s = {a.dist + (b.dist - a.dist) * t, a.lift + (b.lift - a.lift) * t, a.fov + (b.fov - a.fov) * t, 0.f};
    target = lerp(pa, pb, t);
}

// The camera and the point it looks at, in the ped's own space (x right, y forward, z up).
void place(const Shot& s, const Vector3& target, float yawDeg, Vector3& cam, Vector3& look) {
    const float th = yawDeg * kPi / 180.f;
    const float ux = std::sin(th), uy = std::cos(th);   // from the ped towards the camera
    const float lx = std::cos(th), ly = -std::sin(th);  // the camera's left, as it looks at the ped
    const float halfW = s.dist * std::tan(s.fov * 0.5f * kPi / 180.f) * kAspect;
    const float shift = screenX() * halfW;  // look this far to the camera's left: the ped shows right of centre
    look = vec(target.x + lx * shift, target.y + ly * shift, target.z);
    cam = vec(look.x + ux * s.dist, look.y + uy * s.dist, target.z + s.lift);
}

// Where the camera goes this frame, in the world.
void aim(Ped me, Vector3& pos, Vector3& look, float& fov) {
    const int ci = closeIndex(g_frame);
    const Vector3 p = focusPoint(me, ci);
    if (!g_haveFocus) {
        g_focus = p;
        g_haveFocus = true;
    } else {
        g_focus = lerp(g_focus, p, 0.25f);  // bones sway with the idle animation: follow smoothly
    }
    Shot s;
    Vector3 target, lc, ll;
    shotAt(g_zoom, g_focus, kClose[ci].shot, s, target);
    place(s, target, g_yaw, lc, ll);
    pos = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, lc);
    look = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, ll);
    fov = s.fov;
}

void dropCamera() {
    if (!g_haveCam) return;
    // Switching script cameras off is global: if a mission or cutscene camera has taken over since, leave it rendering
    // and only destroy ours. (Asked only once IS_CAM_RENDERING has been seen to answer TRUE for this camera.)
    const bool ours = !g_renderKnown || CAM::IS_CAM_RENDERING(g_cam);
    if (ours) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    else log::line("Camera: another camera is rendering: only this one is destroyed");
    CAM::DESTROY_CAM(g_cam, FALSE);
    g_haveCam = false;
    g_cam = 0;
}

void giveViewBack() {
    if (!g_forcedView) return;
    cameraViewModeSet(-1);
    g_forcedView = false;
}

void fail(const std::string& why) {
    dropCamera();
    g_failed = true;
    g_failWhy = why;
    log::important("Camera: the fitting-room camera is off for this session: %s. Previews use the game camera.", why.c_str());
    notify("The fitting-room camera doesn't work here (" + why + "). Previews use the game camera; see the log.");
}

bool makeCamera() {
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid()) return false;
    g_ped = me;
    g_haveFocus = false;
    Vector3 pos, look;
    float fov = 45.f;
    aim(me, pos, look, fov);
    const Hash type = joaat("DEFAULT_SCRIPTED_CAMERA");
    const int cam = CAM::CREATE_CAMERA_WITH_PARAMS(type, pos, vec(0, 0, 0), fov, TRUE, 2);
    const BOOL exists = cam != -1 ? CAM::DOES_CAM_EXIST(cam) : FALSE;
    log::line("Camera: CREATE_CAMERA_WITH_PARAMS(DEFAULT_SCRIPTED_CAMERA %08X) gave %d, DOES_CAM_EXIST %d", type, cam, exists);
    if (!exists) {
        fail(format("the game made no camera (handle %d)", cam));
        return false;
    }
    g_cam = cam;
    g_haveCam = true;
    CAM::POINT_CAM_AT_COORD(g_cam, look);
    CAM::SET_CAM_ACTIVE(g_cam, TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    g_lastPos = pos;
    g_check = Check::Pending;
    g_frames = 0;
    if (!g_loggedAxes) {
        g_loggedAxes = true;
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, TRUE);
        const Vector3 fwd = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, vec(0, 1, 0));
        const Vector3 fv = ENTITY::GET_ENTITY_FORWARD_VECTOR(me);
        log::line("Camera: ped at (%.2f, %.2f, %.2f), heading %.1f; 1 m forward by offset is (%.2f, %.2f), forward vector "
                  "(%.2f, %.2f)", at.x, at.y, at.z, ENTITY::GET_ENTITY_HEADING(me), fwd.x - at.x, fwd.y - at.y, fv.x, fv.y);
    }
    return true;
}

void forceThirdPerson() {
    if (g_forcedView) return;
    const int mode = cameraViewMode();  // -1 for a few frames after the first call
    if (mode == 2 && cameraViewModeSet(0)) {
        g_forcedView = true;
        log::line("Camera: first person during a preview: switched to third person until the preview ends");
    }
}

bool startsWith(const std::string& n, const char* p) { return n.rfind(p, 0) == 0; }

}  // namespace

Frame frameFor(uint32_t item) {
    const catalog::Item* it = catalog::find(item);
    if (!it) return Frame::Full;
    const auto& cats = catalog::categories();
    if (it->category >= cats.size()) return Frame::Full;
    const std::string& n = cats[it->category].name;
    if (startsWith(n, "Watches")) return Frame::LeftHand;
    for (const char* p : {"Bracelets", "Rings", "Gloves", "Nails"})
        if (startsWith(n, p)) return Frame::RightHand;
    if (startsWith(n, "Necklaces")) return Frame::Neck;
    for (const char* p : {"Shoes", "Socks"})
        if (startsWith(n, p)) return Frame::Feet;
    for (const char* p : {"Pants", "Shorts", "Skirts", "Bikini Bottoms", "Leggings"})
        if (startsWith(n, p)) return Frame::Legs;
    for (const char* p : {"Hats", "Helmets", "Masks", "Glasses", "Headphones", "Hairstyles", "Hair Color", "Facial Hair",
                          "Eyebrows", "Makeup", "Piercings", "Grills"})
        if (startsWith(n, p)) return Frame::Face;
    // Tattoos: the names don't say where on the body one goes, and the game's slots for them aren't mapped yet (each
    // preview logs its slot), so the upper body: arms, chest and back show as the view turns.
    for (const char* p : {"T-Shirts", "Shirts", "Sweatshirts", "Hoodies", "Jackets", "Vests", "Bras", "Chest Hair",
                          "Body Armor", "Bags", "Tattoos"})
        if (startsWith(n, p)) return Frame::Upper;
    return Frame::Full;
}

const char* frameName(Frame f) {
    switch (f) {
    case Frame::Face: return "face";
    case Frame::Neck: return "neck";
    case Frame::LeftHand: return "left wrist";
    case Frame::RightHand: return "right hand";
    case Frame::Legs: return "legs";
    case Frame::Feet: return "feet";
    case Frame::Upper: return "upper body";
    default: return "whole body";
    }
}

void start(Frame frame) {
    const bool wasOn = g_on;
    const bool newFrame = !wasOn || frame != g_frame;
    g_on = true;
    if (newFrame) {
        if (closeIndex(frame) != closeIndex(g_frame)) g_haveFocus = false;  // snap to the new body part, don't glide
        g_frame = frame;
        g_zoomWant = startZoom(frame);
        g_yawWant = startYaw(frame);
    }
    if (!wasOn) {
        g_zoom = g_zoomWant;
        g_yaw = g_yawWant;
        g_lastTick = GetTickCount64();
        g_haveWheel = false;
    }
    if (config::get().fittingCamera && !g_failed && !g_haveCam) {
        if (makeCamera()) log::line("Camera: fitting-room camera on (%s)", frameName(frame));
    }
}

void stop(const char* why) {
    if (!g_on) return;
    const bool had = g_haveCam;
    dropCamera();
    giveViewBack();
    g_on = false;
    if (had) log::line("Camera: fitting-room camera off (%s)", why);
}

void onUnload() { stop("plugin unloading"); }

void orbit(float degrees) {
    g_yawWant += degrees;
    g_turnedAt = GetTickCount();
}
bool on() { return g_on; }
bool usingCamera() { return g_on && g_haveCam; }
Frame current() { return g_frame; }

void settingChanged() {
    g_failed = false;
    g_failWhy.clear();
    if (!g_on) return;
    if (config::get().fittingCamera) {
        giveViewBack();
        if (makeCamera()) log::line("Camera: fitting-room camera on (setting)");
    } else {
        dropCamera();
        log::line("Camera: fitting-room camera off (setting)");
    }
}

const std::string& notice(int* seq) {
    if (seq) *seq = g_noticeSeq;
    return g_notice;
}

void tick() {
    if (!g_on) return;
    const ULONGLONG now = GetTickCount64();
    float dt = float(now - g_lastTick) / 1000.f;
    g_lastTick = now;
    if (dt > 0.1f) dt = 0.1f;

    if (!g_haveCam) {  // the game camera: only make sure it isn't first person
        forceThirdPerson();
        return;
    }
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || me != g_ped) {
        stop("the player's character changed");
        return;
    }

    // the right stick turns (x) and zooms (y); the mouse wheel zooms
    VhPad pad{};
    if (getPadState(&pad)) {
        auto axis = [](SHORT v) {
            const float f = float(v) / 32767.f;
            return std::fabs(f) < 0.24f ? 0.f : f;
        };
        g_yawWant += axis(pad.thumbRX) * 140.f * dt;
        if (axis(pad.thumbRX) != 0.f) g_turnedAt = GetTickCount();
        g_zoomWant -= axis(pad.thumbRY) * 1.6f * dt;
    }
    VhMouse mouse{sizeof(VhMouse)};
    if (getMouseState(&mouse)) {
        if (g_haveWheel) g_zoomWant -= float(mouse.wheel - g_lastWheel) / 120.f * 0.25f;
        g_lastWheel = mouse.wheel;
        g_haveWheel = true;
    }
    // Settings > Auto-turn: about 15 degrees a second (a full turn in 24 s), from 3 s after the player last turned it
    if (config::get().autoTurn && GetTickCount() - g_turnedAt > 3000) g_yawWant += 15.f * dt;
    if (g_yawWant > 720.f && g_yaw > 720.f) { g_yawWant -= 360.f; g_yaw -= 360.f; }
    if (g_zoomWant < 0.f) g_zoomWant = 0.f;
    if (g_zoomWant > 2.f) g_zoomWant = 2.f;
    const float k = std::fmin(1.f, dt * 8.f);
    g_yaw += (g_yawWant - g_yaw) * k;
    g_zoom += (g_zoomWant - g_zoom) * k;

    Vector3 pos, look;
    float fov = 45.f;
    aim(me, pos, look, fov);
    CAM::SET_CAM_COORD(g_cam, pos, FALSE);
    CAM::POINT_CAM_AT_COORD(g_cam, look);
    CAM::SET_CAM_FOV(g_cam, fov);

    // the self-check: is the game now looking through this camera?
    if (g_check == Check::Pending && ++g_frames >= 15) {
        const Vector3 fin = CAM::GET_FINAL_RENDERED_CAM_COORD();
        const float apart = dist(fin, g_lastPos);
        const bool zero = fin.x == 0.f && fin.y == 0.f && fin.z == 0.f;
        const BOOL rendering = CAM::IS_CAM_RENDERING(g_cam);
        log::line("Camera: check after 15 frames: the game renders from (%.2f, %.2f, %.2f), this camera is at (%.2f, %.2f, "
                  "%.2f): %.2f m apart; IS_CAM_ACTIVE %d, IS_CAM_RENDERING %d", fin.x, fin.y, fin.z, g_lastPos.x, g_lastPos.y,
                  g_lastPos.z, apart, CAM::IS_CAM_ACTIVE(g_cam), rendering);
        if (!zero && apart < 0.75f && rendering) g_renderKnown = true;
        if (zero) {
            g_check = Check::Unknown;
            log::line("Camera: GET_FINAL_RENDERED_CAM_COORD gave nothing: the camera is kept; tell me what the screen showed");
        } else if (apart < 0.75f) {
            g_check = Check::Ok;
            log::line("Camera: the game renders from the fitting-room camera");
        } else {
            fail(format("the game kept its own camera, %.1f m away", apart));
            forceThirdPerson();
            return;
        }
    }
    g_lastPos = pos;
}

}  // namespace wu::fitcam
