/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Window showing the LCD of the current MIDI output device.
 *
 * Authors: Andreas Zdziarstek, <https://github.com/gmcn42>
 *
 *          Copyright 2026 Andreas Zdziarstek.
 */
#include "qt_midilcd.hpp"
#include "qt_midipanel.hpp"
#ifdef USE_SOUNDCANVAS
#    include "qt_mc80.hpp"
#endif

#include <QApplication>
#include <QContextMenuEvent>
#include <QMenu>
#include <QPainter>
#include <QScreen>
#include <QWindow>

#include <algorithm>
#include <cstring>

extern "C" {
#include <86box/86box.h>
#include <86box/ini.h>
#include <86box/config.h>
#include <86box/midi_lcd.h>
#include <86box/char_lcd.h>
}

#define LCD_SECTION "MIDI LCD"

static bool
hasDisplay(int type)
{
    return !MIDI_LCD_YAMAHA_NO_LCD(type) && type != MIDI_LCD_SC8820 && type != MIDI_LCD_SC55ST;
}

static QSize
dotGrid(int type)
{
    switch (type) {
        case MIDI_LCD_CM32P:
        case MIDI_LCD_PROE: return {96, 18};
        case MIDI_LCD_CM64: return {120, 27};
        case MIDI_LCD_SC880: return {136, 32};
        case MIDI_LCD_MV30: return {240, 64};
        case MIDI_LCD_JV1080:
        case MIDI_LCD_XV3080: return {240, 18};
        case MIDI_LCD_JV2080: return {324, 80};
        case MIDI_LCD_SC8850: return {160, 64};
        default: return {};
    }
}

MidiLcdWindow::MidiLcdWindow(QWidget *parent)
    : QWidget(parent, Qt::Window)
    , glass(MIDI_LCD_MT32_WIDTH, MIDI_LCD_MT32_HEIGHT, QImage::Format_RGB32)
{
    midi_lcd_mt32_render_glass(reinterpret_cast<uint32_t *>(glass.bits()), glass.bytesPerLine() / 4, 1);

    setWindowTitle(tr("MIDI LCD"));
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setShape(MIDI_LCD_MT32);
    resize(image.width() / 2, image.height() / 2);

    if (window_remember) {
        const int w = config_get_int(LCD_SECTION, "window_w", 0);
        const int h = config_get_int(LCD_SECTION, "window_h", 0);
        if ((w > 0) && (h > 0))
            resize(w, h);
        /* Without a saved position, leave the placement to the window system. */
        if (!QApplication::platformName().contains("wayland") && config_get_string(LCD_SECTION, "window_x", NULL)
            && config_get_string(LCD_SECTION, "window_y", NULL))
            move(config_get_int(LCD_SECTION, "window_x", 0), config_get_int(LCD_SECTION, "window_y", 0));
    }

    attached = config_get_int(LCD_SECTION, "attached", 1);
    lcdOnly = config_get_int(LCD_SECTION, "lcd_only", 0);
    onTop = config_get_int(LCD_SECTION, "on_top", 0);
    setWindowFlag(Qt::WindowStaysOnTopHint, onTop);

    /* The device updates the LCD from its render thread: look at it once
       per frame and redraw only when it changed. */
    timer.setInterval(16);
    connect(&timer, &QTimer::timeout, this, &MidiLcdWindow::poll);
    poll();
}

void
MidiLcdWindow::saveSettings()
{
    config_set_int(LCD_SECTION, "visible", isVisible() || suspended);
    config_set_int(LCD_SECTION, "on_top", onTop ? 1 : 0);
    if (panel || MIDI_LCD_HAS_PANEL(type)) {
        config_set_int(LCD_SECTION, "attached", attached);
        config_set_int(LCD_SECTION, "lcd_only", lcdOnly);
    }
    if (window_remember) {
        config_set_int(LCD_SECTION, "window_w", width());
        config_set_int(LCD_SECTION, "window_h", height());
        if (!QApplication::platformName().contains("wayland")) {
            config_set_int(LCD_SECTION, "window_x", x());
            config_set_int(LCD_SECTION, "window_y", y());
        }
    }
}

// The MU controller's own signs, after the drawings in Yamaha's manuals.
static const uint8_t muSigns[16][8] = {
    { 0x10, 0x18, 0x1c, 0x1e, 0x1c, 0x18, 0x10 },       // 10 the number VALUE changes
    { 0x10, 0x18, 0x14, 0x12, 0x14, 0x18, 0x10 },       // 11 the other number
    { 0x00, 0x04, 0x06, 0x1f, 0x1f, 0x06, 0x04 },       // 12 more to the right
    { 0x00, 0x04, 0x0c, 0x1f, 0x1f, 0x0c, 0x04 },       // 13 more to the left
    { 0x0f, 0x09, 0x1d, 0x1f, 0x1c, 0x1c, 0x1c },       // 14 menu
    { 0x00, 0x0e, 0x0e, 0x0e, 0x0e, 0x0e, 0x00 },       // 15 no more, voice on
    { 0x00, 0x0e, 0x0a, 0x0a, 0x0a, 0x0e, 0x00 },       // 16 voice muted
    { 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x1b },       // 17 the end of "All"
    {},
    { 0x1f, 0x1b, 0x15, 0x15, 0x11, 0x15, 0x15, 0x1f }, // 19 port A
    { 0x1f, 0x13, 0x15, 0x13, 0x15, 0x15, 0x13, 0x1f }, // 1a port B
    {},
    {},
    { 0x1e, 0x1b, 0x1b, 0x1e, 0x18, 0x18, 0x18 },       // 1d preset
    { 0x1e, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x1e },       // 1e internal
    {},
};

// The MU controller uses two rows of 40 bytes. The glass routes the last
// two text columns to the part and MIDI numbers, and custom glyphs to the icon.
static void
renderMu(QImage &image, const midi_lcd_t &lcd, bool full)
{
    QPainter p(&image);
    const bool blue = lcd.type == MIDI_LCD_MU100;
    const bool fb01 = full && lcd.type == MIDI_LCD_FB01;
    const QColor ink(fb01 ? "#ff9575" : blue ? "#072942" : "#182f16");
    QLinearGradient glass(0, 0, 0, 240);
    glass.setColorAt(0, blue ? "#2789c7" : "#80a84a");
    glass.setColorAt(0.45, blue ? "#83dafa" : "#bfdf69");
    glass.setColorAt(1, blue ? "#4ab5ef" : "#99c653");
    if (full && (lcd.type == MIDI_LCD_MU5 || lcd.type == MIDI_LCD_MU15)) {
        glass.setColorAt(0, QColor("#978870"));
        glass.setColorAt(.45, QColor("#c6b697"));
        glass.setColorAt(1, QColor("#b8ab90"));
    }
    if (fb01)
        p.fillRect(image.rect(), QColor("#171015"));
    else
        p.fillRect(image.rect(), lcd.on ? QBrush(glass) : QBrush(QColor("#465044")));
    if (!lcd.on)
        return;
    const auto *ram = lcd.ddram;
    auto glyph = [&](int x, int y, int pitch, int code) {
        const auto *rows = code < 16 ? lcd.cgram + (code & 7) * 8 : code < 32 ? muSigns[code - 16] : hd44780_font_a00[code];
        for (int row = 0; row < 8; row++)
            for (int bit = 0; bit < 5; bit++)
                if (rows[row] & (16 >> bit))
                    p.fillRect(x + bit * pitch, y + row * pitch, pitch - 1, pitch - 1, ink);
    };
    if (MIDI_LCD_YAMAHA_16(lcd.type)) {
        // The two 8-character lines are mounted side by side.
        for (int i = 0; i < 16; ++i) {
            glyph(20 + 48 * i, 18, 8, ram[i < 8 ? i : 40 + i - 8]);
            if (lcd.cursor == (i < 8 ? i : 64 + i - 8))
                p.fillRect(20 + 48 * i, 74, 39, 7, ink);
        }
        return;
    }
    if (lcd.type == MIDI_LCD_MU5 || lcd.type == MIDI_LCD_MU15) {
        for (int i = 0; i < 8; ++i)
            glyph((full ? 322 : 29) + 58 * i, 24, 9, ram[i]);
        const auto *cg = lcd.cgram;
        // The MU5 routes custom glyph rows to seven-segment digits and 16 part meters.
        auto digit = [&](int x, int a, int b) {
            if (a & 16) p.fillRect(x + 6, 36, 26, 6, ink);
            if (a & 8)  p.fillRect(x, 42, 6, 26, ink);
            if (a & 4)  p.fillRect(x + 32, 42, 6, 26, ink);
            if (a & 2)  p.fillRect(x + 6, 68, 26, 6, ink);
            if (a & 1)  p.fillRect(x, 74, 6, 26, ink);
            if (b & 8)  p.fillRect(x + 6, 100, 26, 6, ink);
            if (b & 16) p.fillRect(x + 32, 74, 6, 26, ink);
        };
        if (full)
            p.translate(-480, -12);
        digit(503, cg[6], cg[14]);
        digit(548, cg[5], cg[13]);
        for (int i = 0; i < 3; ++i)
            digit(638 + 45 * i, cg[2 - i], cg[10 - i]);
        // Before the value: L, C or R of the pan, a minus or a plus, which has two strokes of its own.
        digit(593, (cg[4] & 8) << 1 | (cg[4] & 2) << 2 | (cg[3] & 6) | (cg[4] & 1), (cg[12] & 16) >> 1 | (cg[11] & 16));
        if (cg[3] & 1) p.fillRect(609, 54, 6, 14, ink);
        if (cg[4] & 4) p.fillRect(609, 74, 6, 14, ink);
        p.setPen(ink);
        QFont font = p.font();
        font.setPixelSize(20);
        font.setBold(true);
        p.setFont(font);
        if (full)
            p.translate(480, 12);
        else {
            p.drawText(QRect(493, 4, 103, 28), Qt::AlignCenter, "PART");
            p.drawText(QRect(628, 4, 146, 28), Qt::AlignCenter, "VALUE");
        }
        // The keyboard's octave, up to four up or down. The unit shows small arrows.
        const int up = !!(cg[11] & 4) + !!(cg[10] & 4) + !!(cg[9] & 4) + !!(cg[8] & 4);
        const int down = !!(cg[12] & 8) + !!(cg[12] & 4) + !!(cg[13] & 4) + !!(cg[14] & 4);
        p.drawText(QRect(29, 94, 240, 21), Qt::AlignVCenter,
                   QLatin1String(cg[11] & 8 ? "OCT " : "") + QString(up, QLatin1Char('>')) + QString(down, QLatin1Char('<')));
        for (int part = 0; part < 16; ++part) {
            const int x = 18 + 48 * part;
            for (int row = 0; row < 16; ++row) {
                const int address = part ? 16 + (part - 1) / 5 * 8 + row % 8 + (row / 8) * 24 : 8 + row % 8;
                const int mask = part ? 16 >> ((part - 1) % 5) : 2 >> (row / 8);
                if (cg[address] & mask)
                    p.fillRect(x, 116 + 6 * row, 39, 4, ink);
            }
            if (!full)
                p.drawText(QRect(x, 211, 39, 28), Qt::AlignCenter, QString::number(part + 1));
        }
        return;
    }
    // Each meter character packs two heights in base nine. A space is two zeros.
    auto level = [](int ch, int side) {
        const int pair = ch >= 0x80 && ch <= 0xcf ? ch - 0x7f : 0;
        return side ? pair % 9 : pair / 9;
    };
    const auto *seg = lcd.cgram + 24;
    for (int row = 0; row < 2; ++row) {
        for (int col = 0; col < 17; ++col) {
            int code = ram[row * 40 + col];
            int x = 13 + col * 46, y = 10 + row * 63;
            if (code >= 0x80 && code <= 0xcf) {
                for (int side = 0; side < 2; ++side)
                    for (int n = 0; n < level(code, side); ++n)
                        p.fillRect(x + side * 22, y + 54 - n * 8, 17, 6, ink);
            } else if (code >= 0xd0) {
                // Left pan grows down from the center. 0xd7 is two center marks.
                const int pair = code - 0xcf;
                for (int side = 0; side < 2; ++side) {
                    const int height = side ? pair % 7 : pair / 7;
                    for (int n = 0; n < height; ++n)
                        p.fillRect(x + side * 22, y + n * 8, 17, 6, ink);
                }
            } else
                glyph(x, y, 7, code);
        }
        for (int col = 0; col < 3; ++col)
            glyph(210 + col * 25, 155 + row * 40, 5, ram[row * 40 + 20 + col]);
        // The first dots of the fourth character are the picture's last column. Its others are segments.
        for (int y = 0; y < 8; ++y)
            if (lcd.cgram[(row ? 56 : 24) + y] & 16)
                p.fillRect(285, 155 + row * 40 + y * 5, 4, 4, ink);
    }
    // Two characters for the part and three for the MIDI channel.
    for (int i = 0; i < 5; ++i)
        glyph(12 + i * 38, 176, 6, ram[i < 2 ? 17 + i : 55 + i]);
    p.setPen(ink);
    QFont font("Sans Serif");
    font.setPixelSize(16);
    font.setBold(true);
    p.setFont(font);
    for (int i = 0; i < 34; ++i)
        if (seg[i < 18 ? 3 : 4] & 1)
            p.drawText(QRect(10 + i * 23, 133, 22, 16), Qt::AlignCenter, i < 2 ? QStringLiteral("A%1").arg(i + 1) : QString::number(i - 1));
    for (int i = 0; i < 8; ++i) {
        for (int side = 0; side < 2; ++side)
            if (i < level(ram[19], side))
                p.fillRect(324 + side * 60, 225 - i * 9, 33, 7, ink);
        for (int send = 0; send < 3; ++send)
            if (lcd.cgram[56 + i] & (8 >> send))
                p.fillRect(520 + send * 58, 162 + i * 9, 33, 7, ink);
    }
    // CGRAM character 3 drives the cursor, the mode pointers and the segmented key shift.
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    const struct { int row, bit, x; } cursor[] = { { 2, 2, 148 }, { 1, 2, 225 }, { 0, 2, 268 }, { 3, 2, 340 }, { 4, 2, 400 },
                                                   { 5, 2, 465 }, { 6, 2, 536 }, { 7, 2, 594 }, { 6, 1, 652 }, { 7, 1, 735 } };
    for (const auto &c : cursor)
        if (seg[c.row] & c.bit) {
            const QPoint arrow[] = { { c.x - 11, 148 }, { c.x + 11, 148 }, { c.x, 157 } };
            p.drawPolygon(arrow, 3);
        }
    for (int i = 0; i < 4; ++i)
        if (seg[4 + i % 2] & (4 << (i / 2))) {
            const int y = 151 + 24 * i;
            const QPoint pointer[] = { { 789, y - 8 }, { 799, y }, { 789, y + 8 } };
            p.drawPolygon(pointer, 3);
        }
    p.setBrush(Qt::NoBrush);
    if (seg[0] & 4)
        p.fillRect(682, 197, 24, 5, ink);
    if (seg[0] & 8)
        p.fillRect(692, 187, 5, 25, ink);
    if (seg[1] & 12)
        glyph(710, 175, 7, seg[1] & 8 ? '2' : '1');
    if (seg[6] & 4) p.fillRect(750, 174, 26, 5, ink);
    if (seg[6] & 8) p.fillRect(772, 179, 5, 20, ink);
    if (seg[3] & 8) p.fillRect(772, 203, 5, 20, ink);
    if (seg[2] & 8) p.fillRect(750, 223, 26, 5, ink);
    if (seg[2] & 4) p.fillRect(749, 203, 5, 20, ink);
    if (seg[7] & 4) p.fillRect(749, 179, 5, 20, ink);
    if (seg[3] & 4) p.fillRect(750, 199, 26, 5, ink);
    p.setPen(QPen(ink, 4));
    if (seg[3] & 1) // PLAY and EDIT
        p.drawArc(QRect(435, 172, 60, 60), -30 * 16, 240 * 16);
    for (int i = 0; i < 8; ++i)
        if (lcd.cgram[56 + i] & 1) {
            p.save();
            p.translate(465, 202);
            p.rotate(120 - i * 30);
            p.drawLine(0, 0, 0, -27);
            p.restore();
        }
}

void
MidiLcdWindow::poll()
{
    midi_lcd_t lcd;

    midi_lcd_get(&lcd);
    if (MIDI_LCD_HAS_PANEL(shape) && attached)
        placePanel();

    if (lcd.type == type && lcd.serial == serial) {
#ifdef USE_SOUNDCANVAS
        if (type == MIDI_LCD_MC80EX && static_cast<Mc80Panel *>(panel)->needsUpdate())
            panel->update();
#endif
        return;
    }
    type   = lcd.type;
    serial = lcd.serial;
    if (type != MIDI_LCD_NONE) {
        int next = type;
        if (lcdOnly && MIDI_LCD_HAS_PANEL(type) && hasDisplay(type))
            next = type == MIDI_LCD_MC80EX ? MIDI_LCD_MC80EX_LCD :
                   (MIDI_LCD_YAMAHA(type) || !dotGrid(type).isEmpty()) ? -type : // Preserve the grid size in compact view.
                   MIDI_LCD_SC_PANEL(type) ? MIDI_LCD_SC55 :
                   type == MIDI_LCD_JV880_PANEL ? MIDI_LCD_JV880 : MIDI_LCD_MT32;
        setShape(next);
    }

    if (shape == MIDI_LCD_MC80EX || shape == MIDI_LCD_MC80EX_LCD) {
        panel->setEnabled(type == MIDI_LCD_MC80EX);
        panel->update();
        return;
    }

    if (MIDI_LCD_HAS_PANEL(shape)) {
        if (type == MIDI_LCD_NONE)
            rack->releaseButtons();
        panel->setEnabled(type == shape);
        rack->setState(lcd);
        if (MIDI_LCD_SIMPLE(shape) || MIDI_LCD_YAMAHA_NO_LCD(shape) || shape == MIDI_LCD_SC8820)
            return;
    }

    uint32_t *bits   = reinterpret_cast<uint32_t *>(image.bits());
    const int stride = image.bytesPerLine() / 4;
    const auto grid = dotGrid(qAbs(shape));
    if (MIDI_LCD_YAMAHA(qAbs(shape))) {
        renderMu(image, lcd, MIDI_LCD_HAS_PANEL(shape));
    } else if (!grid.isEmpty()) {
        const bool green = qAbs(shape) == MIDI_LCD_JV1080 || qAbs(shape) == MIDI_LCD_PROE;
        image.fill(lcd.on ? (green ? 0xff83d68a : 0xffffb854) : 0xff543b26);
        const int top = image.height() - grid.height() * 4;
        // Keep dense text legible when the panel scales below one pixel per dot.
        const int dot = grid.width() >= 240 ? 4 : 3;
        for (int y = 0; lcd.on && y < grid.height(); ++y) {
            for (int x = 0; x < grid.width(); ++x) {
                int bit = y * grid.width() + x;
                if (lcd.dots[bit / 8] & (1 << (bit % 8)))
                    for (int row = 0; row < dot; ++row)
                        std::fill_n(bits + (top + y * 4 + row) * stride + x * 4, dot, 0xff302019);
            }
        }
        if (top && lcd.on) {
            QPainter p(&image);
            const QRect segments[] = {{2, 0, 11, 3}, {13, 2, 3, 12}, {13, 17, 3, 12}, {2, 28, 11, 3},
                                      {0, 17, 3, 12}, {0, 2, 3, 12}, {2, 14, 11, 3}};
            for (int i = 0; i < 25; ++i)
                for (int j = 0; j < 7; ++j)
                    if (lcd.segments[i] & (1 << j))
                        p.fillRect(segments[j].translated(4 + i * 21, 4), QColor("#302019"));
        }
    } else if (shape == MIDI_LCD_SC55 || MIDI_LCD_SC_PANEL(shape)) {
        midi_lcd_sc55_render(bits, stride, &lcd);
    } else if (shape == MIDI_LCD_JV880 || shape == MIDI_LCD_JV880_PANEL) {
        image.fill(lcd.on ? 0xff65da8e : 0xff254433);
        const char_lcd_cell_t cell = { 5, 8, 5, 5, 6, 6, 0, 0xff0b2b20, 0xff5cd085 };
        for (int row = 0; lcd.on && row < 2; ++row) {
            for (int col = 0; col < 24; ++col) {
                uint8_t ch = lcd.ddram[row * 40 + col];
                const auto *glyph = ch < 16 ? lcd.cgram + (ch & 7) * 8 : hd44780_font_a00[ch];
                int x = 10 + col * 36, y = 9 + row * 56;
                char_lcd_draw(bits, stride, x, y, glyph, &cell);
                if (lcd.cursor == row * 64 + col)
                    for (int i = 42; i < 47; ++i)
                        std::fill_n(bits + (y + i) * stride + x, 29, cell.lit);
            }
        }
    } else if (lcd.on) {
        memcpy(bits, glass.constBits(), image.sizeInBytes());
        midi_lcd_mt32_render_text(bits, stride, lcd.text);
    } else
        midi_lcd_mt32_render_glass(bits, stride, 0);

    update();
}

/* Switch the image to another LCD, keeping the window's width. */
void
MidiLcdWindow::setShape(int newShape)
{
    if (newShape == shape)
        return;

    const bool first = (shape == -1);
    const bool full = MIDI_LCD_HAS_PANEL(newShape);
    const bool mt32 = newShape == MIDI_LCD_MT32 || newShape == MIDI_LCD_MT32_PANEL;
    const bool jv880 = newShape == MIDI_LCD_JV880 || newShape == MIDI_LCD_JV880_PANEL;
    const QSize grid = dotGrid(qAbs(newShape));
    QSize size = MIDI_LCD_YAMAHA_16(qAbs(newShape)) ? QSize(800, 100) :
                 MIDI_LCD_YAMAHA(qAbs(newShape)) ? QSize(800, 240) :
                 !grid.isEmpty() ? grid * 4 + QSize(0, qAbs(newShape) == MIDI_LCD_SC880 ? 40 : 0) :
                 jv880 ? QSize(877, 121) :
                 mt32 ? QSize(MIDI_LCD_MT32_WIDTH, MIDI_LCD_MT32_HEIGHT)
                      : QSize(MIDI_LCD_SC55_WIDTH, MIDI_LCD_SC55_HEIGHT);

    const int previous = shape;
    shape = newShape;
    image = QImage(size, QImage::Format_RGB32);
    if (rack)
        rack->releaseButtons();
    if ((previous == MIDI_LCD_MC80EX || previous == MIDI_LCD_MC80EX_LCD)
        && (shape == MIDI_LCD_MC80EX || shape == MIDI_LCD_MC80EX_LCD)) {
        // Keep the mounted disk and chain when switching to the compact view.
#ifdef USE_SOUNDCANVAS
        static_cast<Mc80Panel *>(panel)->setCompact(!full);
#endif
    } else {
        delete panel;
        panel = rack = nullptr;
    }
    QString title = tr("MIDI LCD");
#ifdef USE_SOUNDCANVAS
    if (shape == MIDI_LCD_MC80EX || shape == MIDI_LCD_MC80EX_LCD) {
        if (!panel)
            panel = new Mc80Panel(this, !full);
        title = QStringLiteral("Roland MC-80EX");
    } else
#endif
    if (full) {
        panel = rack = new MidiPanel(this, image, shape);
        title = (MIDI_LCD_YAMAHA(shape) ? QStringLiteral("Yamaha ") : QStringLiteral("Roland ")) + rack->modelName();
    }
    setWindowTitle(title);
    if (panel) {
        size = panel->sizeHint();
        panel->show();
    }
    setMinimumSize(size / 4);
    if (!first) {
        const int minWidth = qMax(620, size.width() / 2);
        const int w = full ? qMax(minWidth, width()) : width();
        resize(w, w * size.height() / size.width());
    }
    if (panel) {
        lastFrame = {};
        if (full)
            placePanel();
        layoutPanel();
    }
}

void
MidiLcdWindow::placePanel()
{
    auto *owner = parentWidget();
    const bool flexible = shape == MIDI_LCD_MU5 || shape == MIDI_LCD_MU15 ||
                          MIDI_LCD_YAMAHA_NO_LCD(shape) || MIDI_LCD_YAMAHA_16(shape);
    if (!owner || !attached) {
        // Detached windows keep their position, but their initial size must fit the screen.
        auto *handle = windowHandle();
        if (flexible && handle && handle->screen()) {
            const auto available = handle->screen()->availableGeometry().size();
            const auto frame = frameGeometry().size();
            if (frame.width() > available.width() || frame.height() > available.height())
                resize(size().scaled(available - (frame - size()), Qt::KeepAspectRatio));
        }
        return;
    }
    if (owner->isMinimized() || owner->isFullScreen())
        return;
    const QRect frame = owner->frameGeometry();
    // X11 tells the size of the title bar only after the first show. A later change means that
    // the panel was dragged to a monitor with another scale. Leave it there.
    const QSize trim = frameGeometry().size() - this->size();
    if (frame == lastFrame && (trim.isNull() || !lastTrim.isNull()))
        return;
    lastFrame = frame;
    lastTrim = trim;
    const auto size = panel->sizeHint();
    const bool tallRack = shape == MIDI_LCD_JV1080 || shape == MIDI_LCD_JV2080 || shape == MIDI_LCD_XV3080;
    const int minWidth = shape == MIDI_LCD_JV880_PANEL || shape == MIDI_LCD_SC880 || shape == MIDI_LCD_MU100R ? 930 : qMax(620, size.width() / 2);
    int w = qMax(tallRack ? 930 : minWidth, owner->width());
    auto *handle = owner->windowHandle();
    const QRect screen = handle && handle->screen() ? handle->screen()->availableGeometry() : QRect();
    if (screen.isValid())
        w = qMin(w, size.scaled(screen.width() - trim.width(), screen.height() * 9 / 10 - trim.height(),
                                Qt::KeepAspectRatio).width());
    const bool canPlace = screen.isValid() && !QApplication::platformName().contains("wayland");
    const int fitMinimum = flexible ? minimumWidth() : minWidth;
    const int right = screen.right() - frame.right();
    const int left = frame.left() - screen.left();
    const int sideWidth = qMax(left, right) - trim.width();
    if (canPlace && (tallRack || flexible)) {
        const int gap = qMax(frame.top() - screen.top(), screen.bottom() - frame.bottom()) - trim.height();
        // The height in resize() rounds down, so stop one pixel before the next height.
        const int fitWidth = ((gap + 1) * size.width() - 1) / size.height();
        // Shrink into the gap only if the panel would not be larger beside the VM.
        if (fitWidth >= fitMinimum && gap >= minimumHeight() && (tallRack || fitWidth >= qMin(w, sideWidth)))
            w = qMin(w, fitWidth);
    }
    resize(w, w * size.height() / size.width());
    if (!canPlace)
        return;

    int x = frame.left();
    int y = frame.bottom() + 1;
    if (y + frameGeometry().height() > screen.bottom() + 1) {
        y = frame.top() - frameGeometry().height();
        if (y < screen.top()) {
            if (sideWidth >= fitMinimum) {
                w = qMin(w, sideWidth);
                resize(w, w * size.height() / size.width());
                x = right >= frameGeometry().width() ? frame.right() + 1 : frame.left() - frameGeometry().width();
                y = frame.top();
            } else if (flexible) {
                // No edge fits. The corner farthest from the VM minimizes overlap.
                resize(minimumSize());
                x = left > right ? screen.left() : screen.right() - frameGeometry().width() + 1;
                y = frame.top() - screen.top() > screen.bottom() - frame.bottom()
                        ? screen.top() : screen.bottom() - frameGeometry().height() + 1;
            }
        }
    }
    const int maxX = qMax(screen.left(), screen.right() - frameGeometry().width() + 1);
    const int maxY = qMax(screen.top(), screen.bottom() - frameGeometry().height() + 1);
    move(qBound(screen.left(), x, maxX), qBound(screen.top(), y, maxY));
}

void
MidiLcdWindow::setPanelVisible(bool requested, bool fullscreen)
{
    const bool wasSuspended = suspended;
    suspended = requested && fullscreen && attached && MIDI_LCD_HAS_PANEL(shape);
    const bool visible = requested && !suspended;
    if (visible != isVisible())
        setVisible(visible);
    else if (wasSuspended != suspended)
        emit visibilityChanged(requested); // A fullscreen menu toggle leaves the panel hidden.
}

void
MidiLcdWindow::layoutPanel()
{
    const QSize size = panel->sizeHint().scaled(this->size(), Qt::KeepAspectRatio);
    panel->setGeometry((width() - size.width()) / 2, (height() - size.height()) / 2, size.width(), size.height());
}

void
MidiLcdWindow::resizeEvent(QResizeEvent *)
{
    if (panel)
        layoutPanel();
}

bool
MidiLcdWindow::event(QEvent *event)
{
    if (rack && MIDI_LCD_HAS_PANEL(shape)) {
        // The menu takes the release of whatever is held.
        if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide ||
            event->type() == QEvent::ContextMenu)
            rack->releaseButtons();
        if ((event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) &&
            panel->isEnabled() && rack->handleKey(static_cast<QKeyEvent *>(event)))
            return true;
    }
    return QWidget::event(event);
}

void
MidiLcdWindow::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    QSize    size = image.size().scaled(this->size(), Qt::KeepAspectRatio);
    QRect    target(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size);

    painter.fillRect(rect(), Qt::black);
    if (panel)
        return;
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(target, image);
}

void
MidiLcdWindow::showEvent(QShowEvent *event)
{
    lastFrame = {};
    poll();
    if (!attached && MIDI_LCD_HAS_PANEL(shape))
        placePanel();
    timer.start();
    if (!event->spontaneous())
        emit visibilityChanged(true);
}

/* Spontaneous events come from the window system, e.g. when it minimizes
   the window: the window is still open as far as the menu is concerned. */
void
MidiLcdWindow::hideEvent(QHideEvent *event)
{
    timer.stop();
    if (!event->spontaneous() && !suspended)
        emit visibilityChanged(false);
}

void
MidiLcdWindow::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu    menu(this);
    QAction *top = menu.addAction(tr("Always on &top"));

    top->setCheckable(true);
    top->setChecked(onTop);
    connect(top, &QAction::toggled, this, &MidiLcdWindow::setOnTop);
    if (MIDI_LCD_HAS_PANEL(type)) {
        QAction *attach = menu.addAction(tr("&Follow main window"));
        attach->setCheckable(true);
        attach->setChecked(attached);
        attach->setEnabled(!lcdOnly || !hasDisplay(type));
        connect(attach, &QAction::toggled, this, [this](bool on) {
            attached = on;
            lastFrame = {};
            placePanel();
        });
        QAction *compact = menu.addAction(tr("&LCD only"));
        compact->setVisible(hasDisplay(type));
        compact->setCheckable(true);
        compact->setChecked(lcdOnly);
        connect(compact, &QAction::toggled, this, [this](bool on) {
            lcdOnly = on;
            type = -1;
            poll();
        });
    }
    midi_lcd_t lcd;
    midi_lcd_get(&lcd);
    if (lcd.mt32_bootable) {
        menu.addSeparator();
        menu.addAction(tr("Restart in test &mode"), this, [this] { emit restartMt32(MT32_BOOT_TEST); });
        menu.addAction(tr("Restart to show firmware &version"), this, [this] { emit restartMt32(MT32_BOOT_VERSION); });
    }
    menu.addSeparator();
    menu.addAction(tr("&Close"), this, &QWidget::close);
    menu.exec(event->globalPos());
}

void
MidiLcdWindow::setOnTop(bool enable)
{
    onTop = enable;
    /* Changing the flag hides the window, show it again. */
    setWindowFlag(Qt::WindowStaysOnTopHint, onTop);
    show();
}
