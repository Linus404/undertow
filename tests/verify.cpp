// Run against a real dry stereo render on stdin, or with no input for an impulse.
#include "../dsp/registry.hpp"
#include "../ui/inspector.hpp"
#include <cassert>
#include <cstdio>

using namespace dub;
// At 48 kHz, playing 15 kHz at double speed aliases to 18 kHz.
// Check that the reader rejects it without losing an in-band 3 kHz tone.
void checkScatterReader() {
    for (int hz : {3000, 15000}) {
        History history;
        history.allocate(4096);
        for (int i = 0; i < 4096; i++)
            history.write(std::sin(2 * std::numbers::pi * hz * i / 48000.));
        GrainReader reader;
        reader.prepare(2);
        for (unsigned phase : {0, 1}) {
            double energy = 0;
            for (int j = 0; j < 960; j++) {
                double y = reader.read(history, 2 * (32 + 2 * j) + phase);
                energy += y * y;
            }
            double rms = std::sqrt(energy / 960);
            if (hz == 3000)
                assert(rms > .70 && rms < .72);
            else
                assert(rms < .001);
        }
    }
}

// Feed identical features to the learner at three different settings.
// Changes must improve the same-window loss, never exceed the row
// budget, and stop when Learn is set to zero.
Weights exercise(float variation, float tail) {
    Learner trainer;
    trainer.prepare(48000, 480);
    Damping filter;
    filter.prepare(48000);
    filter.update(0);
    LearningReport report;
    auto p = initial;
    p[6] = variation;
    p[7] = tail;
    std::array<float, graph::count> h{};
    for (int i = 0; i < 48000 * 4; i++) {
        bool loud = i % 24000 < 7200;
        h[0] = h[1] = loud ? .2f * std::sin(.07 * i) : 0;
        for (int j = 0; j < 6; j++)
            h[16 + j] = (loud == (j % 3 == 0) ? .18f : .03f) * std::sin((.02 + .011 * j) * i);
        trainer.advance();
        trainer.observe(h, p, filter, i % 480 == 479, report);
        assert(report.after <= report.before);
        for (int j : {0, 3}) {
            auto w = trainer.current;
            assert(std::abs(w[j]) + std::abs(w[j + 1]) + std::abs(w[j + 2]) <= rowLimit + 1e-6);
        }
    }
    assert(report.accepted > 0 && report.windows == 8);
    auto final = trainer.learned();
    p[5] = 0;
    for (int i = 0; i < 48000; i++) {
        trainer.advance();
        trainer.observe(h, p, filter, i % 480 == 479, report);
    }
    assert(trainer.current == final && report.windows == 8);
    trainer.restore(factoryWeights);
    trainer.reset();
    assert(trainer.current == factoryWeights);
    h = {};
    p[5] = 1;
    for (int i = 0; i < 48000; i++)
        trainer.observe(h, p, filter, i % 480 == 479, report);
    assert(trainer.learned() == factoryWeights && !report.windows);
    return final;
}
int main(int argc, char **argv) {
    auto a = exercise(.8f, .75f);
    assert(a != exercise(.1f, .75f));
    assert(a != exercise(.8f, .1f));
    checkScatterReader();
    assert(Balance(0).dry == 1 && Balance(0).wet == 0);
    assert(Balance(.5).dry == 1 && Balance(.5).wet == 1);
    assert(Balance(1).dry == 0 && Balance(1).wet == 1);
    auto engine = makeEngine();
    auto blind = makeEngine();
    Traces q, off;
    q.visible = true;
    Inspector panel;
    Trace t;
    double err = 0, wetEnergy = 0, late = 0;
    unsigned count = 0;
    engine->prepare(48000);
    blind->prepare(48000);

    for (int i = 0; i < 48000 * 24; ++i) {
        Stereo in{};
        if (argc > 1 && i < 48000 * 8) {
            if (fread(in.data(), sizeof(float), 2, stdin) != 2)
                return 2;
        } else if (!i)
            in = {.8f, -.35f};
        auto p = initial;
        if (argc == 1)
            p = {2.f / 3, .96f, float((i / 24000) % 8) / 7.f};
        auto out = engine->step(in, p, q);
        assert(out == blind->step(in, p, off));
        assert(std::isfinite(out[0]) && std::isfinite(out[1]));
        if (i < std::max(1l, std::lround(p[0] * 18000)))
            assert(out == Stereo{});
        for (float v : out) {
            wetEnergy += v * v;
            if (i > 48000 * 22)
                late += v * v;
        }
        if (argc > 1 && i < 48000 * 8) {
            Stereo y{in[0] + out[0], in[1] + out[1]};
            fwrite(y.data(), sizeof(float), 2, stdout);
        }
        if (!q.pop(t))
            continue;
        assert(t.sample == unsigned(i));
        assert(t.input == in && t.wet == out);
        for (int j = 2; j < graph::count; j++) {
            auto &u = t.units[j];
            auto &node = graph::nodes[j];
            int l = graph::layer(j);
            double sum = u.feedback.sample;
            for (int k = 0; k < node.n; k++) {
                auto [from, w] = node.in[k];
                assert(graph::layer(from) == l - 1);
                if (l != 2)
                    assert(u.terms[k].sample == (l == 4 ? t.weights[3 * (j - 22) + k] : w) *
                                                    t.units[from].output.sample);
                sum += u.terms[k].sample;
            }
            err = std::max(err, std::abs(sum - u.sum));
            double drive = graph::drive;
            double value = l == 2 ? std::sin(drive * sum) / std::sqrt(drive) : std::tanh(sum);
            err = std::max(err, std::abs(value - u.output.sample));
            if (l == 4 && p[4] == 0)
                assert(out[j - 22] == u.output.sample);
        }
        if (argc > 1 && i < 48000 * 7)
            panel.push(t);
        ++count;
    }
    fprintf(stderr, "%u frames, max residual %.8g, wet energy %.7g, final energy %.7g\n", count,
            err, wetEnergy, late);
    assert(err < 1.e-6 && wetEnergy > 1.e-5 && late < 1.e-4);
    if (argc > 1) {
        auto surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
        auto g = cairo_create(surface);
        for (int i = 0; i < 6; i++) {
            if (i) {
                panel.click(i == 5 ? 690 : 540, 26);
                if (i == 2)
                    panel.click(560, 201);
                if (i == 3)
                    panel.click(324, 166);
                if (i == 4)
                    panel.click(1032, 238);
            }
            panel.paint(g, initial, true);
            cairo_surface_write_to_png(surface,
                                       (std::string(argv[1]) + std::to_string(i) + ".png").c_str());
        }
        cairo_destroy(g);
        cairo_surface_destroy(surface);
    }
    // The last bin is selectable in either view. Navigation preserves the pause.
    panel.click(450, 25);
    panel.push(t);
    for (auto &f : faders) {
        panel.click(f.index < 5 ? 380 : 690, 25);
        assert(panel.faderAt(f.x + f.w, 118) == f.index);
        assert(f.value(f.x) == 0 && f.value(f.x + f.w) == 1);
    }
    panel.click(380, 25);
    panel.click(1089, 400);
    assert(panel.paused());
    panel.click(540, 25);
    assert(panel.paused() && panel.faderAt(32, 118) == -1);
    panel.click(995, 25);
    assert(!panel.paused());
    // The first pair retains a direct tap at full Scatter. No output
    // precedes the requested delay, even at its one-sample minimum.
    for (int hz : {44100, 48000, 96000}) {
        engine->prepare(hz);
        for (float delay : {0.f, 12.f / 375, 2.f / 3, 1.f}) {
            for (float scatter : {0.f, 1.f}) {
                engine->reset();
                int onset = std::max(1l, std::lround(delay * .375 * hz));
                for (int i = 0; i <= onset; i++) {
                    auto y = engine->step(i ? Stereo{} : Stereo{.9f, -.6f},
                                          {delay, 1, scatter, .5f, 0}, off);
                    assert((y != Stereo{}) == (i == onset));
                }
            }
        }
        for (int i = 0; i < hz; i++) {
            auto y = engine->step({1, -1}, {float((i / 1000) % 2), 1, 1, .5f, 0}, off);
            for (float a : y)
                assert(std::isfinite(a) && std::abs(a) < .5f);
        }
    }
    engine->reset();
    for (int i = 0; i < 48000; ++i)
        assert(engine->step({}, initial, q) == Stereo{});
}
