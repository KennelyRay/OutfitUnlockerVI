// Ultimate Edition and pre-order pack detection. Read only: this module never writes anything, never sets an environment
// variable, never grants an award, and never changes what the game or the runner answers.
//
// The game's own answer: GTA VI rebuilds its unlock table from the awards the player holds each time a save loads
// (Octane-Classic research/unlocks/NOTES.md). The paid shops' stock is locked by award 370622CB and opened by award
// 001414A1, which the game grants when it decides the Ultimate Edition is owned. So the game's verdict shows in the
// unlock flags of exactly those items. Rule: included only when the game reports (nearly) all of them unlocked; all
// locked = not owned; anything else, or anything unreadable = unknown, which counts as not owned.
#pragma once
#include <string>

namespace wu::gamedata { struct Snapshot; }

namespace wu::entitlement {

enum class State { Owned, NotOwned, Unknown };

struct Result {
    State state = State::Unknown;
    std::string reason = "not checked yet (the catalog is still being read)";
    bool included() const { return state == State::Owned; }
};

void logContext();  // once at start: what the runner was told (never used to decide)
void evaluate(const gamedata::Snapshot& snap);  // after each catalog read
const Result& ultimateEdition();
const Result& preorder();
const char* stateText(State s);

}  // namespace wu::entitlement
