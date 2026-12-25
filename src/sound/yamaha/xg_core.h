// license:BSD-3-Clause
// The machine behind xg_synth: a started and reset board with its MIDI input.
// This header uses the emulation core's own types. A host includes
// yamaha_xg.h instead.
#ifndef XG_CORE_H
#define XG_CORE_H

#pragma once

#include "yamaha_xg.h"

#include "board.h"
#include "mu50.h"
#include "midi_serial.h"

using xg_rom_images = std::array<std::vector<u8>, 3>;

class xg_core {
public:
	// Throws std::runtime_error if a ROM image is not the expected file.
	// fixes: the hanging-note fixes for this board's sound chip (bit 0 decay, bit 1
	// attack status, see swp00.h); 0 gives MAME's behaviour.
	xg_core(xg_model model, const xg_rom_images &roms, int fixes = 3, int version = 0);

	running_machine &machine() { return m_machine; }
	h8h_device &cpu() { return *m_cpu; }
	swp00_device &swp00() { return *m_swp00; }
	mu50_board_device *mu50() { return m_mu50; } // null for the daughterboards
	midi_serial_tx &midi() { return m_midi; }
	sound_stream &stream() { return *m_swp00->stream(); }

	// Write the stream's pending() frames as 16-bit stereo and mark them taken.
	void take(s16 *stereo);

private:
	running_machine m_machine;
	machine_config m_config;
	xg_board_device *m_board = nullptr;
	mu50_board_device *m_mu50 = nullptr;
	h8h_device *m_cpu = nullptr;
	swp00_device *m_swp00 = nullptr;
	midi_serial_tx m_midi;
};

struct xg_synth::impl {
	impl(xg_model model, const xg_rom_images &roms, int version) : core(model, roms, 3, version) {}
	xg_core core;
	u64 next_sample = 0; // the first sample the host has not had yet
	std::string error;
};

#endif
