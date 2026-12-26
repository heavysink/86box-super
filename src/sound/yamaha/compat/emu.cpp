// license:BSD-3-Clause
//
// Implementation of the stand-in core. The timer list, the CPU time slice and
// the clock arithmetic follow MAME 0.289's schedule.cpp, diexec.cpp and
// device.cpp (Aaron Giles and others, BSD-3-Clause).
#include "emu.h"

namespace compat {
bool g_log = false;
}

// ======================================================================
//  timers
// ======================================================================

bool emu_timer::enable(bool enable) noexcept
{
	const bool old = m_enabled;
	if (old != enable) {
		m_enabled = enable;
		m_scheduler->list_remove(*this);
		m_scheduler->list_insert(*this);
	}
	return old;
}

void emu_timer::adjust(attotime start_delay, s32 param, const attotime &period) noexcept
{
	if (m_scheduler->m_callback_timer == this)
		m_scheduler->m_callback_timer_modified = true;

	m_param = param;
	m_enabled = true;
	if (start_delay.seconds() < 0)
		start_delay = attotime::zero;

	m_start = m_scheduler->time();
	m_expire = m_start + start_delay;
	m_period = period;

	m_scheduler->list_remove(*this);
	m_scheduler->list_insert(*this);

	// A new head timer ends the running time slice early.
	if (this == m_scheduler->first_timer())
		m_scheduler->abort_timeslice();
}

attotime emu_timer::elapsed() const noexcept
{
	return m_scheduler->time() - m_start;
}

attotime emu_timer::remaining() const noexcept
{
	const attotime curtime = m_scheduler->time();
	if (curtime >= m_expire)
		return attotime::zero;
	return m_expire - curtime;
}

// ======================================================================
//  scheduler
// ======================================================================

device_scheduler::device_scheduler(running_machine &machine) : m_machine(machine)
{
	auto never = std::make_unique<emu_timer>();
	never->m_scheduler = this;
	never->m_enabled = true;
	never->m_linked = true;
	m_never = m_timer_list = never.get();
	m_timers.push_back(std::move(never));
}

device_scheduler::~device_scheduler() = default;

attotime device_scheduler::time() const noexcept
{
	// in a timer callback, the time is that timer's expiry
	if (m_callback_timer)
		return m_callback_timer_expire_time;
	return m_executing_device ? m_executing_device->local_time() : m_basetime;
}

emu_timer *device_scheduler::timer_alloc(std::function<void(s32)> callback)
{
	auto timer = std::make_unique<emu_timer>();
	timer->m_scheduler = this;
	timer->m_callback = std::move(callback);
	timer->m_start = time();
	m_timers.push_back(std::move(timer));
	return m_timers.back().get();
}

void device_scheduler::synchronize(std::function<void(s32)> callback, s32 param)
{
	emu_timer *timer = timer_alloc(std::move(callback));
	timer->m_temporary = true;
	timer->adjust(attotime::zero, param);
}

// Active timers are kept in expiry order; equal expiries keep insertion order.
void device_scheduler::list_insert(emu_timer &timer) noexcept
{
	if (timer.m_expire.is_never() || !timer.m_enabled)
		return;
	emu_timer *prev = nullptr;
	emu_timer *cur = m_timer_list;
	while (!(cur->m_expire > timer.m_expire) && cur != m_never) {
		prev = cur;
		cur = cur->m_next;
	}
	timer.m_prev = prev;
	timer.m_next = cur;
	if (prev)
		prev->m_next = &timer;
	else
		m_timer_list = &timer;
	cur->m_prev = &timer;
	timer.m_linked = true;
}

void device_scheduler::list_remove(emu_timer &timer) noexcept
{
	if (!timer.m_linked)
		return;
	if (timer.m_prev)
		timer.m_prev->m_next = timer.m_next;
	else
		m_timer_list = timer.m_next;
	timer.m_next->m_prev = timer.m_prev;
	timer.m_prev = timer.m_next = nullptr;
	timer.m_linked = false;
}

void device_scheduler::abort_timeslice() noexcept
{
	if (m_executing_device)
		m_executing_device->abort_timeslice();
}

// As MAME: take over the suspensions asked for, and put the running devices first.
void device_scheduler::apply_suspend_changes()
{
	u32 changed = m_execute_list.empty() ? 1 : 0;
	for (device_execute_interface *exec : m_cpus) {
		changed |= exec->m_suspend ^ exec->m_nextsuspend;
		exec->m_suspend = exec->m_nextsuspend;
		exec->m_nextsuspend &= ~SUSPEND_REASON_TIMESLICE;
		exec->m_eatcycles = exec->m_nexteatcycles;
	}
	if (!changed) {
		m_suspend_changes_pending = false;
		return;
	}
	m_execute_list = m_cpus;
	std::stable_partition(m_execute_list.begin(), m_execute_list.end(), [](const device_execute_interface *exec) { return exec->m_suspend == 0; });
}

void device_scheduler::timeslice()
{
	// run the CPUs up to the next timer, at most one quantum at a time
	while (m_basetime < m_timer_list->m_expire) {
		attotime target(m_basetime + m_quantum);
		if (m_timer_list->m_expire < target)
			target = m_timer_list->m_expire;

		if (m_suspend_changes_pending)
			apply_suspend_changes();

		for (device_execute_interface *exec : m_execute_list) {
			if ((exec->m_suspend == 0 || exec->m_eatcycles) && target.seconds() >= exec->m_localtime.seconds()) {
				attoseconds_t delta = target.attoseconds() - exec->m_localtime.attoseconds();
				if (delta < 0 && target.seconds() > exec->m_localtime.seconds())
					delta += ATTOSECONDS_PER_SECOND;

				if (exec->m_attoseconds_per_cycle == 0) {
					exec->m_localtime = target;
				} else if (delta >= exec->m_attoseconds_per_cycle) {
					// MAME's own rounding: shift, then divide
					int ran = exec->m_cycles_running = divu_64x32(u64(delta) >> exec->m_divshift, exec->m_divisor);

					if (exec->m_suspend == 0) {
						exec->m_cycles_stolen = 0;
						m_executing_device = exec;
						*exec->m_icountptr = exec->m_cycles_running;
						exec->execute_run();
						ran -= *exec->m_icountptr;
						ran -= exec->m_cycles_stolen;
					}

					exec->m_totalcycles += ran;

					attotime deltatime;
					if (u32(ran) < exec->m_cycles_per_second)
						deltatime = attotime(0, exec->m_attoseconds_per_cycle * ran);
					else {
						u32 remainder;
						s32 secs = divu_64x32_rem(ran, exec->m_cycles_per_second, remainder);
						deltatime = attotime(secs, u64(remainder) * exec->m_attoseconds_per_cycle);
					}
					exec->m_localtime += deltatime;

					// the CPU stopped short of the target: move the target down, but not before the base
					if (exec->m_localtime < target)
						target = std::max(exec->m_localtime, m_basetime);
				}
			}
		}
		m_executing_device = nullptr;
		m_basetime = target;
	}

	execute_timers();
}

void device_scheduler::execute_timers()
{
	while (m_timer_list->m_expire <= m_basetime) {
		emu_timer &timer = *m_timer_list;
		const bool was_enabled = timer.m_enabled;
		if (timer.m_period.is_zero() || timer.m_period.is_never())
			timer.m_enabled = false;

		m_callback_timer_modified = false;
		m_callback_timer = &timer;
		m_callback_timer_expire_time = timer.m_expire;

		if (was_enabled && timer.m_callback)
			timer.m_callback(timer.m_param);

		// reschedule or drop the timer, unless the callback already changed it
		if (!m_callback_timer_modified) {
			if (!timer.m_temporary) {
				timer.m_start = timer.m_expire;
				timer.m_expire += timer.m_period;
				list_remove(timer);
				list_insert(timer);
			} else {
				list_remove(timer);
				auto it = std::find_if(m_timers.begin(), m_timers.end(), [&timer](const auto &t) { return t.get() == &timer; });
				m_timers.erase(it);
			}
		}
	}
	m_callback_timer = nullptr;
}

// ======================================================================
//  machine
// ======================================================================

running_machine::running_machine() : m_scheduler(*this)
{
	m_stop_timer = m_scheduler.timer_alloc([](s32) {});
}

running_machine::~running_machine() = default;

void running_machine::register_device(device_t &device)
{
	m_devices.push_back(&device);
}

void running_machine::unregister_device(device_t &device)
{
	m_devices.erase(std::remove(m_devices.begin(), m_devices.end(), &device), m_devices.end());
}

device_t *running_machine::device(const std::string &fulltag) const
{
	for (device_t *d : m_devices)
		if (fulltag == d->tag())
			return d;
	return nullptr;
}

void running_machine::add_region(const std::string &fulltag, std::vector<u8> data)
{
	m_regions[fulltag] = std::make_unique<memory_region>(std::move(data));
}

memory_region *running_machine::memregion(const std::string &fulltag) const
{
	auto it = m_regions.find(fulltag);
	return it == m_regions.end() ? nullptr : it->second.get();
}

void running_machine::start()
{
	if (m_started)
		throw emu_fatalerror("machine already started");
	for (device_t *d : m_devices) {
		d->device_config_complete();
		for (device_interface *i : d->m_interfaces)
			i->interface_config_complete();
	}
	for (device_t *d : m_devices)
		for (finder_iface *f : d->m_finders)
			f->resolve();
	// memory maps first: device_start() of a CPU takes its address space
	for (device_t *d : m_devices)
		for (device_interface *i : d->m_interfaces)
			if (auto *memory = dynamic_cast<device_memory_interface *>(i))
				memory->build_spaces();
	for (device_t *d : m_devices) {
		for (device_interface *i : d->m_interfaces)
			i->interface_pre_start();
		d->device_start();
		for (device_interface *i : d->m_interfaces)
			i->interface_post_start();
		d->m_started = true;
	}
	m_started = true;
}

void running_machine::reset()
{
	root_device().reset();
}

void running_machine::run_until(const attotime &when)
{
	if (when <= time())
		return;
	m_stop_timer->adjust(when - time());
	while (time() < when)
		m_scheduler.timeslice();
}

// ======================================================================
//  configuration and devices
// ======================================================================

machine_config::~machine_config() = default;

std::pair<const char *, device_t *> machine_config::resolve_owner(const char *tag) const
{
	device_t *owner = m_current;
	const char *basetag = tag;
	while (const char *colon = std::strchr(basetag, ':')) {
		if (!owner)
			throw emu_fatalerror("device tag '%s' has no owner", tag);
		device_t *next = owner->subdevice(std::string_view(basetag, colon - basetag));
		if (!next)
			throw emu_fatalerror("%s: owner of device '%s' not found", owner->tag(), tag);
		owner = next;
		basetag = colon + 1;
	}
	return { basetag, owner };
}

device_t &machine_config::add_device(std::unique_ptr<device_t> device, device_t *owner)
{
	device_t &result = *device;
	if (owner)
		owner->m_children.push_back(std::move(device));
	else if (!m_root)
		m_root = std::move(device);
	else
		throw emu_fatalerror("only one root device is supported");

	// let the new device add its own sub-devices
	device_t *const previous = m_current;
	m_current = &result;
	result.device_add_mconfig(*this);
	m_current = previous;
	return result;
}

device_interface::device_interface(device_t &device) : m_device(device)
{
	device.register_interface(*this);
}

device_t::device_t(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock) :
	m_type(type),
	m_machine_config(mconfig),
	m_owner(owner),
	m_basetag(tag),
	m_clock(clock),
	m_attoseconds_per_clock((clock == 0) ? 0 : HZ_TO_ATTOSECONDS(clock))
{
	if (!owner)
		m_tag = ":";
	else if (owner->m_tag == ":")
		m_tag = ":" + m_basetag;
	else
		m_tag = owner->m_tag + ":" + m_basetag;
	machine().register_device(*this);
}

device_t::~device_t()
{
	m_children.clear();
	machine().unregister_device(*this);
}

// MAME's tag rules: ":" starts at the root, "^" goes up one level.
std::string device_t::subtag(std::string_view tag) const
{
	std::string result;
	if (!tag.empty() && (tag[0] == ':')) {
		tag.remove_prefix(1);
		result.assign(":");
	} else {
		result.assign(m_tag);
		if (result != ":")
			result.append(":");
	}

	std::string_view::size_type caret;
	while ((caret = tag.find('^')) != std::string_view::npos) {
		result.append(tag, 0, caret);
		tag.remove_prefix(caret + 1);

		std::string::size_type len = result.length();
		while ((len > 1) && (result[--len] == ':'))
			result.resize(len);

		if (result != ":") {
			std::string::size_type lastcolon = result.find_last_of(':');
			if (lastcolon != std::string::npos)
				result.resize(lastcolon + 1);
		}
	}

	result.append(tag);

	std::string::size_type len = result.length();
	while ((len > 1) && (result[--len] == ':'))
		result.resize(len);
	return result;
}

device_t *device_t::subdevice(std::string_view tag) const
{
	return machine().device(subtag(tag));
}

memory_region *device_t::memregion(std::string_view tag) const
{
	return machine().memregion(subtag(tag));
}

attotime device_t::clocks_to_attotime(u64 numclocks) const noexcept
{
	if (m_clock == 0)
		return attotime::never;
	else if (numclocks < m_clock)
		return attotime(0, numclocks * m_attoseconds_per_clock);
	else {
		u32 remainder;
		u32 quotient = divu_64x32_rem(numclocks, m_clock, remainder);
		return attotime(quotient, u64(remainder) * u64(m_attoseconds_per_clock));
	}
}

u64 device_t::attotime_to_clocks(const attotime &duration) const noexcept
{
	if (m_clock == 0)
		return 0;
	return mulu_32x32(duration.seconds(), m_clock) + u64(duration.attoseconds()) / u64(m_attoseconds_per_clock);
}

void device_t::reset()
{
	for (device_interface *i : m_interfaces)
		i->interface_pre_reset();
	device_reset();
	for (auto &child : m_children)
		child->reset();
	device_reset_after_children();
	for (device_interface *i : m_interfaces)
		i->interface_post_reset();
}

// ======================================================================
//  CPU execution
// ======================================================================

device_execute_interface::device_execute_interface(const machine_config &mconfig, device_t &device) :
	device_interface(device),
	m_scheduler(mconfig.machine().scheduler())
{
	m_scheduler.add_cpu(this);
}

bool device_execute_interface::executing() const noexcept
{
	return m_scheduler.currently_executing() == this;
}

attotime device_execute_interface::local_time() const noexcept
{
	if (executing()) {
		int cycles = m_cycles_running - *m_icountptr;
		return m_localtime + cycles_to_attotime(cycles);
	}
	return m_localtime;
}

void device_execute_interface::abort_timeslice() noexcept
{
	if (!executing())
		return;
	if (m_icountptr != nullptr && *m_icountptr > 0) {
		m_cycles_stolen += *m_icountptr;
		m_cycles_running -= *m_icountptr;
		*m_icountptr = 0;
	}
}

// As in MAME, a line change takes effect from a zero-delay timer, not at once.
void device_execute_interface::set_input_line(int linenum, int state)
{
	m_scheduler.synchronize([this, linenum, state](s32) { execute_set_input(linenum, state == CLEAR_LINE ? CLEAR_LINE : ASSERT_LINE); });
}

void device_execute_interface::suspend(u32 reason, bool eatcycles)
{
	m_scheduler.m_suspend_changes_pending = true;
	m_nextsuspend |= reason;
	m_nexteatcycles = eatcycles;
	abort_timeslice();
}

void device_execute_interface::resume(u32 reason)
{
	m_scheduler.m_suspend_changes_pending = true;
	m_nextsuspend &= ~reason;
	abort_timeslice();
}

void device_execute_interface::interface_pre_start()
{
	m_cycles_per_second = clocks_to_cycles(device().clock());
	m_attoseconds_per_cycle = HZ_TO_ATTOSECONDS(m_cycles_per_second);

	s64 attos = m_attoseconds_per_cycle;
	m_divshift = 0;
	while (attos >= (s64(1) << 31)) {
		m_divshift++;
		attos >>= 1;
	}
	m_divisor = attos;
}

void device_execute_interface::interface_pre_reset()
{
	m_totalcycles = 0;
	if (device().clock() != 0)
		resume(SUSPEND_ANY_REASON);
}

cpu_device::cpu_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, type, tag, owner, clock),
	device_execute_interface(mconfig, *this),
	device_memory_interface(mconfig, *this)
{
}

// ======================================================================
//  memory
// ======================================================================

device_memory_interface::device_memory_interface(const machine_config &, device_t &device) : device_interface(device) {}

device_memory_interface::~device_memory_interface() = default;

void device_memory_interface::build_spaces()
{
	for (auto [index, config] : memory_space_config()) {
		auto space = std::make_unique<address_space>(device(), *config);

		// the board's map first, then the chip's own registers on top
		if (auto it = m_board_maps.find(index); it != m_board_maps.end()) {
			address_map map(*it->second.device());
			it->second(map);
			space->install(map);
		}
		if (!config->m_internal_map.isnull()) {
			address_map map(*config->m_internal_map.device());
			config->m_internal_map(map);
			space->install(map);
		}
		m_spaces[index] = std::move(space);
	}
}

address_space::address_space(device_t &device, const address_space_config &config) :
	m_device(device),
	m_addrmask(make_bitmask<offs_t>(config.m_addr_width))
{
	if (config.m_addr_shift < 0 && config.m_endianness == ENDIANNESS_LITTLE && config.m_data_width == (8 << -config.m_addr_shift)) {
		m_word_shift = -config.m_addr_shift; // addressed by word: ranges, no pages
		return;
	}
	if (config.m_data_width != 16 || config.m_endianness != ENDIANNESS_BIG || config.m_addr_shift != 0)
		throw emu_fatalerror("%s: only 16-bit big-endian and word-addressed little-endian address spaces are supported", device.tag());
	m_pages.resize((u64(m_addrmask) + 1) >> PAGE_BITS);
	m_handlers.resize(2); // 0 = unmapped, 1 = memory
}

address_space::~address_space() = default;

u8 *address_space::page_memory(page &p)
{
	if (!p.mem) {
		m_memory.push_back(std::make_unique<u8[]>(PAGE_SIZE));
		p.mem = m_memory.back().get();
	}
	return p.mem;
}

address_space::io_page &address_space::page_io(page &p)
{
	if (!p.io) {
		m_io_pages.push_back(std::make_unique<io_page>());
		p.io = m_io_pages.back().get();
		if (p.rmem)
			std::fill(std::begin(p.io->r), std::end(p.io->r), u16(1));
		if (p.wmem)
			std::fill(std::begin(p.io->w), std::end(p.io->w), u16(1));
		p.rmem = p.wmem = nullptr;
	}
	return *p.io;
}

void address_space::install_memory(offs_t start, offs_t end, bool writable, const u8 *init)
{
	for (u64 a = start; a <= end;) {
		page &p = m_pages[a >> PAGE_BITS];
		const u64 last = std::min<u64>(end, a | PAGE_MASK);
		u8 *mem = page_memory(p);
		if (init)
			std::memcpy(mem + (a & PAGE_MASK), init + (a - start), last - a + 1);
		const bool whole = ((a & PAGE_MASK) == 0) && (last == (a | PAGE_MASK));
		if (whole && !p.io) {
			p.rmem = mem;
			p.wmem = writable ? mem : nullptr;
		} else {
			io_page &io = page_io(p);
			for (u64 i = a; i <= last; i++) {
				io.r[i & PAGE_MASK] = 1;
				io.w[i & PAGE_MASK] = writable ? 1 : 0;
			}
		}
		a = last + 1;
	}
}

void address_space::install_handler(offs_t start, offs_t end, const address_map_entry &entry, offs_t entry_start)
{
	const bool wide = bool(entry.m_r16) || bool(entry.m_w16);
	if (wide && (bool(entry.m_r8) || bool(entry.m_w8)))
		throw emu_fatalerror("%s: map entry %x-%x mixes 8-bit and 16-bit handlers", m_device.tag(), start, end);
	if (wide && ((start & 1) || !(end & 1)))
		throw emu_fatalerror("%s: 16-bit handler at %x-%x is not word aligned", m_device.tag(), start, end);
	if (m_handlers.size() >= 0xffff)
		throw emu_fatalerror("%s: too many handlers", m_device.tag());

	const bool lane = entry.m_umask16 != 0xffff; // one byte of each word
	if (lane && (wide || (entry.m_umask16 != 0xff00 && entry.m_umask16 != 0x00ff)))
		throw emu_fatalerror("%s: map entry %x-%x has a byte mask this layer does not know", m_device.tag(), start, end);

	handler h;
	h.base = entry_start;
	h.mask = ~entry.m_mirror; // a handler's offset keeps the select bits, not the mirror bits
	h.shift = lane;
	h.r8 = entry.m_r8;
	h.w8 = entry.m_w8;
	h.r16 = entry.m_r16;
	h.w16 = entry.m_w16;
	const u16 index = u16(m_handlers.size());
	m_handlers.push_back(std::move(h));

	const bool reads = bool(entry.m_r8) || bool(entry.m_r16);
	const bool writes = bool(entry.m_w8) || bool(entry.m_w16);
	for (u64 a = start; a <= end; a++) {
		if (lane && bool(a & 1) != (entry.m_umask16 == 0x00ff))
			continue; // the other byte of the word belongs to another entry
		io_page &io = page_io(m_pages[a >> PAGE_BITS]);
		if (reads)
			io.r[a & PAGE_MASK] = index;
		if (writes)
			io.w[a & PAGE_MASK] = index;
	}
}

void address_space::install_entry(const address_map_entry &entry, offs_t base, offs_t clip_end)
{
	const offs_t start = base + entry.m_start;
	const offs_t end = std::min(base + entry.m_end, clip_end);
	if (start > end)
		return;

	if (entry.m_submap) {
		install(*entry.m_submap, start, end);
		return;
	}

	if (m_word_shift) {
		const std::size_t bytes = (std::size_t(end - start) + 1) << m_word_shift;
		range r { start, end, nullptr, entry.m_ram, entry.m_r64 };
		if (entry.m_select)
			throw emu_fatalerror("%s: a word-addressed space takes no select bits", m_device.tag());
		if (entry.m_region) {
			memory_region *region = entry.m_map.device().memregion(entry.m_region);
			if (!region || u64(entry.m_region_offset) + bytes > region->bytes())
				throw emu_fatalerror("%s: ROM region '%s' is missing or too small", entry.m_map.device().tag(), entry.m_region);
			r.mem = region->base() + entry.m_region_offset;
		} else if (entry.m_ram) {
			m_memory.push_back(std::make_unique<u8[]>(bytes));
			r.mem = m_memory.back().get();
		} else if (!entry.m_r64)
			throw emu_fatalerror("%s: a word-addressed range needs memory or a 64-bit read handler", m_device.tag());
		// later entries replace earlier ones; every combination of the mirror bits is another image
		offs_t image = 0;
		do {
			range copy = r;
			copy.start = (start | image) & m_addrmask;
			copy.end = (end | image) & m_addrmask;
			m_ranges.insert(m_ranges.begin(), std::move(copy));
			image = (image - entry.m_mirror) & entry.m_mirror;
		} while (image != 0);
		return;
	}

	const u8 *init = nullptr;
	if (entry.m_region) {
		memory_region *region = entry.m_map.device().memregion(entry.m_region);
		if (!region || u64(entry.m_region_offset) + (end - start) >= region->bytes())
			throw emu_fatalerror("%s: ROM region '%s' is missing or too small", entry.m_map.device().tag(), entry.m_region);
		init = region->base() + entry.m_region_offset;
	}

	// every combination of the mirror and select bits is another image of the entry
	const offs_t bits = entry.m_mirror | entry.m_select;
	offs_t image = 0;
	do {
		if (entry.m_ram || entry.m_rom)
			install_memory((start | image) & m_addrmask, (end | image) & m_addrmask, entry.m_ram, init);
		else
			install_handler((start | image) & m_addrmask, (end | image) & m_addrmask, entry, start);
		image = (image - bits) & bits;
	} while (image != 0);
}

// Later entries replace earlier ones, as in MAME.
void address_space::install(const address_map &map, offs_t base, offs_t clip_end)
{
	for (const auto &entry : map.m_entries)
		install_entry(*entry, base, clip_end);
}

void address_space::set_read_tap(offs_t lo, offs_t hi, std::function<void(offs_t, u8)> tap)
{
	m_rtap_lo = lo;
	m_rtap_hi = hi;
	m_rtap = std::move(tap);
}

u8 address_space::io_read_byte(io_page &io, offs_t address)
{
	const u16 index = io.r[address & PAGE_MASK];
	if (index == 1)
		return m_pages[address >> PAGE_BITS].mem[address & PAGE_MASK];
	if (index == 0) {
		if (compat::g_log)
			compat::log_printf("%s: unmapped read %06x\n", m_device.tag(), address);
		return 0;
	}

	const handler &h = m_handlers[index];
	u8 data;
	if (h.r8)
		data = h.r8(((address & h.mask) - h.base) >> h.shift);
	else {
		// big-endian: the even address is the high byte
		const u16 word = h.r16(((address & ~1 & h.mask) - h.base) >> 1, (address & 1) ? 0x00ff : 0xff00);
		data = (address & 1) ? word : word >> 8;
	}
	if (m_rtap && address >= m_rtap_lo && address <= m_rtap_hi)
		m_rtap(address, data);
	return data;
}

u16 address_space::io_read_word(io_page &io, offs_t address)
{
	const u16 index = io.r[address & PAGE_MASK];
	if (index >= 2 && index == io.r[(address + 1) & PAGE_MASK] && m_handlers[index].r16) {
		const handler &h = m_handlers[index];
		const u16 data = h.r16(((address & h.mask) - h.base) >> 1, 0xffff);
		if (m_rtap && address >= m_rtap_lo && address <= m_rtap_hi) {
			m_rtap(address, data >> 8);
			m_rtap(address + 1, data);
		}
		return data;
	}
	const u8 high = io_read_byte(io, address);
	return (high << 8) | io_read_byte(io, address + 1);
}

void address_space::io_write_byte(io_page &io, offs_t address, u8 data)
{
	const u16 index = io.w[address & PAGE_MASK];
	if (index == 1) {
		m_pages[address >> PAGE_BITS].mem[address & PAGE_MASK] = data;
		return;
	}
	if (index == 0) {
		if (compat::g_log)
			compat::log_printf("%s: unmapped write %06x = %02x\n", m_device.tag(), address, data);
		return;
	}

	const handler &h = m_handlers[index];
	if (h.w8)
		h.w8(((address & h.mask) - h.base) >> h.shift, data);
	else
		h.w16(((address & ~1 & h.mask) - h.base) >> 1, (address & 1) ? data : data << 8, (address & 1) ? 0x00ff : 0xff00);
}

void address_space::io_write_word(io_page &io, offs_t address, u16 data)
{
	const u16 index = io.w[address & PAGE_MASK];
	if (index >= 2 && index == io.w[(address + 1) & PAGE_MASK] && m_handlers[index].w16) {
		const handler &h = m_handlers[index];
		h.w16(((address & h.mask) - h.base) >> 1, data, 0xffff);
		return;
	}
	io_write_byte(io, address, data >> 8);
	io_write_byte(io, address + 1, data);
}

// ======================================================================
//  sound
// ======================================================================

device_sound_interface::device_sound_interface(const machine_config &, device_t &device) : device_interface(device) {}

sound_stream *device_sound_interface::stream_alloc(int, int outputs, int sample_rate, int flags)
{
	m_streams.push_back(std::make_unique<sound_stream>(*this, device().machine(), outputs, sample_rate, (flags & STREAM_SYNCHRONOUS) != 0));
	return m_streams.back().get();
}

sound_stream::sound_stream(device_sound_interface &owner, running_machine &machine, int outputs, u32 sample_rate, bool synchronous) :
	m_owner(owner),
	m_machine(machine),
	m_sample_rate(sample_rate),
	m_buffer(outputs)
{
	if (synchronous) {
		m_sync_timer = machine.scheduler().timer_alloc([this](s32) {
			update();
			reprime_sync_timer();
		});
		reprime_sync_timer();
	}
}

// MAME's sound_stream::reprime_sync_timer: the next sample not yet written, 1 ns after it begins.
void sound_stream::reprime_sync_timer()
{
	const attotime next(m_write_sample / m_sample_rate, muldivupu_64(m_write_sample % m_sample_rate, ATTOSECONDS_PER_SECOND, m_sample_rate) + ATTOSECONDS_PER_NANOSECOND);
	m_sync_timer->adjust(next - m_machine.time());
}

void sound_stream::update()
{
	const attotime now = m_machine.time();
	if (m_in_update || now.is_zero())
		return;

	// the sample that contains "now" is included, hence the +1
	const u64 index = u64(now.seconds()) * m_sample_rate + muldivu_64(now.attoseconds(), m_sample_rate, ATTOSECONDS_PER_SECOND);
	const s64 count = s64(index - m_write_sample) + 1;
	if (count <= 0)
		return;

	m_in_update = true;
	m_samples_to_update = int(count);
	for (auto &channel : m_buffer)
		channel.resize(m_pending + count);
	m_owner.sound_stream_update(*this);
	m_pending += count;
	m_write_sample += count;
	m_samples_to_update = 0;
	m_in_update = false;
}
