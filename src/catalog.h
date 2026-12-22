// The wardrobe catalog: every clothing and cosmetic item the game has, built once per session (and again when the
// player asks) in a script fiber of its own, then kept in memory. Read only.
#pragma once
#include <windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace wu::catalog {

enum Fit : uint8_t { FitBoth = 0, FitJason = 1, FitLucia = 2, FitUnknown = 3 };
enum Paid : uint8_t { PaidNone = 0, PaidUltimate = 1, PaidPreorder = 2 };
enum Source : uint8_t { SrcShop = 1, SrcAward = 2, SrcLoot = 4 };

struct Item {
    uint32_t key = 0;
    std::string name;   // the game's text, in the language it shows now; "" when it has none
    std::string id;     // the game's item id, when catalogGet gives one
    std::string search; // lower-cased name + id + hex key, for the search box
    uint16_t category = 0;
    Fit fit = FitUnknown;
    Paid paid = PaidNone;
    uint8_t sources = 0;      // Source bits
    uint8_t metaFlags = 0;    // Kerosene's flags (1 award-locked, 2 award-given, 4 in no shop, 8 story outfit, 16 never unlocked)
    int16_t unlockFlags = -1; // the game's unlock flag byte, -1 when the table doesn't hold the item
    uint16_t awards = 0;      // how many game awards list it
    bool experimental = false;  // gloves: the game never hands one out; unlocked with a watch's award, to be proved in game
    bool wearOnly = false;      // a mission-only piece with no wardrobe record: worn and saved into an outfit, never unlocked
    std::string note;           // where it is worn (wear-only pieces)
    // The full 12-byte worn key, read from the game in an outfit capture (wear-only pieces): the preview uses it
    // instead of guessing the 8 bytes after the item, which put on a wrong-looking glove in 0.7.1.
    std::array<uint8_t, 12> knownKey{};
    bool hasKnownKey = false;
    // the name without its colour ("Canvas Chore Jacket" for "Canvas Chore Jacket (Tan)"); "" when the name has none.
    // Browse lists the colours of one item (same name, category and fit) as one row.
    std::string groupName;
    std::string display() const;  // the name, or the id, or the hex key
};

struct Category {
    std::string name;
    int group = 0;  // 0 clothes and accessories, 1 hair, face and body
};

struct Stats {
    int gameItems = 0, metaItems = 0, named = 0, namedKerosene = 0, namedGame = 0, inScope = 0;
    int outNeverHandedOut = 0, outNoSource = 0, hiddenUltimate = 0, hiddenPreorder = 0, hiddenAwardLocked = 0;
    int experimental = 0;  // gloves kept in, marked experimental
    int wearables = 0;     // mission-only pieces listed to wear
    int shopAdded = 0;     // in scope only because a shop stock list in the shop data carries them
    std::string paidSource;  // how paid items were told apart
};

void start(HMODULE module);  // begins (or repeats) the build in its own fiber
bool ready();
bool building();
const std::string& progress();
// Only the items the player may see: in scope (bought, loot or encounter) and not paid content they don't own.
const std::vector<Item>& items();
const Item* find(uint32_t key);  // an item in items(), or null
const std::vector<Category>& categories();
const Stats& stats();
uint32_t version();  // changes whenever items() or ownership changes
// Kerosene's gender column for any clothing key (not only those in scope): 0 fits both, 1 men (Jason), 2 women
// (Lucia), -1 not in the list. Available from load, before the catalog is built.
int metaGender(uint32_t key);

// Everything the mod knows about any key, in the menu or not (for the outfit capture). Script thread.
struct Facts {
    std::string name;          // Kerosene's, the game's catalogue's or the menu's; "" for none
    bool inMeta = false;       // in Kerosene's list
    uint8_t metaFlags = 0, metaGender = 0;
    std::string metaCategory;
    bool gameListsRead = false;  // the game's item table was read this session
    bool inItemTable = false;    // the game's item table has it as clothing or cosmetic
    uint32_t itemClass = 0;
    int awards = 0;              // game awards that list it
    int unlockFlags = -1;        // its unlock flag byte, -1 when the unlock table doesn't hold it
    bool inMenu = false;         // in this mod's menu
};
Facts facts(uint32_t key);

// Ownership as the game reports it: wardrobeItems() of the player's ped, for whichever lead is playing.
// The other lead's is the last one read this session (the game only answers for the active player).
// wardrobeItems costs 300-600 ms in game, so it is read when the menu opens and only when it may have changed (an
// event marked it stale, the lead changed, or it is old), never on a timer while the menu is open.
void refreshOwnership();     // script thread; one wardrobeItems call
void markOwnershipStale();   // a spawn, mission end, character switch or (stage 5) an unlock
// The active lead's wardrobe hasn't been read, is marked stale, or (MAXAGEMS above 0) was read longer ago than that.
bool ownershipNeedsRead(DWORD maxAgeMs = 0);
bool ownershipRead(Fit lead);
bool owned(Fit lead, uint32_t key);
std::string ownershipAge(Fit lead);  // "now", "3 min ago", "not read yet"
size_t ownedTotal(Fit lead);         // everything the game lists in that wardrobe, in scope or not

// The last wardrobe the mod saw for LEAD: this session's when it was read, else the one kept from an earlier session
// (owned-jason.txt / owned-lucia.txt). To show what the lead not being played owns; never used for an unlock check.
bool lastKnown(Fit lead);
bool lastKnownOwns(Fit lead, uint32_t key);
std::string lastKnownAge(Fit lead);  // "now", "20 min ago", "3 h ago", "2 days ago", "never read"

}  // namespace wu::catalog
