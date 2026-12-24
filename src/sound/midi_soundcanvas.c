/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Roland Sound Canvas (SC-55) MIDI backend using CLAP plugins.
 *
 *          Ported from DOSBox Staging's Sound Canvas backend.
 *
 * Authors: The DOSBox Staging Team (original implementation)
 *          Jasmine Iwanek, <jriwanek@gmail.com>
 *          win2kgamer
 *
 *          Original Copyright 2024-2025 The DOSBox Staging Team.
 *          86Box adaptation 2026.
 *          Copyright 2026 Jasmine Iwanek.
 *          Copyright 2026 win2kgamer
 */
#include <math.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#define HAVE_STDARG_H

#include <86box/86box.h>
#include <86box/config.h>
#include <86box/device.h>
#include <86box/mem.h>
#include <86box/midi.h>
#include <86box/thread.h>
#include <86box/sound.h>
#include <86box/plat_unused.h>
#include <86box/rom.h>
#include <86box/log.h>
#include <86box/midi_lcd.h>

#include "midi_clap.h"
#include "clap/clap_event_list.h"
#include "clap/nuked_sc55_lcd.h"
#include "clap/emu88_sc55.h"

#define RENDER_RATE      100
#define BUFFER_SEGMENTS  10

extern void al_set_midi(int freq, int buf_size);

/* ------------------------------------------------------------------ */
/*  Model definitions (matching DOSBox Staging)                       */
/* ------------------------------------------------------------------ */
typedef struct {
    const char *label;
    const char *version;
    int         sample_rate;
} sc_model_t;

static const sc_model_t sc_models[] = {
    { "SC-55 v1.00",      "1.00", 32000 },
    { "SC-55 v1.10",      "1.10", 32000 },
    { "SC-55 v1.20",      "1.20", 32000 },
    { "SC-55 v1.21",      "1.21", 32000 },
    { "SC-55 v2.00",      "2.00", 32000 },
    { "SC-55mk2 v1.01",   "1.01", 33103 },
};

#define NUM_MODELS (sizeof(sc_models) / sizeof(sc_models[0]))

/* ------------------------------------------------------------------ */
/*  State                                                             */
/* ------------------------------------------------------------------ */
typedef struct soundcanvas {
    clap_host_instance_t *clap_inst;
    clap_event_list_t     events;

    int  sample_rate;
    int  model_index;

    /* LCD extension, NULL if the plugin doesn't have it */
    const emu88_sc55_panel_t      *panel;
    const nuked_sc55_plugin_lcd_t *lcd_ext;
    const clap_plugin_t           *lcd_plugin;

    /* audio buffers */
    float    *buf_left;
    float    *buf_right;
    int16_t  *out_buffer_int16;  /* interleaved int16 stereo */
    int       buf_size;          /* total buffer size in bytes */
    float     vol_ctrl;          /* Output gain */

    /* threading */
    thread_t *thread_h;
    event_t  *event;
    event_t  *start_event;
    mutex_t  *midi_mutex;
    atomic_int  on;
    atomic_uint render_requests;

    /* logging */
    void *    log;
} soundcanvas_t;

static soundcanvas_t scdev;

/* ------------------------------------------------------------------ */
/*  Logging                                                           */
/* ------------------------------------------------------------------ */

#ifdef ENABLE_SCANVAS_LOG
int scanvas_do_log = ENABLE_SCANVAS_LOG;

static void
scanvas_log(void *priv, const char *fmt, ...)
{
    if (scanvas_do_log) {
        va_list ap;
        va_start(ap, fmt);
        log_out(priv, fmt, ap);
        va_end(ap);
    }
}
#else
#    define scanvas_log(fmt, ...)
#endif

/* ------------------------------------------------------------------ */
/*  Case-insensitive substring search                                 */
/* ------------------------------------------------------------------ */
static int
str_icontains(const char *haystack, const char *needle)
{
    if (!haystack || !needle)
        return 0;

    size_t hlen = strlen(haystack);
    size_t nlen = strlen(needle);
    if (nlen > hlen)
        return 0;

    for (size_t i = 0; i <= hlen - nlen; i++) {
        size_t j;
        for (j = 0; j < nlen; j++) {
            if (tolower((unsigned char)haystack[i + j]) != tolower((unsigned char)needle[j]))
                break;
        }
        if (j == nlen)
            return 1;
    }
    return 0;
}

/* The 88emu plugin names models "SC-55" too, but needs a ROM path and
   has its own device. */
static int
is_sc_plugin(const clap_plugin_info_t *info)
{
    if (!strncmp(info->id, EMU88_ID_PREFIX, strlen(EMU88_ID_PREFIX)))
        return 0;

    return str_icontains(info->name, "sc-55") || str_icontains(info->name, "sc55");
}

/* Standard paths first, then each ROM root. Stop at the first requested match. */
int
midi_clap_scan(int (*fn)(const clap_plugin_info_t *info, void *priv), void *priv)
{
    clap_plugin_info_t *infos = NULL;
    int                 count = 0;
    int                 ret   = 0;

    rom_path_t *rom_path = &rom_paths;
    clap_host_enumerate_plugins(NULL, &infos, &count);
    int i = 0;
    for (;;) {
        for (; !ret && i < count; i++)
            ret = fn(&infos[i], priv);
        if (ret || !rom_path)
            break;
        // rom_add_path includes the trailing separator.
        char temp[sizeof(rom_path->path) + sizeof("plugins")];
        snprintf(temp, sizeof(temp), "%splugins", rom_path->path);
        clap_host_enumerate_plugins(temp, &infos, &count);
        rom_path = rom_path->next;
    }
    free(infos);
    return ret;
}

/* Bit zero is automatic detection. Other bits use the saved model numbers. */
static int
sc_model_mask(const clap_plugin_info_t *info)
{
    if (!is_sc_plugin(info))
        return 0;
    int mask = 1;
    for (unsigned i = 0; i < NUM_MODELS; i++) {
        const sc_model_t *model = &sc_models[i];
        if (str_icontains(info->name, "mk2") == str_icontains(model->label, "mk2") &&
            str_icontains(info->name, model->version))
            mask |= 1 << (i + 1);
    }
    return mask;
}

typedef struct {
    int      soundcanvas;
    uint64_t models;
} clap_outputs_t;

static int
collect_outputs(const clap_plugin_info_t *info, void *priv)
{
    clap_outputs_t *outputs = priv;
    outputs->soundcanvas |= sc_model_mask(info);
    outputs->models |= emu88_model_mask(info->id);
    return 0;
}

uint64_t
midi_clap_available(int *soundcanvas)
{
    clap_outputs_t outputs = { 0 };
    midi_clap_scan(collect_outputs, &outputs);
    *soundcanvas = outputs.soundcanvas;
    return outputs.models;
}

typedef struct {
    int model;
    clap_plugin_info_t plugin;
} sc_find_t;

static int
find_sc_plugin(const clap_plugin_info_t *info, void *priv)
{
    sc_find_t *find = priv;
    if (!(sc_model_mask(info) & (1 << (find ? find->model + 1 : 0))))
        return 0;
    if (!find)
        return 1;
    find->plugin = *info;
    return 1;
}

/* ------------------------------------------------------------------ */
/*  Poll callback (called from sound system at SOUND_FREQ)            */
/* ------------------------------------------------------------------ */
void
soundcanvas_poll(void)
{
    soundcanvas_t *data = &scdev;

    midi_clap_request_render(&data->render_requests, data->event);
}

/* ------------------------------------------------------------------ */
/*  Render thread                                                     */
/* ------------------------------------------------------------------ */
static void
soundcanvas_thread(void *param)
{
    soundcanvas_t *data      = (soundcanvas_t *)param;
    int            buf_pos   = 0;
    int            frames_per_seg;
    int            seg_bytes;

    seg_bytes      = data->buf_size / BUFFER_SEGMENTS;
    frames_per_seg = seg_bytes / (2 * (int)sizeof(int16_t));

    thread_set_event(data->start_event);

    while (atomic_load(&data->on)) {
        /* Multiple polls can share one event wakeup. */
        if (!atomic_load(&data->render_requests)) {
            thread_wait_event(data->event, -1);
            thread_reset_event(data->event);
            continue;
        }
        atomic_fetch_sub(&data->render_requests, 1);

        int volume = 100;
        if (data->panel)
            data->panel->set_buttons(data->lcd_plugin, midi_lcd_read_controls(&volume, NULL));
        const float gain = data->vol_ctrl * volume / 100.0f;

        /* Grab pending MIDI events under lock */
        thread_wait_mutex(data->midi_mutex);

        /* Render through CLAP plugin */
        memset(data->buf_left,  0, (size_t)frames_per_seg * sizeof(float));
        memset(data->buf_right, 0, (size_t)frames_per_seg * sizeof(float));

        clap_host_process(data->clap_inst,
                          data->buf_left, data->buf_right,
                          frames_per_seg, &data->events);

        thread_release_mutex(data->midi_mutex);

        /* The LCD changes while the plugin renders. */
        if (data->panel) {
            uint8_t dd[80] = { 0 }, cg[64] = { 0 };
            uint32_t leds = 0;
            int on = data->panel->get_display(data->lcd_plugin, dd, cg, &leds);
            midi_lcd_set_chars(on, dd, cg, leds, -1);
        } else if (data->lcd_ext) {
            nuked_sc55_lcd_state_t lcd;

            if (data->lcd_ext->get_state(data->lcd_plugin, &lcd))
                midi_lcd_set_chars(lcd.enabled, lcd.ddram, lcd.cgram, 0, -1);
        }

        /* Interleave into output buffer */
        int16_t *buf = (int16_t *)((uint8_t *)data->out_buffer_int16 + buf_pos);

        for (int i = 0; i < frames_per_seg; i++) {
            float l = data->buf_left[i]  * 32767.0f * gain;
            float r = data->buf_right[i] * 32767.0f * gain;

            /* Apply sound card MIDI volume and filters */
            if (filter_midi != NULL) {
                double dl = (double) l;
                double dr = (double) r;
                filter_midi(0, &dl, filter_midi_p);
                filter_midi(1, &dr, filter_midi_p);
                l = (float) dl;
                r = (float) dr;
            }

            if (l >  32767.0f) l =  32767.0f;
            if (l < -32768.0f) l = -32768.0f;
            if (r >  32767.0f) r =  32767.0f;
            if (r < -32768.0f) r = -32768.0f;

            buf[i * 2 + 0] = (int16_t)l;
            buf[i * 2 + 1] = (int16_t)r;
        }
        buf_pos += seg_bytes;
        if (buf_pos >= data->buf_size) {
            givealbuffer_midi(data->out_buffer_int16,
                              data->buf_size / (int)sizeof(int16_t));
            buf_pos = 0;
        }
    }
}

/* ------------------------------------------------------------------ */
/*  MIDI message callbacks                                            */
/* ------------------------------------------------------------------ */
void
soundcanvas_msg(uint8_t *msg)
{
    soundcanvas_t *data = &scdev;
    uint32_t val  = *((uint32_t *)msg);
    uint8_t  midi[3];
    int      len;

    midi[0] = (uint8_t)(val & 0xFF);
    midi[1] = (uint8_t)((val >> 8) & 0xFF);
    midi[2] = (uint8_t)((val >> 16) & 0xFF);

    /* Determine message length from status byte */
    uint8_t status = midi[0] & 0xF0;
    switch (status) {
        case 0xC0: case 0xD0:
            len = 2; break;
        default:
            len = 3; break;
    }

    thread_wait_mutex(data->midi_mutex);
    clap_event_list_add_midi(&data->events, midi, len, 0, 0);
    thread_release_mutex(data->midi_mutex);
}

void
soundcanvas_sysex(uint8_t *buf, unsigned int len)
{
    soundcanvas_t *data = &scdev;

    thread_wait_mutex(data->midi_mutex);
    clap_event_list_add_sysex(&data->events, buf, len, 0, 0);
    thread_release_mutex(data->midi_mutex);
}

/* ------------------------------------------------------------------ */
/*  Init / Close                                                      */
/* ------------------------------------------------------------------ */
int
soundcanvas_available(void)
{
    return midi_clap_scan(find_sc_plugin, NULL);
}

static void *
soundcanvas_init(UNUSED(const device_t *info))
{
    soundcanvas_t *data = &scdev;
    midi_device_t *dev;

    memset(data, 0, sizeof(soundcanvas_t));

    data->log = log_open("SC55");

    /* Determine model from config */
    int model_cfg = device_get_config_int("model");
    int model_idx = (model_cfg > 0 && model_cfg <= (int)NUM_MODELS)
                  ? model_cfg - 1 : -1;

    /* Find matching CLAP plugin */
    sc_find_t find = { .model = model_idx };
    if (!midi_clap_scan(find_sc_plugin, &find)) {
        scanvas_log(data->log, "Sound Canvas: No SC-55 CLAP plugin found.\n");
        goto fail;
    }

    /* Load plugin */
    data->clap_inst = clap_host_load_plugin(find.plugin.library_path, find.plugin.id);
    if (!data->clap_inst) {
        scanvas_log(data->log, "Sound Canvas: Failed to load CLAP plugin.\n");
        goto fail;
    }

    /* Determine sample rate from model */
    if (model_idx >= 0)
        data->sample_rate = sc_models[model_idx].sample_rate;
    else
        data->sample_rate = 32000;  /* default SC-55 rate */

    data->model_index = model_idx;

    /* Set up volume control */
    data->vol_ctrl = (device_get_config_int("output_gain") / 100.0f);

    /* Plugin versions without the LCD extension show no LCD. Look it up
       before activating: the plugin only tracks the LCD for hosts that did. */
    data->lcd_ext = (const nuked_sc55_plugin_lcd_t *) clap_host_get_extension(data->clap_inst, NUKED_SC55_EXT_LCD,
                                                                              &data->lcd_plugin);
    scanvas_log(data->log, "Sound Canvas: LCD extension %s\n", data->lcd_ext ? "found" : "not found");
    data->panel = clap_host_get_extension(data->clap_inst, EMU88_EXT_SC55, &data->lcd_plugin);
    if (!clap_host_activate(data->clap_inst, data->sample_rate)) {
        scanvas_log(data->log, "Sound Canvas: Activation failed: %s\n", clap_host_last_error());
        clap_host_destroy(data->clap_inst);
        goto fail;
    }
    if (data->panel)
        midi_lcd_set_type(str_icontains(find.plugin.name, "mk2") ? MIDI_LCD_SC55MK2 : MIDI_LCD_SC55_PANEL);
    else if (data->lcd_ext)
        midi_lcd_set_type(MIDI_LCD_SC55);

    /* Initialize event list */
    clap_event_list_init(&data->events);

    /* Allocate render buffers (separate L/R for CLAP) */
    int frames_per_seg = data->sample_rate / RENDER_RATE;
    data->buf_left  = (float *)calloc((size_t)frames_per_seg, sizeof(float));
    data->buf_right = (float *)calloc((size_t)frames_per_seg, sizeof(float));

    /* Allocate interleaved output buffer */
    data->buf_size         = frames_per_seg * 2 * (int)sizeof(int16_t) * BUFFER_SEGMENTS;
    data->out_buffer_int16 = (int16_t *)calloc(1, (size_t)data->buf_size);

    al_set_midi(data->sample_rate, data->buf_size);

    /* Set up MIDI device */
    dev = (midi_device_t *)calloc(1, sizeof(midi_device_t));
    dev->play_msg   = soundcanvas_msg;
    dev->play_sysex = soundcanvas_sysex;
    dev->poll       = soundcanvas_poll;

    midi_out_init(dev);

    /* Start render thread */
    atomic_init(&data->on, 1);
    atomic_init(&data->render_requests, 0);
    data->midi_mutex  = thread_create_mutex();
    data->start_event = thread_create_event();
    data->event       = thread_create_event();
    data->thread_h    = thread_create(soundcanvas_thread, data);

    thread_wait_event(data->start_event, -1);
    thread_reset_event(data->start_event);

    scanvas_log(data->log, "Sound Canvas: Initialized (model=%s, rate=%d Hz)\n",
          model_idx >= 0 ? sc_models[model_idx].label : "auto",
          data->sample_rate);

    return dev;

fail:
    if (data->log)
        log_close(data->log);
    memset(data, 0, sizeof(*data));
    return NULL;
}

static void
soundcanvas_close(void *priv)
{
    if (!priv)
        return;

    soundcanvas_t *data = &scdev;

    /* Stop render thread */
    atomic_store(&data->on, 0);
    thread_set_event(data->event);
    thread_wait(data->thread_h);
    thread_destroy_event(data->event);
    thread_destroy_event(data->start_event);
    data->event       = NULL;
    data->start_event = NULL;

    /* Destroy CLAP instance */
    if (data->panel || data->lcd_ext) {
        midi_lcd_set_type(MIDI_LCD_NONE);
        data->panel = NULL;
        data->lcd_ext    = NULL;
        data->lcd_plugin = NULL;
    }
    if (data->clap_inst) {
        clap_host_destroy(data->clap_inst);
        data->clap_inst = NULL;
    }

    clap_event_list_free(&data->events);

    thread_close_mutex(data->midi_mutex);

    free(data->buf_left);
    free(data->buf_right);
    free(data->out_buffer_int16);

    data->buf_left         = NULL;
    data->buf_right        = NULL;
    data->out_buffer_int16 = NULL;

    if (data->log != NULL) {
        log_close(data->log);
        data->log = NULL;
    }
}

/* ------------------------------------------------------------------ */
/*  Device config                                                     */
/* ------------------------------------------------------------------ */
static const device_config_t soundcanvas_config[] = {
    // clang-format off
    {
        .name           = "model",
        .description    = "Model",
        .type           = CONFIG_SELECTION,
        .default_string = NULL,
        .default_int    = 0,
        .file_filter    = NULL,
        .spinner        = { 0 },
        .selection      = {
            { .description = "Auto-detect",     .value = 0 },
            { .description = "SC-55 v1.00",     .value = 1 },
            { .description = "SC-55 v1.10",     .value = 2 },
            { .description = "SC-55 v1.20",     .value = 3 },
            { .description = "SC-55 v1.21",     .value = 4 },
            { .description = "SC-55 v2.00",     .value = 5 },
            { .description = "SC-55mk2 v1.01",  .value = 6 },
            { .description = ""                            }
        },
        .bios           = { { 0 } }
    },
    {
        .name           = "output_gain",
        .description    = "Output Gain",
        .type           = CONFIG_SPINNER,
        .default_string = NULL,
        .default_int    = 100,
        .file_filter    = NULL,
        .spinner        = {
            .min =   0,
            .max = 100
        },
        .selection      = { { 0 } },
        .bios           = { { 0 } }
    },
    { .name = "", .description = "", .type = CONFIG_END }
    // clang-format on
};

const device_t soundcanvas_device = {
    .name          = "Roland Sound Canvas (CLAP)",
    .internal_name = "soundcanvas",
    .flags         = 0,
    .local         = 0,
    .init          = soundcanvas_init,
    .close         = soundcanvas_close,
    .reset         = NULL,
    .available     = soundcanvas_available,
    .speed_changed = NULL,
    .force_redraw  = NULL,
    .config        = soundcanvas_config
};
