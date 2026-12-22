// What the game is doing now, for the "not during missions, cutscenes or character switches" rule.
#pragma once
#include <cstdint>
#include <string>

namespace wu::game {

enum class Lead { Unknown, Jason, Lucia, Other };

struct State {
    bool playerValid = false;
    uint32_t characterHash = 0;   // PERSCHAR::VI_GET_PERSCHAR_CHARACTER_HASH(player ped)
    uint32_t playerCharHash = 0;  // PLAYER::VI_GET_PLAYER_CHARACTER_HASH(PLAYER::GET_PLAYER_INDEX())
    int wornMen = 0, wornWomen = 0;  // worn pieces that only fit Jason / only fit Lucia (Kerosene's gender column)
    Lead lead = Lead::Unknown;
    const char* leadSource = "";  // how the lead was told
    bool flowRead = false;     // getFlowState answered
    bool missionFlow = false;  // the story flow's runner is held: a mission is in progress
    bool missionEvent = false; // between ViceHook's mission_started and mission_ended
    bool switching = false;    // STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS
    bool loading = false;      // DLC::GET_IS_LOADING_SCREEN_ACTIVE
    bool fadedOut = false;     // CAM::IS_SCREEN_FADED_OUT (cutscene transitions, deaths, loads)
    int64_t wallet = -1;       // moneyGet(VH_MONEY_WALLET): the current character's cash
};

// The leads' record hashes (ViceHook's lua-api.md: "0x072B3FF4 Jason, 0xD058819F Lucia"; also Kerosene). In game
// (2026-12-22, Vodka-RDNA) VI_GET_PERSCHAR_CHARACTER_HASH(player ped) gave 0, so sample() also asks
// VI_GET_PLAYER_CHARACTER_HASH and, failing both, tells the lead from the clothes the player ped is wearing.
constexpr uint32_t kJason = 0x072B3FF4u;
constexpr uint32_t kLucia = 0xD058819Fu;

void subscribeEvents(void* module);  // HMODULE; once
const State& sample(bool force = false);  // script thread; re-reads at most every 500 ms unless forced
const char* leadName(Lead l);
// "" when nothing blocks a preview or unlock, else the reason. There is no cutscene native in ViceHook's list yet,
// so cutscenes are caught only through the mission flow and the screen fade.
std::string busyReason(const State& s);

}  // namespace wu::game
