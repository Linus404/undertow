#pragma once
#include "components.hpp"

namespace dub {
constexpr Button resetWeights{884, 638, 204, 38};

// The inspector reads the same immutable snapshots as the graph. Pausing
// the view must never freeze audio, training or automation.
inline void drawLearning(Canvas p, Controls controls, const Trace &t, bool ready, bool frozen) {
    p.rect(0, 56, width, 136, paper);
    const char *help[] = {"Update size. Zero holds weights.", "How far to move from the original",
                          "Energy between input peaks"};
    for (int i = 5; i < 8; i++)
        faders[i].draw(p, controls[i], help[i - 5]);
    auto &r = t.learning;
    p.text(32, 232, "Output weights", ink, 22, false, true);
    p.text(232, 231, "Six connections from layer C to the echo outputs", sub, 16);
    p.text(1088, 232,
           frozen                ? "Paused view"
           : controls[5] == 0    ? "Weights held"
           : !ready || !r.active ? "Waiting for signal"
                                 : "Learning",
           sea, 17, false, true, 1);
    p.line(32, 254, 1088, 254, rule);
    p.text(32, 286, "Connection", sub, 15);
    p.text(193, 286, "Initial", sub, 15, false, false, 1);
    p.text(316, 286, "Current", sub, 15, false, false, 1);
    p.text(357, 286, "−0.53", sub, 14, true);
    p.text(535, 286, "0", sub, 14, true, false, .5);
    p.text(713, 286, "+0.53", sub, 14, true, false, 1);
    for (int j = 0; j < 6; j++) {
        int y = 325 + j * 45;
        float w = t.weights[j];
        auto color = w >= 0 ? sea : amber;
        p.text(32, y, fmt("C%d → %c", j + 1, j < 3 ? 'L' : 'R'), ink, 17, true, true);
        p.text(193, y, fmt("%+.4f", factoryWeights[j]), sub, 16, true, false, 1);
        p.text(316, y, fmt("%+.4f", w), color, 16, true, true, 1);
        p.rect(357, y - 12, 356, 10, rule);
        double span = 178 * w / rowLimit;
        p.rect(535 + std::min(0., span), y - 12, std::abs(span), 10, color);
        p.rect(535, y - 17, 1, 20, ink);
        p.rect(535 + 178 * factoryWeights[j] / rowLimit, y - 16, 2, 18, sub);
    }
    p.line(755, 277, 755, 570, rule);
    p.text(790, 289, "Last scored window", ink, 18, false, true);
    p.text(790, 319, "500 ms   /   lower loss wins", sub, 15);
    const char *names[] = {"Before", "After", "Scored windows", "Updates"};
    for (int i = 0; i < 4; i++) {
        int y = 365 + i * 43;
        p.text(790, y, names[i], ink, 16);
        auto value = i < 2 ? (r.windows ? fmt("%.5f", i ? r.after : r.before) : "—")
                           : fmt("%u", i == 2 ? r.windows : r.accepted);
        p.text(1088, y, value, i == 1 ? sea : ink, 18, true, false, 1);
    }
    p.text(790, 552, "The trial mixes stay silent.", sub, 15);
    p.line(32, 587, 1088, 587, rule);
    p.text(32, 632, "Each step compares two changes per channel against the current mix.", ink, 17);
    p.text(32, 667, "Set Learn to zero to keep the result. Reset restores the six initial weights.",
           sub, 16);
    if (!frozen)
        resetWeights.draw(p, "Reset weights");
    p.text(32, 714, "Pause view stops the display only. Learning continues while audio plays.", sub,
           15);
}
} // namespace dub
