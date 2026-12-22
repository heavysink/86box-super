// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "qt_mc80_floppy.hpp"
#include <QDialog>
#include <QElapsedTimer>

class QLabel;
class QListWidget;
class QCheckBox;
class QPushButton;

class Mc80Drive final : public QDialog {
public:
    explicit Mc80Drive(QWidget *parent);
    QString status() const;
    bool active() const { return activity.isValid() && activity.elapsed() < 350; }
    bool mounted(const QString &path) const;

private:
    void refresh(bool changed);
    void error(const QString &text);
    void choose(int bytes);
    void add(const QByteArray &bytes, const QString &name, bool recording);
    void importSong();
    void saveTake();
    void load(bool play, bool chain);

    MC80::Floppy disk;
    QElapsedTimer activity;
    QLabel *info;
    QListWidget *songs, *steps;
    QCheckBox *protect;
    QPushButton *format, *eject, *save, *copy;
};
