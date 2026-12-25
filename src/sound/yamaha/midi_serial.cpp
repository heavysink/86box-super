// license:BSD-3-Clause
#include "midi_serial.h"

midi_serial_tx::midi_serial_tx(running_machine &machine, std::function<void(int)> line) :
	m_line(std::move(line))
{
	m_tra_clock = machine.scheduler().timer_alloc([this](s32 param) { tra_clock(param); });
}

void midi_serial_tx::reset()
{
	m_tx_busy = false;
	m_queue.clear();
	// 31250 baud, 8-N-1; the clock timer ticks twice per bit
	m_tra_rate = attotime::from_hz(31250) / 2;
	m_tra_empty = true;
	m_tra_clock->adjust(attotime::never);
}

void midi_serial_tx::send(u8 data)
{
	if (!m_tx_busy) {
		m_tx_busy = true;
		transmit_register_setup(data);
	} else
		m_queue.push_back(data);
}

void midi_serial_tx::transmit_register_setup(u8 data)
{
	if (!m_tra_rate.is_never())
		m_tra_clock->adjust(m_tra_rate, 0, m_tra_rate);

	// start bit, eight data bits (least significant first), stop bit; sent from the top down
	m_tra_empty = false;
	m_tra_sent = 0;
	m_tra_bits = 10;
	m_tra_data = 0;
	for (int i = 0; i < 8; i++)
		m_tra_data = (m_tra_data << 1) | BIT(data, i);
	m_tra_data = (m_tra_data << 1) | 1;
}

void midi_serial_tx::tra_clock(s32)
{
	// bits change on the rising edge of the clock
	m_tra_clock_state = !m_tra_clock_state;
	if (!m_tra_clock_state)
		return;

	if (!m_tra_empty) {
		const int bit = (m_tra_data >> (m_tra_bits - 1 - m_tra_sent)) & 1;
		if (++m_tra_sent == m_tra_bits)
			m_tra_empty = true;
		m_line(bit);

		if (m_tra_empty) {
			if (!m_queue.empty()) {
				const u8 next = m_queue.front();
				m_queue.pop_front();
				transmit_register_setup(next);
			} else
				m_tx_busy = false;
		}
	}
	if (m_tra_empty && !m_tra_rate.is_never())
		m_tra_clock->adjust(attotime::never);
}
