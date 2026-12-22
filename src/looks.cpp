#include "looks.h"

#include <windows.h>

#include <cstdio>

#include "common.h"
#include "log.h"
#include "paths.h"

namespace wu::looks {
namespace {

std::vector<Look> g_looks;
bool g_loaded = false;

std::wstring filePath() { return paths::dataFile(L"looks.txt"); }

uint64_t nowFt() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return uint64_t(ft.dwHighDateTime) << 32 | ft.dwLowDateTime;
}

std::string keyHex(const preview::WornPiece& p) {
    std::string s;
    for (uint8_t b : p.key) s += format("%02X", b);
    return s;
}

bool save() {
    FILE* f = nullptr;
    if (_wfopen_s(&f, filePath().c_str(), L"w") || !f) {
        log::line("Looks: couldn't write looks.txt");
        return false;
    }
    std::fprintf(f, "# VertixWardrobe: looks saved in the menu (Looks tab). Not part of the game's save or its Saved Outfits.\n"
                    "# look=<lead 1 Jason, 2 Lucia> <saved, FILETIME> <name>   (the name can be edited here)\n"
                    "# piece=<item> <slot> <has key> <worn key, 24 hex digits>\n");
    for (const auto& l : g_looks) {
        std::fprintf(f, "look=%d %llu %s\n", l.lead, (unsigned long long)l.at, l.name.c_str());
        for (const auto& p : l.pieces)
            std::fprintf(f, "piece=%08X %08X %d %s\n", p.item, p.category, p.hasKey ? 1 : 0, keyHex(p).c_str());
    }
    std::fclose(f);
    return true;
}

}  // namespace

void load() {
    if (g_loaded) return;
    g_loaded = true;
    FILE* f = nullptr;
    if (_wfopen_s(&f, filePath().c_str(), L"r") || !f) return;
    char line[512];
    while (std::fgets(line, sizeof line, f)) {
        int lead = 0, used = 0;
        unsigned long long at = 0;
        unsigned item = 0, cat = 0;
        int hasKey = 0;
        char hex[32] = {};
        if (sscanf_s(line, "look=%d %llu %n", &lead, &at, &used) >= 2 && used > 0) {
            Look l;
            l.lead = lead == 2 ? 2 : 1;
            l.at = at;
            l.name = line + used;
            while (!l.name.empty() && (l.name.back() == '\n' || l.name.back() == '\r' || l.name.back() == ' ')) l.name.pop_back();
            if (l.name.empty()) l.name = "Look";
            g_looks.push_back(l);
        } else if (!g_looks.empty() &&
                   sscanf_s(line, "piece=%x %x %d %31s", &item, &cat, &hasKey, hex, unsigned(sizeof hex)) == 4) {
            preview::WornPiece p;
            p.item = item;
            p.category = cat;
            p.hasKey = hasKey != 0 && std::strlen(hex) == 24;
            for (size_t i = 0; p.hasKey && i < 12; i++) {
                const char b[3] = {hex[i * 2], hex[i * 2 + 1], 0};
                p.key[i] = uint8_t(std::strtoul(b, nullptr, 16));
            }
            g_looks.back().pieces.push_back(p);
        }
    }
    std::fclose(f);
    log::line("Looks: looks.txt has %zu saved look%s", g_looks.size(), g_looks.size() == 1 ? "" : "s");
}

const std::vector<Look>& all() { return g_looks; }

std::string nextName(int lead) {
    for (int n = 1;; n++) {
        const std::string name = format("Look %d", n);
        bool used = false;
        for (const auto& l : g_looks) used = used || (l.lead == lead && l.name == name);
        if (!used) return name;
    }
}

bool add(Look look) {
    look.at = nowFt();
    log::line("Looks: saved %s for %s: %zu pieces", look.name.c_str(), look.lead == 1 ? "Jason" : "Lucia", look.pieces.size());
    g_looks.push_back(std::move(look));
    return save();
}

bool replace(size_t index, std::vector<preview::WornPiece> pieces) {
    if (index >= g_looks.size()) return false;
    g_looks[index].pieces = std::move(pieces);
    g_looks[index].at = nowFt();
    log::line("Looks: replaced %s with what %s wears now: %zu pieces", g_looks[index].name.c_str(),
              g_looks[index].lead == 1 ? "Jason" : "Lucia", g_looks[index].pieces.size());
    return save();
}

bool remove(size_t index) {
    if (index >= g_looks.size()) return false;
    log::line("Looks: deleted %s", g_looks[index].name.c_str());
    g_looks.erase(g_looks.begin() + ptrdiff_t(index));
    return save();
}

std::string when(uint64_t at) {
    FILETIME utc, local;
    utc.dwLowDateTime = DWORD(at);
    utc.dwHighDateTime = DWORD(at >> 32);
    SYSTEMTIME st;
    if (!at || !FileTimeToLocalFileTime(&utc, &local) || !FileTimeToSystemTime(&local, &st)) return "?";
    static const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return format("%s %u, %02u:%02u", kMonths[(st.wMonth + 11) % 12], st.wDay, st.wHour, st.wMinute);
}

}  // namespace wu::looks
