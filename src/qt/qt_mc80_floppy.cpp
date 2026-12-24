// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_mc80_floppy.hpp"

#include <86box/disksizes.h>
#include <QBitArray>
#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QLockFile>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QtEndian>

namespace MC80 {
namespace {
    QString tr(const char *s)
    {
        return QCoreApplication::translate("Mc80Floppy", s);
    }

    struct Layout {
        explicit Layout(int bytes)
            : size(disk_sizes[bytes == Floppy::dd ? 5 : 8])
            , fatBytes(size.spfat * 512)
            , root(512 + 2 * fatBytes)
            , data(root + size.root_dir_entries * 32)
            , cluster(size.spc * 512)
            , limit(2 + (bytes - data) / cluster)
        {
        }
        const disk_size_t &size;
        const int fatBytes, root, data, cluster, limit;
        int offset(int n) const { return data + (n - 2) * cluster; }
    };

    quint16 word(const char *p)
    {
        return qFromLittleEndian<quint16>(p);
    }

    void put(char *p, int n)
    {
        qToLittleEndian<quint16>(n, p);
    }

    // Two packed FAT12 entries share the middle byte.
    int link(const char *fat, int n)
    {
        return (word(fat + n * 3 / 2) >> ((n & 1) * 4)) & 0xfff;
    }

    void setLink(char *fat, int n, int value)
    {
        char *p = fat + n * 3 / 2;
        int shift = (n & 1) * 4;
        put(p, (word(p) & ~(0xfff << shift)) | (value << shift));
    }

    QByteArray blank(int bytes)
    {
        const Layout l(bytes);
        QByteArray disk(bytes, 0);
        auto *p = disk.data();
        memcpy(p,
            "\xeb\x3c\x90"
            "86BOX5.0",
            11);
        put(p + 11, 512);
        p[13] = l.size.spc;
        put(p + 14, 1);
        p[16] = 2;
        put(p + 17, l.size.root_dir_entries);
        put(p + 19, bytes / 512);
        p[21] = char(l.size.media_desc);
        put(p + 22, l.size.spfat);
        put(p + 24, l.size.sectors);
        put(p + 26, l.size.sides);
        p[38] = 0x29;
        qToLittleEndian<quint32>(QRandomGenerator::global()->generate(), p + 39);
        memcpy(p + 43, "NO NAME    FAT12   ", 19);
        put(p + 510, 0xaa55);
        for (int start : {512, 512 + l.fatBytes}) {
            p[start] = p[21];
            put(p + start + 1, 0xffff);
        }
        return disk;
    }

    QByteArray readImage(const QString &path)
    {
        QFileInfo info(path);
        QFile file(path);
        if (info.isSymLink() || !info.isFile() || (info.size() != Floppy::dd && info.size() != Floppy::hd)
            || !file.open(QIODevice::ReadOnly))
            return {};
        auto bytes = file.read(Floppy::hd + 1);
        return bytes.size() == info.size() && file.error() == QFile::NoError ? bytes : QByteArray();
    }
} // namespace

bool
Floppy::parse()
{
    if (capacity() != dd && capacity() != hd)
        return false;
    const Layout l(capacity());
    const char *p = image.constData(), *fat = p + 512;
    if (word(p + 11) != 512 || p[13] != l.size.spc || word(p + 14) != 1 || p[16] != 2
        || word(p + 17) != l.size.root_dir_entries || word(p + 19) != capacity() / 512
        || uchar(p[21]) != l.size.media_desc || word(p + 22) != l.size.spfat || word(p + 24) != l.size.sectors
        || word(p + 26) != 2 || fat[0] != p[21] || word(fat + 1) != 0xffff || memcmp(fat, fat + l.fatBytes, l.fatBytes))
        return false;

    // Check every file, including non-songs, before trusting the free cluster map.
    QBitArray used(l.limit);
    struct Directory {
        QString path;
        QByteArray entries;
    };
    QList<Directory> pending;
    pending.append({{}, image.mid(l.root, l.data - l.root)});
    while (!pending.isEmpty()) {
        const auto dir = pending.takeLast();
        for (int i = 0; i < dir.entries.size(); i += 32) {
            const char *e = dir.entries.constData() + i;
            if (!*e)
                break;
            if (uchar(*e) == 0xe5 || (e[11] & 8) || *e == '.')
                continue;
            const bool folder = e[11] & 16;
            const quint32 bytes = qFromLittleEndian<quint32>(e + 28);
            int n = word(e + 26);
            if (!n && !folder && !bytes)
                continue;
            QByteArray contents;
            do {
                if (n < 2 || n >= l.limit || used.testBit(n))
                    return false;
                used.setBit(n);
                contents.append(p + l.offset(n), l.cluster);
                n = link(fat, n);
            } while (n < 0xff8);
            QString name = dir.path + QString::fromLatin1(e, 8).trimmed();
            const QString ext = QString::fromLatin1(e + 8, 3).trimmed().toUpper();
            if (!ext.isEmpty())
                name += "." + ext;
            if (folder) {
                if (dir.path.size() > 512)
                    return false;
                pending.append({name + "/", contents});
            } else {
                if (bytes > quint32(contents.size()) || bytes <= quint32(contents.size() - l.cluster))
                    return false;
                if (ext == "MID" || ext == "SVQ") {
                    if (files.contains(name))
                        return false;
                    contents.truncate(bytes);
                    files.insert(name, contents);
                }
            }
        }
    }
    for (int i = 2; i < l.limit; ++i)
        if (!link(fat, i))
            freeBytes += l.cluster;
    return true;
}

bool
Floppy::validImage(const QByteArray &bytes)
{
    Floppy disk;
    disk.image = bytes;
    return disk.parse();
}

QString
Floppy::insert(const QString &path)
{
    Floppy next;
    next.filename = QFileInfo(path).absoluteFilePath();
    next.image = readImage(next.filename);
    if (!next.parse())
        return tr("Choose a readable, intact 720 KB or 1.44 MB FAT12 floppy image.");
    *this = std::move(next);
    return {};
}

QString
Floppy::create(const QString &path, int bytes)
{
    if (bytes != dd && bytes != hd)
        return tr("Unsupported floppy size.");
    Floppy next;
    next.filename = QFileInfo(path).absoluteFilePath();
    next.image = blank(bytes);
    next.protectedDisk = false;
    if (!next.parse())
        return tr("Cannot validate the new disk.");
    const auto problem = writeNew(next.filename, next.image);
    if (!problem.isEmpty())
        return problem;
    *this = std::move(next);
    return {};
}

QString
Floppy::writeNew(const QString &path, const QByteArray &image)
{
    if (image.size() != dd && image.size() != hd)
        return tr("Unsupported floppy size.");
    QTemporaryFile temp(path + ".XXXXXX");
    if (!temp.open())
        return temp.errorString();
    if (temp.write(image) != image.size() || !temp.flush())
        return tr("Could not write the entire image. Check available space and try again.");
    if (!temp.rename(path))
        return tr("Cannot create this image. Choose a new filename in a writable folder.");
    temp.setAutoRemove(false);
    return {};
}

QString
Floppy::commit(QByteArray data)
{
    if (protectedDisk || filename.isEmpty() || !QFileInfo(filename).isWritable())
        return tr("The disk is write-protected or unavailable.");
    Floppy next;
    next.filename = filename;
    next.protectedDisk = false;
    next.image = std::move(data);
    if (!next.parse())
        return tr("Cannot validate the updated disk.");
    QLockFile lock(filename + ".mc80.lock");
    if (!lock.tryLock())
        return tr("Cannot lock the disk for writing.");
    QSaveFile out(filename);
    if (!out.open(QIODevice::WriteOnly) || out.write(next.image) != capacity())
        return out.errorString();
    if (readImage(filename) != image)
        return tr("The image changed outside 86Box. Reinsert it before saving.");
    if (!out.commit())
        return out.errorString();
    *this = std::move(next);
    return {};
}

QString
Floppy::format()
{
    return filename.isEmpty() ? tr("Insert a disk first.") : commit(blank(capacity()));
}

QString
Floppy::add(const QString &name, const QByteArray &contents)
{
    static const QRegularExpression valid("\\A[A-Z0-9_-]{1,8}\\.(MID|SVQ)\\z");
    if (protectedDisk || filename.isEmpty())
        return tr("Insert a writable disk first.");
    if (!valid.match(name).hasMatch() || contents.isEmpty())
        return tr("Use one to eight letters, digits, underscores or hyphens and a MID or SVQ extension.");
    if (contents.size() > freeBytes)
        return tr("There is not enough space on the disk.");
    const auto shortName = name.section('.', 0, 0).toLatin1().leftJustified(8) + name.right(3).toLatin1();
    const Layout l(capacity());
    QByteArray copy = image;
    auto *p = copy.data();
    char *entry = nullptr;
    for (int i = l.root; i < l.data; i += 32) {
        if (!p[i] || uchar(p[i]) == 0xe5) {
            if (!entry)
                entry = p + i;
            if (!p[i])
                break;
        } else if (!QByteArray(p + i, 11).compare(shortName, Qt::CaseInsensitive))
            return tr("That filename is already in use. Choose another name.");
    }
    if (!entry)
        return tr("The disk's root directory is full.");
    if (!*entry && entry + 32 < p + l.data)
        entry[32] = 0;
    memset(entry, 0, 32);
    memcpy(entry, shortName.constData(), 11);
    entry[11] = 0x20;
    auto now = QDateTime::currentDateTime();
    auto t = now.time();
    auto date = now.date();
    put(entry + 22, (t.hour() << 11) | (t.minute() << 5) | (t.second() / 2));
    put(entry + 24, ((date.year() - 1980) << 9) | (date.month() << 5) | date.day());
    qToLittleEndian<quint32>(contents.size(), entry + 28);
    int last = 0, pos = 0;
    auto *fat = p + 512;
    for (int n = 2; n < l.limit && pos < contents.size(); ++n) {
        if (link(fat, n))
            continue;
        if (last)
            setLink(fat, last, n);
        else
            put(entry + 26, n);
        const int count = qMin(l.cluster, int(contents.size()) - pos);
        memcpy(p + l.offset(n), contents.constData() + pos, count);
        pos += count;
        last = n;
    }
    if (pos != contents.size())
        return tr("The disk is full.");
    setLink(fat, last, 0xfff);
    memcpy(fat + l.fatBytes, fat, l.fatBytes);
    return commit(std::move(copy));
}
} // namespace MC80
