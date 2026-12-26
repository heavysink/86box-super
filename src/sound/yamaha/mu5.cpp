// license:BSD-3-Clause
#include "mu5.h"

DEFINE_DEVICE_TYPE(MU5_BOARD, mu5_board_device, "mu5", "Yamaha MU5")

mu5_board_device::mu5_board_device(const machine_config &config, const char *tag, device_t *owner, u32 clock) :
	device_t(config, MU5_BOARD, tag, owner, clock),
	cpu(*this, "cpu"), pcm(*this, "pcm"), lcd(*this, "lcd")
{
}

void mu5_board_device::map(address_map &map)
{
	map(0, 0x01ffff).rom().region("cpu", 0);
	map(0x200000, 0x21ffff).ram();
	map(0x400000, 0x400007).rw(pcm, FUNC(multipcm_device::read), FUNC(multipcm_device::write)).umask16(0xffff);
}

void mu5_board_device::device_add_mconfig(machine_config &config)
{
	// Reset the LCD first. The CPU raises E and reads the bus during port reset.
	MU50_LCD(config, lcd);
	H83002(config, cpu, 10'000'000);
	cpu->set_addrmap(AS_PROGRAM, &mu5_board_device::map);
	cpu->read_adc<7>().set_constant(0x3ff);
	cpu->read_port4().set([this] { return rows; });
	cpu->write_port4().set([this](u8 data) { rows = data; });
	cpu->read_port7().set([this] {
		u8 keys = 0x3f;
		for (int i = 0; i < 6; ++i)
			if (!BIT(rows, i))
				keys &= ~(buttons >> (6 * i));
		return keys;
	});
	cpu->read_porta().set_constant(0);
	cpu->read_port6().set([this] { return ctrl; });
	cpu->write_port6().set([this](u8 data) { control(data); });
	cpu->read_portb().set([this] { return bus; });
	cpu->write_portb().set([this](u8 data) { bus = data; });

	MULTIPCM(config, pcm, 9'400'000);
}

void mu5_board_device::control(u8 data)
{
	const bool edge = (ctrl ^ data) & 1;
	ctrl = data;
	if (edge) {
		switch (data & 7) {
		case 0: lcd->control_w(bus); break;
		case 3: bus = lcd->control_r(); break;
		case 4: lcd->data_w(bus); break;
		case 7: bus = lcd->data_r(); break;
		}
	}
}
