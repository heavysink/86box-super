/* Exercise Munt startup and the same render callbacks as the emulator. */
#include "../../src/sound/midi_mt32.c"

void ui_sb_mt32lcd(char *str) { (void) str; }

int
rom_getfile(const char *path, char *out, int size)
{
    int len = snprintf(out, size, "%s", path);
    return len > 0 && len < size;
}

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%d: %s\n", __LINE__, #e); return 1; } } while (0)

static midi_lcd_t
edit(uint32_t buttons, int knob)
{
    int16_t buf[640];
    midi_lcd_t lcd;
    midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, buttons, knob);
    midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 0, knob);
    for (int i = 0; i < 5; ++i)
        mt32_stream_int16(buf, 320);
    midi_lcd_get(&lcd);
    return lcd;
}

static int
parameter(unsigned bank, unsigned offset)
{
    uint8_t value = 0xff;
    mt32emu_read_memory(context, (bank << 14) + offset, 1, &value);
    return value;
}

int
main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--split")) {
        const char *a = getenv("MT32_CONTROL_A");
        const char *b = getenv("MT32_CONTROL_B");
        const char *pcm = getenv("MT32_PCM");
        if (!a || !b || !pcm)
            return 77;
        CHECK(mt32_open((mt32_roms_t) { a, pcm, b }, 1));
        CHECK(panel.active);
        mt32emu_close_synth(context);
        mt32emu_free_context(context);
        return 0;
    }
    if (argc == 2) {
        /* An existing non-ROM file exercises rejection without private ROMs. */
        CHECK(!mt32_open((mt32_roms_t) { argv[1], argv[1], NULL }, 1));
        CHECK(!context);
        return 0;
    }
    const char *dir = getenv("MT32_ROM_DIR");
    if (!dir || !*dir)
        return 77;
    char control[512], pcm[512];
    snprintf(control, sizeof(control), "%s/MT32_CONTROL.ROM", dir);
    snprintf(pcm, sizeof(pcm), "%s/MT32_PCM.ROM", dir);
    CHECK(!mt32_open((mt32_roms_t) { control, control, NULL }, 1)); /* Wrong PCM after accepting the control ROM. */
    CHECK(!context);
    CHECK(mt32_open((mt32_roms_t) { control, pcm, NULL }, 1));
    midi_lcd_set_type(MIDI_LCD_MT32_PANEL);

    CHECK(!edit(0, 75).led);
    CHECK(!edit(0, 100).led);
    CHECK(edit(1u << MT32_PART4, 100).text[0] == '4');
    uint8_t message[] = { 0xf0, 0x41, 0x10, 0x16, 0x12, 0x20, 0, 0, 'H', 'E', 'L', 'L', 'O', 0, 0xf7 };
    mt32emu_play_sysex_now(context, message, sizeof(message));
    CHECK(strstr(edit(0, 100).text, "Checksum error"));
    for (int i = 0; i < 27; i++)
        edit(0, 100);
    CHECK(edit(0, 100).text[0] == '4');
    message[13] = 0x6c;
    mt32emu_play_sysex_now(context, message, sizeof(message));
    midi_lcd_t lcd = edit(0, 100);
    CHECK(lcd.led && lcd.text[0] == '4');
    CHECK(!edit(0, 60).led);
    CHECK(strstr(edit(0, 60).text, "vol> 60"));
    CHECK(parameter(3, 3 * 16 + 8) == 60);
    CHECK(strstr(edit(1u << MT32_GROUP, 0).text, ">Piano"));
    CHECK(strstr(edit(1u << MT32_SOUND, 100).text, "Piano  >"));
    CHECK(parameter(3, 3 * 16) == 0 && parameter(3, 3 * 16 + 1) == 7);
    edit(1u << MT32_GROUP, 0);
    CHECK(strstr(edit(0, 101).text, ">Effects"));
    CHECK(parameter(3, 3 * 16) == 1 && parameter(3, 3 * 16 + 1) == 58);
    mt32emu_play_msg_now(context, 0x00c4); /* Guest selects program 0 on part 4. */
    CHECK(strstr(edit(0, 100).text, ">Piano"));
    CHECK(strstr(edit(1u << MT32_RHYTHM, 40).text, "Rhythm"));
    CHECK(parameter(3, 8 * 16 + 8) == 40);
    edit(1u << MT32_MASTER, 40);
    CHECK(strstr(edit(0, 75).text, "vol: 75"));
    CHECK(parameter(0x10, 0x16) == 75 && parameter(3, 8 * 16 + 8) == 40);

    /* Both clicks and the turn occur before the next render. */
    midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 1u << MT32_MASTER, 75);
    midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 0, 75);
    midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 1u << MT32_PART1, 75);
    midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 0, 75);
    CHECK(strstr(edit(0, 10).text, "vol> 10"));
    CHECK(parameter(0x10, 0x16) == 75 && parameter(3, 8) == 10);

    /* First detent of each group on an upward sweep with firmware 1.07. */
    const int start[] = { 0, 2, 4, 6, 8, 10, 12, 14, 15, 17, 19, 21, 23, 25, 27, 29, 30 };
    edit(1u << MT32_GROUP, 0);
    for (int i = 0; i < 17; ++i) {
        int step = start[i];
        if (i) {
            edit(0, ((step - 1) * 100 + 16) / 32);
            CHECK(parameter(3, 0) * 64 + parameter(3, 1) == mt32_groups[i - 1].first);
        }
        edit(0, (step * 100 + 16) / 32);
        CHECK(parameter(3, 0) * 64 + parameter(3, 1) == mt32_groups[i].first);
    }
    edit(0, 100);
    CHECK(strstr(edit(0, 94).text, ">Percusn"));
    CHECK(strstr(edit(0, 47).text, ">Strings"));
    CHECK(strstr(edit(1u << MT32_SOUND, 72).text, "Cello 2"));
    CHECK(strstr(edit(0, 75).text, "Contrabass"));
    edit(1u << MT32_GROUP, 0);
    CHECK(strstr(edit(1u << MT32_SOUND, 50).text, "ElecPiano3"));

    /* The guest edits the temporary timbre while a note is playing. */
    const uint8_t custom[] = { 4, 0, 0, 'C', 'U', 'S', 'T', 'O', 'M' };
    mt32emu_write_sysex(context, 0x10, custom, sizeof(custom));
    mt32emu_play_msg_now(context, 0x643c91);
    CHECK(edit(0, 50).led);
    CHECK(mt32emu_get_part_states(context) & 1);
    CHECK(strstr(edit(0, 49).text, "CUSTOM"));
    CHECK(strstr(edit(0, 53).text, "CUSTOM"));
    CHECK(mt32emu_get_part_states(context) & 1);
    CHECK(strstr(edit(1u << MT32_GROUP, 0).text, "CUSTOM"));
    CHECK(mt32emu_get_part_states(context) & 1);
    mt32emu_free_context(context);
    return 0;
}
