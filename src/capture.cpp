#include "capture.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "catalog.h"
#include "common.h"
#include "game_state.h"
#include "gates.h"
#include "log.h"
#include "main.h"
#include "natives.h"
#include "paths.h"
#include "toast.h"

namespace wu::capture {
namespace {

std::atomic<bool> g_request{false};
std::atomic<bool> g_running{false};
bool g_registered = false;

struct Worn {
    uint32_t item = 0, slot = 0;
    bool hasKey = false;
    uint8_t key[12] = {};
};
std::vector<Worn> g_last[3];  // the previous capture of each lead this session (1 Jason, 2 Lucia)

// The Mall Rats pieces as known before any capture. Sources, and how sure each key is:
struct Known { uint32_t key; const char* what; const char* source; };
const Known kMallRats[] = {
    {0xBE0CA13Fu, "Sports Gloves (Black), Jason", "captured worn 22 Dec 2026 (saved outfit 5): key 3FA10CBE8BAEF63001040FFF"},
    {0xCFEC6B4Au, "Sports Gloves (Black), Lucia", "captured worn 22 Dec 2026: key 4A6BECCF721F284C01040FFF (gtafits' id)"},
    {0x77DA5FFBu, "Mall Rats Coveralls (Black Reflective), both leads", "gtafits picture name only: unverified"},
    {0x5F119040u, "Canvas Slip-Ons (Stained Faded Blue), Jason's shoes", "Kerosene's list (name match); gtafits names it"},
    {0xDC09F658u, "Canvas High Tops (Black & White #2), Lucia's shoes?", "Kerosene's list; flagged story outfit: unverified"},
    {0xB0C4A5B6u, "Canvas High Tops (Black & White), Lucia's shoes?", "Kerosene's list (name match): unverified"},
    {0xDF2A68CAu, "Mall Rats Outfit (Jason)", "gtafits picture name only: may be an outfit, not a piece"},
    {0x487D0965u, "Mall Rats Outfit (Lucia)", "gtafits picture name only: may be an outfit, not a piece"},
};
// "Outfit Slot 1" to "Outfit Slot 8" (Kerosene's list: Outfits & Uniforms, award-given, in no shop)
const uint32_t kOutfitSlots[] = {0x3EAFDE3Au, 0x4C28756Bu, 0x4CD67A87u, 0x5B4B9771u,
                                 0x698933ECu, 0x967E0DD5u, 0xA518AB0Au, 0xB20AC4EEu};
// Slots by their hash, as Kerosene's metaped.cpp names them (MIT); others are named from the pieces worn in them.
const std::map<uint32_t, std::string> kSlotNames = {{0xEABE0032u, "gloves"}};

std::string keyHex(const uint8_t* k) {
    std::string s;
    for (int i = 0; i < 12; i++) s += format("%02X", k[i]);
    return s;
}

std::string flagText(int f) {
    if (f < 0) return "not in the unlock table";
    std::string s = format("0x%02X", f);
    if (f & 2) s += " unlocked";
    if (f & 4) s += " visible";
    if (f & 8) s += " purchasable";
    if (f & 0x10) s += " lootable";
    return s;
}

std::string metaText(const catalog::Facts& f) {
    if (!f.inMeta) return "not in Kerosene's list";
    std::string s = f.metaCategory + (f.metaGender == 1 ? ", men" : f.metaGender == 2 ? ", women" : ", any");
    if (f.metaFlags & 1) s += ", award-locked";
    if (f.metaFlags & 2) s += ", award-given";
    if (f.metaFlags & 4) s += ", in no shop";
    if (f.metaFlags & 8) s += ", story outfit";
    if (f.metaFlags & 16) s += ", never unlocked";
    return s;
}

struct Out {
    std::vector<std::string> lines;
    void add(std::string s) {
        log::line("Capture: %s", s.c_str());
        lines.push_back(std::move(s));
    }
};

void run() {
    if (gates::get().online) {
        toast::push(toast::Kind::Warn, "Capture not run", "an online session is on");
        return;
    }
    const auto& s = game::sample(true);
    const int lead = s.lead == game::Lead::Jason ? 1 : s.lead == game::Lead::Lucia ? 2 : 0;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid()) {
        toast::push(toast::Kind::Warn, "Capture not run", "no player");
        return;
    }
    catalog::markOwnershipStale();
    catalog::refreshOwnership();
    const bool ownRead = lead && catalog::ownershipRead(catalog::Fit(lead));

    VhWornKey buf[200];
    const int n = pedWornKeys(me, buf, 200);
    std::vector<Worn> worn;
    for (int i = 0; i < std::min(n, 200); i++) {
        Worn w;
        w.item = buf[i].item;
        w.slot = buf[i].category;
        w.hasKey = buf[i].hasKey != 0;
        std::memcpy(w.key, buf[i].key, 12);
        worn.push_back(w);
    }

    // the preview's guess for a piece it has never seen worn: the item, then the 8 bytes most worn keys end with
    std::map<std::string, int> suffixes;
    for (const auto& w : worn) if (w.hasKey) suffixes[keyHex(w.key).substr(8)]++;
    std::string topSuffix;
    int topCount = 0;
    for (const auto& x : suffixes) if (x.second > topCount) { topCount = x.second; topSuffix = x.first; }

    // slot names: Kerosene's, else the category of a catalogued piece worn in it
    std::map<uint32_t, std::string> slotName = kSlotNames;
    for (const auto& w : worn) {
        if (slotName.count(w.slot)) continue;
        const catalog::Facts f = catalog::facts(w.item);
        if (!f.metaCategory.empty()) slotName[w.slot] = f.metaCategory;
    }

    SYSTEMTIME st;
    GetLocalTime(&st);
    Out o;
    const std::string busy = game::busyReason(s);
    o.add(format("VertixWardrobe %s outfit capture, %04u-%02u-%02u %02u:%02u:%02u", WU_VERSION, st.wYear, st.wMonth, st.wDay,
                 st.wHour, st.wMinute, st.wSecond));
    o.add(format("Character: %s (told by %s); %s; mission flow held: %s", game::leadName(s.lead), s.leadSource,
                 busy.empty() ? "free roam" : ("busy: " + busy).c_str(), s.missionFlow || s.missionEvent ? "yes" : "no"));
    o.add(format("Wardrobe read: %s (%zu items)", ownRead ? "yes" : "no", lead ? catalog::ownedTotal(catalog::Fit(lead)) : size_t(0)));
    o.add(format("Worn: %d pieces (pedWornKeys). Most keys end in %s (%d of them): the preview's guess for an unseen item.",
                 n, topSuffix.c_str(), topCount));
    o.add("item     slot              key                       owned count table awards unlock-flags | Kerosene | name");
    for (const auto& w : worn) {
        const catalog::Facts f = catalog::facts(w.item);
        const bool owned = ownRead && catalog::owned(catalog::Fit(lead), w.item);
        const int count = itemCount(me, w.item);
        const auto sn = slotName.find(w.slot);
        std::string guess;
        if (w.hasKey && !topSuffix.empty()) {
            const std::string real = keyHex(w.key);
            guess = real.substr(8) == topSuffix ? "" : format(" [the preview would guess ...%s, the real key ends ...%s]",
                                                             topSuffix.c_str(), real.substr(8).c_str());
        }
        o.add(format("%08X %08X %-8s %s %-5s %5d %-5s %6d %s | %s | %s%s", w.item, w.slot,
                     sn == slotName.end() ? "" : sn->second.substr(0, 8).c_str(),
                     w.hasKey ? keyHex(w.key).c_str() : "(no key)                ", owned ? "yes" : "no", count,
                     f.inItemTable ? "yes" : "no", f.awards, flagText(f.unlockFlags).c_str(), metaText(f).c_str(),
                     f.name.empty() ? "(no name)" : f.name.c_str(), guess.c_str()));
    }

    o.add("Outfit Slot items (likely the game's Saved Outfits slots):");
    for (int i = 0; i < 8; i++) {
        const uint32_t k = kOutfitSlots[i];
        const catalog::Facts f = catalog::facts(k);
        o.add(format("  Outfit Slot %d %08X: owned %s, count %d, item table %s, awards %d, %s", i + 1, k,
                     ownRead && catalog::owned(catalog::Fit(lead), k) ? "yes" : "no", itemCount(me, k),
                     f.inItemTable ? "yes" : "no", f.awards, flagText(f.unlockFlags).c_str()));
    }

    o.add("Mall Rats pieces as known before this capture:");
    for (const Known& km : kMallRats) {
        const catalog::Facts f = catalog::facts(km.key);
        const bool isWorn = std::any_of(worn.begin(), worn.end(), [&](const Worn& w) { return w.item == km.key; });
        o.add(format("  %08X %s: worn %s, owned %s, count %d, item table %s, game lookup %s, awards %d, %s; %s. Source: %s",
                     km.key, km.what, isWorn ? "YES" : "no", ownRead && catalog::owned(catalog::Fit(lead), km.key) ? "yes" : "no",
                     itemCount(me, km.key), f.inItemTable ? "yes" : "no", itemInfoHas(km.key) ? "finds it" : "doesn't",
                     f.awards, flagText(f.unlockFlags).c_str(), metaText(f).c_str(), km.source));
    }

    // what changed since this character's previous capture
    if (lead && !g_last[lead].empty()) {
        o.add("Changes since the previous capture of this character (by slot):");
        std::map<uint32_t, std::vector<uint32_t>> before, after;
        for (const auto& w : g_last[lead]) before[w.slot].push_back(w.item);
        for (const auto& w : worn) after[w.slot].push_back(w.item);
        int changes = 0;
        auto names = [](const std::vector<uint32_t>& v) {
            std::string out;
            for (uint32_t i : v) {
                const std::string nm = catalog::facts(i).name;
                out += (out.empty() ? "" : ", ") + format("%08X", i) + (nm.empty() ? "" : " " + nm);
            }
            return out.empty() ? std::string("nothing") : out;
        };
        std::vector<uint32_t> slots;
        for (const auto& b : before) slots.push_back(b.first);
        for (const auto& a : after) if (!before.count(a.first)) slots.push_back(a.first);
        for (uint32_t sl : slots) {
            auto b = before[sl], a = after[sl];
            std::sort(b.begin(), b.end());
            std::sort(a.begin(), a.end());
            if (a == b) continue;
            changes++;
            const auto sn = slotName.find(sl);
            o.add(format("  slot %08X%s: %s -> %s", sl, sn == slotName.end() ? "" : (" (" + sn->second + ")").c_str(),
                         names(b).c_str(), names(a).c_str()));
        }
        if (!changes) o.add("  none");
    }
    if (lead) g_last[lead] = worn;

    // the file
    const std::wstring dir = (log::dir().empty() ? paths::data() : log::dir()) + L"\\captures";
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring file = dir + L"\\" + widen(format("capture-%04u%02u%02u-%02u%02u%02u-%s.txt", st.wYear, st.wMonth,
                                                          st.wDay, st.wHour, st.wMinute, st.wSecond, game::leadName(s.lead)));
    FILE* f = nullptr;
    bool written = false;
    if (!_wfopen_s(&f, file.c_str(), L"w") && f) {
        for (const auto& l : o.lines) std::fprintf(f, "%s\n", l.c_str());
        std::fclose(f);
        written = true;
    }
    log::important("Capture: %d pieces on %s%s%s", n, game::leadName(s.lead), written ? ", written to " : " (the file couldn't be written)",
                   written ? narrow(file).c_str() : "");
    toast::push(toast::Kind::Success, "Outfit captured", format("%d pieces on %s", n, game::leadName(s.lead)));
}

void captureMain() {
    for (;;) {
        if (g_request.exchange(false)) {
            g_running = true;
            run();
            g_running = false;
        }
        WAIT(100);
    }
}

}  // namespace

void start(void* module) {
    if (!g_registered) {
        scriptRegisterAdditionalThread(static_cast<HMODULE>(module), captureMain);
        g_registered = true;
    }
    if (!g_running) g_request = true;
}

bool running() { return g_running || g_request; }

}  // namespace wu::capture
