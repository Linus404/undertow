#include <algorithm>
#include <atomic>
#include <clap/clap.h>
#include <clap/ext/remote-controls.h>
#include <clap/ext/tail.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>

#include "dsp/registry.hpp"
#ifdef _WIN32
#include "ui/editor_win32.hpp"
#else
#include "ui/editor.hpp"
#endif
#include <clap/ext/gui.h>
#include <clap/ext/timer-support.h>
namespace {
using namespace dub;
constexpr char id[] = "local.nn-dub.undertow";
constexpr unsigned count = initial.size();
const char *features[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_DELAY, nullptr};
const clap_plugin_descriptor_t desc = {
    CLAP_VERSION, id, "Undertow", "nn-dub", "", "", "", "2.4.1", "Three-layer recurrent echo",
    features};

struct Bank {
    clap_plugin_t plugin{};
    const clap_host_t *host = nullptr;
    std::unique_ptr<Engine> engine = makeEngine();
    std::unique_ptr<Editor> editor;
    Traces traces;
    // A main-thread preset request wins over a simultaneous audio update.
    // Audio skips a busy exchange and retries at the next block boundary.
    std::atomic_flag exchanging = ATOMIC_FLAG_INIT;
    Weights snapshot = factoryWeights;
    bool requested = false;
    void lock() {
        while (exchanging.test_and_set(std::memory_order_acquire)) {
        }
    }
    void unlock() { exchanging.clear(std::memory_order_release); }
    Weights saved() {
        std::lock_guard guard(*this);
        return snapshot;
    }
    void request(Weights w) {
        std::lock_guard guard(*this);
        snapshot = w;
        requested = true;
    }
    void exchange() {
        if (exchanging.test_and_set(std::memory_order_acquire))
            return;
        if (requested) {
            engine->restore(snapshot);
            requested = false;
        } else
            snapshot = engine->learned();
        unlock();
    }
    Controls smoothed = initial;
    float slew = .001f;
    std::array<std::atomic<int>, count> pending{};
    Controls parameters() const {
        Controls out{};
        for (unsigned i = 0; i < count; ++i)
            out[i] = values[i].load(std::memory_order_relaxed);
        return out;
    }
    uint32_t tailFrames = 0;
    std::atomic<double> values[count];
    Bank() {
        for (unsigned i = 0; i < count; ++i)
            values[i] = initial[i];
    }
};
using Plugin = const clap_plugin_t *;
Bank &bank(Plugin p) { return *static_cast<Bank *>(p->plugin_data); }

// Parameter events can arrive through either the process or flush callback.
// UI publishes one pending normalized value per control. Only the audio
// callback / flush emits CLAP parameter events back to the host.
void edits(Plugin p, const clap_output_events_t *out) {
    if (!out)
        return;
    auto &b = bank(p);
    for (unsigned i = 0; i < count; ++i) {
        int v = b.pending[i].exchange(0);
        if (!v)
            continue;
        clap_event_param_value_t ev{};
        ev.header.size = sizeof ev;
        ev.header.type = CLAP_EVENT_PARAM_VALUE;
        ev.param_id = i;
        ev.note_id = ev.port_index = ev.channel = ev.key = -1;
        ev.value = (v - 1) / 1000000.;
        ev.header.flags = CLAP_EVENT_IS_LIVE;
        if (out->try_push(out, &ev.header))
            b.values[i] = ev.value;
        else {
            int empty = 0;
            b.pending[i].compare_exchange_strong(empty, v);
        }
    }
}
void apply(Plugin p, const clap_input_events_t *events, const clap_output_events_t *out) {
    edits(p, out);
    if (!events)
        return;
    for (unsigned i = 0; i < events->size(events); ++i) {
        auto h = events->get(events, i);
        if (h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type != CLAP_EVENT_PARAM_VALUE ||
            h->size < sizeof(clap_event_param_value_t))
            continue;
        auto e = reinterpret_cast<const clap_event_param_value_t *>(h);
        if (e->param_id < count && std::isfinite(e->value))
            bank(p).values[e->param_id] = std::clamp(e->value, 0., 1.);
    }
}
const clap_plugin_params_t params = {
    [](Plugin) { return count; },
    [](Plugin, unsigned i, clap_param_info_t *info) {
        if (i >= count)
            return false;
        *info = {};
        info->id = i;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE;
        std::strcpy(info->name, labels[i]);
        info->max_value = 1;
        info->default_value = initial[i];
        return true;
    },
    [](Plugin p, clap_id i, double *out) {
        if (i >= count)
            return false;
        *out = bank(p).values[i];
        return true;
    },
    [](Plugin, clap_id i, double value, char *text, unsigned size) {
        if (i == 0)
            return std::snprintf(text, size, "%.1f ms", value * graph::maxDelayMs) > 0;
        return i < count && std::snprintf(text, size, "%.1f %%", value * 100) > 0;
    },
    [](Plugin, clap_id i, const char *text, double *value) {
        char *end = nullptr;
        *value = std::strtod(text, &end) / (i == 0 ? graph::maxDelayMs : 100.);
        return i < count && end != text && *value >= 0 && *value <= 1;
    },
    apply};
const clap_plugin_remote_controls_t remote = {
    [](Plugin) { return 1u; },
    [](Plugin, unsigned i, clap_remote_controls_page_t *page) {
        if (i)
            return false;
        *page = {};
        std::strcpy(page->page_name, "Layers");
        for (auto &id : page->param_ids)
            id = CLAP_INVALID_ID;
        for (unsigned j = 0; j < count; ++j)
            page->param_ids[j] = j;
        return true;
    }};
const clap_plugin_audio_ports_t ports = {
    [](Plugin, bool) { return 1u; },
    [](Plugin, unsigned i, bool input, clap_audio_port_info_t *port) {
        if (i)
            return false;
        *port = {};
        port->id = 0;
        port->in_place_pair = 0;
        port->channel_count = 2;
        port->port_type = CLAP_PORT_STEREO;
        port->flags = CLAP_AUDIO_PORT_IS_MAIN;
        std::strcpy(port->name, input ? "Input" : "Output");
        return true;
    }};

using Snapshot = std::array<double, count + 1 + factoryWeights.size()>;
constexpr double stateTag = -2;

// CLAP streams can deliver short reads or writes. Validate the entire
// snapshot before changing any live control.
template <class Stream> bool transfer(const Stream *stream, Snapshot &snapshot) {
    auto bytes = reinterpret_cast<char *>(snapshot.data());
    size_t left = sizeof(snapshot);
    while (left) {
        int64_t n;
        if constexpr (requires { stream->read; })
            n = stream->read(stream, bytes, left);
        else
            n = stream->write(stream, bytes, left);
        // The live project stores the five original knobs. Only an exact
        // end at that boundary may use defaults for the appended fields.
        if constexpr (requires { stream->read; }) {
            if (n == 0 && left == sizeof(snapshot) - 6 * sizeof(double))
                return true;
        }
        if (n <= 0 || size_t(n) > left)
            return false;
        bytes += n;
        left -= n;
    }
    return true;
}
bool saveState(Plugin p, const clap_ostream_t *stream) {
    Snapshot data{stateTag};
    for (unsigned i = 0; i < count; i++)
        data[i + 1] = bank(p).values[i];
    auto w = bank(p).saved();
    std::copy(w.begin(), w.end(), data.begin() + 1 + count);
    return transfer(stream, data);
}
bool loadState(Plugin p, const clap_istream_t *stream) {
    Snapshot data{};
    std::copy(initial.begin(), initial.end(), data.begin() + 1);
    std::copy(factoryWeights.begin(), factoryWeights.end(), data.begin() + 1 + count);
    if (!transfer(stream, data) || data.front() != stateTag)
        return false;
    for (unsigned i = 1; i <= count; i++)
        if (!(data[i] >= 0 && data[i] <= 1))
            return false;
    Weights w{};
    for (int i = 0; i < 6; i++) {
        double v = data[1 + count + i];
        if (!(std::abs(v) <= rowLimit))
            return false;
        w[i] = v;
    }
    for (int i : {0, 3})
        if (std::abs(w[i]) + std::abs(w[i + 1]) + std::abs(w[i + 2]) > rowLimit + 1.e-6f)
            return false;
    for (unsigned i = 0; i < count; i++)
        bank(p).values[i] = data[i + 1];
    bank(p).request(w);
    return true;
}
const clap_plugin_state_t state = {saveState, loadState};
const clap_plugin_tail_t tail = {[](Plugin p) { return bank(p).tailFrames; }};
void tick(Plugin p) {
    auto &b = bank(p);
    if (!b.editor)
        return;
    b.editor->tick(
        b.traces, b.parameters(),
        [&b](unsigned i, float value) {
            b.pending[i] = 1 + int(std::round(value * 1000000));
            auto params = static_cast<const clap_host_params_t *>(
                b.host->get_extension(b.host, CLAP_EXT_PARAMS));
            if (params)
                params->request_flush(b.host);
            else
                b.host->request_process(b.host);
        },
        [&b] {
            b.request(factoryWeights);
            auto ext = static_cast<const clap_host_state_t *>(
                b.host->get_extension(b.host, CLAP_EXT_STATE));
            if (ext)
                ext->mark_dirty(b.host);
            b.host->request_process(b.host);
        });
}
const clap_plugin_timer_support_t timerExt = {[](Plugin p, clap_id) { tick(p); }};
#ifdef _WIN32
constexpr auto windowAPI = CLAP_WINDOW_API_WIN32;
auto parentHandle(const clap_window_t *win) { return static_cast<HWND>(win->win32); }
#else
constexpr auto windowAPI = CLAP_WINDOW_API_X11;
auto parentHandle(const clap_window_t *win) { return win->x11; }
#endif
bool supported(Plugin, const char *api, bool floating) {
    return api && !floating && !std::strcmp(api, windowAPI);
}
const clap_plugin_gui_t gui = {
    supported,
    [](Plugin, const char **api, bool *floating) {
        *api = windowAPI;
        *floating = false;
        return true;
    },
    [](Plugin p, const char *api, bool floating) {
        if (!supported(p, api, floating) || bank(p).editor)
            return false;
        try {
            bank(p).editor = std::make_unique<Editor>(bank(p).host);
            return true;
        } catch (...) {
            return false;
        }
    },
    [](Plugin p) {
        bank(p).traces.visible = false;
        bank(p).editor.reset();
    },
    [](Plugin, double) { return false; },
    [](Plugin, uint32_t *w, uint32_t *h) {
        *w = width;
        *h = height;
        return true;
    },
    [](Plugin) { return false; },
    [](Plugin, clap_gui_resize_hints_t *) { return false; },
    [](Plugin, uint32_t *, uint32_t *) { return false; },
    [](Plugin, uint32_t w, uint32_t h) { return w == width && h == height; },
    [](Plugin p, const clap_window_t *win) {
        try {
            return win && supported(p, win->api, false) && bank(p).editor &&
                   bank(p).editor->attach(parentHandle(win));
        } catch (...) {
            return false;
        }
    },
    [](Plugin, const clap_window_t *) { return false; },
    [](Plugin, const char *) {},
    [](Plugin p) {
        auto &b = bank(p);
        return b.editor && b.editor->show(true, b.traces);
    },
    [](Plugin p) {
        auto &b = bank(p);
        return b.editor && b.editor->show(false, b.traces);
    }};
const void *extension(Plugin, const char *key) {
    if (!strcmp(key, CLAP_EXT_GUI))
        return &gui;
    if (!strcmp(key, CLAP_EXT_TIMER_SUPPORT))
        return &timerExt;
    if (!strcmp(key, CLAP_EXT_TAIL))
        return &tail;
    if (!strcmp(key, CLAP_EXT_PARAMS))
        return &params;
    if (!strcmp(key, CLAP_EXT_REMOTE_CONTROLS) || !strcmp(key, CLAP_EXT_REMOTE_CONTROLS_COMPAT))
        return &remote;
    if (!strcmp(key, CLAP_EXT_AUDIO_PORTS))
        return &ports;
    if (!strcmp(key, CLAP_EXT_STATE))
        return &state;
    return nullptr;
}
// Respect sample offsets on automation events. No allocation or locking here.
clap_process_status process(Plugin p, const clap_process_t *block) {
    if (!block->audio_inputs_count || !block->audio_outputs_count)
        return CLAP_PROCESS_ERROR;
    auto &b = bank(p);
    b.exchange();
    const auto input = block->audio_inputs[0].data32;
    auto output = block->audio_outputs[0].data32;
    block->audio_outputs[0].constant_mask = 0;
    auto events = block->in_events;
    unsigned index = 0, total = events ? events->size(events) : 0;
    edits(p, block->out_events);
    Controls parameters = b.parameters();
    for (unsigned i = 0; i < block->frames_count; ++i) {
        while (index < total) {
            auto h = events->get(events, index);
            if (h->time > i)
                break;
            ++index;
            if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_PARAM_VALUE &&
                h->size >= sizeof(clap_event_param_value_t)) {
                auto e = reinterpret_cast<const clap_event_param_value_t *>(h);
                if (e->param_id < count && std::isfinite(e->value)) {
                    b.values[e->param_id] = std::clamp(e->value, 0., 1.);
                    parameters[e->param_id] = b.values[e->param_id].load();
                }
            }
        }
        for (unsigned j = 1; j < count; ++j) {
            if (j == 5) {
                b.smoothed[j] = parameters[j];
                continue;
            }
            float delta = parameters[j] - b.smoothed[j];
            b.smoothed[j] =
                std::abs(delta) < .00001f ? parameters[j] : b.smoothed[j] + b.slew * delta;
        }
        // The delay line crossfades tap changes internally.
        b.smoothed[0] = parameters[0];
        Stereo x{input[0][i], input[1][i]};
        auto wet = b.engine->step(x, b.smoothed, b.traces);
        Balance balance(b.smoothed[3]);
        for (int channel = 0; channel < 2; ++channel)
            output[channel][i] = balance.dry * x[channel] + balance.wet * wet[channel];
    }
    b.exchange();
    return CLAP_PROCESS_TAIL;
}
void reset(Plugin p) {
    auto &b = bank(p);
    b.exchange();
    b.smoothed = b.parameters();
    b.engine->reset();
}
bool activate(Plugin p, double rate, unsigned, unsigned) {
    if (!(rate >= 8000 && rate <= 768000))
        return false;
    auto &b = bank(p);
    try {
        b.engine->prepare(rate);
    } catch (...) {
        return false;
    }
    b.slew = 1 - std::exp(-1 / (.02 * rate));
    b.tailFrames = uint32_t(rate * 72);
    reset(p);
    return true;
}
const clap_plugin_factory_t factory = {
    [](const clap_plugin_factory_t *) { return 1u; },
    [](const clap_plugin_factory_t *, unsigned i) { return i ? nullptr : &desc; },
    [](const clap_plugin_factory_t *, const clap_host_t *host, const char *key) -> Plugin {
        if (strcmp(key, id))
            return nullptr;
        Bank *b;
        try {
            b = new Bank;
        } catch (...) {
            return nullptr;
        }
        b->host = host;
        if (!b)
            return nullptr;
        b->plugin = {&desc,
                     b,
                     [](Plugin) { return true; },
                     [](Plugin p) { delete &bank(p); },
                     activate,
                     [](Plugin) {},
                     [](Plugin) { return true; },
                     [](Plugin) {},
                     reset,
                     process,
                     extension,
                     tick};
        return &b->plugin;
    }};
} // namespace
extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION, [](const char *) { return true; }, []() {},
    [](const char *key) -> const void * {
        return !strcmp(key, CLAP_PLUGIN_FACTORY_ID) ? &factory : nullptr;
    }};
