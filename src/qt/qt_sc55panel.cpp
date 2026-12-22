// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_sc55panel.hpp"

#include <QAbstractButton>
#include <QDial>
#include <QKeyEvent>
#include <QPainter>

#include <86box/midi_lcd.h>

namespace {
// SC-55 switch matrix, with the same keyboard bindings as 88emuPlayer.
struct Switch {
    const char *label;
    int bit;
    int key;
    QRect rect;
    int arrow;
};

const Switch switches[] = {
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

class PanelButton final : public QAbstractButton {
public:
    PanelButton(const Switch &sw, QWidget *parent) : QAbstractButton(parent), sw(sw)
    {
        QString name = QString::fromLatin1(sw.label);
        if (sw.arrow)
            name += sw.arrow < 0 ? " −" : " +";
        setAccessibleName(name);
        setToolTip(name + " (" + QKeySequence(sw.key).toString() + ")");
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
    }

    bool lit = false;

private:
    const Switch &sw;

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

Sc55Panel::Sc55Panel(QWidget *parent, const QImage &lcd)
    : QWidget(parent), display(lcd), volume(new VolumeDial(this))
{
    volume->setRange(0, 100);
    volume->setValue(100);
    volume->setAccessibleName(tr("Volume"));
    volume->setToolTip(tr("Volume"));
    connect(volume, &QDial::valueChanged, this, &Sc55Panel::sendControls);
    for (const auto &sw : switches) {
        auto *button = new PanelButton(sw, this);
        buttons.append(button);
        connect(button, &QAbstractButton::pressed, this, &Sc55Panel::sendControls);
        connect(button, &QAbstractButton::released, this, &Sc55Panel::sendControls);
    }
}

void
Sc55Panel::resizeEvent(QResizeEvent *)
{
    const auto scale = QTransform::fromScale(width() / 1240.0, height() / 240.0);
    volume->setGeometry(scale.mapRect(QRect(119, 68, 86, 86)));
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setGeometry(scale.mapRect(switches[i].rect));
}

void
Sc55Panel::setLeds(bool power, int leds)
{
    const bool lights[] = { power, bool(leds & 1), bool(leds & 2) };
    for (int i = 0; i < 3; ++i) {
        auto *button = static_cast<PanelButton *>(buttons[i]);
        button->lit = lights[i];
        button->update();
    }
    update();
}

void
Sc55Panel::sendControls()
{
    uint32_t mask = 0;
    for (int i = 0; i < buttons.size(); ++i)
        if (buttons[i]->isDown())
            mask |= 1u << switches[i].bit;
    midi_lcd_set_controls(mask, volume->value());
}

bool
Sc55Panel::handleKey(QKeyEvent *event)
{
    const bool down = event->type() == QEvent::KeyPress;
    if (down && (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
        return false;
    for (int i = 0; i < buttons.size(); ++i) {
        if (event->key() != switches[i].key)
            continue;
        if (!event->isAutoRepeat()) {
            buttons[i]->setDown(down);
            sendControls();
        }
        return true;
    }
    return false;
}

void
Sc55Panel::releaseButtons()
{
    for (auto *button : buttons)
        button->setDown(false);
    sendControls();
}

void
Sc55Panel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.scale(width() / 1240.0, height() / 240.0);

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

    auto label = [&p](QRect area, const QString &text, int size, bool italic = false) {
        QFont font("Sans Serif");
        font.setPixelSize(size);
        font.setBold(true);
        font.setItalic(italic);
        p.setFont(font);
        p.setPen(QColor("#e6e8f1"));
        p.drawText(area, Qt::AlignCenter, text);
    };
    label({ 14, 9, 202, 40 }, "Roland", 34);
    label({ 14, 160, 202, 33 }, "SOUND Canvas", 23, true);
    label({ 14, 193, 202, 34 }, "SC-55mkII", 24);
    label({ 110, 47, 104, 22 }, "VOLUME", 15);
    label({ 233, 4, 62, 23 }, "PART", 15);
    label({ 301, 4, 132, 23 }, "INSTRUMENT", 15);
    label({ 421, 212, 288, 23 }, "PART", 15);
    for (const auto &sw : switches) {
        if (sw.arrow > 0)
            continue;
        const int w = sw.arrow ? 168 : 90;
        label({sw.arrow ? sw.rect.x() : sw.rect.center().x() - w / 2, sw.rect.y() - 22, w, 22},
              QString::fromLatin1(sw.label), 15);
    }
}
