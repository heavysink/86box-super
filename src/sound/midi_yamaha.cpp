/*
 * Yamaha DB50XG, DB60XG and MU50 MIDI outputs. The synthesizer core in yamaha/ runs
 * the boards' own firmware (BSD-3-Clause, from MAME; see yamaha/README.86Box).
 */
#include <algorithm>
#include <array>
#include <atomic> /* before plat.h, which includes it inside extern "C" */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

/* Only this header of the core: its other headers reuse names such as device_t. */
#include "yamaha/yamaha_xg.h"
#include "roland_roms.hpp"

extern "C" {
#include <86box/86box.h>
#include <86box/device.h>
#include <86box/mem.h>
#include <86box/midi.h>
#include <86box/plat.h>
#include <86box/rom.h>
#include <86box/timer.h>
#include <86box/ui.h>
#include <86box/sound.h>
}

using yamaha_roms = std::array<std::vector<uint8_t>, 3>;

static constexpr int block_frames = xg_synth::SAMPLE_RATE / RENDER_RATE; /* 441 per 10 ms poll */

struct yamaha_t {
    yamaha_t(const device_t *device, const yamaha_roms &roms, int version)
        : device(device)
        , core(static_cast<xg_model>(device->local), roms, version)
    {
    }

    const device_t *device;
    xg_synth        core;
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
    bool         overflow_logged = false;
    bool         failed          = false;
};

static yamaha_t *synth;

/* Reads the three ROM files of one firmware version and says which. The core
   checks their content against that version. Of a model with several
   versions this takes the one the settings name, or else the newest whose
   program ROM is there. */
static yamaha_roms
yamaha_load_roms(const device_t *device, int &version)
{
    const char *folder = device_get_config_string("rom_path");
    const bool  custom = folder && *folder;
    std::string prefix = custom ? folder : std::string("roms/sound/yamaha/") + device->internal_name;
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
        throw std::runtime_error("The settings name firmware \"" + wanted + "\", which this model does not have");
    version = std::max(version, 0); /* no program ROM at all: the newest is the one to ask for */

    yamaha_roms roms;
    const auto  files = xg_rom_files(model, version);
    for (size_t i = 0; i < files.size(); i++) {
        const auto file = open(files[i].name);
        if (!file)
            throw std::runtime_error(std::string("Could not open ") + files[i].name);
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
    if (!synth->host_len || synth->remaining || synth->status == 0xf0 || synth->host_len > synth->core.midi_space())
        return;
    for (unsigned int i = 0; i < synth->host_len; i++)
        synth->core.midi_in(synth->host_bytes[i]);
    synth->host_len       = 0;
    synth->restore_status = true;
}

/* Render the current 10 ms block up to this many frames. */
static void
yamaha_render_until(int end)
{
    if (end > synth->frames) {
        synth->core.render(synth->buffer + synth->frames * 2, end - synth->frames);
        synth->frames = end;
    }
    /* A failed core stays silent. Say why once. */
    if (!synth->failed && *synth->core.error()) {
        synth->failed = true;
        yamaha_error(synth->device, synth->core.error());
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

static void
yamaha_poll(void)
{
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
    /* A daughterboard plays through its sound card's mixer. */
    if (filter_midi) {
        for (int i = 0; i < block_frames * 2; i++) {
            double sample = synth->buffer[i];
            filter_midi(i & 1, &sample, filter_midi_p);
            synth->buffer[i] = (int16_t) std::clamp(std::round(sample), -32768.0, 32767.0);
        }
    }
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
           the rest of the message they fall in. */
        if (synth->core.midi_space() > synth->reserved)
            synth->core.midi_in(byte);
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
        synth->dropping = !open;
    } else if (byte >= 0x80 || running) {
        /* A message is taken only if all of it fits. A SysEx has no known length: it is taken with
           room for its end mark, and its data stops where only that room is left. */
        uses = 1 + restore;
        const unsigned int length = byte == 0xf0 ? 2 : running ? MIDI_evt_len[synth->status] - 1u + restore
                                                              : std::max<unsigned int>(MIDI_evt_len[byte], 1);
        send = synth->core.midi_space() >= length;
        if (!send) {
            yamaha_overflow("MIDI input");
            if (open)
                synth->core.midi_in(0xf7); /* the message that cut the SysEx off is lost: end it for the board */
        }
        synth->reserved = send ? length : 0;
        synth->dropping = !send;
    } else {
        uses = synth->reserved && !open; /* a data byte of a message whose room is kept */
        send = !synth->dropping && synth->core.midi_space() + uses > synth->reserved;
        if (!send && !synth->dropping) {
            yamaha_overflow("MIDI input");
            synth->dropping = true;
        }
    }
    if (send) {
        if (restore)
            synth->core.midi_in(synth->status);
        synth->core.midi_in(byte);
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
    } else {
        if (running)
            synth->remaining = MIDI_evt_len[synth->status] - 1;
        if (synth->remaining)
            --synth->remaining;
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
        /* Loads and checks the ROMs and runs the firmware's start-up: about 0.1 s, or 0.4 s for the MU50. */
        int        version;
        const auto roms = yamaha_load_roms(device, version);
        auto       dev  = std::make_unique<yamaha_t>(device, roms, version);

        auto *midi = static_cast<midi_device_t *>(calloc(1, sizeof(midi_device_t)));
        if (!midi)
            throw std::bad_alloc();
        dev->poll_time = timer_get_now_u64();
        al_set_midi(xg_synth::SAMPLE_RATE, block_frames * 2);
        midi->play_msg   = yamaha_msg;
        midi->play_sysex = yamaha_send_bytes;
        midi->write      = yamaha_write;
        midi->reset      = yamaha_reset;
        midi->poll       = yamaha_poll;
        synth            = dev.release();
        midi_out_init(midi);
        return synth;
    } catch (const std::exception &error) {
        const auto  model   = static_cast<xg_model>(device->local);
        const auto  files   = xg_rom_files(model);
        std::string program = files[0].name;
        if (xg_versions(model) > 1) {
            program = "a program ROM (";
            for (int v = 0; v < xg_versions(model); v++)
                program += std::string(v ? ", " : "") + xg_rom_files(model, v)[0].name + " for " + xg_version_name(model, v);
            program += ")";
        }
        yamaha_error(device, std::string(error.what()) + ".\n\nThe " + device->name + " needs " + program + ", "
                             + files[1].name + " and " + files[2].name + ". Put them in sound/yamaha/"
                             + device->internal_name + " under the 86Box ROM folder, or choose their folder in the MIDI output settings.");
        return nullptr;
    }
}

static void
yamaha_close(void *priv)
{
    delete static_cast<yamaha_t *>(priv);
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
extern const device_t mu50_device   = yamaha_device("Yamaha MU50", "mu50", (uintptr_t) xg_model::mu50);

/* The files of every model and firmware version, for the ROM scan of the settings. */
std::vector<RolandRomSet>
yamaha_rom_sets()
{
    std::vector<RolandRomSet> result;
    for (const auto *device : { &db50xg_device, &db60xg_device, &mu50_device }) {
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
