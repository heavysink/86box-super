#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QRegularExpression>
#include <QSpinBox>
#include <cstring>
extern "C" {
#include <86box/device.h>
}

namespace DeviceControls {
inline QString
selectionText(const char *description)
{
    /* The stored value can be a switch setting, so keep both numbers from the label. */
    if (!strncmp(description, "INT", 3)) {
        static const QRegularExpression intIrq(QStringLiteral("^INT([0-9]+) \\(IRQ ([0-9]+)\\)$"));
        const auto match = intIrq.match(QString::fromLatin1(description));
        if (match.hasMatch())
            return QCoreApplication::translate("DeviceConfig", "INT%1 (IRQ %2)").arg(match.captured(1), match.captured(2));
    }
    return QCoreApplication::translate("DeviceConfig", description);
}

inline void
populate(QComboBox *box, const device_config_t *cfg, int value)
{
    box->setObjectName(cfg->name);
    box->setMaxVisibleItems(30);
    for (const auto &entry : cfg->selection) {
        if (!entry.description || !*entry.description)
            break;
        box->addItem(selectionText(entry.description), entry.value);
    }
    box->setCurrentIndex(box->findData(value));
    box->setEnabled(box->count() >= 2);
}

inline QSpinBox *
spinner(const device_config_t *cfg, int value)
{
    auto *box = new QSpinBox;
    box->setObjectName(cfg->name);
    box->setRange(cfg->spinner.min, cfg->spinner.max);
    if (cfg->spinner.step > 0)
        box->setSingleStep(cfg->spinner.step);
    box->setValue(value);
    return box;
}

inline QCheckBox *
checkbox(const device_config_t *cfg, int value)
{
    auto *box = new QCheckBox;
    box->setObjectName(cfg->name);
    box->setChecked(value > 0);
    return box;
}
} // namespace DeviceControls
