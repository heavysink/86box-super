/* Exercise the sound section and INI serializer across a cold reload. */
#include "../../src/config.c"

int sound_card_current[SOUND_CARD_MAX], midi_output_device_current, midi_input_device_current;
int mpu401_standalone_enable, fm_driver, cms_legacy;
int sound_input_enabled, sound_sample_rate, sb_input_rate;
char sound_input_dev_name[512];

int sound_card_get_from_internal_name(const char *s) { return 1; }
const char *sound_card_get_internal_name(int id) { return "none"; }
int midi_out_device_get_from_internal_name(char *s) { return !strcmp(s, "scc1"); }
const char *midi_out_device_get_internal_name(int id) { return id ? "scc1" : "none"; }
int midi_in_device_get_from_internal_name(char *s) { return 0; }
const char *midi_in_device_get_internal_name(int id) { return "none"; }
void fm_radio_load_ini(void *ini) {}
void fm_radio_save_ini(void *ini) {}
void fatal(const char *fmt, ...) { fprintf(stderr, "%s\n", fmt); exit(EXIT_FAILURE); }
FILE *plat_fopen(const char *path, const char *mode) { return fopen(path, mode); }
FILE *rom_fopen(const char *path, char *mode) { return fopen(path, mode); }

#ifdef _WIN32
size_t
mbstoc16s(uint16_t dst[], const char src[], int len)
{
    return MultiByteToWideChar(CP_UTF8, 0, src, -1, (LPWSTR) dst, len);
}
size_t
c16stombs(char dst[], const uint16_t src[], int len)
{
    return WideCharToMultiByte(CP_UTF8, 0, (LPCWCH) src, -1, dst, len, NULL, NULL);
}
#else
#    include <strings.h>
int stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
#endif

static void
round_trip(const char *path, int enabled, int forced, int expected)
{
    config = ini_new();
    ini_set_string(config, "Sound", "midi_device", "scc1");
    ini_set_int(config, "Sound", "mpu401_standalone", enabled);
    if (forced >= 0)
        ini_set_int(config, "Sound", "mpu401_standalone_forced", forced);
    load_sound();
    if (mpu401_standalone_enable != expected)
        fatal("Unexpected standalone preference after load");
    save_sound();
    ini_write(config, path);
    ini_close(config);

    config = ini_read(path);
    if (!config || ini_get_string(config, "Sound", "mpu401_standalone_forced", NULL) ||
        ini_get_int(config, "Sound", "mpu401_standalone", -1) != (expected ? 1 : -1))
        fatal("Unexpected saved MPU-401 configuration");
    mpu401_standalone_enable = !expected;
    midi_output_device_current = 0;
    load_sound();
    if (mpu401_standalone_enable != expected || !midi_output_device_current)
        fatal("Unexpected standalone preference or MIDI output after reload");
    ini_close(config);
    remove(path);
}

int
main(int argc, char **argv)
{
    if (argc != 2)
        return 1;
    /* enabled, forced (-1 if absent), expected preference */
    round_trip(argv[1], 1, 1, 0);
    round_trip(argv[1], 1, 0, 1);
    round_trip(argv[1], 1, -1, 1);
    round_trip(argv[1], 0, -1, 0);
    return 0;
}
