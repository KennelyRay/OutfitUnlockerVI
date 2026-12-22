// The read-only probe for stage 2's in-game tests (docs/01-research-and-design.md, section 9). It calls only exports
// and natives that read, writes its findings to the log, and with [debug] dump_catalog=1 saves the game's catalogues
// (as ViceHook's catalogGet returns them from the player's own game files) to mods\VertixWardrobe\probe\.
#pragma once

namespace wu::probe {

void start(void* module);  // HMODULE; runs in a script fiber of its own. Ignored while one is running.
// Takes $2 from the current character's wallet and gives $1 back (moneyAdd), logging the wallet before and after: the
// in-game check that Legit Unlock can charge and refund. Not read only: the player ends $1 down. Ignored while running.
void cashTest(void* module);
bool running();

}  // namespace wu::probe
