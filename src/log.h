// VertixWardrobe's own log: mods\VertixWardrobe\VertixWardrobe.log (the previous run's is kept as
// VertixWardrobe.old.log). Important lines are also mirrored into ViceHook.log.
#pragma once
#include <string>

namespace wu::log {

// Opens the log in DIR. Lines written before this are buffered and flushed into it. FALSE when the file couldn't be
// opened there (the lines stay buffered, so open() can be called again with another folder).
bool open(const std::wstring& dir);
// The folder the log is in (outfit captures go beside it, in captures\). "" before open() succeeds.
std::wstring dir();
// A timestamped line in our log.
void line(const char* fmt, ...);
// The same, and also into ViceHook.log with a "[VertixWardrobe]" prefix.
void important(const char* fmt, ...);
std::wstring path();

}  // namespace wu::log
