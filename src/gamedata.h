// Read-only views of three of the game's own lists in memory, as found by static analysis of build 1.0.2.1 for the Octane
// mod (github.com/Nihtmaere/Octane src/unlocks.cpp and Octane-Classic research/unlocks/NOTES.md, MIT, (c) 2026 Nihtmaere):
//   - the item catalog: every item's id and class (clothing, cosmetic, ...)
//   - the award catalog: each award and the items it hands out, with the unlock flags it switches on
//   - the unlock table: each lockable item's flag byte (unlocked, visible, purchasable, lootable)
// Nothing here writes to the game. Every read goes through ViceHook's memRead, which says FALSE instead of faulting, and
// nothing is trusted unless the game image is exactly the analysed build and every list passes its sanity checks.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace wu::gamedata {

constexpr uint32_t kClassClothing = 0xC2286F01u, kClassCosmetic = 0xB9B40A57u;
// unlock flag bits (Octane-Classic NOTES.md: UF_NEW 1, UF_UNLOCKED 2, UF_VISIBLE 4, UF_PURCHASABLE 8, UF_LOOTABLE 0x10)
constexpr uint8_t kUfNew = 1, kUfUnlocked = 2, kUfVisible = 4, kUfPurchasable = 8, kUfLootable = 0x10;

// Awards that belong to paid content. Never granted by this mod, whatever happens.
// Ultimate Edition: the stock of Stock 305, Electric Fang Tattoo and Sara's Unisex Salon.
constexpr uint32_t kUltimateAwards[] = {0x370622CBu, 0x001414A1u};
// Pre-order pack. EF8FEB56 is named only in Octane-Classic's notes, so it is optional.
constexpr uint32_t kPreorderAwards[] = {0x90EE1CD2u, 0x612037F0u};
constexpr uint32_t kPreorderAwardsOptional[] = {0xEF8FEB56u};
bool isPaidAward(uint32_t award);

struct AwardItem {
    uint32_t award;
    bool opens;  // one of its flag records for this item is switched on
};

struct Snapshot {
    bool imageOk = false;
    std::string imageWhy;  // why not

    bool itemsOk = false;
    std::unordered_map<uint32_t, uint32_t> classOf;  // clothing and cosmetic items only: id -> class

    bool awardsOk = false;
    int awardCount = 0;
    std::unordered_map<uint32_t, std::vector<AwardItem>> awardsOf;  // clothing/cosmetic item -> the awards that list it
    std::unordered_map<uint32_t, std::vector<uint32_t>> itemsOf;    // award -> its clothing/cosmetic items

    bool paidOk = false;  // every required paid award was found
    std::vector<uint32_t> ultimateItems, preorderItems;  // sorted

    bool tableOk = false;
    std::unordered_map<uint32_t, uint8_t> unlockFlags;  // clothing/cosmetic item -> flag byte
    std::string summary;
};

// Reads everything once. Script fiber only (it WAITs between chunks so frames keep flowing).
void read(Snapshot& out);
// Re-reads only the unlock table's flag bytes (they change with the save and with awards granted). Script fiber.
bool readUnlockFlags(Snapshot& s);

}  // namespace wu::gamedata
