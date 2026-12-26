#include <gtest/gtest.h>
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstring>
#include <cmath>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

#include "../../src/sound/midi_scc1.cpp"

extern "C" {
#include <86box/timer.h>
#include <86box/snd_mpu401.h>
}

namespace {
std::map<std::string, std::vector<uint8_t>> rom_files;
midi_device_t *output;
bool isa = true;
const char *rom_folder = "";
int output_rate, output_samples, audio_buffers;
int error_count, overflow_count;
std::string last_error, last_log;
bool capture_audio;
std::vector<int16_t> captured_audio;
const device_t *added_device;
int configured_base = 0x330, configured_irq = 2;
int busy_port, warning_count;
uint16_t installed_base;
uint8_t (*io_read)(uint16_t, void *);
void (*io_write)(uint16_t, uint8_t, void *);
void *io_priv;
}

extern "C" {
int machine;
static std::string nvr_file;
char *nvr_path(char *) { return nvr_file.data(); }
const device_t device_none = { .name = "None", .internal_name = "none" };
const device_t opl4_midi_device = { .name = "OPL4", .internal_name = "opl4" };
int device_available(const device_t *) { return 1; }
void device_close(const device_t *) { abort(); }
const char *device_get_internal_name(const device_t *dev) { return dev->internal_name; }
void sound_output_init(void) { abort(); }
void sound_output_close(void) { abort(); }
uint32_t plat_get_ticks(void) { return 0; }
void plat_delay_ms(uint32_t) { abort(); }

int ui_msgbox_header(int flags, char *, char *message)
{
    if (flags == MBX_WARNING) {
        ++warning_count;
        last_error = message;
        return 0;
    }
    EXPECT_TRUE(flags & MBX_ERROR);
    ++error_count;
    last_error = message;
    return 0;
}
const char *device_get_config_string(const char *name) { return !strcmp(name, "rom_path") ? rom_folder : nullptr; }
FILE *plat_fopen(const char *path, const char *mode) { return fopen(path, mode); }
FILE *rom_fopen(const char *path, char *)
{
    // Production rom_fopen searches configured ROM roots only for this prefix.
    constexpr char prefix[] = "roms/sound/roland/scc1/";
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
int machine_has_bus(int, uintptr_t bus) { return isa ? !!(bus & MACHINE_BUS_ISA) : !!(bus & MACHINE_BUS_MCA); }
void (pclog)(const char *, ...) {}
void always_log(const char *format, ...)
{
    char line[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    last_log = line;
    if (strstr(format, "overflow"))
        ++overflow_count;
}
void al_set_midi(int rate, int samples) { output_rate = rate; output_samples = samples; }
void sound_give(const void *buffer, uint8_t src, int size)
{
    EXPECT_EQ(src, I_MIDI);
    EXPECT_EQ(size, output_samples);
    ++audio_buffers;
    if (capture_audio) {
        const auto *samples = static_cast<const int16_t *>(buffer);
        captured_audio.insert(captured_audio.end(), samples, samples + size);
    }
}
void *device_add(const device_t *device) { added_device = device; return nullptr; }
int device_get_config_int(const char *name) { return !strcmp(name, "irq") ? configured_irq : 0; }
int device_get_config_hex16(const char *) { return configured_base; }
uint64_t TIMER_USEC = 1ULL << 32, tsc;
int timer_cb_active;
uint128_t timer_cb_ts;
void fatal(const char *, ...) { abort(); }
void timer_on_auto(pc_timer_t *, double) { abort(); }
void timer_stop(pc_timer_t *timer) { timer_disable(timer); }
void picint_common(uint16_t, int, int, uint8_t *) {}
void timer_enable(pc_timer_t *timer) { timer->flags |= TIMER_ENABLED; }
void timer_disable(pc_timer_t *timer) { timer->flags &= ~TIMER_ENABLED; }
void timer_add(pc_timer_t *timer, void (*callback)(void *), void *priv, int)
{
    timer->callback = callback;
    timer->priv = priv;
}
uint8_t mca_add(uint8_t (*)(uint16_t, void *), void (*)(uint16_t, uint8_t, void *),
                uint8_t (*)(void *), void (*)(void *), void *) { return 0; }
void io_watch_conflict(uint16_t base, uint16_t size, void (*notify)(uint16_t))
{
    EXPECT_EQ(base, installed_base);
    if (busy_port >= base && busy_port < base + size)
        notify(base);
}
void io_sethandler(uint16_t base, uint16_t size,
                   uint8_t (*read)(uint16_t, void *), uint16_t (*)(uint16_t, void *), uint32_t (*)(uint16_t, void *),
                   void (*write)(uint16_t, uint8_t, void *), void (*)(uint16_t, uint16_t, void *),
                   void (*)(uint16_t, uint32_t, void *), void *priv)
{
    if (size == 2) {
        installed_base = base;
        io_read = read;
        io_write = write;
        io_priv = priv;
    }
}
void io_removehandler(uint16_t, uint16_t,
                      uint8_t (*)(uint16_t, void *), uint16_t (*)(uint16_t, void *), uint32_t (*)(uint16_t, void *),
                      void (*)(uint16_t, uint8_t, void *), void (*)(uint16_t, uint16_t, void *),
                      void (*)(uint16_t, uint32_t, void *), void *) {}

}

class SCC1 : public testing::Test {
protected:
    void SetUp() override
    {
        tsc = timer_cb_ts = 0;
        timer_cb_active = 0;
        isa = true;
        error_count = overflow_count = 0;
        warning_count = busy_port = 0;
        last_error.clear();
        output = nullptr;
        audio_buffers = 0;
        capture_audio = false;
        captured_audio.clear();
        added_device = nullptr;
        mpu401_standalone_enable = 0;
        char name[] = "scc1";
        midi_output_device_current = midi_out_device_get_from_internal_name(name);
        rom_folder = "";
        configured_base = 0x330;
        configured_irq = 2;
        for (const auto &rom : scc1_roms)
            rom_files[rom.path].assign(rom.size, 0);
        // Synthetic H8 firmware: reset at 0x100, then BRA to itself.
        auto &mcu = rom_files[scc1_roms[0].path];
        mcu[2] = 1;
        mcu[0x100] = 0x20;
        mcu[0x101] = 0xfe;
    }
    void *StartSynthetic()
    {
        auto dev = std::make_unique<roland_t>();
        if (!roland_load_roms(*dev))
            return nullptr;
        auto *started = roland_start(std::move(dev));
        output = midi_out->m_out_device;
        return started;
    }
    void TearDown() override
    {
        midi_in = nullptr;
        if (synth)
            scc1_device.close(synth);
        midi_out_close();
        output = nullptr;
        rom_files.clear();
    }
};

TEST_F(SCC1, RequiresEveryRomAtExactSize)
{
    roland_t dev;
    ASSERT_TRUE(roland_load_roms(dev));
    for (const auto &rom : scc1_roms) {
        auto &data = rom_files[rom.path];
        data.pop_back();
        EXPECT_FALSE(roland_load_roms(dev));
        EXPECT_EQ(scc1_device.init(&scc1_device), nullptr);
        data.resize(rom.size + 1);
        EXPECT_FALSE(roland_load_roms(dev));
        data.resize(rom.size);
    }
    rom_files.erase(scc1_roms[0].path);
    EXPECT_FALSE(roland_load_roms(dev));
}

TEST_F(SCC1, RejectsMachinesWithoutISA)
{
    isa = false;
    EXPECT_EQ(scc1_device.init(&scc1_device), nullptr);
    mpu401_device_add();
    EXPECT_EQ(added_device, nullptr);
}

TEST_F(SCC1, StartsAndReopensStereoOutput)
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        ASSERT_NE(StartSynthetic(), nullptr);
        ASSERT_NE(output, nullptr);
        EXPECT_EQ(output_rate, 64000);
        EXPECT_EQ(output_samples, 1280);
        // 29 slots plus one overhead slot, with 2x oversampling: 64 kHz.
        PCM_Write(synth->emu.GetPCM(), 0x3d, 28);
        PCM_Write(synth->emu.GetPCM(), 0x3c, 0x40);
        auto cycles = synth->emu.GetMCU().cycles;
        audio_buffers = 0;
        output->poll();
        EXPECT_LE(synth->emu.GetMCU().cycles - cycles, 240000u);
        EXPECT_GE(synth->emu.GetMCU().cycles - cycles, 239000u);
        EXPECT_EQ(synth->samples, 640u);
        EXPECT_EQ(audio_buffers, 1);
        scc1_device.close(synth);
        midi_out_close();
        output = nullptr;
    }
}

TEST_F(SCC1, PassesRawMidiAndDoesNotOverwriteFullUART)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    const uint8_t message[] = {0x90, 60, 100, 61, 100, 0xf8, 0xf0, 0x41, 0xf7};
    auto &mcu = synth->emu.GetMCU();
    for (auto byte : message)
        EXPECT_EQ(output->write(byte), 1);
    EXPECT_EQ(mcu.uart_write_ptr, sizeof(message));
    EXPECT_EQ(memcmp(mcu.uart_buffer, message, sizeof(message)), 0);
    for (unsigned i = sizeof(message); i < uart_buffer_size - 1; ++i)
        output->write(0x55);
    output->write(0xaa);
    EXPECT_EQ(mcu.uart_write_ptr, uart_buffer_size - 1);
    EXPECT_EQ(mcu.uart_buffer[0], 0x90);
    EXPECT_EQ(overflow_count, 1);
    output->write(0xbb);
    EXPECT_EQ(overflow_count, 1);
    mcu.uart_read_ptr = 1;
    output->write(0xcc);
    EXPECT_EQ(mcu.uart_buffer[uart_buffer_size - 1], 0xcc);
}

TEST_F(SCC1, EnablingTransmitInterruptWithEmptyRegisterRequestsService)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    auto &mcu = synth->emu.GetMCU();
    ASSERT_TRUE(mcu.dev_register[DEV_SSR] & 0x80);
    MCU_Write(mcu, 0xff80 + DEV_SCR, 0xfc);
    EXPECT_TRUE(mcu.interrupt_pending.Contains(INTERRUPT_SOURCE_UART_TX));
    MCU_Write(mcu, 0xff80 + DEV_SCR, 0x7c);
    EXPECT_FALSE(mcu.interrupt_pending.Contains(INTERRUPT_SOURCE_UART_TX));
}

TEST_F(SCC1, HostQueueDropsOnlyWholeMessagesAndReportsOverflowOnce)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    output->write(0xf0);
    uint8_t msg[] = {0xb0, 123, 0};
    for (unsigned i = 0; i < uart_buffer_size / 3 + 3; ++i)
        output->play_msg(msg);
    EXPECT_EQ(overflow_count, 1);
    EXPECT_EQ(synth->host_len, 3 * ((uart_buffer_size - 1) / 3));
    EXPECT_EQ(synth->emu.GetMCU().uart_write_ptr, 1u);
}

TEST_F(SCC1, AcceptsHostMidiCommands)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    uint8_t msg[] = {0xb0, 123, 0, 0};
    uint8_t reset[] = {0xf0, 0x41, 0xf7};
    output->play_msg(msg);
    output->play_sysex(reset, sizeof(reset));
    auto &mcu = synth->emu.GetMCU();
    ASSERT_EQ(mcu.uart_write_ptr, 6u);
    EXPECT_EQ(memcmp(mcu.uart_buffer, msg, 3), 0);
    EXPECT_EQ(memcmp(mcu.uart_buffer + 3, reset, sizeof(reset)), 0);
}

TEST_F(SCC1, HostCommandsWaitForGuestMessagesAndRestoreRunningStatus)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    auto &mcu = synth->emu.GetMCU();
    uint8_t off[] = {0xb0, 123, 0}, reset[] = {0xf0, 0x41, 0xf7}, clock[] = {0xf8};
    output->write(0x90);
    output->write(60);
    output->play_msg(off);
    output->play_msg(clock);
    EXPECT_EQ(mcu.uart_write_ptr, 3u);
    output->write(100);
    output->write(0xf8);
    output->write(61);
    output->play_sysex(reset, sizeof(reset));
    output->write(101);
    output->write(62);
    output->write(102);
    output->play_msg(off);
    output->write(0xc1); // Explicit status supersedes the interrupted running status.
    output->write(2);
    output->play_msg(off);
    output->write(3);
    const uint8_t expected[] = {0x90, 60, 0xf8, 100, 0xb0, 123, 0, 0xf8,
                                0x90, 61, 101, 0xf0, 0x41, 0xf7, 0x90, 62, 102,
                                0xb0, 123, 0, 0xc1, 2, 0xb0, 123, 0, 0xc1, 3};
    ASSERT_EQ(mcu.uart_write_ptr, sizeof(expected));
    EXPECT_EQ(memcmp(mcu.uart_buffer, expected, sizeof(expected)), 0);
}

TEST_F(SCC1, HostCommandsDoNotSplitSysExOrSystemCommon)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    auto &mcu = synth->emu.GetMCU();
    uint8_t off[] = {0xb0, 123, 0}, reset[] = {0xf0, 0x41, 0xf7};
    output->write(0xf0);
    output->write(0x7d);
    output->play_sysex(reset, sizeof(reset));
    output->write(0xf8);
    output->play_msg(off);
    output->write(1);
    EXPECT_EQ(mcu.uart_write_ptr, 4u);
    output->write(0xf7);
    output->write(0xf2);
    output->play_msg(off);
    output->write(2);
    output->write(3);
    const uint8_t expected[] = {0xf0, 0x7d, 0xf8, 1, 0xf7, 0xf0, 0x41, 0xf7,
                                0xb0, 123, 0, 0xf2, 2, 3, 0xb0, 123, 0};
    ASSERT_EQ(mcu.uart_write_ptr, sizeof(expected));
    EXPECT_EQ(memcmp(mcu.uart_buffer, expected, sizeof(expected)), 0);
}

TEST_F(SCC1, HostMessagesAreNeverTruncatedAtUartCapacity)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    auto &mcu = synth->emu.GetMCU();
    uint8_t off[] = {0xb0, 123, 0};
    mcu.uart_write_ptr = uart_buffer_size - 3;
    output->play_msg(off);
    EXPECT_EQ(mcu.uart_write_ptr, uart_buffer_size - 3);
    mcu.uart_read_ptr = 1;
    output->poll();
    EXPECT_EQ(mcu.uart_write_ptr, 0u);
    EXPECT_EQ(memcmp(mcu.uart_buffer + uart_buffer_size - 3, off, 3), 0);
}

// Payload-only checks drain the production transmitter without advancing other devices.
static void drain(mpu_t *mpu)
{
    auto &timer = mpu->tx.timer;
    while (timer_is_enabled(&timer)) {
        timer_disable(&timer);
        timer.callback(timer.priv);
    }
}

TEST_F(SCC1, TransmitterPacesBytesBackpressuresAndCancelsPendingDataOnReset)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    PCM_Write(synth->emu.GetPCM(), 0x3d, 28);
    PCM_Write(synth->emu.GetPCM(), 0x3c, 0x40);
    mpu_t mpu{};
    mpu401_init(&mpu, 0x330, 2, M_INTELLIGENT, 0);
    io_write(0x331, 0x3f, io_priv);
    ASSERT_EQ(io_read(0x330, io_priv), MSG_MPU_ACK);
    auto &mcu = synth->emu.GetMCU();
    const auto start = mcu.uart_write_ptr;
    for (int i = 0; i < 258; ++i)
        io_write(0x330, 0xf8, io_priv);
    EXPECT_TRUE(io_read(0x331, io_priv) & 0x40);
    io_write(0x330, 0xfa, io_priv);
    EXPECT_EQ(mpu.tx.count, 258u);
    EXPECT_EQ(mcu.uart_write_ptr, start);
    auto &timer = mpu.tx.timer;
    timer_cb_active = 1;
    tsc = 30000; // The CPU has run past the deadlines of these timer callbacks.
    for (unsigned i = 1; i <= 64; ++i) {
        const auto us = i * MIDI_BYTE_US;
        if (us / 10000 != (us - MIDI_BYTE_US) / 10000) {
            timer_cb_ts = (us / 10000) * 10000 * TIMER_USEC;
            output->poll();
            EXPECT_EQ(synth->samples, us / 10000 * 640u);
        }
        ASSERT_TRUE(timer_is_enabled(&timer));
        ASSERT_EQ(timer.ts_integer, i * 320u);
        timer_cb_ts = ((uint128_t) timer.ts_integer << 32) | timer.ts_frac;
        timer_disable(&timer);
        timer.callback(timer.priv);
        EXPECT_EQ(mcu.uart_write_ptr, start + i);
        EXPECT_EQ(mcu.uart_buffer[start + i - 1], 0xf8);
        EXPECT_FALSE(io_read(0x331, io_priv) & 0x40);
        const auto target = us * 64 / 1000;
        EXPECT_GE(synth->samples, target);
        EXPECT_LE(synth->samples, target + 1);
    }
    timer_cb_ts = 30000 * TIMER_USEC;
    output->poll();
    EXPECT_EQ(synth->samples, 1920u);
    EXPECT_EQ(audio_buffers, 3);
    io_write(0x331, 0xff, io_priv);
    EXPECT_FALSE(timer_is_enabled(&timer));
    EXPECT_EQ(mpu.tx.count, 0u);
    EXPECT_EQ(mpu.mode, M_INTELLIGENT);
    EXPECT_EQ(mcu.uart_write_ptr, start + 64 + 16 * 3); // Only reset's All Notes Off.
}

TEST_F(SCC1, ForcesIndependentMPUAndPreservesOtherBackends)
{
    const int scc1_output = midi_output_device_current;
    for (int enabled : {0, 1}) {
        midi_output_device_current = scc1_output;
        mpu401_standalone_enable = enabled;
        mpu401_device_add();
        EXPECT_EQ(added_device, &scc1_mpu401_device);
        EXPECT_EQ(mpu401_standalone_enable, enabled);

        midi_output_device_current = 0;
        added_device = nullptr;
        mpu401_device_add();
        EXPECT_EQ(added_device, enabled ? &mpu401_device : nullptr);
    }
    isa = false;
    mpu401_device_add();
    EXPECT_EQ(added_device, &mpu401_mca_device);
}

TEST_F(SCC1, ExposesOnlyDocumentedJumpers)
{
    const auto *config = scc1_mpu401_device.config;
    EXPECT_EQ(config[0].default_int, 0x330);
    EXPECT_EQ(config[1].default_int, 2);
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(config[0].selection[i].value, 0x330 + 2 * i);
    EXPECT_STREQ(config[0].selection[4].description, "");
    for (int i = 0; i < 6; ++i)
        EXPECT_EQ(config[1].selection[i].value, 2 + i);
    EXPECT_STREQ(config[1].selection[6].description, "");
}

TEST_F(SCC1, EveryJumperCombinationSupportsIntelligentAndUARTCommands)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    for (configured_base = 0x330; configured_base <= 0x336; configured_base += 2) {
        for (configured_irq = 2; configured_irq <= 7; ++configured_irq) {
            auto *mpu = static_cast<mpu_t *>(scc1_mpu401_device.init(&scc1_mpu401_device));
            ASSERT_NE(mpu, nullptr);
            EXPECT_EQ(installed_base, configured_base);
            EXPECT_EQ(mpu->irq, configured_irq);
            EXPECT_EQ(mpu->mode, M_INTELLIGENT);
            io_write(installed_base + 1, 0xac, io_priv);
            EXPECT_EQ(io_read(installed_base, io_priv), MSG_MPU_ACK);
            EXPECT_EQ(io_read(installed_base, io_priv), MPU401_VERSION);
            io_write(installed_base + 1, 0x3f, io_priv);
            EXPECT_EQ(io_read(installed_base, io_priv), MSG_MPU_ACK);
            EXPECT_EQ(mpu->mode, M_UART);
            auto &mcu = synth->emu.GetMCU();
            auto start = mcu.uart_write_ptr;
            io_write(installed_base, 0x90, io_priv);
            io_write(installed_base, 60, io_priv);
            io_write(installed_base, 100, io_priv);
            drain(mpu);
            EXPECT_EQ(mcu.uart_write_ptr, (start + 3) % uart_buffer_size);
            EXPECT_EQ(mcu.uart_buffer[start], 0x90);
            scc1_mpu401_device.close(mpu);
        }
    }
}

static void command(uint8_t cmd, std::initializer_list<uint8_t> data = {})
{
    io_write(installed_base + 1, cmd, io_priv);
    ASSERT_EQ(io_read(installed_base, io_priv), MSG_MPU_ACK);
    for (auto byte : data)
        io_write(installed_base, byte, io_priv);
    drain(static_cast<mpu_t *>(io_priv));
}

TEST_F(SCC1, TransportCommandsSendAndRememberTheSameByte)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    midi_t input{};
    input.midi_realtime = 1;
    midi_in = &input;
    mpu_t mpu{};
    mpu401_init(&mpu, 0x330, 2, M_INTELLIGENT, 0);
    auto &mcu = synth->emu.GetMCU();
    const auto start = mcu.uart_write_ptr;
    command(0x02);
    EXPECT_EQ(mpu.state.last_rtcmd, 0xfa);
    mpu.clock.measure_counter = 12;
    command(0x01);
    mpu.clock.measure_counter = 0;
    command(0x03);
    EXPECT_EQ(mpu.state.last_rtcmd, 0xfb);
    EXPECT_EQ(mpu.clock.measure_counter, 12);
    command(0x20);
    EXPECT_EQ(mpu.state.rec, M_RECON);
    const uint8_t expected[] = {0xfa, 0xfc, 0xfb};
    ASSERT_EQ(mcu.uart_write_ptr, start + sizeof(expected));
    EXPECT_EQ(memcmp(mcu.uart_buffer + start, expected, sizeof(expected)), 0);
    EXPECT_EQ(io_read(installed_base, io_priv), 0); // Initial recording counter.
    mpu.clock.rec_counter = 42;
    command(0x15);
    EXPECT_EQ(io_read(installed_base, io_priv), 42);
    EXPECT_EQ(io_read(installed_base, io_priv), MSG_MPU_END);
    EXPECT_FALSE(mpu.queue_used);
}

TEST_F(SCC1, ExternalTransportControlsPlaybackAndRecordingOnce)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    midi_t input{};
    input.midi_realtime = 1;
    midi_in = &input;
    mpu_t mpu{};
    mpu401_init(&mpu, 0x330, 2, M_INTELLIGENT, 0);
    auto &mcu = synth->emu.GetMCU();
    command(0x30); // Disable All Notes Off to isolate transport bytes.
    command(0x20);
    ASSERT_EQ(mpu.state.rec, M_RECSTB);
    const auto transport = [&](uint8_t byte, bool forward) {
        const auto start = mcu.uart_write_ptr;
        MPU401_InputMsg(&mpu, &byte, 1);
        drain(&mpu);
        EXPECT_EQ(mcu.uart_write_ptr, start + forward);
        if (forward) {
            EXPECT_EQ(mcu.uart_buffer[start], byte);
        }
        // MIDI input packet only, with no extra command acknowledgement or recording reply.
        EXPECT_EQ(io_read(installed_base, io_priv), 0xff);
        EXPECT_EQ(io_read(installed_base, io_priv), byte);
        EXPECT_FALSE(mpu.queue_used);
        EXPECT_FALSE(mpu.state.block_ack);
    };
    transport(0xfa, true);
    EXPECT_TRUE(mpu.state.playing);
    EXPECT_EQ(mpu.state.rec, M_RECON);
    EXPECT_TRUE(timer_is_enabled(&mpu.mpu401_event_callback));
    transport(0xfc, true);
    EXPECT_FALSE(mpu.state.playing);
    EXPECT_EQ(mpu.state.rec, M_RECOFF);
    EXPECT_FALSE(timer_is_enabled(&mpu.mpu401_event_callback));
    transport(0xfb, true);
    EXPECT_TRUE(mpu.state.playing);
    EXPECT_EQ(mpu.state.last_rtcmd, 0xfb);
    command(0x90); // Ignore external transport.
    transport(0xfc, false);
    EXPECT_TRUE(mpu.state.playing);
    command(0x91);
    command(0x32); // Stop locally without forwarding.
    command(0x95); // The clock to the host runs independently of playback.
    transport(0xfc, false);
    EXPECT_FALSE(mpu.state.playing);
    EXPECT_TRUE(timer_is_enabled(&mpu.mpu401_event_callback));
    command(0x94);
    EXPECT_FALSE(timer_is_enabled(&mpu.mpu401_event_callback));
}

TEST_F(SCC1, RealtimeInputPreservesEachPortsRunningStatus)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    mpu_t first{}, second{};
    mpu401_init(&first, 0x330, 2, M_INTELLIGENT, 0);
    mpu401_init(&second, 0x332, 3, M_INTELLIGENT, 0);
    uint8_t on[] = {0x90, 60, 100}, program[] = {0xc1, 1}, start = 0xfa, next[] = {61, 90};
    MPU401_InputMsg(&first, on, sizeof(on));
    MPU401_InputMsg(&second, program, sizeof(program));
    MPU401_InputMsg(&first, &start, 1);
    auto &mcu = synth->emu.GetMCU();
    const auto pos = mcu.uart_write_ptr;
    MPU401_InputMsg(&first, next, sizeof(next));
    drain(&first);
    EXPECT_EQ(next[0], 61);
    EXPECT_EQ(next[1], 90);
    const uint8_t expected[] = {0x90, 61, 90};
    ASSERT_EQ(mcu.uart_write_ptr, pos + sizeof(expected));
    EXPECT_EQ(memcmp(mcu.uart_buffer + pos, expected, sizeof(expected)), 0);
    mpu401_reset(&first);
    EXPECT_EQ(first.state.input_status, 0);
}

TEST_F(SCC1, RetriggersOnlyHeldNotesAndReleasesZeroVelocity)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    mpu_t mpu{};
    mpu401_init(&mpu, 0x330, 2, M_INTELLIGENT, 0);
    auto &mcu = synth->emu.GetMCU();
    const auto start = mcu.uart_write_ptr;
    command(0xd0, {0x90, 63, 100});
    command(0xd0, {0x90, 63, 90});
    command(0xd0, {0x90, 63, 0});
    command(0xd0, {0x90, 63, 80});
    command(0xd0, {0x80, 63, 64});
    const uint8_t expected[] = {0x90, 63, 100, 0x80, 63, 0, 0x90, 63, 90,
                                0x90, 63, 0, 0x90, 63, 80, 0x80, 63, 64};
    ASSERT_EQ(mcu.uart_write_ptr, start + sizeof(expected));
    EXPECT_EQ(memcmp(mcu.uart_buffer + start, expected, sizeof(expected)), 0);
}

TEST_F(SCC1, MidiInputAndTrackReleaseTheirOwnNotes)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    mpu_t mpu{};
    mpu401_init(&mpu, 0x330, 2, M_INTELLIGENT, 0);
    auto &mcu = synth->emu.GetMCU();
    uint8_t on[] = {0x90, 60, 80}, off[] = {0x90, 60, 0};
    command(0xd0, {0x90, 60, 100});
    MPU401_InputMsg(&mpu, on, sizeof(on));
    drain(&mpu);
    auto start = mcu.uart_write_ptr;
    MPU401_InputMsg(&mpu, off, sizeof(off));
    drain(&mpu);
    EXPECT_EQ(mcu.uart_write_ptr, start);
    command(0xd0, {0x80, 60, 64});
    EXPECT_EQ(mcu.uart_write_ptr, start + 3);
    MPU401_InputMsg(&mpu, on, sizeof(on));
    command(0xd0, {0x90, 60, 100});
    start = mcu.uart_write_ptr;
    command(0xd0, {0x90, 60, 0});
    EXPECT_EQ(mcu.uart_write_ptr, start);
    MPU401_InputMsg(&mpu, off, sizeof(off));
    drain(&mpu);
    EXPECT_EQ(mcu.uart_write_ptr, start + 3);

    command(0xd0, {0x90, 60, 100});
    MPU401_InputMsg(&mpu, on, sizeof(on));
    drain(&mpu);
    start = mcu.uart_write_ptr;
    uint8_t allOff[] = {0xb0, 123, 0};
    MPU401_InputMsg(&mpu, allOff, sizeof(allOff));
    drain(&mpu);
    EXPECT_EQ(mcu.uart_write_ptr, start);
    command(0xd0, {0x80, 60, 64});
    EXPECT_EQ(mcu.uart_write_ptr, start + 3);
}

TEST_F(SCC1, ResetCancelsTrackAndClearsHeldKeys)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    mpu_t mpu{};
    mpu401_init(&mpu, 0x330, 2, M_INTELLIGENT, 0);
    command(0xd0, {0x90, 60, 100});
    uint8_t on[] = {0x90, 61, 80};
    MPU401_InputMsg(&mpu, on, sizeof(on));
    command(0xec, {1});
    command(0xb8);
    command(0x0a);
    mpu.mpu401_event_callback.callback(&mpu);
    ASSERT_EQ(io_read(installed_base, io_priv), 0xf0);
    io_write(installed_base, 0, io_priv);
    command(0xff);
    EXPECT_FALSE(mpu.state.track_req);
    EXPECT_FALSE(mpu.state.send_now);
    EXPECT_FALSE(timer_is_enabled(&mpu.mpu401_eoi_callback));
    EXPECT_EQ(mpu.chanref[0].key[1], 0u);
    EXPECT_EQ(mpu.inputref[0].key[1], 0u);
    auto &mcu = synth->emu.GetMCU();
    const auto start = mcu.uart_write_ptr;
    command(0xdf, {0xf0, 0x7d, 1, 0xf7});
    EXPECT_EQ(mcu.uart_write_ptr, start + 4);
}

TEST_F(SCC1, TempoRepliesAreDataAndRespectClockLimits)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    for (const auto *device : {&mpu401_device, &scc1_mpu401_device}) {
        std::unique_ptr<mpu_t, void (*)(void *)> mpu(
            static_cast<mpu_t *>(device->init(device)), device->close);
        ASSERT_NE(mpu, nullptr);
        const int limit = device == &scc1_mpu401_device ? 240 : 208;
        for (int bpm : {0, 120, 255, 120, 208, 230, 240, 241, 249, 250}) {
            command(0xe0, {static_cast<uint8_t>(bpm)});
            command(0xaf);
            const int expected = std::clamp(bpm, 8, 250);
            EXPECT_EQ(io_read(installed_base, io_priv), expected);
            EXPECT_EQ(mpu->clock.freq, 120 * std::min(expected, limit));
            EXPECT_FALSE(mpu->state.track_req);
            EXPECT_FALSE(mpu->state.cond_req);
            auto &mcu = synth->emu.GetMCU();
            const auto start = mcu.uart_write_ptr;
            command(0xdf, {0xf0, 0x7d, 1, 0xf7});
            EXPECT_EQ(mcu.uart_write_ptr, start + 4);
        }
        command(0xe0, {120});
        command(0x0a);
        command(0xe1, {32});
        EXPECT_EQ(timer_get_remaining_us(&mpu->mpu401_event_callback), 8333u);
        command(0xb1);
        EXPECT_EQ(mpu->clock.freq, 14400);
        EXPECT_EQ(timer_get_remaining_us(&mpu->mpu401_event_callback), 4166u);
    }
}

TEST_F(SCC1, TrackRejectsMissingStatusAndIgnoresTrailingData)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    std::unique_ptr<mpu_t, void (*)(void *)> mpu(
        static_cast<mpu_t *>(scc1_mpu401_device.init(&scc1_mpu401_device)), scc1_mpu401_device.close);
    ASSERT_NE(mpu, nullptr);
    auto &mcu = synth->emu.GetMCU();
    const auto start = mcu.uart_write_ptr;
    const auto data = [](uint8_t byte) { io_write(installed_base, byte, io_priv); };
    command(0xec, {1}); // Enable track 0.
    command(0xb8);
    command(0x0a);
    const auto request = [&]() {
        mpu->mpu401_event_callback.callback(mpu.get());
        EXPECT_EQ(io_read(installed_base, io_priv), 0xf0);
        data(1); // Play on the next tick.
    };
    request();
    data(60); // Running status without a preceding channel message.
    ASSERT_FALSE(mpu->state.track_req);
    EXPECT_EQ(mpu->playbuf[0].vlength, 0);
    request();
    EXPECT_EQ(mcu.uart_write_ptr, start);
    data(0x94);
    data(60);
    data(100);
    data(42); // No new request yet.
    ASSERT_EQ(mpu->playbuf[0].vlength, 3);
    request();
    data(61);
    data(90);
    request();
    data(0xc4);
    data(19);
    request();
    data(20);
    request();
    const uint8_t expected[] = {0x94, 60, 100, 0x94, 61, 90, 0xc4, 19, 0xc4, 20};
    drain(mpu.get());
    ASSERT_EQ(mcu.uart_write_ptr, start + sizeof(expected));
    EXPECT_EQ(memcmp(mcu.uart_buffer + start, expected, sizeof(expected)), 0);
}

TEST_F(SCC1, ConductorAcceptsConsecutiveSysExBeforeTempo)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    auto *mpu = static_cast<mpu_t *>(scc1_mpu401_device.init(&scc1_mpu401_device));
    ASSERT_NE(mpu, nullptr);
    auto &mcu = synth->emu.GetMCU();
    const auto start = mcu.uart_write_ptr;
    const auto data = [](uint8_t byte) { io_write(installed_base, byte, io_priv); };
    for (auto cmd : {0xc5, 0x8f, 0xb8, 0x0a})
        command(cmd);
    mpu->mpu401_event_callback.callback(mpu);
    EXPECT_EQ(io_read(installed_base, io_priv), MSG_MPU_COMMAND_REQ);
    const auto conductor = [&](uint8_t command) {
        data(0);
        data(command);
        if (command == 0xe0)
            data(230);
        data(42); // Extra data must not extend a completed command.
        EXPECT_EQ(mpu->state.data_onoff, -1);
        auto &timer = mpu->mpu401_eoi_callback;
        EXPECT_TRUE(timer_is_enabled(&timer));
        timer_disable(&timer);
        timer.callback(mpu);
        EXPECT_EQ(io_read(installed_base, io_priv), MSG_MPU_COMMAND_REQ);
    };
    const uint8_t messages[] = {0xf0, 0x7d, 1, 0xf7, 0xf0, 0x7d, 2, 0xf7};
    for (auto byte : messages) {
        if (byte == 0xf0)
            conductor(0xdf);
        data(byte);
    }
    conductor(0xe0);
    drain(mpu);
    EXPECT_EQ(mcu.uart_write_ptr, start + sizeof(messages));
    EXPECT_EQ(memcmp(mcu.uart_buffer + start, messages, sizeof(messages)), 0);
    EXPECT_EQ(mpu->clock.freq, 120 * 230);
    scc1_mpu401_device.close(mpu);
}

TEST_F(SCC1, WarnsOnEitherOccupiedPortWithoutChangingJumpers)
{
    configured_base = 0x332;
    for (const auto *device : {&mpu401_device, &scc1_mpu401_device}) {
        for (int port : {0x331, 0x332, 0x333, 0x334}) {
            busy_port = port;
            warning_count = 0;
            auto *mpu = device->init(device);
            ASSERT_NE(mpu, nullptr);
            EXPECT_EQ(installed_base, configured_base);
            EXPECT_EQ(warning_count, port == 0x332 || port == 0x333);
            if (warning_count) {
                EXPECT_NE(last_error.find("332h-333h"), std::string::npos);
            }
            device->close(mpu);
        }
    }
}

TEST_F(SCC1, InvalidJumpersFallBackToFactoryDefaults)
{
    for (int base : {0, 0x331, 0x338, 0x220}) {
        configured_base = base;
        configured_irq = 9;
        auto *mpu = static_cast<mpu_t *>(scc1_mpu401_device.init(&scc1_mpu401_device));
        ASSERT_NE(mpu, nullptr);
        EXPECT_EQ(installed_base, 0x330);
        EXPECT_EQ(mpu->irq, 2);
        scc1_mpu401_device.close(mpu);
    }
}

TEST_F(SCC1, RejectsUnknownFirmwareBeforeExecutingIt)
{
    EXPECT_EQ(scc1_device.available, nullptr);
    EXPECT_EQ(scc1_device.init(&scc1_device), nullptr);
    EXPECT_EQ(midi_out, nullptr);
}

TEST_F(SCC1, CoreDiagnosticsUseHostLog)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    last_log.clear();
    Diag_Printf(Diag_Category::Debug, "ignored");
    EXPECT_TRUE(last_log.empty());
    Diag_Printf(Diag_Category::Warning, "value %d", 7);
    EXPECT_EQ(last_log, "Nuked-SC55 [Warning] value 7");
    Diag_Printf(Diag_Category::Error, "%s", "100% failure");
    EXPECT_EQ(last_log, "Nuked-SC55 [Error] 100% failure");
    Diag_Printf(Diag_Category::Error, "%s", std::string(2048, 'x').c_str());
    EXPECT_EQ(last_log, "Nuked-SC55 [Error] " + std::string(1023, 'x'));
}

TEST_F(SCC1, CoreErrorsStopSynthesizerWithoutExitingHost)
{
    auto &rom = rom_files[scc1_roms[0].path];
    rom[0x100] = 0xff;
    rom[0x101] = 0xff;
    ASSERT_NE(StartSynthetic(), nullptr);
    output->poll();
    EXPECT_TRUE(synth->failed);
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("Restart device"), std::string::npos);
    auto cycles = synth->emu.GetMCU().cycles;
    output->write(0x90);
    output->poll();
    EXPECT_EQ(error_count, 1);
    EXPECT_EQ(synth->emu.GetMCU().cycles, cycles);
}

TEST_F(SCC1, InvalidDisassemblyStopsOnlyTheSynthesizer)
{
    auto &rom = rom_files[scc1_roms[0].path];
    rom[0x100] = 0x04;
    rom[0x101] = 0x00;
    ASSERT_NE(StartSynthetic(), nullptr);
    ASSERT_NO_THROW(output->poll());
    EXPECT_TRUE(synth->failed);
    output->poll();
    EXPECT_EQ(error_count, 1);
    EXPECT_NE(last_error.find("unsupported MCU operation"), std::string::npos);
}

TEST_F(SCC1, UnscramblesPhysicalSampleROMs)
{
    // Physical address bit 2 maps to linear bit 0; data bit 2 maps to bit 0.
    rom_files[scc1_roms[2].path][4] = 4;
    ASSERT_NE(StartSynthetic(), nullptr);
    EXPECT_EQ(synth->emu.GetPCM().waverom1[1], 1);
    EXPECT_EQ(synth->emu.GetPCM().waverom1[4], 0);
    for (const auto &data : synth->roms.rom_data)
        EXPECT_EQ(data.capacity(), 0u);
}

TEST_F(SCC1, PacesBySamplesWith24VoiceFirmware)
{
    ASSERT_NE(StartSynthetic(), nullptr);
    PCM_Write(synth->emu.GetPCM(), 0x3d, 23);
    PCM_Write(synth->emu.GetPCM(), 0x3c, 0x40);
    for (int i = 0; i < 100; ++i)
        output->poll();
    EXPECT_EQ(synth->samples, 64000u);
    EXPECT_EQ(audio_buffers, 100);
    EXPECT_FALSE(synth->failed);
}

TEST_F(SCC1, JV880LimitsEffectSendsAfterAllVoices)
{
    Emulator emu;
    ASSERT_TRUE(emu.Init({}));
    emu.GetMCU().is_jv880 = true;
    emu.SetSampleCallback([](void *, const AudioFrame<int32_t> &) {}, nullptr);
    auto &pcm = emu.GetPCM();
    pcm.config.reg_slots = 3;
    pcm.voice_mask = pcm.voice_mask_pending = 7;
    for (int i = 0; i < 3; ++i) {
        pcm.ram2[i][7] = 0x20; // Key on
        pcm.ram2[i][3] = pcm.ram2[i][4] = 0x8000; // Target unity gain
        pcm.ram2[i][9] = pcm.ram2[i][10] = 0x4000; // Current unity gain
        pcm.ram2[i][2] = 0x40c0; // Send +1 to reverb and -1 to chorus
    }

    // Two voices overflow both sends before the silent third slot.
    pcm.ram1[0][3] = pcm.ram1[1][3] = 0x50000;
    PCM_Update(pcm, 1);
    EXPECT_EQ(pcm.rcsum[0], 0x7ffff);
    EXPECT_EQ(pcm.rcsum[1], -0x80000);

    // A third voice can bring the sum back into range before limiting.
    pcm.ram1[2][3] = 0xc0000; // -0x40000 in signed 20-bit PCM
    PCM_Update(pcm, pcm.cycles + 1);
    EXPECT_EQ(pcm.rcsum[0], 0x60000);
    EXPECT_EQ(pcm.rcsum[1], -0x60000);
}

TEST_F(SCC1, JV880SaturatesIntermediateReverbSums)
{
    Emulator emu;
    ASSERT_TRUE(emu.Init({}));
    emu.GetMCU().is_jv880 = true;
    emu.SetSampleCallback([](void *, const AudioFrame<int32_t> &) {}, nullptr);
    auto &pcm = emu.GetPCM();
    pcm.ram2[31][8] = 1; // Start the delay line at offset zero.

    // Two equal taps overflow each channel before an opposite tap reduces the level.
    pcm.eram[1] = 0xd400; // +0x50000
    pcm.eram[2] = 0xf000; // -0x40000
    pcm.eram[3] = 0xec00; // -0x50000
    pcm.eram[4] = 0xd000; // +0x40000
    pcm.ram2[28][6] = pcm.ram2[28][10] = 1;
    pcm.ram2[29][6] = 2;
    pcm.ram2[28][7] = pcm.ram2[28][11] = 3;
    pcm.ram2[29][3] = 4;

    PCM_Update(pcm, 1);
    EXPECT_EQ((int32_t) pcm.ram1[28][5], 0x7ffff - 0x40000);
    EXPECT_EQ((int32_t) pcm.ram1[28][2], -0x80000 + 0x40000);
}

TEST_F(SCC1, ExplicitFolderDoesNotFallBackToDefaultRoms)
{
    EXPECT_EQ(scc1_device.config[0].type, CONFIG_DIRNAME);
    EXPECT_STREQ(scc1_device.config[0].name, "rom_path");
    rom_folder = "nonexistent SCC-1 folder/";
    roland_t dev;
    EXPECT_FALSE(roland_load_roms(dev));
}

static double
measure_audio(auto run)
{
    captured_audio.clear();
    capture_audio = true;
    run(100);
    capture_audio = false;
    EXPECT_FALSE(captured_audio.empty());
    if (captured_audio.empty())
        return 0.0;
    double energy = 0;
    for (double sample : captured_audio)
        energy += sample * sample;
    return sqrt(energy / captured_audio.size()) / 32768.0;
}

TEST_F(SCC1, ExternalRomPlayback)
{
    const char *directory = getenv("SCC1_ROM_DIR");
    if (!directory)
        GTEST_SKIP() << "Set SCC1_ROM_DIR to a complete, named SCC-1 ROM set";
    rom_folder = directory;
    ASSERT_NE(scc1_device.init(&scc1_device), nullptr);
    std::unique_ptr<mpu_t, void (*)(void *)> mpu(
        static_cast<mpu_t *>(scc1_mpu401_device.init(&scc1_mpu401_device)), scc1_mpu401_device.close);
    ASSERT_NE(mpu, nullptr);
    io_write(installed_base + 1, 0x3f, io_priv);
    ASSERT_EQ(io_read(installed_base, io_priv), MSG_MPU_ACK);

    const auto run = [&](int polls) {
        for (int i = 0; i < polls && !synth->failed; ++i) {
            const auto end = tsc + 10000;
            auto &timer = mpu->tx.timer;
            while (timer_is_enabled(&timer) && timer.ts_integer <= end) {
                tsc = timer.ts_integer;
                timer_disable(&timer);
                timer.callback(timer.priv);
            }
            tsc = end;
            midi_poll();
        }
    };
    const auto send = [](std::initializer_list<uint8_t> message) {
        for (auto byte : message)
            io_write(installed_base, byte, io_priv);
    };
    run(300);
    ASSERT_FALSE(synth->failed);
    const double quiet = measure_audio(run);
    EXPECT_EQ(quiet, 0.0);
    // The GS section only receives MPU output (SCC-1 manual, p. 12).
    send({0xf0, 0x41, 0x10, 0x42, 0x11, 0x40, 0x00, 0x04, 0x00, 0x00, 0x01, 0x3b, 0xf7});
    run(10);
    EXPECT_TRUE(io_read(installed_base + 1, io_priv) & 0x80);
    uint8_t external[] = {0x90, 65, 110};
    MPU401_InputMsg(mpu.get(), external, sizeof(external));
    for (auto byte : external)
        EXPECT_EQ(io_read(installed_base, io_priv), byte);
    // A sustained organ note makes the reset's audible effect measurable.
    send({0xc0, 19, 0x90, 60, 100});
    run(10);
    const double note = measure_audio(run);
    EXPECT_GT(note, quiet * 4 + 0.0001);
    EXPECT_EQ(captured_audio.size(), 128000u);
    send({0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7});
    run(200);
    const double reset = measure_audio(run);
    EXPECT_LT(reset, note * 0.1);
    EXPECT_FALSE(synth->failed);
    EXPECT_EQ(synth->emu.GetMCU().uart_read_ptr, synth->emu.GetMCU().uart_write_ptr);
    printf("SCC-1 ROM playback RMS: quiet=%.8f note=%.8f reset=%.8f\n", quiet, note, reset);
}

TEST_F(SCC1, ExternalModulesAreIndependentOfISAAndRejectUnrecognizedROMs)
{
    isa = false;
    for (const auto *device : { &sc55_device, &sc155mk2_device, &jv880_device }) {
        char id[32];
        snprintf(id, sizeof(id), "%s", device->internal_name);
        const int index = midi_out_device_get_from_internal_name(id);
        EXPECT_EQ(midi_out_device_getdevice(index), device);
        EXPECT_FALSE(midi_out_device_is_scc1(index));
        EXPECT_EQ(device->flags, 0u);
        EXPECT_EQ(device->init(device), nullptr);
        EXPECT_EQ(midi_out, nullptr);
        roland_t dev;
        dev.device = device;
        for (auto &chip : dev.model().chips)
            dev.roms.rom_data[(size_t) chip.location].resize(chip.size);
        EXPECT_FALSE(roland_supported_roms(dev));
    }
    EXPECT_EQ(error_count, 3);
}

static std::string
sound_canvas_folder(const char *root, const device_t *device)
{
    auto folder = std::string(root) + "/" + device->internal_name;
    if (device == &sc155mk2_device && !std::filesystem::exists(folder))
        return std::string(root) + "/sc55mk2";
    return folder;
}

TEST_F(SCC1, SoundCanvasRejectsMixedROMs)
{
    const char *root = getenv("ROLAND_ROM_DIR");
    if (!root)
        GTEST_SKIP() << "Set ROLAND_ROM_DIR to the parent of sc55 and sc155mk2";
    roland_t sc55, sc155;
    sc55.device = &sc55_device;
    sc155.device = &sc155mk2_device;
    for (auto *dev : { &sc55, &sc155 }) {
        auto folder = sound_canvas_folder(root, dev->device);
        rom_folder = folder.c_str();
        ASSERT_TRUE(roland_load_roms(*dev));
        ASSERT_TRUE(roland_supported_roms(*dev));
    }
    // Both MCU chips are 32 KiB and genuine, but belong to different models.
    const auto mcu = (size_t) RomLocation::ROM1;
    std::swap(sc55.roms.rom_data[mcu], sc155.roms.rom_data[mcu]);
    EXPECT_FALSE(roland_supported_roms(sc55));
    EXPECT_FALSE(roland_supported_roms(sc155));
}

TEST_F(SCC1, JV880RejectsEarlierProgramROM)
{
    const char *root = getenv("ROLAND_ROM_DIR");
    if (!root)
        GTEST_SKIP() << "Set ROLAND_ROM_DIR to the parent of jv880";
    std::string folder = std::string(root) + "/jv880";
    auto earlier = std::filesystem::path(folder) / "jv880_rom2_1.0.0.bin";
    if (!std::filesystem::exists(earlier))
        GTEST_SKIP() << "Supply the optional JV-880 v1.0.0 program ROM";
    rom_folder = folder.c_str();
    roland_t dev;
    dev.device = &jv880_device;
    ASSERT_TRUE(roland_load_roms(dev));
    ASSERT_TRUE(roland_supported_roms(dev));

    auto &program = dev.roms.rom_data[(size_t) RomLocation::ROM2];
    ASSERT_EQ(std::filesystem::file_size(earlier), program.size());
    std::ifstream file(earlier, std::ios::binary);
    ASSERT_TRUE(file.read(reinterpret_cast<char *>(program.data()), program.size()));
    const auto registry = RomsetRegistry::CreateWithDefaultHashes();
    const auto *v100 = registry.GetDefinition("jv880-v1.0.0");
    ASSERT_NE(v100, nullptr);
    SHA256_Digest hash;
    ASSERT_TRUE(SHA256_HashBytes(program, hash));
    ASSERT_EQ(hash, v100->GetHash(RomLocation::ROM2));
    EXPECT_FALSE(roland_supported_roms(dev));
}

static midi_lcd_t
run_module(int polls)
{
    for (int i = 0; i < polls; ++i) {
        tsc += 10000;
        midi_poll();
    }
    midi_lcd_t lcd;
    midi_lcd_get(&lcd);
    return lcd;
}

static void
check_note()
{
    // Use a sustained organ on Sound Canvas and the JV-880's default Syn Lead.
    if (!synth->emu.GetMCU().is_jv880) {
        uint8_t organ[] = { 0xc0, 19 };
        midi_out->m_out_device->play_msg(organ);
    }
    const double quiet = measure_audio(run_module);
    EXPECT_EQ(quiet, 0.0);
    uint8_t note[] = { 0x90, 60, 100 };
    midi_out->m_out_device->play_msg(note);
    const double playing = measure_audio(run_module);
    if (synth->emu.GetMCU().is_jv880) {
        midi_lcd_set_encoder_volume(0);
        run_module(10);
        EXPECT_EQ(measure_audio(run_module), 0.0);
        midi_lcd_set_encoder_volume(100);
        EXPECT_GT(measure_audio(run_module), 0.0001);
    }
    note[0] = 0x80;
    midi_out->m_out_device->play_msg(note);
    run_module(100);
    const double released = measure_audio(run_module);
    printf("%s RMS: quiet=%.8f playing=%.8f released=%.8f\n",
           synth->device->name, quiet, playing, released);
    EXPECT_GT(playing, quiet * 4 + 0.0001);
    EXPECT_LT(released, playing * 0.1);
    EXPECT_FALSE(synth->failed);
}

TEST_F(SCC1, SoundCanvasROMsPlayAndScanFrontPanel)
{
    const char *root = getenv("ROLAND_ROM_DIR");
    if (!root)
        GTEST_SKIP() << "Set ROLAND_ROM_DIR to the parent of sc55 and sc155mk2";
    isa = false;
    for (const auto *device : { &sc55_device, &sc155mk2_device }) {
        bool mk2 = device == &sc155mk2_device;
        auto folder = sound_canvas_folder(root, device);
        rom_folder = folder.c_str();
        ASSERT_NE(device->init(device), nullptr) << last_error;
        if (mk2)
            midi_lcd_set_slider(0, 0);
        auto lcd = run_module(600);
        ASSERT_TRUE(lcd.on);
        ASSERT_EQ(lcd.type, mk2 ? MIDI_LCD_SC155MK2 : MIDI_LCD_SC55_PANEL);
        EXPECT_EQ(output_rate, mk2 ? 66207 : 64000);
        EXPECT_EQ(synth->poll_sample, output_rate * 6u);
        EXPECT_LE(synth->samples - synth->poll_sample, 1u);
        EXPECT_EQ(memcmp(lcd.ddram, " 01", 3), 0);
        check_note();
        auto click = [&](int button) {
            midi_lcd_set_controls(lcd.type, 1u << button, 100);
            midi_lcd_set_controls(lcd.type, 0, 100);
        };
        if (mk2) {
            click(MCU_BUTTON_PAN);
            midi_lcd_set_slider(0, 512);
            lcd = run_module(40);
            EXPECT_EQ(memcmp(lcd.ddram + 40, "100L 1", 6), 0);
            midi_lcd_set_slider(0, 256);
            click(MCU_BUTTON_LEVEL);
            midi_lcd_set_slider(0, 512);
            lcd = run_module(60);
            EXPECT_EQ(memcmp(lcd.ddram + 40, " 64R31", 6), 0);
        }
        click(MCU_BUTTON_PART_R);
        click(MCU_BUTTON_PART_R);
        lcd = run_module(30);
        EXPECT_EQ(memcmp(lcd.ddram, " 03", 3), 0);
        device->close(synth);
        midi_out_close();
        midi_lcd_get(&lcd);
        EXPECT_EQ(lcd.type, MIDI_LCD_NONE);
    }
}

#ifndef _WIN32
TEST_F(SCC1, JV880FirstSaveWithoutLinksIsExclusive)
{
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = fs::path(testing::TempDir()) / ("jv880-create-" + std::to_string(stamp));
    ASSERT_TRUE(fs::create_directory(dir));
    const auto file = dir / "jv880.nvr";
    const std::vector<uint8_t> first(NVRAM_SIZE, 1), second(NVRAM_SIZE, 2);
    ASSERT_NO_THROW(jv880_create(file, first));
    EXPECT_THROW(jv880_create(file, second), std::system_error);
    EXPECT_EQ(jv880_read(file), first);
    fs::remove_all(dir);
}
#endif

TEST_F(SCC1, JV880PrivateSavesAndConflicts)
{
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = fs::path(testing::TempDir()) / ("jv880-save-" + std::to_string(stamp));
    ASSERT_TRUE(fs::create_directory(dir));
    roland_t dev;
    ASSERT_TRUE(dev.emu.Init({}));
    dev.nvram = dir / "jv880.nvr";
    auto &ram = dev.emu.GetMCU().nvram;
    ram[0] = 1;
    std::ofstream(dir / "jv880.nvr.tmp") << "old";
    ASSERT_NO_THROW(jv880_save(dev));
    EXPECT_EQ(fs::file_size(dir / "jv880.nvr.tmp"), 3u);
    dev.original_nvram = jv880_read(dev.nvram);
    ASSERT_EQ(dev.original_nvram.size(), sizeof(ram));
#ifndef _WIN32
    using perms = fs::perms;
    // Compare with a 0600 file on this volume. Some mounts report one mode for all files.
    const auto reference = dir / "owner-only";
    int fd = open(reference.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(close(fd), 0);
    const auto private_mode = fs::status(reference).permissions() & perms::all;
    EXPECT_EQ(fs::status(dev.nvram).permissions() & perms::all, private_mode);
    if (private_mode == (perms::owner_read | perms::owner_write))
        fs::permissions(dev.nvram, perms::group_read, fs::perm_options::add);
    const auto mode = fs::status(dev.nvram).permissions() & perms::all;
#endif

    ram[0] = 2;
    ASSERT_NO_THROW(jv880_save(dev));
#ifndef _WIN32
    EXPECT_EQ(fs::status(dev.nvram).permissions() & perms::all, mode);
#endif
    auto newer = jv880_read(dev.nvram);
    ASSERT_EQ(newer[0], 2);

    // A second VM loaded version 1. Its idle close must leave version 2 alone.
    ram[0] = 1;
    EXPECT_NO_THROW(jv880_save(dev));
    EXPECT_EQ(jv880_read(dev.nvram), newer);

    // If both sessions made edits, the stale writer gets its own private copy.
    ram[0] = 3;
    EXPECT_THROW(jv880_save(dev), std::runtime_error);
    EXPECT_EQ(jv880_read(dev.nvram), newer);
    int copies = 0;
    for (const auto &entry : fs::directory_iterator(dir)) {
        if (!entry.path().filename().string().starts_with("jv880.nvr.recovery-"))
            continue;
        ++copies;
        EXPECT_TRUE(std::ranges::equal(jv880_read(entry.path()), ram));
#ifndef _WIN32
        EXPECT_EQ(entry.status().permissions() & perms::all, private_mode);
#endif
    }
    EXPECT_EQ(copies, 1);

    // A new VM must also respect a file created after its first boot.
    dev.original_nvram.clear();
    EXPECT_THROW(jv880_save(dev), std::runtime_error);
    EXPECT_EQ(jv880_read(dev.nvram), newer);
    fs::remove_all(dir);
}

TEST_F(SCC1, JV880RuntimeFailureKeepsEditsSeparate)
{
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto dir = fs::path(testing::TempDir()) / ("jv880-failure-" + std::to_string(stamp));
    ASSERT_TRUE(fs::create_directory(dir));
    auto save = dir / "jv880.nvr";
    ASSERT_NE(StartSynthetic(), nullptr);
    synth->device = &jv880_device;
    synth->nvram = save;
    auto &ram = synth->emu.GetMCU().nvram;
    ram[0] = 1;
    ASSERT_NO_THROW(jv880_save(*synth));
    synth->original_nvram = jv880_read(save);
    const auto original = synth->original_nvram;
    ram[0] = 2;
    const std::vector<uint8_t> edited(std::begin(ram), std::end(ram));
    synth->emu.SetSampleCallback([](void *, const AudioFrame<int32_t> &) {
        throw std::runtime_error("test render failure");
    }, nullptr);
    output->poll();
    ASSERT_TRUE(synth->failed);
    EXPECT_NE(last_error.find("test render failure"), std::string::npos);
    EXPECT_NE(last_error.find("nvr/jv880.nvr.recovery-"), std::string::npos);
    EXPECT_EQ(last_error.find("Restart device"), std::string::npos);
    EXPECT_EQ(jv880_read(save), original);
    output->poll();
    jv880_device.close(synth);
    EXPECT_EQ(error_count, 1);
    EXPECT_EQ(jv880_read(save), original);
    int copies = 0;
    for (const auto &entry : fs::directory_iterator(dir)) {
        auto name = entry.path().filename().string();
        if (!name.starts_with("jv880.nvr.recovery-"))
            continue;
        ++copies;
        EXPECT_NE(last_error.find(name), std::string::npos);
        EXPECT_EQ(jv880_read(entry.path()), edited);
    }
    EXPECT_EQ(copies, 1);
    fs::remove_all(dir);
}

TEST_F(SCC1, JV880FactoryPresetOnlyOnFirstBoot)
{
    const char *root = getenv("ROLAND_ROM_DIR");
    if (!root)
        GTEST_SKIP() << "Set ROLAND_ROM_DIR to the parent of jv880";
    isa = false;
    std::string folder = std::string(root) + "/jv880";
    rom_folder = folder.c_str();
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto dir = std::filesystem::path(testing::TempDir()) / ("jv880-" + std::to_string(stamp));
    ASSERT_TRUE(std::filesystem::create_directory(dir));
    nvr_file = (dir / "jv880.nvr").string();
    std::ofstream(nvr_file + ".tmp") << "unfinished";
    ASSERT_NE(jv880_device.init(&jv880_device), nullptr) << last_error;
    EXPECT_EQ(warning_count, 1);
    EXPECT_NE(last_error.find("jv880.nvr.tmp"), std::string::npos);
    EXPECT_EQ(audio_buffers, 0);
    auto lcd = run_module(10);
    EXPECT_EQ(lcd.type, MIDI_LCD_JV880_PANEL);
    EXPECT_EQ(memcmp(lcd.ddram + 40, "I-01:Syn Lead", 13), 0);
    check_note();

    // Check the loudest velocity on Syn Lead and then all eight parts together.
    for (int parts : { 1, 8 }) {
        auto send = [&](int status) {
            for (int part = 0; part < parts; ++part) {
                uint8_t note[] = { (uint8_t) (status + part), (uint8_t) (60 + 3 * part), 127 };
                midi_out->m_out_device->play_msg(note);
            }
        };
        send(0x90);
        EXPECT_GT(measure_audio(run_module), 0.01);
        for (size_t i = 0; i < captured_audio.size(); ++i) {
            ASSERT_GT(captured_audio[i], INT16_MIN);
            ASSERT_LT(captured_audio[i], INT16_MAX);
            // A wrapped mixer jumps across the waveform within one stereo frame.
            if (i >= 2) {
                ASSERT_LT(std::abs(captured_audio[i] - captured_audio[i - 2]), 32768);
            }
        }
        send(0x80);
        run_module(300);
    }
    midi_lcd_set_controls(lcd.type, 1u << MCU_BUTTON_UTILITY, 0);
    midi_lcd_set_controls(lcd.type, 0, 0);
    midi_lcd_set_controls(lcd.type, 0, 1);
    lcd = run_module(40);
    EXPECT_EQ(memcmp(lcd.ddram, "Util:ROM play", 13), 0);
    midi_lcd_set_controls(lcd.type, 0, 0);
    lcd = run_module(25);
    EXPECT_EQ(memcmp(lcd.ddram, "Util:Factory preset", 19), 0);
    auto &ram = synth->emu.GetMCU().nvram;
    // A recognizable user patch name distinguishes a reload from a second factory reset.
    const char patch[] = "Syn Lead";
    auto *name = std::search(std::begin(ram), std::end(ram), patch, patch + sizeof(patch) - 1);
    ASSERT_NE(name, std::end(ram));
    *name = 'X';
    std::vector<uint8_t> saved(std::begin(ram), std::end(ram));
    jv880_device.close(synth);
    midi_out_close();
    ASSERT_EQ(std::filesystem::file_size(nvr_file), saved.size());
    EXPECT_EQ(std::filesystem::file_size(nvr_file + ".tmp"), 10u);
    std::filesystem::remove(nvr_file + ".tmp");
    ASSERT_NE(jv880_device.init(&jv880_device), nullptr) << last_error;
    EXPECT_EQ(memcmp(saved.data(), synth->emu.GetMCU().nvram, saved.size()), 0);
    check_note();
    jv880_device.close(synth);
    midi_out_close();
    std::ofstream(nvr_file, std::ios::binary) << "short";
    EXPECT_EQ(jv880_device.init(&jv880_device), nullptr);
    EXPECT_EQ(std::filesystem::file_size(nvr_file), 5u);
    std::ofstream(nvr_file, std::ios::binary).write(std::string(saved.size(), 0).data(), saved.size());
    EXPECT_EQ(jv880_device.init(&jv880_device), nullptr);
    EXPECT_NE(last_error.find("rejected"), std::string::npos);
    EXPECT_EQ(std::filesystem::file_size(nvr_file), saved.size());
    std::filesystem::remove_all(dir);
}

TEST(RolandRoms, ManagerOffersOnlySupportedRevisions)
{
    std::map<std::string, std::string> found;
    for (const auto &set : roland_rom_sets()) {
        EXPECT_FALSE(set.chips.empty());
        EXPECT_TRUE(found.emplace(set.name, set.device).second);
    }
    const std::map<std::string, std::string> expected{
        { "cm300-v1.10", "scc1" }, { "cm300-v1.20", "scc1" }, { "cm300-v1.30", "scc1" },
        { "mk1-v1.21", "sc55" }, { "sc155mk2-v1.01", "sc155mk2" }, { "jv880-v1.0.1", "jv880" }
    };
    EXPECT_EQ(found, expected);
}
