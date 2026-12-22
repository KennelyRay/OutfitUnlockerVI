#include "icons.h"

#include <unordered_map>

#include "common.h"
#include "log.h"
#include "main.h"
#include "paths.h"
#include "style.h"

namespace wu::icons {
namespace {

struct Pic {
    int id = -2;          // -2 loading (ask again later), -1 none, else a texture
    ULONGLONG retryAt = 0;
    int tries = 0;
};
std::unordered_map<std::string, Pic> g_pics;

Pic& get(const std::string& name) {
    Pic& p = g_pics[name];
    if (p.id != -2) return p;
    // First a PNG of the player's own game files in mods\VertixWardrobe\icons\ (tools\extract-icons.ps1): it always
    // loads. game-picture: below finds a picture only while a game screen that uses it is loaded (the pause menu, the
    // character wheel), which is why most came back "unavailable" until 0.9.2.
    if (p.tries == 0) {
        const std::wstring file = paths::data() + L"\\icons\\" + widen(name) + L".png";
        if (GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES) {
            const int id = createTexture(narrow(file).c_str());
            if (id >= 0) {
                p.id = id;
                log::line("Icons: %s loaded from icons\\%s.png", name.c_str(), name.c_str());
                return p;
            }
            log::line("Icons: icons\\%s.png didn't load (%d): trying the game's UI store", name.c_str(), id);
        }
    }
    const ULONGLONG now = GetTickCount64();
    if (now < p.retryAt) return p;
    p.retryAt = now + 1000;
    const int id = createTexture(("game-picture:" + name).c_str());
    if (id >= 0) {
        p.id = id;
        log::line("Icons: %s loaded", name.c_str());
    } else if (++p.tries > (id == -1 ? 12 : 60)) {  // asked once a second: -2 (the UI store is opening) for a minute,
                                                    // -1 for 12 s (its dictionary may still be loading)
        p.id = -1;
        log::line("Icons: the game has no picture %s (%s): drawn without it", name.c_str(), id == -1 ? "unavailable" : "timed out");
    }
    return p;
}

}  // namespace

bool ready(const std::string& name) { return get(name).id >= 0; }

bool draw(const std::string& name, float x, float y, float w, float h, float opacity) {
    const Pic& p = get(name);
    if (p.id < 0) return false;
    style::image(p.id, x, y, w, h, opacity);  // through the menu's view when it is set
    return true;
}

}  // namespace wu::icons

namespace wu::icons {

void requestDictionaries() {
    static int state[3] = {0, 0, 0};  // 0 asking, 1 loaded, -1 none
    static const char* const kDicts[3] = {"pausemenu_textures", "character_switch", "hud_textures"};
    for (int i = 0; i < 3; i++) {
        if (state[i] != 0) continue;
        const int r = pictureDictionaryLoad(kDicts[i]);
        if (r != 0) {
            state[i] = r > 0 ? 1 : -1;
            log::line("Icons: pictureDictionaryLoad(%s) = %d%s", kDicts[i], r,
                      r > 0 ? "" : " (the game has none by that name: its pictures may still load if the game has them loaded)");
        }
    }
}

bool square(const std::string& name, float x, float y, float h, float opacity) {
    return draw(name, x, y, h * 9.f / 16.f, h, opacity);
}

const char* forCategory(const std::string& c) {
    // the map's store icons (blips.ztd), white glyphs; the closest one, else the hanger
    static const std::unordered_map<std::string, const char*> kMap = {
        {"T-Shirts & Tops", "blip_store_clothes"},         {"Sweatshirts", "blip_store_clothes"},
        {"Hoodies", "blip_store_clothes"},                 {"Shirts", "blip_store_clothes_souvenir"},
        {"Jackets & Coats", "blip_store_clothes_formal"},  {"Vests & Gilets", "blip_store_clothes_sports"},
        {"Shoes", "blip_store_shoe"},                      {"Socks", "blip_store_shoe"},
        {"Necklaces & Chains", "blip_store_jewelry"},      {"Bracelets", "blip_store_jewelry"},
        {"Rings", "blip_store_jewelry"},                   {"Piercings & Earrings", "blip_store_jewelry"},
        {"Grills", "blip_store_jewelry"},                  {"Watches", "blip_collectible_watch"},
        {"Bags", "blip_bag"},                              {"Outfits & Uniforms", "blip_ambient_wardrobe"},
        {"Hairstyles", "blip_store_barber"},               {"Hair Color", "blip_store_barber"},
        {"Facial Hair", "blip_store_barber"},              {"Facial Hair & Brow Color", "blip_store_barber"},
        {"Eyebrows", "blip_store_barber"},                 {"Chest Hair", "blip_store_barber"},
        {"Makeup", "blip_ambient_makeup"},                 {"Nails", "blip_ambient_makeup"},
        {"Tattoos", "blip_store_tattoo"},
    };
    const auto f = kMap.find(c);
    return f != kMap.end() ? f->second : "blip_capacity_clothing";
}

}  // namespace wu::icons
