// license:BSD-3-Clause
#include "board.h"

DEFINE_DEVICE_TYPE(XG_BOARD, xg_board_device, "xgboard", "Yamaha DB50XG/DB60XG")

xg_board_device::xg_board_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, XG_BOARD, tag, owner, clock),
	m_cpu(*this, "cpu"),
	m_swp00(*this, "swp00")
{
}

void xg_board_device::map(address_map &map)
{
	map(0x000000, 0x07ffff).rom().region("cpu", 0);
	map(0x400000, 0x4007ff).m(m_swp00, FUNC(swp00_device::map));
	map(0x600000, 0x607fff).ram();
}

void xg_board_device::device_add_mconfig(machine_config &config)
{
	H83002(config, m_cpu, 12'000'000);
	m_cpu->set_addrmap(AS_PROGRAM, &xg_board_device::map);

	SWP00(config, m_swp00);
}

void xg_board_device::device_reset()
{
	// IRQ0 is active-low and wired to ground
	m_cpu->set_input_line(0, ASSERT_LINE);
}
