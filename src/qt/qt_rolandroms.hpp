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
    int model = -1; // Plugin model index, or -1 for a built-in output
    int gain = -1;  // Keep the configured output gain until edited.

    QString control, pcm, controlB; // Older MT-32 control ROMs can be split across two chips.
    bool isMunt() const { return device.startsWith("mt32") || device.startsWith("cm32"); }
    bool storesRevision() const { return isMunt() || device == "scc1" || device == "88emu" || revisionPicksFiles(); }
    // A Yamaha model's firmware versions can share a folder: the revision says which program ROM the device loads.
    bool revisionPicksFiles() const { return device == "mu50" || device == "mu100" || device == "mu100r"; }
    QString pathError() const;
    bool verifyMunt() const;
    bool verifyNative(const std::vector<RolandRomSet> &sets) const; // a set scan() found: is it still in its folder?

    bool changed(const char *section) const;
    void save(const char *section) const;
};

struct ScanCache {
    QString root;
    QList<Match> matches;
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
QString scanRootError(const QString &folder);
QList<Match> scan(const QString &root, const std::vector<RolandRomSet> &native,
                  const std::vector<PluginChip> &plugin = emu88Chips, bool munt = true);
}
