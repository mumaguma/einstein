// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2003-2005 Alexander Babichev, Flowix
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#include "rng.hpp"

#include <chrono>

namespace {
constexpr unsigned long MATRIX_A = 0x9908b0dfUL;
constexpr unsigned long UPPER_MASK = 0x80000000UL;
constexpr unsigned long LOWER_MASK = 0x7fffffffUL;
}

Random::Random() {
    const auto now = std::chrono::high_resolution_clock::now().time_since_epoch();
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(now).count();
    initLong(static_cast<unsigned long>(us));
}

Random::Random(unsigned long seed) {
    initLong(seed);
}

void Random::initLong(unsigned long s) {
    mt[0] = s & 0xffffffffUL;
    for (mti = 1; mti < N; ++mti) {
        mt[mti] = 1812433253UL * (mt[mti - 1] ^ (mt[mti - 1] >> 30)) + static_cast<unsigned long>(mti);
        mt[mti] &= 0xffffffffUL;
    }
}

unsigned long Random::genInt32() {
    unsigned long y;
    static const unsigned long mag01[2] = {0x0UL, MATRIX_A};

    if (mti >= N) {
        if (mti == N + 1)
            initLong(5489UL);

        int kk;
        for (kk = 0; kk < N - M; ++kk) {
            y = (mt[kk] & UPPER_MASK) | (mt[kk + 1] & LOWER_MASK);
            mt[kk] = mt[kk + M] ^ (y >> 1) ^ mag01[y & 0x1UL];
        }
        for (; kk < N - 1; ++kk) {
            y = (mt[kk] & UPPER_MASK) | (mt[kk + 1] & LOWER_MASK);
            mt[kk] = mt[kk + (M - N)] ^ (y >> 1) ^ mag01[y & 0x1UL];
        }
        y = (mt[N - 1] & UPPER_MASK) | (mt[0] & LOWER_MASK);
        mt[N - 1] = mt[M - 1] ^ (y >> 1) ^ mag01[y & 0x1UL];
        mti = 0;
    }

    y = mt[mti++];
    y ^= (y >> 11);
    y ^= (y << 7) & 0x9d2c5680UL;
    y ^= (y << 15) & 0xefc60000UL;
    y ^= (y >> 18);
    return y;
}

int Random::genInt(int range) {
    const double unit = genInt32() * (1.0 / 4294967296.0);
    return static_cast<int>(unit * range);
}
