#include "browse.h"

#include <algorithm>
#include <cstdlib>
#include <unordered_map>

#include "catalog.h"
#include "common.h"
#include "config.h"
#include "entitlement.h"
#include "game_state.h"
#include "lists.h"
#include "preview.h"
#include "shopdata.h"
#include "style.h"
#include "toast.h"
#include "unlock.h"

namespace wu::browse {
namespace {

using catalog::Fit;
using catalog::Item;

// Show: which items. Locked hides what the character owns. Favourites and Recently previewed are the mod's own lists.
enum class Status { All, Locked, Unlocked, Favourites, Recent, Count };
const char* const kStatusNames[] = {"All", "Locked", "Unlocked", "Favourites", "Recently previewed"};
const char* const kCharNames[] = {"All", "Jason", "Lucia"};
enum class Sort { Game, Name, PriceLow, PriceHigh, LockedFirst, OwnedFirst, Count };
const char* const kSortNames[] = {"Game order", "Name A-Z", "Cheapest first", "Dearest first", "Locked first", "Owned first"};

std::string g_search;
int g_char = 0;        // 0 all, 1 Jason, 2 Lucia (same numbers as Fit)
int g_cat = -1;        // category index, -1 all
Status g_status = Status::All;
Sort g_sort = Sort::Game;

// the filtered result, rebuilt when anything it depends on changes
std::vector<int> g_result;
std::vector<int> g_presentCats;  // categories with at least one item for the character filter
std::vector<int> g_catTotal, g_catOwned;  // per category, for the character filter: items, and those owned
int g_allTotal = 0, g_allOwned = 0;
// Legit Unlock: what the locked items of the result cost in stores, and how many of them no store sells
uint64_t g_lockedCost = 0;
int g_lockedSold = 0, g_lockedUnsold = 0;
uint32_t g_builtVersion = 0;
std::string g_builtKey;
std::string g_pendingCat;  // a category remembered by name, chosen once the catalog has its categories
// the rows: each the items of the result shown as one row (an item's colours, when grouped), in the result's order
std::vector<std::vector<int>> g_rows;
std::vector<std::string> g_rowKeys;                  // a grouped row's key: category, fit and name ("" for one item)
std::unordered_map<std::string, uint32_t> g_picked;  // per grouped row: the colour shown (its item key)

// the store price, 0 when no store sells it (cached: shopdata::find builds a list of places each call)
uint32_t storePrice(uint32_t key) {
    static std::unordered_map<uint32_t, uint32_t> cache;
    const auto f = cache.find(key);
    if (f != cache.end()) return f->second;
    uint32_t p = 0;
    if (shopdata::Info sd; shopdata::find(key, sd) && sd.price && shopdata::stocked(key)) p = sd.price;
    cache.emplace(key, p);
    return p;
}

std::string dollars(uint64_t v) {  // 1234567 -> "1,234,567"
    std::string s = std::to_string(v);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(size_t(i), ",");
    return s;
}

// the search's words, and each word's other spelling ("grey" for "gray")
std::vector<std::string> g_words;
std::string g_wordsOf = "\x01";  // the search g_words was split from

void splitWords() {
    if (g_wordsOf == g_search) return;
    g_wordsOf = g_search;
    g_words.clear();
    const std::string s = lower(g_search);
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && s[i] == ' ') i++;
        size_t j = i;
        while (j < s.size() && s[j] != ' ') j++;
        if (j > i) g_words.push_back(s.substr(i, j - i));
        i = j;
    }
}
std::string otherSpelling(const std::string& w) {
    const size_t a = w.find("grey"), b = w.find("gray");
    if (a != std::string::npos) return std::string(w).replace(a, 4, "gray");
    if (b != std::string::npos) return std::string(w).replace(b, 4, "grey");
    return {};
}
bool hasWord(const std::string& hay, const std::string& w) {
    if (hay.find(w) != std::string::npos) return true;
    const std::string o = otherSpelling(w);
    return !o.empty() && hay.find(o) != std::string::npos;
}

bool fits(const Item& it, int lead) {
    if (lead == 0) return true;
    return it.fit == catalog::FitBoth || it.fit == catalog::FitUnknown || int(it.fit) == lead;
}

// Owned by this lead? 1 yes, 0 no, -1 not known (that lead's wardrobe hasn't been read this session)
int ownedBy(const Item& it, int lead) {
    const Fit f = Fit(lead);
    if (!catalog::ownershipRead(f)) return -1;
    return catalog::owned(f, it.key) ? 1 : 0;
}

// For the status filter and column: 1 unlocked, 0 locked, -1 unknown
// With the "All" character filter: unlocked when any lead it fits owns it, locked when every lead it fits whose
// wardrobe is known doesn't, unknown when none of them is known.
int statusOf(const Item& it) {
    if (g_char) return ownedBy(it, g_char);
    bool known = false;
    for (int lead = 1; lead <= 2; lead++) {
        if (!fits(it, lead)) continue;
        const int o = ownedBy(it, lead);
        if (o > 0) return 1;
        if (o == 0) known = true;
    }
    return known ? 0 : -1;
}

void rebuild() {
    const std::string key = g_search + "|" + std::to_string(g_char) + "|" + std::to_string(g_cat) + "|" +
                            std::to_string(int(g_status)) + "|" + std::to_string(int(g_sort)) + "|" +
                            std::to_string(lists::version()) + "|" + (config::get().groupColours ? "g" : "-");
    if (!g_pendingCat.empty()) {
        const auto& cats = catalog::categories();
        for (size_t c = 0; c < cats.size(); c++) if (cats[c].name == g_pendingCat) g_cat = int(c);
        g_pendingCat.clear();
        rebuild();
        return;
    }
    if (g_builtVersion == catalog::version() && key == g_builtKey) return;
    g_builtVersion = catalog::version();
    g_builtKey = key;
    g_result.clear();
    const auto& items = catalog::items();
    splitWords();
    const size_t nCats = catalog::categories().size();
    std::vector<bool> present(nCats, false);
    g_catTotal.assign(nCats, 0);
    g_catOwned.assign(nCats, 0);
    g_allTotal = g_allOwned = 0;
    std::vector<int8_t> status(items.size(), -1);  // statusOf, for the items that pass the character filter
    for (int i = 0; i < int(items.size()); i++) {
        const Item& it = items[size_t(i)];
        if (!fits(it, g_char)) continue;
        const int st = statusOf(it);
        status[size_t(i)] = int8_t(st);
        if (it.category < nCats) {
            present[it.category] = true;
            g_catTotal[it.category]++;
            if (st == 1) g_catOwned[it.category]++;
        }
        g_allTotal++;
        if (st == 1) g_allOwned++;
        if (g_cat >= 0 && it.category != g_cat) continue;
        bool all = true;
        for (const auto& w : g_words) if (!hasWord(it.search, w)) { all = false; break; }
        if (!all) continue;
        if (g_status == Status::Locked || g_status == Status::Unlocked) {
            if (st < 0 || (g_status == Status::Unlocked) != (st == 1)) continue;
        } else if (g_status == Status::Favourites) {
            if (!lists::favourite(it.key)) continue;
        } else if (g_status == Status::Recent) {
            if (lists::recentRank(it.key) < 0) continue;
        }
        g_result.push_back(i);
    }
    // the order: the game's (the catalog's), or as chosen; Recently previewed in "Game order" is newest first
    const auto stOf = [&](int i) { return status[size_t(i)]; };
    switch (g_sort) {
    case Sort::Game:
        if (g_status == Status::Recent)
            std::stable_sort(g_result.begin(), g_result.end(), [&](int a, int b) {
                return lists::recentRank(items[size_t(a)].key) < lists::recentRank(items[size_t(b)].key);
            });
        break;
    case Sort::Name: {
        std::vector<std::pair<std::string, int>> named;
        named.reserve(g_result.size());
        for (int i : g_result) named.emplace_back(lower(items[size_t(i)].display()), i);
        std::stable_sort(named.begin(), named.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t k = 0; k < named.size(); k++) g_result[k] = named[k].second;
        break;
    }
    case Sort::PriceLow:
    case Sort::PriceHigh: {  // items no store sells go last either way
        const bool low = g_sort == Sort::PriceLow;
        std::stable_sort(g_result.begin(), g_result.end(), [&](int a, int b) {
            const uint32_t pa = storePrice(items[size_t(a)].key), pb = storePrice(items[size_t(b)].key);
            if (!pa || !pb) return pa && !pb;
            return low ? pa < pb : pa > pb;
        });
        break;
    }
    case Sort::LockedFirst:
    case Sort::OwnedFirst: {  // then the ones whose wardrobe isn't read, then the rest
        const int first = g_sort == Sort::LockedFirst ? 0 : 1;
        const auto rank = [&](int i) { const int st = stOf(i); return st == first ? 0 : st < 0 ? 1 : 2; };
        std::stable_sort(g_result.begin(), g_result.end(), [&](int a, int b) { return rank(a) < rank(b); });
        break;
    }
    default: break;
    }
    // what the locked ones would cost with Legit Unlock
    g_lockedCost = 0;
    g_lockedSold = g_lockedUnsold = 0;
    for (int i : g_result) {
        if (stOf(i) != 0 || items[size_t(i)].wearOnly) continue;
        if (const uint32_t p = storePrice(items[size_t(i)].key)) { g_lockedCost += p; g_lockedSold++; }
        else g_lockedUnsold++;
    }
    // one row per item, or per item's colours: a name with a colour is grouped with the same name in the same category
    // for the same fit, at the place of its first colour in the order
    g_rows.clear();
    g_rowKeys.clear();
    {
        std::unordered_map<std::string, size_t> rowOf;
        const bool group = config::get().groupColours;
        for (int i : g_result) {
            const Item& it = items[size_t(i)];
            if (!group || it.groupName.empty()) { g_rows.push_back({i}); g_rowKeys.emplace_back(); continue; }
            const std::string gk = std::to_string(it.category) + "|" + std::to_string(int(it.fit)) + "|" + it.groupName;
            const auto f = rowOf.find(gk);
            if (f != rowOf.end()) { g_rows[f->second].push_back(i); continue; }
            rowOf.emplace(gk, g_rows.size());
            g_rows.push_back({i});
            g_rowKeys.push_back(gk);
        }
    }
    g_presentCats.clear();
    for (int c = 0; c < int(present.size()); c++) if (present[size_t(c)]) g_presentCats.push_back(c);
    if (g_cat >= 0 && std::find(g_presentCats.begin(), g_presentCats.end(), g_cat) == g_presentCats.end()) {
        g_cat = -1;  // the category has nothing for this character: back to all
        rebuild();
    }
}

std::string catName(int c) {
    const auto& cats = catalog::categories();
    return c >= 0 && c < int(cats.size()) ? cats[size_t(c)].name : "Other";
}

ui::Row choice(const char* label, std::string value, std::string help, std::function<void(int)> change) {
    ui::Row r;
    r.kind = ui::Row::Choice;
    r.label = label;
    r.value = std::move(value);
    r.help = std::move(help);
    r.change = std::move(change);
    return r;
}

ui::Row itemRow(const Item& it) {
    ui::Row r;
    r.kind = ui::Row::Item;
    r.item = it.key;
    r.label = it.display();
    const int st = statusOf(it);
    r.sub = catName(it.category);
    if (const uint32_t p = storePrice(it.key)) r.sub += format("   \xC2\xB7   $%u", p);
    r.fav = lists::favourite(it.key);
    // one character listed: does the other one own it (an item both can wear)? From the last time that wardrobe was read
    if (g_char && fits(it, 3 - g_char) && catalog::lastKnownOwns(Fit(3 - g_char), it.key))
        r.sub += g_char == 1 ? "   \xC2\xB7   Lucia owns it" : "   \xC2\xB7   Jason owns it";
    r.pill = st == 1 ? "OWNED" : st == 0 ? "LOCKED" : "NOT READ";
    r.pillColour = st == 1 ? style::kGood : st == 0 ? style::kInk2 : style::kInk3;
    if (!g_char && st >= 0 && it.fit != catalog::FitJason && it.fit != catalog::FitLucia) {
        // "All" and an item for both: say for whom
        const int j = ownedBy(it, 1), l = ownedBy(it, 2);
        if (j > 0 && l > 0) r.pill = "OWNED";
        else if (j > 0) r.pill = "JASON ONLY";
        else if (l > 0) r.pill = "LUCIA ONLY";
    }
    if (const unlock::Mark mk = unlock::markOf(it.key); mk == unlock::Mark::PendingSave) {  // owned in memory, not yet in a save
        r.pill = "PENDING SAVE";
        r.pillColour = style::kWarn;
    } else if (mk == unlock::Mark::SaveNeeded) {  // owned in memory, and no save came: the player has to save
        r.pill = "SAVE NEEDED";
        r.pillColour = style::kBad;
    }
    if (it.wearOnly) { r.pill = "OUTFIT ONLY"; r.pillColour = style::kInfo; }  // never owned: worn and saved as an outfit
    auto tag = [&r](const char* t, uint32_t c) { r.tag = t; r.tagColour = c; };
    if (unlock::target() == it.key) tag("UNLOCKING", style::kAccent);
    else if (preview::target() == it.key) tag(preview::working() ? "LOADING" : "PREVIEWING", style::kAccent);
    else if (unlock::markOf(it.key) == unlock::Mark::Cant) tag("CAN'T UNLOCK", style::kBad);
    else if (it.paid == catalog::PaidUltimate) tag("ULTIMATE", style::kViolet);
    else if (it.paid == catalog::PaidPreorder) tag("PRE-ORDER", style::kViolet);
    else if (it.experimental) tag("EXPERIMENTAL", style::kWarn);
    // the menu draws the item card (name, how to get it, status) from the item itself: no help text needed
    return r;
}

}  // namespace

void onMenuOpen() {
    // a character filter on one lead follows the lead played (the other's items can't be previewed); All stays All
    const auto& s = game::sample();
    const int lead = s.lead == game::Lead::Jason ? 1 : s.lead == game::Lead::Lucia ? 2 : 0;
    if (lead && g_char) g_char = lead;
}

void saveState(const std::wstring& ini) {
    const auto put = [&ini](const wchar_t* k, const std::string& v) {
        WritePrivateProfileStringW(L"browse", k, widen(v).c_str(), ini.c_str());
    };
    put(L"search", g_search);
    put(L"character", std::to_string(g_char));
    put(L"category", g_cat >= 0 ? catName(g_cat) : std::string());
    put(L"show", std::to_string(int(g_status)));
    put(L"sort", std::to_string(int(g_sort)));
}

void loadState(const std::wstring& ini) {
    const auto get = [&ini](const wchar_t* k) {
        wchar_t buf[256] = {};
        GetPrivateProfileStringW(L"browse", k, L"", buf, 256, ini.c_str());
        return narrow(buf);
    };
    const auto num = [&get](const wchar_t* k, int lo, int hi, int def) {
        const std::string v = get(k);
        if (v.empty()) return def;
        const int n = std::atoi(v.c_str());
        return n < lo || n > hi ? def : n;
    };
    g_search = get(L"search");
    if (g_search.size() > 60) g_search.clear();
    g_char = num(L"character", 0, 2, 0);
    g_pendingCat = get(L"category");
    g_status = Status(num(L"show", 0, int(Status::Count) - 1, 0));
    g_sort = Sort(num(L"sort", 0, int(Sort::Count) - 1, 0));
}

int headerRows() { return 5; }

int count() {
    if (!catalog::ready()) return headerRows();
    rebuild();
    return headerRows() + int(g_rows.size());
}

bool selectable(int i) { return i != 4 || catalog::ready(); }

int rowOfItem(uint32_t key) {
    if (!catalog::ready()) return -1;
    rebuild();
    const auto& items = catalog::items();
    for (size_t k = 0; k < g_rows.size(); k++)
        for (int i : g_rows[k])
            if (items[size_t(i)].key == key) {
                if (g_rows[k].size() > 1) g_picked[g_rowKeys[k]] = key;
                return headerRows() + int(k);
            }
    return -1;
}

const std::vector<std::string>& searchWords() {
    splitWords();
    return g_words;
}

std::vector<std::pair<size_t, size_t>> matches(const std::string& text, const std::vector<std::string>& words) {
    std::vector<std::pair<size_t, size_t>> out;
    const std::string low = lower(text);
    for (const auto& w : words) {
        for (const std::string& f : {w, otherSpelling(w)}) {
            if (f.empty()) continue;
            for (size_t at = low.find(f); at != std::string::npos; at = low.find(f, at + f.size())) out.emplace_back(at, f.size());
        }
    }
    // merged, left to right
    std::sort(out.begin(), out.end());
    std::vector<std::pair<size_t, size_t>> merged;
    for (const auto& m : out) {
        if (!merged.empty() && m.first <= merged.back().first + merged.back().second) {
            const size_t end = std::max(merged.back().first + merged.back().second, m.first + m.second);
            merged.back().second = end - merged.back().first;
        } else {
            merged.push_back(m);
        }
    }
    return merged;
}

void type(const std::string& utf8) {
    if (g_search.size() + utf8.size() <= 60) g_search += utf8;
}

bool backspace() {
    if (g_search.empty()) return false;
    // remove one whole UTF-8 character
    size_t n = g_search.size() - 1;
    while (n > 0 && (static_cast<unsigned char>(g_search[n]) & 0xC0) == 0x80) n--;
    g_search.resize(n);
    return true;
}

ui::Row row(int i) {
    if (i == 0) {
        ui::Row r;
        r.kind = ui::Row::Text;
        r.label = "Search";
        r.value = g_search.empty() ? "Search by name, id or key" : g_search;
        r.valueColour = g_search.empty() ? style::kInk3 : style::kInk;
        r.help = "Type to search by name, colour, item id or key: partial and case-insensitive, and several words in any order "
                 "(\"jacket tan\"). Matches are highlighted in the list. Backspace deletes.";
        return r;
    }
    if (i == 1)
        return choice("Character", kCharNames[g_char], "Whose items to list: Jason, Lucia or both. Starts on the lead you are playing.",
                      [](int d) { g_char = (g_char + d + 3) % 3; });
    if (i == 2) {
        if (catalog::ready()) rebuild();
        ui::Row r = choice("Category", g_cat < 0 ? "All" : catName(g_cat),
                      "Only categories with items for the chosen character are offered. The numbers: how many of them that "
                      "character owns, of how many (with All characters: owned by either).",
                      [](int d) {
                          if (g_presentCats.empty()) { g_cat = -1; return; }
                          // positions: -1 (All), then each present category
                          int pos = -1;
                          for (int k = 0; k < int(g_presentCats.size()); k++) if (g_presentCats[size_t(k)] == g_cat) pos = k;
                          const int n = int(g_presentCats.size()) + 1;
                          pos = ((pos + 1 + d) % n + n) % n - 1;
                          g_cat = pos < 0 ? -1 : g_presentCats[size_t(pos)];
                      });
        if (catalog::ready()) {
            const bool all = g_cat < 0 || size_t(g_cat) >= g_catTotal.size();
            r.sub = format("%d/%d", all ? g_allOwned : g_catOwned[size_t(g_cat)], all ? g_allTotal : g_catTotal[size_t(g_cat)]);
        }
        return r;
    }
    if (i == 3)
        return choice("Show", kStatusNames[int(g_status)],
                      "Locked: not in that character's wardrobe (owned items hidden). Unlocked: in it, as the game reports it; "
                      "items whose wardrobe hasn't been read this session are left out of both. Favourites: the items you "
                      "starred (Y, or Ctrl+D). Recently previewed: the last 20, newest first.",
                      [](int d) {
                          const int n = int(Status::Count);
                          g_status = Status((int(g_status) + d + n) % n);
                      });
    if (i == 4) {
        if (!catalog::ready()) return ui::info(catalog::progress(), "", "", false);
        std::string own;
        for (int lead = 1; lead <= 2; lead++) {
            if (g_char && g_char != lead) continue;
            own += std::string(own.empty() ? "" : ", ") + (lead == 1 ? "Jason " : "Lucia ") + catalog::ownershipAge(Fit(lead));
        }
        // the result's size (and, with Legit Unlock, what its locked items cost), and the sort order as the choice
        std::string label = format("%zu item%s", g_result.size(), g_result.size() == 1 ? "" : "s");
        std::string help = "The order of the list: Left/Right changes it. Wardrobe read: " + own + ".";
        if (config::get().legitUnlock && g_lockedSold) {
            label += format("   \xC2\xB7   $%s for %d locked", dollars(g_lockedCost).c_str(), g_lockedSold);
            help += format(" Legit Unlock: the %d locked item%s stores sell cost $%s in all", g_lockedSold,
                           g_lockedSold == 1 ? "" : "s", dollars(g_lockedCost).c_str());
            help += g_lockedUnsold ? format("; %d more no store sells (they can't be paid for, so Legit Unlock refuses them).",
                                            g_lockedUnsold)
                                   : ".";
        }
        ui::Row sortRow = choice("", kSortNames[int(g_sort)], help, [](int d) {
            const int n = int(Sort::Count);
            g_sort = Sort((int(g_sort) + d + n) % n);
        });
        sortRow.label = label;
        sortRow.sub = "Sort";
        return sortRow;
    }
    const int k = i - headerRows();
    if (!catalog::ready() || k < 0 || k >= int(g_rows.size())) return ui::info("");
    const auto& members = g_rows[size_t(k)];
    const auto& items = catalog::items();
    if (members.size() == 1) return itemRow(items[size_t(members[0])]);
    // an item's colours: the one picked (the first at first); Left/Right picks another, and moves a preview with it
    const std::string gk = g_rowKeys[size_t(k)];
    size_t at = 0;
    if (const auto p = g_picked.find(gk); p != g_picked.end())
        for (size_t m = 0; m < members.size(); m++) if (items[size_t(members[m])].key == p->second) at = m;
    ui::Row r = itemRow(items[size_t(members[at])]);
    r.sub = format("%zu/%zu colours", at + 1, members.size());
    if (const uint32_t p = storePrice(r.item)) r.sub += format("   \xC2\xB7   $%u", p);
    if (g_char && fits(items[size_t(members[at])], 3 - g_char) && catalog::lastKnownOwns(Fit(3 - g_char), r.item))
        r.sub += g_char == 1 ? "   \xC2\xB7   Lucia owns it" : "   \xC2\xB7   Jason owns it";
    r.colours = int(members.size());
    r.change = [gk, members, at](int d) {
        const auto& all = catalog::items();
        const size_t n = members.size();
        const size_t next = (at + n + size_t(d < 0 ? n - 1 : 1)) % n;
        const uint32_t was = all[size_t(members[at])].key, now = all[size_t(members[next])].key;
        g_picked[gk] = now;
        if (preview::target() == was) {  // previewing this row: the new colour goes on
            const std::string why = preview::request(now);
            if (why.empty()) lists::addRecent(now);
            else toast::push(toast::Kind::Warn, "Can't preview", why);
        }
    };
    return r;
}

}  // namespace wu::browse
