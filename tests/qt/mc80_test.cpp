// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_mc80_song.hpp"
#include "qt_mc80_floppy.hpp"
#include <QTemporaryDir>
#include "qt_midilcd.hpp"
#include <86box/midi_lcd.h>
#include <QAbstractButton>
#include <QDir>
#include <QFile>
#include <gtest/gtest.h>

using namespace MC80;

class Mc80 : public testing::Test {
protected:
    clap_event_list_t events{};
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

TEST_F(Mc80, PanelAndExpansionBoard)
{
    midi_lcd_set_type(MIDI_LCD_MC80EX);
    MidiLcdWindow window;
    window.setPanelVisible(true, false);
    EXPECT_EQ(window.windowTitle(), "Roland MC-80EX");
    auto press = [&](const QString &name) {
        for (auto *button : window.findChildren<QAbstractButton *>()) {
            if (button->accessibleName() == name) {
                button->click();
                return;
            }
        }
        FAIL() << name.toStdString();
    };
    press("Rec");
    EXPECT_TRUE(seq.recording);
    press("Stop");
    EXPECT_FALSE(seq.recording);
    press("Inc");
    EXPECT_EQ(seq.bpm, 121);
    press("Track 16");
    EXPECT_EQ(seq.mute, 0x8000);
    press("Tools");
    press("F3");
    press("F6");
    press("F3");
    mc80_process(&events, 480);
    ASSERT_EQ(events.event_count, 1);
    EXPECT_EQ(clap_event_list_get(&events, 0)->type, CLAP_EVENT_MIDI_SYSEX);
    EXPECT_FALSE(window.grab().isNull());
}

TEST_F(Mc80, OptionalFirmwareDemo)
{
    const auto root = qEnvironmentVariable("ROLAND_ROM_DIR");
    QFile file(QDir(root).filePath("mc80/MITK1.ROM"));
    if (root.isEmpty() || !file.open(QIODevice::ReadOnly))
        GTEST_SKIP() << "Supply the optional MC-80 v1.15 flash";
    Song song;
    ASSERT_TRUE(readDemo(file.readAll(), song));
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
