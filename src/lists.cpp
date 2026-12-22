#include "lists.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_set>

#include "log.h"
#include "paths.h"

namespace wu::lists {
namespace {

constexpr size_t kRecentMax = 20;

std::vector<uint32_t> g_fav, g_recent;
std::unordered_set<uint32_t> g_favSet;
uint32_t g_version = 1;

std::vector<uint32_t> readFile(const wchar_t* name) {
    std::vector<uint32_t> out;
    FILE* f = nullptr;
    if (_wfopen_s(&f, paths::dataFile(name).c_str(), L"r") || !f) return out;
    char line[128];
    while (std::fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        char* end = nullptr;
        const unsigned long v = std::strtoul(line, &end, 16);
        if (end != line && v) out.push_back(uint32_t(v));
    }
    std::fclose(f);
    return out;
}

void writeFile(const wchar_t* name, const char* what, const std::vector<uint32_t>& items) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, paths::dataFile(name).c_str(), L"w") || !f) {
        log::important("Lists: couldn't write %s", what);
        return;
    }
    std::fprintf(f, "# VertixWardrobe: %s, one item key per line. Kept by the mod only; nothing here is in the game's save.\n", what);
    for (uint32_t k : items) std::fprintf(f, "%08X\n", k);
    std::fclose(f);
}

}  // namespace

void load() {
    g_fav = readFile(L"favourites.txt");
    g_favSet = std::unordered_set<uint32_t>(g_fav.begin(), g_fav.end());
    g_recent = readFile(L"recent.txt");
    if (g_recent.size() > kRecentMax) g_recent.resize(kRecentMax);
    g_version++;
    log::line("Lists: %zu favourite%s, %zu recently previewed", g_fav.size(), g_fav.size() == 1 ? "" : "s", g_recent.size());
}

bool favourite(uint32_t item) { return g_favSet.count(item) != 0; }

bool toggleFavourite(uint32_t item) {
    const bool now = !favourite(item);
    if (now) {
        g_fav.push_back(item);
        g_favSet.insert(item);
    } else {
        g_favSet.erase(item);
        for (size_t i = 0; i < g_fav.size(); i++)
            if (g_fav[i] == item) { g_fav.erase(g_fav.begin() + long(i)); break; }
    }
    g_version++;
    writeFile(L"favourites.txt", "favourites", g_fav);
    return now;
}

const std::vector<uint32_t>& favourites() { return g_fav; }

void addRecent(uint32_t item) {
    if (!g_recent.empty() && g_recent.front() == item) return;
    for (size_t i = 0; i < g_recent.size(); i++)
        if (g_recent[i] == item) { g_recent.erase(g_recent.begin() + long(i)); break; }
    g_recent.insert(g_recent.begin(), item);
    if (g_recent.size() > kRecentMax) g_recent.resize(kRecentMax);
    g_version++;
    writeFile(L"recent.txt", "items recently previewed, newest first", g_recent);
}

const std::vector<uint32_t>& recent() { return g_recent; }

int recentRank(uint32_t item) {
    for (size_t i = 0; i < g_recent.size(); i++)
        if (g_recent[i] == item) return int(i);
    return -1;
}

uint32_t version() { return g_version; }

}  // namespace wu::lists
