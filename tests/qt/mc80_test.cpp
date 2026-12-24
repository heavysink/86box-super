// SPDX-License-Identifier: GPL-2.0-or-later
#include "../sound/mc80_firmware.h"
#include <QCryptographicHash>
#include "qt_mc80.hpp"
#include "qt_mc80_song.hpp"
#include "qt_mc80_floppy.hpp"
#include <QTemporaryDir>
#include "qt_midilcd.hpp"
#include <86box/midi_lcd.h>
#include <QAbstractButton>
#include <QDir>
#include <QDial>
#include <QFileDialog>
#include <QFile>
#include <QMessageBox>
#include <QPushButton>
#include <algorithm>
#include <gtest/gtest.h>

using namespace MC80;

class Mc80 : public testing::Test {
protected:
    clap_event_list_t events{};

    static void press(MidiLcdWindow &window, const QString &name)
    {
        for (auto *button : window.findChildren<QAbstractButton *>()) {
            if (button->accessibleName() == name) {
                ASSERT_TRUE(button->isEnabled()) << name.toStdString();
                button->click();
                return;
            }
        }
        FAIL() << name.toStdString();
    }

    void SetUp() override
    {
        mc80_init(nullptr);
        clap_event_list_init(&events);
    }
    void TearDown() override
    {
        midi_lcd_set_type(MIDI_LCD_NONE);
        mc80_init(nullptr);
        clap_event_list_free(&events);
    }
};

TEST_F(Mc80, MergesTracksAndRejectsMalformedInput)
{
    const auto file = QByteArray::fromHex("4d54686400000006000100020060"
                                          "4d54726b0000000b00ff510307a12060ff2f00"
                                          "4d54726b0000001000ff21010100913c64483c0000ff2f00");
    Song song;
    ASSERT_TRUE(readMidi(file, song));
    ASSERT_EQ(song.events.size(), 3);
    EXPECT_EQ(song.end, 480);
    EXPECT_EQ(song.events[0].tempo, 500000);
    EXPECT_EQ(song.events[1].port, 1);
    EXPECT_EQ(song.events[2].tick, 360);
    EXPECT_EQ(song.events[2].data[0], 0x91);
    ASSERT_TRUE(readMidi(writeMidi(song), song));
    EXPECT_EQ(song.events[2].tick, 360);
    EXPECT_EQ(song.events[2].port, 1);
    for (int i = 0; i < file.size(); ++i)
        EXPECT_FALSE(readMidi(file.left(i), song));
    auto invalid = file;
    invalid[13] = 0;
    EXPECT_FALSE(readMidi(invalid, song));
    invalid = file;
    invalid[invalid.size() - 12] = 2;
    EXPECT_FALSE(readMidi(invalid, song));
    invalid = file;
    invalid[invalid.size() - 10] = 60;
    EXPECT_FALSE(readMidi(invalid, song));
    EXPECT_EQ(song.end, 480);
    EXPECT_FALSE(readDemo(QByteArray(1048576, 0), song));
}

TEST_F(Mc80, AudioClockMidiThruRecordAndPlayback)
{
    seq.record();
    uint8_t note[] = {0x91, 65, 75};
    clap_event_list_add_midi(&events, note, 3, 0, 1);
    mc80_process(&events, 480);
    EXPECT_EQ(events.event_count, 1);
    clap_event_list_clear(&events);
    note[2] = 0;
    clap_event_list_add_midi(&events, note, 3, 0, 1);
    mc80_process(&events, 480);
    seq.stop();
    ASSERT_TRUE(seq.dirty);
    Song saved;
    ASSERT_TRUE(readMidi(writeMidi(seq.song), saved));
    ASSERT_EQ(saved.events.size(), 3);
    EXPECT_EQ(saved.events[2].tick, 9);
    seq.load(std::move(saved));
    seq.playing = true;
    seq.transpose = 2;
    clap_event_list_clear(&events);
    mc80_process(&events, 480);
    ASSERT_EQ(events.event_count, 2);
    auto *off = reinterpret_cast<const clap_event_midi_t *>(clap_event_list_get(&events, 1));
    EXPECT_EQ(off->header.time, 450);
    EXPECT_EQ(off->port_index, 1);
    EXPECT_EQ(off->data[1], 67);
    seq.stop();
    clap_event_list_clear(&events);
    mc80_process(&events, 480);
    EXPECT_EQ(events.event_count, 2); // Hold off and all notes off on B2.
    seq.seek(0);
    seq.playing = true;
    seq.mute = 2;
    clap_event_list_clear(&events);
    mc80_process(&events, 480);
    EXPECT_EQ(events.event_count, 0);
}

TEST_F(Mc80, FractionalTicksAndTempoChanges)
{
    seq.load({"timing",
        {{0, {}, 0, 545000}, {5, {0x90, 60, 70}}, {7, {0x80, 60, 0}}, {8, {}, 0, 500000}, {9, {0xc0, 3}}}, 480});
    seq.playing = true;
    mc80_process(&events, 480);
    ASSERT_EQ(events.event_count, 2);
    EXPECT_EQ(clap_event_list_get(&events, 0)->time, 272);
    EXPECT_EQ(clap_event_list_get(&events, 1)->time, 382);
    clap_event_list_clear(&events);
    mc80_process(&events, 480);
    ASSERT_EQ(events.event_count, 1);
    EXPECT_EQ(clap_event_list_get(&events, 0)->time, 6);
}

TEST_F(Mc80, MuteAndSoloFilterChannelSetupAndStopReleasesSustain)
{
    seq.load({"setup", {{0, {0xc0, 42}}, {0, {0xb0, 64, 127}, 1}, {0, {0xe0, 0, 64}}}, 480});
    for (int mode = 0; mode < 3; ++mode) {
        seq.seek(0);
        seq.mute = mode == 0 ? 1 : 0;
        seq.solo = mode == 1 ? 2 : 0;
        seq.playing = true;
        clap_event_list_clear(&events);
        mc80_process(&events, 480);
        EXPECT_EQ(events.event_count, mode == 2 ? 3u : 0u);
    }
    seq.stop();
    clap_event_list_clear(&events);
    mc80_process(&events, 480);
    ASSERT_EQ(events.event_count, 1u); // Release the pedal without silencing guest notes.
    auto *cc = reinterpret_cast<const clap_event_midi_t *>(clap_event_list_get(&events, 0));
    EXPECT_EQ(cc->port_index, 1);
    EXPECT_EQ(cc->data[1], 64);
    EXPECT_EQ(cc->data[2], 0);
}

TEST_F(Mc80, ShortChainsKeepTimeAndZeroLengthRepeatIsBounded)
{
    seq.load({"A", {{0, {0xc0, 1}}}, 1});
    seq.chain.push_back({"B", {{0, {0xc0, 2}}}, 47});
    seq.playing = true;
    mc80_process(&events, 480);
    ASSERT_EQ(events.event_count, 2u);
    EXPECT_EQ(clap_event_list_get(&events, 1)->time, 50u);

    seq.load({"A", {{0, {0xc0, 1}}}, 0});
    seq.chain.push_back({"B", {{0, {0xc0, 2}}}, 0});
    seq.repeat = seq.playing = true;
    clap_event_list_clear(&events);
    mc80_process(&events, 480);
    EXPECT_LE(events.event_count, 100u);
}

TEST_F(Mc80, IdlePanelOnlyUpdatesOnChanges)
{
    Mc80Panel panel(nullptr, false);
    ASSERT_FALSE(panel.grab().isNull());
    EXPECT_FALSE(panel.needsUpdate());
    seq.activity[15] = 2;
    EXPECT_TRUE(panel.needsUpdate());
    ASSERT_FALSE(panel.grab().isNull());
    EXPECT_FALSE(panel.needsUpdate());
    seq.song.title = "New song";
    EXPECT_TRUE(panel.needsUpdate());
}

TEST_F(Mc80, PanelAndExpansionBoard)
{
    midi_lcd_set_type(MIDI_LCD_MC80EX);
    MidiLcdWindow window;
    window.setPanelVisible(true, false);
    EXPECT_EQ(window.windowTitle(), "Roland MC-80EX");
    QDial *volume = nullptr;
    for (auto *dial : window.findChildren<QDial *>())
        if (dial->accessibleName() == "Expansion output level")
            volume = dial;
    ASSERT_TRUE(volume);
    volume->setValue(20);
    EXPECT_EQ(seq.volume, 20);
    mc80_init(nullptr);
    mc80_init("test");
    EXPECT_FLOAT_EQ(mc80_process(&events, 480), 0.2f);
    EXPECT_EQ(volume->value(), seq.volume);
    volume->setValue(100);
    press(window, "Rec");
    EXPECT_TRUE(seq.recording);
    press(window, "Stop");
    EXPECT_FALSE(seq.recording);
    press(window, "Inc");
    EXPECT_EQ(seq.bpm, 121);
    press(window, "Track 16");
    EXPECT_EQ(seq.mute, 0x8000);
    press(window, "Tools");
    press(window, "F3");
    press(window, "F6");
    press(window, "F3");
    mc80_process(&events, 480);
    ASSERT_EQ(events.event_count, 1);
    EXPECT_EQ(clap_event_list_get(&events, 0)->type, CLAP_EVENT_MIDI_SYSEX);
    EXPECT_FALSE(window.grab().isNull());
}

class Mc80Rom : public Mc80 {
protected:
    QString root;
    QByteArray rom;
    void SetUp() override
    {
        Mc80::SetUp();
        root = qEnvironmentVariable("ROLAND_ROM_DIR");
        QFile flash(QDir(root).filePath("mc80/MITK1.ROM"));
        if (root.isEmpty() || !flash.open(QIODevice::ReadOnly))
            GTEST_SKIP() << "Supply the optional MC-80 v1.15 flash";
        rom = flash.read(1048577);
        ASSERT_TRUE(validFlash(rom));
    }

    void advanceFirmware(Firmware &fw, int key, int ms = 400)
    {
        if (key >= 0)
            fw.key(key & 63, key & 64);
        for (int elapsed = 0; elapsed < ms; elapsed += 10) {
            clap_event_list_clear(&events);
            fw.process(&events, 480);
            ASSERT_TRUE(fw.error.empty()) << fw.error;
        }
    }
};

TEST_F(Mc80Rom, OptionalFirmwareDemo)
{
    Song song;
    ASSERT_TRUE(readDemo(rom, song));
    EXPECT_EQ(song.end, 105600);
    ASSERT_EQ(song.events.size(), 15048);
    seq.load(std::move(song));
    seq.playing = true;
    int messages = 0, sysex = 0;
    for (int block = 0; seq.playing && block < 12000; ++block) {
        clap_event_list_clear(&events);
        mc80_process(&events, 480);
        for (size_t i = 0; i < events.event_count; ++i) {
            auto *e = clap_event_list_get(&events, i);
            ASSERT_LT(e->time, 480);
            sysex += e->type == CLAP_EVENT_MIDI_SYSEX;
            ++messages;
        }
    }
    EXPECT_EQ(messages, 15046);
    EXPECT_EQ(sysex, 10);
    EXPECT_EQ(seq.tempo, 545000);
    EXPECT_FALSE(seq.playing);
}

TEST(Mc80Disk, FormatsProtectsAndPreservesFiles)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    for (const auto bytes : {Floppy::dd, Floppy::hd}) {
        const auto path = dir.filePath(QString::number(bytes) + ".img");
        Floppy disk;
        ASSERT_TRUE(disk.create(path, bytes).isEmpty());
        const int free = disk.available();
        EXPECT_EQ(free, bytes == Floppy::dd ? 713 * 1024 : 2847 * 512);
        const QByteArray data(2049, 'x');
        ASSERT_TRUE(disk.add("A.MID", data).isEmpty());
        EXPECT_FALSE(disk.create(path, bytes).isEmpty());
        EXPECT_FALSE(disk.add("A.MID", "other").isEmpty());
        EXPECT_FALSE(disk.add("../X.MID", "bad").isEmpty());
        EXPECT_FALSE(disk.add("FULL.MID", QByteArray(free, 0)).isEmpty());
        QByteArray rest(disk.available(), 'y');
        ASSERT_TRUE(disk.add("B.SVQ", rest).isEmpty());
        disk.eject();
        EXPECT_TRUE(disk.path().isEmpty());
        ASSERT_TRUE(disk.insert(path).isEmpty());
        EXPECT_EQ(disk.available(), 0);
        EXPECT_TRUE(disk.protectedDisk);
        EXPECT_FALSE(disk.format().isEmpty());
        EXPECT_EQ(disk.songs().value("A.MID"), data);
        EXPECT_EQ(disk.songs().value("B.SVQ"), rest);
        disk.protectedDisk = false;
        ASSERT_TRUE(disk.format().isEmpty());
        ASSERT_TRUE(disk.insert(path).isEmpty());
        EXPECT_EQ(disk.available(), free);
        EXPECT_TRUE(disk.songs().isEmpty());
        EXPECT_FALSE(disk.add("A.MID", data).isEmpty());
    }
}

TEST(Mc80Disk, ExportPublishesOnlyCompleteNewImages)
{
    QTemporaryDir dir;
    const auto path = dir.filePath("export.img");
    EXPECT_FALSE(Floppy::writeNew(path, "short").isEmpty());
    EXPECT_FALSE(QFile::exists(path));
    const QByteArray bytes(Floppy::dd, 'x');
    ASSERT_TRUE(Floppy::writeNew(path, bytes).isEmpty());
    EXPECT_FALSE(Floppy::writeNew(path, QByteArray(Floppy::hd, 'y')).isEmpty());
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), bytes);
    EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files).size(), 1);
}

TEST(Mc80Disk, RejectsConflictingChangesAndBrokenClusterChains)
{
    QTemporaryDir dir;
    Floppy disk, other;
    const auto path = dir.filePath("disk.ima");
    ASSERT_TRUE(disk.create(path, Floppy::hd).isEmpty());
    ASSERT_TRUE(other.insert(path).isEmpty());
    other.protectedDisk = false;
    ASSERT_TRUE(disk.add("A.MID", QByteArray(800, 'a')).isEmpty());
    EXPECT_FALSE(other.add("B.MID", "lost update").isEmpty());
    EXPECT_FALSE(other.format().isEmpty());
    ASSERT_TRUE(other.insert(path).isEmpty());
    EXPECT_EQ(other.songs().value("A.MID").size(), 800);

    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    // Link cluster 2 to itself, first in one FAT and then both.
    for (int offset : {512, 5120}) {
        ASSERT_TRUE(file.seek(offset + 3));
        ASSERT_TRUE(file.putChar(2));
        ASSERT_TRUE(file.flush());
        EXPECT_FALSE(disk.insert(path).isEmpty());
        EXPECT_EQ(disk.songs().value("A.MID").size(), 800);
    }
}

TEST_F(Mc80, ChainPlaysInOrderAndRepeats)
{
    seq.load({"A", {{0, {0xc0, 1}}}, 48});
    seq.chain.push_back({"B", {{0, {0xc0, 2}}}, 48});
    seq.repeat = seq.playing = true;
    // At 120 BPM, a 48-tick song lasts five 480-frame render blocks.
    for (int i = 0; i <= 10; ++i) {
        clap_event_list_clear(&events);
        mc80_process(&events, 480);
        EXPECT_EQ(events.event_count, i % 5 == 0 ? 1 : 0);
        EXPECT_EQ(seq.song.title, i / 5 == 1 ? "B" : "A");
    }
    seq.stop();
    mc80_process(&events, 480);
    EXPECT_FALSE(seq.playing);
    seq.record();
    EXPECT_TRUE(seq.chain.empty());
}

TEST_F(Mc80, SvqBoundsAndTempo)
{
    QByteArray file(185, 0);
    file.replace(0, 6, QByteArray::fromHex("5356303201e0"));
    file.replace(15, 5, "MC-80");
    file[83] = 1;
    file[88] = char(0x80);
    file[184] = 60;
    file += QByteArray::fromHex("000088000000000000000024"
                                "000083000000000000007530"
                                "0000840000000000000004b0"
                                "01e03c0000644000000000f0"
                                "00008f000000000000000000");
    Song song;
    ASSERT_TRUE(readSvq(file, song));
    ASSERT_EQ(song.events.size(), 3);
    EXPECT_EQ(song.events.front().tempo, 500000);
    EXPECT_EQ(song.events.back().tick, 240);
    EXPECT_EQ(song.end, 480);
    auto pressure = file;
    pressure[184] = 84;
    pressure.insert(185 + 36, QByteArray::fromHex("00009a0300a33c4000000000"
                                                  "00009d0300d3400000000000"));
    ASSERT_TRUE(readSvq(pressure, song));
    ASSERT_EQ(song.events.size(), 5u);
    EXPECT_EQ(song.events[1].data, (std::vector<uint8_t>{0xa3, 60, 64}));
    EXPECT_EQ(song.events[2].data, (std::vector<uint8_t>{0xd3, 64}));
    pressure[185 + 36 + 7] = char(128);
    EXPECT_FALSE(readSvq(pressure, song));
    auto routed = file;
    routed[88] = char(0x81);
    ASSERT_TRUE(readSvq(routed, song));
    ASSERT_EQ(song.events.size(), 5u);
    EXPECT_EQ(song.events[1].port, 0);
    EXPECT_EQ(song.events[2].port, 1);
    routed[83] = 0;
    ASSERT_TRUE(readSvq(routed, song));
    EXPECT_EQ(song.events.size(), 1u);
    routed[185 + 36 + 3] = 16;
    EXPECT_FALSE(readSvq(routed, song));
    for (int i = 0; i < file.size(); ++i)
        EXPECT_FALSE(readSvq(file.left(i), song));
    auto bad = file;
    bad[185 + 36 + 4] = 32;
    EXPECT_FALSE(readSvq(bad, song));
    bad = file;
    bad.replace(185 + 24 + 8, 4, QByteArray(4, 0));
    EXPECT_FALSE(readSvq(bad, song));
    bad = file;
    bad[185 + 36 + 2] = char(0x92);
    EXPECT_FALSE(readSvq(bad, song));
    EXPECT_EQ(song.end, 480);
}

TEST_F(Mc80, FirmwareRejectsWrongImage)
{
    EXPECT_FALSE(validFlash(QByteArray(1048576, 0)));
    Firmware bad({});
    EXPECT_FALSE(bad.error.empty());
}

namespace MC80 {
struct FirmwareTest {
    static void checkIc3(Firmware &fw, clap_event_list_t &events)
    {
        constexpr uint32_t dram = 0x09000000;
        ASSERT_EQ(fw.rx.base, dram + 0x135c);
        ASSERT_EQ(fw.rx.words, 1024u);
        for (unsigned port : {0u, 1u}) {
            ASSERT_EQ(fw.tx[port].base, dram + 0x2574 + port * 256);
            ASSERT_EQ(fw.tx[port].words, 64u);
        }
        // Cross both ring boundaries in one audio block.
        fw.rx.cursor = fw.rx.words - 1;
        fw.tx[0].cursor = fw.tx[0].words - 1;
        for (uint8_t status : {0x91, 0x81}) {
            uint8_t note[] = {status, 64, 100};
            clap_event_list_add_midi(&events, note, 3, 0, 0);
        }
        fw.process(&events, 480);
        ASSERT_TRUE(fw.error.empty()) << fw.error;
        EXPECT_EQ(fw.read(fw.rx.base + 4092), 0x91406403u);
        EXPECT_EQ(fw.read(fw.rx.base), 0x81406403u);
        EXPECT_EQ(fw.read(fw.tx[0].base + 252), 0x90406403u);
        EXPECT_EQ(fw.read(fw.tx[0].base), 0x80406403u);
        EXPECT_EQ(fw.rx.cursor, 1u);
        EXPECT_EQ(fw.tx[0].cursor, 1u);
        EXPECT_ANY_THROW(fw.rx.slot(fw.rx.words));
        // The v1.15 dump viewer can scroll off RAM. Ordinary loads must still fault.
        auto dumpByte = [&](uint32_t address) {
            Firmware::Cpu cpu;
            cpu.pc = 0x0a093bee;
            cpu.r[14] = address;
            fw.step(cpu);
            return cpu.r[14];
        };
        EXPECT_EQ(dumpByte(fw.rx.base), 0xffffff81u);
        for (uint32_t address : {1u, 0x1bu, dram - 8}) {
            EXPECT_EQ(dumpByte(address), 0xffffffffu);
            EXPECT_ANY_THROW(fw.read(address, 1));
        }
        EXPECT_ANY_THROW(fw.read(0x21, 2));
        EXPECT_ANY_THROW(fw.read(0x22, 2));
        fw.write(0, 4, 0);
        EXPECT_EQ(fw.read(0), 0x400u);
        EXPECT_EQ(fw.read(0, 1), 0u);
        EXPECT_EQ(fw.read(0, 2), 0u);
        EXPECT_ANY_THROW(fw.write(1, 2, 0));
        EXPECT_ANY_THROW(fw.write(0x8000, 4, 0));

        // A full receive ring can span slices. Drain each word exactly once.
        clap_event_list_clear(&events);
        for (unsigned i = 0; i < fw.rx.words; ++i) {
            uint8_t cc[] = {0xb0, 7, uint8_t(i % 128)};
            clap_event_list_add_midi(&events, cc, 3, 0, 0);
        }
        unsigned received = 0;
        for (int block = 0; block < 10; ++block) {
            fw.process(&events, 480);
            ASSERT_TRUE(fw.error.empty()) << fw.error;
            for (size_t i = 0; i < events.event_count; ++i) {
                const auto *event = clap_event_list_get(&events, i);
                ASSERT_EQ(event->type, CLAP_EVENT_MIDI);
                const auto *msg = reinterpret_cast<const clap_event_midi_t *>(event);
                ASSERT_EQ(msg->data[2], received % 128);
                ++received;
            }
            clap_event_list_clear(&events);
        }
        EXPECT_EQ(received, fw.rx.words);

        Firmware::Cpu init;
        init.pc = 0x361c;
        init.r[4] = dram + 0x1ffffc;
        init.r[5] = 2;
        EXPECT_ANY_THROW(fw.service(init));
        init.r[4] = dram;
        init.r[5] = 0;
        EXPECT_ANY_THROW(fw.service(init));
        init.pc = 0x3b08;
        init.r[4] = 2;
        init.r[5] = dram;
        init.r[6] = 64;
        EXPECT_ANY_THROW(fw.service(init));

        // Run the actual IC5 block move using IC3's nine-bit shift at 0x0d70.
        std::array<uint8_t, 1536> original;
        for (size_t i = 0; i < original.size(); ++i)
            original[i] = i % 251;
        for (unsigned end = 512; end <= 1024; ++end) {
            std::copy(original.begin(), original.end(), fw.ram.begin());
            Firmware::Cpu c;
            c.pc = 0x0a06237c;
            c.pr = 0xfffffffe;
            c.r[4] = dram;
            c.r[5] = dram + end - 4;
            c.r[6] = 4;
            c.r[15] = dram + 0x200000;
            fw.budget = 10000;
            fw.run(c, 0xfffffffe, fw.budget);
            ASSERT_EQ(c.pc, 0xfffffffeu);
            auto expected = original;
            auto boundary = (end + 511) & ~511u;
            std::copy(original.begin() + end, original.begin() + boundary, expected.begin() + end - 4);
            ASSERT_TRUE(std::equal(expected.begin(), expected.end(), fw.ram.begin())) << end;
        }

        // A yielded task must not acquire a fresh watchdog on the next block.
        fw.tasks[0].signal(2);
        fw.output = &events;
        fw.slice = fw.budget = 1;
        fw.dispatch();
        ASSERT_NE(fw.ready, 0u);
        clap_event_list_clear(&events);
        fw.process(&events, 480);
        EXPECT_EQ(fw.error.find("Instruction limit"), 0u);
    }
};
}

TEST_F(Mc80Rom, OptionalFirmwareIc3Services)
{
    Firmware fw({rom.begin(), rom.end()});
    ASSERT_TRUE(fw.error.empty()) << fw.error;
    FirmwareTest::checkIc3(fw, events);
}

TEST_F(Mc80Rom, ModeChangesReleaseBothPortsBeforeNewInput)
{
    auto engine = std::make_shared<Firmware>(std::vector<uint8_t>(rom.begin(), rom.end()));
    const uint8_t note[] = {0x91, 60, 90};
    clap_event_list_add_midi(&events, note, 3, 0, 0);
    mc80_process(&events, 480);
    for (bool boot : {true, false}) {
        seq.setFirmware(boot ? engine : nullptr);
        clap_event_list_clear(&events);
        clap_event_list_add_midi(&events, note, 3, 0, 0);
        mc80_process(&events, 480);
        ASSERT_EQ(events.event_count, 65u);
        for (unsigned i = 0; i < 64; ++i) {
            const auto *cc = reinterpret_cast<const clap_event_midi_t *>(clap_event_list_get(&events, i));
            EXPECT_EQ(cc->header.time, 0u);
            EXPECT_EQ(cc->port_index, i / 32);
            EXPECT_EQ(cc->data[0], 0xb0 + (i / 2) % 16);
            EXPECT_EQ(cc->data[1], i % 2 ? 123 : 64);
            EXPECT_EQ(cc->data[2], 0);
        }
        const auto *last = reinterpret_cast<const clap_event_midi_t *>(clap_event_list_get(&events, 64));
        EXPECT_EQ(last->data[0], boot ? 0x90 : 0x91);
    }
}

TEST_F(Mc80Rom, MidiOverrunDrainsBeforeReleasingHeldNotes)
{
    seq.firmware = std::make_shared<Firmware>(std::vector<uint8_t>(rom.begin(), rom.end()));
    const uint8_t note[] = {0x90, 60, 90};
    const uint8_t cc[] = {0xb0, 7, 64};
    for (int port : {0, 1}) {
        const int capacity = port ? 4096 : 1024;
        clap_event_list_add_midi(&events, note, 3, 0, 0);
        for (int i = 0; i < capacity; ++i)
            clap_event_list_add_midi(&events, cc, 3, 0, port);
        // A final A message behind a full B queue must wait for the next block.
        if (port)
            clap_event_list_add_midi(&events, cc, 3, 0, 0);
        const uint8_t off[] = {0x80, 60, 0};
        clap_event_list_add_midi(&events, off, 3, 0, port);
        int count = 0, releases = 0;
        for (int block = 0; block < 12; ++block) {
            mc80_process(&events, 480);
            ASSERT_TRUE(seq.firmware->error.empty()) << seq.firmware->error;
            for (size_t i = 0; i < events.event_count; ++i) {
                const auto *msg = reinterpret_cast<const clap_event_midi_t *>(clap_event_list_get(&events, i));
                if (msg->data[1] == 123)
                    ++releases;
                else if (msg->data[1] == 7) {
                    ASSERT_EQ(releases, 0);
                    EXPECT_EQ(msg->port_index, count < capacity ? port : 0);
                    ++count;
                }
            }
            clap_event_list_clear(&events);
        }
        EXPECT_EQ(count, port ? capacity + 1 : capacity - 1);
        EXPECT_EQ(releases, 32);
    }
}

TEST_F(Mc80Rom, GuestMessagesKeepOrderAcrossFirmwareWork)
{
    Firmware fw({rom.begin(), rom.end()});
    const uint8_t note[] = {0x91, 60, 90};
    const uint8_t reset[] = {0xf0, 0x7e, 0x7f, 9, 1, 0xf7};
    fw.key(11);
    fw.key(7);
    clap_event_list_add_midi(&events, note, 3, 0, 0);
    clap_event_list_add_sysex(&events, reset, sizeof(reset), 0, 0);
    clap_event_list_add_midi(&events, note, 3, 0, 1);
    std::vector<int> order;
    for (int block = 0; block < 20; ++block) {
        fw.process(&events, 480);
        ASSERT_TRUE(fw.error.empty()) << fw.error;
        for (size_t i = 0; i < events.event_count; ++i) {
            const auto *e = clap_event_list_get(&events, i);
            if (e->type == CLAP_EVENT_MIDI_SYSEX) {
                auto *msg = reinterpret_cast<const clap_event_midi_sysex_t *>(e);
                ASSERT_EQ(msg->size, sizeof(reset));
                EXPECT_TRUE(std::equal(std::begin(reset), std::end(reset), msg->buffer));
                order.push_back(0xf0);
            } else
                order.push_back(reinterpret_cast<const clap_event_midi_t *>(e)->data[0]);
        }
        clap_event_list_clear(&events);
    }
    EXPECT_EQ(order, (std::vector<int>{0x90, 0xf0, 0x91}));
}

TEST_F(Mc80Rom, WheelMatchesSpacedPressesAndLeavesStopAvailable)
{
    Firmware fw({rom.begin(), rom.end()});
    auto advance = [&](Firmware &f, int blocks) {
        for (int i = 0; i < blocks; ++i) {
            clap_event_list_clear(&events);
            f.process(&events, 480);
        }
        ASSERT_TRUE(f.error.empty()) << f.error;
    };
    fw.key(10);
    advance(fw, 40);
    auto manual = fw;
    fw.turn(4);
    advance(fw, 40);
    for (int i = 0; i < 4; ++i) {
        manual.key(0x3a);
        advance(manual, 10);
    }
    EXPECT_EQ(fw.lcd, manual.lcd);
    fw.key(2);
    advance(fw, 20);
    fw.key(0x16);
    advance(fw, 20);
    fw.key(7);
    advance(fw, 315);
    ASSERT_TRUE(fw.lamp(2));
    fw.turn(49);
    fw.key(6);
    advance(fw, 80);
    EXPECT_FALSE(fw.lamp(2));
}

TEST_F(Mc80Rom, OptionalFirmwarePanelAndRecording)
{
    mc80_init(root.toUtf8().constData());
    midi_lcd_set_type(MIDI_LCD_MC80EX);
    MidiLcdWindow window;
    window.setPanelVisible(true, false);
    press(window, "Switch sequencer");
    ASSERT_TRUE(seq.firmware);
    EXPECT_TRUE(seq.firmware->error.empty()) << seq.firmware->error;
    auto digest = [] {
        const auto &lcd = seq.firmware->lcd;
        return QCryptographicHash::hash(QByteArray::fromRawData(reinterpret_cast<const char *>(lcd.data()), lcd.size()),
            QCryptographicHash::Sha256).toHex().toStdString();
    };
    EXPECT_EQ(digest(), "08717d7de365ec39ac178d39af5656783ebbf9abd76905fc1e454c537245ef45");
    EXPECT_FALSE(window.grab().isNull());
    const auto before = digest();
    auto *panel = dynamic_cast<Mc80Panel *>(window.findChild<QWidget *>(QString(), Qt::FindDirectChildrenOnly));
    ASSERT_TRUE(panel);
    EXPECT_FALSE(panel->needsUpdate());
    press(window, "MIDI test");
    auto *result = window.findChild<QMessageBox *>();
    ASSERT_TRUE(result);
    EXPECT_TRUE(result->text().contains("TEST 3 passed")) << result->text().toStdString();
    result->accept();
    EXPECT_EQ(digest(), before);
    press(window, "Select");
    mc80_process(&events, 480);
    const auto emptyList = digest();
    EXPECT_TRUE(panel->needsUpdate());
    EXPECT_EQ(emptyList, "f3ea412912d3d95852382ca7eefdbf42b75c4ed237050013ff344356733d0f3f");
    auto advance = [&](int ms) {
        for (int i = 0; i < ms; i += 10) {
            clap_event_list_clear(&events);
            mc80_process(&events, 480);
        }
        ASSERT_TRUE(seq.firmware->error.empty()) << seq.firmware->error;
    };
    press(window, "Play"); // Empty drive. Song Play and recording must still work.
    advance(150);
    EXPECT_EQ(digest(), emptyList);
    press(window, "Sequencer");
    advance(150);
    press(window, "Rec");
    advance(150);
    press(window, "Play");
    advance(3150);
    for (uint8_t status : {0x91, 0x81}) {
        clap_event_list_clear(&events);
        uint8_t msg[] = {status, 72, uint8_t(status == 0x91 ? 98 : 0)};
        clap_event_list_add_midi(&events, msg, 3, 0, 0);
        clap_event_list_add_midi(&events, msg, 3, 0, 1);
        mc80_process(&events, 480);
        ASSERT_EQ(events.event_count, 2);
        auto *direct = reinterpret_cast<const clap_event_midi_t *>(clap_event_list_get(&events, 1));
        auto *thru = reinterpret_cast<const clap_event_midi_t *>(clap_event_list_get(&events, 0));
        EXPECT_EQ(direct->port_index, 1);
        EXPECT_EQ(direct->data[0], status);
        EXPECT_EQ(thru->port_index, 0);
        EXPECT_EQ(thru->data[0], status - 1);
        advance(490);
    }
    press(window, "Stop");
    advance(750);
    press(window, "Top");
    advance(150);
    press(window, "Play");
    std::vector<int> times;
    for (int block = 0; block < 420; ++block) {
        advance(10);
        for (size_t i = 0; i < events.event_count; ++i) {
            auto *m = reinterpret_cast<const clap_event_midi_t *>(clap_event_list_get(&events, i));
            if (m->data[0] == 0x90 || m->data[0] == 0x80) {
                EXPECT_EQ(m->data[1], 72);
                EXPECT_EQ(m->data[2], times.empty() ? 98 : 0);
                times.push_back(480 * block + m->header.time);
            }
        }
    }
    ASSERT_EQ(times.size(), 2);
    EXPECT_EQ(times[1] - times[0], 24000);
}

TEST_F(Mc80Rom, QuantizeLongRecording)
{
    Firmware fw({rom.begin(), rom.end()});
    fw.key(2);                    // Sequencer
    fw.key(0x16);                 // Rec
    advanceFirmware(fw, 7, 3300); // Play through count-in
    ASSERT_TRUE(fw.lamp(2));
    const uint8_t on[] = {0x90, 60, 98}, off[] = {0x80, 60, 0};
    for (int block = 0; block < 4500; ++block) {
        clap_event_list_clear(&events);
        clap_event_list_add_midi(&events, on, 3, 0, 0);
        clap_event_list_add_midi(&events, off, 3, 0, 0);
        fw.process(&events, 480);
        ASSERT_TRUE(fw.error.empty()) << fw.error;
    }
    advanceFirmware(fw, 6);       // Stop
    advanceFirmware(fw, 0x18);    // F2 Quantize
    advanceFirmware(fw, 8, 1000); // F6 Execute
}

TEST_F(Mc80Rom, RecordStandbyEdits)
{
    const Firmware boot({rom.begin(), rom.end()});
    for (auto keys : {std::vector<int>{0x16, 0x44, 0x19, 0x19, 8, 4},
                      std::vector<int>{0x16, 7, 0x0a, 0x1f, 0x37, 8, 0x10},
                      std::vector<int>{0x16, 0x39, 0x14, 7}}) {
        auto fw = boot;
        for (int key : keys)
            advanceFirmware(fw, key, 600);
    }
}

TEST_F(Mc80Rom, EmptyDiskUtility)
{
    QTemporaryDir dir;
    const Firmware boot({rom.begin(), rom.end()});
    for (int size : {0, Floppy::dd, Floppy::hd}) {
        auto menu = boot;
        if (size) {
            Floppy disk;
            const auto path = dir.filePath(QString::number(size) + ".img");
            ASSERT_TRUE(disk.create(path, size).isEmpty());
            QFile file(path);
            ASSERT_TRUE(file.open(QIODevice::ReadOnly));
            const auto bytes = file.readAll();
            menu.mount({bytes.begin(), bytes.end()});
        }
        advanceFirmware(menu, -1, 500);
        advanceFirmware(menu, 0);    // Tools
        advanceFirmware(menu, 0x11); // Disk Utility
        for (int action : {1, 0x18, 0x19}) { // Copy, Delete, Move
            auto fw = menu;
            advanceFirmware(fw, action);
            advanceFirmware(fw, 0x37); // Enter
            EXPECT_EQ(fw.writes, 0u);
            EXPECT_EQ(fw.disk(), menu.disk());
            for (int key : {9, 2, 0x16}) // Exit, Sequencer, Rec
                advanceFirmware(fw, key);
            EXPECT_TRUE(fw.lamp(2));
            advanceFirmware(fw, 6);
            EXPECT_FALSE(fw.lamp(2));
        }
    }
}

TEST_F(Mc80Rom, FormatDiskPreservesRecording)
{
    QTemporaryDir dir;
    Firmware take({rom.begin(), rom.end()});
    advanceFirmware(take, 2);    // Sequencer
    advanceFirmware(take, 0x16); // Rec
    advanceFirmware(take, 7, 3300);
    const std::vector<uint8_t> notes[] = {{0x90, 60, 98}, {0x80, 60, 0}};
    for (const auto &note : notes) {
        clap_event_list_clear(&events);
        clap_event_list_add_midi(&events, note.data(), 3, 0, 0);
        take.process(&events, 480);
        advanceFirmware(take, -1, 200);
    }
    advanceFirmware(take, 6); // Stop

    for (int size : {Floppy::dd, Floppy::hd}) {
        auto fw = take;
        fw.mount(std::vector<uint8_t>(size, 0xaa));
        advanceFirmware(fw, -1, 500);
        for (int key : {0, 0x11, 8, 0x10, 8, 8}) // Tools, Disk Utility, Menu, Format, name, warning
            advanceFirmware(fw, key);
        ASSERT_EQ(fw.writes, 0u);
        advanceFirmware(fw, 8); // Confirm format
        ASSERT_TRUE(fw.error.empty()) << fw.error;
        ASSERT_GE(fw.writes, 160u);
        EXPECT_EQ(fw.disk().back(), 0xe5);
        auto image = [&] {
            return QByteArray::fromRawData(reinterpret_cast<const char *>(fw.disk().data()), fw.disk().size());
        };
        ASSERT_TRUE(Floppy::validImage(image()));

        for (int key : {9, 2, 0x11, 8, 8, 8}) // Exit, Sequencer, Save Song and confirm
            advanceFirmware(fw, key);
        const auto path = dir.filePath(QString::number(size) + ".img");
        ASSERT_TRUE(Floppy::writeNew(path, image()).isEmpty());
        Floppy disk;
        ASSERT_TRUE(disk.insert(path).isEmpty());
        Song saved;
        ASSERT_TRUE(readSvq(disk.songs().value("NEWSONG1.SVQ"), saved));
        ASSERT_EQ(saved.events.size(), 3u);
        EXPECT_EQ(saved.events[1].data, notes[0]);
        EXPECT_EQ(saved.events[2].data, notes[1]);
    }
}

TEST_F(Mc80Rom, PatternWithTempoOpenDuringRecording)
{
    const Firmware boot({rom.begin(), rom.end()});
    for (int wait : {400, 2600}) { // Count-in and active recording.
        auto fw = boot;
        advanceFirmware(fw, 0x16); // Rec
        advanceFirmware(fw, 0x0a); // Tempo
        advanceFirmware(fw, 7, wait);
        for (int key : {0x1f, 8, 0x37, 0x10, 0x19})
            advanceFirmware(fw, key);
        EXPECT_TRUE(fw.lamp(2));
        EXPECT_FALSE(fw.lamp(14));
        advanceFirmware(fw, 6); // Stop
        EXPECT_FALSE(fw.lamp(2));
        advanceFirmware(fw, 0x1f);
        EXPECT_TRUE(fw.lamp(14)); // Pattern is available again.
    }
}

TEST_F(Mc80Rom, PatternFromArpeggioDuringRecording)
{
    Firmware standby({rom.begin(), rom.end()});
    advanceFirmware(standby, 0x16); // Rec
    for (int wait : {400, 3300}) { // Count-in and active recording.
        for (int key : {0x11, 0x51}) { // F5 and Shift+F5
            SCOPED_TRACE(wait);
            SCOPED_TRACE(key);
            auto fw = standby;
            advanceFirmware(fw, 7, wait);
            advanceFirmware(fw, key);
            advanceFirmware(fw, 0x1f); // Pattern
            EXPECT_FALSE(fw.lamp(14));
            EXPECT_TRUE(fw.lamp(2));
            advanceFirmware(fw, 6); // Stop
            EXPECT_FALSE(fw.lamp(2));
            advanceFirmware(fw, 0x1f);
            EXPECT_TRUE(fw.lamp(14));
        }
    }
    advanceFirmware(standby, 0x1f);
    EXPECT_TRUE(standby.lamp(14));
}

TEST_F(Mc80Rom, QuickPlaySysEx)
{
    QTemporaryDir dir;
    const auto path = dir.filePath("reset.img");
    Floppy disk;
    ASSERT_TRUE(disk.create(path, Floppy::hd).isEmpty());
    std::vector<uint8_t> reset{0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0, 0x7f, 0, 0x41, 0xf7};
    std::vector<uint8_t> data(100);
    for (unsigned i = 0; i < data.size(); ++i)
        data[i] = i;
    data[0] = 0xf0;
    data[1] = 0x7d;
    data.back() = 0xf7;
    Song song{"Reset", {{0, reset}, {100, data}, {300, {0x90, 60, 80}}, {360, {0x80, 60, 0}}}, 480};
    ASSERT_TRUE(disk.add("01TEST.MID", writeMidi(song)).isEmpty());
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    Firmware fw({rom.begin(), rom.end()});
    fw.mount({bytes.begin(), bytes.end()});
    size_t received = 0;
    for (int block = 0; block < 250; ++block) {
        if (block == 50)
            fw.key(11); // Select
        if (block == 68)
            fw.key(7); // Play
        clap_event_list_clear(&events);
        fw.process(&events, 480);
        ASSERT_TRUE(fw.error.empty()) << fw.error;
        for (size_t i = 0; i < events.event_count; ++i) {
            const auto *e = clap_event_list_get(&events, i);
            if (e->type != CLAP_EVENT_MIDI_SYSEX)
                continue;
            const auto *msg = reinterpret_cast<const clap_event_midi_sysex_t *>(e);
            ASSERT_LT(received, 2u);
            EXPECT_EQ(std::vector<uint8_t>(msg->buffer, msg->buffer + msg->size), song.events[received].data);
            ++received;
        }
    }
    EXPECT_EQ(received, 2u);
}

TEST_F(Mc80Rom, FirmwareDiskWarning)
{
    QTemporaryDir dir;
    const auto path = dir.filePath("loop.img");
    Floppy disk;
    ASSERT_TRUE(disk.create(path, Floppy::hd).isEmpty());
    ASSERT_TRUE(disk.add("01TEST.MID", QByteArray(800, 'a')).isEmpty());
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    ASSERT_TRUE(Floppy::validImage(file.readAll()));
    for (int offset : {512, 5120}) {
        ASSERT_TRUE(file.seek(offset + 3));
        ASSERT_TRUE(file.putChar(2));
    }
    file.close();
    mc80_init(root.toUtf8().constData());
    midi_lcd_set_type(MIDI_LCD_MC80EX);
    MidiLcdWindow window;
    window.setPanelVisible(true, false);
    press(window, "Switch sequencer");
    ASSERT_TRUE(seq.firmware);
    press(window, "Disk Utility");
    auto *dialog = window.findChild<QFileDialog *>();
    ASSERT_TRUE(dialog);
    for (auto choice : {QMessageBox::Cancel, QMessageBox::Yes}) {
        dialog->fileSelected(path);
        auto *box = window.findChild<QMessageBox *>();
        ASSERT_TRUE(box);
        EXPECT_EQ(box->defaultButton(), box->button(QMessageBox::Cancel));
        EXPECT_TRUE(seq.firmware->disk().empty());
        box->button(choice)->click();
        delete box;
    }
    EXPECT_EQ(seq.firmware->disk().size(), Floppy::hd);
}

TEST_F(Mc80Rom, OptionalFirmwareDiskRoundTrip)
{
    QTemporaryDir dir;
    for (int size : {Floppy::dd, Floppy::hd}) {
        const auto path = dir.filePath(QString::number(size) + ".img");
        Floppy floppy;
        ASSERT_TRUE(floppy.create(path, size).isEmpty());
        seq.firmware = std::make_shared<Firmware>(std::vector<uint8_t>(rom.begin(), rom.end()));
        auto &fw = *seq.firmware;
        auto insert = [&] {
            QFile disk(path);
            ASSERT_TRUE(disk.open(QIODevice::ReadOnly));
            const auto bytes = disk.readAll();
            fw.mount({bytes.begin(), bytes.end()});
        };
        auto press = [&](int scan, int ms) {
            fw.key(scan);
            for (int i = 0; i < ms; i += 10) {
                clap_event_list_clear(&events);
                mc80_process(&events, 480);
            }
            ASSERT_TRUE(fw.error.empty()) << fw.error;
        };
        Floppy exported;
        auto save = [&](const QString &suffix) {
            press(0x11, 400);
            press(8, 300);
            press(8, 600);
            press(8, 10);
            // Overflow the receive ring while IC5 is saving, then reopen the image.
            const uint8_t cc[] = {0xb0, 7, 64};
            clap_event_list_clear(&events);
            for (int i = 0; i < 1025; ++i)
                clap_event_list_add_midi(&events, cc, 3, 0, 0);
            mc80_process(&events, 480);
            press(-1, 1780);
            ASSERT_GT(fw.writes, 0u);
            QFile out(path + suffix);
            ASSERT_TRUE(out.open(QIODevice::WriteOnly | QIODevice::NewOnly));
            ASSERT_EQ(out.write(reinterpret_cast<const char *>(fw.disk().data()), fw.disk().size()), size);
            out.close();
            ASSERT_TRUE(exported.insert(out.fileName()).isEmpty());
        };
        insert();
        press(-1, 500);
        press(11, 150);
        const auto emptyList = fw.lcd;
        press(7, 150);
        EXPECT_EQ(fw.lcd, emptyList);
        EXPECT_EQ(fw.writes, 0u);
        press(2, 150);
        if (size == Floppy::dd) {
            press(0x16, 150);
            press(7, 3150);
            for (int n = 0; n < 256; ++n) {
                for (uint8_t status : {0x90, 0x80}) {
                    clap_event_list_clear(&events);
                    uint8_t note[] = {status, uint8_t(60 + n % 8), uint8_t(status == 0x90 ? 98 : 0)};
                    clap_event_list_add_midi(&events, note, 3, 0, 0);
                    mc80_process(&events, 480);
                    press(-1, 40);
                }
            }
            press(6, 800);
            save(".take");
            Song take;
            ASSERT_TRUE(readSvq(exported.songs().value("NEWSONG1.SVQ"), take));
            ASSERT_EQ(take.events.size(), 513u);
            for (int n = 0; n < 256; ++n) {
                ASSERT_EQ(take.events[2 * n + 1].data, (std::vector<uint8_t>{0x90, uint8_t(60 + n % 8), 98}));
                ASSERT_EQ(take.events[2 * n + 2].data, (std::vector<uint8_t>{0x80, uint8_t(60 + n % 8), 0}));
            }
        }
        fw.mount({});
        press(-1, 500);

        // Keep the first note isolated for the Quick Play timing check below.
        Song song{"Test", {{240, {0x90, 64, 90}}, {600, {0x80, 64, 0}}}, 960};
        if (size == Floppy::hd) {
            song.events[0].port = song.events[1].port = 1;
            for (int n = 1; n < 1024; ++n) {
                const int tick = 2880 + n * 120;
                const auto key = uint8_t(60 + n % 8);
                song.events.push_back({tick, {0x90, key, 90}});
                song.events.push_back({tick + 90, {0x80, key, 0}});
            }
            song.end = song.events.back().tick + 30;
        }
        const auto midi = writeMidi(song, true);
        Song decoded;
        ASSERT_TRUE(readMidi(midi, decoded));
        ASSERT_EQ(decoded.events.size(), song.events.size());
        EXPECT_EQ(decoded.events.front().port, song.events.front().port);
        ASSERT_TRUE(floppy.add("01TEST.MID", midi).isEmpty());
        insert();
        press(-1, 500);
        if (size == Floppy::hd) {
            press(0x3f, 600); // Song 1, Enter, Load.
            press(0x37, 600);
        } else
            press(11, 40);
        press(8, 1500);
        if (size == Floppy::dd)
            press(8, 1500); // Confirm replacing the recorded song in IC5 RAM.
        else {
            // IC5 Track Info: track 2, Out, change 1 to 2.
            for (int scan : {8, 0x38, 0x39, 0x39, 0x3a, 2})
                press(scan, 200);
        }
        save(".copy");
        EXPECT_EQ(exported.songs().value("01TEST.MID"), midi);
        Song saved;
        ASSERT_TRUE(readSvq(exported.songs().value("01TEST.SVQ"), saved));
        ASSERT_EQ(saved.events.size(), song.events.size() + 1);
        EXPECT_EQ(saved.events[0].tempo, 500000);
        for (size_t i = 0; i < song.events.size(); ++i) {
            ASSERT_EQ(saved.events[i + 1].tick, song.events[i].tick) << i;
            ASSERT_EQ(saved.events[i + 1].data, song.events[i].data) << i;
            ASSERT_EQ(saved.events[i + 1].port, song.events[i].port) << i;
        }
        auto image = fw.disk();
        fw.mount({});
        press(-1, 500);
        EXPECT_TRUE(fw.disk().empty());

        // Reload the firmware's own FILELIST.SVL and play the exported SVQ.
        fw.mount(std::move(image));
        press(-1, 500);
        press(11, 40);
        press(0x38, 40);
        fw.key(7);
        std::vector<int> times;
        for (int block = 0; block < 250; ++block) {
            press(-1, 10);
            for (size_t i = 0; i < events.event_count; ++i) {
                auto *m = reinterpret_cast<const clap_event_midi_t *>(clap_event_list_get(&events, i));
                if (m->data[0] == 0x90 || m->data[0] == 0x80) {
                    EXPECT_EQ(m->data[1], 64);
                    EXPECT_EQ(m->port_index, song.events.front().port);
                    times.push_back(block * 480 + m->header.time);
                }
            }
        }
        ASSERT_EQ(times.size(), 2);
        EXPECT_EQ(times[1] - times[0], 18000);
    }
}
