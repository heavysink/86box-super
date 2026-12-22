#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include "../sound/roland_roms.hpp"

namespace RolandRoms {
struct Match {
    QString device;
    QString revision;
    QString folder;
    int model = -1; // 88emu config index, or -1 for a native output
    int gain = -1;  // Keep the configured output gain until edited.

    bool changed(const char *section) const;
    void save(const char *section) const;
};

struct PluginChip {
    struct Slot {
        int model;
        const char *filename;
        unsigned revisions = ~0u; // Shared unless a firmware pair is required.
    };
    qint64 size;
    QByteArray sha256;
    std::vector<Slot> names;
    bool contentOnly = false;
};
extern const std::vector<PluginChip> emu88Chips;

QString pathError(const QString &folder, bool emu88);
QList<Match> scan(const QString &root, const std::vector<RolandRomSet> &native,
                  const std::vector<PluginChip> &plugin = emu88Chips);
}
