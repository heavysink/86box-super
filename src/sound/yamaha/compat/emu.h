// license:BSD-3-Clause
//
// Stand-in for MAME's "emu.h": the parts of MAME's core that the imported
// H8 CPU and Yamaha sound chip files use, so those files compile unchanged.
//
// It follows MAME's behaviour where timing depends on it (time arithmetic,
// timer order, CPU time slices, when a sound stream is brought up to date).
// It has no save states, no debugger and no input ports.
#ifndef COMPAT_EMU_H
#define COMPAT_EMU_H

#pragma once

#include "emucore.h"
#include "attotime.h"

#include <map>
#include <new>
#include <optional>
#include <sstream>
#include <tuple>

class address_map;
class address_space;
class device_execute_interface;
class device_interface;
class device_scheduler;
class device_t;
class machine_config;
class running_machine;
class sound_stream;
class screen_device;
class validity_checker;
struct tiny_rom_entry {};

// ======================================================================
//  constants
// ======================================================================

enum line_state { CLEAR_LINE = 0, ASSERT_LINE, HOLD_LINE };

enum {
	MAX_INPUT_LINES = 64 + 3,
	INPUT_LINE_IRQ0 = 0, INPUT_LINE_IRQ1, INPUT_LINE_IRQ2, INPUT_LINE_IRQ3, INPUT_LINE_IRQ4,
	INPUT_LINE_IRQ5, INPUT_LINE_IRQ6, INPUT_LINE_IRQ7, INPUT_LINE_IRQ8, INPUT_LINE_IRQ9,
	INPUT_LINE_NMI = MAX_INPUT_LINES - 3,
	INPUT_LINE_RESET = MAX_INPUT_LINES - 2,
	INPUT_LINE_HALT = MAX_INPUT_LINES - 1
};

constexpr u32 SUSPEND_REASON_HALT = 0x0001;
constexpr u32 SUSPEND_REASON_RESET = 0x0002;
constexpr u32 SUSPEND_REASON_SPIN = 0x0004;
constexpr u32 SUSPEND_REASON_TRIGGER = 0x0008;
constexpr u32 SUSPEND_REASON_DISABLE = 0x0010;
constexpr u32 SUSPEND_REASON_TIMESLICE = 0x0020;
constexpr u32 SUSPEND_REASON_CLOCK = 0x0040;
constexpr u32 SUSPEND_ANY_REASON = ~u32(0);

enum { STATE_GENPC = -1, STATE_GENPCBASE = -2, STATE_GENFLAGS = -3 };
enum { AS_PROGRAM = 0, AS_DATA = 1, AS_IO = 2, AS_OPCODES = 3 };

#define DEVICE_SELF ""
#define DEVICE_SELF_OWNER "^"

#define TIMER_CALLBACK_MEMBER(name) void name(s32 param)

// A device's own ROM list. The host hands ROM images over as regions
// (running_machine::add_region), so the lists are read past.
#define ROM_START(name) static const tiny_rom_entry rom_##name[] = {
#define ROM_END {} };
#define ROM_NAME(name) rom_##name
#define ROM_REGION(...)
#define ROM_REGION16_LE(...)
#define ROM_LOAD(...)
#define ROMX_LOAD(...)
#define ROM_DEFAULT_BIOS(...)
#define ROM_SYSTEM_BIOS(...)

// ======================================================================
//  timers and the scheduler (after MAME's schedule.cpp)
// ======================================================================

class emu_timer {
	friend class device_scheduler;

public:
	bool enable(bool enable = true) noexcept;
	void adjust(attotime start_delay, s32 param = 0, const attotime &period = attotime::never) noexcept;
	void reset(const attotime &duration = attotime::never) noexcept { adjust(duration, m_param, m_period); }
	bool enabled() const noexcept { return m_enabled; }
	s32 param() const noexcept { return m_param; }
	void set_param(s32 param) noexcept { m_param = param; }
	attotime start() const noexcept { return m_start; }
	attotime expire() const noexcept { return m_expire; }
	attotime period() const noexcept { return m_period; }
	attotime elapsed() const noexcept;
	attotime remaining() const noexcept;

private:
	device_scheduler *m_scheduler = nullptr;
	std::function<void(s32)> m_callback;
	emu_timer *m_next = nullptr; // active list, ordered by expiry
	emu_timer *m_prev = nullptr;
	s32 m_param = 0;
	bool m_enabled = false;
	bool m_temporary = false;
	bool m_linked = false;
	attotime m_period = attotime::never;
	attotime m_start = attotime::zero;
	attotime m_expire = attotime::never;
};

class device_scheduler {
	friend class emu_timer;
	friend class device_execute_interface;

public:
	device_scheduler();
	~device_scheduler();

	attotime time() const noexcept;
	emu_timer *timer_alloc(std::function<void(s32)> callback);
	void synchronize(std::function<void(s32)> callback, s32 param = 0); // one-shot, zero delay
	emu_timer *first_timer() const noexcept { return m_timer_list; }
	device_execute_interface *currently_executing() const noexcept { return m_executing_device; }

	void add_cpu(device_execute_interface *exec) { m_cpus.push_back(exec); } // in the order of the device tree
	void set_quantum(const attotime &quantum) { m_quantum = quantum; }
	void timeslice();
	void abort_timeslice() noexcept;

private:
	void list_insert(emu_timer &timer) noexcept;
	void list_remove(emu_timer &timer) noexcept;
	void execute_timers();

	void apply_suspend_changes();

	std::vector<device_execute_interface *> m_cpus;         // every executing device
	std::vector<device_execute_interface *> m_execute_list; // the running ones first, as MAME orders them
	bool m_suspend_changes_pending = true;
	device_execute_interface *m_executing_device = nullptr;
	attotime m_basetime = attotime::zero;
	attotime m_quantum = attotime::from_hz(60);
	emu_timer *m_timer_list = nullptr;
	emu_timer *m_callback_timer = nullptr;
	bool m_callback_timer_modified = false;
	attotime m_callback_timer_expire_time = attotime::zero;
	std::vector<std::unique_ptr<emu_timer>> m_timers;
	emu_timer *m_never = nullptr; // sentinel, keeps the list non-empty
};

// ======================================================================
//  machine and configuration
// ======================================================================

class memory_region {
public:
	memory_region(std::vector<u8> data) : m_data(std::move(data)) {}
	u8 *base() { return m_data.data(); }
	u32 bytes() const { return u32(m_data.size()); }
	const char *name() const { return ""; }
	u16 &as_u16(offs_t offset = 0) { return reinterpret_cast<u16 *>(m_data.data())[offset]; }

private:
	std::vector<u8> m_data;
};

class running_machine {
public:
	running_machine();
	~running_machine();

	attotime time() const noexcept { return m_scheduler.time(); }
	device_scheduler &scheduler() noexcept { return m_scheduler; }
	bool side_effects_disabled() const noexcept { return false; }
	const char *describe_context() const noexcept { return ""; }
	u32 rand() noexcept // MAME's generator and seed: a device's noise is the same as there
	{
		m_rand_seed = 1664525 * m_rand_seed + 1013904223;
		return (m_rand_seed >> 16) | (m_rand_seed << 16);
	}

	// device registry
	void register_device(device_t &device);
	void unregister_device(device_t &device);
	device_t *device(const std::string &fulltag) const;
	device_t &root_device() const { return *m_devices.front(); }

	// ROM regions, by full tag (for example ":cpu")
	void add_region(const std::string &fulltag, std::vector<u8> data);
	memory_region *memregion(const std::string &fulltag) const;

	// lifecycle
	void start(); // after the device tree is built
	void reset(); // power-on reset, at the current time
	void run_until(const attotime &when);

private:
	device_scheduler m_scheduler;
	std::vector<device_t *> m_devices; // creation order
	std::map<std::string, std::unique_ptr<memory_region>> m_regions;
	emu_timer *m_stop_timer = nullptr;
	u32 m_rand_seed = 0x9d14abd7;
	bool m_started = false;
};

struct device_type_base {
	const char *shortname;
	const char *fullname;
};
using device_type = const device_type_base &;

class machine_config {
public:
	explicit machine_config(running_machine &machine) : m_machine(machine) {}
	~machine_config();
	running_machine &machine() const noexcept { return m_machine; }
	device_t &current_device() const { return *m_current; }

	template <typename T, typename... P> T &device_add(const char *tag, P &&...args);

private:
	std::pair<const char *, device_t *> resolve_owner(const char *tag) const;
	device_t &add_device(std::unique_ptr<device_t> device, device_t *owner);

	running_machine &m_machine;
	device_t *m_current = nullptr;
	std::unique_ptr<device_t> m_root;
};

// ======================================================================
//  devices
// ======================================================================

class finder_iface {
public:
	virtual void resolve() = 0;

protected:
	~finder_iface() = default;
};

class device_interface {
public:
	device_interface(device_t &device);
	virtual ~device_interface() = default;
	device_t &device() const noexcept { return m_device; }

	virtual void interface_config_complete() {}
	virtual void interface_pre_start() {}
	virtual void interface_post_start() {}
	virtual void interface_pre_reset() {}
	virtual void interface_post_reset() {}

private:
	device_t &m_device;
};

class device_t {
	friend class machine_config;
	friend class running_machine;

public:
	device_t(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);
	virtual ~device_t();
	device_t(const device_t &) = delete;
	device_t &operator=(const device_t &) = delete;

	running_machine &machine() const noexcept { return m_machine_config.machine(); }
	const machine_config &mconfig() const noexcept { return m_machine_config; }
	const char *tag() const noexcept { return m_tag.c_str(); }
	const char *basetag() const noexcept { return m_basetag.c_str(); }
	const char *name() const noexcept { return m_type.fullname; }
	const char *shortname() const noexcept { return m_type.shortname; }
	device_t *owner() const noexcept { return m_owner; }
	u32 clock() const noexcept { return m_clock; }
	bool started() const noexcept { return m_started; }

	std::string subtag(std::string_view tag) const;
	device_t *subdevice(std::string_view tag) const;
	template <class T> T *subdevice(std::string_view tag) const { return dynamic_cast<T *>(subdevice(tag)); }
	memory_region *memregion(std::string_view tag) const;

	attotime clocks_to_attotime(u64 clocks) const noexcept;
	u64 attotime_to_clocks(const attotime &duration) const noexcept;

	void reset();

	template <typename... A> void save_item(A &&...) {}
	template <typename... A> void save_pointer(A &&...) {}
	void logerror_sink(int) const {}
	template <typename F, typename... A> void logerror_fn(F &&format, A &&...args) const
	{
		if (compat::g_log)
			compat::log_printf(util::fmt_arg(format), std::forward<A>(args)...);
	}
	const std::vector<std::unique_ptr<device_t>> &subdevices() const { return m_children; }

	template <typename T, typename O> emu_timer *timer_alloc(void (T::*callback)(s32), const char *, O *object)
	{
		T *self = static_cast<T *>(object);
		return machine().scheduler().timer_alloc([self, callback](s32 param) { (self->*callback)(param); });
	}

	void register_finder(finder_iface &finder) { m_finders.push_back(&finder); }
	void register_interface(device_interface &intf) { m_interfaces.push_back(&intf); }

protected:
	virtual void device_add_mconfig(machine_config &) {}
	virtual void device_config_complete() {}
	virtual void device_start() = 0;
	virtual void device_reset() {}
	virtual void device_reset_after_children() {}
	virtual void device_clock_changed() {}
	virtual void device_validity_check(validity_checker &) const {}
	virtual const tiny_rom_entry *device_rom_region() const { return nullptr; }

private:
	device_type m_type;
	const machine_config &m_machine_config;
	device_t *m_owner;
	std::string m_basetag;
	std::string m_tag;
	u32 m_clock;
	attoseconds_t m_attoseconds_per_clock;
	bool m_started = false;
	std::vector<std::unique_ptr<device_t>> m_children;
	std::vector<finder_iface *> m_finders;
	std::vector<device_interface *> m_interfaces;
};

template <typename T, typename... P> T &machine_config::device_add(const char *tag, P &&...args)
{
	auto [basetag, owner] = resolve_owner(tag);
	// MAME zero-fills a device's memory before constructing it, and device code relies on that.
	void *const memory = ::operator new(sizeof(T));
	std::memset(memory, 0, sizeof(T));
	T *result;
	try {
		result = new (memory) T(*this, basetag, owner, std::forward<P>(args)...);
	} catch (...) {
		::operator delete(memory);
		throw;
	}
	add_device(std::unique_ptr<device_t>(result), owner);
	return *result;
}

// All devices of one class below (and including) a device, in tree order.
template <class T> class device_type_enumerator {
public:
	explicit device_type_enumerator(device_t &root) { collect(root); }
	struct iterator {
		typename std::vector<T *>::const_iterator it;
		T &operator*() const { return **it; }
		iterator &operator++() { ++it; return *this; }
		bool operator!=(const iterator &other) const { return it != other.it; }
	};
	iterator begin() const { return { m_found.begin() }; }
	iterator end() const { return { m_found.end() }; }

private:
	void collect(device_t &device)
	{
		if (T *match = dynamic_cast<T *>(&device))
			m_found.push_back(match);
		for (const auto &child : device.subdevices())
			collect(*child);
	}
	std::vector<T *> m_found;
};

// ---------------------------------------------------------------- finders

struct finder_base {
	static constexpr char DUMMY_TAG[17] = "finder_dummy_tag";
};

class finder_common : public finder_iface {
public:
	std::pair<device_t &, const char *> finder_target() const { return { *m_base, m_tag }; }

protected:
	finder_common(device_t &base, const char *tag) : m_base(&base), m_tag(tag) { base.register_finder(*this); }
	~finder_common() = default;
	device_t *m_base;
	const char *m_tag;
};

template <class T, bool Required> class device_finder final : public finder_common {
public:
	device_finder(device_t &base, const char *tag) : finder_common(base, tag) {}

	T *target() const { return m_target; }
	T *operator->() const { return m_target; }
	T &operator*() const { return *m_target; }
	operator T *() const { return m_target; }
	bool found() const { return m_target != nullptr; }
	T *lookup()
	{
		if (!m_target)
			m_target = find();
		return m_target;
	}

	// A device, another finder, or a tag relative to the device being configured.
	template <typename U> void set_tag(U &&arg)
	{
		using B = std::remove_cvref_t<U>;
		if constexpr (std::is_base_of_v<finder_common, B>) {
			std::tie(m_base, m_tag) = std::pair<device_t *, const char *>(&arg.finder_target().first, arg.finder_target().second);
			m_target = arg.target() ? dynamic_cast<T *>(arg.target()) : nullptr;
		} else if constexpr (std::is_convertible_v<B *, T *>) {
			m_target = &arg;
		} else {
			m_base = &m_base->mconfig().current_device();
			m_tag = arg;
			m_target = nullptr;
		}
	}
	void set_tag(device_t &base, const char *tag)
	{
		m_base = &base;
		m_tag = tag;
		m_target = nullptr;
	}
	device_finder &operator=(T &device)
	{
		m_target = &device;
		return *this;
	}

	void resolve() override
	{
		if (!m_target)
			m_target = find();
		if (Required && !m_target)
			throw emu_fatalerror("%s: required device '%s' not found", m_base->tag(), m_tag);
	}

private:
	T *find() const { return (m_tag == finder_base::DUMMY_TAG) ? nullptr : dynamic_cast<T *>(m_base->subdevice(m_tag)); }
	T *m_target = nullptr;
};

template <class T> using required_device = device_finder<T, true>;
template <class T> using optional_device = device_finder<T, false>;

template <class T, unsigned N, bool Required> class device_array_finder {
public:
	device_array_finder(device_t &base, const char *format, unsigned start)
	{
		for (unsigned i = 0; i < N; i++) {
			m_tags[i] = util::string_format(format, start + i);
			m_finders[i] = std::make_unique<device_finder<T, Required>>(base, m_tags[i].c_str());
		}
	}
	device_finder<T, Required> &operator[](unsigned index) { return *m_finders[index]; }
	const device_finder<T, Required> &operator[](unsigned index) const { return *m_finders[index]; }
	constexpr unsigned size() const { return N; }

private:
	std::array<std::string, N> m_tags;
	std::array<std::unique_ptr<device_finder<T, Required>>, N> m_finders;
};

template <class T, unsigned N> using required_device_array = device_array_finder<T, N, true>;
template <class T, unsigned N> using optional_device_array = device_array_finder<T, N, false>;

// Named memory shares are not supported yet: an optional one is never found.
template <class T> class optional_shared_ptr {
public:
	optional_shared_ptr(device_t &, const char *) {}
	bool found() const { return false; }
	T *target() const { return nullptr; }
	operator T *() const { return nullptr; }
	T &operator[](int index) const { return target()[index]; }
	size_t bytes() const { return 0; }
	size_t length() const { return 0; }
};

// A ROM region that may be absent, looked up when it is first used.
template <class T> class optional_region_ptr {
public:
	optional_region_ptr(device_t &device, const char *tag) : m_device(device), m_tag(tag) {}
	bool found() const { return m_device.memregion(m_tag) != nullptr; }
	operator T *() const { return target(); }
	T &operator[](int index) const { return target()[index]; }
	T *target() const
	{
		if (!m_target) {
			memory_region *region = m_device.memregion(m_tag);
			if (!region)
				throw emu_fatalerror("%s: ROM region '%s' is missing", m_device.tag(), m_tag);
			m_target = reinterpret_cast<T *>(region->base());
		}
		return m_target;
	}

private:
	device_t &m_device;
	const char *m_tag;
	mutable T *m_target = nullptr;
};
template <class T> using required_region_ptr = optional_region_ptr<T>; // missing: an error at first use

// ---------------------------------------------------------------- display

// MAME's LCD controller can draw itself into a bitmap for a screen. Nothing
// here has a screen: its render() gives the dots. These let it compile.
class rectangle {};

class bitmap_ind16 {
public:
	u16 &pix(s32, s32) { return m_unused; }
	void fill(u16, const rectangle &) {}

private:
	u16 m_unused = 0;
};

template <typename Signature> class device_delegate;
template <typename R, typename... P> class device_delegate<R(P...)> {
public:
	explicit device_delegate(device_t &) {}
	template <typename... A> void set(A &&...) {}
	void resolve() {}
	bool isnull() const { return true; }
	R operator()(P...) const { return R(); }
};

template <typename... A> void osd_printf_error(A &&...) {}

// ---------------------------------------------------------------- callbacks

namespace compat {

template <typename F> struct memfn_traits;
template <typename C, typename R, typename... P> struct memfn_traits<R (C::*)(P...)> {
	using cls = C;
	using ret = R;
	using args = std::tuple<P...>;
	static constexpr std::size_t count = sizeof...(P);
};
template <typename C, typename R, typename... P> struct memfn_traits<R (C::*)(P...) const> : memfn_traits<R (C::*)(P...)> {};

// Resolve "a device, or a finder for one" to the object a handler is called on.
template <typename C, typename D> C *handler_object(D &&dev)
{
	using B = std::remove_cvref_t<D>;
	if constexpr (std::is_base_of_v<finder_common, B>) {
		auto *t = dev.lookup();
		if (!t)
			throw emu_fatalerror("%s: handler device '%s' not found", dev.finder_target().first.tag(), dev.finder_target().second);
		return dynamic_cast<C *>(t);
	} else if constexpr (std::is_pointer_v<B>) {
		return dynamic_cast<C *>(dev);
	} else {
		return dynamic_cast<C *>(&dev);
	}
}

} // namespace compat

template <typename T> class devcb_read {
public:
	using fn_t = std::function<T(offs_t, T)>;

	devcb_read() = default;
	explicit devcb_read(device_t &, T def = 0) : m_default(def) {}

	class binder {
	public:
		explicit binder(devcb_read &target) : m_target(target) {}
		template <typename F> binder &set(F &&func)
		{
			if constexpr (std::is_invocable_v<F &, offs_t, T>)
				m_target.m_fn = std::forward<F>(func);
			else if constexpr (std::is_invocable_v<F &, offs_t>)
				m_target.m_fn = [f = std::forward<F>(func)](offs_t offset, T) mutable { return T(f(offset)); };
			else
				m_target.m_fn = [f = std::forward<F>(func)](offs_t, T) mutable { return T(f()); };
			return *this;
		}
		template <typename D, typename M> binder &set(D &&dev, M memfn, const char *)
		{
			auto *obj = compat::handler_object<typename compat::memfn_traits<M>::cls>(std::forward<D>(dev));
			return set([obj, memfn](offs_t offset, T mask) {
				if constexpr (compat::memfn_traits<M>::count == 0)
					return T((obj->*memfn)());
				else if constexpr (compat::memfn_traits<M>::count == 1)
					return T((obj->*memfn)(offset));
				else
					return T((obj->*memfn)(offset, mask));
			});
		}
		binder &set_constant(T value)
		{
			m_target.m_fn = [value](offs_t, T) { return value; };
			return *this;
		}

	private:
		devcb_read &m_target;
	};

	binder bind() { return binder(*this); }
	T operator()(offs_t offset = 0, T mem_mask = T(~T(0))) { return m_fn ? m_fn(offset, mem_mask) : m_default; }
	bool isunset() const { return !m_fn; }

	template <unsigned N> class array {
	public:
		explicit array(device_t &, T def = 0)
		{
			for (auto &e : m_elements)
				e.m_default = def;
		}
		devcb_read &operator[](unsigned index) { return m_elements[index]; }
		constexpr unsigned size() const { return N; }

	private:
		std::array<devcb_read, N> m_elements;
	};

private:
	fn_t m_fn;
	T m_default = 0;
};

template <typename T> class devcb_write {
public:
	using fn_t = std::function<void(offs_t, T, T)>;

	devcb_write() = default;
	explicit devcb_write(device_t &) {}

	class binder {
	public:
		explicit binder(devcb_write &target) : m_target(target) {}
		template <typename F> binder &set(F &&func)
		{
			if constexpr (std::is_invocable_v<F &, offs_t, T, T>)
				m_target.m_fn = std::forward<F>(func);
			else if constexpr (std::is_invocable_v<F &, offs_t, T>)
				m_target.m_fn = [f = std::forward<F>(func)](offs_t offset, T data, T) mutable { f(offset, data); };
			else
				m_target.m_fn = [f = std::forward<F>(func)](offs_t, T data, T) mutable { f(data); };
			return *this;
		}
		template <typename D, typename M> binder &set(D &&dev, M memfn, const char *)
		{
			auto *obj = compat::handler_object<typename compat::memfn_traits<M>::cls>(std::forward<D>(dev));
			return set([obj, memfn](offs_t offset, T data, T mask) {
				if constexpr (compat::memfn_traits<M>::count == 1)
					(obj->*memfn)(data);
				else if constexpr (compat::memfn_traits<M>::count == 2)
					(obj->*memfn)(offset, data);
				else
					(obj->*memfn)(offset, data, mask);
			});
		}
		binder &set_nop()
		{
			m_target.m_fn = nullptr;
			return *this;
		}

	private:
		devcb_write &m_target;
	};

	binder bind() { return binder(*this); }
	void operator()(offs_t offset, T data, T mem_mask = T(~T(0)))
	{
		if (m_fn)
			m_fn(offset, data, mem_mask);
	}
	void operator()(T data) { (*this)(0, data); }
	bool isunset() const { return !m_fn; }

	template <unsigned N> class array {
	public:
		explicit array(device_t &) {}
		devcb_write &operator[](unsigned index) { return m_elements[index]; }
		constexpr unsigned size() const { return N; }

	private:
		std::array<devcb_write, N> m_elements;
	};

private:
	fn_t m_fn;
};

using devcb_read8 = devcb_read<u8>;
using devcb_read16 = devcb_read<u16>;
using devcb_write8 = devcb_write<u8>;
using devcb_write16 = devcb_write<u16>;
using devcb_write_line = devcb_write<int>;
using devcb_read_line = devcb_read<int>;

// ---------------------------------------------------------------- device types

template <class T> struct device_type_impl : device_type_base {
	constexpr device_type_impl(const char *s, const char *f) : device_type_base{ s, f } {}

	// Create under the device being configured, through its finder.
	template <typename U, bool R, typename... P> T &operator()(machine_config &config, device_finder<U, R> &finder, P &&...args) const
	{
		T &result = config.device_add<T>(finder.finder_target().second, std::forward<P>(args)...);
		finder = result;
		return result;
	}
	template <typename... P> T &operator()(machine_config &config, const char *tag, P &&...args) const
	{
		return config.device_add<T>(tag, std::forward<P>(args)...);
	}
};

#define DECLARE_DEVICE_TYPE(Type, Class) \
	class Class; \
	extern const device_type_impl<Class> Type;
#define DEFINE_DEVICE_TYPE(Type, Class, ShortName, FullName) const device_type_impl<Class> Type(ShortName, FullName);

// ======================================================================
//  memory: a 16-bit big-endian bus with 8- and 16-bit handlers
// ======================================================================

namespace compat {

using read8_fn = std::function<u8(offs_t)>;
using write8_fn = std::function<void(offs_t, u8)>;
using read16_fn = std::function<u16(offs_t, u16)>;
using read64_fn = std::function<u64(offs_t)>;
using write16_fn = std::function<void(offs_t, u16, u16)>;

// What MAME's memory_access<>::cache and ::specific give a device.
template <int DataWidth, endianness_t Endian> class space_access;

// 8-bit data, little-endian words: a flat ROM (the SWP00 wave ROM).
template <> class space_access<0, ENDIANNESS_LITTLE> {
public:
	void set(const u8 *base, offs_t mask)
	{
		m_base = base;
		m_mask = mask;
	}
	u8 read_byte(offs_t address) const { return m_base[address & m_mask]; }
	u16 read_word(offs_t address) const { return read_byte(address) | (read_byte(address + 1) << 8); }

private:
	const u8 *m_base = nullptr;
	offs_t m_mask = 0;
};

// Words of 2, 4 or 8 bytes, little-endian, addressed by word: the SWP30's memories.
template <int DataWidth> class space_access<DataWidth, ENDIANNESS_LITTLE> {
public:
	void set(address_space *space) { m_space = space; }
	inline u16 read_word(offs_t address);
	inline u32 read_dword(offs_t address);
	inline u64 read_qword(offs_t address);
	inline void write_word(offs_t address, u16 data);
	inline void write_dword(offs_t address, u32 data);

private:
	address_space *m_space = nullptr;
};

// 16-bit data, big-endian: the H8 bus.
template <> class space_access<1, ENDIANNESS_BIG> {
public:
	void set(address_space *space) { m_space = space; }
	inline u8 read_byte(offs_t address);
	inline u16 read_word(offs_t address);
	inline void write_byte(offs_t address, u8 data);
	inline void write_word(offs_t address, u16 data);

private:
	address_space *m_space = nullptr;
};

} // namespace compat

template <int AddrWidth, int DataWidth, int AddrShift, endianness_t Endian> struct memory_access {
	using cache = compat::space_access<DataWidth, Endian>;
	using specific = compat::space_access<DataWidth, Endian>;
};

class address_map_constructor {
public:
	address_map_constructor() = default;
	template <typename T> address_map_constructor(void (T::*func)(address_map &), const char *, T *object) :
		m_fn([func, object](address_map &map) { (object->*func)(map); }),
		m_device(object)
	{
	}
	bool isnull() const { return !m_fn; }
	void operator()(address_map &map) const { m_fn(map); }
	device_t *device() const { return m_device; }

private:
	std::function<void(address_map &)> m_fn;
	device_t *m_device = nullptr;
};

class address_space_config {
public:
	address_space_config() = default;
	address_space_config(const char *name, endianness_t endian, u8 datawidth, u8 addrwidth, s8 addrshift = 0, address_map_constructor internal = address_map_constructor()) :
		m_name(name),
		m_endianness(endian),
		m_data_width(datawidth),
		m_addr_width(addrwidth),
		m_logaddr_width(addrwidth),
		m_addr_shift(addrshift),
		m_internal_map(std::move(internal))
	{
	}
	u8 addr_width() const { return m_addr_width; }

	const char *m_name = "";
	endianness_t m_endianness = ENDIANNESS_LITTLE;
	u8 m_data_width = 0;
	u8 m_addr_width = 0;
	u8 m_logaddr_width = 0;
	s8 m_addr_shift = 0;
	address_map_constructor m_internal_map;
};

class address_map_entry {
	friend class address_map;
	friend class address_space;

public:
	address_map_entry(address_map &map, offs_t start, offs_t end) : m_map(map), m_start(start), m_end(end) {}

	address_map_entry &mirror(offs_t mask) { m_mirror = mask; return *this; }
	address_map_entry &select(offs_t mask) { m_select = mask; return *this; }
	// An 8-bit handler on one half of each 16-bit word: 0xff00 the even addresses, 0x00ff the odd ones.
	address_map_entry &umask16(u16 mask) { m_umask16 = mask; return *this; }
	address_map_entry &ram() { m_ram = true; m_rom = false; return *this; }
	address_map_entry &rom() { m_rom = true; m_ram = false; return *this; }
	address_map_entry &region(const char *tag, offs_t offset) { m_region = tag; m_region_offset = offset; return *this; }
	address_map_entry &share(const char *) { return *this; }

	// handlers on the device the map belongs to
	template <typename M> address_map_entry &r(M memfn, const char *) { bind_r(owner_object<M>(), memfn); return *this; }
	template <typename M> address_map_entry &w(M memfn, const char *) { bind_w(owner_object<M>(), memfn); return *this; }
	template <typename MR, typename MW> address_map_entry &rw(MR rfn, const char *rname, MW wfn, const char *wname) { r(rfn, rname); return w(wfn, wname); }

	// handlers on another device
	template <typename D, typename M> address_map_entry &r(D &&dev, M memfn, const char *)
	{
		bind_r(compat::handler_object<typename compat::memfn_traits<M>::cls>(std::forward<D>(dev)), memfn);
		return *this;
	}
	template <typename D, typename M> address_map_entry &w(D &&dev, M memfn, const char *)
	{
		bind_w(compat::handler_object<typename compat::memfn_traits<M>::cls>(std::forward<D>(dev)), memfn);
		return *this;
	}
	template <typename D, typename MR, typename MW> address_map_entry &rw(D &&dev, MR rfn, const char *rname, MW wfn, const char *wname)
	{
		r(dev, rfn, rname);
		return w(dev, wfn, wname);
	}

	// another device's register map, placed at this entry's start
	template <typename D, typename C> address_map_entry &m(D &&dev, void (C::*mapfn)(address_map &), const char *);

private:
	template <typename M> typename compat::memfn_traits<M>::cls *owner_object();

	template <typename C, typename M> void bind_r(C *obj, M memfn)
	{
		using tr = compat::memfn_traits<M>;
		if constexpr (sizeof(typename tr::ret) == 8) {
			m_r64 = [obj, memfn](offs_t offset) { return u64((obj->*memfn)(offset)); };
		} else if constexpr (sizeof(typename tr::ret) == 1) {
			if constexpr (tr::count == 0)
				m_r8 = [obj, memfn](offs_t) { return u8((obj->*memfn)()); };
			else
				m_r8 = [obj, memfn](offs_t offset) { return u8((obj->*memfn)(offset)); };
		} else {
			if constexpr (tr::count == 0)
				m_r16 = [obj, memfn](offs_t, u16) { return u16((obj->*memfn)()); };
			else if constexpr (tr::count == 1)
				m_r16 = [obj, memfn](offs_t offset, u16) { return u16((obj->*memfn)(offset)); };
			else
				m_r16 = [obj, memfn](offs_t offset, u16 mask) { return u16((obj->*memfn)(offset, mask)); };
		}
	}

	template <typename C, typename M> void bind_w(C *obj, M memfn)
	{
		using tr = compat::memfn_traits<M>;
		using data_t = std::remove_cvref_t<std::tuple_element_t<(tr::count == 1) ? 0 : 1, typename tr::args>>;
		if constexpr (sizeof(data_t) == 1) {
			if constexpr (tr::count == 1)
				m_w8 = [obj, memfn](offs_t, u8 data) { (obj->*memfn)(data); };
			else
				m_w8 = [obj, memfn](offs_t offset, u8 data) { (obj->*memfn)(offset, data); };
		} else {
			if constexpr (tr::count == 1)
				m_w16 = [obj, memfn](offs_t, u16 data, u16) { (obj->*memfn)(data); };
			else if constexpr (tr::count == 2)
				m_w16 = [obj, memfn](offs_t offset, u16 data, u16) { (obj->*memfn)(offset, data); };
			else
				m_w16 = [obj, memfn](offs_t offset, u16 data, u16 mask) { (obj->*memfn)(offset, data, mask); };
		}
	}

	address_map &m_map;
	offs_t m_start, m_end;
	offs_t m_mirror = 0, m_select = 0;
	u16 m_umask16 = 0xffff;
	bool m_ram = false, m_rom = false;
	const char *m_region = nullptr;
	offs_t m_region_offset = 0;
	compat::read8_fn m_r8;
	compat::write8_fn m_w8;
	compat::read16_fn m_r16;
	compat::write16_fn m_w16;
	compat::read64_fn m_r64;
	std::unique_ptr<address_map> m_submap;
};

class address_map {
	friend class address_space;

public:
	explicit address_map(device_t &device) : m_device(device) {}
	address_map_entry &operator()(offs_t start, offs_t end)
	{
		m_entries.push_back(std::make_unique<address_map_entry>(*this, start, end));
		return *m_entries.back();
	}
	device_t &device() const { return m_device; }

private:
	device_t &m_device;
	std::vector<std::unique_ptr<address_map_entry>> m_entries;
};

template <typename M> typename compat::memfn_traits<M>::cls *address_map_entry::owner_object()
{
	return compat::handler_object<typename compat::memfn_traits<M>::cls>(m_map.device());
}

template <typename D, typename C> address_map_entry &address_map_entry::m(D &&dev, void (C::*mapfn)(address_map &), const char *)
{
	C *obj = compat::handler_object<C>(std::forward<D>(dev));
	m_submap = std::make_unique<address_map>(*obj);
	(obj->*mapfn)(*m_submap);
	return *this;
}

class address_space {
public:
	static constexpr int PAGE_BITS = 12;
	static constexpr offs_t PAGE_SIZE = 1U << PAGE_BITS;
	static constexpr offs_t PAGE_MASK = PAGE_SIZE - 1;

	address_space(device_t &device, const address_space_config &config);
	~address_space();

	device_t &device() const { return m_device; }
	offs_t addrmask() const { return m_addrmask; }
	void install(const address_map &map, offs_t base = 0, offs_t clip_end = ~offs_t(0));

	template <int W, endianness_t E> void cache(compat::space_access<W, E> &access) { access.set(this); }
	template <int W, endianness_t E> void specific(compat::space_access<W, E> &access) { access.set(this); }

	u8 read_byte(offs_t address)
	{
		address &= m_addrmask;
		const page &p = m_pages[address >> PAGE_BITS];
		if (p.rmem)
			return p.rmem[address & PAGE_MASK];
		return p.io ? io_read_byte(*p.io, address) : 0;
	}
	u16 read_word(offs_t address)
	{
		if (m_word_shift)
			return read_le<u16>(address);
		address &= m_addrmask;
		const page &p = m_pages[address >> PAGE_BITS];
		if (p.rmem) {
			const u8 *m = p.rmem + (address & PAGE_MASK);
			return (m[0] << 8) | m[1];
		}
		return p.io ? io_read_word(*p.io, address) : 0;
	}
	void write_byte(offs_t address, u8 data)
	{
		address &= m_addrmask;
		const page &p = m_pages[address >> PAGE_BITS];
		if (p.wmem)
			p.wmem[address & PAGE_MASK] = data;
		else if (p.io)
			io_write_byte(*p.io, address, data);
	}
	void write_word(offs_t address, u16 data)
	{
		if (m_word_shift)
			return write_le<u16>(address, data);
		address &= m_addrmask;
		const page &p = m_pages[address >> PAGE_BITS];
		if (p.wmem) {
			u8 *m = p.wmem + (address & PAGE_MASK);
			m[0] = data >> 8;
			m[1] = data;
		} else if (p.io)
			io_write_word(*p.io, address, data);
	}

	// A word-addressed space (see word_shift): one word, little-endian. Unmapped words read as 0.
	// shortcut: takes the host to be little-endian, as every platform 86Box is built for is; swap bytes here for another.
	template <typename T> T read_le(offs_t address)
	{
		address &= m_addrmask;
		for (const range &r : m_ranges)
			if (address - r.start <= r.end - r.start) {
				if (!r.mem)
					return T(r.r64(address - r.start));
				T value;
				std::memcpy(&value, r.mem + (std::size_t(address - r.start) << m_word_shift), sizeof(T));
				return value;
			}
		return 0;
	}
	template <typename T> void write_le(offs_t address, T data)
	{
		address &= m_addrmask;
		for (const range &r : m_ranges)
			if (address - r.start <= r.end - r.start && r.mem && r.writable)
				std::memcpy(r.mem + (std::size_t(address - r.start) << m_word_shift), &data, sizeof(T));
	}

	// Test hook for each byte the CPU reads from a handler in [lo, hi].
	void set_read_tap(offs_t lo, offs_t hi, std::function<void(offs_t, u8)> tap);

private:
	struct handler {
		offs_t base = 0;
		offs_t mask = 0;
		u8 shift = 0; // 1: an 8-bit handler on every second byte (umask16)
		compat::read8_fn r8;
		compat::write8_fn w8;
		compat::read16_fn r16;
		compat::write16_fn w16;
	};
	// Per byte: 0 = unmapped, 1 = memory, otherwise a handler index.
	struct io_page {
		u16 r[PAGE_SIZE] = {};
		u16 w[PAGE_SIZE] = {};
	};
	struct page {
		u8 *rmem = nullptr; // whole page is plain readable memory
		u8 *wmem = nullptr; // whole page is plain writable memory
		u8 *mem = nullptr;  // backing store, if any byte of the page is memory
		io_page *io = nullptr;
	};

	u8 *page_memory(page &p);
	io_page &page_io(page &p);
	void install_memory(offs_t start, offs_t end, bool writable, const u8 *init);
	void install_handler(offs_t start, offs_t end, const address_map_entry &entry, offs_t entry_start);
	void install_entry(const address_map_entry &entry, offs_t base, offs_t clip_end);

	u8 io_read_byte(io_page &io, offs_t address);
	u16 io_read_word(io_page &io, offs_t address);
	void io_write_byte(io_page &io, offs_t address, u8 data);
	void io_write_word(io_page &io, offs_t address, u16 data);

	// A word-addressed space has no pages: a few ranges, each plain memory or one read handler.
	struct range {
		offs_t start, end;
		u8 *mem;
		bool writable;
		compat::read64_fn r64;
	};
	std::vector<range> m_ranges;
	int m_word_shift = 0; // log2 of the bytes in a word; 0 for the H8's byte-addressed bus

	device_t &m_device;
	offs_t m_addrmask;
	std::vector<page> m_pages;
	std::vector<std::unique_ptr<u8[]>> m_memory;
	std::vector<std::unique_ptr<io_page>> m_io_pages;
	std::vector<handler> m_handlers;
	offs_t m_rtap_lo = 1, m_rtap_hi = 0;
	std::function<void(offs_t, u8)> m_rtap;
};

template <int W> inline u16 compat::space_access<W, ENDIANNESS_LITTLE>::read_word(offs_t address) { return m_space->read_le<u16>(address); }
template <int W> inline u32 compat::space_access<W, ENDIANNESS_LITTLE>::read_dword(offs_t address) { return m_space->read_le<u32>(address); }
template <int W> inline u64 compat::space_access<W, ENDIANNESS_LITTLE>::read_qword(offs_t address) { return m_space->read_le<u64>(address); }
template <int W> inline void compat::space_access<W, ENDIANNESS_LITTLE>::write_word(offs_t address, u16 data) { m_space->write_le<u16>(address, data); }
template <int W> inline void compat::space_access<W, ENDIANNESS_LITTLE>::write_dword(offs_t address, u32 data) { m_space->write_le<u32>(address, data); }
inline u8 compat::space_access<1, ENDIANNESS_BIG>::read_byte(offs_t address) { return m_space->read_byte(address); }
inline u16 compat::space_access<1, ENDIANNESS_BIG>::read_word(offs_t address) { return m_space->read_word(address); }
inline void compat::space_access<1, ENDIANNESS_BIG>::write_byte(offs_t address, u8 data) { m_space->write_byte(address, data); }
inline void compat::space_access<1, ENDIANNESS_BIG>::write_word(offs_t address, u16 data) { m_space->write_word(address, data); }

class device_memory_interface : public device_interface {
public:
	using space_config_vector = std::vector<std::pair<int, const address_space_config *>>;

	device_memory_interface(const machine_config &mconfig, device_t &device);
	~device_memory_interface();

	// The board's map, bound to the device being configured.
	template <typename T> void set_addrmap(int spacenum, void (T::*func)(address_map &))
	{
		T *object = dynamic_cast<T *>(&device().mconfig().current_device());
		m_board_maps[spacenum] = address_map_constructor(func, "", object);
	}
	address_space &space(int index = 0) const { return *m_spaces.at(index); }
	bool has_space(int index = 0) const { return m_spaces.count(index) != 0; }
	void build_spaces();

protected:
	virtual space_config_vector memory_space_config() const = 0;

private:
	std::map<int, address_map_constructor> m_board_maps;
	std::map<int, std::unique_ptr<address_space>> m_spaces;
};

// ======================================================================
//  CPU interfaces
// ======================================================================

class device_execute_interface : public device_interface {
	friend class device_scheduler;

public:
	device_execute_interface(const machine_config &mconfig, device_t &device);

	u64 total_cycles() const noexcept
	{
		return executing() ? m_totalcycles + m_cycles_running - *m_icountptr : m_totalcycles;
	}
	attotime local_time() const noexcept;
	bool executing() const noexcept;
	void abort_timeslice() noexcept;

	void set_input_line(int linenum, int state);
	void suspend(u32 reason, bool eatcycles);
	void resume(u32 reason);
	bool suspended(u32 reason = SUSPEND_ANY_REASON) const noexcept { return (m_nextsuspend & reason) != 0; }

	u64 clocks_to_cycles(u64 clocks) const noexcept { return execute_clocks_to_cycles(clocks); }
	attotime cycles_to_attotime(u64 cycles) const noexcept { return device().clocks_to_attotime(execute_cycles_to_clocks(cycles)); }

	void interface_pre_start() override;
	void interface_pre_reset() override;

protected:
	virtual u64 execute_clocks_to_cycles(u64 clocks) const noexcept { return clocks; }
	virtual u64 execute_cycles_to_clocks(u64 cycles) const noexcept { return cycles; }
	virtual u32 execute_min_cycles() const noexcept { return 1; }
	virtual u32 execute_max_cycles() const noexcept { return 1; }
	virtual bool execute_input_edge_triggered(int) const noexcept { return false; }
	virtual void execute_run() = 0;
	virtual void execute_set_input(int, int) {}

	void set_icountptr(int &icount) { m_icountptr = &icount; }
	int standard_irq_callback(int, offs_t) { return 0; }
	bool debugger_enabled() const { return false; }
	void debugger_exception_hook(int) {}
	void debugger_instruction_hook(offs_t) {}
	bool access_to_be_redone() const noexcept { return false; }
	bool access_to_be_redone_noclear() const noexcept { return false; }

private:
	device_scheduler &m_scheduler;
	int *m_icountptr = nullptr;
	int m_cycles_running = 0;
	int m_cycles_stolen = 0;
	u32 m_suspend = 0;
	u32 m_nextsuspend = 0;
	u8 m_eatcycles = 0;
	u8 m_nexteatcycles = 0;
	u64 m_totalcycles = 0;
	attotime m_localtime = attotime::zero;
	u32 m_cycles_per_second = 0;
	attoseconds_t m_attoseconds_per_cycle = 0;
	u32 m_divisor = 0;
	u8 m_divshift = 0;
};

class device_state_entry {
public:
	int index() const { return 0; }
};

class device_state_interface {
public:
	struct entry {
		template <typename... A> entry &formatstr(A &&...) { return *this; }
		template <typename... A> entry &callimport(A &&...) { return *this; }
		template <typename... A> entry &callexport(A &&...) { return *this; }
		template <typename... A> entry &noshow(A &&...) { return *this; }
		template <typename... A> entry &mask(A &&...) { return *this; }
		template <typename... A> entry &readonly(A &&...) { return *this; }
	};
	virtual ~device_state_interface() = default;
	offs_t pc() const noexcept { return 0; }

protected:
	template <typename T = int, typename... A> entry &state_add(A &&...) { return m_entry; }
	virtual void state_import(const device_state_entry &) {}
	virtual void state_export(const device_state_entry &) {}
	virtual void state_string_export(const device_state_entry &, std::string &) const {}

private:
	entry m_entry;
};

namespace util {
class disasm_interface {
public:
	static constexpr u32 SUPPORTED = 0x80000000;
	class data_buffer {
	public:
		virtual ~data_buffer() = default;
		virtual u64 r64(offs_t) const { return 0; }
	};
	virtual ~disasm_interface() = default;
	virtual u32 opcode_alignment() const { return 1; }
	virtual offs_t disassemble(std::ostream &, offs_t, const data_buffer &, const data_buffer &) { return 0; }
};
} // namespace util

class device_disasm_interface {
public:
	virtual ~device_disasm_interface() = default;

protected:
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() = 0;
};

class device_nvram_interface {
public:
	device_nvram_interface(const machine_config &, device_t &) {}
	virtual ~device_nvram_interface() = default;
	void nvram_enable_backup(bool enabled) { m_backup = enabled; }
	bool nvram_backup_enabled() const { return m_backup; }

	virtual void nvram_default() = 0;
	virtual bool nvram_read(util::read_stream &file) = 0;
	virtual bool nvram_write(util::write_stream &file) = 0;

private:
	bool m_backup = true;
};

class cpu_device : public device_t, public device_execute_interface, public device_memory_interface, public device_state_interface, public device_disasm_interface {
protected:
	cpu_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);
	virtual bool cpu_is_interruptible() const { return false; }
	bool allow_drc() const { return false; }
};

// ======================================================================
//  sound: a chip's streams, pulled up to date on demand
// ======================================================================

using sample_t = float;
constexpr int STREAM_DEFAULT_FLAGS = 0;
constexpr int STREAM_SYNCHRONOUS = 1;

class device_sound_interface;

class sound_stream {
public:
	sound_stream(device_sound_interface &owner, running_machine &machine, int outputs, u32 sample_rate, bool synchronous);

	// Render through the sample that contains the current time, as MAME does.
	void update();

	u32 sample_rate() const { return m_sample_rate; }
	int samples() const { return m_samples_to_update; }
	u64 write_sample() const { return m_write_sample; }

	sample_t get(s32, s32) const { return 0; } // nothing is routed into a chip here
	void put(s32 output, s32 index, sample_t sample) { m_buffer[output][m_pending + index] = sample; }
	void put_clamp(s32 output, s32 index, sample_t sample, sample_t clamp = 1.0) { put(output, index, std::clamp(sample, -clamp, clamp)); }
	void put_int(s32 output, s32 index, s32 sample, s32 max) { put(output, index, double(sample) / max); }
	void put_int_clamp(s32 output, s32 index, s32 sample, s32 maxclamp) { put_int(output, index, std::clamp(sample, -maxclamp, maxclamp - 1), maxclamp); }

	// Rendered samples not yet taken by the host.
	int pending() const { return int(m_pending); }
	const sample_t *output(int channel) const { return m_buffer[channel].data(); }
	void consume() { m_pending = 0; }

private:
	device_sound_interface &m_owner;
	running_machine &m_machine;
	u32 m_sample_rate;
	u64 m_write_sample = 0;
	std::size_t m_pending = 0;
	int m_samples_to_update = 0;
	bool m_in_update = false;
	std::vector<std::vector<sample_t>> m_buffer;
	// A synchronous stream is written a sample at a time, 1 ns into each sample, as in MAME.
	void reprime_sync_timer();
	emu_timer *m_sync_timer = nullptr;
};

class device_sound_interface : public device_interface {
public:
	device_sound_interface(const machine_config &mconfig, device_t &device);
	sound_stream *stream_alloc(int inputs, int outputs, int sample_rate, int flags = STREAM_DEFAULT_FLAGS);
	virtual void sound_stream_update(sound_stream &stream) = 0;
	sound_stream *stream(int index = 0) const { return m_streams[index].get(); } // in the order of their allocation

private:
	std::vector<std::unique_ptr<sound_stream>> m_streams;
};

#endif
