#include "game_state.h"

#include "catalog.h"
#include "common.h"
#include "log.h"
#include "main.h"
#include "perf.h"
#include "natives.h"

namespace wu::game {
namespace {

State g_state;
DWORD g_lastSample = 0;
bool g_missionEvent = false;

void onEvent(const char* name, const char*, void*) {
    if (!std::strcmp(name, "mission_started")) {
        g_missionEvent = true;
        log::line("Event: mission_started");
    } else if (!std::strcmp(name, "mission_ended")) {
        g_missionEvent = false;
        g_lastSample = 0;  // the next sample reads the mission flow again
        catalog::markOwnershipStale();  // missions can hand out clothes
        log::line("Event: mission_ended");
    } else if (!std::strcmp(name, "save_done")) {
        log::line("Event: save_done (free-roam autosave written)");
    } else if (!std::strcmp(name, "player_spawned")) {
        catalog::markOwnershipStale();  // a load or a respawn
        log::line("Event: player_spawned");
    }
}

}  // namespace

void subscribeEvents(void* module) {
    for (const char* e : {"mission_started", "mission_ended", "save_done", "player_spawned"})
        eventSubscribe(static_cast<HMODULE>(module), e, onEvent, nullptr);
}

const char* leadName(Lead l) {
    switch (l) {
        case Lead::Jason: return "Jason";
        case Lead::Lucia: return "Lucia";
        case Lead::Other: return "another character";
        default: return "unknown";
    }
}

const State& sample(bool force) {
    const DWORD now = GetTickCount();
    if (!force && g_lastSample && now - g_lastSample < 500) return g_state;
    g_lastSample = now;

    State s;
    Ped me;
    {
        perf::Timer t("sample: player ped");
        me = PLAYER::PLAYER_PED_ID();
        s.playerValid = me.valid() && ENTITY::DOES_ENTITY_EXIST(me);
    }
    if (s.playerValid) {
        const auto leadOf = [](uint32_t h) { return h == kJason ? Lead::Jason : h == kLucia ? Lead::Lucia : Lead::Unknown; };
        {
            perf::Timer t("sample: character hashes");
            s.characterHash = uint32_t(PERSCHAR::VI_GET_PERSCHAR_CHARACTER_HASH(me));
            s.playerCharHash = uint32_t(PLAYER::VI_GET_PLAYER_CHARACTER_HASH(PLAYER::GET_PLAYER_INDEX()));
        }
        if ((s.lead = leadOf(s.characterHash)) != Lead::Unknown) {
            s.leadSource = "PERSCHAR::VI_GET_PERSCHAR_CHARACTER_HASH";
        } else if ((s.lead = leadOf(s.playerCharHash)) != Lead::Unknown) {
            s.leadSource = "PLAYER::VI_GET_PLAYER_CHARACTER_HASH";
        } else {
            // Neither native answered: the clothes on the player ped. Kerosene's list marks each piece men-only (Jason),
            // women-only (Lucia) or both; the body the game dressed can only wear its own lead's pieces.
            perf::Timer t("sample: worn clothes");
            VhWornKey worn[128];
            const int n = pedWornKeys(me, worn, 128);
            for (int i = 0; i < std::min(n, 128); i++) {
                const int g = catalog::metaGender(worn[i].item);
                if (g == 1) s.wornMen++;
                else if (g == 2) s.wornWomen++;
            }
            const int total = s.wornMen + s.wornWomen;
            if (total >= 3 && s.wornMen * 10 >= total * 9) s.lead = Lead::Jason;
            else if (total >= 3 && s.wornWomen * 10 >= total * 9) s.lead = Lead::Lucia;
            else s.lead = Lead::Other;
            s.leadSource = s.lead == Lead::Other ? "nothing answered" : "the clothes being worn";
        }
    }
    // getFlowState costs about 10 ms in game (2026-12-22): only on a forced sample (the menu opening, and before any
    // preview or unlock). Between those, the mission_started / mission_ended events keep missionEvent current.
    if (force) {
        perf::Timer t("sample: getFlowState");
        VhFlow flow{};
        s.flowRead = getFlowState(&flow) != FALSE;
        s.missionFlow = s.flowRead && flow.running && !flow.ticking;
    } else {
        s.flowRead = g_state.flowRead;
        s.missionFlow = g_state.missionFlow;
    }
    s.missionEvent = g_missionEvent;
    {
        perf::Timer t("sample: switch/loading/fade natives");
        s.switching = STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() != FALSE;
        s.loading = DLC::GET_IS_LOADING_SCREEN_ACTIVE() != FALSE;
        s.fadedOut = CAM::IS_SCREEN_FADED_OUT() != FALSE;
    }
    {
        perf::Timer t("sample: moneyGet");
        s.wallet = moneyGet(VH_MONEY_WALLET);
    }

    if (s.lead != g_state.lead)
        log::important("Character: %s, told by %s (perschar hash %s, player character hash %s, worn men-only %d, "
                       "women-only %d)", leadName(s.lead), s.leadSource, hex32(s.characterHash).c_str(),
                       hex32(s.playerCharHash).c_str(), s.wornMen, s.wornWomen);
    g_state = s;
    return g_state;
}

std::string busyReason(const State& s) {
    if (!s.playerValid) return "The player isn't loaded yet.";
    if (s.loading) return "A loading screen is up.";
    if (s.switching) return "A character switch is in progress.";
    if (s.missionFlow || s.missionEvent) return "A mission is in progress.";
    if (s.fadedOut) return "The screen is faded out (a cutscene or a transition).";
    if (s.lead != Lead::Jason && s.lead != Lead::Lucia) return "You are not playing as Jason or Lucia.";
    return {};
}

}  // namespace wu::game
