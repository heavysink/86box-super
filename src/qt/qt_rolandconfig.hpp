#pragma once

#include "qt_rolandroms.hpp"
#include <QDialog>
#include <QMap>

struct _device_;
class FileField;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QPushButton;

// The Yamaha outputs use this dialog too.
namespace Roland {
using Options = QMap<QByteArray, int>;

struct Output {
    const _device_ *device;
    const _device_ *controls;
    bool valid;
    bool packaged;
    uint64_t models;
    RolandRoms::Match current;
    Options edits;
};

RolandRoms::Match configured(const _device_ *device);
QString displayName(const _device_ *device, int model, const QString &revision);

class Config : public QDialog {
    Q_OBJECT
public:
    Config(QWidget *parent, const QMap<int, Output> &outputs, int current,
           const QString &root, RolandRoms::ScanCache &cache, const std::vector<RolandRomSet> &native);
    int output() const { return selected.id; }
    const RolandRoms::Match &match() const { return selected.match; }
    Options edits() const { return outputs.value(output()).edits; }
    QString root() const;

private:
    struct Choice {
        int id = 0;
        RolandRoms::Match match;
        QString model, firmware, engine, reason;
        bool manual = false;
        bool found = false; // A native set from the scan: its files are checked again before it is taken or kept.
        bool advanced = false;
    };
    void scan();
    void rebuild();
    void add(int id, RolandRoms::Match match, bool scanned);
    void refresh();
    void selectEngine();
    void showControls();
    void validate();
    void accept() override;

    QMap<int, Output> outputs;
    RolandRoms::ScanCache &cache;
    std::vector<RolandRomSet> native;
    QList<Choice> choices;
    Choice selected;
    bool keepSelection = false;
    bool scanning = false; // The choices on show are about to be replaced: OK waits.
    QMap<QPair<int, int>, QString> manualFolders;
    QMap<QPair<int, int>, int> gains;
    FileField *path;
    QComboBox *type, *model, *firmware, *engine;
    QCheckBox *advanced;
    QFormLayout *options;
    QLabel *status, *details;
    QPushButton *scanButton, *ok;
};
} // namespace Roland
