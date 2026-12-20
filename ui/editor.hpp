#pragma once
#include "inspector.hpp"
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <cairo/cairo-xlib.h>
#include <chrono>
#include <thread>

namespace dub {
// The host creates the surrounding plug-in window. X11 and Cairo live only on
// the main thread. Hosts without timer support receive coalesced main callbacks.
class Editor {
    using Clock = std::chrono::steady_clock;
    Inspector view;
    Display *display = nullptr;
    Window window = 0;
    cairo_surface_t *surface = nullptr, *canvas = nullptr;
    const clap_host_t *host;
    const clap_host_timer_support_t *timers = nullptr;
    clap_id timer = CLAP_INVALID_ID;
    std::jthread fallback;
    std::atomic<bool> waiting{false};
    bool showing = false, dirty = true;
    int drag = -1;
    Clock::time_point last{};

  public:
    explicit Editor(const clap_host_t *h) : host(h) {}
    ~Editor() {
        if (fallback.joinable()) {
            fallback.request_stop();
            fallback.join();
        }
        if (timers && timer != CLAP_INVALID_ID)
            timers->unregister_timer(host, timer);
        if (canvas)
            cairo_surface_destroy(canvas);
        if (surface)
            cairo_surface_destroy(surface);
        if (display) {
            if (window)
                XDestroyWindow(display, window);
            XCloseDisplay(display);
        }
    }
    bool attach(Window parent) {
        if (display || !parent)
            return false;
        display = XOpenDisplay(nullptr);
        if (!display)
            return false;
        XWindowAttributes a{};
        if (!XGetWindowAttributes(display, parent, &a))
            return false;
        window = XCreateSimpleWindow(display, parent, 0, 0, width, height, 0, 0, 0);
        XSelectInput(display, window,
                     ExposureMask | ButtonPressMask | ButtonReleaseMask | Button1MotionMask |
                         StructureNotifyMask);
        Atom atom = XInternAtom(display, "_XEMBED_INFO", False);
        unsigned long info[2] = {0, 1};
        XChangeProperty(display, window, atom, atom, 32, PropModeReplace, (unsigned char *)info, 2);
        surface = cairo_xlib_surface_create(display, window, a.visual, width, height);
        canvas = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
        timers = static_cast<const clap_host_timer_support_t *>(
            host->get_extension(host, CLAP_EXT_TIMER_SUPPORT));
        if (!timers || !timers->register_timer(host, 33, &timer)) {
            timer = CLAP_INVALID_ID;
            fallback = std::jthread([this](std::stop_token stop) {
                while (!stop.stop_requested()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(33));
                    if (!stop.stop_requested() && !waiting.exchange(true))
                        host->request_callback(host);
                }
            });
        }
        return true;
    }
    bool show(bool enable, Traces &q) {
        if (!window)
            return false;
        showing = enable;
        dirty = true;
        if (enable)
            XMapRaised(display, window);
        else
            XUnmapWindow(display, window);
        XFlush(display);
        q.visible.store(enable);
        return true;
    }
    template <class Send, class Reset>
    void tick(Traces &queue, Controls parameters, Send send, Reset reset) {
        waiting.store(false);
        if (!showing || !window)
            return;
        while (XPending(display)) {
            XEvent e{};
            XNextEvent(display, &e);
            if (e.type == DestroyNotify) {
                window = 0;
                queue.visible = false;
                return;
            }
            if (e.type == Expose)
                dirty = true;
            if (e.type == ButtonPress && e.xbutton.button == 1) {
                int x = e.xbutton.x, y = e.xbutton.y;
                drag = view.faderAt(x, y);
                if (view.resetAt(x, y))
                    reset();
                else if (drag < 0)
                    view.click(x, y);
                dirty = true;
            }
            if (drag >= 0 &&
                (e.type == ButtonPress || e.type == MotionNotify || e.type == ButtonRelease)) {
                int x = e.type == MotionNotify ? e.xmotion.x : e.xbutton.x;
                send(drag, faders[drag].value(x));
                dirty = true;
                if (e.type == ButtonRelease)
                    drag = -1;
            }
        }
        Trace f;
        auto now = Clock::now();
        for (int i = 0; i < 64 && queue.pop(f); i++) {
            last = now;
            view.push(f);
            if (!view.paused())
                dirty = true;
        }
        bool fresh = (now - last) < std::chrono::milliseconds(350);
        if (fresh != wasFresh || parameters != prior)
            dirty = true;
        wasFresh = fresh;
        prior = parameters;
        if (!dirty)
            return;
        dirty = false;
        auto g = cairo_create(canvas);
        view.paint(g, parameters, fresh);
        cairo_destroy(g);
        g = cairo_create(surface);
        cairo_set_source_surface(g, canvas, 0, 0);
        cairo_paint(g);
        cairo_destroy(g);
        cairo_surface_flush(surface);
        XFlush(display);
    }

  private:
    bool wasFresh = false;
    Controls prior{};
};
} // namespace dub
