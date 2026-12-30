// What is really behind the dock: the windows under it, each captured live
// with Windows Graphics Capture (only the few that overlap the dock's band),
// so the glass shows a white page as a white page, not the wallpaper. The
// dock itself is never in it, so the glass cannot see itself, and it still
// appears in screenshots and screen sharing. Content stays on the GPU;
// nothing is read back or stored.
#pragma once

#include "gpu.h"
#include "log.h"

#include <dwmapi.h>
#include <roapi.h>

#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.System.h>

#include <atomic>
#include <deque>
#include <mutex>

#include <functional>
#include <memory>
#include <new>
#include <thread>
#include <unordered_set>
#include <vector>

namespace ydesk {

// How long Explorer (the shell) has been running, in ms.
inline ULONGLONG ShellAgeMs() {
    static thread_local DWORD known = 0;
    static thread_local ULONGLONG born = 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetShellWindow(), &pid);
    if (!pid) return 0;
    if (pid != known) {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        FILETIME created{}, exited{}, kernel{}, user{};
        bool ok = process && GetProcessTimes(process, &created, &exited, &kernel, &user);
        if (process) CloseHandle(process);
        if (!ok) return ~0ull;
        known = pid;
        born = (static_cast<ULONGLONG>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    }
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    ULONGLONG at = (static_cast<ULONGLONG>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    return at > born ? (at - born) / 10000 : 0;
}

class BehindWindows {
public:
    explicit BehindWindows(Gpu const& gpu, bool skipQuickSettings = false, bool startOnWorker = false)
        : m_gpu(gpu), m_skipQuickSettings(skipQuickSettings) {
        if (startOnWorker) {
            auto queue = winrt::Windows::System::DispatcherQueue::GetForCurrentThread();
            m_async = std::make_shared<AsyncOwner>(this, queue);
        }
    }
    ~BehindWindows() {
        if (m_async) m_async->target = nullptr;
        for (auto& c : m_captures) Close(*c);
    }

    // A window moved, appeared, left or repainted.
    std::function<void()> onChange;
    // Optional: whether a repaint of a window with these screen bounds can be
    // seen in the owner's glass right now. Frames are still copied (the
    // picture stays current for when more glass shows), but a repaint that
    // only touches glass nobody can see does not ask for a redraw.
    std::function<bool(RECT const&)> relevant;

    // Keep sessions warm across a full-screen switch, but stop copying frames
    // that no visible surface can use. All calls and frame callbacks run on
    // the owning UI thread; closing WGC sessions here could block that thread.
    void SetSuspended(bool suspended) {
        if (suspended != m_suspended && m_async) {
            m_parkDue = suspended ? GetTickCount64() + 3000 : 0;
            if (!suspended) {
                for (auto& c : m_captures) {
                    if (c->attempted || !c->bitmap) continue;
                    DWORD pid = 0;
                    GetWindowThreadProcessId(c->hwnd, &pid);
                    if (!pid || pid != c->pid) {
                        c->bitmap = nullptr;
                        c->texture = nullptr;
                        c->pid = pid;
                    }
                }
            }
        }
        m_suspended = suspended;
        if (!suspended) m_clearPending = false;
    }

    // The hidden Dock doesn't call Update. Stop draining full-size frame
    // pools after a sustained switch, keeping only the last visible pictures
    // until Update starts new sessions on the worker.
    void ParkIfSuspended(ULONGLONG now = GetTickCount64()) {
        if (!m_parkDue || now < m_parkDue || m_updating || !m_suspended) return;
        m_parkDue = 0;
        for (auto& c : m_captures) {
            Close(*c);
            c->id = ++m_nextId;
            c->attempted = c->failed = false;
        }
        std::erase_if(m_captures, [&](auto const& c) {
            return std::find(m_order.begin(), m_order.end(), c.get()) == m_order.end();
        });
    }

    // Finds the windows under `band` (screen px) that are below `above` in
    // z-order, and keeps exactly those captured. `above` null: from the top
    // (a panel in a band above every desktop window, e.g. Windows' Quick
    // Settings, whose own window the window list does not show).
    bool Update(HWND above, RECT band, size_t startBudget = kMaxWindows, bool requireAnchor = false) {
        // Never inside itself: starting or closing a capture can wait, and the
        // thread handles messages meanwhile; a second pass would then change
        // the captures under the first.
        if (m_updating || m_suspended) return false;
        m_updating = true;
        struct Done {
            BehindWindows& owner;
            ~Done() {
                owner.m_updating = false;
                if (owner.m_clearPending) owner.Clear();
            }
        } done{*this};
        Busy busy(L"behind windows: finding windows");
        // A snapshot of the z-order, front to back: walking it live with
        // GetWindow can go round forever while windows reorder.
        std::vector<HWND> stack;
        EnumWindows(&BehindWindows::Collect, reinterpret_cast<LPARAM>(&stack));
        auto below = above ? std::find(stack.begin(), stack.end(), above) : stack.begin();
        if (requireAnchor && (!above || below == stack.end())) {
            // EnumWindows can omit an ApplicationFrameWindow for a packaged
            // input surface. Keep its actual stack position as the anchor.
                // Should that walk fail, the panel still lies above every window listed here: never the bare wallpaper under it.
                std::vector<HWND> under;
                if (SnapshotBelow(above, under)) stack = std::move(under);
                else if (!above || !IsWindow(above)) return false;
                below = stack.begin();
        } else if (above && below != stack.end()) ++below;
        else if (above && m_skipQuickSettings) below = stack.begin();
        std::vector<std::pair<HWND, RECT>> found;  // front to back
        for (; below != stack.end() && found.size() < kMaxWindows; ++below) {
            HWND h = *below;
            RECT r{}, overlap{};
            if (!IsWindowVisible(h) || IsIconic(h) || !GetWindowRect(h, &r) || !IntersectRect(&overlap, &r, &band)) continue;
            // Only windows touching the band need a compositor query and class lookup.
            if (!Counts(h, m_skipQuickSettings)) continue;
            DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r));  // without the invisible resize borders
            if (!IntersectRect(&overlap, &r, &band)) continue;
            found.push_back({h, r});
            // A plain window across the whole band hides everything below it.
            bool layered = (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
            if (!layered && r.left <= band.left && r.right >= band.right && r.top <= band.top && r.bottom >= band.bottom) break;
        }
        auto now = std::chrono::steady_clock::now();
        std::vector<Capture*> order;
        bool changed = false;
        for (auto const& [h, r] : found) {
            auto it = std::find_if(m_captures.begin(), m_captures.end(), [&](auto const& c) { return c->hwnd == h; });
            if (it == m_captures.end()) {
                m_captures.push_back(Reserve(h, r));
                it = std::prev(m_captures.end());
                changed = true;
            }
            Capture& c = **it;
            if (!EqualRect(&c.bounds, &r)) changed = true;
            c.bounds = r;
            c.lastSeen = now;
            order.push_back(&c);
        }
        if (order != m_order) changed = true;
        m_order = std::move(order);
        RetireUnused(now);
        // While Explorer starts, Windows can keep the first window capture waiting for 8 s, and the Dock with it (2026-11-30): the
        // glass shows the wallpaper until then.
        if (startBudget && ShellAgeMs() < 18000) startBudget = 0;
        for (auto* capture : m_order) {
            if (!startBudget) break;
            if (capture->attempted) continue;
            Start(*capture);
            --startBudget;
        }
        if (changed && onChange) onChange();
        return true;
    }

    // For diagnostics: windows under the band now, and how many of them have a picture yet.
    size_t Count() const { return m_order.size(); }
    // How many of them overlap rea (screen px) by at least minArea square px (the band reaches a little past it).
    size_t Overlapping(RECT const& area, long long minArea = 1) const {
        return static_cast<size_t>(std::count_if(m_order.begin(), m_order.end(), [&](Capture const* c) {
            RECT o{};
            return IntersectRect(&o, &c->bounds, &area) && 1LL * (o.right - o.left) * (o.bottom - o.top) >= minArea;
        }));
    }
    size_t Ready() const { return static_cast<size_t>(std::count_if(m_order.begin(), m_order.end(), [](Capture const* c) { return c->bitmap != nullptr; })); }
    bool HasUnstarted() const {
        return std::any_of(m_order.begin(), m_order.end(), [](auto const* c) { return !c->attempted; });
    }
    // Nothing is behind any more (the panel closed): every capture stopped now.
    void Clear() {
        // Starting a synchronous capture can pump WM_TIMER. Do not invalidate
        // the current capture or order while Update still holds references.
        if (m_updating) { m_clearPending = true; return; }
        m_clearPending = false;
        auto retired = std::move(m_captures);
        m_order.clear();
        for (auto& c : retired) Close(*c);
    }

    // Draws them back to front; `originX/Y` (screen px) lands on the target's (0,0).
    void Draw(ID2D1DeviceContext* dc, float originX, float originY) const {
        for (auto it = m_order.rbegin(); it != m_order.rend(); ++it) {
            Capture const& c = **it;
            D2D1_RECT_F dest{c.bounds.left - originX, c.bounds.top - originY, c.bounds.right - originX, c.bounds.bottom - originY};
            if (c.bitmap) {
                dc->DrawBitmap(c.bitmap.get(), dest, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR,
                               D2D1::RectF(0, 0, static_cast<float>(c.width), static_cast<float>(c.height)));
            } else if (c.failed || m_skipQuickSettings) {
                // Notification glass keeps a window's footprint filled until the first frame arrives.
                winrt::com_ptr<ID2D1SolidColorBrush> pane;
                dc->CreateSolidColorBrush(D2D1::ColorF(0.94f, 0.95f, 0.96f, 1.0f), pane.put());
                dc->FillRectangle(dest, pane.get());
            }
        }
    }

private:
    friend struct BehindWindowsLifecycleTest;
    static constexpr size_t kMaxWindows = 6;

    using CaptureDevice = winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;

    struct StartJob;

    struct Capture {
        HWND hwnd = nullptr;
        DWORD pid = 0;
        uint64_t id = 0;
        RECT bounds{};
        std::chrono::steady_clock::time_point lastSeen{};
        winrt::Windows::Graphics::Capture::GraphicsCaptureItem item{nullptr};
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool pool{nullptr};
        winrt::Windows::Graphics::Capture::GraphicsCaptureSession session{nullptr};
        winrt::event_token token{};
        winrt::com_ptr<ID3D11Texture2D> texture;
        winrt::com_ptr<ID2D1Bitmap1> bitmap;
        int width = 0, height = 0;
        winrt::Windows::Graphics::SizeInt32 poolSize{};
        bool failed = false;
        bool attempted = false;
        bool freeThreaded = false;
        std::shared_ptr<StartJob> job;
    };

    struct StartJob {
        StartJob(Capture const& c, CaptureDevice const& captureDevice)
            : id(c.id), hwnd(c.hwnd), bounds(c.bounds), device(captureDevice) {}
        uint64_t id;
        HWND hwnd;
        RECT bounds;
        winrt::agile_ref<CaptureDevice> device;
        std::atomic_bool canceled{false};
        std::atomic_bool adopted{false};
        std::atomic_bool frameQueued{false};
    };

    // Keep a short warm set for moving windows, but never hold an arbitrary
    // number of full-size textures when many windows cross the band at once.
    void RetireUnused(std::chrono::steady_clock::time_point now) {
        for (;;) {
            auto oldest = m_captures.end();
            for (auto it = m_captures.begin(); it != m_captures.end(); ++it) {
                if (std::find(m_order.begin(), m_order.end(), it->get()) != m_order.end()) continue;
                if (oldest == m_captures.end() || (*it)->lastSeen < (*oldest)->lastSeen) oldest = it;
            }
            if (oldest == m_captures.end() ||
                (m_captures.size() <= m_order.size() + kMaxWindows && now - (*oldest)->lastSeen <= std::chrono::seconds(3))) break;
            Busy closing(L"behind windows: closing a window capture");
            auto retired = std::move(*oldest);
            m_captures.erase(oldest);
            Close(*retired);
        }
    }

    struct AsyncOwner {
        AsyncOwner(BehindWindows* target, winrt::Windows::System::DispatcherQueue const& queue)
            : target(target), queue(queue) {}
        BehindWindows* target;  // Read and cleared only on the owning dispatcher.
        winrt::Windows::System::DispatcherQueue queue;
        std::mutex mutex;
        std::deque<std::shared_ptr<StartJob>> jobs;
        bool running = false;   // One startup worker at a time for this surface.
    };

    // Ordinary visible windows; not the desktop, the (hidden) taskbar, our own
    // windows, click-through overlays, or windows on other virtual desktops.
    static bool Counts(HWND h, bool skipQuickSettings) {
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return false;
        if (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId()) return false;
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        if (skipQuickSettings && wcscmp(cls, L"ControlCenterWindow") == 0) return false;
        return wcscmp(cls, L"Progman") != 0 && wcscmp(cls, L"WorkerW") != 0 && wcscmp(cls, L"Shell_TrayWnd") != 0 &&
               wcscmp(cls, L"Shell_SecondaryTrayWnd") != 0;
    }

    std::unique_ptr<Capture> Reserve(HWND h, RECT r) {
        auto c = std::make_unique<Capture>();
        c->hwnd = h;
        if (m_async) GetWindowThreadProcessId(h, &c->pid);
        c->id = ++m_nextId;
        c->bounds = r;
        return c;
    }

    bool QueueStart(Capture& capture) {
        auto job = std::make_shared<StartJob>(capture, m_gpu.Device());
        auto owner = m_async;
        std::lock_guard lock(owner->mutex);
        std::erase_if(owner->jobs, [](auto const& queued) { return queued->canceled.load(); });
        if (owner->jobs.size() >= 2 * kMaxWindows) return false;
        owner->jobs.push_back(job);
        if (!owner->running) {
            auto work = std::make_unique<std::shared_ptr<AsyncOwner>>(owner);
            if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* context) {
                    std::unique_ptr<std::shared_ptr<AsyncOwner>> worker(static_cast<std::shared_ptr<AsyncOwner>*>(context));
                    RunStarts(*worker);
                }, work.get(), nullptr)) {
                owner->jobs.pop_back();
                return false;
            }
            work.release();
            owner->running = true;
        }
        capture.job = std::move(job);
        return true;
    }

    static void RunStarts(std::shared_ptr<AsyncOwner> const& owner) {
        for (;;) {
            std::shared_ptr<StartJob> job;
            {
                std::lock_guard lock(owner->mutex);
                if (owner->jobs.empty()) {
                    owner->running = false;
                    return;
                }
                job = std::move(owner->jobs.front());
                owner->jobs.pop_front();
            }
            if (job->canceled.load()) continue;
            try {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
                struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
                RunStart(owner, job);
            } catch (...) {
                // A failed interop call is reported on the owning UI; a closed
                // dispatcher or stale request simply has nothing left to draw.
                try {
                    owner->queue.TryEnqueue([weak = std::weak_ptr(owner), job] {
                        if (auto state = weak.lock(); state && state->target) state->target->FinishStart(job, nullptr);
                    });
                } catch (...) {}
            }
        }
    }

    static void RunStart(std::shared_ptr<AsyncOwner> const& owner, std::shared_ptr<StartJob> const& job) {
        std::shared_ptr<Capture> opened(new Capture, [](Capture* c) {
            Close(*c);
            delete c;
        });
        opened->hwnd = job->hwnd;
        opened->bounds = job->bounds;
        auto weak = std::weak_ptr(owner);
        Open(*opened, job->device.get(), true, [weak, job](auto const&, auto const&) {
            if (job->canceled.load() || !job->adopted.load() || job->frameQueued.exchange(true)) return;
            try {
                if (auto owner = weak.lock(); owner && owner->queue.TryEnqueue([weak, job] {
                        job->frameQueued.store(false);
                        if (auto state = weak.lock(); state && state->target) state->target->DrainFrame(job);
                    })) return;
            } catch (...) {}
            job->frameQueued.store(false);
        });
        if (!job->canceled.load()) {
            owner->queue.TryEnqueue([weak, job, opened] {
                if (auto state = weak.lock(); state && state->target) state->target->FinishStart(job, opened.get());
            });
        }
    }

    Capture* FindJob(StartJob const& job) const {
        if (job.canceled.load()) return nullptr;
        auto it = std::find_if(m_captures.begin(), m_captures.end(), [&](auto const& c) { return c->id == job.id; });
        return it == m_captures.end() ? nullptr : it->get();
    }

    void FinishStart(std::shared_ptr<StartJob> const& job, Capture* opened) {
        auto* capture = FindJob(*job);
        if (!capture) return;
        if (!opened || opened->failed) {
            capture->bitmap = nullptr;
            capture->texture = nullptr;
            capture->failed = true;
            if (onChange) onChange();
            return;
        }
        capture->item = std::move(opened->item);
        capture->pool = std::move(opened->pool);
        capture->session = std::move(opened->session);
        capture->token = opened->token;
        capture->poolSize = opened->poolSize;
        capture->freeThreaded = true;
        job->adopted.store(true);
        DrainFrame(job);
    }

    void DrainFrame(std::shared_ptr<StartJob> const& job) {
        auto* capture = FindJob(*job);
        if (!capture || !capture->pool) return;
        try { OnFrame(*capture, capture->pool); }
        catch (winrt::hresult_error const&) {}
    }

    void Start(Capture& capture) {
        capture.attempted = true;
        if (m_async) {
            if (!m_async->queue) {
                capture.failed = true;  // Never fall back to a broker call on this UI.
            } else if (!QueueStart(capture)) {
                capture.attempted = false;  // Try again if the window remains under the band.
            }
            return;
        }
        Open(capture, m_gpu.Device(), false, [this, id = capture.id](auto const& pool, auto const&) {
            auto it = std::find_if(m_captures.begin(), m_captures.end(), [&](auto const& x) { return x->id == id; });
            try {
                if (it != m_captures.end()) OnFrame(**it, pool);
                else if (auto stale = pool.TryGetNextFrame()) stale.Close();
            } catch (winrt::hresult_error const&) {}  // resized or closed while delivering the frame
        });
    }

    template <typename Handler>
    static void Open(Capture& capture, CaptureDevice const& device, bool freeThreaded, Handler const& handler) {
        Busy busy(L"behind windows: starting a window capture");
        struct SlowOpen {
            bool worker;
            ULONGLONG began = GetTickCount64();
            ~SlowOpen() {
                if (ULONGLONG took = GetTickCount64() - began; took >= 200)
                    Log(L"behind: starting a window capture took %llu ms (%ls)", took, worker ? L"worker" : L"UI thread");
            }
        } slowOpen{freeThreaded};
        auto* c = &capture;
        c->freeThreaded = freeThreaded;
        HWND h = c->hwnd;
        RECT r = c->bounds;
        ULONGLONG slowSteps[4]{};  // (diagnostics for a slow start, logged below)
        try {
            auto factory = winrt::get_activation_factory<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>();
            winrt::com_ptr<interop::IGraphicsCaptureItemInterop> itemInterop;
            winrt::check_hresult(winrt::get_unknown(factory)->QueryInterface(interop::IID_IGraphicsCaptureItemInterop, itemInterop.put_void()));
            ULONGLONG t0 = GetTickCount64();
            winrt::check_hresult(itemInterop->CreateForWindow(h, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(),
                                                              winrt::put_abi(c->item)));
            ULONGLONG t1 = GetTickCount64();
            c->poolSize = c->item.Size();
            ULONGLONG t2 = GetTickCount64();
            using FramePool = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool;
            constexpr auto format = winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized;
            c->pool = freeThreaded ? FramePool::CreateFreeThreaded(device, format, 2, c->poolSize)
                                   : FramePool::Create(device, format, 2, c->poolSize);
            ULONGLONG t3 = GetTickCount64();
            c->session = c->pool.CreateCaptureSession(c->item);
            ULONGLONG t4 = GetTickCount64();
            slowSteps[0] = t1 - t0; slowSteps[1] = t2 - t1; slowSteps[2] = t3 - t2; slowSteps[3] = t4 - t3;
            try { c->session.IsBorderRequired(false); } catch (...) {}
            try { c->session.IsCursorCaptureEnabled(false); } catch (...) {}
            try { c->session.MinUpdateInterval(std::chrono::milliseconds(16)); } catch (...) {}
            c->token = c->pool.FrameArrived(handler);
            ULONGLONG t5 = GetTickCount64();
            c->session.StartCapture();
            ULONGLONG t6 = GetTickCount64();
            if (t6 - t0 >= 200) {
                wchar_t cls[64]{};
                GetClassNameW(h, cls, 64);
                Log(L"behind: capture start steps (ms) item=%llu size=%llu pool=%llu session=%llu settings=%llu start=%llu for %ls", slowSteps[0],
                    slowSteps[1], slowSteps[2], slowSteps[3], t5 - t0 - slowSteps[0] - slowSteps[1] - slowSteps[2] - slowSteps[3], t6 - t5, cls);
            }
            Trace(L"behind: capturing %ls [%d,%d %dx%d]", h, r);
        } catch (winrt::hresult_error const& e) {
            Close(*c);
            c->failed = true;
            Trace(L"behind: cannot capture %ls [%d,%d %dx%d]", h, r);
        }
    }

    // YDESK_TRACE=1: which windows the glass captures, for testing.
    static void Trace(wchar_t const* format, HWND h, RECT r) {
#ifdef YDESK_IN_WINDHAWK
        static bool const on = true;  // (the Windhawk mod: its own small log, control-center.log)
#else
        static bool const on = GetEnvironmentVariableW(L"YDESK_TRACE", nullptr, 0) > 0;
#endif
        if (!on) return;
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        Log(format, cls, r.left, r.top, r.right - r.left, r.bottom - r.top);
    }

    static BOOL CALLBACK Collect(HWND h, LPARAM stack) {
        reinterpret_cast<std::vector<HWND>*>(stack)->push_back(h);
        return TRUE;
    }

    static bool SnapshotBelow(HWND anchor, std::vector<HWND>& stack) {
        stack.clear();
        if (!IsWindow(anchor)) return false;
        // (Only against a walk without end. 512 was too few: with many apps open Windows has some 800 top-level windows, and every
        // panel showed the bare wallpaper; user, 2026-11-30.)
        constexpr size_t windowLimit = 16384;
        std::unordered_set<HWND> seen;
        for (auto next = GetWindow(anchor, GW_HWNDNEXT); next; next = GetWindow(next, GW_HWNDNEXT)) {
            if (next == anchor || stack.size() == windowLimit || !IsWindow(next) ||
                !seen.insert(next).second) return false;
            stack.push_back(next);
        }
        return !stack.empty() && IsWindow(anchor);
    }

    // Closing a window capture can wait on the compositor for a long time (the
    // log shows 0.6 to 3 s inside one Dock message, the whole UI thread, and
    // with it every hook and animation, stopped meanwhile). The handler is
    // detached here, on the UI thread, so no more frames reach us; the slow
    // Close itself runs on the Windows worker pool. Each task owns only the
    // retired session, never the capture owner or any UI-thread state.
    struct RetiredSession {
        winrt::Windows::Graphics::Capture::GraphicsCaptureSession session;
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool pool;
        bool freeThreaded;
        winrt::event_token token;

        void Finish() noexcept {
            ULONGLONG began = GetTickCount64();
            try { if (pool && freeThreaded) pool.FrameArrived(token); } catch (...) {}
            try { if (session) session.Close(); } catch (...) {}
            try { if (pool) pool.Close(); } catch (...) {}
            if (auto took = GetTickCount64() - began; took >= 200)
                Log(L"behind: closing a window capture took %llu ms", took);
        }

        static void CALLBACK Run(PTP_CALLBACK_INSTANCE, void* context) noexcept {
            std::unique_ptr<RetiredSession> task(static_cast<RetiredSession*>(context));
            HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
            task->Finish();
            task.reset();
            if (SUCCEEDED(hr)) RoUninitialize();
        }
    };

    static void Close(Capture& c) {
        if (c.job) {
            c.job->canceled.store(true);
            c.job.reset();
        }
        try {
            if (c.pool && !c.freeThreaded) c.pool.FrameArrived(c.token);
        } catch (winrt::hresult_error const&) {}
        if (c.pool || c.session) {
            RetiredSession task{std::move(c.session), std::move(c.pool), c.freeThreaded, c.token};
            auto* queued = new (std::nothrow) RetiredSession(std::move(task));
            if (!queued) task.Finish();
            else if (!TrySubmitThreadpoolCallback(&RetiredSession::Run, queued, nullptr)) {
                queued->Finish();
                delete queued;
            }
        }
        c.session = nullptr;
        c.pool = nullptr;
        c.item = nullptr;
    }

    void OnFrame(Capture& c, winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool const& pool) {
        Busy busy(L"behind windows: copying a frame");
        PerfScope perf(L"behind-window frame");
        auto frame = pool.TryGetNextFrame();
        if (!frame) return;
        // Drain the pool even while hidden. A recently occluded window stays
        // cached for three seconds, but its frames must not redraw the glass.
        if (m_suspended || std::find(m_order.begin(), m_order.end(), &c) == m_order.end()) return;
        auto size = frame.ContentSize();
        if (size.Width <= 0 || size.Height <= 0) return;
        winrt::com_ptr<interop::IDirect3DDxgiInterfaceAccess> access;
        if (FAILED(winrt::get_unknown(frame.Surface())->QueryInterface(interop::IID_IDirect3DDxgiInterfaceAccess, access.put_void()))) return;
        winrt::com_ptr<ID3D11Texture2D> source;
        if (FAILED(access->GetInterface(__uuidof(ID3D11Texture2D), source.put_void()))) return;
        D3D11_TEXTURE2D_DESC sourceDesc{};
        source->GetDesc(&sourceDesc);
        int w = std::min<int>(size.Width, sourceDesc.Width), h = std::min<int>(size.Height, sourceDesc.Height);
        if (!c.texture || !c.bitmap || w != c.width || h != c.height) {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = static_cast<UINT>(w);
            desc.Height = static_cast<UINT>(h);
            desc.MipLevels = desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            c.texture = nullptr;
            c.bitmap = nullptr;
            if (FAILED(m_gpu.D3D()->CreateTexture2D(&desc, nullptr, c.texture.put()))) return;
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            if (FAILED(m_gpu.Dc()->CreateBitmapFromDxgiSurface(c.texture.as<IDXGISurface>().get(), &props, c.bitmap.put()))) return;
            c.width = w;
            c.height = h;
            Trace(L"behind: first frame from %ls [%d,%d %dx%d]", c.hwnd, RECT{0, 0, w, h});
        }
        D3D11_BOX box{0, 0, 0, static_cast<UINT>(w), static_cast<UINT>(h), 1};
        m_gpu.Context()->CopySubresourceRegion(c.texture.get(), 0, 0, 0, 0, source.get(), 0, &box);
        // Return the old buffer before resizing the pool or calling listeners
        // that can close this capture. A failed resize must be retried.
        source = nullptr;
        access = nullptr;
        frame.Close();
        if (size.Width != c.poolSize.Width || size.Height != c.poolSize.Height) {
            pool.Recreate(m_gpu.Device(), winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
            c.poolSize = size;
        }
        if (onChange && (!relevant || relevant(c.bounds))) onChange();
    }

    Gpu const& m_gpu;
    bool m_skipQuickSettings;
    std::shared_ptr<AsyncOwner> m_async;
    std::vector<std::unique_ptr<Capture>> m_captures;  // everything being captured
    std::vector<Capture*> m_order;                     // those under the band now, front to back
    uint64_t m_nextId = 0;
    ULONGLONG m_parkDue = 0;
    bool m_updating = false;
    bool m_clearPending = false;
    bool m_suspended = false;
};

}  // namespace ydesk
