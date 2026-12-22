// Where the mod keeps its files. ViceHook loads each .asi from a copy in %TEMP%\ViceHook, so the plugin's own module
// path is not the mods folder: the mods folder is the one ViceHook.dll (and ViceHook.log) is in.
#pragma once
#include <string>

namespace wu::paths {

// Finds the mods folder and makes mods\VertixWardrobe\. Call from the script fiber (getLogPath needs ViceHook up).
void resolve();
const std::wstring& mods();     // ...\mods
const std::wstring& data();     // ...\mods\VertixWardrobe
const std::string& howFound();  // how mods() was found, for the log
std::wstring dataFile(const wchar_t* name);
bool migrated();  // the old mods\WardrobeUnlocker folder was moved to mods\VertixWardrobe at this start

}  // namespace wu::paths
