#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <chrono>
#include <cmath>
#include <cstring>

namespace shu {

struct CursorState {
    bool isTextCursor   = false; // True when hovering text input / I-beam
    bool isHiddenCursor = false;
};

struct SceneState {
    bool shouldSilence  = false; // True ONLY in fullscreen games or genuine FPS cursor lock
    bool isTextCursor   = false;
    bool isHiddenCursor = false;
    bool isLockedCursor = false;
    bool isFullscreen   = false;
};

class GameGuard {
public:
    GameGuard() {
        hIBeam_ = LoadCursorW(nullptr, IDC_IBEAM);
    }

    // Fast, non-blocking cursor inspection (safe on GUI thread; zero Explorer IPC!)
    CursorState probeCursor() const {
        CursorState cs;
        CURSORINFO ci{};
        ci.cbSize = sizeof(ci);
        if (GetCursorInfo(&ci)) {
            cs.isHiddenCursor = (ci.flags & CURSOR_SHOWING) == 0;
            cs.isTextCursor   = (ci.hCursor != nullptr && ci.hCursor == hIBeam_);
        }
        return cs;
    }

    // Fullscreen game / FPS cursor-lock probe (may invoke SHQueryUserNotificationState -> run on ShellWorker!)
    SceneState probe(HWND ownHwnd, bool enableGameSilence) {
        SceneState st;
        CursorState cs = probeCursor();
        st.isHiddenCursor = cs.isHiddenCursor;
        st.isTextCursor   = cs.isTextCursor;

        if (!enableGameSilence) {
            return st;
        }

        HWND fg = GetForegroundWindow();
        bool eligibleFg = isEligibleGameForeground(fg, ownHwnd);

        RECT clipRc{};
        bool clippedTight = false;
        if (GetClipCursor(&clipRc)) {
            int cw = clipRc.right - clipRc.left;
            int ch = clipRc.bottom - clipRc.top;
            if (cw > 0 && ch > 0 && cw <= 32 && ch <= 32) {
                st.isLockedCursor = true;
            } else if (cw > 0 && ch > 0 && eligibleFg) {
                // Compare against foreground window's monitor (NOT whole virtual desktop!)
                HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(mon, &mi)) {
                    int mw = mi.rcMonitor.right - mi.rcMonitor.left;
                    int mh = mi.rcMonitor.bottom - mi.rcMonitor.top;
                    if (cw < mw - 8 || ch < mh - 8) {
                        clippedTight = true;
                    }
                }
            }
        }

        // Foreground-first classification: NEVER let Wallpaper Engine / desktop hosts trigger silence!
        if (eligibleFg) {
            st.isFullscreen = detectBorderlessFullscreen(fg);
            if (!st.isFullscreen) {
                QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
                if (SUCCEEDED(SHQueryUserNotificationState(&quns)) &&
                    quns == QUNS_RUNNING_D3D_FULL_SCREEN) {
                    st.isFullscreen = true;
                }
            }
        }

        st.shouldSilence = st.isFullscreen || st.isLockedCursor || (eligibleFg && st.isHiddenCursor && clippedTight);
        return st;
    }

    // Bounded, cycle-proof Z-order management using kernel-snapshot EnumWindows:
    // keeps overlay above normal windows & taskbar while yielding strictly BELOW visible
    // system tray overflow popups, tooltips, context menus, XAML flyouts, and IME candidate bars.
    struct ZOrderTracker {
        HWND lastRejectedAnchor = nullptr;
        std::chrono::steady_clock::time_point rejectUntil{};

        void reset() {
            lastRejectedAnchor = nullptr;
            rejectUntil = {};
        }

        void sync(HWND overlayHwnd, bool forceTopIfClear) {
            if (!overlayHwnd || !IsWindow(overlayHwnd)) return;

            struct EnumCtx {
                HWND overlayHwnd            = nullptr;
                HWND lowestPopup            = nullptr;
                bool overlaySeen            = false;
                bool overlaySeenBeforePopup = false;
                bool taskbarAboveOverlay    = false;
                int  visited                = 0;
            } ctx;
            ctx.overlayHwnd = overlayHwnd;

            EnumWindows([](HWND h, LPARAM lp) -> BOOL {
                auto& c = *reinterpret_cast<EnumCtx*>(lp);
                if (++c.visited > 512) return FALSE; // Hard safety cap

                SetLastError(0);
                LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
                if (ex == 0 && GetLastError() != 0) {
                    return TRUE; // Window disappeared mid-enumeration; keep scanning
                }
                if ((ex & WS_EX_TOPMOST) == 0) {
                    return FALSE; // Left TOPMOST band
                }
                if (h == c.overlayHwnd) {
                    c.overlaySeen = true;
                    return TRUE;
                }
                if (!IsWindowVisible(h)) return TRUE;

                // Cheap class filter BEFORE invoking GetWindowRect / DwmGetWindowAttribute!
                wchar_t cls[128]{};
                if (GetClassNameW(h, cls, 128) <= 0) return TRUE;

                bool isPopup = isSystemPopupOrMenuClass(cls);
                bool isTaskbar = !isPopup && (wcscmp(cls, L"Shell_TrayWnd") == 0 ||
                                              wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0);
                if (!isPopup && !isTaskbar) return TRUE;

                RECT rc{};
                if (!GetWindowRect(h, &rc) || (rc.right - rc.left) <= 1 || (rc.bottom - rc.top) <= 1) {
                    return TRUE;
                }
                if (isDwmCloaked(h)) return TRUE;

                if (isPopup) {
                    c.lowestPopup = h;
                    if (c.overlaySeen) {
                        c.overlaySeenBeforePopup = true;
                    }
                } else if (!c.overlaySeen) {
                    c.taskbarAboveOverlay = true;
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(&ctx));

            auto now = std::chrono::steady_clock::now();
            constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;

            if (ctx.lowestPopup != nullptr) {
                if (ctx.overlaySeenBeforePopup || !ctx.overlaySeen) {
                    // Avoid 30 Hz thrashing if an anchor belongs to a higher Win11 Z-band or vanished
                    if (ctx.lowestPopup == lastRejectedAnchor && now < rejectUntil) {
                        return;
                    }
                    if (!SetWindowPos(overlayHwnd, ctx.lowestPopup, 0, 0, 0, 0, flags)) {
                        lastRejectedAnchor = ctx.lowestPopup;
                        rejectUntil = now + std::chrono::milliseconds(500);
                    } else {
                        lastRejectedAnchor = nullptr;
                    }
                }
            } else {
                lastRejectedAnchor = nullptr;
                if (forceTopIfClear || !ctx.overlaySeen || ctx.taskbarAboveOverlay) {
                    SetWindowPos(overlayHwnd, HWND_TOPMOST, 0, 0, 0, 0, flags);
                }
            }
        }
    };

private:
    HCURSOR hIBeam_ = nullptr;

    // Foreground process classification cache (avoids OpenProcess + QueryFullProcessImageNameW at 10 Hz)
    HWND  cachedFgHwnd_        = nullptr;
    DWORD cachedFgPid_         = 0;
    bool  cachedFgIsWallpaper_ = false;

    static bool isDwmCloaked(HWND h) {
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) {
            return cloaked != 0;
        }
        return false;
    }

    static bool isSystemPopupOrMenuClass(const wchar_t* cls) {
        return wcscmp(cls, L"TopLevelWindowForOverflowXamlIsland") == 0 || // Win11 System Tray Overflow popup
               wcscmp(cls, L"NotifyIconOverflowWindow") == 0 ||            // Win10 System Tray Overflow popup
               wcscmp(cls, L"tooltips_class32") == 0 ||                    // System & tray hover tooltips
               wcscmp(cls, L"#32768") == 0 ||                              // Win32 context / popup menus
               wcscmp(cls, L"Xaml_WindowedPopupClass") == 0 ||             // Win11 modern XAML menus & popups
               wcscmp(cls, L"PopupHost") == 0 ||                           // Modern flyout popups
               wcscmp(cls, L"ControlCenterWindow") == 0 ||                 // Win11 Quick Settings / Notification flyout
               wcscmp(cls, L"TaskListThumbnailWnd") == 0 ||                // Taskbar window preview thumbnails
               wcscmp(cls, L"SoPY_Comp") == 0 ||                           // Sogou Pinyin IME candidate popup
               wcscmp(cls, L"SoPY_Status") == 0 ||                         // Sogou Pinyin IME status bar
               wcscmp(cls, L"MSCTFIME UI") == 0 ||                         // Windows IME candidate UI
               wcscmp(cls, L"Microsoft.IME.UIManager.CandidateWindow.Host") == 0 || // Win10/11 MS Pinyin candidates
               wcscmp(cls, L"CandidateWindow") == 0;                       // Generic CJK IME candidate popup
    }

    static bool isDesktopOrShellClass(const wchar_t* cls) {
        return wcscmp(cls, L"Progman") == 0 ||
               wcscmp(cls, L"WorkerW") == 0 ||
               wcscmp(cls, L"Shell_TrayWnd") == 0 ||
               wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
               wcscmp(cls, L"NotifyIconOverflowWindow") == 0 ||
               wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0;
    }

    bool isWallpaperHostCached(HWND h) {
        if (!h) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (h == cachedFgHwnd_ && pid == cachedFgPid_ && pid != 0) {
            return cachedFgIsWallpaper_;
        }
        bool res = isWallpaperHost(h, pid);
        cachedFgHwnd_ = h;
        cachedFgPid_ = pid;
        cachedFgIsWallpaper_ = res;
        return res;
    }

    static bool isWallpaperHost(HWND h, DWORD pid) {
        if (!h) return false;

        // 1. Check parent/owner hierarchy for WorkerW / Progman wallpaper hosting
        HWND parent = GetParent(h);
        if (!parent) parent = GetAncestor(h, GA_PARENT);
        if (parent && parent != GetDesktopWindow()) {
            wchar_t pcls[128]{};
            if (GetClassNameW(parent, pcls, 128) > 0 &&
                (wcscmp(pcls, L"WorkerW") == 0 || wcscmp(pcls, L"Progman") == 0)) {
                return true;
            }
        }

        // 2. Check owning process executable basename (Wallpaper Engine, Lively, Rainmeter, etc.)
        if (pid == 0) return false;

        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hProc) return false;

        wchar_t path[MAX_PATH * 2]{};
        DWORD len = static_cast<DWORD>(sizeof(path) / sizeof(path[0]));
        bool matched = false;
        if (QueryFullProcessImageNameW(hProc, 0, path, &len) && len > 0) {
            const wchar_t* base = path;
            for (const wchar_t* p = path; *p; ++p) {
                if (*p == L'\\' || *p == L'/') base = p + 1;
            }
            static constexpr const wchar_t* kWallpaperExes[] = {
                L"wallpaper32.exe",
                L"wallpaper64.exe",
                L"webwallpaper32.exe",
                L"ui32.exe",
                L"lively.exe",
                L"lively.playercefsharp.exe",
                L"lively.playerwebview2.exe",
                L"lively.playermpv.exe",
                L"deskscapes.exe",
                L"rainmeter.exe",
                L"translucenttb.exe",
                L"explorer.exe",
            };
            for (const wchar_t* exe : kWallpaperExes) {
                if (_wcsicmp(base, exe) == 0) {
                    matched = true;
                    break;
                }
            }
        }
        CloseHandle(hProc);
        return matched;
    }

    bool isEligibleGameForeground(HWND fg, HWND ownHwnd) {
        if (!fg || fg == ownHwnd || fg == GetDesktopWindow() || fg == GetShellWindow()) {
            return false;
        }
        if (!IsWindowVisible(fg) || IsIconic(fg)) {
            return false;
        }
        wchar_t cls[128]{};
        if (GetClassNameW(fg, cls, 128) > 0 && isDesktopOrShellClass(cls)) {
            return false;
        }
        if (isWallpaperHostCached(fg)) {
            return false;
        }
        return true;
    }

    static bool detectBorderlessFullscreen(HWND fg) {
        if (!fg) return false;

        LONG_PTR style = GetWindowLongPtrW(fg, GWL_STYLE);
        bool hasCaption = (style & WS_CAPTION) == WS_CAPTION;
        bool hasThickFrame = (style & WS_THICKFRAME) != 0;

        RECT wr{};
        if (!GetWindowRect(fg, &wr)) return false;
        HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(mon, &mi)) return false;

        int mw = mi.rcMonitor.right - mi.rcMonitor.left;
        int mh = mi.rcMonitor.bottom - mi.rcMonitor.top;
        bool coversMonitor = (wr.left <= mi.rcMonitor.left + 2) &&
                             (wr.top <= mi.rcMonitor.top + 2) &&
                             (wr.right >= mi.rcMonitor.right - 2) &&
                             (wr.bottom >= mi.rcMonitor.bottom - 2) &&
                             (wr.right - wr.left >= mw - 4) &&
                             (wr.bottom - wr.top >= mh - 4);

        return coversMonitor && (!hasCaption || !hasThickFrame);
    }
};

} // namespace shu
