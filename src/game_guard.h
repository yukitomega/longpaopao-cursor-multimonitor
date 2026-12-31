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
#include <cwctype>
#include <string>
#include <vector>

namespace shu {

enum class SilenceMode : int {
    Off           = 0, // 关闭自动静默
    GamesOnly     = 1, // 仅游戏/锁鼠时静默(默认)
    AllFullscreen = 2, // 所有全屏应用都静默
};

struct CursorState {
    bool isTextCursor   = false; // True when hovering text input / I-beam
    bool isHiddenCursor = false;
};

struct SceneState {
    bool shouldSilence  = false; // True ONLY when silence policy matches (and foreground is not whitelisted)
    bool isTextCursor   = false;
    bool isHiddenCursor = false;
    bool isLockedCursor = false;
    bool isFullscreen   = false;
    std::wstring fgProcess;      // Full lowercase basename of foreground process that triggered silence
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
    SceneState probe(HWND ownHwnd, SilenceMode mode, const std::vector<std::wstring>& whitelist = {}) {
        SceneState st;
        CursorState cs = probeCursor();
        st.isHiddenCursor = cs.isHiddenCursor;
        st.isTextCursor   = cs.isTextCursor;

        if (mode == SilenceMode::Off) {
            return st;
        }

        HWND fg = GetForegroundWindow();
        std::wstring procLower;
        bool eligibleFg = isEligibleGameForeground(fg, ownHwnd, procLower);

        // Explicit user whitelist ALWAYS wins (never silence a whitelisted process!)
        if (!procLower.empty() && isProcessWhitelisted(procLower, whitelist)) {
            return st;
        }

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

        // Foreground-first classification: NEVER let Wallpaper Engine / desktop hosts / maximized normal windows trigger silence!
        if (eligibleFg) {
            bool d3dExclusive = false;
            QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
            if (SUCCEEDED(SHQueryUserNotificationState(&quns)) &&
                quns == QUNS_RUNNING_D3D_FULL_SCREEN) {
                d3dExclusive = true;
            }
            bool borderless = detectBorderlessFullscreen(fg);
            if (mode == SilenceMode::GamesOnly) {
                // In GamesOnly mode, F11 browsers/IDEs/media/office apps stay visible unless they lock/hide-clip cursor or enter exclusive D3D!
                st.isFullscreen = d3dExclusive || (borderless && !isBuiltInNonGameApp(procLower));
            } else {
                st.isFullscreen = d3dExclusive || borderless;
            }
        }

        st.shouldSilence = st.isFullscreen || st.isLockedCursor || (eligibleFg && st.isHiddenCursor && clippedTight);
        if (st.shouldSilence && !procLower.empty()) {
            st.fgProcess = std::move(procLower);
        }
        return st;
    }

    // Legacy bool overload for existing tests
    SceneState probe(HWND ownHwnd, bool enableGameSilence) {
        return probe(ownHwnd, enableGameSilence ? SilenceMode::GamesOnly : SilenceMode::Off);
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
    HWND         cachedFgHwnd_        = nullptr;
    DWORD        cachedFgPid_         = 0;
    bool         cachedFgIsWallpaper_ = false;
    bool         cachedFgResolved_    = false;
    std::wstring cachedFgProc_;
    std::chrono::steady_clock::time_point cachedFgRetryAt_{};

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
               wcscmp(cls, L"CandidateWindow") == 0 ||                     // Generic CJK IME candidate popup
               wcscmp(cls, L"ShuBeanSizeDlgClass") == 0;                   // Own custom size percentage input dialog
    }

    static bool isDesktopOrShellClass(const wchar_t* cls) {
        return wcscmp(cls, L"Progman") == 0 ||
               wcscmp(cls, L"WorkerW") == 0 ||
               wcscmp(cls, L"Shell_TrayWnd") == 0 ||
               wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
               wcscmp(cls, L"NotifyIconOverflowWindow") == 0;
    }

    static bool queryProcessBasenameLower(DWORD pid, std::wstring& outLower) {
        outLower.clear();
        if (pid == 0) return false;
        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hProc) return false;
        std::wstring path(512, L'\0');
        DWORD len = static_cast<DWORD>(path.size());
        bool ok = false;
        if (QueryFullProcessImageNameW(hProc, 0, path.data(), &len) && len > 0) {
            path.resize(len);
            size_t slash = path.find_last_of(L"\\/");
            std::wstring base = (slash != std::wstring::npos) ? path.substr(slash + 1) : path;
            for (wchar_t& ch : base) ch = static_cast<wchar_t>(std::towlower(ch));
            outLower = std::move(base);
            ok = !outLower.empty();
        }
        CloseHandle(hProc);
        return ok;
    }

    // For UWP ApplicationFrameHost windows, resolve the actual hosted UWP app/game PID via its child CoreWindow!
    static DWORD resolveRealForegroundPid(HWND h, DWORD hostPid, const std::wstring& hostProcLower) {
        if (hostProcLower != L"applicationframehost.exe") return hostPid;
        struct FindCtx { DWORD hostPid; DWORD childPid; } ctx{hostPid, 0};
        EnumChildWindows(h, [](HWND child, LPARAM lp) -> BOOL {
            auto& c = *reinterpret_cast<FindCtx*>(lp);
            DWORD cpid = 0;
            GetWindowThreadProcessId(child, &cpid);
            if (cpid != 0 && cpid != c.hostPid) {
                wchar_t cls[64]{};
                if (GetClassNameW(child, cls, 64) > 0 && wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0) {
                    c.childPid = cpid;
                    return FALSE;
                }
                if (c.childPid == 0) c.childPid = cpid;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));
        return ctx.childPid != 0 ? ctx.childPid : hostPid;
    }

    void queryFgProcessCached(HWND h, bool& outIsWallpaper, std::wstring& outProcLower) {
        outIsWallpaper = false;
        outProcLower.clear();
        if (!h) return;

        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        auto now = std::chrono::steady_clock::now();
        if (h == cachedFgHwnd_ && pid == cachedFgPid_ && pid != 0 &&
            (cachedFgResolved_ || now < cachedFgRetryAt_)) {
            outIsWallpaper = cachedFgIsWallpaper_;
            outProcLower = cachedFgProc_;
            return;
        }

        std::wstring proc;
        bool resolved = false;
        bool wp = classifyForegroundWindow(h, pid, proc, resolved);
        cachedFgHwnd_ = h;
        cachedFgPid_ = pid;
        cachedFgIsWallpaper_ = wp;
        cachedFgResolved_ = resolved;
        cachedFgProc_ = proc;
        cachedFgRetryAt_ = resolved ? std::chrono::steady_clock::time_point{} : (now + std::chrono::seconds(1));

        outIsWallpaper = wp;
        outProcLower = std::move(proc);
    }

    static bool isProcessWhitelisted(const std::wstring& procLower, const std::vector<std::wstring>& whitelist) {
        if (procLower.empty()) return false;
        for (const auto& entry : whitelist) {
            if (!entry.empty() && _wcsicmp(procLower.c_str(), entry.c_str()) == 0) {
                return true;
            }
        }
        return false;
    }

    // Built-in non-game productivity/browser/video/system apps that should NOT trigger game silence on plain F11 fullscreen
    static bool isBuiltInNonGameApp(const std::wstring& procLower) {
        if (procLower.empty()) return false;
        static constexpr const wchar_t* kNonGameExes[] = {
            L"chrome.exe", L"msedge.exe", L"firefox.exe", L"brave.exe", L"opera.exe",
            L"vivaldi.exe", L"arc.exe", L"360chrome.exe", L"360chromex.exe", L"qqbrowser.exe", L"quark.exe",
            L"code.exe", L"cursor.exe", L"devenv.exe", L"idea64.exe", L"pycharm64.exe",
            L"clion64.exe", L"webstorm64.exe", L"rider64.exe", L"goland64.exe", L"antigravity.exe",
            L"windowsterminal.exe", L"wt.exe", L"wezterm-gui.exe", L"alacritty.exe",
            L"notepad.exe", L"notepad++.exe",
            L"potplayermini64.exe", L"potplayermini.exe", L"vlc.exe", L"mpv.exe",
            L"bilibili.exe", L"iqiyi.exe", L"qqlive.exe", L"microsoft.media.player.exe", L"video.ui.exe",
            L"powerpnt.exe", L"wps.exe", L"wpp.exe", L"winword.exe", L"excel.exe",
            L"acrobat.exe", L"foxitpdfreader.exe", L"photosapp.exe", L"photos.exe",
            L"wechat.exe", L"weixin.exe", L"qq.exe", L"tim.exe", L"discord.exe", L"telegram.exe",
            L"mstsc.exe", L"todesk.exe", L"sunloginclient.exe", L"parsec.exe",
            L"obs64.exe", L"snipaste.exe", L"pixpin.exe",
            L"systemsettings.exe", L"searchhost.exe", L"searchapp.exe",
            L"shellexperiencehost.exe", L"startmenuexperiencehost.exe", L"lockapp.exe",
        };
        for (const wchar_t* exe : kNonGameExes) {
            if (_wcsicmp(procLower.c_str(), exe) == 0) return true;
        }
        return false;
    }

    static bool isDesktopShellProcess(const std::wstring& procLower) {
        if (procLower.empty()) return false;
        static constexpr const wchar_t* kShellExes[] = {
            L"explorer.exe", L"searchhost.exe", L"searchapp.exe",
            L"shellexperiencehost.exe", L"startmenuexperiencehost.exe",
        };
        for (const wchar_t* exe : kShellExes) {
            if (_wcsicmp(procLower.c_str(), exe) == 0) return true;
        }
        return false;
    }

    static bool classifyForegroundWindow(HWND h, DWORD pid, std::wstring& outProcLower, bool& outResolved) {
        outProcLower.clear();
        outResolved = false;
        if (!h) return false;

        // 1. Check parent/owner hierarchy for WorkerW / Progman wallpaper hosting
        bool parentIsWallpaper = false;
        HWND parent = GetParent(h);
        if (!parent) parent = GetAncestor(h, GA_PARENT);
        if (parent && parent != GetDesktopWindow()) {
            wchar_t pcls[128]{};
            if (GetClassNameW(parent, pcls, 128) > 0 &&
                (wcscmp(pcls, L"WorkerW") == 0 || wcscmp(pcls, L"Progman") == 0)) {
                parentIsWallpaper = true;
            }
        }

        // 2. Query owning process basename (resolving real UWP app/game PID behind ApplicationFrameHost!)
        if (pid == 0) return parentIsWallpaper;

        std::wstring hostProc;
        if (!queryProcessBasenameLower(pid, hostProc)) {
            return parentIsWallpaper;
        }

        DWORD realPid = resolveRealForegroundPid(h, pid, hostProc);
        if (realPid != pid) {
            std::wstring realProc;
            if (queryProcessBasenameLower(realPid, realProc)) {
                outProcLower = std::move(realProc);
                outResolved = true;
            } else {
                // Hosted child is protected/unresolved (e.g. elevated UWP game): don't attribute to ApplicationFrameHost!
                outProcLower.clear();
                outResolved = false;
                return parentIsWallpaper;
            }
        } else {
            outProcLower = std::move(hostProc);
            outResolved = true;
        }

        if (parentIsWallpaper) return true;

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
            if (_wcsicmp(outProcLower.c_str(), exe) == 0) {
                return true;
            }
        }
        return false;
    }

    bool isEligibleGameForeground(HWND fg, HWND ownHwnd, std::wstring& outProcLower) {
        outProcLower.clear();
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
        bool isWp = false;
        queryFgProcessCached(fg, isWp, outProcLower);
        if (isWp || isDesktopShellProcess(outProcLower)) {
            return false;
        }
        return true;
    }

    static bool detectBorderlessFullscreen(HWND fg) {
        if (!fg) return false;

        LONG_PTR style = GetWindowLongPtrW(fg, GWL_STYLE);
        bool hasCaption    = (style & WS_CAPTION) == WS_CAPTION;
        bool hasThickFrame = (style & WS_THICKFRAME) != 0;
        bool hasMaxBox     = (style & WS_MAXIMIZEBOX) != 0;

        // Windowed apps with a visible titlebar caption are never borderless fullscreen.
        if (hasCaption) {
            return false;
        }
        // Normal maximized desktop windows (including frameless Chrome/Edge/VS Code/Electron with auto-hide taskbar!)
        // have IsZoomed() + resize/maximize chrome, whereas F11 & borderless games are either unzoomed or pure WS_POPUP!
        if (IsZoomed(fg) && (hasThickFrame || hasMaxBox)) {
            return false;
        }

        RECT wr{};
        // Use DWM extended frame bounds so invisible Win10/11 ~7-8px drop-shadow overhang doesn't spoof fullscreen!
        if (FAILED(DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &wr, sizeof(wr)))) {
            if (!GetWindowRect(fg, &wr)) return false;
        }
        HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(mon, &mi)) return false;

        int mw = mi.rcMonitor.right - mi.rcMonitor.left;
        int mh = mi.rcMonitor.bottom - mi.rcMonitor.top;
        bool coversMonitor = (wr.left <= mi.rcMonitor.left + 1) &&
                             (wr.top <= mi.rcMonitor.top + 1) &&
                             (wr.right >= mi.rcMonitor.right - 1) &&
                             (wr.bottom >= mi.rcMonitor.bottom - 1) &&
                             (wr.right - wr.left >= mw - 2) &&
                             (wr.bottom - wr.top >= mh - 2);

        return coversMonitor;
    }
};

} // namespace shu
