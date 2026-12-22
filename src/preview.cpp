#include "preview.h"

#include <array>
#include <cstdio>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "catalog.h"
#include "common.h"
#include "game_state.h"
#include "gates.h"
#include "log.h"
#include "main.h"
#include "natives.h"
#include "paths.h"
#include "perf.h"

namespace wu::preview {
namespace {

using Key = std::array<uint8_t, 12>;

struct Piece {
    uint32_t item = 0, category = 0;
    bool hasKey = false;
    Key key{};
};

// The player's own look while a preview is on.
struct Snapshot {
    bool have = false;
    uint32_t outfit = 0;  // outfitSave id (the game keeps it until outfitRelease)
    int lead = 0;         // 1 Jason, 2 Lucia
    std::vector<Piece> pieces;
};

enum class Op { None, Preview, Restore, Peek, Unpeek, Look };

HMODULE g_module = nullptr;
Snapshot g_snap;
uint32_t g_item = 0;       // previewed now
uint32_t g_target = 0;     // previewed or being previewed
Op g_op = Op::None;        // the request waiting for the fiber (a restore replaces a preview, never the other way)
Op g_curOp = Op::None;     // the one the fiber is doing
uint32_t g_opItem = 0;
std::string g_opWhy;
bool g_working = false;
bool g_lastRestoreOk = true;  // the last restore put the look back exactly
// Hold to compare: the player's own look is on for now, the snapshot is kept, and the previewed item goes back on at
// the end. G_ITEM stays the previewed item meanwhile.
bool g_peeking = false;
// a saved look to put on (Op::Look)
std::vector<WornPiece> g_lookPieces;
int g_lookLead = 0;
std::string g_lookName;
const char* g_msgTitle = "Preview";
std::string g_message;
bool g_messageWarn = false;
int g_messageSeq = 0;

// keys seen on each lead's body: item -> key (exact), and whether that lead's keys were looked at yet
std::unordered_map<uint32_t, Key> g_keys[3];
bool g_keysAnalysed[3] = {};

const char* leadText(int lead) { return lead == 1 ? "Jason" : lead == 2 ? "Lucia" : "?"; }
int leadOf(const game::State& s) { return s.lead == game::Lead::Jason ? 1 : s.lead == game::Lead::Lucia ? 2 : 0; }

std::string keyHex(const Key& k) {
    std::string s;
    for (uint8_t b : k) s += format("%02X", b);
    return s;
}
bool parseKeyHex(const std::string& s, Key& k) {
    if (s.size() != 24) return false;
    for (size_t i = 0; i < 12; i++) k[i] = uint8_t(std::strtoul(s.substr(i * 2, 2).c_str(), nullptr, 16));
    return true;
}
uint32_t keyItem(const Key& k) { return uint32_t(k[0]) | uint32_t(k[1]) << 8 | uint32_t(k[2]) << 16 | uint32_t(k[3]) << 24; }

std::string itemName(uint32_t item) {
    if (const catalog::Item* it = catalog::find(item)) return it->display();
    return format("Item %08X", item);
}

void say(std::string msg, bool warn) {
    g_msgTitle = "Preview";
    g_message = std::move(msg);
    g_messageWarn = warn;
    g_messageSeq++;
    log::line("Preview: %s", g_message.c_str());
}

// ---- what the player wears ----------------------------------------------------------------------------------------
std::vector<Piece> wornPieces(Ped me) {
    std::vector<Piece> out;
    perf::Timer t("preview: pedWornKeys");
    VhWornKey buf[160];
    const int n = pedWornKeys(me, buf, 160);
    for (int i = 0; i < std::min(n, 160); i++) {
        Piece p;
        p.item = buf[i].item;
        p.category = buf[i].category;
        p.hasKey = buf[i].hasKey != 0;
        std::memcpy(p.key.data(), buf[i].key, 12);
        out.push_back(p);
    }
    return out;
}
std::unordered_set<uint32_t> itemSet(const std::vector<Piece>& v) {
    std::unordered_set<uint32_t> s;
    for (const auto& p : v) s.insert(p.item);
    return s;
}

// Learn the keys of the pieces LEAD wears. The first time for each lead, log how the keys are laid out: the layout
// the key guess for unseen items relies on is checked here, against the game's own keys.
void learnKeys(int lead, const std::vector<Piece>& worn) {
    int withKey = 0, startWithItem = 0;
    std::map<std::string, int> suffixes;
    for (const auto& p : worn) {
        if (!p.hasKey) continue;
        withKey++;
        g_keys[lead][p.item] = p.key;
        if (keyItem(p.key) == p.item) startWithItem++;
        suffixes[keyHex(p.key).substr(8)]++;
    }
    if (g_keysAnalysed[lead] || !withKey) return;
    g_keysAnalysed[lead] = true;
    log::line("Preview keys: %s wears %zu pieces, %d with a key; %d of them start with their item; the 8 bytes after "
              "the item take %zu different values:", leadText(lead), worn.size(), withKey, startWithItem, suffixes.size());
    std::vector<std::pair<int, std::string>> bySize;
    for (const auto& s : suffixes) bySize.emplace_back(s.second, s.first);
    std::sort(bySize.rbegin(), bySize.rend());
    for (size_t i = 0; i < bySize.size() && i < 8; i++) log::line("Preview keys:   %s x%d", bySize[i].second.c_str(), bySize[i].first);
    for (const auto& p : worn)
        log::line("Preview keys:   worn %08X category %08X %s %s", p.item, p.category, p.hasKey ? keyHex(p.key).c_str() : "(no key)",
                  itemName(p.item).c_str());
}

// Keys to try for ITEM on LEAD's body: the exact key when the item was seen worn; else the item followed by the 8 bytes
// the lead's own keys end with (most common first). The second is a guess from the game's own keys, used only while
// every key seen starts with its item; a wrong one doesn't load, and the preview says so.
std::vector<std::pair<Key, std::string>> keysFor(int lead, uint32_t item) {
    std::vector<std::pair<Key, std::string>> out;
    const auto f = g_keys[lead].find(item);
    if (f != g_keys[lead].end()) { out.emplace_back(f->second, "its own key (seen worn)"); return out; }
    if (const catalog::Item* it = catalog::find(item); it && it->hasKnownKey) {
        out.emplace_back(it->knownKey, "its key from an outfit capture");
        return out;
    }
    std::map<std::string, int> suffixes;
    bool layoutOk = !g_keys[lead].empty();
    for (const auto& k : g_keys[lead]) {
        if (keyItem(k.second) != k.first) layoutOk = false;
        suffixes[keyHex(k.second).substr(8)]++;
    }
    if (!layoutOk) return out;
    std::vector<std::pair<int, std::string>> bySize;
    for (const auto& s : suffixes) bySize.emplace_back(s.second, s.first);
    std::sort(bySize.rbegin(), bySize.rend());
    for (size_t i = 0; i < bySize.size() && i < 3; i++) {
        Key k{};
        parseKeyHex(format("%02X%02X%02X%02X", item & 0xFF, (item >> 8) & 0xFF, (item >> 16) & 0xFF, item >> 24) + bySize[i].second, k);
        out.emplace_back(k, format("a key guessed from %d of %s's worn pieces", bySize[i].first, leadText(lead)));
    }
    return out;
}

// ---- the recovery file ------------------------------------------------------------------------------------------------
std::wstring markerPath() { return paths::dataFile(L"preview-restore.txt"); }

uint64_t processStart() {
    FILETIME c{}, e{}, k{}, u{};
    GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    return uint64_t(c.dwHighDateTime) << 32 | c.dwLowDateTime;
}

void writeMarker() {
    FILE* f = nullptr;
    if (_wfopen_s(&f, markerPath().c_str(), L"w") || !f) { log::line("Preview: couldn't write preview-restore.txt"); return; }
    std::fprintf(f, "# VertixWardrobe: the outfit to put back if the plugin reloads during a preview. Deleted after.\n");
    std::fprintf(f, "pid=%lu\nstarted=%llu\nlead=%d\noutfit=%u\n", GetCurrentProcessId(), (unsigned long long)processStart(),
                 g_snap.lead, g_snap.outfit);
    for (const auto& p : g_snap.pieces)
        std::fprintf(f, "piece=%08X %08X %d %s\n", p.item, p.category, p.hasKey ? 1 : 0, keyHex(p.key).c_str());
    std::fclose(f);
}
void deleteMarker() { DeleteFileW(markerPath().c_str()); }

// ---- putting things on and taking them off ----------------------------------------------------------------------------
// Puts the snapshot's look back on ME and checks it. TRUE when the worn items are the saved ones.
bool restoreLook(Ped me, std::string& how) {
    const auto want = itemSet(g_snap.pieces);
    bool applied = false;
    if (g_snap.outfit) {
        perf::Timer t("preview: outfitApply");
        applied = outfitApply(me, g_snap.outfit) != FALSE;
    }
    auto now = wornPieces(me);
    if (applied && itemSet(now) == want) { how = "outfitApply"; return true; }

    // piece by piece: off what isn't saved, on what is missing
    int removed = 0, put = 0, cantPut = 0;
    for (const auto& p : now)
        if (!want.count(p.item) && pedWornRemove(me, p.item)) removed++;
    const auto have = itemSet(wornPieces(me));
    for (const auto& p : g_snap.pieces) {
        if (have.count(p.item)) continue;
        if (p.hasKey && pedWornEquip(me, p.key.data())) put++;
        else cantPut++;
    }
    now = wornPieces(me);
    how = format("%s; then piece by piece: %d taken off, %d put back, %d without a key", applied ? "outfitApply left a "
                 "difference" : "outfitApply failed", removed, put, cantPut);
    return itemSet(now) == want;
}

void finishRestore() {
    g_peeking = false;
    if (g_snap.outfit) outfitRelease(g_snap.outfit);
    g_snap = Snapshot();
    g_item = g_target = 0;
    deleteMarker();
}

// ITEM on ME with the first of KEYS that works, then the rest of its slot taken off (a try-on replaces). The key
// that worked is kept for the item.
bool putOn(Ped me, int lead, uint32_t item, const std::vector<std::pair<Key, std::string>>& keys, std::string& used) {
    bool on = false;
    for (const auto& k : keys) {
        perf::Timer t("preview: pedWornEquip");
        if (pedWornEquip(me, k.first.data())) { on = true; used = k.second; g_keys[lead][item] = k.first; break; }
        log::line("Preview: %08X did not go on with %s (%s)", item, k.second.c_str(), keyHex(k.first).c_str());
    }
    if (!on) return false;
    const auto worn = wornPieces(me);
    uint32_t slot = 0;
    for (const auto& p : worn) if (p.item == item) slot = p.category;
    int replaced = 0;
    for (const auto& p : worn)
        if (slot && p.category == slot && p.item != item && pedWornRemove(me, p.item)) replaced++;
    log::line("Preview: %s on %s with %s; %d other piece%s in its slot %08X taken off", itemName(item).c_str(), leadText(lead),
              used.c_str(), replaced, replaced == 1 ? "" : "s", slot);
    return true;
}

void doRestore(const std::string& why) {
    if (!g_snap.have) { g_item = g_target = 0; return; }
    const auto& s = game::sample(true);
    const int lead = leadOf(s);
    if (lead != g_snap.lead) {
        // never dress one lead in the other's look: wait until the saved lead is played again
        say(format("Your %s outfit will be put back when you play as %s again (now: %s).", leadText(g_snap.lead),
                   leadText(g_snap.lead), game::leadName(s.lead)), true);
        return;
    }
    const Ped me = PLAYER::PLAYER_PED_ID();
    std::string how;
    const bool ok = restoreLook(me, how);
    g_lastRestoreOk = ok;
    const std::string was = g_item ? itemName(g_item) : std::string("a preview");
    if (ok) {
        log::line("Preview: restored %s's outfit (%s), after %s; reason: %s", leadText(lead), how.c_str(), was.c_str(), why.c_str());
        g_message.clear();
        g_messageSeq++;
    } else {
        say(format("Your outfit could not be put back exactly (%s). Saves stay held for 30 s: change clothes in the game's "
                   "wardrobe if something is off, or reload your last save.", how.c_str()), true);
        holdGameSaves(30000);
    }
    finishRestore();
}

void doPreview(uint32_t item) {
    const auto& s = game::sample(true);
    const std::string busy = game::busyReason(s);
    if (!busy.empty()) { say("Can't preview now: " + busy, true); if (g_snap.have) doRestore("busy"); return; }
    const int lead = leadOf(s);
    const catalog::Item* it = catalog::find(item);
    if (it && ((it->fit == catalog::FitJason && lead != 1) || (it->fit == catalog::FitLucia && lead != 2))) {
        if (it->wearOnly)  // mission pieces have one version per lead, listed separately under the same name
            say(format("This is %s's %s: pick the one listed for %s.", leadText(int(it->fit)), itemName(item).c_str(),
                       leadText(lead)), true);
        else
            say(format("%s is for %s only: switch to %s to preview it.", itemName(item).c_str(),
                       leadText(int(it->fit)), leadText(int(it->fit))), true);
        if (g_snap.have) doRestore("item for the other lead");
        return;
    }
    if (autosaveRunning() == 1) { say("An autosave is being written. Try again in a moment.", true); return; }
    if (holdGameSaves(3000) == 0xFFFFFFFFu) {
        say("Preview is off: ViceHook can't hold the game's saves on this build, and a save during a preview could keep "
            "the previewed look.", true);
        if (g_snap.have) doRestore("no save hold");
        return;
    }
    const Ped me = PLAYER::PLAYER_PED_ID();

    if (!g_snap.have) {
        g_snap.pieces = wornPieces(me);
        learnKeys(lead, g_snap.pieces);
        perf::Timer t("preview: outfitSave");
        g_snap.outfit = outfitSave(me);
        g_snap.lead = lead;
        if (!g_snap.outfit || g_snap.pieces.empty()) {
            say("Can't preview: the game didn't save your current outfit, so it couldn't be put back.", true);
            if (g_snap.outfit) outfitRelease(g_snap.outfit);
            g_snap = Snapshot();
            return;
        }
        g_snap.have = true;
        writeMarker();
        log::line("Preview: saved %s's outfit: %zu pieces (outfit id %u)", leadText(lead), g_snap.pieces.size(), g_snap.outfit);
    } else if (g_item) {
        g_peeking = false;  // comparing: the own look is on already; it is checked again here all the same
        std::string how;
        if (!restoreLook(me, how)) {
            say("Can't switch the preview: your outfit didn't come back exactly (" + how + ").", true);
            g_item = 0;
            return;
        }
        g_item = 0;
    }

    if (itemSet(g_snap.pieces).count(item)) {
        g_item = item;
        say(format("%s is already part of what you're wearing.", itemName(item).c_str()), false);
        return;
    }
    const auto keys = keysFor(lead, item);
    if (keys.empty()) {
        say(format("Can't preview %s: no key for it on %s's body yet (see Preview keys in the log).", itemName(item).c_str(),
                   leadText(lead)), true);
        doRestore("no key");
        return;
    }
    std::string used;
    if (!putOn(me, lead, item, keys, used)) {
        say(format("Can't preview %s: the game didn't put it on (tried %zu key%s; the key for an item not seen worn is a "
                   "guess, see the log).", itemName(item).c_str(), keys.size(), keys.size() == 1 ? "" : "s"), true);
        doRestore("equip failed");
        return;
    }
    g_item = item;
}

// A saved look on the player: what the lead may wear of it (see preview.h), the rest of the body as it was.
void doLook() {
    const std::string name = g_lookName;
    auto tell = [](std::string msg, bool warn) { say(std::move(msg), warn); g_msgTitle = "Looks"; };
    const auto& s = game::sample(true);
    if (const std::string busy = game::busyReason(s); !busy.empty()) { tell("Can't put " + name + " on now: " + busy, true); return; }
    const int lead = leadOf(s);
    if (lead != g_lookLead) { tell(format("%s is %s's look: play as %s to wear it.", name.c_str(), leadText(g_lookLead), leadText(g_lookLead)), true); return; }
    if (g_snap.have) { tell("Put your outfit back first (Esc/B ends the preview).", true); return; }
    const catalog::Fit fit = catalog::Fit(lead);
    if (!catalog::ownershipRead(fit)) { tell("The wardrobe hasn't been read yet: wait a moment with the menu open, then try again.", true); return; }
    const auto& cats = catalog::categories();
    std::vector<WornPiece> use;
    std::vector<std::string> left;   // not owned
    std::vector<std::string> noKey;  // owned, but saved without a key to put it on with
    std::unordered_set<uint32_t> keepSlots;  // slots of the pieces left out: what is worn there stays
    for (const auto& p : g_lookPieces) {
        bool ok = catalog::owned(fit, p.item);
        if (!ok) {
            if (const catalog::Item* it = catalog::find(p.item))
                ok = it->wearOnly || (it->category < cats.size() && cats[it->category].group == 1);
            else if (const catalog::Facts f = catalog::facts(p.item); f.gameListsRead && !f.inItemTable)
                ok = true;  // not clothing to the game (a body part): it comes with the character
        }
        if (ok && p.hasKey) use.push_back(p);
        else {
            (ok ? noKey : left).push_back(itemName(p.item));
            keepSlots.insert(p.category);
        }
    }
    const Ped me = PLAYER::PLAYER_PED_ID();
    std::unordered_set<uint32_t> want;
    for (const auto& p : use) want.insert(p.item);
    int removed = 0, put = 0, failed = 0;
    for (const auto& p : wornPieces(me))
        if (!want.count(p.item) && !keepSlots.count(p.category) && pedWornRemove(me, p.item)) removed++;
    const auto have = itemSet(wornPieces(me));
    for (const auto& p : use) {
        if (have.count(p.item)) continue;
        perf::Timer t("looks: pedWornEquip");
        if (pedWornEquip(me, p.key.data())) put++;
        else { failed++; log::line("Looks: %08X %s didn't go on", p.item, itemName(p.item).c_str()); }
    }
    std::string msg = format("%s is on: %d piece%s put on, %d taken off.", name.c_str(), put, put == 1 ? "" : "s", removed);
    if (failed) msg += format(" %d didn't go on (see the log).", failed);
    if (!left.empty()) {
        std::string names;
        for (size_t i = 0; i < left.size() && i < 3; i++) names += (i ? ", " : "") + left[i];
        if (left.size() > 3) names += format(" and %zu more", left.size() - 3);
        msg += format(" Left out, not owned: %s.", names.c_str());
        for (const auto& n : left) log::line("Looks: %s left out of %s: %s doesn't own it", n.c_str(), name.c_str(), leadText(lead));
    }
    if (!noKey.empty()) {
        msg += format(" %zu left out: saved without a key to put on with (see the log).", noKey.size());
        for (const auto& n : noKey) log::line("Looks: %s left out of %s: the look has no worn key for it", n.c_str(), name.c_str());
    }
    tell(msg, failed || !left.empty() || !noKey.empty());
}

// Hold to compare: the player's own look on (the snapshot is kept), then the previewed item back on.
void doPeek() {
    if (g_peeking || !g_snap.have || !g_item || itemSet(g_snap.pieces).count(g_item)) return;
    if (leadOf(game::sample(true)) != g_snap.lead) return;
    std::string how;
    const bool ok = restoreLook(PLAYER::PLAYER_PED_ID(), how);
    g_peeking = true;
    log::line("Preview: comparing: %s's own outfit on for now (%s)%s", leadText(g_snap.lead), how.c_str(),
              ok ? "" : ": not exactly; it is checked again when the preview ends");
}
void doUnpeek() {
    if (!g_peeking) return;
    g_peeking = false;
    if (!g_snap.have || !g_item) return;
    const int lead = g_snap.lead;
    if (leadOf(game::sample(true)) != lead) return;
    const auto keys = keysFor(lead, g_item);
    std::string used;
    if (keys.empty() || !putOn(PLAYER::PLAYER_PED_ID(), lead, g_item, keys, used)) {
        say(format("%s didn't go back on after comparing: your own outfit is put back.", itemName(g_item).c_str()), true);
        doRestore("compare: the item didn't go back on");
    }
}

void fiberMain() {
    for (;;) {
        if (g_op != Op::None) {
            const Op op = g_op;
            const uint32_t item = g_opItem;
            const std::string why = g_opWhy;
            g_op = Op::None;
            g_working = true;
            g_curOp = op;
            if (op == Op::Preview) doPreview(item);
            else if (op == Op::Peek) doPeek();
            else if (op == Op::Unpeek) doUnpeek();
            else if (op == Op::Look) doLook();
            else doRestore(why);
            g_working = false;
            g_curOp = Op::None;
            if (!g_item && g_op == Op::None && !g_snap.have) g_target = 0;
        }
        WAIT(0);
    }
}

// A preview left by a plugin reload in this same game session: put that outfit back. From an earlier game session the
// file means nothing (the saves were held, so no save has the previewed look): it is deleted.
void recover() {
    FILE* f = nullptr;
    if (_wfopen_s(&f, markerPath().c_str(), L"r") || !f) return;
    unsigned long pid = 0;
    unsigned long long started = 0;
    Snapshot snap;
    char line[256];
    while (std::fgets(line, sizeof line, f)) {
        unsigned item = 0, cat = 0;
        int hasKey = 0;
        char hex[32] = {};
        if (sscanf_s(line, "pid=%lu", &pid) == 1 || sscanf_s(line, "started=%llu", &started) == 1 ||
            sscanf_s(line, "lead=%d", &snap.lead) == 1 || sscanf_s(line, "outfit=%u", &snap.outfit) == 1)
            continue;
        if (sscanf_s(line, "piece=%x %x %d %31s", &item, &cat, &hasKey, hex, unsigned(sizeof hex)) == 4) {
            Piece p;
            p.item = item;
            p.category = cat;
            p.hasKey = hasKey != 0 && parseKeyHex(hex, p.key);
            snap.pieces.push_back(p);
        }
    }
    std::fclose(f);
    if (pid != GetCurrentProcessId() || started != processStart()) {
        log::line("Preview: preview-restore.txt is from an earlier game session; nothing to put back (saves were held "
                  "during that preview). Deleted.");
        deleteMarker();
        return;
    }
    snap.have = !snap.pieces.empty() && (snap.lead == 1 || snap.lead == 2);
    if (!snap.have) { deleteMarker(); return; }
    g_snap = snap;
    g_item = g_target = 0;
    log::important("Preview: the plugin reloaded during a preview: putting %s's outfit back", leadText(snap.lead));
    restore("recovered after a plugin reload");
}

}  // namespace

void init(HMODULE module) {
    g_module = module;
    scriptRegisterAdditionalThread(module, fiberMain);
    recover();
}

std::string request(uint32_t item) {
    const std::string block = gates::blockReason();
    if (!block.empty()) return block;
    const auto& s = game::sample();
    if (!leadOf(s)) return "Preview works on Jason and Lucia only, and the mod can't tell who you are playing right now.";
    g_op = Op::Preview;
    g_opItem = item;
    g_target = item;
    return {};
}

void restore(const char* why) {
    if (!g_snap.have && !g_working && g_op != Op::Preview) { g_target = 0; return; }
    g_op = Op::Restore;  // replaces a preview still waiting
    g_opWhy = why;
    g_target = 0;
}

void tick() {
    if (!active()) return;
    holdGameSaves(1500);  // every frame while a preview is on or being made or undone
    if (g_working || g_op != Op::None || !g_snap.have) return;
    const auto& s = game::sample();
    if (leadOf(s) != g_snap.lead) return;  // a restore waits until the saved lead is played again
    // the game got busy (a mission, a switch, a load, a cutscene fade): put the outfit back now
    const std::string busy = game::busyReason(s);
    if (!busy.empty()) { restore(("the game got busy: " + busy).c_str()); return; }
    // nothing previewed and nothing asked for, but the look is still saved (a restore that had to wait): finish it
    if (!g_item && !g_target) {
        static DWORD lastTry = 0;
        if (GetTickCount() - lastTry > 3000) { lastTry = GetTickCount(); restore("a restore that was waiting"); }
    }
}

void onUnload() {
    if (!g_snap.have) return;
    // Can't wait here, so can't put the outfit back: keep saves held across the reload; the next load restores it
    // from preview-restore.txt.
    holdGameSaves(20000);
    log::line("Preview: unloading during a preview: saves held 20 s; the outfit is put back when the plugin loads again");
}

bool active() { return g_snap.have || g_working || g_op != Op::None; }
bool working() { return g_working || g_op != Op::None; }
uint32_t target() { return g_target; }

std::vector<WornPiece> wornNow() {
    std::vector<WornPiece> out;
    for (const auto& p : wornPieces(PLAYER::PLAYER_PED_ID())) {
        WornPiece w;
        w.item = p.item;
        w.category = p.category;
        w.hasKey = p.hasKey;
        w.key = p.key;
        out.push_back(w);
    }
    return out;
}

std::string wearLook(int lead, const std::vector<WornPiece>& pieces, const std::string& name) {
    if (active()) return "Put your outfit back first (Esc/B ends the preview).";
    if (pieces.empty()) return name + " has no pieces.";
    g_lookPieces = pieces;
    g_lookLead = lead;
    g_lookName = name;
    g_op = Op::Look;
    return {};
}

void compare(bool hold) {
    if (g_op != Op::None || g_working || !g_snap.have || !g_item) return;
    if (hold && !g_peeking) {
        // nothing to compare when the item was worn already, or while the other lead is played
        for (const auto& p : g_snap.pieces) if (p.item == g_item) return;
        if (leadOf(game::sample()) != g_snap.lead) return;
        g_op = Op::Peek;
    }
    else if (!hold && g_peeking) g_op = Op::Unpeek;
}
bool comparing() { return g_peeking || g_curOp == Op::Peek || g_op == Op::Peek; }

std::string statusLine() {
    if (g_peeking || g_curOp == Op::Peek || g_op == Op::Peek)
        return format("Comparing: your own outfit. Let go to put %s back on.", itemName(g_item).c_str());
    if (g_curOp == Op::Unpeek || g_op == Op::Unpeek) return format("Putting %s back on...", itemName(g_item).c_str());
    if (g_curOp == Op::Look || g_op == Op::Look) return "Putting " + g_lookName + " on...";
    if (g_op == Op::Restore || (g_working && g_curOp == Op::Restore)) return "Putting your outfit back...";
    if (g_op == Op::Preview || (g_working && g_curOp == Op::Preview))
        return format("Loading the preview of %s...", itemName(g_op == Op::Preview ? g_opItem : g_target).c_str());
    if (g_item)
        return format("Previewing %s. Esc/B, or moving off the item, puts your outfit back. Nothing is unlocked or saved.",
                      itemName(g_item).c_str());
    return {};
}

const std::string& message(int* seq, bool* warn, const char** title) {
    if (title) *title = g_msgTitle;
    if (seq) *seq = g_messageSeq;
    if (warn) *warn = g_messageWarn;
    return g_message;
}


uint32_t previewing() { return (!g_working && g_op == Op::None && g_snap.have && !g_peeking) ? g_item : 0; }
bool lastRestoreOk() { return g_lastRestoreOk; }

bool commit(uint32_t item, const char* why) {
    if (g_working || g_op != Op::None || !g_snap.have || g_item != item || g_peeking) return false;
    log::line("Preview: %s stays on (%s); the saved look is let go", itemName(item).c_str(), why);
    if (g_snap.outfit) outfitRelease(g_snap.outfit);
    g_snap = Snapshot();
    g_item = g_target = 0;
    deleteMarker();
    holdGameSaves(0);  // the look on the body is the player's own now: saves may go
    g_message.clear();
    g_messageSeq++;
    return true;
}
}  // namespace wu::preview
