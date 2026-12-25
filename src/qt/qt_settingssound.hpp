#ifndef QT_SETTINGSSOUND_HPP
#define QT_SETTINGSSOUND_HPP

#include <QMap>
#include <QWidget>
#include "qt_models_common.hpp"
#include "qt_rolandroms.hpp"

#include <vector>

extern "C" {
#include <86box/fm_radio.h>
}

namespace Ui {
class SettingsSound;
}

class SettingsSound : public QWidget {
    Q_OBJECT

public:
    explicit SettingsSound(QWidget *parent = nullptr);
    ~SettingsSound();

    int  changed();
    /* The maker whose entry is selected with no model chosen, or NoBrand. */
    Models::Brand validateMidiOutput();

    void restore();
    void save(int soft);
    int  soundCard(int i) const;
    void listMidiDevices();

public slots:
    void onCurrentMachineChanged(int machineId);

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void on_comboBoxSoundCard1_currentIndexChanged(int index);
    void on_pushButtonConfigureSoundCard1_clicked();

    void on_comboBoxSoundCard2_currentIndexChanged(int index);
    void on_pushButtonConfigureSoundCard2_clicked();

    void on_comboBoxSoundCard3_currentIndexChanged(int index);
    void on_pushButtonConfigureSoundCard3_clicked();

    void on_comboBoxSoundCard4_currentIndexChanged(int index);
    void on_pushButtonConfigureSoundCard4_clicked();

    void on_checkBoxSoundInput_stateChanged(int state);
    void on_pushButtonFMRadio_clicked();

private:
    void updateSoundInputEnabled();
    void populateAudioDevices();

private slots:

    void on_comboBoxMidiOut_currentIndexChanged(int index);
    void on_pushButtonConfigureMidiOut_clicked();

    void on_comboBoxMidiIn_currentIndexChanged(int index);
    void on_pushButtonConfigureMidiIn_clicked();

    void on_checkBoxMPU401_stateChanged(int arg1);
    void on_pushButtonConfigureMPU401_clicked();

private:
    Ui::SettingsSound *ui;
    int                machineId = 0;
    bool               midiListed = false;

    int                sound_card_cfg_changed[4]      = { 0, 0, 0, 0 };
    int                mpu401_cfg_changed             = 0;
    int                midi_output_device_cfg_changed = 0;
    int                midi_input_device_cfg_changed  = 0;

    SettingsCompleter   *scSound[4];

    SettingsCompleter   *scMidiOut;
    SettingsCompleter   *scMidiIn;

    int soundCardCurrent[4];
    bool standaloneMpuEnabled() const;
    void updateMpu401Enabled();
    int mpu401Enabled;
    Models::Brand selectedBrand() const;
    Models::Brand needsModel() const;
    void configureBrand(Models::Brand brand);
    /* For each maker: its row in the MIDI output list, the output chosen for it and its last ROM scan. */
    int brandRow[Models::Brands] = { -1, -1 };
    int brandOutput[Models::Brands] = {};
    RolandRoms::ScanCache scanCache[Models::Brands];
    QMap<int, QMap<QByteArray, int>> rolandOptions;
    QMap<int, RolandRoms::Match> pendingRoms;
    int midiOutCurrent;
    int midiInCurrent;

    bool inMachineChange;

    std::vector<fm_radio_station_t> fmRadioStations;
    bool                            fmRadioStationsChanged() const;
};

#endif // QT_SETTINGSSOUND_HPP
