// license:BSD-3-Clause
// The machine behind xg_synth: a started and reset board with its MIDI input.
// This header uses the emulation core's own types. A host includes
// yamaha_xg.h instead.
#ifndef XG_CORE_H
#define XG_CORE_H

#pragma once

#include "yamaha_xg.h"

#include "board.h"
#include "mu5.h"
#include "mu15.h"
#include "tg100.h"
#include "fb01.h"
#include "mu90.h"
#include "mu100.h"
#include "midi_serial.h"

using xg_rom_images = std::vector<std::vector<u8>>;

class xg_core {
public:
	// Throws xg_rom_error if a ROM image is not the expected file.
	// SWP00 only. Bits 0 and 1 fix hanging notes, bit 2 fixes effects,
	// compressed samples and vibrato.
	// Use 0 for MAME comparisons and 3 for the original reviewed recordings.
	xg_core(xg_model model, const xg_rom_images &roms, int fixes = 3, int version = 0);

	running_machine &machine() { return m_machine; }
	h8h_device &cpu() { return *m_cpu; }
	swp00_device &swp00() { return *m_swp00; } // the daughterboards, MU10 and MU50 only
	mu5_board_device *mu5() { return m_mu5; }
	mu15_device *mu15() { return m_mu15; }
	tg100_device *tg100() { return m_tg100; }
	fb01_device *fb01() { return m_fb01; }
	xg_board_device *board() { return m_board; }
	mu50_board_device *mu50() { return m_mu50; } // null for the other models
	mu90_board_device *mu90() { return m_mu90; } // null for the other models
	mu100_board_device *mu100() { return m_mu100; } // the MU100 or MU100R; null for the other models
	midi_serial_tx &midi() { return m_midi; }
	sound_stream &stream() { return *m_stream; }

	// Write the stream's pending() frames as 16-bit stereo and mark them taken.
	void take(s16 *stereo);

private:
	running_machine m_machine;
	machine_config m_config;
	xg_board_device *m_board = nullptr;
	mu5_board_device *m_mu5 = nullptr;
	mu15_device *m_mu15 = nullptr;
	tg100_device *m_tg100 = nullptr;
	fb01_device *m_fb01 = nullptr;
	mu50_board_device *m_mu50 = nullptr;
	mu90_board_device *m_mu90 = nullptr;
	mu100_board_device *m_mu100 = nullptr;
	h8h_device *m_cpu = nullptr;
	swp00_device *m_swp00 = nullptr;
	sound_stream *m_stream = nullptr;
	int m_right = 1; // the stream's channel for the right side; the left is channel 0
	midi_serial_tx m_midi;
};

struct xg_synth::impl {
	impl(xg_model model, const xg_rom_images &roms, int version) : core(model, roms, 7, version),
		screenless(model == xg_model::mu90b || model == xg_model::mu100b) {}
	xg_core core;
	bool screenless = false;
	u64 activity_end = 0;
	s16 history[2][4] {}; // source samples spanning host blocks
	u64 next_sample = 0; // the first sample the host has not had yet
	std::string error;
};

#endif
