#include "gamedata.h"

#include <algorithm>
#include <cstring>

#include "common.h"
#include "log.h"
#include "main.h"

namespace wu::gamedata {
namespace {

// Places in build 1.0.2.1 (relative to the game image): each holds the address of a list. From Octane src/unlocks.cpp.
constexpr uint64_t kTableRva = 0x0A922F90, kCatalogRva = 0x0ABB75A0, kAwardsRva = 0x0ABB81F8;
constexpr uint32_t kImageSize = 0x0B06D000u;
// The first bytes of the game's unlock routine (0x0093E830) in the analysed build: a fingerprint that the layout above
// is the one analysed. Only compared, never called.
constexpr uint64_t kRoutineRva = 0x0093E830;
const uint8_t kRoutineStart[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC3, 0x48, 0x89, 0xD7,
                                 0x48, 0x89, 0xCE, 0xE8, 0xCA, 0x00, 0x00, 0x00, 0x84, 0xC0, 0x0F, 0x85, 0x91, 0x00};

uint64_t g_base = 0;

bool rd(uint64_t at, void* out, size_t n) {
    return at >= 0x10000 && (at >> 47) == 0 && memRead(reinterpret_cast<const void*>(at), out, n) != FALSE;
}
template <class T> bool rdv(uint64_t at, T* out) { return rd(at, out, sizeof(T)); }
template <class T> T field(const uint8_t* row, size_t off) {
    T v;
    std::memcpy(&v, row + off, sizeof v);
    return v;
}
uint64_t held(uint64_t rva) {
    uint64_t p = 0;
    return rdv(g_base + rva, &p) ? p : 0;
}
// a list whose row address and u16 count stand in an object
bool readList(uint64_t object, size_t addrAt, size_t countAt, size_t rowSize, std::vector<uint8_t>& out) {
    uint64_t rows = 0;
    uint16_t count = 0;
    if (!object || !rdv(object + addrAt, &rows) || !rdv(object + countAt, &count) || !count) return false;
    out.resize(size_t(count) * rowSize);
    return rd(rows, out.data(), out.size());
}

bool checkImage(std::string& why) {
    if (getGameVersion() != 1794606036u) { why = "not game build 1.0.2.1"; return false; }
    size_t size = 0;
    void* image = getGameImage(&size);
    g_base = reinterpret_cast<uint64_t>(image ? image : getGameBase());
    if (!g_base) { why = "ViceHook didn't find the game image"; return false; }
    if (image && size != kImageSize) { why = format("game image size 0x%zX, expected 0x%X", size, kImageSize); return false; }
    uint8_t have[sizeof kRoutineStart] = {};
    if (!rd(g_base + kRoutineRva, have, sizeof have) || std::memcmp(have, kRoutineStart, sizeof have) != 0) {
        why = "the game's code differs from the analysed build at the unlock routine (another mod may hook it)";
        return false;
    }
    return true;
}

}  // namespace

bool isPaidAward(uint32_t a) {
    for (uint32_t p : kUltimateAwards) if (p == a) return true;
    for (uint32_t p : kPreorderAwards) if (p == a) return true;
    for (uint32_t p : kPreorderAwardsOptional) if (p == a) return true;
    return false;
}

bool readUnlockFlags(Snapshot& s) {
    s.tableOk = false;
    s.unlockFlags.clear();
    if (!s.imageOk) return false;
    struct Table { uint32_t size, count; uint64_t rows; } t{};
    const uint64_t where = held(kTableRva);
    if (!where || !rdv(where, &t) || !t.size || t.size > (1u << 18) || !t.count || t.count > t.size) {
        log::line("Game data: unlock table not readable (address 0x%llX)", (unsigned long long)where);
        return false;
    }
    std::vector<uint8_t> raw(size_t(t.size) * 16);
    if (!rd(t.rows, raw.data(), raw.size())) { log::line("Game data: unlock table rows not readable"); return false; }
    // Each flag is one byte somewhere else. memRead costs about 0.4 ms a call in game (2.5 s for 6311 one-byte reads,
    // 2026-12-22), so the flags are read a 4 KiB page at a time, in address order, with a WAIT every few pages.
    std::vector<std::pair<uint64_t, uint32_t>> wanted;  // flag address, item
    for (size_t i = 0; i < raw.size(); i += 16) {
        const uint32_t item = field<uint32_t>(&raw[i], 0);
        if (item && s.classOf.count(item)) wanted.emplace_back(field<uint64_t>(&raw[i], 8), item);
    }
    std::sort(wanted.begin(), wanted.end());
    int found = 0, flagFails = 0, pages = 0;
    uint64_t pageAt = ~0ull;
    bool pageOk = false;
    std::vector<uint8_t> page(4096);
    for (const auto& w : wanted) {
        const uint64_t base = w.first & ~0xFFFull;
        if (base != pageAt) {
            pageAt = base;
            pageOk = base != 0 && rd(base, page.data(), page.size());
            if (++pages % 8 == 0) WAIT(0);
        }
        uint8_t f = 0;
        if (pageOk) f = page[size_t(w.first - base)];
        else if (!w.first || !rdv(w.first, &f)) { flagFails++; continue; }  // a page that won't read whole: byte by byte
        s.unlockFlags[w.second] = f;
        found++;
    }
    log::line("Game data: unlock flags read from %d memory pages", pages);
    s.tableOk = found > 100 && flagFails < found / 10;
    log::line("Game data: unlock table %u of %u slots used; %d clothing/cosmetic items read, %d flag reads failed -> %s",
              t.count, t.size, found, flagFails, s.tableOk ? "OK" : "NOT USED");
    return s.tableOk;
}

void read(Snapshot& s) {
    s = Snapshot();
    s.imageOk = checkImage(s.imageWhy);
    if (!s.imageOk) {
        log::important("Game data: not read: %s", s.imageWhy.c_str());
        s.summary = "not read: " + s.imageWhy;
        return;
    }

    // 1. item catalog: rows of 0x68 bytes at +0x58, u16 count at +0x60; id at +0x10, class at +0x18
    std::vector<uint8_t> rows;
    if (readList(held(kCatalogRva), 0x58, 0x60, 0x68, rows)) {
        for (size_t i = 0; i < rows.size(); i += 0x68) {
            const uint32_t id = field<uint32_t>(&rows[i], 0x10), cls = field<uint32_t>(&rows[i], 0x18);
            if (id && (cls == kClassClothing || cls == kClassCosmetic)) s.classOf[id] = cls;
        }
        s.itemsOk = s.classOf.size() > 1000;  // thousands are expected
    }
    log::line("Game data: item catalog %zu rows, %zu clothing/cosmetic items -> %s", rows.size() / 0x68, s.classOf.size(),
              s.itemsOk ? "OK" : "NOT USED");
    if (!s.itemsOk) { s.summary = "item catalog not readable"; return; }
    WAIT(0);

    // 2. award catalog: rows of 0x70 bytes at +0x18, u16 count at +0x20; row: +0 u32 id, +0x30 list, +0x38 u16 count;
    //    list entry 0x18 bytes: +0 u32 item, +8 flag records (0xC bytes: u32 name, u8 on, u32 condition), +0x10 u16 count
    std::vector<uint8_t> awards, list, flags;
    if (readList(held(kAwardsRva), 0x18, 0x20, 0x70, awards)) {
        s.awardCount = int(awards.size() / 0x70);
        bool bad = false;
        uint32_t prev = 0;
        int reads = 0;
        for (size_t a = 0; a < awards.size() && !bad; a += 0x70) {
            const uint8_t* row = &awards[a];
            const uint32_t id = field<uint32_t>(row, 0);
            if (a && id < prev) { bad = true; break; }  // the rows are sorted by id
            prev = id;
            const uint16_t n = field<uint16_t>(row, 0x38);
            if (!n) continue;
            list.resize(size_t(n) * 0x18);
            if (!rd(field<uint64_t>(row, 0x30), list.data(), list.size())) { bad = true; break; }
            for (size_t k = 0; k < list.size(); k += 0x18) {
                const uint32_t item = field<uint32_t>(&list[k], 0);
                if (!s.classOf.count(item)) continue;
                bool opens = false;
                const uint16_t nf = field<uint16_t>(&list[k], 0x10);
                if (nf && nf < 64) {
                    flags.resize(size_t(nf) * 0xC);
                    if (rd(field<uint64_t>(&list[k], 8), flags.data(), flags.size()))
                        for (size_t f = 0; f < flags.size(); f += 0xC) opens = opens || flags[f + 4];
                    if (++reads % 20 == 0) WAIT(0);  // memRead is ~0.4 ms in game: about 20 reads a frame
                }
                s.awardsOf[item].push_back({id, opens});
                s.itemsOf[id].push_back(item);
            }
            if (++reads % 20 == 0) WAIT(0);
        }
        s.awardsOk = !bad && s.awardCount > 50 && !s.awardsOf.empty();
        if (bad) log::line("Game data: award catalog failed its checks (unsorted or unreadable rows)");
    }
    log::line("Game data: award catalog %d awards; %zu list clothing/cosmetic items, %zu items listed -> %s", s.awardCount,
              s.itemsOf.size(), s.awardsOf.size(), s.awardsOk ? "OK" : "NOT USED");

    // 3. paid content: the items of the paid awards
    if (s.awardsOk) {
        bool all = true;
        std::string counts;
        auto collect = [&](uint32_t award, std::vector<uint32_t>& into, bool required) {
            const auto it = s.itemsOf.find(award);
            const bool there = it != s.itemsOf.end();
            counts += format(" %08X:%s", award, there ? std::to_string(it->second.size()).c_str() : "absent");
            if (there) into.insert(into.end(), it->second.begin(), it->second.end());
            else if (required) all = false;
        };
        for (uint32_t a : kUltimateAwards) collect(a, s.ultimateItems, true);
        for (uint32_t a : kPreorderAwards) collect(a, s.preorderItems, true);
        for (uint32_t a : kPreorderAwardsOptional) collect(a, s.preorderItems, false);
        for (auto* v : {&s.ultimateItems, &s.preorderItems}) {
            std::sort(v->begin(), v->end());
            v->erase(std::unique(v->begin(), v->end()), v->end());
        }
        s.paidOk = all && !s.ultimateItems.empty();
        log::important("Game data: paid content: Ultimate Edition %zu items, pre-order %zu items (awards:%s) -> %s",
                       s.ultimateItems.size(), s.preorderItems.size(), counts.c_str(),
                       s.paidOk ? "OK" : "INCOMPLETE: every award-locked item is hidden instead");
    }
    WAIT(0);

    // 4. unlock flags
    readUnlockFlags(s);
    s.summary = format("%zu items, %d awards, unlock table %s", s.classOf.size(), s.awardCount, s.tableOk ? "read" : "not read");
}

}  // namespace wu::gamedata
