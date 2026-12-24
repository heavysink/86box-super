/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef EMU88_MODULE_H
#define EMU88_MODULE_H
#include <stdint.h>

#define EMU88_EXT_MODULE "net.86box.88emu.module/1"

struct clap_plugin;

typedef struct emu88_screen {
    uint32_t leds;
    char     text[21];             /* CM-32L / CM-32LN */
    uint8_t  ddram[80], cgram[64]; /* SC-155 series */
    uint8_t  dots[324 * 80 / 8];  /* packed rows, low bit first */
    uint8_t  segments[25];         /* SC-880 */
} emu88_screen_t;

/* Render thread only, between process calls. Faders are ten-bit ADC values. */
typedef struct emu88_module {
    void (*set_controls)(const struct clap_plugin *, uint64_t buttons, int delta, const uint16_t faders[9]);
    int  (*get_display)(const struct clap_plugin *, emu88_screen_t *);
} emu88_module_t;
#endif
