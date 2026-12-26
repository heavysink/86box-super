// license:BSD-3-Clause
// copyright-holders:Olivier Galibert

// Yamaha SWX00, rompler/dsp/cpu combo, audio support

#include "emu.h"
#include "swx00.h"

DEFINE_DEVICE_TYPE(SWX00_SOUND, swx00_sound_device, "swx00_sound", "Yamaha SWX00 (sound subsystem)")

swx00_sound_device::swx00_sound_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: swp00_device(mconfig, SWX00_SOUND, tag, owner, clock)
{
	set_hang_fixes(7);
	m_dry_only = true;
}

void swx00_sound_device::map(address_map &map)
{
	swp00_device::map(map);

	map(0x008, 0x00b).w(FUNC(swx00_sound_device::keyon_w));
	map(0x00c, 0x00c).w(FUNC(swx00_sound_device::keyon_commit_w));
	map(0x002, 0x007).rw(FUNC(swx00_sound_device::snd_r), FUNC(swx00_sound_device::snd_w));
	map(0x180, 0x37f).rw(FUNC(swx00_sound_device::snd_r), FUNC(swx00_sound_device::snd_w)); // effect unit

	// volume and pan come before the envelope here
	rchan(map, 0x26).rw(FUNC(swx00_sound_device::glo_r), FUNC(swx00_sound_device::glo_w));
	rchan(map, 0x27).rw(FUNC(swx00_sound_device::pan_r), FUNC(swx00_sound_device::pan_w));
	rchan(map, 0x28).rw(FUNC(swx00_sound_device::attack_speed_r), FUNC(swx00_sound_device::attack_speed_w));
	rchan(map, 0x29).rw(FUNC(swx00_sound_device::attack_level_r), FUNC(swx00_sound_device::attack_level_w));
	rchan(map, 0x2a).rw(FUNC(swx00_sound_device::decay_speed_r), FUNC(swx00_sound_device::decay_speed_w));
	rchan(map, 0x2b).rw(FUNC(swx00_sound_device::decay_level_r), FUNC(swx00_sound_device::decay_level_w));
	rchan(map, 0x2c).rw(FUNC(swx00_sound_device::rev_r), FUNC(swx00_sound_device::rev_w));
	rchan(map, 0x2d).rw(FUNC(swx00_sound_device::dry_r), FUNC(swx00_sound_device::dry_w));
	rchan(map, 0x2e).rw(FUNC(swx00_sound_device::cho_r), FUNC(swx00_sound_device::cho_w));
	rchan(map, 0x2f).rw(FUNC(swx00_sound_device::var_r), FUNC(swx00_sound_device::var_w));
	map(0x600, 0x67f).rw(FUNC(swx00_sound_device::sample_address_r), FUNC(swx00_sound_device::sample_address_w));

	map(0x808, 0x809).w(FUNC(swx00_sound_device::rom_read_adrh_w));
	map(0x80a, 0x80b).w(FUNC(swx00_sound_device::rom_read_adrl_w));
	map(0x80c, 0x80d).r(FUNC(swx00_sound_device::rom_read_status_r));
	map(0x80e, 0x80f).r(FUNC(swx00_sound_device::rom_read_r));
}

void swx00_sound_device::device_reset()
{
	swp00_device::device_reset();
	m_keyon = m_rom_address = m_rom_read_status = 0;
	m_sample_address.fill(0);
}

void swx00_sound_device::keyon_w(offs_t offset, u8 data)
{
	const u32 shift = 24 - 8*offset;
	m_keyon = (m_keyon & ~(0xffu << shift)) | (u32(data) << shift);
}

void swx00_sound_device::keyon_commit_w(u8)
{
	for(int chan = 0; chan != 32; chan++)
		if(BIT(m_keyon, chan))
			keyon(chan);
	m_keyon = 0;
}

// format in the top byte, then the address in words
u16 swx00_sound_device::sample_address_r(offs_t offset)
{
	return m_sample_address[offset & 0x1f] >> (offset & 0x20 ? 0 : 16);
}

void swx00_sound_device::sample_address_w(offs_t offset, u16 data, u16 mem_mask)
{
	const int chan = offset & 0x1f, shift = offset & 0x20 ? 0 : 16;
	u32 &reg = m_sample_address[chan];
	reg = (reg & ~(u32(mem_mask) << shift)) | (u32(data & mem_mask) << shift);
	m_stream->update();
	m_streaming[chan].m_format = reg >> 24;
	m_streaming[chan].m_address = (reg & 0x7fffff) << 1;
}

void swx00_sound_device::rom_read_adrh_w(offs_t, u16 data, u16 mem_mask)
{
	m_rom_address = (m_rom_address & ~(u32(mem_mask) << 16)) | (u32(data & mem_mask) << 16);
}

void swx00_sound_device::rom_read_adrl_w(offs_t, u16 data, u16 mem_mask)
{
	m_rom_address = (m_rom_address & ~mem_mask) | (data & mem_mask);
	m_rom_read_status = 1;
}

u16 swx00_sound_device::rom_read_status_r()
{
	return m_rom_read_status;
}

u16 swx00_sound_device::rom_read_r()
{
	m_rom_read_status = 0;
	return read_word(m_rom_address << 1);
}
