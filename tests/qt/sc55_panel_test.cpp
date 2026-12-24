// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_midipanel.hpp"
#include "qt_midilcd.hpp"
#include <86box/ini.h>
#include <86box/midi_lcd.h>
#include <QAbstractButton>
#include <QApplication>
#include <QDial>
#include <QSlider>
#include <QKeyEvent>
#include <QMap>
#include <gtest/gtest.h>

static int savedVisible;
extern "C" {
int window_remember = 0;
ini_t config_get_ini() { return nullptr; }
using Section = QMap<QByteArray, QByteArray>;
static QMap<QByteArray, Section> sections;
ini_section_t ini_find_section(ini_t, const char *name)
{
    return sections.contains(name) ? &sections[name] : nullptr;
}
ini_section_t ini_find_or_create_section(ini_t, const char *name) { return &sections[name]; }
char *ini_section_get_string(ini_section_t section, const char *name, char *def)
{
    auto *values = static_cast<Section *>(section);
    return values && values->contains(name) ? (*values)[name].data() : def;
}
int ini_section_get_int(ini_section_t section, const char *name, int def)
{
    const char *value = ini_section_get_string(section, name, nullptr);
    return value ? QByteArray(value).toInt() : def;
}
int ini_section_get_hex16(ini_section_t section, const char *name, int def)
{
    const char *value = ini_section_get_string(section, name, nullptr);
    return value ? QByteArray(value).toInt(nullptr, 16) : def;
}
void ini_section_set_string(ini_section_t section, const char *name, const char *value)
{
    (*static_cast<Section *>(section))[name] = value;
}
void ini_section_set_int(ini_section_t section, const char *name, int value)
{
    ini_section_set_string(section, name, QByteArray::number(value).constData());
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
    MidiPanel panel(nullptr, lcd, MIDI_LCD_SC55MK2);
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
        EXPECT_EQ(midi_lcd_read_controls(&volume, nullptr), partUp | 1u);
    EXPECT_EQ(volume, 35);
    EXPECT_EQ(midi_lcd_read_controls(&volume, nullptr), partUp);

    QKeyEvent up(QEvent::KeyRelease, Qt::Key_T, Qt::ControlModifier);
    EXPECT_TRUE(panel.handleKey(&up));
    EXPECT_EQ(midi_lcd_read_controls(&volume, nullptr), 0u);

    panel.handleKey(&down);
    midi_lcd_set_type(MIDI_LCD_NONE);
    panel.releaseButtons();
    midi_lcd_set_type(MIDI_LCD_SC55MK2);
    EXPECT_EQ(midi_lcd_read_controls(&volume, nullptr), 0u);
    EXPECT_EQ(volume, 35);
}

TEST(Sc55Panel, RepeatedClicksAndFadersStayInOrder)
{
    midi_lcd_set_type(MIDI_LCD_SC155MK2);
    uint16_t values[SC155_SLIDERS];
    midi_lcd_get_sliders(values);
    const auto initial = values[0];
    const uint32_t pan = 1u << 15;
    midi_lcd_set_controls(MIDI_LCD_SC155MK2, pan, 50);
    midi_lcd_set_slider(0, 1023 - initial);
    midi_lcd_set_controls(MIDI_LCD_SC155MK2, 0, 50);
    midi_lcd_set_slider(0, initial);
    int volume;
    EXPECT_EQ(midi_lcd_read_controls(&volume, values), pan);
    EXPECT_EQ(values[0], initial);
    bool moved = false, released = false;
    for (int i = 0; i < 35; ++i) {
        auto buttons = midi_lcd_read_controls(&volume, values);
        if (values[0] != initial)
            moved = true;
        if (!buttons) {
            EXPECT_TRUE(moved);
            released = true;
        }
    }
    EXPECT_TRUE(released);
    EXPECT_EQ(values[0], initial);
    for (int i = 0; i < 2; ++i) {
        midi_lcd_set_controls(MIDI_LCD_SC155MK2, pan, 50);
        midi_lcd_set_controls(MIDI_LCD_SC155MK2, 0, 50);
    }
    midi_lcd_set_controls(MIDI_LCD_SC155MK2, 0, 75);
    for (int i = 0; i < 12; ++i) {
        EXPECT_EQ(midi_lcd_read_controls(&volume, values), i % 6 < 3 ? pan : 0u);
        EXPECT_EQ(volume, 75);
    }
}

TEST(Sc55Panel, LampOnlyChangeRedrawsOnce)
{
    midi_lcd_set_type(MIDI_LCD_SC55MK2);
    midi_lcd_t state;
    midi_lcd_get(&state);
    const auto serial = state.serial;
    for (int i = 0; i < 2; ++i)
        midi_lcd_set_chars(state.on, state.ddram, state.cgram, 2, -1);
    midi_lcd_get(&state);
    EXPECT_EQ(state.led, 2);
    EXPECT_EQ(state.serial, serial + 1);
}

TEST(Mt32Panel, SwitchMatrixAndDial)
{
    midi_lcd_set_type(MIDI_LCD_SC55MK2);
    midi_lcd_set_controls(MIDI_LCD_SC55MK2, 0, 20);
    midi_lcd_set_type(MIDI_LCD_MT32_PANEL);
    int knob;
    EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), 0u);
    EXPECT_EQ(knob, 100);
    QImage lcd;
    MidiPanel panel(nullptr, lcd, MIDI_LCD_MT32_PANEL);
    const auto buttons = panel.findChildren<QAbstractButton *>();
    ASSERT_EQ(buttons.size(), 10);
    const int bits[] = { 0, 1, 2, 8, 9, 10, 3, 11, 4, 12 };
    int delta;
    for (int i = 0; i < buttons.size(); ++i) {
        buttons[i]->click();
        for (int block = 0; block < 6; ++block) {
            EXPECT_EQ(midi_lcd_read_mt32_firmware(&delta), block < 3 ? 1u << bits[i] : 0u);
            EXPECT_EQ(delta, 0);
        }
    }
    QKeyEvent rhythm(QEvent::KeyPress, Qt::Key_R, Qt::NoModifier);
    QKeyEvent turn(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    EXPECT_TRUE(panel.handleKey(&rhythm));
    EXPECT_TRUE(panel.handleKey(&turn));
    for (int block = 0; block < 4; ++block)
        EXPECT_EQ(midi_lcd_read_mt32_firmware(&delta), 1u << MT32_RHYTHM);
    EXPECT_EQ(delta, -1);

    midi_lcd_set_type(MIDI_LCD_SC55MK2);
    panel.releaseButtons();
    EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), 0u);
    EXPECT_EQ(knob, 20);
}

TEST(Mt32Panel, SweepFinishesBeforePartChange)
{
    midi_lcd_set_type(MIDI_LCD_MT32_PANEL);
    midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 0, 0);
    int delta;
    for (int block = 0; block < 6; ++block) {
        if (block == 2) {
            midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 1, 0);
            midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 0, 0);
        }
        EXPECT_EQ(midi_lcd_read_mt32_firmware(&delta), 0u);
        EXPECT_EQ(delta, block < 4 ? -8 : 0);
    }
    EXPECT_EQ(midi_lcd_read_mt32_firmware(&delta), 1u);
    EXPECT_EQ(delta, 0);

    // Restart while the button is still latched and its release is queued.
    midi_lcd_set_type(MIDI_LCD_MT32_PANEL);
    EXPECT_EQ(midi_lcd_read_mt32_firmware(&delta), 0u);
    EXPECT_EQ(delta, 0);
}

TEST(Mt32Panel, PausedInputCannotLeaveAButtonStuck)
{
    midi_lcd_set_type(MIDI_LCD_MT32_PANEL);
    for (int click = 0; click < 100; ++click) {
        midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 1, 100);
        midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 0, 100);
    }
    int delta;
    for (int i = 0; i < 200 * 3; ++i)
        midi_lcd_read_mt32_firmware(&delta);
    EXPECT_EQ(midi_lcd_read_mt32_firmware(&delta), 0u);
    midi_lcd_set_controls(MIDI_LCD_MT32_PANEL, 2, 100);
    EXPECT_EQ(midi_lcd_read_mt32_firmware(&delta), 2u);
}

TEST(Mt32Panel, ArrowsWorkWithChildFocus)
{
    midi_lcd_set_type(MIDI_LCD_MT32_PANEL);
    MidiLcdWindow lcd;
    lcd.setPanelVisible(true, false);
    auto *dial = lcd.findChild<QDial *>();
    auto *part = lcd.findChild<QAbstractButton *>();
    ASSERT_NE(dial, nullptr);
    ASSERT_NE(part, nullptr);
    part->click();
    for (QWidget *child : { static_cast<QWidget *>(part), static_cast<QWidget *>(dial) }) {
        child->setFocus();
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(child, &down);
        EXPECT_EQ(dial->value(), 97);
        EXPECT_EQ(lcd.focusWidget(), child);
        QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
        QApplication::sendEvent(child, &up);
        EXPECT_EQ(dial->value(), 100);
    }
}

TEST(Mt32Panel, LampKeepsTextAndDeviceSwitchReplacesControls)
{
    midi_lcd_set_mt32_panel(1);
    midi_lcd_set_mt32("MT-32", 0, 1);
    midi_lcd_t state;
    midi_lcd_get(&state);
    EXPECT_TRUE(state.mt32_bootable);
    const auto serial = state.serial;
    midi_lcd_set_mt32(nullptr, 1, 1);
    midi_lcd_set_mt32("MT-32", 1, 1);
    midi_lcd_get(&state);
    EXPECT_EQ(state.serial, serial + 1);
    EXPECT_STREQ(state.text, "MT-32");
    EXPECT_EQ(state.led, 1);

    MidiLcdWindow lcd;
    lcd.setPanelVisible(true, false);
    EXPECT_EQ(lcd.findChildren<QAbstractButton *>().size(), 10);
    lcd.setPanelVisible(true, true);
    EXPECT_FALSE(lcd.isVisible());
    midi_lcd_set_type(MIDI_LCD_SC55MK2);
    midi_lcd_get(&state);
    EXPECT_FALSE(state.mt32_bootable);
    lcd.setPanelVisible(true, false);
    EXPECT_EQ(lcd.findChildren<QAbstractButton *>().size(), 19);
}

TEST(Sc55Panel, NativeModelsAndSliders)
{
    midi_lcd_set_type(MIDI_LCD_SC55_PANEL);
    MidiLcdWindow lcd;
    lcd.setPanelVisible(true, false);
    EXPECT_EQ(lcd.windowTitle(), "Roland SC-55");
    EXPECT_EQ(lcd.findChildren<QAbstractButton *>().size(), 19);
    lcd.setPanelVisible(false, false);
    midi_lcd_set_type(MIDI_LCD_SC155MK2);
    lcd.setPanelVisible(true, false);
    EXPECT_EQ(lcd.windowTitle(), "Roland SC-155mkII");
    auto buttons = lcd.findChildren<QAbstractButton *>();
    auto sliders = lcd.findChildren<QSlider *>();
    ASSERT_EQ(buttons.size(), 32);
    ASSERT_EQ(sliders.size(), 9);
    buttons.last()->click();
    int volume;
    EXPECT_EQ(midi_lcd_read_controls(&volume, nullptr), 1u << 31);
    for (int i = 0; i < sliders.size(); ++i)
        sliders[i]->setValue(1023 - i);
    midi_lcd_set_type(MIDI_LCD_NONE);
    sliders[0]->setValue(0);
    uint16_t values[9];
    midi_lcd_get_sliders(values);
    for (int i = 0; i < 9; ++i)
        EXPECT_EQ(values[i], 1023 - i);
}

TEST(Jv880Panel, FastTurnsStayOnTheirSideOfTheSwitch)
{
    midi_lcd_set_type(MIDI_LCD_JV880_PANEL);
    for (int i = 1; i <= 160; ++i)
        midi_lcd_set_controls(MIDI_LCD_JV880_PANEL, 0, i % 100);
    midi_lcd_set_controls(MIDI_LCD_JV880_PANEL, 1, 60);
    for (int i = 159; i >= 0; --i)
        midi_lcd_set_controls(MIDI_LCD_JV880_PANEL, 1, i % 100);
    midi_lcd_set_controls(MIDI_LCD_JV880_PANEL, 0, 0);

    int delta, forward = 0, reverse = 0;
    for (int block = 0; block < 360; ++block) {
        if (midi_lcd_read_jv880(&delta)) {
            EXPECT_EQ(forward, 160);
            reverse += delta;
        } else {
            forward += delta;
        }
    }
    EXPECT_EQ(forward, 160);
    EXPECT_EQ(reverse, -160);
    EXPECT_EQ(midi_lcd_read_jv880(&delta), 0u);
    EXPECT_EQ(delta, 0);
}

TEST(Jv880Panel, SwitchesAndEncoderWrap)
{
    midi_lcd_set_type(MIDI_LCD_JV880_PANEL);
    MidiLcdWindow lcd;
    lcd.setPanelVisible(true, false);
    EXPECT_EQ(lcd.windowTitle(), "Roland JV-880");
    auto buttons = lcd.findChildren<QAbstractButton *>();
    ASSERT_EQ(buttons.size(), 14);
    int delta;
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(buttons.front(), &down);
    EXPECT_EQ(midi_lcd_read_jv880(&delta), 0u);
    EXPECT_EQ(delta, -1);
    QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
    QApplication::sendEvent(buttons.front(), &up);
    buttons[8]->click();
    int turns = 0;
    bool utility = false;
    for (int i = 0; i < 30; ++i) {
        uint32_t mask = midi_lcd_read_jv880(&delta);
        turns += delta;
        if (mask) {
            EXPECT_EQ(mask, 1u << 8);
            EXPECT_EQ(turns, 1);
            utility = true;
        }
    }
    EXPECT_TRUE(utility);
    EXPECT_EQ(midi_lcd_read_jv880(&delta), 0u);
    EXPECT_EQ(turns, 1);
}

int
main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
