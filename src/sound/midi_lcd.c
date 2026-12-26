/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          State of the LCD of the current MIDI output device.
 *
 *          The device updates it from its render thread, the UI copies it
 *          out to draw the LCD, so neither waits on the other for long.
 *
 * Authors: Andreas Zdziarstek, <https://github.com/gmcn42>
 *
 *          Copyright 2026 Andreas Zdziarstek.
 */
#include <limits.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <86box/midi_lcd.h>

uint32_t midi_mt32_boot_buttons;

static atomic_flag lcd_lock = ATOMIC_FLAG_INIT;
static midi_lcd_t  lcd_state;
static uint64_t    held, changed[2];
static int         panel_gain = 100, encoder_volume = 100;
static uint16_t    sliders[SC155_SLIDERS];

/* A switch changes the meaning of the next turn. Only combine turns
   between switch edges, including while the VM is paused. */
#define PANEL_QUEUE_SIZE 64
static struct {
    uint64_t buttons;
    int      knob; /* JV-880/SC-8850 relative steps, MT-32 absolute position */
    uint16_t sliders[SC155_SLIDERS]; /* positions before this switch edge */
} panel_queue[PANEL_QUEUE_SIZE];
static unsigned panel_head, panel_count;
static struct {
    uint64_t buttons;
    int      position, target, wait, fader_wait;
} firmware;

static void
lcd_acquire(void)
{
    while (atomic_flag_test_and_set_explicit(&lcd_lock, memory_order_acquire))
        ;
}

static void
lcd_release(void)
{
    atomic_flag_clear_explicit(&lcd_lock, memory_order_release);
}

static void
set_type(int type, int bootable)
{
    lcd_acquire();
    if (type == MIDI_LCD_MV30 || lcd_state.type == MIDI_LCD_MV30)
        for (unsigned i = 0; i < SC155_SLIDERS; i++)
            sliders[i] = type == MIDI_LCD_MV30 ? 1023 : 0;
    lcd_state.type = type;
    lcd_state.mt32_bootable = bootable;
    /* Host gain survives device resets. The MT-32 selector follows the freshly booted synth. */
    lcd_state.knob = MIDI_LCD_GAIN_KNOB(type) ? panel_gain : MIDI_LCD_ENCODER(type) ? 0 : 100;
    lcd_state.cursor = -1;
    memset(lcd_state.segments, 0, sizeof(lcd_state.segments));
    memset(lcd_state.dots, 0, sizeof(lcd_state.dots));
    held = 0;
    memset(changed, 0, sizeof(changed));
    panel_head = panel_count = 0;
    memset(&firmware, 0, sizeof(firmware));
    firmware.position = firmware.target = MIDI_LCD_ENCODER(type) ? 0 : 32;
    lcd_state.serial++;
    memset(lcd_state.text, 0, sizeof(lcd_state.text));
    lcd_state.led = 0;
    lcd_state.on  = 0;
    memset(lcd_state.ddram, ' ', sizeof(lcd_state.ddram));
    memset(lcd_state.cgram, 0, sizeof(lcd_state.cgram));
    lcd_release();
}

void
midi_lcd_set_type(int type)
{
    set_type(type, 0);
}

void
midi_lcd_set_mt32_panel(int bootable)
{
    set_type(MIDI_LCD_MT32_PANEL, bootable);
}

void
midi_lcd_set_mt32(const char *text, int led, int on)
{
    lcd_acquire();
    if (lcd_state.led != led || lcd_state.on != on || (text && strncmp(lcd_state.text, text, 20))) {
        if (text)
            strncpy(lcd_state.text, text, sizeof(lcd_state.text) - 1);
        lcd_state.led = led;
        lcd_state.on = on;
        lcd_state.serial++;
    }
    lcd_release();
}

/* Called after every render block: count only real changes, so the UI
   redraws only then. */
void
midi_lcd_set_chars(int on, const uint8_t *ddram, const uint8_t *cgram, int leds, int cursor)
{
    lcd_acquire();
    if (lcd_state.on != on || lcd_state.led != leds || lcd_state.cursor != cursor
        || memcmp(lcd_state.ddram, ddram, sizeof(lcd_state.ddram))
        || memcmp(lcd_state.cgram, cgram, sizeof(lcd_state.cgram))) {
        lcd_state.on = on;
        lcd_state.led = leds;
        lcd_state.cursor = cursor;
        memcpy(lcd_state.ddram, ddram, sizeof(lcd_state.ddram));
        memcpy(lcd_state.cgram, cgram, sizeof(lcd_state.cgram));
        lcd_state.serial++;
    }
    lcd_release();
}

void
midi_lcd_set_graphic(int on, const uint8_t *dots, unsigned bytes, const uint8_t *segments, int leds)
{
    if (!dots || bytes > sizeof(lcd_state.dots))
        return;
    lcd_acquire();
    if (lcd_state.on != on || lcd_state.led != leds || memcmp(lcd_state.dots, dots, bytes)
        || (segments && memcmp(lcd_state.segments, segments, sizeof(lcd_state.segments)))) {
        lcd_state.on = on;
        lcd_state.led = leds;
        memcpy(lcd_state.dots, dots, bytes);
        if (segments)
            memcpy(lcd_state.segments, segments, sizeof(lcd_state.segments));
        lcd_state.serial++;
    }
    lcd_release();
}

/* Panels with a separate volume pot and VALUE encoder. */
void
midi_lcd_set_encoder_volume(int volume)
{
    lcd_acquire();
    if (MIDI_LCD_ENCODER(lcd_state.type))
        encoder_volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    lcd_release();
}

int
midi_lcd_encoder_volume(void)
{
    lcd_acquire();
    int volume = encoder_volume;
    lcd_release();
    return volume;
}

void
midi_lcd_set_slider(unsigned index, int value)
{
    lcd_acquire();
    if (((MIDI_LCD_SC155_PANEL(lcd_state.type) && index < SC155_SLIDERS)
         || (lcd_state.type == MIDI_LCD_MV30 && index < 8)) && value >= 0 && value <= 1023)
        sliders[index] = value;
    lcd_release();
}

void
midi_lcd_get_sliders(uint16_t *values)
{
    lcd_acquire();
    memcpy(values, sliders, sizeof(sliders));
    lcd_release();
}

static void
queue_controls(int type, uint64_t buttons, int knob)
{
    unsigned tail = (panel_head + panel_count + PANEL_QUEUE_SIZE - 1) % PANEL_QUEUE_SIZE;
    int value = knob;
    int combine = panel_count && buttons == held;
    if (MIDI_LCD_ENCODER(type)) {
        value = knob - lcd_state.knob;
        if (value > 50 || value < -50)
            value += value > 0 ? -100 : 100;
        if (combine) {
            /* Keep reversals separate even if the dial returns to its starting point. */
            int pending = panel_queue[tail].knob;
            int64_t sum = (int64_t) pending + value;
            if (sum < INT_MIN || sum > INT_MAX || (pending && (pending < 0) != (value < 0)))
                combine = 0;
            else
                value = (int) sum;
        }
    }
    /* On overflow retain the latest state, especially releases. */
    if (!combine && panel_count < PANEL_QUEUE_SIZE) {
        tail = (panel_head + panel_count) % PANEL_QUEUE_SIZE;
        panel_count++;
    }
    panel_queue[tail].buttons = buttons;
    panel_queue[tail].knob = value;
    if (MIDI_LCD_SC155_PANEL(type))
        memcpy(panel_queue[tail].sliders, sliders, sizeof(sliders));
}

void
midi_lcd_set_controls(int type, uint64_t buttons, int knob)
{
    lcd_acquire();
    if (lcd_state.type == type && MIDI_LCD_HAS_PANEL(type)) {
        int max = MIDI_LCD_ENCODER(type) ? 99 : 100;
        knob = knob < 0 ? 0 : knob > max ? max : knob;
        int gain_knob = MIDI_LCD_GAIN_KNOB(type);
        if (gain_knob)
            panel_gain = knob;
        if (buttons != held || (!gain_knob && knob != lcd_state.knob))
            queue_controls(type, buttons, knob);
        held = buttons;
        lcd_state.knob = knob;
    }
    lcd_release();
}

static uint64_t
next_controls(int *knob)
{
    if (panel_count) {
        uint64_t buttons = panel_queue[panel_head].buttons;
        *knob = panel_queue[panel_head].knob;
        panel_head = (panel_head + 1) % PANEL_QUEUE_SIZE;
        panel_count--;
        return buttons;
    }
    *knob = lcd_state.knob;
    return held;
}

/* SC-155mkII scans the switches and ADC separately. Leave 90 ms between them. */
#define SC155_SETTLE_BLOCKS 9

static uint64_t
read_sound_canvas(int *volume, uint16_t *values)
{
    uint64_t edges = 0;
    for (;;) {
        const uint16_t *target = panel_count ? panel_queue[panel_head].sliders : sliders;
        if (values && memcmp(values, target, sizeof(sliders))) {
            if (!firmware.fader_wait) {
                memcpy(values, target, sizeof(sliders));
                firmware.wait = SC155_SETTLE_BLOCKS;
            }
            break;
        }
        if (!panel_count || firmware.wait)
            break;
        /* Keep chords together, but hold each press and release for three scans. */
        uint64_t diff = firmware.buttons ^ panel_queue[panel_head].buttons;
        if (diff & (edges | changed[0] | changed[1]))
            break;
        edges |= diff;
        firmware.buttons = next_controls(volume);
        firmware.fader_wait = SC155_SETTLE_BLOCKS;
    }
    changed[1] = changed[0];
    changed[0] = edges;
    if (firmware.wait)
        firmware.wait--;
    if (firmware.fader_wait)
        firmware.fader_wait--;
    *volume = panel_gain;
    return firmware.buttons;
}

uint64_t
midi_lcd_read_controls(int *knob, uint16_t *values)
{
    lcd_acquire();
    uint64_t buttons;
    if (MIDI_LCD_YAMAHA(lcd_state.type)) {
        /* Let the MU firmware debounce each matrix state for 100 ms. */
        if (!firmware.wait && panel_count) {
            firmware.buttons = next_controls(knob);
            firmware.wait = 10;
        }
        if (firmware.wait)
            firmware.wait--;
        buttons = firmware.buttons;
        *knob = lcd_state.knob;
    } else
        buttons = MIDI_LCD_GAIN_KNOB(lcd_state.type) ? read_sound_canvas(knob, values) : next_controls(knob);
    lcd_release();
    return buttons;
}

static uint64_t
read_firmware(int *delta, int relative)
{
    lcd_acquire();
    *delta = 0;
    if (firmware.wait) {
        firmware.wait--;
    } else {
        if (firmware.position == firmware.target && panel_count) {
            int knob;
            uint64_t buttons = next_controls(&knob);
            if (relative)
                firmware.position = 0;
            firmware.target = relative ? knob : midi_mt32_detent(knob);
            /* Allow each firmware to scan a switch before the next turn. */
            if (buttons != firmware.buttons)
                firmware.wait = relative ? 5 : 2;
            firmware.buttons = buttons;
        }
        if (!firmware.wait && firmware.position != firmware.target) {
            /* Finish the sweep and let the board sample the final position
               before a later button can redirect it to another part. */
            int limit = relative ? 1 : 8;
            int step = firmware.target - firmware.position;
            *delta = step < -limit ? -limit : step > limit ? limit : step;
            firmware.position += *delta;
            if (firmware.position == firmware.target)
                firmware.wait = relative ? 5 : 2;
        }
    }
    uint64_t buttons = firmware.buttons;
    lcd_release();
    return buttons;
}

uint32_t
midi_lcd_read_mt32_firmware(int *delta)
{
    return read_firmware(delta, 0);
}

uint64_t
midi_lcd_read_encoder(int *delta)
{
    return read_firmware(delta, 1);
}

void
midi_lcd_get(midi_lcd_t *lcd)
{
    lcd_acquire();
    *lcd = lcd_state;
    lcd_release();
}
