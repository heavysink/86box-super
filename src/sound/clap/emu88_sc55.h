/* SPDX-License-Identifier: GPL-2.0-or-later
 * Shared with the Gearmulator patch in tools/. Both calls run on the render
 * thread, between process calls. The button bits are the SC-55 switch matrix. */
#ifndef EMU88_SC55_H
#define EMU88_SC55_H

#include <stdint.h>

#define EMU88_EXT_SC55 "net.86box.88emu.sc55/1"

struct clap_plugin;

typedef struct emu88_sc55_panel {
    void (*set_buttons)(const struct clap_plugin *plugin, uint32_t buttons);
    /* Returns display enable. LEDs are ALL (bit 0) and MUTE (bit 1). */
    int (*get_display)(const struct clap_plugin *plugin, uint8_t ddram[80], uint8_t cgram[64], uint32_t *leds);
} emu88_sc55_panel_t;

#endif
