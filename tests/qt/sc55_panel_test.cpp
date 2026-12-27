// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_midipanel.hpp"
#include "qt_midilcd.hpp"
#include <86box/ini.h>
#include <86box/midi_lcd.h>
#include <QAbstractButton>
#include <QAccessible>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDial>
#include <QEventLoop>
#include <QSlider>
#include <QScreen>
#include <QKeyEvent>
#include <QMap>
#include <QTimer>
#include <algorithm>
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

// Click every button in physical reading order. Its label must sit on the firmware contact that does this job.
static void
expectButtons(int type, const QList<QPair<QString, int>> &expected)
{
    QImage lcd;
    MidiPanel panel(nullptr, lcd, type);
    panel.resize(panel.sizeHint());
    panel.show();
    auto buttons = panel.findChildren<QAbstractButton *>();
    ASSERT_EQ(buttons.size(), expected.size());
    std::sort(buttons.begin(), buttons.end(), [](auto *a, auto *b) {
        return a->y() == b->y() ? a->x() < b->x() : a->y() < b->y();
    });
    for (int i = 0; i < expected.size(); ++i) {
        SCOPED_TRACE(expected[i].first.toStdString());
        EXPECT_EQ(buttons[i]->accessibleName(), expected[i].first);
        if (expected[i].second < 0)
            continue;
        buttons[i]->click();
        int knob;
        for (int tick = 0; tick < 20; ++tick)
            EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), tick < 10 ? UINT64_C(1) << expected[i].second : 0);
    }
}

TEST(YamahaPanel, ButtonsCloseTheContactsTheyName)
{
    midi_lcd_set_type(MIDI_LCD_FB01);
    expectButtons(MIDI_LCD_FB01, { { "SYSTEM\nSET UP", 0 }, { "INST\nSELECT", 1 }, { "DATA ENTRY\n-1/NO", 6 }, { "DATA ENTRY\n+1/YES", 7 },
                                   { "INST\nASSIGN", 2 }, { "INST\nFUNCTION", 3 }, { "VOICE\nFUNCTION", 4 }, { "VOICE\nSELECT", 5 } });
    midi_lcd_set_type(MIDI_LCD_TG100);
    expectButtons(MIDI_LCD_TG100, { { "PLAY", 5 }, { "PART", 4 }, { "EDIT", 3 }, { "CURSOR", 2 }, { "- / NO", 1 }, { "+ / YES", 0 } });
    midi_lcd_set_type(MIDI_LCD_MU5);
    expectButtons(MIDI_LCD_MU5, { { "PART -", 0 }, { "PART +", 1 }, { "VALUE -", 2 }, { "VALUE +", 3 }, { "MUTE", 4 }, { "EXIT", 5 }, { "OCT HOLD", -1 },
                                  { "1", 18 }, { "2", 17 }, { "3", 16 }, { "4", 15 }, { "5", 14 }, { "6", 13 }, { "7", 12 }, { "8", 8 }, { "9", 7 }, { "0", 6 },
                                  { "OCT -", 20 }, { "OCT +", 19 }, { "MSTR TUNE", 21 }, { "TRANSPOSE", 22 }, { "MUTE LOCK", 23 }, { "VELOCITY", 24 },
                                  { "LOCAL CTRL", 25 }, { "DUMP OUT", 26 }, { "INIT ALL", 27 }, { "VOL", 28 }, { "PAN", 29 }, { "MIDI CH", 30 },
                                  { "NOTE SHIFT", 31 }, { "PART TUNE", 32 }, { "BEND RANGE", 33 }, { "+/-", 34 }, { "ENTER", 35 } });
    midi_lcd_set_type(MIDI_LCD_MU15);
    expectButtons(MIDI_LCD_MU15, { { "EDIT HOLD", -1 }, { "PART -", 2 }, { "PART +", 1 }, { "VALUE -", 0 }, { "VALUE +", 3 }, { "XG BANK", 4 }, { "PLAY/EDIT", 5 },
                                   { "OCT -", 18 }, { "OCT +", 19 }, { "MSTR TUNE", 20 }, { "VELOCITY", 17 }, { "LOCAL CTRL", 16 }, { "DUMP OUT", 15 },
                                   { "INIT ALL", 12 }, { "VOL", 13 }, { "PAN", 14 }, { "NOTE SHIFT", 6 }, { "SOLO", 7 }, { "MUTE", 8 },
                                   { "DRY LVL", 21 }, { "INS/SYS", 22 }, { "VAR TYPE", 23 }, { "VAR SEND", 26 }, { "CHO TYPE", 25 }, { "CHO SEND", 24 },
                                   { "REV TYPE", 27 }, { "REV SEND", 28 }, { "VIB RATE", 29 }, { "VIB DEPTH", 32 }, { "VIB DELAY", 31 }, { "ATTACK", 30 },
                                   { "RELEASE", 33 }, { "CUTOFF", 34 }, { "RESONANCE", 35 } });
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, PortableModules)
{
    for (int type : { MIDI_LCD_MU5, MIDI_LCD_MU15, MIDI_LCD_MU10 }) {
        midi_lcd_set_type(type);
        midi_lcd_set_controls(type, 0, 42);
        MidiLcdWindow window;
        window.show();
        EXPECT_TRUE(window.windowTitle().contains(type == MIDI_LCD_MU5 ? "MU5" : type == MIDI_LCD_MU15 ? "MU15" : "MU10"));
        const auto buttons = window.findChildren<QAbstractButton *>();
        ASSERT_EQ(buttons.size(), type == MIDI_LCD_MU10 ? 0 : 34);
        for (auto *button : buttons)
            EXPECT_TRUE(button->parentWidget()->rect().contains(button->geometry()));
        auto *volume = window.findChild<QAbstractSlider *>();
        ASSERT_NE(volume, nullptr);
        if (type == MIDI_LCD_MU15) {
            EXPECT_NE(window.findChild<QDial *>(), nullptr);
        } else {
            EXPECT_EQ(window.findChild<QDial *>(), nullptr);
            const auto sliders = window.findChildren<QSlider *>();
            ASSERT_EQ(sliders.size(), 1);
            EXPECT_EQ(volume, sliders.first());
            EXPECT_EQ(sliders.first()->orientation(), Qt::Vertical);
            EXPECT_TRUE(volume->parentWidget()->rect().contains(volume->geometry()));
            EXPECT_GT(volume->x(), volume->parentWidget()->width() * 4 / 5);
            EXPECT_EQ(volume->value(), 42);
        }
        for (auto *button : buttons) {
            EXPECT_FALSE(button->geometry().intersects(volume->geometry()));
            for (auto *other : buttons)
                if (button != other) {
                    EXPECT_FALSE(button->geometry().intersects(other->geometry()));
                }
        }
        if (type == MIDI_LCD_MU5) {
            auto *hold = buttons.last();
            for (auto *button : buttons)
                EXPECT_LT(button->geometry().right(), volume->x());
            ASSERT_TRUE(hold->isCheckable());
            auto *enter = buttons[buttons.size() - 2];
            EXPECT_TRUE(enter->toolTip().contains("OCT HOLD"));
            hold->click();
            enter->click();
            window.hide();
            EXPECT_FALSE(hold->isChecked());
            window.show();
            for (int key : { Qt::Key_Up, Qt::Key_Down }) {
                QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
                QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
                QApplication::sendEvent(volume, &press);
                QApplication::sendEvent(volume, &release);
                EXPECT_EQ(volume->value(), 42);
            }
            constexpr uint64_t up = 1u << 19, down = 1u << 20, octaves = up | down;
            const uint64_t states[] = { octaves, octaves | (UINT64_C(1) << 35), octaves, 0, up, 0, down, 0 };
            for (uint64_t state : states)
                for (int i = 0; i < 10; ++i) {
                    int gain;
                    EXPECT_EQ(midi_lcd_read_controls(&gain, nullptr), state);
                    EXPECT_EQ(gain, 42);
                }
        }
        else if (type == MIDI_LCD_MU15) {
            int knob;
            for (uint64_t held : { UINT64_C(1) << 5, UINT64_C(0) }) { // EDIT HOLD
                buttons.last()->click();
                for (int i = 0; i < 10; ++i)
                    EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), held);
            }
        }
        volume->setValue(37);
        int gain;
        midi_lcd_read_controls(&gain, nullptr);
        EXPECT_EQ(gain, 37);
        midi_lcd_set_type(type);
        midi_lcd_read_controls(&gain, nullptr);
        EXPECT_EQ(gain, 37);
        volume->setValue(100);
        EXPECT_FALSE(window.grab().isNull());
    }
    midi_lcd_set_type(MIDI_LCD_NONE);
}

// Qt lets go of a pressed button when a click elsewhere takes its focus. One held by its key must stay down.
TEST(YamahaPanel, KeyHoldsAClickedButton)
{
    midi_lcd_set_type(MIDI_LCD_MU15);
    MidiLcdWindow window;
    window.show();
    window.activateWindow();
    QApplication::processEvents();
    const auto buttons = window.findChildren<QAbstractButton *>();
    ASSERT_EQ(buttons.size(), 34);
    auto *edit = buttons[5], *vol = buttons[13];
    ASSERT_EQ(edit->accessibleName(), "PLAY/EDIT");
    EXPECT_TRUE(edit->focusPolicy() & Qt::ClickFocus); // Otherwise the arrow keys stay with a VOLUME knob used before.
    edit->setFocus();
    ASSERT_TRUE(edit->hasFocus());
    QKeyEvent press(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_P, Qt::NoModifier);
    QApplication::sendEvent(edit, &press);
    vol->setFocus();
    EXPECT_TRUE(edit->isDown());
    QApplication::sendEvent(vol, &release);
    EXPECT_FALSE(edit->isDown());
    midi_lcd_set_type(MIDI_LCD_NONE);
}

// An attached panel follows the VM window, so a held button can move away from under the mouse.
TEST(YamahaPanel, LettingGoCountsOutsideTheButton)
{
    midi_lcd_set_type(MIDI_LCD_TG100);
    QImage lcd;
    MidiPanel panel(nullptr, lcd, MIDI_LCD_TG100);
    auto *button = panel.findChild<QAbstractButton *>();
    ASSERT_NE(button, nullptr);
    int releases = 0;
    QObject::connect(button, &QAbstractButton::released, [&] { ++releases; });
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(5, 5), QPointF(5, 5), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(-90, 5), QPointF(5, 5), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(button, &press);
    QApplication::sendEvent(button, &release);
    int knob;
    for (int tick = 0; tick < 20; ++tick)
        EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), tick < 10 ? 1u : 0u);
    EXPECT_EQ(releases, 1);
    QMouseEvent inside(QEvent::MouseButtonRelease, QPointF(5, 5), QPointF(5, 5), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(button, &press);
    QApplication::sendEvent(button, &inside);
    EXPECT_EQ(releases, 2);
    midi_lcd_set_type(MIDI_LCD_NONE);
}

static bool sendContextMenu(QWidget *widget, const QPoint &pos, bool menuKey = false)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 13, 0)
    const QInputDevice keyboard({}, 0, QInputDevice::DeviceType::Keyboard);
    QContextMenuEvent menu(pos, pos, Qt::NoModifier, menuKey ? &keyboard : nullptr);
#else
    QContextMenuEvent menu(menuKey ? QContextMenuEvent::Keyboard : QContextMenuEvent::Mouse, pos, pos);
#endif
    QApplication::sendEvent(widget, &menu);
    return menu.isAccepted();
}

static void rightClick(QAbstractButton *button)
{
    const QPoint pos = button->rect().center();
    QMouseEvent press(QEvent::MouseButtonPress, pos, pos, Qt::RightButton, Qt::RightButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, pos, pos, Qt::RightButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(button, &press);
    QApplication::sendEvent(button, &release);
    EXPECT_TRUE(sendContextMenu(button, pos));
}

TEST(YamahaPanel, RightClickHoldsMultipleButtons)
{
    midi_lcd_set_type(MIDI_LCD_MU15);
    MidiLcdWindow window;
    window.setContextMenuPolicy(Qt::NoContextMenu);
    window.show();
    window.activateWindow();
    QApplication::processEvents();
    const auto buttons = window.findChildren<QAbstractButton *>();
    ASSERT_EQ(buttons.size(), 34);
    auto *edit = buttons[5], *bank = buttons[4], *vol = buttons[13];
    constexpr unsigned editBit = 1u << 5, bankBit = 1u << 4, volBit = 1u << 13;
    const auto expect = [](uint64_t mask) {
        int knob;
        for (int tick = 0; tick < 10; ++tick)
            EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), mask);
    };
    rightClick(edit);
    expect(editBit);
    edit->click();
    vol->click();
    expect(editBit | volBit);
    expect(editBit);
    rightClick(bank);
    expect(editBit | bankBit);
    rightClick(edit);
    expect(bankBit);
    rightClick(edit);
    expect(editBit | bankBit);
    QKeyEvent press(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_P, Qt::NoModifier);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(bank, &press);
    QApplication::sendEvent(bank, &escape);
    expect(editBit); // P still holds PLAY/EDIT.
    edit->setFocus(); // A real click does this first.
    ASSERT_TRUE(edit->hasFocus());
    rightClick(edit);
    EXPECT_TRUE(edit->isDown()); // Otherwise the firmware sees a second press.
    QApplication::sendEvent(bank, &release);
    expect(editBit);
    rightClick(edit);
    expect(0);
    rightClick(bank);
    expect(bankBit);
    rightClick(buttons.last()); // EDIT HOLD
    expect(editBit | bankBit);
    rightClick(buttons.last());
    expect(bankBit);
    rightClick(edit);
    expect(editBit | bankBit);
    window.hide();
    expect(0);
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, OnlyAHeldSwitchIsMarked)
{
    midi_lcd_set_type(MIDI_LCD_MU15);
    MidiLcdWindow window;
    window.setContextMenuPolicy(Qt::NoContextMenu);
    window.show();
    const auto buttons = window.findChildren<QAbstractButton *>();
    ASSERT_EQ(buttons.size(), 34);
    auto *vol = buttons[13];
    const QImage plain = vol->grab().toImage();
    vol->setFocus(); // A real click does this first.
    rightClick(vol);
    EXPECT_NE(vol->grab().toImage(), plain);
    rightClick(vol);
    EXPECT_EQ(vol->grab().toImage(), plain);
    EXPECT_EQ(window.focusWidget(), nullptr); // Space belongs to the panel again.
#if QT_CONFIG(accessibility)
    auto *accessible = QAccessible::queryAccessibleInterface(vol);
    ASSERT_NE(accessible, nullptr);
    EXPECT_EQ(accessible->role(), QAccessible::Button);
#endif
    EXPECT_FALSE(sendContextMenu(vol, {}, true)); // The menu key still opens the panel menu.
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(RolandPanel, EscapeReleasesHoldBeforeExit)
{
    midi_lcd_set_type(MIDI_LCD_SC880);
    MidiLcdWindow window;
    window.setContextMenuPolicy(Qt::NoContextMenu);
    window.show();
    QAbstractButton *preview = nullptr;
    for (auto *button : window.findChildren<QAbstractButton *>())
        if (button->accessibleName() == "PREVIEW")
            preview = button;
    ASSERT_NE(preview, nullptr);
    rightClick(preview);
    const auto expect = [](uint64_t mask) {
        int delta;
        for (int tick = 0; tick < 6; ++tick)
            EXPECT_EQ(midi_lcd_read_encoder(&delta), mask);
    };
    expect(1u << 6);
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QKeyEvent up(QEvent::KeyRelease, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&window, &down);
    QApplication::sendEvent(&window, &up);
    expect(0);
    expect(0); // EXIT would come after the first release.
    QApplication::sendEvent(&window, &down);
    QApplication::sendEvent(&window, &up);
    expect(1u << 3);
    expect(0);
    midi_lcd_set_type(MIDI_LCD_NONE);
}

// The menu takes the release of a button or slider that was held when it opened.
TEST(YamahaPanel, MenuLetsGoOfWhatIsHeld)
{
    midi_lcd_set_type(MIDI_LCD_MU5);
    MidiLcdWindow window;
    window.setContextMenuPolicy(Qt::NoContextMenu); // An offscreen menu would also take the focus, which hides the fault.
    window.show();
    auto *button = window.findChild<QAbstractButton *>();
    auto *volume = window.findChild<QSlider *>();
    ASSERT_NE(button, nullptr);
    ASSERT_NE(volume, nullptr);
    const auto mouse = [](QWidget *widget, QEvent::Type type, Qt::MouseButtons held) {
        QMouseEvent event(type, widget->rect().center(), widget->rect().center(), Qt::LeftButton, held, Qt::NoModifier);
        QApplication::sendEvent(widget, &event);
        return event.isAccepted();
    };
    mouse(button, QEvent::MouseButtonPress, Qt::LeftButton);
    mouse(volume, QEvent::MouseButtonPress, Qt::LeftButton);
    EXPECT_LT(volume->value(), 100);
    sendContextMenu(&window, QPoint());
    int knob;
    for (int tick = 0; tick < 20; ++tick)
        EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), tick < 10 ? 1u : 0u);
    EXPECT_FALSE(mouse(volume, QEvent::MouseButtonRelease, Qt::NoButton)); // Nothing is held any more.
    midi_lcd_set_type(MIDI_LCD_NONE);
}

// On a German keyboard ] is AltGr and 9. If AltGr goes up first, the held key says 9 from then on.
TEST(YamahaPanel, HeldKeyMayChangeItsName)
{
    midi_lcd_set_type(MIDI_LCD_MU5);
    QImage lcd;
    MidiPanel panel(nullptr, lcd, MIDI_LCD_MU5);
    const auto key = [&](QEvent::Type type, int name, quint32 code, uint64_t contacts, bool repeat = false,
                         const QString &text = {}, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
#ifdef Q_OS_MACOS
        QKeyEvent event(type, name, modifiers, 1, code, 0, text, repeat);
#else
        QKeyEvent event(type, name, modifiers, code, 0, 0, text, repeat);
#endif
        panel.handleKey(&event);
        int knob;
        for (int tick = 0; tick < 10; ++tick)
            EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), contacts);
    };
    key(QEvent::KeyPress, Qt::Key_BracketRight, 18, 2);
    key(QEvent::KeyRelease, Qt::Key_9, 18, 2, true); // X11 repeats a held key as up and down.
    key(QEvent::KeyPress, Qt::Key_9, 18, 2, true);
    key(QEvent::KeyRelease, Qt::Key_9, 18, 0);
    // Windows: AltGr is Ctrl+Alt, and a held key that changed its name repeats as a new press.
    const auto altGr = Qt::ControlModifier | Qt::AltModifier;
    key(QEvent::KeyPress, Qt::Key_BracketRight, 10, 2, false, "]", altGr);
    key(QEvent::KeyPress, Qt::Key_9, 10, 2, false, "9");
    key(QEvent::KeyRelease, Qt::Key_9, 10, 0, false, "9");
    // macOS: Option and 6, with the name of the plain key.
    key(QEvent::KeyPress, Qt::Key_6, 22, 2, false, "]", Qt::AltModifier);
    key(QEvent::KeyRelease, Qt::Key_6, 22, 0, false, "6");
    // Other keys with Ctrl+Alt are shortcuts.
    key(QEvent::KeyPress, Qt::Key_9, 10, 0, false, "9", altGr);
    key(QEvent::KeyPress, Qt::Key_BracketLeft, 11, 0, false, "[", Qt::ControlModifier);
    key(QEvent::KeyPress, Qt::Key_BracketLeft, 11, 0, false, "[", Qt::AltModifier | Qt::MetaModifier);
    key(QEvent::KeyPress, Qt::Key_5, 23, 1, false, "[", Qt::AltModifier);
    key(QEvent::KeyRelease, Qt::Key_5, 23, 0);
    // Keys without a code of their own.
    key(QEvent::KeyPress, Qt::Key_BracketLeft, 1, 1);
    key(QEvent::KeyPress, Qt::Key_BracketRight, 1, 3);
    key(QEvent::KeyRelease, Qt::Key_BracketLeft, 1, 2);
    key(QEvent::KeyRelease, Qt::Key_BracketRight, 1, 0);
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, ToneGenerators)
{
    struct Model { int type; const char *name; int count; };
    for (const auto &model : { Model{ MIDI_LCD_FB01, "FB-01", 8 }, Model{ MIDI_LCD_TG100, "TG100", 6 },
                               Model{ MIDI_LCD_MU90B, "MU90B", 0 }, Model{ MIDI_LCD_MU100B, "MU100B", 0 } }) {
        SCOPED_TRACE(model.name);
        midi_lcd_set_type(model.type);
        MidiLcdWindow window;
        window.show();
        EXPECT_TRUE(window.windowTitle().contains(model.name));
        auto buttons = window.findChildren<QAbstractButton *>();
        ASSERT_EQ(buttons.size(), model.count);
        auto *dial = window.findChild<QDial *>();
        ASSERT_NE(dial, nullptr);
        EXPECT_TRUE(dial->parentWidget()->rect().contains(dial->geometry()));
        int gain;
        dial->setValue(45);
        midi_lcd_read_controls(&gain, nullptr);
        EXPECT_EQ(gain, 45);
        dial->setValue(100);

        std::sort(buttons.begin(), buttons.end(), [](auto *a, auto *b) {
            return a->y() == b->y() ? a->x() < b->x() : a->y() < b->y();
        });
        for (int i = 0; i < model.count; ++i) {
            auto *button = buttons[i];
            EXPECT_TRUE(button->parentWidget()->rect().contains(button->geometry()));
            EXPECT_FALSE(button->geometry().intersects(dial->geometry()));
            if (i < model.count / 2) {
                auto *below = buttons[i + model.count / 2];
                EXPECT_EQ(button->x(), below->x());
                EXPECT_LT(button->geometry().bottom(), below->y());
            }
        }
        if (MIDI_LCD_YAMAHA_NO_LCD(model.type)) {
            QImage lcd;
            MidiPanel panel(nullptr, lcd, model.type);
            panel.resize(panel.sizeHint());
            panel.show();
            midi_lcd_t state{};
            panel.setState(state);
            const auto idle = panel.grab().toImage().scaled(panel.size());
            state.led = 1;
            panel.setState(state);
            const auto active = panel.grab().toImage().scaled(panel.size());
            EXPECT_NE(idle.pixel(360, 195), active.pixel(360, 195)); // MIDI A
            EXPECT_EQ(idle.pixel(422, 195), active.pixel(422, 195)); // MIDI B
        }
        EXPECT_FALSE(window.grab().isNull());
    }
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, PanelsFitDesktop)
{
    const QRect screen = QApplication::primaryScreen()->availableGeometry();
    QWidget owner;
    owner.move(screen.topLeft());
    owner.resize(screen.width() - 20, qMin(screen.height() / 2, screen.height() - 220));
    owner.show();
    for (int type : { MIDI_LCD_MU5, MIDI_LCD_MU10, MIDI_LCD_MU15, MIDI_LCD_FB01, MIDI_LCD_TG100, MIDI_LCD_MU90B, MIDI_LCD_MU100B }) {
        SCOPED_TRACE(type);
        midi_lcd_set_type(type);
        MidiLcdWindow window(&owner);
        window.show();
        EXPECT_TRUE(screen.contains(window.frameGeometry()));
        EXPECT_FALSE(window.frameGeometry().intersects(owner.frameGeometry()));
        EXPECT_GT(window.width(), window.minimumWidth());
        MidiLcdWindow detached;
        detached.show();
        EXPECT_LE(detached.frameGeometry().width(), screen.width());
        EXPECT_LE(detached.frameGeometry().height(), screen.height());
    }
    {
        // The gap below fits a small panel, but the room beside the VM is larger.
        const int trim = owner.frameGeometry().height() - owner.height();
        owner.resize(60, screen.height() - 2 * trim - 155);
        midi_lcd_set_type(MIDI_LCD_MU10);
        MidiLcdWindow window(&owner);
        window.show();
        EXPECT_EQ(window.frameGeometry().left(), owner.frameGeometry().right() + 1);
    }
    // No gap fits the MU15. The bottom right corner leaves the most guest pixels visible.
    owner.resize(screen.width() - 80, screen.height() - 60);
    midi_lcd_set_type(MIDI_LCD_MU15);
    MidiLcdWindow window(&owner);
    window.show();
    EXPECT_EQ(window.frameGeometry().bottomRight(), screen.bottomRight());
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, TitleBarMovesPanelOnce)
{
    if (QApplication::platformName() != "offscreen")
        GTEST_SKIP() << "Only there does full screen drop the window frame at once.";
    const auto wait = [] {
        QEventLoop loop;
        QTimer::singleShot(100, &loop, &QEventLoop::quit); // Several 16 ms polls
        loop.exec();
    };
    midi_lcd_set_type(MIDI_LCD_TG100);
    QWidget owner;
    owner.resize(300, 100);
    owner.show();
    MidiLcdWindow window(&owner);
    window.show();
    const auto renewFrame = [&] {
        window.showFullScreen();
        wait();
        window.showNormal();
        wait();
    };
    // Place the panel while it has no frame, as on the first show on X11. Then the frame comes.
    window.showFullScreen();
    wait();
    owner.move(0, 50);
    wait();
    renewFrame();
    EXPECT_EQ(window.pos(), owner.frameGeometry().bottomLeft() + QPoint(0, 1));
    // A later change means a monitor with another scale: the dragged panel stays.
    const QPoint dragged = window.pos() + QPoint(20, 30);
    window.move(dragged);
    renewFrame();
    EXPECT_EQ(window.pos(), dragged);
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, SixteenCharacterDisplays)
{
    for (int type : { MIDI_LCD_FB01, MIDI_LCD_TG100 }) {
        SCOPED_TRACE(type);
        midi_lcd_set_type(type);
        midi_lcd_t state{};
        const QRect lcd = type == MIDI_LCD_FB01 ? QRect(128, 99, 456, 80) : QRect(158, 82, 342, 64);
        auto grab = [&](int cursor = -1) {
            midi_lcd_set_chars(1, state.ddram, state.cgram, 0, cursor);
            MidiLcdWindow view;
            view.resize(view.minimumSize());
            view.show();
            const auto image = view.grab().toImage();
            return image.copy(QTransform::fromScale(image.width() / 1240., image.height() / 246.).mapRect(lcd));
        };
        const auto blank = grab();
        auto cell = [](const QImage &image, int i) {
            const int x = qRound((16 + i * 48) * image.width() / 800.);
            return image.copy(x, 0, qRound(48 * image.width() / 800.), image.height());
        };
        // Custom character zero fills every position. Light one dot at a time.
        for (int row = 0; row < 8; ++row)
            for (int bit = 1; bit <= 16; bit *= 2) {
                state.cgram[row] = bit;
                const auto lit = grab();
                for (int i = 0; i < 16; ++i)
                    EXPECT_NE(cell(lit, i), cell(blank, i)) << i << " row " << row << " bit " << bit;
                state.cgram[row] = 0;
            }
        for (int i : { 0, 7, 8, 15 }) {
            const int address = i < 8 ? i : i + 32;
            state.ddram[address] = 0xff;
            EXPECT_NE(cell(grab(), i), cell(blank, i)) << i;
            state.ddram[address] = 0;
            const auto underlined = grab(i < 8 ? i : 64 + i - 8);
            for (int other = 0; other < 16; ++other)
                if (std::abs(other - i) != 1) { // Neighbours share a pixel at this size.
                    EXPECT_EQ(cell(underlined, other) != cell(blank, other), other == i) << other << " cursor " << i;
                }
        }
    }
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, Mu10PowerLampFollowsFirmware)
{
    QImage lcd;
    MidiPanel panel(nullptr, lcd, MIDI_LCD_MU10);
    panel.resize(panel.sizeHint() / 2);
    panel.show();
    midi_lcd_t state{};
    panel.setState(state);
    const auto off = panel.grab().toImage();
    state.led = 1;
    panel.setState(state);
    EXPECT_NE(panel.grab().toImage(), off);
}

TEST(YamahaPanel, ModelControlsAndDisplay)
{
    for (int type : { MIDI_LCD_MU50, MIDI_LCD_MU90, MIDI_LCD_MU100, MIDI_LCD_MU100R }) {
        SCOPED_TRACE(type);
        midi_lcd_set_type(type);
        midi_lcd_set_controls(type, 0, 30);
        midi_lcd_set_type(MIDI_LCD_NONE);
        midi_lcd_set_type(type);
        MidiLcdWindow window;
        window.show();
        EXPECT_TRUE(window.windowTitle().startsWith("Yamaha MU"));
        const auto buttons = window.findChildren<QAbstractButton *>();
        ASSERT_EQ(buttons.size(), type == MIDI_LCD_MU50 ? 14 : 15);
        EXPECT_EQ(window.findChildren<QDial *>().size(), type == MIDI_LCD_MU100R ? 2 : 1);
        for (auto *button : buttons)
            EXPECT_TRUE(button->parentWidget()->rect().contains(button->geometry()));
        const QStringList arrows = { "PART −", "PART +", "SELECT −", "SELECT +", "VALUE −", "VALUE +" };
        for (int i = 0; i < arrows.size(); ++i)
            EXPECT_EQ(buttons[buttons.size() - arrows.size() + i]->accessibleName(), arrows[i]);
        buttons.first()->click();
        int knob;
        EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), 1u << 7);
        EXPECT_EQ(knob, 30);
        window.findChild<QDial *>()->setValue(100);
        for (int i = 0; i < 19; ++i)
            midi_lcd_read_controls(&knob, nullptr);
        EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), 0u);
        if (type == MIDI_LCD_MU100R) {
            for (auto *dial : window.findChildren<QDial *>())
                if (dial->wrapping())
                    dial->setValue(dial->maximum() - 1);
            EXPECT_EQ(midi_lcd_read_controls(&knob, nullptr), 1u << 14);
        }
        EXPECT_FALSE(window.grab().isNull());
    }
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, ModeLampsFollowFirmwareBits)
{
    QImage lcd;
    MidiPanel panel(nullptr, lcd, MIDI_LCD_MU100R);
    panel.resize(panel.sizeHint());
    panel.show();
    const auto buttons = panel.findChildren<QAbstractButton *>();
    const QStringList modes = { "PLAY", "EDIT", "UTIL", "EFFECT", "MODE", "EQ" };
    ASSERT_GE(buttons.size(), modes.size());
    midi_lcd_t state{};
    for (int i = 0; i < modes.size(); ++i) {
        EXPECT_EQ(buttons[i]->accessibleName(), modes[i]);
        state.led = 0;
        panel.setState(state);
        const auto off = buttons[i]->grab().toImage();
        state.led = 1 << i;
        panel.setState(state);
        EXPECT_NE(buttons[i]->grab().toImage(), off);
    }
}

TEST(YamahaPanel, OnlyTurningTheWheelSendsSteps)
{
    midi_lcd_set_type(MIDI_LCD_MU100R);
    QImage lcd;
    MidiPanel panel(nullptr, lcd, MIDI_LCD_MU100R);
    panel.resize(panel.sizeHint());
    panel.show();
    QDial *wheel = nullptr;
    for (auto *dial : panel.findChildren<QDial *>())
        if (dial->wrapping())
            wheel = dial;
    ASSERT_TRUE(wheel);
    auto presses = [] {
        int up = 0, down = 0, gain;
        uint64_t last = 0;
        for (int i = 0; i < 1300; ++i) {
            const uint64_t now = midi_lcd_read_controls(&gain, nullptr);
            up += (now & ~last) >> 13 & 1;
            down += (now & ~last) >> 14 & 1;
            last = now;
        }
        return qMakePair(up, down);
    };
    auto mouse = [&](QEvent::Type type, QPoint rim) {
        const QPoint at = wheel->rect().center() + rim;
        QMouseEvent event(type, at, wheel->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(wheel, &event);
    };
    const QPoint three(35, 0), half(25, 25), six(0, 35);
    mouse(QEvent::MouseButtonPress, three);
    mouse(QEvent::MouseButtonRelease, three);
    EXPECT_EQ(presses(), qMakePair(0, 0));
    mouse(QEvent::MouseButtonPress, three);
    mouse(QEvent::MouseMove, half);
    mouse(QEvent::MouseMove, six);
    mouse(QEvent::MouseButtonRelease, six);
    EXPECT_EQ(presses(), qMakePair(6, 0));
    // A notch of the mouse wheel is three steps, also across the place where the dial wraps.
    for (int turn : { 1, -1, -1, 1 }) {
        const QPoint at = wheel->rect().center();
        QWheelEvent notch(at, wheel->mapToGlobal(at), {}, { 0, 120 * turn }, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(wheel, &notch);
        EXPECT_EQ(presses(), turn > 0 ? qMakePair(3, 0) : qMakePair(0, 3));
    }
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, DialsLeaveSelectKeysToFirmware)
{
    QImage lcd;
    MidiPanel panel(nullptr, lcd, MIDI_LCD_MU100R);
    for (auto *dial : panel.findChildren<QDial *>()) {
        midi_lcd_set_type(panel.type);
        const int before = dial->value();
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
        QKeyEvent up(QEvent::KeyRelease, Qt::Key_Left, Qt::NoModifier);
        QApplication::sendEvent(dial, &down);
        QApplication::sendEvent(dial, &up);
        int gain;
        EXPECT_EQ(dial->value(), before);
        EXPECT_EQ(midi_lcd_read_controls(&gain, nullptr), 1u << 12);
        EXPECT_EQ(gain, 100);
    }
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, WheelKeepsStepsAcrossWrap)
{
    midi_lcd_set_type(MIDI_LCD_MU100R);
    QImage lcd;
    MidiPanel panel(nullptr, lcd, MIDI_LCD_MU100R);
    for (auto *dial : panel.findChildren<QDial *>()) {
        if (!dial->wrapping())
            continue;
        dial->setValue(10);
        dial->setValue(0);
        dial->setValue(dial->maximum() - 1);
        int gain;
        for (int step = 0; step < 21; ++step) {
            for (int i = 0; i < 20; ++i) {
                const unsigned pressed = 1u << (step < 10 ? 13 : 14);
                ASSERT_EQ(midi_lcd_read_controls(&gain, nullptr), i < 10 ? pressed : 0u);
            }
        }
    }
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, EverySignAndSegmentShows)
{
    auto section = ini_find_or_create_section(nullptr, "MIDI LCD");
    const int saved = ini_section_get_int(section, "lcd_only", 0);
    ini_section_set_int(section, "lcd_only", 1);
    midi_lcd_set_type(MIDI_LCD_MU50);
    midi_lcd_t state;
    midi_lcd_get(&state);
    auto grab = [&] {
        midi_lcd_set_chars(1, state.ddram, state.cgram, 0, -1);
        MidiLcdWindow view;
        view.resize(800, 240);
        view.show();
        return view.grab().toImage();
    };
    // Characters 3 and 7 hold the picture's last column, the cursor, the numbers, the mode, the key shift, pan and sends.
    const auto empty = grab();
    for (int row = 0; row < 8; ++row)
        for (int bit = 1; bit < 32; bit *= 2)
            for (int character : { 3, 7 }) {
                // Not drawn: MIC, LINE and BANK/PGM#. The lower half of the 1 in the key shift comes with the upper one.
                if (character == 3 && ((bit == 1 && (row == 0 || row == 1 || row == 2 || row == 5)) || (bit == 8 && row == 7)))
                    continue;
                state.cgram[character * 8 + row] = bit;
                EXPECT_NE(grab(), empty) << "character " << character << ", row " << row << ", bit " << bit;
                state.cgram[character * 8 + row] = 0;
            }
    // The signs of the controller's own character set must not look alike.
    QList<QImage> seen;
    for (int code : { 0x20, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x19, 0x1a, 0x1d, 0x1e }) {
        state.ddram[0] = code;
        const auto image = grab().scaled(800, 240).copy(0, 0, 50, 70);
        EXPECT_FALSE(seen.contains(image)) << "code " << code;
        seen.append(image);
    }
    ini_section_set_int(section, "lcd_only", saved);
    midi_lcd_set_type(MIDI_LCD_NONE);
}

// The MU5's display is not made of letters: the firmware lights its strokes and bars through the dots of eight custom
// characters. A random walk through the menus lit 309 of the 320 dots. Each must show, and these at their places.
static void checkPortableSegments(int type)
{
    auto section = ini_find_or_create_section(nullptr, "MIDI LCD");
    const int saved = ini_section_get_int(section, "lcd_only", 0);
    midi_lcd_set_type(type);
    midi_lcd_t state;
    midi_lcd_get(&state);
    auto grab = [&](bool full = false, QSize size = QSize(0, 0)) {
        ini_section_set_int(section, "lcd_only", !full);
        midi_lcd_set_chars(1, state.ddram, state.cgram, 0, -1);
        MidiLcdWindow view;
        view.resize(full ? size : QSize(800, 240));
        view.show();
        const auto image = view.grab().toImage();
        // Only the compact checks below use fixed pixel coordinates.
        return full ? image : image.scaled(view.size());
    };
    const auto empty = grab();
    const auto emptyPanel = grab(true); // Qt clamps the requested size to the panel minimum.
    for (int row = 0; row < 64; ++row)
        for (int bit = 1; bit < 32; bit *= 2) {
            const bool unused = row == 7 || (row == 3 && bit >= 8) || (row == 4 && bit == 16) || (row == 15 && bit >= 4);
            state.cgram[row] = bit;
            EXPECT_EQ(grab() == empty, unused) << "row " << row << ", bit " << bit;
            EXPECT_EQ(grab(true) == emptyPanel, unused) << "full panel row " << row << ", bit " << bit;
            state.cgram[row] = 0;
        }
    const struct { int row, bit, x, y; } places[] = {
        // the last digit: top, upper left, upper right, middle, lower left, lower right, bottom
        { 0, 16, 747, 39 }, { 0, 8, 731, 55 }, { 0, 4, 763, 55 }, { 0, 2, 747, 71 }, { 0, 1, 731, 87 }, { 8, 16, 763, 87 }, { 8, 8, 747, 103 },
        // the top of the other digits
        { 6, 16, 522, 39 }, { 5, 16, 567, 39 }, { 2, 16, 657, 39 }, { 1, 16, 702, 39 },
        // the sign or letter before the value: the same strokes, then the plus's upright
        { 4, 8, 612, 39 }, { 4, 2, 596, 55 }, { 3, 4, 628, 55 }, { 3, 2, 612, 71 }, { 4, 1, 596, 87 }, { 11, 16, 628, 87 }, { 12, 16, 612, 103 },
        { 3, 1, 612, 61 }, { 4, 4, 612, 81 },
        // level bars: top and bottom of parts 1 and 2, top of part 7, bottom of part 16
        { 8, 2, 37, 118 }, { 15, 1, 37, 208 }, { 16, 16, 85, 118 }, { 47, 16, 85, 208 }, { 24, 16, 325, 118 }, { 63, 1, 757, 208 },
    };
    for (const auto &place : places) {
        state.cgram[place.row] = place.bit;
        EXPECT_NE(grab().pixel(place.x, place.y), empty.pixel(place.x, place.y)) << "row " << place.row << ", bit " << place.bit;
        state.cgram[place.row] = 0;
    }
    state.ddram[7] = 0xff; // a full block as the name's last letter
    EXPECT_NE(grab().pixel(455, 60), empty.pixel(455, 60));

    state.cgram[3] = 2;
    const auto minus = grab(true, {362, 174});
    state.cgram[3] = 3;
    state.cgram[4] = 4;
    EXPECT_NE(grab(true, {362, 174}), minus);

    state.cgram[1] = 31;
    state.cgram[9] = 24;
    const auto eight = grab(true, {400, 192});
    state.cgram[1] = 22; // 3 lacks the two left strokes of 8.
    EXPECT_NE(grab(true, {400, 192}), eight);
    ini_section_set_int(section, "lcd_only", saved);
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(YamahaPanel, Mu5ShowsEverySegmentTheFirmwareUses)
{
    checkPortableSegments(MIDI_LCD_MU5);
}

TEST(YamahaPanel, Mu15ShowsEverySegment)
{
    checkPortableSegments(MIDI_LCD_MU15);
}

TEST(YamahaPanel, CompactMetersFollowFirmware)
{
    auto section = ini_find_or_create_section(nullptr, "MIDI LCD");
    const int saved = ini_section_get_int(section, "lcd_only", 0);
    ini_section_set_int(section, "lcd_only", 1);
    midi_lcd_set_type(MIDI_LCD_MU100);
    midi_lcd_t state;
    midi_lcd_get(&state);
    auto grab = [&](int lamps) {
        midi_lcd_set_chars(1, state.ddram, state.cgram, lamps, -1);
        MidiLcdWindow view;
        view.resize(800, 240);
        view.show();
        return view.grab().toImage().scaled(view.size());
    };
    const auto menu = grab(2);
    state.cgram[27] = 1; // Character 3 lights the part numbers: 1 to 16, then 17 to 32.
    const auto left = grab(1);
    state.cgram[28] = 1;
    const auto both = grab(1);
    const QRect first(56, 134, 368, 13), second(424, 134, 368, 13);
    EXPECT_NE(menu.copy(first), left.copy(first));
    EXPECT_EQ(menu.copy(second), left.copy(second));
    EXPECT_EQ(left.copy(first), both.copy(first));
    EXPECT_NE(left.copy(second), both.copy(second));

    // Pan at center, then hard left on part 1. Part 2 stays centered.
    state.ddram[41] = 0xd7;
    const auto center = grab(1);
    state.ddram[41] = 0xfa;
    const auto panned = grab(1);
    EXPECT_NE(center.copy(59, 88, 17, 40), panned.copy(59, 88, 17, 40));
    EXPECT_EQ(center.copy(81, 73, 17, 60), panned.copy(81, 73, 17, 60));
    ini_section_set_int(section, "lcd_only", saved);
    midi_lcd_set_type(MIDI_LCD_NONE);
}

TEST(RolandPanel, ModuleSwitchesAndFaders)
{
    const struct { int type, keys, faders, highBit; } cases[] = {
        { MIDI_LCD_SC88VL, 21, 0, 22 }, { MIDI_LCD_SK88PRO, 30, 0, 31 },
        { MIDI_LCD_SC155, 32, 9, 31 }, { MIDI_LCD_SC155MK2, 32, 9, 31 },
        { MIDI_LCD_JV1080, 34, 0, 35 }, { MIDI_LCD_JV2080, 38, 0, 39 },
        { MIDI_LCD_XV3080, 41, 0, 47 }, { MIDI_LCD_SC880, 22, 0, 28 },
        { MIDI_LCD_PROE, 35, 0, 34 }, { MIDI_LCD_MV30, 57, 8, 62 }
    };
    for (const auto &model : cases) {
        SCOPED_TRACE(model.type);
        midi_lcd_set_type(model.type);
        MidiLcdWindow window;
        window.show();
        ASSERT_FALSE(window.grab().isNull());
        const auto buttons = window.findChildren<QAbstractButton *>();
        ASSERT_EQ(buttons.size(), model.keys);
        const auto sliders = window.findChildren<QSlider *>();
        ASSERT_EQ(sliders.size(), model.faders);
        int knob;
        auto read = [&] { return MIDI_LCD_ENCODER(model.type) ? midi_lcd_read_encoder(&knob)
                                                             : midi_lcd_read_controls(&knob, nullptr); };
        uint64_t seen = 0;
        for (auto *button : buttons) {
            ASSERT_FALSE(button->accessibleName().isEmpty());
            button->click();
            const uint64_t mask = read();
            ASSERT_NE(mask, 0u);
            EXPECT_EQ(mask & (mask - 1), 0u);
            EXPECT_EQ(seen & mask, 0u);
            seen |= mask;
            for (int i = 0; i < 12; ++i)
                read();
            ASSERT_EQ(read(), 0u);
        }
        EXPECT_EQ(seen >> model.highBit, 1u);
        for (int i = 0; i < sliders.size(); ++i) {
            sliders[i]->setValue(i * 100 + 1);
            uint16_t values[SC155_SLIDERS];
            midi_lcd_get_sliders(values);
            EXPECT_EQ(values[i], i * 100 + 1);
        }
    }
}

TEST(RolandPanel, AttachedPanelFitsDesktop)
{
    const QSize available = QApplication::primaryScreen()->availableGeometry().size();
    QWidget owner;
    owner.resize(available.height() * 2, 400);
    owner.show();
    for (int type : { MIDI_LCD_SC155, MIDI_LCD_SC155MK2, MIDI_LCD_MV30, MIDI_LCD_PROE, MIDI_LCD_SK88PRO }) {
        SCOPED_TRACE(type);
        midi_lcd_set_type(type);
        MidiLcdWindow window(&owner);
        window.show();
        EXPECT_LE(window.width(), available.width());
        EXPECT_LE(window.height(), available.height() * 9 / 10);
    }
}

TEST(RolandPanel, AttachedPanelPlacement)
{
    const QRect screen = QApplication::primaryScreen()->availableGeometry();
    QWidget owner;
    owner.resize(640, 560);
    owner.show();
    for (int type : { MIDI_LCD_JV880_PANEL, MIDI_LCD_SC880, MIDI_LCD_JV1080, MIDI_LCD_JV2080, MIDI_LCD_XV3080 }) {
        midi_lcd_set_type(type);
        MidiLcdWindow window(&owner);
        window.show();
        EXPECT_GE(window.width(), qMin(930, screen.width() - (window.frameGeometry().width() - window.width())));
    }
    if (screen.width() < 700 || QApplication::platformName().contains("wayland"))
        return;
    // Gaps around a centered 800x680 window on 1080- and 1040-pixel desktops.
    const int ownerTrim = owner.frameGeometry().height() - owner.height();
    for (int gap : {198, 178, 120}) {
        const bool beside = gap == 120;
        owner.resize(beside ? screen.width() - 700 : 800, screen.height() - 2 * gap - ownerTrim);
        const int x = beside ? screen.left() : screen.left() + (screen.width() - owner.frameGeometry().width()) / 2;
        owner.move(x, screen.top() + gap);
        for (int type : { MIDI_LCD_JV1080, MIDI_LCD_JV2080, MIDI_LCD_XV3080 }) {
            SCOPED_TRACE(type);
            SCOPED_TRACE(gap);
            midi_lcd_set_type(type);
            MidiLcdWindow window(&owner);
            window.show();
            const QRect panel = window.frameGeometry();
            EXPECT_TRUE(screen.contains(panel));
            EXPECT_FALSE(owner.frameGeometry().intersects(panel));
            EXPECT_GE(window.width(), 620);
            if (beside)
                EXPECT_EQ(panel.left(), owner.frameGeometry().right() + 1);
            else
                EXPECT_TRUE(panel.width() == screen.width() || panel.height() == gap);
        }
    }
    owner.resize(qMin(640, screen.width() - 640), 560);
    const int start = screen.width() >= 1920 ? screen.center().x() - 320 : screen.left();
    for (int x : {start, screen.right() - owner.frameGeometry().width()}) {
        owner.move(x, screen.center().y() - 280);
        for (int type : { MIDI_LCD_SC155, MIDI_LCD_SC155MK2, MIDI_LCD_MV30, MIDI_LCD_PROE, MIDI_LCD_SK88PRO }) {
            SCOPED_TRACE(type);
            midi_lcd_set_type(type);
            MidiLcdWindow window(&owner);
            window.show();
            EXPECT_TRUE(screen.contains(window.frameGeometry()));
            EXPECT_FALSE(owner.frameGeometry().intersects(window.frameGeometry()));
        }
    }
}

TEST(RolandPanel, VolumeFocusPreservesCursorKeys)
{
    QImage image;
    for (int type : { MIDI_LCD_JV880_PANEL, MIDI_LCD_SC8850 }) {
        for (int key : { Qt::Key_Left, Qt::Key_Right }) {
            midi_lcd_set_type(type);
            MidiPanel panel(nullptr, image, type);
            auto dials = panel.findChildren<QDial *>();
            ASSERT_EQ(dials.size(), 2);
            auto *volume = dials.front()->wrapping() ? dials.back() : dials.front();
            volume->setValue(60);
            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
            QApplication::sendEvent(volume, &press);
            QApplication::sendEvent(volume, &release);
            int delta;
            const int leftBit = type == MIDI_LCD_SC8850 ? 1 : 0;
            const int bit = key == Qt::Key_Left ? leftBit : leftBit + 1;
            EXPECT_EQ(midi_lcd_read_encoder(&delta), 1u << bit);
            EXPECT_EQ(delta, 0);
            EXPECT_EQ(volume->value(), 60);
            for (int i = 0; i < 12; ++i)
                midi_lcd_read_encoder(&delta);
            EXPECT_EQ(midi_lcd_read_encoder(&delta), 0u);
            volume->setValue(100);
        }
    }
}

TEST(RolandPanel, FirmwareIndicators)
{
    QImage image;
    midi_lcd_t state{};
    auto render = [&](MidiPanel &panel, int leds) {
        state.led = leds;
        panel.setState(state);
        return panel.grab().toImage();
    };
    MidiPanel arranger(nullptr, image, MIDI_LCD_PROE);
    arranger.resize(arranger.sizeHint());
    const auto off = render(arranger, 0);
    for (int i = 0; i < 18; ++i)
        EXPECT_NE(render(arranger, 1 << i), off) << i;

    MidiPanel pro(nullptr, image, MIDI_LCD_SC88PRO);
    pro.resize(pro.sizeHint());
    const auto amber = render(pro, 0x180);
    for (int leds : { 0, 0x80, 0x100 })
        EXPECT_NE(amber, render(pro, leds));
}

TEST(RolandPanel, ControlsFitFaceplate)
{
    QImage display;
    for (int type = MIDI_LCD_SC55MK2; type <= MIDI_LCD_XV3080; ++type) {
        if (!MIDI_LCD_HAS_PANEL(type) || type == MIDI_LCD_MC80EX)
            continue;
        SCOPED_TRACE(type);
        midi_lcd_set_type(type);
        MidiPanel panel(nullptr, display, type);
        panel.show();
        for (int scale : { 1, 2 }) {
            panel.resize(panel.sizeHint() / scale);
            for (auto *control : panel.findChildren<QWidget *>()) {
                SCOPED_TRACE(control->accessibleName().toStdString());
                const auto area = control->geometry();
                auto *parent = control->parentWidget();
                EXPECT_TRUE(parent->rect().contains(area));
                auto *hit = parent->childAt(area.center());
                EXPECT_TRUE(hit == control || control->isAncestorOf(hit));
            }
        }
    }
}

TEST(RolandPanel, FaceplateLandmarks)
{
    QImage display;
    for (int type : { MIDI_LCD_SC155, MIDI_LCD_SC155MK2, MIDI_LCD_SC88, MIDI_LCD_SC88PRO,
                      MIDI_LCD_SC8820, MIDI_LCD_SC8850, MIDI_LCD_JV1080, MIDI_LCD_XV3080 }) {
        SCOPED_TRACE(type);
        midi_lcd_set_type(type);
        MidiPanel panel(nullptr, display, type);
        panel.resize(panel.sizeHint());
        panel.show();
        QMap<QString, QRect> keys;
        for (auto *button : panel.findChildren<QAbstractButton *>())
            keys.insert(button->accessibleName(), button->geometry());
        if (MIDI_LCD_SC155_PANEL(type)) {
            for (auto *slider : panel.findChildren<QSlider *>()) {
                if (slider->accessibleName() == "All parts")
                    continue;
                auto button = panel.childAt(slider->geometry().center().x(), 365);
                ASSERT_NE(button, nullptr);
                EXPECT_EQ("Part " + button->accessibleName(), slider->accessibleName());
                EXPECT_LT(button->geometry().bottom(), slider->y());
            }
        } else if (MIDI_LCD_SC88_PANEL(type)) {
            EXPECT_TRUE(keys["SC-55 MAP"].contains(870, 150));
        } else if (type == MIDI_LCD_SC8820) {
            EXPECT_TRUE(keys["INST MAP"].contains(290, 110));
        } else if (type == MIDI_LCD_SC8850) {
            for (int i = 0; i < 4; ++i)
                EXPECT_TRUE(keys[QString("F%1").arg(i + 1)].contains(274 + 84 * i, 330));
        } else if (type == MIDI_LCD_JV1080) {
            EXPECT_TRUE(keys.contains("PARAMETER"));
            EXPECT_TRUE(keys.contains("CONTROL / MIDI / MIDI"));
            EXPECT_TRUE(keys.contains("WAVE / PART / -"));
            EXPECT_TRUE(keys.contains("TVF / PAN / -"));
            EXPECT_TRUE(keys.contains("TVA / LEVEL / PREVIEW"));
        } else {
            int delta;
            const char *const names[] = {"COM", "FX", "CTRL", "WAVE", "LFO", "PITCH", "TVF", "TVA"};
            for (int col = 0; col < 8; ++col) {
                auto *button = qobject_cast<QAbstractButton *>(panel.childAt(235 + col * 47, 224));
                ASSERT_NE(button, nullptr);
                EXPECT_EQ(button->accessibleName(), QString::fromLatin1(names[col]));
                button->click();
                EXPECT_EQ(midi_lcd_read_encoder(&delta), UINT64_C(1) << (47 - col));
                for (int i = 0; i < 12; ++i)
                    midi_lcd_read_encoder(&delta);
            }
        }
    }
}

TEST(RolandPanel, IncrementAndShiftRelease)
{
    QImage display;
    for (int type : { MIDI_LCD_JV1080, MIDI_LCD_JV2080, MIDI_LCD_XV3080, MIDI_LCD_SC880, MIDI_LCD_SC8850 }) {
        SCOPED_TRACE(type);
        midi_lcd_set_type(type);
        MidiPanel panel(nullptr, display, type);
        int delta;
        const int bit = type == MIDI_LCD_JV1080 ? 34 : type == MIDI_LCD_JV2080 ? 10 :
                        type == MIDI_LCD_XV3080 ? 29 : type == MIDI_LCD_SC880 ? 4 : 13;
        auto key = [&](QEvent::Type action, int code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            QKeyEvent event(action, code, modifiers);
            EXPECT_TRUE(panel.handleKey(&event));
            uint64_t mask = 0;
            for (int i = 0; i < 16; ++i)
                mask = midi_lcd_read_encoder(&delta);
            return mask;
        };
        EXPECT_EQ(key(QEvent::KeyPress, Qt::Key_Equal), UINT64_C(1) << bit);
        EXPECT_EQ(key(QEvent::KeyRelease, Qt::Key_Equal), 0u);
        if (type == MIDI_LCD_JV1080 || type == MIDI_LCD_JV2080 || type == MIDI_LCD_XV3080) {
            key(QEvent::KeyPress, Qt::Key_Shift);
            key(QEvent::KeyPress, Qt::Key_Plus, Qt::ShiftModifier);
            EXPECT_EQ(key(QEvent::KeyRelease, Qt::Key_Shift), UINT64_C(1) << bit);
            EXPECT_EQ(key(QEvent::KeyRelease, Qt::Key_Equal), 0u);
        }
        EXPECT_EQ(key(QEvent::KeyPress, Qt::Key_Plus, Qt::KeypadModifier), UINT64_C(1) << bit);
        EXPECT_EQ(key(QEvent::KeyRelease, Qt::Key_Plus, Qt::KeypadModifier), 0u);
    }
}

TEST(RolandPanel, FocusedButtonGetsSpace)
{
    QImage display;
    for (int type : { MIDI_LCD_SC880, MIDI_LCD_MV30 }) {
        midi_lcd_set_type(type);
        MidiPanel panel(nullptr, display, type);
        panel.show();
        auto *first = panel.findChild<QAbstractButton *>();
        ASSERT_NE(first, nullptr);
        first->setFocus();
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
        QApplication::sendEvent(first, &press);
        EXPECT_TRUE(first->isDown());
        int delta;
        EXPECT_EQ(midi_lcd_read_encoder(&delta), UINT64_C(1) << (type == MIDI_LCD_SC880 ? 16 : 15));
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
        QApplication::sendEvent(first, &release);
        EXPECT_FALSE(first->isDown());
    }
}

TEST(RolandPanel, RestartResetsTrackFaders)
{
    QImage display;
    midi_lcd_set_type(MIDI_LCD_MV30);
    MidiPanel panel(nullptr, display, MIDI_LCD_MV30);
    auto *slider = panel.findChild<QSlider *>();
    ASSERT_NE(slider, nullptr);
    slider->setValue(123);
    midi_lcd_set_type(MIDI_LCD_NONE);
    midi_lcd_set_type(MIDI_LCD_MV30);
    midi_lcd_t state;
    midi_lcd_get(&state);
    panel.setState(state);
    EXPECT_EQ(slider->value(), 1023);
}

TEST(RolandPanel, VolumeOnlyAndCompactDisplays)
{
    for (int type : { MIDI_LCD_SC55ST, MIDI_LCD_CM32L, MIDI_LCD_CM32LN, MIDI_LCD_CM32P, MIDI_LCD_CM64 }) {
        midi_lcd_set_type(type);
        midi_lcd_t state{};
        midi_lcd_set_graphic(1, state.dots, sizeof(state.dots), nullptr, 0);
        MidiLcdWindow window;
        window.show();
        EXPECT_TRUE(window.findChildren<QAbstractButton *>().isEmpty());
        const auto off = window.grab().toImage();
        midi_lcd_set_graphic(1, state.dots, sizeof(state.dots), nullptr, 1);
        MidiLcdWindow active;
        active.show();
        EXPECT_NE(off, active.grab().toImage()) << type;
        auto *dial = window.findChild<QDial *>();
        ASSERT_NE(dial, nullptr);
        dial->setValue(28);
        int volume;
        EXPECT_EQ(midi_lcd_read_controls(&volume, nullptr), 0u);
        EXPECT_EQ(volume, 28);
        dial->setValue(100);
    }
    const int saved = ini_section_get_int(ini_find_section(nullptr, "MIDI LCD"), "lcd_only", 0);
    ini_section_set_int(ini_find_or_create_section(nullptr, "MIDI LCD"), "lcd_only", 1);
    for (int type : { MIDI_LCD_JV2080, MIDI_LCD_SC880, MIDI_LCD_CM64, MIDI_LCD_SC55ST,
                      MIDI_LCD_SC8850, MIDI_LCD_JV1080, MIDI_LCD_CM32P, MIDI_LCD_PROE,
                      MIDI_LCD_XV3080, MIDI_LCD_MV30 }) {
        midi_lcd_set_type(type);
        midi_lcd_t state{};
        SCOPED_TRACE(type);
        auto grab = [&] {
            midi_lcd_set_graphic(1, state.dots, sizeof(state.dots), state.segments, 0);
            MidiLcdWindow view;
            view.show();
            return view.grab().toImage();
        };
        if (type != MIDI_LCD_SC55ST) {
            const auto blank = grab();
            state.dots[0] = 1;
            const auto lit = grab();
            EXPECT_NE(blank, lit);
            if (type == MIDI_LCD_SC880) {
                state.segments[24] = 127;
                EXPECT_NE(lit, grab());
            }
        }
        midi_lcd_set_graphic(1, state.dots, sizeof(state.dots), state.segments, 0);
        MidiLcdWindow window;
        window.show();
        EXPECT_FALSE(window.grab().isNull());
        EXPECT_EQ(window.findChildren<QDial *>().size(), type == MIDI_LCD_SC55ST ? 1 : 0);
    }
    ini_section_set_int(ini_find_section(nullptr, "MIDI LCD"), "lcd_only", saved);
}

TEST(Sc88Panel, FirmwareSwitchesAndRelease)
{
    QImage display;
    for (int type : { MIDI_LCD_SC88, MIDI_LCD_SC88PRO, MIDI_LCD_SC8820, MIDI_LCD_SC8850 }) {
        SCOPED_TRACE(type);
        midi_lcd_set_type(type);
        MidiPanel panel(nullptr, display, type);
        const auto buttons = panel.findChildren<QAbstractButton *>();
        const bool graphic = type == MIDI_LCD_SC8850;
        ASSERT_EQ(buttons.size(), graphic ? 21 : type == MIDI_LCD_SC8820 ? 2 : 29);
        int value;
        auto read = [&] { return graphic ? midi_lcd_read_encoder(&value) : midi_lcd_read_controls(&value, nullptr); };
        uint32_t seen = 0;
        for (auto *button : buttons) {
            EXPECT_FALSE(button->accessibleName().isEmpty());
            button->click();
            const uint32_t bit = read();
            ASSERT_NE(bit, 0u);
            EXPECT_EQ(bit & (bit - 1), 0u);
            EXPECT_EQ(seen & bit, 0u);
            seen |= bit;
            for (int i = 0; i < 12; ++i)
                read();
            EXPECT_EQ(read(), 0u);
        }
        EXPECT_EQ(seen, graphic ? 0x1fffffu : type == MIDI_LCD_SC8820 ? 3u : 0xff7f7ffeu);
        QKeyEvent down(QEvent::KeyPress, graphic ? Qt::Key_Right : type == MIDI_LCD_SC8820 ? Qt::Key_I : Qt::Key_T,
                       Qt::NoModifier);
        ASSERT_TRUE(panel.handleKey(&down));
        EXPECT_EQ(read(), graphic ? 4u : type == MIDI_LCD_SC8820 ? 1u : (1u << 14));
        panel.releaseButtons();
        for (int i = 0; i < 12; ++i)
            read();
        EXPECT_EQ(read(), 0u);
    }
}

TEST(Sc88Panel, PushSwitchesLeaveDialRimsAccessible)
{
    QImage display;
    for (int type : { MIDI_LCD_SC88, MIDI_LCD_SC88PRO, MIDI_LCD_SC8820, MIDI_LCD_SC8850, MIDI_LCD_SC880, MIDI_LCD_JV880_PANEL, MIDI_LCD_JV1080 }) {
        midi_lcd_set_type(type);
        MidiPanel panel(nullptr, display, type);
        panel.show();
        for (int scale : { 1, 2 }) {
            panel.resize(panel.sizeHint() / scale);
            for (auto *dial : panel.findChildren<QDial *>()) {
                if ((type == MIDI_LCD_JV880_PANEL || type == MIDI_LCD_JV1080) && dial->wrapping())
                    continue;
                auto *center = panel.childAt(dial->geometry().center());
                ASSERT_NE(qobject_cast<QAbstractButton *>(center), nullptr);
                EXPECT_EQ(center->accessibleName(), dial->wrapping() ? "PUSH" : "PREVIEW");
                EXPECT_EQ(panel.childAt(dial->x() + dial->width() / 6, dial->geometry().center().y()), dial);
            }
        }
    }
}

TEST(Sc88Panel, GraphicDisplayAndIndependentDials)
{
    midi_lcd_set_type(MIDI_LCD_SC8850);
    midi_lcd_t state;
    midi_lcd_get(&state);
    const auto serial = state.serial;
    state.dots[1279] = 0x80;
    for (int i = 0; i < 2; ++i)
        midi_lcd_set_graphic(1, state.dots, 1280, nullptr, 4);
    midi_lcd_get(&state);
    EXPECT_EQ(state.serial, serial + 1);
    EXPECT_EQ(state.led, 4);
    EXPECT_EQ(state.dots[1279], 0x80);

    MidiLcdWindow lcd;
    EXPECT_EQ(lcd.windowTitle(), "Roland SC-8850");
    const auto dials = lcd.findChildren<QDial *>();
    ASSERT_EQ(dials.size(), 2);
    for (auto *dial : dials)
        dial->setValue(dial->wrapping() ? 99 : 35);
    int delta;
    EXPECT_EQ(midi_lcd_read_encoder(&delta), 0u);
    EXPECT_EQ(delta, -1);
    EXPECT_EQ(midi_lcd_encoder_volume(), 35);
    auto *volume = dials[0]->wrapping() ? dials[1] : dials[0];
    volume->setFocus();
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(volume, &down);
    EXPECT_EQ(midi_lcd_encoder_volume(), 34);
    EXPECT_EQ(midi_lcd_read_encoder(&delta), 0u);
    EXPECT_EQ(delta, 0);
    midi_lcd_set_encoder_volume(100);
    midi_lcd_set_type(MIDI_LCD_SC8820);
    midi_lcd_get(&state);
    EXPECT_EQ(state.dots[1279], 0);
    EXPECT_EQ(state.led, 0);
    EXPECT_EQ(midi_lcd_read_controls(&delta, nullptr), 0u);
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
        if (midi_lcd_read_encoder(&delta)) {
            EXPECT_EQ(forward, 160);
            reverse += delta;
        } else {
            forward += delta;
        }
    }
    EXPECT_EQ(forward, 160);
    EXPECT_EQ(reverse, -160);
    EXPECT_EQ(midi_lcd_read_encoder(&delta), 0u);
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
    const auto dials = lcd.findChildren<QDial *>();
    ASSERT_EQ(dials.size(), 2);
    auto *volume = dials.front()->wrapping() ? dials.back() : dials.front();
    volume->setValue(32);
    EXPECT_EQ(midi_lcd_encoder_volume(), 32);
    volume->setValue(100);
    int delta;
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(buttons.front(), &down);
    EXPECT_EQ(midi_lcd_read_encoder(&delta), 0u);
    EXPECT_EQ(delta, -1);
    QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
    QApplication::sendEvent(buttons.front(), &up);
    QAbstractButton *utilityButton = nullptr;
    for (auto *button : buttons)
        if (button->accessibleName() == "UTILITY")
            utilityButton = button;
    ASSERT_NE(utilityButton, nullptr);
    utilityButton->click();
    int turns = 0;
    bool utility = false;
    for (int i = 0; i < 30; ++i) {
        uint32_t mask = midi_lcd_read_encoder(&delta);
        turns += delta;
        if (mask) {
            EXPECT_EQ(mask, 1u << 8);
            EXPECT_EQ(turns, 1);
            utility = true;
        }
    }
    EXPECT_TRUE(utility);
    EXPECT_EQ(midi_lcd_read_encoder(&delta), 0u);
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
