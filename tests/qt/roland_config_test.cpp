// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_rolandconfig.hpp"
#include "qt_filefield.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#ifdef USE_YAMAHA
#include "../../src/sound/yamaha/yamaha_xg.h"
#endif
extern "C" {
#include <86box/device.h>
}

namespace {
const device_config_t mpuOptions[] = {
    { "irq", "IRQ", CONFIG_SELECTION, nullptr, 2, nullptr, {}, { { "IRQ 2", 2 }, { "IRQ 5", 5 } } },
    { "", "", CONFIG_END }
};
const device_config_t pluginOptions[] = {
    { "model", "Model", CONFIG_SELECTION, nullptr, 0, nullptr, {},
      { { "SC-55", 0 }, { "SC-55mkII", 1 }, { "SCC-1A", 3 }, { "SCB-55", 5 },
        { "VE-GS Pro", 14 }, { "MT-32 1.x", 18 }, { "MT-32 2.x", 19 }, { "MC-80EX", 29 } } },
    { "output_gain", "Gain", CONFIG_SPINNER, nullptr, 100, nullptr, { 0, 400, 1 } },
    { "", "", CONFIG_END }
};

device_t device(const char *name, const char *id, const device_config_t *options = nullptr)
{
    device_t d{};
    d.name = name;
    d.internal_name = id;
    d.config = options;
    return d;
}
const auto card = device("Roland SCC-1", "scc1");
const auto mpu = device("Test MPU", "mpu", mpuOptions);
const auto sc55 = device("Roland SC-55 v1.21", "sc55");
const auto plugin = device("Test 88emu", "88emu", pluginOptions);
const auto munt = device("Roland MT-32 Emulation", "mt32");
const auto newer = device("Roland MT-32 (New) Emulation", "mt32_new");
const QMap<int, Roland::Output> devices = {
    { 1, { &card, &mpu, true, false, 0, { "scc1" }, {} } },
    { 2, { &sc55, &sc55, true, false, 0, { "sc55" }, {} } },
    { 3, { &plugin, &plugin, true, false, ~uint64_t(0), { "88emu", {}, {}, 0 }, {} } },
    { 4, { &munt, &munt, true, true, 0, { "mt32" }, {} } },
    { 5, { &newer, &newer, true, true, 0, { "mt32_new" }, {} } }
};

// Waits for the scan that is running.
bool scanned(Roland::Config &dialog)
{
    auto *button = dialog.findChild<QPushButton *>("scan");
    QElapsedTimer timer;
    timer.start();
    while (!button->isEnabled() && timer.elapsed() < 5000)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    return button->isEnabled();
}

bool rescan(Roland::Config &dialog)
{
    dialog.findChild<QPushButton *>("scan")->click();
    return scanned(dialog);
}

TEST(RolandConfig, HardwareFirstWithExplicitEngineAndStagedGain)
{
    QTemporaryDir dir;
    RolandRoms::ScanCache cache{ dir.path(), { { "sc55", "mk1-v1.21", dir.path() },
                                             { "88emu", "v1.21", dir.path(), 0 } } };
    Roland::Config dialog(nullptr, devices, 0, dir.path(), cache, {});
    auto *model = dialog.findChild<QComboBox *>("model");
    model->setCurrentText("SC-55");
    EXPECT_EQ(model->count(), 3);
    EXPECT_EQ(dialog.output(), 2);
    EXPECT_EQ(dialog.findChild<QComboBox *>("firmware")->currentText(), "v1.21");
    auto *engine = dialog.findChild<QComboBox *>("engine");
    EXPECT_GE(engine->findText("Native · Scan folder"), 0);
    ASSERT_GE(engine->findText("88emu · Scan folder"), 0);
    engine->setCurrentIndex(engine->findText("88emu", Qt::MatchStartsWith));
    EXPECT_EQ(dialog.output(), 3);
    auto *gain = dialog.findChild<QSpinBox *>("output_gain");
    ASSERT_NE(gain, nullptr);
    gain->setValue(142);
    model->setCurrentText("MT-32 (Old)");
    EXPECT_EQ(dialog.output(), 4);
    model->setCurrentText("MT-32 (New)");
    EXPECT_EQ(dialog.output(), 5);
    model->setCurrentText("SC-55");
    engine->setCurrentIndex(engine->findText("88emu", Qt::MatchStartsWith));
    EXPECT_EQ(dialog.match().gain, 142);
    EXPECT_TRUE(dialog.findChild<QPushButton *>("scan")->isEnabled());
    dialog.match().save(plugin.name);
    const auto saved = Roland::configured(&plugin);
    EXPECT_EQ(saved.revision, "v1.21");
    EXPECT_EQ(saved.folder, dir.path());
    EXPECT_EQ(saved.model, 0);
    EXPECT_EQ(Roland::displayName(&plugin, saved.model, saved.revision), "SC-55 · v1.21 (88emu)");
    EXPECT_EQ(Roland::displayName(&sc55, -1, {}), "SC-55 · v1.21 (Native)");
    EXPECT_EQ(Roland::displayName(&munt, -1, {}), "MT-32 (Old) (Munt)");
    const auto clap = device("Sound Canvas", "soundcanvas");
    EXPECT_EQ(Roland::displayName(&clap, 0, {}), "SC-55 (Sound Canvas CLAP)");
}

TEST(RolandConfig, Mt32RemainsVisibleWithoutPackagedRomsOrAdvancedOptions)
{
    QTemporaryDir dir;
    RolandRoms::ScanCache cache{ dir.path(), { { "sc55", "mk1-v1.21", dir.path() } } };
    auto outputs = devices;
    outputs[4].packaged = outputs[5].packaged = false;
    Roland::Config dialog(nullptr, outputs, 0, dir.path(), cache, {});
    auto *model = dialog.findChild<QComboBox *>("model");
    EXPECT_FALSE(dialog.findChild<QCheckBox *>()->isChecked());
    EXPECT_EQ(model->currentText(), "SC-55");
    EXPECT_EQ(model->findText("SC-55mkII"), -1);
    model->setCurrentText("MT-32 (Old)");
    EXPECT_EQ(dialog.match().model, 18);
    EXPECT_NE(dialog.findChild<FileField *>("rom_path"), nullptr);
    model->setCurrentText("MT-32 (New)");
    EXPECT_EQ(dialog.match().model, 19);
    EXPECT_EQ(dialog.findChild<QComboBox *>("firmware")->currentText(), "Manual / default");

    outputs[3].models = 0;
    Roland::Config missing(nullptr, outputs, 0, dir.path(), cache, {});
    EXPECT_EQ(missing.findChild<QComboBox *>("model")->findText("MT-32 (Old)"), -1);
}

TEST(RolandConfig, RestoresFixedFirmwareAndRequiresAChoiceForRetiredHardware)
{
    QTemporaryDir dir;
    RolandRoms::ScanCache cache{ dir.path(), { { "sc55", "mk1-v1.21", dir.path() } } };
    auto saved = devices;
    saved[2].current.folder = dir.path();
    Roland::Config native(nullptr, saved, 2, dir.path(), cache, {});
    EXPECT_EQ(native.findChild<QComboBox *>("firmware")->currentText(), "v1.21");

    saved[3].current.model = 14;
    Roland::Config legacy(nullptr, saved, 3, dir.path(), cache, {});
    auto *model = legacy.findChild<QComboBox *>("model");
    auto *ok = legacy.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    EXPECT_EQ(model->currentIndex(), -1);
    EXPECT_EQ(model->findText("VE-GS Pro"), -1);
    EXPECT_FALSE(ok->isEnabled());
    model->setCurrentText("SC-55");
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_EQ(legacy.output(), 2);
}

TEST(RolandConfig, RescanDoesNotSwitchToAnotherModelWhenSetDisappears)
{
    QTemporaryDir dir;
    RolandRoms::ScanCache cache{ dir.path(), { { "sc55", "mk1-v1.21", dir.path() } } };
    Roland::Config dialog(nullptr, devices, 0, dir.path(), cache, {});
    auto *model = dialog.findChild<QComboBox *>("model");
    model->setCurrentText("MT-32 (Old)");
    model->setCurrentText("SC-55");
    ASSERT_TRUE(rescan(dialog));
    EXPECT_EQ(model->currentIndex(), -1);
    EXPECT_FALSE(dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled());
}

TEST(RolandConfig, RescanKeepsIrqAndManualFolderAndRejectsMissingDirectory)
{
    QTemporaryDir dir, next;
    RolandRoms::ScanCache cache{ dir.path(), {} };
    Roland::Config dialog(nullptr, devices, 1, dir.path(), cache, {});
    auto *irq = dialog.findChild<QComboBox *>("irq");
    ASSERT_NE(irq, nullptr);
    irq->setCurrentIndex(1);
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    auto *folder = dialog.findChild<FileField *>("rom_path");
    ASSERT_NE(folder, nullptr);
    folder->setFileName(dir.filePath("missing"));
    EXPECT_FALSE(ok->isEnabled());
    folder->setFileName(dir.path());
    EXPECT_TRUE(ok->isEnabled());
    dialog.findChild<QCheckBox *>()->setChecked(true);
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_EQ(dialog.match().folder, dir.path());
    dialog.findChild<FileField *>("romLocation")->setFileName(next.path());
    ASSERT_TRUE(rescan(dialog));
    EXPECT_EQ(cache.root, next.path());
    EXPECT_EQ(dialog.output(), 1);
    EXPECT_EQ(dialog.edits().value("irq"), 5);
    EXPECT_EQ(dialog.match().folder, dir.path());
    EXPECT_EQ(dialog.findChild<QComboBox *>("irq")->currentData().toInt(), 5);
    dialog.reject();
    EXPECT_TRUE(devices[1].edits.isEmpty());
}

TEST(RolandConfig, CardCompatibilityIsExplicitAndBoardIsOnlyPartOfMC80)
{
    QTemporaryDir dir;
    RolandRoms::ScanCache cache{ dir.path(), {} };
    Roland::Config dialog(nullptr, devices, 1, dir.path(), cache, {});
    auto *type = dialog.findChild<QComboBox *>("deviceType");
    auto *model = dialog.findChild<QComboBox *>("model");
    EXPECT_EQ(type->currentIndex(), 2);
    EXPECT_EQ(model->findText("SCC-1A"), -1);
    dialog.findChild<QCheckBox *>()->setChecked(true);
    model->setCurrentText("SCC-1A");
    EXPECT_EQ(dialog.match().model, 3);
    EXPECT_TRUE(dialog.findChild<QLabel *>("details")->text().contains("no ISA"));
    EXPECT_EQ(dialog.findChild<QComboBox *>("irq"), nullptr);
    type->setCurrentIndex(1);
    EXPECT_EQ(model->currentText(), "SCB-55");
    type->setCurrentIndex(0);
    EXPECT_EQ(model->findText("SCC-1A"), -1);
    EXPECT_EQ(model->findText("VE-GS Pro"), -1);
    EXPECT_GE(model->findText("MC-80EX"), 0);
    EXPECT_EQ(Roland::displayName(&plugin, 14, {}), "VE-GS Pro (88emu)");
    EXPECT_EQ(Roland::displayName(&plugin, 29, {}), "MC-80EX (88emu)");
}

// The Yamaha outputs use the same dialog.
const auto db50 = device("Yamaha DB50XG", "db50xg");
const auto db60 = device("Yamaha DB60XG", "db60xg");
const QMap<int, Roland::Output> boards = {
    { 7, { &db50, &db50, true, false, 0, { "db50xg" }, {} } },
    { 8, { &db60, &db60, true, false, 0, { "db60xg" }, {} } }
};

bool shows(const QDialog &dialog, const QString &text)
{
    for (const auto *label : dialog.findChildren<QLabel *>())
        if (label->text() == text)
            return true;
    return false;
}

// Made-up ROM images for scans through the dialog: the scanner goes by name, size and SHA-256.
const QMap<QString, QByteArray> romBytes = {
    { "xr253a0.ic7", "program 50" }, { "xr560b0.ic7", "program 60" }, { "xq730b0.ic9", "wave 1" }, { "xq731b0.ic10", "wave 2" }
};

std::vector<RolandRomSet> boardRoms()
{
    std::vector<RolandRomSet> sets = { { "db50xg", "", {} }, { "db60xg", "", {} } };
    for (auto &set : sets) {
        for (const auto *name : { &set == &sets[0] ? "xr253a0.ic7" : "xr560b0.ic7", "xq730b0.ic9", "xq731b0.ic10" }) {
            const auto bytes = romBytes.value(name);
            RolandRomSet::Chip chip{ name, size_t(bytes.size()), {} };
            const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
            std::copy(digest.begin(), digest.end(), chip.sha256.begin());
            set.chips.push_back(chip);
        }
    }
    return sets;
}

bool putRom(const QString &folder, const QString &name, const QByteArray &bytes)
{
    QFile file(QDir(folder).filePath(name));
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

// A board's three files, named by its program ROM.
bool putBoard(const QString &folder, const char *program)
{
    for (const auto *name : { program, "xq730b0.ic9", "xq731b0.ic10" })
        if (!putRom(folder, name, romBytes.value(name)))
            return false;
    return true;
}

// The choices on show while a scan runs are about to be replaced. Here the
// folder has the DB60XG only, and the first choice before the scan is the DB50XG.
TEST(RolandConfig, OkWaitsForTheFirstScan)
{
    QTemporaryDir dir;
    ASSERT_TRUE(putBoard(dir.path(), "xr560b0.ic7"));
    RolandRoms::ScanCache cache;
    Roland::Config dialog(nullptr, boards, 0, dir.path(), cache, boardRoms());
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    auto *ok = buttons->button(QDialogButtonBox::Ok);
    EXPECT_FALSE(ok->isEnabled());
    EXPECT_TRUE(buttons->button(QDialogButtonBox::Cancel)->isEnabled());
    static_cast<QDialog &>(dialog).accept(); // the Enter key
    EXPECT_EQ(dialog.result(), QDialog::Rejected);
    ASSERT_TRUE(scanned(dialog));
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_EQ(dialog.output(), 8);
    EXPECT_EQ(dialog.match().folder, dir.path());
    ok->click();
    EXPECT_EQ(dialog.result(), QDialog::Accepted);
}

TEST(RolandConfig, OkWaitsForARescanWhateverIsChangedMeanwhile)
{
    QTemporaryDir first, second;
    ASSERT_TRUE(putBoard(first.path(), "xr253a0.ic7"));
    ASSERT_TRUE(putBoard(second.path(), "xr560b0.ic7"));
    RolandRoms::ScanCache cache{ first.path(), { { "db50xg", {}, first.path() } } };
    Roland::Config dialog(nullptr, boards, 0, first.path(), cache, boardRoms());
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    ASSERT_TRUE(ok->isEnabled());
    ASSERT_EQ(dialog.output(), 7);
    dialog.findChild<FileField *>("romLocation")->setFileName(second.path());
    dialog.findChild<QPushButton *>("scan")->click();
    EXPECT_FALSE(ok->isEnabled());
    dialog.findChild<QCheckBox *>()->setChecked(true); // shows the choices again
    EXPECT_FALSE(ok->isEnabled());
    static_cast<QDialog &>(dialog).accept();
    EXPECT_EQ(dialog.result(), QDialog::Rejected);
    ASSERT_TRUE(scanned(dialog));
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_EQ(dialog.output(), 8);
    EXPECT_EQ(dialog.match().folder, second.path());
}

// The device checks its ROMs when it starts, which is after the settings are
// saved and the working device is closed. So a set found by an earlier scan
// is checked once more.
TEST(RolandConfig, AFoundSetIsCheckedAgainWhenItIsAccepted)
{
    for (const QByteArray damage : { "none", "missing", "replaced", "replaced, the other board is whole" }) {
        SCOPED_TRACE(damage.constData());
        QTemporaryDir dir;
        ASSERT_TRUE(putBoard(dir.path(), "xr560b0.ic7"));
        // A whole DB50XG in the same folder says nothing about the DB60XG.
        if (damage.endsWith("whole")) {
            ASSERT_TRUE(putBoard(dir.path(), "xr253a0.ic7"));
        }
        RolandRoms::ScanCache cache;
        Roland::Config dialog(nullptr, boards, 0, dir.path(), cache, boardRoms());
        ASSERT_TRUE(scanned(dialog));
        dialog.findChild<QComboBox *>("model")->setCurrentText("DB60XG");
        ASSERT_EQ(dialog.output(), 8);
        // The folder stays. Only its program ROM goes, or becomes the other board's (the same size).
        if (damage == "missing") {
            ASSERT_TRUE(QFile::remove(dir.filePath("xr560b0.ic7")));
        } else if (damage.startsWith("replaced")) {
            ASSERT_TRUE(putRom(dir.path(), "xr560b0.ic7", romBytes.value("xr253a0.ic7")));
        }
        auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        ok->click();
        const bool intact = damage == "none";
        EXPECT_EQ(dialog.result(), intact ? QDialog::Accepted : QDialog::Rejected);
        EXPECT_EQ(ok->isEnabled(), intact);
        EXPECT_EQ(dialog.findChild<QLabel *>("details")->text().contains("Scan again"), !intact);
        if (intact)
            continue;
        // A folder given by hand is still taken unchecked.
        auto *advanced = dialog.findChild<QCheckBox *>();
        advanced->setChecked(true);
        dialog.findChild<QComboBox *>("firmware")->setCurrentText("Manual / default");
        auto *folder = dialog.findChild<FileField *>("rom_path");
        ASSERT_NE(folder, nullptr);
        folder->setFileName(dir.path());
        ok->click();
        EXPECT_EQ(dialog.result(), QDialog::Accepted);
        EXPECT_EQ(dialog.match().folder, dir.path());
    }
}

// After OK has refused a found set, the scan that follows must not choose for
// the user. Here the saved DB60XG moves into a subfolder: its old folder is
// still there, and the saved board with that folder is also a manual choice.
TEST(RolandConfig, AfterARefusedSetNothingIsChosenUnasked)
{
    QTemporaryDir dir;
    ASSERT_TRUE(putBoard(dir.path(), "xr560b0.ic7"));
    auto saved = boards;
    saved[8].current.folder = dir.path();
    RolandRoms::ScanCache cache;
    Roland::Config dialog(nullptr, saved, 8, dir.path(), cache, boardRoms());
    ASSERT_TRUE(scanned(dialog));
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    auto *model = dialog.findChild<QComboBox *>("model");
    auto *firmware = dialog.findChild<QComboBox *>("firmware");
    auto *advanced = dialog.findChild<QCheckBox *>();
    ASSERT_EQ(firmware->currentText(), "Auto-detect");
    ASSERT_TRUE(QDir(dir.path()).mkdir("moved"));
    for (const auto *name : { "xr560b0.ic7", "xq730b0.ic9", "xq731b0.ic10" })
        ASSERT_TRUE(QFile::rename(dir.filePath(name), dir.filePath(QString("moved/") + name)));
    ok->click();
    ASSERT_EQ(dialog.result(), QDialog::Rejected);
    ASSERT_TRUE(rescan(dialog));
    ASSERT_EQ(cache.matches.size(), 1);
    EXPECT_EQ(cache.matches.first().folder, dir.filePath("moved"));

    // Neither the old folder as a manual one, nor the new place, nor after the choices are shown again.
    for (int shown = 0; shown < 3; ++shown) {
        EXPECT_EQ(model->currentIndex(), -1);
        EXPECT_FALSE(ok->isEnabled());
        static_cast<QDialog &>(dialog).accept();
        EXPECT_EQ(dialog.result(), QDialog::Rejected);
        advanced->setChecked(shown == 0);
    }
    // The user chooses the set where the scan found it,
    model->setCurrentText("DB60XG");
    EXPECT_EQ(firmware->currentText(), "Auto-detect");
    EXPECT_EQ(dialog.match().folder, dir.filePath("moved"));
    EXPECT_TRUE(ok->isEnabled());
    // or the old folder, unchecked, by asking for it.
    advanced->setChecked(true);
    firmware->setCurrentText("Manual / default");
    EXPECT_EQ(dialog.match().folder, dir.path());
    ok->click();
    EXPECT_EQ(dialog.result(), QDialog::Accepted);
    EXPECT_EQ(dialog.match().folder, dir.path());
}

// The same with no saved board: the scan chose the DB60XG, its program ROM
// goes, and the next scan finds nothing. The DB50XG on the default paths is
// then one of the choices, not the answer.
TEST(RolandConfig, AfterARefusedSetAnEmptyScanLeavesTheChoiceOpen)
{
    QTemporaryDir dir;
    ASSERT_TRUE(putBoard(dir.path(), "xr560b0.ic7"));
    RolandRoms::ScanCache cache;
    Roland::Config dialog(nullptr, boards, 0, dir.path(), cache, boardRoms());
    ASSERT_TRUE(scanned(dialog));
    ASSERT_EQ(dialog.output(), 8);
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    auto *model = dialog.findChild<QComboBox *>("model");
    ASSERT_TRUE(QFile::remove(dir.filePath("xr560b0.ic7")));
    ok->click();
    ASSERT_EQ(dialog.result(), QDialog::Rejected);
    ASSERT_TRUE(rescan(dialog));
    ASSERT_TRUE(cache.matches.isEmpty());
    EXPECT_EQ(model->currentIndex(), -1);
    EXPECT_FALSE(ok->isEnabled());
    static_cast<QDialog &>(dialog).accept();
    EXPECT_EQ(dialog.result(), QDialog::Rejected);
    model->setCurrentText("DB50XG");
    EXPECT_EQ(dialog.output(), 7);
    EXPECT_TRUE(ok->isEnabled());
}

// Putting the file back and scanning again is all a repair in place needs.
// And a found set whose folder is only outside the new scan folder, not
// broken, still stays chosen as the saved folder.
TEST(RolandConfig, ARepairedOrMerelyUnscannedSetStaysChosen)
{
    QTemporaryDir dir, elsewhere;
    ASSERT_TRUE(putBoard(dir.path(), "xr560b0.ic7"));
    auto saved = boards;
    saved[8].current.folder = dir.path();
    RolandRoms::ScanCache cache;
    Roland::Config dialog(nullptr, saved, 8, dir.path(), cache, boardRoms());
    ASSERT_TRUE(scanned(dialog));
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    auto *firmware = dialog.findChild<QComboBox *>("firmware");
    ASSERT_TRUE(QFile::rename(dir.filePath("xr560b0.ic7"), dir.filePath("away")));
    ok->click();
    ASSERT_EQ(dialog.result(), QDialog::Rejected);
    ASSERT_TRUE(QFile::rename(dir.filePath("away"), dir.filePath("xr560b0.ic7")));
    ASSERT_TRUE(rescan(dialog));
    EXPECT_EQ(dialog.output(), 8);
    EXPECT_EQ(firmware->currentText(), "Auto-detect");
    EXPECT_TRUE(ok->isEnabled());

    dialog.findChild<FileField *>("romLocation")->setFileName(elsewhere.path());
    ASSERT_TRUE(rescan(dialog));
    EXPECT_EQ(dialog.output(), 8);
    EXPECT_EQ(firmware->currentText(), "Manual / default");
    EXPECT_EQ(dialog.match().folder, dir.path());
    EXPECT_TRUE(ok->isEnabled());
}

// The MU50's firmware versions as made-up files: two program ROMs and the waves, in one folder.
const auto mu50 = device("Yamaha MU50", "mu50");
const QMap<QString, QByteArray> moduleBytes = {
    { "Yamaha MU50 (1.06) [27C4096].bin", "program 106" }, { "xr174c0.ic7", "program 105" },
    { "xq057c0.ic18", "wave 1" }, { "xq058c0.ic19", "wave 2" }
};

std::vector<RolandRomSet> moduleRoms()
{
    std::vector<RolandRomSet> sets = { { "mu50", "v1.06", {} }, { "mu50", "v1.05", {} } };
    for (auto &set : sets) {
        for (const auto *name : { &set == &sets[0] ? "Yamaha MU50 (1.06) [27C4096].bin" : "xr174c0.ic7", "xq057c0.ic18", "xq058c0.ic19" }) {
            const auto bytes = moduleBytes.value(name);
            RolandRomSet::Chip chip{ name, size_t(bytes.size()), {} };
            const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
            std::copy(digest.begin(), digest.end(), chip.sha256.begin());
            set.chips.push_back(chip);
        }
    }
    return sets;
}

// The MU50 saved with a version (v1.05 unless given) in dir. present: which of the two program ROMs are in the folder.
struct Module {
    QTemporaryDir dir;
    QMap<int, Roland::Output> outputs;
    RolandRoms::ScanCache cache;
    explicit Module(std::initializer_list<const char *> present, const char *saved = "v1.05")
    {
        for (const auto *name : present)
            EXPECT_TRUE(putRom(dir.path(), name, moduleBytes.value(name)));
        EXPECT_TRUE(putRom(dir.path(), "xq057c0.ic18", moduleBytes.value("xq057c0.ic18")));
        EXPECT_TRUE(putRom(dir.path(), "xq058c0.ic19", moduleBytes.value("xq058c0.ic19")));
        outputs.insert(9, { &mu50, &mu50, true, false, 0, { "mu50", saved, dir.path() }, {} });
    }
};

// "Manual / default" means the newest firmware in the folder. A version that
// was saved, or looked at on the way, must not ride along unseen.
TEST(RolandConfig, ManualDefaultNamesNoFirmwareVersion)
{
    Module m({ "Yamaha MU50 (1.06) [27C4096].bin", "xr174c0.ic7" });
    Roland::Config dialog(nullptr, m.outputs, 9, m.dir.path(), m.cache, moduleRoms());
    ASSERT_TRUE(scanned(dialog));
    auto *firmware = dialog.findChild<QComboBox *>("firmware");
    ASSERT_EQ(firmware->currentText(), "v1.05");
    firmware->setCurrentText("v1.06");
    EXPECT_EQ(dialog.match().revision, "v1.06");
    dialog.findChild<QCheckBox *>()->setChecked(true);
    firmware->setCurrentText("Manual / default");
    ASSERT_EQ(firmware->currentText(), "Manual / default");
    EXPECT_EQ(dialog.match().revision, "");
    EXPECT_EQ(dialog.match().folder, m.dir.path());
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    ok->click();
    ASSERT_EQ(dialog.result(), QDialog::Accepted);
    EXPECT_EQ(dialog.match().revision, "");
    dialog.match().save(mu50.name);
    EXPECT_EQ(Roland::configured(&mu50).revision, "");
    EXPECT_EQ(Roland::configured(&mu50).folder, m.dir.path());
}

// The saved version's program ROM has gone and only a newer one is there. The
// saved choice stays on show as it is, cannot be accepted, and is not taken
// for the manual choice of the same folder.
TEST(RolandConfig, ASavedFirmwareThatHasGoneIsShownAsUnavailable)
{
    Module m({ "Yamaha MU50 (1.06) [27C4096].bin" });
    Roland::Config dialog(nullptr, m.outputs, 9, m.dir.path(), m.cache, moduleRoms());
    ASSERT_TRUE(scanned(dialog));
    ASSERT_EQ(m.cache.matches.size(), 1);
    auto *firmware = dialog.findChild<QComboBox *>("firmware");
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    EXPECT_EQ(dialog.findChild<QComboBox *>("model")->currentText(), "MU50");
    EXPECT_EQ(firmware->currentText(), "v1.05");
    EXPECT_EQ(dialog.match().revision, "v1.05");
    EXPECT_FALSE(ok->isEnabled());
    EXPECT_EQ(dialog.findChild<QLabel *>("details")->text(), "These ROMs have changed or are missing. Scan again.");
    static_cast<QDialog &>(dialog).accept();
    EXPECT_EQ(dialog.result(), QDialog::Rejected);
    // The user chooses the version that is there,
    firmware->setCurrentText("v1.06");
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_EQ(dialog.match().revision, "v1.06");
    // or the default, which names none.
    dialog.findChild<QCheckBox *>()->setChecked(true);
    firmware->setCurrentText("Manual / default");
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_EQ(dialog.match().revision, "");
}

// A version name the MU50 does not have, from a settings file edited by hand.
// No scan can find it, so the advice is to choose, not to scan again.
TEST(RolandConfig, ASavedFirmwareTheModelDoesNotHaveAsksForAChoice)
{
    Module m({ "Yamaha MU50 (1.06) [27C4096].bin", "xr174c0.ic7" }, "v1.03");
    Roland::Config dialog(nullptr, m.outputs, 9, m.dir.path(), m.cache, moduleRoms());
    auto *firmware = dialog.findChild<QComboBox *>("firmware");
    auto *details = dialog.findChild<QLabel *>("details");
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    const QString advice = "Choose an available firmware version or Manual / default.";
    // After the first scan, after another one, and after the Enter key.
    ASSERT_TRUE(scanned(dialog));
    for (int round = 0; round < 3; ++round) {
        SCOPED_TRACE(round);
        EXPECT_EQ(firmware->currentText(), "v1.03");
        EXPECT_EQ(details->text(), advice);
        EXPECT_FALSE(ok->isEnabled());
        if (round == 0) {
            ASSERT_TRUE(rescan(dialog));
        } else {
            static_cast<QDialog &>(dialog).accept();
        }
    }
    EXPECT_EQ(dialog.result(), QDialog::Rejected);
    firmware->setCurrentText("v1.05");
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_EQ(dialog.match().revision, "v1.05");
}

// Opening the dialog with another ROM location says nothing against the saved
// version: it stays chosen, by its version, and is still checked.
TEST(RolandConfig, ASavedFirmwareOutsideTheScanFolderIsKept)
{
    Module m({ "Yamaha MU50 (1.06) [27C4096].bin", "xr174c0.ic7" });
    QTemporaryDir elsewhere;
    Roland::Config dialog(nullptr, m.outputs, 9, elsewhere.path(), m.cache, moduleRoms());
    ASSERT_TRUE(scanned(dialog));
    ASSERT_TRUE(m.cache.matches.isEmpty());
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    EXPECT_EQ(dialog.findChild<QComboBox *>("firmware")->currentText(), "v1.05");
    EXPECT_EQ(dialog.match().revision, "v1.05");
    EXPECT_EQ(dialog.match().folder, m.dir.path());
    EXPECT_TRUE(ok->isEnabled());
    ASSERT_TRUE(QFile::remove(m.dir.filePath("xr174c0.ic7")));
    ok->click();
    EXPECT_EQ(dialog.result(), QDialog::Rejected);
    EXPECT_FALSE(ok->isEnabled());
}

#ifdef USE_MUNT
// A Yamaha scan of a library that also holds Roland images does not read them
// as Roland sets. A Roland scan of the same folder shows that they are there.
TEST(RolandConfig, YamahaScanLeavesRolandImagesAlone)
{
    const QDir library(qEnvironmentVariable("ROLAND_ROM_DIR"));
    if (!library.exists("mt32old") || !library.exists("cm32p"))
        GTEST_SKIP() << "Set ROLAND_ROM_DIR to a local library that has mt32old/ (for Munt) and cm32p/ (for 88emu)";
    QTemporaryDir dir;
    for (const auto *set : { "mt32old", "cm32p" })
        for (const auto &name : QDir(library.filePath(set)).entryList(QDir::Files))
            ASSERT_TRUE(QFile::copy(library.filePath(QString(set) + "/" + name), dir.filePath(name)));
    ASSERT_TRUE(putBoard(dir.path(), "xr253a0.ic7"));
    ASSERT_TRUE(putBoard(dir.path(), "xr560b0.ic7"));
    const auto devicesFound = [&](const QMap<int, Roland::Output> &outputs) {
        RolandRoms::ScanCache cache;
        Roland::Config dialog(nullptr, outputs, 0, dir.path(), cache, boardRoms());
        EXPECT_TRUE(scanned(dialog));
        QStringList found;
        for (const auto &match : cache.matches)
            found.append(match.device);
        found.sort();
        return found;
    };
    EXPECT_EQ(devicesFound(boards), (QStringList{ "db50xg", "db60xg" }));
    const auto roland = devicesFound(devices);
    EXPECT_TRUE(roland.contains("mt32"));
    EXPECT_TRUE(roland.contains("88emu"));
}
#endif

TEST(RolandConfig, YamahaOpensOnItsBoardsAndCountsOnlyItsOwnSets)
{
    QTemporaryDir dir;
    // One ROM library for both makers: its SC-55 set is not for this dialog to offer.
    RolandRoms::ScanCache cache{ dir.path(), { { "db50xg", {}, dir.path() }, { "sc55", "mk1-v1.21", dir.path() },
                                             { "db60xg", {}, dir.path() } } };
    Roland::Config dialog(nullptr, boards, 0, dir.path(), cache, {});
    EXPECT_EQ(dialog.findChild<QComboBox *>("deviceType")->currentText(), "Wavetable daughterboard");
    auto *model = dialog.findChild<QComboBox *>("model");
    ASSERT_EQ(model->count(), 2);
    EXPECT_EQ(model->itemText(0), "DB50XG");
    EXPECT_EQ(model->itemText(1), "DB60XG");
    EXPECT_TRUE(shows(dialog, "Found 2 ROM set(s)."));
    EXPECT_TRUE(dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled());
    EXPECT_EQ(dialog.output(), 7);
    EXPECT_EQ(dialog.match().folder, dir.path());
    EXPECT_EQ(dialog.findChild<FileField *>("rom_path"), nullptr);
    model->setCurrentIndex(1);
    EXPECT_EQ(dialog.output(), 8);
    dialog.match().save(db60.name);
    EXPECT_EQ(Roland::configured(&db60).folder, dir.path());
    EXPECT_EQ(Roland::displayName(&db60, -1, {}), "DB60XG (Native)");
}

// The MU50 is a sound module with several firmware versions. One folder can
// hold more than one of them, so the version is saved beside the folder.
TEST(RolandConfig, YamahaModuleOffersEachFirmwareFoundAndSavesTheChoice)
{
    const auto mu50 = device("Yamaha MU50", "mu50");
    auto outputs = boards;
    outputs.insert(9, { &mu50, &mu50, true, false, 0, { "mu50" }, {} });
    QTemporaryDir dir;
    RolandRoms::ScanCache cache{ dir.path(), { { "mu50", "v1.06", dir.path() }, { "mu50", "v1.05", dir.path() },
                                             { "db50xg", {}, dir.path() } } };
    {
        Roland::Config dialog(nullptr, outputs, 0, dir.path(), cache, {});
        auto *type = dialog.findChild<QComboBox *>("deviceType");
        auto *model = dialog.findChild<QComboBox *>("model");
        auto *firmware = dialog.findChild<QComboBox *>("firmware");
        EXPECT_EQ(type->currentText(), "Synthesizer / sound module");
        ASSERT_EQ(model->count(), 1);
        EXPECT_EQ(model->currentText(), "MU50");
        ASSERT_EQ(firmware->count(), 2);
        EXPECT_EQ(firmware->currentText(), "v1.06");
        EXPECT_EQ(dialog.output(), 9);
        firmware->setCurrentText("v1.05");
        EXPECT_EQ(dialog.match().revision, "v1.05");
        EXPECT_EQ(dialog.match().folder, dir.path());
        dialog.match().save(mu50.name);
        type->setCurrentIndex(1);
        EXPECT_EQ(model->currentText(), "DB50XG");
    }
    const auto saved = Roland::configured(&mu50);
    EXPECT_EQ(saved.revision, "v1.05");
    EXPECT_EQ(saved.folder, dir.path());
    EXPECT_EQ(Roland::displayName(&mu50, saved.model, saved.revision), "MU50 · v1.05 (Native)");

    // Opened again on the saved module: its own version, not the newest.
    outputs[9].current = saved;
    Roland::Config again(nullptr, outputs, 9, dir.path(), cache, {});
    EXPECT_EQ(again.findChild<QComboBox *>("deviceType")->currentText(), "Synthesizer / sound module");
    EXPECT_EQ(again.findChild<QComboBox *>("firmware")->currentText(), "v1.05");
    EXPECT_EQ(again.match().revision, "v1.05");
}

#ifdef USE_YAMAHA
// A model with several firmware versions in one folder saves which one it loads; a model with one does
// not. The dialog has its own list of them, which must agree with the core's.
TEST(RolandConfig, YamahaModelsWithSeveralFirmwareVersionsSaveTheirChoice)
{
    const std::pair<const char *, xg_model> models[] = { { "db50xg", xg_model::db50xg }, { "db60xg", xg_model::db60xg }, { "mu5", xg_model::mu5 }, { "mu10", xg_model::mu10 },
                                                         { "fb01", xg_model::fb01 },
                                                         { "tg100", xg_model::tg100 },
                                                         { "mu90b", xg_model::mu90b },
                                                         { "mu100b", xg_model::mu100b },
                                                         { "mu15", xg_model::mu15 },
                                                         { "mu50", xg_model::mu50 },
                                                         { "mu90", xg_model::mu90 }, { "mu100", xg_model::mu100 }, { "mu100r", xg_model::mu100r } };
    for (const auto &[name, model] : models) {
        EXPECT_EQ(RolandRoms::Match { name }.revisionPicksFiles(), xg_versions(model) > 1) << name;
        EXPECT_EQ(RolandRoms::Match { name }.storesRevision(), xg_versions(model) > 1) << name;
    }
}
#endif

TEST(RolandConfig, YamahaBoardWithoutFilesIsAManualOptionOnceTheOtherWasFound)
{
    QTemporaryDir dir;
    RolandRoms::ScanCache cache{ dir.path(), { { "db50xg", {}, dir.path() } } };
    Roland::Config dialog(nullptr, boards, 0, dir.path(), cache, {});
    auto *model = dialog.findChild<QComboBox *>("model");
    ASSERT_EQ(model->count(), 1);
    EXPECT_EQ(model->currentText(), "DB50XG");
    EXPECT_TRUE(shows(dialog, "Found 1 ROM set(s)."));
    dialog.findChild<QCheckBox *>()->setChecked(true);
    EXPECT_EQ(model->count(), 2);
    model->setCurrentText("DB60XG");
    EXPECT_EQ(dialog.findChild<QComboBox *>("firmware")->currentText(), "Manual / default");
    EXPECT_NE(dialog.findChild<FileField *>("rom_path"), nullptr);
}

TEST(RolandConfig, YamahaKeepsTheSavedBoardAndTakesAFolderWhenNothingWasFound)
{
    QTemporaryDir dir, roms;
    RolandRoms::ScanCache cache{ dir.path(), {} };
    auto saved = boards;
    saved[8].current.folder = roms.path();
    Roland::Config dialog(nullptr, saved, 8, dir.path(), cache, {});
    EXPECT_EQ(dialog.findChild<QComboBox *>("deviceType")->currentIndex(), 1);
    auto *model = dialog.findChild<QComboBox *>("model");
    EXPECT_EQ(model->currentText(), "DB60XG");
    EXPECT_EQ(model->count(), 2);
    EXPECT_EQ(dialog.findChild<QComboBox *>("firmware")->currentText(), "Manual / default");
    auto *folder = dialog.findChild<FileField *>("rom_path");
    ASSERT_NE(folder, nullptr);
    EXPECT_EQ(folder->fileName(), roms.path());
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    EXPECT_TRUE(ok->isEnabled());
    folder->setFileName(roms.filePath("missing"));
    EXPECT_FALSE(ok->isEnabled());
    // The other board without a folder of its own: the default search paths.
    model->setCurrentText("DB50XG");
    EXPECT_EQ(dialog.output(), 7);
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_TRUE(dialog.match().folder.isEmpty());
    dialog.reject();
    EXPECT_EQ(saved[8].current.folder, roms.path());
}
} // namespace
