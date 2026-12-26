// license:BSD-3-Clause
// Public interface of the Yamaha DB50XG / DB60XG / MU5 / MU10 / MU50 / MU90 / MU100 / MU100R core.
//
// It uses standard types only, so a host can include it next to its own
// headers. (The core's own headers define names such as device_t, which
// 86Box also defines.) Not thread-safe: use one object from one thread.
#ifndef YAMAHA_XG_H
#define YAMAHA_XG_H

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

enum class xg_model { db50xg, db60xg, mu50, mu90, mu100, mu100r, mu5, mu10 };

struct xg_rom_file {
	const char *name;   // as in MAME's ROM set
	std::size_t size;
	const char *sha256; // 64 lower-case hex digits
};

// How many firmware versions of a model are known: 4 for the MU50, MU100 and MU100R, else 1.
int xg_versions(xg_model model);
// A version's name, such as "v1.05". Version 0 is the newest. "" for a model with one version.
const char *xg_version_name(xg_model model, int version);
// The files of one version: the program ROM, then the wave ROMs (one for MU5/MU10, two for DB50XG/DB60XG/MU50/MU90, six for the
// MU100 and MU100R) and, for the MU90, MU100 and MU100R, the sound chip's sine
// table last (MAME's sin-table.bin). Only the program ROM differs between a
// model's versions. The MU100R takes the MU100's files.
std::span<const xg_rom_file> xg_rom_files(xg_model model, int version = 0);

struct xg_rom_error : std::runtime_error {
	using std::runtime_error::runtime_error;
};

// Throws xg_rom_error, naming the board and the file, unless roms[i] is the content of
// xg_rom_files(model, version)[i], as dumped. A program ROM of another version of the same
// model is not. For a host that makes the xg_synth later, on another thread.
void xg_check_roms(xg_model model, const std::vector<std::vector<std::uint8_t>> &roms, int version = 0);

class xg_synth {
public:
	static constexpr int SAMPLE_RATE = 44100;
	static constexpr std::size_t MIDI_QUEUE = 1024; // bytes: a third of a second at MIDI speed

	// Checks the files as xg_check_roms() does, powers the board on and lets its
	// firmware start up: 1.5 s of its time, 4 s for the MU5, 8 s for the MU50, 4.5 s for the MU90,
	// 5.5 s for the MU100 and MU100R. Those three are much slower than the others: each takes
	// about a third of one processor core of a 2021 desktop PC, and about 1 s to start.
	xg_synth(xg_model model, const std::vector<std::vector<std::uint8_t>> &roms, int version = 0);
	~xg_synth();

	// Called by the render owner. MU5 uses six rows of six bits. Other panels use the MU90/MU100 matrix.
	bool panel(std::uint64_t buttons, std::uint8_t ddram[80], std::uint8_t cgram[64], int &leds);

	// Send one MIDI byte to the board, starting now. Bytes travel at MIDI speed,
	// one every 320 us, in the order given, so the board has a byte 0.35 ms
	// after this call at the earliest. Returns false and drops the byte if
	// MIDI_QUEUE bytes are already waiting.
	// The caller keeps messages whole: do not put one message inside another.
	bool midi_in(std::uint8_t byte);

	// How many bytes midi_in() will take right now.
	std::size_t midi_space() const;

	// Advance by exactly `frames` samples and write them: left, right, left, ...
	// 441 frames are 10 ms.
	void render(std::int16_t *stereo, std::size_t frames);

	// Empty while the synth works. If the emulation fails, this says why; from
	// then on render() gives silence and midi_in() returns false. To restart,
	// destroy the object and create a new one.
	const char *error() const;

private:
	friend struct xg_synth_test_access; // the tests reach the machine through this
	struct impl;
	std::unique_ptr<impl> m_impl;
};

#endif
