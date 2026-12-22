/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Definitions for the LCD of the current MIDI output device.
 *
 * Authors: Andreas Zdziarstek, <https://github.com/gmcn42>
 *
 *          Copyright 2026 Andreas Zdziarstek.
 */
#ifndef EMU_MIDI_LCD_H
#define EMU_MIDI_LCD_H

#include <stdint.h>

#define MIDI_LCD_NONE 0
#define MIDI_LCD_MT32 1
#define MIDI_LCD_SC55 2
#define MIDI_LCD_SC55MK2 3
#define MIDI_LCD_MT32_PANEL 4
#define MIDI_LCD_SC55_PANEL 5
#define MIDI_LCD_SC155MK2 6
#define MIDI_LCD_JV880 7
#define MIDI_LCD_JV880_PANEL 8
#define MIDI_LCD_MC80EX 9
#define MIDI_LCD_MC80EX_LCD 10
#define MIDI_LCD_SC_PANEL(t) ((t) == MIDI_LCD_SC55MK2 || (t) == MIDI_LCD_SC55_PANEL || (t) == MIDI_LCD_SC155MK2)
#define MIDI_LCD_HAS_PANEL(t) (MIDI_LCD_SC_PANEL(t) || (t) == MIDI_LCD_MT32_PANEL || (t) == MIDI_LCD_JV880_PANEL || (t) == MIDI_LCD_MC80EX)

#define SC155_SLIDERS 9

/* Bit positions in the MT-32's two rows of switches, as scanned by 88emu. */
enum {
    MT32_PART1, MT32_PART2, MT32_PART3, MT32_GROUP, MT32_VOLUME,
    MT32_PART4 = 8, MT32_PART5, MT32_RHYTHM, MT32_SOUND, MT32_MASTER
};

#define MT32_BOOT_TEST    ((1u << MT32_PART3) | (1u << MT32_VOLUME))
#define MT32_BOOT_VERSION ((1u << MT32_PART4) | (1u << MT32_RHYTHM) | (1u << MT32_MASTER))

/* Size of the MT-32 LCD image. */
#define MIDI_LCD_MT32_WIDTH  1016
#define MIDI_LCD_MT32_HEIGHT 152

/* Size of the SC-55 LCD image. */
#define MIDI_LCD_SC55_WIDTH  741
#define MIDI_LCD_SC55_HEIGHT 268

typedef struct midi_lcd_t {
    int      type;      /* MIDI_LCD_*, NONE when the device has no LCD */
    uint32_t serial;    /* changes whenever the contents change */
    char     text[21];  /* MT-32: 20 characters plus terminator */
    int      led;       /* MT-32: MIDI MESSAGE. SC-55mkII: ALL and MUTE. */
    int      cursor;    /* JV-880: controller address, -1 if hidden */
    int      on;        /* LCD enabled */
    int      mt32_bootable; /* Firmware accepts power-on chords */
    int      knob;      /* physical position, 0-100 */
    uint8_t  ddram[80]; /* SC-55: LCD controller display data RAM */
    uint8_t  cgram[64]; /* SC-55: LCD controller character generator RAM */
} midi_lcd_t;

#ifdef __cplusplus
extern "C" {
#endif

/* Set only while emulation is paused for a synchronous MIDI restart. */
extern uint32_t midi_mt32_boot_buttons;

/* Called by the MIDI output devices, from any thread. */
extern void midi_lcd_set_type(int type);
extern void midi_lcd_set_mt32_panel(int bootable);
extern void midi_lcd_set_mt32(const char *text, int led, int on);
extern void midi_lcd_set_chars(int on, const uint8_t *ddram, const uint8_t *cgram, int leds, int cursor);
extern void midi_lcd_set_slider(unsigned index, int value);
extern void midi_lcd_get_sliders(uint16_t *values);

/* Ignore input from a previous device while the UI is catching up. */
extern void     midi_lcd_set_controls(int type, uint32_t buttons, int knob);
/* SC-155mkII supplies its current ADC positions, other panels pass NULL. */
extern uint32_t midi_lcd_read_controls(int *knob, uint16_t *sliders);
extern uint32_t midi_lcd_read_jv880(int *delta);
/* 88emu scans the switches and accepts relative motion in 32nds of travel. */
extern uint32_t midi_lcd_read_mt32_firmware(int *delta);
static inline int midi_mt32_detent(int knob) { return (knob * 32 + 50) / 100; }

/* Copies the current state, for the UI. */
extern void midi_lcd_get(midi_lcd_t *lcd);

/* Draw the MT-32 LCD into buf (0xffRRGGBB pixels, stride in pixels). The
   empty panel is slow to draw: render it once (on = 0 draws the LCD switched
   off), then copy it and draw the text on the copy. text holds up to 20
   characters as munt reports them. */
extern void midi_lcd_mt32_render_glass(uint32_t *buf, int stride, int on);
extern void midi_lcd_mt32_render_text(uint32_t *buf, int stride, const char *text);

/* Draw the SC-55 LCD from the controller state in lcd into buf (0xffRRGGBB
   pixels, stride in pixels). */
extern void midi_lcd_sc55_render(uint32_t *buf, int stride, const midi_lcd_t *lcd);

#ifdef __cplusplus
}
#endif

#endif /* EMU_MIDI_LCD_H */
