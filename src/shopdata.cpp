#include "shopdata.h"

#include <algorithm>

namespace wu::shopdata {
namespace {
struct ShopPlaceRow { uint16_t shop, path; uint8_t lists, of; };
struct ShopItemRow { uint32_t item, price; uint16_t first; uint8_t count; };
#include "data/shop_data.inc"

constexpr size_t kTextCount = sizeof kShopText / sizeof kShopText[0];
constexpr size_t kPlaceCount = sizeof kShopPlaces / sizeof kShopPlaces[0];
constexpr size_t kItemCount = sizeof kShopItems / sizeof kShopItems[0];

const ShopItemRow* row(uint32_t key) {
    static const bool sorted = std::is_sorted(std::begin(kShopItems), std::end(kShopItems),
                                              [](const ShopItemRow& a, const ShopItemRow& b) { return a.item < b.item; });
    if (sorted) {
        const auto it = std::lower_bound(std::begin(kShopItems), std::end(kShopItems), key,
                                         [](const ShopItemRow& r, uint32_t k) { return r.item < k; });
        return it != std::end(kShopItems) && it->item == key ? it : nullptr;
    }
    for (const auto& r : kShopItems) if (r.item == key) return &r;
    return nullptr;
}
const char* text(uint16_t i) { return i < kTextCount ? kShopText[i] : ""; }
}  // namespace

bool find(uint32_t key, Info& out) {
    out = Info();
    const ShopItemRow* r = row(key);
    if (!r) return false;
    out.price = r->price;
    for (size_t i = r->first; i < size_t(r->first) + r->count && i < kPlaceCount; i++) {
        const ShopPlaceRow& p = kShopPlaces[i];
        out.places.push_back({text(p.shop), text(p.path), p.lists, p.of});
    }
    // the shops whose stock lists carry it first
    std::stable_sort(out.places.begin(), out.places.end(), [](const Place& a, const Place& b) { return (a.lists > 0) > (b.lists > 0); });
    return true;
}

bool stocked(uint32_t key) {
    const ShopItemRow* r = row(key);
    if (!r) return false;
    for (size_t i = r->first; i < size_t(r->first) + r->count && i < kPlaceCount; i++)
        if (kShopPlaces[i].lists > 0) return true;
    return false;
}

size_t count() { return kItemCount; }

std::string where(const Info& info) {
    for (const Place& p : info.places) {
        if (p.lists <= 0) continue;
        std::string s = p.shop;
        if (*p.path) s += std::string(" > ") + p.path;
        return s;
    }
    return {};
}

}  // namespace wu::shopdata
