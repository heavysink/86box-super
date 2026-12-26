// license:BSD-3-Clause
#include "session.h"

#include <fstream>

std::vector<u8> xg_read_file(const std::string &path)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
		throw std::runtime_error("cannot open " + path);
	return std::vector<u8>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

xg_model xg_model_named(const std::string &name)
{
	if (name == "db50xg")
		return xg_model::db50xg;
	if (name == "db60xg")
		return xg_model::db60xg;
	if (name == "mu50")
		return xg_model::mu50;
	if (name == "mu90")
		return xg_model::mu90;
	if (name == "mu100")
		return xg_model::mu100;
	if (name == "mu100r")
		return xg_model::mu100r;
	throw std::runtime_error("unknown model " + name);
}

xg_rom_images xg_load_roms(const std::string &dir, xg_model model, int version)
{
	const auto files = xg_rom_files(model, version);
	xg_rom_images roms(files.size());
	for (std::size_t i = 0; i < files.size(); i++) {
		const std::string path = dir + "/" + files[i].name;
		std::ifstream in(path, std::ios::binary);
		if (!in)
			throw std::runtime_error("cannot open " + path);
		// one byte more than expected is enough to notice a file that is too long
		roms[i].resize(files[i].size + 1);
		in.read(reinterpret_cast<char *>(roms[i].data()), roms[i].size());
		roms[i].resize(in.gcount());
	}
	return roms;
}

xg_session::xg_session(xg_model model, const xg_rom_images &roms, const std::vector<u8> &midi_file, int fixes, int version) :
	m_core(model, roms, fixes, version),
	m_player(m_core.machine(), m_core.midi())
{
	if (!midi_file.empty())
		m_player.load(midi_file);
}

void xg_session::render_until(double seconds, std::vector<s16> &pcm)
{
	const u64 last = u64(seconds * 100 + 0.5);
	while (m_step < last) {
		m_core.machine().run_until(attotime::from_ticks(++m_step, 100));
		m_core.stream().update();
		const std::size_t have = pcm.size();
		pcm.resize(have + m_core.stream().pending() * 2);
		m_core.take(pcm.data() + have);
	}
}
