// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Where the elements of a dynamic array or a queue are.
//
// Also compiled into the runtime bitcode (BitcodeImage.cpp), so this includes only the
// runtime's C interface and the C library.

#pragma once

#include "Runtime.h"

#include <cassert>
#include <cstdint>
#include <cstring>

namespace rt_internal {

// The slot of position `i` in a ring of `cap` slots whose first element is at slot `head`.
// Requires head < cap and i <= cap. A conditional subtract, as in Rust's VecDeque, instead
// of a remainder, which is a 64-bit division on every element access. The backend emits the
// same sequence (BodyEmitter::sequence_slot).
inline uint64_t ring_slot(uint64_t head, uint64_t cap, uint64_t i) {
    const uint64_t s = head + i;
    return s >= cap ? s - cap : s;
}

// The elements of a container by position: `len` of them in a buffer of `cap` slots, the
// first at slot `head`, wrapping at the end of the buffer.
//
// A snapshot of the handle, which a change to the handle's fields ends. Holding it in a
// local also tells the optimizer that storing an element does not change where the next one
// is, which it cannot know of the handle itself.
struct Sequence {
    uint8_t* base;
    uint64_t head;
    uint64_t len;
    uint64_t cap;
    uint64_t stride;

    // Position `len` is the free slot past the last element, if there is one.
    uint8_t* at(uint64_t i) const {
        return base + ring_slot(head, cap, i) * stride;
    }

    // Call `f(first, count)` for each contiguous run of the elements at positions
    // [lo, hi), in order. The ring wraps at most once, so there are at most two.
    template <typename F>
    void runs(uint64_t lo, uint64_t hi, F f) const {
        assert((lo >= hi || (head < cap && hi <= cap)) && "the positions are in the ring");
        while (lo < hi) {
            const uint64_t slot      = ring_slot(head, cap, lo);
            const uint64_t until_end = cap - slot;
            const uint64_t count     = hi - lo < until_end ? hi - lo : until_end;
            f(base + slot * stride, count);
            lo += count;
        }
    }

    // Copy the bytes of the elements at positions [lo, hi) to `out`, one element after the
    // other, and return the end of what was written.
    uint8_t* copy_bytes(uint8_t* out, uint64_t lo, uint64_t hi) const {
        runs(lo, hi, [&](const uint8_t* first, uint64_t count) {
            std::memcpy(out, first, static_cast<size_t>(count * stride));
            out += count * stride;
        });
        return out;
    }
};

// Whether a queue of `len` elements has more than its bound allows: `bound` is the largest
// index of a bounded queue (LRM 7.10.5), and 0 for an unbounded one.
inline bool exceeds_bound(uint64_t len, uint64_t bound) {
    return bound != 0 && len > bound + 1;
}

// Discard the elements past the bound, which every write to a queue owes. Only the test is
// here, so that it is inlined into a design; dropping is rt_queue_drop_tail's.
inline void apply_bound(rt_queue* h, const rt_elem_ops* ops, uint64_t bound, const rt_alloc_site* site) {
    if (exceeds_bound(h->len, bound)) [[unlikely]] {
        rt_queue_drop_tail(h, ops, bound, site);
    }
}

inline Sequence sequence_of(const rt_dynarr* h, uint64_t stride) {
    return { static_cast<uint8_t*>(h->data), 0, h->len, h->len, stride };
}

inline Sequence sequence_of(const rt_queue* h, uint64_t stride) {
    return { static_cast<uint8_t*>(h->base), h->head, h->len, h->cap, stride };
}

} // namespace rt_internal
