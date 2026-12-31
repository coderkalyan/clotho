// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The queue engine's element operations (LRM 7.10.2): push, pop, insert and
// delete, plus the two memory-managing halves they call out of line,
// growing the ring and dropping a bounded queue's overflow.
//
// Built twice. The runtime compiles this file like every other source. CMakeLists
// also compiles it to LLVM bitcode (BitcodeImage.cpp) with CLOTHO_BITCODE_IMAGE defined,
// and the backend links the element operations a module calls into that module
// (ir/llvm/RuntimeBitcode.cpp), where the element descriptor is a constant the
// optimizer folds through. Both builds copy and destroy an element with the functions
// of Element.h, so a design computes the same thing whether it calls these functions
// or has them inlined. The two memory-managing functions are runtime-only: the bitcode
// build leaves them out, and a design calls them.
//
// The bitcode build links the same against the JIT host's runtime and an executable's
// libc++ runtime.

#include "Element.h"
#include "Runtime.h"
#include "Sequence.h"

#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// The ring's growth is runtime-only (below), so the bitcode image never names the
// accounting it reports to.
#if !defined(CLOTHO_BITCODE_IMAGE)
#include "GcBuffers.h"
#include "RuntimeInternal.h"
#endif

using rt_internal::apply_bound;
using rt_internal::copy_element;
using rt_internal::destroy_element;
using rt_internal::exceeds_bound;
using rt_internal::Sequence;
using rt_internal::sequence_of;

namespace {

// Move the element at the tail to position `i`, and those from `i` on up by one. A
// relocation: element bytes move, nothing is copied or destroyed. Done in pieces of
// bounded size, because an element is as large as its type. The size keeps the stack
// frame under a page: Windows would make a larger one call a function of its C runtime,
// which the bitcode image cannot refer to.
void q_rotate_tail_to(const Sequence& s, uint64_t i, uint64_t tail) {
    uint8_t piece[2048];
    for (uint64_t at = 0; at < s.stride; at += sizeof(piece)) {
        const uint64_t left = s.stride - at;
        const auto     n    = static_cast<size_t>(left < sizeof(piece) ? left : sizeof(piece));
        std::memcpy(piece, s.at(tail) + at, n);
        for (uint64_t j = tail; j > i; --j) {
            std::memcpy(s.at(j) + at, s.at(j - 1) + at, n);
        }
        std::memcpy(s.at(i) + at, piece, n);
    }
}

// Put a copy of `elem` before position `at <= len`: the one way a single element joins a
// queue. `elem` may be an element of this queue.
[[gnu::always_inline]] inline void q_insert_copy(rt_queue*            h,
                                                 const rt_elem_ops*   ops,
                                                 uint64_t             bound,
                                                 uint64_t             at,
                                                 const void*          elem,
                                                 const rt_alloc_site* site) {
    // A bounded queue discards an element put past its bound and stays as it was (LRM
    // 7.10.5), so no reference into it is outdated (7.10.3).
    if (exceeds_bound(at + 1, bound)) [[unlikely]] {
        rt_queue_discard(h, bound, site);
        return;
    }
    if (h->len == h->cap) [[unlikely]] {
        rt_queue_grow(h, ops, at, elem, site);
    } else if (at == 0 && h->len != 0) {
        h->head = h->head == 0 ? h->cap - 1 : h->head - 1;
        copy_element(ops, sequence_of(h, ops->stride).at(0), elem, site);
    } else {
        // Into the free slot past the tail first: `elem` may be one of those that move.
        const Sequence s = sequence_of(h, ops->stride);
        copy_element(ops, s.at(s.len), elem, site);
        if (at != s.len) {
            q_rotate_tail_to(s, at, s.len);
        }
    }
    h->len += 1;
    apply_bound(h, ops, bound, site);
    // Bumped even when the ring did not have to grow: `len` changed, so q[$]
    // names a different element than it did before.
    ++h->epoch;
}

} // namespace

extern "C" void rt_queue_push_back(rt_queue*            h,
                                   const rt_elem_ops*   ops,
                                   uint64_t             bound,
                                   const void*          elem,
                                   const rt_alloc_site* site) {
    q_insert_copy(h, ops, bound, h->len, elem, site);
}

extern "C" void rt_queue_push_front(rt_queue*            h,
                                    const rt_elem_ops*   ops,
                                    uint64_t             bound,
                                    const void*          elem,
                                    const rt_alloc_site* site) {
    q_insert_copy(h, ops, bound, 0, elem, site);
}

extern "C" void rt_queue_pop_back(rt_queue* h, const rt_elem_ops* ops, void* out) {
    if (h->len == 0) {
        return;
    }
    // Relocation: the element's bytes (and heap ownership) move to `out`; the
    // vacated slot is not destroyed.
    h->len -= 1;
    std::memcpy(out, sequence_of(h, ops->stride).at(h->len), static_cast<size_t>(ops->stride));
    ++h->epoch;
}

extern "C" void rt_queue_pop_front(rt_queue* h, const rt_elem_ops* ops, void* out) {
    if (h->len == 0) {
        return;
    }
    std::memcpy(out, sequence_of(h, ops->stride).at(0), static_cast<size_t>(ops->stride));
    h->head = h->head + 1 == h->cap ? 0 : h->head + 1;
    h->len -= 1;
    ++h->epoch;
}

extern "C" void rt_queue_insert(rt_queue*            h,
                                const rt_elem_ops*   ops,
                                uint64_t             bound,
                                uint64_t             i,
                                const void*          elem,
                                const rt_alloc_site* site) {
    if (i <= h->len) {
        q_insert_copy(h, ops, bound, i, elem, site);
    }
}

extern "C" void rt_queue_delete_idx(rt_queue* h, const rt_elem_ops* ops, uint64_t i) {
    if (i >= h->len) {
        return;
    }
    const Sequence s = sequence_of(h, ops->stride);
    destroy_element(ops, s.at(i));
    // Shift (i, len) down by one over the removed slot (relocation).
    for (uint64_t j = i; j + 1 < s.len; ++j) {
        std::memcpy(s.at(j), s.at(j + 1), static_cast<size_t>(s.stride));
    }
    h->len -= 1;
    ++h->epoch;
}

#if !defined(CLOTHO_BITCODE_IMAGE)
namespace {

// The capacity a ring of `cap` slots grows to for `need` elements. Doubling keeps adding one
// element, or one range, amortised O(1) per element.
uint64_t grown_capacity(uint64_t cap, uint64_t need) {
    uint64_t grown = cap < 4 ? 4 : cap;
    while (grown < need) {
        grown *= 2;
    }
    return grown;
}

// Give the queue the ring `buf` of `cap` slots, which has its elements from slot 0 on, in
// place of the one they were moved from.
void replace_ring(rt_queue* h, uint8_t* buf, uint64_t cap, uint64_t stride) {
    rt_internal::buffer_free(h->base, h->cap * stride);
    h->base = buf;
    h->head = 0;
    h->cap  = cap;
}

} // namespace

void rt_internal::queue_reserve(rt_queue* h, uint64_t need, uint64_t stride, const rt_alloc_site* site) {
    if (need <= h->cap) {
        return;
    }
    const uint64_t cap = grown_capacity(h->cap, need);
    auto* const    buf = static_cast<uint8_t*>(rt_alloc_elems_checked(cap, stride, site, rt_diag_now()));
    sequence_of(h, stride).copy_bytes(buf, 0, h->len);
    replace_ring(h, buf, cap, stride);
}

extern "C" void rt_queue_grow(rt_queue*            h,
                              const rt_elem_ops*   ops,
                              uint64_t             at,
                              const void*          elem,
                              const rt_alloc_site* site) {
    const uint64_t stride = ops->stride;
    assert(h->len == h->cap && "a ring only grows when it is full");
    assert(at <= h->len && "an element goes before a live one or at the end");
    assert(stride > 0 && "an element slot is at least one byte");
    const uint64_t cap = grown_capacity(h->cap, h->len + 1);
    auto* const    buf = static_cast<uint8_t*>(rt_alloc_elems_checked(cap, stride, site, rt_diag_now()));
    // `elem` may lie in the old buffer, so it is copied before anything there moves.
    copy_element(ops, buf + at * stride, elem, site);
    const Sequence s   = sequence_of(h, stride);
    uint8_t* const gap = s.copy_bytes(buf, 0, at);
    s.copy_bytes(gap + stride, at, s.len);
    replace_ring(h, buf, cap, stride);
}

// Truncation is always from the TAIL, so the two push directions lose different
// elements when a full bounded queue overflows:
//   - push_front puts the new element at logical 0, so what gets dropped is the
//     old tail -- the end opposite the push.
//   - push_back puts the new element at logical len, so what gets dropped is the
//     element just pushed, and the push has no visible effect.
// Both fall out of "keep the first bound + 1"; neither direction is special-
// cased below. LRM 7.10.5 discards what lies beyond the bound.
extern "C" void rt_queue_drop_tail(rt_queue* h, const rt_elem_ops* ops, uint64_t bound, const rt_alloc_site* site) {
    assert(exceeds_bound(h->len, bound) && "only a queue past its bound drops its tail");
    rt_queue_overflow_report(site, bound, h->len, rt_diag_now());
    for (uint64_t i = bound + 1; i < h->len; ++i) {
        destroy_element(ops, sequence_of(h, ops->stride).at(i));
    }
    h->len = bound + 1;
}

extern "C" void rt_queue_discard(const rt_queue* h, uint64_t bound, const rt_alloc_site* site) {
    rt_queue_overflow_report(site, bound, h->len + 1, rt_diag_now());
}
#endif
