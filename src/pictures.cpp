#include "pictures.h"

#include <windows.h>
#include <wincodec.h>
#include <winhttp.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "common.h"
#include "config.h"
#include "log.h"
#include "main.h"
#include "paths.h"

namespace wu::pictures {
namespace {

constexpr wchar_t kHost[] = L"cdn.gtafits.com";
constexpr wchar_t kPath[] = L"/gta6/items/renders-v2/256/";
constexpr DWORD kSettleMs = 250;        // shown this long before it is downloaded (scrolling past doesn't fetch)
constexpr size_t kPool = 24;            // textures kept; the least recently shown one is reused after that
constexpr size_t kMaxBytes = 4u << 20;  // a picture bigger than this isn't taken

enum class St { New, Queued, Pixels, Ready, None };
struct Entry {
    St st = St::New;
    ULONGLONG firstAsked = 0, lastShown = 0;
    std::vector<uint32_t> px;  // premultiplied BGRA, until it is a texture
    int w = 0, h = 0;
    int tex = -1;
};

std::mutex g_lock;
std::condition_variable g_cv;
std::unordered_map<uint32_t, Entry> g_items;
std::deque<uint32_t> g_queue;  // newest first; only the first few are worked on
std::vector<int> g_pool;       // textures made so far (at most kPool)
HANDLE g_worker = nullptr;   // CreateThread: no std::thread left joinable when the DLL goes away
HINTERNET g_request = nullptr;  // the download in progress, closed by shutdown() to end it at once
bool g_stop = false;
int g_downloads = 0, g_missing = 0, g_failures = 0;

std::wstring dir() { return paths::data() + L"\\pictures"; }
std::wstring fileOf(uint32_t key, const wchar_t* ext) { return dir() + L"\\" + widen(format("%08x", key)) + ext; }
bool exists(const std::wstring& f) { return GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES; }

// GET https://cdn.gtafits.com/... into OUT. The HTTP status, or 0 when the request itself failed (WHY says why).
int download(uint32_t key, std::vector<uint8_t>& out, std::string& why) {
    int status = 0;
    const std::wstring agent = L"VertixWardrobe/" + widen(WU_VERSION);  // no personal details
    HINTERNET s = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) { why = format("WinHttpOpen error %lu", GetLastError()); return 0; }
    WinHttpSetTimeouts(s, 4000, 4000, 4000, 6000);
    HINTERNET c = WinHttpConnect(s, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", (std::wstring(kPath) + widen(format("%08x.webp", key))).c_str(), nullptr,
                                         WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                    : nullptr;
    if (r) { std::lock_guard<std::mutex> lock(g_lock); if (g_stop) { WinHttpCloseHandle(r); r = nullptr; } else g_request = r; }
    if (r && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(r, nullptr)) {
        DWORD code = 0, size = sizeof(code);
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                            &size, WINHTTP_NO_HEADER_INDEX);
        status = int(code);
        if (status == 200) {
            for (;;) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(r, &avail)) { status = 0; why = format("read error %lu", GetLastError()); break; }
                if (!avail) break;
                if (out.size() + avail > kMaxBytes) { status = 0; why = "too big"; break; }
                const size_t at = out.size();
                out.resize(at + avail);
                DWORD got = 0;
                if (!WinHttpReadData(r, out.data() + at, avail, &got)) { status = 0; why = format("read error %lu", GetLastError()); break; }
                out.resize(at + got);
            }
        }
    } else {
        why = format("request error %lu", GetLastError());
    }
    if (r) {
        std::lock_guard<std::mutex> lock(g_lock);
        if (g_request == r) { WinHttpCloseHandle(r); g_request = nullptr; }  // else shutdown() has closed it
    }
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return status;
}

// Decodes FILE (WebP, or anything WIC reads) into premultiplied BGRA
bool decode(const std::wstring& file, std::vector<uint32_t>& px, int& w, int& h, std::string& why) {
    IWICImagingFactory* f = nullptr;
    IWICBitmapDecoder* d = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    bool ok = false;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    if (SUCCEEDED(hr)) hr = f->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d);
    if (SUCCEEDED(hr)) hr = d->GetFrame(0, &frame);
    if (SUCCEEDED(hr)) hr = f->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr)) hr = conv->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                             WICBitmapPaletteTypeCustom);
    UINT uw = 0, uh = 0;
    if (SUCCEEDED(hr)) hr = conv->GetSize(&uw, &uh);
    if (SUCCEEDED(hr) && (uw == 0 || uh == 0 || uw > 2048 || uh > 2048)) hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        px.assign(size_t(uw) * uh, 0);
        hr = conv->CopyPixels(nullptr, uw * 4, UINT(px.size() * 4), reinterpret_cast<BYTE*>(px.data()));
    }
    if (SUCCEEDED(hr)) { w = int(uw); h = int(uh); ok = true; }
    else why = format("decode error 0x%08lX (Windows' WebP decoder may be missing)", static_cast<unsigned long>(hr));
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (d) d->Release();
    if (f) f->Release();
    return ok;
}

void work(uint32_t key) {
    const std::wstring webp = fileOf(key, L".webp"), none = fileOf(key, L".none");
    St result = St::None;
    std::vector<uint32_t> px;
    int w = 0, h = 0;
    std::string why;
    if (!exists(webp) && !exists(none) && config::get().picturesDownload) {
        std::vector<uint8_t> bytes;
        const int status = download(key, bytes, why);
        if (status == 200 && !bytes.empty()) {
            CreateDirectoryW(dir().c_str(), nullptr);
            const std::wstring tmp = webp + L".part";
            FILE* out = nullptr;
            if (!_wfopen_s(&out, tmp.c_str(), L"wb") && out) {
                const bool wrote = std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size();
                std::fclose(out);
                if (wrote) MoveFileExW(tmp.c_str(), webp.c_str(), MOVEFILE_REPLACE_EXISTING);
                else DeleteFileW(tmp.c_str());
            }
            g_downloads++;
        } else if (status == 403 || status == 404) {  // the CDN answers 403 for a picture it hasn't got
            CreateDirectoryW(dir().c_str(), nullptr);
            FILE* out = nullptr;
            if (!_wfopen_s(&out, none.c_str(), L"wb") && out) std::fclose(out);
            if (++g_missing <= 20) log::line("Pictures: gtafits has no picture of %08X (HTTP %d)", key, status);
        } else if (++g_failures <= 10) {
            log::line("Pictures: %08X couldn't be downloaded (%s): shown without a picture this session", key,
                      status ? format("HTTP %d", status).c_str() : why.c_str());
        }
    }
    if (exists(webp)) {
        if (decode(webp, px, w, h, why)) result = St::Pixels;
        else log::line("Pictures: %08X: %s", key, why.c_str());
    }
    std::lock_guard<std::mutex> lock(g_lock);
    Entry& e = g_items[key];
    e.st = result;
    if (result == St::Pixels) { e.px = std::move(px); e.w = w; e.h = h; }
}

DWORD WINAPI workerMain(void*) {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    for (;;) {
        uint32_t key = 0;
        {
            std::unique_lock<std::mutex> lock(g_lock);
            g_cv.wait(lock, [] { return g_stop || !g_queue.empty(); });
            if (g_stop) break;
            key = g_queue.front();
            g_queue.pop_front();
        }
        work(key);
    }
    if (com) CoUninitialize();
    return 0;
}

}  // namespace

int get(uint32_t key) {
    if (!key) return -1;
    const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> lock(g_lock);
    Entry& e = g_items[key];
    e.lastShown = now;
    switch (e.st) {
    case St::Ready: return e.tex;
    case St::None: return -1;
    case St::Queued: return -2;
    case St::New: {
        if (!e.firstAsked) e.firstAsked = now;
        // a picture already saved is decoded at once; a new one only once the selection has settled
        const bool saved = GetFileAttributesW(fileOf(key, L".webp").c_str()) != INVALID_FILE_ATTRIBUTES;
        if (!saved && now - e.firstAsked < kSettleMs) return -2;
        if (!saved && !config::get().picturesDownload) { e.st = St::None; return -1; }
        e.st = St::Queued;
        g_queue.push_front(key);
        while (g_queue.size() > 3) {  // older requests (rows scrolled past) are dropped, to be asked again if shown
            g_items[g_queue.back()].st = St::New;
            g_items[g_queue.back()].firstAsked = 0;
            g_queue.pop_back();
        }
        if (!g_worker && !g_stop) g_worker = CreateThread(nullptr, 0, workerMain, nullptr, 0, nullptr);
        g_cv.notify_one();
        return -2;
    }
    case St::Pixels: {
        // a texture of its own while there are fewer than kPool, else the least recently shown one's
        int tex = -1;
        if (g_pool.size() < kPool) {
            tex = createTextureFromPixels(e.px.data(), e.w, e.h);
            if (tex >= 0) g_pool.push_back(tex);
        } else {
            uint32_t oldest = 0;
            ULONGLONG at = ~0ull;
            for (auto& o : g_items)
                if (o.second.st == St::Ready && o.second.lastShown < at) { at = o.second.lastShown; oldest = o.first; }
            if (oldest) {
                Entry& old = g_items[oldest];
                tex = old.tex;
                old.tex = -1;
                old.st = St::New;  // decoded again from its saved file when shown again
                old.firstAsked = 0;
                if (!setTexturePixels(tex, e.px.data(), e.w, e.h)) tex = -1;
            }
        }
        if (tex < 0) { e.st = St::None; e.px.clear(); return -1; }
        e.tex = tex;
        e.st = St::Ready;
        e.px.clear();
        e.px.shrink_to_fit();
        return tex;
    }
    }
    return -1;
}

void shutdown() {
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_stop = true;
        g_queue.clear();
        if (g_request) { WinHttpCloseHandle(g_request); g_request = nullptr; }  // ends a download at once
    }
    g_cv.notify_all();
    if (g_worker) {
        if (WaitForSingleObject(g_worker, 5000) != WAIT_OBJECT_0) log::line("Pictures: the download thread didn't stop in 5 s");
        CloseHandle(g_worker);
        g_worker = nullptr;
    }
    if (g_downloads || g_missing || g_failures)
        log::line("Pictures: this session %d downloaded, %d gtafits doesn't have, %d failed", g_downloads, g_missing, g_failures);
}

}  // namespace wu::pictures
