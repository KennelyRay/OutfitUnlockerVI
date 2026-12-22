// VertixWardrobe.ini in mods\VertixWardrobe\. Missing file or keys: the defaults below.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace wu {

struct Config {
    int menuKey = 0x7A;  // VK_F11, as the player asked
    std::string menuKeyName = "F11";
    std::vector<uint16_t> padCombo;  // XINPUT_GAMEPAD_* bits held together; empty = no pad combo
    std::string padComboName;
    bool legitUnlock = false;  // charge the store price on unlock
    bool fittingCamera = true;  // preview: a camera in front of the character, beside the menu
    bool probeOnStart = false;
    bool dumpCatalog = false;
    bool holdCamera = true;  // [debug] hold_camera: 0 turns the hold camera off (the idle-camera comparison test)
    // [notify]: the mod's notifications (toast.cpp)
    bool notify = true;           // enabled: off shows none (the log still has each one, the menu rows still say it)
    float notifyScale = 1.0f;     // scale: 0.6 to 1.6
    unsigned notifyMs = 2000;     // duration_ms: results and info
    unsigned notifyErrorMs = 4000;  // error_duration_ms: failures and warnings
    int notifyPos = 0;            // position: 0 top_right, 1 top_center, 2 bottom_right, 3 bottom_center
    // [pictures] download: item pictures from gtafits.com (pictures.cpp). Off: only pictures already saved are shown.
    bool picturesDownload = true;
    // [browse] group_colours: the colours of one item as one row, Left/Right picks the colour
    bool groupColours = true;
    // [preview] auto_turn: the fitting-room camera turns slowly around the character until the player turns it
    bool autoTurn = false;
    // [menu] size (80 to 120, percent), side (left, right), opacity (40 to 100, percent: the panels' background)
    int menuSize = 100;
    bool menuRight = false;
    int menuOpacity = 100;
};

const char* notifyPosName(int pos);  // "top_right", ...
constexpr int kNotifyPositions = 4;

namespace config {
// [log] folder: where VertixWardrobe.log and captures\ go; "" for mods\VertixWardrobe. Environment variables are
// expanded. Read straight from the ini (callable before load(), which the log has to precede).
std::wstring logFolder();
void load();               // reads the ini, logs every value and every key it had to correct
const Config& get();
bool setLegitUnlock(bool on);  // writes [unlock] legit_unlock; FALSE if the ini couldn't be written
bool setFittingCamera(bool on);  // writes [preview] camera
bool setNotify(bool on);         // writes [notify] enabled
bool setNotifyPos(int pos);      // writes [notify] position
bool setNotifyScale(float s);    // writes [notify] scale (clamped to 0.6..1.6)
bool setGroupColours(bool on);   // writes [browse] group_colours
bool setAutoTurn(bool on);       // writes [preview] auto_turn
bool setMenuSize(int percent);   // writes [menu] size (clamped to 80..120, steps of 10)
bool setMenuRight(bool right);   // writes [menu] side
bool setMenuOpacity(int percent);  // writes [menu] opacity (clamped to 40..100, steps of 10)
std::string keyName(int vk);
std::string menuKeyRefusal(int vk);  // "" when VK can be the menu key, else why not
// Changes the menu key and writes [menu] key. FALSE (WHY says why) when the key is refused; WHY can also hold a note
// on success (the ini couldn't be written).
bool setMenuKey(int vk, std::string& why);
}  // namespace config

// XInput button bits (the same values as XINPUT_GAMEPAD_* in xinput.h)
constexpr uint16_t PAD_DPAD_UP = 0x0001, PAD_DPAD_DOWN = 0x0002, PAD_DPAD_LEFT = 0x0004, PAD_DPAD_RIGHT = 0x0008,
                   PAD_START = 0x0010, PAD_BACK = 0x0020, PAD_LS = 0x0040, PAD_RS = 0x0080, PAD_LB = 0x0100,
                   PAD_RB = 0x0200, PAD_A = 0x1000, PAD_B = 0x2000, PAD_X = 0x4000, PAD_Y = 0x8000;

}  // namespace wu
