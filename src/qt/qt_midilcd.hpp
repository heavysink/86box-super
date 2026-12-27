#ifndef QT_MIDILCD_HPP
#define QT_MIDILCD_HPP

#include <QImage>
#include <QTimer>
#include <QWidget>

class MidiPanel;

/* Window showing the LCD of the current MIDI output device. It stays open
   across device changes and shows the LCD switched off while the device has
   none. */
class MidiLcdWindow : public QWidget {
    Q_OBJECT

public:
    explicit MidiLcdWindow(QWidget *parent = nullptr);

    /* Stores the window's state in the machine config. */
    void saveSettings();
    void setPanelVisible(bool requested, bool fullscreen);

signals:
    void visibilityChanged(bool visible);
    void restartMt32(uint32_t buttons);

protected:
    bool event(QEvent *event) override;
    void resizeEvent(QResizeEvent *) override;
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void poll();
    void setShape(int shape);
    void setOnTop(bool onTop);
    void placePanel();
    void layoutPanel();

    QWidget *panel = nullptr;
    MidiPanel *rack = nullptr;
    bool attached = true;
    bool lcdOnly = false;
    bool suspended = false;
    QRect lastFrame;
    QSize lastTrim;
    QTimer   timer;
    QImage   image;
    QImage   glass;
    uint32_t serial   = 0;
    int      type     = -1;
    /* The LCD the window shows: that of the last device that had one. */
    int  shape = -1;
    bool onTop = false;
};

#endif // QT_MIDILCD_HPP
