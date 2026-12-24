// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "clap/clap_event_list.h"
#include <array>
#include <deque>
#include <string>
#include <vector>

namespace MC80 {
// IC5 v1.15 only. The Qt loader verifies the image before boot.
class Firmware {
public:
    explicit Firmware(std::vector<uint8_t> flash);
    // True when the caller must release held notes after this block.
    bool        process(clap_event_list_t *events, int frames);
    void        key(int scan, bool shift = false);
    void        turn(int delta);
    bool        lamp(unsigned index) const;
    void        mount(std::vector<uint8_t> image);
    std::string midiTest() const;

    std::array<uint8_t, 54 * 80> lcd { };
    const std::vector<uint8_t>  &disk() const { return media; }
    uint64_t                     writes = 0;
    std::string                  error;

private:
    friend struct FirmwareTest;
    struct Cpu {
        uint32_t r[16] { };
        uint32_t pc = 0, pr = 0, sr = 0, gbr = 0, macl = 0, target = 0;
        bool     delayed = false, suspended = false;
        uint32_t pending = 0, waiting = 0, period = 0, expiry = 0;
        void     signal(uint32_t bits);
    };
    Cpu                       tasks[9];
    uint32_t                  now = 0, timer = 0;
    int                       phase = 0, budget = 0, slice = 0;
    unsigned                  ready = 0;
    bool                      inIrq = false, shift = false;
    std::vector<uint32_t>     locks;
    std::vector<uint8_t>      rom, ram, media;
    std::array<uint8_t, 1024> iram { };
    std::array<uint8_t, 256>  io { };
    std::array<uint8_t, 64>   gate { };
    std::array<uint8_t, 10>   drive { };
    std::vector<uint8_t>      command, result;
    uint8_t                   sense = 0, rate = 0;
    bool                      dmaIrq = false, fdcIrq = false;
    struct MidiBuffer {
        uint32_t base = 0, words = 0, cursor = 0;
        uint32_t slot(unsigned ahead = 0) const;
        void     advance() { cursor = (cursor + 1) % words; }
    };
    MidiBuffer           rx, tx[2];
    unsigned             rxCount = 0;
    uint64_t             rxRead = 0;
    struct Direct {
        uint64_t after;
        uint16_t port;
        std::array<uint8_t, 3> msg;
        std::vector<uint8_t> sysex;
    };
    std::deque<Direct> direct;
    bool                 rxReady = false, loopback = false, overrun = false;
    std::vector<uint8_t> sysex[2];
    unsigned             remaining[2] { };
    std::vector<uint8_t> keys;
    int                  dial = 0, dialWait = 0;
    clap_event_list_t   *output = nullptr;
    int                  offset = 0;

    uint8_t *mappedRegion(uint32_t addr, uint32_t size, bool writable);
    uint8_t *region(uint32_t addr, uint32_t size, bool writable = false);
    uint32_t read(uint32_t addr, unsigned size = 4);
    void     write(uint32_t addr, unsigned size, uint32_t value);
    void     fifo(uint8_t value);
    void     transfer();
    void     interrupt(uint32_t vector);
    void     step(Cpu &cpu);
    void     service(Cpu &cpu);
    Cpu     &task(uint32_t slot);
    void     run(Cpu &cpu, uint32_t stop, int limit);
    void     dispatch();
    void     tick();
    void     transmit(unsigned port, uint32_t word);
};
}
