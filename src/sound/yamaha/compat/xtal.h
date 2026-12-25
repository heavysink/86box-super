// license:BSD-3-Clause
// Stand-in for MAME's crystal type: just a frequency.
#ifndef COMPAT_XTAL_H
#define COMPAT_XTAL_H

#pragma once

#include <cstdint>

class XTAL {
public:
	constexpr explicit XTAL(double hz) : m_hz(hz) {}
	constexpr double dvalue() const noexcept { return m_hz; }
	constexpr uint32_t value() const noexcept { return uint32_t(m_hz + 0.5); }

private:
	double m_hz;
};

constexpr double operator/(double a, const XTAL &x) { return a / x.dvalue(); }
constexpr int64_t operator/(int64_t a, const XTAL &x) { return int64_t(double(a) / x.dvalue()); }

#endif
