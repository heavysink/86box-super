/*
 * Yamaha MIDI outputs. See yamaha/README.86Box for the firmware emulator sources.
 */
#include <algorithm>
#include <array>
#include <atomic> /* before plat.h, which includes it inside extern "C" */
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

/* Only this header of the core: its other headers reuse names such as device_t. */
#include "yamaha/yamaha_xg.h"
#include "roland_roms.hpp"

extern "C" {
#include <86box/86box.h>
#include <86box/device.h>
#include <86box/mem.h>
#include <86box/midi.h>
#include <86box/midi_lcd.h>
#include <86box/plat.h>
#include <86box/rom.h>
#include <86box/timer.h>
#include <86box/ui.h>
#include <86box/sound.h>
}

using yamaha_roms = std::vector<std::vector<uint8_t>>;

static constexpr int block_frames = xg_synth::SAMPLE_RATE / RENDER_RATE; /* 441 per 10 ms poll */
/* How many finished blocks may wait for the render thread before it gives up the oldest. */
static constexpr uint64_t max_backlog = 10;
/* The guest's bytes that may wait for the render thread: what a MIDI cable carries in 2.6 s. The
   thread takes none while it starts the board up, which is about a second. */
static constexpr unsigned ring_bytes = 8192;
/* Of those, how many the board's own queue gets ahead of time: a block of MIDI at cable speed. The rest
   waits in the ring, where yamaha_late() can see it. */
static constexpr unsigned board_bytes = 32;
/* With more than this in the ring the board is further behind with its MIDI than it may be with its
   sound: max_backlog blocks at cable speed. */
static constexpr unsigned late_bytes = max_backlog * 10000 / MIDI_BYTE_US;
/* What the board is sent after a message of the guest's was lost, see yamaha_flush_host(): at most
   five bytes for each channel. */
static constexpr unsigned int recovery_bytes = 16 * 5;
/* Room that must be left after that: two sound blocks of MIDI at cable speed. A guest that goes on
   at that speed would otherwise lose its next message at once, and the board would be silenced
   again and again. */
static constexpr unsigned int recovery_spare = 64;

/* The MU90, MU100 and MU100R take a third of a processor core: too much for the emulation thread,
   where the other models are rendered. They have a render thread of their own, see yamaha_worker(). */
static bool
yamaha_uses_swp30(const device_t *device)
{
    const auto model = static_cast<xg_model>(device->local);
    return model == xg_model::mu90b || model == xg_model::mu100b || model == xg_model::mu90 || model == xg_model::mu100 || model == xg_model::mu100r;
}

/* A model's folder below sound/yamaha in the ROM folders. The MU100R is the MU100 in another case
   and takes the same files. */
static const char *
yamaha_rom_folder(const device_t *device)
{
    return static_cast<xg_model>(device->local) == xg_model::mu100r ? "mu100" : device->internal_name;
}

struct yamaha_t {
    explicit yamaha_t(const device_t *device)
        : device(device)
    {
    }
    ~yamaha_t();

    int panel = MIDI_LCD_NONE;

    // Called once per block by the thread that owns the synth.
    void update_panel(int16_t *samples)
    {
        if (!panel)
            return;
        int gain, leds = 0, cursor = -1;
        uint8_t ddram[80], cgram[64];
        const auto buttons = midi_lcd_read_controls(&gain, nullptr);
        const bool on = core->panel(buttons, ddram, cgram, leds, &cursor);
        midi_lcd_set_chars(on, ddram, cgram, leds, cursor);
        if (gain != 100)
            for (int i = 0; i < block_frames * 2; i++)
                samples[i] = (int16_t) (samples[i] * gain / 100);
    }

    const device_t         *device;
    std::optional<xg_synth> core; /* with a render thread: made and used by that thread only */
    int16_t         buffer[block_frames * 2] {};
    int             frames    = 0; /* of the current block, already rendered */
    uint128_t       poll_time = 0;
    bool            opening   = true; /* no poll yet: poll_time is when the device opened */
    /* Where the guest is in its own MIDI stream. */
    uint8_t      status         = 0;
    uint8_t      remaining      = 0;
    bool         restore_status = false;
    bool         dropping       = false;
    unsigned int reserved       = 0; /* room in the board's queue kept for the rest of the guest's message */
    uint8_t      host_bytes[xg_synth::MIDI_QUEUE] {};
    unsigned int host_len        = 0;
    bool         lost            = false; /* a channel message or reset found no room */
    uint8_t      data            = 0;     /* the first data byte of the guest's current message */
    uint16_t     down            = 0;     /* channels on which the guest holds the hold pedal down, by its last word */
    uint8_t      sysex[10] {};            /* the start of the guest's current SysEx, for yamaha_is_reset() */
    uint8_t      sysex_len       = 0;
    bool         held            = false; /* the guest's current message is a note held back, see yamaha_late() */
    uint8_t      keys[16 * 128] {};       /* Note Ons the board got for each key whose Note Off it did not get yet */
    bool         overflow_logged = false;
    bool         failed          = false;

    /* The rest is for a model with a render thread. The guest's bytes go to it through this ring, each
       with the sample it belongs to, counted from the opening of the device. */
    struct stamped {
        uint64_t frame;
        uint8_t  byte;
    };
    std::thread             worker;
    stamped                 ring[ring_bytes];
    std::atomic<unsigned>   ring_in { 0 };  /* bytes put in, by the emulation thread */
    std::atomic<unsigned>   ring_out { 0 }; /* bytes taken out, by the render thread */
    uint64_t                block = 0;      /* the 10 ms block the guest is in */
    std::mutex              mutex;          /* for the next two; never held while rendering */
    std::condition_variable wake;
    uint64_t                wanted = 0; /* blocks the guest has finished */
    bool                    stop   = false;
    int                     first  = block_frames; /* frames of block 0; set before `wanted` leaves 0 */
    /* The thread's finished blocks, for yamaha_poll() to play. Between two polls it finishes at most
       max_backlog + 1. */
    int16_t                 played[max_backlog + 2][block_frames * 2];
    std::atomic<unsigned>   played_in { 0 };  /* blocks put in, by the render thread */
    std::atomic<unsigned>   played_out { 0 }; /* blocks taken out, by the emulation thread */
    std::atomic<uint64_t>   done { 0 }; /* blocks the render thread has dealt with */
    std::string             worker_error; /* written before worker_failed is set */
    std::atomic<bool>       worker_failed { false };
};

static yamaha_t *synth;

yamaha_t::~yamaha_t()
{
    if (!worker.joinable())
        return;
    /* A thread that is still starting the board up finishes that first: about a second. */
    {
        std::lock_guard<std::mutex> lock(mutex);
        stop = true;
    }
    wake.notify_one();
    worker.join();
}

/* How many bytes the synthesizer takes now, and one byte for it. With a render thread they go into
   the ring, stamped with the guest's place in its block. */
static unsigned int
yamaha_space()
{
    if (!synth->worker.joinable())
        return (unsigned int) synth->core->midi_space();
    return (unsigned int) std::size(synth->ring) - (synth->ring_in.load(std::memory_order_relaxed) - synth->ring_out.load(std::memory_order_acquire));
}

static void
yamaha_in(uint8_t byte)
{
    if (!synth->worker.joinable()) {
        synth->core->midi_in(byte);
        return;
    }
    if (!yamaha_space())
        return;
    const unsigned in = synth->ring_in.load(std::memory_order_relaxed);
    synth->ring[in % std::size(synth->ring)] = { synth->block * block_frames + synth->frames, byte };
    synth->ring_in.store(in + 1, std::memory_order_release);
}

/* Whether the render thread is so far behind that a new note would only be played when its time has
   long gone: after a stretch of fast forward, or on a host too slow for this model. Such notes are
   left out, as the sound of that time is. All else still goes, for the notes to come: programs,
   controllers, SysEx, and the end of each note the board is playing.
   shortcut: a long, very fast forward full of controllers can still fill the ring, keep only the last
   value of each controller if someone meets that. */
static bool
yamaha_late()
{
    return synth->worker.joinable() && std::size(synth->ring) - yamaha_space() > late_bytes;
}

/* Recover global resets and selected mode changes. A setting that stops one part
   does not justify silencing every channel. The firmware accepts trailing data. */
static bool
yamaha_is_reset()
{
    if (synth->device == &fb01_device)
        return false; // FB-01 does not implement GM, GS or XG resets.
    const uint8_t *s = synth->sysex;
    if (synth->sysex_len >= 4 && s[0] == 0x7e)
        return s[2] == 0x09 && s[3] == 0x01; /* GM System On */
    if (synth->device == &mu5_device)
        return false; // The GM-only MU5 ignores GS and XG resets.
    if (synth->sysex_len >= 9 && s[0] == 0x41 && s[2] == 0x42 && s[3] == 0x12 && !s[5] && s[6] == 0x7f)
        return (s[4] == 0x40 && !s[7]) || (!s[4] && yamaha_uses_swp30(synth->device)); /* GS Reset or System Mode Set */
    if (synth->sysex_len < 7 || s[0] != 0x43)
        return false;
    /* Bulk dumps add a two-byte count before the address and a checksum after the data. */
    const bool bulk = s[1] < 0x10;
    if (bulk ? synth->sysex_len < 10 : (s[1] & 0xf0) != 0x10)
        return false;
    const uint8_t *address = s + (bulk ? 5 : 3);
    if (address[0] || address[1])
        return false;
    if (s[2] == 0x49 && address[2] == 0x12) { /* Voice Map */
        const auto model = static_cast<xg_model>(synth->device->local);
        return model == xg_model::mu100b || model == xg_model::mu100 || model == xg_model::mu100r;
    }
    /* XG System On or All Parameter Reset */
    return s[2] == 0x4c && (!bulk || !yamaha_uses_swp30(synth->device)) && (address[2] | 1) == 0x7f && !address[3];
}

/* Why the synthesizer has stopped; empty while it works. */
static const char *
yamaha_failure()
{
    if (!synth->worker.joinable())
        return synth->core->error();
    return synth->worker_failed.load(std::memory_order_acquire) ? synth->worker_error.c_str() : "";
}

/* Reads the ROM files of one firmware version and says which. The core
   checks their content against that version. Of a model with several
   versions this takes the one the settings name, or else the newest whose
   program ROM is there. */
static yamaha_roms
yamaha_load_roms(const device_t *device, int &version)
{
    const char *folder = device_get_config_string("rom_path");
    const bool  custom = folder && *folder;
    std::string prefix = custom ? folder : std::string("roms/sound/yamaha/") + yamaha_rom_folder(device);
    if (prefix.back() != '/' && prefix.back() != '\\')
        prefix += '/';

    const auto open = [&](const char *name) {
        const auto path = prefix + name;
        return std::unique_ptr<FILE, int (*)(FILE *)>(
            custom ? plat_fopen(path.c_str(), "rb") : rom_fopen(path.c_str(), (char *) "rb"), fclose);
    };

    const auto        model  = static_cast<xg_model>(device->local);
    const std::string wanted = device_get_config_string("rom_revision");
    version = -1;
    for (int v = 0; v < xg_versions(model) && version < 0; v++)
        if (wanted.empty() ? bool(open(xg_rom_files(model, v)[0].name)) : wanted == xg_version_name(model, v))
            version = v;
    /* A name this model does not have must not turn into some other firmware. */
    if (version < 0 && !wanted.empty())
        throw xg_rom_error("The settings name firmware \"" + wanted + "\", which this model does not have");
    version = std::max(version, 0); /* no program ROM at all: the newest is the one to ask for */

    const auto  files = xg_rom_files(model, version);
    yamaha_roms roms(files.size());
    for (size_t i = 0; i < files.size(); i++) {
        const auto file = open(files[i].name);
        if (!file)
            throw xg_rom_error(std::string("Could not open ") + files[i].name);
        /* One byte more than expected, so that a file that is too long fails the check. */
        roms[i].resize(files[i].size + 1);
        roms[i].resize(fread(roms[i].data(), 1, roms[i].size(), file.get()));
    }
    return roms;
}

static void
yamaha_error(const device_t *device, const std::string &reason)
{
    const auto message = reason + "\n\nUse Tools > Sound > MIDI output device > Restart device to try again.";
    always_log("%s: %s\n", device->name, reason.c_str());
    ui_msgbox_header(MBX_ERROR, const_cast<char *>(device->name), const_cast<char *>(message.c_str()));
}

static void
yamaha_overflow(const char *queue)
{
    if (!synth->overflow_logged) {
        always_log("%s: %s overflow, dropping MIDI messages. Further overflows will be suppressed.\n",
                   synth->device->name, queue);
        synth->overflow_logged = true;
    }
}

/* Commands from 86Box itself wait for a gap between the guest's messages. */
static void
yamaha_flush_host()
{
    if (synth->remaining || synth->status == 0xf0)
        return;
    /* A lost message may have been a Note Off, whose note would sound on. When there is room again
       every channel gets All Sound Off, which ends a note also while a pedal holds it. It leaves
       the pedal down, though, and the lost message may have been what lets the pedal go: its
       release, a controller reset, a reset by SysEx. A pedal left down would hold every later
       note. So the pedal's release follows, under running status, on every channel but those
       where the guest's last word was a press. A lost press is not made up for: it holds no note. */
    if (synth->lost && yamaha_space() >= recovery_bytes + recovery_spare) {
        for (uint8_t channel = 0; channel < 16; channel++) {
            /* The FB-01 predates All Sound Off and responds to All Notes Off. */
            for (uint8_t byte : { uint8_t(0xb0 | channel), uint8_t(synth->device == &fb01_device ? 0x7b : 0x78), uint8_t(0x00) })
                yamaha_in(byte);
            if (!(synth->down & (1 << channel))) {
                yamaha_in(0x40);
                yamaha_in(0x00);
            }
        }
        synth->lost           = false;
        synth->restore_status = true;
    }
    if (!synth->host_len || synth->host_len > yamaha_space())
        return;
    for (unsigned int i = 0; i < synth->host_len; i++)
        yamaha_in(synth->host_bytes[i]);
    synth->host_len       = 0;
    synth->restore_status = true;
}

/* Render the current 10 ms block up to this many frames. With a render thread nothing is rendered
   here: this is then the guest's place in the block, for the stamps of its bytes. */
static void
yamaha_render_until(int end)
{
    if (end > synth->frames) {
        if (!synth->worker.joinable())
            synth->core->render(synth->buffer + synth->frames * 2, end - synth->frames);
        synth->frames = end;
    }
    /* A failed core stays silent. Say why once. */
    if (!synth->failed && *yamaha_failure()) {
        synth->failed = true;
        yamaha_error(synth->device, yamaha_failure());
    }
    yamaha_flush_host();
}

/* Bring the synthesizer to the guest's time within the block, as roland_sync does. */
static void
yamaha_sync()
{
    const auto elapsed = (int128_t) (timer_get_now_u64() - synth->poll_time);
    const auto period  = (int128_t) TIMER_USEC * (1000000 / RENDER_RATE);
    if (elapsed > 0 && period)
        yamaha_render_until((int) (std::min(elapsed, period) * block_frames / period));
}

/* A daughterboard plays through its sound card's mixer. */
static void
yamaha_filter(int16_t *buffer)
{
    if (!filter_midi)
        return;
    for (int i = 0; i < block_frames * 2; i++) {
        double sample = buffer[i];
        filter_midi(i & 1, &sample, filter_midi_p);
        buffer[i] = (int16_t) std::clamp(std::round(sample), -32768.0, 32767.0);
    }
}

/* The render thread of a slow model. It makes the synthesizer, which takes about a second, and then renders
   each 10 ms block once the guest has finished it. All bytes of the block are in the ring by then, and
   each goes to the board at its own sample, as on the emulation thread. yamaha_poll() plays the block
   at its next turn: the sound card's mixer and the sound output are the emulation thread's. So the
   sound is one block (10 ms) later than on that thread. Nothing here makes the emulation thread wait. */
static void
yamaha_worker(yamaha_t *dev, yamaha_roms roms, int version)
{
    try {
        plat_set_thread_name(nullptr, dev->device->name); /* this thread: to find it in a task viewer */
        xg_synth &core = dev->core.emplace(static_cast<xg_model>(dev->device->local), roms, version);
        roms.clear();
        bool late_logged = false;
        for (uint64_t block = 0;; block++) {
            uint64_t wanted;
            {
                std::unique_lock<std::mutex> lock(dev->mutex);
                dev->wake.wait(lock, [&] { return dev->stop || dev->wanted > block; });
                if (dev->stop)
                    return;
                wanted = dev->wanted;
            }
            /* Too far behind to catch up: after the start-up, on a host too slow for this model, or
               with the machine in fast forward.
               The blocks in between are not played. Their bytes go to the board from the start of
               the newest block on, in order and as fast as it takes them. */
            if (wanted - block > max_backlog) {
                if (block && !late_logged) {
                    always_log("%s: the sound cannot keep up with the emulated machine and is being left out: the computer is too slow for this model, or the machine is running fast. This is logged once.\n", dev->device->name);
                    late_logged = true;
                }
                block = wanted - 1;
            }
            /* The device opened part-way through a poll period, so block 0 is only as long as what
               was left of it, after silence. A whole block there would put the board ahead of the
               guest, as a pause in the middle of its MIDI. */
            const int      frames = block ? block_frames : dev->first;
            const uint64_t start  = block * block_frames;
            int16_t        buffer[block_frames * 2] {};
            int16_t       *sound = buffer + (block_frames - frames) * 2;
            for (int at = 0; at < frames;) {
                /* Bytes whose time has come go in, as long as the board has room. */
                unsigned       out = dev->ring_out.load(std::memory_order_relaxed);
                const unsigned in  = dev->ring_in.load(std::memory_order_acquire);
                for (; out != in && dev->ring[out % std::size(dev->ring)].frame <= start + at && core.midi_space() > xg_synth::MIDI_QUEUE - board_bytes; out++)
                    core.midi_in(dev->ring[out % std::size(dev->ring)].byte);
                dev->ring_out.store(out, std::memory_order_release);
                int next = frames;
                if (out != in) {
                    /* Stop at the next byte's sample. If that byte is waiting for room, look again a
                       MIDI byte's time later: the board takes one every 14 frames. */
                    const uint64_t due = dev->ring[out % std::size(dev->ring)].frame;
                    next = due > start + at ? (int) std::min<uint64_t>(due - start, frames) : std::min(at + 14, frames);
                }
                core.render(sound + at * 2, next - at);
                at = next;
            }
            if (*core.error())
                throw std::runtime_error(core.error());
            dev->update_panel(buffer);
            const unsigned in = dev->played_in.load(std::memory_order_relaxed);
            if (in - dev->played_out.load(std::memory_order_acquire) < std::size(dev->played)) {
                memcpy(dev->played[in % std::size(dev->played)], buffer, sizeof(buffer));
                dev->played_in.store(in + 1, std::memory_order_release);
            }
            dev->done.store(block + 1, std::memory_order_release);
        }
    } catch (const std::exception &error) {
        /* Nothing may leave this thread: that would end 86Box. The emulation thread reports it. */
        dev->worker_error = *error.what() ? error.what() : "The emulation failed";
        dev->worker_failed.store(true, std::memory_order_release);
    } catch (...) {
        dev->worker_error = "The emulation failed";
        dev->worker_failed.store(true, std::memory_order_release);
    }
}

static void
yamaha_poll(void)
{
    if (synth->worker.joinable()) {
        /* What the render thread has finished is played here, through the sound card's mixer. */
        for (unsigned out = synth->played_out.load(std::memory_order_relaxed); out != synth->played_in.load(std::memory_order_acquire);
             synth->played_out.store(++out, std::memory_order_release)) {
            int16_t *block = synth->played[out % std::size(synth->played)];
            yamaha_filter(block);
            givealbuffer_midi(block, block_frames * 2);
        }
        /* The guest has finished a block: the render thread may render it. */
        if (synth->opening)
            yamaha_sync(); /* how much of this poll period the device has been open */
        {
            std::lock_guard<std::mutex> lock(synth->mutex);
            if (synth->opening)
                synth->first = synth->frames;
            synth->wanted = ++synth->block;
        }
        synth->wake.notify_one();
        synth->opening   = false;
        synth->poll_time = timer_get_now_u64();
        synth->frames    = 0;
        yamaha_render_until(0); /* reports a failure and sends waiting commands */
        return;
    }
    if (synth->opening) {
        /* The device opened part-way through a poll period. What the board has played since then is
           the end of this block, after silence. Playing a whole block here would put the board
           ahead of the guest by the rest of the period, as a pause in the middle of its MIDI. */
        yamaha_sync();
        const int played = synth->frames;
        memmove(synth->buffer + (block_frames - played) * 2, synth->buffer, played * 2 * sizeof(int16_t));
        memset(synth->buffer, 0, (block_frames - played) * 2 * sizeof(int16_t));
        synth->frames  = block_frames;
        synth->opening = false;
    }
    synth->poll_time = timer_get_now_u64();
    yamaha_render_until(block_frames);
    synth->update_panel(synth->buffer);
    yamaha_filter(synth->buffer);
    givealbuffer_midi(synth->buffer, block_frames * 2);
    synth->frames = 0;
}

/* The guest's bytes, one at a time. Returning 1 keeps them out of 86Box's own
   message parser: the board receives a serial stream, as it does on a cable. */
static int
yamaha_write(uint8_t byte)
{
    yamaha_sync();
    if (synth->failed)
        return 1;
    if (byte >= 0xf8) {
        /* Real-time bytes go through at once, wherever they fall, but not into the room kept for
           the rest of the message they fall in, nor before a silence the board is owed. */
        if (!synth->lost && yamaha_space() > synth->reserved)
            yamaha_in(byte);
        else
            yamaha_overflow("MIDI input");
        return 1;
    }

    /* A message starts at a status byte, or at a data byte under running status. */
    const bool running = byte < 0x80 && !synth->remaining && synth->status >= 0x80 && synth->status < 0xf0;
    const bool restore = running && synth->restore_status;
    const bool open    = synth->status == 0xf0 && synth->reserved; /* the board has the start of a SysEx */
    unsigned int uses  = 0;                                        /* of the room kept, by this byte */
    bool         send;
    if (byte == 0xf7 && synth->status == 0xf0) {
        /* The end mark of a SysEx goes if its start did: room was kept for it then. */
        send            = open;
        uses            = open;
        /* The board did not get all of a reset: what that would have ended is made up for. */
        synth->lost    |= synth->dropping && yamaha_is_reset();
        synth->dropping = !open;
    } else if (byte >= 0x80 || running) {
        /* A message is taken only if all of it fits. A SysEx has no known length: it is taken with
           room for its end mark, and its data stops where only that room is left. */
        uses = 1 + restore;
        const unsigned int length = byte == 0xf0 ? 2 : running ? MIDI_evt_len[synth->status] - 1u + restore
                                                              : std::max<unsigned int>(MIDI_evt_len[byte], 1);
        /* A note that would come too late waits until all of it is here: see the end of this function. */
        synth->held = ((running ? synth->status : byte) & 0xe0) == 0x80 && yamaha_late();
        /* Nothing new is taken while the board is owed its silence: a busy guest would take every
           byte the board gives back, and the silence would never fit. */
        send = !synth->held && !synth->lost && yamaha_space() >= length;
        if (!send) {
            if (!synth->held) {
                yamaha_overflow("MIDI input");
                synth->lost |= byte < 0xf0;
            }
            if (open)
                yamaha_in(0xf7); /* the message that cut the SysEx off is lost: end it for the board */
        }
        synth->reserved = send ? length : 0;
        synth->dropping = !send;
    } else {
        uses = synth->reserved && !open; /* a data byte of a message whose room is kept */
        send = !synth->dropping && yamaha_space() + uses > synth->reserved;
        if (!send && !synth->dropping) {
            yamaha_overflow("MIDI input");
            synth->dropping = true;
        }
    }
    if (send) {
        if (restore)
            yamaha_in(synth->status);
        yamaha_in(byte);
        synth->reserved      -= uses;
        synth->restore_status = false;
    } else {
        /* The next message cannot lean on a status byte the board never got. */
        synth->restore_status = true;
    }

    /* Follow the guest's stream, delivered or not, to know where its messages end. */
    if (byte >= 0x80) {
        synth->status     = byte;
        const auto length = MIDI_evt_len[byte];
        synth->remaining  = length ? length - 1 : 0;
        if (byte == 0xf0)
            synth->down = synth->sysex_len = 0; /* any SysEx may be a reset */
    } else {
        if (running)
            synth->remaining = MIDI_evt_len[synth->status] - 1;
        if (synth->remaining)
            --synth->remaining;
        if (synth->status == 0xf0) {
            if (synth->sysex_len < sizeof(synth->sysex))
                synth->sysex[synth->sysex_len++] = byte;
        } else if (synth->remaining)
            synth->data = byte;
        else if ((synth->status & 0xf0) == 0xb0) {
            /* Where the guest holds the hold pedal down (controller 64, down from 64), whether the
               board got the message or not: see yamaha_flush_host(). Controller 121 resets it. */
            const uint16_t channel = 1 << (synth->status & 0x0f);
            if (synth->data == 0x40 && byte >= 64)
                synth->down |= channel;
            else if (synth->data == 0x40 || synth->data == 0x79)
                synth->down &= ~channel;
        } else if ((synth->status & 0xe0) == 0x80) {
            /* A whole note message. One held back goes only if it ends a note the board is playing. */
            const unsigned int key = (synth->status & 0x0f) << 7 | synth->data;
            const bool         on  = synth->status >= 0x90 && byte;
            if (synth->held && !on && synth->keys[key] && !synth->lost) {
                send = yamaha_space() >= 3;
                if (send) {
                    yamaha_in(synth->status);
                    yamaha_in(synth->data);
                    yamaha_in(byte);
                } else {
                    yamaha_overflow("MIDI input");
                    synth->lost = true;
                }
            }
            if (send && on)
                synth->keys[key] += synth->keys[key] < 255;
            else if (send)
                synth->keys[key] -= synth->keys[key] > 0;
        }
    }
    yamaha_flush_host();
    return 1;
}

static void
yamaha_send_bytes(uint8_t *data, unsigned int length)
{
    yamaha_sync();
    if (synth->failed)
        return;
    if (length > sizeof(synth->host_bytes) - synth->host_len) {
        yamaha_overflow("host command queue");
        return;
    }
    memcpy(synth->host_bytes + synth->host_len, data, length);
    synth->host_len += length;
    synth->down = 0; /* 86Box's own commands are resets and All notes off; a pedal wrongly taken for up loses only its sustain */
    yamaha_flush_host();
}

static void
yamaha_msg(uint8_t *msg)
{
    if (msg[0] >= 0xf8)
        yamaha_write(msg[0]);
    else
        yamaha_send_bytes(msg, MIDI_evt_len[msg[0]]);
}

/* The guest's MIDI port was reset. The rest of a message it had begun will never come, so nothing
   waits for it any longer. The board drops the part it has at the next status byte. */
static void
yamaha_reset(void)
{
    yamaha_sync(); /* first: the commands go out at the time of the reset, not of the guest's last byte */
    synth->status = synth->remaining = 0;
    synth->dropping = synth->restore_status = false;
    synth->reserved = 0;
    yamaha_flush_host();
}

static void *
yamaha_init(const device_t *device)
{
    try {
        /* Loads and checks the ROMs and runs the firmware's start-up: about 0.1 s, or 0.4 s for the MU50.
           A model with a render thread starts up there, in about 1 s: until then it is silent, and
           the guest's bytes wait in the ring. */
        int  version;
        auto roms = yamaha_load_roms(device, version);
        auto dev  = std::make_unique<yamaha_t>(device);
        if (yamaha_uses_swp30(device))
            xg_check_roms(static_cast<xg_model>(device->local), roms, version);
        else
            dev->core.emplace(static_cast<xg_model>(device->local), roms, version);

        std::unique_ptr<midi_device_t, decltype(&free)> midi(static_cast<midi_device_t *>(calloc(1, sizeof(midi_device_t))), free);
        if (!midi)
            throw std::bad_alloc();
        dev->poll_time = timer_get_now_u64();
        al_set_midi(xg_synth::SAMPLE_RATE, block_frames * 2);
        midi->play_msg   = yamaha_msg;
        midi->play_sysex = yamaha_send_bytes;
        midi->write      = yamaha_write;
        midi->reset      = yamaha_reset;
        midi->poll       = yamaha_poll;
        switch (static_cast<xg_model>(device->local)) {
            case xg_model::fb01: dev->panel = MIDI_LCD_FB01; break;
            case xg_model::tg100: dev->panel = MIDI_LCD_TG100; break;
            case xg_model::mu90b: dev->panel = MIDI_LCD_MU90B; break;
            case xg_model::mu100b: dev->panel = MIDI_LCD_MU100B; break;
            case xg_model::mu15:   dev->panel = MIDI_LCD_MU15; break;
            case xg_model::mu5:    dev->panel = MIDI_LCD_MU5; break;
            case xg_model::mu10:   dev->panel = MIDI_LCD_MU10; break;
            case xg_model::mu50:   dev->panel = MIDI_LCD_MU50; break;
            case xg_model::mu90:   dev->panel = MIDI_LCD_MU90; break;
            case xg_model::mu100:  dev->panel = MIDI_LCD_MU100; break;
            case xg_model::mu100r: dev->panel = MIDI_LCD_MU100R; break;
            default: break;
        }
        if (yamaha_uses_swp30(device))
            dev->worker = std::thread(yamaha_worker, dev.get(), std::move(roms), version);
        midi_lcd_set_type(dev->panel);
        synth = dev.release();
        midi_out_init(midi.release());
        return synth;
    } catch (const xg_rom_error &error) {
        const auto  model   = static_cast<xg_model>(device->local);
        const auto  files   = xg_rom_files(model);
        std::string program = files[0].name;
        if (xg_versions(model) > 1) {
            program = "a program ROM (";
            for (int v = 0; v < xg_versions(model); v++)
                program += std::string(v ? ", " : "") + xg_rom_files(model, v)[0].name + " for " + xg_version_name(model, v);
            program += ")";
        }
        for (size_t i = 1; i < files.size(); i++)
            program += std::string(i + 1 < files.size() ? ", " : " and ") + files[i].name;
        yamaha_error(device, std::string(error.what()) + ".\n\nThe " + device->name + " needs " + program + ". Put them in sound/yamaha/"
                             + yamaha_rom_folder(device) + " under the 86Box ROM folder, or choose their folder in the MIDI output settings.");
        return nullptr;
    } catch (const std::exception &error) {
        yamaha_error(device, error.what());
        return nullptr;
    }
}

static void
yamaha_close(void *priv)
{
    delete static_cast<yamaha_t *>(priv);
    midi_lcd_set_type(MIDI_LCD_NONE);
    synth = nullptr;
}

static const device_config_t yamaha_config[] = {
    { .name = "rom_path", .description = "ROM folder", .type = CONFIG_DIRNAME, .default_string = "" },
    /* A firmware version's name, for a model that has several. Empty: the newest in the folder. */
    { .name = "rom_revision", .description = "Firmware", .type = CONFIG_STRING, .default_string = "" },
    { .name = "", .description = "", .type = CONFIG_END }
};

static constexpr device_t
yamaha_device(const char *name, const char *id, uintptr_t model)
{
    return { .name = name, .internal_name = id, .local = model,
             .init = yamaha_init, .close = yamaha_close, .config = yamaha_config };
}

extern const device_t db50xg_device = yamaha_device("Yamaha DB50XG", "db50xg", (uintptr_t) xg_model::db50xg);
extern const device_t db60xg_device = yamaha_device("Yamaha DB60XG", "db60xg", (uintptr_t) xg_model::db60xg);
extern const device_t fb01_device = yamaha_device("Yamaha FB-01", "fb01", (uintptr_t) xg_model::fb01);
extern const device_t tg100_device = yamaha_device("Yamaha TG100", "tg100", (uintptr_t) xg_model::tg100);
extern const device_t mu90b_device = yamaha_device("Yamaha MU90B", "mu90b", (uintptr_t) xg_model::mu90b);
extern const device_t mu100b_device = yamaha_device("Yamaha MU100B", "mu100b", (uintptr_t) xg_model::mu100b);
extern const device_t mu15_device   = yamaha_device("Yamaha MU15", "mu15", (uintptr_t) xg_model::mu15);
extern const device_t mu5_device    = yamaha_device("Yamaha MU5", "mu5", (uintptr_t) xg_model::mu5);
extern const device_t mu10_device   = yamaha_device("Yamaha MU10", "mu10", (uintptr_t) xg_model::mu10);
extern const device_t mu50_device   = yamaha_device("Yamaha MU50", "mu50", (uintptr_t) xg_model::mu50);
extern const device_t mu90_device   = yamaha_device("Yamaha MU90", "mu90", (uintptr_t) xg_model::mu90);
extern const device_t mu100_device  = yamaha_device("Yamaha MU100", "mu100", (uintptr_t) xg_model::mu100);
extern const device_t mu100r_device = yamaha_device("Yamaha MU100R", "mu100r", (uintptr_t) xg_model::mu100r);

/* The files of every model and firmware version, for the ROM scan of the settings. */
std::vector<RolandRomSet>
yamaha_rom_sets()
{
    std::vector<RolandRomSet> result;
    for (const auto *device : { &db50xg_device, &db60xg_device, &mu50_device, &mu90_device, &mu100_device, &mu100r_device, &mu5_device, &mu10_device,
                                &fb01_device, &tg100_device, &mu90b_device, &mu100b_device, &mu15_device }) {
        const auto model = static_cast<xg_model>(device->local);
        for (int version = 0; version < xg_versions(model); version++) {
            RolandRomSet set { device->internal_name, xg_version_name(model, version), {} };
            for (const auto &file : xg_rom_files(model, version)) {
                RolandRomSet::Chip chip { file.name, file.size, {} };
                for (size_t i = 0; i < chip.sha256.size(); i++)
                    sscanf(file.sha256 + i * 2, "%2hhx", &chip.sha256[i]);
                set.chips.push_back(chip);
            }
            result.push_back(std::move(set));
        }
    }
    return result;
}
