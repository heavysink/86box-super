// SPDX-License-Identifier: GPL-2.0-or-later
#include "qt_rolandconfig.hpp"
#include "qt_devicecontrols.hpp"
#include "qt_filefield.hpp"

#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QThread>
#include <algorithm>
#include <memory>

extern "C" {
#include <86box/ini.h>
#include <86box/config.h>
}

namespace Roland {
using RolandRoms::Match;

RolandRoms::Match
configured(const device_t *dev)
{
    RolandRoms::Match match;
    match.device = dev->internal_name;
    if (match.storesRevision())
        match.revision = QString::fromUtf8(config_get_string(dev->name, "rom_revision", nullptr));
    if (match.isMunt()) {
        match.control = QString::fromUtf8(config_get_string(dev->name, "control_rom", nullptr));
        match.controlB = QString::fromUtf8(config_get_string(dev->name, "control_rom_b", nullptr));
        match.pcm = QString::fromUtf8(config_get_string(dev->name, "pcm_rom", nullptr));
    } else if (match.device != "soundcanvas")
        match.folder = QString::fromUtf8(config_get_string(dev->name, "rom_path", nullptr));
    if (match.device == "88emu" || match.device == "soundcanvas")
        match.model = config_get_int(dev->name, "model", 0);
    return match;
}

enum Type { Module, Daughterboard, Card };

static Type
category(const Match &match)
{
    if (match.device == "scc1" || (match.device == "88emu" && match.model == 3))
        return Card;
    if (match.device == "db50xg" || match.device == "db60xg")
        return Daughterboard;
    return match.device == "88emu" && match.model == 5 ? Daughterboard : Module;
}

static QString
hardware(const device_t *dev, const Match &match)
{
    if (match.device == "mt32")
        return Config::tr("MT-32 (Old)");
    if (match.device == "scc1")
        return match.revision == "cm300-v1.30" ? "SCC-1A" : "SCC-1";
    if (match.device == "soundcanvas")
        return match.model == 6 ? "SC-55mkII" : "SC-55";
    if (match.device == "88emu") {
        switch (match.model) {
            case 4: return "CM-300";
            case 18: return Config::tr("MT-32 (Old)");
            case 19: return Config::tr("MT-32 (New)");
            case 21: return "CM-32LN";
            case 29: return "MC-80EX";
        }
        for (const auto &entry : dev->config[0].selection) {
            if (!entry.description || !*entry.description)
                break;
            if (entry.value == match.model)
                return entry.description;
        }
    }
    return QString::fromUtf8(dev->name).remove("Roland ").remove("Yamaha ").remove(" Emulation").section(" v", 0, 0);
}

static QString
version(const device_t *dev, const Match &match)
{
    if (!match.revision.isEmpty())
        return match.revision.section('-', -1);
    if (match.device == "soundcanvas" && match.model > 0 && match.model <= 6)
        return QString::fromUtf8(dev->config[0].selection[match.model].description).section(' ', -1);
    if (match.device == "88emu" && match.model == 3)
        return "v1.30";
    const auto name = QString::fromUtf8(dev->name);
    return name.contains(" v") ? name.section(' ', -1) : QString();
}

static QString
engineName(const Match &match)
{
    if (match.device == "88emu")
        return "88emu";
    if (match.device == "soundcanvas")
        return "Sound Canvas CLAP";
    return match.isMunt() ? QStringLiteral("Munt") : Config::tr("Native");
}

QString
displayName(const device_t *dev, int model, const QString &revision)
{
    const Match match{ dev->internal_name, revision, {}, model };
    QString label = hardware(dev, match);
    const auto rev = version(dev, match);
    if (!rev.isEmpty())
        label += " · " + rev;
    if (match.device == "88emu" && model == 3)
        label += Config::tr(" (sound only, no MPU-401)");
    return label + " (" + engineName(match) + ")";
}

Config::Config(QWidget *parent, const QMap<int, Output> &devices, int current,
               const QString &rootPath, RolandRoms::ScanCache &stored, const std::vector<RolandRomSet> &sets)
    : QDialog(parent), outputs(devices), cache(stored), native(sets)
{
    setWindowTitle(tr("Roland configuration"));
    setMinimumWidth(520);
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    layout->addLayout(form);
    auto *pathRow = new QHBoxLayout;
    path = new FileField(this);
    path->setObjectName("romLocation");
    path->setDirectory(true);
    path->setMaximumWidth(QWIDGETSIZE_MAX);
    path->setFileName(rootPath);
    scanButton = new QPushButton(tr("&Scan"), this);
    scanButton->setObjectName("scan");
    pathRow->addWidget(path, 1);
    pathRow->addWidget(scanButton);
    auto *label = new QLabel(tr("&ROM location"), this);
    label->setBuddy(path->findChild<QLineEdit *>());
    form->addRow(label, pathRow);
    status = new QLabel(this);
    status->setWordWrap(true);
    form->addRow(status);
    const auto combo = [&](const char *name, const QString &title) {
        auto *box = new QComboBox(this);
        box->setObjectName(name);
        box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        form->addRow(title, box);
        return box;
    };
    type = combo("deviceType", tr("Device &type"));
    type->addItems({ tr("Synthesizer / sound module"), tr("Wavetable daughterboard"), tr("MIDI card") });
    model = combo("model", tr("&Model"));
    firmware = combo("firmware", tr("&Firmware"));
    engine = combo("engine", tr("&Engine"));
    advanced = new QCheckBox(tr("Show manual, unavailable and sound-only options"), this);
    form->addRow(advanced);
    details = new QLabel(this);
    details->setObjectName("details");
    details->setWordWrap(true);
    details->setTextFormat(Qt::PlainText);
    layout->addWidget(details);
    options = new QFormLayout;
    layout->addLayout(options);
    layout->addStretch();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    ok = buttons->button(QDialogButtonBox::Ok);
    ok->setDefault(true);
    layout->addWidget(buttons);

    if (outputs.contains(current)) {
        keepSelection = true;
        selected.id = current;
        selected.match = outputs[current].current;
        type->setCurrentIndex(category(selected.match));
        advanced->setChecked(selected.match.device == "88emu" && selected.match.model == 3);
    } else {
        // Open on the first type this maker has: the Yamaha boards are all daughterboards.
        int first = Card;
        for (const auto &out : outputs)
            first = std::min<int>(first, category(out.current));
        type->setCurrentIndex(first);
    }
    for (auto it = outputs.cbegin(); it != outputs.cend(); ++it) {
        const auto &m = it.value().current;
        const auto key = qMakePair(it.key(), m.model);
        manualFolders.insert(key, m.folder);
        if (m.gain >= 0)
            gains.insert(key, m.gain);
    }
    connect(buttons, &QDialogButtonBox::rejected, this, &Config::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, &Config::accept);
    connect(scanButton, &QPushButton::clicked, this, &Config::scan);
    connect(path, &FileField::fileTextEntered, this, [this] {
        status->setText(tr("Click Scan to check this folder. Your current settings are kept."));
    });
    for (auto *box : {type, model, firmware})
        connect(box, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
            keepSelection = true;
            refresh();
        });
    connect(advanced, &QCheckBox::toggled, this, &Config::refresh);
    connect(engine, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        keepSelection = true;
        selectEngine();
    });
    rebuild();
    if (cache.root.isEmpty() || cache.root != root())
        scan();
}

QString
Config::root() const
{
    return QDir::fromNativeSeparators(path->fileName());
}

void
Config::scan()
{
    const auto folder = root();
    const auto error = RolandRoms::scanRootError(folder);
    if (!error.isEmpty()) {
        status->setText(error);
        return;
    }
    scanning = true;
    ok->setEnabled(false);
    scanButton->setEnabled(false);
    path->setEnabled(false);
    status->setText(tr("Checking ROM images…"));
    // Read only what this dialog can offer: a Yamaha scan has no use for the Roland plugin's or Munt's images.
    bool plugin = false, munt = false;
    for (const auto &out : outputs) {
        plugin |= out.current.device == "88emu";
        munt |= out.current.isMunt();
    }
    auto result = std::make_shared<QList<Match>>();
    auto *worker = QThread::create([result, folder, sets = native, plugin, munt] {
        *result = RolandRoms::scan(folder, sets, plugin ? RolandRoms::emu88Chips : std::vector<RolandRoms::PluginChip>(), munt);
    });
    connect(this, &QDialog::finished, worker, [worker] { worker->requestInterruption(); });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    connect(worker, &QThread::finished, this, [this, folder, result] {
        cache = { folder, *result };
        scanning = false;
        path->setEnabled(true);
        scanButton->setEnabled(true);
        rebuild();
    });
    worker->start();
}

void
Config::add(int id, Match match, bool scanned)
{
    const auto &out = outputs.constFind(id).value();
    const bool emu = match.device == "88emu";
    const bool clap = match.device == "soundcanvas";
    const bool munt = match.isMunt();
    Choice c;
    c.id = id;
    c.model = hardware(out.device, match);
    c.engine = engineName(match);
    c.manual = !scanned && !clap && !munt;
    c.found = scanned && !emu && !clap && !munt;
    c.advanced = emu && match.model == 3;
    c.firmware = version(out.device, match);
    if (c.manual) {
        match.folder = manualFolders.value(qMakePair(id, match.model));
        // Where the revision picks the files, "default" names none: the device takes the newest in the folder.
        if (match.folder != out.current.folder || match.revisionPicksFiles())
            match.revision.clear();
        c.firmware = tr("Manual / default");
    } else if (c.firmware.isEmpty())
        c.firmware = munt ? tr("Packaged ROMs") : tr("Auto-detect");
    if (emu && (match.model == 18 || match.model == 21))
        c.engine += tr(" (experimental)");
    if (c.advanced)
        c.engine += tr(" (sound only, no MPU-401)");
    if (!out.valid)
        c.reason = tr("Unavailable on this machine");
    else if ((emu || clap) && !(out.models & (UINT64_C(1) << match.model)))
        c.reason = tr("The plugin for this model and firmware is missing.");
    else if (munt && match.control.isEmpty() && !out.packaged)
        c.reason = tr("Packaged ROMs are missing.");
    else if (munt && !match.control.isEmpty() && !match.verifyMunt())
        c.reason = tr("These Munt ROMs have changed or are missing. Scan again.");
    else if (!c.manual)
        c.reason = match.pathError();
    c.match = match;
    choices.append(c);
}

static bool
sameSet(const Match &a, const Match &b)
{
    return a.device == b.device && a.model == b.model && a.folder == b.folder &&
           a.control == b.control && a.controlB == b.controlB && a.pcm == b.pcm &&
           (!a.storesRevision() || a.revision == b.revision);
}

void
Config::rebuild()
{
    choices.clear();
    const bool cached = !cache.root.isEmpty() && cache.root == root();
    int sets = 0; // A folder may also hold sets of the other maker, which this dialog does not offer.
    for (auto it = outputs.cbegin(); it != outputs.cend(); ++it) {
        const auto &out = it.value();
        const auto &saved = out.current;
        bool found = false;
        if (cached) {
            for (const auto &match : cache.matches) {
                if (match.device != saved.device)
                    continue;
                add(it.key(), match, true);
                ++sets;
                found |= sameSet(saved, match);
            }
        }
        if (saved.device == "88emu" || saved.device == "soundcanvas") {
            for (const auto &entry : out.device->config[0].selection) {
                if (!entry.description || !*entry.description)
                    break;
                // Model 14 is retained solely for existing standalone VE-GS Pro VMs.
                if (saved.device == "88emu" && entry.value == 14)
                    continue;
                Match choice{ saved.device, {}, {}, entry.value };
                if (entry.value == saved.model)
                    choice = saved;
                add(it.key(), choice, false);
            }
        } else {
            // A saved firmware version that this scan did not find: it stays a choice of its own, and is checked.
            if (!found && saved.revisionPicksFiles() && !saved.revision.isEmpty()) {
                add(it.key(), saved, true);
                // A version name the model does not have (a settings file edited by hand): no scan can find it.
                const bool known = std::any_of(native.begin(), native.end(), [&](const RolandRomSet &set) {
                    return saved.device == set.device && saved.revision == set.name;
                });
                if (choices.last().reason.isEmpty() && !saved.verifyNative(native))
                    choices.last().reason = known ? tr("These ROMs have changed or are missing. Scan again.")
                                                  : tr("Choose an available firmware version or Manual / default.");
            }
            if (!found || !saved.isMunt())
                add(it.key(), saved, false);
            if (!saved.control.isEmpty())
                add(it.key(), { saved.device }, false);
        }
    }
    // A verified built-in set wins over a plugin. Manual paths never win over a verified set.
    const auto priority = [](const Choice &c) {
        if (!c.reason.isEmpty()) return 6;
        if (c.advanced) return 5;
        if (c.manual) return 4;
        if (c.match.device == "soundcanvas") return 3;
        if (c.match.device == "88emu") return 2;
        return c.match.isMunt() && c.match.control.isEmpty() ? 1 : 0;
    };
    std::stable_sort(choices.begin(), choices.end(), [&](const Choice &a, const Choice &b) {
        return priority(a) < priority(b);
    });
    if (cached)
        status->setText(tr("Found %n ROM set(s).", nullptr, sets));
    refresh();
}

void
Config::refresh()
{
    const QSignalBlocker blockModel(model), blockFirmware(firmware), blockEngine(engine);
    const auto oldModel = model->currentText();
    const auto oldFirmware = firmware->currentText();
    model->clear();
    firmware->clear();
    engine->clear();
    int restored = -1;
    bool ready = false;
    for (int i = 0; i < choices.size(); ++i) {
        const auto &c = choices.at(i);
        if (type->currentIndex() != category(c.match) || (c.advanced && !advanced->isChecked()))
            continue;
        if (c.reason.isEmpty() && !c.manual)
            ready = true;
        const bool sameManual = selected.manual && c.manual && selected.match.model == c.match.model;
        // A found set whose files have gone must not come back as the unchecked folder of the same name.
        if (keepSelection && selected.id == c.id && restored < 0 && (sameManual || sameSet(selected.match, c.match)) &&
            !(selected.found && c.manual && !selected.match.verifyNative(native)))
            restored = i;
    }
    QList<int> visible;
    for (int i = 0; i < choices.size(); ++i) {
        const auto &c = choices.at(i);
        if (type->currentIndex() != category(c.match))
            continue;
        if (!advanced->isChecked()) {
            // Only Munt can verify MT-32 sets here. Keep the 88emu folder picker accessible.
            const bool mt32 = c.match.device == "88emu" && (c.match.model == 18 || c.match.model == 19);
            if (c.advanced || (ready && i != restored && (!c.reason.isEmpty() || (c.manual && !mt32))))
                continue;
        }
        visible.append(i);
        if (model->findText(c.model) < 0)
            model->addItem(c.model);
    }
    const auto restoreText = [](QComboBox *box, const QString &text) {
        int index = box->findText(text);
        if (index >= 0)
            box->setCurrentIndex(index);
    };
    if (keepSelection && selected.id && restored < 0 && sender() != type && sender() != model) {
        // A rescan or filter change must never silently replace an existing device.
        model->setCurrentIndex(-1);
        while (options->rowCount())
            options->removeRow(0);
        details->setText(tr("The previous selection is unavailable. Choose a model or cancel to keep your settings."));
        ok->setEnabled(false);
        return;
    }
    if (keepSelection)
        restoreText(model, restored >= 0 && sender() != model ? choices.at(restored).model : oldModel);
    for (int i : visible) {
        const auto &c = choices.at(i);
        if (model->currentText() == c.model && firmware->findText(c.firmware) < 0)
            firmware->addItem(c.firmware);
    }
    if (restored >= 0 && choices.at(restored).model == model->currentText() && sender() != firmware)
        restoreText(firmware, choices.at(restored).firmware);
    else if (keepSelection && sender() != model)
        restoreText(firmware, oldFirmware);
    int preferred = -1;
    for (int i : visible) {
        const auto &c = choices.at(i);
        if (model->currentText() != c.model || firmware->currentText() != c.firmware)
            continue;
        if (preferred < 0 && c.reason.isEmpty() && !c.manual && !c.advanced) {
            preferred = i;
            engine->addItem(tr("Automatic (%1)").arg(c.engine), i);
        }
        QString label = c.engine;
        if (!c.match.folder.isEmpty() && !c.manual) {
            const auto relative = QDir(cache.root).relativeFilePath(c.match.folder);
            label += " · " + (relative == "." ? tr("Scan folder") : relative);
        }
        if (!c.reason.isEmpty())
            label += tr(" (unavailable)");
        engine->addItem(label, i);
        if (restored == i && preferred != i)
            engine->setCurrentIndex(engine->count() - 1);
    }
    if (preferred >= 0 && engine->count() == 2)
        engine->removeItem(1);
    selectEngine();
}

void
Config::selectEngine()
{
    while (options->rowCount())
        options->removeRow(0);
    if (engine->currentIndex() < 0) {
        selected = {};
        details->setText(tr("No models of this type are available in this build."));
        ok->setEnabled(false);
        return;
    }
    selected = choices.at(engine->currentData().toInt());
    const auto key = qMakePair(selected.id, selected.match.model);
    if (selected.match.model >= 0)
        selected.match.gain = gains.value(key, -1);
    if (selected.manual) {
        selected.match.folder = manualFolders.value(key);
        if (selected.match.folder != outputs[selected.id].current.folder)
            selected.match.revision.clear();
    }
    if (selected.reason.isEmpty())
        showControls();
    validate();
}

void
Config::showControls()
{
    const auto key = qMakePair(selected.id, selected.match.model);
    if (selected.manual) {
        auto *folder = new FileField(this);
        folder->setObjectName("rom_path");
        folder->setDirectory(true);
        folder->setMaximumWidth(QWIDGETSIZE_MAX);
        folder->setFileName(selected.match.folder);
        options->addRow(tr("ROM &folder"), folder);
        connect(folder, &FileField::fileTextEntered, this, [this, key](const QString &value) {
            keepSelection = true;
            selected.match.folder = QDir::fromNativeSeparators(value);
            selected.match.revision.clear();
            manualFolders[key] = selected.match.folder;
            validate();
        });
    }
    const auto &out = outputs.constFind(selected.id).value();
    const auto *dev = out.controls;
    for (auto *cfg = dev->config; cfg && cfg->type != CONFIG_END; ++cfg) {
        const QByteArray name(cfg->name);
        if (name == "model" || name == "rom_path")
            continue;
        const int saved = cfg->type == CONFIG_HEX16 ? config_get_hex16(dev->name, cfg->name, cfg->default_int)
                                                    : config_get_int(dev->name, cfg->name, cfg->default_int);
        const bool gain = selected.match.model >= 0 && name == "output_gain";
        const int value = gain ? gains.value(key, saved) : out.edits.value(name, saved);
        const auto change = [this, key, name, saved, gain](int v) {
            keepSelection = true;
            auto &edits = outputs[key.first].edits;
            if (gain)
                selected.match.gain = gains[key] = v;
            else if (v == saved)
                edits.remove(name);
            else
                edits.insert(name, v);
        };
        const auto title = QCoreApplication::translate("DeviceConfig", cfg->description);
        if (cfg->type == CONFIG_BINARY) {
            auto *box = DeviceControls::checkbox(cfg, value);
            options->addRow(title, box);
            connect(box, &QCheckBox::toggled, this, change);
        } else if (cfg->type == CONFIG_SPINNER) {
            auto *spin = DeviceControls::spinner(cfg, value);
            options->addRow(title, spin);
            connect(spin, qOverload<int>(&QSpinBox::valueChanged), this, change);
        } else if (cfg->type == CONFIG_SELECTION || cfg->type == CONFIG_HEX16) {
            auto *box = new QComboBox;
            DeviceControls::populate(box, cfg, value);
            options->addRow(title, box);
            connect(box, qOverload<int>(&QComboBox::currentIndexChanged), this,
                    [box, change] { change(box->currentData().toInt()); });
        }
    }
}

void
Config::validate()
{
    auto error = selected.reason;
    const auto &m = selected.match;
    if (error.isEmpty())
        error = m.pathError();
    if (error.isEmpty() && !m.folder.isEmpty()) {
        const QFileInfo dir(m.folder);
        if (!dir.isDir() || !dir.isReadable())
            error = tr("Choose an existing, readable ROM folder.");
    }
    ok->setEnabled(error.isEmpty() && !scanning);
    if (!error.isEmpty())
        details->setText(error);
    else if (selected.advanced)
        details->setText(tr("Sound only. This engine provides no ISA card or MPU-401. Use a separate MIDI interface."));
    else if (selected.manual)
        details->setText(m.folder.isEmpty() ? tr("Using the default ROM search paths.") :
                                             tr("Manual folder. The ROM contents have not been verified."));
    else if (!m.control.isEmpty())
        details->setText(QStringList{ m.control, m.controlB, m.pcm }.join("\n").replace("\n\n", "\n"));
    else
        details->setText(m.folder.isEmpty() ? tr("Ready") : m.folder);
}

void
Config::accept()
{
    if (!selected.id || engine->currentIndex() < 0)
        return;
    if (selected.match.isMunt() && !selected.match.control.isEmpty() && !selected.match.verifyMunt())
        selected.reason = tr("These Munt ROMs have changed or are missing. Scan again.");
    // A set from an earlier scan. The device checks it too, but only after the settings are saved.
    else if (selected.found && selected.reason.isEmpty() && !selected.match.verifyNative(native))
        selected.reason = tr("These ROMs have changed or are missing. Scan again.");
    // The user asked for this set. The scan that follows must not put another choice in its place.
    keepSelection |= !selected.reason.isEmpty();
    validate();
    if (ok->isEnabled())
        QDialog::accept();
}
} // namespace Roland
