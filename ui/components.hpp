#pragma once
#include "../dsp/engine.hpp"
#include <cairo/cairo.h>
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
struct Canvas {
    cairo_t *g;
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
