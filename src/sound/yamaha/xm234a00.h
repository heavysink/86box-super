// license:BSD-3-Clause
// Yamaha XM234A00 event model. Own one per board on the emulation thread.
#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <utility>

class xm234a00 {
public:
    enum class model { vl1, s80, s30, cs6x };
    enum class result { accepted, invalid, full };

    // Schedule a pulse for each new front byte. Do not read synchronously in the callback.
    explicit xm234a00(model board, std::function<void()> on_byte = {})
        : board_(board), notify_(std::move(on_byte)) {}

    void reset()
    {
        head_ = size_ = 0;
        held_.reset();
    }

    bool irq() const { return size_ != 0; }

    std::uint8_t read()
    {
        if (!size_)
            return 0;
        auto value = queue_[head_];
        head_ = (head_ + 1) % queue_.size();
        if (--size_ && notify_)
            notify_();
        return value;
    }

    [[nodiscard]] result key(int index, int down, int ticks)
    {
        // shortcut: S80/S30/CS6x use provisional note offsets until a bus trace is available.
        const int count = board_ == model::vl1 ? 49 : board_ == model::s80 ? 88 : 61;
        if (index < 0 || index >= count || ticks < 0 || ticks > 8191)
            return result::invalid;
        if (board_ == model::vl1 && down && ticks == 0)
            ticks = 1; // The VL1 maps a zero contact time to silent velocity 0.
        const int first = board_ == model::s80 ? 0x95 : 0xa4;
        return transition(index, down, {first + index, (ticks >> 7) | (down ? 0 : 64), ticks & 127});
    }

    // shortcut: add held-button repeat (0x82) and foot switches (0x54-0x57) with the VL1 board.
    [[nodiscard]] result panel(int index, int down)
    {
        if (board_ != model::vl1 || index < 0 || index >= 50)
            return result::invalid;
        return transition(88 + index, down, {down ? 0x80 : 0x81, index});
    }

private:
    result transition(int id, int down, std::initializer_list<int> packet)
    {
        if (down != 0 && down != 1)
            return result::invalid;
        if (held_[id] == down)
            return result::accepted;
        if (packet.size() > queue_.size() - size_)
            return result::full; // Retry the same event after draining bytes.

        const bool idle = !irq();
        held_[id] = down;
        for (int byte : packet) {
            queue_[(head_ + size_) % queue_.size()] = static_cast<std::uint8_t>(byte);
            ++size_;
        }
        if (idle && notify_)
            notify_();
        return result::accepted;
    }

    model board_;
    std::function<void()> notify_;
    std::bitset<88 + 50> held_;
    // shortcut: one full keyboard sweep until physical buffering is measured.
    std::array<std::uint8_t, 3 * 88> queue_{};
    std::size_t head_ = 0, size_ = 0;
};
