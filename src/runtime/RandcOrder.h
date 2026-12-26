// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The order of a `randc` cycle (LRM 18.4.2), which its seed fixes when it starts, so
// that a later `srandom` leaves it alone. libcrv orders the cycles of constrained
// variables by the same definition.
//
// A cycle is over the ordinals 0 to n - 1 of the values that the declaration allows,
// in ascending unsigned order: all of the width, or the named constants of an enum.

#pragma once

#include <bit>
#include <cstdint>

namespace rt_internal {

// The state of one `randc` element, all zero before its first draw.
struct RandcState {
    uint64_t seed;
    // A hash of the values that the constraints permitted in the last call, or 0 for
    // all that the declaration allows.
    uint64_t permitted;
    // For n <= 256 the ordinals taken in the cycle, a bit for each; else used[0] is
    // the number of them.
    uint64_t used[4];
};

inline constexpr uint64_t kRandcGolden = 0x9e3779b97f4a7c15ULL;

inline uint64_t randc_mix(uint64_t z) {
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

// The key of ordinal `k`: the values of a cycle of up to 256 come in ascending order
// of their keys.
inline uint64_t randc_key(uint64_t seed, uint64_t k) {
    return randc_mix(seed + (k + 1) * kRandcGolden);
}

// The ordinal at `position` of a cycle of more than 256, a permutation of 0 to n - 1:
// a bijection on the bits of n - 1, repeated while it lands at n or above.
inline uint64_t randc_permute(uint64_t seed, uint64_t n, uint64_t position) {
    const auto     bits = static_cast<uint32_t>(std::bit_width(n - 1));
    const uint64_t mask = bits >= 64 ? ~0ULL : (1ULL << bits) - 1;
    uint64_t       x    = position;
    do {
        for (uint64_t round = 0; round < 4; ++round) {
            const uint64_t k = randc_mix(seed + (round + 1) * kRandcGolden);
            x                = (x + k) & mask;
            x                = (x * ((k >> 32) | 1)) & mask;
            x ^= x >> ((bits + 1) / 2);
        }
    } while (x >= n);
    return x;
}

} // namespace rt_internal
