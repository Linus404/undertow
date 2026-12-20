// Minimal X11 host. Verify embedding, GUI-to-host parameter flush, state
// persistence and repeated destruction with no Bitwig installation required.
#include <X11/Xlib.h>
#include <cassert>
#include <clap/clap.h>
#include <clap/ext/remote-controls.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <vector>
int main() {
    auto lib = dlopen("./Undertow.clap", RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        puts(dlerror());
        return 1;
    }
    auto entry = (const clap_plugin_entry_t *)dlsym(lib, "clap_entry");
    assert(entry && entry->init("./Undertow.clap"));
    auto factory = (const clap_plugin_factory_t *)entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    clap_host_t host{CLAP_VERSION,
                     nullptr,
                     "Test host",
                     "",
                     "",
                     "1",
                     [](const clap_host_t *, const char *) -> const void * { return nullptr; },
                     [](const clap_host_t *) {},
                     [](const clap_host_t *) {},
                     [](const clap_host_t *) {}};
    auto p = factory->create_plugin(factory, &host, factory->get_plugin_descriptor(factory, 0)->id);
    assert(p && p->init(p) && p->activate(p, 48000, 1, 1024));
    auto gui = (const clap_plugin_gui_t *)p->get_extension(p, CLAP_EXT_GUI);
    auto params = (const clap_plugin_params_t *)p->get_extension(p, CLAP_EXT_PARAMS);
    auto state = (const clap_plugin_state_t *)p->get_extension(p, CLAP_EXT_STATE);
    auto d = XOpenDisplay(nullptr);
    assert(d);
    auto root = DefaultRootWindow(d);
    Window parent = XCreateSimpleWindow(d, root, 0, 0, 1120, 734, 0, 0, 0);
    XMapWindow(d, parent);
    XSync(d, false);
    clap_window_t w{};
    w.api = CLAP_WINDOW_API_X11;
    w.x11 = parent;
    std::vector<char> data;
    clap_ostream_t os{&data, [](auto *s, const void *ptr, uint64_t n) -> int64_t {
                          auto b = (const char *)ptr;
                          auto &v = *(std::vector<char> *)s->ctx;
                          v.insert(v.end(), b, b + n);
                          return n;
                      }};
    assert(state->save(p, &os));
    // Exercise short reads and truncated snapshots before testing GUI edits.
    auto restore = [&](const std::vector<char> &bytes) {
        struct Cursor {
            const std::vector<char> &bytes;
            size_t at = 0;
        } cursor{bytes};
        clap_istream_t stream{&cursor, [](auto *s, void *dst, uint64_t n) -> int64_t {
                                  auto &c = *static_cast<Cursor *>(s->ctx);
                                  if (n > 3)
                                      n = 3;
                                  if (n > c.bytes.size() - c.at)
                                      n = c.bytes.size() - c.at;
                                  std::memcpy(dst, c.bytes.data() + c.at, n);
                                  c.at += n;
                                  return n;
                              }};
        return state->load(p, &stream);
    };
    auto pages = static_cast<const clap_plugin_remote_controls_t *>(
        p->get_extension(p, CLAP_EXT_REMOTE_CONTROLS));
    clap_remote_controls_page_t page{};
    assert(pages && pages->get(p, 0, &page) && !strcmp(page.page_name, "Layers"));
    const char *names[] = {"Pre-delay", "Memory", "Scatter",   "Dry/Wet",
                           "Damping",   "Learn",  "Variation", "Tail"};
    assert(params->count(p) == 8);
    for (unsigned j = 0; j < 8; j++) {
        clap_param_info_t info{};
        assert(params->get_info(p, j, &info) && !strcmp(info.name, names[j]) &&
               info.id == page.param_ids[j]);
    }
    char display[32];
    double ms;
    assert(params->value_to_text(p, 0, 1, display, sizeof display) && !strcmp(display, "375.0 ms"));
    assert(params->text_to_value(p, 0, "187.5 ms", &ms) && ms == .5);
    double before, v;
    assert(params->get_value(p, 1, &before));
    std::vector<char> project(data.begin(), data.begin() + 6 * sizeof(double));
    assert(restore(project) && params->get_value(p, 5, &v) && v > .54 && v < .56);
    auto truncated = data;
    truncated.pop_back();
    assert(!restore(truncated) && params->get_value(p, 1, &v) && v == before);
    assert(restore(data));
    // Train under the actual CLAP process callback. A saved preset must
    // replay the same learned weights after a factory-state round trip.
    float left[480]{}, right[480]{}, outL[480]{}, outR[480]{};
    float *src[] = {left, right}, *dst[] = {outL, outR};
    clap_audio_buffer_t audioIn{}, audioOut{};
    audioIn.data32 = src;
    audioOut.data32 = dst;
    audioIn.channel_count = audioOut.channel_count = 2;
    clap_process_t block{};
    block.audio_inputs = &audioIn;
    block.audio_outputs = &audioOut;
    block.audio_inputs_count = block.audio_outputs_count = 1;
    block.frames_count = 480;
    assert(p->start_processing(p));
    for (int k = 0; k < 300; ++k) {
        for (int i = 0; i < 480; ++i) {
            int t = k * 480 + i;
            left[i] = k % 48 < 12 ? .2f * std::sin(.043 * t) : 0;
            right[i] = k % 48 < 12 ? .2f * std::sin(.072 * t) : 0;
        }
        assert(p->process(p, &block) != CLAP_PROCESS_ERROR);
    }
    p->stop_processing(p);
    std::vector<char> trained, again;
    os.ctx = &trained;
    assert(state->save(p, &os) && trained != data);
    assert(restore(data));
    p->reset(p);
    assert(restore(trained));
    p->reset(p);
    os.ctx = &again;
    assert(state->save(p, &os) && trained == again);
    assert(restore(data));
    for (int pass = 0; pass < 3; pass++) {
        assert(gui->create(p, w.api, false) && gui->set_parent(p, &w) && gui->show(p));
        p->on_main_thread(p);
        Window r, par, *children;
        unsigned count;
        assert(XQueryTree(d, parent, &r, &par, &children, &count) && count == 1);
        XEvent e{};
        e.xbutton.window = children[0];
        e.xbutton.type = ButtonPress;
        e.xbutton.button = 1;
        e.xbutton.x = 32;
        e.xbutton.y = 118;
        XSendEvent(d, children[0], False, ButtonPressMask, &e);
        XSync(d, false);
        p->on_main_thread(p);
        clap_output_events_t out{nullptr, [](auto *, auto *) { return true; }};
        params->flush(p, nullptr, &out);
        double v;
        assert(params->get_value(p, 0, &v) && v == 0);
        assert(restore(data) && params->get_value(p, 0, &v) && v > .031 && v < .033);
        XFree(children);
        gui->hide(p);
        gui->destroy(p);
    }
    XDestroyWindow(d, parent);
    XCloseDisplay(d);
    p->deactivate(p);
    p->destroy(p);
    entry->deinit();
    dlclose(lib);
    puts("GUI embed, parameter flush, state round trip and teardown passed.");
}
