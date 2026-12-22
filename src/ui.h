// One menu row, as the pages hand them to the menu for drawing and input.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace wu::ui {

struct Row {
    enum Kind { Info, Heading, Toggle, Action, Choice, Text, Item } kind = Info;
    std::string label, value, help;
    std::string tag;         // a pill before the status pill ("ULTIMATE EDITION", "PREVIEWING")
    uint32_t tagColour = 0;  // 0: the accent
    std::string pill;        // the status pill at the right end of an Item row ("OWNED", "LOCKED")
    uint32_t pillColour = 0;
    std::string sub;         // dim text before the pills (an item's category)
    float progress = -1.f;   // 0..1: a small bar beside the value (an owned/total count); below 0 none
    int expand = 0;          // 1 collapsed, 2 expanded: a chevron before the label
    bool indent = false;     // drawn nested under the row above (an owned item under its category)
    bool warn = false;
    uint32_t valueColour = 0;  // 0: the default for the kind
    uint32_t item = 0;         // an Item row's item key
    int colours = 0;           // an Item row that groups an item's colours: how many (Left/Right picks one)
    bool fav = false;          // an Item row: in the player's favourites (drawn with a star)
    int keys = 0;              // 1: the value is a keyboard key, drawn as a keycap; 2: controller buttons joined by " + ",
                               // drawn as the game's own button icons
    std::function<void()> use;           // Enter / A
    std::function<void(int)> change;     // Left/Right on a Choice or Toggle: -1 or +1
};

inline Row info(std::string label, std::string value = {}, std::string help = {}, bool warn = false) {
    Row r;
    r.kind = Row::Info;
    r.label = std::move(label);
    r.value = std::move(value);
    r.help = std::move(help);
    r.warn = warn;
    return r;
}
inline Row heading(std::string label) {
    Row r;
    r.kind = Row::Heading;
    r.label = std::move(label);
    return r;
}

}  // namespace wu::ui
