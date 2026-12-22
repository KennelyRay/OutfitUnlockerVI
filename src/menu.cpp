#include "menu.h"

#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <cmath>

#include "browse.h"
#include "capture.h"
#include "catalog.h"
#include "common.h"
#include "config.h"
#include "entitlement.h"
#include "fitcam.h"
#include "game_state.h"
#include "icons.h"
#include "lists.h"
#include "looks.h"
#include "obtain.h"
#include "pictures.h"
#include "gates.h"
#include "log.h"
#include "main.h"
#include "paths.h"
#include "perf.h"
#include "preview.h"
#include "unlock.h"
#include "unlocked.h"
#include "probe.h"
#include "shopdata.h"
#include "runner.h"
#include "style.h"
#include "toast.h"
#include "ui.h"

namespace wu::menu {
namespace {

using ui::Row;

enum class Tab { Browse, Unlocked, Looks, Settings, Status, Count };
const char* const kTabNames[] = {"Browse", "Unlocked", "Looks", "Settings", "Status"};

enum class Act { None, Up, Down, Left, Right, Accept, Back, PageUp, PageDown, NextTab, PrevTab, Erase, Favourite, TurnLeft,
                 TurnRight };

HMODULE g_module = nullptr;
bool g_open = false;
int g_owner = 0;  // inputOwnerPush id
Tab g_tab = Tab::Browse;
int g_sel[int(Tab::Count)] = {};  // -1: the tab bar
int g_scroll[int(Tab::Count)] = {};
int g_helpStyle = -1;
std::vector<Act> g_queue;              // keyboard actions, drained by tick()
std::vector<std::string> g_typed;      // text typed, drained by tick()
DWORD g_catalogAt = 0;
std::atomic<bool> g_toggle{false};  // the menu key was pressed: tick() opens or closes (natives need the script thread)
int g_framesOpen = 0;
bool g_ownershipOnOpen = false;     // read the wardrobe once the menu has been drawn
int g_keyClaim = 0;  // inputClaim id of the menu key

// the answer to Enter on an item, a key change...: a toast (toast.cpp), shown whether the menu stays open or not
// A warning raised while the menu is open also shows in full in the menu's card for a few seconds: the toast is one
// line and cuts long reasons.
std::string g_cardNotice;
ULONGLONG g_cardNoticeUntil = 0;
void flash(const char* title, std::string msg, bool warn = false) {
    // "Can't unlock" + "Can't unlock Nightwear: ..." shows the title once
    if (msg.rfind(title, 0) == 0) {
        msg.erase(0, std::strlen(title));
        while (!msg.empty() && (msg[0] == ' ' || msg[0] == ':')) msg.erase(0, 1);
    }
    if (warn) {
        g_cardNotice = std::string(title) + ": " + msg;
        g_cardNoticeUntil = GetTickCount64() + 6000;
    }
    toast::push(warn ? toast::Kind::Warn : toast::Kind::Info, title, std::move(msg));
}

// mission-only pieces get "Keep it on / Cancel" instead of the unlock options
bool isWearOnly(uint32_t item) {
    const catalog::Item* it = catalog::find(item);
    return it && it->wearOnly;
}
// An outfit set ("Outfits & Uniforms": Nightwear, Bathrobe...) is an item that stands for several pieces, not a piece:
// the game's equip command takes pieces, so it can't be previewed (in game it waited 8 s per key and failed). It can
// still be unlocked through its award, so Enter/A goes straight to the options, without "Unlock and wear".
bool isOutfitSet(uint32_t item) {
    const catalog::Item* it = catalog::find(item);
    if (!it) return false;
    const auto& cats = catalog::categories();
    return it->category < cats.size() && cats[it->category].name == "Outfits & Uniforms";
}

// A hair, face or body look (Hairstyles, Tattoos, Makeup...: the categories of group 1). When the game can't unlock
// one, the options offer to set it on the character instead, the way a barber or tattoo parlour would put it on.
bool isLook(uint32_t item) {
    const catalog::Item* it = catalog::find(item);
    if (!it) return false;
    const auto& cats = catalog::categories();
    return it->category < cats.size() && cats[it->category].group == 1;
}
// What applying a look puts on, by its category: "haircut" for Hairstyles, "tattoo" for Tattoos... ("Apply haircut").
std::string lookNoun(uint32_t item) {
    const catalog::Item* it = catalog::find(item);
    const auto& cats = catalog::categories();
    const std::string cat = it && it->category < cats.size() ? cats[it->category].name : std::string();
    if (cat == "Hairstyles") return "haircut";
    if (cat == "Hair Color") return "hair colour";
    if (cat == "Facial Hair") return "facial hair";
    if (cat == "Facial Hair & Brow Color") return "colour";
    if (cat == "Eyebrows") return "eyebrows";
    if (cat == "Makeup") return "makeup";
    if (cat == "Nails") return "nails";
    if (cat == "Tattoos") return "tattoo";
    if (cat == "Piercings & Earrings") return "piercing";
    return "look";
}
// The playing lead's wardrobe, as last read from the game, has the item.
bool ownedNow(uint32_t item) {
    const game::Lead l = game::sample().lead;
    const catalog::Fit fit = l == game::Lead::Jason ? catalog::FitJason : l == game::Lead::Lucia ? catalog::FitLucia : catalog::FitUnknown;
    return fit != catalog::FitUnknown && catalog::ownershipRead(fit) && catalog::owned(fit, item);
}

// Wear: an owned item stays on. Set ("Apply haircut", "Apply tattoo"...): a look the game can't unlock stays on, still
// locked.
enum class Opt { Unlock, UnlockWear, KeepOn, Wear, Set, Cancel };
enum class Box { Unlock, WearOnly, Owned, Look };

// A small box of choices over the list (the Looks tab: wear, replace, delete, and the confirmations). Open while PICK is
// set; PICK gets the chosen option's index (Back is the last option, Cancel or No).
struct ChoiceBox {
    std::string kicker, title, sub, text, help;
    std::vector<std::pair<std::string, std::string>> opts;  // label, dim text on the right
    std::function<void(int)> pick;
    int sel = 0;
};
ChoiceBox g_box;
void openBox(ChoiceBox b) {
    b.sel = 0;
    g_box = std::move(b);
}

// the options box (open while g_actionItem is set): which options, chosen when it opens and fixed until it closes
uint32_t g_actionItem = 0;
int g_actionSel = 0;
Box g_actionBox = Box::Unlock;
std::string g_actionWhy;  // Box::Look: why the game can't unlock it

void openOptions(uint32_t item, Box box, std::string why = {}) {
    g_actionItem = item;
    g_actionSel = 0;
    g_actionBox = box;
    g_actionWhy = std::move(why);
}
std::vector<Opt> optionsFor(uint32_t item) {
    switch (g_actionBox) {
        case Box::WearOnly: return {Opt::KeepOn, Opt::Cancel};
        case Box::Owned: return {Opt::Wear, Opt::Cancel};
        case Box::Look: return {Opt::Set, Opt::Cancel};
        default: break;
    }
    if (isOutfitSet(item)) return {Opt::Unlock, Opt::Cancel};
    return {Opt::Unlock, Opt::UnlockWear, Opt::Cancel};
}

// Where the player was, kept in menu-state.ini between sessions: the tab, each tab's row, and on Browse the item
// selected (found again once the catalog is read: rows move when the list changes), with browse's filters
uint32_t g_restoreItem = 0;
std::wstring statePath() { return paths::dataFile(L"menu-state.ini"); }
uint32_t selectedItem();

void saveState() {
    const std::wstring ini = statePath();
    // by name, so a new tab doesn't move the remembered ones
    WritePrivateProfileStringW(L"menu", L"tab", widen(kTabNames[int(g_tab)]).c_str(), ini.c_str());
    for (int t = 0; t < int(Tab::Count); t++)
        WritePrivateProfileStringW(L"menu", (L"row_" + widen(kTabNames[t])).c_str(), std::to_wstring(g_sel[t]).c_str(), ini.c_str());
    const uint32_t item = g_tab == Tab::Browse ? selectedItem() : 0;
    const uint32_t keep = item ? item : g_restoreItem;  // closed before the catalog was read: keep the remembered one
    WritePrivateProfileStringW(L"menu", L"browse_item", keep ? widen(format("%08X", keep)).c_str() : L"", ini.c_str());
    browse::saveState(ini);
}

void loadState() {
    const std::wstring ini = statePath();
    // the tab by name (0.15.0); before that by number, in the order Browse, Unlocked, Settings, Status
    wchar_t tabName[32] = {};
    GetPrivateProfileStringW(L"menu", L"tab", L"", tabName, 32, ini.c_str());
    g_tab = Tab::Browse;
    static const Tab kOldOrder[] = {Tab::Browse, Tab::Unlocked, Tab::Settings, Tab::Status};
    if (tabName[0] >= L'0' && tabName[0] <= L'3' && !tabName[1]) g_tab = kOldOrder[tabName[0] - L'0'];
    for (int t = 0; t < int(Tab::Count); t++) if (narrow(tabName) == kTabNames[t]) g_tab = Tab(t);
    for (int t = 0; t < int(Tab::Count); t++) {
        const int row = int(GetPrivateProfileIntW(L"menu", (L"row_" + widen(kTabNames[t])).c_str(), 0, ini.c_str()));
        g_sel[t] = row >= -1 && row < 100000 ? row : 0;
    }
    wchar_t buf[32] = {};
    GetPrivateProfileStringW(L"menu", L"browse_item", L"", buf, 32, ini.c_str());
    g_restoreItem = uint32_t(std::wcstoul(buf, nullptr, 16));
    browse::loadState(ini);
    log::line("Menu: remembered: %s tab, Browse item %08X", kTabNames[int(g_tab)], g_restoreItem);
}

// "press the new menu key": the keyboard handler hands the key over to tick()
bool g_capturing = false;
std::atomic<int> g_captured{0};

// pad edge and repeat
WORD g_padPrev = 0;
bool g_comboHeld = false;
DWORD g_repeatAt = 0;
DWORD g_repeatSince = 0;
WORD g_repeatBtn = 0;

// How long between steps while Up/Down (or Left/Right) is held, by how long it has been held: Up/Down speed up the
// longer they are held (about 12 rows a second, then 25, then 50); Left/Right step slowly through choices, quicker
// when they turn the fitting-room view.
DWORD repeatGap(Act a, DWORD heldMs) {
    if (a == Act::Up || a == Act::Down) return heldMs < 700 ? 80 : heldMs < 1600 ? 40 : 20;
    if (a == Act::TurnLeft || a == Act::TurnRight) return 60;
    return fitcam::on() ? 60 : 180;
}

// layout, fractions of the window (x and widths of its width, the rest of its height)
constexpr float kX = 0.028f, kY = 0.060f, kW = 0.350f, kRadius = 0.012f;
constexpr float kHeadH = 0.082f, kTabH = 0.048f, kRowH = 0.0345f, kGap = 0.008f, kCardH = 0.128f, kFootH = 0.040f;
constexpr int kVisibleRows = 14;
constexpr float kBodyText = 0.0165f, kSmallText = 0.0132f, kSmall = 0.0118f;

// the last input came from a pad (the footer shows pad buttons) or the keyboard
std::atomic<bool> g_padLast{false};
bool g_padX = false;  // X held on the pad: hold to compare
int compareKey() { return config::get().menuKey == VK_DELETE ? VK_HOME : VK_DELETE; }

std::string shortPath(const std::wstring& w, size_t max = 52) {
    std::string s = narrow(w);
    if (s.size() <= max) return s;
    return s.substr(0, 14) + "..." + s.substr(s.size() - (max - 17));
}

// ---- the Looks tab's actions ------------------------------------------------------------------------------------------------
int playingLead() {
    const game::Lead l = game::sample().lead;
    return l == game::Lead::Jason ? 1 : l == game::Lead::Lucia ? 2 : 0;
}
const char* leadWord(int lead) { return lead == 1 ? "Jason" : lead == 2 ? "Lucia" : "?"; }

// The look at INDEX, if it is still the one the box was opened for (a delete may have moved the list).
const looks::Look* lookAt(size_t index, uint64_t at) {
    const auto& all = looks::all();
    return index < all.size() && all[index].at == at ? &all[index] : nullptr;
}

// What the player wears now, for saving as a look; empty, after saying why, when it can't be read now.
std::vector<preview::WornPiece> wornForLook(const char* fail) {
    if (!playingLead()) { flash(fail, "The mod can't tell whether you're playing Jason or Lucia right now.", true); return {}; }
    if (preview::active()) { flash(fail, "Put your outfit back first: Esc/B ends the preview.", true); return {}; }
    if (const std::string busy = game::busyReason(game::sample()); !busy.empty()) { flash(fail, busy, true); return {}; }
    auto pieces = preview::wornNow();
    if (pieces.empty()) flash(fail, "The game didn't list what you're wearing (ViceHook.log may say why).", true);
    return pieces;
}

void saveCurrentLook() {
    auto pieces = wornForLook("Can't save a look");
    if (pieces.empty()) return;
    looks::Look l;
    l.lead = playingLead();
    l.name = looks::nextName(l.lead);
    l.pieces = std::move(pieces);
    const std::string name = l.name;
    const size_t n = l.pieces.size();
    const bool ok = looks::add(std::move(l));
    toast::push(ok ? toast::Kind::Success : toast::Kind::Warn, "Look saved",
                format("%s: %zu pieces%s", name.c_str(), n, ok ? "" : " (looks.txt couldn't be written: kept until the game closes)"));
}

void wearLookAt(size_t index, uint64_t at) {
    const looks::Look* l = lookAt(index, at);
    if (!l) return;
    const char* fail = "Can't wear the look";
    if (const std::string b = gates::blockReason(); !b.empty()) { flash(fail, b, true); return; }
    if (const std::string busy = game::busyReason(game::sample()); !busy.empty()) { flash(fail, busy, true); return; }
    if (playingLead() != l->lead) { flash(fail, format("%s is %s's: play as %s to wear it.", l->name.c_str(), leadWord(l->lead), leadWord(l->lead)), true); return; }
    // the next save keeps the look: the saves are backed up first (once a session, as before an unlock)
    if (std::string why; !unlock::backupSaves(why)) { flash(fail, why + ". Nothing was changed.", true); return; }
    if (const std::string why = preview::wearLook(l->lead, l->pieces, l->name); !why.empty()) flash(fail, why, true);
}

void openLookBox(size_t index) {
    const auto& all = looks::all();
    if (index >= all.size()) return;
    const looks::Look& l = all[index];
    const uint64_t at = l.at;
    const std::string name = l.name;
    ChoiceBox b;
    b.kicker = "SAVED LOOK";
    b.title = name;
    b.sub = format("%s   \xC2\xB7   %zu pieces   \xC2\xB7   saved %s", leadWord(l.lead), l.pieces.size(), looks::when(l.at).c_str());
    b.text = "Only what this character owns goes on, with hair, makeup and tattoos; anything else is left out and named. "
             "Your saves are backed up first.";
    b.help = "Wear it puts the look on. Replace saves what you are wearing now under this name. Delete removes it from "
             "looks.txt. None of these touch the game's own Saved Outfits.";
    b.opts = {{"Wear it", "Put this look on"}, {"Replace it", "With what you wear now"}, {"Delete it", ""}, {"Cancel", ""}};
    b.pick = [index, at, name](int i) {
        if (i == 0) { wearLookAt(index, at); return; }
        if (i == 1 || i == 2) {  // never without asking
            ChoiceBox c;
            c.kicker = i == 1 ? "REPLACE LOOK" : "DELETE LOOK";
            c.title = name;
            c.text = i == 1 ? "Its pieces are replaced with what you are wearing now. This can't be undone."
                            : "It is removed from looks.txt. This can't be undone.";
            c.help = c.text;
            c.opts = {{i == 1 ? "Yes, replace it" : "Yes, delete it", ""}, {"No", ""}};
            const bool replace = i == 1;
            c.pick = [index, at, name, replace](int k) {
                if (k != 0 || !lookAt(index, at)) return;
                if (replace) {
                    auto pieces = wornForLook("Can't replace the look");
                    if (pieces.empty()) return;
                    const size_t n = pieces.size();
                    const bool ok = looks::replace(index, std::move(pieces));
                    toast::push(ok ? toast::Kind::Success : toast::Kind::Warn, "Look replaced", format("%s: %zu pieces", name.c_str(), n));
                } else {
                    const bool ok = looks::remove(index);
                    toast::push(ok ? toast::Kind::Info : toast::Kind::Warn, "Look deleted", name);
                }
            };
            openBox(std::move(c));
        }
    };
    openBox(std::move(b));
}

// ---- static pages -------------------------------------------------------------------------------------------------------
std::vector<Row> g_static;  // the rows of a static tab, rebuilt each frame

void buildStatic(Tab tab) {
    std::vector<Row>& rows = g_static;
    rows.clear();
    const std::string block = gates::blockReason();
    if (!block.empty()) rows.push_back(ui::info("Disabled", block, block, true));

    if (tab == Tab::Looks) {
        const int lead = playingLead();
        rows.push_back(ui::heading("Save"));
        Row save;
        save.kind = Row::Action;
        save.label = "Save what you're wearing";
        save.value = lead ? leadWord(lead) : "";
        save.help = "Saves the whole outfit on your character now as a new look (Look 1, Look 2...), in looks.txt in the "
                    "mod's folder. Nothing is written to the game's save or its Saved Outfits. Rename a look by editing "
                    "its name in looks.txt.";
        save.use = [] { saveCurrentLook(); };
        rows.push_back(save);
        const auto& all = looks::all();
        int mine = 0, theirs = 0;
        for (const auto& l : all) (l.lead == lead ? mine : theirs)++;
        Row head = ui::heading(lead ? format("%s's looks", leadWord(lead)) : std::string("Looks"));
        head.value = std::to_string(mine);
        rows.push_back(head);
        for (size_t i = 0; i < all.size(); i++) {
            if (all[i].lead != lead) continue;
            Row r;
            r.kind = Row::Action;
            r.label = all[i].name;
            r.value = format("%zu pieces   \xC2\xB7   %s", all[i].pieces.size(), looks::when(all[i].at).c_str());
            r.help = "Enter / A: wear it, replace it with what you're wearing, or delete it.";
            r.use = [i] { openLookBox(i); };
            rows.push_back(r);
        }
        if (!mine) rows.push_back(ui::info("No looks saved yet", "", "Put an outfit together, then choose Save what you're wearing."));
        if (theirs)
            rows.push_back(ui::info(format("%s has %d saved look%s", leadWord(3 - lead), theirs, theirs == 1 ? "" : "s"), "",
                                    "Each look is for the character who wore it: play as them to wear theirs."));
    } else if (tab == Tab::Unlocked) {
        // drawn by unlocked.cpp (pageCount/pageRow); nothing static here
    } else if (tab == Tab::Settings) {
        const Config& c = config::get();
        rows.push_back(ui::heading("Unlocking"));
        Row legit;
        legit.kind = Row::Toggle;
        legit.label = "Legit Unlock";
        legit.value = c.legitUnlock ? "On" : "Off";
        legit.help = "On: each unlock pays the item's store price (shop data) from the current character's cash, as if bought "
                     "in a store; if the unlock then fails, the money is given back. Items no store sells, and items you can't "
                     "afford, are refused. Off: unlocks are free.";
        legit.use = [] { config::setLegitUnlock(!config::get().legitUnlock); };
        legit.change = [](int) { config::setLegitUnlock(!config::get().legitUnlock); };
        rows.push_back(legit);
        Row cash;
        cash.kind = Row::Action;
        cash.label = "Cash test (-$1)";
        cash.value = probe::running() ? "running..." : "";
        cash.help = "Checks that the mod can charge a store price, before Legit Unlock uses it: takes $2 from the current "
                    "character's cash and gives $1 back, so you end $1 down. The result shows in a notification and the log.";
        cash.use = [] { probe::cashTest(g_module); };
        rows.push_back(cash);
        rows.push_back(ui::heading("Preview"));
        Row cam;
        cam.kind = Row::Toggle;
        cam.label = "Fitting-room camera";
        cam.value = c.fittingCamera ? "On" : "Off";
        cam.help = "On: while you preview an item, a camera in front of your character shows it on the right of the "
                   "screen, beside the menu. Left/Right (or the right stick) turn it, the mouse wheel or right stick zooms. "
                   "Off: the game's own camera, kept in third person.";
        cam.use = [] { config::setFittingCamera(!config::get().fittingCamera); fitcam::settingChanged(); };
        cam.change = [](int) { config::setFittingCamera(!config::get().fittingCamera); fitcam::settingChanged(); };
        rows.push_back(cam);
        Row turn;
        turn.kind = Row::Toggle;
        turn.label = "Auto-turn";
        turn.value = c.autoTurn ? "On" : "Off";
        turn.help = "On: the fitting-room camera turns slowly around your character while you preview, so you see the item "
                    "from every side. It stops for 3 seconds whenever you turn the view yourself.";
        turn.use = [] { config::setAutoTurn(!config::get().autoTurn); };
        turn.change = [](int) { config::setAutoTurn(!config::get().autoTurn); };
        rows.push_back(turn);
        rows.push_back(ui::heading("Browse"));
        Row group;
        group.kind = Row::Toggle;
        group.label = "Group colours";
        group.value = c.groupColours ? "On" : "Off";
        group.help = "On: the colours of one item are one row (\"2/5 colours\"); Left/Right picks the colour, and a preview "
                     "follows it. In the fitting-room view, Shift+Left/Right or the right stick turn it. Off: one row per colour.";
        group.use = [] { config::setGroupColours(!config::get().groupColours); };
        group.change = [](int) { config::setGroupColours(!config::get().groupColours); };
        rows.push_back(group);
        rows.push_back(ui::heading("Menu look"));
        Row msize;
        msize.kind = Row::Choice;
        msize.label = "Size";
        msize.value = std::to_string(c.menuSize) + "%";
        msize.help = "How big the menu and its item panel are drawn: 80% to 120%. Bigger sizes move up to stay on the screen.";
        msize.change = [](int d) { config::setMenuSize(config::get().menuSize + 10 * d); };
        rows.push_back(msize);
        Row side;
        side.kind = Row::Choice;
        side.label = "Side";
        side.value = c.menuRight ? "Right" : "Left";
        side.help = "Which side of the screen the menu is on. The item panel goes beside it, towards the middle, and the "
                    "fitting-room camera puts your character on the other side.";
        side.change = [](int) { config::setMenuRight(!config::get().menuRight); };
        rows.push_back(side);
        Row bg;
        bg.kind = Row::Choice;
        bg.label = "Background";
        bg.value = std::to_string(c.menuOpacity) + "%";
        bg.help = "How solid the menu's background is: 40% to 100%. Lower shows more of the game behind it; the text stays solid.";
        bg.change = [](int d) { config::setMenuOpacity(config::get().menuOpacity + 10 * d); };
        rows.push_back(bg);
        rows.push_back(ui::heading("Notifications"));
        auto sample = [] { toast::push(toast::Kind::Success, "Notification", "this is how they look"); };
        Row note;
        note.kind = Row::Toggle;
        note.label = "Notifications";
        note.value = c.notify ? "On" : "Off";
        note.help = "On: a small one-line card in a corner for each result (2 s; failures 4 s). Off: none; the item rows, the "
                    "menu footer and VertixWardrobe.log still say everything. [notify] in VertixWardrobe.ini also sets the "
                    "times (duration_ms, error_duration_ms).";
        note.use = [sample] { config::setNotify(!config::get().notify); sample(); };
        note.change = [sample](int) { config::setNotify(!config::get().notify); sample(); };
        rows.push_back(note);
        Row pos;
        pos.kind = Row::Choice;
        pos.label = "Position";
        static const char* const kPosText[] = {"Top right", "Top centre", "Bottom right", "Bottom centre"};
        pos.value = kPosText[c.notifyPos >= 0 && c.notifyPos < kNotifyPositions ? c.notifyPos : 0];
        pos.help = "Where the cards show. None goes on the left, where the menu is (and the game's minimap, bottom left).";
        pos.change = [sample](int d) { config::setNotifyPos(config::get().notifyPos + d); sample(); };
        pos.use = [sample] { config::setNotifyPos(config::get().notifyPos + 1); sample(); };
        rows.push_back(pos);
        Row size;
        size.kind = Row::Choice;
        size.label = "Size";
        size.value = format("%.0f%%", c.notifyScale * 100.f);
        size.help = "60% to 160%. 100% is a card 0.03 of the screen's height: 32 px at 1080p, 43 px at 1440p.";
        size.change = [sample](int d) { config::setNotifyScale(config::get().notifyScale + 0.1f * float(d)); sample(); };
        size.use = [sample] {
            const float s = config::get().notifyScale;
            config::setNotifyScale(s >= 1.55f ? 0.6f : s + 0.1f);
            sample();
        };
        rows.push_back(size);
        rows.push_back(ui::heading("Controls"));
        Row key;
        key.kind = Row::Action;
        key.label = "Menu key";
        key.value = g_capturing ? "press a key..." : c.menuKeyName;
        key.keys = g_capturing ? 0 : 1;
        key.help = "Enter/A, then press the new key (Esc cancels). It is saved to VertixWardrobe.ini. Refused: F4 "
                   "(ViceMenu), F5 to F10 (VODKA and Vodka-RDNA), Insert and ` (ViceHook), and keys the menu itself uses.";
        key.use = [] {
            g_capturing = true;
            g_captured = 0;
            flash("Menu key", "press the new key now (Esc cancels)");
        };
        rows.push_back(key);
        Row combo = ui::info("Controller", c.padComboName, "Hold these together to open or close the menu. Change [menu] "
                             "pad_combo in VertixWardrobe.ini (NONE turns it off).");
        combo.keys = c.padCombo.empty() ? 0 : 2;
        rows.push_back(combo);
        rows.push_back(ui::heading("Catalog"));
        Row rebuild;
        rebuild.kind = Row::Action;
        rebuild.label = "Read the catalog again";
        rebuild.value = catalog::building() ? "reading..." : "";
        rebuild.help = "Reads the game's item, award and unlock lists and the item names again, and checks the paid editions "
                       "again. Read only.";
        rebuild.use = [] { catalog::start(g_module); g_catalogAt = GetTickCount(); };
        rows.push_back(rebuild);
        rows.push_back(ui::heading("Diagnostics"));
        Row probeRow;
        probeRow.kind = Row::Action;
        probeRow.label = "Run read-only probe";
        probeRow.value = probe::running() ? "running..." : "";
        probeRow.help = "Writes what the game reports (character, money, wardrobe count, catalogues, save folder) to "
                        "VertixWardrobe.log. Changes nothing in the game.";
        probeRow.use = [] { probe::start(g_module); };
        rows.push_back(probeRow);
        Row cap;
        cap.kind = Row::Action;
        cap.label = "Capture current outfit";
        cap.value = capture::running() ? "capturing..." : "";
        cap.help = "Writes every piece your character wears now (item, slot, real key, owned or not, what the game's lists "
                   "say) to the log and to mods\\VertixWardrobe\\captures. Read only, so it works during a mission too. Use it "
                   "in the Mall Rats outfit, and again in your own clothes, for the gloves test.";
        cap.use = [] { capture::start(g_module); };
        rows.push_back(cap);
    } else if (tab == Tab::Status) {
        const auto& g = gates::get();
        const auto& r = runner::info();
        const auto& ue = entitlement::ultimateEdition();
        const auto& pre = entitlement::preorder();
        const auto& s = game::sample();
        const auto& st = catalog::stats();
        rows.push_back(ui::heading("Setup"));
        rows.push_back(ui::info("Game build", g.buildName.empty() ? "unknown" : g.buildName, "", !g.buildOk));
        rows.push_back(ui::info("ViceHook", versionText(g.hookVersion), g.hookBuild, !g.hookOk));
        rows.push_back(ui::info("Runner", r.name, r.evidence, r.kind == runner::Kind::Unknown));
        rows.push_back(ui::info("Mods folder", shortPath(paths::mods()), narrow(paths::mods())));
        rows.push_back(ui::info("Save folder", r.activeSaveDir.empty() ? "not found" : shortPath(r.activeSaveDir),
                                "Best guess from the runner's defaults. `vodka.exe config` prints the folder in use.",
                                r.activeSaveDir.empty()));
        rows.push_back(ui::info("Mode", g.online ? "ONLINE: disabled" : "Story mode", g.onlineEvidence, g.online));
        rows.push_back(ui::heading("Paid content (the game's own answer)"));
        rows.push_back(ui::info("Ultimate Edition", std::string(entitlement::stateText(ue.state)) + (ue.included() ? ": included" : ": hidden"),
                                ue.reason, !ue.included()));
        rows.push_back(ui::info("Pre-order pack", std::string(entitlement::stateText(pre.state)) + (pre.included() ? ": included" : ": hidden"),
                                pre.reason, !pre.included()));
        rows.push_back(ui::heading("Catalog"));
        rows.push_back(ui::info("Items", catalog::ready() ? format("%d (%d named)", st.inScope, st.named) : catalog::progress(),
                                format("Only items the game sells, gives through an award, or lets you loot. Left out: %d the game "
                                       "never hands out, %d with no source. Hidden: %d Ultimate Edition, %d pre-order, %d "
                                       "award-locked. Paid items told apart by %s.",
                                       st.outNeverHandedOut, st.outNoSource, st.hiddenUltimate, st.hiddenPreorder,
                                       st.hiddenAwardLocked, st.paidSource.c_str())));
        rows.push_back(ui::heading("Now"));
        rows.push_back(ui::info("Character", game::leadName(s.lead),
                                format("Told by %s. Perschar hash %s, player character hash %s; worn pieces that only fit "
                                       "Jason: %d, only Lucia: %d.", s.leadSource, hex32(s.characterHash).c_str(),
                                       hex32(s.playerCharHash).c_str(), s.wornMen, s.wornWomen),
                                s.lead != game::Lead::Jason && s.lead != game::Lead::Lucia));
        rows.push_back(ui::info("Cash", s.wallet < 0 ? "can't read" : format("$%lld", (long long)s.wallet)));
        const std::string busy = game::busyReason(s);
        rows.push_back(ui::info("Can change outfit", busy.empty() ? "Yes" : "No", busy, !busy.empty()));
        {
            const std::string ready = unlock::readiness();
            rows.push_back(ui::info("Unlocking", ready == "Ready" ? "Ready" : "Off", ready == "Ready"
                                    ? "Preview an item, then Enter/A again: Unlock, Unlock and wear, or Cancel. Each unlock is "
                                      "written by the game into the character's own wardrobe, read back, and saved."
                                    : ready, ready != "Ready"));
            rows.push_back(ui::info("Unlocked this session", format("%d", unlock::unlockedThisSession()),
                                    "Items this mod put in a wardrobe since the game started."));
            const int pend = unlock::pendingSaves();
            rows.push_back(ui::info("Pending save", format("%d", pend), pend ? "Unlocked items not in a save yet: they are kept "
                                    "once the game autosaves or you save from the pause menu. Quitting first loses them."
                                    : "Every unlock of this session is in a save.", pend > 0));
            rows.push_back(ui::info("Save backup", unlock::backupText().find('\\') == std::string::npos ? "Before 1st unlock" : "Made",
                                    "A copy of your saves made before the first unlock of each session: " +
                                    unlock::backupText() + ". docs\\INSTALL.md says how to restore it."));
        }
        rows.push_back(ui::info("Log", "VertixWardrobe.log", narrow(log::path())));
    }
}

// ---- the current page, whichever kind it is -------------------------------------------------------------------------------
bool listTab() { return g_tab == Tab::Browse || g_tab == Tab::Unlocked; }  // the tabs with item rows

int pageCount() {
    if (g_tab == Tab::Browse) {
        const int extra = gates::blockReason().empty() ? 0 : 1;
        return browse::count() + extra;
    }
    if (g_tab == Tab::Unlocked) return unlocked::count();
    buildStatic(g_tab);
    return int(g_static.size());
}
Row pageRow(int i) {
    if (g_tab == Tab::Browse) {
        const std::string block = gates::blockReason();
        if (!block.empty()) {
            if (i == 0) return ui::info("Disabled", block, block, true);
            i--;
        }
        return browse::row(i);
    }
    if (g_tab == Tab::Unlocked) return unlocked::row(i);
    return i >= 0 && i < int(g_static.size()) ? g_static[size_t(i)] : Row();
}
bool pageSelectable(int i) {
    if (g_tab == Tab::Browse) {
        const int extra = gates::blockReason().empty() ? 0 : 1;
        if (i < extra) return true;
        return browse::selectable(i - extra);
    }
    if (g_tab == Tab::Unlocked) return unlocked::selectable(i);
    return i >= 0 && i < int(g_static.size()) && g_static[size_t(i)].kind != Row::Heading;
}

// ---- open / close ---------------------------------------------------------------------------------------------------------
void openMenu() {
    if (g_open) return;
    g_open = true;
    g_owner = inputOwnerPush(g_module, "VertixWardrobe", VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV | VH_BLOCK_MOUSE);
    gates::recheckOnline();
    game::sample(true);
    // wardrobeItems costs 300-600 ms: read it when the menu opens only if it may have changed (never read, an event
    // marked it stale, or over 30 s old: the player may have bought something), and only after the menu is on screen
    g_framesOpen = 0;
    g_ownershipOnOpen = catalog::ownershipNeedsRead(30000);
    browse::onMenuOpen();
    unlocked::onMenuOpen();
    // the unlock flags (and so the paid-content answer) change when a save loads: read again if it's been a while
    if (gates::get().online == false && !catalog::building() && GetTickCount() - g_catalogAt > 120000) {
        catalog::start(g_module);
        g_catalogAt = GetTickCount();
    }
    log::line("Menu: opened%s", g_owner ? "" : " (input owner refused: blocking game input each frame instead)");
    perf::summary("while the menu was closed");
}

void closeMenu() {
    if (!g_open) return;
    g_open = false;
    if (g_owner) inputOwnerPop(g_owner);
    g_owner = 0;
    g_queue.clear();
    g_typed.clear();
    g_capturing = false;
    g_cardNoticeUntil = 0;
    g_actionItem = 0;
    g_box = ChoiceBox();
    preview::restore("menu closed");
    fitcam::stop("menu closed");
    saveState();
    log::line("Menu: closed");
    perf::summary("while the menu was open");
}

void switchTab(int dir) {
    const int n = int(Tab::Count);
    g_tab = Tab((int(g_tab) + dir + n) % n);
}

void move(int dir, int steps = 1) {
    const int n = pageCount();
    int& sel = g_sel[int(g_tab)];
    if (n <= 0) { sel = -1; return; }
    for (int s = 0; s < steps; s++) {
        int next = sel + dir;
        while (next >= 0 && next < n && !pageSelectable(next)) next += dir;
        if (next < 0) {  // up past the first row: the tab bar (a page jump stops at the first row instead)
            if (steps == 1) sel = -1;
            break;
        }
        if (next >= n) break;  // stays on the last row
        sel = next;
    }
}

uint32_t selectedItem() {
    const int sel = g_sel[int(g_tab)];
    if (sel < 0 || sel >= pageCount()) return 0;
    const Row r = pageRow(sel);
    return r.kind == Row::Item ? r.item : 0;
}

void apply(Act a) {
    if (a == Act::None) return;
    g_restoreItem = 0;  // the player has moved on: the remembered row no longer matters
    if (unlock::working()) {  // the unlock needs the item kept on screen (and on the body, for Unlock and wear)
        flash("Unlocking", "please wait a moment");
        return;
    }
    if (g_box.pick) {  // a choice box takes every key until it is closed
        const int n = int(g_box.opts.size());
        if (a == Act::Up) g_box.sel = (g_box.sel + n - 1) % n;
        else if (a == Act::Down) g_box.sel = (g_box.sel + 1) % n;
        else if (a == Act::Back) g_box = ChoiceBox();
        else if (a == Act::Accept) {
            const auto pick = g_box.pick;
            const int i = g_box.sel;
            g_box = ChoiceBox();
            pick(i);  // it may open the next box (a confirmation)
        }
        return;
    }
    if (g_actionItem) {  // the unlock options box takes every key until it is closed
        const std::vector<Opt> opts = optionsFor(g_actionItem);
        const int n = int(opts.size());
        if (a == Act::Up) g_actionSel = (g_actionSel + n - 1) % n;
        else if (a == Act::Down) g_actionSel = (g_actionSel + 1) % n;
        else if (a == Act::Back) g_actionItem = 0;
        else if (a == Act::Accept) {
            const uint32_t item = g_actionItem;
            g_actionItem = 0;
            const Opt chosen = opts[size_t(std::clamp(g_actionSel, 0, n - 1))];
            if (chosen == Opt::Cancel) return;
            if (chosen == Opt::KeepOn) {  // mission-only piece: it stays on, the player saves it as an outfit
                if (preview::commit(item, "kept on to save as an outfit")) {
                    fitcam::stop("kept on");
                    toast::push(toast::Kind::Success, "Kept on", "save an outfit at a clothing store to keep it");
                } else {
                    flash("Can't keep it on", "The preview changed meanwhile. Preview it again and retry.", true);
                }
                return;
            }
            if (chosen == Opt::Wear || chosen == Opt::Set) {
                const bool wear = chosen == Opt::Wear;
                const std::string noun = lookNoun(item);
                const std::string failText = wear ? "Can't wear it" : "Can't apply the " + noun;
                const char* fail = failText.c_str();
                // the same blocks as an unlock: online, a mission, a cutscene, a switch (the preview also undoes itself then)
                if (const std::string b = gates::blockReason(); !b.empty()) { flash(fail, b, true); return; }
                if (const std::string busy = game::busyReason(game::sample()); !busy.empty()) { flash(fail, busy, true); return; }
                // the next save keeps the look: the saves are backed up first (once a session, as before an unlock)
                if (std::string why; !unlock::backupSaves(why)) { flash(fail, why + ". Nothing was changed.", true); return; }
                const catalog::Item* it = catalog::find(item);
                const std::string name = it ? it->display() : format("Item %08X", item);
                if (!preview::commit(item, wear ? "worn: already in the wardrobe" : "applied: a look the game can't unlock")) {
                    flash(fail, "The preview changed meanwhile. Preview it again and retry.", true);
                    return;
                }
                fitcam::stop(wear ? "worn" : "applied");
                if (wear) {
                    log::line("Wear: %s (%08X) stays on; it is already in the wardrobe", name.c_str(), item);
                    toast::push(toast::Kind::Success, "Wearing", name);
                } else {
                    log::important("Apply: %s (%08X) stays on, not unlocked (the game can't unlock it: %s)", name.c_str(), item,
                                   g_actionWhy.c_str());
                    toast::push(toast::Kind::Success, "Applied " + noun, name + " (not unlocked)");
                }
                return;
            }
            const std::string why = unlock::request(item, chosen == Opt::UnlockWear);
            if (!why.empty()) flash("Can't unlock", why, true);
        }
        return;
    }
    if (a == Act::Back) {
        // Back steps out one level: the preview (and its camera), then the camera alone, then the menu
        if (preview::active()) { preview::restore("cancelled (Esc/B)"); fitcam::stop("cancelled (Esc/B)"); return; }
        if (fitcam::on()) { fitcam::stop("Esc/B"); return; }
        closeMenu();
        return;
    }
    if (a == Act::NextTab || a == Act::PrevTab) { switchTab(a == Act::NextTab ? 1 : -1); return; }
    int& sel = g_sel[int(g_tab)];
    if (a == Act::Erase) {
        if (g_tab == Tab::Browse) browse::backspace();
        return;
    }
    if (a == Act::Favourite) {  // Y / Ctrl+D on an item: star it or take the star off
        if (sel < 0 || sel >= pageCount()) return;
        const Row r = pageRow(sel);
        if (r.kind != Row::Item || !r.item) return;
        const catalog::Item* it = catalog::find(r.item);
        const std::string name = it ? it->display() : format("Item %08X", r.item);
        const bool on = lists::toggleFavourite(r.item);
        toast::push(toast::Kind::Info, on ? "Favourite" : "Not a favourite", name);
        return;
    }
    if (a == Act::Left || a == Act::Right) {
        const int dir = a == Act::Right ? 1 : -1;
        if (sel >= 0 && sel < pageCount()) {
            Row r = pageRow(sel);
            if ((r.kind == Row::Choice || r.kind == Row::Toggle) && r.change) { r.change(dir); return; }
            // an item's colours: Left/Right picks one (the view turns with Shift+Left/Right or the right stick)
            if (r.kind == Row::Item && r.change) { r.change(dir); return; }
            // in the fitting-room view, Left/Right on an item turn the view (Tab still switches tabs)
            if (r.kind == Row::Item && fitcam::on()) { fitcam::orbit(dir > 0 ? 12.f : -12.f); return; }
        }
        switchTab(dir);
        return;
    }
    if (a == Act::TurnLeft || a == Act::TurnRight) {
        if (fitcam::on()) fitcam::orbit(a == Act::TurnRight ? 12.f : -12.f);
        return;
    }
    if (a == Act::Up) { move(-1); return; }
    if (a == Act::Down) {
        if (sel < 0) { sel = -1; move(1); return; }
        move(1);
        return;
    }
    if (a == Act::PageUp || a == Act::PageDown) {
        if (sel < 0) sel = 0;
        move(a == Act::PageDown ? 1 : -1, kVisibleRows - 1);
        return;
    }
    if (a == Act::Accept) {
        if (sel < 0) { switchTab(1); return; }
        Row r = pageRow(sel);
        if (r.use) r.use();
        else if (r.kind == Row::Item && r.item) {
            if (isOutfitSet(r.item)) {  // no preview for a set: straight to the options
                if (ownedNow(r.item)) {
                    flash("Already yours", "An outfit set can't be put on from here: wear it from the game's wardrobe.");
                    return;
                }
                const std::string why = unlock::whyNot(r.item);
                if (!why.empty()) { flash("Can't unlock", why, true); return; }
                openOptions(r.item, Box::Unlock);
                return;
            }
            if (preview::target() == r.item) {  // already on: Enter/A again offers the options
                if (preview::previewing() != r.item) return;  // still loading
                if (isWearOnly(r.item)) { openOptions(r.item, Box::WearOnly); return; }
                if (ownedNow(r.item)) { openOptions(r.item, Box::Owned); return; }
                const std::string why = unlock::whyNot(r.item);
                if (why.empty()) { openOptions(r.item, Box::Unlock); return; }
                // a hair, face or body look the game can't unlock: offer to set it instead, unless nothing may change
                // now (online, a mission, a cutscene...), which says so the same way as before
                const bool blocked = !gates::blockReason().empty() || !game::busyReason(game::sample()).empty();
                if (isLook(r.item) && !blocked) {
                    log::line("Apply: %08X can't be unlocked (%s); offering to apply it", r.item, why.c_str());
                    // "Can't unlock Buzz Cut: it can't be...": the help line says "Why it can't be unlocked:" already
                    std::string reason = why;
                    const std::string perm = "Can't be permanently unlocked: ";
                    if (reason.rfind(perm, 0) == 0) reason.erase(0, perm.size());
                    else if (reason.rfind("Can't unlock ", 0) == 0) {
                        if (const size_t c = reason.find(": "); c != std::string::npos) reason.erase(0, c + 2);
                    }
                    if (!reason.empty()) reason[0] = char(std::toupper(static_cast<unsigned char>(reason[0])));
                    openOptions(r.item, Box::Look, reason);
                    return;
                }
                flash("Can't unlock", why, true);
                return;
            }
            const std::string why = preview::request(r.item);
            if (why.empty()) lists::addRecent(r.item);
            if (!why.empty()) {
                flash("Can't preview", why, true);
                log::line("Preview: refused for %08X: %s", r.item, why.c_str());
            }
        }
    }
}

// ---- pad --------------------------------------------------------------------------------------------------------------------
void pollPad() {
    VhPad pad{};
    const bool have = getPadState(&pad) != FALSE;
    const WORD b = have ? pad.buttons : 0;
    g_padX = (b & PAD_X) != 0;
    const Config& c = config::get();

    bool comboNow = !c.padCombo.empty();
    for (uint16_t bit : c.padCombo) comboNow = comboNow && (b & bit);
    if (comboNow && !g_comboHeld) {
        g_comboHeld = true;
        g_padPrev = b;
        if (g_open) closeMenu(); else openMenu();
        return;
    }
    if (!comboNow) g_comboHeld = false;
    if (!g_open || g_comboHeld) { g_padPrev = b; return; }

    const WORD pressed = WORD(b & ~g_padPrev);
    if (pressed) g_padLast = true;
    const DWORD now = GetTickCount();
    auto act = [](WORD bit) -> Act {
        switch (bit) {
            case PAD_DPAD_UP: return Act::Up;
            case PAD_DPAD_DOWN: return Act::Down;
            case PAD_DPAD_LEFT: return Act::Left;
            case PAD_DPAD_RIGHT: return Act::Right;
            case PAD_A: return Act::Accept;
            case PAD_B: return Act::Back;
            case PAD_Y: return Act::Favourite;
            default: return Act::None;
        }
    };
    for (WORD bit : {PAD_DPAD_UP, PAD_DPAD_DOWN, PAD_DPAD_LEFT, PAD_DPAD_RIGHT, PAD_A, PAD_B, PAD_Y}) {
        if (pressed & bit) {
            apply(act(bit));
            if (!g_open) { g_padPrev = b; return; }
            if (bit & (PAD_DPAD_UP | PAD_DPAD_DOWN | PAD_DPAD_LEFT | PAD_DPAD_RIGHT)) {
                g_repeatBtn = bit;
                g_repeatSince = now;
                g_repeatAt = now + 300;
            }
        }
    }
    if (g_repeatBtn && (b & g_repeatBtn)) {
        for (int i = 0; i < 3 && int(now - g_repeatAt) >= 0; i++) {
            apply(act(g_repeatBtn));
            if (!g_open) { g_padPrev = b; return; }
            g_repeatAt += repeatGap(act(g_repeatBtn), now - g_repeatSince);
        }
        if (int(now - g_repeatAt) > 0) g_repeatAt = now;
    } else if (g_repeatBtn && !(b & g_repeatBtn)) {
        g_repeatBtn = 0;
    }
    g_padPrev = b;
}

// ---- drawing ----------------------------------------------------------------------------------------------------------------
using namespace style;

float g_hlY = -1.f;   // the selection highlight's drawn y, eased towards the selected row
float g_tabX = -1.f;  // the active tab pill's drawn x
ULONGLONG g_drawAt = 0;
float g_dt = 0.f;

float approach(float& v, float target, float rate, float snapAt) {
    if (v < 0.f || std::fabs(target - v) > snapAt) v = target;
    else v += (target - v) * (1.f - std::exp(-g_dt * rate));
    return v;
}
float textTop(float cy, float size) { return cy - size * 0.62f; }  // where drawText's Y goes to centre a line on CY
std::string upper(std::string s) {
    for (char& c : s) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return s;
}

// Pictures of the game's own UI (icons.h), by texture name, as found in the player's game files with vicerpf:
// character_switch.ztd (the character wheel's portraits, 172 x 172 cut-outs) and pausemenu_textures.ztd (white
// 64 x 64 pause-menu glyphs).
const char* const kLeadPicture[3] = {"", "switch_jason", "switch_lucia"};
const char* const kTabIcon[] = {"index_retail", "index_progress", "blip_ambient_wardrobe", "index_settings", "index_brief"};
constexpr const char* kLockIcon = "lock";
constexpr const char* kArrowLeft = "selection_arrow_left";
constexpr const char* kArrowRight = "selection_arrow_right";

// A lead's badge: a disc in their colour with the game's character-wheel portrait on it (the cut-out's head and
// shoulders stand over the disc), or their initial when the game gives no picture.
void avatar(int lead, float cx, float cy, float d) {
    const uint32_t c = lead == 1 ? kJason : lead == 2 ? kLucia : kInk3;
    circle(cx, cy, d + 0.005f, alpha(c, 0x50));
    const float w = d / kAspect;
    vgrad(cx - w * 0.5f, cy - d * 0.5f, w, d, c, alpha(c, 0xB0), d * 0.5f);
    if (lead >= 1 && lead <= 2 && icons::draw(kLeadPicture[lead], cx - w * 0.5f, cy - d * 0.5f, w, d)) return;
    const float ts = d * 0.62f;
    text(lead == 1 ? "J" : lead == 2 ? "L" : "?", cx, cy - ts * 0.60f, ts, 0x0B0D12FFu, 1, kFontBrand);
}
// The game's < and > selection arrows, or drawn chevrons
void arrow(int dir, float cx, float cy, uint32_t fallback) {
    const float h = 0.020f;
    if (icons::square(dir < 0 ? kArrowLeft : kArrowRight, cx - h * 0.5f / kAspect, cy - h * 0.5f, h, 0.75f)) return;
    chevron(cx, cy, 0.0055f, dir, fallback);
}
int leadOfName(const std::string& v) { return v == "Jason" ? 1 : v == "Lucia" ? 2 : 0; }

// KEYS ("END", or "RB + DPAD_UP" with PAD) as keycaps or the game's button icons, a dim "+" between, right-aligned at
// XRIGHT. Returns the width drawn.
float drawKeysRight(const std::string& keys, bool pad, float xRight, float cy) {
    std::vector<std::string> parts;
    for (size_t at = 0;;) {
        const size_t plus = keys.find(" + ", at);
        parts.push_back(keys.substr(at, plus == std::string::npos ? std::string::npos : plus - at));
        if (plus == std::string::npos) break;
        at = plus + 3;
    }
    const float plusW = textW("+", kSmall), gap = 0.004f;
    float total = 0.f;
    for (size_t i = 0; i < parts.size(); i++) total += keycapWidth(parts[i], pad) + (i ? plusW + gap * 2.f : 0.f);
    float x = xRight - total;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i) {
            text("+", x + gap, textTop(cy, kSmall), kSmall, kInk3);
            x += plusW + gap * 2.f;
        }
        x += keycap(parts[i], x, cy, pad);
    }
    return total;
}

void drawRow(const Row& r, float ry, bool selected) {
    const float rx = kX + 0.006f, rw = kW - 0.012f, cy = ry + kRowH * 0.5f;
    const float left = rx + 0.012f + (r.indent ? 0.014f : 0.f), right = rx + rw - 0.012f;
    if (r.kind == Row::Heading) {
        const std::string h = upper(r.label);
        const float y = cy + 0.003f;
        text(h, left, textTop(y, kSmall), kSmall, kInk3, 0, kFontSemi);
        const float hw = textW(h, kSmall, kFontSemi);
        float lineRight = right;
        if (!r.value.empty()) {
            text(r.value, right, textTop(y, kSmall), kSmall, kInk3, 2, kFontSemi);
            lineRight -= textW(r.value, kSmall, kFontSemi) + 0.008f;
        }
        rect(left + hw + 0.008f, y, lineRight - left - hw - 0.008f, 0.0011f, kHairline);
        return;
    }
    if (r.kind == Row::Text) {  // the search box
        const float fx = rx + 0.004f, fw = rw - 0.008f, fy = ry + 0.004f, fh = kRowH - 0.008f;
        rect(fx, fy, fw, fh, 0x00000055u, fh * 0.5f);
        outline(fx, fy, fw, fh, selected ? alpha(kAccent, 0xB0) : 0xFFFFFF1Cu, fh * 0.5f, selected ? 0.0014f : 0.0010f);
        // a magnifier
        const float mx = fx + 0.014f, d = 0.0105f;
        outline(mx - d * 0.5f / kAspect, cy - d * 0.5f - 0.001f, d / kAspect, d, kInk2, d * 0.5f, 0.0016f);
        line(mx + d * 0.30f / kAspect, cy + d * 0.30f - 0.001f, mx + d * 0.62f / kAspect, cy + d * 0.62f - 0.001f, 0.0018f, kInk2);
        const bool placeholder = r.valueColour == kInk3;
        const float tx = mx + 0.012f;
        clip(fx, fy, fw - 0.012f, fh);
        text(r.value, tx, textTop(cy, kBodyText), kBodyText, placeholder ? kInk3 : kInk);
        if (selected && !placeholder && (GetTickCount64() / 530) % 2 == 0)
            rect(tx + textW(r.value, kBodyText) + 0.0015f, cy - kBodyText * 0.45f, 0.0012f, kBodyText * 0.9f, kAccent);
        unclip();
        return;
    }

    // the right-hand side first: the label gets whatever room is left
    float xr = right;
    const uint32_t valueColour = r.valueColour ? r.valueColour : r.warn ? kWarn : kInk;
    switch (r.kind) {
    case Row::Toggle:
        toggle(r.value == "On", xr, cy);
        xr -= 0.040f;
        break;
    case Row::Choice: {
        arrow(1, xr - 0.003f, cy, kInk2);
        const float vw = textW(r.value, kBodyText, kFontSemi);
        text(r.value, xr - 0.012f, textTop(cy, kBodyText), kBodyText, kInk, 2, kFontSemi);
        float vx = xr - 0.012f - vw;
        if (const int lead = r.label == "Character" ? leadOfName(r.value) : 0) {  // the lead's badge beside the name
            const float d = 0.022f;
            avatar(lead, vx - 0.006f - d * 0.5f / kAspect, cy, d);
            vx -= d / kAspect + 0.008f;
        } else if (r.label == "Category" && r.value != "All") {  // the category's picture beside its name
            const float ih = 0.0175f;
            const char* pic = icons::forCategory(r.value);
            if (icons::ready(pic) && icons::square(pic, vx - 0.006f - ih / kAspect, cy - ih * 0.5f, ih, 0.85f))
                vx -= ih / kAspect + 0.008f;
        }
        arrow(-1, vx - 0.009f, cy, kInk2);
        xr = vx - 0.020f;
        if (!r.sub.empty()) {  // dim words before the choice: the owned count of a category, "Sort"
            text(r.sub, xr, textTop(cy, kSmallText), kSmallText, kInk3, 2);
            xr -= textW(r.sub, kSmallText) + 0.010f;
        }
        break;
    }
    case Row::Item: {
        // a locked item shows the game's lock, quieter than a pill on every row of a long list
        const float lh = 0.0165f;
        if (r.pill == "LOCKED" && icons::square(kLockIcon, xr - lh / kAspect, cy - lh * 0.5f, lh, 0.45f)) xr -= lh / kAspect + 0.008f;
        else if (!r.pill.empty()) xr -= pill(r.pill, xr, cy, r.pillColour ? r.pillColour : kInk2) + 0.005f;
        if (!r.tag.empty()) xr -= pill(r.tag, xr, cy, r.tagColour ? r.tagColour : kAccent) + 0.005f;
        break;
    }
    default: {  // Info and Action
        if (r.progress >= 0.f) {
            const float bw = 0.048f, bh = 0.0050f;
            rect(xr - bw, cy - bh * 0.5f, bw, bh, kTrack, bh * 0.5f);
            if (r.progress > 0.f) {
                const float p = r.progress > 1.f ? 1.f : r.progress;
                if (p >= 1.f) rect(xr - bw, cy - bh * 0.5f, bw, bh, kGood, bh * 0.5f);
                else hgrad(xr - bw, cy - bh * 0.5f, std::max(bh / kAspect, bw * p), bh, kAccentA, kAccentB, bh * 0.5f);
            }
            xr -= bw + 0.010f;
        }
        if (r.kind == Row::Action && !r.expand && r.progress < 0.f) {
            chevron(xr - 0.003f, cy, 0.0055f, 1, selected ? kInk : kInk3);
            xr -= 0.012f;
        }
        if (r.keys && !r.value.empty()) {
            xr -= drawKeysRight(r.value, r.keys == 2, xr, cy) + 0.012f;
        } else if (!r.value.empty()) {
            text(r.value, xr, textTop(cy, kBodyText), kBodyText, valueColour, 2);
            xr -= textW(r.value, kBodyText) + 0.012f;
        }
        break;
    }
    }

    float lx = left;
    if (r.expand) {
        chevron(lx + 0.004f, cy, 0.0050f, r.expand == 2 ? 2 : 1, r.expand == 2 ? kAccent : kInk2);
        lx += 0.014f;
    }
    if (r.indent) rect(left - 0.009f, cy - 0.0015f, 0.003f / kAspect * 1.6f, 0.003f, kInk3, 0.0015f);
    // a favourite's star, then an item's category picture, before its name
    if (r.kind == Row::Item && r.fav) {
        text("\xE2\x98\x85", lx, textTop(cy, kSmallText), kSmallText, kWarn);
        lx += textW("\xE2\x98\x85", kSmallText) + 0.004f;
    }
    if (r.kind == Row::Item && r.item) {
        if (const catalog::Item* it = catalog::find(r.item)) {
            const auto& cats = catalog::categories();
            const char* pic = icons::forCategory(it->category < cats.size() ? cats[it->category].name : std::string("Other"));
            const float ih = 0.0165f;
            if (icons::ready(pic) && icons::square(pic, lx, cy - ih * 0.5f, ih, selected ? 1.f : 0.55f))
                lx += ih / kAspect + 0.007f;
        }
    }
    uint32_t labelColour = r.warn ? kWarn : (r.kind == Row::Info ? kInk2 : kInk);
    if (r.kind == Row::Item && selected) labelColour = 0xFFFFFFFFu;
    // an item's category, if it fits beside the name
    if (r.kind == Row::Item && !r.sub.empty()) {
        const float sw = textW(r.sub, kSmallText);
        if (xr - lx - sw - 0.012f >= textW(r.label, kBodyText)) {
            text(r.sub, xr, textTop(cy, kSmallText), kSmallText, kInk3, 2);
            xr -= sw + 0.010f;
        }
    }
    clip(lx, ry, std::max(0.02f, xr - lx - 0.004f), kRowH);
    // the search's words, highlighted in an item's name (Browse)
    if (r.kind == Row::Item && g_tab == Tab::Browse) {
        const auto& words = browse::searchWords();
        if (!words.empty())
            for (const auto& m : browse::matches(r.label, words)) {
                const float hx = lx + textW(r.label.substr(0, m.first), kBodyText);
                const float hw = textW(r.label.substr(m.first, m.second), kBodyText);
                rect(hx - 0.0008f, cy - kBodyText * 0.62f, hw + 0.0016f, kBodyText * 1.24f, alpha(kAccent, 0x48), 0.003f);
            }
    }
    text(r.label, lx, textTop(cy, kBodyText), kBodyText, labelColour);
    unclip();
}

// The card under the list: the selected item (what it is, how to get it) or the row's help.
void drawItemCard(const catalog::Item& it, float x, float y, float w, float h) {
    const float pad = 0.012f;
    float cx = x + pad, cw = w - pad * 2.f;
    // fit chip, then the name
    const char* fit = it.fit == catalog::FitJason ? "JASON" : it.fit == catalog::FitLucia ? "LUCIA"
                      : it.fit == catalog::FitBoth ? "JASON & LUCIA" : "FIT UNKNOWN";
    const uint32_t fitColour = it.fit == catalog::FitJason ? kJason : it.fit == catalog::FitLucia ? kLucia : kInk2;
    const float fw = pill(fit, cx + cw, y + 0.020f, fitColour);
    clip(cx, y, cw - fw - 0.010f, 0.036f);
    text(it.display(), cx, y + 0.0085f, 0.0215f, kInk, 0, kFontSemi);
    unclip();
    const auto& cats = catalog::categories();
    std::string meta = it.category < cats.size() ? cats[it.category].name : "Other";
    meta += format("   \xC2\xB7   %08X", it.key);
    if (!it.id.empty() && it.id != it.name) meta += "   \xC2\xB7   " + it.id;
    clip(cx, y + 0.034f, cw, 0.020f);
    text(meta, cx, y + 0.0365f, kSmallText, kInk3);
    unclip();

    // how to get it
    float yy = y + 0.064f;
    text("HOW TO GET IT", cx, textTop(yy, kSmall), kSmall, kAccent, 0, kFontSemi);
    float px = cx + textW("HOW TO GET IT", kSmall, kFontSemi) + 0.010f;
    for (const auto& chip : obtain::chips(it)) {
        const float pw = pillWidth(chip.text, 0.0112f);
        if (px + pw > cx + cw) break;
        pill(chip.text, px + pw, yy, chip.colour, 0.0112f);
        px += pw + 0.004f;
    }
    yy += 0.014f;
    const float bottom = y + h - 0.008f;
    if (unlock::markOf(it.key) == unlock::Mark::Cant) {
        const int warnStyle = textStyle(kSmallText, kWarn, VH_TEXT_SHRINK);
        const std::string why = "Can't be permanently unlocked: " + unlock::cantWhy(it.key) + ".";
        if (warnStyle >= 0) styled(why.c_str(), cx, yy, cw, 0.022f, warnStyle);
        yy += 0.023f;
    }
    // the full text is in the side panel; here only a pointer to it
    const int st = textStyle(0.0142f, kInk3, VH_TEXT_SHRINK, kFontUi, 1.05f);
    if (st >= 0 && bottom > yy + 0.010f)
        styled("Picture, price and how to get it: in the panel on the right.", cx, yy, cw, bottom - yy, st);
}

// The panel right of the menu for the selected item: its picture, price, status and how to get it.
// Picture: the game has no picture of each piece of clothing (its stores show them on the character, and ViceHook's
// thumbGet doesn't make clothing yet), so it is gtafits.com's (pictures.cpp), else the category's icon.
constexpr float kSideGap = 0.010f, kSideW = 0.190f;
void drawSidePanel(const catalog::Item& it, const Row& row, float x, float y, float h) {
    const float w = kSideW, r = kRadius, pad = 0.014f, cx = x + pad, cw = w - pad * 2.f;
    const float bgk = float(config::get().menuOpacity) / 100.f;
    blurPanel(x, y, w, h, r, 0.012f * bgk, fade(kBlurTint, bgk));
    vgrad(x, y, w, h, fade(kPanelTop, bgk), fade(kPanelBottom, bgk), r);
    outline(x, y, w, h, kHairline, r, 0.0011f);
    hgrad(x + 0.014f, y, w - 0.028f, 0.0020f, kAccentA, kAccentB, 0.001f);

    // name and who it fits
    float yy = y + 0.018f;
    const char* fit = it.fit == catalog::FitJason ? "JASON" : it.fit == catalog::FitLucia ? "LUCIA"
                      : it.fit == catalog::FitBoth ? "BOTH" : "?";
    const uint32_t fitColour = it.fit == catalog::FitJason ? kJason : it.fit == catalog::FitLucia ? kLucia : kInk2;
    const float fw = pill(fit, cx + cw, yy + 0.010f, fitColour);
    clip(cx, yy - 0.004f, cw - fw - 0.008f, 0.030f);
    text(it.display(), cx, yy, 0.0190f, kInk, 0, kFontSemi);
    unclip();
    yy += 0.034f;

    // the picture
    const auto& cats = catalog::categories();
    const std::string cat = it.category < cats.size() ? cats[it.category].name : "Other";
    const float bh = 0.200f;
    // gtafits.com's picture of the item (pictures.cpp); the category's icon while it loads or when there is none
    const int pic = pictures::get(it.key);
    const uint32_t glow = it.fit == catalog::FitJason ? kJason : it.fit == catalog::FitLucia ? kLucia : kAccent;
    if (pic >= 0) {
        // the pictures are cut out (clear background) and much of the clothing is black: a light card behind them
        vgrad(cx, yy, cw, bh, 0xEEF0F4F2u, 0xC9CED8F2u, 0.010f);
        const float ph = bh - 0.040f;
        image(pic, cx + cw * 0.5f - ph * 0.5f / kAspect, yy + 0.008f, ph / kAspect, ph, 1.f);
    } else {
        rect(cx, yy, cw, bh, kCard, 0.010f);
        outline(cx, yy, cw, bh, kCardLine, 0.010f, 0.0010f);
        circle(cx + cw * 0.5f, yy + bh * 0.44f, 0.120f, alpha(glow, 0x18));
        const float ih = 0.090f;
        if (!icons::square(icons::forCategory(cat), cx + cw * 0.5f - ih * 0.5f / kAspect, yy + bh * 0.44f - ih * 0.5f, ih,
                           pic == -2 ? 0.45f : 0.92f))
            text(upper(cat), cx + cw * 0.5f, textTop(yy + bh * 0.44f, kSmall), kSmall, kInk3, 1, kFontSemi);
    }
    const bool onBody = preview::target() == it.key && preview::previewing() != 0;
    const std::string caption = onBody ? "On your character now" : pic >= 0 ? "Picture: gtafits.com"
                                : pic == -2 ? "Loading picture..." : cat;
    clip(cx + 0.006f, yy + bh - 0.030f, cw - 0.012f, 0.026f);
    const uint32_t captionColour = pic >= 0 ? (onBody ? 0x4F46E5FFu : 0x4B5262FFu) : onBody ? kAccent : kInk3;
    text(caption, cx + cw * 0.5f, textTop(yy + bh - 0.017f, kSmallText), kSmallText, captionColour, 1);
    unclip();
    yy += bh + 0.016f;

    // price
    auto label = [&](const char* t) {
        text(t, cx, textTop(yy, kSmall), kSmall, kAccent, 0, kFontSemi);
    };
    label("PRICE");
    shopdata::Info sd;
    const bool sold = shopdata::find(it.key, sd) && sd.price && shopdata::stocked(it.key);
    std::string price = sold ? format("$%u", sd.price) : it.wearOnly ? "Not sold: outfit only" : "Not sold in stores";
    if (sold && config::get().legitUnlock) price += "  (Legit Unlock pays this)";
    text(price, cx + 0.050f, textTop(yy, 0.0150f), 0.0150f, sold ? kInk : kInk3, 0, sold ? kFontSemi : kFontUi);
    yy += 0.026f;

    // status, as the list shows it
    label("STATUS");
    if (!row.pill.empty()) pill(row.pill, cx + 0.050f + pillWidth(row.pill), yy, row.pillColour ? row.pillColour : kInk2);
    else text("-", cx + 0.050f, textTop(yy, 0.0150f), 0.0150f, kInk3);
    yy += 0.026f;

    // the lead not being played, for an item both can wear: from the last time the mod read that wardrobe
    if (it.fit == catalog::FitBoth || it.fit == catalog::FitUnknown) {
        const game::Lead pl = game::sample().lead;
        const catalog::Fit other = pl == game::Lead::Jason ? catalog::FitLucia : pl == game::Lead::Lucia ? catalog::FitJason
                                                                                                   : catalog::FitUnknown;
        if (other != catalog::FitUnknown) {
            const char* who = other == catalog::FitJason ? "JASON" : "LUCIA";
            text(who, cx, textTop(yy, kSmall), kSmall, kAccent, 0, kFontSemi);
            const std::string line = !catalog::lastKnown(other) ? "Not read yet: play as them once with the menu open"
                                     : format("%s, as of %s", catalog::lastKnownOwns(other, it.key) ? "Owns it" : "Doesn't own it",
                                              catalog::lastKnownAge(other).c_str());
            clip(cx + 0.050f, yy - 0.012f, cw - 0.050f, 0.024f);
            text(line, cx + 0.050f, textTop(yy, kSmallText), kSmallText, kInk2);
            unclip();
            yy += 0.026f;
        }
    }

    // how to get it: the chips (two lines at most), then the text
    label("HOW TO GET IT");
    yy += 0.018f;
    float px = cx;
    int line = 0;
    for (const auto& chip : obtain::chips(it)) {
        const float pw = pillWidth(chip.text, 0.0112f);
        if (px + pw > cx + cw) {
            if (++line > 1) break;
            px = cx;
            yy += 0.022f;
        }
        pill(chip.text, px + pw, yy, chip.colour, 0.0112f);
        px += pw + 0.004f;
    }
    yy += 0.018f;
    const float bottom = y + h - 0.014f;
    const int st = textStyle(0.0142f, kInk2, VH_TEXT_SHRINK, kFontUi, 1.05f);
    if (st >= 0 && bottom > yy + 0.010f) styled(obtain::describe(it).c_str(), cx, yy, cw, bottom - yy, st);
}

void drawBanner(const std::string& line, float x, float y, float w) {
    const float h = 0.028f, cy = y + h * 0.5f;
    hgrad(x, y, w, h, alpha(kAccentA, 0x30), alpha(kAccentB, 0x10), 0.008f);
    // three dots, pulsing in turn
    const ULONGLONG t = GetTickCount64();
    for (int i = 0; i < 3; i++) {
        const float ph = float((t / 140 + ULONGLONG(3 - i)) % 3) / 2.f;
        circle(x + 0.012f + float(i) * 0.0065f, cy, 0.0055f, fade(kAccent, 0.35f + 0.65f * (1.f - ph)));
    }
    clip(x + 0.034f, y, w - 0.040f, h);
    text(line, x + 0.034f, textTop(cy, kSmallText), kSmallText, kInk, 0);
    unclip();
}

// the footer's hints: a key (or pad button) and what it does
struct Hint { const char* key; const char* label; };
float g_hintEnd = 0.f;  // where the hints must stop (a status chip may take the footer's right end); 0: the panel's edge
void drawHints(std::initializer_list<Hint> hints, float y) {
    const bool pad = g_padLast;
    float x = kX + 0.018f;
    const float cy = y + kFootH * 0.5f, end = g_hintEnd > 0.f ? g_hintEnd : kX + kW - 0.014f;
    for (const Hint& h : hints) {
        std::string k = h.key;
        // with a controller, the game's own button icons (padicons names); on the keyboard, keycaps
        if (k == "UD") k = pad ? "DPAD_UD" : "\xE2\x86\x91\xE2\x86\x93";
        else if (k == "LR") k = pad ? "DPAD_LR" : "\xE2\x86\x90\xE2\x86\x92";
        else if (k == "OK") k = pad ? "A" : "Enter";
        else if (k == "BACK") k = pad ? "B" : "Esc";
        else if (k == "TAB") k = pad ? "DPAD_LR" : "Tab";
        else if (k == "ZOOM") k = pad ? "RS_UD" : "Wheel";
        else if (k == "TYPE") { if (pad) continue; k = "A-Z"; }
        else if (k == "FAV") k = pad ? "Y" : "Ctrl+D";
        else if (k == "TURN") k = pad ? "RSTICK" : "Shift+\xE2\x86\x90\xE2\x86\x92";
        else if (k == "CMP") k = pad ? "X" : compareKey() == VK_HOME ? "Home" : "Del";
        const float need = keycapWidth(k, pad) + 0.005f + textW(h.label, kSmallText);
        if (x + need > end) continue;  // a shorter one after it may still fit (Back, at the end)
        x += keycap(k, x, cy, pad) + 0.005f;
        text(h.label, x, textTop(cy, kSmallText), kSmallText, kInk2);
        x += textW(h.label, kSmallText) + 0.014f;
    }
}

void draw() {
    const ULONGLONG now = GetTickCount64();
    g_dt = g_drawAt ? float(now - g_drawAt) / 1000.f : 0.f;
    if (g_dt > 0.1f) g_dt = 0.1f;
    g_drawAt = now;

    // the Browse row remembered from last time, once the catalog is read
    if (g_restoreItem && g_tab == Tab::Browse && catalog::ready()) {
        const int row = browse::rowOfItem(g_restoreItem);
        if (row >= 0) {
            const int at = row + (gates::blockReason().empty() ? 0 : 1);
            g_sel[int(Tab::Browse)] = at;
            g_scroll[int(Tab::Browse)] = std::max(0, at - kVisibleRows / 2);
        }
        g_restoreItem = 0;
    }
    const int n = pageCount();
    int& sel = g_sel[int(g_tab)];
    int& scroll = g_scroll[int(g_tab)];
    if (sel >= n && !(g_restoreItem && g_tab == Tab::Browse)) sel = n - 1;
    if (sel >= 0 && !pageSelectable(sel)) move(1);
    if (sel >= 0 && sel < scroll) scroll = sel;
    if (sel >= scroll + kVisibleRows) scroll = sel - kVisibleRows + 1;
    if (scroll > std::max(0, n - kVisibleRows)) scroll = std::max(0, n - kVisibleRows);
    if (scroll < 0) scroll = 0;

    const float listH = kRowH * float(kVisibleRows);
    const float h = kHeadH + kTabH + listH + kGap + kCardH + kGap + kFootH;
    float y = kY;

    // Settings > Menu look: everything below is drawn in the menu's own units, scaled around its top-left corner and
    // moved to its side (style::setView); taller sizes move up to stay on the screen. Cleared on the way out.
    const Config& lookCfg = config::get();
    {
        const float s = float(lookCfg.menuSize) / 100.f;
        const float left = lookCfg.menuRight ? 1.f - kX - kW * s : kX;
        const float top = kY + h * s <= 0.985f ? kY : std::max(0.015f, 0.985f - h * s);
        setView(kX, kY, s, left - kX, top - kY);
    }
    struct ViewEnd { ~ViewEnd() { clearView(); } } viewEnd;
    const float bgk = float(lookCfg.menuOpacity) / 100.f;  // Background: the panels' fill, not the text

    // the panel: the game blurred behind it (with ViceHook.ini [overlay] in_frame=1; else only the tint), the rounded
    // corners left out of the blur
    const float r = kRadius;
    blurPanel(kX, kY, kW, h, r, 0.012f * bgk, fade(kBlurTint, bgk));
    vgrad(kX, kY, kW, h, fade(kPanelTop, bgk), fade(kPanelBottom, bgk), r);
    outline(kX, kY, kW, h, kHairline, r, 0.0011f);

    // header: the name, the lead being played, the version
    {
        const float bx = kX + 0.018f, by = y + 0.012f, bs = 0.040f;
        text("VERTIX", bx, by, bs, kInk, 0, kFontBrand);
        const float vw = textW("VERTIX", bs, kFontBrand);
        text("WARDROBE", bx + vw + 0.004f, by, bs, kAccent, 0, kFontLight);
        text("Story-mode wardrobe", bx + 0.001f, y + 0.058f, kSmallText, kInk3);
        const auto lead = game::sample().lead;
        const bool j = lead == game::Lead::Jason, l = lead == game::Lead::Lucia;
        const float d = 0.046f, ax = kX + kW - 0.020f - d * 0.5f / kAspect;
        avatar(j ? 1 : l ? 2 : 0, ax, y + 0.040f, d);
        const float nx = ax - d * 0.5f / kAspect - 0.010f;
        text(j ? "Jason" : l ? "Lucia" : "No lead", nx, y + 0.020f, 0.0175f, j ? kJason : l ? kLucia : kInk3, 2, kFontSemi);
        text(j || l ? "Playing now   \xC2\xB7   v" WU_VERSION : "v" WU_VERSION, nx, y + 0.044f, 0.0118f, kInk3, 2);
        hgrad(kX + 0.018f, y + kHeadH - 0.004f, kW - 0.036f, 0.0018f, kAccentA, alpha(kAccentB, 0x00), 0.0009f);
    }
    y += kHeadH;

    // tabs: a track with a sliding pill
    {
        const float tx = kX + 0.012f, tw = kW - 0.024f, th = 0.034f, ty = y + 0.006f;
        rect(tx, ty, tw, th, kTrack, th * 0.5f);
        const float each = (tw - 0.006f) / float(int(Tab::Count));
        const float px = approach(g_tabX, tx + 0.003f + each * float(int(g_tab)), 18.f, 1.f);
        const float ph = th - 0.006f;
        hgrad(px, ty + 0.003f, each, ph, kAccentA, kAccentB, ph * 0.5f);
        if (sel < 0) outline(px, ty + 0.003f, each, ph, 0xFFFFFFD0u, ph * 0.5f, 0.0016f);
        for (int i = 0; i < int(Tab::Count); i++) {  // the game's pause-menu glyph, then the name, centred together
            const bool on = i == int(g_tab);
            const float ts = 0.0150f, ih = 0.0175f, iw = ih / kAspect, gap = 0.004f, cyy = ty + th * 0.5f;
            const float nameW = textW(kTabNames[i], ts, kFontSemi);
            const bool icon = icons::ready(kTabIcon[i]);
            const float total = nameW + (icon ? iw + gap : 0.f);
            const float sx = tx + 0.003f + each * (float(i) + 0.5f) - total * 0.5f;
            if (icon) icons::square(kTabIcon[i], sx, cyy - ih * 0.5f, ih, on ? 1.f : 0.55f);
            text(kTabNames[i], sx + (icon ? iw + gap : 0.f), textTop(cyy, ts), ts, on ? 0xFFFFFFFFu : kInk2, 0, kFontSemi);
        }
    }
    y += kTabH;

    // the list
    const float listY = y;
    Row selected;
    bool haveSelected = false;
    if (sel >= scroll && sel < scroll + kVisibleRows) {
        const float hy = approach(g_hlY, listY + kRowH * float(sel - scroll), 22.f, kRowH * 4.f);
        const Row peek = pageRow(sel);
        if (peek.kind != Row::Text) {
            rect(kX + 0.006f, hy + 0.002f, kW - 0.012f, kRowH - 0.004f, kSelect, 0.007f);
            vgrad(kX + 0.006f, hy + 0.008f, 0.0024f, kRowH - 0.016f, kAccentA, kAccentB, 0.0012f);
        }
    } else {
        g_hlY = -1.f;
    }
    clip(kX, listY, kW, listH);
    for (int i = 0; i < kVisibleRows; i++) {  // only the rows on screen are built
        const int idx = scroll + i;
        if (idx >= n) break;
        const Row row = pageRow(idx);
        drawRow(row, listY + kRowH * float(i), idx == sel);
        if (idx == sel) { selected = row; haveSelected = true; }
    }
    unclip();
    if (n > kVisibleRows) {
        const float trackY = listY + 0.004f, trackH = listH - 0.008f;
        const float barH = std::max(0.02f, trackH * float(kVisibleRows) / float(n));
        const float barY = trackY + (trackH - barH) * float(scroll) / float(n - kVisibleRows);
        rect(kX + kW - 0.0048f, trackY, 0.0020f, trackH, 0xFFFFFF0Au, 0.001f);
        rect(kX + kW - 0.0048f, barY, 0.0020f, barH, 0xFFFFFF55u, 0.001f);
    }

    // the unlock options, over the list
    if (g_actionItem) {
        rect(kX + 0.002f, listY, kW - 0.004f, listH, 0x05060ACCu);
        const catalog::Item* it = catalog::find(g_actionItem);
        const std::string name = it ? it->display() : format("Item %08X", g_actionItem);
        const auto& cats = catalog::categories();
        const std::string cat = it && it->category < cats.size() ? cats[it->category].name : "";
        const char* lead = game::leadName(game::sample().lead);
        const std::vector<Opt> optList = optionsFor(g_actionItem);
        const bool outfitSet = isOutfitSet(g_actionItem);
        const float mx = kX + 0.020f, mw = kW - 0.040f, mh = 0.128f + 0.036f * float(optList.size()),
                    my = listY + (listH - mh) * 0.5f;
        vgrad(mx, my, mw, mh, 0x1C2130FAu, 0x12151DFAu, 0.012f);
        outline(mx, my, mw, mh, 0xFFFFFF22u, 0.012f, 0.0011f);
        hgrad(mx + 0.014f, my, mw - 0.028f, 0.0020f, kAccentA, kAccentB, 0.001f);
        const float ix = mx + 0.016f, iw = mw - 0.032f;
        const bool experimental = it && it->experimental;
        const bool wearOnly = it && it->wearOnly;
        const bool owned = g_actionBox == Box::Owned, look = g_actionBox == Box::Look;
        const bool lookItem = isLook(g_actionItem);
        const std::string title = owned ? (lookItem ? "ALREADY YOURS" : "WEAR ITEM") : look ? upper("Apply " + lookNoun(g_actionItem))
                                  : wearOnly ? "OUTFIT ONLY" : experimental ? "EXPERIMENTAL UNLOCK" : "UNLOCK ITEM";
        text(title, ix, my + 0.016f, kSmall,
             owned || look || wearOnly ? kInfo : experimental ? kWarn : kAccent, 0, kFontSemi);
        clip(ix, my + 0.030f, iw, 0.030f);
        text(name, ix, my + 0.031f, 0.0215f, kInk, 0, kFontSemi);
        unclip();
        text(format("for %s%s%s", lead, cat.empty() ? "" : "   \xC2\xB7   ", cat.c_str()), ix, my + 0.060f, kSmallText, kInk2);
        const int st = textStyle(kSmallText, experimental && !owned && !look ? kWarn : kInk3, VH_TEXT_SHRINK);
        if (st >= 0)
            styled(owned
                               ? "It is already in this character's wardrobe. It stays on, just as if you had picked it in "
                                 "the game's wardrobe."
                           : look
                               ? "The game can't unlock it, so it isn't added to the wardrobe. Applying it puts it on this "
                                 "character and leaves it on, the way a barber or tattoo parlour would. It stays locked."
                           : wearOnly
                               ? "The game keeps no ownership record for it, so it can't be unlocked. Keep it on, then "
                                 "save an outfit at a clothing store: the game keeps it inside a saved outfit."
                           : experimental
                               ? "The game never hands out gloves, so this borrows a watch's award: they may be listed with the "
                                 "watches. Your saves are backed up first; check the wardrobe and a restart afterwards."
                           : outfitSet
                               ? "An outfit set can't be previewed: the game puts on pieces, not sets. Unlocking adds it to the "
                                 "wardrobe's Outfits and saves; your saves are backed up first."
                               : "It is written to the game's own wardrobe and then saved, as if you had got it in the game. "
                                 "Your saves are backed up first.",
                           ix, my + 0.082f, iw, 0.034f, st);
        struct OptText { std::string label, sub; };
        uint32_t price = 0;  // Legit Unlock: what each unlock pays
        if (config::get().legitUnlock) {
            shopdata::Info sd;
            if (shopdata::find(g_actionItem, sd) && shopdata::stocked(g_actionItem)) price = sd.price;
        }
        const std::string applyLabel = "Apply " + lookNoun(g_actionItem);
        const auto textOf = [price, lookItem, &applyLabel](Opt o) -> OptText {
            switch (o) {
                case Opt::Wear: return {lookItem ? applyLabel : "Wear it", "Already yours: keep it on"};
                case Opt::Set: return {applyLabel, "Keep it on, not unlocked"};
                case Opt::Unlock: return {"Unlock", price ? format("Pay $%u, add it to the wardrobe", price) : "Add it to the wardrobe"};
                case Opt::UnlockWear: return {"Unlock and wear", price ? format("Pay $%u, add it, keep it on", price) : "Add it and keep it on"};
                case Opt::KeepOn: return {"Keep it on", "Then save it as an outfit"};
                default: return {"Cancel", ""};
            }
        };
        std::vector<OptText> opts;
        for (Opt o : optList) opts.push_back(textOf(o));
        const int count = int(opts.size());
        for (int i = 0; i < count; i++) {
            const float oy = my + 0.122f + float(i) * 0.036f, oh = 0.031f, ocy = oy + oh * 0.5f;
            const bool on = i == g_actionSel;
            if (on) hgrad(ix, oy, iw, oh, kAccentA, kAccentB, 0.008f);
            else rect(ix, oy, iw, oh, 0xFFFFFF0Du, 0.008f);
            text(opts[i].label, ix + 0.012f, textTop(ocy, 0.0155f), 0.0155f, on ? 0xFFFFFFFFu : kInk, 0, kFontSemi);
            if (!opts[i].sub.empty())
                text(opts[i].sub, ix + iw - 0.012f, textTop(ocy, kSmallText), kSmallText, on ? 0xFFFFFFD0u : kInk3, 2);
        }
    }
    // a choice box (the Looks tab), over the list
    if (g_box.pick) {
        rect(kX + 0.002f, listY, kW - 0.004f, listH, 0x05060ACCu);
        const int nb = int(g_box.opts.size());
        const float mx = kX + 0.020f, mw = kW - 0.040f, mh = 0.128f + 0.036f * float(nb), my = listY + (listH - mh) * 0.5f;
        vgrad(mx, my, mw, mh, 0x1C2130FAu, 0x12151DFAu, 0.012f);
        outline(mx, my, mw, mh, 0xFFFFFF22u, 0.012f, 0.0011f);
        hgrad(mx + 0.014f, my, mw - 0.028f, 0.0020f, kAccentA, kAccentB, 0.001f);
        const float ix = mx + 0.016f, iw = mw - 0.032f;
        text(g_box.kicker, ix, my + 0.016f, kSmall, kInfo, 0, kFontSemi);
        clip(ix, my + 0.030f, iw, 0.030f);
        text(g_box.title, ix, my + 0.031f, 0.0215f, kInk, 0, kFontSemi);
        unclip();
        if (!g_box.sub.empty()) text(g_box.sub, ix, my + 0.060f, kSmallText, kInk2);
        if (const int st = textStyle(kSmallText, kInk3, VH_TEXT_SHRINK); st >= 0 && !g_box.text.empty())
            styled(g_box.text.c_str(), ix, my + 0.082f, iw, 0.034f, st);
        for (int i = 0; i < nb; i++) {
            const float oy = my + 0.122f + float(i) * 0.036f, oh = 0.031f, ocy = oy + oh * 0.5f;
            const bool on = i == g_box.sel;
            if (on) hgrad(ix, oy, iw, oh, kAccentA, kAccentB, 0.008f);
            else rect(ix, oy, iw, oh, 0xFFFFFF0Du, 0.008f);
            text(g_box.opts[size_t(i)].first, ix + 0.012f, textTop(ocy, 0.0155f), 0.0155f, on ? 0xFFFFFFFFu : kInk, 0, kFontSemi);
            if (!g_box.opts[size_t(i)].second.empty())
                text(g_box.opts[size_t(i)].second, ix + iw - 0.012f, textTop(ocy, kSmallText), kSmallText, on ? 0xFFFFFFD0u : kInk3, 2);
        }
    }
    y += listH + kGap;

    // the card: a status banner (an unlock or a preview at work), then the item or the help
    {
        const float cx = kX + 0.010f, cw = kW - 0.020f;
        rect(cx, y, cw, kCardH, kCard, 0.010f);
        outline(cx, y, cw, kCardH, kCardLine, 0.010f, 0.0010f);
        float top = y;
        const std::string unlockLine = unlock::statusLine();
        const std::string previewLine = preview::statusLine();
        const std::string& banner = !unlockLine.empty() ? unlockLine : previewLine;
        if (!banner.empty()) {
            drawBanner(banner, cx + 0.004f, y + 0.004f, cw - 0.008f);
            top += 0.032f;
        }
        const float ch = kCardH - (top - y);
        const catalog::Item* it = haveSelected && selected.kind == Row::Item ? catalog::find(selected.item) : nullptr;
        std::string help;
        if (g_box.pick)
            help = g_box.help;
        else if (g_actionItem && g_actionBox == Box::Owned)
            help = "Nothing is unlocked or paid: the previewed piece simply stays on instead of your old one.";
        else if (g_actionItem && g_actionBox == Box::Look)
            help = "Why it can't be unlocked: " + g_actionWhy + " Applying it keeps it on without unlocking it.";
        else if (g_actionItem)
            help = "Unlock adds it to this character's wardrobe, then the game autosaves. Unlock and wear does "
                   "the same and keeps it on. It shows PENDING SAVE until a save is written.";
        else if (g_cardNoticeUntil > GetTickCount64()) help = g_cardNotice;  // the last warning, in full
        else if (sel < 0) help = "Left/Right or Tab switch tabs. Down goes back to the list.";
        else if (it) drawItemCard(*it, cx, top, cw, ch);
        else if (haveSelected) help = selected.help;
        if (!help.empty()) {
            const int st = textStyle(0.0150f, kInk2, VH_TEXT_SHRINK, kFontUi, 1.05f);
            if (st >= 0) styled(help.c_str(), cx + 0.012f, top + 0.010f, cw - 0.024f, ch - 0.018f, st);
        }
        // the selected item's panel, right of the menu (the same height)
        const catalog::Item* side = sel >= 0 && haveSelected && selected.kind == Row::Item ? catalog::find(selected.item) : nullptr;
        if (side) drawSidePanel(*side, selected, lookCfg.menuRight ? kX - kSideGap - kSideW : kX + kW + kSideGap, kY, h);
    }
    y += kCardH + kGap;

    // footer: the keys that work now, and at the right end whether unlocks still need a save
    rect(kX + 0.012f, y - kGap * 0.5f, kW - 0.024f, 0.0010f, kHairline);
    g_hintEnd = 0.f;
    {
        const int needSave = unlock::saveNeededCount(), waiting = unlock::pendingSaves() - needSave;
        std::string chip;
        uint32_t col = kWarn;
        if (needSave > 0) { chip = format("SAVE NEEDED (%d)", needSave); col = kBad; }
        else if (waiting > 0) chip = waiting == 1 ? "PENDING SAVE" : format("PENDING SAVE (%d)", waiting);
        if (!chip.empty()) {
            const float w = pill(chip, kX + kW - 0.016f, y + kFootH * 0.5f, col);
            g_hintEnd = kX + kW - 0.016f - w - 0.010f;
        }
    }
    const bool onBody = preview::previewing() != 0;
    if (g_actionItem || g_box.pick) drawHints({{"UD", "Choose"}, {"OK", "Confirm"}, {"BACK", "Cancel"}}, y);
    else if (preview::comparing()) drawHints({{"CMP", "Let go: back to the preview"}, {"BACK", "Restore outfit"}}, y);
    else if (listTab() && fitcam::usingCamera() && haveSelected && selected.colours > 1)
        drawHints({{"OK", onBody ? "Options" : "Preview"}, {"LR", "Colour"}, {"CMP", "Compare"}, {"TURN", "Turn"}, {"ZOOM", "Zoom"}, {"BACK", "Back"}}, y);
    else if (listTab() && fitcam::usingCamera())
        onBody ? drawHints({{"OK", "Options"}, {"CMP", "Hold: compare"}, {"LR", "Turn"}, {"ZOOM", "Zoom"}, {"UD", "Item"}, {"BACK", "Back"}}, y)
               : drawHints({{"OK", "Preview"}, {"UD", "Item"}, {"LR", "Turn"}, {"ZOOM", "Zoom"}, {"BACK", "Back"}}, y);
    else if (listTab() && preview::active())
        onBody ? drawHints({{"OK", "Options"}, {"CMP", "Hold: compare"}, {"UD", "Next item"}, {"BACK", "Restore outfit"}}, y)
               : drawHints({{"OK", "Preview"}, {"UD", "Next item"}, {"BACK", "Restore outfit"}}, y);
    else if (listTab() && haveSelected && selected.kind == Row::Item)
        selected.colours > 1
            ? drawHints({{"OK", "Preview"}, {"LR", "Colour"}, {"FAV", selected.fav ? "Unstar" : "Star"}, {"UD", "Select"}, {"BACK", "Close"}}, y)
            : drawHints({{"OK", "Preview"}, {"FAV", selected.fav ? "Unstar" : "Star"}, {"UD", "Select"}, {"TYPE", "Search"}, {"BACK", "Close"}}, y);
    else if (g_tab == Tab::Browse) drawHints({{"TYPE", "Search"}, {"UD", "Select"}, {"OK", "Preview"}, {"TAB", "Tabs"}, {"BACK", "Close"}}, y);
    else drawHints({{"UD", "Select"}, {"LR", "Change"}, {"OK", "Use"}, {"TAB", "Tabs"}, {"BACK", "Close"}}, y);
}

std::string claimMenuKey() {
    if (g_keyClaim) inputRelease(g_keyClaim);
    const Config& c = config::get();
    const int keys[] = {c.menuKey};
    g_keyClaim = inputClaim(g_module, "VertixWardrobe", keys, 1, "open/close the menu");
    if (!g_keyClaim) return {};
    char who[1024] = {};
    if (inputConflicts(g_keyClaim, who, sizeof who) > 0) {
        log::important("Keys: %s conflicts with: %s", c.menuKeyName.c_str(), who);
        return who;
    }
    log::line("Keys: %s: no conflict reported by ViceHook", c.menuKeyName.c_str());
    return {};
}

void takeCapturedKey(int vk) {
    g_capturing = false;
    if (vk == VK_ESCAPE) { flash("Menu key", "Unchanged: " + config::get().menuKeyName + "."); return; }
    std::string why;
    if (!config::setMenuKey(vk, why)) {
        flash("Menu key", config::keyName(vk) + " can't be the menu key: " + why + ". Press Enter/A to try another.", true);
        return;
    }
    const std::string clash = claimMenuKey();
    std::string msg = "Menu key is now " + config::get().menuKeyName + ".";
    if (!why.empty()) msg += " (" + why + ")";
    if (!clash.empty()) msg += " Note, it is also used by: " + clash;
    flash("Menu key", msg, !clash.empty() || !why.empty());
}

}  // namespace

void init(HMODULE module) {
    g_module = module;
    lists::load();
    looks::load();
    loadState();
    g_catalogAt = GetTickCount();
    const Config& c = config::get();
    claimMenuKey();
    std::vector<int> pad;
    for (uint16_t bit : c.padCombo) {
        switch (bit) {
            case PAD_DPAD_UP: pad.push_back(VK_GAMEPAD_DPAD_UP); break;
            case PAD_DPAD_DOWN: pad.push_back(VK_GAMEPAD_DPAD_DOWN); break;
            case PAD_DPAD_LEFT: pad.push_back(VK_GAMEPAD_DPAD_LEFT); break;
            case PAD_DPAD_RIGHT: pad.push_back(VK_GAMEPAD_DPAD_RIGHT); break;
            case PAD_LB: pad.push_back(VK_GAMEPAD_LEFT_SHOULDER); break;
            case PAD_RB: pad.push_back(VK_GAMEPAD_RIGHT_SHOULDER); break;
            case PAD_A: pad.push_back(VK_GAMEPAD_A); break;
            case PAD_B: pad.push_back(VK_GAMEPAD_B); break;
            case PAD_X: pad.push_back(VK_GAMEPAD_X); break;
            case PAD_Y: pad.push_back(VK_GAMEPAD_Y); break;
            case PAD_START: pad.push_back(VK_GAMEPAD_MENU); break;
            case PAD_BACK: pad.push_back(VK_GAMEPAD_VIEW); break;
            case PAD_LS: pad.push_back(VK_GAMEPAD_LEFT_THUMBSTICK_BUTTON); break;
            case PAD_RS: pad.push_back(VK_GAMEPAD_RIGHT_THUMBSTICK_BUTTON); break;
            default: break;
        }
    }
    const int padClaim = pad.empty() || pad.size() > 3 ? 0 : inputClaim(module, "VertixWardrobe", pad.data(), int(pad.size()), "open/close the menu (pad)");
    if (padClaim) {
        char who[1024] = {};
        if (inputConflicts(padClaim, who, sizeof who) > 0) log::important("Keys: %s conflicts with: %s", c.padComboName.c_str(), who);
        else log::line("Keys: %s: no conflict reported by ViceHook", c.padComboName.c_str());
    }
}

// Holding an arrow key: ViceHook passes key transitions only (no auto-repeat), so tick() repeats the held one itself,
// on the same schedule as the d-pad (repeatGap).
int g_heldVk = 0;
DWORD g_heldNext = 0, g_heldSince = 0;
bool g_heldAsyncSeen = false;  // GetAsyncKeyState has reported the key down during this hold, so its "up" can be trusted

Act arrowAct(DWORD vk) {
    switch (vk) {
        case VK_UP: case VK_NUMPAD8: return Act::Up;
        case VK_DOWN: case VK_NUMPAD2: return Act::Down;
        // Shift+Left/Right turn the fitting-room view, also on a row whose Left/Right pick a colour
        case VK_LEFT: case VK_NUMPAD4: return (GetAsyncKeyState(VK_SHIFT) & 0x8000) ? Act::TurnLeft : Act::Left;
        case VK_RIGHT: case VK_NUMPAD6: return (GetAsyncKeyState(VK_SHIFT) & 0x8000) ? Act::TurnRight : Act::Right;
        default: return Act::None;
    }
}

void repeatHeldKey() {
    if (!g_heldVk) return;
    const bool async = (GetAsyncKeyState(g_heldVk) & 0x8000) != 0;
    if (async) g_heldAsyncSeen = true;
    else if (g_heldAsyncSeen) { g_heldVk = 0; return; }  // released without a key-up reaching us (focus lost)
    const DWORD now = GetTickCount();
    const Act a = arrowAct(DWORD(g_heldVk));
    for (int i = 0; i < 3 && int(now - g_heldNext) >= 0; i++) {
        apply(a);
        if (!g_open) { g_heldVk = 0; return; }
        g_heldNext += repeatGap(a, now - g_heldSince);
    }
    if (int(now - g_heldNext) > 0) g_heldNext = now;  // a slow frame: don't burst to catch up
}

void onKey(DWORD vk, bool down, bool wasDown) {
    if (!down) {
        if (int(vk) == g_heldVk) g_heldVk = 0;
        return;
    }
    if (vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT) return;  // pads are read with getPadState
    g_padLast = false;
    if (g_open && g_capturing) {  // Settings > Menu key is waiting for the new key: it goes to tick(), nothing else
        if (!wasDown) g_captured = int(vk);
        return;
    }
    if (int(vk) == config::get().menuKey) {
        if (!wasDown) g_toggle = true;  // handled by tick(), on the script thread
        return;
    }
    if (!g_open) return;
    switch (vk) {
        case VK_UP: case VK_NUMPAD8: case VK_DOWN: case VK_NUMPAD2:
        case VK_LEFT: case VK_NUMPAD4: case VK_RIGHT: case VK_NUMPAD6:
            if (wasDown) return;  // a repeat, if any arrives: tick() repeats the held key itself
            g_queue.push_back(arrowAct(vk));
            g_heldVk = int(vk);
            g_heldSince = GetTickCount();
            g_heldNext = g_heldSince + 300;
            g_heldAsyncSeen = false;
            return;
        case VK_PRIOR: g_queue.push_back(Act::PageUp); return;
        case VK_NEXT: g_queue.push_back(Act::PageDown); return;
        case VK_RETURN: case VK_NUMPAD5: if (!wasDown) g_queue.push_back(Act::Accept); return;
        case VK_ESCAPE: case VK_NUMPAD0: if (!wasDown) g_queue.push_back(Act::Back); return;
        case VK_BACK: g_queue.push_back(Act::Erase); return;
        case VK_TAB: if (!wasDown) g_queue.push_back((GetKeyState(VK_SHIFT) & 0x8000) ? Act::PrevTab : Act::NextTab); return;
        case 'D':  // Ctrl+D stars the item (as a browser's bookmark key); D alone types into the search
            if (GetKeyState(VK_CONTROL) & 0x8000) { if (!wasDown) g_queue.push_back(Act::Favourite); return; }
            break;
        default: break;
    }
    if (g_tab == Tab::Browse) {
        char text[16] = {};
        const int n = keyToText(vk, text, sizeof text);
        if (n > 0 && n < int(sizeof text) && static_cast<unsigned char>(text[0]) >= 0x20) {
            g_typed.emplace_back(text, size_t(n));
        } else if (n <= 0 && !(GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000) &&
                   ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || vk == VK_SPACE)) {
            // keyToText typed nothing for a plain letter or digit (no layout answer): use the key itself
            g_typed.emplace_back(1, vk >= 'A' && vk <= 'Z' ? char(vk - 'A' + 'a') : char(vk));
        }
    }
}

void tick() {
    if (g_toggle.exchange(false)) {
        perf::Timer t("menu: open/close");
        if (g_open) closeMenu(); else openMenu();
    }
    {
        perf::Timer t("menu: pad");
        pollPad();
    }
    if (!g_open) return;
    g_framesOpen++;
    icons::requestDictionaries();  // the game's pictures the menu draws (until the game answers)
    if (const int vk = g_captured.exchange(0); vk && g_capturing) takeCapturedKey(vk);
    std::vector<Act> q;
    q.swap(g_queue);
    {
        perf::Timer t("menu: keys and search");
        for (Act a : q) {
            apply(a);
            if (!g_open) return;
        }
        repeatHeldKey();
        if (!g_typed.empty() && (g_actionItem || g_box.pick || unlock::working())) g_typed.clear();  // no search while these are up
        if (!g_typed.empty()) {
            for (const auto& text : g_typed) browse::type(text);
            g_typed.clear();
            g_sel[int(Tab::Browse)] = gates::blockReason().empty() ? 0 : 1;  // the search box
            g_scroll[int(Tab::Browse)] = 0;
        }
    }
    // a preview lasts while its item stays selected on the Browse or Unlocked tab: moving off it (or to another tab) restores
    if (const uint32_t previewed = preview::target(); previewed && !unlock::working()) {
        const bool onIt = listTab() && g_sel[int(g_tab)] >= 0 && pageRow(g_sel[int(g_tab)]).item == previewed;
        if (!onIt) preview::restore("moved off the item");
    }
    // hold to compare: X (pad) or Delete (keyboard; Home when Delete is the menu key) shows the player's own outfit while
    // held, then the preview again. Not Insert: that is ViceHook's reload key.
    preview::compare(!g_actionItem && !g_box.pick && listTab() && (g_padX || (GetAsyncKeyState(compareKey()) & 0x8000)));
    // the fitting-room view: on with a preview, kept while browsing on to the next item, off on another tab or when the
    // game gets busy
    {
        static uint32_t framedFor = 0;
        const uint32_t previewed = preview::target();
        if (previewed && previewed != framedFor) fitcam::start(fitcam::frameFor(previewed));
        framedFor = previewed;
        if (fitcam::on()) {
            if (!listTab()) fitcam::stop("another tab");
            else if (const std::string busy = game::busyReason(game::sample()); !busy.empty()) fitcam::stop(busy.c_str());
        }
        static int seenCamSeq = 0;
        int camSeq = 0;
        const std::string& camMsg = fitcam::notice(&camSeq);
        if (camSeq != seenCamSeq) {
            seenCamSeq = camSeq;
            if (!camMsg.empty()) flash("Fitting-room camera", camMsg, true);
        }
    }
    {
        static int seenSeq = 0;
        int seq = 0;
        bool warn = false;
        const char* title = "Preview";
        const std::string& msg = preview::message(&seq, &warn, &title);
        if (seq != seenSeq) {
            seenSeq = seq;
            if (!msg.empty()) flash(title, msg, warn);
        }
    }
    // the wardrobe: once after opening (if needed), then only when it may have changed (the lead switched, or an event)
    static DWORD lastTry = 0;
    if ((g_ownershipOnOpen && g_framesOpen > 2) ||
        (!g_ownershipOnOpen && GetTickCount() - lastTry > 3000 && catalog::ownershipNeedsRead())) {
        g_ownershipOnOpen = false;
        lastTry = GetTickCount();  // a read that fails (a load, a switch) is tried again at most every 3 s
        catalog::refreshOwnership();
    }
    if (!g_owner) blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV | VH_BLOCK_MOUSE);
    perf::Timer t(g_tab == Tab::Browse ? "menu: draw (Browse)" : g_tab == Tab::Status ? "menu: draw (Status)"
                  : g_tab == Tab::Settings ? "menu: draw (Settings)" : "menu: draw (Unlocked)");
    draw();
}

void close() { closeMenu(); }
bool isOpen() { return g_open; }

}  // namespace wu::menu
