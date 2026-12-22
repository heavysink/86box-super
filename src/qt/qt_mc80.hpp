// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QElapsedTimer>
#include <QWidget>

class Mc80Drive;

class Mc80Panel final : public QWidget {
public:
    Mc80Panel(QWidget *parent, bool compact);
    void setCompact(bool compact);
    QSize sizeHint() const override;

private:
    enum Page { SongPlay, Tools, Midi, Board };
    enum Field { Tempo, Position, Transpose, Track };
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void adjust(int value, bool relative);
    void function(int number);
    void chooseFile(bool save, bool flash = false);
    void demo();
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
