// license:BSD-3-Clause
// Wiring after MAME's tg100.cpp (R. Belmont, superctr).
#pragma once

#include "mu50.h"
#include "cpu/h8500/h8520.h"
#include "sound/multipcm.h"

class tg100_device : public device_t {
public:
	tg100_device(const machine_config &config, const char *tag, device_t *owner, u32 clock = 0);
	required_device<h8520_device> cpu;
	required_device<multipcm_device> pcm;
	required_device<mu50_lcd_device> lcd;
	u8 buttons = 0;

private:
	void device_add_mconfig(machine_config &config) override;
	void device_start() override {}
	void map(address_map &map);
	u8 keys() { return ~(buttons & 0x3f); }
};

DECLARE_DEVICE_TYPE(TG100, tg100_device)
