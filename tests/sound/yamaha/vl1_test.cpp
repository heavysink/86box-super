// license:BSD-3-Clause
// Exercise the VL1 v2 scanner interrupt body without the OS context save/restore.
#include "xm234a00.h"
#include "m68k.h"
#include <gtest/gtest.h>
#include <zlib.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {
xm234a00 scanner(xm234a00::model::vl1);
std::uint8_t rom[0x100000], ram[0x100000];
}

unsigned m68k_read_memory_8(unsigned a)
{
    if (a == 0x804000)
        return scanner.read();
    if (a < sizeof(rom))
        return rom[a];
    if (a - 0x400000 < sizeof(ram))
        return ram[a - 0x400000];
    return 0;
}

unsigned m68k_read_memory_16(unsigned a)
{
    return (m68k_read_memory_8(a) << 8) | m68k_read_memory_8(a + 1);
}

unsigned m68k_read_memory_32(unsigned a)
{
    return (m68k_read_memory_16(a) << 16) | m68k_read_memory_16(a + 2);
}

void m68k_write_memory_8(unsigned a, unsigned v)
{
    if (a - 0x400000 < sizeof(ram))
        ram[a - 0x400000] = v;
}

void m68k_write_memory_16(unsigned a, unsigned v)
{
    m68k_write_memory_8(a, v >> 8);
    m68k_write_memory_8(a + 1, v);
}

void m68k_write_memory_32(unsigned a, unsigned v)
{
    m68k_write_memory_16(a, v >> 16);
    m68k_write_memory_16(a + 2, v);
}

int sscape_m68k_int_ack(int) { return M68K_INT_ACK_AUTOVECTOR; }

namespace {
bool deliver(int bytes)
{
    for (int i = 0; i < bytes; ++i) {
        if (!scanner.irq())
            return false;
        m68k_set_reg(M68K_REG_PC, 0x688ea);
        int budget = 5000;
        while (m68k_get_reg(nullptr, M68K_REG_PC) != 0x68980) {
            if (!budget--)
                return false;
            m68k_execute(1);
        }
    }
    return !scanner.irq() && ram[0x443a2] == 0;
}

TEST(XM234A00, VL1Firmware)
{
    const char *root = std::getenv("YAMAHA_ROM_DIR");
    if (!root)
        GTEST_SKIP();
    const auto dir = std::filesystem::path(root) / "vl1";
    std::vector<std::uint8_t> data(0x80000);
    for (int lane : {0, 1}) {
        auto path = dir / (lane ? "vl1v2l.ic67" : "vl1v2h.ic26");
        if (!std::filesystem::exists(path))
            GTEST_SKIP() << path;
        ASSERT_EQ(std::filesystem::file_size(path), data.size());
        std::ifstream file(path, std::ios::binary);
        ASSERT_TRUE(file.read(reinterpret_cast<char *>(data.data()), data.size()));
        ASSERT_EQ(crc32(0, data.data(), data.size()), lane ? 0x382d24e9u : 0xf4573379u);
        for (size_t i = 0; i < data.size(); ++i)
            rom[2 * i + lane] = data[i];
    }

    scanner.reset();
    std::fill_n(ram, sizeof(ram), 0);
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_pulse_reset();
    m68k_set_reg(M68K_REG_SP, 0x45f000);
    ram[0x539fc] = 1; // Enable scanner parsing.
    ram[0x44340] = 4; // Map switch 2 to bit 2.
    std::copy_n(rom + 0x98642, 8, ram + 0x539fe); // Contact time tables
    std::copy_n(rom + 0x9fb0c, 16, ram + 0x5aec8); // Velocity curves
    ram[0x528ac] = 1;
    m68k_write_memory_32(0x4440ae, 0x460000); // Parameter bank, default curve

    for (int down : {1, 0}) {
        ASSERT_EQ(scanner.panel(2, down), xm234a00::result::accepted);
        ASSERT_TRUE(deliver(2));
        EXPECT_EQ(ram[0x40d6a], down ? 4 : 0);
    }
    for (int down : {1, 0}) {
        for (int i = 0; i < 49; ++i) {
            ASSERT_EQ(scanner.key(i, down, down ? 130 : 0), xm234a00::result::accepted);
            ASSERT_TRUE(deliver(3));
            EXPECT_EQ(ram[0x443a8 + 3 * i], down ? 6 : 0);
            if (!down && i == 0) {
                EXPECT_EQ(ram[0x443a8 + 3 * 48], 6);
            }
        }
    }

    constexpr int curve[][2] = {{0, 127}, {1, 127}, {32, 57}, {1023, 2}, {1024, 1}, {8191, 1}};
    for (const auto &[ticks, velocity] : curve) {
        ASSERT_EQ(scanner.key(0, 1, ticks), xm234a00::result::accepted);
        ASSERT_TRUE(deliver(3));
        EXPECT_EQ(ram[0x443a8], velocity) << ticks;
        ASSERT_EQ(scanner.key(0, 0, 0), xm234a00::result::accepted);
        ASSERT_TRUE(deliver(3));
        EXPECT_EQ(ram[0x443a8], 0);
    }
}
}
