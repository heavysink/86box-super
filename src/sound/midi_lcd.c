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
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <86box/midi_lcd.h>

uint32_t midi_mt32_boot_buttons;

static atomic_flag lcd_lock = ATOMIC_FLAG_INIT;
static midi_lcd_t  lcd_state;
static uint32_t    held, pressed[3];
static int         sc55_volume = 100;

/* A switch changes the meaning of the next turn. Only combine turns
   between switch edges, including while the VM is paused. */
#define MT32_QUEUE_SIZE 64
static struct {
    uint32_t buttons;
    int      knob;
} mt32_queue[MT32_QUEUE_SIZE];
static unsigned mt32_head, mt32_count;
static struct {
    uint32_t buttons;
    int      position, target, wait;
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
    lcd_state.type = type;
    lcd_state.mt32_bootable = bootable;
    /* SC-55 volume is host gain. The MT-32 selector follows the freshly booted synth. */
    lcd_state.knob = type == MIDI_LCD_SC55MK2 ? sc55_volume : 100;
    held = 0;
    memset(pressed, 0, sizeof(pressed));
    mt32_head = mt32_count = 0;
    firmware.buttons = firmware.wait = 0;
    firmware.position = firmware.target = 32;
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
midi_lcd_set_sc55(int on, const uint8_t *ddram, const uint8_t *cgram, int leds)
{
    lcd_acquire();
    if ((lcd_state.on != on) || (lcd_state.led != leds) || memcmp(lcd_state.ddram, ddram, sizeof(lcd_state.ddram))
        || memcmp(lcd_state.cgram, cgram, sizeof(lcd_state.cgram))) {
        lcd_state.on = on;
        lcd_state.led = leds;
        memcpy(lcd_state.ddram, ddram, sizeof(lcd_state.ddram));
        memcpy(lcd_state.cgram, cgram, sizeof(lcd_state.cgram));
        lcd_state.serial++;
    }
    lcd_release();
}

void
midi_lcd_set_controls(int type, uint32_t buttons, int knob)
{
    lcd_acquire();
    if (lcd_state.type == type && MIDI_LCD_HAS_PANEL(type)) {
        knob = knob < 0 ? 0 : knob > 100 ? 100 : knob;
        if (type == MIDI_LCD_MT32_PANEL) {
            /* On overflow retain the latest state, especially releases. */
            if ((!mt32_count || buttons != held) && mt32_count < MT32_QUEUE_SIZE)
                mt32_count++;
            unsigned tail = (mt32_head + mt32_count - 1) % MT32_QUEUE_SIZE;
            mt32_queue[tail].buttons = buttons;
            mt32_queue[tail].knob = knob;
        } else {
            /* SC-55 firmware can miss a single 10 ms block. */
            pressed[0] |= buttons & ~held;
            sc55_volume = knob;
        }
        held = buttons;
        lcd_state.knob = knob;
    }
    lcd_release();
}

static uint32_t
next_controls(int *knob)
{
    if (mt32_count) {
        uint32_t buttons = mt32_queue[mt32_head].buttons;
        *knob = mt32_queue[mt32_head].knob;
        mt32_head = (mt32_head + 1) % MT32_QUEUE_SIZE;
        mt32_count--;
        return buttons;
    }
    const uint32_t buttons = held | pressed[0] | pressed[1] | pressed[2];
    pressed[2] = pressed[1];
    pressed[1] = pressed[0];
    pressed[0] = 0;
    *knob = lcd_state.knob;
    return buttons;
}

uint32_t
midi_lcd_read_controls(int *knob)
{
    lcd_acquire();
    uint32_t buttons = next_controls(knob);
    lcd_release();
    return buttons;
}

uint32_t
midi_lcd_read_mt32_firmware(int *delta)
{
    lcd_acquire();
    *delta = 0;
    if (firmware.wait) {
        firmware.wait--;
    } else {
        if (firmware.position == firmware.target && mt32_count) {
            int knob;
            uint32_t buttons = next_controls(&knob);
            firmware.target = midi_mt32_detent(knob);
            /* Hold each edge for three 10 ms scans before turning. */
            if (buttons != firmware.buttons)
                firmware.wait = 2;
            firmware.buttons = buttons;
        }
        if (!firmware.wait && firmware.position != firmware.target) {
            /* Finish the sweep and let the board sample the final position
               before a later button can redirect it to another part. */
            int step = firmware.target - firmware.position;
            *delta = step < -8 ? -8 : step > 8 ? 8 : step;
            firmware.position += *delta;
            if (firmware.position == firmware.target)
                firmware.wait = 2;
        }
    }
    uint32_t buttons = firmware.buttons;
    lcd_release();
    return buttons;
}

void
midi_lcd_get(midi_lcd_t *lcd)
{
    lcd_acquire();
    *lcd = lcd_state;
    lcd_release();
}
