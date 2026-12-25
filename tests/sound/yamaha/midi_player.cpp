// license:BSD-3-Clause
#include "midi_player.h"

namespace {

struct parse_error : std::runtime_error {
	using std::runtime_error::runtime_error;
};

u32 be(const u8 *p, int bytes)
{
	u32 v = 0;
	while (bytes--)
		v = (v << 8) | *p++;
	return v;
}

u32 variable(const u8 *&p, const u8 *end)
{
	u32 v = 0;
	for (;;) {
		if (p >= end)
			throw parse_error("Out of bounds error");
		const u8 c = *p++;
		v = (v << 7) | (c & 0x7f);
		if (!(c & 0x80))
			return v;
	}
}

} // namespace

midi_player::midi_player(running_machine &machine, midi_serial_tx &tx) :
	m_machine(machine),
	m_tx(tx)
{
	m_timer = machine.scheduler().timer_alloc([this](s32 param) { update(param); });
	m_current = m_events.end();
}

midi_player::event &midi_player::event_at(u32 tick)
{
	for (auto it = m_events.begin(); it != m_events.end(); ++it) {
		if (it->tick == tick)
			return *it;
		if (it->tick > tick)
			return *m_events.emplace(it, event{ tick, attotime::zero, {} });
	}
	m_events.push_back(event{ tick, attotime::zero, {} });
	return m_events.back();
}

// All events on one tick, from every track, become one burst of bytes.
// Two things here are MAME's own behaviour, kept so that runs stay comparable:
// an F7 "escape" event sends its F7 byte too, and format 2 files (see load).
u32 midi_player::parse_track(const u8 *p, const u8 *end, u32 start_tick)
{
	u32 curtick = start_tick;
	u8 last_type = 0;
	auto byte = [&]() {
		if (p >= end)
			throw parse_error("Out of bounds error");
		return *p++;
	};
	while (p < end) {
		curtick += variable(p, end);
		event &ev = event_at(curtick);

		u8 type = byte();
		if (type & 0x80)
			last_type = type;
		else {
			type = last_type;
			p--;
		}

		const u8 eclass = type >> 4;
		if (eclass != 15) {
			ev.data.push_back(type);
			ev.data.push_back(byte());
			if (eclass != 12 && eclass != 13)
				ev.data.push_back(byte());
		} else if (type != 0xff) {
			const u32 length = variable(p, end);
			if (length > u32(end - p))
				throw parse_error("Out of bounds error");
			ev.data.push_back(type);
			ev.data.insert(ev.data.end(), p, p + length);
			p += length;
		} else {
			const u8 meta = byte();
			const u32 length = variable(p, end);
			if (length > u32(end - p))
				throw parse_error("Out of bounds error");
			if (meta == 0x2f)
				break;
			if (meta == 0x51 && length >= 3) {
				const u32 usec_per_quarter = be(p, 3);
				if (usec_per_quarter != 0)
					ev.time = attotime::from_usec(usec_per_quarter);
			}
			p += length;
		}
	}
	return curtick;
}

void midi_player::load(const std::vector<u8> &file)
{
	m_events.clear();
	const u8 *p = file.data();
	const u8 *const end = p + file.size();
	if (file.size() < 14 || std::memcmp(p, "MThd", 4) || be(p + 4, 4) != 6)
		throw parse_error("Input file is not a MIDI file.");
	const int format = be(p + 8, 2);
	const u32 tracks = be(p + 10, 2);
	const u32 timediv = be(p + 12, 2);
	if (format > 2 || (format == 0 && tracks != 1))
		throw parse_error("Invalid MIDI file header.");
	if ((timediv & 0x8000) || timediv == 0)
		throw parse_error("Unsupported time division.");
	p += 14;

	u32 curtick = 0;
	for (u32 index = 0; index < tracks; index++) {
		if (end - p < 8 || std::memcmp(p, "MTrk", 4))
			throw parse_error("Invalid MIDI track header.");
		const u32 size = be(p + 4, 4);
		p += 8;
		if (size > u32(end - p))
			throw parse_error("Out of bounds error");
		const u32 numticks = parse_track(p, p + size, curtick);
		// As in MAME: numticks is already an absolute tick, so from the third
		// track of a format 2 file on, tracks start too late.
		if (format == 2)
			curtick += numticks;
		p += size;
	}

	// Ticks to time. MAME starts at one second per quarter note until a tempo event.
	u32 lasttick = 0;
	attotime ticktime = attotime::from_usec(1000000) / timediv;
	attotime curtime;
	for (event &ev : m_events) {
		curtime += ticktime * (ev.tick - lasttick);
		lasttick = ev.tick;
		if (!ev.time.is_zero())
			ticktime = ev.time / timediv;
		ev.time = curtime;
	}

	m_current = m_events.begin();
	m_start = std::max(m_machine.time(), attotime(10, 0));
	m_timer->adjust(attotime::zero);
}

void midi_player::update(s32)
{
	if (m_current == m_events.end())
		return;

	attotime curtime = m_timer->expire();
	if (curtime < m_start) {
		m_timer->adjust(std::min(m_start - curtime, attotime(1, 0)));
		return;
	}

	// one burst per call; the timer never sleeps longer than a second
	curtime -= m_start;
	if (curtime >= m_current->time) {
		for (u8 data : m_current->data)
			m_tx.send(data);
		m_bytes_sent += m_current->data.size();
		++m_current;
	}
	if (m_current != m_events.end())
		m_timer->adjust(std::min(m_current->time - curtime, attotime(1, 0)));
}
