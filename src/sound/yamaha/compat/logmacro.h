// license:BSD-3-Clause
// Stand-in for MAME's logmacro.h. No include guard: a file may set VERBOSE first.
#ifndef VERBOSE
#define VERBOSE 0
#endif
#ifndef LOG_GENERAL
#define LOG_GENERAL (1U << 0)
#endif
#ifndef LOG_OUTPUT_FUNC
#define LOG_OUTPUT_FUNC logerror_fn
#endif
#define LOGMASKED(mask, ...) do { if (VERBOSE & (mask)) logerror(__VA_ARGS__); } while (false)
#define LOG(...) LOGMASKED(LOG_GENERAL, __VA_ARGS__)
