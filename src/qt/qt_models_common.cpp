/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Common storage devices module.
 *
 * Authors: Joakim L. Gilje <jgilje@jgilje.net>
 *
 *          Copyright 2021 Joakim L. Gilje
 */
#include "qt_models_common.hpp"
#include "qt_deviceconfig.hpp"

#include <QAbstractItemModel>
#include <QCollator>
#include <QHash>
#include <QStandardItem>
#include <QStandardItemModel>

#include <algorithm>
#include <cstring>
#include <optional>

extern "C" {
#include <86box/device.h>
#include <86box/midi.h>
}

int
Models::AddEntry(QAbstractItemModel *model, const QString &displayRole, int userRole)
{
    int row = model->rowCount();
    model->insertRow(row);
    auto idx = model->index(row, 0);

    model->setData(idx, displayRole, Qt::DisplayRole);
    model->setData(idx, userRole, Qt::UserRole);

    return row;
}

int
Models::AddEntry(QAbstractItemModel *model, const QString &displayRole, const QString &userRole)
{
    int row = model->rowCount();
    model->insertRow(row);
    auto idx = model->index(row, 0);

    model->setData(idx, displayRole, Qt::DisplayRole);
    model->setData(idx, userRole, Qt::UserRole);

    return row;
}

Models::Batch::Batch(QAbstractItemModel *model)
    : model(model)
    , base(model->rowCount())
{
}

Models::Batch::~Batch()
{
    commit();
}

int
Models::Batch::add(const QString &displayRole, int userRole)
{
    rows.append({ displayRole, userRole });

    return base + rows.size() - 1;
}

int
Models::Batch::add(const QString &displayRole, const QString &userRole)
{
    rows.append({ displayRole, userRole });

    return base + rows.size() - 1;
}

void
Models::Batch::commit()
{
    if (rows.isEmpty())
        return;

    if (auto *standard = qobject_cast<QStandardItemModel *>(model)) {
        QList<QStandardItem *> items;

        items.reserve(rows.size());
        for (const auto &row : rows) {
            auto *item = new QStandardItem(row.first);
            item->setData(row.second, Qt::UserRole);
            items.append(item);
        }
        standard->invisibleRootItem()->insertRows(standard->rowCount(), items);
    } else {
        int first = model->rowCount();

        model->insertRows(first, rows.size());
        for (int i = 0; i < rows.size(); ++i) {
            auto idx = model->index(first + i, 0);

            model->setData(idx, rows[i].first, Qt::DisplayRole);
            model->setData(idx, rows[i].second, Qt::UserRole);
        }
    }

    base += rows.size();
    rows.clear();
}

static QHash<QPair<quintptr, int>, QVector<Models::Device>> device_lists;

const QVector<Models::Device> &
Models::Devices(DeviceFn device, NameFn internalName, AvailableFn available, int bus)
{
    const QPair<quintptr, int> key(reinterpret_cast<quintptr>(device), bus);
    auto                       found = device_lists.constFind(key);

    if (found != device_lists.constEnd())
        return found.value();

    struct Entry {
        Device  device;
        bool    pinned;
        int     group;
        QString sortName;
    };

    QVector<Entry>  entries;
    QVector<QString> buses;
    for (int c = 0;; ++c) {
        const _device_ *dev      = device(c);
        const char     *internal = internalName(c);
        const QString   name     = DeviceConfig::DeviceName(dev, internal, bus);

        if (name.isEmpty())
            break;

        const bool pinned = (internal != nullptr) &&
                            (!strcmp(internal, "none") || !strcmp(internal, "internal") || !strcmp(internal, "external"));

        /* The "[bus] " in front of the name groups the entry rather than
           taking part in the comparison. */
        int     group    = 0;
        QString sortName = name;
        if ((bus == 1) && !pinned && (dev != nullptr)) {
            const char *busName = device_get_bus_name(dev);
            if (busName != nullptr) {
                group = buses.indexOf(busName);
                if (group < 0) {
                    group = buses.size();
                    buses.append(busName);
                }
                if (sortName.startsWith('['))
                    sortName = sortName.mid(sortName.indexOf("] ") + 2);
            }
        }

        entries.append({ { c, name, dev, (available == nullptr) || (available(c) != 0) }, pinned, group, sortName });
    }

    std::stable_sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        if (a.pinned || b.pinned)
            return a.pinned && !b.pinned;
        if (a.group != b.group)
            return a.group < b.group;
        return NameLess(a.sortName, b.sortName);
    });

    QVector<Device> list;
    list.reserve(entries.size());
    for (const auto &entry : entries)
        list.append(entry.device);

    return device_lists.insert(key, list).value();
}

bool
Models::NameLess(const QString &a, const QString &b)
{
    /* English rather than the system locale, as the serial port list does:
       numeric mode does nothing under the C locale on some systems. */
    static const QCollator collator = [] {
        QCollator c(QLocale::English);
        c.setNumericMode(true);
        c.setCaseSensitivity(Qt::CaseInsensitive);
        return c;
    }();

    return collator.compare(a, b) < 0;
}

Models::Brand
Models::MidiOutBrand(int id)
{
    const auto *device = midi_out_device_getdevice(id);
    if (!device)
        return NoBrand;
#ifdef USE_MUNT
    if (device == &mt32_old_device || device == &mt32_new_device || device == &cm32l_device || device == &cm32ln_device)
        return RolandBrand;
#endif
#ifdef USE_SCC1
    if (device == &scc1_device || device == &sc55_device || device == &sc155mk2_device || device == &jv880_device)
        return RolandBrand;
#endif
#ifdef USE_SOUNDCANVAS
    if (device == &soundcanvas_device || device == &emu88_device)
        return RolandBrand;
#endif
#ifdef USE_YAMAHA
    if (device == &db50xg_device || device == &db60xg_device || device == &mu5_device || device == &mu10_device
        || device == &mu50_device || device == &mu90_device
        || device == &mu100_device || device == &mu100r_device
        || device == &fb01_device || device == &tg100_device || device == &mu90b_device || device == &mu100b_device || device == &mu15_device)
        return YamahaBrand;
#endif
    return NoBrand;
}

QString
Models::BrandName(Brand brand)
{
    return brand == YamahaBrand ? "Yamaha" : "Roland";
}

static std::optional<uint64_t> emu88Models;

const QVector<Models::Device> &
Models::MidiOutDevices(uint64_t *installed88, int *soundCanvas)
{
    static int soundcanvas;
    // Both MIDI outputs use the same CLAP search paths.
    const auto available = [](int id) {
#ifdef USE_SOUNDCANVAS
        const auto *device = midi_out_device_getdevice(id);
        if (device == &soundcanvas_device || device == &emu88_device) {
            if (!emu88Models)
                emu88Models = midi_clap_available(&soundcanvas);
            return device == &soundcanvas_device ? soundcanvas : int(*emu88Models != 0);
        }
#endif
        return midi_out_device_available(id);
    };
    const auto &devices = Devices(midi_out_device_getdevice, midi_out_device_get_internal_name, available, 0);
    if (soundCanvas)
        *soundCanvas = soundcanvas;
    if (installed88)
        *installed88 = emu88Models.value_or(0);
    return devices;
}

void
Models::ClearDevices()
{
    device_lists.clear();
    emu88Models.reset();
}
