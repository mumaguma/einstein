// SPDX-License-Identifier: GPL-2.0-or-later
// Mersenne Twister as used by Einstein Puzzle 2.0.
// Copyright (C) 2003-2005 Alexander Babichev, Flowix
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#pragma once

#include <cstdint>

class Random {
public:
    Random();
    explicit Random(unsigned long seed);

    unsigned long genInt32();
    int genInt(int range);

private:
    static constexpr int N = 624;
    static constexpr int M = 397;
    unsigned long mt[N]{};
    int mti = N + 1;

    void initLong(unsigned long seed);
};
