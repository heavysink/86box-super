// license:BSD-3-Clause
// Yamaha FB-01 wiring after MAME's fb01.cpp.
#pragma once

#include "mu50.h"
#include "../ymfm/ymfm_opm.h"
#include "z80.h"

class fb01_device : public device_t, public device_execute_interface, public device_sound_interface, private ymfm::ymfm_interface {
public:
	fb01_device(const machine_config &config, const char *tag, device_t *owner, u32 clock);
	required_device<mu50_lcd_device> lcd;
	u8 buttons = 0;
	void midi_bit(int bit);

private:
	void device_add_mconfig(machine_config &config) override;
	void device_start() override;
	void device_reset() override;
	void execute_run() override;
	void sound_stream_update(sound_stream &out) override;
	void ymfm_set_timer(u32 timer, s32 clocks) override;
	void ymfm_set_busy_end(u32 clocks) override { busy_end = total_cycles() + clocks * 3 / 2; }
	bool ymfm_is_busy() override { return total_cycles() < busy_end; }
	void ymfm_update_irq(bool asserted) override { irq = asserted; }
	u8 read(u8 port);
	void write(u8 port, u8 data);

	z80_t cpu {};
	u64 pins = 0;
	int cycles = 0;
	const u8 *rom = nullptr;
	u8 ram[0x4000] {};
	ymfm::ym2164 fm;
	emu_timer *timers[2] {};
	u64 busy_end = 0, tx_end = 0;
	bool irq = false;
	u8 command = 0, rx = 0, shift = 0;
	int bits = 0;
	bool ready = false;
};

DECLARE_DEVICE_TYPE(FB01, fb01_device)
