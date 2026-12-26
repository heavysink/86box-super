// license:BSD-3-Clause
#include "mu90.h"

DEFINE_DEVICE_TYPE(MU90_BOARD, mu90_board_device, "mu90", "Yamaha MU90")

mu90_board_device::mu90_board_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, MU90_BOARD, tag, owner, clock),
	m_cpu(*this, "cpu"),
	m_swp30(*this, "swp30"),
	m_lcd(*this, "lcd")
{
}

void mu90_board_device::map(address_map &map)
{
	map(0x000000, 0x0fffff).rom().region("cpu", 0);
	map(0x200000, 0x20ffff).ram(); // work RAM, kept by the battery
	map(0x400000, 0x401fff).m(m_swp30, FUNC(swp30_device::map));
}

// The sound chip's own bus: 2M words of 32 bits from the two wave ROMs.
void mu90_board_device::wave_map(address_map &map)
{
	map(0x000000, 0x1fffff).rom().region("swp30", 0);
}

// The CPU comes before the sound chip, as in MAME: both execute, in this order.
void mu90_board_device::device_add_mconfig(machine_config &config)
{
	H83002(config, m_cpu, 16'000'000);
	m_cpu->set_addrmap(AS_PROGRAM, &mu90_board_device::map);
	// The A/D inputs: 0 and 2 are the audio inputs at rest, 4 is the host
	// switch in its MIDI position, 6 is a good battery.
	m_cpu->read_adc<0>().set_constant(0);
	m_cpu->read_adc<1>().set_constant(0);
	m_cpu->read_adc<2>().set_constant(0);
	m_cpu->read_adc<3>().set_constant(0);
	m_cpu->read_adc<4>().set_constant(0);
	m_cpu->read_adc<5>().set_constant(0);
	m_cpu->read_adc<6>().set_constant(0x200);
	m_cpu->read_adc<7>().set_constant(0);
	m_cpu->read_port6().set_constant(0);
	// Not wired in MAME's ymmu90.cpp, where it reads as ones. Bit 4 set tells the firmware that the
	// line is down: after a receive overrun, which too many notes at once can cause, it then turns
	// the MIDI receiver off, and in the end for good. MAME wires the MU50's port 9 like this.
	m_cpu->read_port9().set_constant(0);
	m_cpu->write_porta().set([this](u8 data) { pa_w(data); });
	m_cpu->read_portb().set([this] { return pb_r(); });
	m_cpu->write_portb().set([this](u8 data) { m_pb = data; });

	SWP30(config, m_swp30);
	m_swp30->set_addrmap(AS_DATA, &mu90_board_device::wave_map);

	MU50_LCD(config, m_lcd);
}

void mu90_board_device::device_reset()
{
	// IRQ0 is active-low and wired to ground
	m_cpu->set_input_line(0, ASSERT_LINE);
}

// Port B carries LCD data. Port A strobes it.
void mu90_board_device::pa_w(u8 data)
{
	if ((m_pa & 0x20) && !(data & 0x20) && !(m_pa & 0x40)) {
		if (m_pa & 0x02)
			m_lcd->data_w(m_pb);
		else
			m_lcd->control_w(m_pb);
	}
	if (!(m_pa & 0x08) && (data & 0x08))
		m_panel.latch = m_pb;
	m_pa = data;
}

u8 mu90_board_device::pb_r()
{
	if ((m_pa & 0x20) && (m_pa & 0x40))
		return (m_pa & 0x02) ? m_lcd->data_r() : m_lcd->control_r();
	return (m_pa & 0x10) ? 0xff : m_panel.read();
}
