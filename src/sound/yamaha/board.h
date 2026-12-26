// license:BSD-3-Clause
// Yamaha DB50XG / DB60XG / MU10: an H8/3002 CPU and an SWP00
// sound chip. Wiring after MAME 0.289's db50xg.cpp and db60xg.cpp (Olivier Galibert).
#ifndef XG_BOARD_H
#define XG_BOARD_H

#pragma once

#include "emu.h"

#include "cpu/h8/h83002.h"
#include "sound/swp00.h"

class xg_board_device : public device_t {
public:
	xg_board_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	void set_mu10();
	bool mu10() const { return m_mu10; }
	bool led() const { return m_led; }

	h83002_device &cpu() { return *m_cpu; }
	swp00_device &swp00() { return *m_swp00; }

protected:
	void device_add_mconfig(machine_config &config) override;
	void device_start() override {}
	void device_reset() override;

private:
	bool m_mu10 = false, m_led = false;
	void map(address_map &map);

	required_device<h83002_device> m_cpu;
	required_device<swp00_device> m_swp00;
};

DECLARE_DEVICE_TYPE(XG_BOARD, xg_board_device)

#endif
