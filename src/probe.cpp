#include "probe.h"
#include "toast.h"

#include <atomic>

#include "catalog.h"
#include "common.h"
#include "config.h"
#include "game_state.h"
#include "gates.h"
#include "log.h"
#include "natives.h"
#include "paths.h"
#include "runner.h"

namespace wu::probe {
namespace {

std::atomic<bool> g_request{false};
std::atomic<bool> g_running{false};
std::atomic<bool> g_cashRequest{false};
bool g_registered = false;

int countEntries(const std::string& json) {
    int n = 0;
    for (size_t p = json.find("\"kind\""); p != std::string::npos; p = json.find("\"kind\"", p + 6)) n++;
    return n;
}

// catalogGet returns 0 while vicerpf builds the files (a few seconds on first use): wait up to 90 s.
std::string catalog(const char* kind, std::string& error) {
    for (int tries = 0; tries < 180; tries++) {
        const int len = catalogGet(kind, nullptr, 0);
        if (len > 0) {
            std::string out(size_t(len) + 1, '\0');
            const int got = catalogGet(kind, out.data(), len + 1);
            if (got > 0 && got <= len) { out.resize(size_t(got)); return out; }
        } else if (len < 0) {
            char buf[512] = {};
            catalogGetError(buf, sizeof buf);
            error = buf[0] ? buf : "unknown kind or catalogue build failed";
            return {};
        }
        WAIT(500);
    }
    error = "catalogue still being built after 90 s";
    return {};
}

void writeFile(const std::wstring& path, const std::string& text) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) { log::line("Probe: could not write %s", narrow(path).c_str()); return; }
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
}

void run() {
    log::important("Probe: start (read only: nothing in the game is changed)");
    if (config::get().dumpCatalog) CreateDirectoryW((paths::data() + L"\\probe").c_str(), nullptr);
    const auto& g = gates::get();
    log::line("Probe: build=%s hook=%s layer=\"%s\" runner=%s", g.buildName.c_str(), versionText(g.hookVersion).c_str(),
              runner::info().layer.c_str(), runner::info().name.c_str());
    char pat[1024] = {};
    getPatterns(pat, sizeof pat);
    log::line("Probe: engine patterns: %s", pat);

    // Character, state, money
    const auto& s = game::sample(true);
    log::line("Probe: player valid=%d character=%s (%s)", s.playerValid, game::leadName(s.lead), hex32(s.characterHash).c_str());
    log::line("Probe: flowRead=%d missionFlow=%d missionEvent=%d switching=%d loading=%d fadedOut=%d", s.flowRead,
              s.missionFlow, s.missionEvent, s.switching, s.loading, s.fadedOut);
    log::line("Probe: money wallet=%lld stash=%lld checking=%lld savings=%lld", (long long)moneyGet(VH_MONEY_WALLET),
              (long long)moneyGet(VH_MONEY_STASH), (long long)moneyGet(VH_MONEY_CHECKING), (long long)moneyGet(VH_MONEY_SAVINGS));
    log::line("Probe: IS_PLAYER_ONLINE=%d autosaveRunning=%d", PLAYER::IS_PLAYER_ONLINE(), autosaveRunning());

    // Ownership as the game holds it (test T2: compare with the in-game wardrobe)
    const Ped me = PLAYER::PLAYER_PED_ID();
    const int owned = wardrobeItems(me, nullptr, 0);
    log::line("Probe: wardrobeItems(player) = %d", owned);
    if (owned > 0) {
        std::vector<uint32_t> keys(static_cast<size_t>(owned));
        const int got = wardrobeItems(me, keys.data(), owned);
        std::string first;
        for (int i = 0; i < got && i < 20; i++) first += hex32(keys[size_t(i)]) + " ";
        log::line("Probe: first owned keys: %s", first.c_str());
        if (got > 0) log::line("Probe: itemCount(first owned) = %d (expect 1 or more)", itemCount(me, keys[0]));
        if (config::get().dumpCatalog) {
            std::string list;
            for (int i = 0; i < got; i++) list += hex32(keys[size_t(i)]) + "\n";
            writeFile(paths::data() + L"\\probe\\owned_" + widen(game::leadName(s.lead)) + L".txt", list);
        }
    }
    VhWornKey worn[64];
    const int nWorn = pedWornKeys(me, worn, 64);
    log::line("Probe: pedWornKeys(player) = %d pieces worn", nWorn);
    for (int i = 0; i < nWorn && i < 64; i++)
        log::line("Probe:   worn item %s category %s hasKey=%u", hex32(worn[i].item).c_str(), hex32(worn[i].category).c_str(),
                  worn[i].hasKey);

    // The game's catalogues (test T3)
    for (const char* kind : {"clothing", "shopitem", "kit"}) {
        std::string err;
        const std::string json = catalog(kind, err);
        if (json.empty()) { log::line("Probe: catalogGet(\"%s\") failed: %s", kind, err.c_str()); continue; }
        log::line("Probe: catalogGet(\"%s\") = %d entries, %zu bytes", kind, countEntries(json), json.size());
        log::line("Probe:   sample: %.300s", json.c_str());
        if (config::get().dumpCatalog) writeFile(paths::data() + L"\\probe\\catalog_" + widen(kind) + L".json", json);
    }

    // Save folders (test T6): newest file in each candidate, so a pause-menu save shows as a new timestamp
    for (const auto& d : runner::info().saveDirs) {
        if (!d.exists) continue;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((d.path + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        std::wstring newest;
        FILETIME best{};
        int count = 0;
        do {
            if (fd.cFileName[0] == L'.') continue;
            count++;
            if (CompareFileTime(&fd.ftLastWriteTime, &best) > 0) { best = fd.ftLastWriteTime; newest = fd.cFileName; }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        SYSTEMTIME st{};
        FileTimeToSystemTime(&best, &st);
        log::line("Probe: save folder %s: %d entries, newest \"%s\" %04u-%02u-%02u %02u:%02u:%02u UTC", narrow(d.path).c_str(),
                  count, narrow(newest).c_str(), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    }

    // The merged catalog as the menu sees it (stage 3 test 3.x): one line per item
    if (config::get().dumpCatalog && catalog::ready()) {
        std::string tsv = "key\tcategory\tfit\tpaid\tsources\tunlock_flags\tawards\tmeta_flags\tid\tname\n";
        const auto& cats = catalog::categories();
        for (const auto& it : catalog::items()) {
            tsv += format("%08X\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%s\t%s\n", it.key,
                          it.category < cats.size() ? cats[it.category].name.c_str() : "?", int(it.fit), int(it.paid),
                          int(it.sources), int(it.unlockFlags), int(it.awards), int(it.metaFlags), it.id.c_str(), it.name.c_str());
        }
        writeFile(paths::data() + L"\\probe\\catalog_merged.tsv", tsv);
        log::line("Probe: wrote probe\\catalog_merged.tsv (%zu items)", catalog::items().size());
    }

    char keys[4096] = {};
    inputClaimsText(keys, sizeof keys);
    log::line("Probe: keys in use (ViceHook's list):\n%s", keys);
    log::important("Probe: done. Findings are in %s", narrow(log::path()).c_str());
    toast::push(toast::Kind::Info, "Probe finished", "see VertixWardrobe.log");
}

// The cash test (TEST-CHECKLIST 7.25-7.27): whether moneyGet reads the wallet and moneyAdd takes money out and pays it
// back as ViceHook documents (main.h: "a negative AMOUNT takes it out the way the game takes it (FALSE when the wallet
// has less)"), before Legit Unlock relies on them. Takes $2, gives $1 back: the player ends $1 down, which a save and a
// restart then show whether a charge stays.
int64_t walletAfter(int64_t expect) {
    int64_t now = moneyGet(VH_MONEY_WALLET);
    for (int i = 0; i < 20 && now != expect; i++) { WAIT(100); now = moneyGet(VH_MONEY_WALLET); }  // up to 2 s to settle
    return now;
}

void runCash() {
    const auto fail = [](const std::string& why) {
        log::important("Cash test: not run: %s", why.c_str());
        toast::push(toast::Kind::Warn, "Cash test not run", why);
    };
    if (const std::string block = gates::blockReason(); !block.empty()) return fail(block);
    const auto& s = game::sample(true);
    if (const std::string busy = game::busyReason(s); !busy.empty()) return fail(busy);
    const int64_t w0 = moneyGet(VH_MONEY_WALLET);
    log::important("Cash test: %s's wallet reads $%lld (stash $%lld, checking $%lld)", game::leadName(s.lead), (long long)w0,
                   (long long)moneyGet(VH_MONEY_STASH), (long long)moneyGet(VH_MONEY_CHECKING));
    if (w0 < 0) return fail("the wallet can't be read on this build (moneyGet gave -1; ViceHook.log says why)");
    if (w0 < 2) return fail(format("it needs at least $2 cash on hand; the wallet reads $%lld", (long long)w0));

    const BOOL took = moneyAdd(VH_MONEY_WALLET, -2);
    const int64_t w1 = walletAfter(w0 - 2);
    log::important("Cash test: moneyAdd(wallet, -2) returned %d; wallet $%lld -> $%lld (expected $%lld)", took, (long long)w0,
                   (long long)w1, (long long)(w0 - 2));
    const BOOL gave = moneyAdd(VH_MONEY_WALLET, 1);
    const int64_t w2 = walletAfter(w0 - 1);
    log::important("Cash test: moneyAdd(wallet, +1) returned %d; wallet $%lld -> $%lld (expected $%lld)", gave, (long long)w1,
                   (long long)w2, (long long)(w0 - 1));

    const bool takeOk = took && w1 == w0 - 2, giveOk = gave && w2 == w1 + 1;
    if (takeOk && giveOk) {
        log::important("Cash test: PASSED. Expect $%lld on the HUD, and the same after a save and a restart", (long long)w2);
        toast::push(toast::Kind::Success, "Cash test passed",
                    format("$%lld -> $%lld (took $2, gave $1 back)", (long long)w0, (long long)w2));
    } else {
        log::important("Cash test: FAILED (take %s, give back %s). Legit Unlock stays off", takeOk ? "ok" : "wrong",
                       giveOk ? "ok" : "wrong");
        toast::push(toast::Kind::Error, "Cash test failed",
                    format("wallet $%lld -> $%lld -> $%lld; expected $%lld then $%lld (send the logs)",
                           (long long)w0, (long long)w1, (long long)w2, (long long)(w0 - 2), (long long)(w0 - 1)));
    }
}

void probeMain() {
    for (;;) {
        if (g_request.exchange(false)) {
            g_running = true;
            if (!gates::get().online) run();
            else log::important("Probe: skipped (online session detected)");
            g_running = false;
        }
        if (g_cashRequest.exchange(false)) {
            g_running = true;
            runCash();
            g_running = false;
        }
        WAIT(100);
    }
}

}  // namespace

void start(void* module) {
    if (g_running) return;
    if (!g_registered) {
        scriptRegisterAdditionalThread(static_cast<HMODULE>(module), probeMain);
        g_registered = true;
    }
    g_request = true;
}

void cashTest(void* module) {
    if (g_running) return;
    if (!g_registered) {
        scriptRegisterAdditionalThread(static_cast<HMODULE>(module), probeMain);
        g_registered = true;
    }
    g_cashRequest = true;
}

bool running() { return g_running || g_request || g_cashRequest; }

}  // namespace wu::probe
