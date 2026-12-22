#include "log.h"

#include <mutex>

#include "common.h"
#include "main.h"

namespace wu::log {
namespace {

std::mutex g_lock;
FILE* g_file = nullptr;
std::wstring g_path;
std::wstring g_dir;
std::vector<std::string> g_pending;  // lines before open()

std::string stamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return format("%04u-%02u-%02u %02u:%02u:%02u.%03u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
                  t.wMilliseconds);
}

void write(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_lock);
    std::string l = stamp() + "  " + text + "\n";
    if (!g_file) {
        if (g_pending.size() < 500) g_pending.push_back(std::move(l));
        return;
    }
    std::fputs(l.c_str(), g_file);
    std::fflush(g_file);
}

}  // namespace

bool open(const std::wstring& dir) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_file) return true;
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring path = dir + L"\\VertixWardrobe.log";
    const std::wstring old = dir + L"\\VertixWardrobe.old.log";
    MoveFileExW(path.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
    g_file = _wfsopen(path.c_str(), L"w", _SH_DENYWR);
    if (!g_file) return false;
    g_path = path;
    g_dir = dir;
    for (const auto& l : g_pending) std::fputs(l.c_str(), g_file);
    g_pending.clear();
    std::fflush(g_file);
    return true;
}

std::wstring dir() {
    std::lock_guard<std::mutex> lock(g_lock);
    return g_dir;
}

void line(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::string s = vformat(fmt, ap);
    va_end(ap);
    write(s);
}

void important(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::string s = vformat(fmt, ap);
    va_end(ap);
    write(s);
    logLine(("[VertixWardrobe] " + s).c_str());
}

std::wstring path() { return g_path; }

}  // namespace wu::log
