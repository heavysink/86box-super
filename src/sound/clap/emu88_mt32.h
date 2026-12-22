/* SPDX-License-Identifier: GPL-2.0-or-later
 * Shared with the 88emu headless plugin. Run between audio process calls. */
#ifndef EMU88_MT32_H
#define EMU88_MT32_H

#include <stdint.h>

#define EMU88_EXT_MT32 "net.86box.88emu.mt32/1"
/* Same layout. Before activation, set_controls holds a chord through power-on. */
#define EMU88_EXT_MT32_BOOT "net.86box.88emu.mt32/2"

struct clap_plugin;

typedef struct emu88_mt32_panel {
    /* LA board switch matrix and relative movement in 32nds of knob travel. */
    void (*set_controls)(const struct clap_plugin *plugin, uint32_t buttons, int detents);
    int (*get_display)(const struct clap_plugin *plugin, char text[21], int *led);
} emu88_mt32_panel_t;

#endif
