// license:BSD-3-Clause
#define CHIPS_IMPL
#include "fb01.h"

DEFINE_DEVICE_TYPE(FB01, fb01_device, "fb01", "Yamaha FB-01")

fb01_device::fb01_device(const machine_config &config, const char *tag, device_t *owner, u32 clock) :
	device_t(config, FB01, tag, owner, clock),
	device_execute_interface(config, *this), device_sound_interface(config, *this),
	lcd(*this, "lcd"), fm(*this)
{
}

void fb01_device::device_add_mconfig(machine_config &config)
{
	MU50_LCD(config, lcd);
	lcd->set_lcd_size(2, 8);
}

void fb01_device::device_start()
{
	set_icountptr(cycles);
	rom = machine().memregion(":cpu")->base();
	stream_alloc(0, 2, fm.sample_rate(4'000'000));
	for (int i = 0; i < 2; ++i)
		timers[i] = machine().scheduler().timer_alloc([this, i](s32) {
			stream()->update();
			m_engine->engine_timer_expired(i);
		});
}

void fb01_device::device_reset()
{
	pins = z80_init(&cpu);
	fm.reset();
}

void fb01_device::ymfm_set_timer(u32 timer, s32 clocks)
{
	timers[timer & 1]->adjust(clocks < 0 ? attotime::never : attotime::from_ticks(clocks, 4'000'000));
}

void fb01_device::sound_stream_update(sound_stream &out)
{
	for (int i = 0; i < out.samples(); ++i) {
		ymfm::ym2164::output_data sample;
		fm.generate(&sample);
		for (int ch = 0; ch < 2; ++ch)
			out.put_int_clamp(ch, i, sample.data[ch], 32768);
	}
}

// The 71051 receives 8-N-1. midi_serial_tx supplies one callback per bit.
void fb01_device::midi_bit(int bit)
{
	if (++bits <= 1)
		shift = 0;
	else if (bits <= 9)
		shift |= bit << (bits - 2);
	else {
		bits = 0;
		if (command & 4) {
			rx = shift;
			ready = true;
		}
	}
}

u8 fb01_device::read(u8 port)
{
	switch (port) {
	case 1: return fm.read_status();
	case 0x10: ready = false; return rx;
	case 0x11: return (total_cycles() >= tx_end ? 5 : 0) | (ready ? 2 : 0);
	case 0x20: return ~buttons;
	case 0x30: case 0x31: return lcd->read(port & 1);
	default: return 0xff;
	}
}

void fb01_device::write(u8 port, u8 data)
{
	switch (port) {
	case 0: case 1:
		stream()->update();
		fm.write(port, data);
		break;
	case 0x10: tx_end = total_cycles() + 1920; break; // 320 us at 6 MHz
	case 0x11: command = data; break;
	case 0x30: case 0x31: lcd->write(port & 1, data); break;
	}
}

void fb01_device::execute_run()
{
	while (cycles > 0) {
		--cycles;
		if (irq || ready || ((command & 1) && total_cycles() >= tx_end))
			pins |= Z80_INT;
		else
			pins &= ~Z80_INT;
		pins = z80_tick(&cpu, pins);
		const u16 address = Z80_GET_ADDR(pins);
		if (pins & Z80_MREQ) {
			if (pins & Z80_RD) {
				Z80_SET_DATA(pins, address < 0x8000 ? rom[address] : ram[address & 0x3fff]);
			} else if ((pins & Z80_WR) && address >= 0x8000)
				ram[address & 0x3fff] = Z80_GET_DATA(pins);
		} else if (pins & Z80_IORQ) {
			if (pins & Z80_M1) {
				Z80_SET_DATA(pins, 0xff);
			} else if (pins & Z80_RD) {
				Z80_SET_DATA(pins, read(address));
			} else if (pins & Z80_WR)
				write(address, Z80_GET_DATA(pins));
		}
	}
}
