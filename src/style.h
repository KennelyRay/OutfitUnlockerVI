// VertixWardrobe's look: colours, fonts and the small drawn pieces the menu and the toasts are made of (rounded
// cards, pills, keycaps, a switch). Everything is in ViceHook overlay units: x and widths are fractions of the window's
// width, y, heights, text sizes and corner radii fractions of its height. ViceHook has no window-size call, so a 16:9
// window is assumed where a round shape needs both (kAspect).
#pragma once
#include <cstdint>
#include <string>

namespace wu::style {

constexpr float kAspect = 16.f / 9.f;

// fonts (ViceHook's drawTextFont numbers)
constexpr int kFontUi = 0;     // Segoe UI SemiBold
constexpr int kFontBrand = 2;  // Bahnschrift Bold Condensed
constexpr int kFontSemi = 3;   // Bahnschrift SemiBold SemiCondensed
constexpr int kFontLight = 4;  // Bahnschrift Light

// colours, 0xRRGGBBAA
constexpr uint32_t kPanelTop = 0x14171FF0u, kPanelBottom = 0x0B0D12F5u, kBlurTint = 0x080A0E70u;
constexpr uint32_t kHairline = 0xFFFFFF14u, kCard = 0xFFFFFF0Au, kCardLine = 0xFFFFFF12u, kTrack = 0xFFFFFF0Fu;
constexpr uint32_t kInk = 0xF4F6FAFFu, kInk2 = 0xA9B1BFFFu, kInk3 = 0x6C7585FFu;
constexpr uint32_t kAccentA = 0xFF3D8BFFu, kAccentB = 0xFF8A3DFFu, kAccent = 0xFF5C79FFu;  // Vice sunset, pink to orange
constexpr uint32_t kGood = 0x4ADE80FFu, kWarn = 0xFBBF24FFu, kBad = 0xF87171FFu, kInfo = 0x60A5FAFFu,
                   kViolet = 0xA78BFAFFu, kJason = 0x60A5FAFFu, kLucia = 0xF472B6FFu;
constexpr uint32_t kSelect = 0xFFFFFF12u;

// The menu's size and place (Settings > Menu look). While a view is set, everything drawn through these helpers is
// scaled by S around (AX, AY), then moved by (DX, DY). Layout is still worked out in the menu's own units, and textW,
// pillWidth and keycapWidth answer in those units. The menu sets it for its own drawing only: notifications never scale.
void setView(float ax, float ay, float s, float dx, float dy);
void clearView();
float viewScale();  // 1 without a view
// ViceHook's drawing calls, through the view, for the menu's own direct uses
void clip(float x, float y, float w, float h);  // clipBegin
void unclip();                                   // clipEnd
void line(float x1, float y1, float x2, float y2, float width, uint32_t rgba);
void styled(const char* utf8, float x, float y, float w, float h, int style);  // drawTextStyled (STYLE from textStyle)
void image(int texture, float x, float y, float w, float h, float opacity);
void imagePart(int texture, float sx, float sy, float sw, float sh, float x, float y, float w, float h, float opacity);

uint32_t alpha(uint32_t rgba, uint32_t a);    // the same colour with alpha A (0..255)
uint32_t fade(uint32_t rgba, float k);        // alpha times K (0..1)

void rect(float x, float y, float w, float h, uint32_t rgba, float radius = 0.f);
void vgrad(float x, float y, float w, float h, uint32_t top, uint32_t bottom, float radius = 0.f);
void hgrad(float x, float y, float w, float h, uint32_t left, uint32_t right, float radius = 0.f);
void outline(float x, float y, float w, float h, uint32_t rgba, float radius, float line = 0.0012f);
void circle(float cx, float cy, float d, uint32_t rgba);  // D tall, centred on CX, CY
// The game blurred behind a rounded panel (drawBlur), its corners left out so no square edge shows past the panel's
// rounding. Only the tint shows unless ViceHook draws in the game's frame (ViceHook.ini [overlay] in_frame=1).
void blurPanel(float x, float y, float w, float h, float radius, float strength, uint32_t tint);

float textW(const std::string& s, float size, int font = kFontUi);
void text(const std::string& s, float x, float y, float size, uint32_t rgba, int align = 0, int font = kFontUi);

// A rounded label: right-aligned at XRIGHT and vertically centred on CY, tinted COLOUR (text) on a faint fill of it.
// Returns its width.
float pill(const std::string& s, float xRight, float cy, uint32_t colour, float size = 0.0120f);
float pillWidth(const std::string& s, float size = 0.0120f);
// A key or button hint: a keyboard key ("Enter", "END") in a drawn keycap; with PAD, a controller button by its name
// (padicons::fromName: "A", "RB", "DPAD_UD", ...) as the game's own icon, or a keycap of it until that can be drawn.
// SCALE sizes it (1: the menu's footer). Returns its width.
float keycap(const std::string& key, float x, float cy, bool pad, float scale = 1.f, float opacity = 1.f);
float keycapWidth(const std::string& key, bool pad, float scale = 1.f);
// An on/off switch, right-aligned at XRIGHT.
void toggle(bool on, float xRight, float cy);
// < and > chevrons drawn as lines (no font glyphs needed); DIR -1 left, 1 right, 2 down.
void chevron(float cx, float cy, float s, int dir, uint32_t rgba);

// a style for styled() / drawTextStyled (made once, cached by its values; its size follows the view's scale)
int textStyle(float size, uint32_t rgba, int fit, int font = kFontUi, float lineSpacing = 0.f, int align = 0);

float ease(float t);  // ease-out cubic, T clamped to 0..1

}  // namespace wu::style
