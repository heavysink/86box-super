// Native Roland ROMs accepted by the MIDI backend.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

struct RolandRomSet {
    struct Chip {
        const char *filename;
        size_t size;
        std::array<uint8_t, 32> sha256;
    };
    const char *device;
    const char *name;
    std::vector<Chip> chips;
};

std::vector<RolandRomSet> roland_rom_sets();
// The same for the Yamaha boards (midi_yamaha.cpp).
std::vector<RolandRomSet> yamaha_rom_sets();
