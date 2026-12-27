// license:BSD-3-Clause
// Whole-board tests with the real ROMs. Set YAMAHA_ROM_DIR to a folder that
// holds db50xg/ and db60xg/ with the files of MAME's ROM sets; without it
// these tests are skipped. mu50/, mu90/ and mu100/ are used if they are there.
#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>

#include "session.h"

struct xg_synth_test_access {
	static xg_core &core(xg_synth &synth) { return synth.m_impl->core; }
};

namespace {

constexpr int RATE = 44100;

const char *folder_of(xg_model model)
{
	switch (model) {
	case xg_model::db60xg: return "db60xg";
	case xg_model::fb01: return "fb01";
	case xg_model::tg100: return "tg100";
	case xg_model::mu90b: return "mu90b";
	case xg_model::mu100b: return "mu100b";
	case xg_model::mu15:   return "mu15";
	case xg_model::mu5:    return "mu5";
	case xg_model::mu10:   return "mu10";
	case xg_model::mu50:   return "mu50";
	case xg_model::mu90:   return "mu90";
	case xg_model::mu100:
	case xg_model::mu100r: return "mu100"; // the MU100R takes the MU100's files
	default:               return "db50xg";
	}
}

xg_rom_images roms_of(xg_model model, int version = 0)
{
	return xg_load_roms(std::string(getenv("YAMAHA_ROM_DIR")) + "/" + folder_of(model), model, version);
}

// Whether the files of one firmware version are there. A ROM library need not have
// the MU50 or MU90, nor all of the MU50's versions: MAME's set has three of the four.
bool has_roms(xg_model model, int version = 0)
{
	if (!getenv("YAMAHA_ROM_DIR"))
		return false;
	for (const xg_rom_file &file : xg_rom_files(model, version))
		if (!std::filesystem::exists(std::string(getenv("YAMAHA_ROM_DIR")) + "/" + folder_of(model) + "/" + file.name))
			return false;
	return true;
}

// The firmware versions of a model that are there, newest first.
std::vector<int> installed(xg_model model)
{
	std::vector<int> versions;
	for (int version = 0; version < xg_versions(model); version++)
		if (has_roms(model, version))
			versions.push_back(version);
	return versions;
}

constexpr std::initializer_list<xg_model> serial_models = { xg_model::db50xg, xg_model::db60xg, xg_model::mu5, xg_model::mu10 };
constexpr std::initializer_list<xg_model> swp00_models = { xg_model::db50xg, xg_model::db60xg, xg_model::mu10, xg_model::mu50 };
constexpr std::initializer_list<xg_model> xg_models = { xg_model::db50xg, xg_model::db60xg, xg_model::mu10, xg_model::mu50, xg_model::mu90, xg_model::mu100, xg_model::mu100r };

// Those of these models that are there. A test that finds none says that it was skipped: it must
// not pass without having run on any.
std::vector<xg_model> there(std::initializer_list<xg_model> models)
{
	std::vector<xg_model> found;
	for (xg_model model : models)
		if (!installed(model).empty())
			found.push_back(model);
	return found;
}

class WithRoms : public testing::Test {
protected:
	void SetUp() override
	{
		if (!getenv("YAMAHA_ROM_DIR"))
			GTEST_SKIP() << "Set YAMAHA_ROM_DIR to the parent of db50xg/ and db60xg/";
	}
};

// ======================================================================
//  the reference arrangement: a MIDI file, compared with MAME
// ======================================================================

std::vector<s16> play(xg_model model, const char *midi, double seconds, int fixes, int version = 0)
{
	xg_session session(model, roms_of(model, version), xg_read_file(std::string(TEST_DATA_DIR) + "/" + midi + ".mid"), fixes, version);
	std::vector<s16> pcm;
	session.render_until(seconds, pcm);
	return pcm;
}

u64 fingerprint(const std::vector<s16> &pcm) // FNV-1a
{
	u64 hash = 0xcbf29ce484222325;
	for (s16 sample : pcm)
		for (int shift = 0; shift < 16; shift += 8) {
			hash ^= u8(sample >> shift);
			hash *= 0x100000001b3;
		}
	return hash;
}

int peak(const std::vector<s16> &pcm, double from, double to)
{
	int result = 0;
	for (std::size_t i = std::size_t(from * RATE) * 2; i < std::size_t(to * RATE) * 2 && i < pcm.size(); i++)
		result = std::max(result, std::abs(int(pcm[i])));
	return result;
}

struct run {
	xg_model model;
	const char *midi;
	double seconds;
	u64 mame;  // fingerprint of MAME 0.289's 44.1 kHz recording of this run; 0: there is none to compare with
	u64 fixed; // fingerprint of this program's output with both fixes, as reviewed on 2026-12-24
	// note patterns only: 16 single notes, the first at 19 s
	double step = 0, hold = 0;
	int version = 0; // of the firmware; 0 is the newest
};

const run runs[] = {
	// MU10 song compared with MAME 0.289. The fixed output is a regression baseline.
	{ xg_model::mu10, "song", 33, 0x3c4a7b5bc3eb219a, 0x671b98124430ddc1 },
	{ xg_model::db50xg, "song", 33, 0x1ac475bd2d3dea04, 0x6403efbf7fd3b901 },
	{ xg_model::db60xg, "song", 33, 0x8b4cd53e4f7d5ee0, 0xe74c8eaffcbb68e2 },
	{ xg_model::db50xg, "strings-long", 40, 0xc1d2f91cad814ec3, 0x25b8b8c21ed6f286, 1.0, 0.9 },
	{ xg_model::db50xg, "strings-short", 28, 0x0867848a5d96afe8, 0x2f77f841e6767980, 0.25, 0.24 },
	{ xg_model::db50xg, "flute-long", 40, 0x21af7cd1875e10c4, 0x8a9964ca7d8f0f95, 1.0, 0.9 },
	{ xg_model::db50xg, "flute-short", 28, 0x21489f3ded3bcb36, 0xa5c2e46acb3e4f68, 0.25, 0.24 },
	{ xg_model::db60xg, "strings-long", 40, 0x981057de484c2bf4, 0x9b2bc1517acf3113, 1.0, 0.9 },
	{ xg_model::db60xg, "strings-short", 28, 0x7b20414cd8ab7cef, 0x9771fce658e56420, 0.25, 0.24 },
	{ xg_model::db60xg, "flute-long", 40, 0x97b130bf4346d5f8, 0xb768a207d3008983, 1.0, 0.9 },
	{ xg_model::db60xg, "flute-short", 28, 0xd998ef5059d1fa22, 0x93cc4a806c552f06, 0.25, 0.24 },
	// The MU50, from empty battery RAM. v1.06 is not in MAME 0.289's list: its recordings are of "mu50 -bios bios0"
	// with the v1.06 program under that version's file name. Then the song on bios0, bios1 and bios2.
	{ xg_model::mu50, "song", 33, 0xdfce70b2ef7bcca9, 0x4b782ef86d065cea },
	{ xg_model::mu50, "strings-long", 40, 0x496fa4b2cf06b5d7, 0xfd160657f2bf7cc2, 1.0, 0.9 },
	{ xg_model::mu50, "strings-short", 28, 0xba3623c4187ecae0, 0x4891aff6e834936f, 0.25, 0.24 },
	{ xg_model::mu50, "flute-long", 40, 0x2055a312ce360a8a, 0x0b15ddf65c8bfc1d, 1.0, 0.9 },
	{ xg_model::mu50, "flute-short", 28, 0xe359bb93b75ed0d6, 0x97718fc83815ca27, 0.25, 0.24 },
	{ xg_model::mu50, "song", 33, 0x73c32798ed6d3a2a, 0xe0ba358a0f374a9a, 0, 0, 1 },
	{ xg_model::mu50, "song", 33, 0x8e04e74c3ae35566, 0x70cefb92c4d2be37, 0, 0, 2 },
	{ xg_model::mu50, "song", 33, 0x720b10826f23c478, 0xaff330868ddb845c, 0, 0, 3 },
	// The MU90. No release of MAME plays the same: its SWP30 is newer than MAME 0.289's and has a fix of ours, and
	// its right side comes from another output of the chip than in MAME, where it is silent (see README.86Box).
	// With 0.289's file and wiring in their place, all five test files matched "mame mu90 -nodrc" sample for sample.
	// The fingerprints are of the output on 2026-12-26: every note there on both sides, silent before the music and
	// at the end. Nobody has listened to it.
	{ xg_model::mu90, "song", 33, 0, 0xafe39673d3c5740f },
	{ xg_model::mu90, "strings-long", 40, 0, 0x28ff046140f81307, 1.0, 0.9 },
	{ xg_model::mu90, "flute-short", 28, 0, 0x2f4c0936e3086482, 0.25, 0.24 },
	// The MU100 on its four firmware versions, and the MU100R. As for the MU90 no release of MAME plays the same.
	// With 0.289's SWP30 in place, v1.11 matched "mame mu100 -nodrc" sample for sample on all five test files and
	// v1.03 on the song. v1.06, v1.05 and the MU100R differed from MAME by at most 4 of 32768 for 3 s of the song, and
	// matched once one more timer was made to fire at the right moment: MAME's time slices, not the unit (see README.86Box).
	// The fingerprints are of the output on 2026-12-26, as for the MU90. v1.06 and v1.05 play this song the same.
	{ xg_model::mu100, "song", 33, 0, 0x8c01ab744e67458d },
	{ xg_model::mu100, "strings-long", 40, 0, 0xca36eab7b6fa4cea, 1.0, 0.9 },
	{ xg_model::mu100, "song", 33, 0, 0x63d83413ff99c6a6, 0, 0, 1 },
	{ xg_model::mu100, "song", 33, 0, 0x63d83413ff99c6a6, 0, 0, 2 },
	{ xg_model::mu100, "song", 33, 0, 0xe8fddd0549f101ac, 0, 0, 3 },
	{ xg_model::mu100r, "song", 33, 0, 0x6e8a20dd3ced8998 },
};

class Board : public testing::TestWithParam<run> {
protected:
	void SetUp() override
	{
		if (!has_roms(GetParam().model, GetParam().version))
			GTEST_SKIP() << "Set YAMAHA_ROM_DIR to the parent of db50xg/, db60xg/, mu50/, mu90/ and mu100/; this firmware version is not there";
	}
};

TEST_P(Board, WithoutFixesMatchesMameSampleForSample)
{
	const run &r = GetParam();
	if (!r.mame)
		GTEST_SKIP() << "no release of MAME has this model's sound chip as it is here";
	const std::vector<s16> pcm = play(r.model, r.midi, r.seconds, 0, r.version);
	EXPECT_EQ(pcm.size(), std::size_t(r.seconds * RATE + 1) * 2);
	EXPECT_EQ(fingerprint(pcm), r.mame) << "0x" << std::hex << fingerprint(pcm);
}

// The reviewed SWP00 recordings predate the effects fix (bit 2).
// Any change with the original fixes shows up here, for example a
// dropped note or swapped channels. If a change is intended, listen to the
// result and then replace the fingerprint.
TEST_P(Board, WithFixesSoundsAsReviewed)
{
	const run &r = GetParam();
	const std::vector<s16> pcm = play(r.model, r.midi, r.seconds, 3, r.version);
	EXPECT_EQ(fingerprint(pcm), r.fixed) << "0x" << std::hex << fingerprint(pcm);
}

TEST_P(Board, WithFixesEveryNoteSoundsAndEnds)
{
	const run &r = GetParam();
	// Keep production effects enabled on both sides to isolate the two envelope fixes.
	const std::vector<s16> plain = play(r.model, r.midi, r.seconds, 4, r.version);
	const std::vector<s16> fixed = play(r.model, r.midi, r.seconds, 7, r.version);

	if (r.step == 0) {
		// the song: its last MIDI event is at 30 s; one second later all must be quiet
		EXPECT_GT(peak(fixed, 19, 27), 3000) << "the busy section should be loud";
		EXPECT_EQ(peak(fixed, 31, 33), 0);
		return;
	}

	// up to the first note-off the fixes change nothing, sample for sample
	const std::size_t first_note = std::size_t((19 + r.hold) * RATE) * 2;
	EXPECT_TRUE(std::equal(fixed.begin(), fixed.begin() + first_note, plain.begin()));

	// each of the 16 notes is there
	int loudest = 0;
	for (int note = 0; note < 16; note++)
		loudest = std::max(loudest, peak(fixed, 19 + note * r.step + 0.02, 19 + note * r.step + 0.12));
	EXPECT_GT(loudest, 500);
	for (int note = 0; note < 16; note++)
		EXPECT_GT(peak(fixed, 19 + note * r.step + 0.02, 19 + note * r.step + 0.12), loudest * 2 / 5) << "note " << note;

	if (r.model < xg_model::mu90) { // the fixes are the SWP00's: the SWP30 models' notes end without them
		EXPECT_GT(peak(plain, r.seconds - 2, r.seconds), 10) << "without the fixes a note should still be sounding";
	}
	EXPECT_EQ(peak(fixed, r.seconds - 2, r.seconds), 0) << "with the fixes the board must be silent";
}

INSTANTIATE_TEST_SUITE_P(Runs, Board, testing::ValuesIn(runs), [](const testing::TestParamInfo<run> &info) {
	const run &r = info.param;
	std::string name = r.model == xg_model::mu100r ? "mu100r" : folder_of(r.model);
	if (*xg_version_name(r.model, r.version))
		name += std::string("_") + xg_version_name(r.model, r.version);
	name += std::string("_") + r.midi;
	for (char &c : name)
		if (c == '-' || c == '.')
			c = '_';
	return name;
});

using TwoBoards = WithRoms;

// Each board has its own setting of the hanging-note fixes. It used to be one
// variable for the whole process, so building a second board changed the first.
TEST_F(TwoBoards, KeepTheirOwnFixes)
{
	const run &r = runs[2]; // DB50XG, strings-long
	const std::vector<u8> midi = xg_read_file(std::string(TEST_DATA_DIR) + "/" + r.midi + ".mid");
	xg_session fixed(r.model, roms_of(r.model), midi, 3);
	xg_session plain(r.model, roms_of(r.model), midi, 0); // built second, with the fixes off

	std::vector<s16> fixed_pcm, plain_pcm;
	for (int second = 1; second <= int(r.seconds); second++) { // side by side, a second at a time
		fixed.render_until(second, fixed_pcm);
		plain.render_until(second, plain_pcm);
	}
	EXPECT_EQ(peak(fixed_pcm, r.seconds - 2, r.seconds), 0) << "the board with the fixes must end silent";
	EXPECT_EQ(fingerprint(fixed_pcm), r.fixed);
	EXPECT_EQ(fingerprint(plain_pcm), r.mame);
}

// ======================================================================
//  the host interface: live MIDI bytes in, fixed-size blocks out
// ======================================================================

using Synth = WithRoms;

std::vector<s16> render(xg_synth &synth, std::size_t frames)
{
	std::vector<s16> pcm(frames * 2, 0x5555);
	synth.render(pcm.data(), frames);
	return pcm;
}

void send(xg_synth &synth, std::initializer_list<u8> bytes)
{
	for (u8 byte : bytes)
		ASSERT_TRUE(synth.midi_in(byte));
}

int peak(const std::vector<s16> &pcm)
{
	return peak(pcm, 0, 1e9);
}

TEST_F(Synth, ResamplingIsIndependentOfBlockSize)
{
	const auto models = there({ xg_model::mu5, xg_model::tg100, xg_model::fb01 });
	if (models.empty())
		GTEST_SKIP();
	for (auto model : models) {
		SCOPED_TRACE(folder_of(model));
		const auto roms = roms_of(model);
		xg_synth whole(model, roms), split(model, roms);
		send(whole, { 0x90, 60, 100 });
		send(split, { 0x90, 60, 100 });
		const auto expected = render(whole, RATE);
		ASSERT_GT(peak(expected), 200);
		std::vector<s16> actual(2 * RATE);
		for (int i = 0; i < RATE; i += 113)
			split.render(actual.data() + i * 2, std::min(113, RATE - i));
		EXPECT_STREQ(split.error(), "");
		EXPECT_EQ(expected, actual);
	}
}

TEST_F(Synth, Mu15SampleAddressKeepsUnwrittenBytes)
{
	if (!has_roms(xg_model::mu15))
		GTEST_SKIP();
	xg_synth synth(xg_model::mu15, roms_of(xg_model::mu15));
	auto &bus = xg_synth_test_access::core(synth).cpu().space(AS_PROGRAM);
	constexpr offs_t high = 0xffe63e, low = 0xffe67e; // voice 31
	bus.write_word(high, 0x8012);
	bus.write_word(low, 0x3456);
	bus.write_byte(high + 1, 0x07);
	bus.write_byte(low, 0xab);
	EXPECT_EQ(bus.read_word(high), 0x8007);
	EXPECT_EQ(bus.read_word(low), 0xab56);
}

// A drum is a one-shot sample: all of it lies before the loop point.
TEST_F(Synth, TheMu15PlaysItsDrums)
{
	if (!has_roms(xg_model::mu15))
		GTEST_SKIP();
	xg_synth synth(xg_model::mu15, roms_of(xg_model::mu15));
	for (u8 key : { 36, 38, 42 }) { // kick, snare, closed hi-hat
		SCOPED_TRACE(int(key));
		send(synth, { 0x99, key, 100 });
		EXPECT_GT(peak(render(synth, RATE / 2)), 1000);
	}
}

// Brightness 0 and a full modulation wheel on a bright, steady sound.
TEST_F(Synth, TheMu15HasItsFilterAndVibrato)
{
	if (!has_roms(xg_model::mu15))
		GTEST_SKIP();
	const auto play = [&](u8 controller, u8 value) {
		xg_synth synth(xg_model::mu15, roms_of(xg_model::mu15));
		send(synth, { 0xc0, 81, 0xb0, controller, value, 0x90, 60, 100 });
		render(synth, RATE / 2); // the attack
		return render(synth, RATE / 2);
	};
	const auto plain = play(7, 100);
	EXPECT_LT(peak(play(74, 0)), peak(plain) / 2);
	EXPECT_NE(play(1, 127), plain);
}

// After active sensing (FE) stops, the firmware ends the note at its own count of 500 ms.
TEST_F(Synth, TheMu15ClockMatchesItsFirmware)
{
	if (!has_roms(xg_model::mu15))
		GTEST_SKIP();
	xg_synth synth(xg_model::mu15, roms_of(xg_model::mu15));
	send(synth, { 0xb0, 91, 0, 0xc0, 81, 0x90, 60, 100, 0xfe });
	render(synth, RATE * 3 / 10);
	EXPECT_GT(peak(render(synth, RATE / 10)), 200);
	render(synth, RATE * 3 / 10);
	EXPECT_LT(peak(render(synth, RATE / 10)), 20);
}

// With PLAY/EDIT held each key opens its printed function. OCT moves the keyboard by an octave.
TEST_F(Synth, Mu15FunctionAndOctaveKeysReachTheFirmware)
{
	if (!has_roms(xg_model::mu15))
		GTEST_SKIP();
	xg_synth synth(xg_model::mu15, roms_of(xg_model::mu15));
	std::uint8_t ddram[80], cgram[64];
	int leds;
	const auto hold = [&](std::uint64_t keys) {
		synth.panel(keys, ddram, cgram, leds);
		render(synth, RATE / 5);
		synth.panel(keys, ddram, cgram, leds);
		return std::string(ddram, ddram + 8);
	};
	constexpr std::uint64_t edit = 1 << 5;
	const std::pair<int, const char *> functions[] = {
		{ 6, "NoteShft" }, { 7, "Solo    " }, { 8, "Mute    " }, { 13, "Volume  " }, { 14, "Pan     " }, { 21, "DryLevel" },
		{ 24, "ChoSend " }, { 26, "VarSend " }, { 28, "RevSend " }, { 29, "VibRate " }, { 30, "AtckTime" }, { 31, "VibDelay" },
		{ 32, "VibDepth" }, { 33, "RelsTime" }, { 34, "Cutoff  " }, { 35, "Reso    " } };
	hold(0);
	for (const auto &[key, name] : functions) {
		hold(edit);
		EXPECT_EQ(hold(edit | std::uint64_t(1) << key), name);
		hold(edit);
		hold(0);
	}
	send(synth, { 0xc0, 0x4f }); // ocarina: nearly a sine, so each period crosses zero once
	const auto crossings = [&] {
		synth.panel(std::uint64_t(1) << 34, ddram, cgram, leds);
		render(synth, RATE / 10);
		const auto pcm = render(synth, RATE / 5);
		hold(0);
		hold(0);
		int count = 0;
		for (std::size_t i = 2; i < pcm.size(); i += 2)
			count += pcm[i - 2] < 0 && pcm[i] >= 0;
		return count;
	};
	const int middle = crossings();
	ASSERT_GT(middle, 0);
	hold(1 << 18); // OCT -
	hold(0);
	EXPECT_NEAR(crossings(), middle / 2, 2);
	for (int i = 0; i < 2; ++i) {
		hold(1 << 19); // OCT +
		hold(0);
	}
	EXPECT_NEAR(crossings(), middle * 2, 2);
}

// Its panel task is started by an A/D interrupt. One press must not run it twice, whatever the moment.
TEST_F(Synth, OneTg100PressIsOneStep)
{
	if (!has_roms(xg_model::tg100))
		GTEST_SKIP();
	xg_synth synth(xg_model::tg100, roms_of(xg_model::tg100));
	std::uint8_t ddram[80], cgram[64];
	int leds, cursor;
	const auto press = [&](std::uint64_t key, int after) {
		for (std::uint64_t keys : { key, std::uint64_t(0) }) {
			synth.panel(keys, ddram, cgram, leds);
			render(synth, RATE / 10 + (keys ? 0 : after));
		}
		synth.panel(0, ddram, cgram, leds, &cursor);
		return std::string(ddram, ddram + 8) + std::string(ddram + 40, ddram + 48);
	};
	press(1 << 5, 5000); // PLAY
	for (int place : { 3, 6, 0, 2 }) {
		press(1 << 2, 5000); // CURSOR
		EXPECT_EQ(cursor, place);
	}
	ASSERT_EQ(press(1 << 3, 5000), " 1>Volume:   100"); // EDIT
	EXPECT_EQ(cursor, 0x47);
	ASSERT_EQ(press(1 << 0, 5000), " 1>Volume:   101"); // + / YES
	ASSERT_EQ(press(1 << 1, 5000), " 1>Volume:   100"); // - / NO
	for (int volume = 99; volume > 75; volume--)
		ASSERT_EQ(press(1 << 1, 5000 + volume * 37), " 1>Volume:    " + std::to_string(volume));
}

// A pure C6 at 44.1 kHz has a relative second difference of 0.022. Held samples make it larger.
TEST_F(Synth, Mu5ResamplingKeepsAToneSmooth)
{
	if (!has_roms(xg_model::mu5))
		GTEST_SKIP();
	xg_synth synth(xg_model::mu5, roms_of(xg_model::mu5));
	send(synth, { 0xc0, 0x4f, 0x90, 84, 100 }); // ocarina
	render(synth, RATE / 4);
	const auto pcm = render(synth, RATE / 4);
	for (int ch = 0; ch < 2; ++ch) {
		SCOPED_TRACE(ch);
		double energy = 0, bend = 0;
		for (std::size_t i = 2 + ch; i + 2 < pcm.size(); i += 2) {
			const double d = pcm[i - 2] - 2.0 * pcm[i] + pcm[i + 2];
			energy += double(pcm[i]) * pcm[i];
			bend += d * d;
		}
		ASSERT_GT(energy, 0);
		const double roughness = std::sqrt(bend / energy);
		EXPECT_GT(roughness, 0.015);
		EXPECT_LT(roughness, 0.03);
	}
}

TEST_F(Synth, PlaysAndReleasesALiveNote)
{
	const auto models = there({ xg_model::db50xg, xg_model::db60xg, xg_model::fb01, xg_model::tg100, xg_model::mu90b, xg_model::mu100b, xg_model::mu15, xg_model::mu5, xg_model::mu10, xg_model::mu50, xg_model::mu90, xg_model::mu100, xg_model::mu100r });
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no complete set of any model";
	for (xg_model model : models) {
		const int version = installed(model).front();
		xg_synth synth(model, roms_of(model, version), version);
		EXPECT_EQ(peak(render(synth, 441)), 0) << "nothing sounds after start-up";
		send(synth, { 0x90, 0x3c, 0x64 });
		EXPECT_GT(peak(render(synth, RATE / 2)), 200);
		send(synth, { 0x80, 0x3c, 0x40 });
		render(synth, RATE * 3);
		EXPECT_EQ(peak(render(synth, RATE)), 0) << "the released note has ended";
		EXPECT_STREQ(synth.error(), "");
	}
}

// The SWP30 has four outputs. The MU90's firmware puts the right side on the third, the MU100's on
// the second. MAME plays the first two on both, so its MU90 is silent on the right.
TEST_F(Synth, TheSwp30ModelsPlayALeftNoteOnTheLeftAndARightNoteOnTheRight)
{
	const auto models = there({ xg_model::mu90, xg_model::mu100, xg_model::mu90b, xg_model::mu100b });
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no MU90 or MU100";
	for (xg_model model : models) {
	SCOPED_TRACE(folder_of(model));
	xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
	const auto side_peaks = [&](u8 pan) {
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x00, 0xb0, 0x0a, pan, 0x90, 0x3c, 0x64 }); // no reverb, no chorus
		const std::vector<s16> pcm = render(synth, RATE / 2);
		send(synth, { 0x80, 0x3c, 0x40 });
		render(synth, RATE);
		std::pair<int, int> peaks {};
		for (std::size_t i = 0; i < pcm.size(); i += 2) {
			peaks.first = std::max(peaks.first, std::abs(int(pcm[i])));
			peaks.second = std::max(peaks.second, std::abs(int(pcm[i + 1])));
		}
		return peaks;
	};
	const auto left = side_peaks(0), centre = side_peaks(64), right = side_peaks(127);
	EXPECT_GT(left.first, 1000);
	EXPECT_EQ(left.second, 0);
	EXPECT_EQ(right.first, 0);
	EXPECT_GT(right.second, 1000);
	EXPECT_GT(centre.first, 1000);
	EXPECT_EQ(centre.first, centre.second);
	}
}

// At a reset the firmware loads its effects again. MAME's chip model then let half-loaded effect
// code store a full-scale value in the delay memory: a loud click, repeated for seconds.
TEST_F(Synth, TheSwp30ModelsStaySilentWhenTheirEffectsAreSetUpAgain)
{
	const auto models = there({ xg_model::mu90, xg_model::mu100 });
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no MU90 or MU100";
	for (xg_model model : models) {
	SCOPED_TRACE(folder_of(model));
	xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
	EXPECT_EQ(peak(render(synth, RATE * 3)), 0) << "after power-on";
	send(synth, { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7 });
	EXPECT_EQ(peak(render(synth, RATE * 3)), 0) << "after GM system on";
	send(synth, { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7 });
	EXPECT_EQ(peak(render(synth, RATE * 3)), 0) << "after a GS reset";
	send(synth, { 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7 });
	EXPECT_EQ(peak(render(synth, RATE * 3)), 0) << "after XG system on";
	// the effects work afterwards: a note with reverb rings on after its release
	send(synth, { 0xb0, 0x5b, 0x7f, 0x90, 0x3c, 0x7f });
	render(synth, RATE / 2);
	send(synth, { 0x80, 0x3c, 0x40 });
	render(synth, RATE / 2);
	EXPECT_GT(peak(render(synth, RATE / 2)), 20) << "the reverb's tail";
	// and a reset empties them: what a held note left in the reverb is not heard again
	send(synth, { 0x90, 0x3c, 0x7f, 0x90, 0x40, 0x7f, 0x90, 0x43, 0x7f });
	render(synth, RATE);
	send(synth, { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7 });
	render(synth, RATE / 2); // the reset itself
	EXPECT_EQ(peak(render(synth, RATE * 3)), 0) << "after a reset in the middle of a chord";
	EXPECT_STREQ(synth.error(), "");
	}
}

// Notes without a gap at cable speed are more than the MU90's firmware can play. It shows "MIDI Buffer
// Full!" and bytes overrun its serial port. It must hear again afterwards: with port 9 not wired
// it turned its MIDI receiver off for good, in MAME too.
TEST_F(Synth, TheMu90HearsAgainAfterMoreNotesThanItCanPlay)
{
	if (installed(xg_model::mu90).empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no MU90";
	xg_synth synth(xg_model::mu90, roms_of(xg_model::mu90));
	for (int i = 0; i < 6250; i++) // six seconds
		for (int byte : { i % 2 ? 0x80 : 0x90, 48 + (i % 2 ? i + 7 : i) / 2 % 24, i % 2 ? 0x40 : 0x50 }) {
			synth.midi_in(u8(byte));
			render(synth, 14);
		}
	for (u8 channel = 0; channel < 16; channel++)
		send(synth, { u8(0xb0 | channel), 0x78, 0x00 });
	render(synth, RATE * 2);
	EXPECT_EQ(peak(render(synth, RATE / 2)), 0) << "silent after All Sound Off";
	send(synth, { 0x90, 0x48, 0x7f });
	EXPECT_GT(peak(render(synth, RATE / 2)), 1000) << "a new note";
	EXPECT_STREQ(synth.error(), "");
}

// Each pair of the MU100's wave ROMs answers at more than one address of the sound chip's bus. No
// test sound reads through the repeats, so they are read here: a missing one gives zero, a silent voice.
TEST_F(Synth, TheMu100sWaveRomsRepeatOnTheSoundChipsBus)
{
	if (installed(xg_model::mu100).empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR/mu100 has no complete firmware version of the MU100";
	const int version = installed(xg_model::mu100).front();
	xg_core core(xg_model::mu100, roms_of(xg_model::mu100, version), 3, version);
	address_space &wave = core.mu100()->swp30().space(AS_DATA);
	const struct {
		offs_t address;
		std::vector<offs_t> repeats;
	} pairs[] = { { 0x012345, { 0x200000 } }, { 0x412345, { 0x100000, 0x200000, 0x300000 } }, { 0x812345, { 0x200000 } } };
	std::vector<u32> words;
	for (const auto &pair : pairs) {
		words.push_back(wave.read_le<u32>(pair.address));
		EXPECT_NE(words.back(), 0u) << std::hex << pair.address;
		for (offs_t repeat : pair.repeats)
			EXPECT_EQ(wave.read_le<u32>(pair.address + repeat), words.back()) << std::hex << pair.address + repeat;
	}
	EXPECT_TRUE(words[0] != words[1] && words[1] != words[2] && words[0] != words[2]) << "three different pairs of ROMs";
	EXPECT_EQ(wave.read_le<u32>(0xc12345), 0u) << "nothing above the third pair";
}

// The firmware writes a voice's next sound one register at a time, and the backwards bit comes before the
// address. A compressed sound that still plays there then has that bit for one sample. MAME calls abort() on it.
TEST_F(Synth, ACompressedSoundSurvivesTheNextSoundsBackwardsBit)
{
	const auto models = there({ xg_model::mu90, xg_model::mu100, xg_model::mu100r });
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no SWP30 models";
	for (xg_model model : models) {
		SCOPED_TRACE(folder_of(model));
		const int version = installed(model).front();
		xg_synth synth(model, roms_of(model, version), version);
		send(synth, { 0x90, 0x3c, 0x64 }); // the piano's sounds are compressed
		render(synth, RATE / 10);
		address_space &bus = xg_synth_test_access::core(synth).cpu().space(AS_PROGRAM);
		int compressed = 0;
		for (offs_t voice = 0x400000; voice < 0x402000; voice += 0x80)
			if (bus.read_word(voice + 0x16 * 2) >> 14 == 3) {
				compressed++;
				bus.write_word(voice + 0x14 * 2, 0x8000);
			}
		ASSERT_GT(compressed, 0);
		render(synth, 441);
		EXPECT_STREQ(synth.error(), "");
	}
}

// The effects program writes its output in its last three steps, and a write lands three steps later: in MAME
// on the next sample's input. The jumps of Lo-Fi are unknown to MAME too. Such an effect was silent or popped.
TEST_F(Synth, TheSwp30ModelsEffectsLetTheirPartThrough)
{
	const auto models = there({ xg_model::mu90, xg_model::mu100, xg_model::mu100r });
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no SWP30 models";
	for (xg_model model : models) {
		SCOPED_TRACE(folder_of(model));
		xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x00, 0xf0, 0x43, 0x10, 0x4c, 0x02, 0x01, 0x5b, 0x00, 0xf7 }); // the variation effect on part 1
		std::vector<u8> types { 0x01 }; // Hall 1
		if (model != xg_model::mu90)
			types.insert(types.end(), { 0x5d, 0x5e, 0x61 }); // Talking Modulator, Lo-Fi, Wah+Distortion+Delay
		for (u8 type : types) {
			SCOPED_TRACE(int(type));
			send(synth, { 0xf0, 0x43, 0x10, 0x4c, 0x02, 0x01, 0x40, type, 0x00, 0xf7 });
			EXPECT_LT(peak(render(synth, RATE / 2)), 10) << "choosing it is not heard";
			send(synth, { 0x90, 0x3c, 0x64 });
			EXPECT_GT(peak(render(synth, RATE / 2)), 300);
			send(synth, { 0x80, 0x3c, 0x40 });
			render(synth, RATE * 2);
		}
	}
}

// Chorus as insertion effect moves the left and the right delay on their own, with one index each. MAME knows
// one index: its right side stepped from sample to sample, a loud hiss.
TEST_F(Synth, TheSwp30ModelsInsertionChorusIsCleanOnBothSides)
{
	const auto models = there({ xg_model::mu90, xg_model::mu100, xg_model::mu100r });
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no SWP30 models";
	for (xg_model model : models) {
		SCOPED_TRACE(folder_of(model));
		xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x00, 0xc0, 0x4f, 0xf0, 0x43, 0x10, 0x4c, 0x03, 0x00, 0x0c, 0x00, 0xf7 }); // an ocarina, insertion effect 1 on part 1
		send(synth, { 0xf0, 0x43, 0x10, 0x4c, 0x03, 0x00, 0x00, 0x41, 0x00, 0xf7 }); // Chorus 1
		render(synth, RATE / 2);
		send(synth, { 0x90, 0x48, 0x70 });
		render(synth, RATE);
		const std::vector<s16> pcm = render(synth, RATE);
		int steps[2] {};
		for (std::size_t i = 2; i < pcm.size(); i++)
			steps[i % 2] = std::max(steps[i % 2], std::abs(pcm[i] - pcm[i - 2]));
		EXPECT_GT(steps[0], 50);
		EXPECT_GT(steps[1], 50);
		EXPECT_LT(steps[1], steps[0] * 2) << "left " << steps[0] << ", right " << steps[1];
	}
}

// Once a voice has reached its first decay target, the firmware sends it on to
// a quieter one. MAME's chip model ignored that, so a held piano never faded
// and a drum that was released late rang on for good.
TEST_F(Synth, AHeldPianoFadesAndEveryDrumEnds)
{
	const auto models = there(serial_models);
	if (models.empty())
		GTEST_SKIP();
	for (xg_model model : models) {
		SCOPED_TRACE(folder_of(model));
		xg_synth synth(model, roms_of(model));
		send(synth, { 0x90, 0x30, 0x64 }); // piano is the instrument after start-up
		render(synth, RATE);
		const int early = peak(render(synth, RATE));
		render(synth, RATE * 5);
		const int late = peak(render(synth, RATE));
		EXPECT_GT(early, 200);
		EXPECT_LT(late, early / 10) << "a held piano note fades";
		send(synth, { 0x80, 0x30, 0x40 });

		for (u8 note = 27; note <= 87; note++) { // every drum of the standard kit, held 0.3 s
			send(synth, { 0x99, note, 0x6e });
			render(synth, RATE * 3 / 10);
			send(synth, { 0x89, note, 0x40 });
			render(synth, RATE / 10);
		}
		render(synth, RATE * 4); // the slowest tail then needs 15 s more to pass from one step of the output to none
		EXPECT_LT(peak(render(synth, RATE)), 8) << "every drum has ended";
		EXPECT_STREQ(synth.error(), "");
	}
}

// The main reverb and the Hall variation effect are one algorithm in the DB50XG's firmware: the same delay
// lengths, set up in two places. MAME's main reverb took ten addresses from other delay lines.
TEST_F(Synth, TheSwp00ModelsReverbIsTheirHallVariation)
{
	const auto models = there(swp00_models);
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no SWP00 models";
	for (xg_model model : models) {
		SCOPED_TRACE(folder_of(model));
		const auto tail = [&](u8 reverb, u8 variation) {
			xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
			send(synth, { 0xf0, 0x43, 0x10, 0x4c, 0x02, 0x01, 0x5a, 0x01, 0xf7, 0xf0, 0x43, 0x10, 0x4c, 0x08, 0x00, 0x11, 0x00, 0xf7 }); // variation as system effect; no dry sound
			send(synth, { 0xf0, 0x43, 0x10, 0x4c, 0x02, 0x01, 0x00, 0x01, 0x00, 0xf7, 0xf0, 0x43, 0x10, 0x4c, 0x02, 0x01, 0x40, 0x01, 0x00, 0xf7 }); // Hall 1 in both
			send(synth, { 0xb0, 0x5b, reverb, 0xb0, 0x5d, 0x00, 0xb0, 0x5e, variation, 0xc0, 0x73 }); // a woodblock
			render(synth, RATE);
			send(synth, { 0x90, 0x3c, 0x70 });
			return render(synth, RATE);
		};
		const std::vector<s16> main = tail(0x7f, 0x00), hall = tail(0x00, 0x7f);
		double product = 0, a = 0, b = 0;
		for (std::size_t i = 0; i < main.size(); i++) {
			product += double(main[i]) * hall[i];
			a += double(main[i]) * main[i];
			b += double(hall[i]) * hall[i];
		}
		EXPECT_GT(peak(main), 100);
		EXPECT_GT(product / std::sqrt(a * b), 0.99) << "1 is the same waveform";
	}
}

// Distortion clipped 64 times too low, which left 5 of 32768 of a note, and Auto Pan's second side followed
// the first one's phase.
TEST_F(Synth, TheSwp00ModelsDistortionIsHeardAndAutoPanMoves)
{
	const auto models = there(swp00_models);
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no SWP00 models";
	for (xg_model model : models) {
		SCOPED_TRACE(folder_of(model));
		xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x00, 0xc0, 0x4f }); // an ocarina
		send(synth, { 0xf0, 0x43, 0x10, 0x4c, 0x02, 0x01, 0x5a, 0x00, 0xf7, 0xf0, 0x43, 0x10, 0x4c, 0x02, 0x01, 0x5b, 0x00, 0xf7 }); // the variation effect as insertion on part 1
		const auto note = [&](u8 type) {
			send(synth, { 0xf0, 0x43, 0x10, 0x4c, 0x02, 0x01, 0x40, type, 0x00, 0xf7 });
			render(synth, RATE / 2);
			send(synth, { 0x90, 0x48, 0x70 });
			const std::vector<s16> pcm = render(synth, RATE * 2);
			send(synth, { 0x80, 0x48, 0x40 });
			render(synth, RATE);
			return pcm;
		};
		for (u8 type : { 0x49, 0x4a, 0x4b }) // Distortion, Overdrive, Amp Simulator
			EXPECT_GT(peak(note(type)), 100) << int(type);
		const std::vector<s16> pan = note(0x47);
		int apart = 0;
		for (std::size_t i = 0; i < pan.size(); i += 2)
			apart = std::max(apart, std::abs(pan[i] - pan[i + 1]));
		EXPECT_GT(apart, 200) << "left and right take turns";
	}
}

// A chord through every type of effect in turn. The changes to MAME's effects are spread over many lines of swp00.cpp
// and swp30.cpp; this notices when one gets lost, for example with a newer file from MAME. As for the songs: if a
// change is intended, listen to the result and then replace the fingerprint.
TEST_F(Synth, EveryEffectSoundsAsReviewed)
{
	if (there({ xg_model::db50xg, xg_model::mu90 }).empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has neither the DB50XG nor the MU90";
	struct {
		xg_model model;
		std::vector<u8> part, type; // addresses: the part the effect is put into, and the effect's type
		u64 reviewed;
	} const effects[] = {
		{ xg_model::db50xg, { 0x02, 0x01, 0x5b }, { 0x02, 0x01, 0x40 }, 0x1ab552d666154046 },
		{ xg_model::mu90, { 0x03, 0x00, 0x0c }, { 0x03, 0x00, 0x00 }, 0xb7417db4d339b183 },
	};
	for (const auto &[model, part, type, reviewed] : effects) {
		if (installed(model).empty())
			continue;
		xg_synth synth(model, roms_of(model));
		send(synth, { 0xf0, 0x43, 0x10, 0x4c, part[0], part[1], part[2], 0x00, 0xf7 });
		std::vector<s16> heard;
		for (u8 number = 0x01; number <= 0x5e; number = number == 0x0c ? 0x41 : number + 1) {
			send(synth, { 0xf0, 0x43, 0x10, 0x4c, type[0], type[1], type[2], number, 0x00, 0xf7 });
			render(synth, RATE * 3 / 10); // the unit is silent while it changes the effect
			send(synth, { 0x90, 0x3c, 0x60, 0x43, 0x60 });
			const std::vector<s16> chord = render(synth, RATE / 4);
			send(synth, { 0x80, 0x3c, 0x40, 0x43, 0x40 });
			const std::vector<s16> tail = render(synth, RATE / 8);
			heard.insert(heard.end(), chord.begin(), chord.end());
			heard.insert(heard.end(), tail.begin(), tail.end());
		}
		EXPECT_EQ(fingerprint(heard), reviewed) << folder_of(model) << ": 0x" << std::hex << fingerprint(heard);
	}
}

// Each byte of a compressed sample is a step from the value before. MAME lost a little at every step: a note then
// swung around a value far from zero, up to 61 % of its peak.
TEST_F(Synth, TheSwp00ModelsCompressedSoundsStayCentred)
{
	const auto models = there(swp00_models);
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no SWP00 models";
	for (xg_model model : models) {
		xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x00 }); // no reverb, no chorus
		for (const auto &[program, key] : { std::pair<u8, u8> { 2, 60 }, { 18, 60 }, { 56, 72 } }) {
			send(synth, { 0xc0, program, 0x90, key, 0x64 });
			const std::vector<s16> pcm = render(synth, RATE);
			send(synth, { 0x80, key, 0x40 });
			render(synth, RATE / 2);
			double sum = 0;
			for (std::size_t i = 0; i < pcm.size(); i += 2)
				sum += pcm[i];
			EXPECT_LT(std::abs(sum / RATE), peak(pcm) * 0.03) << folder_of(model) << ", program " << int(program) << ", key " << int(key);
		}
	}
}

// The lowest and the highest pitch of a nearly pure tone, cycle by cycle, in cents from the key's own.
static std::pair<double, double> pitch_range(const std::vector<s16> &pcm, int key)
{
	double low = 1e9, high = -1e9, last = 0;
	for (std::size_t i = 2; i < pcm.size(); i += 2)
		if (pcm[i - 2] < 0 && pcm[i] >= 0) {
			const double now = i / 2 - double(pcm[i]) / (pcm[i] - pcm[i - 2]);
			const double cents = 1200 * std::log2(RATE / (now - last) / (440 * std::exp2((key - 69) / 12.0)));
			if (last) {
				low = std::min(low, cents);
				high = std::max(high, cents);
			}
			last = now;
		}
	return { low, high };
}

// The modulation wheel moves a note's pitch up and down by the same amount, and as much on every key. In MAME it was
// many times too deep on the SWP00's low notes, and on the SWP30 twice as deep and sharp.
TEST_F(Synth, VibratoIsCentredAndAsDeepOnEveryKey)
{
	const auto models = there(xg_models);
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no complete set of any model";
	for (xg_model model : models) {
		xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x00, 0xb0, 0x01, 0x40, 0xc0, 0x4f }); // the wheel half up; an ocarina, nearly a pure tone
		for (u8 key : { 48, 60, 72, 84 }) {
			send(synth, { 0x90, key, 0x64 });
			render(synth, RATE / 2);
			const std::vector<s16> pcm = render(synth, RATE / 2);
			send(synth, { 0x80, key, 0x40 });
			render(synth, RATE / 2);
			const auto [low, high] = pitch_range(pcm, key);
			EXPECT_NEAR(high + low, 0, 12) << folder_of(model) << ", key " << int(key) << ": from " << low << " to " << high;
			EXPECT_NEAR(high - low, 65, 25) << folder_of(model) << ", key " << int(key) << ": from " << low << " to " << high; // the DB60XG's firmware asks for more
		}
	}
}

// A song can ask for a faster vibrato. The SWP30's LFO takes its speed in six bits. MAME reads five of them, and 6 Hz
// came out as 0.8 Hz. A sixth of a second holds a whole swing only of the fast one.
TEST_F(Synth, VibratoIsAsFastOnEveryModel)
{
	const auto models = there(xg_models);
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no complete set of any model";
	for (xg_model model : models) {
		xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
		// vibrato rate (NRPN 1, 8) above its middle; the wheel half up; an ocarina
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x00, 0xb0, 0x63, 0x01, 0xb0, 0x62, 0x08, 0xb0, 0x06, 0x50, 0xb0, 0x01, 0x40, 0xc0, 0x4f });
		send(synth, { 0x90, 60, 0x64 });
		render(synth, RATE / 2);
		const auto [low, high] = pitch_range(render(synth, RATE / 6), 60);
		EXPECT_GT(high - low, 35) << folder_of(model) << ": from " << low << " to " << high;
	}
}

// Only the main chorus is heard, without feedback: its moving delay bends the pitch, and as far on every model. On the
// SWP00 MAME moved it a quarter as far.
TEST_F(Synth, MainChorusMovesAsFarOnEveryModel)
{
	const auto models = there(xg_models);
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no complete set of any model";
	// variation as a system effect, which part 1's dry level needs; dry level 0; the chorus's speed, depth and feedback
	const u8 setup[][4] = { { 0x02, 0x01, 0x5a, 1 }, { 0x08, 0x00, 0x11, 0 }, { 0x02, 0x01, 0x22, 64 }, { 0x02, 0x01, 0x23, 127 }, { 0x02, 0x01, 0x24, 64 } };
	for (xg_model model : models) {
		xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x7f, 0xb0, 0x5e, 0x00, 0xc0, 0x4f });
		for (const auto &[high, middle, low, value] : setup)
			send(synth, { 0xf0, 0x43, 0x10, 0x4c, high, middle, low, value, 0xf7 });
		send(synth, { 0x90, 72, 0x64 });
		render(synth, RATE / 2);
		const auto [low, high] = pitch_range(render(synth, RATE), 72);
		EXPECT_NEAR(high - low, 436, 5) << folder_of(model) << ": from " << low << " to " << high;
	}
}

// Start level 0 and the longest time of the XG pitch EG: a note starts 600 cents low and rises by 100 a second. The
// firmware of the SWP00 models moves the pitch itself, that of the SWP30 models leaves it to the chip, where MAME has nothing.
TEST_F(Synth, PitchEnvelopeRisesAlikeOnEveryModel)
{
	const auto models = there(xg_models);
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no complete set of any model";
	for (xg_model model : models) {
		xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x00, 0xc0, 0x4f });
		send(synth, { 0xf0, 0x43, 0x10, 0x4c, 0x08, 0x00, 0x69, 0x00, 0xf7, 0xf0, 0x43, 0x10, 0x4c, 0x08, 0x00, 0x6a, 0x7f, 0xf7 });
		send(synth, { 0x90, 72, 0x64 });
		render(synth, RATE);
		const auto [low, high] = pitch_range(render(synth, RATE / 10), 72);
		EXPECT_NEAR((low + high) / 2, -500, 20) << folder_of(model) << ": from " << low << " to " << high;
	}
}

// Of a note's left side little but the fundamental is left: a running mean over half a period, three times.
static std::vector<s16> fundamental(std::vector<s16> pcm, int key)
{
	const int half = int(RATE / (440 * std::exp2((key - 69) / 12.0)) / 2);
	for (int pass = 0; pass < 3; pass++)
		for (std::size_t i = 0; i + 2 * half < pcm.size(); i += 2) {
			int sum = 0;
			for (int j = 0; j < half; j++)
				sum += pcm[i + 2 * j];
			pcm[i] = s16(sum / half);
		}
	pcm.resize(pcm.size() - 6 * half); // the end was not averaged
	return pcm;
}

// A pitch envelope can have several stages: the MU90's trombone starts above its note, dips below it and ends on it.
// The SWP30 tells the firmware when a stage has arrived. MAME never does: the trombone stayed 70 cents flat, and one
// of the two layers of Chiff Lead 55 cents sharp, which beats against the other.
TEST_F(Synth, PitchEnvelopeEndsOnTheNotesOwnPitch)
{
	const auto models = there(xg_models);
	if (models.empty())
		GTEST_SKIP() << "YAMAHA_ROM_DIR has no complete set of any model";
	for (xg_model model : models) {
		xg_synth synth(model, roms_of(model, installed(model).front()), installed(model).front());
		send(synth, { 0xb0, 0x5b, 0x00, 0xb0, 0x5d, 0x00 });
		for (u8 program : { 57, 83 }) { // trombone, chiff lead
			send(synth, { 0xc0, program, 0x90, 60, 0x64 });
			render(synth, RATE / 2);
			const auto [low, high] = pitch_range(fundamental(render(synth, RATE / 4), 60), 60);
			EXPECT_LE(low, high) << folder_of(model) << ", program " << int(program) << ": no pitch detected";
			send(synth, { 0x80, 60, 0x40 });
			render(synth, RATE / 2);
			EXPECT_NEAR((low + high) / 2, 0, 15) << folder_of(model) << ", program " << int(program) << ": from " << low << " to " << high;
			EXPECT_LT(high - low, 35) << folder_of(model) << ", program " << int(program) << ": from " << low << " to " << high;
		}
	}
}

// H8/300H MIDI receive register. The modules use the second serial port.
offs_t midi_receive(xg_model model)
{
	return model == xg_model::mu5 || model == xg_model::mu10 ? 0xffffbd : 0xffffb5;
}

// The firmware must take every byte, also a long run without pauses. A tap on
// the CPU's serial receive register sees what it reads.
TEST_F(Synth, FirmwareReceivesEveryByteInOrder)
{
	const auto models = there(serial_models);
	if (models.empty())
		GTEST_SKIP();
	for (xg_model model : models) {
		const offs_t receive = midi_receive(model);
		SCOPED_TRACE(folder_of(model));
		xg_synth synth(model, roms_of(model));
		std::vector<u8> received;
		xg_synth_test_access::core(synth).cpu().space(AS_PROGRAM).set_read_tap(receive, receive, [&](offs_t, u8 data) { received.push_back(data); });

		std::vector<u8> sent = { 0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7 }; // XG reset
		for (u8 byte : sent)
			ASSERT_TRUE(synth.midi_in(byte));
		render(synth, RATE / 10);
		for (int volume = 0; volume < 128; volume++)
			for (u8 byte : { u8(0xb0), u8(0x07), u8(volume) }) {
				ASSERT_TRUE(synth.midi_in(byte));
				sent.push_back(byte);
			}
		render(synth, RATE * 3 / 10);
		EXPECT_EQ(received, sent);
	}
}

// An emulator hands over each byte when its 320 us on the wire are over, and
// the byte is sent to the board from then. The firmware must have every byte
// about a third of a millisecond later, however long the stream goes on.
TEST_F(Synth, FirmwareHasEachPacedByteAThirdOfAMillisecondLater)
{
	const auto models = there(serial_models);
	if (models.empty())
		GTEST_SKIP();
	for (xg_model model : models) {
		const offs_t receive = midi_receive(model);
		SCOPED_TRACE(folder_of(model));
		xg_core core(model, roms_of(model));
		const attotime start = attotime::from_msec(model == xg_model::mu5 ? 4000 : 1500);
		core.machine().run_until(start); // at start-up it reads the empty register
		std::vector<attotime> sends, reads;
		std::vector<u8> sent, received;
		core.cpu().space(AS_PROGRAM).set_read_tap(receive, receive, [&](offs_t, u8 data) {
			reads.push_back(core.machine().time());
			received.push_back(data);
		});

		// 3000 bytes without a pause: notes going on and off on all 16 channels
		for (int i = 0; i < 3000; i++) {
			core.machine().run_until(start + attotime::from_usec(320) * i);
			const u8 byte = i % 3 == 0 ? 0x90 | ((i / 6) & 15) : i % 3 == 1 ? 48 + (i / 6) % 24 : ((i / 3) & 1 ? 0 : 100);
			sends.push_back(core.machine().time());
			sent.push_back(byte);
			core.midi().send(byte);
		}
		core.machine().run_until(start + attotime::from_usec(320) * 3000 + attotime::from_msec(5));

		ASSERT_EQ(received, sent);
		for (std::size_t i = 0; i < sent.size(); i++) {
			const attotime delay = reads[i] - sends[i];
			ASSERT_TRUE(delay >= attotime::from_usec(320) && delay <= attotime::from_usec(model == xg_model::mu5 ? 400 : 360)) << "byte " << i << ": " << delay.as_double() * 1e6 << " us";
		}
	}
}

// A host stops in the middle of a block to deliver a byte at its own time.
// Where it stops must not matter.
TEST_F(Synth, SameSoundWhateverTheBlockSizes)
{
	struct event {
		std::size_t frame;
		std::initializer_list<u8> bytes;
	};
	const event events[] = {
		{ 0, { 0x90, 0x3c, 0x64 } }, { 5003, { 0xe0, 0x00, 0x50 } }, { 10007, { 0x90, 0x43, 0x50 } }, { 22050, { 0x80, 0x3c, 0x40 } }, { 30011, { 0x80, 0x43, 0x40 } }
	};
	const std::size_t total = RATE * 3 / 2;

	const auto run = [&](std::size_t largest_block, xg_model model = xg_model::db50xg) {
		xg_synth synth(model, roms_of(model));
		std::vector<s16> pcm(total * 2);
		std::size_t at = 0, size = largest_block;
		const auto advance = [&](std::size_t to) {
			while (at < to) {
				const std::size_t n = std::min(to - at, size);
				synth.render(pcm.data() + at * 2, n);
				at += n;
				size = size % largest_block + 1; // 1, 2, ... largest_block, 1, ...
			}
		};
		for (const event &e : events) {
			advance(e.frame);
			send(synth, e.bytes);
		}
		advance(total);
		return pcm;
	};

	const std::vector<s16> whole = run(total);
	EXPECT_GT(peak(whole), 200);
	EXPECT_EQ(run(441), whole);
	EXPECT_EQ(run(97), whole);

	if (has_roms(xg_model::mu15)) {
		const std::vector<s16> mu15 = run(total, xg_model::mu15);
		EXPECT_GT(peak(mu15), 200);
		EXPECT_EQ(run(97, xg_model::mu15), mu15);
	}

	// The MU90 has two processors that take turns, the CPU and the sound chip. A stop between two samples must not change their order.
	if (!has_roms(xg_model::mu90))
		return;
	const std::vector<s16> mu90 = run(total, xg_model::mu90);
	EXPECT_GT(peak(mu90), 200);
	EXPECT_EQ(run(97, xg_model::mu90), mu90);
}

TEST_F(Synth, RefusesRomsOfTheWrongBoardOrInTheWrongOrder)
{
	const auto refused = [](xg_model model, const xg_rom_images &roms, int version = 0) -> std::string {
		try {
			xg_synth synth(model, roms, version);
		} catch (const std::runtime_error &error) {
			return error.what();
		}
		return "accepted";
	};
	const xg_rom_images db50 = roms_of(xg_model::db50xg), db60 = roms_of(xg_model::db60xg);

	EXPECT_EQ(refused(xg_model::db50xg, { db60[0], db50[1], db50[2] }), "DB50XG: xr253a0.ic7 is not the expected ROM file");
	EXPECT_EQ(refused(xg_model::db60xg, db50), "DB60XG: xr560b0.ic7 is not the expected ROM file");
	EXPECT_EQ(refused(xg_model::db50xg, { db50[0], db50[2], db50[1] }), "DB50XG: xq730b0.ic9 is not the expected ROM file");
	xg_rom_images longer = db50;
	longer[2].push_back(0);
	EXPECT_EQ(refused(xg_model::db50xg, longer), "DB50XG: xq731b0.ic10 is not the expected ROM file");
	EXPECT_EQ(refused(xg_model::db50xg, { db50[0], db50[1] }), "DB50XG: 3 ROM files are needed");
	EXPECT_THROW(xg_check_roms(xg_model::db50xg, db60), std::runtime_error);
	EXPECT_NO_THROW(xg_check_roms(xg_model::db50xg, db50));

	// The MU100 has eight files and four firmware versions, and the MU100R takes the same.
	const std::vector<int> mu100_versions = installed(xg_model::mu100);
	if (!mu100_versions.empty()) {
		const int have = mu100_versions.front();
		xg_rom_images mu100 = roms_of(xg_model::mu100, have);
		EXPECT_NO_THROW(xg_check_roms(xg_model::mu100, mu100, have));
		EXPECT_NO_THROW(xg_check_roms(xg_model::mu100r, mu100, have));
		std::swap(mu100[5], mu100[6]);
		EXPECT_EQ(refused(xg_model::mu100, mu100, have), "MU100: xt462a0.ic39 is not the expected ROM file");
		mu100.pop_back();
		EXPECT_EQ(refused(xg_model::mu100r, mu100, have), "MU100R: 8 ROM files are needed");
		if (mu100_versions.size() > 1) {
			EXPECT_EQ(refused(xg_model::mu100, roms_of(xg_model::mu100, mu100_versions[1]), have),
			          std::string("MU100: ") + xg_rom_files(xg_model::mu100, have)[0].name + " is not the expected ROM file");
		}
	}

	// The MU90 has a fourth file, its sound chip's sine table.
	if (has_roms(xg_model::mu90)) {
		const xg_rom_images mu90 = roms_of(xg_model::mu90);
		EXPECT_EQ(refused(xg_model::mu90, { mu90[0], mu90[1], mu90[2] }), "MU90: 4 ROM files are needed");
		EXPECT_EQ(refused(xg_model::mu90, { mu90[0], mu90[2], mu90[1], mu90[3] }), "MU90: xs518a0.ic22 is not the expected ROM file");
		EXPECT_EQ(refused(xg_model::mu90, { mu90[0], mu90[1], mu90[2], db50[0] }), "MU90: sin-table.bin is not the expected ROM file");
	}

	// The MU50 has several firmware versions. A program ROM passes only as the
	// version it is, so that the unit never runs another than the one chosen.
	const std::vector<int> versions = installed(xg_model::mu50);
	if (versions.size() < 2)
		return;
	const int newer = versions[0], older = versions[1];
	const xg_rom_images mu50 = roms_of(xg_model::mu50, newer);
	const std::string program = xg_rom_files(xg_model::mu50, newer)[0].name;
	EXPECT_EQ(refused(xg_model::mu50, roms_of(xg_model::mu50, older), older), "accepted");
	EXPECT_EQ(refused(xg_model::mu50, roms_of(xg_model::mu50, older), newer), "MU50: " + program + " is not the expected ROM file");
	EXPECT_EQ(refused(xg_model::mu50, { db50[0], mu50[1], mu50[2] }, newer), "MU50: " + program + " is not the expected ROM file");
	EXPECT_EQ(refused(xg_model::db50xg, { mu50[0], db50[1], db50[2] }), "DB50XG: xr253a0.ic7 is not the expected ROM file");
	EXPECT_EQ(refused(xg_model::mu50, { mu50[0], mu50[1], db50[0] }, newer), "MU50: xq058c0.ic19 is not the expected ROM file");
	EXPECT_EQ(refused(xg_model::mu50, mu50, xg_versions(xg_model::mu50)), "MU50: there is no such firmware version");
}

TEST_F(Synth, MidiQueueIsBounded)
{
	xg_synth synth(xg_model::db50xg, roms_of(xg_model::db50xg));
	std::size_t accepted = 0;
	for (int i = 0; i < 1500; i++)
		accepted += synth.midi_in(0xfe); // active sensing: harmless
	EXPECT_EQ(accepted, xg_synth::MIDI_QUEUE);
	render(synth, RATE); // one second sends 3125 bytes
	EXPECT_TRUE(synth.midi_in(0xfe));
}

// A fault inside the emulation must stop the synth, not the host.
TEST_F(Synth, AFailureSilencesTheSynthAndIsReported)
{
	xg_synth synth(xg_model::db50xg, roms_of(xg_model::db50xg));
	send(synth, { 0x90, 0x3c, 0x64 });
	xg_synth_test_access::core(synth).cpu().space(AS_PROGRAM).set_read_tap(0xffffb5, 0xffffb5, [](offs_t, u8) {
		throw emu_fatalerror("injected fault");
	});

	EXPECT_EQ(peak(render(synth, 441)), 0);
	EXPECT_STREQ(synth.error(), "injected fault");
	EXPECT_FALSE(synth.midi_in(0x90));
	EXPECT_EQ(peak(render(synth, 441)), 0);

	// a restart is a new object
	xg_synth again(xg_model::db50xg, roms_of(xg_model::db50xg));
	send(again, { 0x90, 0x3c, 0x64 });
	EXPECT_GT(peak(render(again, RATE / 2)), 200);
}

} // namespace
