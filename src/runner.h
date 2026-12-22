// The only runner-specific code: which runner hosts the game, and where it keeps saves.
// Both runners ship vodka.exe; Vodka-RDNA may also start vodka-znver5.exe (Ryzen 9000).
#pragma once
#include <string>
#include <vector>

namespace wu::runner {

enum class Kind { Unknown, Vodka, VodkaRdna };

struct SaveDir {
    std::wstring path;
    std::string source;  // why it is a candidate
    bool exists = false;
};

struct Info {
    Kind kind = Kind::Unknown;
    std::string name;       // "VODKA", "Vodka-RDNA" or "unknown"
    std::string evidence;   // how we decided
    std::wstring exePath;
    std::string layer;      // ViceHook's getLayerName
    std::vector<SaveDir> saveDirs;  // candidates, in the order the runners use them
    std::wstring activeSaveDir;     // first candidate that exists ("" for none)
};

void detect();  // script fiber
const Info& info();

}  // namespace wu::runner
