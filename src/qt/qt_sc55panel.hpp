// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QWidget>

class QAbstractButton;
class QDial;

class Sc55Panel : public QWidget {
public:
    Sc55Panel(QWidget *parent, const QImage &lcd);
    QSize sizeHint() const override { return QSize(1240, 240); }
    void setLeds(bool power, int leds);
    bool handleKey(QKeyEvent *event);
    void releaseButtons();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    void sendControls();

    const QImage &display;
    QDial *volume;
    QList<QAbstractButton *> buttons;
};
