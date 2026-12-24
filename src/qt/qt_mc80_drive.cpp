// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_mc80_drive.hpp"
#include "qt_mc80_song.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>

using MC80::seq;

Mc80Drive::Mc80Drive(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("MC-80EX — Disk Utility"));
    setMinimumWidth(600);
    auto *layout = new QGridLayout(this);
    auto button = [this](QGridLayout *grid, int row, int col, QString title, auto action) {
        auto *b = new QPushButton(title, this);
        grid->addWidget(b, row, col);
        connect(b, &QPushButton::clicked, this, action);
        return b;
    };
    info = new QLabel(this);
    info->setTextFormat(Qt::PlainText);
    info->setWordWrap(true);
    layout->addWidget(info, 0, 0, 1, 4);
    protect = new QCheckBox(tr("Write protect"), this);
    layout->addWidget(protect, 0, 4);
    connect(protect, &QCheckBox::clicked, this, [this](bool on) {
        disk.protectedDisk = on;
        refresh(false);
    });
    button(layout, 1, 0, tr("Insert…"), [this] { choose(0); });
    eject = button(layout, 1, 1, tr("Eject"), [this] {
        disk.eject();
        refresh(true);
    });
    auto *size = new QComboBox(this);
    size->setAccessibleName(tr("New image size"));
    size->addItem(tr("2HD · 1.44 MB"), MC80::Floppy::hd);
    size->addItem(tr("2DD · 720 KB"), MC80::Floppy::dd);
    layout->addWidget(size, 1, 2);
    button(layout, 1, 3, tr("New…"), [this, size] { choose(size->currentData().toInt()); });
    format = button(layout, 1, 4, tr("Format…"), [this] {
        auto *box = new QMessageBox(QMessageBox::Warning, tr("Format floppy"),
            tr("Erase all files on this image?\n%1").arg(disk.path()), QMessageBox::Yes | QMessageBox::Cancel, this);
        box->setTextFormat(Qt::PlainText);
        box->setDefaultButton(QMessageBox::Cancel);
        box->setAttribute(Qt::WA_DeleteOnClose);
        connect(box, &QMessageBox::finished, this, [this](int choice) {
            if (choice == QMessageBox::Yes) {
                auto problem = disk.format();
                if (!problem.isEmpty())
                    error(problem);
                else
                    refresh(true);
            }
        });
        box->open();
    });

    auto list = [this, layout](int col, int span, QString title, QListWidget *&items) {
        auto *group = new QGroupBox(title, this);
        auto *grid = new QGridLayout(group);
        items = new QListWidget(group);
        items->setAccessibleName(title);
        grid->addWidget(items, 0, 0, 1, 2);
        layout->addWidget(group, 2, col, 1, span);
        return grid;
    };
    auto *files = list(0, 3, tr("Floppy songs"), songs);
    auto *chain = list(3, 2, tr("Chain Play"), steps);
    steps->setDragDropMode(QAbstractItemView::InternalMove);
    steps->setToolTip(tr("Drag songs to change playback order."));
    connect(songs, &QListWidget::itemDoubleClicked, this, [this] { load(true, false); });
    button(files, 1, 0, tr("Load"), [this] { load(false, false); });
    button(files, 1, 1, tr("Quick Play"), [this] { load(true, false); });
    copy = button(files, 2, 0, tr("Import song…"), [this] { importSong(); });
    save = button(files, 2, 1, tr("Save take…"), [this] { saveTake(); });
    button(chain, 1, 0, tr("Add →"), [this] {
        if (steps->count() >= 100)
            error(tr("A chain holds up to 100 songs."));
        else if (songs->currentItem())
            steps->addItem(songs->currentItem()->text());
    });
    button(chain, 1, 1, tr("Remove"), [this] { delete steps->takeItem(steps->currentRow()); });
    button(chain, 2, 0, tr("Clear"), [this] { steps->clear(); });
    button(chain, 2, 1, tr("Play chain"), [this] { load(true, true); });
    button(layout, 3, 4, tr("Close"), [this] { reject(); });
    refresh(true);
}

QString
Mc80Drive::status() const
{
    if (disk.path().isEmpty())
        return tr("DISK  /  INSERT");
    return QString("%1    %2 KB    %3")
        .arg(disk.capacity() == MC80::Floppy::hd ? "2HD" : "2DD")
        .arg(disk.available() / 1024)
        .arg(disk.protectedDisk ? "LOCK" : "FREE");
}

bool
Mc80Drive::mounted(const QString &path) const
{
    return !disk.path().isEmpty() && QFileInfo(disk.path()) == QFileInfo(path);
}

void
Mc80Drive::refresh(bool changed)
{
    const bool inserted = !disk.path().isEmpty();
    info->setText(inserted ? tr("%1  ·  %2 KB free").arg(QFileInfo(disk.path()).fileName()).arg(disk.available() / 1024)
                           : tr("Insert a floppy image or create a new disk."));
    info->setToolTip(disk.path());
    protect->setEnabled(inserted && QFileInfo(disk.path()).isWritable());
    protect->setChecked(disk.protectedDisk);
    eject->setEnabled(inserted);
    for (auto *b : {format, save, copy})
        b->setEnabled(inserted && !disk.protectedDisk);
    if (changed)
        steps->clear();
    songs->clear();
    songs->addItems(disk.songs().keys());
    songs->setCurrentRow(0);
    if (inserted)
        activity.start();
}

void
Mc80Drive::error(const QString &text)
{
    auto *box = new QMessageBox(QMessageBox::Warning, windowTitle(), text, QMessageBox::Ok, this);
    box->setTextFormat(Qt::PlainText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

void
Mc80Drive::choose(int bytes)
{
    auto *dialog = new QFileDialog(this, bytes ? tr("Create floppy image") : tr("Insert floppy image"), {},
        tr("Floppy images (*.img *.ima *.IMG *.IMA)"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(bytes ? QFileDialog::AnyFile : QFileDialog::ExistingFile);
    if (bytes) {
        dialog->setAcceptMode(QFileDialog::AcceptSave);
        dialog->setDefaultSuffix("img");
        dialog->setOption(QFileDialog::DontConfirmOverwrite); // Creation never replaces a file.
    }
    connect(dialog, &QFileDialog::fileSelected, this, [this, bytes](const QString &path) {
        const auto problem = bytes ? disk.create(path, bytes) : disk.insert(path);
        if (!problem.isEmpty())
            error(problem);
        else
            refresh(true);
    });
    dialog->open();
}

void
Mc80Drive::add(const QByteArray &bytes, const QString &name, bool recording)
{
    auto *prompt = new QInputDialog(this);
    prompt->setWindowTitle(tr("Write song to floppy"));
    prompt->setAttribute(Qt::WA_DeleteOnClose);
    prompt->setLabelText(tr("Filename before %1 (1–8 letters, digits, - or _)").arg(name.right(4)));
    prompt->setTextValue(name.left(name.size() - 4).left(8));
    connect(prompt, &QInputDialog::textValueSelected, this, [this, bytes, name, recording](QString base) {
        const QString file = base.trimmed().toUpper() + name.right(4);
        auto problem = disk.add(file, bytes);
        if (!problem.isEmpty()) {
            error(problem);
            return;
        }
        refresh(false);
        songs->setCurrentRow(disk.songs().keys().indexOf(file));
        if (recording) {
            std::lock_guard lock(MC80::mutex);
            seq.dirty = false;
            seq.song.title = file.toStdString();
        }
    });
    prompt->open();
}

static bool
decode(const QString &name, const QByteArray &data, MC80::Song &song)
{
    return name.endsWith(".SVQ") ? MC80::readSvq(data, song) : MC80::readMidi(data, song);
}

void
Mc80Drive::importSong()
{
    auto *dialog = new QFileDialog(this, tr("Copy song to floppy"), {}, tr("Songs (*.mid *.MID *.svq *.SVQ)"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(QFileDialog::ExistingFile);
    connect(dialog, &QFileDialog::fileSelected, this, [this](const QString &path) {
        QFile file(path);
        if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) {
            error(tr("Cannot open this song."));
            return;
        }
        const auto name = QFileInfo(path).fileName().toUpper();
        if (!name.endsWith(".MID") && !name.endsWith(".SVQ")) {
            error(tr("Choose a MID or SVQ file."));
            return;
        }
        const auto data = file.read(disk.available() + 1);
        MC80::Song song;
        if (data.size() > disk.available())
            error(tr("There is not enough space on the disk."));
        else if (file.error() != QFile::NoError || !decode(name, data, song))
            error(tr("Unsupported or damaged song."));
        else
            add(data, name, false);
    });
    dialog->open();
}

void
Mc80Drive::saveTake()
{
    MC80::Song take;
    {
        std::unique_lock lock(MC80::mutex);
        if (!seq.dirty || seq.recording) {
            lock.unlock();
            error(tr("Record a take and press Stop before saving."));
            return;
        }
        take = seq.song;
    }
    int n = 1;
    QString name;
    do {
        name = QString("TAKE%1.MID").arg(n++, 4, 10, QChar('0'));
    } while (disk.songs().contains(name));
    add(MC80::writeMidi(take, true), name, true);
}

void
Mc80Drive::load(bool play, bool chain)
{
    QStringList names;
    if (chain) {
        for (int i = 0; i < steps->count(); ++i)
            names.append(steps->item(i)->text());
    } else if (songs->currentItem())
        names.append(songs->currentItem()->text());
    if (names.isEmpty()) {
        error(chain ? tr("Add songs to the chain first.") : tr("Select a song on the disk first."));
        return;
    }

    // Decode before replacing the current song, never on the audio thread.
    std::vector<MC80::Song> queue;
    unsigned total = 0, bytes = 0;
    for (const auto &name : names) {
        const auto data = disk.songs().value(name);
        bytes += data.size();
        if (bytes > MC80::maxBytes) {
            error(tr("The chain exceeds 8 MiB."));
            return;
        }
        MC80::Song song;
        if (!decode(name, data, song)) {
            error(tr("Unsupported or damaged song: %1").arg(name));
            return;
        }
        total += song.events.size();
        if (total > MC80::maxEvents) {
            error(tr("The chain exceeds 200,000 events."));
            return;
        }
        song.title = name.toStdString();
        queue.push_back(std::move(song));
    }
    std::unique_lock lock(MC80::mutex);
    if (seq.dirty || seq.recording) {
        lock.unlock();
        error(tr("Stop and save the current recording first."));
        return;
    }
    seq.load(std::move(queue.front()));
    queue.erase(queue.begin());
    seq.chain = std::move(queue);
    seq.playing = play;
    lock.unlock();
    activity.start();
    accept();
}
