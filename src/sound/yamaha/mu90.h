// license:BSD-3-Clause
// Yamaha MU90 tone generator: an H8/3002 CPU, an SWP30 sound chip, 64K of
// battery-backed RAM and the MU series' LCD. Wiring
// after MAME 0.289's ymmu90.cpp (R. Belmont, Olivier Galibert).
#ifndef XG_MU90_H
#define XG_MU90_H

#pragma once

#include "emu.h"

#include "cpu/h8/h83002.h"
#include "sound/swp30.h"
#include "mu50.h" // the LCD

class mu90_board_device : public device_t {
public:
	mu90_board_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// MIDI IN A, one serial bit at a time (1 = idle)
	void midi_rx(int state) { m_cpu->sci_rx_w<1>(state); }

	h83002_device &cpu() { return *m_cpu; }
	swp30_device &swp30() { return *m_swp30; }

	mu50_lcd_device &lcd() { return *m_lcd; }
	void set_buttons(u16 pressed) { m_panel.buttons = pressed; }
	u8 leds() const { return m_panel.leds(); }

protected:
	void device_add_mconfig(machine_config &config) override;
	void device_start() override {}
	void device_reset() override;

private:
	mu_panel_matrix m_panel;
	void map(address_map &map);
	void wave_map(address_map &map);

	void pa_w(u8 data);
	u8 pb_r();

	required_device<h83002_device> m_cpu;
	required_device<swp30_device> m_swp30;
	required_device<mu50_lcd_device> m_lcd;

	u8 m_pa = 0xff, m_pb = 0xff;
};

DECLARE_DEVICE_TYPE(MU90_BOARD, mu90_board_device)

#endif
