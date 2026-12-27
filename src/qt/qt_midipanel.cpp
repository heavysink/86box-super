// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_midipanel.hpp"

#include <QAbstractButton>
#include <QContextMenuEvent>
#include <QDial>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QSlider>

#include <86box/midi_lcd.h>

namespace {
// Switch matrices, with the same keyboard bindings as 88emuPlayer.
struct Switch {
    const char *label;
    int bit;
    int key;
    QRect rect;
    int arrow;
    int led = -1; // Matrix lamp bit, -1 for none, -2 for LCD power.
};

// The bit numbers match the P7/P8 switch rows on the MU90 and MU100.
const Switch muSwitches[] = {
    { "PLAY",      7, Qt::Key_P,           {},  0, 0 },
    { "EDIT",      6, Qt::Key_E,           {},  0, 1 },
    { "UTIL",      2, Qt::Key_U,           {},  0, 2 },
    { "EFFECT",    1, Qt::Key_F,           {},  0, 3 },
    { "MODE",      8, Qt::Key_M,           {},  0, 4 },
    { "EQ",        9, Qt::Key_Q,           {},  0, 5 },
    { "MUTE/SOLO", 5, Qt::Key_S,           {},  0 },
    { "ENTER",     0, Qt::Key_Return,      {},  0 },
    { "EXIT",     10, Qt::Key_Backspace,   {},  0 },
    { "PART",      4, Qt::Key_BracketLeft, {}, -1 },
    { "PART",      3, Qt::Key_BracketRight,{},  1 },
    { "SELECT",   12, Qt::Key_Left,        {}, -1 },
    { "SELECT",   11, Qt::Key_Right,       {},  1 },
    { "VALUE",    14, Qt::Key_Minus,       {}, -1 },
    { "VALUE",    13, Qt::Key_Equal,       {},  1 },
};

const Switch sc55Switches[] = {
    { "POWER",       0, Qt::Key_Q, {  38,  89, 58, 38 },  0, -2 },
    { "ALL",         6, Qt::Key_W, { 753,  56, 50, 50 },  0, 0 },
    { "MUTE",        5, Qt::Key_E, { 753, 151, 50, 50 },  0, 1 },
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

const Switch sc88Switches[] = {
    { "PREVIEW",       7, Qt::Key_L, {    0,   0,  44, 44 }, 0 },
    { "USER INST",    24, Qt::Key_3, {  607, 323,  66, 29 }, 0 },
    { "SELECT",       25, Qt::Key_4, {  673, 323,  66, 29 }, 0 },
    { "RATE",         26, Qt::Key_Z, {  782, 323,  63, 29 }, -1 },
    { "RATE",         27, Qt::Key_X, {  845, 323,  63, 29 },  1 },
    { "DEPTH",        28, Qt::Key_C, {  930, 323,  63, 29 }, -1 },
    { "DEPTH",        29, Qt::Key_V, {  993, 323,  63, 29 },  1 },
    { "DELAY",        30, Qt::Key_B, { 1078, 323,  63, 29 }, -1 },
    { "DELAY",        31, Qt::Key_N, { 1141, 323,  63, 29 },  1 },
};

const Switch sc8820Switches[] = {
    { "INST MAP", 0, Qt::Key_I, {  269,  90, 42, 42 }, 0 },
    { "PREVIEW",  1, Qt::Key_P, {    0,   0, 44, 44 }, 0 },
};

const Switch sc8850Switches[] = {
    { "EDIT",       0, Qt::Key_E,         {  737,  78, 36, 36 },  0, 0 },
    { "PART",       1, Qt::Key_Left,      {  834,  78, 36, 36 }, -1 },
    { "PART",       2, Qt::Key_Right,     {  931,  78, 36, 36 },  1 },
    { "DRUM",       3, Qt::Key_D,         {  737, 130, 36, 36 },  0, 1 },
    { "VARIATION",  4, Qt::Key_V,         {  834, 130, 36, 36 },  0 },
    { "INST",       5, Qt::Key_N,         {  931, 130, 36, 36 },  0 },
    { "EFFECTS",    6, Qt::Key_X,         {  737, 182, 36, 36 },  0, 2 },
    { "EXIT",       7, Qt::Key_Backspace, {  834, 182, 36, 36 },  0 },
    { "ENTER",      8, Qt::Key_Return,    {  931, 182, 36, 36 },  0 },
    { "SHIFT",      9, Qt::Key_Shift,     {  735, 258, 40, 40 },  0, 3 },
    { "SOLO",      10, Qt::Key_S,         {  832, 258, 40, 40 },  0, 4 },
    { "MUTE",      11, Qt::Key_M,         {  929, 258, 40, 40 },  0, 5 },
    { "DEC",       12, Qt::Key_Minus,     { 1028, 258, 40, 40 }, -1 },
    { "INC",       13, Qt::Key_Equal,     { 1125, 258, 40, 40 },  1 },
    { "F1",        14, Qt::Key_F1,        {  256, 312, 36, 36 },  0 },
    { "F2",        15, Qt::Key_F2,        {  340, 312, 36, 36 },  0 },
    { "F3",        16, Qt::Key_F3,        {  424, 312, 36, 36 },  0 },
    { "F4",        17, Qt::Key_F4,        {  508, 312, 36, 36 },  0 },
    { "INST MAP",  18, Qt::Key_I,         {  592, 312, 36, 36 },  0 },
    { "PUSH",      19, Qt::Key_Space,     {    0,   0, 84, 84 },  0 },
    { "PREVIEW",   20, Qt::Key_P,         {    0,   0, 44, 44 },  0 },
};

const Switch sc155Switches[] = {
    { "USER",       1, Qt::Key_Z, { 1080, 284, 112, 32 }, 0 },
    { "INST CALL",  7, Qt::Key_X, { 1080, 350, 112, 32 }, 0 },
    { "PART SEL",   2, Qt::Key_C, {  906, 350, 102, 32 }, 0 },
    { "LEVEL",     23, Qt::Key_V, { 1080, 639, 112, 32 }, 0 },
    { "PAN",       15, Qt::Key_B, { 1080, 536, 112, 32 }, 0 },
    { "1 / 9",     24, Qt::Key_1, {   48, 350,  88, 32 }, 0 },
    { "2 / 10",    25, Qt::Key_2, {  148, 350,  88, 32 }, 0 },
    { "3 / 11",    26, Qt::Key_3, {  248, 350,  88, 32 }, 0 },
    { "4 / 12",    27, Qt::Key_4, {  348, 350,  88, 32 }, 0 },
    { "5 / 13",    28, Qt::Key_5, {  448, 350,  88, 32 }, 0 },
    { "6 / 14",    29, Qt::Key_6, {  548, 350,  88, 32 }, 0 },
    { "7 / 15",    30, Qt::Key_7, {  648, 350,  88, 32 }, 0 },
    { "8 / 16",    31, Qt::Key_8, {  748, 350,  88, 32 }, 0 },
};

const Switch jv880Switches[] = {
    { "CURSOR",        0, Qt::Key_Left,   {  502, 121,  47, 26 }, -1 },
    { "CURSOR",        1, Qt::Key_Right,  {  549, 121,  47, 26 },  1 },
    { "TONE SELECT",   2, Qt::Key_T,      {  679,  86,  63, 23 }, 0 },
    { "MUTE",          3, Qt::Key_M,      {  743,  86,  63, 23 }, 0 },
    { "DATA",          4, Qt::Key_D,      {  807,  86,  63, 23 }, 0 },
    { "MONITOR",       5, Qt::Key_N,      {  871,  86,  63, 23 }, 0 },
    { "COMPARE",       6, Qt::Key_C,      {  679, 132,  63, 23 }, 0 },
    { "ENTER",         7, Qt::Key_Return, {  743, 132,  63, 23 }, 0 },
    { "UTILITY",       8, Qt::Key_U,      {  846,  40,  84, 23 }, 0 },
    { "PREVIEW",       9, Qt::Key_V,      {    0,   0,  40, 40 }, 0 },
    { "PATCH / PERF", 10, Qt::Key_P,      {  596,  40,  90, 23 }, 0 },
    { "EDIT",         11, Qt::Key_E,      {  687,  40,  74, 23 }, 0 },
    { "SYSTEM",       12, Qt::Key_S,      {  762,  40,  82, 23 }, 0 },
    { "RHYTHM",       13, Qt::Key_R,      {  596, 132,  80, 23 }, 0 },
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

constexpr int mu15Centers[] = { 906, 780, 677, 1010, 1137, 1242 };

// Both portables have the same right side, drawn at the height of the top panel.
QTransform
muSideTransform(QSize panel)
{
    const double scale = panel.height() / 588.0;
    QTransform side;
    side.translate(panel.width() - 176 * scale, 0);
    return side.scale(scale, scale);
}

} // namespace

class MidiPanel::PanelButton final : public QAbstractButton {
public:
    PanelButton(const Switch &sw, MidiPanel *parent)
        : QAbstractButton(parent), sw(sw), mt32(parent->type == MIDI_LCD_MT32_PANEL),
          pro(MIDI_LCD_SC88_PANEL(parent->type) || parent->type == MIDI_LCD_SC88VL),
          yamaha(MIDI_LCD_YAMAHA(parent->type))
    {
        setCaption(sw.label);
        if (parent->type == MIDI_LCD_MU5 && sw.bit >= 6 && sw.bit != 19 && sw.bit != 20) {
            setToolTip(tr("%1 plays a note. Hold Up and Down or enable OCT HOLD for the printed function.").arg(toolTip()));
            setAccessibleDescription(toolTip());
        }
        if (parent->type == MIDI_LCD_MU15 && sw.bit >= 6 && sw.bit != 18 && sw.bit != 19) {
            setToolTip(tr("%1 plays a note. Hold P or enable EDIT HOLD for the printed function.").arg(toolTip()));
            setAccessibleDescription(toolTip());
        }
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
    }

    void setCaption(const char *caption)
    {
        sw.label = caption;
        QString name = QString::fromLatin1(sw.label);
        if (mt32 && name.size() == 1)
            name = tr("Part %1").arg(name);
        if (sw.arrow)
            name += sw.arrow < 0 ? " −" : " +";
        if (name.count('\n') == 2) {
            const auto groups = name.split('\n');
            setAccessibleName(groups.join(" / "));
            setToolTip(tr("Patch / Rhythm: %1\nPerformance / GM: %2\nSystem: %3")
                           .arg(groups[0], groups[1], groups[2]));
            return;
        }
        setAccessibleName(name);
        setToolTip(sw.key ? name + " (" + QKeySequence(sw.key).toString() + ")" : name);
    }

    bool lit = false;
    bool held = false; // Not Qt's checked state: a screen reader would see check boxes, and its click would latch them.

    Switch sw;

private:
    const bool mt32, pro, yamaha;

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::RightButton) {
            QAbstractButton::mousePressEvent(event);
            return;
        }
        if (!isDown()) // Losing focus would release a pressed switch.
            clearFocus(); // Keep Space available for the panel shortcut.
        if (isCheckable())
            toggle();
        else {
            held = !held;
            update();
            emit toggled(held);
        }
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->setAccepted(event->reason() != QContextMenuEvent::Keyboard); // The menu key still opens the menu.
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        // Qt silently clears a press if the panel moved out from under the pointer.
        const bool outside = event->button() == Qt::LeftButton && isDown() && !hitButton(event->pos());
        QAbstractButton::mouseReleaseEvent(event);
        if (outside)
            emit released();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        paintFace(p);
        if (held || isChecked()) {
            p.resetTransform();
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor("#00e5ff"), 2));
            p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 3, 3);
        }
    }

    void paintFace(QPainter &p)
    {
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(width() / double(sw.rect.width()), height() / double(sw.rect.height()));
        QRectF face = QRectF(0, 0, sw.rect.width(), sw.rect.height()).adjusted(2, 2, -2, -3);
        if (qobject_cast<QDial *>(parentWidget())) {
            if (isDown() || hasFocus() || underMouse()) {
                p.setPen(QPen(hasFocus() ? QColor("#ffbf70") : QColor("#848992"), 2));
                p.setBrush(isDown() ? QColor(0, 0, 0, 90) : QColor(255, 255, 255, 20));
                p.drawEllipse(face);
            }
            return;
        }
        const int model = yamaha ? static_cast<MidiPanel *>(parentWidget())->type : 0;
        if (model == MIDI_LCD_FB01) {
            const QColor stripe = sw.bit < 2 ? QColor("#76d5aa") : sw.bit < 6 ? QColor("#75b9f3") : Qt::white;
            p.fillRect(face, QColor("#292935"));
            QFont font = p.font();
            font.setPixelSize(17);
            font.setBold(true);
            p.setFont(font);
            p.setPen(Qt::white);
            p.drawText(QRect(0, 3, 150, 48), Qt::AlignCenter, QString::fromLatin1(sw.label));
            p.fillRect(18, 53, 114, 3, stripe);
            face = QRectF(18, 64, 114, 29);
        }
        const bool mu15 = model == MIDI_LCD_MU15;
        const bool portable = mu15 || model == MIDI_LCD_MU5;
        if (portable && (sw.bit == 19 || sw.bit == (mu15 ? 18 : 20))) {
            const bool up = sw.bit == 19;
            const qreal base = up ? face.left() : face.right();
            const qreal tip = up ? face.right() : face.left();
            const QPointF triangle[] = { {base, face.top()}, {tip, face.center().y()}, {base, face.bottom()} };
            QLinearGradient cap(face.topLeft(), face.bottomLeft());
            cap.setColorAt(0, QColor("#51515a"));
            cap.setColorAt(.5, QColor("#2a2a32"));
            cap.setColorAt(1, QColor("#141418"));
            p.setBrush(cap);
            p.setPen(QPen(hasFocus() || underMouse() ? QColor("#ffbc66") : QColor("#08080b"),
                          3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            if (isDown())
                p.translate(0, 2);
            p.drawPolygon(triangle, 3);
            QFont font = p.font();
            font.setPixelSize(13);
            font.setBold(true);
            p.setFont(font);
            p.setPen(Qt::white);
            p.drawText(face.translated(up ? -15 : 15, 0), Qt::AlignCenter, up ? "OCT\nUP" : "OCT\nDWN");
            return;
        }
        if (yamaha && sw.rect.width() == sw.rect.height()) {
            const bool ivory = sw.led < 0 && model != MIDI_LCD_TG100;
            QRadialGradient cap(face.center() - QPointF(3, 5), face.width() * .7);
            cap.setColorAt(0, lit ? QColor("#fff983") : ivory ? QColor("#f4e6c3") : QColor("#888785"));
            cap.setColorAt(0.76, lit ? QColor("#e4cd28") : ivory ? QColor("#ceb98e") : QColor("#535251"));
            if (portable) {
                const QColor colors[] = { "#83aefa", "#83aefa", "#04c7cb", "#04c7cb", "#e477d2", "#ffac43" };
                const QColor mu15Colors[] = { "#008589", "#528ccc", "#528ccc", "#008589", "#ae7db6", "#ffad49" };
                const QColor color = mu15 ? mu15Colors[sw.bit] : colors[sw.bit];
                cap.setColorAt(0, color.lighter(120));
                cap.setColorAt(.76, color);
            }
            cap.setColorAt(1, QColor("#302f30"));
            p.setPen(QPen(hasFocus() || underMouse() ? QColor("#ffbc66") : QColor("#141417"), 2));
            p.setBrush(QColor("#111116"));
            p.drawEllipse(face.translated(0, 2));
            p.setBrush(cap);
            p.drawEllipse(face.translated(0, isDown() ? 3 : 0));
            return;
        }
        const bool round = sw.rect.width() == sw.rect.height();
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
        if (portable && sw.bit >= 6) {
            const QColor key = QColor(sw.bit >= 21 ? "#e5e5e1" : "#545965").darker(isDown() ? 140 : underMouse() ? 88 : 100);
            cap.setColorAt(0, key.lighter(130));
            cap.setColorAt(.22, key);
            cap.setColorAt(1, key.darker(120));
        }
        if (pro && round && sw.led >= 0) {
            cap.setColorAt(0.22, lit ? QColor("#ff9a68") : QColor("#777783"));
            cap.setColorAt(1, lit ? QColor("#ff5325") : QColor("#474753"));
            p.setBrush(cap);
            p.drawEllipse(face);
            return;
        }
        p.setBrush(cap);
        p.drawRoundedRect(face, radius, radius);
        if (model == MIDI_LCD_FB01)
            return;
        if (yamaha) {
            p.setPen(isChecked() ? QColor("#ffbf70") : Qt::white);
            QFont font = p.font();
            font.setPixelSize(15);
            font.setBold(true);
            p.setFont(font);
            QString caption = QString::fromLatin1(sw.label);
            if (portable && sw.bit >= (mu15 ? 6 : 21)) {
                static const char *const legends[] = {
                    "MSTR\nTUNE", "TRNS\nPOSE", "MUTE\nLOCK", "VELO\nCITY",
                    "LOCL\nCTRL", "DUMP\nOUT", "INIT\nALL", "VOL", "PAN", "MIDI\nCH", "NOTE\nSHFT",
                    "PART\nTUNE", "BEND\nRNGE", "+/-", "ENTER"
                };
                static const char *const mu15Legends[] = {
                    "NOTE\nSHFT", "SOLO", "MUTE", nullptr, nullptr, nullptr,
                    "INIT\nALL", "VOL", "PAN", "DUMP\nOUT", "LOCL\nCTRL", "VELO\nCITY",
                    nullptr, nullptr, "MSTR\nTUNE", "DRY\nLVL", "INS\nSYS", "TYPE",
                    "SEND\nLVL", "TYPE", "SEND\nLVL", "TYPE", "SEND\nLVL", "RATE",
                    "ATCK\nTIME", "DELY", "DPTH", "RELS\nTIME", "CUT\nOFF", "RESO"
                };
                caption = QString::fromLatin1(mu15 ? mu15Legends[sw.bit - 6] : legends[sw.bit - 21]);
                font.setPixelSize(mu15 ? 15 : 13);
                p.setFont(font);
                p.setPen(sw.bit >= 21 ? Qt::black : Qt::white);
            }
            p.drawText(face, Qt::AlignCenter, caption);
            return;
        }
        if (mt32 || (!sw.arrow && sw.led == -1))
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

void
PanelDial::paintEvent(QPaintEvent *)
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
    p.rotate(wrapping() ? 180 + value() * 360.0 / (wheel ? maximum() : maximum() + 1) : -150 + value() * 3);
    if (wheel) {
        QRadialGradient recess(0, -21, 14);
        recess.setColorAt(0, QColor("#1d202b"));
        recess.setColorAt(1, QColor("#474b59"));
        p.setPen(QPen(QColor("#171824"), 1));
        p.setBrush(recess);
        p.drawEllipse(QPoint(0, -23), 11, 11);
    } else {
        p.setPen(QPen(Qt::white, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(0, -30, 0, -19);
    }
}

QString
MidiPanel::modelName() const
{
    switch (type) {
        case MIDI_LCD_FB01: return QStringLiteral("FB-01");
        case MIDI_LCD_TG100: return QStringLiteral("TG100");
        case MIDI_LCD_MU90B: return QStringLiteral("MU90B");
        case MIDI_LCD_MU100B: return QStringLiteral("MU100B");
        case MIDI_LCD_MU15: return QStringLiteral("MU15");
        case MIDI_LCD_MU5: return QStringLiteral("MU5");
        case MIDI_LCD_MU10: return QStringLiteral("MU10");
        case MIDI_LCD_MU50: return QStringLiteral("MU50");
        case MIDI_LCD_MU90: return QStringLiteral("MU90");
        case MIDI_LCD_MU100: return QStringLiteral("MU100");
        case MIDI_LCD_MU100R: return QStringLiteral("MU100R");
        case MIDI_LCD_SC88VL: return QStringLiteral("SC-88VL");
        case MIDI_LCD_SK88PRO: return QStringLiteral("SK-88Pro");
        case MIDI_LCD_SC155: return QStringLiteral("SC-155");
        case MIDI_LCD_SC55ST: return QStringLiteral("SC-55ST");
        case MIDI_LCD_CM32L: return QStringLiteral("CM-32L");
        case MIDI_LCD_CM32LN: return QStringLiteral("CM-32LN");
        case MIDI_LCD_CM32P: return QStringLiteral("CM-32P");
        case MIDI_LCD_CM64: return QStringLiteral("CM-64");
        case MIDI_LCD_SC880: return QStringLiteral("SC-880");
        case MIDI_LCD_PROE: return QStringLiteral("PRO-E");
        case MIDI_LCD_MV30: return QStringLiteral("MV-30");
        case MIDI_LCD_JV1080: return QStringLiteral("JV-1080");
        case MIDI_LCD_JV2080: return QStringLiteral("JV-2080");
        case MIDI_LCD_XV3080: return QStringLiteral("XV-3080");
        case MIDI_LCD_SC88: return QStringLiteral("SC-88");
        case MIDI_LCD_SC88PRO: return QStringLiteral("SC-88Pro");
        case MIDI_LCD_SC8820: return QStringLiteral("SC-8820");
        case MIDI_LCD_SC8850: return QStringLiteral("SC-8850");
        case MIDI_LCD_SC55_PANEL: return QStringLiteral("SC-55");
        case MIDI_LCD_SC155MK2: return QStringLiteral("SC-155mkII");
        case MIDI_LCD_JV880_PANEL: return QStringLiteral("JV-880");
        case MIDI_LCD_MT32_PANEL: return QStringLiteral("MT-32");
        default: return QStringLiteral("SC-55mkII");
    }
}

QSize
MidiPanel::sizeHint() const
{
    if (type == MIDI_LCD_MU15)
        return QSize(1448, 810);
    if (type == MIDI_LCD_MU5)
        return QSize(1448, 696);
    if (type == MIDI_LCD_MU10)
        return QSize(1240, 588);
    if (MIDI_LCD_YAMAHA(type))
        return QSize(1240, type == MIDI_LCD_MU100R ? 156 : 246);
    if (type == MIDI_LCD_MV30)
        return QSize(1240, 900);
    if (type == MIDI_LCD_PROE || type == MIDI_LCD_SK88PRO)
        return QSize(1240, 666);
    if (type == MIDI_LCD_SC880 || type == MIDI_LCD_JV880_PANEL)
        return QSize(1240, 174);
    if (MIDI_LCD_MODULE(type))
        return QSize(1240, 276);
    if (MIDI_LCD_SC88_PANEL(type))
        return QSize(1240, 374);
    if (type == MIDI_LCD_SC8850)
        return QSize(1240, 496);
    if (type == MIDI_LCD_SC8820)
        return QSize(1240, 220);
    if (type == MIDI_LCD_CM32LN)
        return QSize(1240, 152);
    return QSize(1240, MIDI_LCD_SC155_PANEL(type) ? 748 : type == MIDI_LCD_SC88VL ? 280 : 240);
}

MidiPanel::MidiPanel(QWidget *parent, const QImage &lcd, int type)
    : QWidget(parent), type(type), display(lcd)
{
    const bool encoder = MIDI_LCD_ENCODER(type);
    if (type == MIDI_LCD_MU5 || type == MIDI_LCD_MU10) {
        auto *slider = new QSlider(Qt::Vertical, this);
        slider->setStyleSheet("QSlider::groove:vertical{background:#16161a;width:8px;border-radius:3px;}"
                              "QSlider::handle:vertical{height:15px;margin:0 -3px;border:1px solid #17171a;"
                              "background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #67676a,stop:0.4 #373739,"
                              "stop:0.41 #ffda93,stop:0.59 #ffda93,stop:0.6 #373739,stop:1 #242428);}"
                              "QSlider::handle:vertical:focus{background:#ffbf70;}");
        mainControl = slider;
    } else {
        auto *dial = new PanelDial(this);
        dial->setWrapping(encoder);
        mainControl = dial;
    }
    mainControl->setRange(0, encoder ? 99 : 100);
    mainControl->setValue(encoder ? 0 : 100);
    mainControl->setAccessibleName(encoder ? tr("Value") : type == MIDI_LCD_MT32_PANEL ? tr("Select / Volume") : tr("Volume"));
    mainControl->setToolTip(mainControl->accessibleName());
    connect(mainControl, &QAbstractSlider::valueChanged, this, &MidiPanel::sendControls);
    auto addButton = [this](const Switch &sw) {
        auto *button = new PanelButton(sw, this);
        if (this->type == MIDI_LCD_MT32_PANEL || MIDI_LCD_ENCODER(this->type) || MIDI_LCD_YAMAHA(this->type))
            button->installEventFilter(this);
        // The push switches occupy the knob centers, leaving the rims for dragging.
        if ((this->type == MIDI_LCD_SC8820 && sw.bit == 1) ||
            (MIDI_LCD_SC88_PANEL(this->type) && sw.bit == 7) ||
            (this->type == MIDI_LCD_SC8850 && sw.bit == 20) ||
            (this->type == MIDI_LCD_JV880_PANEL && sw.bit == 9) ||
            (this->type == MIDI_LCD_JV1080 && sw.bit == 33) ||
            (this->type == MIDI_LCD_SC880 && sw.bit == 6))
            button->setParent(volume ? volume : mainControl);
        if ((this->type == MIDI_LCD_SC8850 && sw.bit == 19) || (this->type == MIDI_LCD_SC880 && sw.bit == 7))
            button->setParent(mainControl);
        buttons.append(button);
        connect(button, &QAbstractButton::toggled, this, &MidiPanel::sendControls);
        if (sw.bit < 0) {
            button->setCheckable(true);
            button->setToolTip(this->type == MIDI_LCD_MU5 ? tr("Hold both OCT keys for the printed functions. Click again to play notes.")
                                                          : tr("Hold PLAY/EDIT for the printed functions. Click again to set the value."));
            return;
        }
        connect(button, &QAbstractButton::pressed, this, &MidiPanel::sendControls);
        connect(button, &QAbstractButton::released, this, &MidiPanel::sendControls);
    };
    if (MIDI_LCD_YAMAHA(type)) {
        mainControl->installEventFilter(this);
        if (MIDI_LCD_YAMAHA_NO_LCD(type))
            return;
        if (type == MIDI_LCD_FB01) {
            const char *names[] = { "SYSTEM\nSET UP", "INST\nSELECT", "INST\nASSIGN", "INST\nFUNCTION",
                                    "VOICE\nFUNCTION", "VOICE\nSELECT", "DATA ENTRY\n-1/NO", "DATA ENTRY\n+1/YES" };
            const int keys[] = { Qt::Key_S, Qt::Key_I, Qt::Key_A, Qt::Key_F, Qt::Key_V, Qt::Key_C, Qt::Key_Minus, Qt::Key_Equal };
            const int pos[] = { 0, 1, 4, 5, 6, 7, 2, 3 };
            for (int i = 0; i < 8; ++i)
                addButton({ names[i], i, keys[i], { 620 + pos[i] % 4 * 150, 19 + pos[i] / 4 * 104, 150, 104 }, 0 });
            return;
        }
        if (type == MIDI_LCD_TG100) {
            const char *names[] = { "+ / YES", "- / NO", "CURSOR", "EDIT", "PART", "PLAY" };
            const int keys[] = { Qt::Key_Equal, Qt::Key_Minus, Qt::Key_C, Qt::Key_E, Qt::Key_T, Qt::Key_P };
            for (int i = 0; i < 6; ++i)
                addButton({ names[i], i, keys[i], { 540 + (5 - i) % 3 * 86, i < 3 ? 153 : 61, 56, 56 }, 0 });
            return;
        }
        if (type == MIDI_LCD_MU15) {
            const char *names[] = {
                "VALUE -", "PART +", "PART -", "VALUE +", "XG BANK", "PLAY/EDIT",
                "NOTE SHIFT", "SOLO", "MUTE", nullptr, nullptr, nullptr,
                "INIT ALL", "VOL", "PAN", "DUMP OUT", "LOCAL CTRL", "VELOCITY",
                "OCT -", "OCT +", "MSTR TUNE", "DRY LVL", "INS/SYS", "VAR TYPE",
                "CHO SEND", "CHO TYPE", "VAR SEND", "REV TYPE", "REV SEND", "VIB RATE",
                "ATTACK", "VIB DELAY", "VIB DEPTH", "RELEASE", "CUTOFF", "RESONANCE"
            };
            const int keys[] = { Qt::Key_Minus, Qt::Key_BracketRight, Qt::Key_BracketLeft,
                                 Qt::Key_Equal, Qt::Key_X, Qt::Key_P };
            // Physical order differs from the switch matrix.
            for (int bit = 0; bit < 6; ++bit)
                addButton({ names[bit], bit, keys[bit], { mu15Centers[bit] - 36, 444, 72, 72 }, 0 });
            addButton({ names[18], 18, 0, { 53, 544, 89, 98 }, 0 });
            addButton({ names[19], 19, 0, { 146, 544, 89, 98 }, 0 });
            const int blackKeys[] = { 20, 17, 16, 0, 15, 12, 0, 13, 14, 6, 0, 7, 8 };
            const int whiteKeys[] = { 21, 22, 23, 26, 25, 24, 27, 28, 29, 32, 31, 30, 33, 34, 35 };
            int x = 268;
            for (int bit : blackKeys) {
                if (bit)
                    addButton({ names[bit], bit, 0, { x, 544, 66, 98 }, 0 });
                x += 82;
            }
            x = 145;
            for (int bit : whiteKeys) {
                addButton({ names[bit], bit, 0, { x, 658, 66, 98 }, 0 });
                x += 82;
            }
            addButton({ "EDIT HOLD", -1, 0, { 376, 438, 154, 56 }, 0 });
            return;
        }
        if (type == MIDI_LCD_MU5) {
            // Six active-low rows of six contacts. Row B has just three keys.
            static const char *const names[] = {
                "PART -", "PART +", "VALUE -", "VALUE +", "MUTE", "EXIT",
                "0", "9", "8", nullptr, nullptr, nullptr,
                "7", "6", "5", "4", "3", "2",
                "1", "OCT +", "OCT -", "MSTR TUNE", "TRANSPOSE", "MUTE LOCK",
                "VELOCITY", "LOCAL CTRL", "DUMP OUT", "INIT ALL", "VOL", "PAN",
                "MIDI CH", "NOTE SHIFT", "PART TUNE", "BEND RANGE", "+/-", "ENTER"
            };
            const int keys[] = { Qt::Key_BracketLeft, Qt::Key_BracketRight, Qt::Key_Minus,
                                 Qt::Key_Equal, Qt::Key_M, Qt::Key_Backspace };
            for (int bit = 0; bit < 36; ++bit) {
                if (!names[bit])
                    continue;
                int key = 0;
                QRect rect;
                if (bit < 6) {
                    key = keys[bit];
                    const int centers[] = { 605, 695, 805, 895, 1005, 1095 };
                    rect = { centers[bit] - 34, 353, 68, 68 };
                } else if (bit <= 18) {
                    const int n = names[bit][0] - '0';
                    key = Qt::Key_0 + n;
                    // Black keys skip the gaps between E/F and B/C.
                    const int positions[] = { 13, 1, 2, 3, 5, 6, 8, 9, 10, 12 };
                    rect = { 151 + positions[n] * 73, 450, 60, 89 };
                } else if (bit <= 20) {
                    key = bit == 19 ? Qt::Key_Up : Qt::Key_Down;
                    rect = { bit == 19 ? 123 : 45, 453, 76, 82 };
                } else {
                    key = bit == 35 ? Qt::Key_Return : 0;
                    rect = { 115 + (bit - 21) * 73, 551, 60, 87 };
                }
                addButton({ names[bit], bit, key, rect, 0 });
            }
            addButton({ "OCT HOLD", -1, 0, {375, 361, 139, 49}, 0 });
            return;
        }
        const bool rack = type == MIDI_LCD_MU100R;
        for (int i = 0; i < 15; ++i) {
            Switch sw = muSwitches[i];
            if (type == MIDI_LCD_MU50 && sw.led == 5)
                continue;
            const int row = i < 6 ? i / 2 : i < 9 ? i - 6 : (i - 9) / 2;
            const int col = i < 6 ? i % 2 : i < 9 ? 2 : 3 + (i - 9) % 2;
            const int x = (rack ? 777 : 927) + col * (rack ? 46 : 57) + (col >= 2 ? 18 : 0);
            const int y = (rack ? 37 : 69) + row * (rack ? 46 : 57);
            const int radius = rack ? 14 : col < 2 ? 16 : 20;
            sw.rect = QRect(x - radius, y - radius, radius * 2, radius * 2);
            addButton(sw);
        }
        if (rack) {
            auto *wheel = new PanelDial(this);
            wheel->wheel = true;
            wheel->installEventFilter(this);
            // A full turn must fit in the switch queue, two edges per detent.
            constexpr int detents = 24;
            wheel->setRange(0, detents); // QDial wraps with both ends in one place.
            wheel->setWrapping(true);
            wheel->setAccessibleName(tr("Value"));
            wheel->setToolTip(wheel->accessibleName());
            connect(wheel, &QDial::valueChanged, this, [this](int value) {
                int delta = value - wheelValue;
                wheelValue = value;
                if (qAbs(delta) > detents / 2)
                    delta += delta > 0 ? -detents : detents;
                // shortcut: VALUE presses run at 5 steps/s, up to 32 queued, until the encoder is emulated.
                auto *button = buttons[delta > 0 ? 14 : 13];
                if (button->isDown())
                    return;
                for (int i = 0; i < qAbs(delta); ++i)
                    button->click();
            });
            valueWheel = wheel;
        }
        return;
    }
    if (MIDI_LCD_SIMPLE(type))
        return;
    if (encoder) {
        mainControl->installEventFilter(this);
        volume = new PanelDial(this);
        volume->installEventFilter(this);
        volume->setRange(0, 100);
        volume->setValue(midi_lcd_encoder_volume());
        volume->setAccessibleName(tr("Volume"));
        volume->setToolTip(volume->accessibleName());
        connect(volume, &QDial::valueChanged, this, midi_lcd_set_encoder_volume);
    }
    if (type == MIDI_LCD_MT32_PANEL) {
        mainControl->installEventFilter(this);
        for (const auto &sw : mt32Switches)
            addButton(sw);
    } else if (type == MIDI_LCD_SC8850 || MIDI_LCD_MODULE(type)) {
        auto addKeys = [&](std::initializer_list<Switch> keys) {
            for (const auto &sw : keys)
                addButton(sw);
        };
        struct Key { const char *label; int bit; int shortcut = 0; };
        auto row = [&](int x, int y, int pitch, std::initializer_list<Key> keys) {
            for (const auto &key : keys) {
                addButton({key.label, key.bit, key.shortcut, {x, y, pitch - 1, 26}, 0});
                x += pitch;
            }
        };
        switch (type) {
            case MIDI_LCD_SC880:
                addKeys({
                    { "PERFORM", 16, Qt::Key_P, {  757,  65,  61, 25 }, 0, 4 },
                    { "PATCH", 18, Qt::Key_A, {  819,  65,  61, 25 }, 0, 5 },
                    { "TONE", 8, Qt::Key_T, {  881,  65,  61, 25 }, 0, 6 },
                    { "RHYTHM", 10, Qt::Key_R, {  943,  65,  61, 25 }, 0, 7 },
                    { "M-FX", 17, Qt::Key_M, {  877, 121,  59, 25 }, 0, 3 },
                    { "EDIT", 19, Qt::Key_E, {  937, 121,  59, 25 }, 0, 2 },
                    { "SYSTEM", 9, Qt::Key_S, {  997, 121,  59, 25 }, 0, 1 },
                    { "UTILITY", 11, Qt::Key_U, { 1057, 121,  59, 25 }, 0, 0 },
                    { "PART -", 24, 0, {  484,  42,  44, 23 }, 0 },
                    { "PART +", 28, 0, {  579,  42,  44, 23 }, 0 },
                    { "LEFT", 25, Qt::Key_Left, {  484,  91,  44, 23 }, 0 },
                    { "RIGHT", 20, Qt::Key_Right, {  579,  91,  44, 23 }, 0 },
                    { "UP", 26, 0, {  532,  70,  44, 23 }, 0 },
                    { "DOWN", 27, 0, {  532, 115,  44, 23 }, 0 },
                    { "DEC", 12, Qt::Key_Minus, {  473, 135,  50, 22 }, 0 },
                    { "INC", 4, Qt::Key_Equal, {  583, 135,  50, 22 }, 0 },
                    { "PREVIEW", 6, Qt::Key_Space, {    0,   0,  38, 38 }, 0 },
                    { "PUSH", 7, 0, {    0,   0,  48, 48 }, 0 },
                    { "WRITE", 0, Qt::Key_W, {  756, 121,  59, 25 }, 0, 8 },
                    { "INFO", 2, Qt::Key_I, {  817, 121,  59, 25 }, 0, 9 },
                    { "EXIT", 3, Qt::Key_Escape, { 1008,  65,  58, 25 }, 0 },
                    { "ENTER", 1, Qt::Key_Return, { 1067,  65,  58, 25 }, 0 },
                });
                break;
            case MIDI_LCD_JV1080:
                // Panel board SW1–SW33, then the separate PREVIEW, INC and DEC inputs.
                row(151, 152, 57, {{"1-8/9-16", 0}});
                row(138, 197, 70, {{"PALETTE", 16}});
                row(138, 240, 70, {{"PARAMETER", 8}});
                // Function Select legends in Patch/Rhythm, Performance/GM and System order.
                row(208, 152, 53, {{"COMMON\nCOMMON\nSETUP", 1}, {"EFFECTS\nEFFECTS\n-", 9},
                                   {"CONTROL\nMIDI\nMIDI", 17}, {"WAVE\nPART\n-", 2},
                                   {"LFO\n-\n-", 10}, {"PITCH\nPITCH\nTUNE", 18},
                                   {"TVF\nPAN\n-", 3}, {"TVA\nLEVEL\nPREVIEW", 11}});
                row(643, 119, 51, {{"DEC", 35, Qt::Key_Minus}, {"UP", 27}, {"INC", 34, Qt::Key_Equal}});
                row(643, 179, 51, {{"LEFT", 25, Qt::Key_Left}, {"DOWN", 24}, {"RIGHT", 28, Qt::Key_Right}});
                row(803, 53, 65, {{"PERFORM", 6, Qt::Key_P}, {"PATCH", 14, Qt::Key_A}, {"RHYTHM", 22, Qt::Key_R}});
                row(803, 110, 65, {{"SYSTEM", 19, Qt::Key_M}, {"UTILITY", 4, Qt::Key_U}, {"EFFECTS", 12, Qt::Key_E}});
                row(803, 166, 65, {{"SHIFT", 29, Qt::Key_Shift}, {"EXIT", 30, Qt::Key_Escape}, {"ENTER", 31, Qt::Key_Return}});
                row(1000, 53, 48, {{"USER", 7}, {"PRESET", 15}, {"EXP", 23}});
                row(1000, 110, 36, {{"A", 20}, {"B", 5}, {"C", 13}, {"D", 21}});
                addButton({"PREVIEW", 33, Qt::Key_Space, {0, 0, 36, 36}, 0});
                break;
            case MIDI_LCD_JV2080:
                // Panel board SW201–SW238. The physical matrix counts from the bottom right.
                row(156, 200, 65, {{"UTILITY", 32, Qt::Key_U}, {"F1", 33, Qt::Key_F1}, {"F2", 25, Qt::Key_F2},
                                   {"F3", 24, Qt::Key_F3}, {"F4", 26, Qt::Key_F4}, {"F5", 18, Qt::Key_F5},
                                   {"F6", 16, Qt::Key_F6}, {"EXIT", 17, Qt::Key_Escape}});
                row(684, 133, 47, {{"DEC", 8, Qt::Key_Minus}, {"UP", 9}, {"INC", 10, Qt::Key_Equal}});
                row(684, 190, 47, {{"LEFT", 0, Qt::Key_Left}, {"DOWN", 1}, {"RIGHT", 2, Qt::Key_Right}});
                row(830, 48, 65, {{"PERFORM", 39, Qt::Key_P}, {"PATCH", 31, Qt::Key_A},
                                  {"RHYTHM", 23, Qt::Key_R}, {"SYSTEM", 15, Qt::Key_S}});
                row(830, 93, 54, {{"SHIFT", 38, Qt::Key_Shift}, {"UNDO", 30}, {"EFX", 22},
                                  {"CHORUS", 14}, {"REVERB", 6, Qt::Key_V}});
                row(830, 138, 54, {{"USER", 37}, {"CARD", 29}, {"PRESET", 21}, {"EXP", 13}, {"CATEGORY", 5}});
                row(830, 183, 54, {{"A 1/9", 36}, {"B 2/10", 28}, {"C 3/11", 20}, {"D 4/12", 12}, {"1-8", 4}});
                row(830, 228, 54, {{"E 5/13", 35}, {"F 6/14", 27}, {"G 7/15", 19}, {"H 8/16", 11}, {"RX", 3}});
                break;
            case MIDI_LCD_XV3080:
                // PANEL-A/B: switch code = YSS row * 8 + PD column.
                row(790, 56, 45, {{"PERF", 7, Qt::Key_P}, {"PATCH", 6, Qt::Key_A}, {"RHY", 5, Qt::Key_R},
                                  {"GM", 4, Qt::Key_G}, {"USER", 3}, {"CARD", 2}, {"PRE", 1}, {"EXP", 0}});
                row(790, 123, 45, {{"1/9", 15}, {"2/10", 14}, {"3/11", 13}, {"4/12", 12},
                                   {"5/13", 11}, {"6/14", 10}, {"7/15", 9}, {"8/16", 8}});
                row(158, 154, 54, {{"SYSTEM", 22, Qt::Key_S}});
                row(158, 211, 54, {{"UTILITY", 23, Qt::Key_U}});
                row(212, 211, 47, {{"COM", 47}, {"FX", 46}, {"CTRL", 45}, {"WAVE", 44},
                                   {"LFO", 43}, {"PITCH", 42}, {"TVF", 41}, {"TVA", 40}});
                row(589, 154, 57, {{"PALETTE", 17}});
                row(589, 211, 57, {{"EXIT", 16, Qt::Key_Escape}});
                row(653, 154, 45, {{"DEC", 26, Qt::Key_Minus}, {"UP", 27}, {"INC", 29, Qt::Key_Equal}});
                row(653, 211, 45, {{"LEFT", 34, Qt::Key_Left}, {"DOWN", 35}, {"RIGHT", 28, Qt::Key_Right}});
                row(791, 211, 52, {{"SHIFT", 39, Qt::Key_Shift}, {"ENTER", 38, Qt::Key_Return},
                                   {"UNDO", 37}, {"FX ON", 36, Qt::Key_E}});
                addButton({"FINDER", 31, 0, {739, 57, 45, 45}, 0});
                row(1152, 56, 42, {{"RX", 25}});
                row(1152, 123, 42, {{"1-8", 24}});
                break;
            case MIDI_LCD_PROE:
                addKeys({
                    { "START/STOP", 0, Qt::Key_Space, {   24, 308, 104, 34 }, 0, 0 },
                    { "INTRO/END", 1, 0, {  130, 308, 104, 34 }, 0, 1 },
                    { "FILL ORIG", 2, 0, {  236, 308, 104, 34 }, 0 },
                    { "FILL VAR", 3, 0, {  342, 308, 104, 34 }, 0 },
                    { "SYNC START", 4, 0, {   24, 245, 104, 34 }, 0, 2 },
                    { "SYNC STOP", 5, 0, {  130, 245, 104, 34 }, 0, 3 },
                    { "HOLD", 6, 0, {  236, 245, 104, 34 }, 0, 4 },
                    { "ADVANCED", 7, 0, {  342, 245, 104, 34 }, 0, 5 },
                    { "VARIATION", 8, 0, {   24, 182, 104, 34 }, 0, 6 },
                    { "TAP TEMPO", 9, 0, {  130, 182, 104, 34 }, 0 },
                    { "FADE IN", 10, 0, {  236, 182, 104, 34 }, 0, 7 },
                    { "FADE OUT", 11, 0, {  342, 182, 104, 34 }, 0, 8 },
                    { "STYLE", 12, 0, {  474, 309, 108, 33 }, 0, 9 },
                    { "GROUP A/B", 13, 0, {  584, 309, 108, 33 }, 0, 10 },
                    { "REVERB", 30, 0, {  985, 309, 108, 33 }, 0, 15 },
                    { "REV TYPE", 31, 0, { 1095, 309, 108, 33 }, 0 },
                    { "BANK 1", 14, 0, {  480, 183,  88, 33 }, 0 },
                    { "BANK 2", 15, 0, {  570, 183,  88, 33 }, 0 },
                    { "BANK 3", 16, 0, {  660, 183,  88, 33 }, 0 },
                    { "BANK 4", 17, 0, {  750, 183,  88, 33 }, 0 },
                    { "BANK 5", 18, 0, {  840, 183,  88, 33 }, 0 },
                    { "BANK 6", 19, 0, {  930, 183,  88, 33 }, 0 },
                    { "BANK 7", 20, 0, { 1020, 183,  88, 33 }, 0 },
                    { "BANK 8", 21, 0, { 1110, 183,  88, 33 }, 0 },
                    { "NUMBER 1", 22, Qt::Key_1, {  480, 245,  88, 33 }, 0 },
                    { "NUMBER 2", 23, Qt::Key_2, {  570, 245,  88, 33 }, 0 },
                    { "NUMBER 3", 24, Qt::Key_3, {  660, 245,  88, 33 }, 0 },
                    { "NUMBER 4", 25, Qt::Key_4, {  750, 245,  88, 33 }, 0 },
                    { "NUMBER 5", 26, Qt::Key_5, {  840, 245,  88, 33 }, 0 },
                    { "NUMBER 6", 27, Qt::Key_6, {  930, 245,  88, 33 }, 0 },
                    { "NUMBER 7", 28, Qt::Key_7, { 1020, 245,  88, 33 }, 0 },
                    { "NUMBER 8", 29, Qt::Key_8, { 1110, 245,  88, 33 }, 0 },
                    { "MIDI FUNC", 32, 0, {  699, 309,  93, 33 }, 0, 16 },
                    { "PARAMETER", 33, 0, {  793, 309,  93, 33 }, 0, 17 },
                    { "CURSOR", 34, 0, {  887, 309,  93, 33 }, 0 },
                });
                break;
            case MIDI_LCD_MV30:
                addKeys({
                    { "F1", 15, Qt::Key_F1, {  154, 303, 112, 38 }, 0 },
                    { "F2", 23, Qt::Key_F2, {  270, 303, 112, 38 }, 0 },
                    { "F3", 31, Qt::Key_F3, {  386, 303, 112, 38 }, 0 },
                    { "F4", 39, Qt::Key_F4, {  502, 303, 112, 38 }, 0 },
                    { "F5", 47, Qt::Key_F5, {  618, 303, 112, 38 }, 0 },
                    { "JUMP", 7, 0, {   26, 303, 112, 38 }, 0 },
                    { "SHIFT", 61, Qt::Key_Shift, {   26, 388, 112, 36 }, 0 },
                    { "EXIT", 55, Qt::Key_Escape, {  774, 306,  86, 35 }, 0 },
                    { "ENTER", 3, Qt::Key_Return, {  872, 306,  86, 35 }, 0 },
                    { "CTRL", 4, 0, {   26, 559, 112, 36 }, 0 },
                    { "TRACK 1", 6, 0, {  155, 390,  71, 35 }, 0 },
                    { "TRACK 2", 14, 0, {  228, 390,  71, 35 }, 0 },
                    { "TRACK 3", 22, 0, {  301, 390,  71, 35 }, 0 },
                    { "TRACK 4", 30, 0, {  374, 390,  71, 35 }, 0 },
                    { "TRACK 5", 38, 0, {  447, 390,  71, 35 }, 0 },
                    { "TRACK 6", 46, 0, {  520, 390,  71, 35 }, 0 },
                    { "TRACK 7", 54, 0, {  593, 390,  71, 35 }, 0 },
                    { "TRACK 8", 62, 0, {  666, 390,  71, 35 }, 0 },
                    { "STATUS", 36, 0, {   26, 471, 112, 36 }, 0 },
                    { "MANUAL", 20, 0, {   26, 648, 112, 36 }, 0 },
                    { "PAT EDIT", 0, 0, { 1010,  97,  71, 34 }, 0 },
                    { "PAT MICRO", 32, 0, { 1083,  97,  71, 34 }, 0 },
                    { "PAT REAL", 33, 0, { 1156,  97,  71, 34 }, 0 },
                    { "TRK EDIT", 8, 0, { 1010, 159,  71, 34 }, 0 },
                    { "TRK MICRO", 40, 0, { 1083, 159,  71, 34 }, 0 },
                    { "TRK REAL", 41, 0, { 1156, 159,  71, 34 }, 0 },
                    { "TIMBRE", 48, 0, { 1010, 225,  71, 34 }, 0 },
                    { "COMPU", 12, 0, { 1083, 225,  71, 34 }, 0 },
                    { "COMPU MIX", 49, 0, { 1156, 225,  71, 34 }, 0 },
                    { "SYSTEM", 16, 0, { 1010, 290,  71, 34 }, 0 },
                    { "SONG SEL", 28, 0, { 1010, 355,  71, 34 }, 0 },
                    { "CHAIN", 56, 0, { 1083, 355,  71, 34 }, 0 },
                    { "DISK", 24, 0, { 1156, 355,  71, 34 }, 0 },
                    { "INSERT", 34, 0, { 1083, 290,  71, 34 }, 0 },
                    { "DELETE", 42, 0, { 1156, 290,  71, 34 }, 0 },
                    { "LEFT", 10, Qt::Key_Left, {  747, 190,  70, 36 }, 0 },
                    { "RIGHT", 18, Qt::Key_Right, {  915, 190,  70, 36 }, 0 },
                    { "UP", 2, 0, {  831, 134,  70, 36 }, 0 },
                    { "DOWN", 26, 0, {  831, 246,  70, 36 }, 0 },
                    { "TEMPO", 60, 0, {  808, 413, 107, 36 }, 0 },
                    { "0", 5, Qt::Key_0, { 1083, 663,  71, 35 }, 0 },
                    { "1", 37, Qt::Key_1, { 1010, 602,  71, 35 }, 0 },
                    { "2", 13, Qt::Key_2, { 1083, 602,  71, 35 }, 0 },
                    { "3", 11, Qt::Key_3, { 1156, 602,  71, 35 }, 0 },
                    { "4", 45, Qt::Key_4, { 1010, 541,  71, 35 }, 0 },
                    { "5", 21, Qt::Key_5, { 1083, 541,  71, 35 }, 0 },
                    { "6", 19, Qt::Key_6, { 1156, 541,  71, 35 }, 0 },
                    { "7", 53, Qt::Key_7, { 1010, 480,  71, 35 }, 0 },
                    { "8", 29, Qt::Key_8, { 1083, 480,  71, 35 }, 0 },
                    { "9", 27, Qt::Key_9, { 1156, 480,  71, 35 }, 0 },
                    { "LOCATE", 44, 0, {   26, 787, 140, 49 }, 0 },
                    { "MARK", 52, 0, {  170, 787, 140, 49 }, 0 },
                    { "MEAS -", 43, 0, {  314, 787, 140, 49 }, 0 },
                    { "MEAS +", 59, 0, {  458, 787, 140, 49 }, 0 },
                    { "RECORD", 35, 0, {  678, 787, 165, 49 }, 0 },
                    { "PLAY", 57, 0, {  851, 787, 165, 49 }, 0 },
                    { "START/STOP", 51, Qt::Key_Space, { 1024, 787, 165, 49 }, 0 },
                });
                break;
            default:
                for (const auto &sw : sc8850Switches)
                    addButton(sw);
        }
    } else if (type == MIDI_LCD_SC8820) {
        for (const auto &sw : sc8820Switches)
            addButton(sw);
    } else if (encoder) {
        for (const auto &sw : jv880Switches)
            addButton(sw);
    } else {
        int pairKey = 0;
        for (auto sw : sc55Switches) {
            if ((MIDI_LCD_SC88_PANEL(type) || type == MIDI_LCD_SK88PRO) && sw.bit == 0)
                continue;
            if (MIDI_LCD_SC88_PANEL(type) || type == MIDI_LCD_SC88VL) {
                if (sw.bit == 0)
                    sw.rect = QRect(31, 35, 105, 27);
                else if (sw.led >= 0)
                    sw.rect = QRect(852, 28 + 52 * sw.led, 38, 38);
                else {
                    const int pair = pairKey / 2;
                    const int x = 928 + (pair % 2) * 152 + (pairKey % 2) * 61;
                    sw.rect = pair == 0 ? QRect(x + 15, 33, 30, 30) : QRect(x, 33 + pair / 2 * 52, 61, 30);
                    ++pairKey;
                }
            }
            if (MIDI_LCD_SC155_PANEL(type) && sw.bit == 0)
                sw.rect = QRect(68, 67, 99, 34);
            if (type == MIDI_LCD_SK88PRO) {
                // Positions of the shared SC-55 controls on the SK's own matrix.
                static const int bits[] = {-1,-1,-1,20,16,5,4,-1,23,19,22,18,21,17,8,-1,15,11,14,10,13,9,12};
                sw.bit = bits[sw.bit];
            }
            addButton(sw);
        }
        if (type == MIDI_LCD_SK88PRO) {
            const Switch extra[] = {
                {"SC-55 MAP",6,Qt::Key_1,{},0,2}, {"SC-88 MAP",7,Qt::Key_2,{},0,3},
                {"USER INST",30,Qt::Key_3,{},0}, {"SELECT",31,Qt::Key_4,{},0},
                {"EDIT",0,Qt::Key_Z,{},0}, {"UTIL",1,Qt::Key_X,{},0}, {"DRUM",2,Qt::Key_C,{},0},
                {"FUNCTION",27,Qt::Key_V,{},0}, {"LOCAL",26,Qt::Key_B,{},0}, {"SHIFT",3,Qt::Key_Shift,{},0},
                {"OCT -",25,Qt::Key_N,{},0}, {"OCT +",24,Qt::Key_M,{},0}
            };
            int x = 20;
            for (auto sw : extra) {
                sw.rect = QRect(x, 270, 96, 37);
                addButton(sw);
                x += 100;
            }
        } else if (MIDI_LCD_SC88_PANEL(type) || type == MIDI_LCD_SC88VL) {
            const bool pro = type == MIDI_LCD_SC88PRO;
            addButton({"SC-55 MAP", 2, Qt::Key_1, {852, 132, 38, 38}, 0, 2});
            addButton({pro ? "SC-88 MAP" : "EQ", 1, Qt::Key_2, {852, 184, 38, 38}, 0, 3});
            if (type != MIDI_LCD_SC88VL) {
                for (auto sw : sc88Switches) {
                    if (sw.bit == 24 && !pro)
                        sw.led = 7;
                    addButton(sw);
                }
            }
        }
        if (MIDI_LCD_SC155_PANEL(type)) {
            for (const auto &sw : sc155Switches)
                addButton(sw);
        }
    }
    if (MIDI_LCD_SC155_PANEL(type) || type == MIDI_LCD_MV30) {
        uint16_t values[SC155_SLIDERS];
        midi_lcd_get_sliders(values);
        for (int i = 0; i < (type == MIDI_LCD_MV30 ? 8 : SC155_SLIDERS); ++i) {
            auto *slider = new QSlider(Qt::Vertical, this);
            slider->setRange(0, 1023);
            slider->setSingleStep(8);
            slider->setPageStep(80);
            slider->setValue(values[i]);
            slider->setAccessibleName(type == MIDI_LCD_MV30 ? tr("Track %1").arg(i + 1) : i == 8 ? tr("All parts") : tr("Part %1 / %2").arg(i + 1).arg(i + 9));
            slider->setToolTip(slider->accessibleName());
            slider->setStyleSheet("QSlider::groove:vertical{background:#11151d;width:6px;}"
                                  "QSlider::handle:vertical{background:#a8b1c2;height:14px;margin:0 -7px;border:1px solid #10131a;}"
                                  "QSlider::handle:vertical:focus{background:#ffbf70;}");
            connect(slider, &QSlider::valueChanged, this, [i](int value) { midi_lcd_set_slider(i, value); });
            sliders.append(slider);
        }
    }
}

QRect
MidiPanel::sliderRect(int i) const
{
    return type == MIDI_LCD_MV30 ? QRect(167 + i * 73, 457, 48, 230) :
                                  QRect(i == 8 ? 930 : 66 + i * 100, 430, 52, 242);
}

void
MidiPanel::resizeEvent(QResizeEvent *)
{
    const QSize panel = sizeHint();
    const auto scale = QTransform::fromScale(width() / double(panel.width()), height() / double(panel.height()));
    QRect knob(119, 68, 86, 86), gain;
    switch (type) {
        case MIDI_LCD_MV30: knob = {765, 476, 202, 202}; gain = {28, 145, 104, 104}; break;
        case MIDI_LCD_PROE: knob = {657, 46, 90, 90}; gain = {22, 46, 90, 90}; break;
        case MIDI_LCD_SC880: knob = {636, 40, 106, 106}; gain = {89, 60, 74, 74}; break;
        case MIDI_LCD_JV880_PANEL: knob = {509, 29, 79, 79}; gain = {87, 55, 77, 77}; break;
        case MIDI_LCD_JV2080: knob = {704, 20, 94, 94}; gain = {58, 50, 76, 76}; break;
        case MIDI_LCD_JV1080: knob = {676, 22, 88, 88}; gain = {58, 50, 76, 76}; break;
        case MIDI_LCD_XV3080: knob = {647, 28, 88, 88}; gain = {58, 50, 76, 76}; break;
        case MIDI_LCD_SC8850: knob = {1017, 65, 166, 166}; gain = {41, 151, 100, 100}; break;
        case MIDI_LCD_SC8820: knob = {906, 62, 96, 96}; break;
        case MIDI_LCD_SC88:
        case MIDI_LCD_SC88VL:
        case MIDI_LCD_SC88PRO: knob = {154, 30, 92, 92}; break;
        case MIDI_LCD_MT32_PANEL: knob = {1054, 62, 124, 124}; break;
        case MIDI_LCD_SC55ST: knob = {945, 55, 119, 119}; break;
        case MIDI_LCD_CM32LN: knob = {413, 19, 101, 101}; break;
        case MIDI_LCD_CM32L:
        case MIDI_LCD_CM32P:
        case MIDI_LCD_CM64: knob = {403, 35, 125, 125}; break;
        case MIDI_LCD_SC155:
        case MIDI_LCD_SC155MK2: knob = {71, 126, 94, 94}; break;
        case MIDI_LCD_SK88PRO: knob = {20, 60, 87, 87}; break;
        case MIDI_LCD_MU5:
        case MIDI_LCD_MU10: knob = muSideTransform(panel).mapRect(QRect(36, 175, 58, 148)); break;
        case MIDI_LCD_MU50:
        case MIDI_LCD_MU90:
        case MIDI_LCD_MU100: knob = {145, 153, 72, 72}; break;
        case MIDI_LCD_MU100R: knob = {116, 54, 68, 68}; break;
        case MIDI_LCD_FB01: knob = {39, 127, 72, 72}; break;
        case MIDI_LCD_TG100: knob = {975, 44, 168, 168}; break;
        case MIDI_LCD_MU15: knob = {108, 425, 82, 82}; break;
        case MIDI_LCD_MU90B:
        case MIDI_LCD_MU100B: knob = {161, 159, 72, 72}; break;
        default: break;
    }
    if (valueWheel)
        valueWheel->setGeometry(scale.mapRect(QRect(1035, 28, 105, 105)));
    if (volume)
        volume->setGeometry(scale.mapRect(gain));
    mainControl->setGeometry(scale.mapRect(knob));
    for (int i = 0; i < sliders.size(); ++i)
        sliders[i]->setGeometry(scale.mapRect(sliderRect(i)));
    for (auto *button : buttons) {
        QRect rect = scale.mapRect(button->sw.rect);
        if (button->parentWidget() != this)
            rect.moveCenter(button->parentWidget()->rect().center());
        button->setGeometry(rect);
    }
}

void
MidiPanel::setState(const midi_lcd_t &lcd)
{
    const QSignalBlocker block(mainControl);
    mainControl->setValue(lcd.knob);
    if (!sliders.isEmpty()) {
        uint16_t values[SC155_SLIDERS];
        midi_lcd_get_sliders(values);
        for (int i = 0; i < sliders.size(); ++i) {
            const QSignalBlocker sliderBlock(sliders[i]);
            sliders[i]->setValue(values[i]);
        }
    }
    if (MIDI_LCD_SC88_PANEL(type) && leds != lcd.led) {
        static const char *const parameters[][3] = {
            { "RATE", "DEPTH", "DELAY" },
            { "FILTER", "CUTOFF", "RESONANCE" },
            { "ATTACK", "DECAY", "RELEASE" },
            { "TYPE", "PARAM", "VALUE" }
        };
        const int mode = type == MIDI_LCD_SC88PRO && (lcd.led & 0x180) ? 3 :
                         (lcd.led & 0x40) ? 2 : (lcd.led & 0x20) ? 1 : 0;
        for (auto *button : buttons)
            if (button->sw.bit >= 26)
                button->setCaption(parameters[mode][(button->sw.bit - 26) / 2]);
    }
    leds = lcd.led;
    for (auto *button : buttons) {
        const auto &sw = button->sw;
        if (sw.led >= 0)
            button->lit = leds & (1 << sw.led);
        else if (sw.led == -2)
            button->lit = lcd.on;
        else
            continue;
        button->update();
    }
    update();
}

void
MidiPanel::sendControls()
{
    uint64_t mask = 0;
    for (auto *button : buttons) {
        if (button->isCheckable()) {
            if (button->isChecked())
                mask |= type == MIDI_LCD_MU5 ? (1u << 19) | (1u << 20) : 1u << 5;
        } else if (button->isDown() || button->held)
            mask |= UINT64_C(1) << button->sw.bit;
    }
    midi_lcd_set_controls(type, mask, mainControl->value());
}

bool
MidiPanel::eventFilter(QObject *watched, QEvent *event)
{
    /* QDial starts a drag by jumping to the pointer. Only turning the wheel from there sends steps. */
    if (watched == valueWheel && event->type() == QEvent::MouseButtonPress) {
        const QSignalBlocker block(valueWheel);
        watched->event(event);
        wheelValue = valueWheel->value();
        return true;
    }
    /* Focused buttons and the main control otherwise consume the arrow keys. */
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (watched == volume && key->key() != Qt::Key_Left && key->key() != Qt::Key_Right)
            return false;
        if (key->key() == Qt::Key_Space && qobject_cast<QAbstractButton *>(watched))
            return false;
        return handleKey(key);
    }
    return QWidget::eventFilter(watched, event);
}

bool
MidiPanel::handleKey(QKeyEvent *event)
{
    const bool down = event->type() == QEvent::KeyPress;
    // Many keyboards type [ and ] with AltGr or Option: Ctrl+Alt on Windows, Alt and the plain key name on macOS.
    const QString text = event->text();
    const auto mods = event->modifiers();
    const bool bracket = (mods & Qt::AltModifier) && !(mods & Qt::MetaModifier) && (text == "[" || text == "]");
    if (down && !bracket && (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
        return false;
    if (down && event->key() == Qt::Key_Escape && clearHolds()) {
        sendControls();
        return true;
    }
    if (MIDI_LCD_ENCODER(type) && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
        if (down)
            mainControl->setValue((mainControl->value() + (event->key() == Qt::Key_Up ? 1 : 99)) % 100);
        return true;
    }
    if (type == MIDI_LCD_MT32_PANEL && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
        if (down)
            mainControl->setValue(mainControl->value() + (event->key() == Qt::Key_Up ? 3 : -3));
        return true;
    }
    // Releasing Shift before the + key changes its release event to =.
    int key = event->key() == Qt::Key_Plus ? Qt::Key_Equal : event->key();
    if (bracket)
        key = text.at(0).unicode();
    // Shift or AltGr can change the key name before release. macOS reports 0 or 1 for every scan code.
#ifdef Q_OS_MACOS
    const auto scan = event->nativeVirtualKey();
#else
    const auto scan = event->nativeScanCode();
#endif
    if (down && pressedKeys.value(scan, key) != key)
        return true; // On Windows, a held key that changed its name repeats as a new press.
    if (!down && !event->isAutoRepeat() && pressedKeys.contains(scan))
        key = pressedKeys.take(scan);
    for (auto *button : buttons) {
        if (!button->sw.key || key != button->sw.key)
            continue;
        if (!event->isAutoRepeat()) {
            if (down) {
                if (scan > 1)
                    pressedKeys.insert(scan, key);
                button->clearFocus(); // Losing focus later would release the held button.
            }
            button->setDown(down);
            sendControls();
        }
        return true;
    }
    return false;
}

bool
MidiPanel::clearHolds()
{
    bool changed = false;
    for (auto *button : buttons) {
        if (button->held || button->isChecked()) {
            // Send one switch state so the firmware never sees a partial release.
            const QSignalBlocker block(button);
            button->held = false;
            button->setChecked(false);
            button->update();
            changed = true;
        }
    }
    return changed;
}

void
MidiPanel::releaseButtons()
{
    pressedKeys.clear();
    clearHolds();
    for (auto *button : buttons)
        button->setDown(false);
    // A held slider runs on until its release.
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(), QPointF(), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    for (QObject *slider : findChildren<QSlider *>())
        slider->event(&release);
    sendControls();
}

namespace {
const QColor silver("#d0d2d9"), black("#101116");

void
label(QPainter &p, QRect area, const QString &text, int size, bool italic = false, QColor color = QColor("#e6e8f1"))
{
    QFont font("Sans Serif");
    font.setPixelSize(size);
    font.setBold(true);
    font.setItalic(italic);
    p.setFont(font);
    p.setPen(color);
    const int width = p.fontMetrics().boundingRect(area, Qt::AlignCenter, text).width();
    if (width > area.width()) {
        p.save();
        p.translate(area.topLeft());
        p.scale(double(area.width()) / width, 1);
        p.drawText(QRect(0, 0, width, area.height()), Qt::AlignCenter, text);
        p.restore();
    } else
        p.drawText(area, Qt::AlignCenter, text);
}

void
lamp(QPainter &p, int leds, int x, int y, int bit, QColor color = QColor("#ff653f"))
{
    p.setPen(QPen(QColor("#090d12"), 2));
    p.setBrush(leds & (1 << bit) ? color : QColor("#302829"));
    p.drawRoundedRect(QRect(x, y, 24, 10), 3, 3);
}

void
jack(QPainter &p, int x, int y, int radius)
{
    p.setPen(QPen(QColor("#737680"), 2));
    p.setBrush(black);
    p.drawEllipse(QPoint(x, y), radius, radius);
    p.setPen(QPen(QColor("#373840"), radius / 4));
    p.drawEllipse(QPoint(x, y), radius * 2 / 3, radius * 2 / 3);
}

void
midiIn(QPainter &p, int x, int y, int radius)
{
    jack(p, x, y, radius);
    p.save();
    p.setPen(QPen(QColor("#35353d"), radius / 6, Qt::SolidLine, Qt::RoundCap));
    p.translate(x, y);
    p.rotate(-90);
    for (int i = 0; i < 5; ++i) {
        p.drawPoint(0, radius * 2 / 5);
        p.rotate(45);
    }
    p.restore();
}

void
slot(QPainter &p, QRect r, const char *name)
{
    p.fillRect(r, black);
    p.fillRect(r.adjusted(3, 3, -3, -r.height() / 2), QColor("#474952"));
    label(p, {r.left(), r.top() - 18, r.width(), 17}, name, 11);
}

void
keyboard(QPainter &p)
{
    p.fillRect(0, 367, 1240, 299, black);
    p.save();
    p.setOpacity(0.65);
    QLinearGradient key(0, 380, 0, 650);
    key.setColorAt(0, QColor("#93939a"));
    key.setColorAt(0.09, QColor("#eeeee9"));
    key.setColorAt(0.96, QColor("#faf9f5"));
    key.setColorAt(1, QColor("#aeaead"));
    for (int i = 0; i < 22; ++i)
        p.fillRect(120 + i * 49, 380, 47, 270, key);
    for (int i = 0; i < 21; ++i) {
        if (i % 7 == 2 || i % 7 == 6)
            continue;
        const int x = 155 + i * 49;
        p.fillRect(x, 380, 28, 168, black);
        p.fillRect(x + 3, 380, 22, 151, QColor("#292b32"));
    }
    slot(p, {16, 530, 87, 23}, "BENDER");
    p.restore();
    label(p, {5, 570, 110, 36}, MidiPanel::tr("Display only"), 12, false, silver);
}
} // namespace

void
MidiPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QSize panel = sizeHint();
    p.scale(width() / double(panel.width()), height() / double(panel.height()));

    if (MIDI_LCD_YAMAHA(type))
        paintMu(p);
    else if (type == MIDI_LCD_MT32_PANEL)
        paintMt32(p);
    else if (MIDI_LCD_SIMPLE(type))
        paintSimple(p);
    else if (MIDI_LCD_MODULE(type) || type == MIDI_LCD_JV880_PANEL)
        paintModules(p);
    else if (type == MIDI_LCD_SC8820 || type == MIDI_LCD_SC8850)
        paintUsbCanvas(p);
    else if (MIDI_LCD_SC88_PANEL(type) || type == MIDI_LCD_SC88VL)
        paintSc88(p);
    else
        paintSc55(p);
}

static void
drawYamahaLcd(QPainter &p, QRect target, const QImage &display)
{
    const QRect source(0, 0, display.width(), qMin(216, display.height()));
    const QRect pixels = p.deviceTransform().mapRect(target);
    // QPainter samples can miss whole LCD strokes below half size. Average the source pixels instead.
    if (pixels.width() * 2 < target.width()) {
        const auto lcd = display.copy(source).scaled(pixels.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        p.drawImage(target, lcd);
    } else
        p.drawImage(target, display, source);
}

static const char *const muVoices[] = {
    "001-008  PIANO", "009-016  TUNED PERC.", "017-024  ORGAN", "025-032  GUITAR",
    "033-040  BASS", "041-048  STRINGS", "049-056  ENSEMBLE", "057-064  BRASS",
    "065-072  REED", "073-080  PIPE", "081-088  SYNTH LEAD", "089-096  SYNTH PAD",
    "097-104  SYNTH EFFECTS", "105-112  ETHNIC", "113-120  PERCUSSIVE", "121-128  SOUND EFFECTS",
    "129  STANDARD", "130  ROOM", "131  ROCK", "132  ELECTRONIC",
    "133  ANALOG", "134  JAZZ", "135  BRUSH", "136  CLASSIC"
};

static void
paintMuSide(QPainter &p, QSize size, const QBrush &shell, QColor rim, QColor inset, QColor print)
{
    p.save();
    p.setWorldTransform(muSideTransform(size), true);
    p.setPen(QPen(rim, 2));
    p.setBrush(shell);
    p.drawRoundedRect(4, 1, 171, 586, 14, 14);
    p.fillRect(76, 2, 6, 584, rim);
    jack(p, 80, 115, 27);
    p.setPen(QPen(rim, 3));
    p.setBrush(inset);
    p.drawRoundedRect(43, 165, 44, 168, 12, 12);
    p.translate(80, 115);
    p.rotate(-90);
    label(p, {-53, -71, 106, 41}, "LINE OUT /\nPHONES", 16, false, print);
    label(p, {-216, -71, 163, 25}, "MIN   VOLUME   MAX", 16, false, print);
    p.restore();
}

void
MidiPanel::paintMu5(QPainter &p) const
{
    const QColor ink("#211f20"), pale("#f2eee4");
    const QColor trim("#c1b4a6");
    p.setPen(QPen(Qt::black, 4));
    p.setBrush(trim);
    p.drawRoundedRect(54, 32, 490, 300, 10, 10);
    label(p, {105, 40, 90, 33}, "PART", 17, false, ink);
    label(p, {195, 40, 95, 33}, "PGM#", 17, false, ink);
    label(p, {290, 40, 200, 33}, "VOICE NAME", 17, false, ink);
    p.fillRect(105, 80, 388, 207, ink);
    drawYamahaLcd(p, { 109, 84, 380, 199 }, display);
    for (int i = 0; i < 16; ++i)
        label(p, {112 + i * 23, 289, 23, 32}, QString::number(i + 1), 16, false, ink);
    label(p, {558, 26, 181, 60}, "YAMAHA", 42, false, pale);
    label(p, {774, 48, 192, 32}, "TONE GENERATOR", 19, false, pale);
    label(p, {970, 29, 124, 55}, "MU5", 45, true, pale);
    label(p, {1100, 35, 80, 45}, "GENERAL\nMIDI", 16, false, pale);
    p.fillRect(560, 104, 445, 24, trim);
    p.fillRect(1015, 104, 170, 24, trim);
    label(p, {560, 104, 125, 24}, "VOICE LIST", 16, false, ink);
    label(p, {1015, 104, 170, 24}, "DRUM VOICE LIST", 16, false, ink);
    QFont font("Sans Serif");
    font.setPixelSize(16);
    p.setFont(font);
    p.setPen(pale);
    for (int i = 0; i < 24; ++i)
        p.drawText(564 + i / 8 * 228, 149 + i % 8 * 20, muVoices[i]);
    label(p, {563, 313, 174, 34}, "←   PART   →", 19, false, pale);
    label(p, {765, 313, 170, 34}, "−   VALUE   +", 19, false, pale);
    label(p, {963, 313, 84, 34}, "MUTE", 18, false, pale);
    label(p, {1053, 313, 84, 34}, "EXIT", 18, false, pale);
    label(p, {45, 420, 154, 30}, "● SELECT ●", 16, false, pale);
    for (int x : { 473, 984 })
        label(p, {x, 494, 60, 48}, "C\n▼", 16, false, pale);
    label(p, {115, 643, 498, 34}, "······················ UTILITY ······················", 18, false, pale);
    label(p, {626, 643, 498, 34}, "···················· PART EDIT ····················", 18, false, pale);
}

void
MidiPanel::paintMu10(QPainter &p) const
{
    const int h = sizeHint().height();
    // Top and side views as in the MU10 owner's manual, page 8.
    const QColor plastic("#e8e6df"), shadow("#9b9992"), print("#22232b");
    QLinearGradient shell(0, 0, 0, h);
    shell.setColorAt(0, Qt::white);
    shell.setColorAt(.02, plastic);
    shell.setColorAt(.97, QColor("#d2d0c9"));
    shell.setColorAt(1, shadow);
    p.setPen(QPen(shadow, 2));
    p.setBrush(shell);
    p.drawRoundedRect(1, 1, 1060, h - 2, 14, 14);
    paintMuSide(p, sizeHint(), shell, shadow, plastic, print);

    QLinearGradient inset(0, 0, 0, 34);
    inset.setColorAt(0, shadow);
    inset.setColorAt(1, Qt::white);
    p.setPen(Qt::NoPen);
    p.setBrush(inset);
    p.drawChord(71, -30, 112, 66, 180 * 16, 180 * 16);

    QLinearGradient groove(0, 0, 0, 14);
    groove.setColorAt(0, shadow);
    groove.setColorAt(.25, QColor("#77756f"));
    groove.setColorAt(1, Qt::white);
    for (int i = 0; i < 6; ++i) {
        p.save();
        p.translate(0, 112 + i * 71);
        p.setBrush(groove);
        p.drawRoundedRect(-8, 0, 592, 14, 7, 7);
        p.translate(645, 7);
        const int radius = i == 5 ? 23 : 11;
        QLinearGradient recess(0, -radius, 0, radius);
        recess.setColorAt(0, QColor("#77756f"));
        recess.setColorAt(1, Qt::white);
        p.setBrush(recess);
        p.drawEllipse(QPoint(0, 0), radius, radius);
        p.restore();
    }
    QLinearGradient plate(607, 33, 759, 80);
    plate.setColorAt(0, QColor("#ac8971"));
    plate.setColorAt(.45, QColor("#e7c8a9"));
    plate.setColorAt(1, QColor("#b89679"));
    p.setPen(QPen(shadow, 2));
    p.setBrush(plate);
    p.drawRoundedRect(607, 33, 156, 47, 6, 6);
    label(p, {617, 33, 136, 47}, "YAMAHA", 33, false, print);
    label(p, {900, 32, 134, 45}, "MU10", 40, true, print);
    label(p, {900, 76, 134, 22}, "TONE GENERATOR", 16, false, print);
    label(p, {922, 508, 57, 49}, "GENERAL\nMIDI", 17, false, print);
    label(p, {985, 510, 54, 47}, "XG", 39, true, print);

    QRadialGradient lens(642, 471, 15);
    lens.setColorAt(0, leds & 1 ? QColor("#ffcc91") : QColor("#9f5559"));
    lens.setColorAt(.45, leds & 1 ? QColor("#ff3323") : QColor("#58151c"));
    lens.setColorAt(1, leds & 1 ? QColor("#e00e04") : QColor("#260b0e"));
    p.setPen(QPen(QColor("#4c2224"), 2));
    p.setBrush(lens);
    p.drawEllipse(QPoint(645, 474), 12, 12);
    label(p, {588, 504, 114, 26}, "POWER", 20, false, print);

    // Analog inputs are not emulated. Only the side volume slider controls output.
    for (int x : {810, 878}) {
        QLinearGradient channel(x - 15, 0, x + 15, 0);
        channel.setColorAt(0, shadow);
        channel.setColorAt(.17, plastic);
        channel.setColorAt(1, Qt::white);
        p.fillRect(x - 15, 1, 30, 297, channel);
        p.fillRect(x - 15, 480, 30, h - 481, channel);
        p.setPen(QPen(Qt::white, 3));
        p.setBrush(black);
        p.drawRoundedRect(x - 11, 318, 22, 139, 11, 11);
        p.setPen(QPen(QColor("#48484c"), 3));
        for (int y = 416; y < 450; y += 6)
            p.drawLine(x - 7, y, x + 7, y);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(shadow);
    for (int i = 0; i < 6; ++i)
        p.drawEllipse(QPoint(844, 345 + 18 * i), 7 - i, 7 - i);
    p.fillRect(751, 416, 30, 30, print);
    p.fillRect(908, 416, 30, 30, print);
    label(p, {751, 416, 30, 30}, "1", 23, false, plastic);
    label(p, {908, 416, 30, 30}, "2", 23, false, plastic);
    label(p, {943, 406, 96, 50}, "A/D INPUT\nVOLUME", 18, false, print);
}

void
MidiPanel::paintMu15(QPainter &p) const
{
    const int h = sizeHint().height();
    const QColor print("#192636");
    QLinearGradient shell(0, 0, 0, h);
    shell.setColorAt(0, Qt::white);
    shell.setColorAt(.05, QColor("#d9e1ea"));
    shell.setColorAt(.52, QColor("#c2cbd5"));
    shell.setColorAt(.61, QColor("#a1aab4"));
    shell.setColorAt(.62, QColor("#dce1e6"));
    shell.setColorAt(.97, QColor("#c3c9d0"));
    shell.setColorAt(1, QColor("#8b939b"));
    p.fillRect(QRect(QPoint(), sizeHint()), shell);
    for (int x : { 0, 1390 }) {
        QLinearGradient edge(x, 0, x + 58, 0);
        edge.setColorAt(0, QColor("#939da6"));
        edge.setColorAt(.35, Qt::white);
        edge.setColorAt(1, QColor("#afb8c1"));
        p.fillRect(x, 0, 58, h, edge);
    }
    QLinearGradient bezel(0, 48, 0, 403);
    bezel.setColorAt(0, QColor("#81b4e5"));
    bezel.setColorAt(1, QColor("#507cb0"));
    p.setBrush(bezel);
    p.setPen(QPen(print, 3));
    p.drawRoundedRect(76, 48, 554, 355, 10, 10);
    label(p, {141, 57, 72, 38}, "PART", 18, false, print);
    label(p, {213, 57, 110, 38}, "BANK/PGM#", 18, false, print);
    label(p, {323, 57, 238, 38}, "VOICE NAME", 18, false, print);
    p.fillRect(139, 109, 428, 242, print);
    drawYamahaLcd(p, { 143, 113, 420, 234 }, display);
    for (int i = 0; i < 16; ++i)
        label(p, {150 + i * 25, 354, 25, 39}, QString::number(i + 1), 18, false, print);
    label(p, {199, 444, 137, 44}, "VOLUME", 19, false, print);
    label(p, {652, 39, 218, 66}, "YAMAHA", 46, false, print);
    label(p, {942, 61, 232, 40}, "TONE GENERATOR", 23, false, print);
    label(p, {1179, 43, 176, 63}, "MU15", 53, true, print);
    label(p, {656, 107, 326, 38}, "XG Normal Voice Category", 22, true, print);
    label(p, {1120, 107, 106, 38}, "XG Bank", 22, true, print);
    p.fillRect(656, 145, 444, 3, print);
    p.fillRect(1120, 145, 232, 3, print);
    QFont font("Sans Serif");
    font.setPixelSize(16);
    font.setItalic(true);
    p.setFont(font);
    p.setPen(print);
    for (int i = 0; i < 16; ++i)
        p.drawText(656 + i / 8 * 226, 177 + i % 8 * 25, i == 1 ? "009-016  CHROM. PERC." : muVoices[i]);
    p.drawText(QRect(1120, 159, 239, 130), Qt::AlignLeft,
               "000-101  Normal voice\nSF           SFX\n126         SFX kit\n127         Drum kit");
    label(p, {1190, 305, 82, 45}, "MIDI", 28, false, print);
    label(p, {1280, 305, 75, 45}, "XG", 37, true, print);
    label(p, {650, 374, 158, 39}, "←  PART  →", 21, false, print);
    label(p, {850, 374, 215, 39}, "NO −  VALUE  + YES", 20, false, print);
    label(p, {1080, 374, 114, 39}, "XG BANK", 19, false, print);
    label(p, {1198, 374, 114, 39}, "PLAY/EDIT", 19, false, print);
    for (int x : mu15Centers) {
        p.setPen(QPen(QColor("#949fa9"), 3));
        p.setBrush(QColor("#bac3cc"));
        p.drawRoundedRect(x - 48, 415, 96, 96, 46, 46);
    }
    for (int x : { 561, 1135 })
        label(p, {x, 603, 54, 54}, "C\n▼", 17, false, print);
    const char *groups[] = { "VARIATION", "CHORUS", "REVERB", "VIBRATO", "EG", "FILTER" };
    const int start[] = { 1, 4, 6, 8, 11, 13, 15 };
    for (int i = 0; i < 6; ++i) {
        const int x = 145 + start[i] * 82;
        const int width = (start[i + 1] - start[i]) * 82 - 16;
        p.fillRect(x, 761, width, 2, print);
        label(p, {x, 764, width, 33}, groups[i], 19, false, print);
    }
}

void
MidiPanel::paintMu(QPainter &p) const
{
    const bool rack = type == MIDI_LCD_MU100R;
    const QColor ink("#211f20"), pale("#f2eee4");
    const int h = sizeHint().height();
    QLinearGradient body(0, 0, 0, h);
    body.setColorAt(0, QColor("#45454b"));
    body.setColorAt(.05, QColor("#292932"));
    body.setColorAt(.9, QColor("#1a1a20"));
    body.setColorAt(1, QColor("#08090b"));
    p.fillRect(QRect(QPoint(), sizeHint()), body);
    if (type == MIDI_LCD_MU5) {
        paintMuSide(p, sizeHint(), body, QColor("#0b0b10"), QColor("#414149"), pale);
        return paintMu5(p);
    }
    if (type == MIDI_LCD_MU10)
        return paintMu10(p);
    if (type == MIDI_LCD_MU15)
        return paintMu15(p);
    auto text = [&](QRect rect, const QString &s, int size, QColor color) {
        label(p, rect, s, size, false, color);
    };
    if (type == MIDI_LCD_FB01) {
        p.fillRect(17, 18, 1206, 210, QColor("#09090e"));
        text({44, 36, 156, 44}, "YAMAHA", 32, pale);
        text({208, 47, 243, 30}, "FM SOUND GENERATOR", 19, pale);
        text({455, 36, 130, 44}, "FB-01", 35, pale);
        drawYamahaLcd(p, { 128, 99, 456, 80 }, display);
        text({21, 196, 108, 22}, "VOLUME", 15, silver);
        return;
    }
    auto indicator = [&](int x, int y, bool on) {
        QRadialGradient lens(x - 3, y - 4, 14);
        lens.setColorAt(0, on ? "#ffbf93" : "#915354");
        lens.setColorAt(.45, on ? "#ff3323" : "#54181c");
        lens.setColorAt(1, on ? "#cf140d" : "#270f13");
        p.setBrush(lens);
        p.setPen(QPen(black, 4));
        p.drawEllipse(QPoint(x, y), 11, 11);
    };
    // Analog inputs are not emulated. Their level knobs stay at minimum.
    auto inputKnob = [&](int x, int y) {
        QRadialGradient cap(x - 7, y - 12, 40);
        cap.setColorAt(0, "#56565b");
        cap.setColorAt(1, "#111115");
        p.setPen(QPen(black, 3));
        p.setBrush(cap);
        p.drawEllipse(QPoint(x, y), 29, 29);
        p.setPen(QPen(silver, 3));
        p.drawLine(x - 8, y + 14, x - 13, y + 23);
    };
    if (type == MIDI_LCD_TG100) {
        p.fillRect(791, 0, 7, h, black);
        text({19, 12, 128, 35}, "YAMAHA", 26, pale);
        label(p, {154, 8, 137, 42}, "TG100", 35, true, pale);
        text({297, 20, 196, 25}, "TONE GENERATOR", 18, pale);
        text({29, 65, 90, 25}, "POWER", 17, pale);
        p.setPen(QPen(black, 5));
        p.setBrush(QColor("#45454a"));
        p.drawEllipse(QPoint(74, 129), 32, 32);
        text({19, 171, 110, 22}, "ON / OFF", 14, pale);
        p.setPen(QPen(black, 4));
        p.setBrush(QColor("#393a42"));
        p.drawRoundedRect(144, 57, 370, 116, 14, 14);
        p.fillRect(152, 76, 354, 92, black);
        drawYamahaLcd(p, { 158, 82, 342, 64 }, display);
        for (int i = 0; i < 16; ++i) {
            const int x = 164 + i * 21;
            p.fillRect(x, 151, 15, 11, QColor("#493031"));
            text({x - 3, 174, 21, 22}, QString::number(i + 1), 15, pale);
        }
        text({150, 198, 142, 24}, "MD  CH  BK  PC#", 15, pale);
        text({304, 198, 200, 24}, "VOICE NAME", 15, pale);
        for (auto *button : buttons) {
            const auto rect = button->sw.rect;
            text({rect.x() - 14, rect.y() - 26, 84, 26}, button->accessibleName(), 16, pale);
        }
        text({675, 35, 44, 26}, "–SYS–", 13, silver);
        text({811, 21, 80, 24}, "PEAK", 16, pale);
        indicator(851, 59, false);
        text({811, 78, 80, 22}, "INPUT", 16, pale);
        inputKnob(851, 133);
        text({886, 123, 93, 23}, "AUDIO IN", 16, pale);
        jack(p, 932, 184, 31);
        text({967, 14, 184, 30}, "MASTER VOLUME", 18, pale);
        text({1149, 23, 77, 44}, "GENERAL\nMIDI", 16, pale);
        text({1142, 123, 91, 23}, "PHONES", 16, pale);
        jack(p, 1187, 184, 31);
        return;
    }
    if (type == MIDI_LCD_MU90B || type == MIDI_LCD_MU100B) {
        const bool mu100 = type == MIDI_LCD_MU100B;
        text({22, 8, 157, 42}, "YAMAHA", 33, pale);
        jack(p, 79, 96, 31);
        text({111, 56, 59, 42}, "A/D\nINPUT", 15, pale);
        inputKnob(197, 96);
        text({32, 137, 94, 22}, "PHONES", 16, pale);
        jack(p, 79, 195, 21);
        text({139, 137, 116, 22}, "POWER/VOL", 16, pale);
        text({138, 226, 118, 17}, "PUSH ON/OFF", 12, silver);
        indicator(278, 195, isEnabled());
        text({340, 132, 102, 25}, "MIDI", 18, pale);
        text({341, 158, 38, 22}, "A", 16, pale);
        text({403, 158, 38, 22}, "B", 16, pale);
        indicator(360, 195, leds & 1);
        indicator(422, 195, false); // 86Box feeds only MIDI IN A.
        if (mu100)
            for (int x = 480; x < 850; x += 8)
                for (int y : { 39, 47 })
                    p.fillRect(x, y, 4, 4, silver);
        text({867, 30, 176, 30}, "TONE GENERATOR", 18, pale);
        label(p, {1048, 17, 168, 47}, modelName(), 39, true, pale);
        for (int y : { 149, 194 }) {
            p.fillRect(472, y, 768, 9, black);
            p.fillRect(472, y + 8, 768, 3, QColor("#454854"));
        }
        text({mu100 ? 995 : 1075, 159, 72, 34}, "GENERAL\nMIDI", 14, silver);
        label(p, {mu100 ? 1073 : 1153, 159, 65, 34}, "XG", 32, true, silver);
        if (mu100)
            text({1142, 159, 76, 34}, "Plug-in\nSYSTEM", 14, silver);
        return;
    }
    const QRect screen = rack ? QRect(381, 23, 322, 98) : QRect(297, 42, 525, 158);
    if (rack) {
        for (int x : {21, 1219})
            for (int y : {24, 132})
                jack(p, x, y, 10);
        text({38, 9, 102, 28}, "YAMAHA", 21, pale);
        text({145, 5, 115, 32}, modelName(), 27, QColor("#e68883"));
        text({261, 10, 110, 24}, "TONE GENERATOR", 11, pale);
        jack(p, 78, 87, 22);
        text({42, 120, 72, 19}, "PHONES", 11, pale);
        text({112, 120, 76, 19}, "VOLUME", 11, pale);
        jack(p, 222, 87, 21);
        jack(p, 273, 87, 21);
        jack(p, 334, 87, 23);
        text({190, 120, 176, 19}, "A/D INPUT  1   •   2     LEVEL", 11, pale);
        text({1041, 6, 94, 20}, "VALUE", 12, pale);
        p.fillRect(1156, 44, 39, 67, QColor("#08080a"));
        p.fillRect(1160, 49, 31, 48, QColor("#34343a"));
        text({1146, 118, 60, 19}, "POWER", 10, pale);
    } else {
        QLinearGradient trim(0, 12, 0, h);
        trim.setColorAt(0, QColor("#ede1c3"));
        trim.setColorAt(.55, QColor("#cbbc9d"));
        trim.setColorAt(1, QColor("#a89677"));
        p.setPen(QPen(QColor("#100f11"), 3));
        p.setBrush(trim);
        p.drawRoundedRect(QRect(251, 8, 771, 229), 10, 10);
        text({17, 6, 154, 42}, "YAMAHA", 35, pale);
        jack(p, 67, 96, 31);
        jack(p, 67, 190, 23);
        jack(p, 181, 96, 26);
        text({88, 50, 76, 40}, "A/D\nINPUT", 15, pale);
        text({22, 139, 90, 22}, "PHONES", 15, pale);
        text({126, 139, 113, 22}, "POWER/VOL", 15, pale);
        text({119, 220, 127, 16}, "PUSH ON/OFF", 10, pale);
        if (type == MIDI_LCD_MU50) {
            text({480, 9, 150, 32}, modelName(), 29, ink);
            text({630, 16, 192, 19}, "TONE GENERATOR", 15, ink);
        } else {
            text({295, 9, 158, 32}, modelName(), 29, ink);
            p.fillRect(461, 17, 361, 18, QColor("#982e37"));
            text({464, 16, 196, 19}, "TONE GENERATOR", 15, pale);
            for (int i = 0; i < 25; ++i)
                p.fillRect(665 + i * 6, 23, 3, 5, QColor("#e2ba9f"));
        }
    }
    const QColor print = rack ? pale : ink;
    const char *legends[] = {"PART", "MIDI", "BANK/PGM#", "VOL", "EXP", "PAN", "REV", "CHO", "VAR", "KEY"};
    const int centers[] = {50, 148, 244, 340, 400, 465, 536, 594, 652, 735};
    for (int i = 0; i < 10; ++i) {
        // A legend may be as wide as the gap to its nearer neighbour; label() squeezes the rest.
        const int gap = qMin(i ? centers[i] - centers[i - 1] : 96, i < 9 ? centers[i + 1] - centers[i] : 96);
        const int width = gap * screen.width() / 800 - 2;
        text({screen.x() + centers[i] * screen.width() / 800 - width / 2, screen.bottom() + 3, width, rack ? 18 : 26},
             legends[i], rack ? 9 : 14, print);
    }
    const int right = screen.right() + 4;
    text({right, screen.y(), rack ? 48 : 65, 27}, "GENERAL\nMIDI", rack ? 9 : 12, print);
    label(p, {right, screen.y() + 24, rack ? 48 : 65, 31}, "XG", rack ? 22 : 29, true, print);
    // The MU50 lights both C/M and DOC for PERFORM.
    const bool doc = type == MIDI_LCD_MU50;
    const char *modes[] = {"XG", "TG300B", "C/M", doc ? "DOC" : "PERFORM", "PERFORM"};
    for (int i = 0; i < (doc ? 5 : 4); ++i)
        text({right, screen.y() + (151 + 24 * i) * screen.height() / 240 - 8, rack ? 48 : 65, 16},
             modes[i], rack ? 9 : 12, print);
    p.fillRect(screen.adjusted(-4, -4, 4, 4), QColor("#242327"));
    p.drawImage(screen, display);
    for (auto *button : buttons) {
        const auto &sw = button->sw;
        if (sw.arrow > 0)
            continue;
        const int width = sw.arrow ? (rack ? 84 : 104) : (rack ? 48 : 60);
        const int x = sw.rect.center().x() + (sw.arrow ? (rack ? 23 : 29) : 0);
        const QString name = sw.arrow ? QStringLiteral("−  %1  +").arg(sw.label) : QString::fromLatin1(sw.label);
        text({x - width / 2, sw.rect.y() - (rack ? 16 : 19), width, rack ? 16 : 19},
             name, rack ? 10 : 14, sw.led >= 0 ? print : pale);
    }
}

void
MidiPanel::paintMt32(QPainter &p) const
{
    QLinearGradient face(0, 0, 0, 240);
    face.setColorAt(0, QColor("#515154"));
    face.setColorAt(0.06, QColor("#343437"));
    face.setColorAt(0.95, QColor("#222327"));
    face.setColorAt(1, QColor("#101114"));
    p.fillRect(QRect(0, 0, 1240, 240), face);
    p.setBrush(QColor("#18191d"));
    p.setPen(QPen(QColor("#101115"), 3));
    p.drawRoundedRect(QRect(35, 19, 452, 199), 10, 10);
    label(p, { 55, 40, 125, 45 }, "Roland", 32);
    label(p, { 182, 46, 135, 17 }, "MULTI TIMBRE", 15);
    label(p, { 182, 64, 135, 17 }, "SOUND MODULE", 15);
    label(p, { 330, 40, 142, 45 }, "MT-32", 35, true);
    p.fillRect(55, 107, 320, 62, QColor("#07080b"));
    p.drawImage(QRect(62, 115, 306, 46), display);
    label(p, { 380, 107, 100, 20 }, "MIDI", 14);
    label(p, { 380, 124, 100, 20 }, "MESSAGE", 14);
    p.setPen(QPen(QColor("#101115"), 2));
    p.setBrush(leds ? QColor("#ff5037") : QColor("#492021"));
    p.drawRoundedRect(QRect(418, 153, 24, 9), 3, 3);
    label(p, { 532, 30, 183, 24 }, "PART", 16);
    for (const auto &sw : mt32Switches) {
        const bool part = sw.bit <= MT32_PART3 || (sw.bit >= MT32_PART4 && sw.bit <= MT32_RHYTHM);
        const auto color = sw.bit == MT32_GROUP || sw.bit == MT32_SOUND ? QColor("#8dc9ff") : QColor("#ebebec");
        label(p, {sw.rect.center().x() - sw.rect.width() / 2 - 10,
               part ? sw.rect.bottom() : sw.rect.y() - 23, sw.rect.width() + 20, 22},
              QString::fromLatin1(sw.label), part && sw.bit != MT32_RHYTHM ? 17 : 14, false, color);
    }
    label(p, { 1028, 30, 176, 24 }, "SELECT / VOLUME", 16);
    p.translate(1116, 124);
    p.rotate(-150);
    p.setPen(QPen(QColor("#d6d9e1"), 2));
    for (int i = 0; i <= 30; i++) {
        p.drawLine(0, -67, 0, i % 5 ? -70 : -74);
        p.rotate(10);
    }
}

void
MidiPanel::paintSimple(QPainter &p) const
{
    const bool st = type == MIDI_LCD_SC55ST;
    const int h = sizeHint().height();
    QLinearGradient body(0, 0, 0, h);
    body.setColorAt(0, st ? QColor("#51525a") : QColor("#eeeae1"));
    body.setColorAt(0.08, st ? QColor("#292933") : QColor("#ccc9bf"));
    body.setColorAt(1, st ? black : QColor("#a19e98"));
    p.fillRect(0, 0, 1240, h, body);
    if (st) {
        p.fillRect(885, 0, 4, h, black);
        label(p, {675, 9, 200, 47}, "Roland", 37);
        label(p, {296, 125, 560, 60}, "SOUND Canvas   SC-55ST", 36, true);
        slot(p, {53, 120, 80, 30}, "POWER");
        label(p, {147, 95, 92, 25}, "SIGNAL", 16);
        lamp(p, leds, 181, 128, 0);
        label(p, {920, 22, 170, 29}, "VOLUME", 18);
        label(p, {1082, 25, 110, 25}, "PHONES", 16);
        jack(p, 1137, 112, 27);
    } else {
        // CM service readouts remain available in LCD-only mode.
        const int y = h * 2 / 3;
        p.fillRect(0, y, 1240, 7, QColor("#605f5a"));
        label(p, {38, 18, 347, 41}, "Roland  " + modelName(), 33, false, black);
        const char *engine = type == MIDI_LCD_CM64 ? "LA / PCM" : type == MIDI_LCD_CM32P ? "PCM" : "LA";
        label(p, {37, 60, 348, 23}, QString(engine) + " SOUND MODULE", 16, false, black);
        label(p, {526, y - 38, 94, 25}, "VOLUME", 15, false, black);
        if (type == MIDI_LCD_CM32P || type == MIDI_LCD_CM64) {
            label(p, {638, y - 76, 222, 25}, "MEMORY CARD", 16, false, black);
            p.fillRect(632, y - 46, 235, 13, black);
        }
        label(p, {875, y - 53, 159, 21}, "MIDI MESSAGE", 15, false, black);
        lamp(p, leds, 942, y - 11, 0);
        label(p, {1030, y - 53, 104, 21}, "POWER", 15, false, black);
        p.fillRect(1072, y - 11, 21, 11, isEnabled() ? QColor("#b1fe97") : black);
        p.fillRect(1135, y + 14, 63, 21, QColor("#555352"));
    }
}

void
MidiPanel::paintModules(QPainter &p) const
{
    const bool mv = type == MIDI_LCD_MV30;
    const bool pro = type == MIDI_LCD_PROE;
    const bool small = type == MIDI_LCD_SC880 || type == MIDI_LCD_JV880_PANEL;
    const int h = sizeHint().height();
    QLinearGradient face(0, 0, 0, h);
    face.setColorAt(0, pro ? QColor("#d1cdbd") : QColor("#53555d"));
    face.setColorAt(0.06, pro ? QColor("#aaa798") : QColor("#292b33"));
    face.setColorAt(1, pro ? QColor("#797669") : QColor("#16171d"));
    p.fillRect(0, 0, 1240, h, face);
    QRect screen;
    if (mv) {
        label(p, {18, 28, 246, 52}, "Roland", 44);
        label(p, {250, 28, 470, 52}, "MUSIC PRODUCTION SYSTEM   MV-30", 21, true);
        label(p, {967, 12, 247, 45}, "STUDIO M", 31, true);
        label(p, {26, 111, 108, 26}, "VOLUME", 16);
        screen = {158, 110, 568, 152};
        p.fillRect(144, 363, 598, 366, QColor("#1a1b22"));
        for (int i = 0; i < 8; ++i) {
            const QRect track = sliderRect(i);
            const int x = track.center().x();
            label(p, {x - 35, track.bottom() + 1, 71, 29}, QString::number(i + 1), 19);
            for (int j = 0; j <= 10; ++j)
                p.fillRect(x - 28, track.top() + 7 + 21 * j, 55, 2, QColor("#464650"));
        }
        label(p, {749, 677, 229, 40}, "VALUE", 20);
        p.fillRect(16, 746, 1208, 2, silver);
        p.fillRect(678, 837, 163, 4, QColor("#da5952"));
    } else if (pro) {
        keyboard(p);
        label(p, {121, 44, 240, 42}, "Roland PRO-E", 29, false, black);
        label(p, {122, 91, 236, 24}, "INTELLIGENT ARRANGER", 15, false, black);
        label(p, {10, 19, 116, 24}, "MASTER VOL", 14, false, black);
        label(p, {644, 19, 116, 24}, "VALUE", 14, false, black);
        screen = {369, 65, 264, 50};
        for (int i = 0; i < 4; ++i)
            lamp(p, leds, 812 + i * 45, 96, 11 + i);
        label(p, {777, 60, 228, 25}, "ARRANGER", 16, false, black);
    } else {
        for (int x : {21, 1219}) {
            p.fillRect(x - 2, 0, 4, h, black);
            for (int y : {23, h - 23})
                jack(p, x, y, 9);
        }
        const QColor accent = type == MIDI_LCD_JV880_PANEL ? QColor("#ca6282") :
                              type == MIDI_LCD_XV3080 ? QColor("#6797a4") : QColor("#846e51");
        p.fillRect(40, h - 10, 1160, 2, accent);
        label(p, {36, 3, 235, 29}, "Roland  " + modelName(), 21);
        slot(p, {1147, type == MIDI_LCD_XV3080 ? 199 : h / 2 - 4, 48, 35}, "POWER");
        const int x = small ? 125 : 96;
        label(p, {x - 43, small ? 34 : 30, 86, 21}, "VOLUME", 13);
        jack(p, small ? 61 : x, small ? 100 : 184, 16);
        label(p, {small ? 33 : 54, small ? 68 : 208, small ? 56 : 84, 17}, "PHONES", 11);
        if (small)
            label(p, {75, 135, 101, 19}, "PUSH PREVIEW", 11);
        if (type == MIDI_LCD_JV1080)
            label(p, {41, 126, 110, 19}, "PUSH PREVIEW", 11);
        switch (type) {
            case MIDI_LCD_SC880:
                screen = {181, 47, 270, 84};
                label(p, {628, 19, 120, 20}, "VALUE", 13);
                label(p, {746, 6, 362, 24}, "64 VOICE SYNTHESIZER MODULE   &   MULTI-FX", 13);
                break;
            case MIDI_LCD_JV880_PANEL:
                screen = {180, 61, 306, 42};
                label(p, {501, 6, 94, 25}, "DATA", 14);
                slot(p, {950, 52, 175, 23}, "PCM CARD");
                slot(p, {950, 112, 175, 23}, "DATA CARD");
                break;
            case MIDI_LCD_JV2080:
                screen = {164, 47, 488, 121};
                label(p, {690, 1, 120, 19}, "VALUE", 12);
                p.fillRect(1108, 32, 15, 209, black);
                break;
            case MIDI_LCD_JV1080:
                screen = {166, 71, 453, 34};
                label(p, {655, 2, 130, 20}, "VALUE", 12);
                label(p, {208, 120, 424, 22}, "PART SWITCH   /   SELECT", 12);
                p.fillRect(208, 180, 424, 52, QColor("#17171d"));
                label(p, {208, 234, 424, 22}, "PATCH (RHYTHM)    /    PERFORMANCE (GM)    /    SYSTEM", 11);
                slot(p, {1006, 170, 123, 19}, "PCM CARD");
                slot(p, {1006, 226, 123, 19}, "DATA CARD");
                break;
            case MIDI_LCD_XV3080:
                screen = {174, 69, 452, 34};
                label(p, {644, 5, 94, 20}, "VALUE", 13);
                label(p, {790, 6, 179, 21}, "MODE", 12);
                label(p, {970, 6, 179, 21}, "SOUND LIBRARY", 12);
                label(p, {790, 152, 180, 19}, "TONE SWITCH", 11);
                label(p, {970, 152, 180, 19}, "TONE SELECT", 11);
                slot(p, {1010, 211, 120, 22}, "MEMORY CARD");
                break;
        }
    }
    p.fillRect(screen.adjusted(-10, -10, 10, 10), black);
    p.drawImage(screen, display);
    for (auto *button : buttons) {
        if (button->parentWidget() != this)
            continue;
        const auto &sw = button->sw;
        const QRect r = sw.rect;
        if (sw.arrow > 0)
            continue;
        if (QLatin1String(sw.label).contains('\n')) {
            label(p, {r.x(), r.bottom() + 3, r.width(), 52}, sw.label, 10);
            continue;
        }
        label(p, {r.x(), r.y() - 18, sw.arrow ? 2 * r.width() : r.width(), 17}, sw.label,
              small || r.width() < 60 ? 10 : mv || pro ? 12 : 11, false, pro ? black : silver);
    }
}

void
MidiPanel::paintUsbCanvas(QPainter &p) const
{
    const bool compact = type == MIDI_LCD_SC8820;
    const int h = sizeHint().height();
    const QColor ink("#18191e");
    QLinearGradient face(0, 0, 0, h);
    face.setColorAt(0, QColor("#f6f6f4"));
    face.setColorAt(0.05, QColor("#cecece"));
    face.setColorAt(0.65, QColor("#a3a4a7"));
    face.setColorAt(1, QColor("#74767b"));
    p.fillRect(0, 0, 1240, h, face);
    QPainterPath seam;
    if (compact) {
        seam.moveTo(0, 155);
        seam.quadTo(620, 211, 1240, 155);
    } else {
        seam.moveTo(0, 337);
        seam.cubicTo(610, 435, 714, 308, 1240, 337);
    }
    p.setPen(QPen(QColor("#dedede"), 4));
    p.drawPath(seam.translated(0, 4));
    p.setPen(QPen(QColor("#49494d"), 4));
    p.drawPath(seam);
    const QPoint phones = compact ? QPoint(1075, 110) : QPoint(91, 404);
    p.setPen(QPen(QColor("#53545a"), 3));
    p.setBrush(face);
    p.drawEllipse(phones, 27, 27);
    p.setBrush(ink);
    p.drawEllipse(phones, 18, 18);
    label(p, compact ? QRect(1025, 37, 100, 24) : QRect(41, 437, 100, 24), "PHONES", 15, false, ink);
    label(p, compact ? QRect(28, 41, 204, 48) : QRect(0, 10, 182, 42), "Roland ED", compact ? 33 : 28, false, ink);
    if (compact) {
        label(p, {32, 92, 170, 38}, modelName(), 29, true, ink);
        label(p, {225, 59, 130, 26}, "INST MAP", 19, false, ink);
        label(p, {880, 20, 148, 25}, "VOLUME", 20, false, ink);
        label(p, {880, 44, 148, 20}, "PREVIEW (PUSH)", 14, false, ink);
        p.setPen(QPen(QColor("#626368"), 4));
        p.setBrush(QColor("#131518"));
        p.drawRoundedRect(QRect(361, 22, 518, 142), 8, 8);
        label(p, {379, 45, 100, 24}, "POWER", 17);
        label(p, {487, 45, 90, 24}, "USB", 17);
        lamp(p, leds, 417, 84, 10, QColor("#8aff90"));
        lamp(p, leds, 520, 84, 9, QColor("#8aff90"));
        label(p, {370, 110, 226, 40}, "SOUND Canvas", 24, true);
        label(p, {603, 43, 88, 26}, "PART A", 17);
        label(p, {603, 92, 88, 26}, "PART B", 17);
        const char *maps[] = {"55", "88", "88Pro", "8820"};
        for (int i = 0; i < 4; ++i) {
            const int x = 712 + i * 42;
            for (int row = 0; row < 2; ++row) {
                p.setPen(Qt::NoPen);
                p.setBrush(leds & (1 << (i + row * 4)) ? QColor("#ff6739") : QColor("#49332f"));
                for (int dot = 0; dot < 9; ++dot)
                    p.drawEllipse(QPoint(x + dot % 3 * 12, 46 + row * 49 + dot / 3 * 10), 3, 3);
            }
            label(p, {x - 9, 121, 42, 20}, maps[i], 13, true);
        }
        label(p, {602, 121, 91, 20}, "INST MAP", 13);
        p.fillRect(606, 143, 254, 2, leds & 0x100 ? QColor("#8aff90") : QColor("#595959"));
        return;
    }

    label(p, {0, 54, 182, 22}, "POWER", 16, false, ink);
    p.fillRect(43, 82, 96, 27, ink);
    p.fillRect(48, 86, 86, 16, QColor("#53545a"));
    label(p, {0, 126, 182, 26}, "VOLUME", 17, false, ink);
    label(p, {0, 249, 182, 43}, "(PUSH)\nPREVIEW", 15, false, ink);
    label(p, {840, 0, 387, 36}, "SOUND Canvas SC-8850", 26, true, ink);
    label(p, {1030, 45, 140, 22}, "VALUE", 16, false, ink);
    label(p, {927, 434, 290, 42}, "GM2    GS    USB", 25, true, ink);

    QPainterPath glass;
    glass.moveTo(185, 279);
    glass.lineTo(185, 48);
    glass.lineTo(676, 48);
    glass.lineTo(676, 279);
    glass.quadTo(430, 302, 185, 279);
    p.setPen(QPen(QColor("#545458"), 3));
    p.setBrush(QColor("#101014"));
    p.drawPath(glass);
    p.drawImage(QRect(224, 88, 350, 140), display);
    label(p, {224, 57, 142, 28}, "PART   VAR.   INST", 14);
    label(p, {579, 116, 46, 20}, "EFX", 13);
    const char *maps[] = {"SC-8850", "SC-88Pro", "SC-88", "SC-55"};
    for (int i = 0; i < 4; ++i) {
        label(p, {579, 137 + i * 17, 12, 17}, "‹", 13);
        p.drawText(QRect(594, 137 + i * 17, 80, 17), Qt::AlignVCenter, maps[i]);
    }
    for (int i = 0; i < 5; ++i) {
        const auto &sw = sc8850Switches[14 + i];
        const int x = sw.rect.center().x();
        p.fillRect(x, 232, 1, 12, QColor("#eeeeee"));
        label(p, {x - 40, 245, 80, 37}, i == 4 ? "INST\nMAP" : sw.label, 15);
    }
    for (int y : {96, 148, 200}) {
        QLinearGradient groove(0, y - 15, 0, y + 15);
        groove.setColorAt(0, QColor("#525256"));
        groove.setColorAt(1, QColor("#ededec"));
        p.setBrush(groove);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRect(704, y - 15, 536, 30), 15, 15);
    }
    p.setPen(QPen(ink, 1));
    for (int x : {755, 852}) {
        p.drawLine(x, 53, x, 47);
        p.drawLine(x, 47, x + 26, 47);
        p.drawLine(x + 71, 47, x + 97, 47);
        p.drawLine(x + 97, 47, x + 97, 53);
    }
    label(p, {755, 37, 97, 20}, "UTIL", 13, false, ink);
    label(p, {852, 37, 97, 20}, "ALL", 13, false, ink);
    label(p, {852, 58, 97, 20}, "PART", 15, false, ink);
    for (const auto &sw : sc8850Switches) {
        if (sw.bit >= 14 || sw.bit == 1 || sw.bit == 2)
            continue;
        label(p, {sw.rect.center().x() - 48, sw.rect.y() - 19, 96, 17}, QString::fromLatin1(sw.label), 14, false, ink);
    }
}

void
MidiPanel::paintSc88(QPainter &p) const
{
    const bool pro = type == MIDI_LCD_SC88PRO;
    const QColor ink("#c4c4c8"), orange("#eb8a30"), dark("#15151c");
    QLinearGradient body(0, 0, 0, 248);
    body.setColorAt(0, QColor("#777986"));
    body.setColorAt(0.045, QColor("#34343e"));
    body.setColorAt(0.95, QColor("#24242c"));
    body.setColorAt(1, QColor("#0d0d12"));
    p.fillRect(0, 0, 1240, 248, body);
    p.fillRect(778, 4, 126, 236, dark);
    label(p, {23, 9, 118, 24}, "POWER", 17, false, ink);
    if (type != MIDI_LCD_SC88VL)
        p.fillRect(30, 35, 105, 26, black);
    label(p, {141, 9, 118, 24}, "VOLUME", 17, false, ink);
    if (type != MIDI_LCD_SC88VL)
        label(p, {130, 122, 140, 20}, "PREVIEW (PUSH)", 14, false, ink);
    midiIn(p, 87, 163, 50);
    jack(p, 207, 176, 25);
    label(p, {19, 216, 136, 24}, "MIDI IN B", 17, false, ink);
    label(p, {157, 216, 100, 24}, "PHONES", 17, false, ink);
    label(p, {602, 3, 147, 37}, "Roland", 32, false, ink);
    label(p, {316, 19, 62, 21}, "PART", 13, false, ink);
    label(p, {381, 19, 133, 21}, "INSTRUMENT", 13, false, ink);
    p.fillRect(302, 42, 449, 163, QColor("#62616a"));
    p.fillRect(302, 42, 449, 160, dark);
    p.drawImage(QRect(310, 46, 433, 155), display);
    label(p, {318, 205, 70, 21}, "DELAY", 13, false, ink);
    label(p, {482, 205, 240, 21}, "PART", 13, false, ink);
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    const QPoint up[] = {{811, 120}, {825, 120}, {818, 109}};
    const QPoint down[] = {{811, 224}, {825, 224}, {818, 235}};
    p.drawPolygon(up, 3);
    p.drawPolygon(down, 3);
    const char *column[] = { "ALL", "MUTE", "SC-55\nMAP", pro ? "SC-88\nMAP" : "EQ" };
    for (int i = 0; i < 4; ++i) {
        label(p, {782, 26 + 52 * i, 72, 41}, column[i], 15, false, ink);
        const int y = 31 + 52 * i;
        QLinearGradient groove(0, y, 0, y + 34);
        groove.setColorAt(0, dark);
        groove.setColorAt(0.85, QColor("#51525e"));
        groove.setColorAt(1, QColor("#797987"));
        p.setPen(Qt::NoPen);
        p.setBrush(groove);
        p.drawRoundedRect(QRect(912, y, 320, 34), 16, 16);
    }
    for (auto *button : buttons) {
        const auto &sw = button->sw;
        if (sw.arrow < 0 && sw.bit < 24)
            label(p, {sw.rect.center().x() - 30, sw.rect.y() - 21, 122, 19}, sw.label, 14, false, ink);
    }
    label(p, {928, 219, 122, 21}, "DELAY", 13, false, ink);

    if (type == MIDI_LCD_SC88VL) {
        p.fillRect(0, 248, 1240, 32, QColor("#34394c"));
        label(p, {16, 248, 310, 31}, "SOUND Canvas   SC-88VL", 22, true);
        return;
    }
    QLinearGradient lower(0, 248, 0, 374);
    lower.setColorAt(0, QColor("#595966"));
    lower.setColorAt(0.06, QColor("#30303a"));
    lower.setColorAt(1, QColor("#1c1c23"));
    p.fillRect(0, 248, 1240, 126, lower);
    label(p, {30, 275, 114, 29}, "GM   GS", 21, true, ink);
    label(p, {30, 322, 247, 45}, "SOUND Canvas", 30, true, ink);
    label(p, {280, 322, 174, 45}, pro ? "SC-88 Pro" : "SC-88", 30, true, pro ? orange : ink);
    label(p, {607, 285, 66, 38}, "USER\nINST", 14, false, ink);
    label(p, {673, 302, 66, 21}, "SELECT", 14, false, ink);
    if (pro) {
        p.fillRect(580, 361, 624, 3, orange);
        p.fillRect(580, 348, 3, 15, orange);
        p.setPen(QPen(QColor("#090910"), 2));
        const QColor efx[] = {dark, QColor("#89ee97"), QColor("#ff653f"), orange};
        p.setBrush(efx[(leds >> 7) & 3]);
        p.drawEllipse(QPoint(582, 336), 10, 10);
        p.fillRect(609, 354, 128, 17, orange);
        label(p, {609, 354, 128, 17}, "EFX   ON/OFF", 13, false, dark);
    }
    const char *rows[][3] = {
        {"VIB RATE", "VIB DEPTH", "VIB DELAY"},
        {"", "CUTOFF", "RESONANCE"},
        {"ATTACK", "DECAY", "RELEASE"},
        {"EFX TYPE", "EFX PARAM", "EFX VALUE"}
    };
    for (int row = 0; row < (pro ? 4 : 3); ++row) {
        const int y = row == 3 ? 354 : 258 + row * 22;
        if (row < 3) {
            p.setPen(Qt::NoPen);
            p.setBrush(leds & (16 << row) ? QColor("#ff653f") : dark);
            const QPoint triangle[] = {{752, y + 1}, {770, y + 9}, {752, y + 17}};
            p.drawPolygon(triangle, 3);
        }
        for (int col = 0; col < 3; ++col) {
            const QRect area(782 + col * 148, y, 126, 17);
            if (row == 3)
                p.fillRect(area, orange);
            label(p, area, rows[row][col], 14, false, row == 3 ? dark : ink);
        }
    }
}

void
MidiPanel::paintSc55(QPainter &p) const
{
    QLinearGradient body(0, 0, 0, 240);
    body.setColorAt(0, QColor("#717c8c"));
    const bool mkII = type == MIDI_LCD_SC55MK2 || type == MIDI_LCD_SC155MK2;
    body.setColorAt(0.035, mkII ? QColor("#393840") : QColor("#394051"));
    body.setColorAt(0.96, mkII ? QColor("#222129") : QColor("#252c3a"));
    body.setColorAt(1, QColor("#111722"));
    p.fillRect(0, 0, 1240, 240, body);
    p.fillRect(731, 5, 94, 228, QColor("#1d1f28"));
    for (int row = 0; row < 4; ++row) {
        const int y = 25 + 57 * row;
        QLinearGradient recess(0, y, 0, y + 35);
        recess.setColorAt(0, black);
        recess.setColorAt(1, QColor("#5c5e6a"));
        p.setPen(Qt::NoPen);
        p.setBrush(recess);
        p.drawRoundedRect(QRect(832, y, 391, 35), 15, 15);
    }
    p.fillRect(225, 27, 492, 186, QColor("#697080"));
    p.fillRect(225, 27, 492, 183, QColor("#11141b"));
    p.drawImage(QRect(233, 33, 476, 172), display);

    if (MIDI_LCD_SC155_PANEL(type)) {
        label(p, {48, 100, 140, 26}, "VOLUME", 15);
        label(p, {48, 18, 140, 23}, "STANDBY", 12);
        label(p, {501, 0, 205, 28}, "Roland", 24);
        label(p, {231, 210, 160, 27}, modelName(), 20, true);
        p.fillRect(0, 240, 1240, 508, QColor("#282b34"));
        p.fillRect(0, 239, 1240, 6, black);
        label(p, {34, 254, 287, 47}, "SOUND Canvas", 31, true);
        label(p, {411, 285, 200, 25}, "MINUS ONE", 14);
        label(p, {621, 285, 200, 25}, "USER CLEAR", 14);
        for (const auto &sw : sc155Switches) {
            if (sw.bit < 24)
                label(p, {sw.rect.x(), sw.rect.y() - 24, sw.rect.width(), 23}, sw.label, 15);
        }
        for (int i = 0; i < 9; ++i) {
            const QRect track = sliderRect(i);
            const int x = track.x() + track.width() / 2;
            if (i < 8) {
                label(p, {x - 37, 320, 74, 26}, QString::number(i + 9), 18);
                label(p, {x - 37, 385, 74, 26}, QString::number(i + 1), 18);
            }
            for (int j = 0; j <= 10; ++j)
                p.fillRect(x - 41, track.top() + 10 + 22 * j, 82, 2, QColor("#686975"));
            label(p, {x - 46, track.bottom() + 9, 92, 27}, i == 8 ? "ALL" : sc155Switches[i + 5].label, 16);
        }
        label(p, {1040, 430, 185, 26}, "MIDI SEND", 16);
        label(p, {304, 713, 267, 25}, "SLIDER", 16);
    } else if (type == MIDI_LCD_SK88PRO) {
        keyboard(p);
        label(p, {9, 20, 110, 26}, "VOLUME", 14);
        for (int i = 0; i < 3; ++i) {
            const int x = 48 + 66 * i;
            p.setPen(QPen(black, 3));
            p.setBrush(QColor("#484b55"));
            p.drawEllipse(QPoint(x, 189), 23, 23);
            p.setPen(QPen(silver, 3));
            p.drawLine(x, 168, x, 179);
            label(p, {17 + 66 * i, 217, 62, 19}, QString("C%1").arg(i + 1), 13);
        }
        p.fillRect(159, 47, 9, 92, black);
        p.fillRect(141, 86, 45, 20, silver);
        label(p, {114, 19, 99, 26}, "CONTROL", 14);
        p.fillRect(0, 240, 1240, 127, QColor("#242635"));
        for (auto *button : buttons) {
            const auto &sw = button->sw;
            if (sw.rect.y() == 270)
                label(p, {sw.rect.x(), 246, sw.rect.width(), 22}, sw.label, 14);
        }
        label(p, {16, 314, 403, 45}, "Roland   SOUND Canvas", 27, true);
        label(p, {1000, 314, 214, 45}, "SK-88 Pro", 27, true, QColor("#ff963b"));
    } else {
        label(p, {110, 47, 104, 22}, "VOLUME", 15);
        label(p, {513, 0, 198, 28}, "Roland", 24);
        label(p, {8, 10, 205, 31}, "SOUND Canvas", 21, true);
        label(p, {232, 210, 162, 26}, modelName(), 21, true);
        midiIn(p, 64, 175, 34);
        jack(p, 162, 181, 21);
        label(p, {12, 211, 105, 24}, "MIDI IN 2", 15);
        label(p, {111, 211, 103, 24}, "PHONES", 15);
        label(p, {17, 128, 98, 15}, "STANDBY", 11);
        p.fillRect(100, 104, 10, 6, buttons.first()->lit ? QColor("#462825") : QColor("#ff5636"));
    }
    if (type != MIDI_LCD_SK88PRO)
        label(p, {732, 197, 92, 31}, "GS", 21, true, silver);
    label(p, { 233, 4, 62, 23 }, "PART", 15);
    label(p, { 301, 4, 132, 23 }, "INSTRUMENT", 15);
    label(p, { 421, 212, 288, 23 }, "PART", 15);
    for (auto *button : buttons) {
        const auto &sw = button->sw;
        if (sw.arrow > 0 || sw.rect.y() >= 240)
            continue;
        const int w = sw.arrow ? 168 : 90;
        label(p, {sw.arrow ? sw.rect.x() : sw.rect.center().x() - w / 2, sw.rect.y() - 22, w, 22},
              QString::fromLatin1(sw.label), 15);
    }
}
