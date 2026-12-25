// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_rolandroms.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <algorithm>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <QSet>
#include <QSemaphore>
#include <86box/ini.h>
#include <86box/config.h>
#include <gtest/gtest.h>

TEST(RolandRoms, NativeRequiresOneCompleteDirectoryAndCorrectHashes)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    QDir dir(root.path());
    ASSERT_TRUE(dir.mkpath("nested/set"));
    ASSERT_TRUE(dir.mkdir("other"));
    RolandRomSet set{ "scc1", "test", {} };
    for (const auto *name : { "rom.bin", "wave.bin" }) {
        const QByteArray bytes(name);
        const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
        RolandRomSet::Chip chip{ name, size_t(bytes.size()), {} };
        std::copy(digest.begin(), digest.end(), chip.sha256.begin());
        set.chips.push_back(chip);
        QFile file(dir.filePath(QString("nested/set/") + name));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(bytes), bytes.size());
    }
    const auto found = RolandRoms::scan(root.path(), { set });
    ASSERT_EQ(found.size(), 1);
    EXPECT_EQ(found.first().folder, dir.filePath("nested/set"));
    EXPECT_EQ(found.first().model, -1);
    const auto wave = dir.filePath("nested/set/wave.bin");
    ASSERT_TRUE(QFile::rename(wave, dir.filePath("other/wave.bin")));
    EXPECT_TRUE(RolandRoms::scan(root.path(), { set }).isEmpty());
    QFile bad(wave);
    ASSERT_TRUE(bad.open(QIODevice::WriteOnly));
    ASSERT_EQ(bad.write("wave.bad"), 8);
    bad.close();
    EXPECT_TRUE(RolandRoms::scan(root.path(), { set }).isEmpty());
    EXPECT_TRUE(RolandRoms::scan({}, { set }).isEmpty());
}

// The Yamaha DB50XG and DB60XG: the same two wave ROMs, another program ROM.
TEST(RolandRoms, FindsBoardsThatShareFilesInTheirOwnFoldersAndInOneFolder)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    QDir dir(root.path());
    const auto chip = [](const char *name, const QByteArray &bytes) {
        RolandRomSet::Chip chip{ name, size_t(bytes.size()), {} };
        const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
        std::copy(digest.begin(), digest.end(), chip.sha256.begin());
        return chip;
    };
    const std::vector<RolandRomSet> sets = {
        { "db50xg", "", { chip("xr253a0.ic7", "program 50"), chip("xq730b0.ic9", "wave 1"), chip("xq731b0.ic10", "wave 2") } },
        { "db60xg", "", { chip("xr560b0.ic7", "program 60"), chip("xq730b0.ic9", "wave 1"), chip("xq731b0.ic10", "wave 2") } }
    };
    const auto write = [&](const QString &path, const QByteArray &bytes) {
        QFile file(dir.filePath(path));
        return dir.mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    for (const auto *folder : { "lib/db50xg/", "lib/db60xg/", "one/" }) {
        ASSERT_TRUE(write(QString(folder) + "xq730b0.ic9", "wave 1"));
        ASSERT_TRUE(write(QString(folder) + "xq731b0.ic10", "wave 2"));
    }
    ASSERT_TRUE(write("lib/db50xg/xr253a0.ic7", "program 50"));
    ASSERT_TRUE(write("lib/db60xg/xr560b0.ic7", "program 60"));
    ASSERT_TRUE(write("one/xr253a0.ic7", "program 50"));
    ASSERT_TRUE(write("one/xr560b0.ic7", "program 60"));

    const auto folders = [&](const QString &from) {
        QMap<QString, QString> found;
        for (const auto &match : RolandRoms::scan(dir.filePath(from), sets, {})) {
            EXPECT_FALSE(found.contains(match.device));
            EXPECT_EQ(match.model, -1);
            found.insert(match.device, dir.relativeFilePath(match.folder));
        }
        return found;
    };
    EXPECT_EQ(folders("lib"), (QMap<QString, QString>{ { "db50xg", "lib/db50xg" }, { "db60xg", "lib/db60xg" } }));
    EXPECT_EQ(folders("one"), (QMap<QString, QString>{ { "db50xg", "one" }, { "db60xg", "one" } }));
    // A program ROM under the other board's name is not that board.
    ASSERT_TRUE(write("lib/db60xg/xr560b0.ic7", "program 50"));
    EXPECT_EQ(folders("lib"), (QMap<QString, QString>{ { "db50xg", "lib/db50xg" } }));
}

TEST(RolandRoms, NativeUsesTheFilesystemsCaseRules)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    QDir dir(root.path());
    QFile file(dir.filePath("ROM.BIN"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write("good"), 4);
    file.close();

    RolandRomSet set{ "scc1", "test", { { "rom.bin", 4, {} } } };
    const auto digest = QCryptographicHash::hash("good", QCryptographicHash::Sha256);
    std::copy(digest.begin(), digest.end(), set.chips[0].sha256.begin());
    const auto scan = [&] { return RolandRoms::scan(root.path(), { set }, {}); };
    const bool resolves = QFileInfo::exists(dir.filePath("rom.bin"));
    EXPECT_EQ(scan().size(), resolves ? 1 : 0);
    if (!resolves) {
        QFile other(dir.filePath("rom.bin"));
        ASSERT_TRUE(other.open(QIODevice::WriteOnly));
        ASSERT_EQ(other.write("oops"), 4);
        other.close();
        EXPECT_TRUE(scan().isEmpty());
    }
}

TEST(RolandRoms, ScanRootMustBeAnAbsoluteReadableDirectoryThatFitsTheIni)
{
    using RolandRoms::scanRootError;
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    EXPECT_TRUE(scanRootError(root.path()).isEmpty());
    EXPECT_FALSE(scanRootError({}).isEmpty());
    EXPECT_FALSE(scanRootError(".").isEmpty());
    EXPECT_FALSE(scanRootError(root.filePath("missing")).isEmpty());
    QFile file(root.filePath("rom.bin"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    EXPECT_FALSE(scanRootError(file.fileName()).isEmpty());
    const auto invalid = root.path() + "\n";
    EXPECT_EQ(scanRootError(invalid), RolandRoms::pathError(invalid, false));
}

TEST(RolandRoms, PathsFitTheIniAndRoundTripAsOneFolder)
{
    using RolandRoms::pathError;
    EXPECT_TRUE(pathError({}, true).isEmpty());
    const QString limit = QString(255, QChar(0xe9)) + 'a';
    EXPECT_TRUE(pathError(limit, true).isEmpty());
    EXPECT_FALSE(pathError(limit + 'b', false).isEmpty());
    EXPECT_FALSE(pathError("a\nb", true).isEmpty());
    EXPECT_FALSE(pathError("a\rb", false).isEmpty());
    EXPECT_FALSE(pathError(QString(1, QChar::Null), true).isEmpty());
    const QString list = QString("one") + QDir::listSeparator() + "two";
    EXPECT_FALSE(pathError(list, true).isEmpty());
    EXPECT_TRUE(pathError(list, false).isEmpty());
}

TEST(RolandRoms, MuntStoresOnlyCompleteSetsAndCanRestorePackagedRoms)
{
    const auto section = "Test Munt";
    RolandRoms::Match match{ "mt32" };
    match.control = "/test/control-a";
    match.save(section);
    EXPECT_FALSE(config_find_section(section));
    match.revision = "v1.07";
    match.controlB = "/test/control-b";
    match.pcm = "/shared/pcm";
    match.save(section);
    EXPECT_FALSE(match.changed(section));
    EXPECT_STREQ(config_get_string(section, "control_rom_b", nullptr), "/test/control-b");
    EXPECT_STREQ(config_get_string(section, "rom_revision", nullptr), "v1.07");
    RolandRoms::Match packaged{ "mt32" };
    EXPECT_TRUE(packaged.changed(section));
    packaged.save(section);
    EXPECT_FALSE(packaged.changed(section));
}

#ifdef USE_MUNT
TEST(RolandRoms, MuntRecognizesLocalGenerationsAndSharedPcm)
{
    const auto root = qEnvironmentVariable("ROLAND_ROM_DIR");
    if (root.isEmpty() || !QDir(root).exists("mt32old") || !QDir(root).exists("mt32new"))
        GTEST_SKIP();
    QSet<QString> found;
    for (const auto &match : RolandRoms::scan(root, {}, {})) {
        ASSERT_TRUE(match.isMunt());
        EXPECT_TRUE(match.verifyMunt());
        auto stale = match;
        stale.revision = "replaced";
        EXPECT_FALSE(stale.verifyMunt());
        EXPECT_TRUE(QFile::exists(match.control));
        EXPECT_TRUE(QFile::exists(match.pcm));
        if (!match.controlB.isEmpty()) {
            EXPECT_TRUE(QFile::exists(match.controlB));
        }
        found.insert(match.device);
    }
    EXPECT_TRUE(found.contains("mt32"));
    EXPECT_TRUE(found.contains("mt32_new"));
}
#endif

TEST(RolandRoms, PluginRecognizesLocalLibrary)
{
    const auto root = qEnvironmentVariable("ROLAND_ROM_DIR");
    if (root.isEmpty())
        GTEST_SKIP() << "Set ROLAND_ROM_DIR to a local library of complete sets";
    const QDir dir(root);
    ASSERT_TRUE(dir.exists());
    QSet<int> found;
    for (const auto &match : RolandRoms::scan(root, {}))
        found.insert(match.model);

    // Shared waves can put a model's selected directory above its firmware.
    const struct { const char *folder; int model; } expected[] = {
        { "sc55", 0 }, { "sc55mk2", 1 }, { "sc155mk2", 1 }, { "sc55st", 2 },
        { "scc1a", 3 }, { "cm300", 4 }, { "scb55", 5 }, { "rlp3237", 6 },
        { "sc155", 7 }, { "sc55mk2", 8 }, { "sc155mk2", 8 }, { "sc88", 9 },
        { "sc88vl", 10 }, { "xpgs", 11 }, { "sc88pro", 12 }, { "sk88pro", 13 },
        { "vegspro", 29 }, { "sc880", 15 }, { "sc8820", 16 }, { "sc8850", 17 },
        { "cm32p", 22 }, { "mv30", 25 }, { "nu10b", 26 }, { "nu20b", 27 }, { "miig5", 28 }
    };
    for (const auto &entry : expected) {
        if (QFileInfo(dir, entry.folder).isDir()) {
            EXPECT_TRUE(found.contains(entry.model)) << entry.folder << " model " << entry.model;
        }
    }
    if (QFileInfo(dir, "scc1").isDir()) {
        EXPECT_TRUE(found.contains(3) || found.contains(4));
    }
}

TEST(RolandRoms, PluginUsesSmallestReachableUnambiguousFolder)
{
    const auto root = qEnvironmentVariable("ROLAND_ROM_DIR");
    if (root.isEmpty() || !QDir(root).exists("vegspro/vegspro_control.bin"))
        GTEST_SKIP() << "Supply the optional VE-GS Pro set";

    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    QDir dir(temp.path());
    const QString deep = "a/b/c/d/e/f/g";
    ASSERT_TRUE(dir.mkpath(deep));
    const QDir source(QDir(root).filePath("vegspro"));
    const QDir set(dir.filePath(deep));
    for (const auto &name : source.entryList({ "vegspro_*.bin" }, QDir::Files))
        ASSERT_TRUE(QFile::copy(source.filePath(name), set.filePath(name)));

    const auto scan = [&] { return RolandRoms::scan(temp.path(), {}); };
    // A conflicting sibling cannot shadow the self-contained set seven levels down.
    const auto conflict = dir.filePath("VEGSPRO_WAVE1.BIN");
    ASSERT_TRUE(QFile::copy(set.filePath("vegspro_wave0.bin"), conflict));
    auto found = scan();
    ASSERT_EQ(found.size(), 1);
    EXPECT_EQ(found.first().model, 29);
    EXPECT_EQ(found.first().folder, set.path());

    const auto control = set.filePath("vegspro_control.bin");
    ASSERT_TRUE(QFile::rename(control, dir.filePath("control.bin")));
    ASSERT_TRUE(QFile::remove(conflict));
    EXPECT_TRUE(scan().isEmpty()); // Waves lie beyond the plugin's sixth level.
    ASSERT_TRUE(QFile::rename(dir.filePath("control.bin"), dir.filePath("a/control.bin")));
    found = scan();
    ASSERT_EQ(found.size(), 1);
    EXPECT_EQ(found.first().folder, dir.filePath("a"));
    ASSERT_TRUE(QFile::copy(set.filePath("vegspro_wave0.bin"), dir.filePath("a/VEGSPRO_WAVE1.BIN")));
    EXPECT_TRUE(scan().isEmpty());
}

TEST(RolandRoms, PluginCatalogHasUniqueVerifiedChips)
{
    QSet<QByteArray> seen;
    int cm300 = 0, internal = 0, program = 0;
    for (const auto &chip : RolandRoms::emu88Chips) {
        EXPECT_EQ(chip.sha256.size(), 64);
        EXPECT_EQ(QByteArray::fromHex(chip.sha256).toHex(), chip.sha256);
        EXPECT_FALSE(seen.contains(chip.sha256));
        seen.insert(chip.sha256);
        QSet<int> models;
        for (const auto &slot : chip.names) {
            EXPECT_NE(slot.model, 14); // VE-GS Pro belongs to MC-80EX.
            EXPECT_FALSE(models.contains(slot.model));
            models.insert(slot.model);
            cm300 += !qstrcmp(slot.filename, "cm300_program.bin");
            internal += !qstrcmp(slot.filename, "sc55mk1_internal.bin");
            program += !qstrcmp(slot.filename, "sc55mk1_program.bin");
        }
    }
    EXPECT_EQ(cm300, 2);
    EXPECT_EQ(internal, 4);
    EXPECT_EQ(program, 5);
}

TEST(RolandRoms, PluginRequiresCompatibleFirmwareAndHonorsNamedOverrides)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    QDir dir(root.path());
    ASSERT_TRUE(dir.mkpath("set/pcm"));
    // Use eight bytes of each published hash as synthetic file contents.
    auto chips = RolandRoms::emu88Chips;
    for (auto &chip : chips) {
        chip.size = 8;
        chip.sha256 = QCryptographicHash::hash(chip.sha256.left(8), QCryptographicHash::Sha256).toHex();
    }
    const auto write = [&](const QString &name, const char *data) {
        QFile file(dir.filePath(name));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(data), 8);
    };
    const auto scan = [&] { return RolandRoms::scan(root.path(), {}, chips); };
    write("set/pcm/a", "5655509a");
    write("set/pcm/b", "c655b159");
    write("set/pcm/c", "334b2d16");
    write("SC55MK1_WAVE0.BIN", "conflict");
    // SC-55 v1.00, v1.10, v2.00, v1.20 and v1.21 respectively.
    const char *internal[] = { "b4ecf44b", "2fe88ec3", "24a65c97", "7e1bacd1" };
    const char *program[] = { "014e2e21", "ec064d6c", "f5dac35d", "22ce6ca5", "effc6132" };
    for (int i = 0; i < 4; ++i) {
        write("set/internal", internal[i]);
        for (int j = 0; j < 5; ++j) {
            write("set/sc55mk1_program.bin", program[j]);
            EXPECT_EQ(scan().size(), i == std::min(j, 3) ? 1 : 0) << i << ", " << j;
        }
    }
    auto found = scan();
    ASSERT_EQ(found.size(), 1);
    EXPECT_TRUE(RolandRoms::scan(root.path(), {}, {}).isEmpty());
    EXPECT_EQ(found.first().model, 0);
    EXPECT_EQ(found.first().revision, "v1.21");
    EXPECT_EQ(found.first().folder, dir.filePath("set"));
    write("set/pcm/SC55MK1_PROGRAM.BIN", program[0]);
    EXPECT_TRUE(scan().isEmpty());
    write("set/pcm/SC55MK1_PROGRAM.BIN", program[4]);
    EXPECT_EQ(scan().size(), 1);
    write("set/SC55MK1_INTERNAL.BIN", internal[0]);
    EXPECT_TRUE(scan().isEmpty());
    write("set/SC55MK1_INTERNAL.BIN", "conflict");
    EXPECT_TRUE(scan().isEmpty());

    write("cm300_internal.bin", "72ed3548");
    write("wave0", "40c093cb");
    write("wave1", "9bbbcac7");
    write("wave2", "5b753f6c");
    for (const auto *rom : { "0283d32e", "fef1acb1" }) {
        write("cm300_program.bin", rom);
        found = scan();
        ASSERT_EQ(found.size(), 1);
        EXPECT_EQ(found.first().model, 4);
    }

    QSemaphore ready, start;
    auto *worker = QThread::create([&] {
        ready.release();
        start.acquire();
        found = scan();
    });
    worker->start();
    ready.acquire();
    worker->requestInterruption();
    start.release();
    worker->wait();
    delete worker;
    EXPECT_TRUE(found.isEmpty());
}

TEST(RolandRoms, OnlySavingChangedSelectionsWritesTheVmConfig)
{
    constexpr auto section = "Test synth";
    RolandRoms::Match staged{ "88emu", {}, {}, 0, 100 };
    EXPECT_FALSE(staged.changed(section));
    staged.save(section);
    EXPECT_EQ(config_find_section(section), nullptr);
    staged.folder = "/roms/音";
    EXPECT_TRUE(staged.changed(section));
    staged.model = 14;
    staged.gain = 147;
    EXPECT_EQ(config_find_section(section), nullptr);
    staged.save(section);
    EXPECT_FALSE(staged.changed(section));
    EXPECT_STREQ(config_get_string(section, "rom_path", nullptr), staged.folder.toUtf8().constData());
    EXPECT_EQ(config_get_int(section, "model", -1), 14);
    EXPECT_EQ(config_get_int(section, "output_gain", -1), 147);
    staged.gain = -1;
    EXPECT_FALSE(staged.changed(section));
    staged.model = 12;
    EXPECT_TRUE(staged.changed(section));
    staged.save(section);
    EXPECT_EQ(config_get_int(section, "output_gain", -1), 147);
    staged.gain = 0;
    EXPECT_TRUE(staged.changed(section));
    staged.folder = QString(512, 'x');
    staged.save(section);
    EXPECT_EQ(config_get_int(section, "output_gain", -1), 147);
    RolandRoms::Match native{ "scc1", {}, "/scc1" };
    native.save("Test native");
    EXPECT_FALSE(native.changed("Test native"));
    EXPECT_EQ(config_get_int("Test native", "model", -1), -1);
}
