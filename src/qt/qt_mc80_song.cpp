// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_mc80_song.hpp"

#include <QCryptographicHash>
#include <QtEndian>
#include <algorithm>

namespace MC80 {
namespace {
    struct Track {
        const uchar *p, *end;

        int variable()
        {
            int value = 0;
            for (int i = 0; i < 4 && p < end; ++i) {
                int byte = *p++;
                value = (value << 7) | (byte & 127);
                if (!(byte & 128))
                    return value;
            }
            return -1;
        }

        bool read(Song &song, int division)
        {
            int running = 0, port = 0;
            qint64 time = 0;
            while (p < end && song.events.size() <= maxEvents) {
                int delta = variable();
                if (delta < 0 || p == end)
                    return false;
                time += qint64(delta) * quarter;
                if (time / division > maxTick)
                    return false;
                const int tick = time / division;
                int status = (*p & 128) ? *p++ : running;
                running = status < 0xf0 ? status : 0;
                if (running) {
                    int count = (status & 0xe0) == 0xc0 ? 1 : 2;
                    if (end - p < count || p[0] >= 128 || (count == 2 && p[1] >= 128))
                        return false;
                    Event e{tick, {uint8_t(status)}, port};
                    e.data.insert(e.data.end(), p, p + count);
                    song.events.push_back(std::move(e));
                    p += count;
                    continue;
                }
                if ((status != 0xf0 && status != 0xff) || p == end)
                    return false;
                int type = status == 0xff ? *p++ : -1;
                int size = variable();
                if (size < 0 || size > end - p)
                    return false;
                if (type == -1) {
                    if (!size || size >= CLAP_EVT_MAX_SYSEX_BYTES || p[size - 1] != 0xf7
                        || std::any_of(p, p + size - 1, [](uchar byte) { return byte >= 128; }))
                        return false;
                    Event e{tick, {0xf0}, port};
                    e.data.insert(e.data.end(), p, p + size);
                    song.events.push_back(std::move(e));
                } else if (type == 0x51) {
                    if (size != 3)
                        return false;
                    int tempo = (p[0] << 16) | (p[1] << 8) | p[2];
                    if (tempo < 100000)
                        return false;
                    song.events.push_back({tick, {}, 0, tempo});
                } else if (type == 0x21) {
                    if (size != 1 || *p > 1)
                        return false;
                    port = *p;
                } else if (type == 0x2f) {
                    song.end = std::max(song.end, tick);
                    return !size && p == end && song.events.size() <= maxEvents;
                }
                p += size;
            }
            return false;
        }
    };

    void variable(QByteArray &out, int value)
    {
        for (int shift = 21; shift > 0; shift -= 7)
            if (value >> shift)
                out.append(char(128 | ((value >> shift) & 127)));
        out.append(char(value & 127));
    }

    bool finishSong(Song &result, Song &song)
    {
        if (result.events.empty() || result.events.size() > maxEvents)
            return false;
        std::stable_sort(result.events.begin(), result.events.end(),
            [](const Event &a, const Event &b) { return a.tick < b.tick; });
        result.end = std::max(result.end, result.events.back().tick);
        // Bound work per audio block even at the fastest accepted tempo.
        for (size_t i = 1024; i < result.events.size(); ++i)
            if (result.events[i].tick - result.events[i - 1024].tick < 48)
                return false;
        song = std::move(result);
        return true;
    }

} // namespace

bool
readMidi(const QByteArray &file, Song &song)
{
    if (file.size() < 14 || file.size() > int(maxBytes) || !file.startsWith("MThd"))
        return false;
    auto p = reinterpret_cast<const uchar *>(file.constData());
    auto end = p + file.size();
    const int format = qFromBigEndian<quint16>(p + 8);
    const int tracks = qFromBigEndian<quint16>(p + 10);
    const int division = qFromBigEndian<quint16>(p + 12);
    if (qFromBigEndian<quint32>(p + 4) != 6 || format > 1 || (!format && tracks != 1) || !tracks || tracks > 256
        || !division || division >= 32768)
        return false;
    p += 14;
    Song result;
    for (int i = 0; i < tracks; ++i) {
        if (end - p < 8 || memcmp(p, "MTrk", 4))
            return false;
        auto length = qFromBigEndian<quint32>(p + 4);
        p += 8;
        if (length > end - p || !Track{p, p + length}.read(result, division))
            return false;
        p += length;
    }
    if (p != end)
        return false;
    return finishSong(result, song);
}

static void
writeTrack(QByteArray &out, const Song &song, int track)
{
    out.append("MTrk\0\0\0\0", 8);
    const auto start = out.size();
    int last = 0, port = 0;
    for (const auto &e : song.events) {
        if (track >= 0 && track != (e.tempo ? 0 : e.port + 1))
            continue;
        variable(out, e.tick - last);
        last = e.tick;
        if (e.tempo) {
            out.append("\xff\x51\x03", 3);
            for (int shift : {16, 8, 0})
                out.append(char(e.tempo >> shift));
            continue;
        }
        if (port != e.port) {
            port = e.port;
            out.append("\xff\x21\x01", 3).append(char(port)).append(char(0));
        }
        out.append(char(e.data.front()));
        if (e.data.front() == 0xf0)
            variable(out, e.data.size() - 1);
        out.append(reinterpret_cast<const char *>(e.data.data() + 1), e.data.size() - 1);
    }
    variable(out, std::max(0, song.end - last));
    out.append("\xff\x2f\0", 3);
    qToBigEndian<quint32>(out.size() - start, reinterpret_cast<uchar *>(out.data()) + start - 4);
}

QByteArray
writeMidi(const Song &song, bool floppy)
{
    // IC5 assigns outputs by track. Format 0 puts both ports on the same track.
    const bool split = floppy && std::any_of(song.events.begin(), song.events.end(), [](const Event &e) { return e.port == 1; });
    QByteArray out = QByteArray::fromHex(split ? "4d546864000000060001000301e0" : "4d546864000000060000000101e0");
    if (split) {
        for (int track = 0; track < 3; ++track)
            writeTrack(out, song, track);
    } else
        writeTrack(out, song, -1);
    return out;
}

bool
validFlash(const QByteArray &flash)
{
    return flash.size() == 1048576
        && QCryptographicHash::hash(flash, QCryptographicHash::Sha256).toHex()
            == "53616368fc9c2dd907fa1920a315845c608a473b33bd5bfb2b07ebf60472a8e8";
}

bool
readDemo(const QByteArray &flash, Song &song)
{
    return validFlash(flash) && readSvq(flash.mid(0x3a4c4, 185 + 9260 * 12), song);
}

bool
readSvq(const QByteArray &file, Song &song)
{
    // Only the MC-80 SV02 layout found in the v1.15 setup and demo songs.
    const int prefix = file.startsWith(QByteArray::fromHex("00b9")) ? 2 : 0;
    if (file.size() < prefix + 185 || file.size() > int(maxBytes))
        return false;
    auto p = reinterpret_cast<const uchar *>(file.constData()) + prefix;
    if (memcmp(p, "SV02", 4) || qFromBigEndian<quint16>(p + 4) != quarter || memcmp(p + 15, "MC-80", 5))
        return false;
    const auto length = qFromBigEndian<quint32>(p + 181);
    const int available = file.size() - prefix - 185;
    if (length > unsigned(available) || length % 12 || length < 24)
        return false;
    // Save Song on v1.15 writes a length-prefixed two-byte footer.
    const auto tail = available - length;
    if (tail && !(prefix && tail == 4 && file.endsWith(QByteArray::fromHex("00020000")))
        && !(tail == 6 && file.endsWith(QByteArray::fromHex("000400000000"))))
        return false;
    Song result;
    result.title = file.mid(prefix + 32, 16).trimmed().toStdString();
    const auto enabled = qFromBigEndian<quint16>(p + 82);
    const auto *outputs = p + 88;
    int track = 0;
    auto append = [&](Event event) {
        if (!(enabled & (1 << track)))
            return;
        const auto route = outputs[track];
        if (route == 0x81)
            result.events.push_back(event);
        if (route) {
            event.port = route & 1;
            result.events.push_back(std::move(event));
        }
    };
    p += 185;
    if (p[2] != 0x88 || p[length - 10] != 0x8f)
        return false;
    int tick = 0, remaining = 0;
    quint32 numerator = 0;
    std::vector<uint8_t> sysex;
    for (unsigned i = 0; i < length; i += 12, p += 12) {
        const int kind = p[2];
        const auto value = qFromBigEndian<quint32>(p + 8);
        if (result.events.size() > maxEvents || (remaining && kind != 0x92))
            return false;
        const bool channelMessage = kind >= 0x9a && kind <= 0x9e;
        if (kind < 128 || channelMessage || kind == 0x91) {
            // SV02 stores the MIDI channel in byte 3 and the Track Info index in byte 4.
            track = p[4];
            if (track >= 16 || (outputs[track] & ~0x81))
                return false;
        }
        if (kind < 128) {
            if (p[3] >= 16 || p[5] >= 128 || p[6] >= 128 || value > unsigned(maxTick - tick))
                return false;
            append({tick, {uchar(0x90 | p[3]), p[2], p[5]}});
            append({tick + int(value), {uchar(0x80 | p[3]), p[2], p[6]}});
        } else if (channelMessage) {
            const bool two = kind == 0x9c || kind == 0x9d;
            if (p[3] >= 16 || p[5] != ((kind & 15) << 4) + p[3] || p[6] >= 128 || (!two && p[7] >= 128))
                return false;
            append({tick, {p + 5, p + (two ? 7 : 8)}});
        } else if (kind == 0x91) {
            if (value < 2 || value > CLAP_EVT_MAX_SYSEX_BYTES)
                return false;
            remaining = value;
            sysex.clear();
        } else if (kind == 0x92 && remaining) {
            int count = std::min(remaining, 7);
            sysex.insert(sysex.end(), p + 5, p + 5 + count);
            remaining -= count;
            if (!remaining) {
                if (sysex.front() != 0xf0 || sysex.back() != 0xf7
                    || std::any_of(sysex.begin() + 1, sysex.end() - 1, [](uchar c) { return c >= 128; }))
                    return false;
                append({tick, std::move(sysex)});
            }
        } else if (kind == 0x83)
            numerator = value;
        else if (kind == 0x84 && value) {
            // Inferred 24 kHz time base, 480 ticks per quarter.
            qint64 tempo = qint64(numerator) * 20000 / value;
            if (tempo < 100000 || tempo > 0xffffff)
                return false;
            result.events.push_back({tick, {}, 0, int(tempo)});
        } else if (kind != 0x80 && kind != 0x82 && kind != 0x86 && kind != 0x88 && kind != 0x8e && kind != 0x8f)
            return false;
        tick += qFromBigEndian<quint16>(p); // SV02 delta follows the event.
        if (tick > maxTick)
            return false;
    }
    result.end = tick;
    return finishSong(result, song);
}
} // namespace MC80
