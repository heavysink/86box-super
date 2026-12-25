// license:BSD-3-Clause
// Plays a Standard MIDI File into the board with the timing of MAME 0.289's
// MIDI file player (imagedev/midiin.cpp), so that a run here can be compared
// with a MAME run event for event. Part of the reference tool, not of the core.
#ifndef MIDI_PLAYER_H
#define MIDI_PLAYER_H

#pragma once

#include "midi_serial.h"

#include <list>

class midi_player {
public:
	midi_player(running_machine &machine, midi_serial_tx &tx);

	// Like MAME: playback starts 10 s after power-on.
	void load(const std::vector<u8> &file);
	attotime duration() const { return m_events.empty() ? attotime::zero : m_events.back().time; }
	std::size_t bytes_sent() const { return m_bytes_sent; }

private:
	struct event {
		u32 tick = 0;
		attotime time = attotime::zero; // while parsing: the tempo set at this tick, if any
		std::vector<u8> data;
	};

	event &event_at(u32 tick);
	u32 parse_track(const u8 *data, const u8 *end, u32 start_tick);
	void update(s32);

	running_machine &m_machine;
	midi_serial_tx &m_tx;
	emu_timer *m_timer;

	std::list<event> m_events;
	std::list<event>::iterator m_current;
	attotime m_start = attotime::zero;
	std::size_t m_bytes_sent = 0;
};

#endif
