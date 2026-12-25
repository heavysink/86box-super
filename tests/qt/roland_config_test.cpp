// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_rolandconfig.hpp"
#include "qt_filefield.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <gtest/gtest.h>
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

bool rescan(Roland::Config &dialog)
{
    auto *button = dialog.findChild<QPushButton *>("scan");
    button->click();
    QElapsedTimer timer;
    timer.start();
    while (!button->isEnabled() && timer.elapsed() < 5000)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    return button->isEnabled();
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
} // namespace
