// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "clap/clap_event_list.h"

#define EMU88_MC80EX 29

#ifdef __cplusplus
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace MC80 {
constexpr int quarter = 480;
constexpr int maxTick = 0xfffffff;
constexpr unsigned maxEvents = 200000;
constexpr unsigned maxBytes = 8 * 1024 * 1024;

struct Event {
    int tick;
    std::vector<uint8_t> data;
    int port = 0;
    int tempo = 0; // microseconds per quarter for tempo events
};

struct Song {
    std::string title;
    std::vector<Event> events;
    int end = 0;
};

struct Display {
    bool playing = false, recording = false, repeat = false, dirty = false, full = false;
    int tick = 0, tempo = 500000, bpm = 0, transpose = 0, volume = 100;
    int mute = 0, solo = 0, selected = 0, marks[4] = {-1, -1, -1, -1};
    int activity[16] = {};
    int muted() const { return solo ? 0xffff ^ solo : mute; }
    int speed() const { return bpm ? 60000000 / bpm : tempo; }
};

class Firmware;
struct Sequencer : Display {
    std::shared_ptr<Firmware> firmware;
    std::string folder;
    Song song;
    std::vector<Song> chain;
    size_t step = 0;
    int reset = 0;
    unsigned recordedBytes = 0;
    size_t next = 0;
    int phase = 0;
    uint32_t sounding = 0, sustain = 0, silence = 0;

    void setBpm(int bpm);
    void setFirmware(std::shared_ptr<Firmware> engine);
    void stop();
    void rewind();
    void silenceMuted();
    void seek(int position);
    void load(Song &&s);
    void record();
};

// One MIDI output per VM. Hold only for state changes, never file I/O or painting.
extern std::mutex mutex;
extern Sequencer seq;
}

extern "C" {
#endif
void mc80_init(const char *folder);
float mc80_process(clap_event_list_t *events, int frames);
#ifdef __cplusplus
}
#endif
