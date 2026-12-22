// Checks that decide whether the mod may change anything: the game build, the ViceHook version and exports,
// and story mode only (no online session). A failed check never stops the menu from opening: it only keeps
// previews and unlocks off, with the reason shown and logged.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace wu::gates {

constexpr uint32_t kSupportedBuild = 1794606036u;  // Xbox Series 1.0.2.1 (game_scarlett_master.exe PE timestamp)
constexpr uint32_t kMinHook = 0x001D02;            // ViceHook 0.29.2

struct Feature { const char* name; int state; };  // getHookFeature: 1 works, 0 can't work here, -1 not an export

struct State {
    uint32_t gameVersion = 0;
    std::string buildName;
    bool buildOk = false;
    uint32_t hookVersion = 0;
    std::string hookBuild;
    bool hookOk = false;
    std::vector<Feature> features;
    bool featuresOk = false;
    bool online = false;            // an online session was detected
    std::string onlineEvidence;
};

void evaluate();       // script fiber, once the game has started
void recheckOnline();  // script fiber; cheap
const State& get();
// "" when previews and unlocks may run (as far as these checks go), else why not.
std::string blockReason();

}  // namespace wu::gates
