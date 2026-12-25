// license:BSD-3-Clause
#include "mu50.h"

DEFINE_DEVICE_TYPE(MU50_LCD, mu50_lcd_device, "mu50lcd", "Yamaha MU50 LCD")
DEFINE_DEVICE_TYPE(MU50_BOARD, mu50_board_device, "mu50", "Yamaha MU50")

namespace {
enum { P6_LCD_RS = 0x04, P6_LCD_RW = 0x02, P6_LCD_ENABLE = 0x01 };
}

mu50_lcd_device::mu50_lcd_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	hd44780_base_device(mconfig, MU50_LCD, tag, owner, clock)
{
	set_lcd_size(4, 20);
}

mu50_board_device::mu50_board_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, MU50_BOARD, tag, owner, clock),
	m_cpu(*this, "cpu"),
	m_swp00(*this, "swp00"),
	m_lcd(*this, "lcd")
{
}

void mu50_board_device::map(address_map &map)
{
	map(0x000000, 0x07ffff).rom().region("cpu", 0);
	map(RAM_BASE, RAM_BASE + RAM_SIZE - 1).ram(); // work RAM, kept by the battery
	map(0x400000, 0x4007ff).m(m_swp00, FUNC(swp00_device::map));
}

void mu50_board_device::device_add_mconfig(machine_config &config)
{
	H83003(config, m_cpu, 10'000'000);
	m_cpu->set_addrmap(AS_PROGRAM, &mu50_board_device::map);
	// The A/D inputs: 0 and 2 are the unused audio inputs at rest, 4 is the
	// host switch in its MIDI position, 6 is a good battery.
	m_cpu->read_adc<0>().set_constant(0x3ff);
	m_cpu->read_adc<1>().set_constant(0);
	m_cpu->read_adc<2>().set_constant(0x3ff);
	m_cpu->read_adc<3>().set_constant(0);
	m_cpu->read_adc<4>().set_constant(0);
	m_cpu->read_adc<5>().set_constant(0);
	m_cpu->read_adc<6>().set_constant(0x200);
	m_cpu->read_adc<7>().set_constant(0);
	m_cpu->read_port6().set([this] { return m_p6; });
	m_cpu->write_port6().set([this](u8 data) { p6_w(data); });
	m_cpu->write_port9().set([this](u8 data) { m_p9 = data; });
	m_cpu->read_porta().set([this] { return pa_r(); });
	m_cpu->write_porta().set([this](u8 data) { m_pa = data; });
	m_cpu->read_portb().set([this] { return m_pb; });
	m_cpu->write_portb().set([this](u8 data) { m_pb = data; });
	m_cpu->read_portc().set([this] { return pc_r(); });
	m_cpu->write_portc().set([this](u8 data) { m_pc = data; });
	m_cpu->read_port7().set_constant(0);
	m_cpu->read_port9().set_constant(0);

	SWP00(config, m_swp00);
	MU50_LCD(config, m_lcd);
}

void mu50_board_device::device_reset()
{
	// IRQ0 is active-low and wired to ground
	m_cpu->set_input_line(0, ASSERT_LINE);
}

// Port 6 holds the LCD's control lines and port A its data. The controller
// takes a write when its enable line falls.
void mu50_board_device::p6_w(u8 data)
{
	data ^= P6_LCD_ENABLE;
	if ((m_p6 & P6_LCD_ENABLE) && !(data & P6_LCD_ENABLE) && !(m_p6 & P6_LCD_RW)) {
		if (m_p6 & P6_LCD_RS)
			m_lcd->data_w(m_pa);
		else
			m_lcd->control_w(m_pa);
	}
	m_p6 = data;
}

u8 mu50_board_device::pa_r()
{
	if (m_p6 & P6_LCD_ENABLE) {
		if (!(m_p6 & P6_LCD_RW))
			return 0x00;
		return (m_p6 & P6_LCD_RS) ? m_lcd->data_r() : m_lcd->control_r();
	}
	return m_pa;
}

// Port C scans the buttons: bits 0, 1 and 7 select a row, a pressed button pulls its bit low.
u8 mu50_board_device::pc_r()
{
	u8 res = m_pc | 0x7c;
	if (!(m_pc & 0x01))
		res &= ~m_buttons[0];
	if (!(m_pc & 0x02))
		res &= ~m_buttons[1];
	if (!(m_pc & 0x80))
		res &= ~m_buttons[2];
	return res;
}
