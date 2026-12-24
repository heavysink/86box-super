// SPDX-License-Identifier: GPL-2.0-or-later
// MC-80 IC5 execution with reconstructed HD6437021 mask-ROM services.
#include "mc80_firmware.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace MC80 {
namespace {
    constexpr uint32_t flash = 0x0a000000, dram = 0x09000000, internal = 0x0f000000;
    constexpr uint32_t regs = 0x05ffff00, arrayBase = 0x04380000, fdc = 0x04180004;
    constexpr uint32_t done = 0xfffffffe, watchdog = flash + 0x61c54;
    constexpr unsigned eventLimit = 4096;
    // Quantize can need hundreds of millions of instructions before IC5 goes idle.
    constexpr int instructionLimit = 1'000'000'000;

    struct Fault {
        const char *reason;
        uint32_t    value;
        std::string message() const
        {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%s %08x", reason, unsigned(value));
            return buf;
        }
    };

    uint32_t extend(uint32_t value, unsigned bytes)
    {
        return bytes == 1 ? uint32_t(int8_t(value)) : bytes == 2 ? uint32_t(int16_t(value))
                                                                 : value;
    }
}

uint8_t *
Firmware::mappedRegion(uint32_t a, uint32_t n, bool writable)
{
    auto fits = [=](uint32_t base, size_t len) { return n <= len && a - base <= len - n; };
    if (fits(dram, ram.size()))
        return ram.data() + (a - dram);
    if (fits(internal, iram.size()))
        return iram.data() + (a - internal);
    if (!writable && fits(flash, rom.size()))
        return rom.data() + (a - flash);
    if (fits(regs, io.size()))
        return io.data() + (a - regs);
    if (fits(arrayBase, gate.size()))
        return gate.data() + (a - arrayBase);
    return nullptr;
}

uint8_t *
Firmware::region(uint32_t a, uint32_t n, bool writable)
{
    if (auto *p = mappedRegion(a, n, writable))
        return p;
    throw Fault { "Memory access", a };
}

uint32_t
Firmware::read(uint32_t a, unsigned size)
{
    if (a & (size - 1))
        throw Fault { "Unaligned read", a };
    if (size == 1) {
        if (a == 0x0410000b)
            return 255;
        if (a == fdc)
            return !result.empty() ? 0xd0 : command.empty() ? 0x80
                                                            : 0x90;
        if (a == fdc + 1 && !result.empty()) {
            uint8_t value = result.front();
            result.erase(result.begin());
            return value;
        }
        if (a == arrayBase + 0x3b)
            return (gate[0x3b] & ~6) | (shift ? 2 : 6);
        // shortcut: empty Quick Play and Disk Utility lists read IC3 until a ROM dump is available.
        if (a == 0x20 || a == 0x21 || a == 0x8c)
            return 0;
    }
    // Only the observed IC3 data reads. Its actual reset vector is unknown.
    if (!a)
        return size == 4 ? 0x400 : 0;
    if (a >= 0x0e000000 && a < 0x0e000020 && size == 2)
        return 65535;
    const auto *p     = region(a, size);
    uint32_t    value = 0;
    for (unsigned i = 0; i < size; ++i)
        value = (value << 8) | p[i];
    return value;
}

void
Firmware::write(uint32_t a, unsigned size, uint32_t value)
{
    if (a & (size - 1))
        throw Fault { "Unaligned write", a };
    if (a < 0x8000)
        return; // Scalar stores cannot change the on-chip mask ROM.
    if (size == 1) {
        if (a == 0x04100003 || a == 0x0410000b || a == 0x04280000 || a == 0x04280001)
            return;
        if (a == fdc) {
            if (value & 0x80) {
                command.clear();
                result.clear();
                sense = 0;
            }
            rate = value & 3;
            return;
        }
        if (a == fdc + 1)
            return fifo(uint8_t(value));
    }
    if (a >= 0x0e000000 && a < 0x0e000020 && size == 2)
        return;
    if (a == regs + 0x6e && value == 0x1a05) {
        auto source = read(regs + 0x60);
        if (read(regs + 0x64) != 0x04280000 || read(regs + 0x6a, 2) != lcd.size())
            throw Fault { "LCD DMA", source };
        std::memcpy(lcd.data(), region(source, lcd.size()), lcd.size());
    }
    auto *p = region(a, size, true);
    while (size) {
        p[--size] = uint8_t(value);
        value >>= 8;
    }
}

void
Firmware::fifo(uint8_t value)
{
    if (!result.empty())
        throw Fault { "FDC result pending", value };
    command.push_back(value);
    const auto &c = command;
    switch (c[0]) {
        case 3:
            if (c.size() < 3)
                return;
            drive[4] = c[1];
            drive[5] = c[2];
            break;
        case 19:
            if (c.size() < 4)
                return;
            drive[8] = c[2];
            drive[9] = c[3];
            break;
        case 14:
            result.assign(drive.begin(), drive.end());
            break;
        case 4:
            if (c.size() < 2)
                return;
            result.push_back(0x18 | (c[1] & 7));
            break;
        case 8:
            if (sense)
                result = { sense, drive[0] };
            else
                result = { 0x80 };
            sense = 0;
            break;
        case 7:
        case 15:
            if (c.size() < (c[0] == 7 ? 2u : 3u))
                return;
            drive[0] = c[0] == 7 ? 0 : c[2];
            sense    = 0x20 | (c[1] & 7);
            fdcIrq   = true;
            break;
        case 0x4a:
        case 0x4d: // Format track
        case 0x45:
        case 0x46:
        case 0x56:
            if (c.size() < (c[0] == 0x4a ? 2u : c[0] == 0x4d ? 6u : 9u))
                return;
            transfer();
            fdcIrq = true;
            break;
        default:
            throw Fault { "FDC command", c[0] };
    }
    command.clear();
}

void
Firmware::transfer()
{
    const auto &c = command;
    const bool  id = c[0] == 0x4a, format = c[0] == 0x4d;
    uint8_t     unit = c[1] & 7, cyl = drive[0], head = unit >> 2;
    uint8_t     sector = 1, last = 1, n = 2;
    if (format) {
        n = c[2];
        last = c[3];
    } else if (!id) {
        cyl = c[2];
        head = c[3];
        sector = c[4];
        n = c[5];
        last = c[6];
    }
    unsigned spt = media.size() / (160 * 512);
    result = { unit, 0, 0, cyl, head, format ? last : sector, n };
    if (!spt || rate != (spt == 9 ? 2 : 0) || unit != head * 4 || cyl != drive[0] || cyl >= 80 || head > 1 ||
        !sector || sector > last || last > spt || n != 2 || (format && last != spt)) {
        result[0] |= 0x40;
        result[1] = 4;
        return;
    }
    if (id || c[0] == 0x56)
        return;
    bool     writing = format || c[0] == 0x45;
    auto     mem     = regs + (writing ? 0x50 : 0x54);
    auto     port    = regs + (writing ? 0x54 : 0x50);
    unsigned control = writing ? 0x10e5 : 0x4065;
    auto     count = read(regs + 0x5a, 2), addr = read(mem);
    if (read(port) != fdc + 1 || read(regs + 0x5e, 2) != control || addr - dram > ram.size() - count ||
        (format ? count != 4 * spt : !count || count % 512 || sector + count / 512 - 1 > last))
        throw Fault { "Floppy DMA", addr };
    auto *buf  = ram.data() + (addr - dram);
    auto *data = media.data() + ((cyl * 2 + head) * spt + sector - 1) * 512;
    if (writing) {
        // IC5 rotates the DMA sector IDs between tracks. Raw images store only the sector contents.
        if (format)
            std::memset(data, c[5], spt * 512);
        else
            std::memcpy(data, buf, count);
        ++writes;
    } else
        std::memcpy(buf, data, count);
    write(mem, 4, addr + count);
    write(regs + 0x5a, 2, 0);
    write(regs + 0x5e, 2, control | 2);
    dmaIrq = true;
    // A completed disk transfer is progress, even during one long song import.
    if (output)
        budget = instructionLimit;
}

// Big-endian SH-1 subset reached by the v1.15 firmware.
void
Firmware::step(Cpu &c)
{
    auto    &r  = c.r;
    uint32_t pc = c.pc;
    if ((pc & 1) || pc - flash >= rom.size())
        throw Fault { "Execution at", pc };
    unsigned op    = (rom[pc - flash] << 8) | rom[pc - flash + 1];
    unsigned group = op >> 12, n = (op >> 8) & 15, m = (op >> 4) & 15, k = op & 15;
    unsigned imm = op & 255, sub = op >> 8;
    uint32_t a = r[n], b = r[m];
    bool     slot = c.delayed;
    c.pc          = slot ? c.target : pc + 2;
    c.delayed     = false;
    auto flag     = [&](bool t) { c.sr = (c.sr & ~1u) | t; };
    auto jump     = [&](uint32_t addr) {
        if (slot)
            throw Fault { "Branch in delay slot", pc };
        c.delayed = true;
        c.target  = addr;
    };
    switch (group) {
        case 14:
            r[n] = int8_t(imm);
            return;
        case 13:
            r[n] = read(((pc + 4) & ~3u) + 4 * imm);
            return;
        case 9:
            r[n] = extend(read(pc + 4 + 2 * imm, 2), 2);
            return;
        case 7:
            r[n] = a + int8_t(imm);
            return;
        case 1:
            write(a + 4 * k, 4, b);
            return;
        case 5:
            r[n] = read(b + 4 * k);
            return;
        case 10:
        case 11:
            if (group == 11)
                c.pr = pc + 4;
            jump(pc + 4 + 2 * (int(op & 0xfff) - (op & 0x800 ? 4096 : 0)));
            return;
        case 4:
            switch (imm) {
                case 0x0b:
                    c.pr = pc + 4;
                    [[fallthrough]];
                case 0x2b:
                    jump(a);
                    return;
                case 0x22:
                case 0x12:
                case 0x13:
                case 0x03:
                    r[n] = a - 4;
                    write(r[n], 4, imm == 0x22 ? c.pr : imm == 0x12 ? c.macl
                              : imm == 0x13                         ? c.gbr
                                                                    : c.sr);
                    return;
                case 0x26:
                case 0x16:
                case 0x17:
                case 0x07:
                    if (imm == 0x26)
                        c.pr = read(a);
                    else if (imm == 0x16)
                        c.macl = read(a);
                    else if (imm == 0x07)
                        c.sr = read(a) & 0x3f3;
                    else
                        c.gbr = read(a);
                    r[n] = a + 4;
                    return;
                case 0:
                case 4:
                case 0x20:
                    flag(a >> 31);
                    r[n] = (a << 1) | (imm == 4 ? a >> 31 : 0);
                    return;
                case 1:
                case 5:
                case 0x21:
                    flag(a & 1);
                    r[n] = imm == 0x21 ? uint32_t(int32_t(a) >> 1) : (a >> 1) | (imm == 5 ? a << 31 : 0);
                    return;
                case 8:
                case 0x18:
                case 0x28:
                    r[n] = a << (m == 0 ? 2 : m * 8);
                    return;
                case 9:
                case 0x19:
                case 0x29:
                    r[n] = a >> (m == 0 ? 2 : m * 8);
                    return;
                case 0x0e:
                    c.sr = a & 0x3f3;
                    return;
                case 0x1e:
                    c.gbr = a;
                    return;
                case 0x11:
                    flag(int32_t(a) >= 0);
                    return;
                case 0x15:
                    flag(int32_t(a) > 0);
                    return;
                default:
                    throw Fault { "SH-1 opcode at", pc };
            }
        case 0:
            if (op == 0x2b) {
                jump(read(r[15]));
                c.sr = read(r[15] + 4) & 0x3f3;
                r[15] += 8;
                return;
            }
            if (op == 0x0b)
                return jump(c.pr);
            if (op == 9)
                return;
            switch (imm) {
                case 2:
                    r[n] = c.sr;
                    return;
                case 0x12:
                    r[n] = c.gbr;
                    return;
                case 0x1a:
                    r[n] = c.macl;
                    return;
                case 0x2a:
                    r[n] = c.pr;
                    return;
                case 0x29:
                    r[n] = c.sr & 1;
                    return;
            }
            if ((k & 4) && (k & 3) != 3) {
                unsigned size = 1u << (k & 3);
                // shortcut: flag a null Quick Play entry as unplayable until IC3 byte 0x1b is known.
                if (pc == flash + 0x6b940 && !b && r[0] == 0x1b) {
                    r[0] = 0x10;
                    return;
                }
                if (k < 8)
                    write(a + r[0], size, b);
                else
                    r[n] = extend(read(b + r[0], size), size);
                return;
            }
            break;
        case 6:
        case 2:
            if (k < 7 && k != 3) {
                unsigned size = 1u << (k & 3);
                if (group == 6) {
                    if (pc == flash + 0x93bee) {
                        // shortcut: show FF for unmapped bytes in the v1.15 memory viewer until bus data is known.
                        const auto *p = mappedRegion(b, 1, false);
                        r[n] = extend(p ? *p : 0xff, 1);
                    } else
                        r[n] = extend(read(b, size), size);
                    if (k >= 4 && n != m)
                        r[m] += size;
                } else {
                    if (k >= 4)
                        r[n] -= size;
                    write(r[n], size, b);
                }
                return;
            }
            break;
    }
    switch (sub) {
        case 0x80:
        case 0x81:
        case 0x84:
        case 0x85:
        case 0xc0:
        case 0xc1:
        case 0xc2:
        case 0xc4:
        case 0xc5:
        case 0xc6:
            {
                unsigned size = 1u << (sub & 3);
                auto     addr = group == 8 ? b + size * k : c.gbr + size * imm;
                if (sub & 4)
                    r[0] = extend(read(addr, size), size);
                else
                    write(addr, size, r[0]);
                return;
            }
        case 0x89:
        case 0x8b:
            if (slot)
                throw Fault { "Branch in delay slot", pc };
            if (bool(c.sr & 1) == (sub == 0x89))
                c.pc = pc + 4 + 2 * int8_t(imm);
            return;
        case 0x88:
            flag(int32_t(r[0]) == int8_t(imm));
            return;
        case 0xc7:
            r[0] = ((pc + 4) & ~3u) + 4 * imm;
            return;
        case 0xc8:
            flag(!(r[0] & imm));
            return;
        case 0xc9:
            r[0] &= imm;
            return;
        case 0xca:
            r[0] ^= imm;
            return;
        case 0xcb:
            r[0] |= imm;
            return;
    }
    switch (op & 0xf00f) {
        case 0x2008:
            flag(!(a & b));
            break;
        case 0x2009:
            r[n] = a & b;
            break;
        case 0x200a:
            r[n] = a ^ b;
            break;
        case 0x200b:
            r[n] = a | b;
            break;
        case 0x200e:
            c.macl = (a & 65535) * (b & 65535);
            break;
        case 0x200f:
            c.macl = int16_t(a) * int16_t(b);
            break;
        case 0x3000:
            flag(a == b);
            break;
        case 0x3002:
            flag(a >= b);
            break;
        case 0x3003:
            flag(int32_t(a) >= int32_t(b));
            break;
        case 0x3006:
            flag(a > b);
            break;
        case 0x3007:
            flag(int32_t(a) > int32_t(b));
            break;
        case 0x3008:
            r[n] = a - b;
            break;
        case 0x300c:
            r[n] = a + b;
            break;
        case 0x300e:
            {
                auto total = uint64_t(a) + b + (c.sr & 1);
                flag(total >> 32);
                r[n] = uint32_t(total);
                break;
            }
        case 0x6003:
            r[n] = b;
            break;
        case 0x6007:
            r[n] = ~b;
            break;
        case 0x6008:
            r[n] = (b & 0xffff0000) | ((b & 255) << 8) | ((b >> 8) & 255);
            break;
        case 0x6009:
            r[n] = (b << 16) | (b >> 16);
            break;
        case 0x600b:
            r[n] = -b;
            break;
        case 0x600c:
            r[n] = uint8_t(b);
            break;
        case 0x600d:
            r[n] = uint16_t(b);
            break;
        case 0x600e:
            r[n] = int8_t(b);
            break;
        case 0x600f:
            r[n] = int16_t(b);
            break;
        default:
            throw Fault { "SH-1 opcode at", pc };
    }
}

void
Firmware::Cpu::signal(uint32_t bits)
{
    pending |= bits & 65535;
    if (pending & waiting)
        waiting = 0;
}

Firmware::Cpu &
Firmware::task(uint32_t slot)
{
    unsigned index = slot - (internal + 24);
    if ((index & 3) || index / 4 >= std::size(tasks))
        throw Fault { "Task slot", slot };
    return tasks[index / 4];
}

uint32_t
Firmware::MidiBuffer::slot(unsigned ahead) const
{
    if (ahead >= words)
        throw Fault { "MIDI buffer capacity", words };
    return base + 4 * ((cursor + ahead) % words);
}

// IC3 entry points inferred from the v1.15 call sites.
void
Firmware::service(Cpu &c)
{
    auto &r = c.r;
    switch (c.pc) {
        case 0x470:
        case 0x524:
        case 0x5cc:
        case 0x61c:
        case 0x6e4:
        case 0x79c:
            {
                // shortcut: leave a zero quotient in record standby until IC3 division is known.
                if (!r[0] && c.pc == 0x470 && c.pr == flash + 0xf30da)
                    break;
                if (!r[0])
                    throw Fault { "Zero divisor at", c.pr };
                bool    uns = c.pc == 0x524 || c.pc == 0x6e4;
                int64_t x   = uns ? int64_t(r[1]) : int32_t(r[1]);
                int64_t y   = uns ? int64_t(r[0]) : int32_t(r[0]);
                r[0]        = uint32_t(c.pc < 0x61c ? x / y : x % y);
                break;
            }
        case 0x408:
            {
                unsigned start = r[1] >> 8, width = r[1] & 255;
                if (!width || start + width > 8)
                    throw Fault { "Bit field", r[1] };
                unsigned count = 8 - start - width, mask = ((1u << width) - 1) << count;
                write(r[2], 1, (read(r[2], 1) & ~mask) | ((r[0] << count) & mask));
                break;
            }
        case 0x804:
            r[0] *= r[1];
            break;
        case 0xa00:
            r[0] <<= r[1] & 31;
            break;
        case 0xac0:
            r[0] = int32_t(r[0]) >> (r[1] & 31);
            break;
        case 0xbd8:
            r[0] >>= r[1] & 31;
            break;
        case 0xd70:
            r[0] >>= 9;
            break;
        case 0xd72:
            r[0] >>= 8;
            break;
        case 0xd74:
            r[0] >>= 7;
            break;
        case 0x844:
        case 0x850:
        case 0x8e8:
        case 0x9a8:
        case 0x2ce0:
            {
                bool standard = c.pc == 0x2ce0;
                auto dest = standard ? r[4] : r[1], src = standard ? r[5] : r[2], size = standard ? r[6] : r[0];
                if (dest - dram >= ram.size() && dest - internal >= iram.size())
                    throw Fault { "Copy to", dest };
                std::memmove(region(dest, size, true), region(src, size), size);
                if (standard)
                    r[0] = dest;
                break;
            }
        case 0x2d8a:
            {
                auto *x = region(r[4], r[6]), *y = region(r[5], r[6]);
                r[0] = 0;
                for (unsigned i = 0; i < r[6]; ++i)
                    if (x[i] != y[i]) {
                        r[0] = x[i] - y[i];
                        break;
                    }
                break;
            }
        case 0x2dde:
            r[0] = 0;
            while (read(r[4] + r[0], 1)) {
                if (++r[0] >= 65536)
                    throw Fault { "Unterminated string", r[4] };
            }
            break;
        case 0x2e0c:
            r[0] = uint8_t(r[4]);
            if (r[0] >= 'a' && r[0] <= 'z')
                r[0] -= 32;
            break;
        case 0x2aac:
            {
                auto addr = r[4];
                while (addr - r[4] < 16 && read(addr, 1) == ' ')
                    ++addr;
                bool negative = read(addr, 1) == '-';
                if (negative || read(addr, 1) == '+')
                    ++addr;
                r[0] = 0;
                for (int i = 0; i < 10; ++i) {
                    auto digit = read(addr++, 1) - '0';
                    if (digit > 9)
                        break;
                    r[0] = r[0] * 10 + digit;
                }
                if (negative)
                    r[0] = -r[0];
                break;
            }
        case 0x2b92:
            {
                char     digits[16];
                unsigned length = std::snprintf(digits, sizeof(digits), "%d", int(int32_t(r[4]))) + 1;
                std::memcpy(region(r[5], length, true), digits, length);
                break;
            }
        case 0x2c26:
            {
                // Date and time fields in FILELIST.SVL.
                if ((r[7] != 2 && r[7] != 4) || (r[5] != '/' && r[5] != ':'))
                    throw Fault { "Field at", c.pr };
                auto    *src = region(r[4], r[7] + 1);
                unsigned n   = 0;
                while (n < r[7] && src[n] != r[5])
                    ++n;
                r[0]       = r[4] + n + (src[n] == r[5]);
                auto *dest = region(r[6], n + 1, true);
                std::memmove(dest, src, n);
                dest[n] = 0;
                break;
            }
        case 0x267e:
        case 0x2694:
            {
                auto &t = task(r[4]);
                if (t.suspended == (c.pc == 0x267e))
                    throw Fault { "Task suspension", r[4] };
                t.suspended = !t.suspended;
                break;
            }
        case 0x2604:
            if (locks.size() >= 64)
                throw Fault { "Critical section depth at", c.pr };
            locks.push_back(c.sr & 0xf0);
            c.sr |= 0xf0;
            break;
        case 0x2668:
            if (locks.empty())
                throw Fault { "Unpaired unlock at", c.pr };
            c.sr = (c.sr & ~0xf0u) | locks.back();
            locks.pop_back();
            break;
        case 0x25fa:
        case 0x2616:
            if (inIrq == (c.pc == 0x25fa))
                throw Fault { "IRQ nesting at", c.pr };
            inIrq = !inIrq;
            break;
        case 0x281a:
            c.period = r[4];
            c.expiry = now + c.period;
            break;
        case 0x24dc:
            r[0] = c.pending & r[4];
            if (!r[0]) {
                c.waiting = r[4] & 65535;
                return;
            }
            c.pending &= ~r[0];
            break;
        case 0x2522:
        case 0x259a:
            task(r[4]).signal(r[5]);
            break;
        case 0x3c88:
            timer = r[4];
            break;
        case 0x361c:
        case 0x3b08:
            {
                bool receive = c.pc == 0x361c;
                auto base = receive ? r[4] : r[5], words = receive ? r[5] : r[6];
                if (!receive && r[4] >= std::size(tx))
                    throw Fault { "MIDI output", r[4] };
                if ((base & 3) || !words || words > ram.size() / 4 || base - dram > ram.size() - words * 4)
                    throw Fault { "MIDI buffer", base };
                (receive ? rx : tx[r[4]]) = { base, words };
                if (receive) {
                    rxCount = 0;
                    rxReady = false;
                }
                break;
            }
        case 0x367c:
            r[0] = rxReady;
            if (rxReady) {
                write(r[4], 4, read(rx.slot()));
                rx.advance();
                --rxCount;
                ++rxRead;
                rxReady = false;
            }
            break;
        case 0x3778:
            // shortcut: TEST 3 uses a virtual cable until UART sensing is known.
            r[0] = loopback;
            break;
        case 0x3b7c:
            transmit(r[4], read(r[5]));
            r[0] = 1;
            break;
        // IC5 registers empty handlers at boot. UART callback timing is unknown.
        case 0x36c6:
        case 0x36ec:
        case 0x36fc:
        case 0x370c:
        case 0x3728:
        case 0x3738:
        case 0x3748:
        // shortcut: synchronous disk interrupts and packet MIDI bypass controller setup until UART timing is modeled.
        case 0x2160:
        case 0x20e8:
        case 0x2110:
        case 0x2fd8:
        case 0x30ac:
        case 0x30c0:
        case 0x3764:
        case 0x3c48:
            break;
        default:
            throw Fault { "Unknown IC3 service", c.pc };
    }
    c.pc = c.pr;
}

void
Firmware::run(Cpu &c, uint32_t stop, int limit)
{
    while (c.pc != stop && !c.waiting) {
        // Only scheduled tasks have a persistent CPU frame. Finish IRQs synchronously.
        if (stop == watchdog && output && --slice < 0)
            return;
        if (--limit < 0 || --budget < 0)
            throw Fault { "Instruction limit at", c.pc };
        if ((dmaIrq || fdcIrq) && !(c.sr & 0xf0) && !c.delayed && !inIrq) {
            if (dmaIrq) {
                dmaIrq = false;
                interrupt(0x28);
            } else {
                fdcIrq = false;
                interrupt(0x18);
            }
        }
        if (c.pc < 0x8000)
            service(c);
        else
            step(c);
    }
}

void
Firmware::interrupt(uint32_t vector)
{
    Cpu irq;
    irq.pc    = read(dram + vector);
    irq.r[15] = internal + 0x400;
    irq.pr    = done;
    irq.sr    = 0xf0;
    run(irq, done, 5000);
    if (irq.pc != done || irq.r[15] != internal + 0x400 || inIrq)
        throw Fault { "Disk IRQ", vector };
}

void
Firmware::dispatch()
{
    // Keep the current round in table order across audio blocks.
    for (;;) {
        if (!ready) {
            for (unsigned i = 0; i < std::size(tasks); ++i) {
                const Cpu &c = tasks[i];
                if (!c.waiting && c.pc != watchdog && !c.suspended)
                    ready |= 1u << i;
            }
            if (!ready)
                return;
        }
        for (unsigned i = 0; i < std::size(tasks); ++i) {
            if (!(ready & (1u << i)))
                continue;
            if (!tasks[i].suspended)
                run(tasks[i], watchdog, instructionLimit);
            if (slice < 0)
                return;
            ready &= ~(1u << i);
        }
    }
}

void
Firmware::tick()
{
    write(internal + 12, 4, ++now);
    if (dialWait)
        --dialWait;
    for (auto &c : tasks) {
        if (c.period && c.expiry == now) {
            c.expiry += c.period;
            c.signal(1);
        }
    }
    if (timer && (io[0] & 8)) {
        Cpu irq;
        irq.pc = timer;
        // The handler pops the wrapper's R0 before RTE restores PC and SR.
        irq.r[15] = internal + 0x400 - 12;
        write(irq.r[15] + 4, 4, done);
        write(irq.r[15] + 8, 4, 0);
        run(irq, done, 5000);
        if (irq.pc != done || irq.r[15] != internal + 0x400 || inIrq)
            throw Fault { "Timer IRQ", timer };
    }
    dispatch();
}

Firmware::Firmware(std::vector<uint8_t> image)
    : rom(std::move(image))
    , ram(0x200000, 0xa5)
{
    try {
        if (rom.size() != 0x100000)
            throw Fault { "IC5 size", uint32_t(rom.size()) };
        budget = instructionLimit;
        for (unsigned i = 0; i < 4; ++i) {
            Cpu c;
            c.pc = read(flash + i * 4);
            c.pr = done;
            run(c, i == 3 ? 0x25ba : done, 2500000);
        }
        for (unsigned i = 0; i < std::size(tasks); ++i) {
            auto slot = internal + 24 + i * 4, context = read(slot);
            auto frame     = read(context + 32);
            tasks[i].pc    = read(frame + 44);
            tasks[i].r[15] = frame + 52;
            if (read(context + 48) != slot || tasks[i].pc != read(flash + 0x4c4 + i * 12))
                throw Fault { "Task frame", frame };
        }
        dispatch();
        while (now < 3800)
            tick();
    } catch (const Fault &e) {
        error = e.message();
    }
}

std::string
Firmware::midiTest() const
{
    // Run TEST 3 on a fresh machine. Only the immutable flash is shared with the audio thread.
    Firmware test(rom);
    if (!test.error.empty())
        return test.error;
    try {
        test.budget = 1000000;
        auto call   = [&](uint32_t entry) {
            auto &panel = test.tasks[5];
            panel       = { };
            panel.pc    = flash + entry;
            panel.pr    = done;
            panel.r[15] = dram + 0x1fff00;
            // PREF replies to panel requests with event 0x8000.
            while (true) {
                test.run(panel, done, test.budget);
                if (panel.pc == done)
                    return;
                if (panel.waiting != 0x8000)
                    throw Fault { "TEST 3 wait", panel.waiting };
                test.run(test.tasks[6], done, test.budget);
                if (panel.waiting)
                    throw Fault { "TEST 3 PREF", panel.pr };
            }
        };
        call(0x91b00);
        call(0x91b32);
        for (unsigned port = 0; port < 2; ++port) {
            // Hold the connection for a second poll before removing the cable.
            unsigned state = 1 + 2 * port;
            for (unsigned step = 0; step < 4; ++step) {
                test.loopback = step == 1 || step == 2;
                call(0x91b78);
                if (test.read(dram + 0x3ca1e, 2) != state + (step + 1) / 2)
                    throw Fault { "TEST 3 MIDI port", port + 1 };
            }
        }
    } catch (const Fault &e) {
        return e.message();
    }
    return { };
}

void
Firmware::mount(std::vector<uint8_t> image)
{
    if (!error.empty() || (!image.empty() && image.size() != 720 * 1024 && image.size() != 1440 * 1024))
        return;
    media  = std::move(image);
    writes = 0;
    sense  = media.empty() ? 0xc8 : 0xc0;
    fdcIrq = true;
}

bool
Firmware::lamp(unsigned index) const
{
    // IC5 maps each front-panel lamp to a gate array register and bit.
    if (index >= 37 || rom.size() != 0x100000)
        return false;
    unsigned pos = 0x9c18 + 2 * index;
    return rom[pos] < 5 && (gate[0x10 + rom[pos]] & rom[pos + 1]);
}

void
Firmware::key(int scan, bool shifted)
{
    if (scan >= 0 && scan < 64 && keys.size() < (scan == 6 ? 32u : 31u) && error.empty()) {
        // A new panel command can change the field the wheel would edit.
        dial = 0;
        keys.push_back(uint8_t(scan | (shifted ? 0x40 : 0) | 0x80));
    }
}

void
Firmware::turn(int delta)
{
    dial = std::clamp(dial + std::clamp(delta, -50, 50), -100, 100);
}

void
Firmware::transmit(unsigned port, uint32_t word)
{
    if (port >= std::size(tx))
        throw Fault { "MIDI output", port };
    // shortcut: drain each transmitted word immediately until UART timing is modeled.
    write(tx[port].slot(), 4, word);
    tx[port].advance();
    uint8_t data[] = { uint8_t(word >> 24), uint8_t(word >> 16), uint8_t(word >> 8), uint8_t(word) };
    // Finish assembling packets even if this block has no output space.
    bool full = output && output->event_count >= eventLimit;
    auto   &left   = remaining[port];
    auto   &buffer = sysex[port];
    if (left) {
        auto count = std::min(4u, left);
        buffer.insert(buffer.end(), data, data + count);
        left -= count;
        if (!left) {
            if (buffer.front() != 0xf0 || buffer.back() != 0xf7)
                throw Fault { "SysEx on port", port };
            if (full)
                overrun = true;
            else if (output)
                clap_event_list_add_sysex(output, buffer.data(), buffer.size(), offset, port);
            buffer.clear();
        }
    } else if (data[0] == 0xf0) {
        left = word & 65535;
        if (left < 2 || left > CLAP_EVT_MAX_SYSEX_BYTES)
            throw Fault { "SysEx length", left };
    } else if (data[0] >= 128 && data[3] >= 1 && data[3] <= 3) {
        if (full)
            overrun = true;
        else if (output && data[0] < 0xf0)
            clap_event_list_add_midi(output, data, data[3], offset, port);
    } else
        throw Fault { "MIDI word", word };
}

bool
Firmware::process(clap_event_list_t *events, int frames)
{
    if (!error.empty()) {
        clap_event_list_clear(events);
        return false;
    }
    try {
        // A long disk operation can span blocks. Keep the watchdog across yields.
        if (!ready)
            budget = instructionLimit;
        slice  = 500000;
        offset = 0;
        output = events;
        // Keep the direct prefix in CLAP. Own later bypass messages until earlier RxMI words finish.
        size_t prefix = 0;
        // After a lost note-off, drain accepted messages before releasing both ports.
        for (size_t i = 0; !overrun && i < events->event_count; ++i) {
            const auto *e = clap_event_list_get(events, i);
            if (e->type == CLAP_EVENT_MIDI) {
                const auto *m = reinterpret_cast<const clap_event_midi_t *>(e);
                auto       *p = m->data;
                if (!m->port_index && p[0] >= 0x80 && p[0] < 0xf0) {
                    bool two = (p[0] & 0xe0) == 0xc0;
                    if (rxCount == rx.words)
                        overrun = true;
                    else if (p[1] < 128 && (two || p[2] < 128))
                        write(rx.slot(rxCount++), 4, (uint32_t(p[0]) << 24) | (p[1] << 16) | (two ? 2 : (p[2] << 8) | 3));
                    continue;
                }
            }
            if (!rxCount && direct.empty() && !ready && prefix < eventLimit) {
                events->event_offsets[prefix++] = events->event_offsets[i];
                continue;
            }
            if (direct.size() >= eventLimit) {
                overrun = true;
                break;
            }
            if (e->type == CLAP_EVENT_MIDI) {
                const auto *m = reinterpret_cast<const clap_event_midi_t *>(e);
                direct.push_back({rxRead + rxCount, m->port_index, {m->data[0], m->data[1], m->data[2]}, {}});
            } else if (e->type == CLAP_EVENT_MIDI_SYSEX) {
                const auto *m = reinterpret_cast<const clap_event_midi_sysex_t *>(e);
                if (!m->size || m->size > CLAP_EVT_MAX_SYSEX_BYTES)
                    throw Fault { "SysEx length", m->size };
                direct.push_back({rxRead + rxCount, m->port_index, {}, {m->buffer, m->buffer + m->size}});
            }
        }
        events->event_count = prefix;
        if (ready)
            dispatch();
        if (!ready && fdcIrq) {
            fdcIrq = false;
            interrupt(0x18);
            dispatch();
        }
        if (!ready && keys.empty() && dial && !dialWait) {
            keys.push_back(uint8_t(0x80 | (dial > 0 ? 0x3a : 0x32)));
            dial += dial > 0 ? -1 : 1;
            dialWait = 50; // IC5 debounces consecutive Inc/Dec presses.
        }
        while (!ready && !keys.empty()) {
            const auto key = keys.front();
            // Tempo and Arpeggio let Pattern bypass IC5's recording lock.
            if ((key & ~0x40) == (0x80 | 0x1f)) {
                const auto transport = read(dram + 0x25b80, 2);
                if (transport == 6 || transport == 7) { // Count-in or recording.
                    keys.erase(keys.begin());
                    continue;
                }
            }
            shift = key & 0x40;
            auto &head = ram[0xa1];
            if (head >= 32 || (head + 1) % 32 == ram[0xa0])
                throw Fault { "Panel queue", head };
            // Mark the release pending before dispatch, which can yield mid-press.
            write(dram + 0x60 + 2 * head, 2, key & ~0x40);
            head = (head + 1) % 32;
            if (key & 0x80)
                keys.front() &= ~0x80;
            else
                keys.erase(keys.begin());
            tasks[5].signal(16);
            dispatch();
        }
        if (!ready)
            shift = false;
        while (!ready && events->event_count < eventLimit && (rxCount || !direct.empty())) {
            if (!direct.empty() && direct.front().after == rxRead) {
                const auto &d = direct.front();
                if (d.sysex.empty())
                    clap_event_list_add_midi(events, d.msg.data(), 3, 0, d.port);
                else
                    clap_event_list_add_sysex(events, d.sysex.data(), d.sysex.size(), 0, d.port);
                direct.pop_front();
                continue;
            }
            rxReady = true;
            tasks[0].signal(2);
            dispatch();
            if (!ready && rxReady)
                throw Fault { "MIDI input busy at tick", now };
        }
        // 48 kHz CLAP stream, inferred 1 kHz timer. Carry partial ticks.
        for (offset = phase; offset < frames; offset += 48)
            if (!ready)
                tick();
        phase = offset - frames;
    } catch (const Fault &e) {
        error = e.message();
        clap_event_list_clear(events);
    }
    output = nullptr;
    return !error.empty() || (!ready && !rxCount && direct.empty() && std::exchange(overrun, false));
}
} // namespace MC80
