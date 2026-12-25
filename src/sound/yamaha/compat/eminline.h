// license:BSD-3-Clause
// The few integer helpers MAME's time code uses.
#ifndef COMPAT_EMINLINE_H
#define COMPAT_EMINLINE_H

#pragma once

#include <cstdint>

// unsigned __int128 needs GCC or Clang on a 64-bit target, as 86Box's own timer.h does.
inline int64_t mul_32x32(int32_t a, int32_t b) { return int64_t(a) * int64_t(b); }
inline uint64_t mulu_32x32(uint32_t a, uint32_t b) { return uint64_t(a) * uint64_t(b); }
inline uint32_t divu_64x32(uint64_t a, uint32_t b) { return uint32_t(a / b); }
inline uint32_t divu_64x32_rem(uint64_t a, uint32_t b, uint32_t &remainder)
{
	uint32_t const res(divu_64x32(a, b));
	remainder = uint32_t(a - (uint64_t(b) * res));
	return res;
}
inline uint64_t muldivu_64(uint64_t a, uint64_t b, uint64_t c) { return uint64_t((unsigned __int128)(a) * b / c); }
inline uint64_t muldivupu_64(uint64_t a, uint64_t b, uint64_t c) { return uint64_t(((unsigned __int128)(a) * b + c - 1) / c); }

#endif
