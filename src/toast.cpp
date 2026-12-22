#include "toast.h"

#include <mutex>
#include <vector>

#include "main.h"
#include "config.h"
#include "log.h"
#include "padicons.h"
#include "style.h"

namespace wu::toast {
namespace {

using namespace style;

struct Toast {
    Kind kind;
    std::string title, detail;
    ULONGLONG born, until;   // shown from BORN; leaves at UNTIL
    unsigned ms;
    float y = -1.f;          // drawn position, eased towards its place in the stack
    // fitted once (text widths cost a call each): the line as drawn, and the card's width, for SCALE
    float fittedFor = 0.f;
    std::string shownTitle, shownDetail;
    float w = 0.f;
    float detailX = 0.f;     // where the detail starts, from the text start
    // a detail with keys in it (keyToken, padToken): its pieces, drawn in a row when they fit (else shownDetail, as text)
    struct Seg { int kind; std::string s; float w; };  // kind 0 text, 1 keyboard key, 2 controller button
    std::vector<Seg> segs;
    bool drawSegs = false;
    int laidWithIcons = -1;  // padicons::ready() when laid out: the icons' widths differ from the keycaps'
};

std::mutex g_lock;
std::vector<Toast> g_toasts;  // newest first

constexpr size_t kMax = 4;
constexpr ULONGLONG kIn = 180, kOut = 220;
// sizes at scale 1, in overlay units (x: window width, y: window height). The card is 0.030 tall: about half the old
// two-line card (0.072), 32 px at 1080p and 43 px at 1440p; the text is 0.0145 (16 px at 1080p, 21 px at 1440p).
constexpr float kH = 0.030f, kText = 0.0145f, kPadX = 0.0070f, kDot = 0.0105f, kGap = 0.006f;
constexpr float kMaxW = 0.200f, kMinW = 0.070f, kMarginX = 0.014f, kMarginY = 0.030f;
// a card with keys in it may be this much wider (the keys can't be cut with "..."), and its keys' size
constexpr float kMaxWKeys = 0.260f, kKeyScale = 0.82f;
constexpr char kMark = '\x01';

std::vector<Toast::Seg> parse(const std::string& d) {
    std::vector<Toast::Seg> out;
    for (size_t at = 0;;) {
        const size_t a = d.find(kMark, at);
        if (a == std::string::npos) {
            if (at < d.size()) out.push_back({0, d.substr(at), 0.f});
            break;
        }
        if (a > at) out.push_back({0, d.substr(at, a - at), 0.f});
        const size_t b = d.find(kMark, a + 1);
        if (b == std::string::npos) { out.push_back({0, d.substr(a + 1), 0.f}); break; }
        const std::string tok = d.substr(a + 1, b - a - 1);  // "k:END" or "p:RB"
        if (tok.size() > 2 && tok[1] == ':') out.push_back({tok[0] == 'p' ? 2 : 1, tok.substr(2), 0.f});
        at = b + 1;
    }
    return out;
}
// the detail with its keys as their names
std::string plain(const std::string& d) {
    if (d.find(kMark) == std::string::npos) return d;
    std::string r;
    for (const auto& s : parse(d)) r += s.s;
    return r;
}

uint32_t colourOf(Kind k) {
    switch (k) {
    case Kind::Success: return kGood;
    case Kind::Warn: return kWarn;
    case Kind::Error: return kBad;
    default: return kInfo;
    }
}

// S cut to fit WIDTH, ending in "..." when cut (at a UTF-8 character boundary)
std::string fit(const std::string& s, float size, int font, float width) {
    if (s.empty() || textW(s, size, font) <= width) return s;
    const float dots = textW("...", size, font);
    if (dots >= width) return {};
    size_t lo = 0, hi = s.size();
    while (lo < hi) {  // the longest prefix that fits with the dots
        size_t mid = (lo + hi + 1) / 2;
        while (mid > lo && mid < s.size() && (static_cast<unsigned char>(s[mid]) & 0xC0) == 0x80) mid--;
        if (mid <= lo) break;
        if (textW(s.substr(0, mid), size, font) + dots <= width) lo = mid; else hi = mid - 1;
    }
    std::string out = s.substr(0, lo);
    while (!out.empty() && (out.back() == ' ' || out.back() == ',' || out.back() == ':')) out.pop_back();
    return out + "...";
}

void layout(Toast& t, float sc) {
    const int icons = padicons::ready() ? 1 : 0;
    if (t.fittedFor == sc && t.laidWithIcons == icons) return;
    t.fittedFor = sc;
    t.laidWithIcons = icons;
    const float size = kText * sc, padX = kPadX * sc, dotW = kDot * sc / kAspect, dotGap = 0.006f * sc;
    const float inner = kMaxW * sc - padX * 2.f - dotW - dotGap;
    const float sep = textW("  ", size, kFontUi);
    t.shownTitle = fit(t.title, size, kFontSemi, inner);
    const float titleW = textW(t.shownTitle, size, kFontSemi);
    t.shownDetail.clear();
    float used = titleW;
    t.detailX = titleW + sep;
    t.drawSegs = false;
    if (t.detail.find(kMark) != std::string::npos && t.shownTitle == t.title) {
        t.segs = parse(t.detail);
        float segsW = 0.f;
        for (auto& s : t.segs) {
            s.w = s.kind == 0 ? textW(s.s, size, kFontUi) : keycapWidth(s.s, s.kind == 2, kKeyScale * sc);
            segsW += s.w;
        }
        const float innerKeys = kMaxWKeys * sc - padX * 2.f - dotW - dotGap;
        if (titleW + sep + segsW <= innerKeys) {
            t.drawSegs = true;
            used += sep + segsW;
        }
    }
    const std::string detail = plain(t.detail);
    if (!t.drawSegs && !detail.empty() && t.shownTitle == t.title && inner - titleW - sep > textW("...", size, kFontUi) * 2.f) {
        t.shownDetail = fit(detail, size, kFontUi, inner - titleW - sep);
        if (!t.shownDetail.empty()) used += sep + textW(t.shownDetail, size, kFontUi);
    }
    t.w = padX * 2.f + dotW + dotGap + used;
    if (t.w < kMinW * sc) t.w = kMinW * sc;
}

}  // namespace

void push(Kind kind, std::string title, std::string detail) {
    // the full text always goes to the log: the card shows one line
    log::line("Notice (%s): %s%s%s", kind == Kind::Success ? "ok" : kind == Kind::Warn ? "warn" : kind == Kind::Error ? "error" : "info",
              title.c_str(), detail.empty() ? "" : ": ", plain(detail).c_str());
    const Config& c = config::get();
    if (!c.notify) return;
    const unsigned ms = (kind == Kind::Warn || kind == Kind::Error) ? c.notifyErrorMs : c.notifyMs;
    const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> l(g_lock);
    for (auto& t : g_toasts) {
        if (t.title == title && t.detail == detail && t.until > now) {
            t.until = now + ms;
            t.ms = ms;
            t.kind = kind;
            return;
        }
    }
    Toast t{kind, std::move(title), std::move(detail), now, now + ms, ms};
    g_toasts.insert(g_toasts.begin(), std::move(t));
    if (g_toasts.size() > kMax) {
        Toast& old = g_toasts.back();  // the oldest leaves at once (it fades out)
        if (old.until > now) old.until = now;
    }
}

std::string keyToken(const std::string& name) { return std::string(1, kMark) + "k:" + name + kMark; }
std::string padToken(const std::string& name) { return std::string(1, kMark) + "p:" + name + kMark; }

void clear() {
    std::lock_guard<std::mutex> l(g_lock);
    g_toasts.clear();
}

void draw() {
    std::lock_guard<std::mutex> l(g_lock);
    if (g_toasts.empty()) return;
    const ULONGLONG now = GetTickCount64();
    for (size_t i = g_toasts.size(); i-- > 0;)
        if (now > g_toasts[i].until + kOut) g_toasts.erase(g_toasts.begin() + long(i));
    while (g_toasts.size() > kMax + 2) g_toasts.pop_back();
    if (g_toasts.empty()) return;

    const Config& c = config::get();
    const float sc = c.notifyScale;
    const float h = kH * sc, size = kText * sc, padX = kPadX * sc, dot = kDot * sc, r = h * 0.30f;
    // top_right and top_center stack downwards from the top; the bottom ones upwards. The menu is on the left and the
    // fitting-room view in the middle right; the game's minimap is assumed to be bottom left, where none goes.
    const bool bottom = c.notifyPos == 2 || c.notifyPos == 3;
    const bool centre = c.notifyPos == 1 || c.notifyPos == 3;
    float slot = bottom ? 1.f - kMarginY - h : kMarginY;
    for (auto& t : g_toasts) {
        layout(t, sc);
        if (t.y < 0.f) t.y = slot;
        t.y += (slot - t.y) * 0.25f;  // ease into its place when one above appears or leaves

        const float in = ease(float(now - t.born) / float(kIn));
        const float out = now > t.until ? ease(float(now - t.until) / float(kOut)) : 0.f;
        const float k = in * (1.f - out);
        const float slide = (1.f - k) * 0.020f;
        const float x = centre ? 0.5f - t.w * 0.5f : 1.f - kMarginX - t.w + slide;
        const float y = t.y + (centre ? (bottom ? slide : -slide) : 0.f);
        const uint32_t col = colourOf(t.kind);

        rect(x, y, t.w, h, fade(0x10131AEBu, k), r);
        outline(x, y, t.w, h, fade(0xFFFFFF1Au, k), r, 0.0010f);
        const float cy = y + h * 0.5f;
        const float dx = x + padX + dot * 0.5f / kAspect;
        circle(dx, cy, dot, fade(alpha(col, 0x40), k));
        circle(dx, cy, dot * 0.55f, fade(col, k));
        if (k > 0.4f) {  // text only once mostly in (text has no alpha of its own to fade with)
            const float tx = x + padX + dot / kAspect + 0.006f * sc;
            const float ty = cy - size * 0.62f;
            text(t.shownTitle, tx, ty, size, fade(kInk, k), 0, kFontSemi);
            if (t.drawSegs) {
                float sx = tx + t.detailX;
                for (const auto& s : t.segs) {
                    if (s.kind == 0) text(s.s, sx, ty, size, fade(kInk2, k), 0, kFontUi);
                    else keycap(s.s, sx, cy, s.kind == 2, kKeyScale * sc, k);
                    sx += s.w;
                }
            } else if (!t.shownDetail.empty()) {
                text(t.shownDetail, tx + t.detailX, ty, size, fade(kInk2, k), 0, kFontUi);
            }
        }
        // the time left: a hairline along the bottom edge
        if (now < t.until && t.ms) {
            const float left = float(t.until - now) / float(t.ms);
            rect(x + r * 0.5f, y + h - 0.0018f, (t.w - r) * (left > 1.f ? 1.f : left), 0.0012f, fade(alpha(col, 0x80), k), 0.0006f);
        }
        slot += bottom ? -(h + kGap * sc) : (h + kGap * sc);
    }
}

}  // namespace wu::toast
