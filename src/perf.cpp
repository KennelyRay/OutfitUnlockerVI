#include "perf.h"

#include <windows.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "common.h"
#include "log.h"

namespace wu::perf {
namespace {

std::vector<std::pair<const char*, double>> g_steps;  // this frame
DWORD g_lastLog = 0;
int g_suppressed = 0;
double g_worst = 0;
std::string g_worstText;
int g_slowFrames = 0;

double freqMs() {
    static const double f = [] {
        LARGE_INTEGER q;
        QueryPerformanceFrequency(&q);
        return double(q.QuadPart) / 1000.0;
    }();
    return f;
}
long long now() {
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart;
}

}  // namespace

Timer::Timer(const char* step) : step_(step), t0_(now()) {}
Timer::~Timer() { add(step_, double(now() - t0_) / freqMs()); }

void add(const char* step, double ms) {
    for (auto& s : g_steps)
        if (s.first == step) { s.second += ms; return; }
    g_steps.emplace_back(step, ms);
}

void endFrame(const char* where) {
    double total = 0;
    for (const auto& s : g_steps) total += s.second;
    if (total > kSlowMs) {
        std::sort(g_steps.begin(), g_steps.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        std::string text;
        for (const auto& s : g_steps) {
            if (s.second < 0.5) break;
            text += format("%s%s %.1f", text.empty() ? "" : ", ", s.first, s.second);
        }
        g_slowFrames++;
        if (total > g_worst) { g_worst = total; g_worstText = text; }
        if (GetTickCount() - g_lastLog >= 2000) {
            log::line("Perf: slow frame (%s) %.1f ms: %s%s", where, total, text.c_str(),
                      g_suppressed ? format(" (%d more slow frames since the last line)", g_suppressed).c_str() : "");
            g_lastLog = GetTickCount();
            g_suppressed = 0;
        } else {
            g_suppressed++;
        }
    }
    g_steps.clear();
}

void summary(const char* where) {
    if (g_slowFrames)
        log::line("Perf: %s: %d slow frames (over %.0f ms); worst %.1f ms: %s", where, g_slowFrames, kSlowMs, g_worst,
                  g_worstText.c_str());
    else
        log::line("Perf: %s: no frame over %.0f ms", where, kSlowMs);
    g_worst = 0;
    g_worstText.clear();
    g_slowFrames = 0;
}

}  // namespace wu::perf
