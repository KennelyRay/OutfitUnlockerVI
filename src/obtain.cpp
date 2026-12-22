#include "obtain.h"

#include "common.h"
#include "shopdata.h"
#include "style.h"

namespace wu::obtain {
namespace {
// What the shop data says about where it is sold, or "" when no shop's stock list carries it.
std::string shopText(const catalog::Item& it) {
    shopdata::Info sd;
    if (!shopdata::find(it.key, sd) || !shopdata::stocked(it.key)) return {};
    std::string s, also;
    bool firstDone = false;
    for (const shopdata::Place& p : sd.places) {
        if (p.lists <= 0) continue;
        const bool unnamed = std::string(p.shop) == "Unnamed shop";
        const std::string menu = *p.path ? format(" under \"%s\"", p.path) : std::string();
        if (firstDone) {
            also += format("%s%s%s", also.empty() ? " Also sold in " : ", ", unnamed ? "a shop the data doesn't name" : p.shop,
                           menu.c_str());
            continue;
        }
        firstDone = true;
        s = sd.price ? format("Store: $%u in the ", sd.price) : std::string("Store: sold in the ");
        s += unnamed ? std::string("menu of a shop the data doesn't name") : format("%s shop menu", p.shop);
        s += menu + ".";
        if (p.of > 0 && p.lists >= p.of)
            s += " Every store of this kind stocks it.";
        else if (p.lists == 1)
            s += format(" Only 1 of %d stock lists has it: one particular store, which the data doesn't name.", p.of);
        else
            s += format(" %d of %d stock lists have it (about one per store; the data doesn't name the stores).", p.lists, p.of);
    }
    if (!also.empty()) s += also + ".";
    return s;
}
}  // namespace

std::vector<Chip> chips(const catalog::Item& it) {
    std::vector<Chip> out;
    if (it.paid == catalog::PaidUltimate) out.push_back({"ULTIMATE EDITION", style::kViolet});
    if (it.paid == catalog::PaidPreorder) out.push_back({"PRE-ORDER", style::kViolet});
    if (it.sources & catalog::SrcShop) {
        shopdata::Info sd;
        if (shopdata::find(it.key, sd) && sd.price && shopdata::stocked(it.key)) out.push_back({format("STORE $%u", sd.price), style::kInfo});
        else out.push_back({"STORE", style::kInfo});
    }
    if (it.sources & catalog::SrcLoot) out.push_back({"LOOT", style::kWarn});
    if (it.sources & catalog::SrcAward) out.push_back({"REWARD", style::kGood});
    if (it.metaFlags & 8) out.push_back({"STORY", style::kAccent});
    if (it.experimental) out.push_back({"NOT HANDED OUT", style::kWarn});
    if (it.wearOnly) { out.push_back({"OUTFIT ONLY", style::kInfo}); out.push_back({"MISSION PIECE", style::kWarn}); }
    return out;
}

std::string describe(const catalog::Item& it) {
    std::string s;
    auto add = [&s](const std::string& part) { s += (s.empty() ? "" : " ") + part; };
    if (it.paid == catalog::PaidUltimate)
        add("Ultimate Edition content: the game hands it out through its Ultimate Edition award, which it reports you own.");
    else if (it.paid == catalog::PaidPreorder)
        add("Pre-order bonus: the game hands it out through its pre-order award, which it reports you own.");
    const bool shop = it.sources & catalog::SrcShop, loot = it.sources & catalog::SrcLoot,
               award = it.sources & catalog::SrcAward;
    const std::string where = shop ? shopText(it) : std::string();
    if (!where.empty()) add(where);
    else if (shop) add("Store: buy it at a clothing store (the game's data doesn't say which one).");
    if (loot) add("Loot: the game marks it lootable, so it can be picked up while looting in the world.");
    if (award) {
        add("Reward: a game award gives it, earned by finishing a mission, an encounter or a challenge; the game's data "
            "doesn't name which.");
        if (it.metaFlags & 1) add("It stays locked until that award is earned.");
    }
    if (it.metaFlags & 8) add("Story: part of an outfit the story gives this character.");
    if (it.experimental)
        s = "The game never puts gloves in the wardrobe: no store, award or loot hands these out (other gloves appear only "
            "on mission outfits). Experimental unlock: it borrows a watch's award, so it may be listed with the watches. "
            "Check where it shows and that it stays after a restart.";
    if (it.wearOnly)
        s = it.note + " Outfit only: the game keeps no ownership record for it, so it can't be unlocked. The game does "
            "keep it inside a saved outfit. To keep it: wear it from here (Enter twice, then Keep it on), then save an "
            "outfit at a clothing store. Untested: whether the game keeps it when this mod put it on (not the mission).";
    if (s.empty()) s = "The game's data gives no source for this item.";
    else if (!where.empty() && !it.experimental && !it.wearOnly) add("Shop data: LeonidaPedia.");
    return s;
}

}  // namespace wu::obtain
