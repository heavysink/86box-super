#include <math.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <86box/86box.h>
#include <86box/device.h>
#include <86box/ini.h>
#include <86box/config.h>
#include <86box/mem.h>
#include <86box/midi.h>
#include <86box/midi_lcd.h>
#include <86box/plat.h>
#include <86box/thread.h>
#include <86box/rom.h>
#include <86box/sound.h>
#include <86box/ui.h>
#include <mt32emu/c_interface/c_interface.h>

#define MT32_OLD_CTRL_ROM "roms/sound/mt32/MT32_CONTROL.ROM"
#define MT32_OLD_PCM_ROM  "roms/sound/mt32/MT32_PCM.ROM"
#define MT32_NEW_CTRL_ROM "roms/sound/mt32_new/MT32_CONTROL.ROM"
#define MT32_NEW_PCM_ROM  "roms/sound/mt32_new/MT32_PCM.ROM"
#define CM32L_CTRL_ROM    "roms/sound/cm32l/CM32L_CONTROL.ROM"
#define CM32L_PCM_ROM     "roms/sound/cm32l/CM32L_PCM.ROM"
#define CM32LN_CTRL_ROM   "roms/sound/cm32ln/CM32LN_CONTROL.ROM"
#define CM32LN_PCM_ROM    "roms/sound/cm32ln/CM32LN_PCM.ROM"

extern void al_set_midi(int freq, int buf_size);

static mt32emu_report_handler_version get_mt32_report_handler_version(mt32emu_report_handler_i i);
static void                           display_mt32_message(void *instance_data, const char *message);
static void                           mt32_lcd_updated(void *instance_data);
static void                           mt32_led_updated(void *instance_data, mt32emu_boolean led_state);
static void                           mt32_message_played(void *instance_data);
static void                           mt32_panel_reset(void *instance_data);

static const mt32emu_report_handler_i_v1 handler_mt32_v1 = {
    /** Returns the actual interface version ID */
    get_mt32_report_handler_version, // mt32emu_report_handler_version (*getVersionID)(mt32emu_report_handler_i i);

    /** Callback for debug messages, in vprintf() format */
    NULL, // void (*printDebug)(void *instance_data, const char *fmt, va_list list);
    /** Callbacks for reporting errors */
    NULL, // void (*onErrorControlROM)(void *instance_data);
    NULL, // void (*onErrorPCMROM)(void *instance_data);
    /** Callback for reporting about displaying a new custom message on LCD */
    display_mt32_message, // void (*showLCDMessage)(void *instance_data, const char *message);
    /** Callback for reporting actual processing of a MIDI message */
    mt32_message_played, // void (*onMIDIMessagePlayed)(void *instance_data);
    /**
     * Callback for reporting an overflow of the input MIDI queue.
     * Returns MT32EMU_BOOL_TRUE if a recovery action was taken
     * and yet another attempt to enqueue the MIDI event is desired.
     */
    NULL, // mt32emu_boolean (*onMIDIQueueOverflow)(void *instance_data);
    /**
     * Callback invoked when a System Realtime MIDI message is detected in functions
     * mt32emu_parse_stream and mt32emu_play_short_message and the likes.
     */
    NULL, // void (*onMIDISystemRealtime)(void *instance_data, mt32emu_bit8u system_realtime);
    /** Callbacks for reporting system events */
    mt32_panel_reset, // void (*onDeviceReset)(void *instance_data);
    NULL, // void (*onDeviceReconfig)(void *instance_data);
    /** Callbacks for reporting changes of reverb settings */
    NULL, // void (*onNewReverbMode)(void *instance_data, mt32emu_bit8u mode);
    NULL, // void (*onNewReverbTime)(void *instance_data, mt32emu_bit8u time);
    NULL, // void (*onNewReverbLevel)(void *instance_data, mt32emu_bit8u level);
    /** Callbacks for reporting various information */
    NULL, // void (*onPolyStateChanged)(void *instance_data, mt32emu_bit8u part_num);
    NULL, // void (*onProgramChanged)(void *instance_data, mt32emu_bit8u part_num, const char *sound_group_name, const char *patch_name);
    /** Callback for reporting a change of the emulated LCD state */
    NULL, // Read both display and lamp together after rendering.
    /** Callback for reporting a change of the MIDI MESSAGE LED */
    NULL, // void (*onMidiMessageLEDStateUpdated)(void *instance_data, mt32emu_boolean led_state);
};

/** Alternate report handler for Roland CM-32L/CM-32LN */
static const mt32emu_report_handler_i_v1 handler_cm32l_v1 = {
    /** Returns the actual interface version ID */
    get_mt32_report_handler_version, // mt32emu_report_handler_version (*getVersionID)(mt32emu_report_handler_i i);

    /** Callback for debug messages, in vprintf() format */
    NULL, // void (*printDebug)(void *instance_data, const char *fmt, va_list list);
    /** Callbacks for reporting errors */
    NULL, // void (*onErrorControlROM)(void *instance_data);
    NULL, // void (*onErrorPCMROM)(void *instance_data);
    /** Callback for reporting about displaying a new custom message on LCD */
    NULL, // void (*showLCDMessage)(void *instance_data, const char *message);
    /** Callback for reporting actual processing of a MIDI message */
    NULL, // void (*onMIDIMessagePlayed)(void *instance_data);
    /**
     * Callback for reporting an overflow of the input MIDI queue.
     * Returns MT32EMU_BOOL_TRUE if a recovery action was taken
     * and yet another attempt to enqueue the MIDI event is desired.
     */
    NULL, // mt32emu_boolean (*onMIDIQueueOverflow)(void *instance_data);
    /**
     * Callback invoked when a System Realtime MIDI message is detected in functions
     * mt32emu_parse_stream and mt32emu_play_short_message and the likes.
     */
    NULL, // void (*onMIDISystemRealtime)(void *instance_data, mt32emu_bit8u system_realtime);
    /** Callbacks for reporting system events */
    NULL, // void (*onDeviceReset)(void *instance_data);
    NULL, // void (*onDeviceReconfig)(void *instance_data);
    /** Callbacks for reporting changes of reverb settings */
    NULL, // void (*onNewReverbMode)(void *instance_data, mt32emu_bit8u mode);
    NULL, // void (*onNewReverbTime)(void *instance_data, mt32emu_bit8u time);
    NULL, // void (*onNewReverbLevel)(void *instance_data, mt32emu_bit8u level);
    /** Callbacks for reporting various information */
    NULL, // void (*onPolyStateChanged)(void *instance_data, mt32emu_bit8u part_num);
    NULL, // void (*onProgramChanged)(void *instance_data, mt32emu_bit8u part_num, const char *sound_group_name, const char *patch_name);
    /** Callback for reporting a change of the emulated LCD state */
    mt32_lcd_updated, // void (*onLCDStateUpdated)(void *instance_data);
    /** Callback for reporting a change of the MIDI MESSAGE LED */
    mt32_led_updated, // void (*onMidiMessageLEDStateUpdated)(void *instance_data, mt32emu_boolean led_state);
};

static const mt32emu_report_handler_i handler_mt32  = { .v1 = &handler_mt32_v1 };
static const mt32emu_report_handler_i handler_cm32l = { .v1 = &handler_cm32l_v1 };

static mt32emu_context context         = NULL;
typedef struct {
    const char *control, *pcm, *second;
} mt32_roms_t;

static const mt32_roms_t packaged[] = {
    { MT32_OLD_CTRL_ROM, MT32_OLD_PCM_ROM, NULL },
    { MT32_NEW_CTRL_ROM, MT32_NEW_PCM_ROM, NULL },
    { CM32L_CTRL_ROM, CM32L_PCM_ROM, NULL },
    { CM32LN_CTRL_ROM, CM32LN_PCM_ROM, NULL }
};

static mt32_roms_t
mt32_roms(const device_t *info)
{
    const char *control = config_get_string(info->name, "control_rom", NULL);
    if (!control || !*control)
        return packaged[info->local];
    return (mt32_roms_t) { control, config_get_string(info->name, "pcm_rom", NULL),
                          config_get_string(info->name, "control_rom_b", NULL) };
}

static int
mt32_present(mt32_roms_t roms)
{
    return rom_present(roms.control) && rom_present(roms.pcm) &&
           (!roms.second || !*roms.second || rom_present(roms.second));
}

int
mt32_packaged_available(const device_t *info)
{
    return mt32_present(packaged[info->local]);
}

mt32emu_return_code
mt32_check(UNUSED(const char *func), mt32emu_return_code ret, mt32emu_return_code expected)
{
    if (ret != expected) {
        return 0;
    }
    return 1;
}

extern const device_t mt32_old_device, mt32_new_device, cm32l_device, cm32ln_device;

static int
mt32_old_available(void)
{
    return mt32_present(mt32_roms(&mt32_old_device));
}

static int
mt32_new_available(void)
{
    return mt32_present(mt32_roms(&mt32_new_device));
}

static int
cm32l_available(void)
{
    return mt32_present(mt32_roms(&cm32l_device));
}

static int
cm32ln_available(void)
{
    return mt32_present(mt32_roms(&cm32ln_device));
}

static thread_t   *thread_h    = NULL;
static event_t    *event       = NULL;
static event_t    *start_event = NULL;
static atomic_int  mt32_on;
static atomic_uint render_requests;

/* Only the emulation thread advances the MIDI clock. */
static uint128_t poll_time;
static uint32_t  poll_sample;

#define RENDER_RATE     100
#define BUFFER_SEGMENTS 2 /* Two 10 ms renders per block, like the main audio stream. */

static uint32_t samplerate   = 44100;
static int      buf_size     = 0;
static int16_t *buffer_int16 = NULL;

static mt32emu_report_handler_version
get_mt32_report_handler_version(UNUSED(mt32emu_report_handler_i i))
{
    return MT32EMU_REPORT_HANDLER_VERSION_1;
}

static void
display_mt32_message(UNUSED(void *instance_data), const char *message)
{
    int   sz     = 0;
    char *ui_msg = NULL;

    sz     = snprintf(NULL, 0, "MT-32: %s", message);
    ui_msg = calloc(sz + 1, 1);
    if (ui_msg) {
        snprintf(ui_msg, sz + 1, "MT-32: %s", message);
        ui_sb_mt32lcd(ui_msg);
        free(ui_msg);
    }
}

/* Munt emulates the status LCD, but not the panel scanner. Keep the edit
   cursor and apply knob changes on the render thread alongside guest MIDI. */
static struct {
    int      active;
    int      part;
    int      mode;
    int      knob;
    int      adc;
    uint32_t held;
    int      local;
    int      guest_blink;
    uint32_t guest_sample;
} panel;

/* write_sysex reports local edits synchronously, just like incoming MIDI. */
static void
mt32_message_played(UNUSED(void *instance_data))
{
    if (!panel.local) {
        panel.guest_blink = 1;
        panel.guest_sample = mt32emu_get_internal_rendered_sample_count(context);
    }
}

static void
mt32_panel_reset(UNUSED(void *instance_data))
{
    panel.part = 0;
    panel.mode = MT32_MASTER;
    panel.guest_blink = 0;
}

/* The MT-32's 128 preset timbres are in 17 unequal groups across banks A/B. */
static const struct {
    int first;
    const char *name;
} mt32_groups[] = {
    {  0, "Piano" },   {   8, "Organ" },   {  16, "Keybrd" },  {  24, "S-Brass" },
    { 28, "SynBass" }, {  32, "Synth-1" }, {  40, "Synth-2" }, {  48, "Strings" },
    { 59, "Guitar" },  {  64, "Bass" },    {  72, "Wind-1" },  {  78, "Wind-2" },
    { 88, "Brass" },   {  97, "Mallet" },  { 105, "Special" }, { 112, "Percusn" },
    {122, "Effects" }, { 128, "Memory" },  { 192, "Rhythm" }
};

static int
mt32_group(const uint8_t *patch)
{
    int timbre = patch[0] * 64 + patch[1];
    int group = 0;
    while (group < 18 && timbre >= mt32_groups[group + 1].first)
        group++;
    return group;
}

static void
mt32_select_sound(int offset)
{
    uint8_t patch[2];
    mt32emu_read_memory(context, (3 << 14) + offset, sizeof(patch), patch);
    int group = mt32_group(patch);
    int timbre;

    /* MT-32 1.07 uses fixed intervals on the 8-bit dial reading. */
    if (panel.mode == MT32_GROUP) {
        int selected = MIN(panel.adc / 15, 16);
        if (selected == group)
            return;
        timbre = mt32_groups[selected].first;
    } else {
        if (group >= 17)
            return; /* Preserve custom timbres until a preset group is chosen. */
        timbre = MIN(mt32_groups[group].first + panel.adc / 23, mt32_groups[group + 1].first - 1);
        /* Rewriting the same timbre releases notes and reloads the preset. */
        if (timbre == patch[0] * 64 + patch[1])
            return;
    }
    const uint8_t sound[] = { 3, 0, offset, timbre / 64, timbre % 64 };
    mt32emu_write_sysex(context, 0x10, sound, sizeof(sound));
}

static void
mt32_panel_update(void)
{
    static const int parts[] = { MT32_PART1, MT32_PART2, MT32_PART3, MT32_PART4, MT32_PART5, MT32_RHYTHM };
    int knob;
    uint32_t held = midi_lcd_read_controls(&knob, NULL);
    uint32_t down = held & ~panel.held;
    int      turn = knob != panel.knob;
    int      steps = midi_mt32_detent(knob) - midi_mt32_detent(panel.knob);
    panel.held = held;
    panel.knob = knob;
    if (!down && !turn)
        return;

    for (int i = 0; i < 6; i++) {
        if (down & (1u << parts[i])) {
            panel.part = i == 5 ? 8 : i;
            if (panel.mode == MT32_MASTER)
                panel.mode = MT32_VOLUME;
        }
    }
    if (down & (1u << MT32_GROUP))
        panel.mode = MT32_GROUP;
    if (down & (1u << MT32_SOUND))
        panel.mode = MT32_SOUND;
    if ((panel.part == 8 && panel.mode != MT32_MASTER) || (down & (1u << MT32_VOLUME)))
        panel.mode = MT32_VOLUME;
    if (down & (1u << MT32_MASTER))
        panel.mode = MT32_MASTER;

    mt32emu_set_main_display_mode(context);
    if (!turn)
        return;

    /* Like 88emu, move in 32 equal steps and saturate at either stop. */
    panel.adc = MAX(0, MIN(255, panel.adc + steps * 8));

    /* read_memory takes a linear address, write_sysex takes three 7-bit bytes. */
    int offset = panel.part * 16;
    if (panel.mode == MT32_MASTER) {
        const uint8_t master[] = { 0x10, 0, 0x16, knob };
        mt32emu_write_sysex(context, 0x10, master, sizeof(master));
    } else if (panel.mode == MT32_VOLUME) {
        const uint8_t level[] = { 3, offset >> 7, (offset & 127) + 8, knob };
        mt32emu_write_sysex(context, 0x10, level, sizeof(level));
    } else if (steps)
        mt32_select_sound(offset);
}

static void
mt32_panel_text(char text[21])
{
    uint8_t patch[9];
    mt32emu_read_memory(context, (3 << 14) + panel.part * 16, sizeof(patch), patch);
    const char *name = mt32emu_get_patch_name(context, panel.part);
    if (panel.part == 8)
        snprintf(text, 21, "Rhythm Part |vol>%3u", patch[8]);
    else if (panel.mode == MT32_VOLUME)
        snprintf(text, 21, "%c|%-10.10s|vol>%3u", '1' + panel.part, name, patch[8]);
    else
        snprintf(text, 21, "%c%c%-7.7s%c%-10.10s", '1' + panel.part, panel.mode == MT32_GROUP ? '>' : '|',
                 mt32_groups[mt32_group(patch)].name, panel.mode == MT32_SOUND ? '>' : '|', name);
}

/* Called from the render thread. munt calls it again only after the state was
   read, so read it here every time. */
static void
mt32_lcd_updated(UNUSED(void *instance_data))
{
    char text[21] = { 0 };
    int  led;

    led = mt32emu_get_display_state(context, text, MT32EMU_BOOL_FALSE);
    midi_lcd_set_mt32(text, led, 1);
}

static void
mt32_led_updated(UNUSED(void *instance_data), mt32emu_boolean led_state)
{
    midi_lcd_set_mt32(NULL, led_state, 1);
}

void
mt32_stream_int16(int16_t *stream, int len)
{
    if (!context)
        return;
    if (panel.active) {
        panel.local = 1;
        mt32_panel_update();
        panel.local = 0;
    }
    mt32emu_render_bit16s(context, stream, len);
    if (!panel.active) {
        int volume;
        midi_lcd_read_controls(&volume, NULL);
        if (volume != 100)
            for (int i = 0; i < len * 2; i++)
                stream[i] = stream[i] * volume / 100;
        return;
    }

    char text[21];
    int led = mt32emu_get_display_state(context, text, MT32EMU_BOOL_FALSE);
    /* Munt holds the lamp for 80 ms or while a melodic part is active. */
    if (panel.guest_blink) {
        uint32_t elapsed = mt32emu_get_internal_rendered_sample_count(context) - panel.guest_sample;
        panel.guest_blink = elapsed < MT32EMU_SAMPLE_RATE * 80 / 1000;
    }
    if (led && !panel.guest_blink)
        led = (mt32emu_get_part_states(context) & 0xff) != 0;

    /* Munt's public API exposes the ROM banner but no display mode. */
    static const char checksum[] = "Exc. Checksum error";
    if (panel.mode != MT32_MASTER && strncmp(text, checksum, sizeof(checksum) - 1))
        mt32_panel_text(text);
    midi_lcd_set_mt32(text, led, 1);
}

/* Munt timestamps are in internal 32 kHz samples. Events generated between
   polls belong to the next unrendered segment, even if the worker is late. */
static uint32_t
mt32_timestamp(void)
{
    const int128_t elapsed = (int128_t) (timer_get_now_u64() - poll_time);
    const uint64_t period  = TIMER_USEC * (1000000 / RENDER_RATE);

    if (elapsed <= 0 || !period)
        return poll_sample;
    if (elapsed >= period)
        return poll_sample + MT32EMU_SAMPLE_RATE / RENDER_RATE;
    return poll_sample + (uint32_t) (elapsed * (MT32EMU_SAMPLE_RATE / RENDER_RATE) / period);
}

void
mt32_poll(void)
{
    poll_time = timer_get_now_u64();
    poll_sample += MT32EMU_SAMPLE_RATE / RENDER_RATE;
    atomic_fetch_add(&render_requests, 1);
    thread_set_event(event);
}

static void
mt32_thread(UNUSED(void *param))
{
    int          buf_pos  = 0;
    int          bsize    = buf_size / BUFFER_SEGMENTS;
    unsigned int rendered = 0;
    int16_t     *buf16;

    thread_set_event(start_event);

    while (mt32_on) {
        /* Repeated wakeups can coalesce. Render once per poll so that the
           audio clock cannot fall behind the timestamps permanently. */
        if (rendered == atomic_load(&render_requests)) {
            thread_wait_event(event, -1);
            thread_reset_event(event);
            continue;
        }
        rendered++;

        buf16 = (int16_t *) ((uint8_t *) buffer_int16 + buf_pos);
        memset(buf16, 0, bsize);
        mt32_stream_int16(buf16, bsize / (2 * sizeof(int16_t)));

        /* Apply sound card MIDI volume and filters */
        if (filter_midi != NULL) {
            for (int i = 0; i < (bsize / sizeof(int16_t)); i += 2) {
                double dl = (double) buf16[i];
                double dr = (double) buf16[i + 1];
                filter_midi(0, &dl, filter_midi_p);
                filter_midi(1, &dr, filter_midi_p);
                buf16[i] = (int16_t) round(dl);
                buf16[i + 1] = (int16_t) round(dr);
            }
        }

        buf_pos += bsize;

        if (buf_pos >= buf_size) {
            givealbuffer_midi(buffer_int16, buf_size / sizeof(int16_t));
            buf_pos = 0;
        }
    }
}

void
mt32_msg(uint8_t *val)
{
    if (context) {
        uint32_t msg = val[0] | (val[1] << 8) | (val[2] << 16);
        mt32_check("mt32emu_play_msg_at", mt32emu_play_msg_at(context, msg, mt32_timestamp()), MT32EMU_RC_OK);
    }
}

void
mt32_sysex(uint8_t *data, unsigned int len)
{
    if (context)
        mt32_check("mt32emu_play_sysex_at", mt32emu_play_sysex_at(context, data, len, mt32_timestamp()), MT32EMU_RC_OK);
}

static int
mt32_open(mt32_roms_t roms, int mt32)
{
    char fn[512];

    panel.active = mt32;
    panel.held = 0;
    panel.knob = 100;
    panel.adc = 255;
    mt32_panel_reset(NULL);
    context = mt32emu_create_context(panel.active ? handler_mt32 : handler_cm32l, NULL);
    if (!context)
        return 0;

    mt32emu_return_code rc = MT32EMU_RC_ROM_NOT_IDENTIFIED;
    if (roms.second && *roms.second)
        rc = mt32emu_merge_and_add_rom_files(context, roms.control, roms.second);
    else if (rom_getfile(roms.control, fn, sizeof(fn)))
        rc = mt32emu_add_rom_file(context, fn);
    if (rc == MT32EMU_RC_ADDED_CONTROL_ROM && roms.pcm && rom_getfile(roms.pcm, fn, sizeof(fn)) &&
        mt32emu_add_rom_file(context, fn) == MT32EMU_RC_ADDED_PCM_ROM &&
        mt32emu_open_synth(context) == MT32EMU_RC_OK)
        return 1;

    mt32emu_free_context(context);
    context = NULL;
    return 0;
}

static void *
mt32emu_init(const device_t *info)
{
    midi_device_t *dev;

    if (!mt32_open(mt32_roms(info), info == &mt32_old_device || info == &mt32_new_device))
        return NULL;

    /* Keep the timing of the guest's MIDI events. Serialising a burst of
       controllers again in Munt can push a short note up against its Note Off. */
    mt32emu_set_midi_delay_mode(context, device_get_config_int("midi_delay")
                                             ? MT32EMU_MDM_DELAY_SHORT_MESSAGES_ONLY
                                             : MT32EMU_MDM_IMMEDIATE);

    /* The CM-32L and CM-32LN have no LCD, but munt emulates one for them as
       well, so show it for every model. */
    midi_lcd_set_type(panel.active ? MIDI_LCD_MT32_PANEL : info == &cm32ln_device ? MIDI_LCD_CM32LN : MIDI_LCD_CM32L);
    mt32_lcd_updated(NULL);

    samplerate = mt32emu_get_actual_stereo_output_samplerate(context);
    buf_size     = (samplerate / RENDER_RATE) * 2 * BUFFER_SEGMENTS * sizeof(int16_t);
    buffer_int16 = calloc(1, buf_size);

    mt32emu_set_output_gain(context, device_get_config_int("output_gain") / 100.0f);
    mt32emu_set_reverb_enabled(context, device_get_config_int("reverb"));
    mt32emu_set_reverb_output_gain(context, device_get_config_int("reverb_output_gain") / 100.0f);
    mt32emu_set_reversed_stereo_enabled(context, device_get_config_int("reversed_stereo"));
    mt32emu_set_nice_amp_ramp_enabled(context, device_get_config_int("nice_ramp"));

    /* The backend takes interleaved samples, as does givealbuffer_midi(). */
    al_set_midi(samplerate, buf_size / sizeof(int16_t));

    dev = calloc(1, sizeof(midi_device_t));

    dev->play_msg   = mt32_msg;
    dev->play_sysex = mt32_sysex;
    dev->poll       = mt32_poll;

    poll_time   = timer_get_now_u64();
    poll_sample = 0;
    atomic_store(&render_requests, 0);
    midi_out_init(dev);

    mt32_on = 1;

    start_event = thread_create_event();

    event    = thread_create_event();
    thread_h = thread_create(mt32_thread, 0);

    thread_wait_event(start_event, -1);
    thread_reset_event(start_event);

    return dev;
}

void
mt32_close(void *priv)
{
    if (!priv)
        return;

    mt32_on = 0;
    thread_set_event(event);
    thread_wait(thread_h);
    thread_destroy_event(event);
    thread_destroy_event(start_event);

    event       = NULL;
    start_event = NULL;
    thread_h    = NULL;

    if (context) {
        mt32emu_close_synth(context);
        mt32emu_free_context(context);
    }
    context = NULL;

    midi_lcd_set_type(MIDI_LCD_NONE);
    ui_sb_mt32lcd("");

    if (buffer_int16)
        free(buffer_int16);
    buffer_int16 = NULL;
}

static const device_config_t mt32_config[] = {
  // clang-format off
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
        .selection      = { { 0 } }
    },
    {
        .name           = "reverb",
        .description    = "Reverb",
        .type           = CONFIG_BINARY,
        .default_string = NULL,
        .default_int    = 1,
        .file_filter    = NULL,
        .spinner        = { 0 },
        .selection      = { { 0 } }
    },
    {
        .name           = "reverb_output_gain",
        .description    = "Reverb Output Gain",
        .type           = CONFIG_SPINNER,
        .default_string = NULL,
        .default_int    = 100,
        .file_filter    = NULL,
        .spinner        = {
            .min = 0,
            .max = 100
        },
        .selection      = { { 0 } }
    },
    {
        .name           = "reversed_stereo",
        .description    = "Reversed stereo",
        .type           = CONFIG_BINARY,
        .default_string = NULL,
        .default_int    = 0,
        .file_filter    = NULL,
        .spinner        = { 0 },
        .selection      = { { 0 } }
    },
    {
        .name           = "nice_ramp",
        .description    = "Nice ramp",
        .type           = CONFIG_BINARY,
        .default_string = NULL,
        .default_int    = 1,
        .file_filter    = NULL,
        .spinner        = { 0 },
        .selection      = { { 0 } }
    },
    {
        .name           = "midi_delay",
        .description    = "Emulate MIDI cable delay",
        .type           = CONFIG_BINARY,
        .default_string = NULL,
        .default_int    = 0,
        .file_filter    = NULL,
        .spinner        = { 0 },
        .selection      = { { 0 } }
    },
    { .name = "", .description = "", .type = CONFIG_END }
  // clang-format on
};

const device_t mt32_old_device = {
    .name          = "Roland MT-32 Emulation",
    .internal_name = "mt32",
    .flags         = 0,
    .local         = 0,
    .init          = mt32emu_init,
    .close         = mt32_close,
    .reset         = NULL,
    .available     = mt32_old_available,
    .speed_changed = NULL,
    .force_redraw  = NULL,
    .config        = mt32_config
};

const device_t mt32_new_device = {
    .name          = "Roland MT-32 (New) Emulation",
    .internal_name = "mt32_new",
    .flags         = 0,
    .local         = 1,
    .init          = mt32emu_init,
    .close         = mt32_close,
    .reset         = NULL,
    .available     = mt32_new_available,
    .speed_changed = NULL,
    .force_redraw  = NULL,
    .config        = mt32_config
};

const device_t cm32l_device = {
    .name          = "Roland CM-32L Emulation",
    .internal_name = "cm32l",
    .flags         = 0,
    .local         = 2,
    .init          = mt32emu_init,
    .close         = mt32_close,
    .reset         = NULL,
    .available     = cm32l_available,
    .speed_changed = NULL,
    .force_redraw  = NULL,
    .config        = mt32_config
};

const device_t cm32ln_device = {
    .name          = "Roland CM-32LN Emulation",
    .internal_name = "cm32ln",
    .flags         = 0,
    .local         = 3,
    .init          = mt32emu_init,
    .close         = mt32_close,
    .reset         = NULL,
    .available     = cm32ln_available,
    .speed_changed = NULL,
    .force_redraw  = NULL,
    .config        = mt32_config
};
