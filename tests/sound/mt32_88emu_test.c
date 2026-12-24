/* Plugin discovery needs no ROMs. Firmware integration tests use local Roland ROMs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <86box/midi_lcd.h>
#include "clap_host.h"
#include "emu88_mt32.h"
#include "emu88_module.h"

void pclog(const char *fmt, ...) { (void) fmt; }

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%d: %s [%s] %s\n", __LINE__, #e, text, clap_host_last_error()); return 1; } } while (0)

static int
run(const char *path, uint32_t chord, const char *expected)
{
    const clap_plugin_t *plugin;
    clap_event_list_t events;
    char text[21] = { 0 };
    int led = 0, audio = 0;
    clap_host_instance_t *host = clap_host_load_plugin(path, "com.theusualsuspects.88emuclapheadless.mt321x");
    CHECK(host);
    const emu88_mt32_panel_t *panel = clap_host_get_extension(host, EMU88_EXT_MT32_BOOT, &plugin);
    CHECK(panel);
    CHECK(clap_host_get_extension(host, EMU88_EXT_MT32, &plugin));
    if (chord)
        panel->set_controls(plugin, chord, 0);
    CHECK(clap_host_activate(host, 48000));
    clap_event_list_init(&events);
    for (int i = 0; i < 60; ++i) {
        float left[480], right[480];
        if (!chord) {
            if (i == 10)
                panel->set_controls(plugin, 1u << MT32_PART1, 0);
            if (i == 16)
                panel->set_controls(plugin, 0, 0);
            if (i == 25)
                panel->set_controls(plugin, 0, -16);
            if (i == 40) {
                const uint8_t note[] = { 0x91, 60, 108 };
                clap_event_list_add_midi(&events, note, sizeof(note), 0, 0);
            }
        }
        clap_host_process(host, left, right, 480, &events);
        CHECK(panel->get_display(plugin, text, &led));
        if (i == 9)
            CHECK(strstr(text, expected));
        if (!chord && i == 39)
            CHECK(text[0] == '1' && strstr(text, "vol> 49") && !led);
        if (i >= 40)
            for (int j = 0; j < 480; ++j)
                audio |= left[j] > 0.001f || right[j] > 0.001f;
    }
    if (!chord)
        CHECK(led && audio);
    clap_event_list_free(&events);
    clap_host_destroy(host);
    return 0;
}

static int
run_module(const char *path, const char *model)
{
    const clap_plugin_t *plugin;
    clap_event_list_t events;
    char id[128], text[21] = { 0 };
    snprintf(id, sizeof(id), "com.theusualsuspects.88emuclapheadless.%s", model);
    clap_host_instance_t *host = clap_host_load_plugin(path, id);
    CHECK(host && clap_host_activate(host, 48000));
    const emu88_module_t *panel = clap_host_get_extension(host, EMU88_EXT_MODULE, &plugin);
    CHECK(panel);
    clap_event_list_init(&events);
    float left[480], right[480];
    uint16_t faders[9] = { 0 };
    emu88_screen_t screen, previous;
    const int jv = !strcmp(model, "nu10b");
    const int sc8850 = !strcmp(model, "sc8850");
    const int keys[] = { 0, 25, 31, 2, 25 };
    const char *parts[] = { " 01", " 02", " 08", NULL, " 10" };
    const int cursor[] = { 0, 19, 28, 25 };
    const int steps = sc8850 ? 3 : jv ? 4 : 5;
    for (int i = 0; i < steps; ++i) {
        if (sc8850 && i)
            /* PART right, then one VALUE detent. */
            panel->set_controls(plugin, i == 1 ? 1u << 2 : 0, i == 2, faders);
        else if (i)
            panel->set_controls(plugin, UINT64_C(1) << (jv ? cursor[i] : keys[i]), 0, faders);
        for (int block = 0; block < (i ? 20 : 600); ++block) {
            if (block == 6)
                panel->set_controls(plugin, 0, 0, faders);
            clap_host_process(host, left, right, 480, &events);
        }
        CHECK(panel->get_display(plugin, &screen));
        if (sc8850) {
            if (i)
                CHECK(memcmp(previous.dots, screen.dots, 160 * 64 / 8));
            previous = screen;
        } else if (!jv) {
            memcpy(text, screen.ddram, 20);
            if (parts[i])
                CHECK(!strncmp(text, parts[i], 3));
        } else if (i == 1)
            previous = screen;
        else if (i >= 2) {
            /* MIDI page has two fields. Only their cursor underline moves. */
            int changed = 0;
            for (size_t j = 0; j < sizeof(screen.dots); ++j)
                changed += __builtin_popcount(previous.dots[j] ^ screen.dots[j]);
            CHECK(changed == (i == 2 ? 10 : 0));
        }
    }
    clap_event_list_free(&events);
    clap_host_destroy(host);
    return 0;
}

int
main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--scan")) {
        clap_plugin_info_t *infos = NULL;
        int count = 0, found = 0;
        clap_host_enumerate_plugins(argv[2], &infos, &count);
        for (int i = 0; i < count; ++i)
            found |= !strcmp(infos[i].id, "com.theusualsuspects.88emuclapheadless.sc8820");
        free(infos);
        if (!found)
            fprintf(stderr, "SC-8820 missing from %s\n", argv[2]);
        return !found;
    }
    if (argc == 2) {
        const char *path = getenv("EMU88_MODULE_PLUGIN");
        return path && *path ? run_module(path, argv[1]) : 77;
    }
    const char *plugin = getenv("EMU88_MT32_PLUGIN");
    if (!plugin || !*plugin)
        return 77;
    return run(plugin, MT32_BOOT_TEST, "TEST MODE") ||
           run(plugin, MT32_BOOT_VERSION, "ver1.07") ||
           run(plugin, 0, "vol:100");
}
