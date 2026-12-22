#include "config.h"

#include <cmath>

#include "common.h"
#include "log.h"
#include "paths.h"

namespace wu::config {
namespace {

Config g_cfg;

struct NamedKey { const char* name; int vk; };
const NamedKey kKeys[] = {
    {"PAGEUP", VK_PRIOR}, {"PAGEDOWN", VK_NEXT}, {"HOME", VK_HOME}, {"END", VK_END}, {"INSERT", VK_INSERT},
    {"DELETE", VK_DELETE}, {"PAUSE", VK_PAUSE}, {"SCROLLLOCK", VK_SCROLL}, {"NUMPAD0", VK_NUMPAD0},
    {"NUMPAD1", VK_NUMPAD1}, {"NUMPAD2", VK_NUMPAD2}, {"NUMPAD3", VK_NUMPAD3}, {"NUMPAD4", VK_NUMPAD4},
    {"NUMPAD5", VK_NUMPAD5}, {"NUMPAD6", VK_NUMPAD6}, {"NUMPAD7", VK_NUMPAD7}, {"NUMPAD8", VK_NUMPAD8},
    {"NUMPAD9", VK_NUMPAD9}, {"MULTIPLY", VK_MULTIPLY}, {"ADD", VK_ADD}, {"SUBTRACT", VK_SUBTRACT},
    {"DIVIDE", VK_DIVIDE},
};

struct NamedButton { const char* name; uint16_t bit; };
const NamedButton kButtons[] = {
    {"DPAD_UP", PAD_DPAD_UP}, {"DPAD_DOWN", PAD_DPAD_DOWN}, {"DPAD_LEFT", PAD_DPAD_LEFT},
    {"DPAD_RIGHT", PAD_DPAD_RIGHT}, {"START", PAD_START}, {"MENU", PAD_START}, {"BACK", PAD_BACK},
    {"VIEW", PAD_BACK}, {"LS", PAD_LS}, {"RS", PAD_RS}, {"LB", PAD_LB}, {"RB", PAD_RB}, {"A", PAD_A},
    {"B", PAD_B}, {"X", PAD_X}, {"Y", PAD_Y},
};

std::string upper(std::string s) {
    for (char& c : s) c = char((c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c);
    return s;
}

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

int parseKey(const std::string& raw) {
    const std::string s = upper(trim(raw));
    if (s.size() >= 2 && s[0] == 'F' && s.find_first_not_of("0123456789", 1) == std::string::npos) {
        const int n = std::atoi(s.c_str() + 1);
        if (n >= 1 && n <= 24) return VK_F1 + n - 1;
    }
    if (s.size() == 1 && ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= '0' && s[0] <= '9'))) return s[0];
    for (const auto& k : kKeys) if (s == k.name) return k.vk;
    if (s.rfind("0X", 0) == 0) {
        const long v = std::strtol(s.c_str(), nullptr, 16);
        if (v > 0 && v < 256) return int(v);
    }
    return 0;
}

std::wstring iniPath() { return paths::dataFile(L"VertixWardrobe.ini"); }

std::string readString(const wchar_t* section, const wchar_t* key, const wchar_t* def) {
    wchar_t buf[256];
    GetPrivateProfileStringW(section, key, def, buf, 256, iniPath().c_str());
    return narrow(buf);
}

}  // namespace

std::wstring logFolder() {
    wchar_t raw[MAX_PATH] = {};
    GetPrivateProfileStringW(L"log", L"folder", L"", raw, MAX_PATH, iniPath().c_str());
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = ExpandEnvironmentStringsW(raw, buf, MAX_PATH);
    std::wstring s = (n && n <= MAX_PATH) ? std::wstring(buf) : std::wstring(raw);
    const size_t a = s.find_first_not_of(L" \t\""), b = s.find_last_not_of(L" \t\"\\/");
    return a == std::wstring::npos || b == std::wstring::npos || b < a ? std::wstring() : s.substr(a, b - a + 1);
}

namespace {

bool readBool(const wchar_t* section, const wchar_t* key, bool def) {
    const std::string v = lower(trim(readString(section, key, def ? L"1" : L"0")));
    return v == "1" || v == "true" || v == "on" || v == "yes";
}

float clampScale(float s) { return s < 0.6f ? 0.6f : s > 1.6f ? 1.6f : s; }

// [menu] KEY in percent, LO to HI in steps of 10
int readPercent(const wchar_t* key, int lo, int hi, int def) {
    const std::string t = trim(readString(L"menu", key, std::to_wstring(def).c_str()));
    const long v = std::strtol(t.c_str(), nullptr, 10);
    if (v < lo || v > hi) {
        log::important("Config: [menu] %s=%s is outside %d to %d; using %d", narrow(key).c_str(), t.c_str(), lo, hi, def);
        return def;
    }
    return int((v + 5) / 10 * 10);
}
int clampPercent(int v, int lo, int hi) { v = (v + 5) / 10 * 10; return v < lo ? lo : v > hi ? hi : v; }

// [notify] KEY in milliseconds, 500 to 30000
unsigned readMs(const wchar_t* key, unsigned def) {
    const std::string t = trim(readString(L"notify", key, std::to_wstring(def).c_str()));
    const long v = std::strtol(t.c_str(), nullptr, 10);
    if (v < 500 || v > 30000) {
        log::important("Config: [notify] %s=%s is outside 500 to 30000; using %u", narrow(key).c_str(), t.c_str(), def);
        return def;
    }
    return unsigned(v);
}

}  // namespace

const char* notifyPosName(int pos) {
    switch (pos) {
        case 1: return "top_center";
        case 2: return "bottom_right";
        case 3: return "bottom_center";
        default: return "top_right";
    }
}

std::string keyName(int vk) {
    if (vk >= VK_F1 && vk <= VK_F24) return format("F%d", vk - VK_F1 + 1);
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, char(vk));
    for (const auto& k : kKeys) if (k.vk == vk) return k.name;
    return format("0x%02X", vk);
}

void load() {
    Config c;
    const bool haveFile = fileExists(iniPath());
    log::line("Config: %s %s", narrow(iniPath()).c_str(), haveFile ? "" : "(not found: using defaults)");

    // [menu] key: F5-F10 are both runners' own keys (VODKA and Vodka-RDNA READMEs), so they are refused.
    const std::string keyText = readString(L"menu", L"key", L"F11");
    int vk = parseKey(keyText);
    if (!vk) {
        log::important("Config: [menu] key=%s is not a key name I know; using F11", keyText.c_str());
        vk = VK_F11;
    } else if (const std::string why = menuKeyRefusal(vk); !why.empty()) {
        log::important("Config: [menu] key=%s can't be used (%s); using F11 instead", keyText.c_str(), why.c_str());
        vk = VK_F11;
    }
    c.menuKey = vk;
    c.menuKeyName = keyName(vk);
    if (vk == VK_F11)
        log::line("Config: note: VODKA and Vodka-RDNA also read F11 to dismiss their performance alerts; "
                  "that only matters while such an alert is on screen");

    // [menu] pad_combo: buttons joined by '+'
    const std::string comboText = readString(L"menu", L"pad_combo", L"RB+DPAD_UP");
    std::string name;
    size_t start = 0;
    bool comboOk = true;
    for (;;) {
        const size_t plus = comboText.find('+', start);
        const std::string part = upper(trim(comboText.substr(start, plus == std::string::npos ? std::string::npos : plus - start)));
        if (part == "NONE" || part.empty()) { c.padCombo.clear(); comboOk = part == "NONE"; break; }
        bool found = false;
        for (const auto& b : kButtons) {
            if (part == b.name) { c.padCombo.push_back(b.bit); found = true; break; }
        }
        if (!found) { comboOk = false; break; }
        if (!name.empty()) name += " + ";
        name += part;
        if (plus == std::string::npos) break;
        start = plus + 1;
    }
    if (!comboOk) {
        log::important("Config: [menu] pad_combo=%s not understood; using RB+DPAD_UP", comboText.c_str());
        c.padCombo = {PAD_RB, PAD_DPAD_UP};
        name = "RB + DPAD_UP";
    }
    c.padComboName = c.padCombo.empty() ? "none" : name;

    c.legitUnlock = readBool(L"unlock", L"legit_unlock", false);
    c.fittingCamera = readBool(L"preview", L"camera", true);
    c.probeOnStart = readBool(L"debug", L"probe", false);
    c.dumpCatalog = readBool(L"debug", L"dump_catalog", false);
    c.holdCamera = readBool(L"debug", L"hold_camera", true);
    if (!c.holdCamera) log::important("Config: [debug] hold_camera=0: the hold camera is off (test only): the idle cinematic camera may show while the menu is open");

    // [notify]
    c.notify = readBool(L"notify", L"enabled", true);
    {
        const std::string t = trim(readString(L"notify", L"scale", L"1.0"));
        const float s = float(std::atof(t.c_str()));
        c.notifyScale = clampScale(s > 0.f ? s : 1.f);
        if (!(s >= 0.6f && s <= 1.6f)) log::important("Config: [notify] scale=%s is outside 0.6 to 1.6; using %.2f", t.c_str(), c.notifyScale);
    }
    c.notifyMs = readMs(L"duration_ms", 2000);
    c.notifyErrorMs = readMs(L"error_duration_ms", 4000);
    {
        const std::string p = lower(trim(readString(L"notify", L"position", L"top_right")));
        c.notifyPos = -1;
        for (int i = 0; i < kNotifyPositions; i++) if (p == notifyPosName(i)) c.notifyPos = i;
        if (c.notifyPos < 0) {
            log::important("Config: [notify] position=%s not understood (top_right, top_center, bottom_right, bottom_center); "
                           "using top_right", p.c_str());
            c.notifyPos = 0;
        }
    }
    c.picturesDownload = readBool(L"pictures", L"download", true);
    c.groupColours = readBool(L"browse", L"group_colours", true);
    c.autoTurn = readBool(L"preview", L"auto_turn", false);
    c.menuSize = readPercent(L"size", 80, 120, 100);
    c.menuOpacity = readPercent(L"opacity", 40, 100, 100);
    {
        const std::string side = lower(trim(readString(L"menu", L"side", L"left")));
        c.menuRight = side == "right";
        if (side != "left" && side != "right") log::important("Config: [menu] side=%s not understood (left, right); using left", side.c_str());
    }
    g_cfg = c;
    log::line("Config: menu key=%s, pad combo=%s, legit_unlock=%d, camera=%d, probe=%d, dump_catalog=%d", c.menuKeyName.c_str(),
              c.padComboName.c_str(), c.legitUnlock, c.fittingCamera, c.probeOnStart, c.dumpCatalog);
    log::line("Config: notifications %s, scale %.2f, %u ms (failures %u ms), %s", c.notify ? "on" : "off", c.notifyScale,
              c.notifyMs, c.notifyErrorMs, notifyPosName(c.notifyPos));
    log::line("Config: colours grouped: %s; fitting-room auto-turn: %s", c.groupColours ? "yes" : "no", c.autoTurn ? "on" : "off");
    log::line("Config: menu size %d%%, on the %s, background %d%%", c.menuSize, c.menuRight ? "right" : "left", c.menuOpacity);
    log::line("Config: item pictures: %s", c.picturesDownload ? "downloaded from gtafits.com when first shown, then kept"
                                                               : "download off: only pictures already saved are shown");
}

const Config& get() { return g_cfg; }

std::string menuKeyRefusal(int vk) {
    if (vk >= VK_F5 && vk <= VK_F10) return keyName(vk) + " is VODKA's and Vodka-RDNA's (F5 to F10)";
    if (vk == VK_F4) return "F4 opens ViceMenu and Kerosene";
    if (vk == VK_INSERT || vk == VK_OEM_3) return "Insert and ` are ViceHook's reload and console keys";
    if (vk < 0x08 || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || (vk >= VK_LSHIFT && vk <= VK_RMENU) ||
        vk == VK_LWIN || vk == VK_RWIN || vk == VK_CAPITAL)
        return "mouse buttons and Shift, Ctrl, Alt, Win and Caps Lock can't be the menu key";
    switch (vk) {
        case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT: case VK_RETURN: case VK_ESCAPE: case VK_BACK:
        case VK_TAB: case VK_PRIOR: case VK_NEXT: case VK_NUMPAD0: case VK_NUMPAD2: case VK_NUMPAD4: case VK_NUMPAD5:
        case VK_NUMPAD6: case VK_NUMPAD8:
            return keyName(vk) + " moves around inside the menu";
        default: break;
    }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || vk == VK_SPACE || (vk >= VK_OEM_1 && vk <= VK_OEM_102))
        return "letters, digits and punctuation type into the search box";
    if (vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT) return "controller buttons are set by pad_combo";
    return {};
}

bool setMenuKey(int vk, std::string& why) {
    why = menuKeyRefusal(vk);
    if (!why.empty()) {
        log::line("Settings: menu key %s refused: %s", keyName(vk).c_str(), why.c_str());
        return false;
    }
    g_cfg.menuKey = vk;
    g_cfg.menuKeyName = keyName(vk);
    const BOOL ok = WritePrivateProfileStringW(L"menu", L"key", widen(g_cfg.menuKeyName).c_str(), iniPath().c_str());
    log::line("Settings: menu key is now %s%s", g_cfg.menuKeyName.c_str(),
              ok ? "" : " (could not write the ini: kept for this session only)");
    if (!ok) why = "kept for this session only: the ini couldn't be written";
    return true;
}

bool setLegitUnlock(bool on) {
    g_cfg.legitUnlock = on;
    const BOOL ok = WritePrivateProfileStringW(L"unlock", L"legit_unlock", on ? L"1" : L"0", iniPath().c_str());
    log::line("Settings: Legit Unlock %s%s", on ? "ON" : "OFF", ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

bool setFittingCamera(bool on) {
    g_cfg.fittingCamera = on;
    const BOOL ok = WritePrivateProfileStringW(L"preview", L"camera", on ? L"1" : L"0", iniPath().c_str());
    log::line("Settings: fitting-room camera %s%s", on ? "ON" : "OFF", ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

bool setNotify(bool on) {
    g_cfg.notify = on;
    const BOOL ok = WritePrivateProfileStringW(L"notify", L"enabled", on ? L"1" : L"0", iniPath().c_str());
    log::line("Settings: notifications %s%s", on ? "ON" : "OFF", ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

bool setNotifyPos(int pos) {
    g_cfg.notifyPos = ((pos % kNotifyPositions) + kNotifyPositions) % kNotifyPositions;
    const BOOL ok = WritePrivateProfileStringW(L"notify", L"position", widen(notifyPosName(g_cfg.notifyPos)).c_str(), iniPath().c_str());
    log::line("Settings: notification position %s%s", notifyPosName(g_cfg.notifyPos),
              ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

bool setNotifyScale(float s) {
    g_cfg.notifyScale = clampScale(std::round(s * 10.f) / 10.f);
    const BOOL ok = WritePrivateProfileStringW(L"notify", L"scale", widen(format("%.1f", g_cfg.notifyScale)).c_str(), iniPath().c_str());
    log::line("Settings: notification size %.1f%s", g_cfg.notifyScale, ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

bool setGroupColours(bool on) {
    g_cfg.groupColours = on;
    const BOOL ok = WritePrivateProfileStringW(L"browse", L"group_colours", on ? L"1" : L"0", iniPath().c_str());
    log::line("Settings: group colours %s%s", on ? "ON" : "OFF", ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

bool setMenuSize(int percent) {
    g_cfg.menuSize = clampPercent(percent, 80, 120);
    const BOOL ok = WritePrivateProfileStringW(L"menu", L"size", std::to_wstring(g_cfg.menuSize).c_str(), iniPath().c_str());
    log::line("Settings: menu size %d%%%s", g_cfg.menuSize, ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

bool setMenuRight(bool right) {
    g_cfg.menuRight = right;
    const BOOL ok = WritePrivateProfileStringW(L"menu", L"side", right ? L"right" : L"left", iniPath().c_str());
    log::line("Settings: menu on the %s%s", right ? "right" : "left", ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

bool setMenuOpacity(int percent) {
    g_cfg.menuOpacity = clampPercent(percent, 40, 100);
    const BOOL ok = WritePrivateProfileStringW(L"menu", L"opacity", std::to_wstring(g_cfg.menuOpacity).c_str(), iniPath().c_str());
    log::line("Settings: menu background %d%%%s", g_cfg.menuOpacity, ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

bool setAutoTurn(bool on) {
    g_cfg.autoTurn = on;
    const BOOL ok = WritePrivateProfileStringW(L"preview", L"auto_turn", on ? L"1" : L"0", iniPath().c_str());
    log::line("Settings: auto-turn %s%s", on ? "ON" : "OFF", ok ? "" : " (could not write the ini: kept for this session only)");
    return ok != FALSE;
}

}  // namespace wu::config
