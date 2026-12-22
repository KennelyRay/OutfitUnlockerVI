// Where the game sells an item and for how much: LeonidaPedia's shop data, decoded from the game's own files of build
// 1.0.2.1 (story000: catalog_sp, the price table and the shop menus), compiled in by tools/gen-shop-data.ps1.
// No licence stated by LeonidaPedia: kept for this personal, undistributed mod only (THIRD-PARTY.md).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace wu::shopdata {

struct Place {
    const char* shop;  // the shop menu's title: "Clothing", "Electronics Shop", "Barber"... or "Unnamed shop"
    const char* path;  // the item's menu in that shop, "Graphic T-Shirts"; "" when the game doesn't name it
    int lists;         // how many of the shop's stock lists (shop instances) carry it
    int of;            // how many stock lists that shop menu has; which store each one is, the data doesn't say
};

struct Info {
    uint32_t price = 0;  // cash buy price in whole dollars, 0 when the game lists none
    std::vector<Place> places;
};

bool find(uint32_t key, Info& out);  // false when the data doesn't know the item
bool stocked(uint32_t key);          // some shop's stock list carries it
size_t count();                      // items in the data
std::string where(const Info& info); // "Clothing > Graphic T-Shirts" for the first stocked place, "" if none

}  // namespace wu::shopdata
