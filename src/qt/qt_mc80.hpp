// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "../sound/midi_mc80.h"
#include <array>
#include <QElapsedTimer>
#include <QWidget>

class Mc80Drive;
class QAbstractButton;

class Mc80Panel final : public QWidget {
public:
    Mc80Panel(QWidget *parent, bool compact);
    void setCompact(bool compact);
    bool needsUpdate() const;
    QSize sizeHint() const override;

private:
    enum Page { SongPlay, Tools, Midi, Board };
    enum Field { Tempo, Position, Transpose, Track };
    struct Snapshot {
        MC80::Display display;
        QString name, error, disk;
        bool chained = false, firmware = false, diskLight = false;
        std::array<bool, 37> leds{};
        std::array<uint8_t, 54 * 80> lcd{};
        Page page = SongPlay;
        Field field = Tempo;
        int entry = -1;
        bool shift = false;
    };
    Snapshot painted;
    Snapshot snapshot() const;
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void adjust(int value, bool relative);
    void function(int number);
    enum class Source { MidiFile, Demo, Firmware };
    bool loadSong(const QString &path, Source source);
    void chooseFile(bool save, Source source = Source::MidiFile);
    void flash(Source source);
    void toggleFirmware();
    void firmwareDisk(bool save);
    void syncMode(bool enabled);
    QAbstractButton *modeButton;
    QAbstractButton *midiTestButton;
    QAbstractButton *exportButton;
    bool firmwareMode = false;
    void message(const QString &text);
    bool canReplace();
    Mc80Drive *drive;
    bool compact;
    bool shift = false;
    int entry = -1;
    Page page = SongPlay;
    Field field = Tempo;
    QElapsedTimer tap;
    QList<QPair<QWidget *, QRect>> controls;
};
