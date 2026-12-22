// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QWidget>

struct midi_lcd_t;
class QDial;

class MidiPanel : public QWidget {
public:
    MidiPanel(QWidget *parent, const QImage &lcd, int type);
    QSize sizeHint() const override { return QSize(1240, 240); }
    void setState(const midi_lcd_t &lcd);
    const int type;
    bool handleKey(QKeyEvent *event);
    void releaseButtons();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    void sendControls();

    const QImage &display;
    QDial *volume;
    bool midiLed = false;
    class PanelButton;
    QList<PanelButton *> buttons;
};
