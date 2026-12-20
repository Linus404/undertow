#pragma once
#include "inspector.hpp"
#include <chrono>
#include <commctrl.h>
#include <windowsx.h>

namespace dub {
// Win32 child of the host's CLAP window. Windows dispatches input and
// painting on the UI thread. The audio thread only writes the trace queue.
class Editor {
    using Clock = std::chrono::steady_clock;
    Inspector view;
    const clap_host_t *host;
    HWND window = nullptr;
    ULONG_PTR token = 0;
    std::unique_ptr<Gdiplus::Bitmap> canvas;
    Clock::time_point last{};
    Controls prior{};
    bool showing = false, dirty = true, fresh = false, pendingReset = false;
    int drag = -1;
    Controls changes{};

    void move(int x) {
        if (drag < 0)
            return;
        changes[drag] = faders[drag].value(x);
        dirty = true;
        host->request_callback(host);
    }
    static LRESULT CALLBACK dispatch(HWND w, UINT msg, WPARAM key, LPARAM pos, UINT_PTR id,
                                     DWORD_PTR data) {
        auto &e = *reinterpret_cast<Editor *>(data);
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(w, &ps);
            if (dc && e.canvas) {
                Gdiplus::Graphics g(dc);
                g.DrawImage(e.canvas.get(), 0, 0, width, height);
            }
            EndPaint(w, &ps);
            return 0;
        }
        case WM_TIMER:
            if (key == 1 && e.showing)
                e.host->request_callback(e.host);
            return 0;
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(pos), y = GET_Y_LPARAM(pos);
            e.drag = e.view.faderAt(x, y);
            if (e.drag >= 0) {
                SetCapture(w);
                e.move(x);
            } else {
                if (e.view.resetAt(x, y))
                    e.pendingReset = true;
                else
                    e.view.click(x, y);
                e.dirty = true;
                e.host->request_callback(e.host);
            }
            return 0;
        }
        case WM_MOUSEMOVE:
            if (key & MK_LBUTTON)
                e.move(GET_X_LPARAM(pos));
            return 0;
        case WM_LBUTTONUP:
            e.move(GET_X_LPARAM(pos));
            if (GetCapture() == w)
                ReleaseCapture();
            e.drag = -1;
            return 0;
        case WM_CAPTURECHANGED:
            e.drag = -1;
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(w, dispatch, id);
            e.window = nullptr;
            break;
        }
        return DefSubclassProc(w, msg, key, pos);
    }

  public:
    explicit Editor(const clap_host_t *h) : host(h) { changes.fill(-1); }
    ~Editor() {
        if (window) {
            KillTimer(window, 1);
            RemoveWindowSubclass(window, dispatch, 1);
            DestroyWindow(window);
        }
        canvas.reset();
        if (token)
            Gdiplus::GdiplusShutdown(token);
    }
    bool attach(HWND parent) {
        if (window || token || !IsWindow(parent))
            return false;
        Gdiplus::GdiplusStartupInput startup;
        if (Gdiplus::GdiplusStartup(&token, &startup, nullptr) != Gdiplus::Ok)
            return false;
        canvas.reset(new Gdiplus::Bitmap(width, height, PixelFormat32bppPARGB));
        if (!canvas || canvas->GetLastStatus() != Gdiplus::Ok)
            return false;
        window =
            CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS | SS_NOTIFY, 0, 0, width,
                            height, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
        return window && SetWindowSubclass(window, dispatch, 1, reinterpret_cast<DWORD_PTR>(this));
    }
    bool show(bool enable, Traces &q) {
        if (!window)
            return false;
        if (enable && !SetTimer(window, 1, 33, nullptr))
            return false;
        if (!enable)
            KillTimer(window, 1);
        showing = enable;
        dirty = true;
        q.visible.store(enable);
        ShowWindow(window, enable ? SW_SHOWNOACTIVATE : SW_HIDE);
        if (enable)
            host->request_callback(host);
        return true;
    }
    template <class Send, class Reset>
    void tick(Traces &q, Controls controls, Send send, Reset reset) {
        if (!window || !showing)
            return;
        if (pendingReset) {
            pendingReset = false;
            reset();
        }
        for (unsigned i = 0; i < changes.size(); i++) {
            if (changes[i] < 0)
                continue;
            controls[i] = changes[i];
            changes[i] = -1;
            send(i, controls[i]);
        }
        Trace f;
        auto now = Clock::now();
        for (int i = 0; i < 64 && q.pop(f); i++) {
            last = now;
            view.push(f);
            if (!view.paused())
                dirty = true;
        }
        bool live = now - last < std::chrono::milliseconds(350);
        if (!dirty && live == fresh && controls == prior)
            return;
        prior = controls;
        fresh = live;
        dirty = false;
        {
            Gdiplus::Graphics g(canvas.get());
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            view.paint(&g, controls, live);
        }
        InvalidateRect(window, nullptr, FALSE);
    }
};
} // namespace dub
