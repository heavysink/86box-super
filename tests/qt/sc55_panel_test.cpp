// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_sc55panel.hpp"
#include "qt_midilcd.hpp"
#include <86box/ini.h>
#include <86box/midi_lcd.h>
#include <QAbstractButton>
#include <QApplication>
#include <QDial>
#include <QKeyEvent>
#include <gtest/gtest.h>

static int savedVisible;
extern "C" {
int window_remember = 0;
ini_t config_get_ini() { return nullptr; }
ini_section_t ini_find_section(ini_t, const char *) { return nullptr; }
ini_section_t ini_find_or_create_section(ini_t, const char *) { return nullptr; }
int ini_section_get_int(ini_section_t, const char *, int def) { return def; }
char *ini_section_get_string(ini_section_t, const char *, char *def) { return def; }
void ini_section_set_int(ini_section_t, const char *name, int value)
{
    if (!qstrcmp(name, "visible"))
        savedVisible = value;
}
}

TEST(Sc55Panel, FullscreenRespectsMenuChanges)
{
    midi_lcd_set_type(MIDI_LCD_SC55MK2);
    MidiLcdWindow lcd;
    bool checked = false;
    QObject::connect(&lcd, &MidiLcdWindow::visibilityChanged, [&](bool visible) {
        checked = visible;
        lcd.saveSettings();
    });
    lcd.setPanelVisible(true, false);
    ASSERT_TRUE(lcd.isVisible());
    lcd.setPanelVisible(checked, true);
    EXPECT_FALSE(lcd.isVisible());
    EXPECT_TRUE(checked);
    lcd.setPanelVisible(false, true);
    EXPECT_FALSE(checked);
    EXPECT_EQ(savedVisible, 0);
    lcd.setPanelVisible(checked, false);
    EXPECT_FALSE(lcd.isVisible());
    lcd.setPanelVisible(true, true);
    EXPECT_FALSE(lcd.isVisible());
    EXPECT_EQ(savedVisible, 1);
    lcd.setPanelVisible(checked, false);
    EXPECT_TRUE(lcd.isVisible());
}

TEST(Sc55Panel, SwitchMatrix)
{
    midi_lcd_set_type(MIDI_LCD_SC55MK2);
    QImage lcd;
    Sc55Panel panel(nullptr, lcd);
    auto buttons = panel.findChildren<QAbstractButton *>();
    ASSERT_EQ(buttons.size(), 19);
    auto *dial = panel.findChild<QDial *>();
    ASSERT_NE(dial, nullptr);
    dial->setValue(35);

    QKeyEvent down(QEvent::KeyPress, Qt::Key_T, Qt::NoModifier);
    ASSERT_TRUE(panel.handleKey(&down));
    buttons.first()->click(); // A complete click between audio blocks.
    int volume;
    const uint32_t partUp = 1u << 14;
    for (int i = 0; i < 3; ++i)
        EXPECT_EQ(midi_lcd_read_controls(&volume), partUp | 1u);
    EXPECT_EQ(volume, 35);
    EXPECT_EQ(midi_lcd_read_controls(&volume), partUp);

    QKeyEvent up(QEvent::KeyRelease, Qt::Key_T, Qt::ControlModifier);
    EXPECT_TRUE(panel.handleKey(&up));
    EXPECT_EQ(midi_lcd_read_controls(&volume), 0u);

    panel.handleKey(&down);
    midi_lcd_set_type(MIDI_LCD_NONE);
    panel.releaseButtons();
    midi_lcd_set_type(MIDI_LCD_SC55MK2);
    EXPECT_EQ(midi_lcd_read_controls(&volume), 0u);
}

TEST(Sc55Panel, LampOnlyChangeRedrawsOnce)
{
    midi_lcd_set_type(MIDI_LCD_SC55MK2);
    midi_lcd_t state;
    midi_lcd_get(&state);
    const auto serial = state.serial;
    for (int i = 0; i < 2; ++i)
        midi_lcd_set_sc55(state.on, state.ddram, state.cgram, 2);
    midi_lcd_get(&state);
    EXPECT_EQ(state.led, 2);
    EXPECT_EQ(state.serial, serial + 1);
}

int
main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
