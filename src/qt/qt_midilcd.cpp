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
#include "qt_sc55panel.hpp"

#include <QApplication>
#include <QContextMenuEvent>
#include <QMenu>
#include <QPainter>
#include <QScreen>
#include <QWindow>

#include <cstring>

extern "C" {
#include <86box/86box.h>
#include <86box/ini.h>
#include <86box/config.h>
#include <86box/midi_lcd.h>
}

#define LCD_SECTION "MIDI LCD"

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
    if (panel || type == MIDI_LCD_SC55MK2) {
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
    if (shape == MIDI_LCD_SC55MK2 && attached)
        placePanel();

    /* The MT-32 LED changes with every MIDI message; it isn't drawn, so
       only the text counts. The SC-55 state counts only real changes. */
    if (lcd.type == type) {
        if ((type == MIDI_LCD_MT32) && !memcmp(lcd.text, text, sizeof(text)))
            return;
        if ((type == MIDI_LCD_SC55 || type == MIDI_LCD_SC55MK2) && (lcd.serial == serial))
            return;
        if (type == MIDI_LCD_NONE)
            return;
    }
    type   = lcd.type;
    serial = lcd.serial;
    memcpy(text, lcd.text, sizeof(text));

    if (type != MIDI_LCD_NONE)
        setShape(type == MIDI_LCD_SC55MK2 && lcdOnly ? MIDI_LCD_SC55 : type);

    uint32_t *bits   = reinterpret_cast<uint32_t *>(image.bits());
    const int stride = image.bytesPerLine() / 4;

    if (shape == MIDI_LCD_SC55 || shape == MIDI_LCD_SC55MK2) {
        /* Without the device, show its LCD switched off. */
        if (type == MIDI_LCD_NONE)
            lcd.on = 0;
        midi_lcd_sc55_render(bits, stride, &lcd);
        if (shape == MIDI_LCD_SC55MK2) {
            if (type == MIDI_LCD_NONE)
                panel->releaseButtons();
            panel->setEnabled(type == MIDI_LCD_SC55MK2);
            panel->setLeds(lcd.on, lcd.led);
        }
    } else if (type == MIDI_LCD_MT32) {
        memcpy(bits, glass.constBits(), image.sizeInBytes());
        midi_lcd_mt32_render_text(bits, stride, text);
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

    const bool first = (shape < 0);
    const bool full = newShape == MIDI_LCD_SC55MK2;
    QSize size = newShape == MIDI_LCD_MT32 ? QSize(MIDI_LCD_MT32_WIDTH, MIDI_LCD_MT32_HEIGHT)
                                           : QSize(MIDI_LCD_SC55_WIDTH, MIDI_LCD_SC55_HEIGHT);

    shape = newShape;
    image = QImage(size, QImage::Format_RGB32);
    if (full && !panel)
        panel = new Sc55Panel(this, image);
    if (panel) {
        panel->releaseButtons();
        panel->setVisible(full);
    }
    setWindowTitle(full ? QStringLiteral("Roland SC-55mkII") : tr("MIDI LCD"));
    if (full)
        size = panel->sizeHint();
    setMinimumSize(size / 4);
    if (!first) {
        const int w = full ? qMax(620, width()) : width();
        resize(w, w * size.height() / size.width());
    }
    if (full) {
        lastFrame = {};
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
    const int w = qMax(620, owner->width());
    resize(w, w * size.height() / size.width());
    auto *handle = owner->windowHandle();
    if (QApplication::platformName().contains("wayland") || !handle || !handle->screen())
        return;
    const auto screen = handle->screen()->availableGeometry();
    int y = frame.bottom() + 1;
    if (y + frameGeometry().height() > screen.bottom() + 1)
        y = frame.top() - frameGeometry().height();
    const int maxX = qMax(screen.left(), screen.right() - frameGeometry().width() + 1);
    move(qBound(screen.left(), frame.left(), maxX), qMax(screen.top(), y));
}

void
MidiLcdWindow::setPanelVisible(bool requested, bool fullscreen)
{
    const bool wasSuspended = suspended;
    suspended = requested && fullscreen && attached && shape == MIDI_LCD_SC55MK2;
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
    if (shape == MIDI_LCD_SC55MK2)
        layoutPanel();
}

bool
MidiLcdWindow::event(QEvent *event)
{
    if (panel && shape == MIDI_LCD_SC55MK2) {
        if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide)
            panel->releaseButtons();
        if ((event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) &&
            panel->isEnabled() && panel->handleKey(static_cast<QKeyEvent *>(event)))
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
    if (shape == MIDI_LCD_SC55MK2)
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
    if (type == MIDI_LCD_SC55MK2) {
        QAction *attach = menu.addAction(tr("&Follow main window"));
        attach->setCheckable(true);
        attach->setChecked(attached);
        attach->setEnabled(!lcdOnly);
        connect(attach, &QAction::toggled, this, [this](bool on) {
            attached = on;
            lastFrame = {};
            placePanel();
        });
        QAction *compact = menu.addAction(tr("&LCD only"));
        compact->setCheckable(true);
        compact->setChecked(lcdOnly);
        connect(compact, &QAction::toggled, this, [this](bool on) {
            lcdOnly = on;
            type = -1;
            poll();
        });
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
