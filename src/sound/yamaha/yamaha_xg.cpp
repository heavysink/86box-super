// license:BSD-3-Clause
#include "xg_core.h"

extern "C" {
#include "sha.h" // RFC 6234, shared with the Roland ROM check
}

namespace {

// The SHA-256 of a ROM image as 64 lower-case hex digits; empty if it could not be made.
std::string sha256_hex(const std::vector<u8> &data)
{
	SHA256Context context;
	u8 digest[SHA256HashSize];
	if (SHA256Reset(&context) || SHA256Input(&context, data.data(), unsigned(data.size())) || SHA256Result(&context, digest))
		return {};
	std::string hex;
	for (u8 byte : digest) {
		hex += "0123456789abcdef"[byte >> 4];
		hex += "0123456789abcdef"[byte & 15];
	}
	return hex;
}

constexpr xg_rom_file db50xg_files[3] = {
	{ "xr253a0.ic7", 0x80000, "a0eec6fe782f8b2e8e4278f1f6b1ea81ec67dcde6018df732cb6f0e238804c61" },
	{ "xq730b0.ic9", 0x200000, "6d1745ab98a640c2f4da897a28bb001fd6a23fdad8b7eccd85b3f2856a06393c" },
	{ "xq731b0.ic10", 0x200000, "d01b1d4b435dd4c06ff3ceff07bdb471f2bafb864e82561cf66ac9af04d75558" },
};

constexpr xg_rom_file db60xg_files[3] = {
	{ "xr560b0.ic7", 0x80000, "b42a83282b26f80e85fb5141bc4d9bfbf51544a1a2361c1c62bbdb27034e9e59" },
	{ "xq730b0.ic9", 0x200000, "6d1745ab98a640c2f4da897a28bb001fd6a23fdad8b7eccd85b3f2856a06393c" },
	{ "xq731b0.ic10", 0x200000, "d01b1d4b435dd4c06ff3ceff07bdb471f2bafb864e82561cf66ac9af04d75558" },
};

// Both boards have set up their sound chip 1.5 s after power-on.
// Samples 0 to 66150 cover that time.
constexpr u64 STARTUP_SAMPLES = 66151;

// The moment the stream has rendered samples 0 to index: index / 44100 s,
// rounded up to a whole attosecond (rounded down, it would be one sample short).
attotime rendered_through(u64 index)
{
	return attotime(index / 44100, muldivupu_64(index % 44100, ATTOSECONDS_PER_SECOND, 44100));
}

} // namespace

std::span<const xg_rom_file, 3> xg_rom_files(xg_model model)
{
	return model == xg_model::db60xg ? db60xg_files : db50xg_files;
}

xg_core::xg_core(xg_model model, const xg_rom_images &roms, int fixes) :
	m_config(m_machine),
	m_board(nullptr),
	m_midi(m_machine, [this](int state) { m_board->midi_rx(state); })
{
	// Both boards' files have the same sizes, so only the checksum tells them apart.
	const auto files = xg_rom_files(model);
	for (std::size_t i = 0; i < files.size(); i++)
		if (roms[i].size() != files[i].size || sha256_hex(roms[i]) != files[i].sha256)
			throw std::runtime_error(std::string(model == xg_model::db60xg ? "DB60XG: " : "DB50XG: ") + files[i].name + " is not the expected ROM file");

	// The CPU reads big-endian words; the dump has each word byte-swapped.
	std::vector<u8> code = roms[0];
	for (std::size_t i = 0; i + 1 < code.size(); i += 2)
		std::swap(code[i], code[i + 1]);
	m_machine.add_region(":cpu", std::move(code));

	std::vector<u8> wave = roms[1];
	wave.insert(wave.end(), roms[2].begin(), roms[2].end());
	m_machine.add_region(":swp00", std::move(wave));

	m_board = &XG_BOARD(m_config, "board");
	m_board->swp00().set_hang_fixes(fixes);
	m_machine.start();
	m_machine.reset();
	m_midi.reset();
}

void xg_core::take(s16 *stereo)
{
	sound_stream &out = stream();
	const sample_t *left = out.output(0);
	const sample_t *right = out.output(1);
	for (int i = 0; i < out.pending(); i++) {
		// the same float to 16-bit conversion as MAME's WAV writer
		*stereo++ = s16(std::clamp(int(left[i] * 32768), -32768, 32767));
		*stereo++ = s16(std::clamp(int(right[i] * 32768), -32768, 32767));
	}
	out.consume();
}

xg_synth::xg_synth(xg_model model, const std::array<std::vector<std::uint8_t>, 3> &roms) :
	m_impl(std::make_unique<impl>(model, roms))
{
	// let the firmware start up, and throw that sound away
	m_impl->core.machine().run_until(rendered_through(STARTUP_SAMPLES - 1));
	m_impl->core.stream().update();
	m_impl->core.stream().consume();
	m_impl->next_sample = STARTUP_SAMPLES;
}

xg_synth::~xg_synth() = default;

std::size_t xg_synth::midi_space() const
{
	return m_impl->error.empty() ? MIDI_QUEUE - m_impl->core.midi().pending() : 0;
}

bool xg_synth::midi_in(std::uint8_t byte)
{
	if (!midi_space())
		return false;
	m_impl->core.midi().send(byte);
	return true;
}

void xg_synth::render(std::int16_t *stereo, std::size_t frames)
{
	impl &s = *m_impl;
	if (s.error.empty() && frames) {
		try {
			s.core.machine().run_until(rendered_through(s.next_sample + frames - 1));
			s.core.stream().update();
			if (std::size_t(s.core.stream().pending()) != frames)
				throw emu_fatalerror("the sound stream is out of step");
			s.core.take(stereo);
			s.next_sample += frames;
			return;
		} catch (const std::exception &failure) {
			// The machine stopped half-way through something. Never run it again.
			s.error = *failure.what() ? failure.what() : "the emulation failed";
		}
	}
	std::fill_n(stereo, frames * 2, std::int16_t(0));
}

const char *xg_synth::error() const
{
	return m_impl->error.c_str();
}
