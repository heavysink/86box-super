// license:BSD-3-Clause
// Whole-board tests with the real ROMs. Set YAMAHA_ROM_DIR to a folder that
// holds db50xg/ and db60xg/ with the files of MAME's ROM sets; without it
// these tests are skipped.
#include <gtest/gtest.h>

#include <filesystem>

#include "session.h"

struct xg_synth_test_access {
	static xg_core &core(xg_synth &synth) { return synth.m_impl->core; }
};

namespace {

constexpr int RATE = 44100;

const char *folder_of(xg_model model)
{
	return model == xg_model::mu50 ? "mu50" : model == xg_model::db60xg ? "db60xg" : "db50xg";
}

xg_rom_images roms_of(xg_model model, int version = 0)
{
	return xg_load_roms(std::string(getenv("YAMAHA_ROM_DIR")) + "/" + folder_of(model), model, version);
}

// Whether the three files of one firmware version are there. A ROM library
// need not have the MU50, nor all of its versions: MAME's set has three of the four.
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
	u64 mame;  // fingerprint of MAME 0.289's 44.1 kHz recording of this run
	u64 fixed; // fingerprint of this program's output with both fixes, as reviewed on 2026-12-24
	// note patterns only: 16 single notes, the first at 19 s
	double step = 0, hold = 0;
	int version = 0; // of the firmware; 0 is the newest
};

const run runs[] = {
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
};

class Board : public testing::TestWithParam<run> {
protected:
	void SetUp() override
	{
		if (!has_roms(GetParam().model, GetParam().version))
			GTEST_SKIP() << "Set YAMAHA_ROM_DIR to the parent of db50xg/, db60xg/ and mu50/; this firmware version is not there";
	}
};

TEST_P(Board, WithoutFixesMatchesMameSampleForSample)
{
	const run &r = GetParam();
	const std::vector<s16> pcm = play(r.model, r.midi, r.seconds, 0, r.version);
	EXPECT_EQ(pcm.size(), std::size_t(r.seconds * RATE + 1) * 2);
	EXPECT_EQ(fingerprint(pcm), r.mame) << "0x" << std::hex << fingerprint(pcm);
}

// Any change to the sound with the fixes on shows up here, for example a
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
	const std::vector<s16> plain = play(r.model, r.midi, r.seconds, 0, r.version);
	const std::vector<s16> fixed = play(r.model, r.midi, r.seconds, 3, r.version);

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

	EXPECT_GT(peak(plain, r.seconds - 2, r.seconds), 10) << "without the fixes a note should still be sounding";
	EXPECT_EQ(peak(fixed, r.seconds - 2, r.seconds), 0) << "with the fixes the board must be silent";
}

INSTANTIATE_TEST_SUITE_P(Runs, Board, testing::ValuesIn(runs), [](const testing::TestParamInfo<run> &info) {
	const run &r = info.param;
	std::string name = folder_of(r.model);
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

TEST_F(Synth, PlaysAndReleasesALiveNote)
{
	for (xg_model model : { xg_model::db50xg, xg_model::db60xg, xg_model::mu50 }) {
		if (installed(model).empty())
			continue;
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

// Once a voice has reached its first decay target, the firmware sends it on to
// a quieter one. MAME's chip model ignored that, so a held piano never faded
// and a drum that was released late rang on for good.
TEST_F(Synth, AHeldPianoFadesAndEveryDrumEnds)
{
	for (xg_model model : { xg_model::db50xg, xg_model::db60xg }) {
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

// The firmware must take every byte, also a long run without pauses. A tap on
// the CPU's serial receive register (FFFFB5) sees what it reads.
TEST_F(Synth, FirmwareReceivesEveryByteInOrder)
{
	for (xg_model model : { xg_model::db50xg, xg_model::db60xg }) {
		xg_synth synth(model, roms_of(model));
		std::vector<u8> received;
		xg_synth_test_access::core(synth).cpu().space(AS_PROGRAM).set_read_tap(0xffffb5, 0xffffb5, [&](offs_t, u8 data) { received.push_back(data); });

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
	for (xg_model model : { xg_model::db50xg, xg_model::db60xg }) {
		xg_core core(model, roms_of(model));
		std::vector<attotime> sends, reads;
		std::vector<u8> sent, received;
		core.cpu().space(AS_PROGRAM).set_read_tap(0xffffb5, 0xffffb5, [&](offs_t, u8 data) {
			reads.push_back(core.machine().time());
			received.push_back(data);
		});

		// 3000 bytes without a pause: notes going on and off on all 16 channels
		const attotime start = attotime::from_msec(1500);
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
			ASSERT_TRUE(delay >= attotime::from_usec(320) && delay <= attotime::from_usec(360)) << "byte " << i << ": " << delay.as_double() * 1e6 << " us";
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
		{ 0, { 0x90, 0x3c, 0x64 } }, { 10007, { 0x90, 0x43, 0x50 } }, { 22050, { 0x80, 0x3c, 0x40 } }, { 30011, { 0x80, 0x43, 0x40 } }
	};
	const std::size_t total = RATE * 3 / 2;

	const auto run = [&](std::size_t largest_block) {
		xg_synth synth(xg_model::db50xg, roms_of(xg_model::db50xg));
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
