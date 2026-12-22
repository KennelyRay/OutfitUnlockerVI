#include "unlock.h"

#include <cstdio>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "catalog.h"
#include "common.h"
#include "config.h"
#include "entitlement.h"
#include "game_state.h"
#include "gates.h"
#include "log.h"
#include "main.h"
#include "menu.h"
#include "natives.h"
#include "paths.h"
#include "preview.h"
#include "runner.h"
#include "shopdata.h"
#include "toast.h"

namespace wu::unlock {
namespace {

HMODULE g_module = nullptr;

// ---- the journal: what this mod unlocked, for the check at each start. Nothing is ever re-applied from it. ----------
struct Entry {
    uint64_t at = 0;  // FILETIME (UTC) of the grant
    int lead = 0;     // 1 Jason, 2 Lucia
    uint32_t item = 0;
    std::string state;  // "pending" (granted, no save seen yet), "saved", "lost" (not owned at a later start)
    uint32_t txn = 0;
    std::string name;
};
std::vector<Entry> g_journal;
bool g_checked[3] = {};  // the start-of-session check ran for this lead
uint64_t g_sessionStart = 0;  // FILETIME when the plugin loaded: older pending entries are settled by the start check

std::wstring journalPath() { return paths::dataFile(L"unlocks.txt"); }

void saveJournal() {
    FILE* f = nullptr;
    if (_wfopen_s(&f, journalPath().c_str(), L"w") || !f) { log::line("Unlock: couldn't write unlocks.txt"); return; }
    std::fprintf(f, "# VertixWardrobe: the items it unlocked, so each start can check the game still has them.\n"
                    "# Nothing is re-applied from this file. Deleting it changes nothing in the game.\n"
                    "# entry=<grant time, FILETIME> <lead 1 Jason, 2 Lucia> <item> <state> <transaction> <name>\n");
    for (const auto& e : g_journal)
        std::fprintf(f, "entry=%llu %d %08X %s %u %s\n", (unsigned long long)e.at, e.lead, e.item, e.state.c_str(), e.txn,
                     e.name.c_str());
    std::fclose(f);
}

void loadJournal() {
    FILE* f = nullptr;
    if (_wfopen_s(&f, journalPath().c_str(), L"r") || !f) return;
    char line[512];
    while (std::fgets(line, sizeof line, f)) {
        unsigned long long at = 0;
        int lead = 0;
        unsigned item = 0, txn = 0;
        char state[16] = {};
        int used = 0;
        if (sscanf_s(line, "entry=%llu %d %x %15s %u %n", &at, &lead, &item, state, unsigned(sizeof state), &txn, &used) >= 5) {
            Entry e;
            e.at = at;
            e.lead = lead;
            e.item = item;
            e.state = state;
            e.txn = txn;
            std::string rest = used > 0 ? std::string(line + used) : std::string();
            while (!rest.empty() && (rest.back() == '\n' || rest.back() == '\r')) rest.pop_back();
            e.name = rest;
            g_journal.push_back(e);
        }
    }
    std::fclose(f);
    log::line("Unlock: unlocks.txt lists %zu item%s unlocked by this mod", g_journal.size(), g_journal.size() == 1 ? "" : "s");
}

// ---- this session ---------------------------------------------------------------------------------------------------
std::unordered_map<uint32_t, Mark> g_marks;
std::unordered_map<uint32_t, std::string> g_cant;
const std::string kNone;
int g_doneThisSession = 0;

uint32_t g_reqItem = 0;
bool g_reqWear = false;
bool g_working = false;
uint32_t g_target = 0;
std::string g_step;

std::string g_message;
bool g_messageWarn = false;
int g_messageSeq = 0;
// One notification per unlock. A failure (say) is logged at once and shown when the unlock is over, after any
// refund, as a single "Not unlocked" card with the refund in it. A success shows nothing until the game has saved it;
// then it is held a moment so that several unlocks in a row show as one card ("5 items unlocked"). "Pending save" and
// "Save needed" are shown on the item's row and in the menu footer, not as cards.
struct Outcome {
    bool set = false;
    toast::Kind kind = toast::Kind::Error;
    std::string title, detail;
    std::string refund;  // "$23 given back", or that it couldn't be
    bool refundFailed = false;
};
Outcome g_outcome;  // the unlock running now (the fiber)

std::mutex g_okLock;
std::vector<std::string> g_okNames;  // saved, not shown yet
ULONGLONG g_okFirst = 0, g_okLast = 0;

void say(const char* title, std::string msg, toast::Kind kind) {
    const bool warn = kind == toast::Kind::Warn || kind == toast::Kind::Error;
    g_message = msg;
    g_messageWarn = warn;
    g_messageSeq++;
    log::line("Unlock: %s: %s", title, msg.c_str());
    g_outcome.set = true;
    g_outcome.kind = kind;
    g_outcome.title = title;
    g_outcome.detail = std::move(msg);
}

// the card for the unlock that just ended, if it failed
void showOutcome() {
    Outcome o = std::move(g_outcome);
    g_outcome = Outcome();
    if (!o.set && o.refund.empty()) return;
    std::string detail = o.set ? o.detail : std::string();
    if (!o.refund.empty()) detail += (detail.empty() ? "" : " (") + o.refund + (o.set ? ")" : "");
    while (!detail.empty() && detail.back() == '.') detail.pop_back();
    toast::push(o.refundFailed ? toast::Kind::Error : o.kind, o.set ? o.title : "Refund", detail);
}

void addSaved(const std::string& name) {
    std::lock_guard<std::mutex> l(g_okLock);
    const ULONGLONG now = GetTickCount64();
    if (g_okNames.empty()) g_okFirst = now;
    g_okLast = now;
    g_okNames.push_back(name);
}

const char* leadText(int lead) { return lead == 1 ? "Jason" : lead == 2 ? "Lucia" : "?"; }
int leadOf(const game::State& s) { return s.lead == game::Lead::Jason ? 1 : s.lead == game::Lead::Lucia ? 2 : 0; }
std::string itemName(uint32_t item) {
    if (const catalog::Item* it = catalog::find(item)) return it->display();
    return format("Item %08X", item);
}
uint64_t nowFt() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return uint64_t(ft.dwHighDateTime) << 32 | ft.dwLowDateTime;
}
uint64_t ftOf(const FILETIME& ft) { return uint64_t(ft.dwHighDateTime) << 32 | ft.dwLowDateTime; }

// Legit Unlock's price: the cash price of a store that stocks the item (shop data), 0 when no store sells it.
uint32_t legitPrice(uint32_t item) {
    shopdata::Info sd;
    if (!shopdata::find(item, sd) || !shopdata::stocked(item)) return 0;
    return sd.price;
}

int64_t walletSettled(int64_t expect) {
    int64_t now = moneyGet(VH_MONEY_WALLET);
    for (int i = 0; i < 20 && now != expect; i++) { WAIT(100); now = moneyGet(VH_MONEY_WALLET); }  // up to 2 s
    return now;
}

// Legit Unlock's payment: taken before the grant, given back by the destructor unless the unlock went through (keep()).
// Both ways are moneyAdd on the wallet, which the cash test checked in game (2026-12-22: $7,830 -> $7,828 -> $7,829).
struct Payment {
    uint32_t amount = 0;
    std::string name;
    bool kept = false;
    void keep() { kept = true; }
    ~Payment() {
        if (!amount || kept) return;
        const int64_t before = moneyGet(VH_MONEY_WALLET);
        const BOOL ok = moneyAdd(VH_MONEY_WALLET, int64_t(amount));
        const int64_t after = walletSettled(before + amount);
        log::important("Unlock: Legit Unlock refund of $%u for %s: moneyAdd returned %d; wallet $%lld -> $%lld", amount,
                       name.c_str(), ok, (long long)before, (long long)after);
        // shown in the unlock's one card (showOutcome)
        g_outcome.refund = ok ? format("$%u given back", amount) : format("the $%u paid couldn't be given back: see the log", amount);
        g_outcome.refundFailed = !ok;
    }
};

void cant(uint32_t item, const std::string& why) {
    g_marks[item] = Mark::Cant;
    g_cant[item] = why;
    say("Not unlocked", format("%s: %s.", itemName(item).c_str(), why.c_str()), toast::Kind::Error);
}

// ---- saves: where they are, the backup, and seeing a new one --------------------------------------------------------
// The runners keep each Xbox user's saves in <save folder>\<user id>\saves\...; a story save is a SARC* folder (SARC0015
// is the autosave), and each save writes a new version folder in it.
std::vector<std::wstring> saveTrees() {
    std::vector<std::wstring> out;
    for (const auto& d : runner::info().saveDirs) {
        if (!d.exists) continue;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((d.path + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            const std::wstring saves = d.path + L"\\" + fd.cFileName + L"\\saves";
            const DWORD a = GetFileAttributesW(saves.c_str());
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(saves);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return out;
}

void newestStory(const std::wstring& dir, bool inSarc, int depth, uint64_t& newest) {
    if (depth > 6) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.') continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            newestStory(dir + L"\\" + fd.cFileName, inSarc || _wcsnicmp(fd.cFileName, L"SARC", 4) == 0, depth + 1, newest);
        } else if (inSarc) {
            const uint64_t t = ftOf(fd.ftLastWriteTime);
            if (t > newest) newest = t;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

uint64_t newestStorySave() {
    uint64_t newest = 0;
    for (const auto& t : saveTrees()) newestStory(t, false, 0, newest);
    return newest;
}

bool copyTree(const std::wstring& from, const std::wstring& to, int& files) {
    CreateDirectoryW(to.c_str(), nullptr);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    do {
        if (fd.cFileName[0] == L'.') continue;
        const std::wstring a = from + L"\\" + fd.cFileName, b = to + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ok = copyTree(a, b, files) && ok;
        else if (CopyFileW(a.c_str(), b.c_str(), FALSE)) files++;
        else ok = false;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return ok;
}

std::wstring g_backup;  // this session's backup folder, "" until made

bool makeBackup(std::string& why) {
    if (!g_backup.empty()) return true;
    const auto trees = saveTrees();
    if (trees.empty()) {
        why = "no save folder was found to back up first (see the Runner: lines in the log)";
        return false;
    }
    SYSTEMTIME st;
    GetLocalTime(&st);
    const std::wstring root = paths::data() + L"\\backups";
    CreateDirectoryW(root.c_str(), nullptr);
    const std::wstring dest = root + L"\\" + widen(format("%04u%02u%02u-%02u%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour,
                                                         st.wMinute, st.wSecond));
    if (!CreateDirectoryW(dest.c_str(), nullptr)) {
        why = "the backup folder couldn't be made in " + narrow(root);
        return false;
    }
    int files = 0;
    std::string from;
    bool ok = true;
    for (size_t i = 0; i < trees.size(); i++) {
        // ...\<user id>\saves -> backup\<n>-<user id>\saves
        const std::wstring user = trees[i].substr(0, trees[i].size() - 6);
        const std::wstring userName = user.substr(user.find_last_of(L'\\') + 1);
        const std::wstring to = dest + L"\\" + std::to_wstring(i + 1) + L"-" + userName;
        CreateDirectoryW(to.c_str(), nullptr);
        ok = copyTree(trees[i], to + L"\\saves", files) && ok;
        from += narrow(trees[i]) + "\n";
    }
    FILE* f = nullptr;
    if (!_wfopen_s(&f, (dest + L"\\RESTORE.txt").c_str(), L"w") && f) {
        std::fprintf(f, "VertixWardrobe save backup, made before the first unlock of a game session.\n\n"
                        "Copied from:\n%s\nTo restore: close the game, then replace each folder above with the matching\n"
                        "<n>-<user id>\\saves folder here (rename or move the old one away first). See docs\\INSTALL.md.\n",
                     from.c_str());
        std::fclose(f);
    }
    if (!ok || files == 0) {
        why = format("the backup to %s copied %d files and failed on others", narrow(dest).c_str(), files);
        return false;
    }
    g_backup = dest;
    log::important("Unlock: saves backed up before the first change this session: %d files to %s", files, narrow(dest).c_str());
    return true;
}

// pending saves: granted at this time, waiting for a story save written after it
uint64_t g_saveDoneAt = 0;  // ViceHook's save_done event (the free-roam autosave)
void onSaveDone(const char*, const char*, void*) { g_saveDoneAt = nowFt(); }

void markSaved(const char* how) {
    int n = 0;
    std::string names;
    for (auto& e : g_journal) {
        if (e.state != "pending" || e.at < g_sessionStart) continue;
        e.state = "saved";
        g_marks[e.item] = Mark::Unlocked;
        names += std::string(names.empty() ? "" : ", ") + e.name;
        addSaved(e.name);
        n++;
    }
    if (!n) return;
    saveJournal();
    log::important("Unlock: %s %s now unlocked and kept in your save (%s)", names.c_str(), n == 1 ? "is" : "are", how);
}

// ---- the checks -------------------------------------------------------------------------------------------------------
std::vector<uint32_t> likesFor(const catalog::Item& it);
std::string noLikeReason(const catalog::Item& it) {
    const auto& cats = catalog::categories();
    const std::string cat = it.category < cats.size() ? cats[it.category].name : std::string("its category");
    return "no award of the game gives any free item of its category (" + cat + "), and an award copied from another "
           "category would put it in the wrong place in the wardrobe";
}

std::string checks(uint32_t item, int lead) {
    if (const std::string b = gates::blockReason(); !b.empty()) return b;
    if (getHookFeature("awardAdd") != 1) return "ViceHook can't make awards on this build (awardAdd)";
    if (getHookFeature("itemAwardGrant") != 1) return "ViceHook can't grant awards on this build (itemAwardGrant)";
    const catalog::Item* it = catalog::find(item);
    if (!it) return "the item isn't in the catalog any more (read it again in Settings)";
    if (!lead) return "the mod can't tell whether you're playing Jason or Lucia right now";
    if (it->wearOnly) return "outfit only: the game keeps no ownership record for it. Keep it on and save an outfit at a clothing store instead";
    if (it->fit == catalog::FitUnknown) return "the mod can't tell whether it fits Jason or Lucia";
    if ((it->fit == catalog::FitJason && lead != 1) || (it->fit == catalog::FitLucia && lead != 2))
        return format("it is for %s only: switch to %s to unlock it", leadText(int(it->fit)), leadText(int(it->fit)));
    if (it->paid == catalog::PaidUltimate && !entitlement::ultimateEdition().included())
        return "it is Ultimate Edition content, and the game doesn't report the edition as owned";
    if (it->paid == catalog::PaidPreorder && !entitlement::preorder().included())
        return "it is pre-order content, and the game doesn't report it as owned";
    if (catalog::ownershipRead(catalog::Fit(lead)) && catalog::owned(catalog::Fit(lead), item))
        return format("%s already owns it", leadText(lead));
    if (likesFor(*it).empty()) return "it can't be permanently unlocked: " + noLikeReason(*it);
    if (config::get().legitUnlock) {
        const uint32_t price = legitPrice(item);
        if (!price)
            return "Legit Unlock is on, and no store sells it (the shop data has no store price for it), so there is no price "
                   "to charge. Turn Legit Unlock off in Settings to unlock it free";
        const int64_t cash = moneyGet(VH_MONEY_WALLET);
        if (cash < 0) return "Legit Unlock is on, and the cash on hand can't be read right now (ViceHook.log says why)";
        if (cash < int64_t(price))
            return format("Legit Unlock is on: it costs $%u and %s has $%lld cash on hand", price, leadText(lead), (long long)cash);
    }
    return {};
}

// The items whose award the new award may copy, best first. ViceHook's awardAdd needs LIKE to be an item that one of
// the game's awards GIVES (in game, 2026-12-22: "no award of the game gives item 0x33CC5326" for a shop jacket the award
// table only lists for its shop flags). Kerosene's flag 2 ("award-given") marks exactly those. The copy places ITEM
// where LIKE goes in the wardrobe, so only LIKEs of ITEM's own category are used: the item itself when an award gives
// it, then free award-given items of the same category and fit, then of the same category. At most 6.
// Experimental (gloves, which no award gives): the player asked to try them with the award of a hand accessory, watches
// first, then bracelets. Where the gloves then show in the wardrobe is what the in-game test checks.
constexpr uint16_t kWatchesCategory = 23, kBraceletsCategory = 24;

std::vector<uint32_t> likesFor(const catalog::Item& it) {
    std::vector<uint32_t> out;
    auto given = [](const catalog::Item& o) { return (o.metaFlags & 2) != 0 && o.paid == catalog::PaidNone; };
    if (given(it)) out.push_back(it.key);
    std::vector<uint16_t> cats{it.category};
    if (it.experimental) cats = {kWatchesCategory, kBraceletsCategory};
    for (uint16_t cat : cats)
        for (int pass = 0; pass < 2 && out.size() < 6; pass++)
            for (const auto& o : catalog::items()) {
                if (out.size() >= 6) break;
                if (o.key == it.key || !given(o) || o.category != cat) continue;
                if ((pass == 0) != (o.fit == it.fit)) continue;
                out.push_back(o.key);
            }
    return out;
}

void waitMs(DWORD ms) {
    const DWORD until = GetTickCount() + ms;
    while (int(until - GetTickCount()) > 0) WAIT(0);
}

void doUnlock(uint32_t item, bool wear) {
    const std::string name = itemName(item);
    g_step = "checking";
    gates::recheckOnline();  // story mode only: checked again right before anything changes
    const auto& s = game::sample(true);
    if (const std::string busy = game::busyReason(s); !busy.empty()) { say("Can't unlock now", busy, toast::Kind::Warn); return; }
    const int lead = leadOf(s);
    if (const std::string why = checks(item, lead); !why.empty()) { say("Can't unlock", format("%s: %s.", name.c_str(), why.c_str()), toast::Kind::Warn); return; }
    const catalog::Item* it = catalog::find(item);

    // the outfit: "Unlock and wear" keeps the previewed piece on (after the unlock); "Unlock" puts the look back first,
    // so no save can keep a preview
    if (wear) {
        if (preview::previewing() != item) { say("Can't unlock", "Preview the item first, then choose Unlock and wear.", toast::Kind::Warn); return; }
    } else if (preview::active()) {
        g_step = "putting your outfit back";
        preview::restore("unlocking");
        const DWORD until = GetTickCount() + 20000;
        while (preview::active() && int(until - GetTickCount()) > 0) WAIT(0);
        if (preview::active() || !preview::lastRestoreOk()) {
            say("Unlock cancelled", "Your outfit didn't come back exactly after the preview (see the log).", toast::Kind::Warn);
            return;
        }
    }

    g_step = "backing up your saves";
    std::string why;
    if (!makeBackup(why)) { say("Unlock cancelled", format("%s. Nothing was changed.", why.c_str()), toast::Kind::Warn); return; }

    const std::vector<uint32_t> likes = likesFor(*it);
    if (likes.empty()) { cant(item, noLikeReason(*it)); return; }

    // Legit Unlock: pay the store price first, the way the game takes money; any failure below gives it back (~Payment)
    Payment pay;
    pay.name = name;
    if (config::get().legitUnlock) {
        const uint32_t price = legitPrice(item);
        g_step = "paying";
        const int64_t w0 = moneyGet(VH_MONEY_WALLET);
        if (!price || w0 < int64_t(price)) {
            say("Unlock cancelled", format("%s: %s. Nothing was changed.", name.c_str(),
                                           !price ? "no store price to charge" : "not enough cash on hand"), toast::Kind::Warn);
            return;
        }
        if (!moneyAdd(VH_MONEY_WALLET, -int64_t(price))) {
            say("Unlock cancelled", format("The game didn't take the $%u for %s (ViceHook.log says why). Nothing was changed.",
                                           price, name.c_str()), toast::Kind::Warn);
            return;
        }
        pay.amount = price;
        const int64_t w1 = walletSettled(w0 - price);
        log::important("Unlock: Legit Unlock: paid $%u for %s; wallet $%lld -> $%lld", price, name.c_str(), (long long)w0,
                       (long long)w1);
    }
    const uint32_t award = joaat(format("wardrobe_unlocker_%08x", item).c_str());
    g_step = "granting";
    if (!awardHas(award)) {
        bool made = false;
        for (const uint32_t like : likes) {
            if (awardAdd(award, item, like)) {
                log::line("Unlock: award %08X made for %s (%08X), copied from the award of %s (%08X)%s", award, name.c_str(),
                          item, itemName(like).c_str(), like, it->experimental ? " [EXPERIMENTAL: a glove with a watch's or bracelet's award; check where it shows in the wardrobe]" : "");
                made = true;
                break;
            }
            log::line("Unlock: awardAdd(%08X, %08X, like %08X) refused (ViceHook.log says why)", award, item, like);
        }
        if (!made) {
            cant(item, format("ViceHook couldn't make an award for it from %zu similar item%s the game gives (ViceHook.log "
                              "says why). Nothing was changed", likes.size(), likes.size() == 1 ? "" : "s"));
            return;
        }
    }
    const Ped me = PLAYER::PLAYER_PED_ID();
    const int before = itemCount(me, item);
    const uint32_t txn = itemAwardGrant(award);
    log::line("Unlock: itemAwardGrant(%08X) for %s on %s: transaction %u (itemCount before: %d)", award, name.c_str(),
              leadText(lead), txn, before);
    if (!txn) { cant(item, "the game refused the grant (ViceHook.log says why)"); return; }

    // read it back from the game: the item count first, then the wardrobe itself
    g_step = "reading it back";
    int count = itemCount(me, item);
    for (int i = 0; i < 60 && count < 1; i++) { WAIT(50); count = itemCount(me, item); }
    catalog::markOwnershipStale();
    catalog::refreshOwnership();
    const bool inWardrobe = catalog::ownershipRead(catalog::Fit(lead)) && catalog::owned(catalog::Fit(lead), item);
    log::line("Unlock: read back for %s: itemCount %d, in %s's wardrobe: %s", name.c_str(), count, leadText(lead), inWardrobe ? "yes" : "no");
    if (count < 1 || !inWardrobe) {
        cant(item, format("the game's grant went through (transaction %u) but the item isn't in %s's wardrobe (itemCount %d)",
                          txn, leadText(lead), count));
        return;
    }

    pay.keep();  // it is theirs now: the money stays paid
    Entry e;
    e.at = nowFt();
    e.lead = lead;
    e.item = item;
    e.state = "pending";
    e.txn = txn;
    e.name = name;
    g_journal.push_back(e);
    saveJournal();
    g_marks[item] = Mark::PendingSave;
    g_doneThisSession++;
    log::important("Unlock: %s is in %s's wardrobe (transaction %u); pending save", name.c_str(), leadText(lead), txn);

    bool worn = false;
    if (wear) worn = preview::commit(item);

    // the save: the game's own free-roam autosave (the native ViceHook's list marks verified-descriptive)
    g_step = "saving";
    for (int i = 0; i < 100 && autosaveRunning() == 1; i++) WAIT(50);
    waitMs(300);
    const BOOL asked = _UNNAMED::VI_START_FREE_ROAM_AUTOSAVE();
    log::line("Unlock: VI_START_FREE_ROAM_AUTOSAVE returned %d", asked);
    std::string msg = format("%s is in %s's wardrobe%s. ", name.c_str(), leadText(lead), wear ? (worn ? " and on" : " (it couldn't be kept on)") : "");
    if (pay.amount) msg += format("Paid $%u. ", pay.amount);
    msg += asked ? "Pending save: the game is autosaving now." : "Save needed: the game didn't start its autosave; save from the pause menu to keep it.";
    if (it && it->experimental) msg += " Experimental: check where it shows in the wardrobe, and that it stays after a restart.";
    // no card yet: the row says PENDING SAVE (or SAVE NEEDED, with the footer); the card comes once it is saved
    g_message = msg;
    g_messageWarn = !asked;
    g_messageSeq++;
    log::line("Unlock: %s", msg.c_str());
    if (!asked) g_marks[item] = Mark::SaveNeeded;
}

void fiberMain() {
    for (;;) {
        if (g_reqItem) {
            const uint32_t item = g_reqItem;
            const bool wear = g_reqWear;
            g_reqItem = 0;
            g_working = true;
            g_target = item;
            doUnlock(item, wear);
            showOutcome();
            g_working = false;
            g_target = 0;
            g_step.clear();
        }
        WAIT(0);
    }
}

}  // namespace

void init(HMODULE module) {
    g_module = module;
    g_sessionStart = nowFt();
    loadJournal();
    eventSubscribe(module, "save_done", onSaveDone, nullptr);
    scriptRegisterAdditionalThread(module, fiberMain);
}

void tick() {
    // a save after a pending unlock: the autosave's event, or a newer story save file (a pause-menu save too)
    static DWORD lastScan = 0;
    bool pending = false;
    uint64_t oldestPending = UINT64_MAX;
    for (const auto& e : g_journal)
        if (e.state == "pending" && e.at >= g_sessionStart) { pending = true; if (e.at < oldestPending) oldestPending = e.at; }
    if (pending && !g_working) {
        if (g_saveDoneAt > oldestPending) markSaved("the game's autosave");
        else if (GetTickCount() - lastScan > 2000) {
            lastScan = GetTickCount();
            if (newestStorySave() > oldestPending) markSaved("a new story save in the save folder");
        }
    }

    // an autosave that was asked for but never came (a mission, a cutscene, the game said no without saying so): after
    // 90 s the row says SAVE NEEDED instead of PENDING SAVE, and the menu footer asks for a save
    if (pending) {
        const uint64_t now = nowFt();
        for (const auto& e : g_journal) {
            if (e.state != "pending" || e.at < g_sessionStart) continue;
            auto m = g_marks.find(e.item);
            if (m == g_marks.end() || m->second != Mark::PendingSave || now - e.at < 90ull * 10000000ull) continue;
            m->second = Mark::SaveNeeded;
            log::important("Unlock: %s: no save 90 s after the unlock; save from the pause menu to keep it", e.name.c_str());
        }
    }

    // the success card: once nothing is unlocking or waiting for a save, 1.5 s after the last save (at most 20 s
    // after the first), so several unlocks in a row show as one card
    {
        std::lock_guard<std::mutex> l(g_okLock);
        const ULONGLONG now = GetTickCount64();
        const bool busy = working() || pendingSaves() > saveNeededCount();
        if (!g_okNames.empty() && ((!busy && now - g_okLast > 1500) || now - g_okFirst > 20000)) {
            if (g_okNames.size() == 1) toast::push(toast::Kind::Success, "Unlocked", g_okNames[0] + " is in your save");
            else toast::push(toast::Kind::Success, format("%zu items unlocked", g_okNames.size()), "all in your save");
            g_okNames.clear();
        }
    }

    // once per lead per session, when the game's wardrobe has been read: is everything this mod unlocked still owned?
    for (int lead = 1; lead <= 2; lead++) {
        if (g_checked[lead] || g_working || !catalog::ownershipRead(catalog::Fit(lead))) continue;
        g_checked[lead] = true;
        bool changed = false;
        for (auto& e : g_journal) {
            if (e.lead != lead) continue;
            const bool owned = catalog::owned(catalog::Fit(lead), e.item);
            if (g_marks.count(e.item)) continue;  // unlocked this session: reported as it happened
            if (owned) {
                log::important("Unlock check: %s (%s, %08X) is still in %s's wardrobe%s", e.name.c_str(), e.state.c_str(),
                               e.item, leadText(lead), e.state == "pending" ? ": it was saved after all" : "");
                if (e.state != "saved") { e.state = "saved"; changed = true; }
            } else if (e.state == "saved") {
                log::important("Unlock check: %s (%08X) was unlocked and saved, but %s's wardrobe no longer has it. "
                               "Please report this.", e.name.c_str(), e.item, leadText(lead));
                e.state = "lost";
                changed = true;
            } else if (e.state == "pending") {
                log::important("Unlock check: %s (%08X) isn't in %s's wardrobe: the game wasn't saved after it was unlocked",
                               e.name.c_str(), e.item, leadText(lead));
                e.state = "lost";
                changed = true;
            }
        }
        if (changed) saveJournal();
    }
}

std::string whyNot(uint32_t item) {
    const auto& s = game::sample();
    if (const std::string busy = game::busyReason(s); !busy.empty()) return "Can't unlock now: " + busy;
    const std::string why = checks(item, leadOf(s));
    if (!why.empty()) return "Can't unlock " + itemName(item) + ": " + why + ".";
    if (const auto f = g_marks.find(item); f != g_marks.end()) {
        if (f->second == Mark::Cant) return "Can't be permanently unlocked: " + g_cant[item];
        if (f->second == Mark::PendingSave) return itemName(item) + " is unlocked and waiting for a save.";
        if (f->second == Mark::SaveNeeded) return itemName(item) + " is unlocked: save the game from the pause menu to keep it.";
    }
    return {};
}

std::string request(uint32_t item, bool wear) {
    if (g_working || g_reqItem) return "Another unlock is still running.";
    if (std::string why = whyNot(item); !why.empty()) return why;
    g_reqItem = item;
    g_reqWear = wear;
    g_target = item;
    return {};
}

bool working() { return g_working || g_reqItem != 0; }
uint32_t target() { return g_target; }
Mark markOf(uint32_t item) {
    const auto f = g_marks.find(item);
    return f == g_marks.end() ? Mark::None : f->second;
}
const std::string& cantWhy(uint32_t item) {
    const auto f = g_cant.find(item);
    return f == g_cant.end() ? kNone : f->second;
}
std::string statusLine() {
    if (working()) return format("Unlocking %s: %s...", itemName(g_target).c_str(), g_step.empty() ? "starting" : g_step.c_str());
    return {};
}
const std::string& message(int* seq, bool* warn) {
    if (seq) *seq = g_messageSeq;
    if (warn) *warn = g_messageWarn;
    return g_message;
}
std::string readiness() {
    if (const std::string b = gates::blockReason(); !b.empty()) return b;
    if (getHookFeature("awardAdd") != 1) return "ViceHook can't make awards on this build";
    if (getHookFeature("itemAwardGrant") != 1) return "ViceHook can't grant awards on this build";
    if (config::get().legitUnlock) return "Ready (Legit Unlock: each unlock pays the store price from your cash)";
    return "Ready";
}
bool backupSaves(std::string& why) { return makeBackup(why); }
std::string backupText() {
    return g_backup.empty() ? std::string("made before the first unlock of this session") : narrow(g_backup);
}
int unlockedThisSession() { return g_doneThisSession; }
int pendingSaves() {
    int n = 0;
    for (const auto& e : g_journal) if (e.state == "pending" && e.at >= g_sessionStart) n++;
    return n;
}
int saveNeededCount() {
    int n = 0;
    for (const auto& m : g_marks) if (m.second == Mark::SaveNeeded) n++;
    return n;
}

}  // namespace wu::unlock
