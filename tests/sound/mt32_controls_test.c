/* Exercise 86Box's Munt panel without distributing control or PCM ROMs. */
#include "../../src/sound/midi_mt32.c"

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%d: %s\n", __LINE__, #e); return 1; } } while (0)

static struct mt32emu_data { uint32_t samples, voices; } synth;
static uint8_t  patches[9 * 16], master;
static const char *display;

void ui_sb_mt32lcd(char *str) { (void) str; }
uint32_t mt32emu_get_internal_rendered_sample_count(mt32emu_const_context c) { return synth.samples; }
uint32_t mt32emu_get_part_states(mt32emu_const_context c) { return synth.voices; }
const char *mt32emu_get_patch_name(mt32emu_const_context c, uint8_t part) { return "Piano"; }
void mt32emu_set_main_display_mode(mt32emu_const_context c) { display = "Main"; }
void mt32emu_render_bit16s(mt32emu_const_context c, int16_t *out, uint32_t len) { synth.samples += len; }

mt32emu_boolean
mt32emu_get_display_state(mt32emu_const_context c, char *text, mt32emu_boolean narrow)
{
    strcpy(text, display);
    return MT32EMU_BOOL_TRUE; /* Even a local write lights Munt's own lamp. */
}

void
mt32emu_read_memory(mt32emu_const_context c, uint32_t addr, uint32_t len, uint8_t *dst)
{
    unsigned offset = addr - (3u << 14);
    if (len > sizeof(patches) || offset > sizeof(patches) - len)
        abort();
    memcpy(dst, patches + offset, len);
}

void
mt32emu_write_sysex(mt32emu_const_context c, uint8_t device, const uint8_t *data, uint32_t len)
{
    handler_mt32.v1->onMIDIMessagePlayed(NULL);
    if (device != 0x10 || len < 4)
        abort();
    unsigned offset = data[1] * 128 + data[2];
    if (data[0] == 0x10 && offset == 0x16 && len == 4)
        master = data[3];
    else if (data[0] == 3 && offset + len - 3 <= sizeof(patches))
        memcpy(patches + offset, data + 3, len - 3);
    else
        abort();
}

static midi_lcd_t
tick(uint32_t buttons, int knob)
{
    midi_lcd_t lcd;
    midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, buttons, knob);
    mt32_stream_int16(NULL, 320);
    midi_lcd_get(&lcd);
    return lcd;
}

int
main(void)
{
    context = &synth;
    panel.active = 1;
    panel.knob = 100;
    panel.adc = 255;
    mt32_panel_reset(NULL);
    midi_lcd_set_type(MIDI_LCD_MT32_PANEL);
    CHECK(!tick(0, 75).led && master == 75);
    CHECK(!tick(1u << MT32_RHYTHM, 40).led && patches[8 * 16 + 8] == 40);
    CHECK(!tick(1u << MT32_PART4, 60).led && patches[3 * 16 + 8] == 60);
    CHECK(strstr(tick(1u << MT32_GROUP, 100).text, "4>Effects"));
    CHECK(patches[3 * 16] == 1 && patches[3 * 16 + 1] == 58);
    CHECK(strstr(tick(0, 0).text, "4>Piano"));
    CHECK(!tick(1u << MT32_SOUND, 100).led && patches[3 * 16 + 1] == 7);
    display = "Exc. Checksum error ";
    CHECK(!strcmp(tick(0, 100).text, "Exc. Checksum error "));
    display = "Main";
    CHECK(strstr(tick(0, 100).text, ">Piano"));

    /* A concurrent turn must neither hide nor prolong a guest blink. */
    synth.samples = UINT32_MAX - 400;
    handler_mt32.v1->onMIDIMessagePlayed(NULL);
    for (int i = 0; i < 7; ++i)
        CHECK(tick(1u << MT32_MASTER, 90 - i).led);
    CHECK(!tick(0, 80).led);
    synth.voices = 1;
    CHECK(tick(0, 70).led);
    synth.voices = 1u << 8;
    CHECK(!tick(0, 60).led);
    return 0;
}
