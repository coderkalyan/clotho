// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Reading a number out of a container's storage.
//
// Also compiled into the runtime bitcode (BitcodeImage.cpp), so this includes only the
// runtime's C interface and the C library.

#pragma once

#include "Runtime.h"

#include <cstdint>
#include <cstring>

namespace rt_internal {

// Bits [at, at + bits) of the little-endian integer at `slot`, which is a whole number of
// 8-byte words, for `bits` in 1 to 64.
inline uint64_t load_bits(const uint8_t* slot, uint32_t at, uint32_t bits) {
    const uint8_t* const p     = slot + at / 64 * 8;
    const uint32_t       shift = at % 64;
    uint64_t             v     = 0;
    std::memcpy(&v, p, sizeof v);
    v >>= shift;
    if (shift + bits > 64) {
        uint64_t above = 0;
        std::memcpy(&above, p + 8, sizeof above);
        v |= above << (64 - shift);
    }
    return v & (~uint64_t{ 0 } >> (64 - bits));
}

// The same for the integer of `size` bits at `slot`, which can be a part of a word.
inline uint64_t load_slot_bits(const uint8_t* slot, uint32_t size, uint32_t at, uint32_t bits) {
    if (size > 64) {
        return load_bits(slot, at, bits);
    }
    uint64_t v = 0;
    std::memcpy(&v, slot, (size + 7) / 8);
    return v >> at & (~uint64_t{ 0 } >> (64 - bits));
}

// 64 bits of an integral scalar: the ones at `at`, or as many as there are.
struct ScalarWord {
    uint64_t value;   // an x or z bit reads as 0 or 1
    uint64_t unknown; // the bits that are x or z
};

inline ScalarWord scalar_word(const uint8_t* slot, const rt_scalar& s, uint32_t at) {
    const uint32_t bits  = s.width - at < 64 ? s.width - at : 64;
    const uint32_t size  = s.four_state != 0 ? 2 * s.width : s.width;
    const uint64_t value = load_slot_bits(slot, size, at, bits);
    return { value, s.four_state != 0 ? value ^ load_slot_bits(slot, size, s.width + at, bits) : 0 };
}

inline double scalar_real(const uint8_t* slot, const rt_scalar& s) {
    if (s.width == 32) {
        float f = 0;
        std::memcpy(&f, slot, sizeof f);
        return static_cast<double>(f);
    }
    double d = 0;
    std::memcpy(&d, slot, sizeof d);
    return d;
}

} // namespace rt_internal
