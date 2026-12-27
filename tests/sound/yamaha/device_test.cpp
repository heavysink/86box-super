// The 86Box device for the Yamaha DB50XG, DB60XG, MU50 and MU90 (src/sound/midi_yamaha.cpp):
// when it renders, how it keeps the guest's MIDI stream and 86Box's own
// commands apart, what it does when ROMs, queue space or the core fail, and
// the MU90's render thread.
//
// Built twice. yamaha_device_tests puts a stand-in in place of the synthesizer
// core, which records what the device does; it needs no ROMs.
// yamaha_device_rom_tests (REAL_CORE) runs the device on the real core: set
// YAMAHA_ROM_DIR to the folder that holds db50xg/ and db60xg/.
#include <gtest/gtest.h>

#include <chrono>
#include <cstdarg>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../../../src/sound/midi_yamaha.cpp"

namespace {
// What rom_fopen finds below roms/sound/yamaha/.
#ifdef REAL_CORE
std::map<std::string, std::filesystem::path> rom_files;
#else
std::map<std::string, std::vector<uint8_t>> rom_files;
#endif
std::string rom_folder;                                // the device's "ROM folder" setting
std::string rom_revision;                              // and its "Firmware" setting
int output_rate, output_samples, audio_buffers;
std::vector<int16_t> audio; // every block given to the mixer
int error_count, overflow_count, too_slow_count;
std::string last_error;
bool output_fails; // al_set_midi() throws
std::thread::id emulation_thread; // the test's own: the only one that may use the mixer and the sound output
}

// What the device and midi.c need from the rest of 86Box.
extern "C" {
const device_t device_none      = { .name = "None", .internal_name = "none" };
const device_t opl4_midi_device = { .name = "OPL4", .internal_name = "opl4" };
int            device_available(const device_t *) { return 1; }
void           device_close(const device_t *) { abort(); }
const char    *device_get_internal_name(const device_t *dev) { return dev->internal_name; }
void          *device_add(const device_t *) { return nullptr; }
const char    *device_get_config_string(const char *name) { return !strcmp(name, "rom_path") ? rom_folder.c_str() : !strcmp(name, "rom_revision") ? rom_revision.c_str() : ""; }
void           sound_output_init(void) { abort(); }
void           sound_output_close(void) { abort(); }
uint32_t       plat_get_ticks(void) { return 0; }
void           plat_set_thread_name(void *, const char *) { }
void           plat_delay_ms(uint32_t) { abort(); }
void           (pclog)(const char *, ...) { }
void           fatal(const char *, ...) { abort(); }

int ui_msgbox_header(int flags, char *, char *message)
{
    EXPECT_TRUE(flags & MBX_ERROR);
    ++error_count;
    last_error = message;
    return 0;
}

void always_log(const char *format, ...)
{
    if (strstr(format, "overflow"))
        ++overflow_count;
    if (strstr(format, "too slow"))
        ++too_slow_count;
}

FILE *plat_fopen(const char *path, const char *mode) { return fopen(path, mode); }
FILE *rom_fopen(const char *path, char *)
{
    // Like the real one, it looks below the ROM search paths only.
    constexpr char prefix[] = "roms/sound/yamaha/";
    if (strncmp(path, prefix, sizeof(prefix) - 1))
        return nullptr;
    auto it = rom_files.find(path + sizeof(prefix) - 1);
    if (it == rom_files.end())
        return nullptr;
#ifdef REAL_CORE
    return fopen(it->second.string().c_str(), "rb");
#else
    return fmemopen(it->second.data(), it->second.size(), "rb");
#endif
}

void al_set_midi(int rate, int samples)
{
    if (output_fails)
        throw std::runtime_error("no sound output");
    output_rate    = rate;
    output_samples = samples;
}
void sound_give(const void *buffer, uint8_t src, int size)
{
    EXPECT_EQ(src, I_MIDI);
    EXPECT_EQ(size, output_samples);
    EXPECT_EQ(std::this_thread::get_id(), emulation_thread) << "a render thread gave sound to the output";
    ++audio_buffers;
    const auto *samples = static_cast<const int16_t *>(buffer);
    audio.insert(audio.end(), samples, samples + size);
}
void (*filter_midi)(int channel, double *buffer, void *priv);
void *filter_midi_p;

// One TSC tick is a microsecond.
uint64_t  TIMER_USEC = 1ULL << 32, tsc;
int       timer_cb_active;
uint128_t timer_cb_ts;
void      timer_on_auto(pc_timer_t *, double) { abort(); }
void      timer_stop(pc_timer_t *timer) { timer_disable(timer); }
void      timer_enable(pc_timer_t *timer) { timer->flags |= TIMER_ENABLED; }
void      timer_disable(pc_timer_t *timer) { timer->flags &= ~TIMER_ENABLED; }
void      timer_add(pc_timer_t *timer, void (*callback)(void *), void *priv, int)
{
    timer->callback = callback;
    timer->priv     = priv;
}
}

namespace {

class DeviceTest : public testing::Test {
protected:
    void SetUp() override
    {
        tsc = timer_cb_ts = 0;
        timer_cb_active   = 0;
        next_poll         = 10000;
        rom_folder.clear();
        rom_revision.clear();
        rom_files.clear();
        output_rate = output_samples = audio_buffers = 0;
        audio.clear();
        error_count = overflow_count = too_slow_count = 0;
        last_error.clear();
        output_fails = false;
        paced = true;
        filter_midi   = nullptr;
        filter_midi_p = nullptr;
        emulation_thread = std::this_thread::get_id();
    }
    void TearDown() override { Stop(); }

    bool Start(const device_t &device = db50xg_device)
    {
        started = &device;
        priv    = device.init(&device);
        return priv != nullptr;
    }
    void Stop()
    {
        if (priv)
            started->close(priv);
        priv = nullptr;
        midi_out_close();
    }

    // A model with a render thread: wait until that thread has dealt with every block the guest has
    // finished. After this the test may look at what the thread wrote.
    void Settle()
    {
        if (!synth || !synth->worker.joinable())
            return;
        const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (synth->done.load() < synth->block && !synth->worker_failed.load() && std::chrono::steady_clock::now() < give_up)
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        ASSERT_TRUE(synth->done.load() == synth->block || synth->worker_failed.load()) << "the render thread did not finish";
    }

    // Time passes as in 86Box: a poll every 10 ms. With `paced`, a render thread keeps up with the
    // guest, as on a host that is fast enough.
    void Advance(uint64_t microseconds)
    {
        const uint64_t end = tsc + microseconds;
        for (; next_poll <= end; next_poll += 10000) {
            tsc = next_poll;
            midi_poll();
            if (paced)
                Settle();
        }
        tsc = end;
    }
    // The guest's bytes, as its MIDI port hands them over: one every 320 us.
    void Guest(std::initializer_list<uint8_t> bytes)
    {
        for (uint8_t byte : bytes) {
            Advance(320);
            midi_raw_out_byte(byte);
        }
    }
    int Peak(double from_seconds, double to_seconds) const
    {
        int peak = 0;
        for (size_t i = size_t(from_seconds * 44100) * 2; i < size_t(to_seconds * 44100) * 2 && i < audio.size(); i++)
            peak = std::max(peak, std::abs(int(audio[i])));
        return peak;
    }
    double Now() const { return tsc / 1e6; }

    void           *priv    = nullptr;
    const device_t *started = nullptr;
    uint64_t        next_poll = 10000;
    bool            paced     = true;
};

} // namespace

#ifndef REAL_CORE

// ======================================================================
//  on a stand-in for the core
// ======================================================================

namespace {

// It keeps what the device sends and how many frames had been rendered when
// each byte came, and numbers the frames it renders.
struct stand_in {
    bool                 start_fails = false;
    int                  created = 0;
    xg_model             model {};
    std::vector<uint8_t> bytes;
    std::vector<size_t>  byte_frames;
    size_t               frames = 0;
    size_t               space  = 1 << 20; // how many more bytes midi_in() takes
    int                  program = -1;     // the first byte of the program ROM it was given
    int                  version = -1;     // and the firmware version it was told that is
    std::string          error;                          // what error() says
};
stand_in fake;
// For the render thread's tests: the stand-in waits in its start-up or in render() while these are set.
std::atomic<bool> hold_start { false }, hold_render { false }, waiting { false };
void WaitWhile(const std::atomic<bool> &held)
{
    while (held.load()) {
        waiting = true;
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    waiting = false;
}

// The stand-in does not check content: these hashes only tell the files apart.
constexpr char program50[] = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
constexpr char program60[] = "e0e1e2e3e4e5e6e7e8e9eaebecedeeeff0f1f2f3f4f5f6f7f8f9fafbfcfdfeff";
constexpr char wave1[]     = "1111111111111111111111111111111111111111111111111111111111111111";
constexpr char wave2[]     = "2222222222222222222222222222222222222222222222222222222222222222";
constexpr xg_rom_file db50xg_files[3] = { { "xr253a0.ic7", 8, program50 }, { "xq730b0.ic9", 16, wave1 }, { "xq731b0.ic10", 16, wave2 } };
constexpr xg_rom_file db60xg_files[3] = { { "xr560b0.ic7", 8, program60 }, { "xq730b0.ic9", 16, wave1 }, { "xq731b0.ic10", 16, wave2 } };
// Three firmware versions of the MU50, newest first.
constexpr const char *mu50_versions[] = { "v1.06", "v1.05", "v1.04" };
constexpr xg_rom_file mu90_files[4] = { { "xs519d0.ic9", 8, program50 }, { "xs518a0.ic22", 16, wave1 }, { "xs743a0.ic23", 16, wave2 }, { "sin-table.bin", 4, wave1 } };
// Two firmware versions of the MU100, newest first. The MU100R takes the same files.
constexpr const char *mu100_versions[] = { "v1.11", "v1.06" };
#define MU100_REST { "xs518b0.ic34", 16, wave1 }, { "xs743b0.ic35", 16, wave2 }, { "xt445a0-828.ic36", 16, wave1 }, { "xt461a0-829.ic37", 16, wave2 }, \
                   { "xt462a0.ic39", 16, wave1 }, { "xt463a0.ic38", 16, wave2 }, { "sin-table.bin", 4, wave1 }
constexpr xg_rom_file mu100_files[2][8] = { { { "xu50720.ic11", 8, program60 }, MU100_REST }, { { "xt714h0.ic11", 8, program50 }, MU100_REST } };
constexpr xg_rom_file mu50_files[3][3] = {
    { { "Yamaha MU50 (1.06) [27C4096].bin", 8, program60 }, { "xq057c0.ic18", 16, wave1 }, { "xq058c0.ic19", 16, wave2 } },
    { { "xr174c0.ic7", 8, program50 }, { "xq057c0.ic18", 16, wave1 }, { "xq058c0.ic19", 16, wave2 } },
    { { "yamaha_mu50.bin", 8, wave1 }, { "xq057c0.ic18", 16, wave1 }, { "xq058c0.ic19", 16, wave2 } },
};

} // namespace

struct xg_synth::impl { };

bool        is_mu100(xg_model model) { return model == xg_model::mu100 || model == xg_model::mu100r; }
int         xg_versions(xg_model model) { return model == xg_model::mu50 ? 3 : is_mu100(model) ? 2 : 1; }
const char *xg_version_name(xg_model model, int version) { return model == xg_model::mu50 ? mu50_versions[version] : is_mu100(model) ? mu100_versions[version] : ""; }

std::span<const xg_rom_file>
xg_rom_files(xg_model model, int version)
{
    if (model == xg_model::mu50)
        return mu50_files[version];
    if (model == xg_model::mu90)
        return mu90_files;
    if (is_mu100(model))
        return mu100_files[version];
    return model == xg_model::db60xg ? db60xg_files : db50xg_files;
}

void
xg_check_roms(xg_model model, const std::vector<std::vector<std::uint8_t>> &roms, int version)
{
    const auto files = xg_rom_files(model, version);
    for (size_t i = 0; i < files.size(); i++)
        if (roms.at(i).size() != files[i].size)
            throw xg_rom_error(std::string(files[i].name) + " is not the expected ROM file");
}

xg_synth::xg_synth(xg_model model, const std::vector<std::vector<std::uint8_t>> &roms, int version)
{
    xg_check_roms(model, roms, version);
    if (fake.start_fails)
        throw std::runtime_error("firmware startup failed");
    WaitWhile(hold_start);
    fake         = {};
    fake.model   = model;
    fake.program = roms[0][0];
    fake.version = version;
    ++fake.created;
}
xg_synth::~xg_synth() = default;

bool xg_synth::panel(uint64_t, uint8_t *ddram, uint8_t *cgram, int &leds, int *)
{
	std::fill_n(ddram, 80, ' ');
	std::fill_n(cgram, 64, 0);
	leds = 0;
	return true;
}

std::size_t
xg_synth::midi_space() const
{
    return fake.error.empty() ? fake.space : 0;
}

bool
xg_synth::midi_in(std::uint8_t byte)
{
    if (!midi_space())
        return false;
    --fake.space;
    fake.bytes.push_back(byte);
    fake.byte_frames.push_back(fake.frames);
    return true;
}

void
xg_synth::render(std::int16_t *stereo, std::size_t frames)
{
    WaitWhile(hold_render);
    for (size_t i = 0; i < frames; i++, fake.frames++)
        stereo[2 * i] = stereo[2 * i + 1] = fake.error.empty() ? int16_t(fake.frames % 30000) : 0;
}

const char *
xg_synth::error() const
{
    return fake.error.c_str();
}

namespace {

class Device : public DeviceTest {
protected:
    void SetUp() override
    {
        DeviceTest::SetUp();
        fake = {};
        hold_start = hold_render = false;
        for (const auto *device : { &db50xg_device, &db60xg_device, &mu90_device, &mu100_device })
            for (int version = 0; version < xg_versions(static_cast<xg_model>(device->local)); version++)
                for (const auto &file : xg_rom_files(static_cast<xg_model>(device->local), version))
                    rom_files[std::string(device->internal_name) + "/" + file.name].assign(file.size, 0);
    }
    // 86Box's own commands arrive all at once, outside the guest's stream.
    static std::vector<uint8_t> AllNotesOff()
    {
        std::vector<uint8_t> bytes;
        for (uint8_t channel = 0; channel < 16; channel++)
            for (uint8_t controller : { 0x40, 0x78, 0x79, 0x7b })
                bytes.insert(bytes.end(), { uint8_t(0xb0 | channel), controller, 0x00 });
        return bytes;
    }
    // What the device sends by itself once a message of the guest's found no room: All Sound Off
    // on every channel and, but for the channels of `down`, the hold pedal's release after it,
    // under running status.
    static std::vector<uint8_t> Silence(unsigned down = 0)
    {
        std::vector<uint8_t> bytes;
        for (uint8_t channel = 0; channel < 16; channel++) {
            bytes.insert(bytes.end(), { uint8_t(0xb0 | channel), 0x78, 0x00 });
            if (!(down & (1u << channel)))
                bytes.insert(bytes.end(), { 0x40, 0x00 });
        }
        return bytes;
    }
    // Waits until the render thread is held inside the stand-in, for a minute at most.
    static void WaitUntilHeld()
    {
        const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (!waiting.load() && std::chrono::steady_clock::now() < give_up)
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        ASSERT_TRUE(waiting.load()) << "the render thread never got there";
    }
    static std::vector<uint8_t> Joined(std::initializer_list<std::vector<uint8_t>> parts)
    {
        std::vector<uint8_t> all;
        for (const auto &part : parts)
            all.insert(all.end(), part.begin(), part.end());
        return all;
    }
    const std::vector<uint8_t> xg_on = { 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7 };

    void TearDown() override
    {
        hold_start = hold_render = false; // or the render thread would never end
        DeviceTest::TearDown();
    }
};

// The settings look for a board's files by content, so each file's name, size
// and hash must reach them as the core has them.
TEST_F(Device, ListsBothBoardsFilesForTheRomScan)
{
    auto sets = yamaha_rom_sets();
    ASSERT_EQ(sets.size(), 17u);
    EXPECT_STREQ(sets[12].device, "fb01");
    EXPECT_STREQ(sets[13].device, "tg100");
    EXPECT_STREQ(sets[14].device, "mu90b");
    EXPECT_STREQ(sets[15].device, "mu100b");
    EXPECT_STREQ(sets[16].device, "mu15");

    EXPECT_STREQ(sets[10].device, "mu5");
    EXPECT_STREQ(sets[11].device, "mu10");
    // The MU100 and the MU100R: the same eight files for each firmware version.
    for (int i = 6; i < 10; i++) {
        EXPECT_STREQ(sets[i].device, i < 8 ? "mu100" : "mu100r");
        EXPECT_STREQ(sets[i].name, mu100_versions[i % 2]);
        ASSERT_EQ(sets[i].chips.size(), 8u);
        EXPECT_STREQ(sets[i].chips[0].filename, mu100_files[i % 2][0].name);
        EXPECT_STREQ(sets[i].chips[7].filename, "sin-table.bin");
    }
    // The MU90 has a fourth file.
    EXPECT_STREQ(sets[5].device, "mu90");
    EXPECT_STREQ(sets[5].name, "");
    ASSERT_EQ(sets[5].chips.size(), 4u);
    EXPECT_STREQ(sets[5].chips[3].filename, "sin-table.bin");
    EXPECT_EQ(sets[5].chips[3].size, 4u);
    // One set for each firmware version of the MU50, named by the version.
    for (int version = 0; version < 3; version++) {
        const auto &set = sets[2 + version];
        EXPECT_STREQ(set.device, "mu50");
        EXPECT_STREQ(set.name, mu50_versions[version]);
        ASSERT_EQ(set.chips.size(), 3u);
        EXPECT_STREQ(set.chips[0].filename, mu50_files[version][0].name);
        EXPECT_STREQ(set.chips[2].filename, "xq058c0.ic19");
    }
    sets.resize(2);
    EXPECT_STREQ(sets[0].device, "db50xg");
    EXPECT_STREQ(sets[1].device, "db60xg");
    for (const auto &set : sets) {
        EXPECT_STREQ(set.name, "");
        ASSERT_EQ(set.chips.size(), 3u);
        EXPECT_STREQ(set.chips[1].filename, "xq730b0.ic9");
        EXPECT_STREQ(set.chips[2].filename, "xq731b0.ic10");
        EXPECT_EQ(set.chips[2].size, 16u);
        EXPECT_EQ(set.chips[1].sha256[31], 0x11);
        EXPECT_EQ(set.chips[2].sha256[0], 0x22);
    }
    EXPECT_STREQ(sets[0].chips[0].filename, "xr253a0.ic7");
    EXPECT_STREQ(sets[1].chips[0].filename, "xr560b0.ic7");
    EXPECT_EQ(sets[1].chips[0].size, 8u);
    for (size_t i = 0; i < 32; i++) {
        EXPECT_EQ(sets[0].chips[0].sha256[i], i);
        EXPECT_EQ(sets[1].chips[0].sha256[i], 0xe0 + i);
    }
}

TEST_F(Device, StartsEachBoardAtItsRateAndGivesWholeBlocks)
{
    for (const auto *device : { &db50xg_device, &db60xg_device }) {
        ASSERT_TRUE(Start(*device));
        EXPECT_EQ(fake.created, 1);
        EXPECT_EQ(int(fake.model), int(device->local));
        EXPECT_EQ(output_rate, 44100);
        EXPECT_EQ(output_samples, 882);
        EXPECT_NE(midi_out, nullptr);
        Stop();
    }
    EXPECT_EQ(error_count, 0);
}

// A byte is handed over at some moment inside a 10 ms block. The synthesizer
// must have been run up to that moment first, and the block must still come
// out whole and in order.
TEST_F(Device, RunsTheSynthesizerUpToEachBytesTime)
{
    ASSERT_TRUE(Start());
    tsc = 2500;
    midi_raw_out_byte(0x90);
    tsc = 9999;
    midi_raw_out_byte(0x3c);
    tsc = 10000; // the poll's own time, before the poll has run
    midi_raw_out_byte(0x64);
    tsc = 35000; // two polls late: never more than the one block
    midi_raw_out_byte(0xfe);
    EXPECT_EQ(fake.byte_frames, (std::vector<size_t> { 110, 440, 441, 441 }));
    EXPECT_EQ(audio_buffers, 0);

    midi_poll();
    EXPECT_EQ(audio_buffers, 1);
    EXPECT_EQ(fake.frames, 441u);
    tsc += 5000;
    midi_raw_out_byte(0xfe);
    EXPECT_EQ(fake.byte_frames.back(), 441u + 220u);
    tsc = 100; // a VM reset winds the clock back
    midi_raw_out_byte(0xfe);
    EXPECT_EQ(fake.byte_frames.back(), 441u + 220u);
    EXPECT_EQ(fake.bytes.size(), 6u);

    tsc = 10000;
    for (int i = 0; i < 9; i++, tsc += 10000)
        midi_poll();
    ASSERT_EQ(audio.size(), 10u * 882);
    for (size_t frame = 0; frame < 4410; frame++)
        ASSERT_EQ(audio[2 * frame], int16_t(frame)) << "frame " << frame;
}

TEST_F(Device, GuestBytesGoStraightInOnceEach)
{
    ASSERT_TRUE(Start());
    const std::vector<uint8_t> sent = { 0x90, 0x3c, 0x64, 0x3e, 0x64, 0xf0, 0x43, 0x10, 0xf7, 0xc0, 0x05, 0xf8 };
    for (uint8_t byte : sent)
        midi_raw_out_byte(byte);
    EXPECT_EQ(fake.bytes, sent); // not also as whole messages from 86Box's own parser
}

TEST_F(Device, HostCommandsWaitForTheEndOfTheGuestsMessage)
{
    ASSERT_TRUE(Start());
    Guest({ 0x90, 0x3c });
    midi_out_send_command(MIDI_CMD_ALL_NOTES_OFF);
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x90, 0x3c }));
    Guest({ 0x64 });
    // The guest goes on under running status. The board last saw a controller
    // status from the host, so the guest's own status byte is sent again.
    Guest({ 0x3e, 0x64, 0x40, 0x64 });
    Guest({ 0x80, 0x3c, 0x40 });
    EXPECT_EQ(fake.bytes, Joined({ { 0x90, 0x3c, 0x64 }, AllNotesOff(), { 0x90, 0x3e, 0x64, 0x40, 0x64, 0x80, 0x3c, 0x40 } }));
}

TEST_F(Device, HostCommandsGoAtOnceBetweenMessages)
{
    ASSERT_TRUE(Start());
    Guest({ 0x90, 0x3c, 0x64 });
    midi_out_send_command(MIDI_CMD_XG_ON);
    EXPECT_EQ(fake.bytes, Joined({ { 0x90, 0x3c, 0x64 }, xg_on }));
}

TEST_F(Device, HostCommandsDoNotSplitASysExOrAProgramChange)
{
    ASSERT_TRUE(Start());
    Guest({ 0xf0, 0x43, 0x10, 0x4c });
    midi_out_send_command(MIDI_CMD_XG_ON);
    Guest({ 0x08, 0x00, 0x0b });
    EXPECT_EQ(fake.bytes.size(), 7u);
    Guest({ 0x40, 0xf7 });
    Guest({ 0xc1 });
    midi_out_send_command(MIDI_CMD_GM_ON);
    Guest({ 0x05 });
    EXPECT_EQ(fake.bytes, Joined({ { 0xf0, 0x43, 0x10, 0x4c, 0x08, 0x00, 0x0b, 0x40, 0xf7 }, xg_on, { 0xc1, 0x05 },
                                   { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7 } }));
}

TEST_F(Device, RealTimeBytesPassAtOnceAndDoNotEndAMessage)
{
    ASSERT_TRUE(Start());
    Guest({ 0x90, 0x3c, 0xf8 });
    midi_out_send_command(MIDI_CMD_XG_ON);
    uint8_t start[] = { 0xfa };
    midi_out->m_out_device->play_msg(start); // from 86Box itself, as MIDI Thru sends them
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x90, 0x3c, 0xf8, 0xfa }));
    Guest({ 0x64 });
    EXPECT_EQ(fake.bytes, Joined({ { 0x90, 0x3c, 0xf8, 0xfa, 0x64 }, xg_on }));
}

// A lost message may have been a Note Off, whose note would sound on. So once there is room again
// the board gets All Sound Off on every channel, before the guest's next message.
TEST_F(Device, AFullQueueLosesWholeMessagesAndTheNextOneIsComplete)
{
    ASSERT_TRUE(Start());
    fake.space = 2;
    Guest({ 0x90, 0x3c, 0x64 }); // room for two of its three bytes: the board gets none of it
    EXPECT_TRUE(fake.bytes.empty());
    fake.space = 143;
    Advance(10000);
    EXPECT_TRUE(fake.bytes.empty()) << "the silence goes whole, with room to spare, or not yet";
    fake.space = 200;
    Guest({ 0x3e, 0x64 }); // running status: the board must get the status byte
    EXPECT_EQ(fake.bytes, Joined({ Silence(), { 0x90, 0x3e, 0x64 } }));

    midi_out_send_command(MIDI_CMD_XG_ON); // the guest's status byte has to be sent again after this
    fake.bytes.clear();
    fake.space = 2;
    Guest({ 0x40, 0x64 }); // two bytes from the guest, three for the board: no room
    EXPECT_TRUE(fake.bytes.empty());
    fake.space = 200;
    Guest({ 0x41, 0x64 });
    EXPECT_EQ(fake.bytes, Joined({ Silence(), { 0x90, 0x41, 0x64 } }));

    // A SysEx has no known length. Room for its end mark is kept from its
    // start, so it can lose data but not its end, also when no room appears.
    fake.bytes.clear();
    fake.space = 3;
    Guest({ 0xf0, 0x43, 0x10, 0x4c, 0xf7 }); // room for the start, one data byte and the end
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0xf0, 0x43, 0xf7 }));
    EXPECT_EQ(fake.space, 0u);
    fake.space = 100;
    Guest({ 0x91, 0x40, 0x7f });
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0xf0, 0x43, 0xf7, 0x91, 0x40, 0x7f })) << "lost SysEx data holds no note: no silence";
    fake.bytes.clear();
    fake.space = 1;
    Guest({ 0xf0, 0x43, 0xf7 }); // nor does a SysEx that is lost from its start
    fake.space = 100;
    Guest({ 0x91, 0x41, 0x7f });
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x91, 0x41, 0x7f }));

    fake.bytes.clear();
    fake.space = 0;
    Guest({ 0x92, 0x40, 0x7f, 0x41, 0x7f }); // a message lost from its first byte, and the one after it
    fake.space = 200;
    Guest({ 0x42, 0x7f });
    EXPECT_EQ(fake.bytes, Joined({ Silence(), { 0x92, 0x42, 0x7f } })) << "one silence for the two lost messages";
    EXPECT_EQ(overflow_count, 1) << "reported once";
    EXPECT_EQ(error_count, 0);
}

// All Sound Off leaves the hold pedal as it is, and the lost message may have been what lets the
// pedal go: its release, a controller reset, a reset by SysEx. A pedal left down would hold every
// later note. So the pedal's release follows the silence on every channel but those where the
// guest's last word was a press. A lost press is not made up for: it holds no note.
TEST_F(Device, AfterTheSilenceThePedalIsUpUnlessTheGuestHoldsItDown)
{
    // What a new board gets once there is room again, after it took `kept` and had no room for `lost`.
    const auto after = [&](std::initializer_list<uint8_t> kept, std::initializer_list<uint8_t> lost) {
        Stop();
        EXPECT_TRUE(Start());
        fake.space = 1000;
        Guest(kept);
        fake.space = 0;
        Guest(lost);
        EXPECT_EQ(fake.bytes, std::vector<uint8_t>(kept));
        fake.bytes.clear();
        fake.space = 200;
        Advance(10000);
        return fake.bytes;
    };
    const std::initializer_list<uint8_t> other = { 0xb5, 0x01, 0x10 }; // a lost message that is not about the pedal
    EXPECT_EQ(after({}, other), Silence()) << "no pedal was pressed";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f }, other), Silence(1 << 3)) << "the guest holds it down";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f, 0xbf, 0x40, 0x40 }, other), Silence(1 << 3 | 1 << 15)) << "two channels; 64 is down";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f }, { 0xb3, 0x40, 0x00 }), Silence()) << "its release was lost";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f }, { 0xb3, 0x40, 0x3f }), Silence()) << "63 is up";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f, 0x01, 0x05 }, { 0x40, 0x00 }), Silence()) << "under running status";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f }, { 0xb3, 0x79, 0x00 }), Silence()) << "a controller reset was lost";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f, 0xb4, 0x40, 0x7f }, { 0xb4, 0x79, 0x00 }), Silence(1 << 3)) << "on its own channel only";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f }, { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7, 0xb5, 0x01, 0x10 }), Silence()) << "a reset by SysEx was lost";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f, 0xb3, 0x40, 0x00 }, other), Silence()) << "let go before";
    EXPECT_EQ(after({ 0xb3, 0x40, 0x7f, 0xb3, 0x79, 0x00 }, other), Silence()) << "reset before";
    EXPECT_EQ(after({}, { 0xb3, 0x40, 0x7f }), Silence(1 << 3)) << "a lost press is not made up for, nor undone";
    EXPECT_EQ(after({}, { 0xb3, 0x40, 0x7f, 0xb3, 0x40, 0x00 }), Silence()) << "the last word counts";
    EXPECT_EQ(after({}, { 0xb3, 0x40, 0x00, 0xb3, 0x40, 0x7f }), Silence(1 << 3)) << "the last word counts";

    // 86Box's own commands are resets and All notes off.
    Stop();
    ASSERT_TRUE(Start());
    Guest({ 0xb3, 0x40, 0x7f });
    midi_out_send_command(MIDI_CMD_XG_ON);
    fake.space = 0;
    Guest(other);
    fake.bytes.clear();
    fake.space = 200;
    Advance(10000);
    EXPECT_EQ(fake.bytes, Silence());

    // The guest's running status comes back after all of it.
    Guest({ 0x41, 0x7f });
    EXPECT_EQ(fake.bytes, Joined({ Silence(), { 0xb5, 0x41, 0x7f } }));
    EXPECT_EQ(error_count, 0);
}

// A reset ends every note and lets every pedal go. One that the board did not get whole is made up
// for by the silence, however much of it was lost and with nothing else lost. Other SysEx is not.
TEST_F(Device, AResetThatDoesNotArriveWholeIsMadeUpForByTheSilence)
{
    const struct {
        const char          *name;
        std::vector<uint8_t> bytes;
        bool                 reset;
    } messages[] = {
        { "GM System On", { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7 }, true },
        { "GM System On with trailing data", { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0x00, 0xf7 }, true },
        { "XG System On", { 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7 }, true },
        { "XG All Parameter Reset, device 3", { 0xf0, 0x43, 0x12, 0x4c, 0x00, 0x00, 0x7f, 0x00, 0xf7 }, true },
        { "XG bulk System On", { 0xf0, 0x43, 0x00, 0x4c, 0x00, 0x01, 0x00, 0x00, 0x7e, 0x00, 0x02, 0xf7 }, true },
        { "XG bulk All Parameter Reset", { 0xf0, 0x43, 0x00, 0x4c, 0x00, 0x01, 0x00, 0x00, 0x7f, 0x00, 0x01, 0xf7 }, true },
        { "XG bulk without checksum", { 0xf0, 0x43, 0x00, 0x4c, 0x00, 0x01, 0x00, 0x00, 0x7e, 0x00, 0xf7 }, false },
        { "XG bulk master volume", { 0xf0, 0x43, 0x00, 0x4c, 0x00, 0x01, 0x00, 0x00, 0x04, 0x20, 0x5c, 0xf7 }, false },
        { "Voice Map on the DB50XG", { 0xf0, 0x43, 0x10, 0x49, 0x00, 0x00, 0x12, 0x01, 0xf7 }, false },
        { "Bulk Voice Map on the DB50XG", { 0xf0, 0x43, 0x00, 0x49, 0x00, 0x01, 0x00, 0x00, 0x12, 0x01, 0x6c, 0xf7 }, false },
        { "Leave GS mode", { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x7f, 0x42, 0xf7 }, false },
        { "GS Reset", { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7 }, true },
        { "GS Reset with trailing data", { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0x00, 0xf7 }, true },
        { "GS Reset without checksum", { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0xf7 }, false },
        { "GS System Mode Set on the DB50XG", { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x00, 0x00, 0x7f, 0x00, 0x01, 0xf7 }, false },
        { "GM System Off", { 0xf0, 0x7e, 0x7f, 0x09, 0x02, 0xf7 }, false },
        { "XG master volume", { 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x04, 0x20, 0xf7 }, false },
        { "XG System On with trailing data", { 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf7 }, true },
        { "XG master volume with trailing data", { 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x04, 0x20, 0x00, 0x00, 0x00, 0x00, 0xf7 }, false },
    };
    for (const auto &message : messages)
        for (size_t room = 0; room <= message.bytes.size(); room++) {
            SCOPED_TRACE(std::string(message.name) + ", room for " + std::to_string(room));
            Stop();
            ASSERT_TRUE(Start());
            Guest({ 0xf0, 0x43, 0x10, 0xf7, 0xb3, 0x40, 0x7f });
            fake.bytes.clear();
            fake.space = room;
            for (uint8_t byte : message.bytes) {
                Advance(320);
                midi_raw_out_byte(byte);
            }
            EXPECT_EQ(fake.bytes.size(), room < 2 ? 0 : room) << "the start, what fits, and the end";
            fake.bytes.clear();
            fake.space = 200;
            Advance(10000);
            EXPECT_EQ(fake.bytes, message.reset && room < message.bytes.size() ? Silence() : std::vector<uint8_t>());
        }
}

TEST_F(Device, LostSysExSilencesOnlyTheSwp30ModelsThatWouldReset)
{
    const std::vector<uint8_t> clocks(ring_bytes, 0xf8);
    for (const auto *device : { &mu90_device, &mu100_device, &mu100r_device }) {
        SCOPED_TRACE(device->name);
        const struct {
            std::initializer_list<uint8_t> bytes;
            bool reset;
        } messages[] = {
            { { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x00, 0x00, 0x7f, 0x00, 0x01, 0xf7 }, true },
            { { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x00, 0x00, 0x7f, 0x01, 0x00, 0xf7 }, true },
            { { 0xf0, 0x43, 0x10, 0x49, 0x00, 0x00, 0x12, 0x00, 0xf7 }, device != &mu90_device },
            { { 0xf0, 0x43, 0x10, 0x49, 0x00, 0x00, 0x12, 0x01, 0xf7 }, device != &mu90_device },
            { { 0xf0, 0x43, 0x00, 0x49, 0x00, 0x01, 0x00, 0x00, 0x12, 0x01, 0x6c, 0xf7 }, device != &mu90_device },
            { { 0xf0, 0x43, 0x00, 0x49, 0x00, 0x01, 0x00, 0x00, 0x12, 0x01, 0xf7 }, false },
            { { 0xf0, 0x43, 0x00, 0x4c, 0x00, 0x01, 0x00, 0x00, 0x7e, 0x00, 0x02, 0xf7 }, false },
        };
        for (const auto &message : messages) {
            SCOPED_TRACE(testing::PrintToString(message.bytes));
            ASSERT_TRUE(Start(*device));
            for (auto byte : clocks)
                midi_raw_out_byte(byte);
            ASSERT_EQ(yamaha_space(), 0u);
            Guest(message.bytes);
            Advance(30000);
            EXPECT_TRUE(fake.bytes == (message.reset ? Joined({ clocks, Silence() }) : clocks));
            Stop();
            SetUp();
        }
    }
}

// A guest that goes on at the speed of a MIDI cable takes every byte the board gives back. The
// silence must get in all the same, so nothing new is taken until it has.
TEST_F(Device, ABusyGuestCannotKeepTheSilenceOut)
{
    ASSERT_TRUE(Start());
    fake.space = 0;
    Guest({ 0x80, 0x3c, 0x40 }); // lost
    std::vector<uint8_t> sent;
    for (int i = 0; i < 300; i++)
        for (uint8_t byte : { 0xb0, 0x01, i & 0x7f }) {
            ++fake.space; // the board takes a byte in the time the guest sends one
            Advance(320);
            midi_raw_out_byte(byte);
            sent.push_back(byte);
        }
    const auto silence = Silence();
    ASSERT_GT(fake.bytes.size(), silence.size());
    EXPECT_TRUE(std::equal(silence.begin(), silence.end(), fake.bytes.begin())) << "the silence first";
    const std::vector<uint8_t> rest(fake.bytes.begin() + silence.size(), fake.bytes.end());
    ASSERT_EQ(rest.size() % 3, 0u);
    EXPECT_GE(rest.size(), sent.size() - 3 * 60) << "it got in within 60 of the guest's messages";
    EXPECT_TRUE(std::equal(rest.begin(), rest.end(), sent.end() - rest.size())) << "and from then on the guest lost nothing";
    EXPECT_EQ(overflow_count, 1);
}

// MIDI clock bytes pass between everything else, but they wait for the silence too.
TEST_F(Device, AClockStreamCannotKeepTheSilenceOut)
{
    ASSERT_TRUE(Start());
    fake.space = 0;
    Guest({ 0x80, 0x3c, 0x40 }); // lost
    for (int i = 0; i < 300; i++) {
        ++fake.space;
        Guest({ 0xf8 });
    }
    EXPECT_EQ(fake.bytes, Joined({ Silence(), std::vector<uint8_t>(300 - 143, 0xf8) })) << "the silence as soon as it fits, before the 144th clock byte, then every one";
}

TEST_F(Device, ARealTimeByteDoesNotTakeTheRoomOfTheMessageItFallsIn)
{
    ASSERT_TRUE(Start());
    fake.space = 3;
    Guest({ 0x90, 0xf8, 0x3c, 0x64 }); // room for the note only
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x90, 0x3c, 0x64 }));
    EXPECT_EQ(overflow_count, 1);

    fake.bytes.clear();
    fake.space = 4;
    Guest({ 0x91, 0xf8, 0x3c, 0x64 });
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x91, 0xf8, 0x3c, 0x64 }));
}

// Whatever else is lost, a SysEx that the board has begun also ends for it.
TEST_F(Device, ASysExTheBoardHasBegunAlwaysEnds)
{
    ASSERT_TRUE(Start());
    fake.space = 2;
    Guest({ 0xf0, 0xf8, 0x43, 0xf7 }); // neither a real-time byte nor data may take the end mark's room
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0xf0, 0xf7 }));

    fake.bytes.clear();
    fake.space = 1;
    Guest({ 0xf0, 0x43, 0xf7 }); // no room for a start and an end: the board gets neither
    EXPECT_TRUE(fake.bytes.empty());
    EXPECT_EQ(fake.space, 1u);

    fake.space = 2;
    Guest({ 0xf0, 0x90, 0x3c, 0x64 }); // a note cuts the SysEx off and does not fit: the kept room ends the SysEx
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0xf0, 0xf7 }));
    fake.space = 200;
    Advance(10000); // the lost note is made up for by the silence; nothing new is taken before that
    EXPECT_EQ(fake.bytes, Joined({ { 0xf0, 0xf7 }, Silence() }));

    fake.bytes.clear();
    fake.space = 5;
    Guest({ 0xf0, 0x43, 0x90, 0x3c, 0x64 }); // a note that fits ends the SysEx by itself and may use the kept room
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0xf0, 0x43, 0x90, 0x3c, 0x64 }));
    EXPECT_EQ(fake.space, 0u);

    fake.bytes.clear();
    fake.space = 2;
    Guest({ 0xf0 });
    midi_reset(); // nothing is kept for a SysEx that the reset ended
    Guest({ 0xf8 });
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0xf0, 0xf8 }));
}

// A program that resets its MIDI port in the middle of a message never sends
// the rest of it. 86Box's own commands must not go on waiting for that.
TEST_F(Device, APortResetEndsAHalfSentMessage)
{
    ASSERT_TRUE(Start());
    Guest({ 0xf0, 0x43, 0x10 });
    midi_out_send_command(MIDI_CMD_ALL_NOTES_OFF);
    EXPECT_EQ(fake.bytes.size(), 3u) << "the commands wait for the SysEx to end";
    midi_reset();
    EXPECT_EQ(fake.bytes, Joined({ { 0xf0, 0x43, 0x10 }, AllNotesOff() }));

    Guest({ 0x90, 0x3c }); // half a note, and this time the reset comes before the command
    midi_reset();
    midi_out_send_command(MIDI_CMD_XG_ON);
    Guest({ 0x91, 0x40, 0x7f });
    EXPECT_EQ(fake.bytes, Joined({ { 0xf0, 0x43, 0x10 }, AllNotesOff(), { 0x90, 0x3c }, xg_on, { 0x91, 0x40, 0x7f } }));

    fake.space = 0;
    Guest({ 0x92, 0x40 }); // a message being dropped for lack of room is forgotten too
    midi_reset();
    fake.space = 100;
    Guest({ 0x7f }); // a stray data byte now, as on a cable
    EXPECT_EQ(fake.bytes.back(), 0x7f);
}

// The commands go out at the moment of the reset. The board must have been
// run up to that moment first, not only up to the guest's last byte.
TEST_F(Device, APortResetSendsTheWaitingCommandsAtItsOwnTime)
{
    ASSERT_TRUE(Start());
    Advance(10000);
    Guest({ 0xf0, 0x43, 0x10 });
    midi_out_send_command(MIDI_CMD_XG_ON);
    Advance(8040); // to 19 ms: 9 ms into the second block
    midi_reset();
    ASSERT_EQ(fake.bytes.size(), 3 + xg_on.size());
    EXPECT_EQ(fake.byte_frames[3], 441u + 396u);
}

TEST_F(Device, TooManyHostCommandsLoseWholeMessages)
{
    ASSERT_TRUE(Start());
    Guest({ 0x90, 0x3c }); // keeps the commands waiting
    for (int i = 0; i < 6; i++)
        midi_out_send_command(MIDI_CMD_ALL_NOTES_OFF); // 1152 bytes for a queue of 1024
    EXPECT_EQ(synth->host_len, 1023u);
    EXPECT_EQ(overflow_count, 1);
    Guest({ 0x64 });
    ASSERT_EQ(fake.bytes.size(), 3u + 1023u);
    for (size_t i = 3; i < fake.bytes.size(); i += 3)
        ASSERT_EQ(fake.bytes[i] & 0xf0, 0xb0) << "a message starts at byte " << i;
}

TEST_F(Device, WaitingHostCommandsGoWhenTheQueueHasRoom)
{
    ASSERT_TRUE(Start());
    fake.space = 4;
    midi_out_send_command(MIDI_CMD_XG_ON); // nine bytes: all of them or none
    EXPECT_TRUE(fake.bytes.empty());
    fake.space = 9;
    tsc = 10000;
    midi_poll();
    EXPECT_EQ(fake.bytes, xg_on);
}

TEST_F(Device, MissingRomsAreNamedAndNothingStarts)
{
    rom_files.erase("db50xg/xq730b0.ic9");
    EXPECT_FALSE(Start());
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("Could not open xq730b0.ic9"), std::string::npos) << last_error;
    EXPECT_NE(last_error.find("xr253a0.ic7, xq730b0.ic9 and xq731b0.ic10"), std::string::npos) << last_error;
    EXPECT_NE(last_error.find("sound/yamaha/db50xg under the 86Box ROM folder"), std::string::npos) << last_error;
    EXPECT_EQ(fake.created, 0);
    EXPECT_EQ(midi_out, nullptr);
    EXPECT_EQ(output_rate, 0);

    // A folder of the user's own is used alone: no falling back to the ROM search paths.
    rom_folder = "/nonexistent/yamaha";
    EXPECT_FALSE(Start(db60xg_device));
    EXPECT_NE(last_error.find("Could not open xr560b0.ic7"), std::string::npos) << last_error;
    EXPECT_EQ(fake.created, 0);
}

// The MU50 has several firmware versions, each with a program ROM of its own
// name, and one folder may hold more than one of them.
TEST_F(Device, TheMu50TakesTheFirmwareTheSettingsNameOrElseTheNewestThere)
{
    const auto put = [](const char *name, uint8_t mark) { rom_files[std::string("mu50/") + name].assign(8, mark); };
    rom_files["mu50/xq057c0.ic18"].assign(16, 0);
    rom_files["mu50/xq058c0.ic19"].assign(16, 0);
    put("xr174c0.ic7", 5);
    put("yamaha_mu50.bin", 4);

    ASSERT_TRUE(Start(mu50_device)) << last_error;
    EXPECT_EQ(int(fake.model), int(xg_model::mu50));
    EXPECT_EQ(fake.program, 5) << "v1.05 is the newest of the two";
    EXPECT_EQ(fake.version, 1) << "and the core is told so, to check the file against that version";
    Stop();
    rom_revision = "v1.04";
    ASSERT_TRUE(Start(mu50_device)) << last_error;
    EXPECT_EQ(fake.program, 4);
    EXPECT_EQ(fake.version, 2);
    Stop();
    put("Yamaha MU50 (1.06) [27C4096].bin", 6);
    ASSERT_TRUE(Start(mu50_device)) << last_error;
    EXPECT_EQ(fake.program, 4) << "a newer file in the folder does not override the setting";
    Stop();
    rom_revision.clear();
    ASSERT_TRUE(Start(mu50_device)) << last_error;
    EXPECT_EQ(fake.program, 6);
    EXPECT_EQ(fake.version, 0);
    Stop();
    EXPECT_EQ(error_count, 0) << last_error;

    // The version the settings name is not there: no other one is taken in its place.
    rom_files.erase("mu50/yamaha_mu50.bin");
    rom_revision = "v1.04";
    EXPECT_FALSE(Start(mu50_device));
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("Could not open yamaha_mu50.bin"), std::string::npos) << last_error;
    EXPECT_NE(last_error.find("needs a program ROM (Yamaha MU50 (1.06) [27C4096].bin for v1.06, xr174c0.ic7 for v1.05, yamaha_mu50.bin for v1.04), "
                              "xq057c0.ic18 and xq058c0.ic19"),
              std::string::npos)
        << last_error;
    EXPECT_NE(last_error.find("sound/yamaha/mu50 under the 86Box ROM folder"), std::string::npos) << last_error;

    // No program ROM at all: the newest is the one asked for.
    rom_revision.clear();
    rom_files.erase("mu50/xr174c0.ic7");
    rom_files.erase("mu50/Yamaha MU50 (1.06) [27C4096].bin");
    EXPECT_FALSE(Start(mu50_device));
    EXPECT_NE(last_error.find("Could not open Yamaha MU50 (1.06) [27C4096].bin"), std::string::npos) << last_error;
}

// A version name the model does not have, for example after an edit of the
// settings file by hand, must not turn into some other firmware.
TEST_F(Device, AnUnknownFirmwareNameIsRefused)
{
    for (const auto *name : { "Yamaha MU50 (1.06) [27C4096].bin", "xr174c0.ic7", "yamaha_mu50.bin" })
        rom_files[std::string("mu50/") + name].assign(8, 0);
    rom_files["mu50/xq057c0.ic18"].assign(16, 0);
    rom_files["mu50/xq058c0.ic19"].assign(16, 0);
    rom_revision = "v1.03";
    EXPECT_FALSE(Start(mu50_device));
    EXPECT_EQ(fake.created, 0);
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("v1.03"), std::string::npos) << last_error;
    EXPECT_NE(last_error.find("xr174c0.ic7 for v1.05"), std::string::npos) << last_error;
    Stop();
    // The boards have one firmware and no name for it.
    EXPECT_FALSE(Start(db50xg_device));
    EXPECT_EQ(fake.created, 0);
}

TEST_F(Device, AWrongRomIsNamedAndNothingStarts)
{
    rom_files["db50xg/xq731b0.ic10"].push_back(0); // one byte too long
    EXPECT_FALSE(Start());
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("xq731b0.ic10 is not the expected ROM file"), std::string::npos) << last_error;
    EXPECT_EQ(midi_out, nullptr);
}

// Advice about ROM files only helps when they are what is wrong.
TEST_F(Device, AFailureThatIsNotTheRomsDoesNotBlameThem)
{
    fake.start_fails = true;
    EXPECT_FALSE(Start());
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("firmware startup failed"), std::string::npos) << last_error;
    EXPECT_EQ(last_error.find("Put them in"), std::string::npos) << last_error;
    EXPECT_EQ(midi_out, nullptr);

    for (const auto *device : { &db50xg_device, &mu90_device }) {
        SetUp();
        output_fails = true;
        EXPECT_FALSE(Start(*device));
        EXPECT_EQ(error_count, 1);
        EXPECT_NE(last_error.find("no sound output"), std::string::npos) << last_error;
        EXPECT_EQ(last_error.find("Put them in"), std::string::npos) << last_error;
        EXPECT_EQ(midi_out, nullptr);
    }
}

TEST_F(Device, AFailedCoreIsReportedOnceAndStaysSilent)
{
    ASSERT_TRUE(Start());
    Guest({ 0x90, 0x3c, 0x64 });
    fake.error = "the firmware did something unsupported";
    Advance(50000);
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("the firmware did something unsupported"), std::string::npos) << last_error;
    EXPECT_NE(last_error.find("Restart device"), std::string::npos) << last_error;

    midi_out_send_command(MIDI_CMD_ALL_NOTES_OFF);
    Guest({ 0x80, 0x3c, 0x40 });
    Advance(50000);
    EXPECT_EQ(fake.bytes.size(), 3u);
    EXPECT_EQ(synth->host_len, 0u);
    EXPECT_EQ(error_count, 1);
    EXPECT_EQ(overflow_count, 0) << "a failed board is not a full queue";
    EXPECT_EQ(audio.back(), 0);
    EXPECT_EQ(audio.size(), size_t(audio_buffers) * 882);
}

TEST_F(Device, ARestartForgetsAHalfSentMessageAndWaitingCommands)
{
    ASSERT_TRUE(Start());
    Guest({ 0xf0, 0x43, 0x10 });
    midi_out_send_command(MIDI_CMD_ALL_NOTES_OFF);
    Stop();
    ASSERT_TRUE(Start());
    EXPECT_EQ(fake.created, 1);
    EXPECT_TRUE(fake.bytes.empty());
    midi_out_send_command(MIDI_CMD_XG_ON); // nothing holds it back now
    Guest({ 0x3c, 0x64 });                 // stray data bytes: no status to put before them
    EXPECT_EQ(fake.bytes, Joined({ xg_on, { 0x3c, 0x64 } }));
}

// The sound timer keeps its beat when the device is changed or restarted while
// the machine runs, so the new device opens part-way through a 10 ms period.
// The board must not be run on to the end of that period: every byte after
// the next poll would then reach it that much late.
TEST_F(Device, ALiveRestartKeepsTheGuestsTiming)
{
    for (const auto *device : { &db50xg_device, &mu90_device }) // rendered at once, and on a thread
        for (uint64_t opened : { 0, 5000, 9000 }) {             // microseconds into the period
            SCOPED_TRACE(std::string(device->name) + " opened at " + std::to_string(opened) + " us");
            SetUp();
            ASSERT_TRUE(Start(*device));
            Advance(opened);
            Stop();
            ASSERT_TRUE(Start(*device)); // the next poll is still due at 10 ms
            Guest({ 0x90, 0x3c, 0x64, 0x40, 0x64 });
            Advance(30000);
            EXPECT_EQ(fake.byte_frames, (std::vector<size_t> { 14, 28, 42, 56, 70 }));

            // The sound: silence up to the moment it opened, then every frame once and in order.
            const size_t silent = 441 - (10000 - opened) * 441 / 10000;
            ASSERT_GE(audio.size(), (silent + 441) * 2);
            for (size_t frame = 0; frame < silent + 441; frame++)
                ASSERT_EQ(audio[frame * 2], frame < silent ? 0 : int(frame - silent)) << "frame " << frame;
            Stop();
        }
}

// The sound card's mixer belongs to the emulation thread: the guest changes it there, and a reset
// takes it away there. So it is used there only, also for a model that is rendered on a thread.
static int mixer_calls;
static void
Mixer(int channel, double *sample, void *priv)
{
    EXPECT_EQ(std::this_thread::get_id(), emulation_thread) << "a render thread used the sound card's mixer";
    EXPECT_EQ(priv, &mixer_calls);
    EXPECT_EQ(channel, mixer_calls++ & 1);
    *sample *= channel ? 100.0 : 0.5; // the right channel clips
}

TEST_F(Device, TheSoundCardsMidiVolumeApplies)
{
    for (const auto *device : { &db50xg_device, &mu90_device }) {
        SCOPED_TRACE(device->name);
        SetUp();
        ASSERT_TRUE(Start(*device));
        mixer_calls   = 0;
        filter_midi   = Mixer;
        filter_midi_p = &mixer_calls;
        Advance(synth->worker.joinable() ? 20000 : 10000); // a thread's block is played at the poll after it
        EXPECT_EQ(mixer_calls, 882);
        EXPECT_EQ(audio[2 * 400], 200);
        EXPECT_EQ(audio[2 * 400 + 1], 32767);
        Stop();
    }
}

// A hard reset takes the mixer away and only then closes the devices (sound_close(), then
// device_close_all()), while the thread can be in the middle of a block.
TEST_F(Device, TheMu90sThreadLeavesTheMixerAloneWhenAResetTakesItAway)
{
    ASSERT_TRUE(Start(mu90_device));
    mixer_calls   = 0;
    filter_midi   = Mixer;
    filter_midi_p = &mixer_calls;
    Advance(30000);
    EXPECT_EQ(mixer_calls, 2 * 882);

    paced       = false;
    hold_render = true;
    Advance(10000);
    ASSERT_NO_FATAL_FAILURE(WaitUntilHeld()); // the thread is inside a block
    const int before = mixer_calls;
    filter_midi      = nullptr;
    filter_midi_p    = nullptr;
    std::thread release([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        hold_render = false;
    });
    Stop();
    release.join();
    EXPECT_EQ(mixer_calls, before);
}

// ======================================================================
//  the MU90: rendered on a thread of its own
// ======================================================================

// The guest's bytes reach the board at the same samples as on the emulation
// thread, and every block comes out whole and in order, one per poll: at the
// poll after the one that had it rendered, on the emulation thread.
TEST_F(Device, TheMu90sThreadGivesEachByteAtItsSampleAndEveryBlock)
{
    ASSERT_TRUE(Start(mu90_device));
    EXPECT_EQ(output_rate, 44100);
    EXPECT_EQ(output_samples, 882);
    tsc = 2500;
    midi_raw_out_byte(0x90);
    tsc = 9999;
    midi_raw_out_byte(0x3c);
    tsc = 10000; // the poll's own time, before the poll has run
    midi_raw_out_byte(0x64);
    EXPECT_EQ(synth->done.load(), 0u) << "nothing is rendered before the guest has finished the block";
    midi_poll();
    Settle();
    EXPECT_EQ(int(fake.model), int(xg_model::mu90));
    EXPECT_EQ(fake.byte_frames, (std::vector<size_t> { 110, 440 })) << "the third byte belongs to the next block";
    EXPECT_EQ(fake.frames, 441u);
    EXPECT_EQ(audio_buffers, 0) << "the thread plays nothing itself";

    tsc += 5000;
    midi_raw_out_byte(0xfe);
    tsc = 20000;
    for (int i = 0; i < 9; i++, tsc += 10000) {
        midi_poll();
        Settle();
    }
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x90, 0x3c, 0x64, 0xfe }));
    EXPECT_EQ(fake.byte_frames, (std::vector<size_t> { 110, 440, 441, 441 + 220 })) << "the same samples as on the emulation thread";
    EXPECT_EQ(fake.frames, 10u * 441);
    ASSERT_EQ(audio.size(), 9u * 882) << "the tenth block waits for the next poll";
    for (size_t frame = 0; frame < 9 * 441; frame++)
        ASSERT_EQ(audio[2 * frame], int16_t(frame)) << "frame " << frame;
    EXPECT_EQ(error_count, 0);
    EXPECT_EQ(too_slow_count, 0);
}

// The board takes seconds to start. The device is open at once; what the guest sends meanwhile
// waits, and the sound of that time is not played afterwards.
TEST_F(Device, TheMu90StartsOnItsThreadAndHoldsTheGuestsBytesUntilThen)
{
    hold_start = true;
    paced      = false;
    ASSERT_TRUE(Start(mu90_device));
    Guest({ 0xc0, 0x05, 0x90, 0x3c, 0x64 });
    Advance(2000000); // 200 polls while the board starts
    midi_out_send_command(MIDI_CMD_ALL_NOTES_OFF); // 70 frames into a block the guest has not finished
    EXPECT_EQ(fake.created, 0);
    EXPECT_EQ(audio_buffers, 0);

    hold_start = false;
    Settle();
    EXPECT_EQ(fake.created, 1);
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0xc0, 0x05, 0x90, 0x3c, 0x64 }));
    EXPECT_EQ(fake.byte_frames.back(), 0u) << "all of them before the first sample";
    EXPECT_EQ(fake.frames, 441u) << "only the newest block is rendered";
    EXPECT_EQ(too_slow_count, 0) << "a start-up is not a slow computer";
    EXPECT_EQ(error_count, 0);
    EXPECT_EQ(overflow_count, 0);

    paced = true;
    Advance(50000);
    EXPECT_EQ(audio_buffers, 5) << "the sixth block waits for the next poll";
    EXPECT_EQ(fake.frames, 6u * 441);
    EXPECT_EQ(fake.bytes, Joined({ { 0xc0, 0x05, 0x90, 0x3c, 0x64 }, AllNotesOff() }));
    EXPECT_EQ(fake.byte_frames[5], 441u + 70u) << "at its own place in the next block";
}

// A host too slow for the MU90 must not fall behind for good: past ten waiting blocks the thread
// leaves the old ones out, says so once, and no byte is lost or reordered.
TEST_F(Device, TheMu90sThreadLeavesBlocksOutWhenItIsTooFarBehind)
{
    ASSERT_TRUE(Start(mu90_device));
    Advance(30000);
    EXPECT_EQ(fake.frames, 3u * 441);

    paced       = false;
    hold_render = true;
    std::vector<uint8_t> sent;
    for (uint8_t note = 0; note < 40; note++) { // 0.4 s of music, a note per block
        Guest({ 0x90, note, 0x64 });
        sent.insert(sent.end(), { 0x90, note, 0x64 });
        Advance(10000 - 3 * 320);
    }
    hold_render = false;
    Settle();
    EXPECT_EQ(fake.bytes, sent);
    EXPECT_EQ(too_slow_count, 1);
    EXPECT_LT(audio_buffers, 3 + 40 - 20) << "most of the 40 late blocks are left out";
    EXPECT_EQ(audio.size(), size_t(audio_buffers) * 882);
    EXPECT_EQ(synth->done.load(), synth->block);
    EXPECT_EQ(overflow_count, 0);

    // up to ten waiting blocks are rendered, all of them, and the next poll plays them
    const size_t before = fake.frames;
    hold_render         = true;
    Advance(100000);
    hold_render = false;
    Settle();
    EXPECT_EQ(fake.frames, before + 10 * 441);
    const int played = audio_buffers;
    Advance(10000);
    EXPECT_EQ(audio_buffers, played + 10);
    EXPECT_EQ(too_slow_count, 1);
}

// The ring to the thread holds what a MIDI cable carries in 2.6 s: the thread takes nothing out while
// it starts the board up, which is about a second. Past that whole messages are lost, as with the
// board's own queue, and the board is silenced once there is room again: here the lost message is
// the Note Off of a note that would sound on.
TEST_F(Device, TheMu90sRingHoldsTheStartUpsMidiAndSilencesTheBoardAfterALostMessage)
{
    hold_start = true;
    paced      = false;
    ASSERT_TRUE(Start(mu90_device));
    std::vector<uint8_t> sent;
    const auto guest = [&](std::initializer_list<uint8_t> message) {
        Guest(message);
        sent.insert(sent.end(), message);
    };
    guest({ 0x90, 0x3c, 0x62 });
    while (sent.size() + 3 <= 2 * xg_synth::MIDI_QUEUE) // twice what the board's own queue holds: 0.65 s on a cable
        guest({ 0xb0, 0x01, uint8_t(sent.size() & 0x3f) });
    EXPECT_EQ(overflow_count, 0);
    while (sent.size() + 3 <= ring_bytes)
        guest({ 0xb0, 0x01, uint8_t(sent.size() & 0x3f) });
    Guest({ 0x80, 0x3c, 0x40 }); // two bytes of room are left
    EXPECT_EQ(overflow_count, 1);
    EXPECT_EQ(fake.created, 0) << "the board was starting up all the while";

    hold_start = false;
    Settle();
    paced = true;
    Advance(10000); // ends the block of the guest's last bytes; the silence goes into the next one
    EXPECT_TRUE(fake.bytes == sent) << "whole messages, in order: " << fake.bytes.size() << " bytes of " << sent.size();
    Guest({ 0x91, 0x40, 0x7f });
    Advance(20000);
    EXPECT_TRUE(fake.bytes == Joined({ sent, Silence(), { 0x91, 0x40, 0x7f } })) << "one silence, and the guest goes on: " << fake.bytes.size() << " bytes";
    EXPECT_EQ(overflow_count, 1);
}

// With more than ten blocks of MIDI waiting for the board, a new note would be played when its time
// has long gone. It is left out, with its Note Off. The board still gets the end of every note it is
// playing and all that the notes to come depend on.
TEST_F(Device, TheMu90LeavesNewNotesOutWhileItsMidiIsLate)
{
    ASSERT_TRUE(Start(mu90_device));
    std::vector<uint8_t> expected;
    const auto taken = [&](std::initializer_list<uint8_t> bytes) {
        Guest(bytes);
        expected.insert(expected.end(), bytes);
    };
    taken({ 0x90, 0x3c, 0x64, 0x3c, 0x50, 0x3e, 0x64 }); // one key twice: two voices on some boards
    Advance(20000);

    paced       = false;
    hold_render = true;
    Advance(10000);
    ASSERT_NO_FATAL_FAILURE(WaitUntilHeld()); // the thread takes nothing out of the ring from here on
    for (uint8_t i = 0; i < 104; i++)
        taken({ 0xb0, 0x01, i }); // 312 bytes: ten blocks at cable speed
    taken({ 0x90, 0x40, 0x64 }); // just in time

    Guest({ 0x90, 0x41, 0x64 }); // late
    Guest({ 0x42, 0x64 });       // and the next one, under running status
    Guest({ 0x41, 0x00, 0x80, 0x42, 0x40 }); // their Note Offs, of both kinds
    Guest({ 0x91, 0x3c, 0x64 }); // a playing key's number on another channel
    Guest({ 0x81, 0x3c, 0x40 });
    Guest({ 0x90, 0x3c, 0x00, 0x3c, 0x00 }); // the end of both voices that play
    expected.insert(expected.end(), { 0x90, 0x3c, 0x00, 0x90, 0x3c, 0x00 });
    Guest({ 0x3c, 0x00 }); // nothing plays there any more
    Guest({ 0x80, 0x40 });
    taken({ 0xf8 }); // a clock byte inside a message
    Guest({ 0x30 });
    expected.insert(expected.end(), { 0x80, 0x40, 0x30 });
    taken({ 0xc0, 0x05, 0xb0, 0x07, 0x50, 0xe0, 0x00, 0x40 }); // a program, a controller, the pitch wheel
    Guest({ 0xf0, 0x43, 0x10, 0x90, 0x44, 0x64 }); // a late note cuts a SysEx off: the SysEx ends for the board
    expected.insert(expected.end(), { 0xf0, 0x43, 0x10, 0xf7 });
    Guest({ 0x3e, 0x00 }); // the end of the last note that plays, under running status

    hold_render = false;
    Settle();
    paced = true;
    expected.insert(expected.end(), { 0x90, 0x3e, 0x00 });
    Advance(10000);
    EXPECT_EQ(fake.bytes, expected);
    Guest({ 0x45, 0x64 }); // in time again
    Advance(20000);
    expected.insert(expected.end(), { 0x90, 0x45, 0x64 });
    EXPECT_EQ(fake.bytes, expected);
    EXPECT_EQ(overflow_count, 0);
    EXPECT_EQ(error_count, 0);
}

// The board's own queue can be full too. The thread keeps such bytes and tries again.
TEST_F(Device, TheMu90sThreadWaitsForRoomInTheBoardsQueue)
{
    ASSERT_TRUE(Start(mu90_device));
    Advance(10000);
    fake.space = xg_synth::MIDI_QUEUE - board_bytes + 2; // room for two more; the thread is idle: the next poll hands this over
    Guest({ 0x90, 0x3c, 0x64, 0x80, 0x3c, 0x40 });
    Advance(20000);
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x90, 0x3c }));
    fake.space = xg_synth::MIDI_QUEUE;
    Advance(10000);
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x90, 0x3c, 0x64, 0x80, 0x3c, 0x40 }));
    EXPECT_EQ(overflow_count, 0);
}

TEST_F(Device, AFailureOnTheMu90sThreadIsReportedOnceAndTheDeviceCloses)
{
    ASSERT_TRUE(Start(mu90_device));
    Guest({ 0x90, 0x3c, 0x64 });
    Advance(20000);
    fake.error = "the firmware did something unsupported"; // the thread is idle: the next poll hands this over
    Advance(50000);
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("the firmware did something unsupported"), std::string::npos) << last_error;
    EXPECT_NE(last_error.find("Restart device"), std::string::npos) << last_error;

    const int buffers = audio_buffers;
    midi_out_send_command(MIDI_CMD_ALL_NOTES_OFF);
    Guest({ 0x80, 0x3c, 0x40 });
    Advance(50000);
    EXPECT_EQ(fake.bytes.size(), 3u);
    EXPECT_EQ(error_count, 1);
    EXPECT_EQ(overflow_count, 0) << "a failed board is not a full queue";
    EXPECT_EQ(audio_buffers, buffers) << "a stopped thread plays nothing";
    Stop(); // must not wait for a thread that has ended
}

TEST_F(Device, TheMu90ClosesWhileItsThreadIsBehindOrStarting)
{
    paced = false;
    ASSERT_TRUE(Start(mu90_device));
    Guest({ 0x90, 0x3c, 0x64 });
    Advance(80000); // eight blocks wait
    Stop();

    hold_start = true; // still starting when it is closed
    ASSERT_TRUE(Start(mu90_device));
    Guest({ 0x90, 0x3c, 0x64 });
    Advance(30000);
    std::thread release([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        hold_start = false;
    });
    Stop();
    release.join();
    EXPECT_EQ(error_count, 0);
}

// The MU100R is the MU100 in another case: it takes the MU100's files, from the MU100's folder, and
// like the MU100 it is rendered on a thread and has firmware versions to choose from.
TEST_F(Device, TheMu100RTakesTheMu100sFilesAndFolder)
{
    for (const auto *device : { &mu100_device, &mu100r_device }) {
        rom_revision.clear();
        ASSERT_TRUE(Start(*device)) << last_error;
        EXPECT_TRUE(synth->worker.joinable());
        Advance(20000);
        EXPECT_EQ(int(fake.model), int(device->local));
        EXPECT_EQ(fake.version, 0) << "the newest in the folder";
        EXPECT_EQ(fake.frames, 2u * 441);
        Stop();
        SetUp(); // the stand-in's files again
        rom_revision = "v1.06";
        ASSERT_TRUE(Start(*device)) << last_error;
        Advance(10000);
        EXPECT_EQ(fake.version, 1);
        Stop();
        SetUp(); // the stand-in's files again
    }
    rom_files.erase("mu100/xt462a0.ic39");
    EXPECT_FALSE(Start(mu100r_device));
    EXPECT_NE(last_error.find("Could not open xt462a0.ic39"), std::string::npos) << last_error;
    EXPECT_NE(last_error.find("xu50720.ic11 for v1.11, xt714h0.ic11 for v1.06"), std::string::npos) << last_error;
    EXPECT_NE(last_error.find("xt463a0.ic38 and sin-table.bin. Put them in sound/yamaha/mu100 under"), std::string::npos) << last_error;
}

TEST_F(Device, TheMu90ChecksItsFourFilesBeforeItStartsAThread)
{
    rom_files.erase("mu90/sin-table.bin");
    EXPECT_FALSE(Start(mu90_device));
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("Could not open sin-table.bin"), std::string::npos) << last_error;
    EXPECT_NE(last_error.find("xs519d0.ic9, xs518a0.ic22, xs743a0.ic23 and sin-table.bin"), std::string::npos) << last_error;
    EXPECT_EQ(midi_out, nullptr);

    rom_files["mu90/sin-table.bin"].assign(5, 0); // one byte too long
    EXPECT_FALSE(Start(mu90_device));
    EXPECT_EQ(error_count, 2);
    EXPECT_NE(last_error.find("sin-table.bin is not the expected ROM file"), std::string::npos) << last_error;
    EXPECT_EQ(fake.created, 0);
    EXPECT_EQ(midi_out, nullptr);
}

} // namespace

#else

// ======================================================================
//  on the real core, with the boards' ROMs
// ======================================================================

namespace {

class DeviceRom : public DeviceTest {
protected:
    void SetUp() override
    {
        DeviceTest::SetUp();
        if (!getenv("YAMAHA_ROM_DIR"))
            GTEST_SKIP() << "Set YAMAHA_ROM_DIR to the parent of db50xg/ and db60xg/";
    }
    bool StartWithRoms(const device_t &device = db50xg_device)
    {
        rom_folder = std::string(getenv("YAMAHA_ROM_DIR")) + "/" + yamaha_rom_folder(&device);
        return Start(device);
    }
    // The guest's bytes all at once: more than a MIDI port can do.
    static void Burst(std::initializer_list<int> bytes)
    {
        for (int byte : bytes)
            midi_raw_out_byte(uint8_t(byte));
    }
    // Sends modulation messages, and clock bytes at the end, until the queue has just this much room.
    static void FillQueue(unsigned leave = 0)
    {
        const unsigned space = yamaha_space();
        ASSERT_GE(space, leave);
        const unsigned bytes = space - leave;
        for (unsigned i = 0; i < bytes / 3; i++)
            Burst({ 0xb0, 0x01, int(i & 0x3f) });
        for (unsigned i = 0; i < bytes % 3; i++)
            Burst({ 0xf8 });
        ASSERT_EQ(yamaha_space(), leave);
    }
    // The loudest sample since `from` in the recording, which has no gap where the thread left blocks out.
    static int PeakSince(size_t from)
    {
        int peak = 0;
        for (size_t i = from; i < audio.size(); i++)
            peak = std::max(peak, std::abs(int(audio[i])));
        return peak;
    }
    // A new note on this channel sounds, and ends after its Note Off.
    void ExpectANoteEnds(uint8_t channel)
    {
        const double from = Now();
        Guest({ uint8_t(0x90 | channel), 0x43, 0x62 });
        Advance(300000);
        Guest({ uint8_t(0x80 | channel), 0x43, 0x40 });
        EXPECT_GT(Peak(from, Now()), 200) << "a new note on channel " << int(channel) << " sounds";
        Advance(4000000);
        EXPECT_EQ(Peak(Now() - 1, Now()), 0) << "and ends with its Note Off: the pedal is up";
    }
    // The firmware versions of a model that are in its folder with all their files, newest first.
    // A library need not have every model, nor every version of one.
    static std::vector<std::string> Versions(const device_t &device)
    {
        const auto               model  = static_cast<xg_model>(device.local);
        const std::string        folder = std::string(getenv("YAMAHA_ROM_DIR")) + "/" + yamaha_rom_folder(&device) + "/";
        std::vector<std::string> versions;
        for (int version = 0; version < xg_versions(model); version++) {
            const auto files = xg_rom_files(model, version);
            if (std::all_of(files.begin(), files.end(), [&](const xg_rom_file &file) { return std::filesystem::exists(folder + file.name); }))
                versions.push_back(xg_version_name(model, version));
        }
        return versions;
    }
    // Plays middle C for 0.3 s and gives its loudest sample.
    int NotePeak()
    {
        const double from = Now();
        Guest({ 0x90, 0x3c, 0x64 });
        Advance(300000);
        Guest({ 0x80, 0x3c, 0x40 });
        return Peak(from, Now());
    }
};

TEST_F(DeviceRom, AGuestNotePlaysAndEndsOnBothBoards)
{
    for (const auto *device : { &db50xg_device, &db60xg_device }) {
        ASSERT_TRUE(StartWithRoms(*device)) << last_error;
        EXPECT_EQ(output_rate, 44100);
        Advance(100000);
        EXPECT_EQ(Peak(0, Now()), 0) << "silent until the guest plays";

        EXPECT_GT(NotePeak(), 200);
        Advance(4000000);
        EXPECT_EQ(Peak(Now() - 1, Now()), 0) << "the released note has ended";
        EXPECT_EQ(audio.size(), size_t(audio_buffers) * 882);
        EXPECT_EQ(error_count, 0) << last_error;
        Stop();
        DeviceTest::SetUp();
    }
}

// The MU50 takes 8 s of its own time to start. With no version named it runs
// the newest firmware in the folder. A library need not have every version.
TEST_F(DeviceRom, TheMu50PlaysAGuestNoteOnEachFirmware)
{
    std::vector<std::string> revisions = Versions(mu50_device);
    if (revisions.empty())
        GTEST_SKIP() << "YAMAHA_ROM_DIR/mu50 has no complete firmware version of the MU50";
    revisions.push_back(""); // no version named
    for (const std::string &revision : revisions) {
        SCOPED_TRACE(revision);
        rom_revision = revision;
        ASSERT_TRUE(StartWithRoms(mu50_device)) << last_error;
        Advance(100000);
        EXPECT_EQ(Peak(0, Now()), 0) << "silent until the guest plays";
        EXPECT_GT(NotePeak(), 200);
        Advance(4000000);
        EXPECT_EQ(Peak(Now() - 1, Now()), 0) << "the released note has ended";
        EXPECT_EQ(error_count, 0) << last_error;
        Stop();
        DeviceTest::SetUp();
    }
}

// One test for each model, so that ctest runs them side by side and says of each model that is not
// in the library that it was skipped.
class DeviceRomOn : public DeviceRom, public testing::WithParamInterface<const device_t *> {
protected:
    void SetUp() override
    {
        DeviceRom::SetUp();
        if (!IsSkipped() && Versions(*GetParam()).empty())
            GTEST_SKIP() << "YAMAHA_ROM_DIR has no complete firmware version of the " << GetParam()->name;
    }
};
class DeviceRomOnThread : public DeviceRomOn { };
std::string ModelName(const testing::TestParamInfo<const device_t *> &info) { return info.param->internal_name; }
INSTANTIATE_TEST_SUITE_P(Models, DeviceRomOn, testing::Values(&db50xg_device, &db60xg_device, &mu5_device, &mu10_device, &mu50_device, &mu90_device, &mu100_device, &mu100r_device, &fb01_device, &tg100_device, &mu90b_device, &mu100b_device, &mu15_device), ModelName);
INSTANTIATE_TEST_SUITE_P(Models, DeviceRomOnThread, testing::Values(&mu90_device, &mu100_device, &mu100r_device, &mu90b_device, &mu100b_device), ModelName);

TEST_P(DeviceRomOn, OnlyModulesHaveInteractivePanels)
{
    const auto *device = GetParam();
    ASSERT_TRUE(StartWithRoms(*device)) << last_error;
    Advance(300000);
    midi_lcd_t lcd;
    midi_lcd_get(&lcd);
    if (device == &db50xg_device || device == &db60xg_device) {
        EXPECT_EQ(lcd.type, MIDI_LCD_NONE);
        return;
    }
    ASSERT_TRUE(MIDI_LCD_YAMAHA(lcd.type));
    ASSERT_TRUE(lcd.on);
    if (device == &fb01_device || device == &tg100_device) {
        const bool fm = device == &fb01_device;
        EXPECT_EQ(lcd.type, fm ? MIDI_LCD_FB01 : MIDI_LCD_TG100);
        EXPECT_EQ(std::string((char *) lcd.ddram + (fm ? 0 : 40), 8), fm ? "#1 [17] " : "GrandPno");
        midi_lcd_set_controls(lcd.type, fm ? 1 : 8, 100);
        midi_lcd_set_controls(lcd.type, 0, 100);
        Advance(350000);
        midi_lcd_get(&lcd);
        const auto line = std::string((char *) lcd.ddram, 8) + std::string((char *) lcd.ddram + 40, 8);
        EXPECT_EQ(line, fm ? "#1 Combine    ON" : " 1>Volume:   100");
        EXPECT_EQ(lcd.cursor, fm ? -1 : 0x47); // the FB-01 never shows a cursor
        EXPECT_GT(NotePeak(), 0);
        return;
    }
    if (device == &mu90b_device || device == &mu100b_device) {
        EXPECT_EQ(lcd.type, device == &mu90b_device ? MIDI_LCD_MU90B : MIDI_LCD_MU100B);
        EXPECT_EQ(lcd.led, 0);
        Guest({ 0x90, 60, 100 });
        Advance(30000);
        midi_lcd_get(&lcd);
        EXPECT_EQ(lcd.led, 1);
        return;
    }
    if (device == &mu5_device || device == &mu15_device || device == &mu10_device) {
        EXPECT_EQ(lcd.type, device == &mu5_device ? MIDI_LCD_MU5 : device == &mu15_device ? MIDI_LCD_MU15 : MIDI_LCD_MU10);
        EXPECT_EQ(Peak(0, Now()), 0);
        if (device != &mu10_device) {
            EXPECT_EQ(std::string((char *) lcd.ddram, 8), "GrandPno");
            midi_lcd_set_controls(lcd.type, 1 << 3, 100); // VALUE +
            midi_lcd_set_controls(lcd.type, 0, 100);
            Advance(350000);
            midi_lcd_get(&lcd);
            EXPECT_EQ(std::string((char *) lcd.ddram, 8), "BritePno");

            if (device == &mu5_device) {
                constexpr uint64_t octaves = (1u << 19) | (1u << 20), vol = 1u << 28;
                const double start = Now();
                midi_lcd_set_controls(lcd.type, vol, 100);
                midi_lcd_set_controls(lcd.type, 0, 100);
                Advance(350000);
                EXPECT_GT(Peak(start, Now()), 200);
                midi_lcd_set_controls(lcd.type, octaves, 100);
                midi_lcd_set_controls(lcd.type, octaves | vol, 100);
                midi_lcd_set_controls(lcd.type, octaves, 100);
                Advance(350000);
                midi_lcd_get(&lcd);
                EXPECT_EQ(std::string((char *) lcd.ddram, 8), ":Volume ");
            }
            midi_lcd_set_controls(lcd.type, 0, 100);
        } else {
            EXPECT_EQ(lcd.led, 1);
            Guest({ 0x90, 60, 100 });
            Advance(30000);
            midi_lcd_get(&lcd);
            EXPECT_EQ(lcd.led, 0);
            Advance(80000);
            midi_lcd_get(&lcd);
            EXPECT_EQ(lcd.led, 1);
            Guest({ 0x80, 60, 0 });
        }
        ExpectANoteEnds(0);
        EXPECT_EQ(error_count, 0) << last_error;
        return;
    }
    EXPECT_EQ(lcd.led, 1);
    EXPECT_EQ(std::string((char *) lcd.ddram + 9, 5), "Grand");
    EXPECT_EQ(lcd.ddram[18], '1');
    auto press = [&](int bit, int gain = 100) {
        midi_lcd_set_controls(lcd.type, 1 << bit, gain);
        midi_lcd_set_controls(lcd.type, 0, gain);
        Advance(350000);
        midi_lcd_get(&lcd);
    };
    press(3); // PART +
    EXPECT_EQ(lcd.ddram[18], '2');
    press(4); // PART -
    EXPECT_EQ(lcd.ddram[18], '1');
    press(13); // VALUE +
    EXPECT_EQ(std::string((char *) lcd.ddram + 54, 3), "002");
    press(14); // VALUE -
    EXPECT_EQ(std::string((char *) lcd.ddram + 54, 3), "001");
    press(5); // MUTE/SOLO: the meter of part 1 goes
    EXPECT_EQ(lcd.ddram[41], 0x80);
    press(5);
    press(5);
    EXPECT_EQ(lcd.ddram[41], 0x89);
    press(11); // SELECT right
    EXPECT_EQ(std::string((char *) lcd.ddram + 10, 6), "Volume");
    press(12); // SELECT left
    EXPECT_EQ(std::string((char *) lcd.ddram + 9, 5), "Grand");
    press(6, 0); // EDIT, volume down
    EXPECT_EQ(lcd.led, 2);
    EXPECT_EQ(std::string((char *) lcd.ddram + 1, 6), "FILTER");
    press(0, 0); // ENTER: the first of the filter's settings
    EXPECT_EQ(lcd.ddram[0], 0x15);
    press(10, 0); // EXIT
    EXPECT_EQ(std::string((char *) lcd.ddram + 1, 6), "FILTER");
    EXPECT_EQ(NotePeak(), 0);
    press(2); // UTIL, restore gain for subsequent tests
    EXPECT_EQ(lcd.led, 4);
    press(1); // EFFECT
    EXPECT_EQ(lcd.led, 8);
    press(8); // MODE
    EXPECT_EQ(lcd.led, 16);
    if (device != &mu50_device) {
        press(9); // EQ
        EXPECT_EQ(lcd.led, 32);
    }
    press(7); // PLAY
    EXPECT_EQ(lcd.led, 1);
    Stop();
    midi_lcd_get(&lcd);
    EXPECT_EQ(lcd.type, MIDI_LCD_NONE);
}

// These models are rendered on a thread of their own, where they also start up (4.5 or 5.5 s of
// their own time). The device is open at once and silent until then. The MU100R runs from the
// MU100's folder; both take the newest firmware that is there.
TEST_P(DeviceRomOnThread, PlaysAGuestNote)
{
    ASSERT_TRUE(StartWithRoms(*GetParam())) << last_error;
    ASSERT_TRUE(synth->worker.joinable());
    Advance(100000); // the first poll waits here for the start-up
    EXPECT_EQ(Peak(0, Now()), 0) << "silent until the guest plays";
    EXPECT_GT(NotePeak(), 200);
    Advance(4000000);
    EXPECT_EQ(Peak(Now() - 1, Now()), 0) << "the released note has ended";
    EXPECT_EQ(audio.size(), size_t(audio_buffers) * 882);
    EXPECT_EQ(audio_buffers, int(synth->block) - 1) << "no block was left out; the last one waits for the next poll";
    EXPECT_EQ(error_count, 0) << last_error;
}

// A game can send a third of a second of dense MIDI while the board still starts up on its thread:
// more than the board's own queue holds. All of it waits, and the Note Off at its end is not lost.
// The voice is an organ, which sounds for as long as its key is held.
TEST_P(DeviceRomOnThread, KeepsTheNoteOffOfMidiSentWhileItStartsUp)
{
    paced = false; // the guest does not wait for the board
    ASSERT_TRUE(StartWithRoms(*GetParam())) << last_error;
    Guest({ 0xc0, 0x10, 0x90, 0x3c, 0x62 });
    for (int i = 0; i < 339; i++)
        Guest({ 0xb0, 0x01, uint8_t(i & 0x3f) });
    Guest({ 0x80, 0x3c, 0x40 }); // the 1025th byte
    EXPECT_EQ(overflow_count, 0);
    Settle();
    paced = true;
    Advance(4500000 - tsc);
    EXPECT_GT(Peak(0, Now()), 200) << "the note sounded";
    EXPECT_EQ(Peak(3.5, 4.5), 0) << "and ended";
    EXPECT_EQ(error_count, 0) << last_error;
}

// Fast forward through busy music: 100 notes and Note Offs a second, of which the thread gets to
// render no more than two blocks in 24. The MIDI of that time must not pile up. The board would play
// it afterwards, seconds late and in a rush, and no longer hear in time what the guest plays then.
TEST_P(DeviceRomOnThread, AfterAFastForwardItPlaysWhatTheGuestPlaysThen)
{
    ASSERT_TRUE(StartWithRoms(*GetParam())) << last_error;
    Advance(100000);
    int count = 0;
    const auto message = [&] { // each note is held for 0.2 s
        const uint8_t key = 48 + (count % 2 ? count - 41 : count) / 2 % 24;
        if (count % 2 == 0)
            Guest({ 0x90, key, 0x50 });
        else if (count > 41)
            Guest({ 0x80, key, 0x40 });
        Advance(5000 - (count % 2 == 0 || count > 41 ? 960 : 0));
        count++;
    };
    unsigned waiting_bytes = 0;
    for (int i = 0; i < 60; i++) { // 14 s of the guest's time
        paced = false;
        for (int j = 0; j < 48; j++)
            message();
        Settle();
        paced         = true;
        waiting_bytes = std::max(waiting_bytes, unsigned(std::size(synth->ring)) - yamaha_space());
    }
    EXPECT_LT(waiting_bytes, 1000u);
    EXPECT_EQ(overflow_count, 0);

    // The guest stops: its last keys go up.
    for (uint8_t key = 48; key < 72; key++)
        Guest({ 0x80, key, 0x40 });
    Advance(2000000);
    size_t from = audio.size();
    Advance(300000);
    EXPECT_LT(PeakSince(from), 100) << "nothing of the fast forward is played late";
    from = audio.size();
    Guest({ 0x90, 0x3c, 0x7f });
    Advance(200000);
    EXPECT_GT(PeakSince(from), 1000) << "a new note sounds at once";
    EXPECT_EQ(error_count, 0) << last_error;
}

// More at once than a queue holds: a Note Off, the release of the hold pedal on one channel and a
// controller reset on another find no room. The device then silences the board and lets the pedals
// go, and the firmware of each kind of board obeys: the organ note does not sound on, and neither do
// the next notes on the two channels after their own Note Offs.
TEST_P(DeviceRomOn, AfterALostNoteOffPedalReleaseAndControllerResetNoNoteSoundsOn)
{
    paced = false; // a render thread is still starting up while all of this is sent
    ASSERT_TRUE(StartWithRoms(*GetParam())) << last_error;
    Burst({ 0xc0, 0x10, 0xc1, 0x10, 0xb0, 0x40, 0x7f, 0xb1, 0x40, 0x7f, 0x90, 0x3c, 0x62 }); // organs on two channels, both pedals down, middle C
    ASSERT_NO_FATAL_FAILURE(FillQueue());
    EXPECT_EQ(overflow_count, 0);
    Burst({ 0x80, 0x3c, 0x40, 0xb0, 0x40, 0x00, 0xb1, 0x79, 0x00 }); // all three lost
    EXPECT_EQ(overflow_count, 1);
    Advance(10000);
    Settle();
    paced = true;
    Advance(1000000);
    EXPECT_GT(Peak(0, Now()), 200) << "the note sounded";
    Advance(5000000); // a full ring takes the board 2.6 s
    EXPECT_EQ(Peak(Now() - 1, Now()), 0) << "and was silenced";
    ExpectANoteEnds(0);
    if (GetParam() != &fb01_device) // The factory single configuration listens only on channel 1.
        ExpectANoteEnds(1);
    EXPECT_EQ(overflow_count, 1);
    EXPECT_EQ(error_count, 0) << last_error;
}

TEST_F(DeviceRom, Mu5IgnoresLostXgAndGsResets)
{
    if (Versions(mu5_device).empty())
        GTEST_SKIP() << "YAMAHA_ROM_DIR/mu5 has no complete firmware";
    ASSERT_TRUE(StartWithRoms(mu5_device)) << last_error;
    ASSERT_NO_FATAL_FAILURE(FillQueue());
    Burst({ 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7 });
    EXPECT_FALSE(synth->lost);
    Burst({ 0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7 });
    EXPECT_FALSE(synth->lost);
    Burst({ 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7 });
    EXPECT_TRUE(synth->lost);
}

// A reset is the only thing lost: the board gets its first byte and its end mark. The organ note is
// held by the pedal alone, which the reset would have let go.
TEST_P(DeviceRomOn, AfterALostResetNoNoteSoundsOn)
{
    for (bool trailing : { false, true }) {
        SCOPED_TRACE(trailing);
        paced = false;
        ASSERT_TRUE(StartWithRoms(*GetParam())) << last_error;
        Burst({ 0xc0, 0x10, 0xb0, 0x40, 0x7f, 0x90, 0x3c, 0x62, 0x80, 0x3c, 0x40 });
        ASSERT_NO_FATAL_FAILURE(FillQueue(2));
        EXPECT_EQ(overflow_count, 0);
        if (GetParam() == &mu5_device)
            Burst({ 0xf0, 0x7e, 0x7f, 0x09, 0x01 }); // GM System On
        else
            Burst({ 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00 }); // XG System On
        if (trailing)
            Burst({ 0x00, 0x00, 0x00, 0x00 });
        Burst({ 0xf7 });
        EXPECT_EQ(overflow_count, 1);
        Advance(10000);
        Settle();
        paced = true;
        Advance(1000000);
        EXPECT_GT(Peak(0, Now()), 200) << "the note sounded";
        if (GetParam() == &fb01_device) {
            // XG System On has no effect on this FM module, even when dropped.
            EXPECT_GT(Peak(Now() - 0.1, Now()), 200);
            Guest({ 0xb0, 0x40, 0 });
        }
        Advance(5000000);
        EXPECT_EQ(Peak(Now() - 1, Now()), 0) << "and was silenced";
        ExpectANoteEnds(0);
        EXPECT_EQ(error_count, 0) << last_error;
        Stop();
        DeviceTest::SetUp();
    }
}

// The pedal's release is lost, and the guest goes on without a gap at the speed of a MIDI cable,
// which is also the speed at which the board takes its bytes. The silence gets in all the same.
TEST_P(DeviceRomOn, ABusyGuestCannotKeepTheSilenceOut)
{
    paced = false;
    ASSERT_TRUE(StartWithRoms(*GetParam())) << last_error;
    Burst({ 0xc0, 0x10, 0xb0, 0x40, 0x7f, 0x90, 0x3c, 0x62, 0x80, 0x3c, 0x40 }); // held by the pedal alone
    ASSERT_NO_FATAL_FAILURE(FillQueue());
    Burst({ 0xb0, 0x40, 0x00 }); // lost
    EXPECT_EQ(overflow_count, 1);
    paced = true;
    for (int i = 0; i < 6250; i++) // 6 s
        Guest({ 0xb0, 0x01, uint8_t(i & 0x3f) });
    EXPECT_GT(Peak(0, Now()), 200) << "the note sounded";
    EXPECT_EQ(Peak(Now() - 0.5, Now()), 0) << "and was silenced while the guest went on";
    EXPECT_EQ(error_count, 0) << last_error;
}

// A file can be replaced after the settings chose it. The MU50 must then not
// run a firmware other than the one the settings, or the file's name, say.
TEST_F(DeviceRom, TheMu50RefusesAnotherVersionsProgramUnderTheChosenName)
{
    namespace fs = std::filesystem;
    const fs::path roms = fs::path(getenv("YAMAHA_ROM_DIR")) / "mu50";
    for (const auto *name : { "yamaha_mu50.bin", "xq057c0.ic18", "xq058c0.ic19" })
        if (!fs::exists(roms / name))
            GTEST_SKIP() << "YAMAHA_ROM_DIR/mu50 has no " << name;
    rom_files["mu50/xr174c0.ic7"] = roms / "yamaha_mu50.bin"; // v1.04 as v1.05
    rom_files["mu50/xq057c0.ic18"] = roms / "xq057c0.ic18";
    rom_files["mu50/xq058c0.ic19"] = roms / "xq058c0.ic19";
    for (const char *revision : { "v1.05", "" }) {
        SCOPED_TRACE(revision);
        rom_revision = revision;
        EXPECT_FALSE(Start(mu50_device));
        EXPECT_NE(last_error.find("xr174c0.ic7 is not the expected ROM file"), std::string::npos) << last_error;
        Stop();
    }
    // Under its own name the same file is v1.04, pinned or not.
    rom_files.erase("mu50/xr174c0.ic7");
    rom_files["mu50/yamaha_mu50.bin"] = roms / "yamaha_mu50.bin";
    for (const char *revision : { "v1.04", "" }) {
        SCOPED_TRACE(revision);
        rom_revision = revision;
        EXPECT_TRUE(Start(mu50_device)) << last_error;
        Stop();
    }
}

// XG master volume, a parameter change by System Exclusive.
TEST_F(DeviceRom, ASysExFromTheGuestChangesTheSound)
{
    ASSERT_TRUE(StartWithRoms());
    const int loud = NotePeak();
    Advance(1000000);
    Guest({ 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x04, 0x20, 0xf7 });
    Advance(100000);
    const int quiet = NotePeak();
    EXPECT_GT(loud, 200);
    EXPECT_GT(quiet, 0);
    EXPECT_LT(quiet, loud / 2);
}

TEST_F(DeviceRom, AllNotesOffFrom86BoxEndsAHeldNote)
{
    ASSERT_TRUE(StartWithRoms());
    Guest({ 0x90, 0x3c, 0x64, 0x40 }); // a chord under running status, cut short
    Advance(300000);
    EXPECT_GT(Peak(0, Now()), 200);
    midi_out_send_command(MIDI_CMD_ALL_NOTES_OFF); // waits for the guest's message to end
    Guest({ 0x64 });
    Advance(4000000);
    EXPECT_EQ(Peak(Now() - 1, Now()), 0);
    EXPECT_EQ(overflow_count, 0);
}

// A program resets its MIDI port in the middle of a SysEx while a note sounds.
// All notes off from 86Box's menu must still reach the board.
TEST_F(DeviceRom, AllNotesOffWorksAfterAPortResetInsideASysEx)
{
    for (const auto *device : { &db50xg_device, &db60xg_device }) {
        ASSERT_TRUE(StartWithRoms(*device)) << last_error;
        Guest({ 0xc0, 0x30, 0x90, 0x3c, 0x64 }); // strings, which sound for as long as the key is held
        Advance(300000);
        Guest({ 0xf0, 0x43, 0x10 });
        midi_reset();
        midi_out_send_command(MIDI_CMD_ALL_NOTES_OFF);
        Advance(4000000);
        EXPECT_GT(Peak(0, Now()), 200);
        EXPECT_EQ(Peak(Now() - 1, Now()), 0) << device->name;
        Stop();
        DeviceTest::SetUp();
    }
}

TEST_F(DeviceRom, RestartsInTheMiddleOfAGuestMessage)
{
    ASSERT_TRUE(StartWithRoms());
    Guest({ 0x90, 0x3c, 0x64, 0xf0, 0x43, 0x10 }); // a note left on and half a SysEx
    Stop();
    DeviceTest::SetUp();
    ASSERT_TRUE(StartWithRoms());
    Advance(200000);
    EXPECT_EQ(Peak(0, Now()), 0) << "the new board starts silent";
    EXPECT_GT(NotePeak(), 200);
    EXPECT_EQ(error_count, 0);
}

// Both boards' files have the same sizes; only the checksum tells them apart.
TEST_F(DeviceRom, RefusesTheOtherBoardsProgram)
{
    namespace fs = std::filesystem;
    const fs::path roms = getenv("YAMAHA_ROM_DIR");
    rom_files["db50xg/xr253a0.ic7"] = roms / "db60xg" / "xr560b0.ic7";
    rom_files["db50xg/xq730b0.ic9"] = roms / "db50xg" / "xq730b0.ic9";
    rom_files["db50xg/xq731b0.ic10"] = roms / "db50xg" / "xq731b0.ic10";
    EXPECT_FALSE(Start());
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("xr253a0.ic7 is not the expected ROM file"), std::string::npos) << last_error;
    EXPECT_EQ(midi_out, nullptr);
}

} // namespace

#endif
