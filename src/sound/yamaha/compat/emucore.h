// license:BSD-3-Clause
// Basic types and macros that MAME device code expects from its core.
// Written for this project; only what the imported files use.
#ifndef COMPAT_EMUCORE_H
#define COMPAT_EMUCORE_H

#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using s8 = std::int8_t;
using s16 = std::int16_t;
using s32 = std::int32_t;
using s64 = std::int64_t;
using offs_t = u32;
using std::int8_t;
using std::int16_t;
using std::int32_t;
using std::int64_t;
using std::uint8_t;
using std::uint16_t;
using std::uint32_t;
using std::uint64_t;

#define ATTR_COLD
#define ATTR_HOT
#define UNEXPECTED(x) (x)
#define EXPECTED(x) (x)

#define NAME(x) x, #x
#define FUNC(x) &x, #x
#define STRUCT_MEMBER(s, m) s, #s "." #m

#define COMBINE_DATA(varptr) (*(varptr) = (*(varptr) & ~mem_mask) | (data & mem_mask))
#define ACCESSING_BITS_0_7 ((mem_mask & 0x000000ffU) != 0)
#define ACCESSING_BITS_8_15 ((mem_mask & 0x0000ff00U) != 0)

enum endianness_t { ENDIANNESS_LITTLE, ENDIANNESS_BIG };

namespace util {

template <typename T, typename U> constexpr T make_bitmask(U n)
{
	return T((n < U(8 * sizeof(T))) ? ((std::make_unsigned_t<T>(1) << n) - 1) : ~std::make_unsigned_t<T>(0));
}

template <typename T, typename U> constexpr std::make_signed_t<T> sext(T value, U width) noexcept
{
	return std::make_signed_t<T>(std::make_unsigned_t<T>(value) << (8 * sizeof(T) - width)) >> (8 * sizeof(T) - width);
}

// printf-style formatting; std::string arguments are accepted for %s.
template <typename T> inline T fmt_arg(T v) { return v; }
inline const char *fmt_arg(const std::string &v) { return v.c_str(); }

template <typename... A> inline std::string string_format(const char *fmt, A &&...args)
{
	if constexpr (sizeof...(A) == 0) {
		return std::string(fmt);
	} else {
		char buf[1024];
		std::snprintf(buf, sizeof(buf), fmt, fmt_arg(args)...);
		return std::string(buf);
	}
}

template <typename S, typename... A> inline void stream_format(S &out, const char *fmt, A &&...args)
{
	out << string_format(fmt, std::forward<A>(args)...);
}

// Minimal byte streams, used by the CPU's battery-RAM load and save.
class read_stream {
public:
	virtual ~read_stream() = default;
	virtual std::size_t read_some(void *buffer, std::size_t length) = 0;
};

class write_stream {
public:
	virtual ~write_stream() = default;
	virtual std::size_t write_some(const void *buffer, std::size_t length) = 0;
};

inline std::pair<std::error_condition, std::size_t> read(read_stream &s, void *buffer, std::size_t length)
{
	return { std::error_condition(), s.read_some(buffer, length) };
}

inline std::pair<std::error_condition, std::size_t> write(write_stream &s, const void *buffer, std::size_t length)
{
	return { std::error_condition(), s.write_some(buffer, length) };
}

} // namespace util

using util::make_bitmask;
using util::string_format;

template <class Dest, class Source> inline Dest downcast(Source *src) { return static_cast<Dest>(src); }

template <typename T, typename U> constexpr T BIT(T x, U n) noexcept { return (x >> n) & T(1); }
template <typename T, typename U, typename V> constexpr T BIT(T x, U n, V w) noexcept { return (x >> n) & make_bitmask<T>(w); }

// bitswap<N>(value, b1, ..., bN): the result's top bit is bit b1 of value, and so on down.
template <typename T, typename U> constexpr T bitswap(T val, U b) noexcept { return BIT(val, b); }
template <typename T, typename U, typename... V> constexpr T bitswap(T val, U b, V... c) noexcept { return T(BIT(val, b) << sizeof...(c)) | bitswap(val, c...); }
template <unsigned B, typename T, typename... U> constexpr T bitswap(T val, U... b) noexcept
{
	static_assert(sizeof...(b) == B, "wrong number of bits");
	return bitswap(val, b...);
}

class emu_fatalerror : public std::exception {
public:
	template <typename... A> explicit emu_fatalerror(const char *fmt, A &&...args) : m_text(util::string_format(fmt, std::forward<A>(args)...)) {}
	const char *what() const noexcept override { return m_text.c_str(); }

private:
	std::string m_text;
};

template <typename... A> [[noreturn]] inline void fatalerror(const char *fmt, A &&...args)
{
	throw emu_fatalerror(fmt, std::forward<A>(args)...);
}

namespace compat {
extern bool g_log; // print logerror() text to stderr
template <typename... A> inline int log_printf(const char *fmt, A &&...args)
{
	std::fputs(util::string_format(fmt, std::forward<A>(args)...).c_str(), stderr);
	return 0;
}
inline int log_printf(const std::string &text)
{
	std::fputs(text.c_str(), stderr);
	return 0;
}
} // namespace compat

// A macro, so that log arguments (some build strings) cost nothing when logging is off.
#define logerror(...) logerror_sink(::compat::g_log ? ::compat::log_printf(__VA_ARGS__) : 0)

#endif
