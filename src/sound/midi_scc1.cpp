/*
 * Roland MIDI outputs using Nuked-SC55 (GPL-2.0-or-later).
 * Only the SCC-1 owns an independent ISA MPU-401.
 */
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#    include <sddl.h>
#    include <share.h>
#else
#    include <fcntl.h>
#    include <sys/file.h>
#    include <unistd.h>
#endif

#include "roland_roms.hpp"
#include "nuked_sc55/backend/diagnostics.h"
#include "nuked_sc55/backend/emu.h"
#include "nuked_sc55/backend/standard_romsets.h"

extern "C" {
#include <86box/86box.h>
#include <86box/device.h>
#include <86box/machine.h>
#include <86box/mem.h>
#include <86box/midi.h>
#include <86box/midi_lcd.h>
#include <86box/nvr.h>
#include <86box/plat.h>
#include <86box/rom.h>
#include <86box/ui.h>
#include <86box/sound.h>
}

struct rom_chip {
    const char *path;
    RomLocation location;
    size_t size;
};

static constexpr rom_chip scc1_roms[] = {
    { "cm300_rom1.bin", RomLocation::ROM1, 0x8000 },
    { "cm300_rom2.bin", RomLocation::ROM2, 0x40000 },
    { "cm300_waverom1.bin", RomLocation::WAVEROM1, 0x100000 },
    { "cm300_waverom2.bin", RomLocation::WAVEROM2, 0x100000 },
    { "cm300_waverom3.bin", RomLocation::WAVEROM3, 0x100000 }
};

static constexpr rom_chip sc55_roms[] = {
    { "roland_r15199778_6435328a97f.ic30", RomLocation::ROM1, 0x8000 },
    { "roland_r15209363.ic23", RomLocation::ROM2, 0x40000 },
    { "roland-gss.a_r15209276.ic28", RomLocation::WAVEROM1, 0x100000 },
    { "roland-gss.b_r15209277.ic27", RomLocation::WAVEROM2, 0x100000 },
    { "roland-gss.c_r15209281.ic26", RomLocation::WAVEROM3, 0x100000 }
};

static constexpr rom_chip sc155mk2_roms[] = {
    { "r15199858_main_mcu.bin", RomLocation::ROM1, 0x8000 },
    { "r00233567_control.bin", RomLocation::ROM2, 0x80000 },
    { "r15199880_secondary_mcu.bin", RomLocation::SMROM, 0x1000 },
    { "r15209359_pcm_1.bin", RomLocation::WAVEROM1, 0x200000 },
    { "r15279813_pcm_2.bin", RomLocation::WAVEROM2, 0x100000 }
};

static constexpr rom_chip jv880_roms[] = {
    { "jv880_rom1.bin", RomLocation::ROM1, 0x8000 },
    { "jv880_rom2_1.0.1.bin", RomLocation::ROM2, 0x40000 },
    { "jv880_waverom1.bin", RomLocation::WAVEROM1, 0x200000 },
    { "jv880_waverom2.bin", RomLocation::WAVEROM2, 0x200000 }
};

struct roland_model {
    Romset family;
    const char *revision;
    std::span<const rom_chip> chips;
    int panel;

    bool accepts(const RomsetDefinition &set) const
    {
        return set.romset == family && (!revision || !strcmp(set.name, revision));
    }
};

static constexpr roland_model models[] = {
    { Romset::CM300, nullptr, scc1_roms, MIDI_LCD_NONE },
    { Romset::MK1, "mk1-v1.21", sc55_roms, MIDI_LCD_SC55_PANEL },
    { Romset::SC155MK2, "sc155mk2-v1.01", sc155mk2_roms, MIDI_LCD_SC155MK2 },
    { Romset::JV880, "jv880-v1.0.1", jv880_roms, MIDI_LCD_JV880_PANEL }
};

struct roland_t : LCD_Backend {
    /* Enable controller writes. Qt draws the LCD from RAM on its own thread. */
    bool Start(const lcd_t &) override { return true; }
    void Stop() override {}
    void Render() override {}

    const device_t *device = &scc1_device;
    const roland_model &model() const { return models[device->local]; }
    std::filesystem::path nvram;
    std::vector<uint8_t> original_nvram;
    int rate = 0;
    int fraction = 0;
    int volume = 100;
    RomsetInfo roms;
    Emulator emu;
    int16_t buffer[(66207 / RENDER_RATE) * 2]{};
    int frames = 0;
    uint64_t samples = 0;
    uint64_t poll_sample = 0;
    uint128_t poll_time = 0;
    uint8_t status = 0;
    uint8_t remaining = 0;
    bool restore_status = false;
    uint8_t host_bytes[uart_buffer_size - 1]{};
    unsigned int host_len = 0;
    bool overflow_logged = false;
    bool failed = false;
};

static roland_t *synth;

static bool
roland_load_roms(roland_t &dev)
{
    const char *folder = device_get_config_string("rom_path");
    const bool custom = folder && *folder;
    std::string prefix = custom ? folder : std::string("roms/sound/roland/") + dev.device->internal_name;
    if (prefix.back() != '/' && prefix.back() != '\\')
        prefix += '/';
    for (const auto &rom : dev.model().chips) {
        const auto path = prefix + rom.path;
        std::unique_ptr<FILE, int (*)(FILE *)> file(
            custom ? plat_fopen(path.c_str(), "rb") : rom_fopen(path.c_str(), (char *) "rb"), fclose);
        if (!file || fseek(file.get(), 0, SEEK_END) || ftell(file.get()) != (long) rom.size)
            return false;
        auto &data = dev.roms.rom_data[(size_t) rom.location];
        data.resize(rom.size);
        rewind(file.get());
        if (fread(data.data(), 1, data.size(), file.get()) != data.size())
            return false;
    }
    return true;
}

static bool
roland_supported_roms(roland_t &dev)
{
    SHA256_Digest hashes[ROMLOCATION_COUNT]{};
    for (const auto &rom : dev.model().chips) {
        const auto index = (size_t) rom.location;
        if (!SHA256_HashBytes(dev.roms.rom_data[index], hashes[index]))
            return false;
    }
    for (const auto &set : GetStandardRomsetDefinitions()) {
        if (!dev.model().accepts(set))
            continue;
        bool matches = true;
        for (const auto &rom : dev.model().chips)
            matches &= hashes[(size_t) rom.location] == set.GetHash(rom.location);
        if (matches)
            return true;
    }
    return false;
}

static void
roland_sample(void *priv, const AudioFrame<int32_t> &sample)
{
    auto *dev = static_cast<roland_t *>(priv);
    ++dev->samples;
    const int offset = dev->frames * 2;
    AudioFrame<int16_t> out;
    // The first-generation DAC adds a fixed bias in 20-bit units.
    if (dev->emu.GetMCU().is_mk1) {
        const int32_t bias = dev->emu.GetPCM().config.orval << 12;
        Normalize({ SaturatingAdd(sample.left, -bias), SaturatingAdd(sample.right, -bias) }, out);
    } else
        Normalize(sample, out);
    dev->buffer[offset] = out.left * dev->volume / 100;
    dev->buffer[offset + 1] = out.right * dev->volume / 100;
    if (++dev->frames == dev->rate / RENDER_RATE) {
        givealbuffer_midi(dev->buffer, dev->frames * 2);
        dev->frames = 0;
    }
}

static unsigned int
roland_uart_space()
{
    const auto &mcu = synth->emu.GetMCU();
    return (uart_buffer_size - 1 + mcu.uart_read_ptr - mcu.uart_write_ptr) % uart_buffer_size;
}

static void
roland_overflow(const char *queue)
{
    if (!synth->overflow_logged) {
        always_log("%s: %s overflow, dropping new MIDI data. Further overflows will be suppressed.\n", synth->device->name, queue);
        synth->overflow_logged = true;
    }
}

static void
roland_error(const device_t *device, const char *reason, bool restart = true)
{
    char title[80], message[512];
    snprintf(title, sizeof(title), "%s", device->name);
    snprintf(message, sizeof(message), "%s%s", reason, restart ?
             "\n\nUse Tools > Sound > MIDI output device > Restart device to try again." : "");
    always_log("%s: %s\n", title, reason);
    ui_msgbox_header(MBX_ERROR, title, message);
}

static void
roland_flush_host()
{
    if (!synth->host_len || synth->remaining || synth->status == 0xf0 || synth->host_len > roland_uart_space())
        return;
    synth->emu.PostMIDI({synth->host_bytes, synth->host_len});
    synth->host_len = 0;
    synth->restore_status = synth->status >= 0x80 && synth->status < 0xf0;
}

/* shortcut: Synchronous stepping costs 6-11% of one i7-12700K core. Revisit if VMs miss real time. */
static void
step_until(roland_t &dev, uint64_t end)
{
    const auto deadline = dev.emu.GetMCU().cycles + 480000;
    while (dev.samples < end) {
        if (dev.emu.GetMCU().cycles >= deadline)
            throw std::runtime_error("PCM output stalled");
        dev.emu.Step();
    }
}

static std::filesystem::path jv880_stage(const std::filesystem::path &path, std::span<const uint8_t> data);

static void
roland_render_until(uint64_t end)
{
    if (synth->failed)
        return;
    try {
        step_until(*synth, end);
        roland_flush_host();
    } catch (const std::exception &error) {
        synth->failed = true;
        const auto &data = synth->emu.GetMCU().nvram;
        if (synth->model().family != Romset::JV880 || std::ranges::equal(data, synth->original_nvram)) {
            roland_error(synth->device, error.what());
            return;
        }

        /* Firmware may have stopped mid-write. Never install this copy automatically. */
        std::string message;
        try {
            auto copy = jv880_stage(synth->nvram, data);
            message = "Check the JV-880 recovery copy in nvr/" + copy.filename().string() +
                      " before restoring it. The failure may have interrupted a patch write.";
        } catch (const std::exception &save_error) {
            message = std::string("Could not preserve unsaved JV-880 edits. ") + save_error.what();
        }
        message += "\n\n";
        message += error.what();
        roland_error(synth->device, message.c_str(), false);
    }
}

static void
roland_poll(void)
{
    if (synth->failed)
        return;
    auto &mcu = synth->emu.GetMCU();
    if (mcu.is_jv880) {
        int delta;
        mcu.button_pressed = midi_lcd_read_encoder(&delta);
        synth->volume = midi_lcd_encoder_volume();
        if (delta)
            MCU_EncoderTrigger(mcu, delta > 0);
    } else if (!mcu.is_cm300) {
        mcu.button_pressed = midi_lcd_read_controls(&synth->volume, mcu.is_sc155 ? mcu.sliders : nullptr);
    }

    /* The SC-155mkII produces 662.07 frames per poll. Keep the remainder. */
    synth->poll_time = timer_get_now_u64();
    synth->fraction += synth->rate;
    synth->poll_sample += synth->fraction / RENDER_RATE;
    synth->fraction %= RENDER_RATE;
    roland_render_until(synth->poll_sample);

    if (!mcu.is_cm300) {
        auto &lcd = synth->emu.GetLCD();
        const int pins = mcu.is_mk1 ? mcu.io_sd : mcu.p0_data;
        const int leds = ((pins & 0x40) ? 0 : 1) | ((pins & 0x20) ? 0 : 2);
        midi_lcd_set_chars(lcd.LCD_D && (mcu.is_jv880 || lcd.enable), lcd.LCD_Data, lcd.LCD_CG,
                           mcu.is_jv880 || !lcd.enable ? 0 : leds, mcu.is_jv880 && lcd.LCD_C ? (int) lcd.LCD_DD_RAM : -1);
    }
}

/* Use the transmitter's emulated deadline, even when several timers fire in one CPU slice. */
static void
roland_sync()
{
    const auto elapsed = (int128_t) (timer_get_now_u64() - synth->poll_time);
    const auto period = TIMER_USEC * (1000000 / RENDER_RATE);
    if (elapsed > 0 && period) {
        const auto ticks = elapsed >= period ? period : (uint64_t) elapsed;
        const auto frames = (synth->fraction + (uint64_t) ((uint128_t) ticks * synth->rate / period)) / RENDER_RATE;
        roland_render_until(synth->poll_sample + frames);
    }
}

static int
roland_write(uint8_t byte)
{
    roland_sync();
    const bool restore = synth->restore_status && byte < 0x80;
    if (synth->failed)
        return 1;
    if (roland_uart_space() < (restore ? 2u : 1u)) {
        roland_overflow("UART");
        return 1;
    }
    if (restore)
        synth->emu.PostMIDI(synth->status);
    synth->emu.PostMIDI(byte);
    if (byte >= 0xf8)
        return 1;

    /* Track message boundaries without buffering guest SysEx or delaying its bytes. */
    synth->restore_status = false;
    if (byte >= 0x80) {
        synth->status = byte;
        const auto length = MIDI_evt_len[byte];
        synth->remaining = length ? length - 1 : 0;
    } else {
        if (!synth->remaining && synth->status >= 0x80 && synth->status < 0xf0)
            synth->remaining = MIDI_evt_len[synth->status] - 1;
        if (synth->remaining)
            --synth->remaining;
    }
    roland_flush_host();
    return 1;
}

static void
roland_send_bytes(uint8_t *data, unsigned int length)
{
    roland_sync();
    if (synth->failed)
        return;
    if (length > sizeof(synth->host_bytes) - synth->host_len) {
        roland_overflow("host command queue");
        return;
    }
    memcpy(synth->host_bytes + synth->host_len, data, length);
    synth->host_len += length;
    roland_flush_host();
}

static void
roland_msg(uint8_t *msg)
{
    if (msg[0] >= 0xf8)
        roland_write(msg[0]);
    else
        roland_send_bytes(msg, MIDI_evt_len[msg[0]]);
}

static std::vector<uint8_t>
jv880_read(const std::filesystem::path &path)
{
    const auto status = std::filesystem::symlink_status(path);
    if (!std::filesystem::exists(status))
        return {};
    if (!std::filesystem::is_regular_file(status))
        throw std::runtime_error("Expected a regular file for the VM's jv880.nvr.");

    std::vector<uint8_t> bytes(NVRAM_SIZE);
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), bytes.size()) || file.peek() != EOF || file.bad())
        throw std::runtime_error("Cannot read the VM's 32 KiB jv880.nvr. Check the file or restore a backup.");
    return bytes;
}

#ifndef _WIN32
static bool
jv880_write_and_close(int fd, std::span<const uint8_t> data)
{
    while (!data.empty()) {
        const auto n = write(fd, data.data(), data.size());
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        data = data.subspan(n);
    }
    const bool ok = data.empty() && fsync(fd) == 0;
    return close(fd) == 0 && ok;
}

static void
jv880_create(const std::filesystem::path &path, std::span<const uint8_t> data)
{
    // No atomic install on this volume. Never replace a competing first save.
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0)
        throw std::system_error(errno, std::generic_category(), "Cannot create jv880.nvr");
    if (!jv880_write_and_close(fd, data)) {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        throw std::runtime_error("Could not write jv880.nvr.");
    }
}
#endif

/* Request owner-only access where supported. Keep this copy if installation fails. */
static std::filesystem::path
jv880_stage(const std::filesystem::path &path, std::span<const uint8_t> data)
{
    auto tmp = path;
    tmp += ".recovery-";
#ifdef _WIN32
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;OW)", SDDL_REVISION_1, &sd, nullptr))
        throw std::runtime_error("Cannot protect the JV-880 save file.");
    SECURITY_ATTRIBUTES attrs = { sizeof(attrs), sd, FALSE };
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    tmp += std::to_string(GetCurrentProcessId()) + "-" + std::to_string(stamp);
    HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, &attrs,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    LocalFree(sd);
    if (file == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Cannot create a JV-880 save file. Check VM directory permissions.");
    DWORD written = 0;
    bool ok = WriteFile(file, data.data(), (DWORD) data.size(), &written, nullptr) &&
              written == data.size() && FlushFileBuffers(file);
    ok = CloseHandle(file) && ok;
#else
    std::string pattern = tmp.string() + "XXXXXX";
    const int fd = mkstemp(pattern.data());
    if (fd < 0)
        throw std::runtime_error("Cannot create a JV-880 save file. Check VM directory permissions.");
    tmp = pattern;
    const bool ok = jv880_write_and_close(fd, data);
#endif
    if (!ok) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        throw std::runtime_error("Could not write JV-880 memory. Check disk space and VM directory permissions.");
    }
    return tmp;
}

static void
jv880_boot(roland_t &dev)
{
    char name[] = "jv880.nvr";
    dev.nvram = reinterpret_cast<const char8_t *>(nvr_path(name));
    auto &mcu = dev.emu.GetMCU();
    dev.original_nvram = jv880_read(dev.nvram);
    const bool fresh = dev.original_nvram.empty();
    std::copy(dev.original_nvram.begin(), dev.original_nvram.end(), mcu.nvram);

    auto legacy = dev.nvram;
    legacy += ".tmp";
    if (std::filesystem::exists(std::filesystem::symlink_status(legacy))) {
        char title[] = "Roland JV-880";
        char message[] = "An earlier save left jv880.nvr.tmp in the VM's nvr folder. "
                         "It may contain unsaved edits. Back it up before attempting recovery. "
                         "This session will leave it untouched.";
        ui_msgbox_header(MBX_WARNING, title, message);
    }

    /* Run the firmware before accepting guest MIDI. Discard the startup audio. */
    dev.emu.SetSampleCallback([](void *priv, const AudioFrame<int32_t> &) {
        ++static_cast<roland_t *>(priv)->samples;
    }, &dev);
    const auto *display = dev.emu.GetLCD().LCD_Data;
    auto advance = [&](int polls) {
        while (polls--) {
            step_until(dev, dev.samples + dev.rate / RENDER_RATE);
            if (!fresh && !memcmp(display, "Internal RAM read error", 23))
                throw std::runtime_error("The JV-880 rejected jv880.nvr. Restore a backup before restarting.");
        }
    };
    /* shortcut: Boot blocks for about 0.6 s. Shorten only after timing the transient RAM error. */
    advance(650);
    if (fresh) {
        /* Only a new, blank NVRAM needs Utility > Factory preset. */
        auto press = [&](int bit) {
            mcu.button_pressed = 1u << bit;
            advance(6);
            mcu.button_pressed = 0;
            advance(18);
        };
        press(MCU_BUTTON_UTILITY);
        for (int i = 0; i < 9; ++i) {
            MCU_EncoderTrigger(mcu, 1);
            advance(6);
        }
        if (memcmp(display, "Util:Factory preset", 19))
            throw std::runtime_error("JV-880 factory preset menu unavailable.");
        press(MCU_BUTTON_ENTER);
        if (memcmp(display + 42, "Are you sure?", 13))
            throw std::runtime_error("JV-880 factory preset confirmation unavailable.");
        press(MCU_BUTTON_ENTER);
        advance(130);
        if (memcmp(display + 40, "I-01:Syn Lead", 13))
            throw std::runtime_error("JV-880 factory preset initialization failed.");
    }
    dev.samples = 0;
}

static void
jv880_save(roland_t &dev)
{
    const auto &data = dev.emu.GetMCU().nvram;
    if (std::ranges::equal(data, dev.original_nvram))
        return;

    const auto tmp = jv880_stage(dev.nvram, data);
    try {
        /* Lock a stable file across compare and replace. The OS releases it even after a crash. */
        auto lock_path = dev.nvram;
        lock_path += ".lock";
#ifdef _WIN32
        std::unique_ptr<FILE, int (*)(FILE *)> lock(_wfsopen(lock_path.c_str(), L"ab", _SH_DENYRW), fclose);
        if (!lock)
#else
        const int fd = open(lock_path.c_str(), O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
        std::unique_ptr<FILE, int (*)(FILE *)> lock(fd < 0 ? nullptr : fdopen(fd, "w"), fclose);
        if (fd >= 0 && !lock)
            close(fd);
        if (!lock || flock(fd, LOCK_EX | LOCK_NB) != 0)
#endif
            throw std::runtime_error("Cannot lock jv880.nvr for saving.");
        if (jv880_read(dev.nvram) != dev.original_nvram)
            throw std::runtime_error("jv880.nvr changed while this VM was running.");

#ifdef _WIN32
        if (dev.original_nvram.empty() ? !MoveFileW(tmp.c_str(), dev.nvram.c_str())
                                       : !ReplaceFileW(dev.nvram.c_str(), tmp.c_str(), nullptr, 0, nullptr, nullptr))
            throw std::runtime_error("Cannot install the new jv880.nvr.");
#else
        if (dev.original_nvram.empty()) {
            const auto installed = [](int result) {
                if (result == 0)
                    return true;
                // FAT and some network mounts report EPERM for unsupported operations.
                if (errno == EOPNOTSUPP || errno == ENOTSUP || errno == ENOSYS || errno == EINVAL || errno == EPERM)
                    return false;
                throw std::system_error(errno, std::generic_category(), "Cannot install jv880.nvr");
            };
#    if defined(__linux__) && defined(RENAME_NOREPLACE)
            if (installed(renameat2(AT_FDCWD, tmp.c_str(), AT_FDCWD, dev.nvram.c_str(), RENAME_NOREPLACE)))
                return;
#    elif defined(__APPLE__) && defined(RENAME_EXCL)
            if (installed(renamex_np(tmp.c_str(), dev.nvram.c_str(), RENAME_EXCL)))
                return;
#    endif
            if (!installed(link(tmp.c_str(), dev.nvram.c_str())))
                jv880_create(dev.nvram, data);
            std::filesystem::remove(tmp);
        } else {
            const auto status = std::filesystem::symlink_status(dev.nvram);
            if (!std::filesystem::is_regular_file(status))
                throw std::runtime_error("The JV-880 save file was moved.");
            const auto mode = status.permissions() & std::filesystem::perms::all;
            if ((std::filesystem::status(tmp).permissions() & std::filesystem::perms::all) != mode)
                std::filesystem::permissions(tmp, mode);
            std::filesystem::rename(tmp, dev.nvram);
        }
#endif
    } catch (const std::exception &error) {
        throw std::runtime_error("Your JV-880 edits are in nvr/" + tmp.filename().string() + ". " + error.what());
    }
}

static void *
roland_start(std::unique_ptr<roland_t> dev)
{
    Diag_SetCallback([](Diag_Category category, std::string_view message) {
        if (category != Diag_Category::Debug)
            always_log("Nuked-SC55 [%s] %.*s", ToCString(category), (int) message.size(), message.data());
    });

    /* LoadRomset unscrambles the physical PCM ROM address/data wiring. */
    if (!LoadRomset(dev->roms, nullptr) || !dev->emu.Init({ .lcd_backend = dev->model().panel ? dev.get() : nullptr }) ||
        !dev->emu.LoadRoms(dev->model().family, dev->roms))
        throw std::runtime_error("Could not initialize the synthesizer ROMs.");
    /* LoadRom copies the bytes. Replace the vectors to free their capacity too. */
    dev->roms = RomsetInfo();
    dev->emu.Reset();
    dev->rate = PCM_GetOutputFrequency(dev->emu.GetPCM());
    if (dev->model().family == Romset::JV880)
        jv880_boot(*dev);
    dev->emu.SetSampleCallback(roland_sample, dev.get());

    auto *midi = static_cast<midi_device_t *>(calloc(1, sizeof(midi_device_t)));
    if (!midi)
        throw std::bad_alloc();
    dev->poll_time = timer_get_now_u64();
    al_set_midi(dev->rate, dev->rate / RENDER_RATE * 2);
    if (dev->model().panel)
        midi_lcd_set_type(dev->model().panel);
    midi->play_msg = roland_msg;
    midi->play_sysex = roland_send_bytes;
    midi->write = roland_write;
    midi->poll = roland_poll;
    synth = dev.release();
    midi_out_init(midi);
    return synth;
}

static void *
roland_init(const device_t *device)
{
    if ((device->flags & DEVICE_ISA) && !machine_has_bus(machine, MACHINE_BUS_ISA))
        return nullptr;

    try {
        auto dev = std::make_unique<roland_t>();
        dev->device = device;
        if (!roland_load_roms(*dev) || !roland_supported_roms(*dev)) {
            roland_error(device, device == &scc1_device ?
                         "Missing or unsupported SCC-1 ROM set. Select the folder containing all five "
                         "cm300_*.bin files in MIDI output settings." :
                         "Missing or unsupported ROM set. Select the complete matching ROM folder "
                         "in MIDI output settings.");
            return nullptr;
        }
        return roland_start(std::move(dev));
    } catch (const std::exception &error) {
        roland_error(device, error.what());
        return nullptr;
    }
}

static void
roland_close(void *priv)
{
    std::unique_ptr<roland_t> dev(static_cast<roland_t *>(priv));
    synth = nullptr;
    if (dev->model().panel)
        midi_lcd_set_type(MIDI_LCD_NONE);
    if (!dev->failed && dev->model().family == Romset::JV880) {
        try {
            jv880_save(*dev);
        } catch (const std::exception &error) {
            roland_error(dev->device, error.what(), false);
        }
    }
}

static const device_config_t roland_config[] = {
    { .name = "rom_path", .description = "ROM folder", .type = CONFIG_DIRNAME, .default_string = "" },
    { .name = "", .description = "", .type = CONFIG_END }
};

static constexpr device_t
roland_device(const char *name, const char *id, uintptr_t model, uint32_t flags = 0)
{
    return { .name = name, .internal_name = id, .flags = flags, .local = model,
             .init = roland_init, .close = roland_close, .config = roland_config };
}

extern const device_t scc1_device     = roland_device("Roland SCC-1", "scc1", 0, DEVICE_ISA);
extern const device_t sc55_device     = roland_device("Roland SC-55 v1.21", "sc55", 1);
extern const device_t sc155mk2_device = roland_device("Roland SC-155mkII v1.01", "sc155mk2", 2);
extern const device_t jv880_device    = roland_device("Roland JV-880 v1.0.1", "jv880", 3);

std::vector<RolandRomSet>
roland_rom_sets()
{
    std::vector<RolandRomSet> result;
    for (const auto *device : { &scc1_device, &sc55_device, &sc155mk2_device, &jv880_device }) {
        const auto &model = models[device->local];
        for (const auto &set : GetStandardRomsetDefinitions()) {
            if (!model.accepts(set))
                continue;
            RolandRomSet entry{ device->internal_name, set.name, {} };
            for (const auto &chip : model.chips)
                entry.chips.push_back({ chip.path, chip.size, set.GetHash(chip.location) });
            result.push_back(std::move(entry));
        }
    }
    return result;
}
