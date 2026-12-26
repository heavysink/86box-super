// license:BSD-3-Clause
// Stand-in for MAME's dynamic recompiler (cpu/drcuml.h). Nothing is compiled
// or run through it: cpu_device::allow_drc() says no, so a device runs its
// interpreter. This is for a device that sets the recompiler up all the same
// (the SWP30): it lets its file compile and its start work.
#ifndef COMPAT_DRCUML_H
#define COMPAT_DRCUML_H

#pragma once

#include <memory>
#include <vector>

namespace uml {
class code_handle {};
using code_label = u32;
} // namespace uml

class drcuml_block {
public:
	void end() {}
};

class drcuml_state {
public:
	template <typename... A> explicit drcuml_state(A &&...) {}
	void initialize(int, int, int, int, int) {}
	// MAME keeps a device's fast state next to its generated code. Here it is plain memory.
	template <typename T> T *cache_alloc_near()
	{
		m_owned.emplace_back(new T, [](void *object) { delete static_cast<T *>(object); });
		return static_cast<T *>(m_owned.back().get());
	}
	void symbol_add(void *, u32, const char *) {}
	uml::code_handle *handle_alloc(const char *) { return &m_handle; }
	void reset() {}
	drcuml_block &begin_block(u32) { return m_block; }
	int execute(uml::code_handle &) { throw emu_fatalerror("the recompiler is not part of this build"); }

private:
	std::vector<std::unique_ptr<void, void (*)(void *)>> m_owned;
	uml::code_handle m_handle;
	drcuml_block m_block;
};

#endif
