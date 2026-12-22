// How an item is obtained in a normal playthrough, for the menu's item card: a few chips (STORE $20, LOOT, REWARD, ...)
// and a sentence or two. Built only from what the mod reads (the game's own unlock flags and awards), Kerosene's item
// list (shop, award-given and story flags) and LeonidaPedia's shop data (price, shop menu, stock lists). No data names
// the store behind a stock list or the mission, encounter or challenge behind an award, so the text says so.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "catalog.h"

namespace wu::obtain {

struct Chip {
    std::string text;
    uint32_t colour;
};

std::vector<Chip> chips(const catalog::Item& it);
std::string describe(const catalog::Item& it);

}  // namespace wu::obtain
