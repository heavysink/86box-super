// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "../sound/midi_mc80.h"
#include <QByteArray>

namespace MC80 {
bool readMidi(const QByteArray &file, Song &song);
bool readSvq(const QByteArray &file, Song &song);
bool validFlash(const QByteArray &flash);
bool readDemo(const QByteArray &flash, Song &song);
QByteArray writeMidi(const Song &song, bool floppy = false);
}
