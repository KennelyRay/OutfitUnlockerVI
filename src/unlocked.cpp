#include "unlocked.h"

#include <algorithm>
#include <vector>

#include "catalog.h"
#include "common.h"
#include "game_state.h"
#include "preview.h"
#include "style.h"
#include "unlock.h"

namespace wu::unlocked {
namespace {

using catalog::Fit;
using catalog::Item;

int g_lead = 1;  // 1 Jason, 2 Lucia

struct CatCount {
    int category = 0;
    int group = 0;
    int owned = 0, total = 0;
    std::vector<int> ownedItems;  // indexes into catalog::items(), sorted by name
};
// one entry per lead, rebuilt when the catalog's version (items or ownership) changes
std::vector<CatCount> g_counts[3];
int g_ownedSum[3] = {}, g_totalSum[3] = {};
uint32_t g_builtVersion[3] = {};
bool g_built[3] = {};
std::vector<bool> g_open[3];  // expanded categories, by category index

// the rows as they stand: what each one is
struct Line {
    enum Kind { Char, Summary, Group, Cat, ItemRow, Note } kind;
    int a = 0;  // Group: group; Cat: index into g_counts; ItemRow: index into items()
};
std::vector<Line> g_lines;

const char* leadText(int lead) { return lead == 1 ? "Jason" : "Lucia"; }

bool fitsLead(const Item& it, int lead) { return it.fit == catalog::FitBoth || int(it.fit) == lead; }

void rebuildCounts(int lead) {
    const uint32_t v = catalog::version();
    if (g_built[lead] && g_builtVersion[lead] == v) return;
    g_built[lead] = true;
    g_builtVersion[lead] = v;
    const auto& cats = catalog::categories();
    std::vector<CatCount> byCat(cats.size());
    for (size_t c = 0; c < cats.size(); c++) {
        byCat[c].category = int(c);
        byCat[c].group = cats[c].group;
    }
    const auto& items = catalog::items();
    const bool read = catalog::ownershipRead(Fit(lead));
    for (size_t i = 0; i < items.size(); i++) {
        const Item& it = items[i];
        const bool own = read && catalog::owned(Fit(lead), it.key);
        // an item counts for a lead it fits; one of unknown fit counts only where it is owned
        if (!fitsLead(it, lead) && !own) continue;
        if (it.category >= byCat.size()) continue;
        CatCount& cc = byCat[it.category];
        cc.total++;
        if (own) {
            cc.owned++;
            cc.ownedItems.push_back(int(i));
        }
    }
    g_counts[lead].clear();
    g_ownedSum[lead] = g_totalSum[lead] = 0;
    for (auto& cc : byCat) {
        if (!cc.total) continue;
        std::sort(cc.ownedItems.begin(), cc.ownedItems.end(),
                  [&](int x, int y) { return items[size_t(x)].display() < items[size_t(y)].display(); });
        g_ownedSum[lead] += cc.owned;
        g_totalSum[lead] += cc.total;
        g_counts[lead].push_back(std::move(cc));
    }
    std::stable_sort(g_counts[lead].begin(), g_counts[lead].end(),
                     [](const CatCount& x, const CatCount& y) { return x.group < y.group; });
    if (g_open[lead].size() < cats.size()) g_open[lead].resize(cats.size(), false);
}

void rebuildLines() {
    g_lines.clear();
    g_lines.push_back({Line::Char});
    g_lines.push_back({Line::Summary});
    if (!catalog::ready() || !catalog::ownershipRead(Fit(g_lead))) {
        g_lines.push_back({Line::Note});
        return;
    }
    rebuildCounts(g_lead);
    int group = -1;
    const auto& counts = g_counts[g_lead];
    for (size_t c = 0; c < counts.size(); c++) {
        if (counts[c].group != group) {
            group = counts[c].group;
            g_lines.push_back({Line::Group, group});
        }
        g_lines.push_back({Line::Cat, int(c)});
        if (g_open[g_lead][size_t(counts[c].category)])
            for (int idx : counts[c].ownedItems) g_lines.push_back({Line::ItemRow, idx});
    }
}

}  // namespace

void onMenuOpen() {
    const auto& s = game::sample();
    if (s.lead == game::Lead::Jason) g_lead = 1;
    else if (s.lead == game::Lead::Lucia) g_lead = 2;
}

int count() {
    rebuildLines();
    return int(g_lines.size());
}

bool selectable(int i) {
    if (i < 0 || i >= int(g_lines.size())) return false;
    const auto k = g_lines[size_t(i)].kind;
    return k != Line::Group;
}

ui::Row row(int i) {
    ui::Row r;
    if (i < 0 || i >= int(g_lines.size())) return r;
    const Line& ln = g_lines[size_t(i)];
    const auto& cats = catalog::categories();
    switch (ln.kind) {
        case Line::Char: {
            r.kind = ui::Row::Choice;
            r.label = "Character";
            r.value = g_lead == 1 ? "Jason" : "Lucia";
            r.help = "Left/Right: Jason or Lucia. Each has a wardrobe of their own. The counts are read from the game's "
                     "wardrobe, so items bought, looted or earned in the story count too.";
            r.change = [](int) { g_lead = g_lead == 1 ? 2 : 1; };
            return r;
        }
        case Line::Summary: {
            r.label = "Owned";
            if (!catalog::ready()) {
                r.value = "reading the catalog...";
            } else if (!catalog::ownershipRead(Fit(g_lead))) {
                r.value = "not read yet";
                r.warn = true;
                r.help = format("The game answers for the character being played only. Play as %s and open this menu once "
                                "to read %s's wardrobe; it is kept for the rest of the session.", leadText(g_lead), leadText(g_lead));
            } else {
                rebuildCounts(g_lead);
                const int pct = g_totalSum[g_lead] ? g_ownedSum[g_lead] * 100 / g_totalSum[g_lead] : 0;
                r.value = format("%d / %d (%d%%)", g_ownedSum[g_lead], g_totalSum[g_lead], pct);
                r.valueColour = style::kGood;
                r.progress = g_totalSum[g_lead] ? float(g_ownedSum[g_lead]) / float(g_totalSum[g_lead]) : 0.f;
                const size_t all = catalog::ownedTotal(Fit(g_lead));
                const size_t outside = all > size_t(g_ownedSum[g_lead]) ? all - size_t(g_ownedSum[g_lead]) : 0;
                r.help = format("%s owns %d of the %d items in this list (read %s). The game's wardrobe holds %zu items in "
                                "all; %zu of them aren't in this list (story outfits, items the game never sells, paid "
                                "content not owned, or items of no known category).",
                                leadText(g_lead), g_ownedSum[g_lead], g_totalSum[g_lead],
                                catalog::ownershipAge(Fit(g_lead)).c_str(), all, outside);
            }
            return r;
        }
        case Line::Note: {
            r.label = !catalog::ready() ? "The catalog is still being read" : "Nothing to show yet";
            r.help = "Counts appear once the catalog is read and this character's wardrobe has been read in this session.";
            return r;
        }
        case Line::Group:
            return ui::heading(ln.a == 0 ? "Clothes and accessories" : "Hair, face and body");
        case Line::Cat: {
            const CatCount& cc = g_counts[g_lead][size_t(ln.a)];
            const bool open = g_open[g_lead][size_t(cc.category)];
            const std::string name = size_t(cc.category) < cats.size() ? cats[size_t(cc.category)].name : "Other";
            r.kind = ui::Row::Action;
            r.label = name;
            r.expand = open ? 2 : 1;
            r.progress = cc.total ? float(cc.owned) / float(cc.total) : 0.f;
            r.value = format("%d/%d", cc.owned, cc.total);
            r.valueColour = cc.owned == cc.total ? style::kGood : cc.owned ? style::kInk : style::kInk3;
            r.help = format("%s: %s owns %d of %d. Enter/A %s the owned items.", name.c_str(), leadText(g_lead), cc.owned,
                            cc.total, open ? "hides" : "lists");
            const int lead = g_lead, cat = cc.category;
            r.use = [lead, cat] { g_open[lead][size_t(cat)] = !g_open[lead][size_t(cat)]; };
            return r;
        }
        case Line::ItemRow: {
            const Item& it = catalog::items()[size_t(ln.a)];
            r.kind = ui::Row::Item;
            r.item = it.key;
            r.label = it.display();
            r.indent = true;
            const unlock::Mark mk = unlock::markOf(it.key);
            r.pill = mk == unlock::Mark::PendingSave ? "PENDING SAVE" : mk == unlock::Mark::SaveNeeded ? "SAVE NEEDED" : "OWNED";
            r.pillColour = mk == unlock::Mark::PendingSave ? style::kWarn : mk == unlock::Mark::SaveNeeded ? style::kBad : style::kGood;
            if (preview::target() == it.key) { r.tag = preview::working() ? "LOADING" : "PREVIEWING"; r.tagColour = style::kAccent; }
            else if (it.paid == catalog::PaidUltimate) { r.tag = "ULTIMATE"; r.tagColour = style::kViolet; }
            r.help = format("Owned by %s, in the game's own wardrobe. Enter/A previews it (when playing as %s).",
                            leadText(g_lead), leadText(g_lead));
            return r;
        }
    }
    return r;
}

}  // namespace wu::unlocked
