// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_midipanel.hpp"

#include <QAbstractButton>
#include <QDial>
#include <QKeyEvent>
#include <QPainter>
#include <QSignalBlocker>

#include <86box/midi_lcd.h>

namespace {
// Switch matrices, with the same keyboard bindings as 88emuPlayer.
struct Switch {
    const char *label;
    int bit;
    int key;
    QRect rect;
    int arrow;
};

const Switch sc55Switches[] = {
    { "POWER",       0, Qt::Key_Q, {  38,  89, 58, 38 },  0 },
    { "ALL",         6, Qt::Key_W, { 753,  56, 50, 50 },  0 },
    { "MUTE",        5, Qt::Key_E, { 753, 151, 50, 50 },  0 },
    { "PART",       22, Qt::Key_R, { 843,  27, 82, 31 }, -1 },
    { "PART",       14, Qt::Key_T, { 929,  27, 82, 31 },  1 },
    { "INSTRUMENT",  3, Qt::Key_Y, {1040,  27, 82, 31 }, -1 },
    { "INSTRUMENT",  4, Qt::Key_U, {1126,  27, 82, 31 },  1 },
    { "LEVEL",      20, Qt::Key_P, { 843,  84, 82, 31 }, -1 },
    { "LEVEL",      21, Qt::Key_BracketLeft, { 929, 84, 82, 31 }, 1 },
    { "PAN",        12, Qt::Key_D, {1040,  84, 82, 31 }, -1 },
    { "PAN",        13, Qt::Key_F, {1126,  84, 82, 31 },  1 },
    { "REVERB",     18, Qt::Key_G, { 843, 141, 82, 31 }, -1 },
    { "REVERB",     19, Qt::Key_H, { 929, 141, 82, 31 },  1 },
    { "CHORUS",     10, Qt::Key_J, {1040, 141, 82, 31 }, -1 },
    { "CHORUS",     11, Qt::Key_K, {1126, 141, 82, 31 },  1 },
    { "KEY SHIFT",  16, Qt::Key_I, { 843, 198, 82, 31 }, -1 },
    { "KEY SHIFT",  17, Qt::Key_O, { 929, 198, 82, 31 },  1 },
    { "MIDI CH",     8, Qt::Key_A, {1040, 198, 82, 31 }, -1 },
    { "MIDI CH",     9, Qt::Key_S, {1126, 198, 82, 31 },  1 },
};

const Switch mt32Switches[] = {
    { "1",             MT32_PART1,  Qt::Key_1, { 532,  59, 47, 44 }, 0 },
    { "2",             MT32_PART2,  Qt::Key_2, { 600,  59, 47, 44 }, 0 },
    { "3",             MT32_PART3,  Qt::Key_3, { 668,  59, 47, 44 }, 0 },
    { "4",             MT32_PART4,  Qt::Key_4, { 532, 134, 47, 44 }, 0 },
    { "5",             MT32_PART5,  Qt::Key_5, { 600, 134, 47, 44 }, 0 },
    { "RHYTHM",        MT32_RHYTHM, Qt::Key_R, { 668, 134, 47, 44 }, 0 },
    { "SOUND GROUP",   MT32_GROUP,  Qt::Key_G, { 762,  59, 115, 44 }, 0 },
    { "SOUND",         MT32_SOUND,  Qt::Key_S, { 762, 134, 115, 44 }, 0 },
    { "VOLUME",        MT32_VOLUME, Qt::Key_V, { 900,  59, 115, 44 }, 0 },
    { "MASTER VOLUME", MT32_MASTER, Qt::Key_M, { 900, 134, 115, 44 }, 0 },
};

} // namespace

class MidiPanel::PanelButton final : public QAbstractButton {
public:
    PanelButton(const Switch &sw, MidiPanel *parent)
        : QAbstractButton(parent), sw(sw), mt32(parent->type == MIDI_LCD_MT32_PANEL)
    {
        QString name = QString::fromLatin1(sw.label);
        if (mt32 && name.size() == 1)
            name = tr("Part %1").arg(name);
        if (sw.arrow)
            name += sw.arrow < 0 ? " −" : " +";
        setAccessibleName(name);
        setToolTip(name + " (" + QKeySequence(sw.key).toString() + ")");
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
    }

    bool lit = false;

    const Switch &sw;

private:
    const bool mt32;

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(width() / double(sw.rect.width()), height() / double(sw.rect.height()));
        QRectF face = QRectF(0, 0, sw.rect.width(), sw.rect.height()).adjusted(2, 2, -2, -3);
        const bool round = sw.bit == 5 || sw.bit == 6;
        const int radius = round ? 24 : 6;
        p.setPen(QPen(hasFocus() ? QColor("#ffbf70") : QColor("#11151c"), 2));
        p.setBrush(QColor("#101218"));
        p.drawRoundedRect(face.translated(0, 2), radius, radius);
        if (isDown())
            face.translate(0, 2);
        QLinearGradient cap(face.topLeft(), face.bottomLeft());
        cap.setColorAt(0, isDown() ? QColor("#151921") : QColor(underMouse() ? "#878e98" : "#646c79"));
        cap.setColorAt(0.22, QColor("#3f4753"));
        cap.setColorAt(1, QColor("#222631"));
        p.setBrush(cap);
        p.drawRoundedRect(face, radius, radius);
        if (mt32)
            return;
        p.translate(face.center());
        p.setPen(Qt::NoPen);
        if (sw.arrow) {
            p.setBrush(QColor("#eef2fa"));
            p.scale(sw.arrow, 1);
            const QPoint triangle[] = { {-6, -6}, {6, 0}, {-6, 6} };
            p.drawPolygon(triangle, 3);
        } else {
            p.setBrush(lit ? QColor("#ff5636") : QColor("#271717"));
            p.drawRoundedRect(QRectF(-10, -3, 20, 6), 2, 2);
        }
    }
};

namespace {
class VolumeDial final : public QDial {
public:
    using QDial::QDial;

private:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(width() / 86.0, height() / 86.0);
        p.translate(43, 43);
        QRadialGradient knob(-10, -15, 50);
        knob.setColorAt(0, QColor("#535965"));
        knob.setColorAt(0.72, QColor("#323844"));
        knob.setColorAt(1, QColor("#101219"));
        p.setPen(QPen(hasFocus() ? QColor("#ffbf70") : QColor("#10131a"), 3));
        p.setBrush(knob);
        p.drawEllipse(QPoint(0, 0), 36, 36);
        p.rotate(-150 + value() * 3);
        p.setPen(QPen(Qt::white, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(0, -30, 0, -19);
    }
};
} // namespace

MidiPanel::MidiPanel(QWidget *parent, const QImage &lcd, int type)
    : QWidget(parent), type(type), display(lcd), volume(new VolumeDial(this))
{
    volume->setRange(0, 100);
    volume->setValue(100);
    volume->setAccessibleName(type == MIDI_LCD_MT32_PANEL ? tr("Select / Volume") : tr("Volume"));
    volume->setToolTip(volume->accessibleName());
    connect(volume, &QDial::valueChanged, this, &MidiPanel::sendControls);
    auto addButton = [this](const Switch &sw) {
        auto *button = new PanelButton(sw, this);
        if (this->type == MIDI_LCD_MT32_PANEL)
            button->installEventFilter(this);
        buttons.append(button);
        connect(button, &QAbstractButton::pressed, this, &MidiPanel::sendControls);
        connect(button, &QAbstractButton::released, this, &MidiPanel::sendControls);
    };
    if (type == MIDI_LCD_MT32_PANEL) {
        volume->installEventFilter(this);
        for (const auto &sw : mt32Switches)
            addButton(sw);
    } else {
        for (const auto &sw : sc55Switches)
            addButton(sw);
    }
}

void
MidiPanel::resizeEvent(QResizeEvent *)
{
    const auto scale = QTransform::fromScale(width() / 1240.0, height() / 240.0);
    volume->setGeometry(scale.mapRect(type == MIDI_LCD_MT32_PANEL ? QRect(1054, 62, 124, 124) : QRect(119, 68, 86, 86)));
    for (auto *button : buttons)
        button->setGeometry(scale.mapRect(button->sw.rect));
}

void
MidiPanel::setState(const midi_lcd_t &lcd)
{
    const QSignalBlocker block(volume);
    volume->setValue(lcd.knob);
    if (type == MIDI_LCD_MT32_PANEL) {
        midiLed = lcd.led;
        update();
        return;
    }
    const bool lights[] = { bool(lcd.on), bool(lcd.led & 1), bool(lcd.led & 2) };
    for (int i = 0; i < 3; ++i) {
        auto *button = buttons[i];
        button->lit = lights[i];
        button->update();
    }
    update();
}

void
MidiPanel::sendControls()
{
    uint32_t mask = 0;
    for (auto *button : buttons)
        if (button->isDown())
            mask |= 1u << button->sw.bit;
    midi_lcd_set_controls(type, mask, volume->value());
}

bool
MidiPanel::eventFilter(QObject *watched, QEvent *event)
{
    /* Focused buttons and the dial otherwise consume the arrow keys. */
    if ((event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) &&
        handleKey(static_cast<QKeyEvent *>(event)))
        return true;
    return QWidget::eventFilter(watched, event);
}

bool
MidiPanel::handleKey(QKeyEvent *event)
{
    const bool down = event->type() == QEvent::KeyPress;
    if (down && (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
        return false;
    if (type == MIDI_LCD_MT32_PANEL && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
        if (down)
            volume->setValue(volume->value() + (event->key() == Qt::Key_Up ? 3 : -3));
        return true;
    }
    for (auto *button : buttons) {
        if (event->key() != button->sw.key)
            continue;
        if (!event->isAutoRepeat()) {
            button->setDown(down);
            sendControls();
        }
        return true;
    }
    return false;
}

void
MidiPanel::releaseButtons()
{
    for (auto *button : buttons)
        button->setDown(false);
    sendControls();
}

void
MidiPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.scale(width() / 1240.0, height() / 240.0);

    auto label = [&p](QRect area, const QString &text, int size, bool italic = false, QColor color = QColor("#e6e8f1")) {
        QFont font("Sans Serif");
        font.setPixelSize(size);
        font.setBold(true);
        font.setItalic(italic);
        p.setFont(font);
        p.setPen(color);
        p.drawText(area, Qt::AlignCenter, text);
    };
    if (type == MIDI_LCD_MT32_PANEL) {
        QLinearGradient face(0, 0, 0, 240);
        face.setColorAt(0, QColor("#515154"));
        face.setColorAt(0.06, QColor("#343437"));
        face.setColorAt(0.95, QColor("#222327"));
        face.setColorAt(1, QColor("#101114"));
        p.fillRect(QRect(0, 0, 1240, 240), face);
        p.setBrush(QColor("#18191d"));
        p.setPen(QPen(QColor("#101115"), 3));
        p.drawRoundedRect(QRect(35, 19, 452, 199), 10, 10);
        label({ 55, 40, 125, 45 }, "Roland", 32);
        label({ 182, 46, 135, 17 }, "MULTI TIMBRE", 15);
        label({ 182, 64, 135, 17 }, "SOUND MODULE", 15);
        label({ 330, 40, 142, 45 }, "MT-32", 35, true);
        p.fillRect(55, 107, 320, 62, QColor("#07080b"));
        p.drawImage(QRect(62, 115, 306, 46), display);
        label({ 380, 107, 100, 20 }, "MIDI", 14);
        label({ 380, 124, 100, 20 }, "MESSAGE", 14);
        p.setPen(QPen(QColor("#101115"), 2));
        p.setBrush(midiLed ? QColor("#ff5037") : QColor("#492021"));
        p.drawRoundedRect(QRect(418, 153, 24, 9), 3, 3);
        label({ 532, 30, 183, 24 }, "PART", 16);
        for (const auto &sw : mt32Switches) {
            const bool part = sw.bit <= MT32_PART3 || (sw.bit >= MT32_PART4 && sw.bit <= MT32_RHYTHM);
            const auto color = sw.bit == MT32_GROUP || sw.bit == MT32_SOUND ? QColor("#8dc9ff") : QColor("#ebebec");
            label({sw.rect.center().x() - sw.rect.width() / 2 - 10,
                   part ? sw.rect.bottom() : sw.rect.y() - 23, sw.rect.width() + 20, 22},
                  QString::fromLatin1(sw.label), part && sw.bit != MT32_RHYTHM ? 17 : 14, false, color);
        }
        label({ 1028, 30, 176, 24 }, "SELECT / VOLUME", 16);
        p.translate(1116, 124);
        p.rotate(-150);
        p.setPen(QPen(QColor("#d6d9e1"), 2));
        for (int i = 0; i <= 30; i++) {
            p.drawLine(0, -67, 0, i % 5 ? -70 : -74);
            p.rotate(10);
        }
        return;
    }

    QLinearGradient body(0, 0, 0, 240);
    body.setColorAt(0, QColor("#717c8c"));
    body.setColorAt(0.035, QColor("#414b60"));
    body.setColorAt(0.96, QColor("#273044"));
    body.setColorAt(1, QColor("#111722"));
    p.fillRect(0, 0, 1240, 240, body);
    p.fillRect(731, 5, 94, 228, QColor("#272c36"));
    p.fillRect(225, 27, 492, 186, QColor("#697080"));
    p.fillRect(225, 27, 492, 183, QColor("#11141b"));
    p.drawImage(QRect(233, 33, 476, 172), display);

    label({ 14, 9, 202, 40 }, "Roland", 34);
    label({ 14, 160, 202, 33 }, "SOUND Canvas", 23, true);
    label({ 14, 193, 202, 34 }, "SC-55mkII", 24);
    label({ 110, 47, 104, 22 }, "VOLUME", 15);
    label({ 233, 4, 62, 23 }, "PART", 15);
    label({ 301, 4, 132, 23 }, "INSTRUMENT", 15);
    label({ 421, 212, 288, 23 }, "PART", 15);
    for (const auto &sw : sc55Switches) {
        if (sw.arrow > 0)
            continue;
        const int w = sw.arrow ? 168 : 90;
        label({sw.arrow ? sw.rect.x() : sw.rect.center().x() - w / 2, sw.rect.y() - 22, w, 22},
              QString::fromLatin1(sw.label), 15);
    }
}
