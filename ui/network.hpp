#pragma once
#include "components.hpp"

namespace dub {
// A time slice through the network. A local return arrow reads a unit's
// earlier output. The horizontal arcs entering B read delayed A samples.
class Network {
    int selected = -1;
    static int x(int id) { return 88 + 236 * graph::layer(id); }
    static int y(int id) {
        int l = graph::layer(id), n = graph::start[l + 1] - graph::start[l];
        return 316 + (2 * (id - graph::start[l]) - n + 1) * (n == 2 ? 78 : n == 6 ? 30 : 23);
    }
    static std::string name(int i) {
        if (i < 0 || i >= graph::count)
            return "?";
        int l = graph::layer(i), local = i - graph::start[l];
        if (l == 0 || l == 4)
            return local ? "R" : "L";
        return fmt("%c%d", 'A' + l - 1, local + 1);
    }
    static float light(float rms) {
        return std::clamp(1.f + std::log10(std::max(rms, 1.e-5f)) / 3.6f, 0.f, 1.f);
    }
    static unsigned polarity(float v) { return v < 0 ? amber : v > 0 ? sea : sub; }
    void connection(Canvas p, int a, int b, const Value &v) const {
        bool focus = selected < 0 || selected == a || selected == b;
        float level = light(v.rms);
        p.color(polarity(v.sample), focus ? .24 + .76 * level : .09);
        cairo_set_line_width(p.g, focus ? 1 + 3.5 * level : 1);
        int ax = x(a), ay = y(a), bx = x(b), by = y(b);
        if (a == b) {
            cairo_move_to(p.g, ax - 13, ay - 10);
            cairo_curve_to(p.g, ax - 46, ay - 37, ax + 46, ay - 37, ax + 13, ay - 10);
            cairo_stroke(p.g);
            cairo_move_to(p.g, ax + 13, ay - 10);
            cairo_line_to(p.g, ax + 16, ay - 20);
            cairo_line_to(p.g, ax + 23, ay - 14);
            cairo_fill(p.g);
        } else {
            cairo_move_to(p.g, ax + 16, ay);
            cairo_curve_to(p.g, ax + 105, ay, bx - 105, by, bx - 18, by);
            cairo_stroke(p.g);
        }
    }
    void inspect(Canvas p, const Trace &t, int id) const {
        int l = graph::layer(id);
        auto &node = graph::nodes[id];
        auto &u = t.units[id];
        p.text(32, 593,
               (l == 0   ? "Input "
                : l == 4 ? "Echo "
                         : "Neuron ") +
                   name(id),
               ink, 21, false, true);
        p.text(32, 623, fmt("Value   %+.6f", u.output.sample), ink, 15, true);
        p.text(32, 650, fmt("RMS     %.6f", u.output.rms), sub, 15, true);
        if (!l) {
            p.text(315, 595, "Original input sample before the effect", ink, 16);
            return;
        }
        p.text(290, 592, "From        Weight       Contribution", sub, 14, true);
        for (int j = 0; j < node.n; j++) {
            auto [src, w] = node.in[j];
            if (l == 4)
                w = t.weights[3 * (id - 22) + j];
            p.text(290, 617 + 23 * j,
                   fmt("%-6s     %+.3f          %+.6f", name(src).c_str(), w, u.terms[j].sample),
                   ink, 14, true);
        }
        if (node.feedbackMs)
            p.text(290, 617 + 23 * node.n,
                   fmt("Loop       %+.3f          %+.6f", u.gain, u.feedback.sample), ink, 14,
                   true);
        p.text(690, 593, fmt("Sum  %+.6f", u.sum), ink, 16, true);
        if (l == 2) {
            p.text(690, 620,
                   fmt("Base %.1f ms    Speed %+.1f×    Mix %.0f%%", 1000. * u.delay / t.rate,
                       graph::speed[id - 8], 100 * u.shiftedMix),
                   ink, 15);
            p.text(690, 644,
                   fmt("Read heads %.1f / %.1f ms    Blend %.2f", 1000 * u.tapA / t.rate,
                       1000 * u.tapB / t.rate, u.blend),
                   sub, 15);
            p.text(690, 668,
                   u.fade > 0 ? fmt("From %.1f ms   Previous tap %.0f%%",
                                    1000. * u.priorDelay / t.rate, 100 * u.fade)
                              : fmt("Sine activation    Drive %.2f", graph::drive),
                   sub, 15);
        } else if (l == 4)
            p.text(690, 620, "tanh(sum) before damping", sub, 16);
        else
            p.text(690, 620, fmt("tanh(sum)    Filtered loop %.2f ms", 1000. * u.delay / t.rate),
                   sub, 16);
    }

  public:
    void click(int px, int py) {
        selected = -1;
        for (int i = 0; i < graph::count; i++)
            if (std::hypot(px - x(i), py - y(i)) <= 21)
                selected = i;
    }
    void draw(Canvas p, const Trace &t, bool ready) const {
        const char *titles[] = {"Input", "A   Memory", "B   Fragments", "C   Diffusion", "Echo"};
        for (int l = 0; l < 5; l++)
            p.text(x(graph::start[l]), 92, titles[l], ink, 18, false, true, .5);
        for (int i = 2; i < graph::count; i++) {
            auto &node = graph::nodes[i];
            auto &u = t.units[i];
            for (int j = 0; j < node.n; j++)
                connection(p, node.in[j].source, i, u.terms[j]);
            if (node.feedbackMs)
                connection(p, i, i, u.feedback);
        }
        for (int i = 0; i < graph::count; i++) {
            auto &v = t.units[i].output;
            // Text leaves a current point. Start a fresh path for every circle.
            cairo_new_path(p.g);
            cairo_arc(p.g, x(i), y(i), 17, 0, 6.284);
            p.color(bg);
            cairo_fill_preserve(p.g);
            p.color(polarity(v.sample), .85 * light(v.rms));
            cairo_fill_preserve(p.g);
            p.color(i == selected ? ink : sub, i == selected ? 1 : .55);
            cairo_set_line_width(p.g, i == selected ? 3 : 1);
            cairo_stroke(p.g);
            p.text(x(i), y(i) + 5, name(i), light(v.rms) > .7 ? black : ink, 14, true, true, .5);
        }
        p.line(30, 510, 1090, 510, rule);
        p.rect(32, 530, 11, 11, sea);
        p.text(52, 541, "Positive", ink, 15);
        p.rect(147, 530, 11, 11, amber);
        p.text(167, 541, "Negative", ink, 15);
        p.text(310, 541, "Brightness shows 10 ms RMS. Color shows the last sample’s sign.", sub,
               15);
        p.text(1090, 541,
               ready ? fmt("Sample %llu", (unsigned long long)t.sample) : "Waiting for audio", sub,
               14, true, false, 1);
        p.rect(0, 562, width, 128, card);
        if (ready && selected >= 0)
            inspect(p, t, selected);
        else {
            const char *info[] = {"A    Store", "B    Resample", "C    Blend"};
            const char *body[] = {"Loops feed earlier notes back in.",
                                  "Delayed taps change speed or reverse.",
                                  "Short feedback loops spread the tail."};
            for (int i = 0; i < 3; i++) {
                p.text(32 + i * 365, 605, info[i], ink, 19, false, true);
                p.text(32 + i * 365, 642, body[i], sub, 16);
            }
        }
        p.text(32, 718,
               selected >= 0 ? "Click empty space to see all paths."
                             : "Click a neuron to isolate its connections.",
               ink, 15);
        p.text(1090, 718, "Pause view holds the readings while audio continues.", sub, 15, false,
               false, 1);
    }
};
} // namespace dub
