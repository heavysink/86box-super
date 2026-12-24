// SPDX-License-Identifier: GPL-2.0-or-later
// Host-side MC-80EX transport. The VE-GS Pro plugin owns synthesis.
#include "midi_mc80.h"
#include "mc80_firmware.h"
#include <algorithm>

namespace MC80 {
std::mutex mutex;
Sequencer seq;

void
Sequencer::setBpm(int value)
{
    const int old = speed();
    bpm = value;
    phase = int(int64_t(phase) * speed() / old);
}

void
Sequencer::setFirmware(std::shared_ptr<Firmware> engine)
{
    stop();
    // Live input may still be held on either port, outside the song's channel mask.
    silence = 0xffffffff;
    reset = 0;
    firmware = std::move(engine);
}

void
Sequencer::stop()
{
    silence |= sounding | sustain;
    playing = recording = false;
}

void
Sequencer::silenceMuted()
{
    // Each track key covers the corresponding channel on both ports.
    silence |= (sounding | sustain) & (muted() * 0x10001u);
}

void
Sequencer::rewind()
{
    if (step) {
        while (step)
            std::swap(song, chain[--step]);
        for (auto &mark : marks)
            mark = -1;
    }
    seek(0);
}

void
Sequencer::seek(int position)
{
    silence |= sounding | sustain;
    tick = std::clamp(position, 0, song.end);
    phase = 0;
    tempo = 500000;
    next = 0;
    while (next < song.events.size() && song.events[next].tick < tick) {
        if (song.events[next].tempo)
            tempo = song.events[next].tempo;
        ++next;
    }
}

void
Sequencer::load(Song &&s)
{
    stop();
    chain.clear();
    step = 0;
    song = std::move(s);
    seek(0);
    bpm = transpose = mute = solo = selected = 0;
    full = dirty = false;
    for (auto &mark : marks)
        mark = -1;
}

void
Sequencer::record()
{
    const int initialTempo = speed();
    load({"New recording", {{0, {}, 0, initialTempo}}});
    tempo = initialTempo;
    recordedBytes = 0;
    recording = true;
}

static void
capture(Sequencer &s, const uint8_t *data, unsigned length, int port)
{
    if (data[0] < 0x80 || data[0] > 0xf0 || port > 1 || (data[0] == 0xf0 && data[length - 1] != 0xf7))
        return;
    if (data[0] < 0xf0)
        s.activity[data[0] & 15] = 12;
    if (!s.recording)
        return;
    // Leave space for the SMF header, deltas, port changes and end marker.
    if (s.song.events.size() >= maxEvents || length > CLAP_EVT_MAX_SYSEX_BYTES
        || length + 14 > maxBytes - 64 - s.recordedBytes
        || (s.song.events.size() >= 1024 && s.tick - s.song.events[s.song.events.size() - 1024].tick < 48)) {
        s.full = true;
        s.stop();
        return;
    }
    s.song.events.push_back({s.tick, {data, data + length}, port});
    s.recordedBytes += length + 14;
    s.dirty = true;
}

static void
silenceChannels(Sequencer &s, clap_event_list_t *events, int offset, bool prepend = false)
{
    const auto first = events->event_count;
    for (int i = 0; s.silence && i < 32; ++i) {
        if (!(s.silence & (1u << i)))
            continue;
        uint8_t cc[] = {uint8_t(0xb0 | (i & 15)), 64, 0};
        clap_event_list_add_midi(events, cc, 3, offset, i / 16);
        if (s.silence == 0xffffffff || (s.sounding & (1u << i))) {
            cc[1] = 123;
            clap_event_list_add_midi(events, cc, 3, offset, i / 16);
        }
    }
    s.sounding &= ~s.silence;
    s.sustain &= ~s.silence;
    s.silence = 0;
    if (prepend && first && first != events->event_count)
        std::rotate(events->event_offsets, events->event_offsets + first, events->event_offsets + events->event_count);
}

static void
send(Sequencer &s, clap_event_list_t *out, const Event &e, int offset)
{
    if (e.tempo) {
        s.tempo = e.tempo;
        return;
    }
    const auto &data = e.data;
    if (data[0] == 0xf0) {
        clap_event_list_add_sysex(out, data.data(), data.size(), offset, e.port);
        return;
    }
    const int channel = data[0] & 15;
    if (s.muted() & (1 << channel))
        return;
    const auto bit = 1u << (channel + 16 * e.port);
    uint8_t msg[] = {data[0], data[1], data.size() == 3 ? data[2] : uint8_t(0)};
    if (msg[0] < 0xb0) {
        if (channel != 9) {
            const int key = msg[1] + s.transpose;
            if (key < 0 || key > 127)
                return;
            msg[1] = key;
        }
        s.sounding |= bit;
        s.activity[channel] = 12;
    } else if ((msg[0] & 0xf0) == 0xb0 && msg[1] == 64)
        s.sustain = msg[2] >= 64 ? s.sustain | bit : s.sustain & ~bit;
    clap_event_list_add_midi(out, msg, data.size(), offset, e.port);
}
} // namespace MC80

void
mc80_init(const char *folder)
{
    std::lock_guard lock(MC80::mutex);
    const int volume = MC80::seq.volume; // The panel dial survives a VM reset.
    MC80::seq = {};
    MC80::seq.volume = volume;
    if (folder)
        MC80::seq.folder = folder;
}

float
mc80_process(clap_event_list_t *events, int frames)
{
    using namespace MC80;
    std::lock_guard lock(mutex);
    auto &s = seq;
    if (s.firmware) {
        const bool release = s.firmware->process(events, frames);
        silenceChannels(s, events, 0, true);
        if (release) {
            s.silence = 0xffffffff;
            silenceChannels(s, events, std::max(0, frames - 1));
        }
        return s.volume / 100.0f;
    }
    for (auto &level : s.activity)
        level = std::max(0, level - 1);

    // The list initially contains only the guest's live input, already routed by F5.
    for (size_t i = 0; i < events->event_count; ++i) {
        auto *event = clap_event_list_get(events, i);
        if (event->type == CLAP_EVENT_MIDI) {
            auto *m = reinterpret_cast<const clap_event_midi_t *>(event);
            capture(s, m->data, (m->data[0] & 0xe0) == 0xc0 ? 2 : 3, m->port_index);
        } else if (event->type == CLAP_EVENT_MIDI_SYSEX) {
            auto *m = reinterpret_cast<const clap_event_midi_sysex_t *>(event);
            if (m->size >= 2 && m->buffer[0] == 0xf0)
                capture(s, m->buffer, m->size, m->port_index);
        }
    }
    silenceChannels(s, events, 0, true);
    if (s.reset) {
        static const uint8_t gm[] = {0xf0, 0x7e, 0x7f, 9, 1, 0xf7};
        static const uint8_t gs[] = {0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0, 0x7f, 0, 0x41, 0xf7};
        clap_event_list_add_sysex(events, s.reset == 2 ? gm : gs, s.reset == 2 ? sizeof(gm) : sizeof(gs), 0, 0);
        s.reset = 0;
    }

    // At 48 kHz and 480 PPQN one sample advances 10,000 / tempo ticks.
    // Carry fractional ticks across render blocks and tempo changes.
    int eventsLeft = 1024, transitionsLeft = 100;
    for (int frame = 0; frame < frames && (s.playing || s.recording);) {
        if (s.recording) {
            if (s.tick == maxTick) {
                s.song.end = maxTick;
                s.full = true;
                s.stop();
                break;
            }
        } else {
            while (s.next < s.song.events.size() && s.song.events[s.next].tick <= s.tick) {
                if (!eventsLeft--)
                    return s.volume / 100.0f;
                send(s, events, s.song.events[s.next++], frame);
            }
            if (s.tick >= s.song.end) {
                const int remainder = s.phase;
                s.stop();
                if (s.step < s.chain.size()) {
                    // Songs are decoded on the UI thread. Swap without allocating here.
                    std::swap(s.song, s.chain[s.step++]);
                    for (auto &mark : s.marks)
                        mark = -1;
                    s.seek(0);
                } else if (s.repeat && (s.song.end || s.step))
                    s.rewind();
                else
                    break;
                s.playing = true;
                s.phase = remainder;
                silenceChannels(s, events, frame);
                // Bound zero-length repeating chains without delaying ordinary transitions.
                if (!--transitionsLeft)
                    break;
                continue;
            }
        }
        // Round tick boundaries to the nearest sample, ties to even.
        const int remaining = s.speed() - s.phase;
        const int step = std::max(0, (remaining + 4999 + ((frame + remaining / 10000) & 1)) / 10000);
        if (step > frames - frame) {
            s.phase += (frames - frame) * 10000;
            break;
        }
        frame += step;
        s.phase = step * 10000 - remaining;
        ++s.tick;
    }
    if (s.recording)
        s.song.end = s.tick;
    return s.volume / 100.0f;
}
