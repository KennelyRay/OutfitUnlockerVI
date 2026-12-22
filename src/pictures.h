// Item pictures for the side panel, from gtafits.com (the player asked for them; personal, non-commercial use):
// https://cdn.gtafits.com/gta6/items/renders-v2/256/<item key, 8 lower-case hex digits>.webp, 256 x 256.
// Each is downloaded once, on a worker thread, into mods\VertixWardrobe\pictures\ and kept; one gtafits doesn't have
// (the CDN answers 403/404) is remembered as <key>.none so it isn't asked for again. WebP is decoded with Windows' own
// decoder (WIC), then handed to ViceHook as pixels. Nothing here runs on the script thread, and the game isn't touched.
#pragma once
#include <cstdint>

namespace wu::pictures {

// Draw thread, each frame the item is shown. A texture for drawImage (>= 0) when its picture is ready; -2 while it is
// fetched or decoded (or the selection hasn't settled yet: a picture is only downloaded once the same item has been
// shown for a moment, so scrolling doesn't download every row); -1 when there is none (gtafits has none, the download
// failed, or [pictures] download=0 and it isn't saved).
int get(uint32_t key);
// Stops the worker (plugin unload). A download in progress ends within its timeout.
void shutdown();

}  // namespace wu::pictures
