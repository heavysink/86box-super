// license:BSD-3-Clause
// Public interface of the Yamaha DB50XG / DB60XG / MU50 core.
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
#include <vector>

enum class xg_model { db50xg, db60xg, mu50 };

struct xg_rom_file {
	const char *name;   // as in MAME's ROM set
	std::size_t size;
	const char *sha256; // 64 lower-case hex digits
};

// How many firmware versions of a model are known: 4 for the MU50, else 1.
int xg_versions(xg_model model);
// A version's name, such as "v1.05". Version 0 is the newest. "" for a model with one version.
const char *xg_version_name(xg_model model, int version);
// The three files of one version: program ROM, wave ROM 1, wave ROM 2.
// Only the program ROM differs between a model's versions.
std::span<const xg_rom_file, 3> xg_rom_files(xg_model model, int version = 0);

class xg_synth {
public:
	static constexpr int SAMPLE_RATE = 44100;
	static constexpr std::size_t MIDI_QUEUE = 1024; // bytes: a third of a second at MIDI speed

	// roms[i] is the content of xg_rom_files(model, version)[i], as dumped.
	// Checks the three files, powers the board on and lets its firmware start
	// up (1.5 s of its time; 8 s for the MU50). Throws std::runtime_error, naming the board and
	// the file, if a ROM is not the expected one: a program ROM of another
	// version of the same model is not.
	xg_synth(xg_model model, const std::array<std::vector<std::uint8_t>, 3> &roms, int version = 0);
	~xg_synth();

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
