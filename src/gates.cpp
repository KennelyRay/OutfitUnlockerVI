#include "gates.h"

#include "common.h"
#include "log.h"
#include "natives.h"
#include "perf.h"

namespace wu::gates {
namespace {

State g_state;
bool g_onlineLogged = false;

// The ViceHook exports the later stages depend on. Each one is asked whether it works on this build.
const char* const kNeeded[] = {
    "catalogGet", "wardrobeItems", "itemCount", "itemAwardGrant", "moneyGet", "moneyAdd", "outfitSave",
    "outfitApply", "pedWorn", "pedWornKeys", "pedWornEquip", "holdGameSaves", "getFlowState", "inputOwnerPush",
};

}  // namespace

void evaluate() {
    State s;
    s.gameVersion = getGameVersion();
    char buf[256] = {};
    getGameBuildName(buf, sizeof buf);
    s.buildName = buf;
    s.buildOk = s.gameVersion == kSupportedBuild;
    s.hookVersion = getHookVersion();
    buf[0] = 0;
    getHookBuild(buf, sizeof buf);
    s.hookBuild = buf;
    s.hookOk = s.hookVersion >= kMinHook;
    s.featuresOk = true;
    for (const char* name : kNeeded) {
        const int st = getHookFeature(name);
        s.features.push_back({name, st});
        if (st != 1) s.featuresOk = false;
    }
    g_state = s;

    log::important("Game build: %s (PE timestamp %u) -> %s", s.buildName.empty() ? "unknown to ViceHook" : s.buildName.c_str(),
                   s.gameVersion, s.buildOk ? "supported" : "NOT SUPPORTED: unlocking disabled");
    log::important("ViceHook: %s (%s) -> %s", versionText(s.hookVersion).c_str(), s.hookBuild.c_str(),
                   s.hookOk ? "OK" : "older than 0.29.2: unlocking disabled");
    std::string bad;
    for (const auto& f : s.features) {
        log::line("ViceHook export %-15s %s", f.name, f.state == 1 ? "works" : f.state == 0 ? "CAN'T WORK ON THIS BUILD" : "MISSING");
        if (f.state != 1) bad += std::string(bad.empty() ? "" : ", ") + f.name;
    }
    if (!bad.empty()) log::important("ViceHook exports not usable here: %s", bad.c_str());
    recheckOnline();
}

void recheckOnline() {
    // PLAYER::IS_PLAYER_ONLINE (0xBD224F14ACBC17C1) is tagged "inferred-medium" in ViceHook's native list: its name
    // was inferred, not checked in game. Stage 2's test records what it returns in story mode.
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    const bool online = PLAYER::IS_PLAYER_ONLINE() != FALSE;
    QueryPerformanceCounter(&b);
    const double ms = double(b.QuadPart - a.QuadPart) * 1000.0 / double(f.QuadPart);
    perf::add("online check: IS_PLAYER_ONLINE", ms);
    if (!g_onlineLogged || ms > 5.0) log::line("Online check: IS_PLAYER_ONLINE took %.2f ms", ms);
    if (online != g_state.online || !g_onlineLogged) {
        g_state.online = online;
        g_state.onlineEvidence = online ? "PLAYER::IS_PLAYER_ONLINE returned TRUE" : "PLAYER::IS_PLAYER_ONLINE returned FALSE";
        log::important("Online check: %s -> %s", g_state.onlineEvidence.c_str(),
                       online ? "ONLINE SESSION DETECTED: mod disabled" : "story mode");
        g_onlineLogged = true;
    }
}

const State& get() { return g_state; }

std::string blockReason() {
    if (g_state.online) return "An online session was detected. VertixWardrobe works in story mode only.";
    if (!g_state.buildOk) return "Unsupported game build. This version supports Xbox Series 1.0.2.1 only.";
    if (!g_state.hookOk) return "ViceHook is older than 0.29.2.";
    if (!g_state.featuresOk) return "Some ViceHook functions don't work on this build (see the log).";
    return {};
}

}  // namespace wu::gates
