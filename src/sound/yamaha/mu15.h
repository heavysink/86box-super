// license:BSD-3-Clause
// MU15 wiring from MAME's ymmu15.cpp (Olivier Galibert).
#pragma once
#include "mu50.h"
#include "cpu/h8/swx00.h"

class mu15_device : public device_t {
public:
	mu15_device(const machine_config &config, const char *tag, device_t *owner, u32 clock = 0);
	required_device<swx00_device> cpu;
	required_device<mu50_lcd_device> lcd;
	u64 buttons = 0;

private:
	void device_add_mconfig(machine_config &config) override;
	void device_start() override {}
	void map(address_map &map);
	u16 pdt = 0xffff;
	u8 ctrl = 0;
};

DECLARE_DEVICE_TYPE(MU15, mu15_device)
