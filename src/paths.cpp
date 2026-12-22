#include "paths.h"

#include "common.h"
#include "main.h"

namespace wu::paths {
namespace {
std::wstring g_mods, g_data;
std::string g_how;
bool g_migrated = false;
}  // namespace

void resolve() {
    if (!g_data.empty()) return;
    // 1. ViceHook.log sits beside ViceHook.dll, in the mods folder.
    char buf[1024] = {};
    if (getLogPath(buf, sizeof buf) > 0) {
        const std::wstring dir = dirOf(widen(buf));
        if (dirExists(dir)) { g_mods = dir; g_how = "folder of ViceHook.log"; }
    }
    // 2. The loaded ViceHook.dll's folder.
    if (g_mods.empty()) {
        if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll")) {
            wchar_t p[MAX_PATH];
            if (GetModuleFileNameW(vh, p, MAX_PATH)) { g_mods = dirOf(p); g_how = "folder of ViceHook.dll"; }
        }
    }
    // 3. Beside the runner's exe.
    if (g_mods.empty()) {
        wchar_t p[MAX_PATH];
        GetModuleFileNameW(nullptr, p, MAX_PATH);
        g_mods = dirOf(p) + L"\\mods";
        g_how = "mods folder beside the process exe (fallback)";
    }
    g_data = g_mods + L"\\VertixWardrobe";
    // Renamed from Wardrobe Unlocker (0.6.x): move the old folder (settings, backups, unlocks.txt) over once.
    const std::wstring oldData = g_mods + L"\\WardrobeUnlocker";
    if (GetFileAttributesW(g_data.c_str()) == INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW(oldData.c_str()) != INVALID_FILE_ATTRIBUTES && MoveFileW(oldData.c_str(), g_data.c_str())) {
        MoveFileW((g_data + L"\\WardrobeUnlocker.ini").c_str(), (g_data + L"\\VertixWardrobe.ini").c_str());
        g_migrated = true;
    }
    CreateDirectoryW(g_data.c_str(), nullptr);
}

const std::wstring& mods() { return g_mods; }
const std::wstring& data() { return g_data; }
const std::string& howFound() { return g_how; }
bool migrated() { return g_migrated; }
std::wstring dataFile(const wchar_t* name) { return g_data + L"\\" + name; }

}  // namespace wu::paths
