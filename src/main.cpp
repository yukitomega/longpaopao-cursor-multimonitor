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
#include <algorithm>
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

enum MenuCmd : UINT {
    CMD_SIZE_S       = 1001,
    CMD_SIZE_M       = 1002,
    CMD_SIZE_L       = 1003,
    CMD_BEAN_SHU     = 1005,
    CMD_BEAN_NIAN    = 1006,
    CMD_STICKER      = 1010,
    CMD_GAME_SILENCE = 1011,
    CMD_HIDE_CAPTURE = 1013,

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

    CMD_DEMO_HAPPY   = 1020,
    CMD_DEMO_LONG    = 1021,
    CMD_DEMO_NOD     = 1022,
    CMD_DEMO_SHOCK   = 1023,
    CMD_DEMO_SLEEP   = 1024,
    CMD_DEMO_ZOOM    = 1025,
    // Multi-monitor display rules
    CMD_MON_ALL       = 1070,
    CMD_MON_CHECK_ALL = 1071,
    CMD_MON_CLEAR_ALL = 1072,
    CMD_MON_SLOT_BASE = 1100, // 1100..1131 for up to 32 monitors

    CMD_PAUSE        = 1030,
    CMD_EXIT         = 1099,
};

constexpr size_t MAX_MONITOR_SLOTS = 32;

struct MonitorSlot {
    int          index = 0;       // 1-based display index (left-to-right, top-to-bottom)
    RECT         rc{};
    bool         isPrimary = false;
    std::wstring deviceName;      // e.g. L"\\.\DISPLAY2"
};

struct AppConfig {
    int  beanId           = 0;     // 0=Shu (黍泡泡), 1=Nian (年泡泡)
    int  sizePreset       = 1;     // 0=S(156), 1=M(204), 2=L(256)
    int  textOpacityPct   = 40;    // 100(off), 80, 60, 40, 25, 15
    int  fpsCap           = 60;    // 30, 60, 120
    int  speedMode        = 1;     // 0=Normal, 1=Turbo (time-based boost)
    bool stickerBorder    = true;
    bool gameSilence      = true;
    bool hideInCapture      = false;
    bool paused             = false;
    bool displayAllMonitors = true; // true = 全部显示(默认), false = 部分显示
    std::vector<std::wstring> enabledMonitors; // checked device names for 部分显示
};

struct RawMouseAccum {
    bool leftDown = false;
    bool leftClicked = false;
    bool rightClicked = false;
    bool middleClicked = false;
    float scrollDelta = 0.0f;
};

struct AppState {
    HWND overlayHwnd = nullptr;
    HWND inputHwnd   = nullptr;
    HICON trayIcon   = nullptr;
    bool  trayIconOwned = false;
    NOTIFYICONDATAW nid{};
    UINT wmTaskbarCreated = 0;
    bool captureAffinityApplied = false;
    bool dpiDirty = true;
    std::wstring configPath;

    HDC     memDC    = nullptr;
    HBITMAP dibBmp   = nullptr;
    HBITMAP oldBmp   = nullptr;
    uint8_t* dibBits = nullptr;
    int     bufW     = 0;
    int     bufH     = 0;

    int ulwFailStreak = 0;
    std::chrono::steady_clock::time_point nextUlwRetry{};

    AppConfig                         cfg;
    RawMouseAccum                     mouse;
    shu::ShuRenderer                  renderer;
    shu::ShuController                controller;
    shu::GameGuard                    cursorGuard; // Non-blocking cursor probe on GUI thread
    shu::GameGuard::ZOrderTracker     zOrder;
    std::unique_ptr<shu::ShellWorker> shell;       // Serializes all Explorer RPCs off GUI thread

    std::vector<MonitorSlot> monitors;
    bool  monitorsDirty    = true;
    bool  hiddenByMonitor  = false;

    float curAlpha     = 1.0f;
    bool  overlayShown = false;
    bool  running      = true;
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

void loadConfig(AppConfig& cfg, const std::wstring& path) {
    cfg.beanId         = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"BeanId", 0, path.c_str()), 0, 1);
    cfg.sizePreset     = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"SizePreset", 1, path.c_str()), 0, 2);
    cfg.textOpacityPct = std::clamp<int>(GetPrivateProfileIntW(L"ShuBean", L"TextOpacityPct", 40, path.c_str()), 10, 100);
    int fps = GetPrivateProfileIntW(L"ShuBean", L"FpsCap", 60, path.c_str());
    cfg.fpsCap         = (fps == 30 || fps == 120) ? fps : 60;
    cfg.speedMode      = GetPrivateProfileIntW(L"ShuBean", L"SpeedMode", 1, path.c_str()) != 0 ? 1 : 0;
    cfg.stickerBorder  = GetPrivateProfileIntW(L"ShuBean", L"StickerBorder", 1, path.c_str()) != 0;
    cfg.gameSilence    = GetPrivateProfileIntW(L"ShuBean", L"GameSilence", 1, path.c_str()) != 0;
    cfg.hideInCapture      = GetPrivateProfileIntW(L"ShuBean", L"HideInCapture", 0, path.c_str()) != 0;
    cfg.displayAllMonitors = GetPrivateProfileIntW(L"ShuBean", L"DisplayAllMonitors", 1, path.c_str()) != 0;

    cfg.enabledMonitors.clear();
    wchar_t monBuf[1024]{};
    DWORD nRead = GetPrivateProfileStringW(L"ShuBean", L"EnabledMonitors", L"", monBuf,
                                           static_cast<DWORD>(std::size(monBuf)), path.c_str());
    if (nRead > 0) {
        std::wstring all(monBuf, nRead);
        size_t pos = 0;
        while (pos < all.size()) {
            size_t comma = all.find(L',', pos);
            std::wstring tok = (comma == std::wstring::npos) ? all.substr(pos) : all.substr(pos, comma - pos);
            while (!tok.empty() && (tok.front() == L' ' || tok.front() == L'\t')) tok.erase(tok.begin());
            while (!tok.empty() && (tok.back() == L' ' || tok.back() == L'\t')) tok.pop_back();
            if (!tok.empty()) cfg.enabledMonitors.push_back(tok);
            if (comma == std::wstring::npos) break;
            pos = comma + 1;
        }
    }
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

void saveConfig(const AppConfig& cfg, const std::wstring& path) {
    auto writeInt = [&](const wchar_t* key, int val) {
        wchar_t buf[32];
        WBuf wb(buf, std::size(buf));
        wb.appendInt(val);
        WritePrivateProfileStringW(L"ShuBean", key, buf, path.c_str());
    };
    writeInt(L"BeanId", cfg.beanId);
    writeInt(L"SizePreset", cfg.sizePreset);
    writeInt(L"TextOpacityPct", cfg.textOpacityPct);
    writeInt(L"FpsCap", cfg.fpsCap);
    writeInt(L"SpeedMode", cfg.speedMode);
    writeInt(L"StickerBorder", cfg.stickerBorder ? 1 : 0);
    writeInt(L"GameSilence", cfg.gameSilence ? 1 : 0);
    writeInt(L"HideInCapture", cfg.hideInCapture ? 1 : 0);
    writeInt(L"DisplayAllMonitors", cfg.displayAllMonitors ? 1 : 0);

    std::wstring joined;
    for (size_t i = 0; i < cfg.enabledMonitors.size(); ++i) {
        if (i > 0) joined.push_back(L',');
        joined += cfg.enabledMonitors[i];
    }
    WritePrivateProfileStringW(L"ShuBean", L"EnabledMonitors", joined.c_str(), path.c_str());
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
    // Fallback for cursor right on a monitor seam
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi)) {
        return isMonitorEnabled(app.cfg, mi.szDevice);
    }
    return false;
}

int presetLogicalSize(int preset) {
    if (preset == 0) return 156;
    if (preset == 2) return 256;
    return 204;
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
    return true;
}

HICON createBeanTrayIcon(shu::ShuRenderer& renderer, shu::BeanId bean, bool& outOwned) {
    outOwned = false;
    constexpr int S = 32;
    // Render directly as premultiplied BGRA so semi-transparent icon edges look crisp on light & dark taskbars!
    std::vector<uint8_t> bgra(S * S * 4, 0);
    shu::ShuPose p = shu::ShuPose::rest();
    p.yaw = -0.35f;
    shu::RenderOpts ro;
    ro.bean = bean;
    ro.width = S;
    ro.height = S;
    ro.scale = 1.25f;
    ro.cameraElevDeg = 12.0f;
    ro.stickerBorder = true;
    ro.groundShadow = false;
    ro.enableFx = false;
    renderer.render(p, ro, bgra.data(), false);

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
    HDC dc = GetDC(nullptr);
    HBITMAP hColor = dc ? CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (dc) ReleaseDC(nullptr, dc);
    if (!hColor || !bits) {
        if (hColor) DeleteObject(hColor);
        return LoadIconW(nullptr, IDI_APPLICATION);
    }

    std::memcpy(bits, bgra.data(), bgra.size());
    // Zero-initialized 1bpp AND mask (passing nullptr leaves uninitialized GDI heap bits that can make the icon invisible!)
    std::vector<uint8_t> maskBits(static_cast<size_t>((S + 7) / 8) * S, 0);
    HBITMAP hMask = CreateBitmap(S, S, 1, 1, maskBits.data());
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

void setDefaultTrayTip(NOTIFYICONDATAW& nid, int beanId) {
    WBuf tipInit(nid.szTip, std::size(nid.szTip));
    tipInit.append(beanId == 1
        ? L"龙泡泡桌面指针 (年泡泡 · 双击暂停 / 右键菜单)"
        : L"龙泡泡桌面指针 (黍泡泡 · 双击暂停 / 右键菜单)");
}

void showTrayMenu(AppState& app) {
    HMENU hMenu = CreatePopupMenu();

    HMENU hBean = CreatePopupMenu();
    AppendMenuW(hBean, MF_STRING | (app.cfg.beanId == 0 ? MF_CHECKED : 0), CMD_BEAN_SHU,  L"黍泡泡 (Shu Bean)");
    AppendMenuW(hBean, MF_STRING | (app.cfg.beanId == 1 ? MF_CHECKED : 0), CMD_BEAN_NIAN, L"年泡泡 (Nian Bean)");

    HMENU hSize = CreatePopupMenu();
    AppendMenuW(hSize, MF_STRING | (app.cfg.sizePreset == 0 ? MF_CHECKED : 0), CMD_SIZE_S, L"小 (Small)");
    AppendMenuW(hSize, MF_STRING | (app.cfg.sizePreset == 1 ? MF_CHECKED : 0), CMD_SIZE_M, L"中 (Medium)");
    AppendMenuW(hSize, MF_STRING | (app.cfg.sizePreset == 2 ? MF_CHECKED : 0), CMD_SIZE_L, L"大 (Large)");

    HMENU hTextOp = CreatePopupMenu();
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct == 100 ? MF_CHECKED : 0), CMD_TEXT_PCT_100, L"关闭 (100% 不透明)");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  80 ? MF_CHECKED : 0), CMD_TEXT_PCT_80,  L"80%");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  60 ? MF_CHECKED : 0), CMD_TEXT_PCT_60,  L"60%");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  40 ? MF_CHECKED : 0), CMD_TEXT_PCT_40,  L"40% (默认)");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  25 ? MF_CHECKED : 0), CMD_TEXT_PCT_25,  L"25%");
    AppendMenuW(hTextOp, MF_STRING | (app.cfg.textOpacityPct ==  15 ? MF_CHECKED : 0), CMD_TEXT_PCT_15,  L"15%");

    HMENU hFps = CreatePopupMenu();
    AppendMenuW(hFps, MF_STRING | (app.cfg.fpsCap == 120 ? MF_CHECKED : 0), CMD_FPS_120, L"120 FPS (高刷丝滑)");
    AppendMenuW(hFps, MF_STRING | (app.cfg.fpsCap ==  60 ? MF_CHECKED : 0), CMD_FPS_60,  L"60 FPS (默认)");
    AppendMenuW(hFps, MF_STRING | (app.cfg.fpsCap ==  30 ? MF_CHECKED : 0), CMD_FPS_30,  L"30 FPS (省电)");

    HMENU hSpeed = CreatePopupMenu();
    AppendMenuW(hSpeed, MF_STRING | (app.cfg.speedMode == 1 ? MF_CHECKED : 0), CMD_SPEED_TURBO,  L"涡轮加速 (按时间平滑加速 · 默认)");
    AppendMenuW(hSpeed, MF_STRING | (app.cfg.speedMode == 0 ? MF_CHECKED : 0), CMD_SPEED_NORMAL, L"原速 (温和慢跑)");

    HMENU hDemo = CreatePopupMenu();
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_HAPPY, L"开心蹦跳 (^ ^)");
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_LONG,  L"经典拉长豆 (Long Bean)");
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_NOD,   L"点头嗯。");
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_SHOCK, L"惊吓炸毛 (O O)");
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_ZOOM,  app.cfg.beanId == 1 ? L"喷火冲刺 (Zoomie)" : L"彩虹冲刺 (Zoomie)");
    AppendMenuW(hDemo, MF_STRING, CMD_DEMO_SLEEP, L"慢慢犯困入睡 (过渡演示)");

    wchar_t textOpLabel[64];
    WBuf opBuf(textOpLabel, std::size(textOpLabel));
    if (app.cfg.textOpacityPct >= 100) {
        opBuf.append(L"选字/输入时透明度 (已关闭)");
    } else {
        opBuf.append(L"选字/输入时透明度 (");
        opBuf.appendInt(app.cfg.textOpacityPct);
        opBuf.append(L"%)");
    }

    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hBean),   app.cfg.beanId == 1 ? L"龙泡泡形象 (年泡泡)" : L"龙泡泡形象 (黍泡泡)");
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hSize),   L"龙泡泡尺寸");
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hSpeed),  app.cfg.speedMode == 1 ? L"追逐速度 (涡轮加速)" : L"追逐速度 (原速)");
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hFps),    L"刷新率上限");
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hTextOp), textOpLabel);
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hDemo),   L"动作演示 (中键=拉长豆)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    // 多显示器规则：全部显示 / 部分显示（二级菜单支持多选）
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
    AppendMenuW(hMenu, MF_STRING | (app.cfg.stickerBorder ? MF_CHECKED : 0), CMD_STICKER,      L"贴纸白边");
    AppendMenuW(hMenu, MF_STRING | (app.cfg.gameSilence   ? MF_CHECKED : 0), CMD_GAME_SILENCE, L"全屏/游戏自动静默");
    AppendMenuW(hMenu, MF_STRING | (app.cfg.hideInCapture ? MF_CHECKED : 0), CMD_HIDE_CAPTURE, L"截图/录屏时隐身");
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
}

LRESULT CALLBACK inputWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (!g_app) return DefWindowProcW(hwnd, msg, wp, lp);
    auto& app = *g_app;

    // Recover tray icon immediately if Explorer restarts or finishes shell initialization after launch!
    if (app.wmTaskbarCreated != 0 && msg == app.wmTaskbarCreated) {
        if (app.shell) app.shell->registerTray(app.nid);
        return 0;
    }

    switch (msg) {
        case WM_DISPLAYCHANGE:
            app.dpiDirty = true;
            app.monitorsDirty = true;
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
                        if (f & RI_MOUSE_LEFT_BUTTON_DOWN)   { app.mouse.leftDown = true; app.mouse.leftClicked = true; }
                        if (f & RI_MOUSE_LEFT_BUTTON_UP)     { app.mouse.leftDown = false; }
                        if (f & RI_MOUSE_RIGHT_BUTTON_DOWN)  { app.mouse.rightClicked = true; }
                        if (f & RI_MOUSE_MIDDLE_BUTTON_DOWN) { app.mouse.middleClicked = true; }
                        if (f & RI_MOUSE_WHEEL) {
                            SHORT delta = static_cast<SHORT>(raw->data.mouse.usButtonData);
                            app.mouse.scrollDelta += static_cast<float>(delta) / 120.0f;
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
                case CMD_BEAN_NIAN: {
                    int nextId = (LOWORD(wp) == CMD_BEAN_NIAN) ? 1 : 0;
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
                case CMD_SIZE_S: app.cfg.sizePreset = 0; changed = true; break;
                case CMD_SIZE_M: app.cfg.sizePreset = 1; changed = true; break;
                case CMD_SIZE_L: app.cfg.sizePreset = 2; changed = true; break;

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
                case CMD_GAME_SILENCE:
                    app.cfg.gameSilence = !app.cfg.gameSilence;
                    if (app.shell) app.shell->setGameSilence(app.cfg.gameSilence);
                    changed = true;
                    break;
                case CMD_HIDE_CAPTURE:
                    app.cfg.hideInCapture = !app.cfg.hideInCapture;
                    applyCaptureAffinity(app);
                    changed = true;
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

                case CMD_DEMO_HAPPY: app.controller.triggerDemo(shu::ClipId::HappyHop, 2.8f); break;
                case CMD_DEMO_LONG:  app.controller.triggerDemo(shu::ClipId::LongStretch, 3.0f); break;
                case CMD_DEMO_NOD:   app.controller.triggerDemo(shu::ClipId::Nod, 1.4f); break;
                case CMD_DEMO_SHOCK: app.controller.triggerDemo(shu::ClipId::Shock, 1.8f); break;
                case CMD_DEMO_ZOOM:  app.controller.triggerDemo(shu::ClipId::Run, 2.4f); break;
                case CMD_DEMO_SLEEP: app.controller.triggerDemo(shu::ClipId::Sleep, 4.0f); break;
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
        // Refresh DPI & monitor list on display topology/scaling change without bypassing monitor-seam hysteresis
        if (g_app) {
            g_app->dpiDirty = true;
            g_app->monitorsDirty = true;
        }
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
                    bean == shu::BeanId::Nian ? "Nian" : "Shu", S, S, N, sumMs / N, 1000.0 / (sumMs / N), worstMs, ramMb);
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
        ro.bodyReuseTolPx = 0.25f;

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
        std::printf("Benchmark Sleep [%s] (%dx%d, %d frames, cache=0.25px): avg=%.2f ms/frame (%.1f FPS max), worst=%.2f ms\n",
                    bean == shu::BeanId::Nian ? "Nian" : "Shu", S, S, N, sumMs / N, 1000.0 / (sumMs / N), worstMs);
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

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\ShuBeanCursor_SingleInstance");
    if (!hMutex) {
        timeEndPeriod(1);
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hMutex);
        timeEndPeriod(1);
        return 0;
    }

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    AppState app;
    g_app = &app;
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
    RegisterRawInputDevices(&rid, 1, sizeof(rid));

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

    refreshMonitors(app);

    POINT lastValidCur{400, 400};
    GetCursorPos(&lastValidCur);
    app.controller.reset(static_cast<float>(lastValidCur.x), static_cast<float>(lastValidCur.y));

    float dpi = getDpiForPoint(static_cast<int>(std::floor(app.controller.posX)),
                               static_cast<int>(std::floor(app.controller.posY)));
    app.dpiDirty = false;

    app.shell = std::make_unique<shu::ShellWorker>(app.overlayHwnd, app.cfg.gameSilence);
    app.shell->registerTray(app.nid);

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
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                app.running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!app.running || !app.overlayHwnd || !IsWindow(app.overlayHwnd)) break;

        auto frameStart = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(frameStart - lastTime).count();
        lastTime = frameStart;

        POINT cur = lastValidCur;
        if (GetCursorPos(&cur)) {
            lastValidCur = cur;
        }

        bool allowedMon = isCursorOnAllowedMonitor(app, cur);
        bool hideNow = app.cfg.paused || !allowedMon || (app.cfg.gameSilence && app.shell && app.shell->shouldSilence());
        if (hideNow) {
            if (!allowedMon) {
                app.hiddenByMonitor = true;
            }
            if (app.overlayShown) {
                ShowWindow(app.overlayHwnd, SW_HIDE);
                app.overlayShown = false;
            }
            app.mouse.leftClicked = app.mouse.rightClicked = app.mouse.middleClicked = false;
            app.mouse.scrollDelta = 0.0f;
            fpsFrames = 0;
            renderMsSum = 0.0;
            lastFpsReport = frameStart;
            Sleep(40);
            continue;
        }

        if (app.hiddenByMonitor) {
            // Re-entering an allowed monitor: snap smoothly to cursor instead of flying across hidden screens
            app.controller.reset(static_cast<float>(cur.x), static_cast<float>(cur.y));
            app.dpiDirty = true;
            app.hiddenByMonitor = false;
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

        const shu::BeanId activeBean = static_cast<shu::BeanId>(app.cfg.beanId);
        app.controller.update(dt, in, dpi,
                              app.cfg.speedMode == 1 ? shu::SpeedMode::Turbo : shu::SpeedMode::Normal,
                              activeBean);

        // Fast, non-blocking cursor probe directly on GUI thread (zero Explorer IPC!)
        shu::CursorState curState = app.cursorGuard.probeCursor();

        // Adjustable percentage translucency when hovering text input (IDC_IBEAM)
        float targetAlpha = 1.0f;
        if (app.cfg.textOpacityPct < 100 && curState.isTextCursor) {
            float pct = static_cast<float>(app.cfg.textOpacityPct) / 100.0f;
            targetAlpha = in.leftDown ? std::max(0.12f, pct * 0.65f) : pct;
        }
        app.curAlpha = shu::lerpf(app.curAlpha, targetAlpha, 1.0f - std::exp(-dt * 12.0f));

        // Back off presentation retries if UpdateLayeredWindow repeatedly failed
        if (app.ulwFailStreak >= 5 && frameStart < app.nextUlwRetry) {
            Sleep(50);
            continue;
        }

        int pixSize = static_cast<int>(std::lround(presetLogicalSize(app.cfg.sizePreset) * dpi));
        pixSize = std::clamp(pixSize, 96, 360);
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
        // During Sleep, breathing moves < 0.25 px/frame: reuse cached body raymarch while
        // still updating Zzz, text translucency, and window presentation at full FPS!
        ro.bodyReuseTolPx = (app.controller.activeClip == shu::ClipId::Sleep) ? 0.25f : 0.0f;

        auto r0 = std::chrono::steady_clock::now();
        app.renderer.render(app.controller.currentPose, ro, app.dibBits, false);
        auto r1 = std::chrono::steady_clock::now();
        double frameRenderMs = std::chrono::duration<double, std::milli>(r1 - r0).count();

        POINT ptDst{wx, wy};
        POINT ptSrc{0, 0};
        SIZE  szWnd{pixSize, pixSize};
        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.SourceConstantAlpha = 255;
        bf.AlphaFormat = AC_SRC_ALPHA;

        GdiFlush();
        bool ulwOk = UpdateLayeredWindow(app.overlayHwnd, nullptr, &ptDst, &szWnd, app.memDC, &ptSrc, 0, &bf, ULW_ALPHA) != FALSE;
        if (!ulwOk) {
            // Checked transactional recovery: recreate DIB surface only if allocation succeeds, then retry once
            if (ensureSurface(app, pixSize, pixSize, true)) {
                app.renderer.render(app.controller.currentPose, ro, app.dibBits, false);
                GdiFlush();
                ulwOk = UpdateLayeredWindow(app.overlayHwnd, nullptr, &ptDst, &szWnd, app.memDC, &ptSrc, 0, &bf, ULW_ALPHA) != FALSE;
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

        // Update tray tooltip live FPS every 2.0s via non-blocking ShellWorker queue (also keep app.nid.szTip authoritative!)
        double elapsedFpsMs = std::chrono::duration<double, std::milli>(frameStart - lastFpsReport).count();
        if (elapsedFpsMs >= 2000.0 && fpsFrames > 0) {
            double realFps = fpsFrames * 1000.0 / elapsedFpsMs;
            double avgRender = renderMsSum / fpsFrames;
            WBuf tb(app.nid.szTip, std::size(app.nid.szTip));
            tb.append(activeBean == shu::BeanId::Nian ? L"龙泡泡 (年泡泡) · " : L"龙泡泡 (黍泡泡) · ");
            tb.appendInt(static_cast<long long>(std::llround(realFps)));
            tb.append(L" FPS · ");
            tb.appendFixed1(avgRender);
            tb.append(L"ms");
            if (app.shell) app.shell->updateTrayTip(app.nid.szTip);
            fpsFrames = 0;
            renderMsSum = 0.0;
            lastFpsReport = frameStart;
        }

        // Precision frame pacing using high-resolution waitable timer (falls back cleanly to Sleep)
        int targetFps = app.controller.recommendedFps(app.cfg.fpsCap);
        auto targetEnd = frameStart + std::chrono::microseconds(static_cast<int64_t>(1000000.0 / targetFps));
        for (;;) {
            auto curT = std::chrono::steady_clock::now();
            if (curT >= targetEnd) break;
            auto remUs = std::chrono::duration_cast<std::chrono::microseconds>(targetEnd - curT).count();
            if (frameTimer && remUs > 700) {
                LARGE_INTEGER due{};
                due.QuadPart = -static_cast<LONGLONG>(remUs - 400) * 10; // relative, 100 ns units
                if (!SetWaitableTimer(frameTimer, &due, 0, nullptr, nullptr, FALSE) ||
                    WaitForSingleObject(frameTimer, 50) == WAIT_FAILED) {
                    CloseHandle(frameTimer);
                    frameTimer = nullptr;
                }
            } else if (remUs > 2200) {
                Sleep(static_cast<DWORD>((remUs - 1500) / 1000));
            } else {
                SwitchToThread();
            }
        }
    }

    // Stop ShellWorker (also removes tray icon cleanly on single serialized owner) before destroying HWNDs/icon
    app.shell.reset();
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
