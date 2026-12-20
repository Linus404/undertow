#pragma once
#include "mix.hpp"
#include "topology.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace dub {
using Stereo = std::array<float, 2>;
using Controls = std::array<float, 8>;
constexpr Controls initial{12.f / 375, .67f, .72f, .5f, .45f, .55f, .7f, .55f};
constexpr const char *labels[]{"Pre-delay", "Memory", "Scatter",   "Dry/Wet",
                               "Damping",   "Learn",  "Variation", "Tail"};
using Weights = std::array<float, 6>;
constexpr Weights factoryWeights = [] {
    Weights w{};
    for (int i = 0; i < 6; i++)
        w[i] = graph::nodes[22 + i / 3].in[i % 3].weight;
    return w;
}();
constexpr float rowLimit = .5278f;
struct LearningReport {
    unsigned windows = 0, accepted = 0;
    float before = 0, after = 0;
    bool active = false;
};
// A contribution is measured after resampling and multiplication by the weight.
// Its sign is instantaneous. RMS spans the complete display interval.
struct Value {
    float sample = 0, rms = 0;
};
struct Unit {
    std::array<Value, graph::fanIn> terms{};
    Value feedback{}, output{};
    float gain = 0, sum = 0;
    int delay = 0;
    float shiftedMix = 0, fade = 0;
    int priorDelay = 0;
    float tapA = 0, tapB = 0, blend = 0;
};
struct Trace {
    std::array<Unit, graph::count> units{};
    uint64_t sample = 0;
    int bin = 0;
    float rate = 0;
    Controls controls{};
    Weights weights = factoryWeights;
    LearningReport learning{};
    Stereo input{}, wet{};
    float dryRms = 0, wetRms = 0;
};

// Bounded single-producer/single-consumer mailbox. Slow UI drops traces,
// never stalls the audio callback. No shared memory between plug-in instances.
class Traces {
    static constexpr unsigned capacity = 64;
    std::array<Trace, capacity> frames{};
    alignas(64) std::atomic<unsigned> head{0}, tail{0};

  public:
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::atomic<bool> visible{false};
    void send(const Trace &t) noexcept {
        if (!visible.load(std::memory_order_relaxed))
            return;
        unsigned h = head.load(std::memory_order_relaxed);
        if (h - tail.load(std::memory_order_acquire) >= capacity)
            return;
        frames[h % capacity] = t;
        head.store(h + 1, std::memory_order_release);
    }
    bool pop(Trace &t) noexcept {
        unsigned r = tail.load(std::memory_order_relaxed);
        if (r == head.load(std::memory_order_acquire))
            return false;
        t = frames[r % capacity];
        tail.store(r + 1, std::memory_order_release);
        return true;
    }
};

// An engine is a wet-only stereo processor. The host adapter owns the dry
// path, event timing, persistence and editor. Only prepare may allocate.
class Engine {
  public:
    virtual ~Engine() = default;
    virtual void prepare(double rate) = 0;
    virtual void reset() noexcept = 0;
    virtual Weights learned() const noexcept = 0;
    virtual void restore(Weights w) noexcept = 0;
    virtual Stereo step(Stereo input, Controls controls, Traces &traces) noexcept = 0;
};
} // namespace dub
