/* Optional integration test with a locally built plugin and MT-32 1.07 ROMs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <86box/midi_lcd.h>
#include "clap_host.h"
#include "emu88_mt32.h"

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

int
main(void)
{
    const char *plugin = getenv("EMU88_MT32_PLUGIN");
    if (!plugin || !*plugin)
        return 77;
    return run(plugin, MT32_BOOT_TEST, "TEST MODE") ||
           run(plugin, MT32_BOOT_VERSION, "ver1.07") ||
           run(plugin, 0, "vol:100");
}
