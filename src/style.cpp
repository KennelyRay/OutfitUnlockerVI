#include "style.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <tuple>

#include "main.h"
#include "padicons.h"

namespace wu::style {

uint32_t alpha(uint32_t rgba, uint32_t a) { return (rgba & 0xFFFFFF00u) | (a & 0xFFu); }
uint32_t fade(uint32_t rgba, float k) {
    if (k < 0.f) k = 0.f;
    if (k > 1.f) k = 1.f;
    const uint32_t a = uint32_t(float(rgba & 0xFFu) * k + 0.5f);
    return (rgba & 0xFFFFFF00u) | (a ? a : 0u);
}

void rect(float x, float y, float w, float h, uint32_t rgba, float radius) {
    if (w <= 0.f || h <= 0.f || !(rgba & 0xFFu)) return;
    if (radius <= 0.f) drawRect(x, y, w, h, rgba);
    else drawGradient(x, y, w, h, rgba, rgba, 0, radius, 0.f);
}
void vgrad(float x, float y, float w, float h, uint32_t top, uint32_t bottom, float radius) {
    if (w <= 0.f || h <= 0.f) return;
    drawGradient(x, y, w, h, top, bottom, 0, radius, 0.f);
}
void hgrad(float x, float y, float w, float h, uint32_t left, uint32_t right, float radius) {
    if (w <= 0.f || h <= 0.f) return;
    drawGradient(x, y, w, h, left, right, 1, radius, 0.f);
}
void outline(float x, float y, float w, float h, uint32_t rgba, float radius, float line) {
    if (w <= 0.f || h <= 0.f || !(rgba & 0xFFu)) return;
    drawGradient(x, y, w, h, rgba, rgba, 0, radius, line);
}
void circle(float cx, float cy, float d, uint32_t rgba) {
    const float w = d / kAspect;
    rect(cx - w * 0.5f, cy - d * 0.5f, w, d, rgba, d * 0.5f);
}

float textW(const std::string& s, float size, int font) {
    if (s.empty()) return 0.f;
    return font == kFontUi ? getTextWidth(s.c_str(), size) : getTextWidthFont(s.c_str(), size, font);
}
void text(const std::string& s, float x, float y, float size, uint32_t rgba, int align, int font) {
    if (s.empty()) return;
    if (font == kFontUi) drawText(s.c_str(), x, y, size, rgba, align);
    else drawTextFont(s.c_str(), x, y, size, rgba, align, font);
}

namespace {
constexpr float kPillPadX = 0.0060f;
}

float pillWidth(const std::string& s, float size) { return textW(s, size, kFontSemi) + kPillPadX * 2.f; }

float pill(const std::string& s, float xRight, float cy, uint32_t colour, float size) {
    const float w = pillWidth(s, size);
    const float h = size * 1.55f;
    const float x = xRight - w, y = cy - h * 0.5f;
    rect(x, y, w, h, alpha(colour, 0x2E), h * 0.5f);
    outline(x, y, w, h, alpha(colour, 0x40), h * 0.5f, 0.0010f);
    text(s, x + w * 0.5f, cy - size * 0.56f, size, colour, 1, kFontSemi);
    return w;
}

namespace {
constexpr float kCapSize = 0.0125f, kCapH = 0.0215f;
// arrows and other non-ASCII keys in Segoe UI (Bahnschrift may lack them)
int capFont(const std::string& k) {
    for (unsigned char c : k) if (c >= 0x80) return kFontUi;
    return kFontSemi;
}
uint32_t padColour(const std::string& k) {
    if (k == "A") return 0x3FB950FFu;
    if (k == "B") return 0xE5534BFFu;
    if (k == "X") return 0x4C8DF6FFu;
    if (k == "Y") return 0xE3B341FFu;
    return 0;
}

// the game's button icons are drawn a little taller than a keycap: they carry their own outline
constexpr float kIconH = 0.0250f;

// the drawn keycap (and a pad face button as a coloured disc), at scale S
float capWidth(const std::string& key, bool pad, float s) {
    if (pad && padColour(key)) return kCapH * s / kAspect;
    return std::max(kCapH * s / kAspect, textW(key, kCapSize * s, capFont(key)) + 0.010f * s);
}
float cap(const std::string& key, float x, float cy, bool pad, float s, float k) {
    const float w = capWidth(key, pad, s), ch = kCapH * s, size = kCapSize * s;
    if (const uint32_t c = pad ? padColour(key) : 0) {
        circle(x + w * 0.5f, cy, ch, fade(c, k));
        text(key, x + w * 0.5f, cy - size * 0.58f, size, fade(0x0B0D12FFu, k), 1, kFontBrand);
        return w;
    }
    const float y = cy - ch * 0.5f, r = 0.0045f * s;
    vgrad(x, y, w, ch, fade(0xFFFFFF26u, k), fade(0xFFFFFF14u, k), r);
    outline(x, y, w, ch, fade(0xFFFFFF22u, k), r, 0.0010f);
    text(key, x + w * 0.5f, cy - size * 0.60f, size, fade(kInk, k), 1, capFont(key));
    return w;
}
}  // namespace

float keycapWidth(const std::string& key, bool pad, float scale) {
    padicons::Btn b;
    if (pad && padicons::fromName(key, b)) {
        if (const float w = padicons::width(b, kIconH * scale)) return w;
        return capWidth(padicons::fallbackText(b), true, scale);
    }
    return capWidth(key, pad, scale);
}

float keycap(const std::string& key, float x, float cy, bool pad, float scale, float opacity) {
    padicons::Btn b;
    if (pad && padicons::fromName(key, b)) {
        if (const float w = padicons::draw(b, x, cy, kIconH * scale, opacity)) return w;
        return cap(padicons::fallbackText(b), x, cy, true, scale, opacity);
    }
    return cap(key, x, cy, pad, scale, opacity);
}


void toggle(bool on, float xRight, float cy) {
    const float h = 0.0190f, w = h * 1.85f / kAspect;
    const float x = xRight - w, y = cy - h * 0.5f;
    if (on) hgrad(x, y, w, h, kAccentA, kAccentB, h * 0.5f);
    else {
        rect(x, y, w, h, 0xFFFFFF1Cu, h * 0.5f);
        outline(x, y, w, h, 0xFFFFFF26u, h * 0.5f, 0.0010f);
    }
    const float d = h * 0.74f, dw = d / kAspect, inset = (h - d) * 0.5f / kAspect;
    circle(on ? x + w - inset - dw * 0.5f : x + inset + dw * 0.5f, cy, d, on ? 0xFFFFFFFFu : 0xC9CED6FFu);
}

void chevron(float cx, float cy, float s, int dir, uint32_t rgba) {
    const float sx = s / kAspect, t = 0.0018f;
    if (dir == 2) {  // down
        drawLine(cx - sx, cy - s * 0.5f, cx, cy + s * 0.5f, t, rgba);
        drawLine(cx, cy + s * 0.5f, cx + sx, cy - s * 0.5f, t, rgba);
        return;
    }
    const float d = dir < 0 ? -1.f : 1.f;
    drawLine(cx - sx * 0.5f * d, cy - s, cx + sx * 0.5f * d, cy, t, rgba);
    drawLine(cx + sx * 0.5f * d, cy, cx - sx * 0.5f * d, cy + s, t, rgba);
}

int textStyle(float size, uint32_t rgba, int fit, int font, float lineSpacing, int align) {
    static std::map<std::tuple<float, uint32_t, int, int, float, int>, int> made;
    const auto key = std::make_tuple(size, rgba, fit, font, lineSpacing, align);
    if (const auto it = made.find(key); it != made.end()) return it->second;
    VhTextStyle st;
    std::memset(&st, 0, sizeof st);
    st.size = sizeof(VhTextStyle);
    st.font = font;
    st.textSize = size;
    st.rgba = rgba;
    st.fit = fit;
    st.lineSpacing = lineSpacing;
    st.align = align;
    const int id = textStyleCreate(&st);
    made[key] = id;
    return id;
}

float ease(float t) {
    if (t <= 0.f) return 0.f;
    if (t >= 1.f) return 1.f;
    const float u = 1.f - t;
    return 1.f - u * u * u;
}

}  // namespace wu::style

namespace wu::style {
void blurPanel(float x, float y, float w, float h, float radius, float strength, uint32_t tint) {
    if (w <= 0.f || h <= 0.f) return;
    const float rx = radius / kAspect;
    if (h > radius * 2.f) drawBlur(x, y + radius, w, h - radius * 2.f, strength, tint);
    if (w > rx * 2.f) {
        drawBlur(x + rx, y, w - rx * 2.f, radius, strength, tint);
        drawBlur(x + rx, y + h - radius, w - rx * 2.f, radius, strength, tint);
    }
}
}  // namespace wu::style
