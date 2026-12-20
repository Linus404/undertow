#pragma once
#include <array>
#include <cmath>
#include <numbers>

namespace dub {
// All playback speeds are multiples of half a sample. Integer and midpoint
// kernels are sufficient when grain starts are quantized to whole samples.
class GrainReader {
    static constexpr int radius = 16;
    std::array<std::array<float, 2 * radius>, 2> taps{};
    float speed = 1;

  public:
    // Build the low-pass once, before the audio callback. Faster playback
    // narrows the usable source bandwidth by the same factor.
    void prepare(float ratio) {
        speed = std::abs(ratio);
        const double cutoff = speed > 1 ? .84 / speed : 1.;
        constexpr double pi = std::numbers::pi;
        for (int phase = 0; phase < 2; phase++) {
            double sum = 0;
            for (int j = 0; j < 2 * radius; j++) {
                double x = j - radius + 1 - .5 * phase;
                double sinc = x == 0 ? cutoff : std::sin(pi * x * cutoff) / (pi * x);
                double window =
                    .42 + .5 * std::cos(pi * x / radius) + .08 * std::cos(2 * pi * x / radius);
                sum += taps[phase][j] = float(sinc * window);
            }
            for (float &w : taps[phase])
                w /= sum;
        }
    }

    // All taps lie far behind the current write cursor, even at 8 kHz.
    template <class Line> float read(const Line &line, unsigned halfSamples) const noexcept {
        unsigned d = halfSamples / 2;
        if (speed <= 1 && !(halfSamples & 1))
            return line.read(d);
        float y = 0;
        const auto &kernel = taps[halfSamples & 1];
        for (int j = 0; j < 2 * radius; j++)
            y += kernel[j] * line.read(d - radius + 1 + j);
        return y;
    }
};
} // namespace dub
