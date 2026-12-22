/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Sound/MIDI devices configuration UI module.
 *
 * Authors: Joakim L. Gilje <jgilje@jgilje.net>
 *          Jasmine Iwanek <jriwanek@gmail.com>
 *
 *          Copyright 2021      Joakim L. Gilje
 *          Copyright 2022-2025 Jasmine Iwanek
 */
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <memory>
#include <QDialogButtonBox>
#include <QDir>
#include <QHeaderView>
#include <QLineEdit>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QThread>
#include <QTreeWidget>
#include "qt_filefield.hpp"

extern "C" {
#include <86box/86box.h>
#include <86box/ini.h>
#include <86box/config.h>
#include <86box/timer.h>
#include <86box/device.h>
#include <86box/machine.h>
#include <86box/mem.h>
#include <86box/rom.h>
#include <86box/sound.h>
#include <86box/midi.h>
#include <86box/snd_mpu401.h>
#include <86box/snd_opl.h>
}

#include "qt_deviceconfig.hpp"
#include "qt_models_common.hpp"

#include "qt_defs.hpp"

#include "qt_settings_completer.hpp"

#include "qt_settingssound.hpp"
#include "qt_util.hpp"
#include "ui_qt_settingssound.h"
#include "qt_fmradiodialog.hpp"

SettingsSound::SettingsSound(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::SettingsSound)
{
    inMachineChange = true;
    ui->setupUi(this);
#if !defined(USE_SCC1) && !defined(USE_SOUNDCANVAS)
    ui->pushButtonRolandRoms->hide();
#endif
    connect(ui->comboBoxAudioInputDevice, &QComboBox::currentTextChanged,
            ui->comboBoxAudioInputDevice, &QComboBox::setToolTip);

    for (uint8_t i = 0; i < SOUND_CARD_MAX; ++i) {
        sound_card_cfg_changed[i] = 0;
        scSound[i]                = new SettingsCompleter(findChild<QComboBox *>(QString("comboBoxSoundCard%1").arg(i + 1)), nullptr);
        soundCardCurrent[i] = sound_card_current[i];
    }

    mpu401_cfg_changed             = 0;

    midi_output_device_cfg_changed = 0;
    midi_input_device_cfg_changed  = 0;

    midiOutCurrent = midi_output_device_current;
    midiInCurrent  = midi_input_device_current;
    mpu401Enabled  = mpu401_standalone_enable;

    scMidiOut              = new SettingsCompleter(ui->comboBoxMidiOut, nullptr);
    scMidiIn               = new SettingsCompleter(ui->comboBoxMidiIn, nullptr);

    // Wide enough for the sound cards of every machine, not only this one's.
    {
        QComboBox allCards;
        for (const auto &card : Models::Devices(sound_card_getdevice, sound_card_get_internal_name, sound_card_available, 1)) {
            if (card.available)
                allCards.addItem(card.name);
        }
        for (uint8_t i = 0; i < SOUND_CARD_MAX; ++i)
            findChild<QComboBox *>(QString("comboBoxSoundCard%1").arg(i + 1))->setMinimumWidth(allCards.sizeHint().width());
    }

    // FM driver does not need to be changed with machine changes.
    {
        // FM
        auto *modelFM      = ui->comboBoxFM->model();
        auto  removeRowsFM = modelFM->rowCount();
        auto selectedRow   = 0;

        int rowFM = Models::AddEntry(modelFM, tr("Nuked (more accurate)"), 0);
        if (fm_driver != FM_DRV_YMFM)
            selectedRow = rowFM - removeRowsFM;
        rowFM = Models::AddEntry(modelFM, tr("YMFM (faster)"), 1);
        if (fm_driver == FM_DRV_YMFM)
            selectedRow = rowFM - removeRowsFM;

        modelFM->removeRows(0, removeRowsFM);
        ui->comboBoxFM->setEnabled(modelFM->rowCount() > 0);
        ui->comboBoxFM->setCurrentIndex(-1);
        ui->comboBoxFM->setCurrentIndex(selectedRow);
    }

    {
        // C/MS
        auto *modelCMS      = ui->comboBoxCMS->model();
        auto  removeRowsCMS = modelCMS->rowCount();
        auto  selectedRow   = 0;

        int rowCMS = Models::AddEntry(modelCMS, tr("SAASound (more accurate)"), 0);
        if (!cms_legacy)
            selectedRow = rowCMS - removeRowsCMS;
        rowCMS = Models::AddEntry(modelCMS, tr("Legacy"), 1);
        if (cms_legacy)
            selectedRow = rowCMS - removeRowsCMS;

        modelCMS->removeRows(0, removeRowsCMS);
        ui->comboBoxCMS->setEnabled(modelCMS->rowCount() > 0);
        ui->comboBoxCMS->setCurrentIndex(-1);
        ui->comboBoxCMS->setCurrentIndex(selectedRow);
    }

    populateAudioDevices();

    {
        auto *modelInRate      = ui->comboBoxAudioInputRate->model();
        auto  removeRowsInRate = modelInRate->rowCount();
        int   selectedInRate   = 0;
        const int inRates[2]   = { FREQ_44100, FREQ_48000 };

        Models::Batch rateRows(modelInRate);
        for (int i = 0; i < 2; i++) {
            int row = rateRows.add(tr("%1 Hz").arg(inRates[i]), inRates[i]);
            if (inRates[i] == sb_input_rate)
                selectedInRate = row - removeRowsInRate;
        }
        rateRows.commit();
        modelInRate->removeRows(0, removeRowsInRate);
        ui->comboBoxAudioInputRate->setCurrentIndex(-1);
        ui->comboBoxAudioInputRate->setCurrentIndex(selectedInRate);
    }

    ui->comboBoxAudioInputRate->setToolTip(
        tr("Rate the host input capture device is opened at.\n\n"
           "44100 divides evenly by SB16/AWE32 rates of 44.1/22/11 kHz."));

    ui->checkBoxSoundInput->setChecked(sound_input_enabled > 0);

    fmRadioStations.assign(fm_radio_stations, fm_radio_stations + fm_radio_station_count);
    ui->pushButtonFMRadio->setToolTip(
        tr("Virtual FM radio stations received by emulated FM tuners,\n"
           "such as the one on the 3dfx Voodoo3 3500 TV (NTSC)."));

    onCurrentMachineChanged(machine);
}

void
SettingsSound::populateAudioDevices()
{
    const QString inName = QString(sound_input_dev_name);

    {
        // Audio Input Device
        auto *modelAudioIn      = ui->comboBoxAudioInputDevice->model();
        auto  removeRowsAudioIn = modelAudioIn->rowCount();
        int   selectedInputRow  = 0;

        Models::Batch inputRows(modelAudioIn);
        int inputRow = inputRows.add(tr("System Default"), QString(""));
        if (inName.isEmpty())
            selectedInputRow = inputRow - removeRowsAudioIn;

        bool inputDevMatched = (inName.isEmpty());

        const char *inDevList = sound_backend_get_input_devices();
        if (inDevList != nullptr) {
            const char *dev = inDevList;
            while (*dev != '\0') {
                QString devName = QString::fromUtf8(dev);
                inputRow        = inputRows.add(devName, devName);
                if (devName == inName) {
                    selectedInputRow = inputRow - removeRowsAudioIn;
                    inputDevMatched  = true;
                }
                dev += strlen(dev) + 1;
            }
        }

        if (!inputDevMatched) {
            inputRow         = inputRows.add(tr("%1 (not detected)").arg(inName),
                                             inName);
            selectedInputRow = inputRow - removeRowsAudioIn;
        }
        inputRows.commit();

        modelAudioIn->removeRows(0, removeRowsAudioIn);
        ui->comboBoxAudioInputDevice->setCurrentIndex(-1);
        ui->comboBoxAudioInputDevice->setCurrentIndex(selectedInputRow);
    }
}

SettingsSound::~SettingsSound()
{
    delete scMidiIn;
    delete scMidiOut;

    for (uint8_t i = 0; i < SOUND_CARD_MAX; ++i)
        delete scSound[i];

    delete ui;
}

int
SettingsSound::changed()
{
    int has_changed  = 0;
    int soft_changed = 0;

    for (uint8_t i = 0; i < SOUND_CARD_MAX; ++i) {
        QComboBox *cbox  = findChild<QComboBox *>(QString("comboBoxSoundCard%1").arg(i + 1));
        has_changed     |= (sound_card_current[i]      != cbox->currentData().toInt());
        has_changed     |= sound_card_cfg_changed[i];
    }

    has_changed  |= (fm_driver                  != ui->comboBoxFM->currentData().toInt());
    has_changed  |= (cms_legacy                 != ui->comboBoxCMS->currentData().toInt());
    has_changed  |= (mpu401_standalone_enable   != standaloneMpuEnabled());
    has_changed  |= mpu401_cfg_changed;
    // Switching the standalone MPU descriptor requires rebuilding the ISA device.
    has_changed  |= midi_out_device_is_scc1(midi_output_device_current) !=
                    midi_out_device_is_scc1(ui->comboBoxMidiOut->currentData().toInt());

    soft_changed |= (sound_input_enabled         != (ui->checkBoxSoundInput->isChecked() ? 1 : 0));
    soft_changed |= (QString(sound_input_dev_name) != ui->comboBoxAudioInputDevice->currentData().toString());
    soft_changed |= (sb_input_rate != ui->comboBoxAudioInputRate->currentData().toInt());

    soft_changed |= fmRadioStationsChanged();

    const int output = ui->comboBoxMidiOut->currentData().toInt();
    soft_changed |= (midi_output_device_current != output);
    soft_changed |= midi_output_device_cfg_changed;
    const auto pending = pendingRoms.constFind(output);
    if (pending != pendingRoms.cend()) {
        device_context_t ctx{};
        device_set_context(&ctx, midi_out_device_getdevice(output), 0);
        soft_changed |= pending->changed(ctx.name);
    }
    soft_changed |= (midi_input_device_current  != ui->comboBoxMidiIn->currentData().toInt());
    soft_changed |= midi_input_device_cfg_changed;

    return has_changed ? (SETTINGS_CHANGED | SETTINGS_REQUIRE_HARD_RESET) :
                         (soft_changed ? SETTINGS_CHANGED : 0);
}

void
SettingsSound::restore()
{
}

int
SettingsSound::soundCard(int i) const
{
    const QComboBox *cbox = findChild<QComboBox *>(QString("comboBoxSoundCard%1").arg(i + 1));

    return cbox ? cbox->currentData().toInt() : 0;
}

void
SettingsSound::save(int soft)
{
    midi_output_device_current = ui->comboBoxMidiOut->currentData().toInt();
    if (pendingRoms.contains(midi_output_device_current)) {
        device_context_t ctx{};
        device_set_context(&ctx, midi_out_device_getdevice(midi_output_device_current), 0);
        pendingRoms.take(midi_output_device_current).save(ctx.name);
    }
    midi_input_device_current = ui->comboBoxMidiIn->currentData().toInt();

    const bool inputMoved  = (QString(sound_input_dev_name)
                              != ui->comboBoxAudioInputDevice->currentData().toString())
                          || (sound_input_enabled != (ui->checkBoxSoundInput->isChecked() ? 1 : 0))
                          || (sb_input_rate != ui->comboBoxAudioInputRate->currentData().toInt());

    sound_input_enabled = ui->checkBoxSoundInput->isChecked() ? 1 : 0;

    QByteArray inDevName = ui->comboBoxAudioInputDevice->currentData().toString().toUtf8();
    strncpy(sound_input_dev_name, inDevName.constData(), sizeof(sound_input_dev_name) - 1);
    sound_input_dev_name[sizeof(sound_input_dev_name) - 1] = '\0';

    sb_input_rate = ui->comboBoxAudioInputRate->currentData().toInt();
    if (sb_input_rate != FREQ_44100 && sb_input_rate != FREQ_48000)
        sb_input_rate = FREQ_44100;

    if (fmRadioStationsChanged()) {
        fm_radio_station_count = 0;
        for (const auto &station : fmRadioStations)
            fm_radio_stations[fm_radio_station_count++] = station;
        fm_radio_apply();
    }

    if (soft) {
        if (inputMoved)
            sound_reopen_input();
        return;
    }

    for (uint8_t i = 0; i < SOUND_CARD_MAX; ++i) {
        QComboBox *cbox       = findChild<QComboBox *>(QString("comboBoxSoundCard%1").arg(i + 1));
        sound_card_current[i] = cbox->currentData().toInt();
    }

    fm_driver  = ui->comboBoxFM->currentData().toInt();
    cms_legacy = ui->comboBoxCMS->currentData().toInt();

    mpu401_standalone_enable = standaloneMpuEnabled();
}

static bool
allowMpu401(Ui::SettingsSound *ui)
{
    QString midiOut = midi_out_device_get_internal_name(ui->comboBoxMidiOut->currentData().toInt());
    QString midiIn  = midi_in_device_get_internal_name(ui->comboBoxMidiIn->currentData().toInt());

    if (midiOut.isEmpty())
        return false;

    if (midiOut == QStringLiteral("none") && midiIn == QStringLiteral("none"))
        return false;

    return true;
}

/* Lists the MIDI devices there are or, without asking the host, only the one
   in use. */
static void
fillMidiList(QComboBox *box, SettingsCompleter *completer, int current, bool askHost,
             Models::DeviceFn device, Models::NameFn internalName, Models::AvailableFn available)
{
    auto     *model       = box->model();
    const int removeRows  = model->rowCount();
    int       selectedRow = 0;

    Models::Batch rows(model);
    if (askHost) {
        for (const auto &midi : Models::Devices(device, internalName, available, 0)) {
            if (midi.available) {
                int row = rows.add(midi.name, midi.id);
                completer->addDevice(nullptr, midi.name);
                if (midi.id == current)
                    selectedRow = row - removeRows;
            }
        }
    } else
        rows.add(DeviceConfig::DeviceName(device(current), internalName(current), 0), current);
    rows.commit();

    model->removeRows(0, removeRows);
    box->setEnabled(model->rowCount() > 0);
    box->setCurrentIndex(-1);
    box->setCurrentIndex(selectedRow);
}

/* Asking the host for its MIDI devices can take half a second, so it waits
   until the page is looked at or saved. Until then the MIDI lists only hold
   the devices in use. */
void
SettingsSound::listMidiDevices()
{
    if (midiListed)
        return;

    midiListed = true;
    onCurrentMachineChanged(machineId);
}

void
SettingsSound::showEvent(QShowEvent *event)
{
    listMidiDevices();
    QWidget::showEvent(event);
}

void
SettingsSound::onCurrentMachineChanged(const int machineId)
{
    inMachineChange = true;
    this->machineId = machineId;

    int c;

    // Sound Cards
    QComboBox          *cbox[SOUND_CARD_MAX]         = { 0 };
    QAbstractItemModel *models[SOUND_CARD_MAX]       = { 0 };
    int                 removeRows_[SOUND_CARD_MAX]  = { 0 };
    int                 selectedRows[SOUND_CARD_MAX] = { 0 };
    int                 m_has_snd                    = machine_has_flags(machineId, MACHINE_SOUND);
    const bool          m_fixed_snd                  = machine_has_flags_64(machineId, MACHINE_SOUND_FIXED);

    for (uint8_t i = 0; i < SOUND_CARD_MAX; ++i) {
        scSound[i]->removeRows();
        cbox[i]        = findChild<QComboBox *>(QString("comboBoxSoundCard%1").arg(i + 1));
        models[i]      = cbox[i]->model();
        removeRows_[i] = models[i]->rowCount();
    }

    scMidiOut->removeRows();
    scMidiIn->removeRows();

    std::vector<Models::Batch> rows(models, models + SOUND_CARD_MAX);
    for (const auto &card : Models::Devices(sound_card_getdevice, sound_card_get_internal_name, sound_card_available, 1)) {
        c = card.id;
        if (!card.available || !device_is_valid(card.dev, machineId))
            continue;

        for (uint8_t i = 0; i < SOUND_CARD_MAX; ++i) {
            if (m_fixed_snd) {
                /* Slot 1 is the machine's onboard sound and cannot be replaced. */
                if (i == 0) {
                    if (c != SOUND_INTERNAL)
                        continue;
                } else if (c == SOUND_INTERNAL) {
                    continue;
                }
            } else if ((c == SOUND_INTERNAL) && ((i != 0) || !m_has_snd)) {
                continue;
            }

            QString name = card.name;
            if (i == 0 && c == SOUND_INTERNAL && m_has_snd && machine_get_snd_device(machineId)) {
                const QString devName = DeviceConfig::DeviceName(machine_get_snd_device(machineId), machine_get_snd_device(machineId)->internal_name, 0);
                name += QStringLiteral(" (%1)").arg(devName);
            }
            int row = rows[i].add(name, c);
            scSound[i]->addDevice(card.dev, name);

            if (c == soundCardCurrent[i])
                selectedRows[i] = row - removeRows_[i];
        }
    }

    for (uint8_t i = 0; i < SOUND_CARD_MAX; ++i) {
        rows[i].commit();
        models[i]->removeRows(0, removeRows_[i]);
        cbox[i]->setEnabled(models[i]->rowCount() > 1 && !(m_fixed_snd && i == 0));
        cbox[i]->setCurrentIndex(-1);
        cbox[i]->setCurrentIndex(selectedRows[i]);
    }
    if (m_fixed_snd)
        ui->pushButtonConfigureSoundCard1->setEnabled(m_has_snd && device_has_config(machine_get_snd_device(machineId)));

    if (midiListed) {
        auto *model          = ui->comboBoxMidiOut->model();
        const int removeRows = model->rowCount();
        int selectedRow      = 0;

        Models::Batch midiOutRows(model);
        for (const auto &midi : Models::MidiOutDevices(&installed88)) {
            if (midi.available && device_is_valid(midi.dev, machineId)) {
                int row = midiOutRows.add(midi.name, midi.id);
                scMidiOut->addDevice(nullptr, midi.name);
                if (midi.id == midiOutCurrent)
                    selectedRow = row - removeRows;
            }
        }
        midiOutRows.commit();

        model->removeRows(0, removeRows);
        ui->comboBoxMidiOut->setEnabled(model->rowCount() > 0);
        ui->comboBoxMidiOut->setCurrentIndex(-1);
        ui->comboBoxMidiOut->setCurrentIndex(selectedRow);
    } else {
        const int current = device_is_valid(midi_out_device_getdevice(midiOutCurrent), machineId) ? midiOutCurrent : 0;
        fillMidiList(ui->comboBoxMidiOut, scMidiOut, current, false, midi_out_device_getdevice,
                     midi_out_device_get_internal_name, midi_out_device_available);
    }
    fillMidiList(ui->comboBoxMidiIn, scMidiIn, midiInCurrent, midiListed, midi_in_device_getdevice,
                 midi_in_device_get_internal_name, midi_in_device_available);

    // Standalone MPU401
    updateMpu401Enabled();

    updateSoundInputEnabled();

    midiInCurrent       = ui->comboBoxMidiIn->currentData().toInt();
    midiOutCurrent      = ui->comboBoxMidiOut->currentData().toInt();
    soundCardCurrent[0] = ui->comboBoxSoundCard1->currentData().toInt();
    soundCardCurrent[1] = ui->comboBoxSoundCard2->currentData().toInt();
    soundCardCurrent[2] = ui->comboBoxSoundCard3->currentData().toInt();
    soundCardCurrent[3] = ui->comboBoxSoundCard4->currentData().toInt();
    inMachineChange = false;
}

void
SettingsSound::updateSoundInputEnabled()
{
    bool hasInput = false;

    for (int i = 1; i <= 4; i++) {
        auto *cbox = findChild<QComboBox *>(QString("comboBoxSoundCard%1").arg(i));
        if (cbox == nullptr)
            continue;

        const int sndCard = cbox->currentData().toInt();
        if (sndCard == SOUND_INTERNAL) {
            const device_t *dev = machine_get_snd_device(machineId);
            if (machine_has_flags(machineId, MACHINE_SOUND) && (dev != nullptr) &&
                (dev->flags & DEVICE_AUDIO_IN))
                hasInput = true;
        } else if (sound_card_has_input(sndCard)) {
            hasInput = true;
        }
    }

    ui->checkBoxSoundInput->setEnabled(hasInput);
    ui->labelAudioInputDevice->setEnabled(hasInput);
    ui->labelAudioInputRate->setEnabled(hasInput);

    const bool on = hasInput && ui->checkBoxSoundInput->isChecked();
    ui->comboBoxAudioInputDevice->setEnabled(on);
    ui->comboBoxAudioInputRate->setEnabled(on);
}

void
SettingsSound::on_comboBoxSoundCard1_currentIndexChanged(int index)
{
    if (index < 0)
        return;

    int sndCard = ui->comboBoxSoundCard1->currentData().toInt();

    if (sndCard == SOUND_INTERNAL)
        ui->pushButtonConfigureSoundCard1->setEnabled(machine_has_flags(machineId, MACHINE_SOUND) && device_has_config(machine_get_snd_device(machineId)));
    else
        ui->pushButtonConfigureSoundCard1->setEnabled(sound_card_has_config(sndCard));
    if (!inMachineChange)
        soundCardCurrent[0] = sndCard;
    updateSoundInputEnabled();
}

void
SettingsSound::on_pushButtonConfigureSoundCard1_clicked()
{
    int   sndCard = ui->comboBoxSoundCard1->currentData().toInt();
    auto *device  = sound_card_getdevice(sndCard);

    if (sndCard == SOUND_INTERNAL) {
        device = machine_get_snd_device(machineId);
        sound_card_cfg_changed[0] |= DeviceConfig::ConfigureDevice(device);
    } else
        sound_card_cfg_changed[0] |= DeviceConfig::ConfigureDevice(device, 1);

}

void
SettingsSound::on_comboBoxSoundCard2_currentIndexChanged(int index)
{
    if (index < 0)
        return;

    int sndCard = ui->comboBoxSoundCard2->currentData().toInt();

    ui->pushButtonConfigureSoundCard2->setEnabled(sound_card_has_config(sndCard));
    if (!inMachineChange)
        soundCardCurrent[1] = sndCard;
    updateSoundInputEnabled();
}

void
SettingsSound::on_pushButtonConfigureSoundCard2_clicked()
{
    int             sndCard = ui->comboBoxSoundCard2->currentData().toInt();
    const device_t *device  = sound_card_getdevice(sndCard);
    sound_card_cfg_changed[1] |= DeviceConfig::ConfigureDevice(device, 2);
}

void
SettingsSound::on_comboBoxSoundCard3_currentIndexChanged(int index)
{
    if (index < 0)
        return;

    int sndCard = ui->comboBoxSoundCard3->currentData().toInt();

    ui->pushButtonConfigureSoundCard3->setEnabled(sound_card_has_config(sndCard));
    if (!inMachineChange)
        soundCardCurrent[2] = sndCard;
    updateSoundInputEnabled();
}

void
SettingsSound::on_pushButtonConfigureSoundCard3_clicked()
{
    int             sndCard = ui->comboBoxSoundCard3->currentData().toInt();
    const device_t *device  = sound_card_getdevice(sndCard);

    sound_card_cfg_changed[2] |= DeviceConfig::ConfigureDevice(device, 3);
}

void
SettingsSound::on_comboBoxSoundCard4_currentIndexChanged(int index)
{
    if (index < 0)
        return;

    int sndCard = ui->comboBoxSoundCard4->currentData().toInt();

    ui->pushButtonConfigureSoundCard4->setEnabled(sound_card_has_config(sndCard));
    if (!inMachineChange)
        soundCardCurrent[3] = sndCard;
    updateSoundInputEnabled();
}

void
SettingsSound::on_pushButtonConfigureSoundCard4_clicked()
{
    int             sndCard = ui->comboBoxSoundCard4->currentData().toInt();
    const device_t *device  = sound_card_getdevice(sndCard);

    sound_card_cfg_changed[3] |= DeviceConfig::ConfigureDevice(device, 4);
}

void
SettingsSound::on_checkBoxSoundInput_stateChanged(int state)
{
    (void) state;
    updateSoundInputEnabled();
}

bool
SettingsSound::standaloneMpuEnabled() const
{
    // Ignore the forced check for SCC-1 and the saved preference on unsupported machines.
    return mpu401Enabled && ui->checkBoxMPU401->isChecked();
}

void
SettingsSound::updateMpu401Enabled()
{
    const bool required = midi_out_device_is_scc1(ui->comboBoxMidiOut->currentData().toInt());
    const bool allowed = allowMpu401(ui) && (machine_has_bus(machineId, MACHINE_BUS_ISA) || machine_has_bus(machineId, MACHINE_BUS_MCA) || machine_has_bus(machineId, MACHINE_PC98));
    // Only a user toggle changes the preference restored after leaving SCC-1.
    const QSignalBlocker blocker(ui->checkBoxMPU401);
    ui->checkBoxMPU401->setChecked(required || (allowed && mpu401Enabled));
    ui->checkBoxMPU401->setEnabled(allowed && !required);
    ui->pushButtonConfigureMPU401->setEnabled(allowed && ui->checkBoxMPU401->isChecked());
}

void
SettingsSound::on_comboBoxMidiOut_currentIndexChanged(int index)
{
    if (index < 0)
        return;

    ui->pushButtonConfigureMidiOut->setEnabled(midi_out_device_has_config(ui->comboBoxMidiOut->currentData().toInt()));
    updateMpu401Enabled();

    if (!inMachineChange)
        midiOutCurrent = ui->comboBoxMidiOut->currentData().toInt();
}

void
SettingsSound::on_pushButtonConfigureMidiOut_clicked()
{
    const int id = ui->comboBoxMidiOut->currentData().toInt();
    const auto *device = midi_out_device_getdevice(id);
    auto pending = pendingRoms.value(id);
    const bool stage = !pending.device.isEmpty() || !strcmp(device->internal_name, "88emu");
    midi_output_device_cfg_changed |= DeviceConfig::ConfigureDevice(device, 0, qobject_cast<Settings *>(Settings::settings),
                                                                   stage ? &pending : nullptr);
    if (!pending.device.isEmpty())
        pendingRoms.insert(id, pending);
}

void
SettingsSound::on_comboBoxMidiIn_currentIndexChanged(int index)
{
    if (index < 0)
        return;

    ui->pushButtonConfigureMidiIn->setEnabled(midi_in_device_has_config(ui->comboBoxMidiIn->currentData().toInt()));
    updateMpu401Enabled();

    if (!inMachineChange)
        midiInCurrent = ui->comboBoxMidiIn->currentData().toInt();
}

void
SettingsSound::on_pushButtonConfigureMidiIn_clicked()
{
    midi_input_device_cfg_changed |= DeviceConfig::ConfigureDevice(midi_in_device_getdevice(ui->comboBoxMidiIn->currentData().toInt()));
}

void
SettingsSound::on_checkBoxMPU401_stateChanged(int state)
{
    ui->pushButtonConfigureMPU401->setEnabled(state == Qt::Checked);
    mpu401Enabled = (state == Qt::Checked);
}

void
SettingsSound::on_pushButtonConfigureMPU401_clicked()
{
    if (midi_out_device_is_scc1(ui->comboBoxMidiOut->currentData().toInt()))
        mpu401_cfg_changed |= DeviceConfig::ConfigureDevice(&scc1_mpu401_device);
    else if (machine_has_bus(machineId, MACHINE_PC98) > 0)
        mpu401_cfg_changed |= DeviceConfig::ConfigureDevice(&mpu401_pc98_device);
    else if (machine_has_bus(machineId, MACHINE_BUS_MCA) > 0)
        mpu401_cfg_changed |= DeviceConfig::ConfigureDevice(&mpu401_mca_device);
    else
        mpu401_cfg_changed |= DeviceConfig::ConfigureDevice(&mpu401_device);
}

bool
SettingsSound::fmRadioStationsChanged() const
{
    if (fmRadioStations.size() != static_cast<size_t>(fm_radio_station_count))
        return true;
    for (size_t i = 0; i < fmRadioStations.size(); ++i) {
        const fm_radio_station_t &a = fmRadioStations[i];
        const fm_radio_station_t &b = fm_radio_stations[i];
        if (a.freq_khz != b.freq_khz || a.source != b.source || a.stereo != b.stereo ||
            strcmp(a.name, b.name) || strcmp(a.path, b.path))
            return true;
    }
    return false;
}

void
SettingsSound::on_pushButtonFMRadio_clicked()
{
    FMRadioDialog dialog(fmRadioStations, this);
    if (dialog.exec() == QDialog::Accepted)
        fmRadioStations = dialog.stations();
}

static QString
rolandScanRoot()
{
    QString root = QString::fromUtf8(config_get_roland_rom_root());
    // Import the old Qt preference only for the default, non-portable profile.
    const QDir configDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    if (root.isEmpty() && !portable_mode && QFileInfo(global_cfg_path) == QFileInfo(configDir, GLOBAL_CONFIG_FILE))
        root = QSettings("86Box", "86Box").value("Roland/ROMRoot").toString();

    const QFileInfo saved(root);
    if (saved.isAbsolute() && saved.isDir() && saved.isReadable())
        return root;
    for (auto *rom = &rom_paths; rom; rom = rom->next) {
        const QFileInfo candidate(QDir(QString::fromUtf8(rom->path)), "sound/roland");
        if (candidate.isDir() && candidate.isReadable())
            return candidate.absoluteFilePath();
    }
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/86Box/roms/sound/roland";
}

void
SettingsSound::on_pushButtonRolandRoms_clicked()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Roland ROM Manager"));
    dialog.resize(740, 430);
    auto *layout = new QVBoxLayout(&dialog);
    auto *pathRow = new QHBoxLayout;
    auto *path = new FileField(&dialog);
    path->setDirectory(true);
    path->setMaximumWidth(QWIDGETSIZE_MAX);
    path->setFileName(rolandScanRoot());
    auto *label = new QLabel(tr("&Folder"), &dialog);
    label->setBuddy(path->findChild<QLineEdit *>());
    auto *scan = new QPushButton(tr("&Scan"), &dialog);
    pathRow->addWidget(label);
    pathRow->addWidget(path, 1);
    pathRow->addWidget(scan);
    layout->addLayout(pathRow);

    auto *list = new QTreeWidget(&dialog);
    list->setRootIsDecorated(false);
    list->setHeaderLabels({ tr("Model"), tr("Engine"), tr("ROM folder"), tr("Status") });
    list->header()->setStretchLastSection(false);
    list->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    list->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    layout->addWidget(list);
    auto *status = new QLabel(&dialog);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto *choose = buttons->button(QDialogButtonBox::Ok);
    choose->setText(tr("Use selected ROMs"));
    choose->setEnabled(false);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QTreeWidget::itemSelectionChanged, &dialog, [=] {
        choose->setEnabled(!list->selectedItems().isEmpty());
    });
    connect(path, &FileField::fileTextEntered, &dialog, [=] {
        list->clear();
        choose->setEnabled(false);
        status->setText(tr("Scan this folder and its subfolders for raw ROM images."));
    });

    std::vector<RolandRomSet> native;
#ifdef USE_SCC1
    native = roland_rom_sets();
#endif
    QList<RolandRoms::Match> matches;
    connect(scan, &QPushButton::clicked, &dialog, [&] {
        list->clear();
        choose->setEnabled(false);
        const auto root = QDir::fromNativeSeparators(path->fileName());
        if (root.isEmpty() || !QDir::isAbsolutePath(root) || !QFileInfo(root).isDir() || !QFileInfo(root).isReadable()) {
            status->setText(tr("Choose a readable folder using an absolute path."));
            return;
        }
        scan->setEnabled(false);
        path->setEnabled(false);
        status->setText(tr("Checking ROM sizes and SHA-256 hashes…"));
        auto result = std::make_shared<QList<RolandRoms::Match>>();
        auto *worker = QThread::create([result, root, native] {
#ifdef USE_SOUNDCANVAS
            *result = RolandRoms::scan(root, native);
#else
            *result = RolandRoms::scan(root, native, {});
#endif
        });
        connect(&dialog, &QDialog::finished, worker, [worker] { worker->requestInterruption(); });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        connect(worker, &QThread::finished, &dialog, [&, result, root] {
            matches = *result;
            path->setEnabled(true);
            scan->setEnabled(true);
            for (int i = 0; i < matches.size(); ++i) {
                const auto &match = matches[i];
                const int id = midi_out_device_get_from_internal_name(match.device.toUtf8().data());
                if (!id)
                    continue;
                QString name = midi_out_device_getdevice(id)->name;
                QString reason;
                if (ui->comboBoxMidiOut->findData(id) < 0)
                    reason = tr("Unavailable on this machine");
                if (match.model >= 0) {
#ifdef USE_SOUNDCANVAS
                    name = emu88_device.config[0].selection[match.model].description;
                    if (!(installed88 & (UINT64_C(1) << match.model)))
                        reason = tr("Needs 88emu plugin support");
#endif
                } else if (match.device == "scc1") {
                    name = match.revision == "cm300-v1.30" ? "Roland SCC-1A" : "Roland SCC-1";
                    name += " " + match.revision.section('-', 1);
                }
                const auto error = RolandRoms::pathError(match.folder, match.model >= 0);
                if (!error.isEmpty())
                    reason = error;
                const auto relative = QDir(root).relativeFilePath(match.folder);
                auto *row = new QTreeWidgetItem(list, { name, match.model >= 0 ? "88emu" : tr("Native"),
                                                      relative == "." ? tr("Scan folder") : relative,
                                                      reason.isEmpty() ? tr("Ready") : reason });
                row->setToolTip(2, match.folder);
                row->setData(0, Qt::UserRole, i);
                row->setData(0, Qt::UserRole + 1, id);
                row->setDisabled(!reason.isEmpty());
            }
            status->setText(list->topLevelItemCount() ? tr("Select a complete set. 88emu uses the smallest verified folder containing all required chips.")
                                                       : tr("No usable sets found. Check for missing or conflicting chips, or scan a smaller folder."));
        });
        worker->start();
    });
    scan->click();
    if (dialog.exec() != QDialog::Accepted || list->selectedItems().isEmpty())
        return;

    const auto *row = list->selectedItems().first();
    auto selected = matches.at(row->data(0, Qt::UserRole).toInt());
    const int id = row->data(0, Qt::UserRole + 1).toInt();
    selected.gain = pendingRoms.value(id).gain;
    pendingRoms.insert(id, selected);
    const auto root = QDir::fromNativeSeparators(path->fileName());
    if (RolandRoms::pathError(root, false).isEmpty())
        config_set_roland_rom_root(root.toUtf8().constData());
    ui->comboBoxMidiOut->setCurrentIndex(ui->comboBoxMidiOut->findData(id));
}
