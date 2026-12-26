// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Dynamic arrays and queues.

#include "Element.h"
#include "Gc.h"
#include "GcBuffers.h"
#include "Runtime.h"
#include "RuntimeInternal.h"
#include "Scalar.h"
#include "Sequence.h"
#include "Sort.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

using namespace rt_internal;

namespace {

// Whether an element's power-on image is all zero bytes. True of every 2-state
// element; false of a 4-state one (its x image sets the may plane) and of a
// string (an empty inline string records its remaining capacity). A zero image
// is precisely what calloc returns, so a caller filling `count` of them can
// allocate zeroed instead and skip the fill -- which for a large array means
// the pages arrive on first touch rather than all at once.
bool proto_is_zero(const rt_elem_ops* o) {
    const auto* p = static_cast<const uint8_t*>(o->proto);
    for (uint64_t i = 0; i < o->stride; ++i) {
        if (p[i] != 0) {
            return false;
        }
    }
    return true;
}

// Whether default-constructing an element allocates from the collector: it makes a new
// object for each event in it (LRM Table 6-7). The leaf table is flattened.
bool elem_makes_events(const rt_elem_ops* o) {
    if (o->kind == rt_elem_event) {
        return true;
    }
    for (uint32_t i = 0; i < o->nleaves; ++i) {
        if (o->leaves[i].ops->kind == rt_elem_event) {
            return true;
        }
    }
    return false;
}

} // namespace

struct rt_rand_modes {
    // Entries to each element of the container.
    uint64_t stride = 1;
    // Nonzero for an entry whose mode is the opposite of its array's. Entries past the
    // end have the array's.
    std::vector<uint8_t> flipped;
};

namespace {

rt_rand_modes*& modes_of(void* h, uint64_t queue) {
    return queue != 0 ? static_cast<rt_queue*>(h)->modes : static_cast<rt_dynarr*>(h)->modes;
}

} // namespace

extern "C" void rt_rand_modes_insert(rt_rand_modes* m, uint64_t i) {
    if (i * m->stride < m->flipped.size()) {
        m->flipped.insert(m->flipped.begin() + static_cast<ptrdiff_t>(i * m->stride), m->stride, 0);
    }
}

extern "C" void rt_rand_modes_erase(rt_rand_modes* m, uint64_t i) {
    if (i * m->stride < m->flipped.size()) {
        const auto first = m->flipped.begin() + static_cast<ptrdiff_t>(i * m->stride);
        const auto rest  = static_cast<uint64_t>(m->flipped.end() - first);
        m->flipped.erase(first, first + static_cast<ptrdiff_t>(std::min(m->stride, rest)));
    }
}

extern "C" void rt_rand_modes_truncate(rt_rand_modes* m, uint64_t n) {
    if (n * m->stride < m->flipped.size()) {
        m->flipped.resize(n * m->stride);
    }
}

extern "C" void rt_rand_modes_free(void* h, uint64_t queue) {
    delete std::exchange(modes_of(h, queue), nullptr);
}

extern "C" uint64_t rt_rand_flipped(const void* h, uint64_t queue, uint64_t i) {
    const rt_rand_modes* const m = h != nullptr ? modes_of(const_cast<void*>(h), queue) : nullptr;
    if (m == nullptr) {
        return 0;
    }
    if (i == UINT64_MAX) {
        return std::ranges::any_of(m->flipped, [](uint8_t f) { return f != 0; }) ? 1 : 0;
    }
    return i < m->flipped.size() ? m->flipped[i] : 0;
}

extern "C" void rt_rand_flip(void* h, uint64_t queue, uint64_t i, uint64_t flipped, uint64_t stride) {
    if (h == nullptr) {
        return;
    }
    rt_rand_modes*& m = modes_of(h, queue);
    if (m == nullptr) {
        if (flipped == 0) {
            return;
        }
        m = new rt_rand_modes{ .stride = stride };
    }
    if (i >= m->flipped.size()) {
        if (flipped == 0) {
            return;
        }
        m->flipped.resize(i + 1);
    }
    m->flipped[i] = flipped != 0;
}

extern "C" void rt_rand_unflip(void* h, uint64_t queue) {
    if (rt_rand_modes* const m = h != nullptr ? modes_of(h, queue) : nullptr; m != nullptr) {
        m->flipped.clear();
    }
}

namespace rt_internal {

// Default-constructs the elements [first, count) of `buf`, whose elements before `first`
// are already constructed. Where constructing allocates from the collector, the rest is
// zeroed and the buffer is a root until the last element is made.
void elem_init_unpublished(const rt_elem_ops* o, uint8_t* buf, uint64_t first, uint64_t count) {
    const bool rooted = first < count && elem_makes_events(o);
    if (rooted) {
        std::memset(buf + first * o->stride, 0, static_cast<size_t>((count - first) * o->stride));
        rt_gc_build_begin(buf, count * o->stride);
    }
    for (uint64_t i = first; i < count; ++i) {
        // elem_init, not a memcpy of the prototype: a managed element may need
        // per-slot construction (an event element binds its own object).
        elem_init(o, buf + i * o->stride);
    }
    if (rooted) {
        rt_gc_build_end(buf);
    }
}

} // namespace rt_internal

namespace {

// -- What dynamic arrays and queues have in common --
//
// A Sequence says where the elements are. What an operation does to the handle around them
// (its buffer, its relocation epoch, a queue's bound) is written once for both handle types.

// Copy the elements of `src` at positions [lo, hi) into the uninitialized buffer `out`, one
// after the other.
void copy_elements(uint8_t*             out,
                   Sequence             src,
                   uint64_t             lo,
                   uint64_t             hi,
                   const rt_elem_ops*   ops,
                   const rt_alloc_site* site) {
    if (!elem_managed(ops)) {
        src.copy_bytes(out, lo, hi);
        return;
    }
    src.runs(lo, hi, [&](const uint8_t* first, uint64_t count) {
        for (uint64_t i = 0; i < count; ++i) {
            copy_element(ops, out, first + i * src.stride, site);
            out += src.stride;
        }
    });
}

// Give the handle a buffer of exactly `n` elements. The one it had is not freed.
void adopt(rt_dynarr* h, void* buf, uint64_t n) {
    h->data = buf;
    h->len  = n;
}

void adopt(rt_queue* h, void* buf, uint64_t n) {
    h->base = buf;
    h->head = 0;
    h->len  = n;
    h->cap  = n;
}

// Destroy the elements, free the buffer and leave the container empty. The epoch is
// advanced, never zeroed, so none is reused within a run. An assignment, a move and a new[]
// each come through here once, which is where the single bump they owe comes from.
template<typename Handle>
void clear(Handle* h, const rt_elem_ops* ops) {
    const Sequence s = sequence_of(h, ops->stride);
    if (elem_managed(ops)) {
        for (uint64_t i = 0; i < s.len; ++i) {
            destroy_element(ops, s.at(i));
        }
    }
    buffer_free(s.base, s.cap * s.stride);
    adopt(h, nullptr, 0);
    if (h->modes != nullptr) [[unlikely]] {
        rt_rand_modes_truncate(h->modes, 0);
    }
    ++h->epoch;
}

// How many of `len` source elements a container with max index `bound` keeps (0 is
// unbounded); reports the overflow, one per assignment, when it drops any.
uint64_t bounded_length(uint64_t len, uint64_t bound, const rt_alloc_site* site) {
    if (!exceeds_bound(len, bound)) {
        return len;
    }
    rt_queue_overflow_report(site, bound, len, rt_diag_now());
    return bound + 1;
}

// dst = src, a deep copy, for any two of the handle types.
template<typename Dst, typename Src>
void assign(Dst* dst, const Src* src, const rt_elem_ops* ops, uint64_t bound, const rt_alloc_site* site) {
    if constexpr (std::is_same_v<Dst, Src>) {
        if (dst == src) {
            return;
        }
    }
    clear(dst, ops);
    if (src->len == 0) {
        return;
    }
    const uint64_t n   = bounded_length(src->len, bound, site);
    auto*          buf = static_cast<uint8_t*>(rt_alloc_elems_checked(n, ops->stride, site, rt_diag_now()));
    copy_elements(buf, sequence_of(src, ops->stride), 0, n, ops, site);
    adopt(dst, buf, n);
}

} // namespace

// -- Dynamic arrays (LRM 7.5) --

extern "C" void rt_dynarr_new(rt_dynarr* h, const rt_elem_ops* ops, int64_t n,
                              const rt_alloc_site* site) {
    if (n < 0) {
        rt_alloc_negative(n, site, rt_diag_now());
    }
    clear(h, ops);
    if (n == 0) {
        return;
    }
    const uint64_t count  = static_cast<uint64_t>(n);
    const uint64_t stride = ops->stride;
    // Scanning the prototype costs `stride` bytes against a fill of
    // `count * stride`, so it is worth it for every array but a singleton.
    if (!elem_managed(ops) && count > 1 && proto_is_zero(ops)) {
        adopt(h, rt_zalloc_elems_checked(count, stride, site, rt_diag_now()), count);
        return;
    }
    auto* buf = static_cast<uint8_t*>(rt_alloc_elems_checked(count, stride, site, rt_diag_now()));
    elem_init_unpublished(ops, buf, 0, count);
    adopt(h, buf, count);
}

extern "C" void rt_dynarr_new_copy(rt_dynarr* h, const rt_elem_ops* ops, int64_t n,
                                   const rt_dynarr* src, const rt_alloc_site* site) {
    if (n < 0) {
        rt_alloc_negative(n, site, rt_diag_now());
    }
    // Build the new buffer before destroying `h`'s old one: a self-resize
    // (`a = new[n](a)`) aliases src == h, so the old elements must stay live
    // through the deep copy.
    const uint64_t count  = static_cast<uint64_t>(n);
    const uint64_t stride = ops->stride;
    const uint64_t copy   = src->len < count ? src->len : count;
    // A grow-resize of plain elements fills the tail with the prototype; when
    // that image is zero the allocator can supply it, which for a large grow is
    // the difference between touching every new page and touching none.
    const bool zeroed = !elem_managed(ops) && count > copy + 1 && proto_is_zero(ops);
    uint8_t* buf = static_cast<uint8_t*>(
        zeroed ? rt_zalloc_elems_checked(count, stride, site, rt_diag_now())
               : rt_alloc_elems_checked(count, stride, site, rt_diag_now()));
    copy_elements(buf, sequence_of(src, stride), 0, copy, ops, site);
    if (!zeroed) {
        elem_init_unpublished(ops, buf, copy, count);
    }
    // `new[n](a)` of the array itself keeps the elements it copies, with their modes.
    rt_rand_modes* const kept = src == h ? std::exchange(h->modes, nullptr) : nullptr;
    clear(h, ops);
    adopt(h, buf, count);
    if (kept != nullptr) {
        h->modes = kept;
        rt_rand_modes_truncate(kept, copy);
    }
}

extern "C" void rt_dynarr_delete(rt_dynarr* h, const rt_elem_ops* ops) {
    clear(h, ops);
}

extern "C" void rt_dynarr_assign(rt_dynarr* dst, const rt_dynarr* src, const rt_elem_ops* ops,
                                 const rt_alloc_site* site) {
    assign(dst, src, ops, /*bound=*/0, site);
}

extern "C" void rt_dynarr_assign_queue(rt_dynarr*           dst,
                                       const rt_queue*      src,
                                       const rt_elem_ops*   ops,
                                       const rt_alloc_site* site) {
    assign(dst, src, ops, /*bound=*/0, site);
}

extern "C" void rt_dynarr_move(rt_dynarr* dst, rt_dynarr* src, const rt_elem_ops* ops) {
    move_contents(dst, src, [&](rt_dynarr* h) { clear(h, ops); });
}

namespace {

// -- Array ordering methods (LRM 7.12.2) --
//
// They move whole slots and copy no element, so they work on an element of any type.

// Swap two `stride`-byte element slots through a caller-provided scratch slot.
void swap_slots(uint8_t* a, uint8_t* b, uint64_t stride, uint8_t* tmp) {
    std::memcpy(tmp, a, static_cast<size_t>(stride));
    std::memcpy(a, b, static_cast<size_t>(stride));
    std::memcpy(b, tmp, static_cast<size_t>(stride));
}

void reverse_elements(Sequence s) {
    std::vector<uint8_t> tmp(static_cast<size_t>(s.stride));
    for (uint64_t i = 0, j = s.len - 1; i < j; ++i, --j) {
        swap_slots(s.at(i), s.at(j), s.stride, tmp.data());
    }
}

// Fisher-Yates. The LRM does not fix the permutation (18.13-class tool-private), only that
// it draw from the process RNG; a modulo index reduction is sufficient.
void shuffle_elements(Sequence s, uint64_t* rng) {
    std::vector<uint8_t> tmp(static_cast<size_t>(s.stride));
    for (uint64_t i = s.len - 1; i > 0; --i) {
        const uint64_t j = xoshiro_next(rng) % (i + 1);
        swap_slots(s.at(i), s.at(j), s.stride, tmp.data());
    }
}

// The epoch of the container in the slot `p`, or null if the slot does not hold one.
uint64_t* epoch_in(const rt_elem_ops* o, uint8_t* p) {
    switch (o->kind) {
        case rt_elem_dynarr:
            return &reinterpret_cast<rt_dynarr*>(p)->epoch;
        case rt_elem_queue:
            return &reinterpret_cast<rt_queue*>(p)->epoch;
        case rt_elem_assoc:
            return &reinterpret_cast<rt_assoc*>(p)->epoch;
        default:
            return nullptr;
    }
}

// Whether an element is a container or has one as a member.
bool holds_container(const rt_elem_ops* ops) {
    const auto is_container = [](uint32_t kind) {
        return kind == rt_elem_dynarr || kind == rt_elem_queue || kind == rt_elem_assoc;
    };
    return is_container(ops->kind) ||
           std::any_of(ops->leaves, ops->leaves + ops->nleaves, [&](const rt_elem_leaf& leaf) {
               return is_container(leaf.ops->kind);
           });
}

// Call `f` for the epoch of each container that is an element of `s` or a member of one.
template<typename F>
void each_inner_epoch(Sequence s, const rt_elem_ops* ops, F f) {
    const auto visit = [&](const rt_elem_ops* o, uint8_t* p) {
        if (uint64_t* const epoch = epoch_in(o, p)) {
            f(epoch);
        }
    };
    for (uint64_t i = 0; i < s.len; ++i) {
        uint8_t* const slot = s.at(i);
        visit(ops, slot);
        for (uint32_t k = 0; k < ops->nleaves; ++k) {
            visit(ops->leaves[k].ops, slot + ops->leaves[k].offset);
        }
    }
}

// Run `f` on the elements of a container it reorders. LRM 13.5.2 lists what makes a `ref` to an
// element outdated, and an ordering method is not in the list, so the container's epoch stays.
// The `ref` stays with the position, whatever element comes to it. One into a container inside
// an element has the address of a buffer that is now at another position. Clotho cannot follow
// it, so its next use has to stop the run: the epoch of each inner container advances past any
// it can have had.
template<typename Handle, typename F>
void reorder(Handle* h, const rt_elem_ops* ops, F f) {
    const Sequence s = sequence_of(h, ops->stride);
    if (s.len < 2) {
        return;
    }
    f(s);
    if (!holds_container(ops)) {
        return;
    }
    uint64_t newest = 0;
    each_inner_epoch(s, ops, [&](const uint64_t* epoch) { newest = std::max(newest, *epoch); });
    each_inner_epoch(s, ops, [&](uint64_t* epoch) { *epoch = newest + 1; });
}

template<typename Handle>
void sort(Handle*              h,
          const rt_elem_ops*   ops,
          const rt_dynarr*     keys,
          const rt_scalar*     key,
          uint32_t             descending,
          const rt_alloc_site* site) {
    reorder(h, ops, [&](Sequence s) {
        sort_elements(s, keys != nullptr ? sequence_of(keys, key->stride) : s, *key, descending != 0, site);
    });
}

} // namespace

extern "C" void rt_dynarr_reverse(rt_dynarr* h, const rt_elem_ops* ops) {
    reorder(h, ops, reverse_elements);
}

extern "C" void rt_dynarr_sort(rt_dynarr*           h,
                               const rt_elem_ops*   ops,
                               const rt_dynarr*     keys,
                               const rt_scalar*     key,
                               uint32_t             descending,
                               const rt_alloc_site* site) {
    sort(h, ops, keys, key, descending, site);
}

extern "C" void rt_dynarr_shuffle(rt_dynarr* h, const rt_elem_ops* ops, uint64_t* rng) {
    reorder(h, ops, [&](Sequence s) { shuffle_elements(s, rng); });
}

// -- Queues (LRM 7.10) --
//
// A queue is a growable ring buffer: `base` holds `cap` element slots, the first live
// element at slot `head`. The operations that change a queue one element at a time (push,
// pop, insert, delete) and the ring's growth live in Queue.cpp, which is
// also built as bitcode for the backend to link into a design; what is here works on a
// whole queue.

extern "C" void rt_queue_append_range(rt_queue*            dst,
                                      const rt_queue*      src,
                                      const rt_elem_ops*   ops,
                                      uint64_t             bound,
                                      int64_t              lo,
                                      int64_t              hi,
                                      const rt_alloc_site* site) {
    assert(dst != src && "the source is not changed while it is read");
    const auto first = static_cast<uint64_t>(std::max<int64_t>(lo, 0));
    const auto end   = static_cast<uint64_t>(std::min(hi, static_cast<int64_t>(src->len) - 1) + 1);
    if (hi < 0 || first >= end) {
        return;
    }
    const uint64_t len = dst->len + (end - first);
    queue_reserve(dst, len, ops->stride, site);
    uint64_t from = first;
    sequence_of(dst, ops->stride).runs(dst->len, len, [&](uint8_t* out, uint64_t count) {
        copy_elements(out, sequence_of(src, ops->stride), from, from + count, ops, site);
        from += count;
    });
    dst->len = len;
    apply_bound(dst, ops, bound, site);
    ++dst->epoch;
}

extern "C" void rt_queue_delete_all(rt_queue* h, const rt_elem_ops* ops) {
    clear(h, ops);
}

extern "C" void rt_queue_assign(rt_queue* dst, const rt_queue* src, const rt_elem_ops* ops, uint64_t bound,
                                const rt_alloc_site* site) {
    assign(dst, src, ops, bound, site);
}

extern "C" void rt_queue_assign_dynarr(rt_queue* dst, const rt_dynarr* src, const rt_elem_ops* ops,
                                       uint64_t bound, const rt_alloc_site* site) {
    assign(dst, src, ops, bound, site);
}

extern "C" void rt_queue_move(rt_queue* dst, rt_queue* src, const rt_elem_ops* ops) {
    move_contents(dst, src, [&](rt_queue* h) { clear(h, ops); });
}

extern "C" void rt_queue_reverse(rt_queue* h, const rt_elem_ops* ops) {
    reorder(h, ops, reverse_elements);
}

extern "C" void rt_queue_sort(rt_queue*            h,
                              const rt_elem_ops*   ops,
                              const rt_dynarr*     keys,
                              const rt_scalar*     key,
                              uint32_t             descending,
                              const rt_alloc_site* site) {
    sort(h, ops, keys, key, descending, site);
}

extern "C" void rt_queue_shuffle(rt_queue* h, const rt_elem_ops* ops, uint64_t* rng) {
    reorder(h, ops, [&](Sequence s) { shuffle_elements(s, rng); });
}
