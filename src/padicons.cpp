#include "padicons.h"

#include <windows.h>

#include "main.h"
#include "log.h"
#include "style.h"

namespace wu::padicons {
namespace {

// Main_Button_<n> for each Btn, in the enum's order. Read from the game's input_icons.gfx (scaleform_platform_xbsx.rpf,
// game 1.0.2.1) by drawing each exported shape: 4-7 the D-pad lit up, down, left, right; 10 up and down; 11 left and
// right; 16 and 25 the left and right stick pressed; 17 and 26 the sticks; 27 the right stick up and down; 30-33 A, B,
// X, Y; 34 LB, 35 LT, 36 RB, 37 RT; 38 Menu (three lines); 39 View (two windows).
constexpr int kNumber[] = {30, 31, 32, 33, 34, 36, 35, 37, 4, 5, 6, 7, 10, 11, 17, 26, 16, 25, 27, 38, 39};
constexpr int kCount = int(sizeof kNumber / sizeof kNumber[0]);
static_assert(kCount == int(Btn::View) + 1, "one icon number per button");

int g_state = 0;  // 0 being made (or not asked yet), 1 ready, -1 failed
int g_texture = -1;
ULONGLONG g_askAt = 0;
struct Place { bool ok = false; float x = 0, y = 0, w = 0, h = 0; };
Place g_place[kCount];

}  // namespace

bool fromName(const std::string& n, Btn& out) {
    struct Named { const char* name; Btn b; };
    static const Named kNames[] = {
        {"A", Btn::A}, {"B", Btn::B}, {"X", Btn::X}, {"Y", Btn::Y}, {"LB", Btn::LB}, {"RB", Btn::RB}, {"LT", Btn::LT},
        {"RT", Btn::RT}, {"DPAD_UP", Btn::DpadUp}, {"DPAD_DOWN", Btn::DpadDown}, {"DPAD_LEFT", Btn::DpadLeft},
        {"DPAD_RIGHT", Btn::DpadRight}, {"DPAD_UD", Btn::DpadUpDown}, {"DPAD_LR", Btn::DpadLeftRight},
        {"LSTICK", Btn::LStick}, {"RSTICK", Btn::RStick}, {"LS", Btn::LStickClick}, {"RS", Btn::RStickClick},
        {"RS_UD", Btn::RStickUpDown}, {"MENU", Btn::Menu}, {"START", Btn::Menu}, {"VIEW", Btn::View}, {"BACK", Btn::View},
    };
    for (const auto& k : kNames)
        if (n == k.name) { out = k.b; return true; }
    return false;
}

std::string fallbackText(Btn b) {
    switch (b) {
    case Btn::A: return "A";
    case Btn::B: return "B";
    case Btn::X: return "X";
    case Btn::Y: return "Y";
    case Btn::LB: return "LB";
    case Btn::RB: return "RB";
    case Btn::LT: return "LT";
    case Btn::RT: return "RT";
    case Btn::DpadUp: return "\xE2\x86\x91";
    case Btn::DpadDown: return "\xE2\x86\x93";
    case Btn::DpadLeft: return "\xE2\x86\x90";
    case Btn::DpadRight: return "\xE2\x86\x92";
    case Btn::DpadUpDown: return "\xE2\x86\x91\xE2\x86\x93";
    case Btn::DpadLeftRight: return "\xE2\x86\x90\xE2\x86\x92";
    case Btn::LStick: return "LS";
    case Btn::RStick: return "RS";
    case Btn::LStickClick: return "L3";
    case Btn::RStickClick: return "R3";
    case Btn::RStickUpDown: return "RS";
    case Btn::Menu: return "Menu";
    case Btn::View: return "View";
    }
    return "?";
}

void tick() {
    if (g_state != 0) return;
    const ULONGLONG now = GetTickCount64();
    if (now < g_askAt) return;
    g_askAt = now + 250;  // while it is being made: ask four times a second, not every frame
    int tex = -1, w = 0, h = 0;
    float em = 0.f;
    const int st = gameAtlas(&tex, &w, &h, &em);
    if (st == 0) return;
    if (st < 0) {
        char why[256] = {};
        gameAtlasError(why, int(sizeof why));
        g_state = -1;
        log::important("Pad icons: the game's button icons can't be made (%s): keycaps are drawn instead", why);
        return;
    }
    g_texture = tex;
    int found = 0;
    for (int i = 0; i < kCount; i++) {
        char name[32];
        wsprintfA(name, "Main_Button_%d", kNumber[i]);
        VhAtlasPlace p{};
        if (gameAtlasIcon(name, &p) && p.w > 0 && p.h > 0) {
            g_place[i] = {true, float(p.x), float(p.y), float(p.w), float(p.h)};
            found++;
        } else {
            log::important("Pad icons: %s is not in the atlas: that button keeps its keycap", name);
        }
    }
    g_state = 1;
    const Place& a = g_place[int(Btn::A)];
    log::line("Pad icons: the game's atlas is ready (%dx%d, %.0f px to the em): %d of %d buttons, A is %.0fx%.0f px", w, h,
              em, found, kCount, a.w, a.h);
}

bool ready() { return g_state == 1; }

float width(Btn b, float h) {
    if (g_state != 1) return 0.f;
    const Place& p = g_place[int(b)];
    if (!p.ok) return 0.f;
    return h * (p.w / p.h) / style::kAspect;
}

float draw(Btn b, float x, float cy, float h, float opacity) {
    const float w = width(b, h);
    if (w <= 0.f) return 0.f;
    const Place& p = g_place[int(b)];
    style::imagePart(g_texture, p.x, p.y, p.w, p.h, x, cy - h * 0.5f, w, h, opacity);  // through the menu's view
    return w;
}

}  // namespace wu::padicons
