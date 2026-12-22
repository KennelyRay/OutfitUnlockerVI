#include "runner.h"

#include "common.h"
#include "log.h"
#include "main.h"

namespace wu::runner {
namespace {

Info g_info;

// FileDescription / ProductName / CompanyName of an exe's version resource, lower-cased and joined.
std::string versionStrings(const std::wstring& exe) {
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &handle);
    if (!size) return {};
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(exe.c_str(), 0, size, data.data())) return {};
    struct Lang { WORD lang, cp; }* langs = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&langs), &len) || !len)
        return {};
    std::string out;
    for (const wchar_t* field : {L"FileDescription", L"ProductName", L"CompanyName", L"InternalName"}) {
        wchar_t q[128];
        swprintf_s(q, L"\\StringFileInfo\\%04x%04x\\%s", langs[0].lang, langs[0].cp, field);
        wchar_t* v = nullptr;
        UINT vl = 0;
        if (VerQueryValueW(data.data(), q, reinterpret_cast<void**>(&v), &vl) && vl) out += lower(narrow(v)) + " | ";
    }
    return out;
}

void addDir(const std::wstring& path, const char* source) {
    if (path.empty()) return;
    for (const auto& d : g_info.saveDirs) if (_wcsicmp(d.path.c_str(), path.c_str()) == 0) return;
    g_info.saveDirs.push_back({path, source, dirExists(path)});
}

}  // namespace

void detect() {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    g_info.exePath = exe;
    char layer[512] = {};
    getLayerName(layer, sizeof layer);
    g_info.layer = layer;

    const std::wstring exeName = fileOf(exe);
    const std::wstring exeDir = dirOf(exe);
    const std::string ver = versionStrings(exe);
    const std::string layerLow = lower(g_info.layer);

    if (_wcsicmp(exeName.c_str(), L"vodka-znver5.exe") == 0) {
        g_info.kind = Kind::VodkaRdna;
        g_info.evidence = "process is vodka-znver5.exe (Vodka-RDNA's Zen 5 build)";
    } else if (ver.find("rdna") != std::string::npos || ver.find("vglalala") != std::string::npos) {
        g_info.kind = Kind::VodkaRdna;
        g_info.evidence = "exe version info names RDNA/VGLALALA";
    } else if (layerLow.find("rdna") != std::string::npos) {
        g_info.kind = Kind::VodkaRdna;
        g_info.evidence = "ViceHook layer name names RDNA";
    } else if (fileExists(exeDir + L"\\vodka-znver5.exe")) {
        g_info.kind = Kind::VodkaRdna;
        g_info.evidence = "vodka-znver5.exe sits beside the exe (only Vodka-RDNA ships it)";
    } else if (_wcsnicmp(exeName.c_str(), L"vodka", 5) == 0 || layerLow.find("vodka") != std::string::npos) {
        g_info.kind = Kind::Vodka;
        g_info.evidence = "vodka.exe without any Vodka-RDNA marker";
    } else {
        g_info.kind = Kind::Unknown;
        g_info.evidence = "neither runner recognised";
    }
    g_info.name = g_info.kind == Kind::Vodka ? "VODKA" : g_info.kind == Kind::VodkaRdna ? "Vodka-RDNA" : "unknown";

    // Save folders, in the order the runners' READMEs give them. `vodka.exe config` prints the one in use.
    const std::wstring envData = envVar(L"LARP_DATA_DIR");
    addDir(envData, "LARP_DATA_DIR");
    addDir(exeDir + L"\\data", "data folder beside the runner exe");
    const std::wstring gameDir = envVar(L"LARP_GAME_DIR");
    if (!gameDir.empty()) addDir(gameDir + L"\\data", "data folder beside the game (LARP_GAME_DIR)");
    if (g_info.kind != Kind::Vodka) {
        const std::wstring appdata = envVar(L"APPDATA");
        if (!appdata.empty()) addDir(appdata + L"\\app.vglalala.vodka-rdna\\data", "Vodka-RDNA launcher default");
    }
    const std::wstring local = envVar(L"LOCALAPPDATA");
    if (!local.empty()) addDir(local + L"\\larp\\data", "larp/VODKA default");
    for (const auto& d : g_info.saveDirs) {
        if (d.exists) { g_info.activeSaveDir = d.path; break; }
    }

    log::important("Runner: %s (%s)", g_info.name.c_str(), g_info.evidence.c_str());
    log::line("Runner: exe %s", narrow(g_info.exePath).c_str());
    log::line("Runner: ViceHook layer \"%s\"", g_info.layer.c_str());
    if (!ver.empty()) log::line("Runner: exe version info: %s", ver.c_str());
    for (const auto& d : g_info.saveDirs)
        log::line("Runner: save folder candidate %s [%s] %s", narrow(d.path).c_str(), d.source.c_str(),
                  d.exists ? "EXISTS" : "missing");
    log::line("Runner: save folder in use (best guess) %s", g_info.activeSaveDir.empty() ? "none found" : narrow(g_info.activeSaveDir).c_str());
}

const Info& info() { return g_info; }

}  // namespace wu::runner
