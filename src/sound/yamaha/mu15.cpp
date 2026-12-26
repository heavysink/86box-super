// license:BSD-3-Clause
#include "mu15.h"

DEFINE_DEVICE_TYPE(MU15, mu15_device, "mu15", "Yamaha MU15")

mu15_device::mu15_device(const machine_config &config, const char *tag, device_t *owner, u32 clock) :
	device_t(config, MU15, tag, owner, clock), cpu(*this, "cpu"), lcd(*this, "lcd")
{
}

void mu15_device::map(address_map &map)
{
	map(0, 0x1fffff).rom().region("cpu", 0);
	map(0x200000, 0x21ffff).ram();
	map(0xc00000, 0xc07fff).ram();
}

void mu15_device::device_add_mconfig(machine_config &config)
{
	MU50_LCD(config, lcd);
	// The firmware counts 2 ms per timer tick at twice the 8.4672 MHz crystal frequency.
	SWX00(config, cpu, 16'934'400);
	cpu->set_addrmap(AS_PROGRAM, &mu15_device::map);
	for (int i = 0; i < 2; ++i)
		cpu->sci_set_external_clock_period(i, attotime::from_hz(500000));
	cpu->read_adc<0>().set_constant(0);
	cpu->read_adc<1>().set_constant(0);
	cpu->read_adc<2>().set_constant(0x3ff);
	cpu->read_adc<3>().set_constant(0);
	cpu->read_pad().set([this] {
		u8 keys = 0x3f; // the firmware ORs the two unwired bits into the row before
		for (int i = 0; i < 6; ++i)
			if (!BIT(pdt, 5 - i))
				keys &= ~(buttons >> (6 * i) & 0x3f);
		return keys;
	});
	cpu->write_pdt().set([this](u16 data) { pdt = data; });
	cpu->read_pdt().set([this] {
		u8 bus = (ctrl & 12) == 12 ? lcd->read(BIT(ctrl, 1)) : 0;
		return ((bus & 0xc0) << 8) | ((bus & 0x3f) << 6);
	});
	cpu->write_cmah().set([this](u8 data) {
		if ((ctrl & 12) == 8 && !(data & 12))
			lcd->write(BIT(data, 1), ((pdt >> 8) & 0xc0) | ((pdt >> 6) & 0x3f));
		ctrl = data;
	});
}
