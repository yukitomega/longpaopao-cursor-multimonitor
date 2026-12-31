#pragma once

#include "game_guard.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>

namespace shu {

// Serializes ALL potentially blocking Explorer RPCs (SHQueryUserNotificationState and
// Shell_NotifyIconW NIM_ADD / NIM_MODIFY / NIM_DELETE) onto a single dedicated worker thread
// so the GUI/render loop never stalls on taskbar animations, Explorer restarts, or shell hiccups.
// Features:
//   - RAII-owned cloned HICON (CopyIcon) inside shared_ptr<State> (no borrowed icon race on detach)
//   - Generation-tagged tray ops (no TaskbarCreated race) + ghost-icon cleanup on in-flight NIM_ADD
//   - Timestamped silence expiration (3 s TTL) so a slow shell RPC cannot hide the pet indefinitely
class ShellWorker {
public:
    ShellWorker(HWND overlayHwnd, SilenceMode mode, std::vector<std::wstring> whitelist = {})
        : state_(std::make_shared<State>(overlayHwnd, mode, std::move(whitelist))) {
        auto st = state_;
        thread_ = std::thread([st]() { loop(st); });
    }

    ShellWorker(HWND overlayHwnd, bool gameSilence)
        : ShellWorker(overlayHwnd, gameSilence ? SilenceMode::GamesOnly : SilenceMode::Off) {}

    ~ShellWorker() {
        shutdown(800);
    }

    ShellWorker(const ShellWorker&) = delete;
    ShellWorker& operator=(const ShellWorker&) = delete;

    void setSilenceConfig(SilenceMode mode, std::vector<std::wstring> whitelist) {
        {
            std::lock_guard<std::mutex> lk(state_->mtx);
            ++state_->silenceGen;
            state_->silenceMode.store(static_cast<int>(mode), std::memory_order_release);
            state_->whitelist = std::move(whitelist);
            // Immediately invalidate stale silence decision and request an immediate re-probe!
            state_->shouldSilence.store(false, std::memory_order_release);
            state_->lastProbeMs.store(0, std::memory_order_release);
            state_->probeNow = true;
        }
        state_->cv.notify_all();
    }

    bool consumeBalloonDelivered() {
        return state_->balloonDelivered.exchange(false, std::memory_order_acq_rel);
    }

    void setGameSilence(bool on) {
        std::vector<std::wstring> keep;
        {
            std::lock_guard<std::mutex> lk(state_->mtx);
            keep = state_->whitelist;
        }
        setSilenceConfig(on ? SilenceMode::GamesOnly : SilenceMode::Off, std::move(keep));
    }

    std::wstring lastSilencedProcess() const {
        std::lock_guard<std::mutex> lk(state_->mtx);
        return state_->lastSilencedProc;
    }

    bool shouldSilence() const {
        if (state_->silenceMode.load(std::memory_order_acquire) == static_cast<int>(SilenceMode::Off)) return false;
        if (!state_->shouldSilence.load(std::memory_order_acquire)) return false;
        // Expire stale silence state after 3 s if a shell RPC is blocked so the pet never stays stuck hidden
        int64_t lastMs = state_->lastProbeMs.load(std::memory_order_acquire);
        if (lastMs <= 0) return false;
        int64_t nowMs = steadyNowMs();
        return (nowMs - lastMs) <= 3000;
    }

    // Registers (or re-registers after TaskbarCreated) the tray icon exclusively on this worker.
    void registerTray(const NOTIFYICONDATAW& nid) {
        SharedIcon cloned = cloneIconShared(nid.hIcon);
        {
            std::lock_guard<std::mutex> lk(state_->mtx);
            state_->nid = nid;
            if (cloned) {
                state_->ownedIcon = std::move(cloned);
                state_->nid.hIcon = state_->ownedIcon.get();
            } else if (nid.hIcon) {
                // CopyIcon failed: keep previous worker-owned icon or safe unowned system icon (never borrow GUI handle!)
                state_->nid.hIcon = state_->ownedIcon
                    ? state_->ownedIcon.get()
                    : LoadIconW(nullptr, IDI_APPLICATION);
            }
            ++state_->trayGen;
            state_->trayRegistered = false;
            state_->trayRetryStep = 0;
            state_->nextTrayRetry = std::chrono::steady_clock::now();
            state_->trayAddPending = true;
            state_->trayModifyPending = false;
        }
        state_->cv.notify_all();
    }

    // Atomically updates tray icon and/or tooltip under one lock (keeps in-flight HICON alive via SharedIcon).
    void updateTrayVisual(HICON icon, const wchar_t* tip) {
        SharedIcon cloned = cloneIconShared(icon);
        {
            std::lock_guard<std::mutex> lk(state_->mtx);
            if (cloned) {
                state_->ownedIcon = std::move(cloned);
                state_->nid.hIcon = state_->ownedIcon.get();
            }
            if (tip) {
                copyTipLocked(state_->nid.szTip, std::size(state_->nid.szTip), tip);
            }
            ++state_->tipSeq;
            if (state_->trayRegistered) {
                state_->trayModifyPending = true;
            }
        }
        state_->cv.notify_all();
    }

    // Queues a tooltip update; coalesces to the latest text and catches up after in-flight NIM_ADD.
    void updateTrayTip(const wchar_t* tip) {
        if (!tip) return;
        {
            std::lock_guard<std::mutex> lk(state_->mtx);
            copyTipLocked(state_->nid.szTip, std::size(state_->nid.szTip), tip);
            ++state_->tipSeq;
            if (state_->trayRegistered) {
                state_->trayModifyPending = true;
            }
        }
        state_->cv.notify_all();
    }

    // Gracefully stops worker and removes tray icon within maxWaitMs; never deadlocks shutdown.
    void shutdown(int maxWaitMs = 800) {
        if (!thread_.joinable()) return;
        {
            std::lock_guard<std::mutex> lk(state_->mtx);
            state_->stop = true;
        }
        state_->cv.notify_all();

        bool finished = false;
        {
            std::unique_lock<std::mutex> lk(state_->mtx);
            finished = state_->cvDone.wait_for(
                lk, std::chrono::milliseconds(maxWaitMs),
                [&]() { return state_->exited; });
        }
        if (finished) {
            thread_.join();
        } else {
            // Explorer is wedged during exit: detach safely (worker owns shared_ptr<State> + cloned HICON)
            thread_.detach();
        }
    }

private:
    using SharedIcon = std::shared_ptr<std::remove_pointer_t<HICON>>;

    static SharedIcon cloneIconShared(HICON src) {
        if (!src) return {};
        HICON c = CopyIcon(src);
        if (!c) return {};
        return SharedIcon(c, [](HICON h) { if (h) DestroyIcon(h); });
    }

    static void copyTipLocked(wchar_t* dst, size_t cap, const wchar_t* tip) {
        if (!dst || cap == 0 || !tip) return;
        size_t i = 0;
        while (i + 1 < cap && tip[i] != L'\0') {
            dst[i] = tip[i];
            ++i;
        }
        dst[i] = L'\0';
    }

    static int64_t steadyNowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    struct State {
        HWND overlayHwnd = nullptr;
        std::atomic<int>  silenceMode{static_cast<int>(SilenceMode::GamesOnly)};
        std::atomic<bool> shouldSilence{false};
        std::atomic<int64_t> lastProbeMs{0};
        std::atomic<bool> balloonDelivered{false};

        mutable std::mutex mtx;
        std::condition_variable cv;
        std::condition_variable cvDone;

        NOTIFYICONDATAW nid{};
        SharedIcon ownedIcon;
        std::vector<std::wstring> whitelist;
        std::wstring lastSilencedProc;
        uint64_t trayGen = 0;
        uint64_t tipSeq = 0;
        uint64_t silenceGen = 0;
        bool trayRegistered = false;
        bool trayAddPending = false;
        bool trayModifyPending = false;
        bool probeNow = false;
        int  trayRetryStep = 0;
        std::chrono::steady_clock::time_point nextTrayRetry{};

        bool stop = false;
        bool exited = false;

        State(HWND hwnd, SilenceMode mode, std::vector<std::wstring> wl)
            : overlayHwnd(hwnd), silenceMode(static_cast<int>(mode)), whitelist(std::move(wl)) {}
    };

    std::shared_ptr<State> state_;
    std::thread thread_;

    static void loop(const std::shared_ptr<State>& st) {
        using Clock = std::chrono::steady_clock;
        GameGuard guard;
        auto nextProbe = Clock::now();

        for (;;) {
            NOTIFYICONDATAW nidCopy{};
            SharedIcon iconKeepAlive;
            uint64_t opGen = 0;
            uint64_t opTipSeq = 0;
            uint64_t opSilenceGen = 0;
            bool doAdd = false;
            bool doModify = false;
            bool doProbe = false;
            bool doStop = false;
            bool needDeleteOnStop = false;

            {
                std::unique_lock<std::mutex> lk(st->mtx);
                for (;;) {
                    auto now = Clock::now();
                    if (st->stop) {
                        doStop = true;
                        needDeleteOnStop = st->trayRegistered;
                        nidCopy = st->nid;
                        iconKeepAlive = st->ownedIcon;
                        st->trayRegistered = false;
                        break;
                    }
                    bool wantAdd = st->trayAddPending && now >= st->nextTrayRetry;
                    bool wantMod = st->trayModifyPending && st->trayRegistered;
                    bool silenceActive = st->silenceMode.load(std::memory_order_acquire) != static_cast<int>(SilenceMode::Off);
                    bool wantProbe = silenceActive && (st->probeNow || now >= nextProbe);
                    if (wantAdd || wantMod || wantProbe) {
                        doAdd = wantAdd;
                        doModify = !wantAdd && wantMod;
                        doProbe = wantProbe;
                        if (doProbe) st->probeNow = false;
                        opGen = st->trayGen;
                        opTipSeq = st->tipSeq;
                        opSilenceGen = st->silenceGen;
                        nidCopy = st->nid;
                        iconKeepAlive = st->ownedIcon;
                        if (doModify) st->trayModifyPending = false;
                        break;
                    }

                    auto wakeAt = now + std::chrono::milliseconds(250);
                    if (silenceActive && nextProbe < wakeAt) {
                        wakeAt = nextProbe;
                    }
                    if (st->trayAddPending && st->nextTrayRetry < wakeAt) {
                        wakeAt = st->nextTrayRetry;
                    }
                    st->cv.wait_until(lk, wakeAt);
                }
            }

            if (doStop) {
                if (needDeleteOnStop) {
                    Shell_NotifyIconW(NIM_DELETE, &nidCopy);
                }
                {
                    std::lock_guard<std::mutex> lk(st->mtx);
                    st->exited = true;
                }
                st->cvDone.notify_all();
                return;
            }

            if (doAdd) {
                BOOL ok = Shell_NotifyIconW(NIM_ADD, &nidCopy);
                if (!ok) {
                    // Duplicate uID recovery: if Explorer already holds this icon, sync in place via NIM_MODIFY!
                    ok = Shell_NotifyIconW(NIM_MODIFY, &nidCopy);
                }
                bool deleteNow = false;
                {
                    std::lock_guard<std::mutex> lk(st->mtx);
                    if (st->stop) {
                        // Clean up immediately if registration succeeded while shutdown was requested (prevents ghost icon!)
                        deleteNow = (ok != FALSE);
                    } else if (st->trayGen != opGen) {
                        // Clean up stale-generation registration before executing the newer TaskbarCreated registerTray!
                        deleteNow = (ok != FALSE);
                    } else {
                        if (ok) {
                            st->trayRegistered = true;
                            st->trayAddPending = false;
                            st->trayRetryStep = 0;
                            if ((nidCopy.uFlags & NIF_INFO) != 0) {
                                st->balloonDelivered.store(true, std::memory_order_release);
                            }
                            // Strip one-shot first-run balloon flag after initial add so NIM_MODIFY never replays it!
                            st->nid.uFlags &= ~NIF_INFO;
                            st->nid.szInfo[0] = L'\0';
                            st->nid.szInfoTitle[0] = L'\0';
                            // Catch up if icon/tooltip changed while NIM_ADD was in flight
                            if (st->tipSeq != opTipSeq) {
                                st->trayModifyPending = true;
                            }
                        } else {
                            static constexpr int kBackoffSec[] = {1, 2, 4, 8, 15};
                            int sec = kBackoffSec[std::min(st->trayRetryStep, 4)];
                            if (st->trayRetryStep < 4) ++st->trayRetryStep;
                            st->nextTrayRetry = Clock::now() + std::chrono::seconds(sec);
                        }
                    }
                }
                if (deleteNow) {
                    Shell_NotifyIconW(NIM_DELETE, &nidCopy);
                }
            } else if (doModify) {
                BOOL ok = Shell_NotifyIconW(NIM_MODIFY, &nidCopy);
                if (!ok) {
                    std::lock_guard<std::mutex> lk(st->mtx);
                    // Ignore stale failures from before a TaskbarCreated generation bump!
                    if (st->trayGen == opGen && !st->stop) {
                        st->trayRegistered = false;
                        st->trayAddPending = true;
                        st->trayRetryStep = 0;
                        st->nextTrayRetry = Clock::now() + std::chrono::milliseconds(500);
                    }
                }
            }

            if (doProbe) {
                SilenceMode curMode = SilenceMode::Off;
                std::vector<std::wstring> wlCopy;
                {
                    std::lock_guard<std::mutex> lk(st->mtx);
                    if (st->stop) continue;
                    curMode = static_cast<SilenceMode>(st->silenceMode.load(std::memory_order_acquire));
                    wlCopy = st->whitelist;
                }
                if (curMode != SilenceMode::Off) {
                    SceneState s = guard.probe(st->overlayHwnd, curMode, wlCopy);
                    std::lock_guard<std::mutex> lk(st->mtx);
                    // Discard result if silence config changed while this probe was in flight
                    if (!st->stop && st->silenceGen == opSilenceGen &&
                        st->silenceMode.load(std::memory_order_acquire) != static_cast<int>(SilenceMode::Off)) {
                        st->shouldSilence.store(s.shouldSilence, std::memory_order_release);
                        st->lastProbeMs.store(steadyNowMs(), std::memory_order_release);
                        if (s.shouldSilence) {
                            // Overwrite (including clearing on unattributable silence) so a stale process is never misattributed!
                            st->lastSilencedProc = std::move(s.fgProcess);
                        }
                    }
                } else {
                    st->shouldSilence.store(false, std::memory_order_release);
                }
                nextProbe = Clock::now() + std::chrono::milliseconds(100);
            }
        }
    }
};

} // namespace shu
