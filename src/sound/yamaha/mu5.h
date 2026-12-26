// license:BSD-3-Clause
// Wiring after MAME's ymmu5.cpp (R. Belmont).
#pragma once

#include "mu50.h"
#include "cpu/h8/h83002.h"
#include "sound/multipcm.h"

class mu5_board_device : public device_t {
public:
	mu5_board_device(const machine_config &config, const char *tag, device_t *owner, u32 clock = 0);

	required_device<h83002_device> cpu;
	required_device<multipcm_device> pcm;
	required_device<mu50_lcd_device> lcd;
	u64 buttons = 0;

private:
	void device_add_mconfig(machine_config &config) override;
	void device_start() override {}
	void map(address_map &map);
	void control(u8 data);
	u8 rows = 0, ctrl = 0, bus = 0;
};

DECLARE_DEVICE_TYPE(MU5_BOARD, mu5_board_device)
