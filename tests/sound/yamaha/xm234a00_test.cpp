// license:BSD-3-Clause
#include "xm234a00.h"
#include <gtest/gtest.h>

using board = xm234a00::model;
using result = xm234a00::result;

TEST(XM234A00, KeyboardRangesAndEdges)
{
    for (auto model : {board::vl1, board::s80, board::s30, board::cs6x}) {
        int pulses = 0;
        xm234a00 chip(model, [&] { ++pulses; });
        int first = model == board::s80 ? 0x95 : 0xa4;
        int last = model == board::vl1 ? 0xd4 : model == board::s80 ? 0xec : 0xe0;
        EXPECT_EQ(chip.key(-1, 1, 0), result::invalid);
        EXPECT_EQ(chip.key(last - first + 1, 1, 0), result::invalid);
        EXPECT_EQ(chip.key(0, 1, -1), result::invalid);
        EXPECT_EQ(chip.key(0, 1, 8192), result::invalid);
        EXPECT_EQ(chip.key(0, 2, 1), result::invalid);
        if (model != board::vl1) {
            EXPECT_EQ(chip.panel(0, 1), result::invalid);
        }
        EXPECT_EQ(pulses, 0);
        for (int down : {1, 0}) {
            for (int n = first; n <= last; ++n) {
                ASSERT_EQ(chip.key(n - first, down, down ? 8191 : 130), result::accepted);
                ASSERT_EQ(chip.key(n - first, down, 0), result::accepted);
            }
            for (int n = first; n <= last; ++n) {
                for (int byte : {n, down ? 63 : 65, down ? 127 : 2}) {
                    ASSERT_TRUE(chip.irq());
                    ASSERT_EQ(pulses, 1);
                    --pulses;
                    ASSERT_EQ(chip.read(), byte);
                }
            }
            EXPECT_FALSE(chip.irq());
            EXPECT_EQ(pulses, 0);
        }
    }
}

TEST(XM234A00, RetryReleaseAndReset)
{
    xm234a00 chip(board::vl1);
    for (int i = 0; i < 87; ++i)
        ASSERT_EQ(chip.key(0, 1 - i % 2, 1), result::accepted);
    ASSERT_EQ(chip.panel(0, 1), result::accepted);
    EXPECT_EQ(chip.key(0, 0, 1), result::full);
    EXPECT_EQ(chip.read(), 0xa4);
    EXPECT_EQ(chip.key(0, 0, 1), result::full);
    EXPECT_EQ(chip.read(), 0);
    ASSERT_EQ(chip.key(0, 0, 1), result::accepted);
    for (int i = 0; i < 259; ++i)
        chip.read();
    for (int byte : {0x80, 0, 0xa4, 64, 1})
        EXPECT_EQ(chip.read(), byte);
    EXPECT_FALSE(chip.irq());
    ASSERT_EQ(chip.panel(0, 0), result::accepted);
    EXPECT_EQ(chip.read(), 0x81);
    chip.reset();
    EXPECT_FALSE(chip.irq());
    EXPECT_EQ(chip.read(), 0);
}

TEST(XM234A00, PanelRangeAndHeldReset)
{
    xm234a00 chip(board::vl1);
    EXPECT_EQ(chip.panel(-1, 1), result::invalid);
    EXPECT_EQ(chip.panel(50, 1), result::invalid);
    for (int i = 0; i < 50; ++i) {
        ASSERT_EQ(chip.panel(i, 1), result::accepted);
        EXPECT_EQ(chip.read(), 0x80);
        EXPECT_EQ(chip.read(), i);
    }
    ASSERT_EQ(chip.key(0, 1, 1), result::accepted);
    chip.reset();
    ASSERT_EQ(chip.panel(0, 1), result::accepted);
    ASSERT_EQ(chip.key(0, 1, 0), result::accepted);
    ASSERT_EQ(chip.key(0, 0, 0), result::accepted);
    for (int byte : {0x80, 0, 0xa4, 0, 1, 0xa4, 64, 0})
        EXPECT_EQ(chip.read(), byte);
    EXPECT_FALSE(chip.irq());
}
