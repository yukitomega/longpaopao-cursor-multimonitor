#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <shellapi.h>
#ifndef SHUBEAN_DESKTOP_ONLY
#include <psapi.h>
#endif
#include <chrono>
#include <cmath>
#ifndef SHUBEAN_DESKTOP_ONLY
#include <cstdio>
#endif
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "shu_renderer.h"
#include "shu_controller.h"
#include "game_guard.h"
#include "shell_worker.h"
#ifndef SHUBEAN_DESKTOP_ONLY
#include "png_writer.h"
#endif

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#ifndef SHUBEAN_DESKTOP_ONLY
#pragma comment(lib, "psapi.lib")
#endif
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dwmapi.lib")
#endif

namespace {

constexpr UINT WM_TRAYICON = WM_APP + 101;
constexpr UINT TRAY_ID     = 1;

constexpr int MIN_SIZE_PCT      = 40;
constexpr int MAX_SIZE_PCT      = 250;
constexpr int BASE_LOGICAL_SIZE = 204;

enum MenuCmd : UINT {
    CMD_SIZE_75      = 1001,
    CMD_SIZE_100     = 1002,
    CMD_SIZE_125     = 1003,
    CMD_SIZE_150     = 1004,
    CMD_BEAN_SHU     = 1005,
    CMD_BEAN_NIAN    = 1006,
    CMD_BEAN_DUSK    = 1007,
    CMD_SIZE_CUSTOM   = 1008,
    CMD_BEAN_TANGTANG = 1009,
    CMD_STICKER      = 1010,
    CMD_HIDE_CAPTURE = 1013,

    // Custom size dialog control IDs
    IDC_SIZE_EDIT    = 2001,
    IDC_SIZE_APPLY   = 2002,
    IDC_SIZE_HINT    = 2003,
    IDC_SIZE_PROMPT  = 2004,
    IDC_SIZE_UNIT    = 2005,

    // Fullscreen / game silence mode & process whitelist
    CMD_SILENCE_OFF   = 1070,
    CMD_SILENCE_GAMES = 1071,
    CMD_SILENCE_ALL   = 1072,
    CMD_WL_ADD_LAST   = 1073,
    CMD_WL_OPEN_INI   = 1074,
    CMD_WL_RELOAD     = 1075,
    CMD_WL_CLEAR      = 1076,

    // Adjustable text-edit translucency percentage (100 = disabled / opaque)
    CMD_TEXT_PCT_100 = 1040,
    CMD_TEXT_PCT_80  = 1041,
    CMD_TEXT_PCT_60  = 1042,
    CMD_TEXT_PCT_40  = 1043,
    CMD_TEXT_PCT_25  = 1044,
    CMD_TEXT_PCT_15  = 1045,

    // Selectable FPS cap
    CMD_FPS_30       = 1050,
    CMD_FPS_60       = 1051,
    CMD_FPS_120      = 1052,

    // Selectable chase speed mode
    CMD_SPEED_NORMAL = 1060,
    CMD_SPEED_TURBO  = 1061,

    // Activity mode & stationary docking helpers
    CMD_MODE_FOLLOW  = 1080,
    CMD_MODE_ROAM    = 1081,
    CMD_MODE_STATIC  = 1082,
    CMD_PLACE_PICK   = 1083,
    CMD_DOCK_BR      = 1084,
    CMD_DOCK_BL      = 1085,
    CMD_DOCK_TR      = 1086,
    CMD_DOCK_TL      = 1087,

    // Follow distance presets (logical px)
    CMD_DIST_36      = 1090,
    CMD_DIST_56      = 1091,
    CMD_DIST_100     = 1092,
    CMD_DIST_160     = 1093,
    CMD_DIST_240     = 1094,
    CMD_DIST_340     = 1095,

    // Normal (always-on) opacity presets
    CMD_NORM_OP_100  = 1100,
    CMD_NORM_OP_85   = 1101,
    CMD_NORM_OP_70   = 1102,
    CMD_NORM_OP_55   = 1103,
    CMD_NORM_OP_40   = 1104,
    CMD_NORM_OP_25   = 1105,
    CMD_NORM_OP_15   = 1106,

    CMD_DEMO_HAPPY   = 1020,
    CMD_DEMO_LONG    = 1021,
    CMD_DEMO_NOD     = 1022,
    CMD_DEMO_SHOCK   = 1023,
    CMD_DEMO_SLEEP   = 1024,
    CMD_DEMO_ZOOM    = 1025,
    CMD_PAUSE        = 1030,
    CMD_EXIT         = 1099,
    // Multi-monitor & auto-start (YUKITO derivative mod)
    CMD_MON_ALL       = 1200,
    CMD_MON_CHECK_ALL = 1201,
    CMD_MON_CLEAR_ALL = 1202,
    CMD_AUTO_START    = 1203,
    CMD_MON_SLOT_BASE = 1210, // 1210..1241 for up to 32 monitors
};

constexpr size_t MAX_MONITOR_SLOTS = 32;

struct MonitorSlot {
    RECT rc{};
    int index = 1;
    bool isPrimary = false;
    std::wstring deviceName;
};

struct AppConfig {
    int  beanId           = 0;     // 0=Shu(黍泡泡), 1=Nian(年泡泡), 2=Dusk(夕泡泡), 3=TangTang(汤汤)
    bool displayAllMonitors = true;
    std::vector<std::wstring> enabledMonitors; // checked device names for 部分显示
    int  sizePct          = 100;   // 40..250 (100% = 204 logical px)
    int  behaviorMode     = 0;     // 0=Follow, 1=FreeRoam, 2=Stationary
    int  followDistPx     = 56;    // 30..400 logical px (default 56)
    int  normalOpacityPct = 100;   // 15..100 (100 = opaque default)
    int  textOpacityPct   = 40;    // 100(off), 80, 60, 40, 25, 15
    int  fpsCap           = 60;    // 30, 60, 120
    int  speedMode        = 1;     // 0=Normal, 1=Turbo (time-based boost)
    int  silenceMode      = 1;     // 0=Off, 1=GamesOnly (default), 2=AllFullscreen
    bool hasStationaryPos = false;
    int  stationaryX      = 0;
    int  stationaryY      = 0;
    bool stickerBorder    = true;
    bool hideInCapture    = false;
    bool firstRunTipShown = false;
    bool paused           = false;
    std::vector<std::wstring> whitelist;
};

struct RawMouseAccum {
    bool  leftDown = false;
    bool  leftClicked = false;
    bool  rightClicked = false;
    bool  middleClicked = false;
    float scrollDelta = 0.0f;
    // Exact button-down edge & cursor coordinates captured at the instant of click during place-pick
    bool  pickEventPending = false;
    bool  pickEventIsLeft  = false;
    POINT pickEventPt{};
};

struct AppState {
    HWND overlayHwnd = nullptr;
    HWND inputHwnd   = nullptr;
    HWND sizeDlgHwnd = nullptr;
    HWND sizeDlgEdit = nullptr;
    HWND sizeDlgHint = nullptr;
    HFONT sizeDlgFont = nullptr;
    bool sizeDlgHintErr = false;
    bool sizeDlgUpdating = false;
    HICON trayIcon   = nullptr;
    bool  trayIconOwned = false;
    NOTIFYICONDATAW nid{};
    UINT wmTaskbarCreated = 0;
    UINT wmShowSettings   = 0;
    bool menuOpen         = false;
    bool rawInputRegistered = false;
    bool captureAffinityApplied = false;
    bool dpiDirty = true;
    std::wstring configPath;
    std::wstring pendingLastSilenced;

    HDC      memDC    = nullptr;
    HBITMAP  dibBmp   = nullptr;
    HBITMAP  oldBmp   = nullptr;
    uint8_t* dibBits  = nullptr;
    int      bufW     = 0;
    int      bufH     = 0;
    uint64_t surfaceGen = 0;
    int      lastWx   = -999999;
    int      lastWy   = -999999;
    bool     lastPresented = false;
    std::chrono::steady_clock::time_point lastUlwSubmit{};

    int ulwFailStreak = 0;
    std::chrono::steady_clock::time_point nextUlwRetry{};

    AppConfig                         cfg;
    RawMouseAccum                     mouse;
    shu::ShuRenderer                  renderer;
    shu::ShuController                controller;
    shu::GameGuard                    cursorGuard; // Non-blocking cursor probe on GUI thread
    shu::GameGuard::ZOrderTracker     zOrder;
    std::unique_ptr<shu::ShellWorker> shell;       // Serializes all Explorer RPCs off GUI thread

    float curAlpha     = 1.0f;
    bool  overlayShown = false;
    bool  running      = true;
    std::vector<MonitorSlot> monitors;
    bool  monitorsDirty = true;

    // One-shot "click desktop to park stationary bean" pick state
    bool  placePickActive      = false;
    bool  placePickWaitRelease = true;
    bool  placePickPrevPaused  = false;
    int   placePickPrevMode    = 0;
    float placePickPrevX       = 400.0f;
    float placePickPrevY       = 400.0f;
};

AppState* g_app = nullptr;

std::wstring getExeConfigPath() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring s(exePath);
    size_t slash = s.find_last_of(L"\\/");
    if (slash != std::wstring::npos) s = s.substr(0, slash + 1);
    return s + L"preferences.ini";
}

std::wstring normalizeProcEntry(const std::wstring& raw) {
    size_t b = 0, e = raw.size();
    while (b < e && (raw[b] == L' ' || raw[b] == L'\t' || raw[b] == L'"')) ++b;
    while (e > b && (raw[e - 1] == L' ' || raw[e - 1] == L'\t' || raw[e - 1] == L'"')) --e;
    std::wstring s = raw.substr(b, e - b);
    size_t slash = s.find_last_of(L"\\/");
    if (slash != std::wstring::npos) s = s.substr(slash + 1);
    for (wchar_t& ch : s) {
        if (ch == L',' || ch == L';' || ch == L'|' || ch == L'\r' || ch == L'\n') return {};
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return s;
}

std::vector<std::wstring> parseWhitelist(const wchar_t* raw) {
    std::vector<std::wstring> out;
    if (!raw) return out;
    std::wstring cur;
    auto flush = [&]() {
        std::wstring entry = normalizeProcEntry(cur);
        cur.clear();
        if (entry.empty() || out.size() >= 64) return;
        for (const auto& existing : out) {
            if (existing == entry) return;
        }
        out.push_back(std::move(entry));
    };
    for (const wchar_t* p = raw; *p; ++p) {
        if (*p == L',' || *p == L';' || *p == L'|') {
            flush();
        } else {
            cur.push_back(*p);
        }
    }
    flush();
    return out;
}

std::wstring joinWhitelist(const std::vector<std::wstring>& wl) {
    std::wstring s;
    for (size_t i = 0; i < wl.size(); ++i) {
        if (i > 0) s.push_back(L',');
        s.append(wl[i]);
    }
    return s;
}

bool whitelistContains(const std::vector<std::wstring>& wl, const std::wstring& procLower) {
    if (procLower.empty()) return false;
    for (const auto& item : wl) {
        if (_wcsicmp(item.c_str(), procLower.c_str()) == 0) return true;
    }
    return false;
}

void reloadWhitelistFromIni(AppConfig& cfg, const std::wstring& path) {
    // Grow read buffer dynamically up to 32768 wchars so long whitelists are never silently truncated!
    std::vector<wchar_t> buf(4096, L'\0');
    for (;;) {
        DWORD n = GetPrivateProfileStringW(L"ShuBean", L"Whitelist", L"",
                                           buf.data(), static_cast<DWORD>(buf.size()), path.c_str());
        if (n < buf.size() - 2 || buf.size() >= 32768) break;
        buf.resize(buf.size() * 2, L'\0');
    }
    cfg.whitelist = parseWhitelist(buf.data());
}

void saveWhitelist(const std::vector<std::wstring>& wl, const std::wstring& path) {
    std::wstring wlStr = joinWhitelist(wl);
    WritePrivateProfileStringW(L"ShuBean", L"Whitelist", wlStr.c_str(), path.c_str());
}

void saveFirstRunTipShown(const std::wstring& path) {
    WritePrivateProfileStringW(L"ShuBean", L"FirstRunTipShown", L"1", path.c_str());
}

bool parseIniIntStrict(const wchar_t* s, int& outVal) {
    if (!s) return false;
    while (*s == L' ' || *s == L'\t') ++s;
    bool neg = false;
    if (*s == L'-') { neg = true; ++s; }
    else if (*s == L'+') { ++s; }
    if (*s < L'0' || *s > L'9') return false;
    long long v = 0;
    while (*s >= L'0' && *s <= L'9') {
        v = v * 10 + (*s - L'0');
        if (v > 100000) v = 100000;
        ++s;
    }
    while (*s == L' ' || *s == L'\t') ++s;
    if (*s != L'\0') return false;
    outVal = static_cast<int>(neg ? -v : v);
    return true;
}

const wchar_t* beanNameCn(int beanId) {
    if (beanId == 1) return L"年泡泡";
    if (beanId == 2) return L"夕泡泡";
    if (beanId == 3) return L"汤汤";
    return L"黍泡泡";
}

const wchar_t* beanZoomieLabel(int beanId) {
    if (beanId == 1) return L"喷火冲刺(Zoomie)";
    if (beanId == 2) return L"泼墨冲刺(Zoomie)";
    if (beanId == 3) return L"水雾冲刺(Zoomie)";
    return L"彩虹冲刺(Zoomie)";
}

#ifndef SHUBEAN_DESKTOP_ONLY
const char* beanNameEn(shu::BeanId bean) {
    if (bean == shu::BeanId::Nian) return "Nian";
    if (bean == shu::BeanId::Dusk) return "Dusk";
    if (bean == shu::BeanId::TangTang) return "TangTang";
    return "Shu";
}
#endif

void loadConfig(AppConfig& cfg, const std::wstring& path) {
    cfg.beanId           = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"BeanId", 0, path.c_str()), 0, 3);
    cfg.displayAllMonitors = GetPrivateProfileIntW(L"ShuBean", L"DisplayAllMonitors", 1, path.c_str()) != 0;
    cfg.enabledMonitors.clear();
    {
        wchar_t monBuf[2048]{};
        GetPrivateProfileStringW(L"ShuBean", L"EnabledMonitors", L"", monBuf, static_cast<DWORD>(std::size(monBuf)), path.c_str());
        std::wstring raw(monBuf);
        size_t pos = 0;
        while (pos < raw.size()) {
            size_t next = raw.find(L';', pos);
            std::wstring tok = raw.substr(pos, next == std::wstring::npos ? std::wstring::npos : next - pos);
            if (!tok.empty()) cfg.enabledMonitors.push_back(tok);
            if (next == std::wstring::npos) break;
            pos = next + 1;
        }
    }
    wchar_t pctBuf[32]{};
    GetPrivateProfileStringW(L"ShuBean", L"SizePct", L"__MISSING__", pctBuf, static_cast<DWORD>(std::size(pctBuf)), path.c_str());
    if (std::wcscmp(pctBuf, L"__MISSING__") != 0) {
        int parsed = 100;
        cfg.sizePct      = parseIniIntStrict(pctBuf, parsed) ? std::clamp(parsed, MIN_SIZE_PCT, MAX_SIZE_PCT) : 100;
    } else {
        // Seamless migration from legacy SizePreset (0=Small->75%, 1=Medium->100%, 2=Large->125%)
        int legacy       = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"SizePreset", 1, path.c_str()), 0, 2);
        cfg.sizePct      = (legacy == 0) ? 75 : ((legacy == 2) ? 125 : 100);
    }
    cfg.behaviorMode     = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"BehaviorMode", 0, path.c_str()), 0, 2);
    cfg.followDistPx     = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"FollowDistPx", 56, path.c_str()), 30, 400);
    cfg.normalOpacityPct = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"NormalOpacityPct", 100, path.c_str()), 15, 100);
    bool hasStatFlag     = GetPrivateProfileIntW(L"ShuBean", L"HasStationaryPos", 0, path.c_str()) != 0;
    wchar_t sxBuf[32]{}, syBuf[32]{};
    GetPrivateProfileStringW(L"ShuBean", L"StationaryX", L"__MISSING__", sxBuf, static_cast<DWORD>(std::size(sxBuf)), path.c_str());
    GetPrivateProfileStringW(L"ShuBean", L"StationaryY", L"__MISSING__", syBuf, static_cast<DWORD>(std::size(syBuf)), path.c_str());
    int parsedSx = 0, parsedSy = 0;
    if (hasStatFlag &&
        std::wcscmp(sxBuf, L"__MISSING__") != 0 && std::wcscmp(syBuf, L"__MISSING__") != 0 &&
        parseIniIntStrict(sxBuf, parsedSx) && parseIniIntStrict(syBuf, parsedSy)) {
        cfg.hasStationaryPos = true;
        cfg.stationaryX = parsedSx;
        cfg.stationaryY = parsedSy;
    } else {
        cfg.hasStationaryPos = false;
        cfg.stationaryX = 0;
        cfg.stationaryY = 0;
    }
    cfg.textOpacityPct   = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"TextOpacityPct", 40, path.c_str()), 10, 100);
    int fps              = GetPrivateProfileIntW(L"ShuBean", L"FpsCap", 60, path.c_str());
    cfg.fpsCap           = (fps == 30 || fps == 120) ? fps : 60;
    cfg.speedMode        = GetPrivateProfileIntW(L"ShuBean", L"SpeedMode", 1, path.c_str()) != 0 ? 1 : 0;
    cfg.stickerBorder    = GetPrivateProfileIntW(L"ShuBean", L"StickerBorder", 1, path.c_str()) != 0;
    cfg.silenceMode      = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"GameSilence", 1, path.c_str()), 0, 2);
    cfg.hideInCapture    = GetPrivateProfileIntW(L"ShuBean", L"HideInCapture", 0, path.c_str()) != 0;
    cfg.firstRunTipShown = GetPrivateProfileIntW(L"ShuBean", L"FirstRunTipShown", 0, path.c_str()) != 0;
    reloadWhitelistFromIni(cfg, path);
}

// Lightweight wide-string formatting helpers (avoids pulling ~15 KB of wide-printf CRT tables into the GUI binary!)
struct WBuf {
    wchar_t* dst;
    size_t   cap;
    size_t   len = 0;

    WBuf(wchar_t* buf, size_t capacity) : dst(buf), cap(capacity) {
        if (cap > 0) dst[0] = L'\0';
    }
    void push(wchar_t ch) {
        if (len + 1 < cap) {
            dst[len++] = ch;
            dst[len] = L'\0';
        }
    }
    void append(const wchar_t* s) {
        if (!s) return;
        while (*s && len + 1 < cap) {
            dst[len++] = *s++;
        }
        if (cap > 0) dst[len] = L'\0';
    }
    void appendInt(long long v) {
        if (v < 0) {
            push(L'-');
            unsigned long long uv = static_cast<unsigned long long>(-(v + 1)) + 1ULL;
            appendUInt(uv);
        } else {
            appendUInt(static_cast<unsigned long long>(v));
        }
    }
    void appendUInt(unsigned long long v) {
        wchar_t tmp[24];
        size_t n = 0;
        do {
            tmp[n++] = static_cast<wchar_t>(L'0' + (v % 10ULL));
            v /= 10ULL;
        } while (v > 0 && n < std::size(tmp));
        while (n > 0) push(tmp[--n]);
    }
    void appendFixed1(double v) {
        if (!(v >= 0.0)) v = 0.0;
        if (v > 9999.9) v = 9999.9;
        long long tenths = static_cast<long long>(std::llround(v * 10.0));
        appendInt(tenths / 10);
        push(L'.');
        push(static_cast<wchar_t>(L'0' + (tenths % 10)));
    }
};

bool saveConfig(const AppConfig& cfg, const std::wstring& path) {
    bool ok = true;
    auto writeInt = [&](const wchar_t* key, int val) {
        wchar_t buf[32];
        WBuf wb(buf, std::size(buf));
        wb.appendInt(val);
        if (!WritePrivateProfileStringW(L"ShuBean", key, buf, path.c_str())) ok = false;
    };
    writeInt(L"BeanId", cfg.beanId);
    writeInt(L"DisplayAllMonitors", cfg.displayAllMonitors ? 1 : 0);
    {
        std::wstring joined;
        for (size_t i = 0; i < cfg.enabledMonitors.size(); ++i) {
            if (i > 0) joined.push_back(L';');
            joined += cfg.enabledMonitors[i];
        }
        if (!WritePrivateProfileStringW(L"ShuBean", L"EnabledMonitors", joined.c_str(), path.c_str())) ok = false;
    }
    writeInt(L"SizePct", cfg.sizePct);
    writeInt(L"BehaviorMode", cfg.behaviorMode);
    writeInt(L"FollowDistPx", cfg.followDistPx);
    writeInt(L"NormalOpacityPct", cfg.normalOpacityPct);
    // Write coordinate pair BEFORE validity marker so a partial write can never publish stale/missing coords!
    if (cfg.hasStationaryPos) {
        writeInt(L"StationaryX", cfg.stationaryX);
        writeInt(L"StationaryY", cfg.stationaryY);
    }
    writeInt(L"HasStationaryPos", cfg.hasStationaryPos ? 1 : 0);
    writeInt(L"TextOpacityPct", cfg.textOpacityPct);
    writeInt(L"FpsCap", cfg.fpsCap);
    writeInt(L"SpeedMode", cfg.speedMode);
    writeInt(L"StickerBorder", cfg.stickerBorder ? 1 : 0);
    writeInt(L"GameSilence", cfg.silenceMode);
    writeInt(L"HideInCapture", cfg.hideInCapture ? 1 : 0);
    // Note: Whitelist and FirstRunTipShown are persisted only by their dedicated handlers so external edits to
    // preferences.ini are never silently overwritten when toggling FPS/size/bean!
    return ok;
}

int logicalSizeFromPct(int sizePct) {
    int clamped = std::clamp(sizePct, MIN_SIZE_PCT, MAX_SIZE_PCT);
    return static_cast<int>(std::lround(BASE_LOGICAL_SIZE * (clamped / 100.0)));
}

float getDpiForPoint(int x, int y) {
    POINT pt{x, y};
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static auto fn = []() -> GetDpiForMonitorFn {
        HMODULE mod = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!mod) mod = GetModuleHandleW(L"shcore.dll");
        return mod ? reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(mod, "GetDpiForMonitor")) : nullptr;
    }();
    if (fn) {
        UINT dx = 96, dy = 96;
        if (SUCCEEDED(fn(mon, 0, &dx, &dy)) && dx > 0) {
            return static_cast<float>(dx) / 96.0f;
        }
    }
    return 1.0f;
}

shu::WorkBounds getWorkBoundsForPoint(int x, int y, int pixSize) {
    shu::WorkBounds wb;
    POINT pt{x, y};
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) {
        return wb;
    }
    const RECT& wa = mi.rcWork;
    const float padL = pixSize * 0.38f;
    const float padR = pixSize * 0.38f;
    const float padT = pixSize * 0.62f; // Covers upper Sleep Zzz extent (~0.612*pixSize) even at 510px (250%)
    const float padB = pixSize * 0.22f;
    wb.minX = static_cast<float>(wa.left) + padL;
    wb.maxX = static_cast<float>(wa.right) - padR;
    wb.minY = static_cast<float>(wa.top) + padT;
    wb.maxY = static_cast<float>(wa.bottom) - padB;
    if (wb.minX > wb.maxX) {
        float mid = 0.5f * (static_cast<float>(wa.left) + static_cast<float>(wa.right));
        wb.minX = wb.maxX = mid;
    }
    if (wb.minY > wb.maxY) {
        float mid = 0.5f * (static_cast<float>(wa.top) + static_cast<float>(wa.bottom));
        wb.minY = wb.maxY = mid;
    }
    wb.valid = true;
    return wb;
}

// Outer-screen-edge visibility bounds for Follow mode:
// - Uses rcMonitor (allows following naturally down to the taskbar & top tab bar)
// - Unconstrained across shared multi-monitor seams (zero resistance when crossing displays)
// - Edge margin m <= 0.58 * stopRadius guarantees hypot(m, m) <= 0.82 * stopRadius < stopRadius
//   at every screen edge & corner, mathematically eliminating edge-bounce/teleport loops!
shu::WorkBounds getFollowBoundsForPoint(int posX, int posY, int curX, int curY,
                                        int pixSize, float followDistLogical, float dpi) {
    shu::WorkBounds fb;
    POINT posPt{posX, posY};
    POINT curPt{curX, curY};
    HMONITOR posMon = MonitorFromPoint(posPt, MONITOR_DEFAULTTONEAREST);
    HMONITOR curMon = MonitorFromPoint(curPt, MONITOR_DEFAULTTONEAREST);
    bool offAllMonitors = (MonitorFromPoint(posPt, MONITOR_DEFAULTTONULL) == nullptr);
    if (posMon != curMon && !offAllMonitors) {
        return fb; // Crossing between monitors -> leave completely unconstrained
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(posMon, &mi)) {
        return fb;
    }
    const RECT& rc = mi.rcMonitor;
    const float safeDpi = std::max(dpi, 0.5f);
    const float stopR = shu::clampf(followDistLogical, 30.0f, 400.0f) * safeDpi;
    const float m = std::min(static_cast<float>(pixSize) * 0.24f, stopR * 0.58f);

    const int probeY = std::clamp(posY, static_cast<int>(rc.top), static_cast<int>(rc.bottom - 1));
    const int probeX = std::clamp(posX, static_cast<int>(rc.left), static_cast<int>(rc.right - 1));
    bool hasLeftMon   = (MonitorFromPoint(POINT{rc.left - 2, probeY}, MONITOR_DEFAULTTONULL) != nullptr);
    bool hasRightMon  = (MonitorFromPoint(POINT{rc.right + 1, probeY}, MONITOR_DEFAULTTONULL) != nullptr);
    bool hasTopMon    = (MonitorFromPoint(POINT{probeX, rc.top - 2}, MONITOR_DEFAULTTONULL) != nullptr);
    bool hasBottomMon = (MonitorFromPoint(POINT{probeX, rc.bottom + 1}, MONITOR_DEFAULTTONULL) != nullptr);

    fb.minX = hasLeftMon   ? -1e7f : (static_cast<float>(rc.left) + m);
    fb.maxX = hasRightMon  ?  1e7f : (static_cast<float>(rc.right) - m);
    fb.minY = hasTopMon    ? -1e7f : (static_cast<float>(rc.top) + m);
    fb.maxY = hasBottomMon ?  1e7f : (static_cast<float>(rc.bottom) - m);
    if (fb.minX > fb.maxX) {
        float mid = 0.5f * (static_cast<float>(rc.left) + static_cast<float>(rc.right));
        fb.minX = fb.maxX = mid;
    }
    if (fb.minY > fb.maxY) {
        float mid = 0.5f * (static_cast<float>(rc.top) + static_cast<float>(rc.bottom));
        fb.minY = fb.maxY = mid;
    }
    fb.valid = true;
    return fb;
}

int computePixSize(const AppConfig& cfg, float dpi) {
    return std::clamp(static_cast<int>(std::lround(logicalSizeFromPct(cfg.sizePct) * dpi)), 80, 520);
}

void destroySurface(AppState& app) {
    if (app.memDC) {
        if (app.oldBmp) SelectObject(app.memDC, app.oldBmp);
        if (app.dibBmp) DeleteObject(app.dibBmp);
        DeleteDC(app.memDC);
    } else if (app.dibBmp) {
        DeleteObject(app.dibBmp);
    }
    app.memDC = nullptr;
    app.dibBmp = nullptr;
    app.oldBmp = nullptr;
    app.dibBits = nullptr;
    app.bufW = 0;
    app.bufH = 0;
}

// Transactional DIB surface creation: builds and validates new GDI resources before replacing
// the previous working surface, eliminating null-pointer write crashes on allocation failure!
bool ensureSurface(AppState& app, int w, int h, bool forceRecreate = false) {
    if (!forceRecreate && app.bufW == w && app.bufH == h && app.memDC && app.dibBmp && app.dibBits) {
        return true;
    }
    if (w <= 0 || h <= 0) return false;

    HDC screenDC = GetDC(nullptr);
    if (!screenDC) return false;
    HDC newDC = CreateCompatibleDC(screenDC);
    ReleaseDC(nullptr, screenDC);
    if (!newDC) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP newBmp = CreateDIBSection(newDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!newBmp || !bits) {
        if (newBmp) DeleteObject(newBmp);
        DeleteDC(newDC);
        return false;
    }

    HGDIOBJ prevObj = SelectObject(newDC, newBmp);
    if (!prevObj || prevObj == HGDI_ERROR) {
        DeleteObject(newBmp);
        DeleteDC(newDC);
        return false;
    }

    destroySurface(app);
    app.memDC = newDC;
    app.dibBmp = newBmp;
    app.oldBmp = static_cast<HBITMAP>(prevObj);
    app.dibBits = static_cast<uint8_t*>(bits);
    app.bufW = w;
    app.bufH = h;
    ++app.surfaceGen;
    app.lastPresented = false;
    return true;
}

HICON createBeanTrayIcon(shu::ShuRenderer& renderer, shu::BeanId bean, bool& outOwned) {
    outOwned = false;
    // Render oversized (128x128), auto-crop transparent margins around the bean,
    // and downsample cleanly to 64x64 so the tray icon fills the slot edge-to-edge on high-DPI taskbars!
    constexpr int SRC = 128;
    constexpr int S   = 64;
    std::vector<uint8_t> srcBgra(SRC * SRC * 4, 0);
    shu::ShuPose p = shu::ShuPose::rest();
    p.yaw = -0.35f;
    shu::RenderOpts ro;
    ro.bean = bean;
    ro.width = SRC;
    ro.height = SRC;
    ro.scale = 1.25f;
    ro.cameraElevDeg = 12.0f;
    ro.stickerBorder = true;
    ro.groundShadow = false;
    ro.enableFx = false;
    renderer.render(p, ro, srcBgra.data(), false);

    int minX = SRC, minY = SRC, maxX = -1, maxY = -1;
    for (int y = 0; y < SRC; ++y) {
        const uint8_t* row = srcBgra.data() + static_cast<size_t>(y) * SRC * 4;
        for (int x = 0; x < SRC; ++x) {
            if (row[x * 4 + 3] > 8) {
                if (x < minX) minX = x;
                if (y < minY) minY = y;
                if (x > maxX) maxX = x;
                if (y > maxY) maxY = y;
            }
        }
    }

    std::vector<uint8_t> bgra(S * S * 4, 0);
    if (maxX >= minX && maxY >= minY) {
        int bw = maxX - minX + 1;
        int bh = maxY - minY + 1;
        int side = std::max(bw, bh);
        float paddedSide = static_cast<float>(side) * 1.03f;
        float cx = 0.5f * static_cast<float>(minX + maxX + 1);
        float cy = 0.5f * static_cast<float>(minY + maxY + 1);
        float cropX0 = cx - 0.5f * paddedSide;
        float cropY0 = cy - 0.5f * paddedSide;
        float step = paddedSide / static_cast<float>(S);

        for (int dy = 0; dy < S; ++dy) {
            for (int dx = 0; dx < S; ++dx) {
                float accB = 0.0f, accG = 0.0f, accR = 0.0f, accA = 0.0f;
                for (int sy = 0; sy < 4; ++sy) {
                    float fy = cropY0 + (static_cast<float>(dy) + (sy + 0.5f) * 0.25f) * step - 0.5f;
                    int iy = std::clamp(static_cast<int>(std::lround(fy)), 0, SRC - 1);
                    const uint8_t* srow = srcBgra.data() + static_cast<size_t>(iy) * SRC * 4;
                    for (int sx = 0; sx < 4; ++sx) {
                        float fx = cropX0 + (static_cast<float>(dx) + (sx + 0.5f) * 0.25f) * step - 0.5f;
                        int ix = std::clamp(static_cast<int>(std::lround(fx)), 0, SRC - 1);
                        if (fx >= -0.5f && fx <= SRC - 0.5f && fy >= -0.5f && fy <= SRC - 0.5f) {
                            accB += srow[ix * 4 + 0];
                            accG += srow[ix * 4 + 1];
                            accR += srow[ix * 4 + 2];
                            accA += srow[ix * 4 + 3];
                        }
                    }
                }
                constexpr float inv16 = 1.0f / 16.0f;
                uint8_t* outPx = bgra.data() + (static_cast<size_t>(dy) * S + dx) * 4;
                outPx[0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(accB * inv16)), 0, 255));
                outPx[1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(accG * inv16)), 0, 255));
                outPx[2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(accR * inv16)), 0, 255));
                outPx[3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(accA * inv16)), 0, 255));
            }
        }
    }

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = S;
    bi.bV5Height = -S;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP hColor = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);
    if (!hColor || !bits) {
        if (hColor) DeleteObject(hColor);
        return LoadIconW(nullptr, IDI_APPLICATION);
    }
    std::memcpy(bits, bgra.data(), bgra.size());
    HBITMAP hMask = CreateBitmap(S, S, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(hColor);
    if (hMask) DeleteObject(hMask);
    if (icon) {
        outOwned = true;
        return icon;
    }
    return LoadIconW(nullptr, IDI_APPLICATION);
}

void applyCaptureAffinity(AppState& app) {
    if (!app.overlayHwnd) return;
    // Avoid calling SetWindowDisplayAffinity unnecessarily when hideInCapture is disabled at startup!
    if (!app.cfg.hideInCapture && !app.captureAffinityApplied) return;
    DWORD aff = app.cfg.hideInCapture ? 0x00000011u : 0x00000000u;
    if (SetWindowDisplayAffinity(app.overlayHwnd, aff)) {
        app.captureAffinityApplied = app.cfg.hideInCapture;
    }
}

void configureOverlayDwm(HWND hwnd) {
    if (!hwnd) return;
    // Disable DWM non-client rendering, transitions, and Win11 rounded-corner chrome on pure per-pixel layered popup
    DWORD ncrp = 1; // DWMNCRP_DISABLED
    DwmSetWindowAttribute(hwnd, 2 /*DWMWA_NCRENDERING_POLICY*/, &ncrp, sizeof(ncrp));
    BOOL disableTrans = TRUE;
    DwmSetWindowAttribute(hwnd, 3 /*DWMWA_TRANSITIONS_FORCEDISABLED*/, &disableTrans, sizeof(disableTrans));
    DWORD cornerPref = 1; // DWMWCP_DONOTROUND
    DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &cornerPref, sizeof(cornerPref));
}


BOOL CALLBACK enumMonitorProc(HMONITOR hMon, HDC, LPRECT, LPARAM dwData) {
    auto* list = reinterpret_cast<std::vector<MonitorSlot>*>(dwData);
    if (!list || list->size() >= MAX_MONITOR_SLOTS) return TRUE;
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi)) {
        MonitorSlot slot;
        slot.rc = mi.rcMonitor;
        slot.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        slot.deviceName = mi.szDevice;
        list->push_back(slot);
    }
    return TRUE;
}

void refreshMonitors(AppState& app) {
    app.monitors.clear();
    EnumDisplayMonitors(nullptr, nullptr, enumMonitorProc, reinterpret_cast<LPARAM>(&app.monitors));
    std::sort(app.monitors.begin(), app.monitors.end(), [](const MonitorSlot& a, const MonitorSlot& b) {
        if (a.rc.left != b.rc.left) return a.rc.left < b.rc.left;
        return a.rc.top < b.rc.top;
    });
    for (size_t i = 0; i < app.monitors.size(); ++i) {
        app.monitors[i].index = static_cast<int>(i + 1);
    }
    app.monitorsDirty = false;
}

bool isMonitorEnabled(const AppConfig& cfg, const std::wstring& deviceName) {
    for (const auto& name : cfg.enabledMonitors) {
        if (name == deviceName) return true;
    }
    return false;
}

void toggleMonitorEnabled(AppConfig& cfg, const std::wstring& deviceName) {
    for (auto it = cfg.enabledMonitors.begin(); it != cfg.enabledMonitors.end(); ++it) {
        if (*it == deviceName) {
            cfg.enabledMonitors.erase(it);
            return;
        }
    }
    cfg.enabledMonitors.push_back(deviceName);
}

int countCheckedMonitors(const AppState& app) {
    int cnt = 0;
    for (const auto& m : app.monitors) {
        if (isMonitorEnabled(app.cfg, m.deviceName)) ++cnt;
    }
    return cnt;
}

bool isCursorOnAllowedMonitor(AppState& app, POINT pt) {
    if (app.cfg.displayAllMonitors) return true;
    if (app.monitorsDirty || app.monitors.empty()) refreshMonitors(app);
    for (const auto& m : app.monitors) {
        if (PtInRect(&m.rc, pt)) {
            return isMonitorEnabled(app.cfg, m.deviceName);
        }
    }
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi)) {
        return isMonitorEnabled(app.cfg, mi.szDevice);
    }
    return false;
}

constexpr const wchar_t* AUTO_START_REG_PATH = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* AUTO_START_VAL_NAME = L"ShuBeanCursorDesktop";

std::wstring getCurrentExeQuotedPath() {
    wchar_t exePath[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return L"";
    std::wstring out;
    out.push_back(L'"');
    out.append(exePath, len);
    out.push_back(L'"');
    return out;
}

bool isAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, AUTO_START_REG_PATH, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    wchar_t buf[MAX_PATH + 32]{};
    DWORD cb = sizeof(buf);
    LONG rc = RegQueryValueExW(hKey, AUTO_START_VAL_NAME, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &cb);
    RegCloseKey(hKey);
    return (rc == ERROR_SUCCESS) && (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0] != L'\0';
}

bool setAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, AUTO_START_REG_PATH, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    LONG rc = ERROR_SUCCESS;
    if (enable) {
        std::wstring cmd = getCurrentExeQuotedPath();
        if (cmd.empty()) {
            RegCloseKey(hKey);
            return false;
        }
        DWORD cb = static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t));
        rc = RegSetValueExW(hKey, AUTO_START_VAL_NAME, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(cmd.c_str()), cb);
    } else {
        rc = RegDeleteValueW(hKey, AUTO_START_VAL_NAME);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

void setDefaultTrayTip(NOTIFYICONDATAW& nid, int beanId) {
    WBuf tipInit(nid.szTip, std::size(nid.szTip));
    tipInit.append(L"龙泡泡桌面指针(");
    tipInit.append(beanNameCn(beanId));
    tipInit.append(L"·双击暂停/右键菜单)");
}

bool parseSizePctText(const wchar_t* s, int& outPct) {
    if (!s) return false;
    while (*s == L' ' || *s == L'\t') ++s;
    if (*s < L'0' || *s > L'9') return false;
    int val = 0;
    while (*s >= L'0' && *s <= L'9') {
        val = val * 10 + (*s - L'0');
        if (val > 9999) return false;
        ++s;
    }
    while (*s == L' ' || *s == L'\t') ++s;
    if (*s == L'%') {
        ++s;
        while (*s == L' ' || *s == L'\t') ++s;
    }
    if (*s != L'\0') return false;
    if (val < MIN_SIZE_PCT || val > MAX_SIZE_PCT) return false;
    outPct = val;
    return true;
}

void setSizeDlgEditInt(AppState& app, int pct) {
    if (!app.sizeDlgEdit || !IsWindow(app.sizeDlgEdit)) return;
    wchar_t buf[16];
    WBuf wb(buf, std::size(buf));
    wb.appendInt(pct);
    app.sizeDlgUpdating = true;
    SetWindowTextW(app.sizeDlgEdit, buf);
    app.sizeDlgUpdating = false;
}

void setSizeDlgHint(AppState& app, const wchar_t* text, bool isError) {
    app.sizeDlgHintErr = isError;
    if (app.sizeDlgHint && IsWindow(app.sizeDlgHint)) {
        SetWindowTextW(app.sizeDlgHint, text);
        InvalidateRect(app.sizeDlgHint, nullptr, TRUE);
    }
}

void adjustWindowRectForDpiCompat(RECT* rc, DWORD style, DWORD exStyle, UINT dpiVal) {
    using AdjustForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    static auto fn = []() -> AdjustForDpiFn {
        HMODULE mod = GetModuleHandleW(L"user32.dll");
        return mod ? reinterpret_cast<AdjustForDpiFn>(GetProcAddress(mod, "AdjustWindowRectExForDpi")) : nullptr;
    }();
    if (fn && fn(rc, style, FALSE, exStyle, dpiVal)) return;
    AdjustWindowRectEx(rc, style, FALSE, exStyle);
}

HFONT createDialogFontForDpi(UINT dpiVal) {
    return CreateFontW(-MulDiv(9, static_cast<int>(dpiVal), 72),
                       0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
}

void layoutSizeDialogControls(HWND dlg, HFONT font, UINT dpiVal) {
    float scale = static_cast<float>(dpiVal) / 96.0f;
    auto S = [scale](int px) -> int {
        return static_cast<int>(std::lround(px * scale));
    };
    struct CtrlLayout { int id; int x, y, w, h; };
    const CtrlLayout items[] = {
        {IDC_SIZE_PROMPT,  16,  14, 284, 20},
        {IDC_SIZE_EDIT,    16,  40,  96, 26},
        {IDC_SIZE_UNIT,   118,  44, 186, 20},
        {IDC_SIZE_HINT,    16,  73, 284, 20},
        {IDOK,             82, 100,  68, 26},
        {IDC_SIZE_APPLY,  156, 100,  68, 26},
        {IDCANCEL,        230, 100,  68, 26},
    };
    for (const auto& it : items) {
        HWND c = GetDlgItem(dlg, it.id);
        if (!c) continue;
        if (font) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        MoveWindow(c, S(it.x), S(it.y), S(it.w), S(it.h), TRUE);
    }
    InvalidateRect(dlg, nullptr, TRUE);
}

bool applySizePctFromDialog(AppState& app, bool closeOnSuccess) {
    if (!app.sizeDlgEdit || !IsWindow(app.sizeDlgEdit)) return false;
    wchar_t buf[32]{};
    GetWindowTextW(app.sizeDlgEdit, buf, static_cast<int>(std::size(buf)));
    int pct = 0;
    if (!parseSizePctText(buf, pct)) {
        setSizeDlgHint(app, L"请输入40-250之间的整数", true);
        MessageBeep(MB_ICONWARNING);
        SetFocus(app.sizeDlgEdit);
        SendMessageW(app.sizeDlgEdit, EM_SETSEL, 0, -1);
        return false;
    }
    app.cfg.sizePct = pct;
    bool saved = saveConfig(app.cfg, app.configPath);
    if (!saved) {
        setSizeDlgHint(app, L"已生效(配置写入失败，请检查目录权限)", true);
        return true;
    }
    if (closeOnSuccess) {
        if (app.sizeDlgHwnd && IsWindow(app.sizeDlgHwnd)) {
            DestroyWindow(app.sizeDlgHwnd);
        }
    } else {
        wchar_t msgBuf[64];
        WBuf mb(msgBuf, std::size(msgBuf));
        mb.append(L"已应用：");
        mb.appendInt(pct);
        mb.append(L"%(实时生效)");
        setSizeDlgHint(app, msgBuf, false);
    }
    return true;
}

LRESULT CALLBACK sizeDlgWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (!g_app) return DefWindowProcW(hwnd, msg, wp, lp);
    auto& app = *g_app;
    switch (msg) {
        case DM_GETDEFID:
            return (DC_HASDEFID << 16) | IDOK;
        case WM_ACTIVATE:
            if (LOWORD(wp) != WA_INACTIVE && app.sizeDlgEdit && IsWindow(app.sizeDlgEdit)) {
                HWND focused = GetFocus();
                if (!focused || (focused != hwnd && !IsChild(hwnd, focused))) {
                    SetFocus(app.sizeDlgEdit);
                }
            }
            return 0;
        case WM_DPICHANGED: {
            UINT newDpi = HIWORD(wp);
            if (newDpi < 48 || newDpi > 480) newDpi = 96;
            const RECT* suggested = reinterpret_cast<const RECT*>(lp);
            if (suggested) {
                SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            HFONT newFont = createDialogFontForDpi(newDpi);
            HFONT oldFont = app.sizeDlgFont;
            if (newFont) app.sizeDlgFont = newFont;
            layoutSizeDialogControls(hwnd, app.sizeDlgFont, newDpi);
            if (newFont && oldFont) DeleteObject(oldFont);
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            HWND ctrl = reinterpret_cast<HWND>(lp);
            SetBkMode(hdc, TRANSPARENT);
            if (ctrl == app.sizeDlgHint && app.sizeDlgHintErr) {
                SetTextColor(hdc, RGB(196, 43, 28));
            } else {
                SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
            }
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
        }
        case WM_COMMAND: {
            WORD id = LOWORD(wp);
            WORD code = HIWORD(wp);
            if (id == IDOK && (code == BN_CLICKED || code == 0)) {
                applySizePctFromDialog(app, true);
                return 0;
            }
            if (id == IDC_SIZE_APPLY && code == BN_CLICKED) {
                applySizePctFromDialog(app, false);
                return 0;
            }
            if (id == IDCANCEL && (code == BN_CLICKED || code == 0)) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDC_SIZE_EDIT && code == EN_CHANGE && !app.sizeDlgUpdating) {
                setSizeDlgHint(app, L"支持40%-250%，按Enter确认/Esc取消", false);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            if (app.sizeDlgHwnd == hwnd) {
                app.sizeDlgHwnd = nullptr;
                app.sizeDlgEdit = nullptr;
                app.sizeDlgHint = nullptr;
                app.sizeDlgHintErr = false;
                app.sizeDlgUpdating = false;
                if (app.sizeDlgFont) {
                    DeleteObject(app.sizeDlgFont);
                    app.sizeDlgFont = nullptr;
                }
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void showCustomSizeDialog(AppState& app) {
    if (app.sizeDlgHwnd && IsWindow(app.sizeDlgHwnd)) {
        // Bring existing dialog forward without discarding pending text the user is typing!
        ShowWindow(app.sizeDlgHwnd, SW_RESTORE);
        SetForegroundWindow(app.sizeDlgHwnd);
        if (app.sizeDlgEdit && IsWindow(app.sizeDlgEdit)) {
            SetFocus(app.sizeDlgEdit);
        }
        return;
    }

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool s_classRegistered = false;
    if (!s_classRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = sizeDlgWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"ShuBeanSizeDlgClass";
        if (RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            s_classRegistered = true;
        }
    }

    POINT pt{};
    GetCursorPos(&pt);
    float dlgDpi = getDpiForPoint(pt.x, pt.y);
    UINT dpiVal = static_cast<UINT>(std::clamp<int>(static_cast<int>(std::lround(96.0f * dlgDpi)), 48, 480));
    auto S = [dpiVal](int px) -> int {
        return static_cast<int>(std::lround(px * (static_cast<float>(dpiVal) / 96.0f)));
    };

    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_DLGMODALFRAME;
    RECT wr{0, 0, S(316), S(138)};
    adjustWindowRectForDpiCompat(&wr, style, exStyle, dpiVal);
    const int ww = wr.right - wr.left;
    const int wh = wr.bottom - wr.top;

    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    int wx = pt.x - ww / 2;
    int wy = pt.y - wh / 2;
    if (GetMonitorInfoW(mon, &mi)) {
        const RECT& wa = mi.rcWork;
        wx = (wa.left + wa.right - ww) / 2;
        wy = (wa.top + wa.bottom - wh) / 2;
        wx = std::clamp(wx, static_cast<int>(wa.left), std::max<int>(wa.left, wa.right - ww));
        wy = std::clamp(wy, static_cast<int>(wa.top),  std::max<int>(wa.top,  wa.bottom - wh));
    }

    HFONT font = createDialogFontForDpi(dpiVal);

    HWND dlg = CreateWindowExW(exStyle, L"ShuBeanSizeDlgClass", L"自定义龙泡泡尺寸",
                               style, wx, wy, ww, wh, nullptr, nullptr, hInst, nullptr);
    if (!dlg) {
        if (font) DeleteObject(font);
        return;
    }

    app.sizeDlgHwnd = dlg;
    app.sizeDlgFont = font;
    app.sizeDlgHintErr = false;

    CreateWindowExW(0, L"STATIC", L"请输入尺寸百分比(40%-250%)：",
                    WS_CHILD | WS_VISIBLE, 0, 0, 0, 0,
                    dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_SIZE_PROMPT)), hInst, nullptr);
    HWND hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_AUTOHSCROLL, 0, 0, 0, 0,
                    dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_SIZE_EDIT)), hInst, nullptr);
    CreateWindowExW(0, L"STATIC", L"% (默认100%，推荐60%-180%)",
                    WS_CHILD | WS_VISIBLE, 0, 0, 0, 0,
                    dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_SIZE_UNIT)), hInst, nullptr);
    HWND hHint = CreateWindowExW(0, L"STATIC", L"支持40%-250%，按Enter确认/Esc取消",
                    WS_CHILD | WS_VISIBLE, 0, 0, 0, 0,
                    dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_SIZE_HINT)), hInst, nullptr);
    CreateWindowExW(0, L"BUTTON", L"确定",
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 0, 0, 0,
                    dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDOK)), hInst, nullptr);
    CreateWindowExW(0, L"BUTTON", L"应用",
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0,
                    dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_SIZE_APPLY)), hInst, nullptr);
    CreateWindowExW(0, L"BUTTON", L"取消",
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0,
                    dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDCANCEL)), hInst, nullptr);

    layoutSizeDialogControls(dlg, font, dpiVal);

    app.sizeDlgEdit = hEdit;
    app.sizeDlgHint = hHint;
    if (hEdit) {
        SendMessageW(hEdit, EM_SETLIMITTEXT, 16, 0);
        setSizeDlgEditInt(app, app.cfg.sizePct);
    }

    SetForegroundWindow(dlg);
    if (hEdit) {
        SetFocus(hEdit);
        SendMessageW(hEdit, EM_SETSEL, 0, -1);
    }
}

void cancelPlacePick(AppState& app, bool restorePrev) {
    if (!app.placePickActive) return;
    app.placePickActive = false;
    app.mouse.pickEventPending = false;
    if (restorePrev) {
        app.cfg.paused = app.placePickPrevPaused;
        app.cfg.behaviorMode = app.placePickPrevMode;
        if (app.cfg.behaviorMode == 2) {
            app.controller.setPosition(app.placePickPrevX, app.placePickPrevY);
        }
        float curDpi = getDpiForPoint(static_cast<int>(std::floor(app.controller.posX)),
                                      static_cast<int>(std::floor(app.controller.posY)));
        shu::WorkBounds wb = getWorkBoundsForPoint(static_cast<int>(std::floor(app.controller.posX)),
                                                   static_cast<int>(std::floor(app.controller.posY)),
                                                   computePixSize(app.cfg, curDpi));
        app.controller.onBehaviorModeChanged(static_cast<shu::BehaviorMode>(app.cfg.behaviorMode), wb);
        app.dpiDirty = true;
    }
    setDefaultTrayTip(app.nid, app.cfg.beanId);
    if (app.shell) app.shell->updateTrayTip(app.nid.szTip);
}

void showTrayMenu(AppState& app) {
    if (app.menuOpen) return;
    app.menuOpen = true;
    cancelPlacePick(app, true);

    HMENU hMenu = CreatePopupMenu();

    HMENU hBean = CreatePopupMenu();
    AppendMenuW(hBean, MF_STRING | (app.cfg.beanId == 0 ? MF_CHECKED : 0), CMD_BEAN_SHU,  L"黍泡泡(Shu Bean)");
    AppendMenuW(hBean, MF_STRING | (app.cfg.beanId == 1 ? MF_CHECKED : 0), CMD_BEAN_NIAN, L"年泡泡(Nian Bean)");
    AppendMenuW(hBean, MF_STRING | (app.cfg.beanId == 2 ? MF_CHECKED : 0), CMD_BEAN_DUSK, L"夕泡泡(Dusk Bean)");
    AppendMenuW(hBean, MF_STRING | (app.cfg.beanId == 3 ? MF_CHECKED : 0), CMD_BEAN_TANGTANG, L"汤汤 (山团团)");

    HMENU hMode = CreatePopupMenu();
    AppendMenuW(hMode, MF_STRING | (app.cfg.behaviorMode == 0 ? MF_CHECKED : 0), CMD_MODE_FOLLOW, L"跟随鼠标(默认)");
    AppendMenuW(hMode, MF_STRING | (app.cfg.behaviorMode == 1 ? MF_CHECKED : 0), CMD_MODE_ROAM,   L"自由散步(桌面漫游·不挡鼠标)");
    AppendMenuW(hMode, MF_STRING | (app.cfg.behaviorMode == 2 ? MF_CHECKED : 0), CMD_MODE_STATIC, L"站着不动(原地停驻)");
    AppendMenuW(hMode, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMode, MF_STRING | (app.rawInputRegistered ? 0 : MF_GRAYED), CMD_PLACE_PICK, L"点击桌面指定停靠点(左键放置)...");
    AppendMenuW(hMode, MF_STRING, CMD_DOCK_BR,    L"停靠到屏幕右下角");
    AppendMenuW(hMode, MF_STRING, CMD_DOCK_BL,    L"停靠到屏幕左下角");
    AppendMenuW(hMode, MF_STRING, CMD_DOCK_TR,    L"停靠到屏幕右上角");
    AppendMenuW(hMode, MF_STRING, CMD_DOCK_TL,    L"停靠到屏幕左上角");

    HMENU hDist = CreatePopupMenu();
    AppendMenuW(hDist, MF_STRING | (app.cfg.followDistPx ==  36 ? MF_CHECKED : 0), CMD_DIST_36,  L"贴身(36px)");
    AppendMenuW(hDist, MF_STRING | (app.cfg.followDistPx ==  56 ? MF_CHECKED : 0), CMD_DIST_56,  L"标准(56px·默认)");
    AppendMenuW(hDist, MF_STRING | (app.cfg.followDistPx == 100 ? MF_CHECKED : 0), CMD_DIST_100, L"稍远(100px·自动避让光标)");
    AppendMenuW(hDist, MF_STRING | (app.cfg.followDistPx == 160 ? MF_CHECKED : 0), CMD_DIST_160, L"较远(160px·自动避让光标)");
    AppendMenuW(hDist, MF_STRING | (app.cfg.followDistPx == 240 ? MF_CHECKED : 0), CMD_DIST_240, L"远离(240px·自动避让光标)");
    AppendMenuW(hDist, MF_STRING | (app.cfg.followDistPx == 340 ? MF_CHECKED : 0), CMD_DIST_340, L"超远(340px·自动避让光标)");

    const bool isPresetSize = (app.cfg.sizePct == 75 || app.cfg.sizePct == 100 ||
                               app.cfg.sizePct == 125 || app.cfg.sizePct == 150);
    HMENU hSize = CreatePopupMenu();
    AppendMenuW(hSize, MF_STRING | (app.cfg.sizePct ==  75 ? MF_CHECKED : 0), CMD_SIZE_75,  L"75%(小)");
    AppendMenuW(hSize, MF_STRING | (app.cfg.sizePct == 100 ? MF_CHECKED : 0), CMD_SIZE_100, L"100%(中·默认)");
    AppendMenuW(hSize, MF_STRING | (app.cfg.sizePct == 125 ? MF_CHECKED : 0), CMD_SIZE_125, L"125%(大)");
    AppendMenuW(hSize, MF_STRING | (app.cfg.sizePct == 150 ? MF_CHECKED : 0), CMD_SIZE_150, L"150%(特大)");
    AppendMenuW(hSize, MF_SEPARATOR, 0, nullptr);
    wchar_t customSizeItem[64];
    WBuf csi(customSizeItem, std::size(customSizeItem));
    if (!isPresetSize) {
        csi.append(L"自定义百分比(当前");
        csi.appendInt(app.cfg.sizePct);
        csi.append(L"%)...");
    } else {
        csi.append(L"自定义百分比...");
    }
    AppendMenuW(hSize, MF_STRING | (!isPresetSize ? MF_CHECKED : 0), CMD_SIZE_CUSTOM, customSizeItem);

    HMENU hNormOp = CreatePopupMenu();
    AppendMenuW(hNormOp, MF_STRING | (app.cfg.normalOpacityPct == 100 ? MF_CHECKED : 0), CMD_NORM_OP_100, L"100%(完全不透明·默认)");
    AppendMenuW(hNormOp, MF_STRING | (app.cfg.normalOpacityPct ==  85 ? MF_CHECKED : 0), CMD_NORM_OP_85,  L"85%");
    AppendMenuW(hNormOp, MF_STRING | (app.cfg.normalOpacityPct ==  70 ? MF_CHECKED : 0), CMD_NORM_OP_70,  L"70%");
    AppendMenuW(hNormOp, MF_STRING | (app.cfg.normalOpacityPct ==  55 ? MF_CHECKED : 0), CMD_NORM_OP_55,  L"55%");
    AppendMenuW(hNormOp, MF_STRING | (app.cfg.normalOpacityPct ==  40 ? MF_CHECKED : 0), CMD_NORM_OP_40,  L"40%");
    AppendMenuW(hNormOp, MF_STRING | (app.cfg.normalOpacityPct ==  25 ? MF_CHECKED : 0), CMD_NORM_OP_25,  L"25%");
    AppendMenuW(hNormOp, MF_STRING | (app.cfg.normalOpacityPct ==  15 ? MF_CHECKED : 0), CMD_NORM_OP_15,  L"15%");

    HMENU hTextOp = CreatePopupMenu();
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct == 100 ? MF_CHECKED : 0), CMD_TEXT_PCT_100, L"关闭(100%不透明)");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  80 ? MF_CHECKED : 0), CMD_TEXT_PCT_80,  L"80%");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  60 ? MF_CHECKED : 0), CMD_TEXT_PCT_60,  L"60%");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  40 ? MF_CHECKED : 0), CMD_TEXT_PCT_40,  L"40%(默认)");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  25 ? MF_CHECKED : 0), CMD_TEXT_PCT_25,  L"25%");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  15 ? MF_CHECKED : 0), CMD_TEXT_PCT_15,  L"15%");

    HMENU hFps = CreatePopupMenu();
    AppendMenuW(hFps, MF_STRING | (app.cfg.fpsCap == 120 ? MF_CHECKED : 0), CMD_FPS_120, L"120FPS(高刷丝滑)");
    AppendMenuW(hFps, MF_STRING | (app.cfg.fpsCap ==  60 ? MF_CHECKED : 0), CMD_FPS_60,  L"60FPS(默认)");
    AppendMenuW(hFps, MF_STRING | (app.cfg.fpsCap ==  30 ? MF_CHECKED : 0), CMD_FPS_30,  L"30FPS(省电)");

    HMENU hSpeed = CreatePopupMenu();
    AppendMenuW(hSpeed, MF_STRING | (app.cfg.speedMode == 1 ? MF_CHECKED : 0), CMD_SPEED_TURBO,  L"涡轮加速(按时间平滑加速·默认)");
    AppendMenuW(hSpeed, MF_STRING | (app.cfg.speedMode == 0 ? MF_CHECKED : 0), CMD_SPEED_NORMAL, L"原速(温和慢跑)");

    HMENU hSilence = CreatePopupMenu();
    AppendMenuW(hSilence, MF_STRING | (app.cfg.silenceMode == 1 ? MF_CHECKED : 0), CMD_SILENCE_GAMES, L"仅游戏/锁鼠时隐藏(默认·不误伤浏览器/IDE/播放器)");
    AppendMenuW(hSilence, MF_STRING | (app.cfg.silenceMode == 2 ? MF_CHECKED : 0), CMD_SILENCE_ALL,   L"所有全屏应用都隐藏(含F11视频/PPT)");
    AppendMenuW(hSilence, MF_STRING | (app.cfg.silenceMode == 0 ? MF_CHECKED : 0), CMD_SILENCE_OFF,   L"关闭自动隐藏(始终显示)");
    AppendMenuW(hSilence, MF_SEPARATOR, 0, nullptr);
    app.pendingLastSilenced = app.shell ? app.shell->lastSilencedProcess() : std::wstring{};
    if (!app.pendingLastSilenced.empty() && !whitelistContains(app.cfg.whitelist, app.pendingLastSilenced)) {
        wchar_t addLabel[128];
        WBuf ab(addLabel, std::size(addLabel));
        ab.append(L"放行上次隐藏的程序(");
        ab.append(app.pendingLastSilenced.c_str());
        ab.append(L")");
        AppendMenuW(hSilence, MF_STRING, CMD_WL_ADD_LAST, addLabel);
    }
    AppendMenuW(hSilence, MF_STRING, CMD_WL_OPEN_INI, L"编辑白名单(preferences.ini)...");
    AppendMenuW(hSilence, MF_STRING, CMD_WL_RELOAD,   L"重新加载白名单");
    if (!app.cfg.whitelist.empty()) {
        wchar_t clrLabel[64];
        WBuf cb(clrLabel, std::size(clrLabel));
        cb.append(L"清空白名单(当前");
        cb.appendInt(static_cast<long long>(app.cfg.whitelist.size()));
        cb.append(L"项)");
        AppendMenuW(hSilence, MF_STRING, CMD_WL_CLEAR, clrLabel);
    }

    HMENU hDemo = CreatePopupMenu();
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_HAPPY, L"开心蹦跳(^ ^)");
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_LONG,  L"经典拉长豆(Long Bean)");
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_NOD,   L"点头嗯。");
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_SHOCK, L"惊吓炸毛(O O)");
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_ZOOM,  beanZoomieLabel(app.cfg.beanId));
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_SLEEP, L"慢慢犯困入睡(过渡演示)");

    wchar_t modeLabel[64];
    WBuf mb(modeLabel, std::size(modeLabel));
    mb.append(L"活动模式(");
    mb.append(app.cfg.behaviorMode == 1 ? L"自由散步" : (app.cfg.behaviorMode == 2 ? L"站着不动" : L"跟随鼠标"));
    mb.append(L")");

    wchar_t distLabel[48];
    WBuf db(distLabel, std::size(distLabel));
    db.append(L"与鼠标距离(");
    db.appendInt(app.cfg.followDistPx);
    db.append(L"px)");

    wchar_t normOpLabel[64];
    WBuf nb(normOpLabel, std::size(normOpLabel));
    nb.append(L"常态透明度(");
    nb.appendInt(app.cfg.normalOpacityPct);
    nb.append(L"%)");

    wchar_t sizeLabel[64];
    WBuf sb(sizeLabel, std::size(sizeLabel));
    sb.append(L"龙泡泡尺寸(");
    sb.appendInt(app.cfg.sizePct);
    sb.append(L"%)");

    wchar_t fpsLabel[48];
    WBuf fb(fpsLabel, std::size(fpsLabel));
    fb.append(L"刷新率上限(");
    fb.appendInt(app.cfg.fpsCap);
    fb.append(L"FPS)");

    wchar_t silenceLabel[80];
    WBuf slb(silenceLabel, std::size(silenceLabel));
    slb.append(L"全屏/游戏静默(");
    slb.append(app.cfg.silenceMode == 0 ? L"已关闭" : (app.cfg.silenceMode == 2 ? L"所有全屏" : L"仅游戏"));
    if (!app.cfg.whitelist.empty()) {
        slb.append(L"·白名单");
        slb.appendInt(static_cast<long long>(app.cfg.whitelist.size()));
    }
    slb.append(L")");

    wchar_t textOpLabel[64];
    WBuf opBuf(textOpLabel, std::size(textOpLabel));
    if (app.cfg.textOpacityPct >= 100) {
        opBuf.append(L"选字/输入时透明度(已关闭)");
    } else {
        opBuf.append(L"选字/输入时透明度(");
        opBuf.appendInt(app.cfg.textOpacityPct);
        opBuf.append(L"%)");
    }

    wchar_t beanLabel[64];
    WBuf bnb(beanLabel, std::size(beanLabel));
    bnb.append(L"龙泡泡形象(");
    bnb.append(beanNameCn(app.cfg.beanId));
    bnb.append(L")");

    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hBean),    beanLabel);
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hMode),    modeLabel);
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hDist),    distLabel);
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hSize),    sizeLabel);
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hSpeed),   app.cfg.speedMode == 1 ? L"追逐速度(涡轮加速)" : L"追逐速度(原速)");
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hFps),     fpsLabel);
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hNormOp),  normOpLabel);
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hTextOp),  textOpLabel);
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hSilence), silenceLabel);
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hDemo),    L"动作演示(中键=拉长豆)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (app.cfg.stickerBorder ? MF_CHECKED : 0), CMD_STICKER,      L"贴纸白边");
    refreshMonitors(app);
    HMENU hPartialMon = CreatePopupMenu();
    for (size_t i = 0; i < app.monitors.size(); ++i) {
        const auto& m = app.monitors[i];
        int w = m.rc.right - m.rc.left;
        int h = m.rc.bottom - m.rc.top;
        bool checked = isMonitorEnabled(app.cfg, m.deviceName);

        wchar_t monLabel[128];
        WBuf mb(monLabel, std::size(monLabel));
        mb.append(L"第 ");
        mb.appendInt(m.index);
        mb.append(L" 个显示器 (");
        if (app.monitors.size() > 1) {
            if (i == 0) mb.append(L"左 · ");
            else if (i + 1 == app.monitors.size()) mb.append(L"右 · ");
            else mb.append(L"中 · ");
        }
        mb.appendInt(w);
        mb.append(L"x");
        mb.appendInt(h);
        if (m.isPrimary) mb.append(L" · 主屏");
        mb.append(L")");

        UINT cmdId = CMD_MON_SLOT_BASE + static_cast<UINT>(i);
        AppendMenuW(hPartialMon, MF_STRING | (checked ? MF_CHECKED : 0), cmdId, monLabel);
    }
    if (!app.monitors.empty()) {
        AppendMenuW(hPartialMon, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hPartialMon, MF_STRING, CMD_MON_CHECK_ALL, L"勾选全部屏幕");
        AppendMenuW(hPartialMon, MF_STRING, CMD_MON_CLEAR_ALL, L"清空全部勾选");
    }

    int checkedCount = countCheckedMonitors(app);
    wchar_t partialLabel[64];
    WBuf pb(partialLabel, std::size(partialLabel));
    pb.append(L"部分显示");
    if (!app.cfg.displayAllMonitors) {
        pb.append(L" (当前 ");
        pb.appendInt(checkedCount);
        pb.append(L"/");
        pb.appendInt(static_cast<long long>(app.monitors.size()));
        pb.append(L")");
    }

    AppendMenuW(hMenu, MF_STRING | (app.cfg.displayAllMonitors ? MF_CHECKED : 0), CMD_MON_ALL, L"全部显示 (默认)");
    AppendMenuW(hMenu, MF_POPUP | (!app.cfg.displayAllMonitors ? MF_CHECKED : 0),
                reinterpret_cast<UINT_PTR>(hPartialMon), partialLabel);
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (app.cfg.hideInCapture ? MF_CHECKED : 0), CMD_HIDE_CAPTURE, L"截图/录屏时隐身");
    AppendMenuW(hMenu, MF_STRING | (isAutoStartEnabled() ? MF_CHECKED : 0), CMD_AUTO_START, L"开机自动启动");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | MF_DISABLED | MF_GRAYED, 0, L"作者：Bilibili@Enys型量产机器人10021号");
    AppendMenuW(hMenu, MF_STRING | MF_DISABLED | MF_GRAYED, 0, L"二创作者：YUKITO");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, CMD_PAUSE, app.cfg.paused ? L"恢复龙泡泡" : L"暂停龙泡泡");
    AppendMenuW(hMenu, MF_STRING, CMD_EXIT,  L"退出");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(app.inputHwnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, app.inputHwnd, nullptr);
    PostMessageW(app.inputHwnd, WM_NULL, 0, 0);
    DestroyMenu(hMenu);
    app.menuOpen = false;
}

LRESULT CALLBACK inputWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (!g_app) return DefWindowProcW(hwnd, msg, wp, lp);
    auto& app = *g_app;

    // Recover tray icon immediately if Explorer restarts or finishes shell initialization after launch!
    if (app.wmTaskbarCreated != 0 && msg == app.wmTaskbarCreated) {
        if (app.shell) app.shell->registerTray(app.nid);
        return 0;
    }
    // Re-launching ShuBeanCursorDesktop.exe while already running opens the tray settings menu right at cursor!
    if (app.wmShowSettings != 0 && msg == app.wmShowSettings) {
        showTrayMenu(app);
        return 0;
    }

    switch (msg) {
        case WM_DISPLAYCHANGE:
            app.monitorsDirty = true;
            app.dpiDirty = true;
            return 0;
        case WM_INPUT: {
            UINT size = 0;
            GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER));
            if (size >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE) && size <= 256) {
                alignas(RAWINPUT) uint8_t buf[256];
                if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER)) == size) {
                    const auto* raw = reinterpret_cast<const RAWINPUT*>(buf);
                    if (raw->header.dwType == RIM_TYPEMOUSE) {
                        USHORT f = raw->data.mouse.usButtonFlags;
                        if (f & RI_MOUSE_LEFT_BUTTON_DOWN)   { app.mouse.leftDown = true; }
                        if (f & RI_MOUSE_LEFT_BUTTON_UP) {
                            app.mouse.leftDown = false;
                            if (app.placePickActive && app.placePickWaitRelease) {
                                app.placePickWaitRelease = false;
                            }
                        }
                        // Suppress reaction edges while tray popup menu is open so menu clicks never trigger pet jumps!
                        if (!app.menuOpen) {
                            if (app.placePickActive && !app.placePickWaitRelease && !app.mouse.pickEventPending) {
                                if (f & RI_MOUSE_LEFT_BUTTON_DOWN) {
                                    GetCursorPos(&app.mouse.pickEventPt);
                                    app.mouse.pickEventIsLeft = true;
                                    app.mouse.pickEventPending = true;
                                } else if (f & RI_MOUSE_RIGHT_BUTTON_DOWN) {
                                    GetCursorPos(&app.mouse.pickEventPt);
                                    app.mouse.pickEventIsLeft = false;
                                    app.mouse.pickEventPending = true;
                                }
                            } else {
                                if (f & RI_MOUSE_LEFT_BUTTON_DOWN)   { app.mouse.leftClicked = true; }
                                if (f & RI_MOUSE_RIGHT_BUTTON_DOWN)  { app.mouse.rightClicked = true; }
                                if (f & RI_MOUSE_MIDDLE_BUTTON_DOWN) { app.mouse.middleClicked = true; }
                                if (f & RI_MOUSE_WHEEL) {
                                    SHORT delta = static_cast<SHORT>(raw->data.mouse.usButtonData);
                                    app.mouse.scrollDelta += static_cast<float>(delta) / 120.0f;
                                }
                            }
                        }
                    }
                }
            }
            if (GET_RAWINPUT_CODE_WPARAM(wp) == RIM_INPUT) {
                return DefWindowProcW(hwnd, msg, wp, lp);
            }
            return 0;
        }
        case WM_TRAYICON: {
            if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
                showTrayMenu(app);
            } else if (lp == WM_LBUTTONDBLCLK) {
                app.cfg.paused = !app.cfg.paused;
            }
            return 0;
        }
        case WM_COMMAND: {
            bool changed = false;
            switch (LOWORD(wp)) {
                case CMD_BEAN_SHU:
                case CMD_BEAN_NIAN:
                case CMD_BEAN_DUSK:
                case CMD_BEAN_TANGTANG: {
                    int nextId = (LOWORD(wp) == CMD_BEAN_TANGTANG) ? 3
                               : ((LOWORD(wp) == CMD_BEAN_DUSK) ? 2
                               : ((LOWORD(wp) == CMD_BEAN_NIAN) ? 1 : 0));
                    if (app.cfg.beanId != nextId) {
                        app.cfg.beanId = nextId;
                        changed = true;
                        bool newOwned = false;
                        HICON newIcon = createBeanTrayIcon(app.renderer, static_cast<shu::BeanId>(nextId), newOwned);
                        if (app.trayIcon && app.trayIconOwned) DestroyIcon(app.trayIcon);
                        app.trayIcon = newIcon;
                        app.trayIconOwned = newOwned;
                        app.nid.hIcon = app.trayIcon;
                        setDefaultTrayTip(app.nid, nextId);
                        if (app.shell) app.shell->updateTrayVisual(app.trayIcon, app.nid.szTip);
                        app.controller.triggerDemo(shu::ClipId::HappyHop, 1.8f);
                    }
                    break;
                }
                case CMD_MODE_FOLLOW:
                case CMD_MODE_ROAM:
                case CMD_MODE_STATIC: {
                    cancelPlacePick(app, false);
                    int nextMode = (LOWORD(wp) == CMD_MODE_ROAM) ? 1 : ((LOWORD(wp) == CMD_MODE_STATIC) ? 2 : 0);
                    app.cfg.behaviorMode = nextMode;
                    float curDpi = getDpiForPoint(static_cast<int>(std::floor(app.controller.posX)),
                                                  static_cast<int>(std::floor(app.controller.posY)));
                    shu::WorkBounds wb = getWorkBoundsForPoint(static_cast<int>(std::floor(app.controller.posX)),
                                                               static_cast<int>(std::floor(app.controller.posY)),
                                                               computePixSize(app.cfg, curDpi));
                    app.controller.onBehaviorModeChanged(static_cast<shu::BehaviorMode>(nextMode), wb);
                    if (nextMode == 2) {
                        app.cfg.hasStationaryPos = true;
                        app.cfg.stationaryX = static_cast<int>(std::lround(app.controller.posX));
                        app.cfg.stationaryY = static_cast<int>(std::lround(app.controller.posY));
                    }
                    changed = true;
                    break;
                }
                case CMD_PLACE_PICK: {
                    if (!app.rawInputRegistered) break;
                    app.placePickPrevPaused = app.cfg.paused;
                    app.cfg.paused = false;
                    app.placePickPrevMode = app.cfg.behaviorMode;
                    app.placePickPrevX = app.controller.posX;
                    app.placePickPrevY = app.controller.posY;
                    app.placePickActive = true;
                    app.placePickWaitRelease = app.mouse.leftDown;
                    app.mouse.pickEventPending = false;
                    app.mouse.leftClicked = false;
                    app.mouse.rightClicked = false;
                    WBuf tip(app.nid.szTip, std::size(app.nid.szTip));
                    tip.append(L"左键点击桌面任意位置停驻龙泡泡(右键取消)");
                    if (app.shell) app.shell->updateTrayTip(app.nid.szTip);
                    break;
                }
                case CMD_DOCK_BR:
                case CMD_DOCK_BL:
                case CMD_DOCK_TR:
                case CMD_DOCK_TL: {
                    cancelPlacePick(app, false);
                    POINT pt{};
                    GetCursorPos(&pt);
                    float dockDpi = getDpiForPoint(pt.x, pt.y);
                    shu::WorkBounds wb = getWorkBoundsForPoint(pt.x, pt.y, computePixSize(app.cfg, dockDpi));
                    if (wb.valid) {
                        float padX = 18.0f * dockDpi;
                        float padTop = 12.0f * dockDpi;
                        float padBot = 6.0f * dockDpi;
                        float tx = (LOWORD(wp) == CMD_DOCK_BL || LOWORD(wp) == CMD_DOCK_TL)
                            ? (wb.minX + padX) : (wb.maxX - padX);
                        float ty = (LOWORD(wp) == CMD_DOCK_TR || LOWORD(wp) == CMD_DOCK_TL)
                            ? (wb.minY + padTop) : (wb.maxY - padBot);
                        tx = shu::clampf(tx, wb.minX, wb.maxX);
                        ty = shu::clampf(ty, wb.minY, wb.maxY);
                        app.cfg.behaviorMode = 2;
                        app.cfg.hasStationaryPos = true;
                        app.cfg.stationaryX = static_cast<int>(std::lround(tx));
                        app.cfg.stationaryY = static_cast<int>(std::lround(ty));
                        app.controller.setPosition(tx, ty);
                        app.controller.onBehaviorModeChanged(shu::BehaviorMode::Stationary, wb);
                        app.controller.triggerDemo(shu::ClipId::HappyHop, 1.2f);
                        app.dpiDirty = true;
                        changed = true;
                    }
                    break;
                }
                case CMD_DIST_36:  app.cfg.followDistPx =  36; changed = true; break;
                case CMD_DIST_56:  app.cfg.followDistPx =  56; changed = true; break;
                case CMD_DIST_100: app.cfg.followDistPx = 100; changed = true; break;
                case CMD_DIST_160: app.cfg.followDistPx = 160; changed = true; break;
                case CMD_DIST_240: app.cfg.followDistPx = 240; changed = true; break;
                case CMD_DIST_340: app.cfg.followDistPx = 340; changed = true; break;

                case CMD_NORM_OP_100: app.cfg.normalOpacityPct = 100; changed = true; break;
                case CMD_NORM_OP_85:  app.cfg.normalOpacityPct =  85; changed = true; break;
                case CMD_NORM_OP_70:  app.cfg.normalOpacityPct =  70; changed = true; break;
                case CMD_NORM_OP_55:  app.cfg.normalOpacityPct =  55; changed = true; break;
                case CMD_NORM_OP_40:  app.cfg.normalOpacityPct =  40; changed = true; break;
                case CMD_NORM_OP_25:  app.cfg.normalOpacityPct =  25; changed = true; break;
                case CMD_NORM_OP_15:  app.cfg.normalOpacityPct =  15; changed = true; break;

                case CMD_SIZE_75:
                case CMD_SIZE_100:
                case CMD_SIZE_125:
                case CMD_SIZE_150: {
                    int nextPct = (LOWORD(wp) == CMD_SIZE_75) ? 75
                                : (LOWORD(wp) == CMD_SIZE_125) ? 125
                                : (LOWORD(wp) == CMD_SIZE_150) ? 150 : 100;
                    app.cfg.sizePct = nextPct;
                    setSizeDlgEditInt(app, nextPct);
                    setSizeDlgHint(app, L"支持40%-250%，按Enter确认/Esc取消", false);
                    changed = true;
                    break;
                }
                case CMD_SIZE_CUSTOM:
                    showCustomSizeDialog(app);
                    break;

                case CMD_TEXT_PCT_100: app.cfg.textOpacityPct = 100; changed = true; break;
                case CMD_TEXT_PCT_80:  app.cfg.textOpacityPct =  80; changed = true; break;
                case CMD_TEXT_PCT_60:  app.cfg.textOpacityPct =  60; changed = true; break;
                case CMD_TEXT_PCT_40:  app.cfg.textOpacityPct =  40; changed = true; break;
                case CMD_TEXT_PCT_25:  app.cfg.textOpacityPct =  25; changed = true; break;
                case CMD_TEXT_PCT_15:  app.cfg.textOpacityPct =  15; changed = true; break;

                case CMD_FPS_30:  app.cfg.fpsCap =  30; changed = true; break;
                case CMD_FPS_60:  app.cfg.fpsCap =  60; changed = true; break;
                case CMD_FPS_120: app.cfg.fpsCap = 120; changed = true; break;

                case CMD_SPEED_NORMAL: app.cfg.speedMode = 0; changed = true; break;
                case CMD_SPEED_TURBO:  app.cfg.speedMode = 1; changed = true; break;

                case CMD_STICKER:      app.cfg.stickerBorder = !app.cfg.stickerBorder; changed = true; break;
                case CMD_SILENCE_OFF:
                case CMD_SILENCE_GAMES:
                case CMD_SILENCE_ALL: {
                    app.cfg.silenceMode = (LOWORD(wp) == CMD_SILENCE_OFF) ? 0
                                        : (LOWORD(wp) == CMD_SILENCE_ALL ? 2 : 1);
                    if (app.shell) {
                        app.shell->setSilenceConfig(static_cast<shu::SilenceMode>(app.cfg.silenceMode), app.cfg.whitelist);
                    }
                    changed = true;
                    break;
                }
                case CMD_WL_ADD_LAST: {
                    std::wstring entry = normalizeProcEntry(app.pendingLastSilenced);
                    if (!entry.empty() && !whitelistContains(app.cfg.whitelist, entry) && app.cfg.whitelist.size() < 64) {
                        app.cfg.whitelist.push_back(std::move(entry));
                        saveWhitelist(app.cfg.whitelist, app.configPath);
                        if (app.shell) {
                            app.shell->setSilenceConfig(static_cast<shu::SilenceMode>(app.cfg.silenceMode), app.cfg.whitelist);
                        }
                    }
                    break;
                }
                case CMD_WL_OPEN_INI: {
                    // Only seed preferences.ini / Whitelist key if missing so external user edits are NEVER clobbered!
                    if (GetFileAttributesW(app.configPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
                        saveConfig(app.cfg, app.configPath);
                        saveWhitelist(app.cfg.whitelist, app.configPath);
                    } else {
                        wchar_t probe[16]{};
                        GetPrivateProfileStringW(L"ShuBean", L"Whitelist", L"__ABSENT__", probe,
                                                 static_cast<DWORD>(std::size(probe)), app.configPath.c_str());
                        if (std::wcscmp(probe, L"__ABSENT__") == 0) {
                            saveWhitelist(app.cfg.whitelist, app.configPath);
                        }
                    }
                    ShellExecuteW(nullptr, L"open", app.configPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    break;
                }
                case CMD_WL_RELOAD:
                    reloadWhitelistFromIni(app.cfg, app.configPath);
                    if (app.shell) {
                        app.shell->setSilenceConfig(static_cast<shu::SilenceMode>(app.cfg.silenceMode), app.cfg.whitelist);
                    }
                    break;
                case CMD_WL_CLEAR:
                    if (!app.cfg.whitelist.empty()) {
                        app.cfg.whitelist.clear();
                        saveWhitelist(app.cfg.whitelist, app.configPath);
                        if (app.shell) {
                            app.shell->setSilenceConfig(static_cast<shu::SilenceMode>(app.cfg.silenceMode), app.cfg.whitelist);
                        }
                    }
                    break;
                case CMD_HIDE_CAPTURE:
                    app.cfg.hideInCapture = !app.cfg.hideInCapture;
                    applyCaptureAffinity(app);
                    changed = true;
                    break;

                case CMD_DEMO_HAPPY: app.controller.triggerDemo(shu::ClipId::HappyHop, 2.8f); break;
                case CMD_DEMO_LONG:  app.controller.triggerDemo(shu::ClipId::LongStretch, 3.0f); break;
                case CMD_DEMO_NOD:   app.controller.triggerDemo(shu::ClipId::Nod, 1.4f); break;
                case CMD_DEMO_SHOCK: app.controller.triggerDemo(shu::ClipId::Shock, 1.8f); break;
                case CMD_DEMO_ZOOM:  app.controller.triggerDemo(shu::ClipId::Run, 2.4f); break;
                case CMD_DEMO_SLEEP: app.controller.triggerDemo(shu::ClipId::Sleep, 4.0f); break;
                case CMD_AUTO_START:
                    setAutoStartEnabled(!isAutoStartEnabled());
                    break;
                case CMD_MON_ALL:
                    app.cfg.displayAllMonitors = true;
                    changed = true;
                    break;
                case CMD_MON_CHECK_ALL:
                    refreshMonitors(app);
                    app.cfg.displayAllMonitors = false;
                    app.cfg.enabledMonitors.clear();
                    for (const auto& m : app.monitors) {
                        app.cfg.enabledMonitors.push_back(m.deviceName);
                    }
                    changed = true;
                    break;
                case CMD_MON_CLEAR_ALL:
                    app.cfg.displayAllMonitors = false;
                    app.cfg.enabledMonitors.clear();
                    changed = true;
                    break;
                case CMD_PAUSE:      app.cfg.paused = !app.cfg.paused; break;
                case CMD_EXIT:       app.running = false; PostQuitMessage(0); break;
                default: {
                    UINT cmd = LOWORD(wp);
                    if (cmd >= CMD_MON_SLOT_BASE && cmd < CMD_MON_SLOT_BASE + MAX_MONITOR_SLOTS) {
                        size_t idx = static_cast<size_t>(cmd - CMD_MON_SLOT_BASE);
                        if (app.monitorsDirty) refreshMonitors(app);
                        if (idx < app.monitors.size()) {
                            app.cfg.displayAllMonitors = false;
                            toggleMonitorEnabled(app.cfg, app.monitors[idx].deviceName);
                            changed = true;
                        }
                    }
                    break;
                }
            }
            if (changed) saveConfig(app.cfg, app.configPath);
            return 0;
        }
        case WM_DESTROY:
            app.running = false;
            PostQuitMessage(0);
            return 0;
        case WM_NCDESTROY:
            if (app.inputHwnd == hwnd) app.inputHwnd = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK overlayWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        ValidateRect(hwnd, nullptr);
        return 0;
    }
    if (msg == WM_DISPLAYCHANGE) {
        if (g_app) g_app->monitorsDirty = true;
        // Refresh DPI on display topology/scaling change without bypassing monitor-seam hysteresis
        if (g_app) g_app->dpiDirty = true;
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        if (g_app && g_app->overlayHwnd == hwnd) {
            g_app->overlayHwnd = nullptr;
            g_app->overlayShown = false;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

#ifndef SHUBEAN_DESKTOP_ONLY
int runPreviewSheet(const std::string& outPath, shu::BeanId bean) {
    constexpr int CELL = 280;
    constexpr int COLS = 4;
    constexpr int ROWS = 3;
    const int W = CELL * COLS;
    const int H = CELL * ROWS;

    std::vector<uint8_t> sheet(W * H * 4, 255);
    std::vector<uint8_t> tile(CELL * CELL * 4, 0);
    shu::ShuRenderer renderer;

    struct Shot {
        shu::ShuPose pose;
        float elevDeg;
        float scale;
    };

    auto makeTurn = [](float yawDeg, float elevDeg = 10.0f) {
        shu::ShuPose p = shu::ShuPose::rest();
        p.yaw = yawDeg * shu::DEG2RAD;
        return Shot{p, elevDeg, 1.04f};
    };

    Shot shots[12] = {
        makeTurn(  0.0f,  6.0f),
        makeTurn(-38.0f, 16.0f),
        makeTurn(-90.0f,  6.0f),
        makeTurn( 90.0f,  6.0f),

        makeTurn(138.0f, 22.0f),
        makeTurn(180.0f, 14.0f),
        makeTurn(  0.0f, 76.0f),
        makeTurn( 32.0f, 22.0f),

        {shu::clips::evalHappyHop(0.24f, bean), 16.0f, 1.00f},
        {shu::clips::evalLongStretch(0.45f, 0.5f, bean), 14.0f, 1.00f},
        {shu::clips::evalShock(0.25f, 0.2f, bean), 16.0f, 1.00f},
        {shu::clips::evalSleep(0.6f, bean), 20.0f, 1.00f},
    };
    shots[8].pose.yaw  = -38.0f * shu::DEG2RAD;
    shots[9].pose.yaw  = -28.0f * shu::DEG2RAD;
    shots[10].pose.yaw = -24.0f * shu::DEG2RAD;
    shots[11].pose.yaw = -34.0f * shu::DEG2RAD;

    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 12; ++i) {
        shu::RenderOpts ro;
        ro.bean = bean;
        ro.width = CELL;
        ro.height = CELL;
        ro.scale = shots[i].scale;
        ro.cameraElevDeg = shots[i].elevDeg;
        ro.stickerBorder = true;
        ro.groundShadow = (shots[i].elevDeg < 60.0f);
        ro.enableFx = true;
        ro.bgClearOpaque = true;
        ro.bgColor = (i % 2 == 0) ? shu::Color3::fromHex(0xE8ECEF) : shu::Color3::fromHex(0xDFE5EA);

        renderer.render(shots[i].pose, ro, tile.data(), true);

        int col = i % COLS;
        int row = i / COLS;
        for (int y = 0; y < CELL; ++y) {
            const uint8_t* src = tile.data() + y * CELL * 4;
            uint8_t* dst = sheet.data() + ((row * CELL + y) * W + col * CELL) * 4;
            std::memcpy(dst, src, CELL * 4);
        }
    }
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    if (!shu::writePngRGBA(outPath, W, H, sheet.data())) {
        std::fprintf(stderr, "Failed to write PNG: %s\n", outPath.c_str());
        return 1;
    }
    std::printf("Wrote preview sheet (%dx%d, 12 tiles) to %s in %.1f ms (%.2f ms/tile at %dx%d)\n",
                W, H, outPath.c_str(), ms, ms / 12.0, CELL, CELL);
    return 0;
}

int runBenchmark(shu::BeanId bean) {
    auto benchSize = [bean](int S) {
        std::vector<uint8_t> buf(S * S * 4, 0);
        shu::ShuRenderer renderer;
        shu::RenderOpts ro;
        ro.bean = bean;
        ro.width = S;
        ro.height = S;
        ro.scale = 1.0f;
        ro.cameraElevDeg = 20.0f;
        ro.stickerBorder = true;
        ro.groundShadow = true;
        ro.enableFx = true;

        for (int i = 0; i < 6; ++i) {
            shu::ShuPose p = shu::clips::evalWalk(i * 0.05f, 0.7f, bean);
            p.yaw = i * 0.4f;
            renderer.render(p, ro, buf.data(), false);
        }

        constexpr int N = 120;
        double sumMs = 0.0, worstMs = 0.0;
        for (int i = 0; i < N; ++i) {
            float t = i * (1.0f / 60.0f);
            shu::ShuPose p = (i < 40) ? shu::clips::evalWalk(t, 0.8f, bean)
                           : (i < 80) ? shu::clips::evalHappyHop(t, bean)
                                      : shu::clips::evalLongStretch((i - 80) / 40.0f, t, bean);
            p.yaw = (i * 3.0f) * shu::DEG2RAD;
            auto a = std::chrono::steady_clock::now();
            renderer.render(p, ro, buf.data(), false);
            auto b = std::chrono::steady_clock::now();
            double dt = std::chrono::duration<double, std::milli>(b - a).count();
            sumMs += dt;
            if (dt > worstMs) worstMs = dt;
        }
        PROCESS_MEMORY_COUNTERS pmc{};
        double ramMb = 0.0;
        if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
            ramMb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
        }
        std::printf("Benchmark [%s] (%dx%d, %d frames): avg=%.2f ms/frame (%.1f FPS max), worst=%.2f ms, WorkingSet=%.2f MB, VRAM=0 MiB\n",
                    beanNameEn(bean), S, S, N, sumMs / N, 1000.0 / (sumMs / N), worstMs, ramMb);
    };

    benchSize(204);
    benchSize(306); // 150% DPI real-world test!

    // Sleep mode benchmark at 150% DPI (306x306) with body reuse cache + tight Zzz compositing
    {
        constexpr int S = 306, N = 120;
        std::vector<uint8_t> buf(S * S * 4, 0);
        shu::ShuRenderer renderer;
        shu::RenderOpts ro;
        ro.bean = bean;
        ro.width = S;
        ro.height = S;
        ro.scale = 1.0f;
        ro.cameraElevDeg = 20.0f;
        ro.stickerBorder = true;
        ro.groundShadow = true;
        ro.enableFx = true;
        ro.bodyReuseTolPx = 1.10f;
        ro.surfaceGen = 1;

        double sumMs = 0.0, worstMs = 0.0;
        for (int i = 0; i < N; ++i) {
            shu::ShuPose p = shu::clips::evalSleep(i * (1.0f / 60.0f), bean);
            p.yaw = -0.35f;
            auto a = std::chrono::steady_clock::now();
            renderer.render(p, ro, buf.data(), false);
            auto b = std::chrono::steady_clock::now();
            double dt = std::chrono::duration<double, std::milli>(b - a).count();
            sumMs += dt;
            if (dt > worstMs) worstMs = dt;
        }
        std::printf("Benchmark Sleep [%s] (%dx%d, %d frames, dirtyRectZzz): avg=%.3f ms/frame (%.1f FPS max), worst=%.2f ms\n",
                    beanNameEn(bean), S, S, N, sumMs / N, 1000.0 / (sumMs / N), worstMs);
    }

    // Idle mode benchmark at 150% DPI (306x306) with body reuse + unchanged-frame output skip!
    {
        constexpr int S = 306, N = 120;
        std::vector<uint8_t> buf(S * S * 4, 0);
        shu::ShuRenderer renderer;
        shu::RenderOpts ro;
        ro.bean = bean;
        ro.width = S;
        ro.height = S;
        ro.scale = 1.0f;
        ro.cameraElevDeg = 20.0f;
        ro.stickerBorder = true;
        ro.groundShadow = true;
        ro.enableFx = true;
        ro.bodyReuseTolPx = 1.35f;
        ro.surfaceGen = 1;

        double sumMs = 0.0, worstMs = 0.0;
        int skipped = 0;
        for (int i = 0; i < N; ++i) {
            shu::ShuPose p = shu::clips::evalIdle(i * (1.0f / 60.0f), 1.0f, bean);
            p.yaw = -0.35f;
            auto a = std::chrono::steady_clock::now();
            bool updated = renderer.render(p, ro, buf.data(), false);
            auto b = std::chrono::steady_clock::now();
            if (!updated) ++skipped;
            double dt = std::chrono::duration<double, std::milli>(b - a).count();
            sumMs += dt;
            if (dt > worstMs) worstMs = dt;
        }
        std::printf("Benchmark Idle [%s] (%dx%d, %d frames, cache+skip): avg=%.3f ms/frame (skipped=%d/%d), worst=%.2f ms\n",
                    beanNameEn(bean), S, S, N, sumMs / N, skipped, N, worstMs);
    }
    return 0;
}
#endif

} // namespace

int main(int argc, char** argv) {
#ifndef SHUBEAN_DESKTOP_ONLY
    shu::BeanId cliBean = shu::BeanId::Shu;
    std::string previewOut;
    bool doBench = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--nian") == 0) {
            cliBean = shu::BeanId::Nian;
        } else if (std::strcmp(argv[i], "--dusk") == 0) {
            cliBean = shu::BeanId::Dusk;
        } else if (std::strcmp(argv[i], "--preview-sheet") == 0 && i + 1 < argc) {
            previewOut = argv[++i];
        } else if (std::strcmp(argv[i], "--benchmark") == 0) {
            doBench = true;
        }
    }
    if (!previewOut.empty()) return runPreviewSheet(previewOut, cliBean);
    if (doBench) return runBenchmark(cliBean);
#else
    (void)argc;
    (void)argv;
#endif

    // Request 1 ms Windows timer granularity (eliminates 15.6ms Sleep() frame-pacing stutter!)
    timeBeginPeriod(1);

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    const UINT wmShowSettings = RegisterWindowMessageW(L"ShuBeanCursor_ShowSettings");

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\ShuBeanCursor_SingleInstance");
    if (!hMutex) {
        timeEndPeriod(1);
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // Already running! Pop open the running instance's settings menu right at the cursor
        // so users who can't spot the hidden Win11 ^ tray icon always have an instant entry point!
        HWND existing = nullptr;
        for (int attempt = 0; attempt < 5 && !existing; ++attempt) {
            existing = FindWindowW(L"ShuBeanInputClass", L"ShuBeanInput");
            if (!existing) Sleep(100);
        }
        if (existing && wmShowSettings != 0) {
            DWORD pid = 0;
            GetWindowThreadProcessId(existing, &pid);
            if (pid != 0) AllowSetForegroundWindow(pid);
            PostMessageW(existing, wmShowSettings, 0, 0);
        }
        CloseHandle(hMutex);
        timeEndPeriod(1);
        return 0;
    }

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    AppState app;
    g_app = &app;
    app.wmShowSettings = wmShowSettings;
    app.configPath = getExeConfigPath();
    loadConfig(app.cfg, app.configPath);

    app.wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wcIn{};
    wcIn.cbSize = sizeof(wcIn);
    wcIn.lpfnWndProc = inputWndProc;
    wcIn.hInstance = hInst;
    wcIn.lpszClassName = L"ShuBeanInputClass";
    RegisterClassExW(&wcIn);
    // Use a hidden top-level tool window (NOT HWND_MESSAGE!) so broadcast WM_TASKBARCREATED
    // and SetForegroundWindow for tray popup menus work reliably across all Win10/11 shells!
    app.inputHwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wcIn.lpszClassName, L"ShuBeanInput",
                                    WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hInst, nullptr);

    WNDCLASSEXW wcOv{};
    wcOv.cbSize = sizeof(wcOv);
    wcOv.lpfnWndProc = overlayWndProc;
    wcOv.hInstance = hInst;
    wcOv.lpszClassName = L"ShuBeanOverlayClass";
    RegisterClassExW(&wcOv);

    DWORD exStyle = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    app.overlayHwnd = CreateWindowExW(exStyle, wcOv.lpszClassName, L"ShuBeanOverlay", WS_POPUP,
                                      0, 0, 204, 204, nullptr, nullptr, hInst, nullptr);

    if (!app.inputHwnd || !app.overlayHwnd) {
        if (app.overlayHwnd) DestroyWindow(app.overlayHwnd);
        if (app.inputHwnd) DestroyWindow(app.inputHwnd);
        CloseHandle(hMutex);
        timeEndPeriod(1);
        return 1;
    }

    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
    rid.usUsage     = 0x02;
    rid.dwFlags     = RIDEV_INPUTSINK;
    rid.hwndTarget  = app.inputHwnd;
    app.rawInputRegistered = (RegisterRawInputDevices(&rid, 1, sizeof(rid)) != FALSE);

    configureOverlayDwm(app.overlayHwnd);
    applyCaptureAffinity(app);

    app.trayIcon = createBeanTrayIcon(app.renderer, static_cast<shu::BeanId>(app.cfg.beanId), app.trayIconOwned);
    app.nid.cbSize = sizeof(app.nid);
    app.nid.hWnd = app.inputHwnd;
    app.nid.uID = TRAY_ID;
    app.nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    app.nid.uCallbackMessage = WM_TRAYICON;
    app.nid.hIcon = app.trayIcon;
    setDefaultTrayTip(app.nid, app.cfg.beanId);

    // One-time welcome balloon tip on first launch (persisted ONLY after ShellWorker confirms NIM_ADD delivery!)
    NOTIFYICONDATAW initNid = app.nid;
    if (!app.cfg.firstRunTipShown) {
        initNid.uFlags |= NIF_INFO;
        initNid.dwInfoFlags = NIIF_INFO;
        WBuf titleB(initNid.szInfoTitle, std::size(initNid.szInfoTitle));
        titleB.append(L"龙泡泡桌面指针已运行");
        WBuf infoB(initNid.szInfo, std::size(initNid.szInfo));
        infoB.append(L"右键右下角托盘图标(或在^隐藏图标里)可调帧率/尺寸/形象；再次双击exe也能直接弹出设置菜单。");
    }

    POINT lastValidCur{400, 400};
    GetCursorPos(&lastValidCur);
    app.controller.reset(static_cast<float>(lastValidCur.x), static_cast<float>(lastValidCur.y));
    app.curAlpha = static_cast<float>(app.cfg.normalOpacityPct) / 100.0f;

    float dpi = getDpiForPoint(static_cast<int>(std::floor(app.controller.posX)),
                               static_cast<int>(std::floor(app.controller.posY)));
    if (app.cfg.behaviorMode == 2 && app.cfg.hasStationaryPos) {
        float sdpi = getDpiForPoint(app.cfg.stationaryX, app.cfg.stationaryY);
        shu::WorkBounds wb = getWorkBoundsForPoint(app.cfg.stationaryX, app.cfg.stationaryY,
                                                   computePixSize(app.cfg, sdpi));
        float sx = static_cast<float>(app.cfg.stationaryX);
        float sy = static_cast<float>(app.cfg.stationaryY);
        if (wb.valid) {
            sx = shu::clampf(sx, wb.minX, wb.maxX);
            sy = shu::clampf(sy, wb.minY, wb.maxY);
        }
        app.controller.setPosition(sx, sy);
        app.controller.onBehaviorModeChanged(shu::BehaviorMode::Stationary, wb);
        dpi = sdpi;
    } else if (app.cfg.behaviorMode != 0) {
        shu::WorkBounds wb = getWorkBoundsForPoint(static_cast<int>(std::floor(app.controller.posX)),
                                                   static_cast<int>(std::floor(app.controller.posY)),
                                                   computePixSize(app.cfg, dpi));
        app.controller.onBehaviorModeChanged(static_cast<shu::BehaviorMode>(app.cfg.behaviorMode), wb);
    } else {
        // Clamp initial Follow spawn strictly inside cursor monitor's Follow bounds (prevents off-screen start on left edge!)
        shu::WorkBounds fb = getFollowBoundsForPoint(
            lastValidCur.x, lastValidCur.y, lastValidCur.x, lastValidCur.y,
            computePixSize(app.cfg, dpi), static_cast<float>(app.cfg.followDistPx), dpi);
        if (fb.valid) {
            app.controller.setPosition(shu::clampf(app.controller.posX, fb.minX, fb.maxX),
                                       shu::clampf(app.controller.posY, fb.minY, fb.maxY));
        }
    }
    app.dpiDirty = false;

    app.shell = std::make_unique<shu::ShellWorker>(
        app.overlayHwnd, static_cast<shu::SilenceMode>(app.cfg.silenceMode), app.cfg.whitelist);
    app.shell->registerTray(initNid);

    // High-resolution waitable timer (Win10 1803+): replaces the ~2 ms end-of-frame busy-wait spin!
    HANDLE frameTimer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /*CREATE_WAITABLE_TIMER_HIGH_RESOLUTION*/,
                                               TIMER_ALL_ACCESS);

    auto lastTime = std::chrono::steady_clock::now();
    auto lastTopmostCheck = lastTime;
    auto lastFpsReport = lastTime;
    int  fpsFrames = 0;
    double renderMsSum = 0.0;

    MSG msg{};
    while (app.running) {
        // Bound per-frame message dispatch so a high-polling WM_INPUT flood can never starve rendering (Issue #4)
        int dispatchBudget = 256;
        while (dispatchBudget-- > 0 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                app.running = false;
                break;
            }
            if (app.sizeDlgHwnd && IsWindow(app.sizeDlgHwnd) && IsDialogMessageW(app.sizeDlgHwnd, &msg)) {
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!app.running || !app.overlayHwnd || !IsWindow(app.overlayHwnd)) break;

        if (!app.cfg.firstRunTipShown && app.shell && app.shell->consumeBalloonDelivered()) {
            app.cfg.firstRunTipShown = true;
            saveFirstRunTipShown(app.configPath);
        }

        auto frameStart = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(frameStart - lastTime).count();
        lastTime = frameStart;

        POINT curCheck{};
        GetCursorPos(&curCheck);
        bool allowedMon = isCursorOnAllowedMonitor(app, curCheck);
        bool hideNow = app.cfg.paused || !allowedMon || (app.cfg.silenceMode != 0 && app.shell && app.shell->shouldSilence());
        if (hideNow) {
            if (app.placePickActive) {
                cancelPlacePick(app, true);
            }
            if (app.overlayShown) {
                ShowWindow(app.overlayHwnd, SW_HIDE);
                app.overlayShown = false;
            }
            app.lastPresented = false;
            app.mouse.leftClicked = app.mouse.rightClicked = app.mouse.middleClicked = false;
            app.mouse.scrollDelta = 0.0f;
            fpsFrames = 0;
            renderMsSum = 0.0;
            lastFpsReport = frameStart;
            // Excludes QS_RAWINPUT/QS_MOUSEMOVE so gaming mice never spin the hidden loop, while tray/relaunch/dialog wakes in 0ms!
            DWORD wakeMask = (app.sizeDlgHwnd && IsWindow(app.sizeDlgHwnd))
                ? (QS_KEY | QS_MOUSEBUTTON | QS_POSTMESSAGE | QS_SENDMESSAGE | QS_TIMER | QS_PAINT)
                : (QS_POSTMESSAGE | QS_SENDMESSAGE | QS_TIMER);
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, wakeMask);
            continue;
        }

        POINT cur = lastValidCur;
        if (GetCursorPos(&cur)) {
            lastValidCur = cur;
        }

        // Scale follows the monitor Shu Bean stands on (16 px hysteresis prevents border flicker!)
        if (app.dpiDirty) {
            dpi = getDpiForPoint(static_cast<int>(std::floor(app.controller.posX)),
                                 static_cast<int>(std::floor(app.controller.posY)));
            app.dpiDirty = false;
        } else {
            dpi = shu::settleDpi(dpi, app.controller.posX, app.controller.posY, [](float x, float y) {
                return getDpiForPoint(static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)));
            });
        }

        shu::InputState in;
        in.cursorX = static_cast<float>(cur.x);
        in.cursorY = static_cast<float>(cur.y);
        in.leftDown = app.mouse.leftDown;
        in.leftClicked = app.mouse.leftClicked;
        in.rightClicked = app.mouse.rightClicked;
        in.middleClicked = app.mouse.middleClicked;
        in.scrollDelta = app.mouse.scrollDelta;
        app.mouse.leftClicked = app.mouse.rightClicked = app.mouse.middleClicked = false;
        app.mouse.scrollDelta = 0.0f;

        int pixSize = computePixSize(app.cfg, dpi);
        shu::WorkBounds workBounds = getWorkBoundsForPoint(
            static_cast<int>(std::floor(app.controller.posX)),
            static_cast<int>(std::floor(app.controller.posY)),
            pixSize);

        // One-shot "click desktop to park stationary bean" handler using exact button-down event & coords!
        if (app.placePickActive) {
            if (app.placePickWaitRelease && !in.leftDown) {
                app.placePickWaitRelease = false;
            }
            if (app.mouse.pickEventPending) {
                bool isLeft = app.mouse.pickEventIsLeft;
                POINT evPt = app.mouse.pickEventPt;
                app.mouse.pickEventPending = false;
                if (isLeft) {
                    float pickDpi = getDpiForPoint(evPt.x, evPt.y);
                    int pickPix = computePixSize(app.cfg, pickDpi);
                    shu::WorkBounds pickWb = getWorkBoundsForPoint(evPt.x, evPt.y, pickPix);
                    float px = static_cast<float>(evPt.x);
                    float py = static_cast<float>(evPt.y);
                    if (pickWb.valid) {
                        px = shu::clampf(px, pickWb.minX, pickWb.maxX);
                        py = shu::clampf(py, pickWb.minY, pickWb.maxY);
                    }
                    app.placePickActive = false;
                    app.cfg.behaviorMode = 2;
                    app.cfg.hasStationaryPos = true;
                    app.cfg.stationaryX = static_cast<int>(std::lround(px));
                    app.cfg.stationaryY = static_cast<int>(std::lround(py));
                    app.controller.setPosition(px, py);
                    app.controller.onBehaviorModeChanged(shu::BehaviorMode::Stationary, pickWb);
                    app.controller.triggerDemo(shu::ClipId::Nod, 1.0f);
                    app.dpiDirty = true;
                    saveConfig(app.cfg, app.configPath);
                    setDefaultTrayTip(app.nid, app.cfg.beanId);
                    if (app.shell) app.shell->updateTrayTip(app.nid.szTip);
                    workBounds = pickWb;
                    dpi = pickDpi;
                    pixSize = pickPix;
                } else {
                    cancelPlacePick(app, true);
                    // Recompute DPI & bounds immediately for the restored monitor BEFORE controller.update()!
                    dpi = getDpiForPoint(static_cast<int>(std::floor(app.controller.posX)),
                                         static_cast<int>(std::floor(app.controller.posY)));
                    pixSize = computePixSize(app.cfg, dpi);
                    workBounds = getWorkBoundsForPoint(static_cast<int>(std::floor(app.controller.posX)),
                                                       static_cast<int>(std::floor(app.controller.posY)),
                                                       pixSize);
                    app.dpiDirty = false;
                    if (app.cfg.paused) continue;
                }
            }
        }

        const shu::BeanId activeBean = static_cast<shu::BeanId>(app.cfg.beanId);
        const shu::BehaviorMode activeBehavior = app.placePickActive
            ? shu::BehaviorMode::Follow
            : static_cast<shu::BehaviorMode>(app.cfg.behaviorMode);
        const float activeFollowDist = app.placePickActive
            ? 36.0f
            : static_cast<float>(app.cfg.followDistPx);
        const shu::WorkBounds activeBounds = (activeBehavior == shu::BehaviorMode::Follow)
            ? getFollowBoundsForPoint(static_cast<int>(std::floor(app.controller.posX)),
                                      static_cast<int>(std::floor(app.controller.posY)),
                                      cur.x, cur.y, pixSize, activeFollowDist, dpi)
            : workBounds;
        app.controller.update(dt, in, dpi,
                              app.cfg.speedMode == 1 ? shu::SpeedMode::Turbo : shu::SpeedMode::Normal,
                              activeBean, activeBehavior, activeFollowDist, activeBounds);

        // Fast, non-blocking cursor probe directly on GUI thread (zero Explorer IPC!)
        shu::CursorState curState = app.cursorGuard.probeCursor();

        // Normal (always-on) opacity combined monotonically with text-cursor translucency!
        float baseAlpha = static_cast<float>(app.cfg.normalOpacityPct) / 100.0f;
        float targetAlpha = baseAlpha;
        if (app.cfg.textOpacityPct < 100 && curState.isTextCursor) {
            float pct = static_cast<float>(app.cfg.textOpacityPct) / 100.0f;
            float textAlpha = in.leftDown ? std::max(0.12f, pct * 0.65f) : pct;
            targetAlpha = std::min(baseAlpha, textAlpha);
        }
        app.curAlpha = shu::lerpf(app.curAlpha, targetAlpha, 1.0f - std::exp(-dt * 12.0f));
        if (std::fabs(app.curAlpha - targetAlpha) < 0.001f) app.curAlpha = targetAlpha;

        // Back off presentation retries if UpdateLayeredWindow repeatedly failed
        if (app.ulwFailStreak >= 5 && frameStart < app.nextUlwRetry) {
            Sleep(50);
            continue;
        }

        pixSize = computePixSize(app.cfg, dpi);
        if (!ensureSurface(app, pixSize, pixSize)) {
            ++app.ulwFailStreak;
            if (app.overlayShown) {
                ShowWindow(app.overlayHwnd, SW_HIDE);
                app.overlayShown = false;
            }
            app.nextUlwRetry = frameStart + std::chrono::milliseconds(std::min(2000, 200 * app.ulwFailStreak));
            Sleep(50);
            continue;
        }

        // Subpixel-exact window placement: integer window coords + fractional [-0.5, +0.5] SDF offset
        // completely eliminates 1px integer snapping judder during slow mouse following!
        float exactX = app.controller.posX - pixSize * 0.50f;
        float exactY = app.controller.posY - pixSize * 0.69f;
        int wx = static_cast<int>(std::floor(exactX + 0.5f));
        int wy = static_cast<int>(std::floor(exactY + 0.5f));

        shu::RenderOpts ro;
        ro.bean = activeBean;
        ro.width = pixSize;
        ro.height = pixSize;
        ro.scale = 1.0f;
        ro.cameraElevDeg = 20.0f;
        ro.masterAlpha = app.curAlpha;
        ro.subpixelX = exactX - static_cast<float>(wx);
        ro.subpixelY = exactY - static_cast<float>(wy);
        ro.stickerBorder = app.cfg.stickerBorder;
        ro.groundShadow = true;
        ro.enableFx = true;
        ro.bgClearOpaque = false;
        // During calm states (Idle / Drowsy / Sleep), gentle slow breathing/sway reuses cached 3D raymarch
        // (while blinks, turns & cursor chasing still trigger instant 60/120FPS redraws!).
        // Idle/Drowsy unchanged frames skip compositing & redundant DWM uploads; Sleep updates ONLY the 2 tiny Zzz rects!
        if (app.controller.activeClip == shu::ClipId::Sleep) {
            ro.bodyReuseTolPx = 1.10f;
        } else if (app.controller.activeClip == shu::ClipId::Idle ||
                   app.controller.activeClip == shu::ClipId::Drowsy) {
            ro.bodyReuseTolPx = 1.35f;
        } else {
            ro.bodyReuseTolPx = 0.0f;
        }
        ro.surfaceGen = app.surfaceGen;

        auto r0 = std::chrono::steady_clock::now();
        bool pixelUpdated = app.renderer.render(app.controller.currentPose, ro, app.dibBits, false);
        auto r1 = std::chrono::steady_clock::now();
        double frameRenderMs = std::chrono::duration<double, std::milli>(r1 - r0).count();

        bool ulwHeartbeat = (frameStart - app.lastUlwSubmit) >= std::chrono::milliseconds(250);
        bool needUlw = pixelUpdated || !app.overlayShown || !app.lastPresented ||
                       wx != app.lastWx || wy != app.lastWy || ulwHeartbeat;
        bool ulwOk = true;
        if (needUlw) {
            POINT ptDst{wx, wy};
            POINT ptSrc{0, 0};
            SIZE  szWnd{pixSize, pixSize};
            BLENDFUNCTION bf{};
            bf.BlendOp = AC_SRC_OVER;
            bf.SourceConstantAlpha = 255;
            bf.AlphaFormat = AC_SRC_ALPHA;

            GdiFlush();
            ulwOk = UpdateLayeredWindow(app.overlayHwnd, nullptr, &ptDst, &szWnd, app.memDC, &ptSrc, 0, &bf, ULW_ALPHA) != FALSE;
            if (!ulwOk) {
                // Checked transactional recovery: recreate DIB surface only if allocation succeeds, then retry once
                if (ensureSurface(app, pixSize, pixSize, true)) {
                    ro.surfaceGen = app.surfaceGen;
                    app.renderer.render(app.controller.currentPose, ro, app.dibBits, false);
                    GdiFlush();
                    ulwOk = UpdateLayeredWindow(app.overlayHwnd, nullptr, &ptDst, &szWnd, app.memDC, &ptSrc, 0, &bf, ULW_ALPHA) != FALSE;
                }
            }
            if (ulwOk) {
                app.lastWx = wx;
                app.lastWy = wy;
                app.lastPresented = true;
                app.lastUlwSubmit = frameStart;
            } else {
                app.lastPresented = false;
            }
        }

        if (!ulwOk) {
            ++app.ulwFailStreak;
            if (app.ulwFailStreak >= 5) {
                if (app.overlayShown) {
                    ShowWindow(app.overlayHwnd, SW_HIDE);
                    app.overlayShown = false;
                }
                app.nextUlwRetry = frameStart + std::chrono::milliseconds(std::min(2000, 250 * (app.ulwFailStreak - 4)));
            }
            continue;
        }
        app.ulwFailStreak = 0;
        renderMsSum += frameRenderMs;
        ++fpsFrames;

        bool justShown = false;
        if (!app.overlayShown) {
            // Only show overlay AFTER a confirmed successful UpdateLayeredWindow submission!
            ShowWindow(app.overlayHwnd, SW_SHOWNOACTIVATE);
            app.overlayShown = true;
            justShown = true;
        }

        // Bounded, cycle-proof Z-order sync (~30 Hz or immediately on show):
        // yields strictly BELOW visible tray overflow popups, tooltips, context menus & IME bars!
        if (justShown || std::chrono::duration<double, std::milli>(frameStart - lastTopmostCheck).count() >= 33.0) {
            app.zOrder.sync(app.overlayHwnd, justShown);
            lastTopmostCheck = frameStart;
        }

        // Update tray tooltip live FPS every 2.0s via non-blocking ShellWorker queue (preserve active placement prompt!)
        double elapsedFpsMs = std::chrono::duration<double, std::milli>(frameStart - lastFpsReport).count();
        if (!app.placePickActive && elapsedFpsMs >= 2000.0 && fpsFrames > 0) {
            double realFps = fpsFrames * 1000.0 / elapsedFpsMs;
            double avgRender = renderMsSum / fpsFrames;
            WBuf tb(app.nid.szTip, std::size(app.nid.szTip));
            tb.append(L"龙泡泡(");
            tb.append(beanNameCn(static_cast<int>(activeBean)));
            tb.append(L")·");
            tb.appendInt(static_cast<long long>(std::llround(realFps)));
            tb.append(L" FPS · ");
            tb.appendFixed1(avgRender);
            tb.append(L"ms");
            if (app.shell) app.shell->updateTrayTip(app.nid.szTip);
            fpsFrames = 0;
            renderMsSum = 0.0;
            lastFpsReport = frameStart;
        }

        // Zero-busy-spin frame pacing preserving exact FPS deadline even across early GUI message wakeups!
        int targetFps = app.controller.recommendedFps(app.cfg.fpsCap);
        auto targetEnd = frameStart + std::chrono::microseconds(static_cast<int64_t>(1000000.0 / targetFps));
        while (app.running) {
            auto curT = std::chrono::steady_clock::now();
            if (curT >= targetEnd) break;
            auto remUs = std::chrono::duration_cast<std::chrono::microseconds>(targetEnd - curT).count();
            if (frameTimer && remUs > 300) {
                LARGE_INTEGER due{};
                due.QuadPart = -static_cast<LONGLONG>(remUs) * 10; // relative, 100 ns units
                if (!SetWaitableTimer(frameTimer, &due, 0, nullptr, nullptr, FALSE)) {
                    CloseHandle(frameTimer);
                    frameTimer = nullptr;
                    continue;
                }
                DWORD w = MsgWaitForMultipleObjects(1, &frameTimer, FALSE, 50,
                                                    QS_POSTMESSAGE | QS_SENDMESSAGE | QS_KEY | QS_MOUSEBUTTON | QS_TIMER);
                if (w == WAIT_OBJECT_0) {
                    break; // Frame deadline timer fired cleanly
                }
                if (w == WAIT_OBJECT_0 + 1) {
                    // Drain incoming tray/relaunch/dialog GUI messages immediately (bounded to prevent WM_INPUT starvation), then keep waiting until targetEnd!
                    int waitDispatchBudget = 256;
                    while (waitDispatchBudget-- > 0 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                        if (msg.message == WM_QUIT) {
                            app.running = false;
                            break;
                        }
                        if (app.sizeDlgHwnd && IsWindow(app.sizeDlgHwnd) && IsDialogMessageW(app.sizeDlgHwnd, &msg)) {
                            continue;
                        }
                        TranslateMessage(&msg);
                        DispatchMessageW(&msg);
                    }
                    if (!app.running || app.cfg.paused || waitDispatchBudget < 0) break;
                    continue;
                }
                if (w == WAIT_FAILED) {
                    CloseHandle(frameTimer);
                    frameTimer = nullptr;
                }
                break;
            } else if (remUs > 1500) {
                Sleep(static_cast<DWORD>(remUs / 1000));
                break;
            } else {
                break;
            }
        }
    }

    // Stop ShellWorker (also removes tray icon cleanly on single serialized owner) before destroying HWNDs/icon
    app.shell.reset();
    if (app.sizeDlgHwnd && IsWindow(app.sizeDlgHwnd)) DestroyWindow(app.sizeDlgHwnd);
    if (app.sizeDlgFont) {
        DeleteObject(app.sizeDlgFont);
        app.sizeDlgFont = nullptr;
    }
    if (app.trayIcon && app.trayIconOwned) DestroyIcon(app.trayIcon);
    if (app.overlayHwnd) DestroyWindow(app.overlayHwnd);
    if (app.inputHwnd) DestroyWindow(app.inputHwnd);
    g_app = nullptr;
    destroySurface(app);
    if (frameTimer) CloseHandle(frameTimer);
    CloseHandle(hMutex);
    timeEndPeriod(1);
    return 0;
}
