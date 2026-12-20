#pragma once
#include "learning.hpp"
#include "network.hpp"
namespace dub {
// The timeline stores complete sampled frames, so scrubbing changes the network,
// edge table and neuron arithmetic together. No state is synthesized by the GUI.
class Inspector {
    static constexpr int bins = 540;
    std::vector<Trace> frames = std::vector<Trace>(bins);
    int next = 0, used = 0, age = 0;
    bool frozen = false;
    const Trace &at(int back) const { return frames[(next + bins - 1 - back) % bins]; }
    Network network;
    static constexpr int plotX = 190, plotW = 900;
    static constexpr Box plot{plotX, 264, plotW, 376};
    int page = 0;

    // Both lanes use exactly the same measured 10 ms windows and dB scale.
    void overview(Canvas p, const Trace &t) {
        const char *help[] = {"Time to first echo", "Repeat length", "Pitch and reverse",
                              "Original to echo", "Soften high frequencies"};
        p.rect(0, 56, width, 136, paper);
        for (int i = 0; i < 5; ++i)
            faders[i].draw(p, current[i], help[i]);
        p.text(32, 231, "Signal history", ink, 21, false, true);
        p.text(190, 230, "Levels after Dry/Wet. At 50% you hear both signals at full level.", sub,
               16);
        p.text(1090, 230, "10 ms RMS    dBFS", sub, 13, true, false, 1);
        LevelLane dry{plotX, 264, plotW, 160}, wet{plotX, 480, plotW, 160};
        dry.draw(p, "Original", ink);
        wet.draw(p, "Echo", sea);
        int count = used;
        for (int i = 0; i < count; i++) {
            auto &f = at(i);
            int left = (bins - 1 - i) * plotW / bins, span = (bins - i) * plotW / bins - left;
            dry.bar(p, left, span, f.dryRms, ink);
            wet.bar(p, left, span, f.wetRms, sea);
        }
        for (int j = 0; j <= 9; ++j) {
            int x = plotX + plotW - 100 * j;
            p.line(x + .5, 264, x + .5, 640, ink, 1, .14);
            p.text(x, 665, j ? fmt("−%.1f s", j * .6) : "0 s", sub, 13, true, false, .5);
        }
        if (!used)
            p.text(640, 456, "Play audio in Bitwig to see the signal.", ink, 17, false, true, .5);
        if (frozen && used) {
            int cursor = plotX + (bins - 1 - age) * plotW / bins;
            p.line(cursor, 264, cursor, 640, blue, 2);
            auto level = [](float v) {
                return v > 0 ? fmt("%.1f dB", 20. * std::log10(v)) : std::string("Silent");
            };
            p.text(32, 314, level(t.dryRms), ink, 15, true);
            p.text(32, 530, level(t.wetRms), sea, 15, true);
        }
        p.line(0, 684, width, 684, rule);
        p.text(
            32, 715,
            frozen
                ? "Audio keeps playing. Open Network to inspect the selected instant."
                : "Click a signal to pause the display. Open Network to see how the echo is made.",
            ink, 16);
        if (frozen && used)
            p.text(1090, 715, fmt("%.2f s ago", age * t.bin / t.rate), blue, 15, true, false, 1);
    }
    Controls current{};

  public:
    int faderAt(int x, int y) const {
        if (page != 1)
            for (auto &f : faders)
                if ((page == 2) == (f.index >= 5))
                    if (x >= f.x - 7 && x <= f.x + f.w + 7 && y >= f.y && y < f.y + f.h)
                        return f.index;
        return -1;
    }

    bool resetAt(int x, int y) const { return page == 2 && !frozen && resetWeights.contains(x, y); }
    bool paused() const { return frozen; }
    void push(const Trace &f) {
        if (frozen)
            return;
        if (used && (f.sample != at(0).sample + f.bin || f.rate != at(0).rate))
            used = 0;
        frames[next] = f;
        next = (next + 1) % bins;
        used = std::min(used + 1, bins);
    }
    void click(int x, int y) {
        for (int i = 0; i < 3; ++i)
            if (pages[i].contains(x, y)) {
                page = i;
                return;
            }
        if (pauseButton.contains(x, y)) {
            if (used) {
                frozen = !frozen;
                age = 0;
            }
            return;
        }
        if (page == 0) {
            int back = (plotX + plotW - 1 - x) * bins / plotW;
            if (plot.contains(x, y) && back < used) {
                frozen = true;
                age = back;
            }
            return;
        }
        if (page == 1)
            network.click(x, y);
    }
    void paint(Context *g, Controls params, bool fresh) {
        Canvas p{g};
        p.rect(0, 0, width, height, bg);
        current = params;
        p.text(26, 37, "Undertow", ink, 25, false, true);
        pages[0].draw(p, "Sound", page == 0);
        pages[1].draw(p, "Network", page == 1);
        pages[2].draw(p, "Learning", page == 2);
        pauseButton.draw(p, frozen ? "Resume view" : "Pause view", frozen);
        p.text(918, 33, frozen ? "Paused" : fresh ? "Live" : "Idle", sub, 15, false, false, 1);
        const Trace &t = at(age);
        if (page == 0) {
            overview(p, t);
            return;
        }
        if (page == 2)
            drawLearning(p, params, t, used > 0, frozen);
        else
            network.draw(p, t, used > 0);
    }
};
} // namespace dub
