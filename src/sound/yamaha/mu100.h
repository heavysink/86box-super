// license:BSD-3-Clause
// Yamaha MU100 and MU100R tone generators: an H8S/2655 CPU, an SWP30 sound
// chip with 24 MB of wave ROM, 128K of battery-backed RAM and the MU
// series' LCD. The MU100R is the same unit for a rack, with a second
// slot for a plug-in board; its firmware knows which it is from a voltage on an
// A/D input. No plug-in board is emulated: both slots are empty.
// Wiring after MAME 0.289's ymmu100.cpp (R. Belmont, Olivier Galibert).
#ifndef XG_MU100_H
#define XG_MU100_H

#pragma once

#include "emu.h"

#include "cpu/h8/h8s2655.h"
#include "sound/swp30.h"
#include "mu50.h" // the LCD

class mu100_board_device : public device_t {
public:
	mu100_board_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// Before the machine starts: true for the MU100R.
	void set_rack(bool rack) { m_rack = rack; }

	// MIDI IN A, one serial bit at a time (1 = idle)
	void midi_rx(int state) { m_cpu->sci_rx_w<1>(state); }

	h8s2655_device &cpu() { return *m_cpu; }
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
	u8 m_pf = 0xff;
	void map(address_map &map);
	void wave_map(address_map &map);

	u8 p1_r();
	void p2_w(u8 data);

	required_device<h8s2655_device> m_cpu;
	required_device<swp30_device> m_swp30;
	required_device<mu50_lcd_device> m_lcd;

	bool m_rack = false;
	u8 m_p1 = 0xff, m_p2 = 0xff;
};

DECLARE_DEVICE_TYPE(MU100_BOARD, mu100_board_device)

#endif
