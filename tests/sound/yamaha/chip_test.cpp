// license:BSD-3-Clause
// Tests that need no ROMs: the stand-in core, the MIDI transmitter, and the
// two SWP00 fixes for notes that never end. Each fix is checked with it off
// (the bug shows) and on.
#include <gtest/gtest.h>

#include "emu.h"

#include "midi_serial.h"
#include "sound/swp00.h"

namespace {

constexpr attoseconds_t CPU_CYCLE = 83333333333;          // 12 MHz
constexpr attoseconds_t SAMPLE = ATTOSECONDS_PER_SECOND / 44100;

attotime ms(int n) { return attotime::from_msec(n); }

// A bus with nothing on it but the sound chip's registers at address 0.
class test_bus_device : public device_t, public device_memory_interface {
public:
	test_bus_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);
	u8 read(offs_t address) { return space().read_byte(address); }
	void write(offs_t address, u8 data) { space().write_byte(address, data); }
	swp00_device &swp00() { return *m_swp00; }

protected:
	void device_add_mconfig(machine_config &config) override;
	void device_start() override {}
	space_config_vector memory_space_config() const override { return { { 0, &m_config } }; }

private:
	void map(address_map &map) { map(0x000, 0x7ff).m(m_swp00, FUNC(swp00_device::map)); }
	address_space_config m_config;
	required_device<swp00_device> m_swp00;
};

const device_type_impl<test_bus_device> TEST_BUS("testbus", "Test bus");

test_bus_device::test_bus_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, TEST_BUS, tag, owner, clock),
	device_memory_interface(mconfig, *this),
	m_config("bus", ENDIANNESS_BIG, 16, 16, 0, address_map_constructor(FUNC(test_bus_device::map), this)),
	m_swp00(*this, "swp00")
{
}

void test_bus_device::device_add_mconfig(machine_config &config)
{
	SWP00(config, m_swp00);
}

struct chip {
	running_machine machine;
	machine_config config;
	test_bus_device *bus;

	// fixes: bit 0 the decay fix, bit 1 the attack status fix
	explicit chip(int fixes) : config(machine)
	{
		machine.add_region(":swp00", std::vector<u8>(0x10000));
		bus = &config.device_add<test_bus_device>("bus");
		bus->swp00().set_hang_fixes(fixes);
		machine.start();
		machine.reset();
	}

	// Register writes happen at exact times, as they do when a CPU makes them.
	void at(const attotime &when, std::function<void()> action)
	{
		machine.scheduler().timer_alloc([action = std::move(action)](s32) { action(); })->adjust(when - machine.time());
	}

	// per-voice register index to address, for voice 0
	static offs_t reg(int index) { return ((index & 0x3e) << 5) | (index & 1); }
	void set(int index, u8 data) { bus->write(reg(index), data); }

	u8 envelope_status()
	{
		bus->write(0x01, 0x40); // state 2 (envelope), voice 0
		return bus->read(0x01);
	}

	// A looping voice with the envelope the DB50XG firmware gives a flute:
	// attack from silence, then a slow decay to a sustain level of 0x02.
	void note_on()
	{
		set(0x08, 0x80); // memory access mode, phase
		set(0x09, 0x00);
		set(0x26, 0xd0); // attack speed
		set(0x27, 0xff); // attack starts from silence
		set(0x28, 0x3c); // decay speed
		set(0x29, 0x02); // decay target
		set(0x34, 0x08); // pitch: one ROM sample per output sample
		set(0x35, 0x00);
		set(0x36, 0x00); // loop length
		set(0x37, 0x40);
		bus->write(0x0b, 0x01); // key on, voice 0
	}
};

// The firmware releases a note with two writes 16 CPU cycles apart: the decay
// speed with bit 7 set, then the target. Play a note on this chip, release it
// `position` CPU cycles after the 100 ms mark, and say whether it never fades.
bool hangs(chip &c, int position, u8 speed = 0xd0)
{
	const attotime release = ms(100) + attotime(0, position * CPU_CYCLE);
	u8 before = 0, after = 0;
	c.at(ms(1), [&] { c.note_on(); });
	c.at(ms(99), [&] { before = c.envelope_status(); });
	c.at(release, [&] { c.set(0x28, speed); });
	c.at(release + attotime(0, 16 * CPU_CYCLE), [&] { c.set(0x29, 0xff); });
	c.at(release + ms(500), [&] { after = c.envelope_status(); });
	c.machine.run_until(release + ms(501));

	EXPECT_EQ(before, 0xc0) << "the note should be holding at its sustain level";
	return after != 0xff; // 0xff: decay done, fully attenuated
}

// Try every position of the release within one output sample.
int notes_that_hang(int fixes)
{
	int hung = 0;
	for (int position = 0; position * CPU_CYCLE <= SAMPLE + 16 * CPU_CYCLE; position++) {
		chip c(fixes);
		hung += hangs(c, position);
	}
	return hung;
}

TEST(Swp00, ReleaseSplitByASampleUsedToHang)
{
	EXPECT_GT(notes_that_hang(0), 0);
}

TEST(Swp00, ReleaseWorksAtEveryPositionInASample)
{
	EXPECT_EQ(notes_that_hang(1), 0);
}

// The setting belongs to each chip. It used to be one variable for the whole
// process, so the chip built last decided for all of them.
TEST(Swp00, EachChipKeepsItsOwnFixes)
{
	chip fixed(1), plain(0);
	const int position = 264; // the next sample starts between the two writes
	EXPECT_FALSE(hangs(fixed, position));
	EXPECT_TRUE(hangs(plain, position));
}

// The firmware also sends a voice on with a speed that has bit 7 clear: the
// second decay stage of a piano or a bass, and the release of a drum.
TEST(Swp00, AQuieterTargetAfterTheDecayUsedToBeIgnored)
{
	chip c(0);
	EXPECT_TRUE(hangs(c, 0, 0x50));
}

TEST(Swp00, AQuieterTargetAfterTheDecayIsFollowed)
{
	chip c(1);
	EXPECT_FALSE(hangs(c, 0, 0x50));
}

// A finished voice gets the target of its next note before the key-on. Until
// then it must still read as done: the firmware frees a voice that reads as
// decaying and silent.
TEST(Swp00, AFinishedVoiceStaysDoneWhenItsNextTargetArrives)
{
	chip c(1);
	ASSERT_FALSE(hangs(c, 0));
	u8 status = 0;
	c.at(ms(700), [&] { c.set(0x29, 0x02); });
	c.at(ms(702), [&] { status = c.envelope_status(); });
	c.machine.run_until(ms(703));
	EXPECT_EQ(status, 0xff);
}

// The firmware frees a voice whose status reads "attacking, attenuation 0x38
// or more". Read the status at every eighth of a sample for 2 ms after key-on.
std::vector<u8> early_status(int fixes)
{
	std::vector<u8> seen;
	for (int step = 0; step * (SAMPLE / 8) <= 2 * ATTOSECONDS_PER_MILLISECOND; step++) {
		chip c(fixes);
		u8 status = 0;
		c.at(ms(1), [&] { c.note_on(); });
		c.at(ms(1) + attotime(0, step * (SAMPLE / 8)), [&] { status = c.envelope_status(); });
		c.machine.run_until(ms(4));
		seen.push_back(status);
	}
	return seen;
}

bool looks_dead(u8 status) { return (status & 0xc0) == 0 && (status & 0x3f) >= 0x38; }

TEST(Swp00, EarlyAttackUsedToLookDead)
{
	const std::vector<u8> seen = early_status(0);
	EXPECT_GT(std::count_if(seen.begin(), seen.end(), looks_dead), 0);
	EXPECT_LT(seen.back(), 0x38) << "after 2 ms the voice should be attacking and audible";
}

TEST(Swp00, AttackNeverLooksDeadAndNothingElseChanges)
{
	const std::vector<u8> plain = early_status(0), fixed = early_status(2);
	ASSERT_EQ(plain.size(), fixed.size());
	for (std::size_t i = 0; i < plain.size(); i++)
		EXPECT_EQ(fixed[i], looks_dead(plain[i]) ? 0x37 : plain[i]) << "at step " << i;
}

// ---------------------------------------------------------------- MIDI input

// A dummy receiver records every bit the transmitter puts on the line.
TEST(MidiSerial, SendsTenBitFramesAtMidiSpeed)
{
	running_machine machine;
	std::vector<std::pair<attotime, int>> bits;
	midi_serial_tx tx(machine, [&](int level) { bits.emplace_back(machine.time(), level); });
	tx.reset();

	const std::vector<u8> sent = { 0x90, 0x3c, 0x7f, 0x55 };
	const attotime us = attotime::from_usec(1);
	// three bytes at once, as a host burst; a fourth after the line has gone idle
	machine.scheduler().timer_alloc([&](s32) {
		for (int i = 0; i < 3; i++)
			tx.send(sent[i]);
		EXPECT_EQ(tx.pending(), 3u);
	})->adjust(ms(1));
	machine.scheduler().timer_alloc([&](s32) { tx.send(sent[3]); })->adjust(ms(5));
	machine.run_until(ms(10));

	ASSERT_EQ(bits.size(), 40u);
	EXPECT_EQ(tx.pending(), 0u);
	for (std::size_t byte = 0; byte < sent.size(); byte++) {
		const auto *frame = &bits[byte * 10];
		int value = 0;
		for (int bit = 0; bit < 8; bit++)
			value |= frame[1 + bit].second << bit; // least significant bit first
		EXPECT_EQ(frame[0].second, 0) << "start bit";
		EXPECT_EQ(value, sent[byte]);
		EXPECT_EQ(frame[9].second, 1) << "stop bit";
		for (int bit = 1; bit < 10; bit++)
			EXPECT_EQ(frame[bit].first - frame[bit - 1].first, us * 32);
	}
	// The first frame of a burst starts within one bit time of send() (MAME's
	// serial clock: 16 us the very first time, 32 us from then on). Queued bytes
	// follow without a gap.
	EXPECT_EQ(bits[0].first, ms(1) + us * 16);
	EXPECT_EQ(bits[10].first - bits[0].first, us * 320);
	EXPECT_EQ(bits[20].first - bits[10].first, us * 320);
	EXPECT_EQ(bits[30].first, ms(5) + us * 32);
}

// ---------------------------------------------------------------- the stand-in core

TEST(Core, TimersWithTheSameExpiryFireInTheOrderTheyWereSet)
{
	running_machine machine;
	std::string order;
	emu_timer *a = machine.scheduler().timer_alloc([&](s32) { order += 'a'; });
	emu_timer *b = machine.scheduler().timer_alloc([&](s32) { order += 'b'; });
	emu_timer *c = machine.scheduler().timer_alloc([&](s32) { order += 'c'; });
	c->adjust(ms(2));
	b->adjust(ms(1));
	a->adjust(ms(1));
	machine.run_until(ms(3));
	EXPECT_EQ(order, "bac");
	EXPECT_EQ(machine.time(), ms(3));
}

TEST(Core, PeriodicTimerAndTimeInsideCallback)
{
	running_machine machine;
	std::vector<attotime> fired;
	emu_timer *t = machine.scheduler().timer_alloc([&](s32) { fired.push_back(machine.time()); });
	t->adjust(ms(1), 0, ms(2));
	machine.run_until(ms(6));
	EXPECT_EQ(fired, (std::vector<attotime>{ ms(1), ms(3), ms(5) }));
}

// Handlers that record what they were called with.
class probe_device : public device_t, public device_memory_interface {
public:
	probe_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);
	std::string log;

protected:
	void device_start() override {}
	space_config_vector memory_space_config() const override { return { { 0, &m_config } }; }

private:
	void map(address_map &map);
	u8 byte_r(offs_t offset) { log += util::string_format("r8[%x] ", offset); return 0x80 | offset; }
	void byte_w(offs_t offset, u8 data) { log += util::string_format("w8[%x]=%02x ", offset, data); }
	u16 word_r(offs_t offset, u16 mem_mask) { log += util::string_format("r16[%x]&%04x ", offset, mem_mask); return 0x1234; }
	void word_w(offs_t offset, u16 data, u16 mem_mask) { log += util::string_format("w16[%x]=%04x&%04x ", offset, data, mem_mask); }
	void late_w(u8 data) { log += util::string_format("late=%02x ", data); }
	address_space_config m_config;
};

const device_type_impl<probe_device> PROBE("probe", "Probe");

probe_device::probe_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, PROBE, tag, owner, clock),
	device_memory_interface(mconfig, *this),
	m_config("bus", ENDIANNESS_BIG, 16, 16, 0, address_map_constructor(FUNC(probe_device::map), this))
{
}

void probe_device::map(address_map &map)
{
	map(0x1000, 0x1fff).ram();
	map(0x2200, 0x237f).rw(FUNC(probe_device::byte_r), FUNC(probe_device::byte_w)); // a length that is not a power of two
	map(0x2500, 0x2500).select(0x3e).w(FUNC(probe_device::byte_w));                 // one register per voice
	map(0x3000, 0x3003).rw(FUNC(probe_device::word_r), FUNC(probe_device::word_w));
	map(0x2210, 0x2210).w(FUNC(probe_device::late_w));                              // later entries win
	map(0x4000, 0x4003).rw(FUNC(probe_device::byte_r), FUNC(probe_device::byte_w)).umask16(0xff00); // the even bytes of two words
	map(0x4000, 0x4003).w(FUNC(probe_device::late_w)).umask16(0x00ff);                              // and the odd ones
}

TEST(Core, AddressMapOffsetsLanesAndOverrides)
{
	running_machine machine;
	machine_config config(machine);
	probe_device &probe = config.device_add<probe_device>("probe");
	machine.start();
	address_space &space = probe.space();

	// memory is big-endian and unmapped space reads as zero
	space.write_word(0x1000, 0xabcd);
	EXPECT_EQ(space.read_byte(0x1000), 0xab);
	EXPECT_EQ(space.read_byte(0x1001), 0xcd);
	EXPECT_EQ(space.read_word(0x0800), 0);

	// an 8-bit handler gets the byte offset from the entry start, also past 0x80 and 0x100
	EXPECT_EQ(space.read_byte(0x2200 + 0xa5), 0x80 | 0xa5);
	space.write_byte(0x2200 + 0x17e, 0x11);
	// a word access reaches two 8-bit registers, high byte first
	space.write_word(0x2200 + 0x20, 0x2233);
	// the select bits stay in the offset
	space.write_byte(0x2500 + 0x0a, 0x44);
	// 16-bit handlers see words, and bytes with a lane mask
	EXPECT_EQ(space.read_word(0x3002), 0x1234);
	EXPECT_EQ(space.read_byte(0x3001), 0x34);
	space.write_byte(0x3000, 0x55);
	// the later entry replaced the write handler only
	space.write_byte(0x2210, 0x66);
	EXPECT_EQ(space.read_byte(0x2210), 0x80 | 0x10);

	// an 8-bit handler on one half of each word counts in words; the other half is another entry's
	EXPECT_EQ(space.read_byte(0x4002), 0x80 | 1);
	space.write_word(0x4002, 0x7788);

	EXPECT_EQ(probe.log, "r8[a5] w8[17e]=11 w8[20]=22 w8[21]=33 w8[a]=44 r16[1]&ffff r16[0]&00ff w16[0]=5500&ff00 late=66 r8[10] r8[1] w8[1]=77 late=88 ");
}

// The SWP30's memories: little-endian words addressed by word, with ROM regions that repeat.
class wide_device : public device_t, public device_memory_interface {
public:
	wide_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

protected:
	void device_start() override {}
	space_config_vector memory_space_config() const override { return { { 0, &m_config } }; }

private:
	void map(address_map &map)
	{
		map(0x000, 0x0ff).rom().region("data", 0).mirror(0x300);
		map(0x800, 0x80f).rom().region("data", 0x200);
		map(0x1000, 0x10ff).ram();
	}
	address_space_config m_config;
};

const device_type_impl<wide_device> WIDE("wide", "Wide");

wide_device::wide_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, WIDE, tag, owner, clock),
	device_memory_interface(mconfig, *this),
	m_config("wave", ENDIANNESS_LITTLE, 32, 25, -2, address_map_constructor(FUNC(wide_device::map), this))
{
}

TEST(Core, WordAddressedMemoryMirrorsItsRegionsAndReadsUnmappedAsZero)
{
	running_machine machine;
	machine_config config(machine);
	std::vector<u8> data(0x400);
	for (std::size_t i = 0; i < data.size(); i++)
		data[i] = u8(i * 7);
	machine.add_region(":data", data);
	wide_device &wide = config.device_add<wide_device>("wide");
	machine.start();
	address_space &space = wide.space();

	const u32 word5 = u32(data[20]) | u32(data[21]) << 8 | u32(data[22]) << 16 | u32(data[23]) << 24; // word 5, little-endian
	for (offs_t image : { 0x000, 0x100, 0x200, 0x300 })
		EXPECT_EQ(space.read_le<u32>(image + 5), word5) << image;
	EXPECT_EQ(space.read_le<u32>(0x400 + 5), 0u) << "past the mirrors";
	EXPECT_EQ(space.read_le<u32>(0x800), u32(data[0x200]) | u32(data[0x201]) << 8 | u32(data[0x202]) << 16 | u32(data[0x203]) << 24) << "a region offset is in bytes";
	space.write_le<u32>(5, 0xdeadbeef);
	EXPECT_EQ(space.read_le<u32>(5), word5) << "ROM is not written";
	space.write_le<u32>(0x1001, 0xdeadbeef);
	EXPECT_EQ(space.read_le<u32>(0x1001), 0xdeadbeefu);
	EXPECT_EQ(space.read_le<u32>(0x1002), 0u);
}

} // namespace
