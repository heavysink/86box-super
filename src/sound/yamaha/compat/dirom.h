// license:BSD-3-Clause
// Stand-in for MAME's dirom.h: a device that reads its own ROM region.
// No banking. As in MAME, the ROM repeats over the device's address space.
#ifndef COMPAT_DIROM_H
#define COMPAT_DIROM_H

#pragma once

template <int AddrWidth, int DataWidth = 0, int AddrShift = 0, endianness_t Endian = ENDIANNESS_LITTLE>
class device_rom_interface : public device_interface {
public:
	device_rom_interface(const machine_config &, device_t &device) : device_interface(device) {}

	u8 read_byte(offs_t address) const { return m_rom_cache.read_byte(address); }
	u16 read_word(offs_t address) const { return m_rom_cache.read_word(address); }

	void interface_pre_start() override
	{
		device_t &dev = device_interface::device();
		memory_region *region = dev.memregion(DEVICE_SELF);
		if (!region)
			throw emu_fatalerror("%s: ROM region not found", dev.tag());
		const u32 size = region->bytes();
		if (!size || (size & (size - 1)) || (u64(size) > (u64(1) << AddrWidth)))
			throw emu_fatalerror("%s: unsupported ROM size 0x%x", dev.tag(), size);
		m_rom_cache.set(region->base(), size - 1);
	}

protected:
	virtual void rom_bank_pre_change() {}
	virtual void rom_bank_post_change() {}

	typename memory_access<AddrWidth, DataWidth, AddrShift, Endian>::cache m_rom_cache;
};

#endif
