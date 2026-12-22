#include "entitlement.h"

#include "common.h"
#include "gamedata.h"
#include "log.h"

namespace wu::entitlement {
namespace {

Result g_ue, g_pre;

// The store id the runners' own source names for the Ultimate Edition Upgrade (crates/larp-hle/src/modules/xstore.rs).
constexpr const char* kUltimateUpgradeId = "9PN4LLBR8RCH";

bool listContains(const std::string& list, const char* id) {
    const std::string l = lower(list), want = lower(id);
    size_t start = 0;
    for (;;) {
        const size_t comma = l.find(',', start);
        std::string part = l.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        const size_t a = part.find_first_not_of(" \t"), b = part.find_last_not_of(" \t");
        if (a != std::string::npos && part.substr(a, b - a + 1) == want) return true;
        if (comma == std::string::npos) return false;
        start = comma + 1;
    }
}

Result judge(const char* what, const std::vector<uint32_t>& items, const gamedata::Snapshot& s) {
    Result r;
    if (!s.imageOk) { r.reason = "the game's lists can't be read: " + s.imageWhy; return r; }
    if (!s.awardsOk || !s.paidOk) { r.reason = "the game's paid-content awards couldn't be read"; return r; }
    if (!s.tableOk) { r.reason = "the game's unlock table couldn't be read"; return r; }
    // Control: ordinary items must read as unlocked, or the flag bit doesn't mean what the analysis says.
    int controlUnlocked = 0;
    for (const auto& f : s.unlockFlags) if (f.second & gamedata::kUfUnlocked) controlUnlocked++;
    if (controlUnlocked < 100) {
        r.reason = format("the unlock table doesn't look right (only %d items read as unlocked)", controlUnlocked);
        return r;
    }
    int inTable = 0, unlocked = 0;
    for (uint32_t k : items) {
        const auto f = s.unlockFlags.find(k);
        if (f == s.unlockFlags.end()) continue;
        inTable++;
        if (f->second & gamedata::kUfUnlocked) unlocked++;
    }
    if (!inTable) { r.reason = format("none of the %s items are in the game's unlock table", what); return r; }
    if (unlocked * 10 >= inTable * 9) {
        r.state = State::Owned;
        r.reason = format("the game reports %d of %d %s items unlocked", unlocked, inTable, what);
    } else if (unlocked == 0) {
        r.state = State::NotOwned;
        r.reason = format("the game reports all %d %s items locked (if you own it, the game may open them later in the story)",
                          inTable, what);
    } else {
        r.reason = format("the game reports %d of %d %s items unlocked, which is neither owned nor not owned", unlocked,
                          inTable, what);
    }
    return r;
}

void report(const char* name, const Result& r) {
    log::important("%s: %s -> %s", name, stateText(r.state),
                   r.included() ? "its items are included, tagged" : "treated as NOT OWNED: its items are hidden and not counted");
    log::important("%s: reason: %s", name, r.reason.c_str());
}

}  // namespace

const char* stateText(State s) {
    return s == State::Owned ? "OWNED" : s == State::NotOwned ? "NOT OWNED" : "UNKNOWN";
}

void logContext() {
    const std::string owned = narrow(envVar(L"LARP_OWNED"));
    if (owned.empty())
        log::line("Ultimate Edition: context: LARP_OWNED is not set, so the runner reports no add-on as owned");
    else
        log::line("Ultimate Edition: context: LARP_OWNED %s the Ultimate Edition Upgrade id %s (not used to decide)",
                  listContains(owned, kUltimateUpgradeId) ? "lists" : "does not list", kUltimateUpgradeId);
    log::line("Ultimate Edition: note: the result follows the game's unlock flags. Another mod that opens shop locks on "
              "paid items would make it wrong.");
}

void evaluate(const gamedata::Snapshot& s) {
    const Result ue = judge("Ultimate Edition", s.ultimateItems, s);
    const Result pre = judge("pre-order pack", s.preorderItems, s);
    const bool changed = ue.state != g_ue.state || pre.state != g_pre.state || ue.reason != g_ue.reason;
    g_ue = ue;
    g_pre = pre;
    if (changed) {
        report("Ultimate Edition", g_ue);
        report("Pre-order pack", g_pre);
    }
}

const Result& ultimateEdition() { return g_ue; }
const Result& preorder() { return g_pre; }

}  // namespace wu::entitlement
