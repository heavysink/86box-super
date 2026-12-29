// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <unistd.h>
#include "../../src/sound/midi_rtmidi.cpp"

static ini_t ini;
extern "C" int stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
extern "C" ini_t config_get_ini() { return ini; }
extern "C" void midi_out_init(midi_device_t *) {}
extern "C" void midi_out_close() {}
static std::string passedOn; // S = SysEx, M = message, each with its length
extern "C" void midi_in_sysex(uint8_t *, uint32_t size) { passedOn += "S" + std::to_string(size) + " "; }
extern "C" void midi_in_msg(uint8_t *, uint32_t size) {
    passedOn += "M" + std::to_string(size) + " ";
}
#ifndef pclog
extern "C" void pclog(const char *, ...) {}
#endif

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

int main()
{
    // A SysEx may come in parts, and one ALSA event may hold several controllers.
    const auto feed = [](std::vector<uint8_t> msg) {
        passedOn.clear();
        rtmidi_input_callback(0, &msg, nullptr);
        return passedOn;
    };
    CHECK(feed({0xf0, 1, 2, 0xf8}) == "S3 M1 ");
    CHECK(feed({3, 4, 0xf7}) == "S3 ");
    CHECK(feed({0xf7}) == "S1 ");
    CHECK(feed({0xf8}) == "M1 ");
    CHECK(feed({0xb0, 101, 0, 0xb0, 100, 0, 0xb0, 6, 2, 0xb0, 38, 0}) == "M3 M3 M3 M3 ");

    std::vector<RtMidi::Api> apis;
    RtMidi::getCompiledApi(apis);
    if (access("/dev/snd/seq", W_OK) || std::find(apis.begin(), apis.end(), RtMidi::LINUX_ALSA) == apis.end())
        return 77;

    ini = ini_new();
    const auto client = "OutputTest-" + std::to_string(getpid());
    RtMidiIn target(RtMidi::LINUX_ALSA, client);
    target.openVirtualPort("A");
    midiout = new RtMidiOut(RtMidi::LINUX_ALSA, client);
    unsigned port = 0;
    while (port < midiout->getPortCount() && midiout->getPortName(port).find(client + ":A ") != 0)
        ++port;
    CHECK(port < midiout->getPortCount());
    config_set_int(SYSTEM_MIDI_NAME, "midi", port);
    auto *device = rtmidi_output_init(nullptr);
    CHECK(device);
    CHECK(static_cast<midi_device_t *>(device)->sysex_part == 3072);
    rtmidi_output_close(device);
    free(device);
    ini_close(ini);
}
