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
	xg_rom_file files[8]; // the list ends at the first entry without a name
};

// The two wave ROMs are the same on all three models, under other names.
#define WAVE_SHA1 "6d1745ab98a640c2f4da897a28bb001fd6a23fdad8b7eccd85b3f2856a06393c"
#define WAVE_SHA2 "d01b1d4b435dd4c06ff3ceff07bdb471f2bafb864e82561cf66ac9af04d75558"
#define DB_WAVES { "xq730b0.ic9", 0x200000, WAVE_SHA1 }, { "xq731b0.ic10", 0x200000, WAVE_SHA2 }
#define MU50_WAVES { "xq057c0.ic18", 0x200000, WAVE_SHA1 }, { "xq058c0.ic19", 0x200000, WAVE_SHA2 }

constexpr rom_set mu15_sets[] = {
	{ "", { { "xv684c0.bin", 0x400000, "483132a024df6b47a8631ecf285975c5df91e8556e629f126cfefda8c16994f8" } } },
};

constexpr rom_set fb01_sets[] = {
	{ "", { { "Yamaha_FB01.bin", 0x8000, "c78c36152bac51b037681c2d0d8f3ab73b75e52028fd41915bbd3ff0bc4ae9f2" } } },
};

constexpr rom_set tg100_sets[] = {
	{ "", { { "xk731c0.ic4", 0x20000, "b92e1607d4918721093a4925c5f2eeb622f54e8fd74ed0a4ac608f21495be9d4" },
	        { "xk992a0.ic6", 0x200000, "cd122a7887f6c59f1f76eccc401fc11cd2fd77e118f9c391ff5d927622728629" } } },
};

constexpr rom_set mu5_sets[] = {
	{ "", { { "yamaha_mu5_program_xq201a0.bin", 0x20000, "1894287d97d5e4250d4e7cf7381d684728aa52668e85a57e77bfd94a834ab8a1" },
	        { "yamaha_mu5_waverom_xp50280-801.bin", 0x200000, "b1f3ae7434d73eb8e15747ed518cb1a539e112f68e1cf21981141d5269f0e9d7" } } },
};

constexpr rom_set mu10_sets[] = {
	{ "", { { "xs289a0.ic07", 0x80000, "e02a5b068e44cf4d50726986a9cddfd7e5f0955f79ed89a707536cbb1a5a513d" },
	        { "xr709a0.ic11", 0x400000, "9756a9371d3c057b6fd7e1d6716c5e31fac9515356d056ab1ce651306a53ace9" } } },
};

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

// v1.01, the one version known. The wave ROMs are not those of the others, and the
// SWP30 has a ROM inside, a sine table, which MAME keeps as a file of its own.
constexpr rom_set mu90_sets[] = {
	{ "", { { "xs519d0.ic9", 0x100000, "1449f1f2307991299ca3e2ac3e5ef954b50d86f2eb720959fe6b2cb7d3dd897a" },
	        { "xs518a0.ic22", 0x400000, "23b8594acf77a66399fcb0a40018ae9d8f6608be6fe80b452a27ff6f22ec6d8a" },
	        { "xs743a0.ic23", 0x400000, "b5c084ce0618b0c91753f91b572535c1e5f2a9ae1e441085ea743dbfc6298de6" },
	        { "sin-table.bin", 0x10000, "72e502cd78d2dd8580d318ad146715129f1e1567b9a1dac89a033f6772bf4f39" } } },
};

// The four versions of MAME 0.289's list, with the version and date each program shows.
// The first pair of wave ROMs is the MU90's under other names. Each pair gives the two
// halves of the sound chip's 32-bit words: ic34 and ic35, ic36 and ic37, ic39 and ic38.
#define MU100_REST \
	{ "xs518b0.ic34", 0x400000, "23b8594acf77a66399fcb0a40018ae9d8f6608be6fe80b452a27ff6f22ec6d8a" }, \
	{ "xs743b0.ic35", 0x400000, "b5c084ce0618b0c91753f91b572535c1e5f2a9ae1e441085ea743dbfc6298de6" }, \
	{ "xt445a0-828.ic36", 0x200000, "ec8e7ed1c574626b9f88752add3fb4cc56e79f3660b5ec4e33026ed635221cde" }, \
	{ "xt461a0-829.ic37", 0x200000, "b37afa4940816ed896980a77c0f2567557b0c7332ab9f6030e3023e3644dc8f3" }, \
	{ "xt462a0.ic39", 0x400000, "f697d0530bc5980b1233aa969c0958483f782fb3c3d1b275fd1e5c16eeedd7a2" }, \
	{ "xt463a0.ic38", 0x400000, "24a0489ee9b9a70eb525e15dde10f5a59fc322d96a6ad3f4a8e3c89930513f14" }, \
	{ "sin-table.bin", 0x10000, "72e502cd78d2dd8580d318ad146715129f1e1567b9a1dac89a033f6772bf4f39" }
constexpr rom_set mu100_sets[] = {
	{ "v1.11", { { "xu50720.ic11", 0x200000, "5d9e56c654d251339ed8bb8d8dc6737e13efda4ee1466243e252ddecb285969e" }, MU100_REST } }, // 99-Aug-03
	{ "v1.06", { { "xt714h0.ic11", 0x200000, "f7bda8804758931e9532ec912d79ddf603bcc12bbc4e3ee7b8a1d02185ee8c25" }, MU100_REST } }, // 97-Oct-14
	{ "v1.05", { { "xt71420.ic11", 0x200000, "b49b8547794c3d8df6f361cd2c279997350d9390f64c601b62787362548c43f0" }, MU100_REST } }, // 97-Sep-19
	{ "v1.03", { { "xt714e0.ic11", 0x200000, "01691431c9aaf9a88574fd4da9b2c1b5db47b94ab930872289689735337b8715" }, MU100_REST } }, // 97-Jul-25
};

constexpr rom_set mu90b_sets[] = {
	{ "", { { "xt040c0.ic9", 0x100000, "7c70a966aea4d54211a6b897238ee65f718247f2b3dceda04e40abf56a235adf" },
	        mu90_sets[0].files[1], mu90_sets[0].files[2], mu90_sets[0].files[3] } },
};

constexpr rom_set mu100b_sets[] = {
	{ "", { { "xu50710.ic11", 0x200000, "ceda7badd61cbe16fed0a5812df00e3da8d7e81803fde4b21f4d632832593b76" },
	        { "sx518b0.ic34", 0x400000, mu100_sets[0].files[1].sha256 },
	        { "sx743b0.ic35", 0x400000, mu100_sets[0].files[2].sha256 },
	        mu100_sets[0].files[3], mu100_sets[0].files[4], mu100_sets[0].files[5],
	        mu100_sets[0].files[6], mu100_sets[0].files[7] } },
};

std::span<const rom_set> sets_of(xg_model model)
{
	switch (model) {
	case xg_model::mu90b: return mu90b_sets;
	case xg_model::mu100b: return mu100b_sets;
	case xg_model::mu15:   return mu15_sets;
	case xg_model::fb01:   return fb01_sets;
	case xg_model::tg100:  return tg100_sets;
	case xg_model::mu5:    return mu5_sets;
	case xg_model::mu10:   return mu10_sets;
	case xg_model::db60xg: return db60xg_sets;
	case xg_model::mu100:
	case xg_model::mu100r: return mu100_sets; // the same unit in another case
	case xg_model::mu50:   return mu50_sets;
	case xg_model::mu90:   return mu90_sets;
	default:               return db50xg_sets;
	}
}

const char *name_of(xg_model model)
{
	switch (model) {
	case xg_model::mu90b: return "MU90B";
	case xg_model::mu100b: return "MU100B";
	case xg_model::mu15:   return "MU15";
	case xg_model::fb01:   return "FB-01";
	case xg_model::tg100:  return "TG100";
	case xg_model::mu5:    return "MU5";
	case xg_model::mu10:   return "MU10";
	case xg_model::db60xg: return "DB60XG";
	case xg_model::mu50:   return "MU50";
	case xg_model::mu90:   return "MU90";
	case xg_model::mu100:  return "MU100";
	case xg_model::mu100r: return "MU100R";
	default:               return "DB50XG";
	}
}

bool is_file(const std::vector<u8> &image, const xg_rom_file &file)
{
	return image.size() == file.size && sha256_hex(image) == file.sha256;
}

// The MU5 first accepts notes around 3.25 s and gets 4 s. The MU10 accepts them by 0.75 s.
// The daughterboards have set up their sound chip 1.5 s after power-on:
// samples 0 to 66150 cover that time. The MU50 resets its settings when its
// battery RAM is empty and shows a welcome; a note sent 7.45 s after power-on
// is the first that sounds (7.55 s with v1.02). It gets 8 s. The MU90 plays a
// note sent 3.7 s after power-on and has set its effects up 0.2 s later. It gets 4.5 s.
// The MU100 and MU100R play a note sent 4.4 s after power-on, on all four versions. They get 5.5 s.
constexpr u64 startup_samples(xg_model model)
{
	switch (model) {
	case xg_model::mu15:   return 5 * 44100 + 1;
	case xg_model::fb01:
	case xg_model::tg100:
	case xg_model::mu5:    return 4 * 44100 + 1;
	case xg_model::mu50:   return 8 * 44100 + 1;
	case xg_model::mu90b:
	case xg_model::mu90:   return 198451;
	case xg_model::mu100b:
	case xg_model::mu100:
	case xg_model::mu100r: return 242551;
	default:               return 66151;
	}
}

// Catmull-Rom between the middle samples. A peak can overshoot full scale.
constexpr s16 cubic_sample(const s16 (&h)[4], double t)
{
	const int a = h[2] - h[0];
	const int b = 2 * h[0] - 5 * h[1] + 4 * h[2] - h[3];
	const int c = 3 * (h[1] - h[2]) + h[3] - h[0];
	const double sample = h[1] + 0.5 * t * (a + t * (b + t * c));
	return s16(std::clamp(sample, -32768.0, 32767.0));
}

static_assert(cubic_sample({ -1000, 1000, 1000, -1000 }, 0.5) == 1250);
static_assert(cubic_sample({ 0, 32767, 32767, 0 }, 0.5) == 32767);
static_assert(cubic_sample({ 0, -32768, -32768, 0 }, 0.5) == -32768);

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

std::span<const xg_rom_file> xg_rom_files(xg_model model, int version)
{
	const rom_set &set = sets_of(model)[version];
	return { set.files, std::size_t(std::find_if(std::begin(set.files), std::end(set.files), [](const xg_rom_file &file) { return !file.name; }) - set.files) };
}

void xg_check_roms(xg_model model, const std::vector<std::vector<std::uint8_t>> &roms, int version)
{
	if (version < 0 || version >= xg_versions(model))
		throw xg_rom_error(std::string(name_of(model)) + ": there is no such firmware version");
	// All program ROMs of a kind have the same size, so only the checksum tells boards and versions apart.
	const auto files = xg_rom_files(model, version);
	if (roms.size() != files.size())
		throw xg_rom_error(std::string(name_of(model)) + ": " + std::to_string(files.size()) + " ROM files are needed");
	for (std::size_t i = 0; i < files.size(); i++)
		if (!is_file(roms[i], files[i]))
			throw xg_rom_error(std::string(name_of(model)) + ": " + files[i].name + " is not the expected ROM file");
}

xg_core::xg_core(xg_model model, const xg_rom_images &roms, int fixes, int version) :
	m_config(m_machine),
	m_midi(m_machine, [this, model](int state) {
		// The daughterboards receive on SCI0, all MU modules on SCI1.
		if (m_fb01)
			m_fb01->midi_bit(state);
		else if (m_tg100)
			m_tg100->cpu->sci_rx_w<1>(state);
		else if (model == xg_model::db50xg || model == xg_model::db60xg)
			m_cpu->sci_rx_w<0>(state);
		else
			m_cpu->sci_rx_w<1>(state);
	})
{
	xg_check_roms(model, roms, version);

	if (model == xg_model::fb01) {
		m_machine.add_region(":cpu", roms[0]);
		m_machine.add_region(":lcd:cgrom", std::vector<u8>(0x1000));
		m_fb01 = &FB01(m_config, "board", 6'000'000);
		m_machine.start();
		m_stream = m_fb01->stream();
		m_machine.reset();
		m_midi.reset();
		return;
	}

	// The MultiPCM modules already have big-endian program dumps.
	std::vector<u8> code = roms[0];
	const bool pcm = model == xg_model::mu5 || model == xg_model::tg100;
	if (!pcm)
		for (std::size_t i = 0; i + 1 < code.size(); i += 2)
			std::swap(code[i], code[i + 1]);
	m_machine.add_region(":cpu", std::move(code));

	if (model == xg_model::mu15) {
		m_machine.add_region(":lcd:cgrom", std::vector<u8>(0x1000));
		m_mu15 = &MU15(m_config, "board");
		m_cpu = &*m_mu15->cpu;
		m_machine.start();
		m_stream = m_mu15->cpu->stream();
		m_machine.reset();
		m_midi.reset();
		return;
	}

	if (pcm) {
		m_machine.add_region(":pcm", roms[1]);
		m_machine.add_region(":lcd:cgrom", std::vector<u8>(0x1000));
		if (model == xg_model::tg100)
			m_tg100 = &TG100(m_config, "board");
		else {
			m_mu5 = &MU5_BOARD(m_config, "board");
			m_cpu = &*m_mu5->cpu;
		}
		m_machine.start();
		m_stream = m_mu5 ? m_mu5->pcm->stream() : m_tg100->pcm->stream();
		m_machine.reset();
		if (m_tg100)
			m_tg100->cpu->set_input_line(0, ASSERT_LINE); // tied high
		m_midi.reset();
		return;
	}

	const bool mu100 = model == xg_model::mu100 || model == xg_model::mu100r || model == xg_model::mu100b;
	if (model == xg_model::mu90 || model == xg_model::mu90b || mu100) {
		// The SWP30 reads 32-bit words: each pair of wave ROMs gives the two halves of every word.
		// The MU100's second pair is 8 MB into the region and its third 16 MB, where its board maps them.
		std::vector<u8> wave(mu100 ? 0x1800000 : 0x800000);
		for (std::size_t pair = 0; pair < (roms.size() - 2) / 2; pair++) {
			const std::vector<u8> &low = roms[1 + 2 * pair], &high = roms[2 + 2 * pair];
			for (std::size_t i = 0; i < low.size(); i += 2) {
				std::copy_n(&low[i], 2, &wave[pair * 0x800000 + i * 2]);
				std::copy_n(&high[i], 2, &wave[pair * 0x800000 + i * 2 + 2]);
			}
		}
		m_machine.add_region(":swp30", std::move(wave));
		m_machine.add_region(":swp30:sintab", roms.back());
		m_machine.add_region(":lcd:cgrom", std::vector<u8>(0x1000)); // as for the MU50
		swp30_device *swp30;
		if (mu100) {
			m_mu100 = &MU100_BOARD(m_config, "board");
			m_mu100->set_type(model == xg_model::mu100r ? 0x3ff : model == xg_model::mu100b ? 0x200 : 0);
			m_cpu = &m_mu100->cpu();
			swp30 = &m_mu100->swp30();
		} else {
			m_mu90 = &MU90_BOARD(m_config, "board");
			m_cpu = &m_mu90->cpu();
			swp30 = &m_mu90->swp30();
		}
		m_machine.start();
		m_stream = swp30->stream(1); // the chip's second stream: 0 is its input
		// The chip has two stereo DACs, channels 0-1 and 2-3. The MU90's firmware puts the left
		// side on channel 0 and the right side on channel 2, as a note panned hard to either side
		// shows. MAME 0.289 plays channels 0 and 1, so its MU90 is silent on the right. The
		// MU100's firmware does use channels 0 and 1.
		m_right = mu100 ? 1 : 2;
		m_machine.reset();
		m_midi.reset();
		return;
	}

	std::vector<u8> wave = roms[1];
	if (model != xg_model::mu10)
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
		if (model == xg_model::mu10)
			m_board->set_mu10();
		m_cpu = &m_board->cpu();
		m_swp00 = &m_board->swp00();
	}
	m_swp00->set_hang_fixes(fixes);
	m_machine.start();
	m_stream = m_swp00->stream();
	m_machine.reset();
	m_midi.reset();
}

void xg_core::take(s16 *stereo)
{
	sound_stream &out = stream();
	const sample_t *left = out.output(0);
	const sample_t *right = out.output(m_right);
	for (int i = 0; i < out.pending(); i++) {
		// the same float to 16-bit conversion as MAME's WAV writer
		*stereo++ = s16(std::clamp(int(left[i] * 32768), -32768, 32767));
		*stereo++ = s16(std::clamp(int(right[i] * 32768), -32768, 32767));
	}
	out.consume();
}

xg_synth::xg_synth(xg_model model, const std::vector<std::vector<std::uint8_t>> &roms, int version) :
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
	if (m_impl->screenless)
		m_impl->activity_end = m_impl->next_sample + SAMPLE_RATE / 20;
	return true;
}

void xg_synth::render(std::int16_t *stereo, std::size_t frames)
{
	impl &s = *m_impl;
	if (s.error.empty() && frames) {
		try {
			s.core.machine().run_until(rendered_through(s.next_sample + frames - 1));
			s.core.stream().update();
			auto &out = s.core.stream();
			if (out.sample_rate() != SAMPLE_RATE) {
				// Delay two source samples for causal Catmull-Rom interpolation.
				u64 phase = ((s.next_sample - 1) % SAMPLE_RATE) * out.sample_rate() % SAMPLE_RATE;
				int source = 0;
				for (std::size_t i = 0; i < frames; ++i) {
					phase += out.sample_rate();
					while (phase >= SAMPLE_RATE) {
						phase -= SAMPLE_RATE;
						if (source >= out.pending())
							throw emu_fatalerror("missing source sample");
						for (int ch = 0; ch < 2; ++ch) {
							auto &h = s.history[ch];
							h[0] = h[1];
							h[1] = h[2];
							h[2] = h[3];
							h[3] = s16(out.output(ch)[source] * 32768);
						}
						++source;
					}
					const double t = double(phase) / SAMPLE_RATE;
					for (int ch = 0; ch < 2; ++ch)
						stereo[i * 2 + ch] = cubic_sample(s.history[ch], t);
				}
				out.consume();
			} else {
				if (std::size_t(out.pending()) != frames)
					throw emu_fatalerror("the sound stream is out of step");
				s.core.take(stereo);
			}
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

bool xg_synth::panel(std::uint64_t buttons, std::uint8_t ddram[80], std::uint8_t cgram[64], int &leds)
{
	auto &core = m_impl->core;
	mu50_lcd_device *lcd;
	if (auto *board = core.board(); m_impl->screenless || (board && board->mu10())) {
		leds = m_impl->screenless ? m_impl->next_sample < m_impl->activity_end : board->led();
		std::fill_n(ddram, 80, 0);
		std::fill_n(cgram, 64, 0);
		return true;
	}
	if (auto *board = core.fb01()) {
		board->buttons = buttons;
		leds = 0;
		lcd = &*board->lcd;
	} else if (auto *board = core.tg100()) {
		board->buttons = buttons & 0x3f;
		leds = 0;
		lcd = &*board->lcd;
	} else if (auto *board = core.mu15()) {
		board->buttons = buttons;
		leds = 0;
		lcd = &*board->lcd;
	} else if (auto *board = core.mu5()) {
		board->buttons = buttons;
		leds = 0;
		lcd = &*board->lcd;
	} else if (auto *board = core.mu50()) {
		// Each MU50 row has five switches on bits 2..6. There is no EQ key.
		const auto key = [buttons](int bit, int column) { return BIT(buttons, bit) << column; };
		board->set_buttons(0, key(7, 2) | key(6, 3) | key(5, 4) | key(4, 5) | key(3, 6));
		board->set_buttons(1, key(2, 2) | key(1, 3) | key(0, 4) | key(12, 5) | key(11, 6));
		board->set_buttons(2, key(8, 2) | key(10, 4) | key(14, 5) | key(13, 6));
		leds = board->leds();
		lcd = &board->lcd();
	} else if (auto *board = core.mu90()) {
		board->set_buttons(buttons);
		leds = board->leds();
		lcd = &board->lcd();
	} else if (auto *board = core.mu100()) {
		board->set_buttons(buttons);
		leds = board->leds();
		lcd = &board->lcd();
	} else
		return false;
	std::copy_n(lcd->display_ram(), 40, ddram);
	std::copy_n(lcd->display_ram() + 0x40, 40, ddram + 40);
	std::copy_n(lcd->character_ram(), 64, cgram);
	return lcd->display_on();
}
