// VertixWardrobe: a ViceHook plugin for GTA VI story mode (Xbox Series build 1.0.2.1 under VODKA / Vodka-RDNA).
// Stage 4: preview and restore, on top of stage 3's read-only catalog, search and filters and stage 2's menu, log and checks.
#include "catalog.h"
#include "common.h"
#include "config.h"
#include "entitlement.h"
#include "game_state.h"
#include "gates.h"
#include "log.h"
#include "menu.h"
#include "natives.h"
#include "padicons.h"
#include "paths.h"
#include "perf.h"
#include "pictures.h"
#include "fitcam.h"
#include "holdcam.h"
#include "preview.h"
#include "unlock.h"
#include "probe.h"
#include "runner.h"
#include "toast.h"

namespace {

HMODULE g_module = nullptr;
bool g_ready = false;

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (!g_ready) return;
    wu::menu::onKey(key, !isUpNow, wasDownBefore != FALSE);
}

void onUnload() {
    // A plugin reload: give input back. A preview can't be undone here (no waiting in an unload handler): saves stay
    // held, and the next load puts the outfit back from preview-restore.txt.
    if (g_ready) {
        wu::fitcam::onUnload();  // the scripted camera goes first, so the game camera is back before the reload
        wu::holdcam::onUnload();
        wu::preview::onUnload();
    }
    wu::menu::close();
    wu::toast::clear();
    wu::pictures::shutdown();  // ends a picture download at once (its request is closed), then the worker
    wu::log::line("Unloading");
}

void scriptMain() {
    using namespace wu;
    paths::resolve();
    // [log] folder can put the log (and captures) elsewhere; if that folder can't take it, the default is used
    const std::wstring logDir = config::logFolder();
    const bool logMoved = !logDir.empty() && log::open(logDir);
    if (!logMoved) log::open(paths::data());
    log::important("VertixWardrobe %s loading", WU_VERSION);
    log::line("Mods folder: %s (%s)", narrow(paths::mods()).c_str(), paths::howFound().c_str());
    if (logMoved)
        log::line("Log folder: %s ([log] folder in VertixWardrobe.ini); settings, unlocks.txt and backups stay in %s",
                  narrow(logDir).c_str(), narrow(paths::data()).c_str());
    else if (!logDir.empty())
        log::important("Log folder: couldn't write a log in %s ([log] folder): it is in %s instead",
                       narrow(logDir).c_str(), narrow(paths::data()).c_str());
    if (paths::migrated()) log::important("Moved the old mods\\WardrobeUnlocker folder (settings, backups, unlocks.txt) to mods\\VertixWardrobe");
    config::load();
    runner::detect();

    // Wait for the story to have a player (the game's first frames run before it exists). Menus still work meanwhile.
    const DWORD start = GetTickCount();
    for (;;) {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid() && ENTITY::DOES_ENTITY_EXIST(me) && !DLC::GET_IS_LOADING_SCREEN_ACTIVE()) break;
        if (GetTickCount() - start > 180000) { log::line("No player after 3 minutes: running the checks anyway"); break; }
        WAIT(250);
    }
    WAIT(2000);  // getHookFeature answers 0 until ViceHook has searched the game

    gates::evaluate();
    entitlement::logContext();
    game::subscribeEvents(g_module);
    game::sample(true);
    menu::init(g_module);
    preview::init(g_module);  // also puts back an outfit a plugin reload left mid-preview
    unlock::init(g_module);
    if (!gates::get().online) catalog::start(g_module);  // read only; in its own fiber
    else log::important("Catalog: not read (online session detected)");
    const std::string block = gates::blockReason();
    log::important("Ready. Menu: %s or %s. %s", config::get().menuKeyName.c_str(), config::get().padComboName.c_str(),
                   block.empty() ? "All checks passed." : ("Changes disabled: " + block).c_str());
    if (block.empty()) {
        // the keys as a keycap and the game's own button icons: "[END] or [RB]+[D-pad up] opens the wardrobe"
        const Config& c = config::get();
        std::string keys = toast::keyToken(c.menuKeyName);
        if (!c.padCombo.empty()) {
            keys += " or ";
            const std::string& n = c.padComboName;  // "RB + DPAD_UP"
            for (size_t at = 0;;) {
                const size_t plus = n.find(" + ", at);
                keys += toast::padToken(n.substr(at, plus == std::string::npos ? std::string::npos : plus - at));
                if (plus == std::string::npos) break;
                keys += "+";
                at = plus + 3;
            }
        }
        toast::push(toast::Kind::Success, "Ready", keys + " opens the wardrobe");
    }
    else
        toast::push(toast::Kind::Warn, "Changes are off", block + " (the Status tab says more)");
    g_ready = true;
    if (config::get().probeOnStart) probe::start(g_module);

    // The online check runs when the menu opens (and, from stage 5, right before any change), not on a timer: the
    // mod changes nothing while its menu is closed, and 0.3.1 players saw a stutter every 5 s with the timer.
    for (;;) {
        const bool open = menu::isOpen();
        menu::tick();
        preview::tick();
        fitcam::tick();
        holdcam::tick(open && menu::isOpen());
        unlock::tick();
        padicons::tick();  // the game's button icons: asked for until made (a few seconds, once), then nothing
        toast::draw();  // over everything, menu open or not
        perf::endFrame(open ? "menu open" : "menu closed");
        WAIT(0);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKeyboard);
        unloadHandlerRegister(module, onUnload);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKeyboard);
        scriptUnregister(module);
    }
    return TRUE;
}
