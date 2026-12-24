// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_midipanel.hpp"

#include <QAbstractButton>
#include <QDial>
#include <QKeyEvent>
#include <QPainter>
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
    { "PREVIEW",       7, Qt::Key_L, {  24, 270, 100, 37 }, 0 },
    { "USER INST",    24, Qt::Key_3, { 342, 270, 104, 37 }, 0 },
    { "SELECT",       25, Qt::Key_4, { 450, 270, 100, 37 }, 0 },
    { "RATE",         26, Qt::Key_Z, { 664, 270,  82, 37 }, -1 },
    { "RATE",         27, Qt::Key_X, { 750, 270,  82, 37 },  1 },
    { "DEPTH",        28, Qt::Key_C, { 852, 270,  82, 37 }, -1 },
    { "DEPTH",        29, Qt::Key_V, { 938, 270,  82, 37 },  1 },
    { "DELAY",        30, Qt::Key_B, {1040, 270,  82, 37 }, -1 },
    { "DELAY",        31, Qt::Key_N, {1126, 270,  82, 37 },  1 },
};

const Switch sc8820Switches[] = {
    { "INST MAP", 0, Qt::Key_I, { 888, 104, 108, 42 }, 0 },
    { "PREVIEW",  1, Qt::Key_P, {1050, 177, 136, 34 }, 0 },
};

const Switch sc8850Switches[] = {
    { "EDIT",       0, Qt::Key_E,         { 732,  43,  90, 40 },  0, 0 },
    { "PART",       1, Qt::Key_Left,      { 830,  43,  90, 40 }, -1 },
    { "PART",       2, Qt::Key_Right,     { 928,  43,  90, 40 },  1 },
    { "DRUM",       3, Qt::Key_D,         { 732, 113,  90, 40 },  0, 1 },
    { "VARIATION",  4, Qt::Key_V,         { 830, 113,  90, 40 },  0 },
    { "INST",       5, Qt::Key_N,         { 928, 113,  90, 40 },  0 },
    { "EFFECTS",    6, Qt::Key_X,         { 732, 183,  90, 40 },  0, 2 },
    { "EXIT",       7, Qt::Key_Backspace, { 830, 183,  90, 40 },  0 },
    { "ENTER",      8, Qt::Key_Return,    { 928, 183,  90, 40 },  0 },
    { "SHIFT",      9, Qt::Key_Shift,     { 732, 260,  90, 40 },  0, 3 },
    { "SOLO",      10, Qt::Key_S,         { 830, 260,  90, 40 },  0, 4 },
    { "MUTE",      11, Qt::Key_M,         { 928, 260,  90, 40 },  0, 5 },
    { "DEC",       12, Qt::Key_Minus,     {1026, 260,  90, 40 }, -1 },
    { "INC",       13, Qt::Key_Equal,     {1124, 260,  90, 40 },  1 },
    { "F1",        14, Qt::Key_F1,        { 246, 260,  90, 40 },  0 },
    { "F2",        15, Qt::Key_F2,        { 364, 260,  90, 40 },  0 },
    { "F3",        16, Qt::Key_F3,        { 482, 260,  90, 40 },  0 },
    { "F4",        17, Qt::Key_F4,        { 600, 260,  90, 40 },  0 },
    { "INST MAP",  18, Qt::Key_I,         {  46, 260, 124, 40 },  0 },
    { "PUSH",      19, Qt::Key_Space,     {1058, 183, 124, 40 },  0 },
    { "PREVIEW",   20, Qt::Key_P,         {  46, 183, 124, 40 },  0 },
};

const Switch sc155Switches[] = {
    { "USER",       1, Qt::Key_Z, {  29, 287, 103, 38 }, 0 },
    { "INST CALL",  7, Qt::Key_X, { 144, 287, 103, 38 }, 0 },
    { "PART SEL",   2, Qt::Key_C, { 259, 287, 103, 38 }, 0 },
    { "LEVEL",     23, Qt::Key_V, {  86, 364, 103, 38 }, 0 },
    { "PAN",       15, Qt::Key_B, { 201, 364, 103, 38 }, 0 },
    { "1 / 9",     24, Qt::Key_1, { 394, 390,  72, 32 }, 0 },
    { "2 / 10",    25, Qt::Key_2, { 484, 390,  72, 32 }, 0 },
    { "3 / 11",    26, Qt::Key_3, { 574, 390,  72, 32 }, 0 },
    { "4 / 12",    27, Qt::Key_4, { 664, 390,  72, 32 }, 0 },
    { "5 / 13",    28, Qt::Key_5, { 754, 390,  72, 32 }, 0 },
    { "6 / 14",    29, Qt::Key_6, { 844, 390,  72, 32 }, 0 },
    { "7 / 15",    30, Qt::Key_7, { 934, 390,  72, 32 }, 0 },
    { "8 / 16",    31, Qt::Key_8, {1024, 390,  72, 32 }, 0 },
};

const Switch jv880Switches[] = {
    { "CURSOR",        0, Qt::Key_Left,   { 228, 167,  75, 38 }, -1 },
    { "CURSOR",        1, Qt::Key_Right,  { 308, 167,  75, 38 },  1 },
    { "TONE SELECT",   2, Qt::Key_T,      { 699,  57, 112, 42 }, 0 },
    { "MUTE",          3, Qt::Key_M,      { 829,  57, 112, 42 }, 0 },
    { "DATA",          4, Qt::Key_D,      { 959,  57, 112, 42 }, 0 },
    { "MONITOR",       5, Qt::Key_N,      {1089,  57, 112, 42 }, 0 },
    { "COMPARE",       6, Qt::Key_C,      {  36, 167, 112, 38 }, 0 },
    { "ENTER",         7, Qt::Key_Return, { 447, 167,  90, 38 }, 0 },
    { "UTILITY",       8, Qt::Key_U,      { 699, 160, 112, 42 }, 0 },
    { "PREVIEW",       9, Qt::Key_V,      {  36,  97, 112, 38 }, 0 },
    { "PATCH / PERF", 10, Qt::Key_P,      { 829, 160, 112, 42 }, 0 },
    { "EDIT",         11, Qt::Key_E,      { 959, 160, 112, 42 }, 0 },
    { "SYSTEM",       12, Qt::Key_S,      {1089, 160, 112, 42 }, 0 },
    { "RHYTHM",       13, Qt::Key_R,      { 580, 167,  90, 38 }, 0 },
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
        setCaption(sw.label);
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
        setAccessibleName(name);
        setToolTip(sw.key ? name + " (" + QKeySequence(sw.key).toString() + ")" : name);
    }

    bool lit = false;

    Switch sw;

private:
    const bool mt32;

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(width() / double(sw.rect.width()), height() / double(sw.rect.height()));
        QRectF face = QRectF(0, 0, sw.rect.width(), sw.rect.height()).adjusted(2, 2, -2, -3);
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
        p.setBrush(cap);
        p.drawRoundedRect(face, radius, radius);
        if (mt32 || (!sw.arrow && sw.led == -1 && !round))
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
    p.rotate(wrapping() ? 180 + value() * 3.6 : -150 + value() * 3);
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
    if (MIDI_LCD_MODULE(type))
        return QSize(1240, type == MIDI_LCD_MV30 ? 700 : type == MIDI_LCD_PROE ? 528 :
                           type == MIDI_LCD_XV3080 ? 304 : type == MIDI_LCD_JV1080 ? 368 : 432);
    if (MIDI_LCD_SC88_PANEL(type) || type == MIDI_LCD_SC8850 || type == MIDI_LCD_SC88VL || type == MIDI_LCD_SK88PRO)
        return QSize(1240, 324);
    return QSize(1240, MIDI_LCD_SC155_PANEL(type) ? 440 : 240);
}

MidiPanel::MidiPanel(QWidget *parent, const QImage &lcd, int type)
    : QWidget(parent), type(type), display(lcd), dial(new PanelDial(this))
{
    const bool encoder = MIDI_LCD_ENCODER(type);
    dial->setRange(0, encoder ? 99 : 100);
    dial->setWrapping(encoder);
    dial->setValue(encoder ? 0 : 100);
    dial->setAccessibleName(encoder ? tr("Value") : type == MIDI_LCD_MT32_PANEL ? tr("Select / Volume") : tr("Volume"));
    dial->setToolTip(dial->accessibleName());
    connect(dial, &QDial::valueChanged, this, &MidiPanel::sendControls);
    auto addButton = [this](const Switch &sw) {
        auto *button = new PanelButton(sw, this);
        if (this->type == MIDI_LCD_MT32_PANEL || MIDI_LCD_ENCODER(this->type))
            button->installEventFilter(this);
        buttons.append(button);
        connect(button, &QAbstractButton::pressed, this, &MidiPanel::sendControls);
        connect(button, &QAbstractButton::released, this, &MidiPanel::sendControls);
    };
    if (MIDI_LCD_SIMPLE(type))
        return;
    if (type == MIDI_LCD_MT32_PANEL) {
        dial->installEventFilter(this);
        for (const auto &sw : mt32Switches)
            addButton(sw);
    } else if (type == MIDI_LCD_SC8850 || MIDI_LCD_MODULE(type)) {
        dial->installEventFilter(this);
        volume = new PanelDial(this);
        volume->setRange(0, 100);
        volume->setValue(midi_lcd_encoder_volume());
        volume->setAccessibleName(tr("Volume"));
        volume->setToolTip(volume->accessibleName());
        connect(volume, &QDial::valueChanged, this, midi_lcd_set_encoder_volume);
        struct Key { const char *name; int bit, key = 0, led = -1; };
        auto grid = [&](int columns, std::initializer_list<Key> keys) {
            int i = 0;
            const int pitch = 1200 / columns;
            for (const auto &k : keys) {
                QRect rect(24 + i % columns * pitch, 232 + i / columns * 64, pitch - 8, 37);
                addButton({k.name, k.bit, k.key, rect, 0, k.led});
                ++i;
            }
        };
        switch (type) {
            case MIDI_LCD_SC880:
                grid(8, {
                    {"PERFORM",16,Qt::Key_P,4}, {"PATCH",18,Qt::Key_A,5}, {"TONE",8,Qt::Key_T,6},
                    {"RHYTHM",10,Qt::Key_R,7}, {"M-FX",17,Qt::Key_M,3}, {"EDIT",19,Qt::Key_E,2},
                    {"SYSTEM",9,Qt::Key_S,1}, {"UTILITY",11,Qt::Key_U,0},
                    {"PART -",24}, {"PART +",28}, {"LEFT",25,Qt::Key_Left}, {"RIGHT",20,Qt::Key_Right},
                    {"UP",26}, {"DOWN",27}, {"DEC",12,Qt::Key_Minus}, {"INC",4,Qt::Key_Equal},
                    {"PREVIEW",6,Qt::Key_Space}, {"PUSH",7}, {"WRITE",0,Qt::Key_W,8},
                    {"INFO",2,Qt::Key_I,9}, {"EXIT",3,Qt::Key_Escape}, {"ENTER",1,Qt::Key_Return}
                });
                break;
            case MIDI_LCD_JV1080:
                grid(7, {
                    {"PERFORM",6,Qt::Key_P}, {"PATCH",14,Qt::Key_A}, {"RHYTHM",22,Qt::Key_R},
                    {"EFFECTS",12,Qt::Key_E}, {"MIDI",19,Qt::Key_M}, {"UTILITY",4,Qt::Key_U},
                    {"SHIFT",29,Qt::Key_Shift}, {"LEFT",25,Qt::Key_Left}, {"RIGHT",28,Qt::Key_Right},
                    {"DEC",35,Qt::Key_Minus}, {"INC",34,Qt::Key_Equal}, {"EXIT",30,Qt::Key_Escape},
                    {"ENTER",31,Qt::Key_Return}
                });
                break;
            case MIDI_LCD_JV2080:
                grid(7, {
                    {"F1",33,Qt::Key_F1}, {"F2",25,Qt::Key_F2}, {"F3",24,Qt::Key_F3},
                    {"F4",26,Qt::Key_F4}, {"F5",18,Qt::Key_F5}, {"F6",16,Qt::Key_F6}, {"EXIT",17,Qt::Key_Escape},
                    {"PERFORM",39,Qt::Key_P}, {"PATCH",31,Qt::Key_A}, {"RHYTHM",23,Qt::Key_R},
                    {"SYSTEM",15,Qt::Key_S}, {"UTILITY",32,Qt::Key_U}, {"SHIFT",38,Qt::Key_Shift},
                    {"REVERB",6,Qt::Key_V}, {"LEFT",0,Qt::Key_Left}, {"RIGHT",2,Qt::Key_Right},
                    {"UP",3}, {"DOWN",1}, {"DEC",8,Qt::Key_Minus}, {"INC",10,Qt::Key_Equal}
                });
                break;
            case MIDI_LCD_XV3080:
                grid(6, {
                    {"GM",4,Qt::Key_G}, {"UTILITY",23,Qt::Key_U}, {"DEC",26,Qt::Key_Minus},
                    {"RIGHT",28,Qt::Key_Right}, {"DOWN",35}, {"ENTER",38,Qt::Key_Return}
                });
                break;
            case MIDI_LCD_PROE:
                grid(8, {
                    {"START/STOP",0,Qt::Key_Space,0}, {"INTRO/END",1,0,1}, {"FILL ORIG",2}, {"FILL VAR",3},
                    {"SYNC START",4,0,2}, {"SYNC STOP",5,0,3}, {"HOLD",6,0,4}, {"ADVANCED",7,0,5},
                    {"VARIATION",8,0,6}, {"TAP TEMPO",9}, {"FADE IN",10,0,7}, {"FADE OUT",11,0,8},
                    {"STYLE",12,0,9}, {"GROUP A/B",13,0,10}, {"REVERB",30,0,15}, {"REV TYPE",31},
                    {"BANK 1",14}, {"BANK 2",15}, {"BANK 3",16}, {"BANK 4",17},
                    {"BANK 5",18}, {"BANK 6",19}, {"BANK 7",20}, {"BANK 8",21},
                    {"NUMBER 1",22,Qt::Key_1}, {"NUMBER 2",23,Qt::Key_2}, {"NUMBER 3",24,Qt::Key_3},
                    {"NUMBER 4",25,Qt::Key_4}, {"NUMBER 5",26,Qt::Key_5}, {"NUMBER 6",27,Qt::Key_6},
                    {"NUMBER 7",28,Qt::Key_7}, {"NUMBER 8",29,Qt::Key_8},
                    {"MIDI FUNC",32}, {"PARAMETER",33}, {"CURSOR",34}
                });
                break;
            case MIDI_LCD_MV30:
                grid(10, {
                    {"F1",15,Qt::Key_F1}, {"F2",23,Qt::Key_F2}, {"F3",31,Qt::Key_F3},
                    {"F4",39,Qt::Key_F4}, {"F5",47,Qt::Key_F5}, {"JUMP",7}, {"SHIFT",61,Qt::Key_Shift},
                    {"EXIT",55,Qt::Key_Escape}, {"ENTER",3,Qt::Key_Return}, {"CTRL",4},
                    {"TRACK 1",6}, {"TRACK 2",14}, {"TRACK 3",22}, {"TRACK 4",30}, {"TRACK 5",38},
                    {"TRACK 6",46}, {"TRACK 7",54}, {"TRACK 8",62}, {"STATUS",36}, {"MANUAL",20},
                    {"PAT EDIT",0}, {"PAT MICRO",32}, {"PAT REAL",33}, {"TRK EDIT",8}, {"TRK MICRO",40},
                    {"TRK REAL",41}, {"TIMBRE",48}, {"COMPU",12}, {"COMPU MIX",49}, {"SYSTEM",16},
                    {"SONG SEL",28}, {"CHAIN",56}, {"DISK",24}, {"INSERT",34}, {"DELETE",42}, {"LEFT",10,Qt::Key_Left},
                    {"RIGHT",18,Qt::Key_Right}, {"UP",2}, {"DOWN",26}, {"TEMPO",60},
                    {"0",5,Qt::Key_0}, {"1",37,Qt::Key_1}, {"2",13,Qt::Key_2}, {"3",11,Qt::Key_3}, {"4",45,Qt::Key_4},
                    {"5",21,Qt::Key_5}, {"6",19,Qt::Key_6}, {"7",53,Qt::Key_7}, {"8",29,Qt::Key_8}, {"9",27,Qt::Key_9},
                    {"LOCATE",44}, {"MARK",52}, {"MEAS -",43}, {"MEAS +",59}, {"RECORD",35}, {"PLAY",57},
                    {"START/STOP",51,Qt::Key_Space}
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
        dial->installEventFilter(this);
        for (const auto &sw : jv880Switches)
            addButton(sw);
    } else {
        for (auto sw : sc55Switches) {
            if ((MIDI_LCD_SC88_PANEL(type) || type == MIDI_LCD_SK88PRO) && sw.bit == 0)
                continue;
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
        } else if (type == MIDI_LCD_SC88VL) {
            addButton({"INST MAP",2,Qt::Key_1,{510,270,108,37},0,2});
            addButton({"EQ",1,Qt::Key_2,{622,270,108,37},0,3});
        } else if (MIDI_LCD_SC88_PANEL(type)) {
            const bool pro = type == MIDI_LCD_SC88PRO;
            addButton({pro ? "SC-55 MAP" : "INST MAP", 2, Qt::Key_1, {130, 270, 100, 37}, 0, 2});
            addButton({pro ? "SC-88 MAP" : "EQ", 1, Qt::Key_2, {236, 270, 100, 37}, 0, 3});
            for (auto sw : sc88Switches) {
                if (!pro && sw.bit == 24)
                    sw.led = 7;
                addButton(sw);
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

void
MidiPanel::resizeEvent(QResizeEvent *)
{
    const auto scale = QTransform::fromScale(width() / 1240.0, height() / double(sizeHint().height()));
    if (volume)
        volume->setGeometry(scale.mapRect(QRect(65, 67, 86, 86)));
    dial->setGeometry(scale.mapRect(MIDI_LCD_MODULE(type) ? QRect(1052, 42, 118, 118) :
                                     MIDI_LCD_SIMPLE(type) ? QRect(1018, 54, 128, 128) :
                                     type == MIDI_LCD_SC8850 ? QRect(1061, 38, 118, 118) :
                                     MIDI_LCD_SC88_PANEL(type) ? QRect(72, 68, 86, 86) :
                                     type == MIDI_LCD_SC8820 ? QRect(1063, 44, 110, 110) :
                                     type == MIDI_LCD_MT32_PANEL ? QRect(1054, 62, 124, 124) :
                                     type == MIDI_LCD_JV880_PANEL ? QRect(560, 32, 116, 116) : QRect(119, 68, 86, 86)));
    for (int i = 0; i < sliders.size(); ++i)
        sliders[i]->setGeometry(scale.mapRect(type == MIDI_LCD_MV30 ? QRect(171 + i * 120, 596, 48, 84) : QRect(406 + i * 90, 252, 48, 110)));
    for (auto *button : buttons)
        button->setGeometry(scale.mapRect(button->sw.rect));
}

void
MidiPanel::setState(const midi_lcd_t &lcd)
{
    const QSignalBlocker block(dial);
    dial->setValue(lcd.knob);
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
    for (auto *button : buttons)
        if (button->isDown())
            mask |= UINT64_C(1) << button->sw.bit;
    midi_lcd_set_controls(type, mask, dial->value());
}

bool
MidiPanel::eventFilter(QObject *watched, QEvent *event)
{
    /* Focused buttons and the dial otherwise consume the arrow keys. */
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
        auto *key = static_cast<QKeyEvent *>(event);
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
    if (down && (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
        return false;
    if (MIDI_LCD_ENCODER(type) && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
        if (down)
            dial->setValue((dial->value() + (event->key() == Qt::Key_Up ? 1 : 99)) % 100);
        return true;
    }
    if (type == MIDI_LCD_MT32_PANEL && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
        if (down)
            dial->setValue(dial->value() + (event->key() == Qt::Key_Up ? 3 : -3));
        return true;
    }
    // Releasing Shift before the + key changes its release event to =.
    const int key = event->key() == Qt::Key_Plus ? Qt::Key_Equal : event->key();
    for (auto *button : buttons) {
        if (!button->sw.key || key != button->sw.key)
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
    p.scale(width() / 1240.0, height() / double(sizeHint().height()));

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
        p.setBrush(leds ? QColor("#ff5037") : QColor("#492021"));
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

    if (type == MIDI_LCD_JV880_PANEL) {
        QLinearGradient face(0, 0, 0, 240);
        face.setColorAt(0, QColor("#464958"));
        face.setColorAt(0.07, QColor("#262833"));
        face.setColorAt(1, QColor("#171821"));
        p.fillRect(0, 0, 1240, 240, face);
        p.fillRect(0, 220, 1240, 3, QColor("#cb6488"));
        label({ 20, 16, 144, 45 }, "Roland", 32);
        label({ 186, 16, 218, 36 }, "SYNTHESIZER MODULE", 16);
        label({ 409, 11, 138, 46 }, modelName(), 32, true);
        p.fillRect(184, 58, 364, 77, QColor("#080b10"));
        p.drawImage(QRect(194, 73, 344, 48), display);
        label({ 563, 11, 110, 25 }, "VALUE", 15);
        label({ 228, 141, 155, 22 }, "CURSOR", 15);
        for (const auto &sw : jv880Switches)
            if (!sw.arrow)
                label(sw.rect.translated(0, -31), QString::fromLatin1(sw.label), 14);
        return;
    }

    auto lamp = [&p, this](int x, int y, int bit, QColor color = QColor("#ff653f")) {
        p.setPen(QPen(QColor("#090d12"), 2));
        p.setBrush(leds & (1 << bit) ? color : QColor("#302829"));
        p.drawRoundedRect(QRect(x, y, 24, 10), 3, 3);
    };
    if (MIDI_LCD_SIMPLE(type) || MIDI_LCD_MODULE(type)) {
        const bool simple = MIDI_LCD_SIMPLE(type);
        QLinearGradient body(0, 0, 0, sizeHint().height());
        body.setColorAt(0, QColor("#555f70"));
        body.setColorAt(0.06, QColor("#333b49"));
        body.setColorAt(1, QColor("#191e28"));
        p.fillRect(0, 0, 1240, sizeHint().height(), body);
        if (simple) {
            label({20, 60, 260, 56}, "Roland", 44);
            label({20, 116, 260, 49}, modelName(), 35, true);
            label({300, 78, 120, 24}, "POWER", 16);
            label({300, 145, 120, 24}, "MIDI", 16);
            p.fillRect(348, 60, 24, 10, isEnabled() ? QColor("#8fef91") : QColor("#302829"));
            lamp(348, 127, 0);
            label({990, 185, 184, 27}, "VOLUME", 17);
            if (type == MIDI_LCD_SC55ST) {
                label({438, 78, 520, 76}, "SOUND Canvas", 46, true);
                return;
            }
            label({445, 24, 500, 24}, "SERVICE DISPLAY", 15);
        } else {
            label({10, 8, 200, 32}, "Roland", 28);
            label({10, 42, 200, 22}, "VOLUME", 15);
            label({1000, 6, 220, 34}, modelName(), 28, true);
            label({1000, 162, 220, 24}, "VALUE", 15);
            for (auto *button : buttons) {
                auto r = button->sw.rect;
                label({r.x(), r.y() - 24, r.width(), 23}, QString::fromLatin1(button->sw.label), 16);
            }
            if (type == MIDI_LCD_PROE)
                for (int i = 0; i < 4; ++i)
                    lamp(550 + i * 40, 498, 11 + i);
            if (type == MIDI_LCD_MV30)
                for (int i = 0; i < 8; ++i)
                    label({124 + i * 120, 623, 42, 28}, QString::number(i + 1), 18);
        }
        QRect frame = simple ? QRect(446, 54, 498, 132) : QRect(220, 12, 780, 178);
        const QSize size = display.size().scaled(frame.size() - QSize(20, 16), Qt::KeepAspectRatio);
        QRect target(QPoint(), size);
        target.moveCenter(frame.center());
        p.setPen(QPen(QColor("#616c7f"), 2));
        p.setBrush(QColor("#0e121b"));
        p.drawRoundedRect(target.adjusted(-10,-8,10,8), 7, 7);
        p.drawImage(target, display);
        return;
    }
    if (type == MIDI_LCD_SC8820) {
        QLinearGradient face(0, 0, 0, 240);
        face.setColorAt(0, QColor("#eef0f4"));
        face.setColorAt(0.08, QColor("#b8bcc5"));
        face.setColorAt(0.95, QColor("#878b95"));
        face.setColorAt(1, QColor("#484c55"));
        p.fillRect(0, 0, 1240, 240, face);
        const QColor ink("#171c26");
        label({20, 49, 238, 56}, "Roland", 41, false, ink);
        label({20, 104, 238, 31}, "SOUND Canvas", 23, true, ink);
        label({20, 135, 238, 50}, modelName(), 34, false, ink);
        p.setPen(QPen(QColor("#777b84"), 4));
        p.setBrush(QColor("#181d25"));
        p.drawRoundedRect(QRect(277, 34, 565, 170), 13, 13);
        label({290, 60, 105, 24}, "POWER", 15);
        label({290, 125, 105, 24}, "USB", 15);
        lamp(330, 92, 10, QColor("#8aff90"));
        lamp(330, 157, 9, QColor("#8aff90"));
        label({395, 64, 94, 27}, "PART A", 16);
        label({395, 113, 94, 27}, "PART B", 16);
        const char *maps[] = {"55", "88", "88Pro", "8820"};
        for (int i = 0; i < 4; ++i) {
            const int x = 516 + i * 66;
            lamp(x, 72, i);
            lamp(x, 121, i + 4);
            label({x - 20, 145, 64, 24}, maps[i], 15);
        }
        lamp(774, 121, 8, QColor("#8aff90"));
        label({748, 145, 76, 24}, "MAP", 15);
        label({869, 72, 146, 26}, "INST MAP", 17, false, ink);
        label({1045, 19, 146, 26}, "VOLUME", 16, false, ink);
        label({1045, 151, 146, 26}, "PREVIEW", 15, false, ink);
        return;
    }

    if (type == MIDI_LCD_SC8850) {
        QLinearGradient face(0, 0, 0, 324);
        face.setColorAt(0, QColor("#686773"));
        face.setColorAt(0.035, QColor("#393942"));
        face.setColorAt(0.98, QColor("#22232b"));
        face.setColorAt(1, QColor("#101118"));
        p.fillRect(0, 0, 1240, 324, face);
        p.fillRect(212, 20, 512, 291, QColor("#16161e"));
        p.fillRect(222, 26, 492, 204, QColor("#08090c"));
        p.drawImage(QRect(228, 32, 480, 192), display);
        label({12, 9, 192, 34}, "Roland", 29);
        label({12, 42, 192, 25}, "VOLUME", 14);
        label({1032, 12, 176, 26}, "VALUE", 16);
        label({735, 303, 470, 20}, "SOUND Canvas    SC-8850", 16, true, QColor("#f6bb72"));
        for (const auto &sw : sc8850Switches) {
            if (sw.bit == 2)
                continue;
            label({sw.rect.x(), sw.rect.y() - 23, sw.bit == 1 ? 188 : sw.rect.width(), 22},
                  QString::fromLatin1(sw.label), 14);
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
    label({ 14, 193, 202, 34 }, modelName(), 24);
    if (MIDI_LCD_SC155_PANEL(type)) {
        p.fillRect(0, 240, 1240, 200, QColor("#293143"));
        p.fillRect(382, 244, 826, 190, QColor("#202739"));
        for (const auto &sw : sc155Switches)
            label({sw.rect.x(), sw.rect.y() - 25, sw.rect.width(), 23}, QString::fromLatin1(sw.label), 15);
        label({1114, 365, 72, 23}, "ALL", 15);
    }
    if (MIDI_LCD_SC88_PANEL(type) || type == MIDI_LCD_SC88VL || type == MIDI_LCD_SK88PRO) {
        p.fillRect(0, 240, 1240, 84, QColor("#202633"));
        for (auto *button : buttons) {
            const auto &sw = button->sw;
            if (sw.rect.y() != 270 || sw.arrow > 0)
                continue;
            label({sw.rect.x(), 246, sw.arrow ? 168 : sw.rect.width(), 22}, QString::fromLatin1(sw.label), 14);
        }
        const char *modes[] = {"VIB", "TVF", "ENV", "EFX"};
        for (int i = 0; MIDI_LCD_SC88_PANEL(type) && i < (type == MIDI_LCD_SC88PRO ? 4 : 3); ++i) {
            const int y = 247 + i * 18;
            lamp(566, y + 3, i == 3 && (leds & 256) ? 8 : 4 + i,
                 i == 3 && !(leds & 256) ? QColor("#89ee97") : QColor("#ff653f"));
            label({592, y, 53, 16}, modes[i], 13);
        }
    }
    label({ MIDI_LCD_SC88_PANEL(type) ? 63 : 110, 47, 104, 22 }, "VOLUME", 15);
    label({ 233, 4, 62, 23 }, "PART", 15);
    label({ 301, 4, 132, 23 }, "INSTRUMENT", 15);
    label({ 421, 212, 288, 23 }, "PART", 15);
    for (auto *button : buttons) {
        const auto &sw = button->sw;
        if (sw.arrow > 0 || sw.rect.y() >= 240)
            continue;
        const int w = sw.arrow ? 168 : 90;
        label({sw.arrow ? sw.rect.x() : sw.rect.center().x() - w / 2, sw.rect.y() - 22, w, 22},
              QString::fromLatin1(sw.label), 15);
    }
}
