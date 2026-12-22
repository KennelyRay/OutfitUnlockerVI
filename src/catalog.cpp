#include "catalog.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "common.h"
#include "entitlement.h"
#include "game_state.h"
#include "gamedata.h"
#include "json.h"
#include "log.h"
#include "natives.h"
#include "paths.h"
#include "perf.h"
#include "shopdata.h"

namespace wu::catalog {
namespace {

struct MetaCategory { const char* name; int group; };
struct MetaItem { uint32_t item; uint16_t category; uint8_t gender, flags; uint16_t name, variant; };
#include "data/catalog_meta.inc"

constexpr size_t kMetaCatCount = sizeof kMetaCats / sizeof kMetaCats[0];
constexpr uint16_t kGlovesCategory = 26;  // kMetaCats: "Gloves"
static_assert(sizeof kMetaCats / sizeof kMetaCats[0] > kGlovesCategory, "the category list changed");
constexpr size_t kMetaStrCount = sizeof kMetaStr / sizeof kMetaStr[0];

// Kerosene's name for an item: "Name (Variant)", or "" when it has none.
std::string metaName(const MetaItem& m) {
    const auto str = [](uint16_t i) { return i < kMetaStrCount ? std::string(kMetaStr[i]) : std::string(); };
    const std::string name = str(m.name), variant = str(m.variant);
    if (name.empty() || name == "no name in the game") return {};
    if (variant.empty() || variant == name || variant == "no name in the game") return name;
    return name + " (" + variant + ")";
}

// Kerosene's name without the variant, when the item has a variant (its colour): "" otherwise.
std::string metaGroupName(const MetaItem& m) {
    const auto str = [](uint16_t i) { return i < kMetaStrCount ? std::string(kMetaStr[i]) : std::string(); };
    const std::string name = str(m.name), variant = str(m.variant);
    if (name.empty() || name == "no name in the game") return {};
    if (variant.empty() || variant == name || variant == "no name in the game") return {};
    return name;
}

std::vector<Item> g_items;
std::unordered_map<uint32_t, size_t> g_index;  // key -> place in g_items
std::vector<Category> g_cats;
Stats g_stats;
bool g_ready = false;
bool g_building = false;
bool g_request = false;
bool g_registered = false;
std::string g_progress = "not started";
uint32_t g_version = 1;
// the game's own lists and names as the last build read them, kept for the outfit capture (facts())
gamedata::Snapshot g_gameSnap;
std::unordered_map<uint32_t, std::string> g_gameNames;

// ownership, per lead (index 1 Jason, 2 Lucia)
std::unordered_set<uint32_t> g_owned[3];
DWORD g_ownedAt[3] = {};
bool g_ownedRead[3] = {};
bool g_stale[3] = {};  // something may have changed that lead's wardrobe since it was read

// The last wardrobe read for each lead, kept in owned-jason.txt / owned-lucia.txt (the data folder) so the other lead's
// can be shown in a later session too. For showing only: no check uses it.
std::unordered_set<uint32_t> g_filed[3];
uint64_t g_filedAt[3] = {};  // FILETIME (UTC) of that read, 0 for none
bool g_filedLoaded = false;

const wchar_t* filedName(int lead) { return lead == 1 ? L"owned-jason.txt" : L"owned-lucia.txt"; }
uint64_t nowFt() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return uint64_t(ft.dwHighDateTime) << 32 | ft.dwLowDateTime;
}

void loadFiled() {
    if (g_filedLoaded) return;
    g_filedLoaded = true;
    for (int lead = 1; lead <= 2; lead++) {
        FILE* f = nullptr;
        if (_wfopen_s(&f, paths::dataFile(filedName(lead)).c_str(), L"r") || !f) continue;
        char line[64];
        unsigned long long at = 0;
        while (std::fgets(line, sizeof line, f)) {
            unsigned k = 0;
            if (sscanf_s(line, "read=%llu", &at) == 1) continue;
            if (line[0] != '#' && sscanf_s(line, "%x", &k) == 1) g_filed[lead].insert(k);
        }
        std::fclose(f);
        g_filedAt[lead] = at;
        log::line("Ownership: %s's last wardrobe read (owned-%s.txt): %zu items", lead == 1 ? "Jason" : "Lucia",
                  lead == 1 ? "jason" : "lucia", g_filed[lead].size());
    }
}

void saveFiled(int lead) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, paths::dataFile(filedName(lead)).c_str(), L"w") || !f) {
        log::line("Ownership: couldn't write owned-%s.txt", lead == 1 ? "jason" : "lucia");
        return;
    }
    std::fprintf(f, "# VertixWardrobe: %s's wardrobe as the game last listed it, to show it while playing the other lead.\n"
                    "# Shown only: nothing is unlocked or checked from it. Deleting it changes nothing in the game.\n"
                    "read=%llu\n", lead == 1 ? "Jason" : "Lucia", (unsigned long long)g_filedAt[lead]);
    for (uint32_t k : g_filed[lead]) std::fprintf(f, "%08X\n", k);
    std::fclose(f);
}

uint16_t otherCategory(int group) {
    for (size_t i = kMetaCatCount; i-- > 0;)
        if (kMetaCats[i].group == group && std::string(kMetaCats[i].name) == "Other") return uint16_t(i);
    return 0;
}

bool parseHexKey(const std::string& s, uint32_t& out) {
    if (s.empty() || s.size() > 8) return false;
    out = uint32_t(std::strtoul(s.c_str(), nullptr, 16));
    return out != 0;
}

// The game's names: catalogGet("clothing"), which vicerpf builds from the player's own game files.
struct Name { std::string name, id; };
std::unordered_map<uint32_t, Name> readNames(std::string& why) {
    std::unordered_map<uint32_t, Name> names;
    std::string json;
    for (int tries = 0; tries < 240; tries++) {  // up to 2 minutes the first time
        const int len = catalogGet("clothing", nullptr, 0);
        if (len > 0) {
            json.assign(size_t(len) + 1, '\0');
            const int got = catalogGet("clothing", json.data(), len + 1);
            if (got > 0 && got <= len) { json.resize(size_t(got)); break; }
            json.clear();
        } else if (len < 0) {
            char buf[512] = {};
            catalogGetError(buf, sizeof buf);
            why = buf[0] ? buf : "catalogGet failed";
            return names;
        }
        g_progress = "Reading item names from the game files (first time takes a while)...";
        WAIT(500);
    }
    if (json.empty()) { why = "the name catalogue wasn't ready after 2 minutes"; return names; }
    const bool ok = json::forEachObject(json, [&](const json::Object& o) {
        uint32_t key = 0;
        Name n;
        for (const auto& kv : o) {
            if (kv.first == "key") parseHexKey(kv.second, key);
            else if (kv.first == "name") n.name = kv.second;
            else if (kv.first == "id") n.id = kv.second;
        }
        if (key) names[key] = std::move(n);
    });
    if (!ok) why = "the name catalogue's JSON didn't parse to the end";
    return names;
}

void build() {
    using namespace gamedata;
    g_progress = "Reading the game's item, award and unlock lists...";
    Snapshot snap;
    gamedata::read(snap);
    entitlement::evaluate(snap);
    const bool ultimateIn = entitlement::ultimateEdition().included();
    const bool preorderIn = entitlement::preorder().included();

    std::string nameWhy;
    const auto names = readNames(nameWhy);
    if (!nameWhy.empty())
        log::important("Catalog: the game's name catalogue: %s (Kerosene's names are used; items it doesn't list show their id)",
                       nameWhy.c_str());
    g_progress = "Building the catalog...";
    WAIT(0);

    std::unordered_map<uint32_t, const MetaItem*> meta;
    meta.reserve(sizeof kMetaItems / sizeof kMetaItems[0]);
    for (const auto& m : kMetaItems) meta.emplace(m.item, &m);

    // Every key either source knows. Without the game's own list, the Kerosene list alone.
    std::vector<uint32_t> keys;
    keys.reserve(meta.size() + snap.classOf.size());
    for (const auto& m : meta) keys.push_back(m.first);
    if (snap.itemsOk)
        for (const auto& c : snap.classOf) if (!meta.count(c.first)) keys.push_back(c.first);
    std::sort(keys.begin(), keys.end());

    Stats st;
    st.gameItems = int(snap.classOf.size());
    st.metaItems = int(meta.size());
    st.paidSource = snap.paidOk ? "the game's own paid-content awards" : "unavailable: every award-locked item is hidden";
    std::vector<Item> out;
    out.reserve(keys.size());
    const auto inSorted = [](const std::vector<uint32_t>& v, uint32_t k) { return std::binary_search(v.begin(), v.end(), k); };

    for (uint32_t key : keys) {
        Item it;
        it.key = key;
        const auto m = meta.find(key);
        const auto cls = snap.classOf.find(key);
        if (m != meta.end()) {
            it.category = m->second->category < kMetaCatCount ? m->second->category : otherCategory(0);
            it.fit = m->second->gender == 1 ? FitJason : m->second->gender == 2 ? FitLucia : FitBoth;
            it.metaFlags = m->second->flags;
        } else {
            it.category = otherCategory(cls != snap.classOf.end() && cls->second == kClassCosmetic ? 1 : 0);
            it.fit = FitUnknown;
        }
        const auto uf = snap.unlockFlags.find(key);
        if (uf != snap.unlockFlags.end()) it.unlockFlags = uf->second;
        const auto aw = snap.awardsOf.find(key);
        bool awardGives = (it.metaFlags & 2) != 0;
        if (aw != snap.awardsOf.end()) {
            it.awards = uint16_t(std::min<size_t>(aw->second.size(), 65535));
            for (const auto& a : aw->second) if (a.opens && !isPaidAward(a.award)) awardGives = true;
        }
        const bool soldInShop = (m != meta.end() && !(it.metaFlags & 4)) || (it.unlockFlags >= 0 && (it.unlockFlags & kUfPurchasable));
        if (soldInShop) it.sources |= SrcShop;
        // the shop data (decoded from the game's shop menus): a shop's stock list carries it, so it can be bought
        const bool stocked = shopdata::stocked(key);
        const bool addedByShop = stocked && (!it.sources || (it.metaFlags & 16)) && !awardGives &&
                                 !(it.unlockFlags >= 0 && (it.unlockFlags & kUfLootable));
        if (stocked) it.sources |= SrcShop;
        if (awardGives) it.sources |= SrcAward;
        if (it.unlockFlags >= 0 && (it.unlockFlags & kUfLootable)) it.sources |= SrcLoot;

        // paid content, before anything else
        if (snap.paidOk) {
            if (inSorted(snap.ultimateItems, key)) it.paid = PaidUltimate;
            else if (inSorted(snap.preorderItems, key)) it.paid = PaidPreorder;
        }
        if (it.paid == PaidUltimate && !ultimateIn) { st.hiddenUltimate++; continue; }
        if (it.paid == PaidPreorder && !preorderIn) { st.hiddenPreorder++; continue; }
        if (!snap.paidOk && (it.metaFlags & 1)) { st.hiddenAwardLocked++; continue; }

        // Gloves: the game never puts one in the wardrobe (Kerosene: never handed out, in no shop; the only gloves in the
        // game's clothing table are the Mayhem Racing Gloves, one for each lead; the mission gloves gtafits lists aren't
        // wardrobe items at all). The player asked for them: kept, marked experimental (unlock.cpp copies a watch's award).
        if (m != meta.end() && m->second->category == kGlovesCategory && it.paid == PaidNone) {
            it.experimental = true;
            st.experimental++;
        }

        // the player's rule: only what can be bought, looted or got from an encounter (gloves excepted, above)
        // (Kerosene's "never handed out" yields to a shop stock list that carries the item)
        if (!it.experimental && (it.metaFlags & 16) && !stocked) { st.outNeverHandedOut++; continue; }
        if (!it.experimental && !it.sources) { st.outNoSource++; continue; }
        if (addedByShop) st.shopAdded++;

        // Names: Kerosene's (the game's English text) first. vicerpf's clothing catalogue has no text label for
        // clothing (its label is the item key), so a name it gives can be unrelated text with the same hash; it is
        // used only for items Kerosene doesn't list.
        const auto n = names.find(key);
        if (n != names.end()) it.id = n->second.id;
        if (m != meta.end()) { it.name = metaName(*m->second); it.groupName = metaGroupName(*m->second); }
        if (!it.name.empty()) st.namedKerosene++;
        else if (n != names.end() && !n->second.name.empty()) { it.name = n->second.name; st.namedGame++; }
        if (!it.name.empty()) st.named++;
        it.search = lower(it.name + " " + it.id + " " + format("%08x", key));
        if (shopdata::Info sd; stocked && shopdata::find(key, sd)) it.search += " " + lower(shopdata::where(sd));
        out.push_back(std::move(it));
        if (out.size() % 1000 == 0) WAIT(0);
    }
    // Mission-only pieces the player can wear but the game never puts in a wardrobe (they aren't in its clothing
    // catalogue): listed to wear and then save into an outfit in a changing room, as players keep them after the mission.
    // Sports Gloves: item and full key read from the game by the outfit capture (22 Dec 2026, Jason wearing his saved
    // outfit 5, made mid-mission). The game has one piece per lead: Jason's is BE0CA13F; Lucia's, captured 21:53, is
    // CFEC6B4A, the id gtafits' picture gave, with its own key ending (721F284C): the 0.7.1 preview put Lucia's glove,
    // with a guessed ending, on Jason. That was the broken glove.
    // Hazmat Gloves: id from a gtafits picture name, unverified (that source named Lucia's glove, not Jason's).
    struct Wearable { uint32_t key; Fit fit; const char* name; const char* note; const char* keyHex; };
    static const Wearable kWearables[] = {
        {0xBE0CA13Fu, FitJason, "Sports Gloves (Black)",
         "Jason's version. Worn in Billy's mission Mall Rats (Chapter 3).", "3FA10CBE8BAEF63001040FFF"},
        {0xCFEC6B4Au, FitLucia, "Sports Gloves (Black)",
         "Lucia's version. Worn in Billy's mission Mall Rats (Chapter 3).", "4A6BECCF721F284C01040FFF"},
        {0x44DEC54Bu, FitBoth, "Hazmat Gloves (Yellow)",
         "Worn with the BDC hazmat suit in Kyle's side mission Buddy...? Unverified: its id comes from a gtafits picture "
         "name and no capture yet; it may be one character's version only, and its key is a guess, so the preview may "
         "put on a wrong-looking piece or nothing.",
         nullptr},
    };
    for (const Wearable& w : kWearables) {
        if (std::any_of(out.begin(), out.end(), [&w](const Item& o) { return o.key == w.key; })) continue;
        Item it;
        it.key = w.key;
        it.name = w.name;
        it.category = kGlovesCategory;
        it.fit = w.fit;
        it.wearOnly = true;
        it.note = w.note;
        if (w.keyHex && std::strlen(w.keyHex) == 24) {
            for (size_t i = 0; i < 12; i++) {
                const char b[3] = {w.keyHex[i * 2], w.keyHex[i * 2 + 1], 0};
                it.knownKey[i] = uint8_t(std::strtoul(b, nullptr, 16));
            }
            it.hasKnownKey = true;
        }
        it.search = lower(it.name + " " + format("%08x", w.key) + " wear");
        out.push_back(std::move(it));
        st.wearables++;
    }
    std::stable_sort(out.begin(), out.end(), [](const Item& a, const Item& b) {
        if (a.category != b.category) return a.category < b.category;
        return lower(a.display()) < lower(b.display());
    });
    st.inScope = int(out.size());

    std::vector<Category> cats;
    for (const auto& c : kMetaCats) cats.push_back({c.name, c.group});

    std::unordered_map<uint32_t, size_t> index;
    index.reserve(out.size());
    for (size_t i = 0; i < out.size(); i++) index.emplace(out[i].key, i);
    g_items.swap(out);
    g_index.swap(index);
    g_cats.swap(cats);
    g_stats = st;
    g_ready = true;
    g_version++;
    g_progress = format("%d items", st.inScope);
    log::important("Catalog: %d items in scope (%d named: %d from Kerosene's list, %d from the game's catalogue) from %d "
                   "game items and %d Kerosene rows", st.inScope, st.named, st.namedKerosene, st.namedGame,
                   st.gameItems, st.metaItems);
    log::important("Catalog: left out: %d the game never hands out, %d with no shop, award or loot source; hidden paid "
                   "content: %d Ultimate Edition, %d pre-order%s",
                   st.outNeverHandedOut, st.outNoSource, st.hiddenUltimate, st.hiddenPreorder,
                   snap.paidOk ? "" : format(", %d award-locked (paid list unavailable)", st.hiddenAwardLocked).c_str());
    log::line("Catalog: paid items told apart by %s", st.paidSource.c_str());
    if (st.experimental) log::line("Catalog: %d gloves kept in as experimental (the game never hands one out)", st.experimental);
    log::line("Catalog: shop data (LeonidaPedia, game build 1.0.2.1): %zu items; %d brought into scope because a shop's "
              "stock list carries them", shopdata::count(), st.shopAdded);
    if (st.wearables) log::line("Catalog: %d mission-only pieces listed to wear (no wardrobe record: saved as an outfit)", st.wearables);
    g_gameNames.clear();
    for (const auto& n : names) g_gameNames[n.first] = n.second.name.empty() ? n.second.id : n.second.name;
    g_gameSnap = std::move(snap);
}

void catalogMain() {
    for (;;) {
        if (g_request) {
            g_request = false;
            g_building = true;
            build();
            g_building = false;
        }
        WAIT(200);
    }
}

}  // namespace

std::string Item::display() const {
    if (!name.empty()) return name;
    if (!id.empty()) return id;
    return format("Item %08X", key);
}

void start(HMODULE module) {
    if (!g_registered) {
        scriptRegisterAdditionalThread(module, catalogMain);
        g_registered = true;
    }
    g_request = true;
}

bool ready() { return g_ready; }
bool building() { return g_building || g_request; }
const std::string& progress() { return g_progress; }
const std::vector<Item>& items() { return g_items; }
const Item* find(uint32_t key) {
    const auto f = g_index.find(key);
    return f == g_index.end() ? nullptr : &g_items[f->second];
}
const std::vector<Category>& categories() { return g_cats; }
const Stats& stats() { return g_stats; }
uint32_t version() { return g_version; }

Facts facts(uint32_t key) {
    Facts f;
    for (const auto& m : kMetaItems) {
        if (m.item != key) continue;
        f.inMeta = true;
        f.metaFlags = m.flags;
        f.metaGender = m.gender;
        f.metaCategory = m.category < kMetaCatCount ? kMetaCats[m.category].name : "";
        f.name = metaName(m);
        break;
    }
    if (f.name.empty()) {
        if (const auto n = g_gameNames.find(key); n != g_gameNames.end()) f.name = n->second;
        else if (const Item* it = find(key)) f.name = it->display();
    }
    const auto& s = g_gameSnap;
    f.gameListsRead = s.itemsOk;
    if (const auto c = s.classOf.find(key); c != s.classOf.end()) {
        f.inItemTable = true;
        f.itemClass = c->second;
    }
    if (const auto a = s.awardsOf.find(key); a != s.awardsOf.end()) f.awards = int(a->second.size());
    if (const auto u = s.unlockFlags.find(key); u != s.unlockFlags.end()) f.unlockFlags = u->second;
    f.inMenu = find(key) != nullptr;
    return f;
}

int metaGender(uint32_t key) {
    static std::unordered_map<uint32_t, uint8_t> genders = [] {
        std::unordered_map<uint32_t, uint8_t> m;
        m.reserve(sizeof kMetaItems / sizeof kMetaItems[0]);
        for (const auto& it : kMetaItems) m.emplace(it.item, it.gender);
        return m;
    }();
    const auto f = genders.find(key);
    return f == genders.end() ? -1 : int(f->second);
}

int leadIndex() {
    const auto& s = game::sample();
    return s.lead == game::Lead::Jason ? 1 : s.lead == game::Lead::Lucia ? 2 : 0;
}

void markOwnershipStale() { g_stale[1] = g_stale[2] = true; }

bool ownershipNeedsRead(DWORD maxAgeMs) {
    const int lead = leadIndex();
    return lead && (!g_ownedRead[lead] || g_stale[lead] || (maxAgeMs && GetTickCount() - g_ownedAt[lead] > maxAgeMs));
}

void refreshOwnership() {
    const auto& s = game::sample();
    const int lead = leadIndex();
    if (!lead || s.loading || s.switching) return;
    perf::Timer t("ownership: wardrobeItems");
    const Ped me = PLAYER::PLAYER_PED_ID();
    // wardrobeItems costs 300-600 ms a call in game (2026-12-22), whether it counts or copies: one call into a buffer
    // big enough for the whole wardrobe, a second only if it wasn't.
    static std::vector<uint32_t> keys(8192);
    int got = wardrobeItems(me, keys.data(), int(keys.size()));
    if (got > int(keys.size())) {
        keys.resize(size_t(got) + 1024);
        got = wardrobeItems(me, keys.data(), int(keys.size()));
    }
    if (got < 0 || got > int(keys.size())) return;
    g_stale[lead] = false;
    std::unordered_set<uint32_t> now(keys.begin(), keys.begin() + got);
    if (!g_ownedRead[lead] || now != g_owned[lead]) {
        if (g_ownedRead[lead]) log::line("Ownership: %s now owns %zu items (was %zu)", lead == 1 ? "Jason" : "Lucia", now.size(), g_owned[lead].size());
        else log::line("Ownership: read %s's wardrobe: %zu items", lead == 1 ? "Jason" : "Lucia", now.size());
        g_owned[lead].swap(now);
        g_version++;
    }
    g_ownedRead[lead] = true;
    g_ownedAt[lead] = GetTickCount();
    // the file: rewritten when the list changed, else only its time (at most every 10 minutes)
    loadFiled();
    const uint64_t ft = nowFt();
    if (g_filed[lead] != g_owned[lead] || ft - g_filedAt[lead] > 10ull * 60 * 10000000ull) {
        g_filed[lead] = g_owned[lead];
        g_filedAt[lead] = ft;
        saveFiled(lead);
    }
}

bool ownershipRead(Fit lead) { return (lead == FitJason || lead == FitLucia) && g_ownedRead[lead]; }
bool owned(Fit lead, uint32_t key) { return ownershipRead(lead) && g_owned[lead].count(key) > 0; }
size_t ownedTotal(Fit lead) { return ownershipRead(lead) ? g_owned[lead].size() : 0; }
bool lastKnown(Fit lead) {
    if (ownershipRead(lead)) return true;
    if (lead != FitJason && lead != FitLucia) return false;
    loadFiled();
    return g_filedAt[lead] != 0;
}
bool lastKnownOwns(Fit lead, uint32_t key) {
    if (ownershipRead(lead)) return g_owned[lead].count(key) > 0;
    return lastKnown(lead) && g_filed[lead].count(key) > 0;
}
std::string lastKnownAge(Fit lead) {
    if (ownershipRead(lead)) return ownershipAge(lead);
    if (!lastKnown(lead)) return "never read";
    const uint64_t s = (nowFt() - g_filedAt[lead]) / 10000000ull;
    if (s < 120) return "now";
    if (s < 7200) return format("%llu min ago", (unsigned long long)(s / 60));
    if (s < 172800) return format("%llu h ago", (unsigned long long)(s / 3600));
    return format("%llu days ago", (unsigned long long)(s / 86400));
}
std::string ownershipAge(Fit lead) {
    if (!ownershipRead(lead)) return "not read yet";
    const DWORD s = (GetTickCount() - g_ownedAt[lead]) / 1000;
    if (s < 5) return "now";
    if (s < 120) return format("%us ago", s);
    return format("%u min ago", s / 60);
}

}  // namespace wu::catalog
