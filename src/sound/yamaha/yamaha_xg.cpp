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

struct rom_set {
	const char *version;
	xg_rom_file files[3];
};

// The two wave ROMs are the same on all three models, under other names.
#define WAVE_SHA1 "6d1745ab98a640c2f4da897a28bb001fd6a23fdad8b7eccd85b3f2856a06393c"
#define WAVE_SHA2 "d01b1d4b435dd4c06ff3ceff07bdb471f2bafb864e82561cf66ac9af04d75558"
#define DB_WAVES { "xq730b0.ic9", 0x200000, WAVE_SHA1 }, { "xq731b0.ic10", 0x200000, WAVE_SHA2 }
#define MU50_WAVES { "xq057c0.ic18", 0x200000, WAVE_SHA1 }, { "xq058c0.ic19", 0x200000, WAVE_SHA2 }

constexpr rom_set db50xg_sets[] = {
	{ "", { { "xr253a0.ic7", 0x80000, "a0eec6fe782f8b2e8e4278f1f6b1ea81ec67dcde6018df732cb6f0e238804c61" }, DB_WAVES } },
};

constexpr rom_set db60xg_sets[] = {
	{ "", { { "xr560b0.ic7", 0x80000, "b42a83282b26f80e85fb5141bc4d9bfbf51544a1a2361c1c62bbdb27034e9e59" }, DB_WAVES } },
};

// v1.05 to v1.02 as MAME 0.289 lists them. v1.06 (96-Apr-19, by its own text)
// is not in MAME's list; its file name is that of the one known dump.
constexpr rom_set mu50_sets[] = {
	{ "v1.06", { { "Yamaha MU50 (1.06) [27C4096].bin", 0x80000, "29fe50715aa6fb2c7ffa2c1e687cf1476b7cbd299fc734a4f719250f28684174" }, MU50_WAVES } },
	{ "v1.05", { { "xr174c0.ic7", 0x80000, "0e47e63077868960f487d2711df785acc0ae4ce4970568911b279344a0cee6b5" }, MU50_WAVES } },
	{ "v1.04", { { "yamaha_mu50.bin", 0x80000, "a22453f48b8f5b9dd0d988029e1c724a87d5ba425aeecd604de6dc7994804175" }, MU50_WAVES } },
	{ "v1.02", { { "xq332e0.bin", 0x80000, "f41e001c37487e0ea434459c5bdf70b3068298c37eb6569d547114879e24d326" }, MU50_WAVES } },
};

std::span<const rom_set> sets_of(xg_model model)
{
	switch (model) {
	case xg_model::db60xg: return db60xg_sets;
	case xg_model::mu50:   return mu50_sets;
	default:               return db50xg_sets;
	}
}

const char *name_of(xg_model model)
{
	return model == xg_model::mu50 ? "MU50" : model == xg_model::db60xg ? "DB60XG" : "DB50XG";
}

bool is_file(const std::vector<u8> &image, const xg_rom_file &file)
{
	return image.size() == file.size && sha256_hex(image) == file.sha256;
}

// The daughterboards have set up their sound chip 1.5 s after power-on:
// samples 0 to 66150 cover that time. The MU50 resets its settings when its
// battery RAM is empty and shows a welcome; a note sent 7.45 s after power-on
// is the first that sounds (7.55 s with v1.02). It gets 8 s.
constexpr u64 startup_samples(xg_model model)
{
	return model == xg_model::mu50 ? 8 * 44100 + 1 : 66151;
}

// The moment the stream has rendered samples 0 to index: index / 44100 s,
// rounded up to a whole attosecond (rounded down, it would be one sample short).
attotime rendered_through(u64 index)
{
	return attotime(index / 44100, muldivupu_64(index % 44100, ATTOSECONDS_PER_SECOND, 44100));
}

} // namespace

int xg_versions(xg_model model)
{
	return int(sets_of(model).size());
}

const char *xg_version_name(xg_model model, int version)
{
	return sets_of(model)[version].version;
}

std::span<const xg_rom_file, 3> xg_rom_files(xg_model model, int version)
{
	return sets_of(model)[version].files;
}

xg_core::xg_core(xg_model model, const xg_rom_images &roms, int fixes, int version) :
	m_config(m_machine),
	m_midi(m_machine, [this](int state) { m_mu50 ? m_mu50->midi_rx(state) : m_board->midi_rx(state); })
{
	if (version < 0 || version >= xg_versions(model))
		throw std::runtime_error(std::string(name_of(model)) + ": there is no such firmware version");
	// All program ROMs have the same size, so only the checksum tells boards and versions apart.
	const auto files = xg_rom_files(model, version);
	for (std::size_t i = 0; i < files.size(); i++)
		if (!is_file(roms[i], files[i]))
			throw std::runtime_error(std::string(name_of(model)) + ": " + files[i].name + " is not the expected ROM file");

	// The CPU reads big-endian words; the dump has each word byte-swapped.
	std::vector<u8> code = roms[0];
	for (std::size_t i = 0; i + 1 < code.size(); i += 2)
		std::swap(code[i], code[i + 1]);
	m_machine.add_region(":cpu", std::move(code));

	std::vector<u8> wave = roms[1];
	wave.insert(wave.end(), roms[2].begin(), roms[2].end());
	m_machine.add_region(":swp00", std::move(wave));

	if (model == xg_model::mu50) {
		// The LCD controller's character ROM. It is empty until the host gives a font.
		m_machine.add_region(":lcd:cgrom", std::vector<u8>(0x1000));
		m_mu50 = &MU50_BOARD(m_config, "board");
		m_cpu = &m_mu50->cpu();
		m_swp00 = &m_mu50->swp00();
	} else {
		m_board = &XG_BOARD(m_config, "board");
		m_cpu = &m_board->cpu();
		m_swp00 = &m_board->swp00();
	}
	m_swp00->set_hang_fixes(fixes);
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

xg_synth::xg_synth(xg_model model, const std::array<std::vector<std::uint8_t>, 3> &roms, int version) :
	m_impl(std::make_unique<impl>(model, roms, version))
{
	// let the firmware start up, and throw that sound away
	const u64 startup = startup_samples(model);
	m_impl->core.machine().run_until(rendered_through(startup - 1));
	m_impl->core.stream().update();
	m_impl->core.stream().consume();
	m_impl->next_sample = startup;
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
