#pragma once
#include "engine.hpp"
#include <vector>

namespace dub {
// Each channel tests two nearby output rows against the current row and
// the fixed reference. All four paths see identical C activations. None
// of the trials enter the audible feedback loops.
class Learner {
    using Row = std::array<float, 3>;
    static constexpr int bins = 50;
    struct Stats {
        double power = 0, cross = 0, late = 0;
        std::array<double, 3> periodic{};
        std::array<float, bins> envelope{};
    };
    struct Path {
        Row row{};
        float a = 0, b = 0;
        double energy = 0;
        Stats stats;
    };
    struct Channel {
        std::array<Path, 4> paths{};
        std::vector<std::array<float, 5>> history;
        std::array<double, 3> dryPeriodic{};
        double dry = 0;
    };
    std::array<Channel, 2> channels;
    std::array<unsigned, 3> lags{};
    unsigned head = 0, stepSize = 0, ramp = 0, window = 0;
    int bin = 0;
    unsigned samples = 0;
    double dryEnergy = 0, peak = 0;
    Weights start = factoryWeights, target = factoryWeights;
    LearningReport report{};
    bool started = false;

    static double square(double x) { return x * x; }
    static double loss(const Stats &s, const Stats &ref, const Channel &ch, Controls p) noexcept {
        double energy = s.power + 1.e-18, stock = ref.power + 1.e-18;
        // Complement of squared cosine similarity prevents polarity inversion
        // alone from scoring as a new sound.
        double difference = std::clamp(1. - square(s.cross) / (stock * energy), 0., 1.);
        double tail = s.late / energy;
        double level = std::log(energy / stock);
        double shape = 0;
        if (ch.dry > 1.e-8)
            for (int j = 0; j < 3; ++j)
                shape += square(s.periodic[j] / energy - ch.dryPeriodic[j] / ch.dry);
        // Similarity of the two 250 ms RMS envelopes within this window.
        double aa = 0, bb = 0, ab = 0;
        for (int i = 0; i < bins / 2; i++) {
            double a = s.envelope[i], b = s.envelope[i + bins / 2];
            aa += a * a;
            bb += b * b;
            ab += a * b;
        }
        double repeat = 2 * ab / (aa + bb + 1.e-18);
        return 2 * square(difference - .9 * p[6]) + 1.4 * square(tail - p[7]) +
               .24 * square(level) + .12 * p[6] * square(repeat) + .05 * shape;
    }

    // Bounded coordinate search. Keep the factory row's absolute gain
    // ceiling, even for a full-scale input with coherent channels.
    void propose(Controls p) noexcept {
        samples = 0;
        for (int c = 0; c < 2; c++) {
            auto &ch = channels[c];
            ch.dry = 0;
            ch.dryPeriodic = {};
            for (int i = 0; i < 4; i++) {
                auto &path = ch.paths[i];
                // Equal initial filter state keeps previous proposals
                // from influencing which candidate wins the next window.
                if (i >= 2) {
                    path.a = ch.paths[1].a;
                    path.b = ch.paths[1].b;
                }
                path.stats = {};
                path.energy = 0;
                for (int j = 0; j < 3; j++)
                    path.row[j] = (i ? target : factoryWeights)[3 * c + j];
                if (i < 2)
                    continue;
                path.row[window % 3] += (i == 2 ? 1 : -1) * .115f * p[5];
                float norm = 0;
                for (float w : path.row)
                    norm += std::abs(w);
                if (norm > rowLimit)
                    for (float &w : path.row)
                        w *= rowLimit / norm;
            }
        }
    }
    void decide(Controls p) noexcept {
        start = target;
        double before = 0, after = 0;
        int active = 0;
        for (int c = 0; c < 2; c++) {
            auto &ch = channels[c];
            auto &paths = ch.paths;
            auto &ref = paths[0].stats;
            if (ref.power < stepSize * bins * 1.e-9)
                continue;
            active++;
            int best = 1;
            double score = loss(paths[1].stats, ref, ch, p);
            before += score;
            for (int i = 2; i < 4; i++) {
                double trial = loss(paths[i].stats, ref, ch, p);
                if (trial + 1.e-7 < score) {
                    best = i;
                    score = trial;
                }
            }
            after += score;
            for (int j = 0; j < 3; j++)
                target[3 * c + j] = paths[best].row[j];
        }
        report.active = active > 0;
        if (!active)
            return;
        report.before = before / active;
        report.after = after / active;
        report.windows++;
        if (target != start) {
            ++report.accepted;
            ramp = 2 * stepSize;
        }
        window++;
    }

  public:
    Weights current = factoryWeights;
    void prepare(double rate, unsigned stride) {
        stepSize = stride;
        for (int j = 0; j < 3; j++)
            lags[j] = std::lround(rate * .002 * (1 << j));
        for (auto &ch : channels)
            ch.history.resize(lags.back() + 1);
        reset();
    }
    void reset() noexcept {
        current = start = target;
        started = false;
        bin = 0;
        head = 0;
        ramp = 0;
        peak = dryEnergy = 0;
        report.active = false;
        for (auto &ch : channels) {
            std::fill(ch.history.begin(), ch.history.end(), std::array<float, 5>{});
            ch.paths = {};
        }
    }
    void restore(Weights w) noexcept {
        report = {};
        window = 0;
        start = current;
        target = w;
        ramp = 2 * stepSize;
        started = false;
        bin = 0;
        dryEnergy = 0;
        for (auto &ch : channels)
            ch.paths = {};
    }
    const Weights &learned() const noexcept { return target; }
    // The main path uses current. Move it gradually after an accepted update.
    void advance() noexcept {
        if (!ramp)
            return;
        --ramp;
        float t = float(ramp) / (2 * stepSize);
        for (int j = 0; j < 6; j++)
            current[j] = target[j] + t * (start[j] - target[j]);
    }
    void observe(const std::array<float, graph::count> &h, Controls p, const Damping &filter,
                 bool end, LearningReport &out) noexcept {
        if (p[5] == 0) {
            if (started || report.active) {
                for (auto &ch : channels)
                    ch.paths = {};
                peak = 0;
            }
            started = false;
            bin = 0;
            dryEnergy = 0;
            report.active = false;
            if (end)
                out = report;
            return;
        }
        if (!started) {
            propose(p);
            started = true;
        }
        for (int c = 0; c < 2; c++) {
            auto &ch = channels[c];
            auto &history = ch.history;
            auto &now = history[head];
            now[4] = h[c];
            dryEnergy += square(h[c]);
            ch.dry += square(h[c]);
            for (int i = 0; i < 4; i++) {
                auto &a = ch.paths[i];
                float sum = 0;
                for (int j = 0; j < 3; j++)
                    sum += a.row[j] * h[16 + c * 3 + j];
                now[i] = filter.filter(filter.filter(std::tanh(sum), a.a), a.b);
                a.energy += square(now[i]);
                a.stats.cross += now[i] * now[0];
            }
            for (int j = 0; j < 3; j++) {
                if (samples < lags[j])
                    continue;
                auto &old = history[(head + history.size() - lags[j]) % history.size()];
                ch.dryPeriodic[j] += now[4] * old[4];
                for (int i = 0; i < 4; i++)
                    ch.paths[i].stats.periodic[j] += now[i] * old[i];
            }
        }
        ++samples;
        if (++head == channels[0].history.size())
            head = 0;
        if (!end)
            return;
        peak = std::max(peak * .97, dryEnergy);
        for (auto &ch : channels)
            for (auto &a : ch.paths) {
                a.stats.power += a.energy;
                if (dryEnergy < .063 * peak)
                    a.stats.late += a.energy;
                a.stats.envelope[bin] = std::sqrt(a.energy / stepSize);
                a.energy = 0;
            }
        dryEnergy = 0;
        if (++bin == bins) {
            decide(p);
            bin = 0;
            started = false;
        }
        out = report;
    }
};
} // namespace dub
