#pragma once
#include <algorithm>
#include <cmath>

namespace dub {
// Unity at the midpoint retains the original dry + echo balance. The
// network keeps running at both endpoints so sweeping never resets a tail.
struct Balance {
    float dry, wet;
    explicit Balance(float mix) : dry(std::min(1.f, 2 * (1 - mix))), wet(std::min(1.f, 2 * mix)) {}
};

// One pole per delayed return, two in series after the output waveshaper.
// At zero damping the coefficient is exactly one, preserving the old sound.
class Damping {
    float rate = 48000, last = -1, alpha = 1;

  public:
    void prepare(float hz) {
        rate = hz;
        last = -1;
    }
    void update(float amount) noexcept {
        if (amount == last)
            return;
        last = amount;
        float hz = 18000.f * std::pow(650.f / 18000.f, amount);
        alpha = 1 - std::min(1.f, 10 * amount) * std::exp(-6.2831853f * hz / rate);
    }
    float filter(float x, float &state) const noexcept {
        state = alpha == 1 ? x : state + alpha * (x - state);
        if (std::abs(state) < 1.e-20f)
            state = 0;
        return state;
    }
};
} // namespace dub
