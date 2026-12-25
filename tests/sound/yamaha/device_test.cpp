// The 86Box device for the Yamaha DB50XG and DB60XG (src/sound/midi_yamaha.cpp):
// when it renders, how it keeps the guest's MIDI stream and 86Box's own
// commands apart, and what it does when ROMs, queue space or the core fail.
//
// Built twice. yamaha_device_tests puts a stand-in in place of the synthesizer
// core, which records what the device does; it needs no ROMs.
// yamaha_device_rom_tests (REAL_CORE) runs the device on the real core: set
// YAMAHA_ROM_DIR to the folder that holds db50xg/ and db60xg/.
#include <gtest/gtest.h>

#include <cstdarg>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "../../../src/sound/midi_yamaha.cpp"

namespace {
std::map<std::string, std::vector<uint8_t>> rom_files; // what rom_fopen finds below roms/sound/yamaha/
std::string rom_folder;                                // the device's "ROM folder" setting
std::string rom_revision;                              // and its "Firmware" setting
int output_rate, output_samples, audio_buffers;
std::vector<int16_t> audio; // every block given to the mixer
int error_count, overflow_count;
std::string last_error;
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
    FILE *file = tmpfile();
    if (!file)
        return nullptr;
    fwrite(it->second.data(), 1, it->second.size(), file);
    rewind(file);
    return file;
}

void al_set_midi(int rate, int samples)
{
    output_rate    = rate;
    output_samples = samples;
}
void sound_give(const void *buffer, uint8_t src, int size)
{
    EXPECT_EQ(src, I_MIDI);
    EXPECT_EQ(size, output_samples);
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
        error_count = overflow_count = 0;
        last_error.clear();
        filter_midi   = nullptr;
        filter_midi_p = nullptr;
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

    // Time passes as in 86Box: a poll every 10 ms.
    void Advance(uint64_t microseconds)
    {
        const uint64_t end = tsc + microseconds;
        for (; next_poll <= end; next_poll += 10000) {
            tsc = next_poll;
            midi_poll();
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

// The stand-in does not check content: these hashes only tell the files apart.
constexpr char program50[] = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
constexpr char program60[] = "e0e1e2e3e4e5e6e7e8e9eaebecedeeeff0f1f2f3f4f5f6f7f8f9fafbfcfdfeff";
constexpr char wave1[]     = "1111111111111111111111111111111111111111111111111111111111111111";
constexpr char wave2[]     = "2222222222222222222222222222222222222222222222222222222222222222";
constexpr xg_rom_file db50xg_files[3] = { { "xr253a0.ic7", 8, program50 }, { "xq730b0.ic9", 16, wave1 }, { "xq731b0.ic10", 16, wave2 } };
constexpr xg_rom_file db60xg_files[3] = { { "xr560b0.ic7", 8, program60 }, { "xq730b0.ic9", 16, wave1 }, { "xq731b0.ic10", 16, wave2 } };
// Three firmware versions of the MU50, newest first.
constexpr const char *mu50_versions[] = { "v1.06", "v1.05", "v1.04" };
constexpr xg_rom_file mu50_files[3][3] = {
    { { "Yamaha MU50 (1.06) [27C4096].bin", 8, program60 }, { "xq057c0.ic18", 16, wave1 }, { "xq058c0.ic19", 16, wave2 } },
    { { "xr174c0.ic7", 8, program50 }, { "xq057c0.ic18", 16, wave1 }, { "xq058c0.ic19", 16, wave2 } },
    { { "yamaha_mu50.bin", 8, wave1 }, { "xq057c0.ic18", 16, wave1 }, { "xq058c0.ic19", 16, wave2 } },
};

} // namespace

struct xg_synth::impl { };

int         xg_versions(xg_model model) { return model == xg_model::mu50 ? 3 : 1; }
const char *xg_version_name(xg_model model, int version) { return model == xg_model::mu50 ? mu50_versions[version] : ""; }

std::span<const xg_rom_file, 3>
xg_rom_files(xg_model model, int version)
{
    if (model == xg_model::mu50)
        return mu50_files[version];
    return model == xg_model::db60xg ? db60xg_files : db50xg_files;
}

xg_synth::xg_synth(xg_model model, const std::array<std::vector<std::uint8_t>, 3> &roms, int version)
{
    const auto files = xg_rom_files(model, version);
    for (size_t i = 0; i < files.size(); i++)
        if (roms[i].size() != files[i].size)
            throw std::runtime_error(std::string(files[i].name) + " is not the expected ROM file");
    fake         = {};
    fake.model   = model;
    fake.program = roms[0][0];
    fake.version = version;
    ++fake.created;
}
xg_synth::~xg_synth() = default;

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
        for (const auto *device : { &db50xg_device, &db60xg_device })
            for (const auto &file : xg_rom_files(static_cast<xg_model>(device->local)))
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
    static std::vector<uint8_t> Joined(std::initializer_list<std::vector<uint8_t>> parts)
    {
        std::vector<uint8_t> all;
        for (const auto &part : parts)
            all.insert(all.end(), part.begin(), part.end());
        return all;
    }
    const std::vector<uint8_t> xg_on = { 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7 };
};

// The settings look for a board's files by content, so each file's name, size
// and hash must reach them as the core has them.
TEST_F(Device, ListsBothBoardsFilesForTheRomScan)
{
    auto sets = yamaha_rom_sets();
    ASSERT_EQ(sets.size(), 5u);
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

TEST_F(Device, AFullQueueLosesWholeMessagesAndTheNextOneIsComplete)
{
    ASSERT_TRUE(Start());
    fake.space = 2;
    Guest({ 0x90, 0x3c, 0x64 }); // room for two of its three bytes: the board gets none of it
    EXPECT_TRUE(fake.bytes.empty());
    fake.space = 100;
    Guest({ 0x3e, 0x64 }); // running status: the board must get the status byte
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x90, 0x3e, 0x64 }));

    midi_out_send_command(MIDI_CMD_XG_ON); // the guest's status byte has to be sent again after this
    fake.bytes.clear();
    fake.space = 2;
    Guest({ 0x40, 0x64 }); // two bytes from the guest, three for the board: no room
    EXPECT_TRUE(fake.bytes.empty());
    fake.space = 100;
    Guest({ 0x41, 0x64 });
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x90, 0x41, 0x64 }));

    // A SysEx has no known length. Room for its end mark is kept from its
    // start, so it can lose data but not its end, also when no room appears.
    fake.bytes.clear();
    fake.space = 3;
    Guest({ 0xf0, 0x43, 0x10, 0x4c, 0xf7 }); // room for the start, one data byte and the end
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0xf0, 0x43, 0xf7 }));
    EXPECT_EQ(fake.space, 0u);
    fake.space = 100;
    Guest({ 0x91, 0x40, 0x7f });
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0xf0, 0x43, 0xf7, 0x91, 0x40, 0x7f }));

    fake.bytes.clear();
    fake.space = 0;
    Guest({ 0x92, 0x40, 0x7f, 0x41, 0x7f }); // a message lost from its first byte, and the one after it
    fake.space = 100;
    Guest({ 0x42, 0x7f });
    EXPECT_EQ(fake.bytes, (std::vector<uint8_t> { 0x92, 0x42, 0x7f }));
    EXPECT_EQ(overflow_count, 1) << "reported once";
    EXPECT_EQ(error_count, 0);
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
    for (uint64_t opened : { 0, 5000, 9000 }) { // microseconds into the period
        SetUp();
        ASSERT_TRUE(Start());
        Advance(opened);
        Stop();
        ASSERT_TRUE(Start()); // the next poll is still due at 10 ms
        Guest({ 0x90, 0x3c, 0x64, 0x40, 0x64 });
        EXPECT_EQ(fake.byte_frames, (std::vector<size_t> { 14, 28, 42, 56, 70 })) << "opened at " << opened << " us";

        // The sound: silence up to the moment it opened, then every frame once and in order.
        Advance(20000);
        const size_t silent = 441 - (10000 - opened) * 441 / 10000;
        ASSERT_GE(audio.size(), (silent + 441) * 2);
        for (size_t frame = 0; frame < silent + 441; frame++)
            ASSERT_EQ(audio[frame * 2], frame < silent ? 0 : int(frame - silent)) << "frame " << frame << ", opened at " << opened << " us";
        Stop();
    }
}

TEST_F(Device, TheSoundCardsMidiVolumeApplies)
{
    ASSERT_TRUE(Start());
    static int calls;
    calls       = 0;
    filter_midi = [](int channel, double *sample, void *priv) {
        EXPECT_EQ(priv, &calls);
        EXPECT_EQ(channel, calls++ & 1);
        *sample *= channel ? 100.0 : 0.5; // the right channel clips
    };
    filter_midi_p = &calls;
    tsc           = 10000;
    midi_poll();
    EXPECT_EQ(calls, 882);
    EXPECT_EQ(audio[2 * 400], 200);
    EXPECT_EQ(audio[2 * 400 + 1], 32767);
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
        rom_folder = std::string(getenv("YAMAHA_ROM_DIR")) + "/" + device.internal_name;
        return Start(device);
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
    // A version is there with all three of its files: the wave ROMs can be missing too.
    const std::string        folder = std::string(getenv("YAMAHA_ROM_DIR")) + "/mu50/";
    std::vector<std::string> revisions;
    for (int version = 0; version < xg_versions(xg_model::mu50); version++) {
        const auto files = xg_rom_files(xg_model::mu50, version);
        if (std::all_of(files.begin(), files.end(), [&](const xg_rom_file &file) { return std::filesystem::exists(folder + file.name); }))
            revisions.push_back(xg_version_name(xg_model::mu50, version));
    }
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

// A file can be replaced after the settings chose it. The MU50 must then not
// run a firmware other than the one the settings, or the file's name, say.
TEST_F(DeviceRom, TheMu50RefusesAnotherVersionsProgramUnderTheChosenName)
{
    namespace fs = std::filesystem;
    const fs::path roms = fs::path(getenv("YAMAHA_ROM_DIR")) / "mu50";
    for (const auto *name : { "yamaha_mu50.bin", "xq057c0.ic18", "xq058c0.ic19" })
        if (!fs::exists(roms / name))
            GTEST_SKIP() << "YAMAHA_ROM_DIR/mu50 has no " << name;
    const fs::path mixed = fs::temp_directory_path() / ("yamaha-mu50-mixed-" + std::to_string(getpid()));
    fs::create_directories(mixed);
    fs::copy_file(roms / "yamaha_mu50.bin", mixed / "xr174c0.ic7", fs::copy_options::overwrite_existing); // v1.04 as v1.05
    fs::copy_file(roms / "xq057c0.ic18", mixed / "xq057c0.ic18", fs::copy_options::overwrite_existing);
    fs::copy_file(roms / "xq058c0.ic19", mixed / "xq058c0.ic19", fs::copy_options::overwrite_existing);
    rom_folder = mixed.string();
    for (const char *revision : { "v1.05", "" }) {
        SCOPED_TRACE(revision);
        rom_revision = revision;
        EXPECT_FALSE(Start(mu50_device));
        EXPECT_NE(last_error.find("xr174c0.ic7 is not the expected ROM file"), std::string::npos) << last_error;
        Stop();
    }
    // Under its own name the same file is v1.04, pinned or not.
    fs::rename(mixed / "xr174c0.ic7", mixed / "yamaha_mu50.bin");
    for (const char *revision : { "v1.04", "" }) {
        SCOPED_TRACE(revision);
        rom_revision = revision;
        EXPECT_TRUE(Start(mu50_device)) << last_error;
        Stop();
    }
    fs::remove_all(mixed);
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
    const fs::path mixed = fs::temp_directory_path() / ("yamaha_device_test_" + std::to_string(std::random_device {}()));
    fs::create_directory(mixed);
    fs::copy_file(roms / "db60xg" / "xr560b0.ic7", mixed / "xr253a0.ic7");
    fs::copy_file(roms / "db50xg" / "xq730b0.ic9", mixed / "xq730b0.ic9");
    fs::copy_file(roms / "db50xg" / "xq731b0.ic10", mixed / "xq731b0.ic10");
    rom_folder = mixed.string();
    EXPECT_FALSE(Start());
    fs::remove_all(mixed);
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("xr253a0.ic7 is not the expected ROM file"), std::string::npos) << last_error;
    EXPECT_EQ(midi_out, nullptr);
}

} // namespace

#endif
