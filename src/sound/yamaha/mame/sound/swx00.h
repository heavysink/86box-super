// license:BSD-3-Clause
// copyright-holders:Olivier Galibert

// Yamaha SWX00, rompler/dsp/cpu combo, audio support

#ifndef MAME_SOUND_SWX00_H
#define MAME_SOUND_SWX00_H

#pragma once

#include "swp00.h"

// 86Box: the voices are the SWP00's, behind 16-bit registers. The effect unit differs and is not emulated.
class swx00_sound_device : public swp00_device
{
public:
	swx00_sound_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	void map(address_map &map) ATTR_COLD;

protected:
	virtual void device_reset() override ATTR_COLD;

private:
	u32 m_keyon = 0, m_rom_address = 0;
	u16 m_rom_read_status = 0;
	std::array<u32, 0x20> m_sample_address {};

	void keyon_w(offs_t offset, u8 data);
	void keyon_commit_w(u8);
	u16 sample_address_r(offs_t offset);
	void sample_address_w(offs_t offset, u16 data, u16 mem_mask);
	void rom_read_adrh_w(offs_t, u16 data, u16 mem_mask);
	void rom_read_adrl_w(offs_t, u16 data, u16 mem_mask);
	u16 rom_read_status_r();
	u16 rom_read_r();
};

DECLARE_DEVICE_TYPE(SWX00_SOUND, swx00_sound_device)

#endif // MAME_SOUND_SWX00_H
