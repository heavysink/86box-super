// license:BSD-3-Clause
#include "tg100.h"

DEFINE_DEVICE_TYPE(TG100, tg100_device, "tg100", "Yamaha TG100")

tg100_device::tg100_device(const machine_config &config, const char *tag, device_t *owner, u32 clock) :
	device_t(config, TG100, tag, owner, clock),
	cpu(*this, "cpu"), pcm(*this, "pcm"), lcd(*this, "lcd")
{
}

void tg100_device::map(address_map &map)
{
	map(0, 0x7fff).rom().region("cpu", 0);
	map(0x9000, 0x9003).rw(pcm, FUNC(multipcm_device::read), FUNC(multipcm_device::write));
	map(0xa000, 0xa000).r(FUNC(tg100_device::keys));
	map(0xe000, 0xe001).w(lcd, FUNC(hd44780_base_device::write));
	map(0xf000, 0xf001).r(lcd, FUNC(hd44780_base_device::read));
	map(0x80000, 0x9ffff).rom().region("cpu", 0);
	map(0xc0000, 0xc7fff).ram();
}

void tg100_device::device_add_mconfig(machine_config &config)
{
	MU50_LCD(config, lcd, 1'228'800);
	lcd->set_lcd_size(2, 8);
	HD6435208(config, cpu, 20'000'000);
	cpu->set_addrmap(AS_PROGRAM, &tg100_device::map);
	cpu->read_adc<0>().set_constant(0);
	cpu->read_adc<1>().set_constant(0); // MIDI
	cpu->read_port5().set_constant(1); // erased EEPROM
	MULTIPCM(config, pcm, 9'400'000);
}
