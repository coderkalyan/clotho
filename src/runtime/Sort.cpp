// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "Sort.h"

#include "GcBuffers.h"
#include "RuntimeInternal.h"
#include "Scalar.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace rt_internal {

namespace {

constexpr uint64_t kSign = uint64_t{ 1 } << 63;

// Memory for the time of one sort.
class Scratch {
  public:
    Scratch(uint64_t count, uint64_t stride, const rt_alloc_site* site)
        : bytes_(count * stride), data_(rt_alloc_elems_checked(count, stride, site, rt_diag_now())) {}
    ~Scratch() { buffer_free(data_, bytes_); }
    Scratch(const Scratch&)            = delete;
    Scratch& operator=(const Scratch&) = delete;

    void* data() const { return data_; }

  private:
    uint64_t bytes_;
    void*    data_;
};

// A key's leading 64 bits as a number that is smaller for a smaller key, and the position the
// key is at.
struct Ranked {
    uint64_t rank;
    uint64_t pos;
};

// Whether the rank is all there is of a key, so that keys of equal rank are equal.
bool rank_is_whole(const rt_scalar& key) {
    return key.kind == rt_scalar_real || (key.kind == rt_scalar_integral && key.width <= 64);
}

// Set `*rank` to the rank of the key at `slot`. False for a key that the relational operators
// put neither before nor after any other: an integer with an x or z bit (LRM 11.4.4) and a NaN.
bool rank_of(const uint8_t* slot, const rt_scalar& key, uint64_t* rank) {
    switch (key.kind) {
        case rt_scalar_real: {
            const double d = scalar_real(slot, key);
            if (std::isnan(d)) {
                return false;
            }
            // The bits of a real order as its magnitude does. The two zeros are equal.
            const auto bits = std::bit_cast<uint64_t>(d == 0 ? 0.0 : d);
            *rank           = (bits & kSign) != 0 ? ~bits : bits | kSign;
            return true;
        }
        case rt_scalar_string: {
            const auto* const s     = reinterpret_cast<const rt_string*>(slot);
            const uint64_t    len   = rt_string_len(s);
            uint64_t          first = 0;
            std::memcpy(&first, rt_string_data(s), len < 8 ? static_cast<size_t>(len) : 8);
            *rank = __builtin_bswap64(first);
            return true;
        }
        default: {
            const uint32_t top     = (key.width - 1) / 64 * 64;
            uint64_t       unknown = 0;
            for (uint32_t at = 0; key.four_state != 0 && at < top; at += 64) {
                unknown |= scalar_word(slot, key, at).unknown;
            }
            const ScalarWord word = scalar_word(slot, key, top);
            *rank                 = key.is_signed != 0 ? word.value ^ uint64_t{ 1 } << (key.width - top - 1) : word.value;
            return (unknown | word.unknown) == 0;
        }
    }
}

// Compare two keys that have the same rank and are more than it: below zero, zero or above it.
int compare_rest(const uint8_t* a, const uint8_t* b, const rt_scalar& key) {
    if (key.kind == rt_scalar_string) {
        return rt_string_cmp(reinterpret_cast<const rt_string*>(a), reinterpret_cast<const rt_string*>(b));
    }
    for (uint32_t at = (key.width - 1) / 64 * 64; at != 0;) {
        at -= 64;
        const uint64_t x = scalar_word(a, key, at).value;
        const uint64_t y = scalar_word(b, key, at).value;
        if (x != y) {
            return x < y ? -1 : 1;
        }
    }
    return 0;
}

} // namespace

void sort_elements(Sequence elems, Sequence keys, const rt_scalar& key, bool descending, const rt_alloc_site* site) {
    const uint64_t n = std::min(elems.len, keys.len);
    if (n < 2) {
        return;
    }
    const Scratch  ranks(n, sizeof(Ranked), site);
    Ranked* const  all       = static_cast<Ranked*>(ranks.data());
    // The keys that have an order come first in `all`, and the others from its end backwards.
    Ranked*        ordered   = all;
    Ranked*        unordered = all + n;
    const uint64_t flip      = descending ? ~uint64_t{ 0 } : 0;
    for (uint64_t i = 0; i < n; ++i) {
        uint64_t rank = 0;
        if (rank_of(keys.at(i), key, &rank)) {
            *ordered++ = { rank ^ flip, i };
        } else {
            *--unordered = { 0, i };
        }
    }
    std::reverse(unordered, all + n);
    // The position decides between equal keys, in both directions.
    if (rank_is_whole(key)) {
        std::sort(all, ordered, [](const Ranked& a, const Ranked& b) {
            return a.rank != b.rank ? a.rank < b.rank : a.pos < b.pos;
        });
    } else {
        std::sort(all, ordered, [&](const Ranked& a, const Ranked& b) {
            if (a.rank != b.rank) {
                return a.rank < b.rank;
            }
            const int c = compare_rest(keys.at(a.pos), keys.at(b.pos), key);
            return c != 0 ? (c < 0) != descending : a.pos < b.pos;
        });
    }
    // The LRM gives the keys without an order no place. Clotho takes all of them as equal, an
    // integer with an x or z bit as below every other and a NaN as above every other
    // (docs/design/containers.md, docs/LRM_NOTES.md note 48).
    const bool unordered_first = (key.kind == rt_scalar_integral) != descending;

    const uint64_t stride = elems.stride;
    const Scratch  sorted(n, stride, site);
    auto*          out  = static_cast<uint8_t*>(sorted.data());
    const auto     take = [&](const Ranked* first, const Ranked* last) {
        for (; first != last; ++first, out += stride) {
            std::memcpy(out, elems.at(first->pos), static_cast<size_t>(stride));
        }
    };
    if (unordered_first) {
        take(unordered, all + n);
    }
    take(all, ordered);
    if (!unordered_first) {
        take(unordered, all + n);
    }
    const auto* in = static_cast<const uint8_t*>(sorted.data());
    elems.runs(0, n, [&](uint8_t* first, uint64_t count) {
        std::memcpy(first, in, static_cast<size_t>(count * stride));
        in += count * stride;
    });
}

} // namespace rt_internal
