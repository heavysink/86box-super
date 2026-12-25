// license:BSD-3-Clause
// Sends MIDI bytes into a serial line at 31,250 baud, one bit at a time,
// with the bit timing of MAME 0.289's serial code (emu/diserial.cpp).
#ifndef XG_MIDI_SERIAL_H
#define XG_MIDI_SERIAL_H

#pragma once

#include "emu.h"

#include <deque>

class midi_serial_tx {
public:
	// line(1) is the idle level; the receiver is told each bit as it starts.
	midi_serial_tx(running_machine &machine, std::function<void(int)> line);

	void reset();

	// Queue one byte. Bytes leave in order, one 10-bit frame every 320 us.
	void send(u8 data);

	// Bytes not completely sent yet.
	std::size_t pending() const { return m_queue.size() + (m_tx_busy ? 1 : 0); }

private:
	void transmit_register_setup(u8 data);
	void tra_clock(s32);

	std::function<void(int)> m_line;
	emu_timer *m_tra_clock;
	std::deque<u8> m_queue;
	bool m_tx_busy = false;
	attotime m_tra_rate = attotime::never;
	bool m_tra_clock_state = false;
	bool m_tra_empty = true;
	u16 m_tra_data = 0;
	int m_tra_bits = 0;
	int m_tra_sent = 0;
};

#endif
