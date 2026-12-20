#pragma once
#include "learning.hpp"
#include "resample.hpp"
#include <vector>

namespace dub {
// A causal ring. The write cursor points to the current sample. No clearing
// on the audio thread is needed because reset masks all old samples.
class History {
    std::vector<float> data;
    unsigned head = 0, valid = 0;

  public:
    void allocate(unsigned length) {
        data.resize(length);
        reset();
    }
    void reset() { head = valid = 0; }
    void write(float sample) {
        data[head] = sample;
        if (++head == data.size())
            head = 0;
        if (valid < data.size())
            ++valid;
    }
    float read(unsigned d) const {
        if (!d || d > valid)
            return 0;
        return data[head >= d ? head - d : head + data.size() - d];
    }
};

class Layered final : public Engine {
    std::array<History, graph::count> lines;
    // Grain positions are stored in half-sample ticks, avoiding phase drift.
    std::array<int, 8> phase{}, base{}, window{};
    std::array<GrainReader, 8> readers{};
    std::array<int, graph::count> feedback{};
    uint64_t n = 0;
    unsigned stride = 1;
    float rate = 0;
    // Crossfade between stationary taps when the knob moves. A continuously
    // moving read head would bend pitch as the user adjusts pre-delay.
    int delay = 0, previous = 0, remaining = 0, fadeSamples = 1;
    Trace frame{};
    Damping damping;
    Learner learner;
    std::array<float, graph::count> loopState{};
    Stereo tone1{}, tone2{};
    float wetEnergy = 0, dryEnergy = 0;
    // Reuse the RMS field as an accumulator between snapshots.
    void measure(Value &v, float x, bool end) noexcept {
        v.rms += x * x;
        if (end) {
            v.sample = x;
            v.rms = std::sqrt(v.rms / stride);
        }
    }

  public:
    Weights learned() const noexcept override { return learner.learned(); }
    void restore(Weights w) noexcept override { learner.restore(w); }
    void prepare(double hz) override {
        rate = hz;
        damping.prepare(rate);
        fadeSamples = std::max(1l, std::lround(.015 * hz));
        stride = std::max(1l, std::lround(.010 * hz));
        learner.prepare(hz, stride);
        for (int i = 0; i < graph::count; i++) {
            feedback[i] = std::lround(graph::nodes[i].feedbackMs * hz / 1000.);
            if (feedback[i])
                lines[i].allocate(std::ceil(.62 * hz) + 32);
        }
        for (int k = 0; k < 8; k++) {
            base[k] = std::round(graph::offsetMs[k] * hz / 1000.);
            window[k] = 16 * std::lround(hz * (.077 + .009 * (k % 4)) / 8.);
            readers[k].prepare(graph::speed[k]);
        }
        reset();
    }
    void reset() noexcept override {
        for (auto &l : lines)
            l.reset();
        learner.reset();
        n = 0;
        delay = previous = remaining = 0;
        loopState = {};
        tone1 = {};
        tone2 = {};
        wetEnergy = dryEnergy = 0;
        frame = {};
        for (int k = 0; k < 8; k++)
            phase[k] = k * window[k] / 8;
    }
    Stereo step(Stereo input, Controls p, Traces &sink) noexcept override {
        bool end = (n + 1) % stride == 0;
        std::array<float, graph::count> h{input[0], input[1]};
        for (int i = 0; i < 2; i++)
            measure(frame.units[i].output, h[i], end);
        damping.update(p[4]);
        learner.advance();
        int requested = std::max(1l, std::lround(p[0] * graph::maxDelayMs * rate / 1000.));
        if (!n)
            delay = requested;
        if (!remaining && delay != requested) {
            previous = delay;
            delay = requested;
            remaining = fadeSamples;
        }
        float oldShare = float(remaining) / fadeSamples;
        if (remaining)
            --remaining;
        for (int i = 2; i < graph::count; i++) {
            const auto &node = graph::nodes[i];
            auto &u = frame.units[i];
            const int stage = graph::layer(i);
            // The two read heads are half a window apart. The cosine
            // crossfade gives a wrapping head zero weight at its seam.
            int k = i - 8, a = 0, b = 0;
            if (stage == 2) {
                int length = window[k];
                int offset = phase[k];
                u.delay = base[k] + delay;
                u.priorDelay = base[k] + previous;
                u.fade = oldShare;
                // Retain an onset on the two earliest taps even at full Scatter.
                u.shiftedMix = p[2] * (base[k] == 0 ? .8f : 1.f);
                a = 2 * u.delay + offset;
                b = 2 * u.delay + (offset + length / 2) % length;
                u.tapA = .5f * a;
                u.tapB = .5f * b;
                u.blend = .5f - .5f * std::cos(6.2831853f * offset / length);
                phase[k] = (offset + length + int(2 * (1 - graph::speed[k]))) % length;
            }
            float sum = 0;
            for (int j = 0; j < node.n; j++) {
                auto [src, w] = node.in[j];
                if (stage == 4)
                    w = learner.current[3 * (i - 22) + j];
                float x = h[src];
                if (stage == 2) {
                    const auto &line = lines[src];
                    auto readTap = [&](int delta) {
                        float plain = line.read(u.delay + delta);
                        float shifted = u.blend * readers[k].read(line, a + 2 * delta) +
                                        (1 - u.blend) * readers[k].read(line, b + 2 * delta);
                        return plain + u.shiftedMix * (shifted - plain);
                    };
                    x = readTap(0);
                    if (oldShare > 0)
                        x += oldShare * (readTap(previous - delay) - x);
                }
                float term = x * w;
                sum += term;
                measure(u.terms[j], term, end);
            }
            if (feedback[i]) {
                u.delay = feedback[i];
                u.gain = p[1] * (stage == 1 ? .89f : .71f);
                float prior = u.gain * damping.filter(lines[i].read(u.delay), loopState[i]);
                sum += prior;
                measure(u.feedback, prior, end);
            }
            u.sum = sum;
            // Each sine unit receives a bounded input. The feedback layers
            // have unit-slope tanh and loop gain strictly below unity.
            if (stage == 2) {
                // Fixed drive keeps Scatter independent of distortion and gain.
                constexpr float drive = graph::drive;
                h[i] = std::sin(drive * sum) / std::sqrt(drive);
            } else
                h[i] = std::tanh(sum);
            if (std::abs(h[i]) < 1.e-20f)
                h[i] = 0;
            measure(u.output, h[i], end);
        }
        // Commit after every layer reads, so a delay of d reads exactly t-d.
        for (int i = 2; i < 22; i++)
            if (feedback[i])
                lines[i].write(h[i]);
        // Graph outputs remain the actual neuron values. The stereo return
        // receives a final low-pass after the nonlinear stages.
        Stereo wet{};
        Balance balance(p[3]);
        for (int ch = 0; ch < 2; ch++) {
            wet[ch] = damping.filter(damping.filter(h[22 + ch], tone1[ch]), tone2[ch]);
            wetEnergy += wet[ch] * wet[ch] * balance.wet * balance.wet;
            dryEnergy += input[ch] * input[ch] * balance.dry * balance.dry;
        }
        learner.observe(h, p, damping, end, frame.learning);
        if (end) {
            frame.weights = learner.current;
            frame.sample = n;
            frame.rate = rate;
            frame.bin = stride;
            frame.controls = p;
            frame.input = input;
            frame.wet = wet;
            frame.dryRms = std::sqrt(dryEnergy / (2 * stride));
            frame.wetRms = std::sqrt(wetEnergy / (2 * stride));
            wetEnergy = dryEnergy = 0;
            sink.send(frame);
            frame = {};
        }
        ++n;
        return wet;
    }
};
} // namespace dub
