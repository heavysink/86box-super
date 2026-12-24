// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QMap>
#include <QString>
#include <QByteArray>

namespace MC80 {
// A private, sector-ordered FAT12 disk. Never attach it to the PC's FDC.
class Floppy {
public:
    static constexpr int dd = 720 * 1024, hd = 1440 * 1024;

    static bool validImage(const QByteArray &bytes);
    QString insert(const QString &path);
    QString create(const QString &path, int bytes);
    static QString writeNew(const QString &path, const QByteArray &image);
    QString format();
    QString add(const QString &name, const QByteArray &contents);
    void eject() { *this = {}; }

    const QString &path() const { return filename; }
    const QMap<QString, QByteArray> &songs() const { return files; }
    int capacity() const { return image.size(); }
    int available() const { return freeBytes; }
    bool protectedDisk = true;

private:
    bool parse();
    QString commit(QByteArray data);
    QString filename;
    QByteArray image;
    QMap<QString, QByteArray> files;
    int freeBytes = 0;
};
}
