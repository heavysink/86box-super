/* Test discovery and plugin startup without a plugin or private ROMs. */
#include "../../src/sound/midi_soundcanvas.c"
#undef NUM_MODELS
#include "../../src/sound/midi_88emu.c"

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%d: %s\n", __LINE__, #e); return 1; } } while (0)

static char loaded_path[512];
static int fast_forward, wakeups;
int runctl_fast_forwarding(void) { return fast_forward; }
void thread_set_event(event_t *event) { (void) event; wakeups++; }
void always_log(const char *fmt, ...) {}

clap_host_instance_t *
clap_host_load_plugin(const char *library, const char *id)
{
    const char *path = getenv("EMU88_ROM_PATH");
    snprintf(loaded_path, sizeof(loaded_path), "%s", path ? path : "");
    return NULL; /* Even a failed load must restore the previous search path. */
}

int
main(void)
{
    for (int i = 0; i < 3; ++i) {
        soundcanvas_poll();
        emu88_poll();
    }
    CHECK(atomic_load(&scdev.render_requests) == 3);
    CHECK(atomic_load(&emu88dev.render_requests) == 3);

    CHECK(wakeups == 2);
    atomic_store(&scdev.render_requests, 0);
    atomic_store(&emu88dev.render_requests, 0);

    /* Stall both renderers until after fast-forward ends. */
    fast_forward = 1;
    for (int i = 0; i < 3000; ++i) {
        soundcanvas_poll();
        emu88_poll();
    }
    fast_forward = 0;
    CHECK(atomic_load(&scdev.render_requests) == 1);
    CHECK(atomic_load(&emu88dev.render_requests) == 1);
    CHECK(wakeups == 4);
    soundcanvas_poll();
    emu88_poll();
    CHECK(atomic_load(&scdev.render_requests) == 2);
    CHECK(atomic_load(&emu88dev.render_requests) == 2);

    clap_plugin_info_t plugin = { .name = "SC-55 v1.21" };
    clap_outputs_t outputs = { 0 };
    collect_outputs(&plugin, &outputs);
    CHECK(outputs.soundcanvas == (1 | (1 << 4)));
    for (int i = 0; i < (int) (sizeof(sc_models) / sizeof(sc_models[0])); ++i) {
        sc_find_t find = { .model = i };
        CHECK(find_sc_plugin(&plugin, &find) == (i == 3));
    }
    strcpy(plugin.name, "SC-55mk2 v1.01");
    CHECK(sc_model_mask(&plugin) == (1 | (1 << 6)));
    strcpy(plugin.id, EMU88_ID_PREFIX "sc55");
    CHECK(!sc_model_mask(&plugin));

    unsetenv("EMU88_ROM_PATH");
    emu88_load("", "", "/first");
    CHECK(!strcmp(loaded_path, "/first"));
    CHECK(!getenv("EMU88_ROM_PATH"));
    setenv("EMU88_ROM_PATH", "/original", 1);
    emu88_load("", "", "/second");
    CHECK(!strcmp(loaded_path, "/second"));
    emu88_load("", "", "");
    CHECK(!strcmp(loaded_path, "/original"));
    return 0;
}
