// license:BSD-3-Clause
// Yamaha MU50 tone generator: an H8/3003 CPU, an SWP00 sound chip, 64K of
// battery-backed RAM, 14 front panel buttons and an HD44780 that drives the
// panel's LCD. Wiring after MAME 0.289's ymmu50.cpp and mulcd.cpp (R. Belmont,
// Olivier Galibert).
#ifndef XG_MU50_H
#define XG_MU50_H

#pragma once

#include "emu.h"

#include "cpu/h8/h83003.h"
#include "sound/swp00.h"
#include "video/hd44780.h"

// The LCD module's controller. Its 64 character cells of 5 x 8 dots are the
// dots, bars and icons of the panel's glass.
class mu50_lcd_device : public hd44780_base_device {
public:
	mu50_lcd_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 270000);
};

// The MU90 and MU100 share a two-row switch matrix and lamp latch.
struct mu_panel_matrix {
	u16 buttons = 0;
	u8 latch = 0xff;

	u8 leds() const { return (latch & 0x1f) | ((latch & 0x80) >> 2); }
	u8 read() const
	{
		u8 data = 0xff;
		if (!(latch & 0x20))
			data &= ~buttons;
		if (!(latch & 0x40))
			data &= ~(buttons >> 8);
		return data;
	}
};

class mu50_board_device : public device_t {
public:
	mu50_board_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// MIDI IN, one serial bit at a time (1 = idle)
	void midi_rx(int state) { m_cpu->sci_rx_w<1>(state); }

	h83003_device &cpu() { return *m_cpu; }
	swp00_device &swp00() { return *m_swp00; }
	mu50_lcd_device &lcd() { return *m_lcd; }

	// The three rows of the button matrix, one bit per button, 1 = pressed:
	// bit 2 to 6 of row 0 are Play, Edit, Mute/Solo, Part -, Part +; of row 1
	// Util, Effect, Enter, Select <, Select >; of row 2 Mode, none, Exit,
	// Value -, Value +.
	void set_buttons(int row, u8 pressed) { m_buttons[row] = pressed & 0x7c; }

	u8 contrast() const { return ((~m_p9 >> 3) & 0x6) | BIT(~m_pb, 1); } // 0 to 7
	u8 leds() const { return (~m_pb >> 2) & 0x1f; }

	static constexpr offs_t RAM_BASE = 0x200000;
	static constexpr offs_t RAM_SIZE = 0x10000;

protected:
	void device_add_mconfig(machine_config &config) override;
	void device_start() override {}
	void device_reset() override;

private:
	void map(address_map &map);

	void p6_w(u8 data);
	u8 pa_r();
	u8 pc_r();

	required_device<h83003_device> m_cpu;
	required_device<swp00_device> m_swp00;
	required_device<mu50_lcd_device> m_lcd;

	u8 m_p6 = 0xff, m_p9 = 0xff, m_pa = 0xff, m_pb = 0xff, m_pc = 0xff;
	u8 m_buttons[3] = {};
};

DECLARE_DEVICE_TYPE(MU50_LCD, mu50_lcd_device)
DECLARE_DEVICE_TYPE(MU50_BOARD, mu50_board_device)

#endif
