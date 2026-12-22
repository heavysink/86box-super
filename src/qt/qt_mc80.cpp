// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_mc80.hpp"
#include "qt_mc80_drive.hpp"
#include "qt_mc80_song.hpp"
#include "qt_midipanel.hpp"

#include <QAbstractButton>
#include <QFileDialog>
#include <QMessageBox>
#include <QPainter>
#include <QSaveFile>
#include <algorithm>

using MC80::seq;

namespace {
constexpr int measure = MC80::quarter * 4;
const QRect lcdRect(195, 278, 448, 124);
const QColor white("#eff0f5"), cyan("#8ee7e4"), ink("#102e25");

class Key final : public QAbstractButton {
public:
    bool slot = false;
    Key(QWidget *parent, const QColor &color)
        : QAbstractButton(parent)
        , color(color)
    {
    }

private:
    QColor color;
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled())
            p.setOpacity(.45);
        QRect cap = rect().adjusted(1, 1, -1, -3);
        p.setPen(QPen(hasFocus() ? QColor("#ffce89") : QColor("#171721"), 1.5));
        p.setBrush(QColor("#10101a"));
        p.drawRoundedRect(cap.translated(0, 2), 3, 3);
        if (isDown() || isChecked())
            cap.translate(0, 2);
        QLinearGradient face(cap.topLeft(), cap.bottomLeft());
        face.setColorAt(0, color.lighter(155));
        face.setColorAt(.18, underMouse() ? color.lighter(120) : color);
        face.setColorAt(1, color.darker(128));
        p.setBrush(face);
        p.drawRoundedRect(cap, 3, 3);
        if (slot) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#08090f"));
            p.drawRoundedRect(QRectF(width() * .035, height() * .22, width() * .93, height() * .25), 2, 2);
            p.fillRect(QRectF(width() * .39, height() * .43, width() * .22, height() * .37), QColor("#11131a"));
            p.fillRect(QRectF(width() * .80, height() * .56, width() * .14, height() * .22), QColor("#767884"));
            return;
        }
        p.setPen(color.lightness() < 150 ? white : QColor("#343543"));
        QFont font = p.font();
        font.setPixelSize(qMax(7, height() / 2));
        p.setFont(font);
        p.drawText(cap, Qt::AlignCenter, text());
    }
};
} // namespace

QSize
Mc80Panel::sizeHint() const
{
    return compact ? lcdRect.size() * 2 : QSize(1100, 900);
}

Mc80Panel::Mc80Panel(QWidget *parent, bool compact)
    : QWidget(parent)
    , drive(new Mc80Drive(this))
    , compact(compact)
{
    connect(drive, &QDialog::accepted, this, [this] {
        page = SongPlay;
        entry = -1;
    });
    const QColor dark("#282935"), grey("#c5c8cc"), rubber("#d5d8c9");
    auto key = [&](QString name, QRect rect, QColor color, auto action, int shortcut = 0, QString symbol = {}) {
        auto *button = new Key(this, color);
        controls.append({button, rect});
        button->setAccessibleName(name);
        button->setText(symbol);
        if (shortcut)
            button->setShortcut(QKeySequence(shortcut));
        button->setToolTip(shortcut ? name + "  " + QKeySequence(shortcut).toString() : name);
        connect(button, &QAbstractButton::clicked, this, action);
        return button;
    };
    auto setField = [this](Field f) {
        field = f;
        entry = -1;
    };
    auto *volume = new PanelDial(this);
    controls.append({volume, {73, 115, 58, 58}});
    volume->setRange(0, 100);
    {
        std::lock_guard lock(MC80::mutex);
        volume->setValue(seq.volume);
    }
    volume->setAccessibleName(tr("Expansion output level"));
    volume->setToolTip(volume->accessibleName());
    connect(volume, &QDial::valueChanged, this, [](int n) {
        std::lock_guard lock(MC80::mutex);
        seq.volume = n;
    });
    for (int i = 0; i < 16; ++i) {
        int col = i % 8;
        key(tr("Track %1").arg(i + 1), {240 + col * 43 + (col >= 4 ? 13 : 0), i >= 8 ? 104 : 159, 32, 28}, rubber,
            [this, i, setField] {
                setField(Track);
                std::lock_guard lock(MC80::mutex);
                seq.selected = i;
                if (shift)
                    return;
                if (seq.solo)
                    seq.solo = 1 << i;
                else
                    seq.mute ^= 1 << i;
                seq.silenceMuted();
            });
    }
    key("Tempo / Beat", {158, 104, 45, 28}, rubber, [=] { setField(Tempo); });
    key("Solo", {623, 104, 46, 28}, rubber, [] {
        std::lock_guard lock(MC80::mutex);
        seq.solo = seq.solo ? 0 : 1 << seq.selected;
        seq.silenceMuted();
    });
    key("Minus One", {623, 159, 46, 28}, rubber, [] {
        std::lock_guard lock(MC80::mutex);
        seq.solo = 0;
        seq.mute = seq.mute == (1 << seq.selected) ? 0 : 1 << seq.selected;
        seq.silenceMuted();
    });
    auto inactive = [&](QString name, QRect r, QColor color) {
        auto *button = key(name, r, color, [] { });
        button->setToolTip(name + tr(" (unavailable)"));
        button->setEnabled(false);
    };
    inactive("Pattern", {158, 159, 45, 28}, rubber);
    inactive("Arpeggiator", {704, 104, 46, 28}, rubber);
    inactive("Phrase sequence", {704, 159, 46, 28}, rubber);
    key("Tools", {97, 470, 52, 30}, dark, [this] { page = Tools; }, Qt::Key_T);
    for (int n = 1; n <= 6; ++n)
        key(
            QString("F%1").arg(n), {204 + (n - 1) * 75, 470, 52, 30}, dark, [this, n] { function(n); },
            Qt::Key_F1 + n - 1);
    key(
        "Exit", {687, 470, 52, 30}, dark,
        [this] {
            page = SongPlay;
            entry = -1;
        },
        Qt::Key_Escape);
    key("Sequencer", {97, 595, 57, 30}, grey, [this] { page = SongPlay; });
    key("Chain Play", {169, 595, 57, 30}, grey, [this] { drive->open(); });
    key("Disk Utility", {89, 858, 308, 32}, dark, [this] { drive->open(); }, Qt::Key_D)->slot = true;
    key("Transpose", {365, 595, 57, 30}, grey, [=] { setField(Transpose); });
    key("Tempo", {437, 595, 57, 30}, grey, [=] { setField(Tempo); });
    key("Select", {509, 595, 57, 30}, grey, [this] { chooseFile(false); });
    const char *seekNames[] = {"Top", "Bwd", "Fwd", "End"};
    const int nav[] = {Qt::Key_Home, Qt::Key_Left, Qt::Key_Right, Qt::Key_End};
    for (int i = 0; i < 4; ++i)
        key(
            seekNames[i], {97 + i * 68, 674, 56, 30}, white,
            [i] {
                std::lock_guard lock(MC80::mutex);
                if (seq.recording)
                    return;
                if (i == 0)
                    seq.rewind();
                else
                    seq.seek(i == 3 ? seq.song.end : seq.tick + (i == 1 ? -measure : measure));
            },
            nav[i]);
    key(
        "Stop", {96, 765, 80, 44}, white,
        [] {
            std::lock_guard lock(MC80::mutex);
            seq.stop();
        },
        Qt::Key_S, "■");
    key(
        "Play", {190, 765, 80, 44}, white,
        [this] {
            std::unique_lock lock(MC80::mutex);
            if (seq.recording)
                return;
            if (seq.song.events.empty()) {
                lock.unlock();
                chooseFile(false);
                return;
            }
            if (seq.tick >= seq.song.end)
                seq.rewind();
            seq.playing = true;
        },
        Qt::Key_P, "▶");
    key(
        "Rec", {284, 765, 80, 44}, QColor("#df455b"),
        [this] {
            if (canReplace()) {
                page = SongPlay;
                std::lock_guard lock(MC80::mutex);
                seq.record();
            }
        },
        Qt::Key_R, "●");
    key("Repeat", {365, 674, 57, 30}, grey, [] {
        std::lock_guard lock(MC80::mutex);
        seq.repeat = !seq.repeat;
    });
    key("Shift", {509, 674, 57, 30}, grey, [this](bool on) { shift = on; })->setCheckable(true);
    for (int i = 0; i < 4; ++i)
        key(tr("Mark %1").arg(i + 1), {388 + i * 68, 773, 56, 30}, grey, [this, i] {
            std::lock_guard lock(MC80::mutex);
            if (shift || seq.marks[i] < 0)
                seq.marks[i] = seq.tick;
            else if (!seq.recording)
                seq.seek(seq.marks[i]);
        });
    key("Tap", {680, 765, 69, 44}, grey, [this, setField] {
        setField(Tempo);
        if (tap.isValid() && tap.elapsed() >= 200 && tap.elapsed() <= 3000)
            adjust(60000 / tap.elapsed(), false);
        tap.start();
    });
    auto *value = new PanelDial(this);
    controls.append({value, {640, 535, 150, 150}});
    value->setRange(0, 99);
    value->wheel = true;
    value->setWrapping(true);
    value->setAccessibleName(tr("Value"));
    value->setToolTip(value->accessibleName());
    connect(value, &QDial::valueChanged, this, [this, prev = 0](int n) mutable {
        adjust((n - prev + 150) % 100 - 50, true);
        prev = n;
    });
    const QRect cursor[] = {{889, 305, 54, 29}, {889, 396, 54, 29}, {819, 351, 54, 29}, {959, 351, 54, 29}};
    for (int i = 0; i < 4; ++i)
        key(
            QStringList{"Up", "Down", "Left", "Right"}[i], cursor[i], dark,
            [=] { setField(Field((field + (i % 2 ? 1 : 3)) % 4)); }, 0, QStringList{"▲", "▼", "◀", "▶"}[i]);
    key("Dec", {850, 470, 56, 30}, dark, [this] { adjust(-1, true); }, Qt::Key_Down);
    key("Inc", {926, 470, 56, 30}, dark, [this] { adjust(1, true); }, Qt::Key_Up);
    for (int n = 0; n <= 9; ++n)
        key(
            QString::number(n), {819 + (n ? (n - 1) % 3 : 0) * 70, n ? 707 - (n - 1) / 3 * 66 : 773, 54, 30}, dark,
            [this, n] { entry = (std::max(0, entry) * 10 + n) % 10000; }, Qt::Key_0 + n);
    key(
        "Enter", {959, 773, 54, 30}, dark,
        [this] {
            if (entry >= 0)
                adjust(shift ? -entry : entry, false);
        },
        Qt::Key_Return);
    setCompact(compact);
}

void
Mc80Panel::setCompact(bool value)
{
    compact = value;
    for (const auto &control : controls)
        control.first->setVisible(!compact);
}

void
Mc80Panel::adjust(int value, bool relative)
{
    entry = -1;
    std::lock_guard lock(MC80::mutex);
    if (seq.recording)
        return;
    switch (field) {
        case Tempo:
            seq.setBpm(std::clamp(value + (relative ? qRound(60000000.0 / seq.speed()) : 0), 20, 300));
            break;
        case Position:
            seq.seek((value + (relative ? seq.tick / measure : -1)) * measure);
            break;
        case Transpose:
            seq.silence |= seq.sounding;
            seq.transpose = std::clamp(value + (relative ? seq.transpose : 0), -24, 24);
            break;
        case Track:
            seq.selected = std::clamp(value + (relative ? seq.selected : -1), 0, 15);
            break;
    }
}

void
Mc80Panel::message(const QString &text)
{
    auto *box = new QMessageBox(QMessageBox::Information, "MC-80EX", text, QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

bool
Mc80Panel::canReplace()
{
    std::unique_lock lock(MC80::mutex);
    if (!seq.recording && !seq.dirty)
        return true;
    lock.unlock();
    message(tr("Stop recording first. Use Sequencer → F2 to save the take or Tools → F1 to discard it."));
    return false;
}

void
Mc80Panel::function(int n)
{
    entry = -1;
    if (page == Tools && n == 1) {
        auto *box = new QMessageBox(QMessageBox::Question, "MC-80EX",
            tr("Discard the current song and any unsaved recording?"), QMessageBox::Discard | QMessageBox::Cancel,
            this);
        box->setDefaultButton(QMessageBox::Cancel);
        box->setAttribute(Qt::WA_DeleteOnClose);
        connect(box, &QMessageBox::finished, this, [this](int choice) {
            if (choice == QMessageBox::Discard) {
                std::lock_guard lock(MC80::mutex);
                seq.load({});
                page = SongPlay;
            }
        });
        box->open();
    } else if (page == Tools && n == 3)
        page = Midi;
    else if (page == Tools && n == 5)
        drive->open();
    else if (page == Midi && n == 6)
        page = Board;
    else if (page == Board && n == 6)
        demo();
    else if (page == Board && (n == 2 || n == 3 || n == 5)) {
        std::lock_guard lock(MC80::mutex);
        seq.stop();
        if (n != 5)
            seq.reset = n;
    } else if (page == SongPlay) {
        if (n == 1 || n == 2)
            chooseFile(n == 2);
        else if (n == 3)
            field = Position;
        else if (n == 4) {
            std::lock_guard lock(MC80::mutex);
            seq.setBpm(0);
        } else if (n == 5)
            page = Board;
        else if (n == 6)
            demo();
    }
}

static bool
loadSong(const QString &path, bool flash)
{
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly))
        return false;
    MC80::Song song;
    const auto data = file.read((flash ? 1048576 : MC80::maxBytes) + 1);
    if (file.error() != QFile::NoError || !(flash ? MC80::readDemo(data, song) : MC80::readMidi(data, song)))
        return false;
    if (!flash)
        song.title = QFileInfo(path).completeBaseName().toStdString();
    std::lock_guard lock(MC80::mutex);
    if (seq.dirty || seq.recording)
        return false;
    seq.load(std::move(song));
    seq.playing = flash;
    return true;
}

void
Mc80Panel::demo()
{
    if (!canReplace())
        return;
    QString folder;
    {
        std::lock_guard lock(MC80::mutex);
        folder = QString::fromStdString(seq.folder);
    }
    if (!folder.isEmpty()) {
        for (const auto *name : {"MITK1.ROM", "mc80/MITK1.ROM", "../mc80/MITK1.ROM"})
            if (loadSong(QDir(folder).filePath(name), true))
                return;
    }
    chooseFile(false, true);
}

void
Mc80Panel::chooseFile(bool save, bool flash)
{
    if (!save && !canReplace())
        return;
    if (save) {
        std::unique_lock lock(MC80::mutex);
        if (seq.recording || !seq.dirty) {
            lock.unlock();
            message(tr("Press Rec to record guest MIDI, then Stop before saving."));
            return;
        }
    }
    auto *dialog = new QFileDialog(this,
        flash      ? tr("Open MC-80 v1.15 MITK1.ROM")
            : save ? tr("Save recording")
                   : tr("Load song"),
        {}, flash ? tr("MC-80 flash (*.ROM *.rom *.bin)") : tr("Standard MIDI files (*.mid *.midi *.MID)"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setAcceptMode(save ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
    dialog->setFileMode(save ? QFileDialog::AnyFile : QFileDialog::ExistingFile);
    if (save)
        dialog->setDefaultSuffix("mid");
    connect(dialog, &QFileDialog::fileSelected, this, [this, save, flash](const QString &path) {
        if (!save) {
            if (!loadSong(path, flash))
                message(flash ? tr("Expected the 1 MiB MC-80 v1.15 MITK1.ROM image.")
                              : tr("Cannot read this song. Choose a supported format 0 or 1 MIDI file."));
            return;
        }
        if (drive->mounted(path)) {
            message(tr("Use Disk Utility to save to the mounted floppy."));
            return;
        }
        MC80::Song take;
        {
            std::lock_guard lock(MC80::mutex);
            if (!seq.dirty || seq.recording)
                return;
            take = seq.song;
        }
        const auto data = MC80::writeMidi(take);
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
            message(file.errorString());
            return;
        }
        std::lock_guard lock(MC80::mutex);
        seq.dirty = false;
        seq.song.title = QFileInfo(path).completeBaseName().toStdString();
    });
    dialog->open();
}

void
Mc80Panel::resizeEvent(QResizeEvent *)
{
    const auto transform = QTransform::fromScale(width() / 1100., height() / 900.);
    for (const auto &control : controls)
        control.first->setGeometry(transform.mapRect(control.second));
}

void
Mc80Panel::paintEvent(QPaintEvent *)
{
    MC80::Display s;
    QString name;
    bool chained;
    {
        std::lock_guard lock(MC80::mutex);
        s = seq;
        name = QString::fromStdString(seq.song.title);
        chained = !seq.chain.empty();
        if (chained)
            name.prepend(QString("%1/%2   ").arg(seq.step + 1).arg(seq.chain.size() + 1));
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    auto label = [&](int x, int y, QString text, int size = 14, QColor color = white, int w = 175) {
        QFont font("DejaVu Sans");
        font.setBold(true);
        font.setPixelSize(size);
        font.setStretch(88);
        p.setFont(font);
        p.setPen(color);
        p.drawText(QRect(x - w / 2, y - size, w, size * 2), Qt::AlignCenter, text);
    };
    auto lamp = [&](int x, int y, bool on, bool green = false) {
        p.setPen(QPen(QColor("#161722"), 2));
        p.setBrush(on ? QColor(green ? "#68ffd0" : "#ff4358") : QColor("#462a37"));
        p.drawEllipse(QPoint(x, y), 7, 7);
        if (on)
            p.fillRect(x - 2, y - 3, 4, 4, white);
    };
    if (compact) {
        p.scale(double(width()) / lcdRect.width(), double(height()) / lcdRect.height());
        p.translate(-lcdRect.topLeft());
    } else {
        p.scale(width() / 1100., height() / 900.);
        QLinearGradient shell(0, 0, 60, 900);
        shell.setColorAt(0, QColor("#333541"));
        shell.setColorAt(.6, QColor("#505361"));
        shell.setColorAt(.94, QColor("#414451"));
        shell.setColorAt(1, QColor("#24252f"));
        p.fillRect(0, 0, 1100, 900, shell);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#696b76"), 2));
        p.drawRoundedRect(56, 318, 988, 531, 14, 14);
        label(473, 23,
            "PHONES         L—OUTPUT—R         CLICK LEVEL         FOOT SW         MIDI OUT 2         MIDI OUT 1       "
            "  MIDI THRU         MIDI IN 2         MIDI IN 1",
            11, white, 890);
        label(954, 23, "POWER", 11);
        p.fillRect(141, 53, 634, 22, QColor("#1e202c"));
        label(458, 64, "TRACK", 17, cyan);
        label(101, 91, "EXPANSION", 12);
        label(101, 105, "OUTPUT LEVEL", 12);
        label(181, 93, "TEMPO/BEAT", 11);
        label(181, 149, "PATTERN", 12);
        for (int i = 0; i < 8; ++i) {
            int x = 256 + i * 43 + (i >= 4 ? 13 : 0);
            for (int j : {0, 8}) {
                int k = i + j, y = j ? 94 : 149;
                label(x, y, QString::number(k + 1), 15, s.muted() & (1 << k) ? QColor("#a5a4af") : white);
                if (s.activity[k] || (s.solo & (1 << k)))
                    p.fillRect(x - 11, y - 12, 22, 3, QColor("#67f3bd"));
            }
        }
        label(299, 137, "RHYTHM", 9);
        label(299, 193, "BASS", 10);
        label(646, 93, "SOLO", 13);
        label(646, 149, "MINUS ONE", 12);
        label(727, 93, "ARPEGGIATOR", 11);
        label(727, 142, "PHRASE", 11);
        label(727, 153, "SEQUENCE", 11);
        label(921, 98, "Roland", 38);
        label(921, 143, "MC-80", 55, white, 252);
        label(921, 179, "M I C R O   C O M P O S E R", 13, cyan, 230);
        p.fillRect(819, 192, 204, 23, QColor("#1f2029"));
        label(920, 203, "E X P A N D E D   MIDI  GS", 14, QColor("#edd1a0"), 205);
        p.fillRect(152, 254, 534, 172, QColor("#101119"));
        p.fillRect(185, 268, 468, 144, QColor("#070811"));
        for (int i = 0; i < 6; ++i) {
            int x = 230 + 75 * i;
            for (int j = 0; j < 5; ++j)
                p.fillRect(x - 12, 429 + j * 4, 24, 2, QColor("#20212c"));
            label(x, 459, "F" + QString::number(i + 1), 15);
        }
        lamp(123, 440, page != SongPlay);
        label(123, 459, "TOOLS");
        label(713, 459, "EXIT");
        label(916, 365, "CURSOR", 13);
        label(878, 459, "DEC/−");
        label(954, 459, "INC/+");
        label(715, 694, "VALUE");
        p.fillRect(93, 536, 137, 22, QColor("#242632"));
        p.fillRect(359, 536, 212, 22, QColor("#242632"));
        label(161, 547, "MODE", 16, cyan);
        label(466, 547, "SONG", 16, cyan);
        lamp(125, 568, page == SongPlay && !chained);
        lamp(197, 568, chained);
        lamp(415, 873, drive->active(), true);
        label(562, 874, drive->status(), 16, cyan, 265);
        label(906, 874, "3.5\"   FLOPPY DISK", 15);
        label(125, 584, "SEQUENCER", 11);
        label(197, 584, "CHAIN PLAY", 11);
        lamp(393, 568, field == Transpose);
        lamp(465, 568, field == Tempo);
        lamp(537, 568, field == Position);
        label(393, 584, "TRANSPOSE", 11);
        label(465, 584, "TEMPO", 12);
        label(537, 584, "SELECT", 12);
        p.fillRect(83, 652, 281, 168, QColor("#282b37"));
        label(125, 663, "|◀ TOP", 12);
        label(193, 663, "◀◀ BWD", 12);
        label(261, 663, "▶▶ FWD", 12);
        label(329, 663, "▶| END", 12);
        label(290, 639, "BEAT", 13);
        lamp(328, 639, (s.playing || s.recording) && s.tick % MC80::quarter < 90, true);
        lamp(230, 729, s.playing, true);
        lamp(324, 729, s.recording);
        label(136, 751, "STOP", 16);
        label(230, 751, "PLAY", 16);
        label(324, 751, "REC", 16);
        lamp(393, 643, s.repeat);
        label(393, 663, "REPEAT");
        label(537, 663, "SHIFT", 14, shift ? cyan : white);
        p.fillRect(382, 714, 273, 22, QColor("#282b37"));
        label(518, 725, "MARK JUMP", 16, cyan);
        for (int i = 0; i < 4; ++i) {
            int x = 416 + i * 68;
            lamp(x, 746, s.marks[i] >= 0);
            label(x, 763, QString::number(i + 1));
            label(x, 813, QStringList{"VERSE", "CHORUS", "BRIDGE", "ENDING"}[i], 11);
        }
        label(714, 751, "TAP", 16);
        const char *digits[]
            = {"0  SPACE", "1  ABC", "2  DEF", "3  GHI", "4  JKL", "5  MNO", "6  PQR", "7  STU", "8  VWX", "9  YZ!"};
        for (int i = 0; i < 10; ++i)
            label(846 + (i ? (i - 1) % 3 : 0) * 70, i ? 695 - (i - 1) / 3 * 66 : 761, digits[i], 13);
        label(986, 761, "ENTER", 13);
    }
    p.fillRect(lcdRect, QColor(isEnabled() ? "#80d599" : "#2c5447"));
    if (!isEnabled())
        return;
    p.translate(lcdRect.topLeft());
    p.setClipRect(0, 0, 448, 124);
    const QStringList pages{"SONG PLAY", "TOOLS", "MIDI", "EXPANSION BOARD"};
    const QStringList fields{"TEMPO", "MEAS", "TRANS", "TRACK"};
    const QStringList keys[]
        = {{"LOAD", "SAVE", "MEAS", "AUTO", "BOARD", "DEMO"}, {"CLEAR", "", "MIDI", "", "DISK", ""},
            {"", "", "", "", "", "EXPBRD"}, {"", "GM ON", "GS RST", "", "STOP", "DEMO"}};
    p.fillRect(4, 4, 181, 24, ink);
    label(95, 16, pages[page], 16, QColor("#92df9d"), 186);
    label(315, 16, s.full ? "MEMORY FULL" : s.recording ? "● REC" : s.playing ? "▶ PLAY" : "■ STOP", 16, ink);
    label(414, 16, s.repeat ? "LOOP" : "A+B", 14, ink);
    label(224, 44, name.isEmpty() ? "VE-GS Pro   /   MIDI THRU" : (s.dirty ? "* " : "") + name.left(31), 20, ink, 445);
    label(224, 67,
        QString("M %1 : %2      ♩ %3      TR %4      KEY %5")
            .arg(s.tick / measure + 1, 3, 10, QChar('0'))
            .arg(s.tick / MC80::quarter % 4 + 1)
            .arg(qRound(60000000.0 / s.speed()))
            .arg(s.selected + 1)
            .arg(s.transpose),
        18, ink, 444);
    label(57, 88, fields[field] + (entry < 0 ? "" : " " + QString::number(entry)), 14, ink, 116);
    for (int i = 0; i < 16; ++i) {
        int x = 121 + i * 20;
        p.fillRect(x, 96 - s.activity[i] / 3, 16, s.activity[i] / 3 + 1, ink);
        if (!(s.muted() & (1 << i)))
            label(x + 8, 86, QString::number(i + 1), 11, ink, 20);
    }
    for (int i = 0; i < 6; ++i) {
        if (!keys[page][i].isEmpty()) {
            p.fillRect(i * 75, 102, 73, 22, ink);
            label(i * 75 + 36, 113, keys[page][i], 14, QColor("#92df9d"), 73);
        }
    }
}
