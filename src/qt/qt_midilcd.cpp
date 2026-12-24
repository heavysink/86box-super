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
    return type != MIDI_LCD_SC8820 && type != MIDI_LCD_SC55ST;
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
                   !dotGrid(type).isEmpty() ? -type : // Preserve the grid size in compact view.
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
        if (MIDI_LCD_SIMPLE(shape) || shape == MIDI_LCD_SC8820)
            return;
    }

    uint32_t *bits   = reinterpret_cast<uint32_t *>(image.bits());
    const int stride = image.bytesPerLine() / 4;
    const auto grid = dotGrid(qAbs(shape));
    if (!grid.isEmpty()) {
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
    QSize size = !grid.isEmpty() ? grid * 4 + QSize(0, qAbs(newShape) == MIDI_LCD_SC880 ? 40 : 0) :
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
        title = QStringLiteral("Roland ") + rack->modelName();
    }
    setWindowTitle(title);
    if (panel) {
        size = panel->sizeHint();
        panel->show();
    }
    setMinimumSize(size / 4);
    if (!first) {
        const int w = full ? qMax(620, width()) : width();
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
    if (!owner || !attached || owner->isMinimized() || owner->isFullScreen())
        return;
    const QRect frame = owner->frameGeometry();
    if (frame == lastFrame)
        return;
    lastFrame = frame;
    const auto size = panel->sizeHint();
    const bool tallRack = shape == MIDI_LCD_JV1080 || shape == MIDI_LCD_JV2080 || shape == MIDI_LCD_XV3080;
    const int minWidth = shape == MIDI_LCD_JV880_PANEL || shape == MIDI_LCD_SC880 ? 930 : 620;
    int w = qMax(tallRack ? 930 : minWidth, owner->width());
    auto *handle = owner->windowHandle();
    const QRect screen = handle && handle->screen() ? handle->screen()->availableGeometry() : QRect();
    const QSize trim = frameGeometry().size() - this->size();
    if (screen.isValid())
        w = qMin(w, size.scaled(screen.width() - trim.width(), screen.height() * 9 / 10 - trim.height(),
                                Qt::KeepAspectRatio).width());
    const bool canPlace = screen.isValid() && !QApplication::platformName().contains("wayland");
    if (canPlace && tallRack) {
        const int gap = qMax(frame.top() - screen.top(), screen.bottom() - frame.bottom()) - trim.height();
        // The height in resize() rounds down, so stop one pixel before the next height.
        const int fitWidth = ((gap + 1) * size.width() - 1) / size.height();
        if (fitWidth >= minWidth)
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
            const int right = screen.right() - frame.right();
            const int left = frame.left() - screen.left();
            const int sideWidth = qMax(left, right) - trim.width();
            if (sideWidth >= minWidth) {
                w = qMin(w, sideWidth);
                resize(w, w * size.height() / size.width());
                x = right >= frameGeometry().width() ? frame.right() + 1 : frame.left() - frameGeometry().width();
                y = frame.top();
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
        if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide)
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
