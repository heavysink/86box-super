// license:BSD-3-Clause
#include "mu100.h"

DEFINE_DEVICE_TYPE(MU100_BOARD, mu100_board_device, "mu100", "Yamaha MU100")

mu100_board_device::mu100_board_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, MU100_BOARD, tag, owner, clock),
	m_cpu(*this, "cpu"),
	m_swp30(*this, "swp30"),
	m_lcd(*this, "lcd")
{
}

void mu100_board_device::map(address_map &map)
{
	map(0x000000, 0x1fffff).rom().region("cpu", 0);
	map(0x200000, 0x21ffff).ram(); // work RAM, kept by the battery
	map(0x400000, 0x401fff).m(m_swp30, FUNC(swp30_device::map));
}

// The sound chip's own bus, in 32-bit words: three pairs of wave ROMs.
void mu100_board_device::wave_map(address_map &map)
{
	map(0x000000, 0x1fffff).rom().region("swp30", 0).mirror(0x200000);
	map(0x400000, 0x4fffff).rom().region("swp30", 0x800000).mirror(0x300000);
	map(0x800000, 0x9fffff).rom().region("swp30", 0x1000000).mirror(0x200000);
}

// The CPU comes before the sound chip, as in MAME: both execute, in this order.
void mu100_board_device::device_add_mconfig(machine_config &config)
{
	H8S2655(config, m_cpu, 16'000'000);
	m_cpu->set_addrmap(AS_PROGRAM, &mu100_board_device::map);
	// The A/D inputs: 0 and 2 are the audio inputs at rest, 4 is the host switch in its
	// MIDI position, 6 is a good battery, 7 tells the firmware which unit this is:
	// ground on the MU100, the supply voltage on the MU100R.
	m_cpu->read_adc<0>().set_constant(0);
	m_cpu->read_adc<1>().set_constant(0);
	m_cpu->read_adc<2>().set_constant(0);
	m_cpu->read_adc<3>().set_constant(0);
	m_cpu->read_adc<4>().set_constant(0);
	m_cpu->read_adc<5>().set_constant(0);
	m_cpu->read_adc<6>().set_constant(0x200);
	m_cpu->read_adc<7>().set([this] { return u16(m_rack ? 0x3ff : 0); });
	m_cpu->read_port1().set([this] { return p1_r(); });
	m_cpu->write_port1().set([this](u8 data) { m_p1 = data; });
	m_cpu->write_port2().set([this](u8 data) { p2_w(data); });
	m_cpu->write_portf().set([this](u8 data) {
		if (!(m_pf & 1) && (data & 1))
			m_panel.latch = m_p1;
		m_pf = data;
	});
	m_cpu->read_port6().set_constant(0); // no plug-in board
	m_cpu->read_porta().set_constant(0);

	SWP30(config, m_swp30);
	m_swp30->set_addrmap(AS_DATA, &mu100_board_device::wave_map);

	MU50_LCD(config, m_lcd);
}

void mu100_board_device::device_reset()
{
	m_p1 = m_p2 = 0xff;
	m_cpu->sci_rx_w<2>(1); // the plug-in boards' serial line, idle
}

// Port 1 carries LCD data. Port 2 strobes it.
u8 mu100_board_device::p1_r()
{
	if (m_p2 & 0x04) { // the LCD is enabled
		if (!(m_p2 & 0x02))
			return 0x00; // for a write
		return (m_p2 & 0x01) ? m_lcd->data_r() : m_lcd->control_r();
	}
	return (m_pf & 0x02) ? 0xff : m_panel.read();
}

void mu100_board_device::p2_w(u8 data)
{
	// the LCD takes a byte when its enable line falls
	if ((m_p2 & 0x04) && !(data & 0x04) && !(m_p2 & 0x02)) {
		if (m_p2 & 0x01)
			m_lcd->data_w(m_p1);
		else
			m_lcd->control_w(m_p1);
	}
	m_p2 = data;
}
