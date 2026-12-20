#pragma once
#include "../dsp/engine.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <objidl.h>
#include <windows.h>

#include <gdiplus.h>
#else
#include <cairo/cairo.h>
#endif
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace dub {
constexpr int width = 1120, height = 734;
// Shared palette and typography for the control strip and oscilloscope.
constexpr unsigned bg = 0x191b1b, card = 0x212323, rule = 0x404343, sub = 0xbcbfbc, ink = 0xf7f6ee,
                   sea = 0xffb342, amber = 0x83bde6, blue = 0xaaccff, paper = 0xe4e3db,
                   black = 0x202222;
template <class... T> std::string fmt(const char *f, T... args) {
    char b[192];
    std::snprintf(b, sizeof b, f, args...);
    return b;
}
#ifdef _WIN32
using Context = Gdiplus::Graphics;
#else
using Context = cairo_t;
#endif
struct Canvas {
    Context *g;
#ifdef _WIN32
    static Gdiplus::Color rgba(unsigned c, double a = 1) {
        return Gdiplus::Color((unsigned(a * 255 + .5) << 24) | c);
    }
    void rect(double x, double y, double w, double h, unsigned c, float alpha = 1) {
        Gdiplus::SolidBrush brush(rgba(c, alpha));
        g->FillRectangle(&brush, float(x), float(y), float(w), float(h));
    }
    void line(double x, double y, double x2, double y2, unsigned c, double thickness = 1,
              double alpha = 1) {
        Gdiplus::Pen pen(rgba(c, alpha), float(thickness));
        g->DrawLine(&pen, float(x), float(y), float(x2), float(y2));
    }
    void text(double x, double y, const std::string &s, unsigned c = ink, int size = 13,
              bool mono = false, bool bold = false, double align = 0) {
        if (s.empty())
            return;
        wchar_t buf[512];
        int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, buf, 512);
        if (!n)
            return;
        Gdiplus::FontFamily preferred(mono ? L"Consolas" : L"Segoe UI");
        auto family = preferred.IsAvailable() ? &preferred
                                              : (mono ? Gdiplus::FontFamily::GenericMonospace()
                                                      : Gdiplus::FontFamily::GenericSansSerif());
        int style = bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular;
        Gdiplus::Font font(family, float(size), style, Gdiplus::UnitPixel);
        Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
        format.SetAlignment(align == 1    ? Gdiplus::StringAlignmentFar
                            : align == .5 ? Gdiplus::StringAlignmentCenter
                                          : Gdiplus::StringAlignmentNear);
        double ascent = double(size) * family->GetCellAscent(style) / family->GetEmHeight(style);
        Gdiplus::SolidBrush brush(rgba(c));
        g->DrawString(buf, n - 1, &font, Gdiplus::PointF(float(x), float(y - ascent)), &format,
                      &brush);
    }
#else
    void color(unsigned c, double a = 1) {
        cairo_set_source_rgba(g, ((c >> 16) & 255) / 255., ((c >> 8) & 255) / 255.,
                              (c & 255) / 255., a);
    }
    void rect(double x, double y, double w, double h, unsigned c, float alpha = 1) {
        color(c, alpha);
        cairo_rectangle(g, x, y, w, h);
        cairo_fill(g);
    }
    void line(double x, double y, double x2, double y2, unsigned c, double thickness = 1,
              double alpha = 1) {
        color(c, alpha);
        cairo_set_line_width(g, thickness);
        cairo_move_to(g, x, y);
        cairo_line_to(g, x2, y2);
        cairo_stroke(g);
    }
    void text(double x, double y, const std::string &s, unsigned c = ink, int size = 13,
              bool mono = false, bool bold = false, double align = 0) {
        color(c);
        cairo_select_font_face(g, mono ? "Adwaita Mono" : "Adwaita Sans", CAIRO_FONT_SLANT_NORMAL,
                               bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(g, size);
        if (align) {
            cairo_text_extents_t e;
            cairo_text_extents(g, s.c_str(), &e);
            x -= align * e.x_advance;
        }
        cairo_move_to(g, x, y);
        cairo_show_text(g, s.c_str());
    }
#endif
    void curve(int x, int y, int a, int b, int c, int d, int ex, int ey, unsigned colorValue,
               double opacity, double thickness) {
#ifdef _WIN32
        Gdiplus::Pen pen(rgba(colorValue, opacity), float(thickness));
        g->DrawBezier(&pen, x, y, a, b, c, d, ex, ey);
#else
        color(colorValue, opacity);
        cairo_set_line_width(g, thickness);
        cairo_move_to(g, x, y);
        cairo_curve_to(g, a, b, c, d, ex, ey);
        cairo_stroke(g);
#endif
    }
    void arrow(int x, int y, unsigned c, double opacity) {
#ifdef _WIN32
        Gdiplus::SolidBrush brush(rgba(c, opacity));
        Gdiplus::Point points[] = {{x, y}, {x + 3, y - 10}, {x + 10, y - 4}};
        g->FillPolygon(&brush, points, 3);
#else
        color(c, opacity);
        cairo_move_to(g, x, y);
        cairo_line_to(g, x + 3, y - 10);
        cairo_line_to(g, x + 10, y - 4);
        cairo_fill(g);
#endif
    }
    void node(int x, int y, unsigned c, double opacity, bool selected) {
#ifdef _WIN32
        Gdiplus::SolidBrush base(rgba(bg)), fill(rgba(c, opacity));
        Gdiplus::Pen border(rgba(selected ? ink : sub, selected ? 1 : .55), selected ? 3.f : 1.f);
        g->FillEllipse(&base, x - 17, y - 17, 34, 34);
        g->FillEllipse(&fill, x - 17, y - 17, 34, 34);
        g->DrawEllipse(&border, x - 17, y - 17, 34, 34);
#else
        cairo_new_path(g);
        cairo_arc(g, x, y, 17, 0, 6.284);
        color(bg);
        cairo_fill_preserve(g);
        color(c, opacity);
        cairo_fill_preserve(g);
        color(selected ? ink : sub, selected ? 1 : .55);
        cairo_set_line_width(g, selected ? 3 : 1);
        cairo_stroke(g);
#endif
    }
};

// Components share one rectangle for painting and hit testing.
struct Box {
    int x, y, w, h;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};
struct Button : Box {
    void draw(Canvas p, const char *label, bool selected = false) const {
        p.rect(x, y, w, h, selected ? paper : rule);
        p.text(x + w / 2, y + h / 2 + 5, label, selected ? black : ink, 15, false, true, .5);
    }
};
struct Fader : Box {
    int index;
    float value(int px) const { return std::clamp((px - x) / float(w), 0.f, 1.f); }
    void draw(Canvas p, float v, const char *help) const {
        int cy = y + h / 2;
        p.text(x, cy - 33, labels[index], black, 19, false, true);
        p.text(x + w, cy - 33,
               index == 0 ? fmt("%.0f ms", graph::maxDelayMs * v) : fmt("%.0f%%", 100 * v), black,
               17, true, false, 1);
        p.rect(x, cy - 3, w, 6, 0xb4b5ae);
        p.rect(x, cy - 3, w * v, 6, black);
        for (int j = 0; j <= 10; ++j)
            p.rect(x + w * j / 10, cy + 10, 1, j % 5 ? 4 : 8, 0x858583);
        p.rect(x + w * v - 7, cy - 14, 14, 28, black);
        p.rect(x + w * v - 1, cy - 10, 2, 20, sea);
        p.text(x, cy + 45, help, black, 14);
    }
};
constexpr Fader faders[] = {{{32, 98, 176, 40}, 0},  {{252, 98, 176, 40}, 1},
                            {{472, 98, 176, 40}, 2}, {{692, 98, 176, 40}, 3},
                            {{912, 98, 176, 40}, 4}, {{32, 98, 310, 40}, 5},
                            {{405, 98, 310, 40}, 6}, {{778, 98, 310, 40}, 7}};
constexpr Button pages[] = {{309, 10, 150, 36}, {461, 10, 150, 36}, {613, 10, 150, 36}};
constexpr Button pauseButton{938, 10, 156, 36};
struct LevelLane : Box {
    void draw(Canvas p, const char *label, unsigned color) const {
        p.text(32, y + 24, label, color, 19, false, true);
        p.rect(x, y, w, h, bg);
        for (int i = 0; i <= 3; ++i) {
            int yy = y + h * i / 3;
            p.line(x, yy + .5, x + w, yy + .5, rule);
            p.text(x - 10, yy + 4, fmt("%d", -20 * i), sub, 12, true, false, 1);
        }
    }
    void bar(Canvas p, int pos, int span, float rms, unsigned color) const {
        if (rms <= .001f)
            return;
        double a = std::min(1., 1. + std::log10(double(rms)) / 3.);
        p.rect(x + pos, y + h * (1 - a), span, h * a, color);
    }
};
} // namespace dub
