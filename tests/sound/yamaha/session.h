// license:BSD-3-Clause
// The reference tool's view of a board: powered on at time zero, with a MIDI
// file player, rendered in 10 ms steps. This is the arrangement that is
// compared with MAME. A host uses xg_synth (yamaha_xg.h) instead.
#ifndef XG_SESSION_H
#define XG_SESSION_H

#pragma once

#include "xg_core.h"
#include "midi_player.h"

std::vector<u8> xg_read_file(const std::string &path);

// "db50xg" or "db60xg"
xg_model xg_model_named(const std::string &name);

// Reads the board's three ROM files from a folder. Their content is checked later, by xg_core.
xg_rom_images xg_load_roms(const std::string &dir, xg_model model);

class xg_session {
public:
	// A MIDI file, if given, starts playing 10 s after power-on, as in MAME.
	xg_session(xg_model model, const xg_rom_images &roms, const std::vector<u8> &midi_file = {}, int fixes = 3);

	// Advance to the given time in 10 ms steps and append the new 16-bit stereo samples.
	void render_until(double seconds, std::vector<s16> &pcm);

	running_machine &machine() { return m_core.machine(); }
	xg_board_device &board() { return m_core.board(); }
	midi_player &player() { return m_player; }
	static constexpr u32 SAMPLE_RATE = 44100;

private:
	xg_core m_core;
	midi_player m_player;
	u64 m_step = 0;
};

#endif
