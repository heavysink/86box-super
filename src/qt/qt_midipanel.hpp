// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QWidget>
#include <QDial>
#include <QHash>

struct midi_lcd_t;
class PanelDial final : public QDial {
public:
    using QDial::QDial;
    bool wheel = false;

private:
    void paintEvent(QPaintEvent *) override;
};
class QSlider;

class MidiPanel : public QWidget {
public:
    MidiPanel(QWidget *parent, const QImage &lcd, int type);
    QSize sizeHint() const override;
    QString modelName() const;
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
    bool clearHolds();
    QRect sliderRect(int i) const;
    void paintMu(QPainter &p) const;
    void paintMu5(QPainter &p) const;
    void paintMu10(QPainter &p) const;
    void paintMu15(QPainter &p) const;
    void paintMt32(QPainter &p) const;
    void paintSimple(QPainter &p) const;
    void paintModules(QPainter &p) const;
    void paintUsbCanvas(QPainter &p) const;
    void paintSc88(QPainter &p) const;
    void paintSc55(QPainter &p) const;

    const QImage &display;
    QAbstractSlider *mainControl = nullptr;
    QDial *volume = nullptr;
    QDial *valueWheel = nullptr;
    int wheelValue = 0;
    QList<QSlider *> sliders;
    int leds = 0;
    class PanelButton;
    QList<PanelButton *> buttons;
    QHash<quint32, int> pressedKeys; // Scan code to key
};
