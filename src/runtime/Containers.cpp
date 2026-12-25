// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Dynamic arrays, queues and associative arrays.

#include "Element.h"
#include "Gc.h"
#include "RuntimeInternal.h"
#include "Scalar.h"
#include "Sequence.h"
#include "Sort.h"

#include <algorithm>
#include <cassert>
#include <type_traits>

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
    ++h->epoch;
}

// How many of `len` source elements a container with max index `bound` keeps (0 is
// unbounded); reports the overflow, one per assignment, when it drops any.
uint64_t bounded_length(uint64_t len, uint64_t bound, const rt_alloc_site* site) {
    if (bound == 0 || len <= bound + 1) {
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

void clear(rt_assoc* h, const rt_elem_ops* ops) {
    rt_assoc_reset(h, ops);
}

// Hand what `src` owns to `dst`, which gives up what it had, and leave `src` empty. A
// nonblocking assignment commits this way: its value was deep-copied into `src` in the
// Active region, so the NBA region makes no second copy. Both containers changed, so both
// epochs advance, `dst`'s in clear().
template<typename Handle>
void move_contents(Handle* dst, Handle* src, const rt_elem_ops* ops) {
    if (dst == src) {
        return;
    }
    clear(dst, ops);
    const uint64_t dst_epoch = dst->epoch;
    const uint64_t src_epoch = src->epoch;
    *dst                     = *src;
    dst->epoch               = dst_epoch;
    *src                     = Handle{};
    src->epoch               = src_epoch + 1;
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
    clear(h, ops);
    adopt(h, buf, count);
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
    move_contents(dst, src, ops);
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
// pop, insert, delete) and the ring's growth for one of them live in Queue.cpp, which is
// also built as bitcode for the backend to link into a design; what is here works on a
// whole queue.

namespace {

// Make the ring hold `need` elements without growing again. Doubles the capacity as
// rt_queue_grow does, so that appending repeatedly stays amortised O(1).
void reserve(rt_queue* h, uint64_t need, uint64_t stride, const rt_alloc_site* site) {
    if (need <= h->cap) {
        return;
    }
    uint64_t cap = h->cap < 4 ? 4 : h->cap;
    while (cap < need) {
        cap *= 2;
    }
    auto* const    buf = static_cast<uint8_t*>(rt_alloc_elems_checked(cap, stride, site, rt_diag_now()));
    const Sequence s   = sequence_of(h, stride);
    s.copy_bytes(buf, 0, s.len);
    buffer_free(h->base, h->cap * stride);
    h->base = buf;
    h->head = 0;
    h->cap  = cap;
}

} // namespace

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
    reserve(dst, len, ops->stride, site);
    uint64_t from = first;
    sequence_of(dst, ops->stride).runs(dst->len, len, [&](uint8_t* out, uint64_t count) {
        copy_elements(out, sequence_of(src, ops->stride), from, from + count, ops, site);
        from += count;
    });
    dst->len = len;
    if (bound != 0 && len > bound + 1) {
        rt_queue_drop_tail(dst, ops, bound, site);
    }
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
    move_contents(dst, src, ops);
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

// LRM 21.2.1.6 prints a singular element "as [it] would unformatted", which LRM 21.2.1.1 makes
// decimal, in the fewest digits.
extern "C" void rt_container_format_p(rt_string*           out,
                                      const void*          handle,
                                      int32_t              is_queue,
                                      const rt_scalar*     elem,
                                      const rt_alloc_site* site) {
    const Sequence elements = is_queue != 0 ? sequence_of(static_cast<const rt_queue*>(handle), elem->stride)
                                            : sequence_of(static_cast<const rt_dynarr*>(handle), elem->stride);

    clotho::FormatSpec spec{};
    spec.ok        = true;
    spec.conv      = 'd';
    spec.has_width = true; // width 0 => minimal digits (the %0d form)

    std::string s = "'{";
    for (uint64_t i = 0; i < elements.len; ++i) {
        if (i != 0) {
            s += ", ";
        }
        const uint8_t* slot = elements.at(i);
        if (elem->kind == rt_scalar_string) {
            const auto* es = reinterpret_cast<const rt_string*>(slot);
            s += '"';
            s.append(rt_string_data(es), static_cast<size_t>(rt_string_len(es)));
            s += '"';
            continue;
        }
        if (elem->kind == rt_scalar_real) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%g", scalar_real(slot, *elem));
            s += buf;
            continue;
        }
        assert(elem->width <= 64 && "the frontend prints a wider element itself");
        const ScalarWord word = scalar_word(slot, *elem, 0);
        const uint64_t   z    = elem->z_off != 0 ? load_slot_bits(slot + elem->z_off, elem->width, 0, elem->width) : 0;
        const rt_arg     a{ elem->width, elem->is_signed, &word.value, &word.unknown, &z };
        render_arg(s, a, spec);
    }
    s += '}';
    rt_string_assign_bytes(out, s.data(), static_cast<uint64_t>(s.size()), site);
}
namespace {

// The `n` bits (n <= 64) of a little-endian 64-bit plane starting at bit `lo`.
// A null plane (a 2-state value carries no xz / z) reads as all zero.
uint64_t plane_bits(const uint64_t* p, uint32_t lo, uint32_t n) {
    if (p == nullptr || n == 0) {
        return 0;
    }
    const uint32_t w0  = lo / 64;
    const uint32_t off = lo % 64;
    uint64_t       r   = p[w0] >> off;
    if (off != 0 && off + n > 64) {
        r |= p[w0 + 1] << (64 - off);
    }
    return n == 64 ? r : r & ((uint64_t{ 1 } << n) - 1);
}

// Copy the low `w` bits of `src` into `dst` (plane_words(w) words), zero-extended
// above `w`. render_arg requires that zero extension: it clips only the top word,
// so handing it the union's full-width plane under a narrower member width would
// leak the gap and tag bits into the rendered leaf.
void copy_low_bits(std::vector<uint64_t>& dst, const uint64_t* src, uint32_t w) {
    const uint32_t words = plane_words(w);
    dst.assign(words, 0);
    if (src == nullptr) {
        return;
    }
    for (uint32_t k = 0; k < words; ++k) {
        dst[k] = src[k];
    }
    if (w % 64 != 0) {
        dst[words - 1] &= (uint64_t{ 1 } << (w % 64)) - 1;
    }
}

} // namespace

extern "C" void rt_tagged_format_p(rt_string* out, const rt_arg* v, uint32_t width,
                                   uint32_t tag_bits, uint32_t count, const char* const* names,
                                   const uint32_t* name_lens, const uint32_t* widths,
                                   const uint32_t* signs, const rt_alloc_site* site) {
    clotho::FormatSpec spec{};
    spec.ok        = true;
    spec.conv      = 'd';
    spec.has_width = true; // width 0 => minimal digits (the %0d form)

    // A single-member tagged union reserves no tag bits, so its one member is
    // always the selected one.
    const uint64_t tag   = tag_bits == 0 ? 0 : plane_bits(v->val, width - tag_bits, tag_bits);
    const uint64_t tag_x = tag_bits == 0 ? 0 : plane_bits(v->xz, width - tag_bits, tag_bits);

    std::string s;
    if (tag_x != 0 || tag >= count) {
        // No member is valid, so there is no `tag:value` to print. Fall back to the
        // ordinary integral leaf over the whole flat value, which shows the x digits
        // for an uninitialized union rather than inventing a member name.
        std::vector<uint64_t> mv, mx, mz;
        copy_low_bits(mv, v->val, width);
        copy_low_bits(mx, v->xz, width);
        copy_low_bits(mz, v->z, width);
        const rt_arg a{ width, 0, mv.data(), mx.data(), mz.data() };
        render_arg(s, a, spec);
    } else {
        s.append(names[tag], static_cast<size_t>(name_lens[tag]));
        if (const uint32_t mw = widths[tag]; mw != 0) {
            // A void member (width 0) has no element to print, only its tag.
            std::vector<uint64_t> mv, mx, mz;
            copy_low_bits(mv, v->val, mw);
            copy_low_bits(mx, v->xz, mw);
            copy_low_bits(mz, v->z, mw);
            s += ':';
            const rt_arg a{ mw, signs[tag] != 0 ? 1u : 0u, mv.data(), mx.data(), mz.data() };
            render_arg(s, a, spec);
        }
    }
    rt_string_assign_bytes(out, s.data(), static_cast<uint64_t>(s.size()), site);
}

namespace {

// -- Associative arrays (LRM 7.8/7.9) --
//
// The map is keyed by order-preserving key bytes (docs/design/containers.md), so
// hashing / equality / ordering are the same for every key type. The value is the
// element slot bytes (which may carry managed sub-handles, serviced through the
// rt_elem_ops descriptor).

// Unsigned lexicographic order (shorter-is-less on a prefix) — the order the
// backend's normalization is built to make equal to each key kind's LRM order.
struct AssocKeyLess {
    static bool less(std::string_view a, std::string_view b) {
        const size_t n = a.size() < b.size() ? a.size() : b.size();
        const int    c = std::memcmp(a.data(), b.data(), n);
        if (c != 0) {
            return c < 0;
        }
        return a.size() < b.size();
    }
};

// The alloc site of the associative-array operation currently in flight. A
// std::vector reaches its allocator with no room for an extra argument, so the
// slot allocator below reads the site from here rather than carrying it. Single
// writer -- the simulation thread -- which is the assumption g_diag_wheel makes
// too.
const rt_alloc_site* g_assoc_site = nullptr;

// Scoped set/restore of g_assoc_site. Restoring rather than clearing is what
// keeps the innermost site reporting when an element copy recurses into a
// nested associative array.
struct AssocSiteScope {
    const rt_alloc_site* prev;

    explicit AssocSiteScope(const rt_alloc_site* s) : prev(g_assoc_site) { g_assoc_site = s; }
    ~AssocSiteScope() { g_assoc_site = prev; }
    AssocSiteScope(const AssocSiteScope&)            = delete;
    AssocSiteScope& operator=(const AssocSiteScope&) = delete;
};

// std::vector allocator that routes an element-slot buffer through the runtime's
// checked allocator, so an associative array's element heap fails the way every
// other container's does -- a located fatal naming the statement -- instead of
// raising std::bad_alloc inside an entry point reached across a C ABI that has
// no unwind tables to carry it out. Stateless (the site comes from
// g_assoc_site), so slot vectors stay swappable and the map may relocate them.
template <class T>
struct CheckedAlloc {
    using value_type = T;

    CheckedAlloc() = default;
    template <class U>
    constexpr CheckedAlloc(const CheckedAlloc<U>& /*other*/) noexcept {}

    T* allocate(std::size_t n) {
        return static_cast<T*>(rt_alloc_elems_checked(n, sizeof(T), g_assoc_site, rt_diag_now()));
    }
    void deallocate(T* p, std::size_t n) noexcept { buffer_free(p, n * sizeof(T)); }

    template <class U>
    bool operator==(const CheckedAlloc<U>& /*other*/) const noexcept {
        return true;
    }
};

// One element's slot bytes: `stride` of them, owning whatever managed handles
// the element descriptor places inside.
using SlotVec = std::vector<uint8_t, CheckedAlloc<uint8_t>>;

// An entry's key: the normalized key bytes, held in a string whose buffer comes from the
// checked allocator like every other allocation the array owns.
using Key = std::basic_string<char, std::char_traits<char>, CheckedAlloc<char>>;

// Hash and equality over the key bytes, so a lookup compares a span against a Key without
// building one.
struct KeyHash {
    using is_transparent = void;
    using is_avalanching = void;
    uint64_t operator()(std::string_view k) const noexcept {
        return ankerl::unordered_dense::hash<std::string_view>{}(k);
    }
};
struct KeyEqual {
    using is_transparent = void;
    bool operator()(std::string_view a, std::string_view b) const noexcept { return a == b; }
};

using EntryMap = ankerl::unordered_dense::map<Key, SlotVec, KeyHash, KeyEqual,
                                              CheckedAlloc<std::pair<Key, SlotVec>>>;

struct AssocMap {
    EntryMap entries;
    // Traversal index (docs/design/containers.md): while `order_valid`, `order[head..]` holds the
    // position in `entries` of every key, in ascending key order. Positions, not key addresses:
    // growth relocates every Key, and an erase moves only the last entry, into the hole.
    std::vector<uint32_t, CheckedAlloc<uint32_t>> order;
    size_t                                        head        = 0;
    bool                                          order_valid = false;
#ifdef CLOTHO_EXTRA_ASSERTS
    size_t ops_since_check = 0;
#endif
    // The `'{default: v}` value (LRM 7.9.11), returned by a read of an absent
    // key. Per-array state rather than an entry, so it is invisible to
    // num/exists/first/next and survives a.delete(). A new entry starts from it (LRM 7.8.7),
    // but only if a literal gave it: the slot also holds the event that reads of absent keys
    // share, and each entry has an event of its own (Table 6-7).
    SlotVec default_slot;
    bool    has_default   = false;
    bool    default_given = false;

    const Key& key_at(uint32_t pos) const {
        return entries.values()[pos].first;
    }

    void drop_order() {
        order.clear();
        head        = 0;
        order_valid = false;
    }

    void ensure_order() {
        if (order_valid) {
            return;
        }
        assert(entries.size() < UINT32_MAX && "entry positions are 32-bit");
        const auto n = static_cast<uint32_t>(entries.size());
        order.resize(n);
        for (uint32_t i = 0; i < n; ++i) {
            order[i] = i;
        }
        std::sort(order.begin(), order.end(), [this](uint32_t a, uint32_t b) {
            return AssocKeyLess::less(key_at(a), key_at(b));
        });
        head        = 0;
        order_valid = true;
        check_order(true);
    }

    size_t lower_bound(std::string_view k) const {
        const auto first = order.begin() + static_cast<ptrdiff_t>(head);
        return static_cast<size_t>(
          std::partition_point(first, order.end(), [&](uint32_t p) { return AssocKeyLess::less(key_at(p), k); }) -
          order.begin());
    }
    size_t upper_bound(std::string_view k) const {
        const auto first = order.begin() + static_cast<ptrdiff_t>(head);
        return static_cast<size_t>(
          std::partition_point(first, order.end(), [&](uint32_t p) { return !AssocKeyLess::less(k, key_at(p)); }) -
          order.begin());
    }
    size_t order_end() const {
        return order.size();
    }
    const Key* key_in_order(size_t i) const {
        return &key_at(order[i]);
    }

    // The entry at dense position `pos` was just appended.
    void order_insert(uint32_t pos) {
        if (!order_valid) {
            return;
        }
        const size_t at = lower_bound(key_at(pos));
        if (at == head && head > 0) {
            order[--head] = pos;
        } else {
            order.insert(order.begin() + static_cast<ptrdiff_t>(at), pos);
        }
        check_order(false);
    }

    // Call before `entries.erase` of the entry at dense position `pos`: the erase moves the
    // last entry into `pos`, and this repairs the index for both. The index is consistent
    // again only after the erase, so the check is the caller's, after it.
    void order_erase(uint32_t pos) {
        if (!order_valid) {
            return;
        }
        const size_t at = lower_bound(key_at(pos));
        assert(at < order.size() && order[at] == pos && "the erased entry is in the index");
        if (at == head) {
            ++head;
        } else {
            order.erase(order.begin() + static_cast<ptrdiff_t>(at));
        }
        const auto last = static_cast<uint32_t>(entries.size() - 1);
        if (last != pos) {
            const size_t moved = lower_bound(key_at(last));
            assert(moved < order.size() && order[moved] == last && "the moved entry is in the index");
            order[moved] = pos;
        }
        if (head == order.size()) {
            order.clear();
            head = 0;
        } else if (head > order.size() / 2) {
            order.erase(order.begin(), order.begin() + static_cast<ptrdiff_t>(head));
            head = 0;
        }
    }

    // The full check is linear, so outside a fresh build it runs once per `entries.size()`
    // changes: amortized constant per operation, so a build that has it does not turn a drain
    // quadratic.
    void check_order([[maybe_unused]] bool force) {
#ifdef CLOTHO_EXTRA_ASSERTS
        if (!order_valid || (!force && ++ops_since_check < entries.size())) {
            return;
        }
        ops_since_check = 0;
        assert(head <= order.size() && order.size() - head == entries.size() && "the index covers each entry");
        for (size_t i = head; i < order.size(); ++i) {
            assert(order[i] < entries.size() && "an index position is in range");
            assert(i == head || AssocKeyLess::less(key_at(order[i - 1]), key_at(order[i])));
        }
#endif
    }
};

AssocMap* assoc_impl(rt_assoc* h) { return static_cast<AssocMap*>(h->impl); }

// Allocate and construct one AssocMap through the checked allocator. A bare
// `new` raises std::bad_alloc, which cannot propagate out of a runtime entry
// point reached across a C ABI with no unwind tables; this reports the same
// located fatal a dynamic array's failed allocation does.
AssocMap* assoc_new(const rt_alloc_site* site) {
    void* raw = rt_alloc_checked(sizeof(AssocMap), site, rt_diag_now());
    return new (raw) AssocMap();
}

// Makes the empty `slot` an element that holds a copy of the one at `from`.
void slot_copy_construct(SlotVec& slot, const rt_elem_ops* ops, const uint8_t* from, const rt_alloc_site* site) {
    slot.resize(static_cast<size_t>(ops->stride));
    copy_element(ops, slot.data(), from, site);
}

// Deinit every element value through the descriptor, then drop the map.
void assoc_free(AssocMap* m, const rt_elem_ops* ops) {
    if (m == nullptr) {
        return;
    }
    if (ops->kind != rt_elem_pod) {
        for (auto& kv : m->entries) {
            destroy_element(ops, kv.second.data());
        }
        if (m->has_default) {
            destroy_element(ops, m->default_slot.data());
        }
    }
    // Matches assoc_new: the storage came from the checked allocator, so it is
    // destroyed by hand and returned to free() rather than to operator delete.
    m->~AssocMap();
    buffer_free(m, sizeof(AssocMap));
}

// Drop every entry but keep the map alive, so the pattern default survives.
void assoc_clear_entries(AssocMap* m, const rt_elem_ops* ops) {
    if (ops->kind != rt_elem_pod) {
        for (auto& kv : m->entries) {
            destroy_element(ops, kv.second.data());
        }
    }
    m->entries.clear();
    m->drop_order();
}

void assoc_set_span(const Key* k, const uint8_t** out_ptr, uint32_t* out_len) {
    *out_ptr = reinterpret_cast<const uint8_t*>(k->data());
    *out_len = static_cast<uint32_t>(k->size());
}

} // namespace

extern "C" void* rt_assoc_get_ptr(rt_assoc* h, const uint8_t* kptr, uint32_t klen) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr) {
        return nullptr;
    }
    const auto it = m->entries.find(
      std::string_view(reinterpret_cast<const char*>(kptr), static_cast<size_t>(klen)));
    if (it != m->entries.end()) {
        return it->second.data();
    }
    // Absent key: the pattern default when one was set (LRM 7.9.11 -- and no
    // warning), else null so the backend materializes the Table 7-1 element
    // default. Neither creates an entry.
    return m->has_default ? m->default_slot.data() : nullptr;
}

extern "C" void* rt_assoc_put_ptr(rt_assoc* h, const rt_elem_ops* ops, const uint8_t* kptr,
                                  uint32_t klen, const rt_alloc_site* site) {
    const AssocSiteScope scope(site);
    AssocMap*            m = assoc_impl(h);
    if (m == nullptr) {
        m       = assoc_new(site);
        h->impl = m;
    }
    // Looked up by its bytes, so that only a new entry pays for a copy of the key.
    const std::string_view key(reinterpret_cast<const char*>(kptr), static_cast<size_t>(klen));
    const auto             it = m->entries.find(key);
    if (it != m->entries.end()) {
        // The entry already exists, so nothing about the array's shape changes:
        // a plain overwrite of a present key is the one write that leaves every
        // ref valid, and it does not touch the epoch.
        return it->second.data();
    }
    // The entry holds its key while its element is built, so that a collection in the
    // build finds what the key names; its slot stays empty until the element is whole,
    // so that no collection walks a part of one.
    auto&   slot = m->entries[Key(key)];
    SlotVec built;
    if (m->default_given) {
        slot_copy_construct(built, ops, m->default_slot.data(), site);
    } else {
        built.resize(static_cast<size_t>(ops->stride));
        elem_init_unpublished(ops, built.data(), 0, 1);
    }
    slot = std::move(built);
    m->order_insert(static_cast<uint32_t>(m->entries.size() - 1));
    // Creating an entry changes num(), the first/next traversal order and which
    // keys resolve. Slot buffers are separately owned and do not move, so the
    // bump is conservative -- but a ref's guard checks the container, not one
    // slot (docs/design/data-model.md).
    ++h->epoch;
    return slot.data();
}

extern "C" void* rt_assoc_default_ptr(rt_assoc* h, const rt_elem_ops* ops, int given, const rt_alloc_site* site) {
    const AssocSiteScope scope(site);
    AssocMap*            m = assoc_impl(h);
    if (m == nullptr) {
        m       = assoc_new(site);
        h->impl = m;
    }
    if (!m->has_default) {
        m->default_slot.resize(static_cast<size_t>(ops->stride));
        elem_init_unpublished(ops, m->default_slot.data(), 0, 1);
        m->has_default = true;
        // Creating the default changes what a read of an absent key resolves to.
        // Writing through the returned pointer afterwards does not, so only the
        // call that creates the slot bumps.
        ++h->epoch;
    }
    m->default_given |= given != 0;
    return m->default_slot.data();
}

extern "C" int rt_assoc_exists(rt_assoc* h, const uint8_t* kptr, uint32_t klen) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr) {
        return 0;
    }
    return m->entries.contains(
             std::string_view(reinterpret_cast<const char*>(kptr), static_cast<size_t>(klen)))
             ? 1
             : 0;
}

extern "C" void rt_assoc_delete_key(rt_assoc* h, const rt_elem_ops* ops, const uint8_t* kptr,
                                    uint32_t klen) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr) {
        return;
    }
    const auto it = m->entries.find(
      std::string_view(reinterpret_cast<const char*>(kptr), static_cast<size_t>(klen)));
    if (it == m->entries.end()) {
        return;
    }
    if (ops->kind != rt_elem_pod) {
        destroy_element(ops, it->second.data());
    }
    m->order_erase(static_cast<uint32_t>(it - m->entries.begin()));
    m->entries.erase(it);
    m->check_order(false);
    // Reached only when an entry really was erased -- an absent key returned
    // above without touching the epoch.
    ++h->epoch;
}

extern "C" void rt_assoc_delete_all(rt_assoc* h, const rt_elem_ops* ops) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr) {
        // Already empty: nothing is destroyed, so the epoch stays put.
        return;
    }
    ++h->epoch;
    if (m->has_default) {
        // The pattern default outlives the entries (LRM 7.9.11 keeps it
        // independent of the array's contents), so the map has to stay.
        assoc_clear_entries(m, ops);
        return;
    }
    assoc_free(m, ops);
    h->impl = nullptr;
}

extern "C" void rt_assoc_reset(rt_assoc* h, const rt_elem_ops* ops) {
    assoc_free(assoc_impl(h), ops);
    h->impl = nullptr;
    // Advanced, never zeroed, so an epoch is never reused within a run: a ref
    // formed against the discarded contents stays distinguishable from one
    // formed against whatever replaces them. assign and move each call this
    // exactly once, which is where their single bump comes from.
    ++h->epoch;
}

extern "C" uint64_t rt_assoc_num(rt_assoc* h) {
    AssocMap* m = assoc_impl(h);
    return m == nullptr ? 0 : static_cast<uint64_t>(m->entries.size());
}

extern "C" uint32_t rt_assoc_pair(const rt_assoc* a,
                                  const rt_assoc* b,
                                  uint64_t*       pos,
                                  const void**    va,
                                  const void**    vb) {
    const AssocMap* ma  = assoc_impl(const_cast<rt_assoc*>(a));
    const AssocMap* mb  = assoc_impl(const_cast<rt_assoc*>(b));
    const uint64_t  num = ma == nullptr ? 0 : ma->entries.size();
    assert(*pos <= num && "the array did not change between the steps");
    // Of two arrays with as many entries each, neither has a key of its own if every key of one
    // is in the other.
    if (*pos == 0 && num != (mb == nullptr ? 0 : mb->entries.size())) {
        return rt_assoc_pair_differ;
    }
    if (*pos == num) {
        return rt_assoc_pair_none;
    }
    const auto& [key, slot] = ma->entries.values()[static_cast<size_t>((*pos)++)];
    const auto it           = mb->entries.find(key);
    if (it == mb->entries.end()) {
        return rt_assoc_pair_differ;
    }
    *va = slot.data();
    *vb = it->second.data();
    return rt_assoc_pair_found;
}

// The collector's precise walk over an associative array (Runtime.h:934-941). The
// only export of the map's interior, and deliberately the narrowest one that works:
// the entries live in an unordered_dense whose per-entry SlotVec payloads relocate
// on rehash, so an address handed out now is not an address later and no external
// code can iterate the map by address.
//
// Read-only by contract. The visitor marks; it must not insert, erase or resize,
// which would invalidate the iterator this loop holds -- so the entry count is
// captured before the walk and asserted unchanged after it.
extern "C" void rt_assoc_visit(const rt_assoc* h,
                               void (*visit)(void* elem, const uint8_t* key, uint32_t klen,
                                             void* ctx),
                               void* ctx) {
    assert(h != nullptr && "a visit needs an initialized associative-array handle");
    assert(visit != nullptr && "a visit needs a visitor");
    AssocMap* m = assoc_impl(const_cast<rt_assoc*>(h));
    if (m == nullptr) {
        // A null impl IS the empty array -- no map is allocated until the first
        // entry-creating put or default_ptr, and every reader spells that out the
        // same way (rt_assoc_num, :2351-2354; rt_assoc_get_ptr, :2228-2232).
        return;
    }
    [[maybe_unused]] const size_t entries_before = m->entries.size();
    for (auto& kv : m->entries) {
        visit(kv.second.data(), reinterpret_cast<const uint8_t*>(kv.first.data()),
              static_cast<uint32_t>(kv.first.size()), ctx);
    }
    // The pattern default (LRM 7.9.11) is a live element image with no key: a read of
    // ANY absent index yields it, so a class handle inside it is a strong reference
    // just as an entry's is (docs/design/garbage-collection.md). A null `key` is
    // the unambiguous marker for it -- std::string::data() never returns null, not
    // even for the empty string a[""] legitimately produces, so no real entry can
    // present one.
    if (m->has_default) {
        assert(m->default_slot.data() != nullptr && "a present default owns its slot");
        visit(m->default_slot.data(), nullptr, 0, ctx);
    }
    assert(m->entries.size() == entries_before && "a visitor mutated the map");
}

extern "C" int rt_assoc_first(rt_assoc* h, const uint8_t** out_ptr, uint32_t* out_len) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr || m->entries.empty()) {
        return 0;
    }
    m->ensure_order();
    assoc_set_span(m->key_in_order(m->head), out_ptr, out_len);
    return 1;
}

extern "C" int rt_assoc_last(rt_assoc* h, const uint8_t** out_ptr, uint32_t* out_len) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr || m->entries.empty()) {
        return 0;
    }
    m->ensure_order();
    assoc_set_span(m->key_in_order(m->order_end() - 1), out_ptr, out_len);
    return 1;
}

extern "C" int rt_assoc_next(rt_assoc* h, const uint8_t* cur_ptr, uint32_t cur_len,
                             const uint8_t** out_ptr, uint32_t* out_len) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr || m->entries.empty()) {
        return 0;
    }
    const std::string_view cur(reinterpret_cast<const char*>(cur_ptr),
                               static_cast<size_t>(cur_len));
    m->ensure_order();
    // First key strictly greater than `cur`, robust to cur absent.
    const size_t at = m->upper_bound(cur);
    if (at == m->order_end()) {
        return 0;
    }
    assoc_set_span(m->key_in_order(at), out_ptr, out_len);
    return 1;
}

extern "C" int rt_assoc_prev(rt_assoc* h, const uint8_t* cur_ptr, uint32_t cur_len,
                             const uint8_t** out_ptr, uint32_t* out_len) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr || m->entries.empty()) {
        return 0;
    }
    const std::string_view cur(reinterpret_cast<const char*>(cur_ptr),
                               static_cast<size_t>(cur_len));
    m->ensure_order();
    // Largest key strictly less than `cur`: lower_bound, then step back.
    const size_t at = m->lower_bound(cur);
    if (at == m->head) {
        return 0;
    }
    assoc_set_span(m->key_in_order(at - 1), out_ptr, out_len);
    return 1;
}

extern "C" void rt_assoc_assign(rt_assoc* dst, const rt_assoc* src, const rt_elem_ops* ops, const rt_alloc_site* site) {
    if (dst == src) {
        return;
    }
    const AssocSiteScope scope(site);
    // The pattern default is part of the value, so the copy replaces dst's
    // default with src's -- reset, do not delete_all, so that assigning an
    // array with no default clears the target's. That reset is also where dst's
    // single epoch bump for this assignment comes from.
    rt_assoc_reset(dst, ops);
    AssocMap* sm = assoc_impl(const_cast<rt_assoc*>(src));
    if (sm == nullptr || (sm->entries.empty() && !sm->has_default)) {
        return;
    }
    auto* dm  = assoc_new(site);
    dst->impl = dm;
    dm->entries.reserve(sm->entries.size());
    for (const auto& kv : sm->entries) {
        slot_copy_construct(dm->entries[kv.first], ops, kv.second.data(), site);
    }
    if (sm->has_default) {
        slot_copy_construct(dm->default_slot, ops, sm->default_slot.data(), site);
        dm->has_default   = true;
        dm->default_given = sm->default_given;
    }
}

extern "C" void rt_assoc_move(rt_assoc* dst, rt_assoc* src, const rt_elem_ops* ops) {
    move_contents(dst, src, ops);
}

namespace rt_internal {

AssocEntry assoc_entry(const rt_assoc* h, uint64_t i) {
    AssocMap* m = assoc_impl(const_cast<rt_assoc*>(h));
    assert(m != nullptr && i < m->entries.size() && "an entry is within the array");
    m->ensure_order();
    const auto& [key, slot] = m->entries.values()[m->order[m->head + static_cast<size_t>(i)]];
    return { key, const_cast<uint8_t*>(slot.data()) };
}

} // namespace rt_internal

// -- Associative arrays whose key is a struct, an unpacked array or a container --
namespace {

struct EncodedKey {
    const uint8_t* ptr;
    uint32_t       len;
    bool           valid; // false for a key with an x or z bit (LRM 7.8.6)
};

// The bytes stay until the next encode, and no operation needs two keys at once: what one
// runs between encoding a key and its last use of it (creating or destroying an element, a
// collection) never encodes another.
EncodedKey encode_key(const rt_key_table* t, const void* key) {
    static rt_key_buf buf;
    const uint64_t    room = t->fixed_bytes + rt_key_buf_slack;
    if (static_cast<uint64_t>(buf.end - buf.data) < room) {
        rt_key_buf_grow(&buf, buf.data, room);
    }
    const int64_t len = t->encode(t, key, &buf);
    assert(len <= buf.end - buf.data && "an encoder stays within its buffer");
    return { buf.data, static_cast<uint32_t>(len), len >= 0 };
}

} // namespace

extern "C" int rt_assoc_key_valid(const void* key, const rt_key_table* t) {
    return encode_key(t, key).valid ? 1 : 0;
}

extern "C" void* rt_assoc_get_raw(rt_assoc* h, const void* key, const rt_key_table* t) {
    const EncodedKey k = encode_key(t, key);
    return k.valid ? rt_assoc_get_ptr(h, k.ptr, k.len) : nullptr;
}

extern "C" void* rt_assoc_put_raw(rt_assoc*            h,
                                  const rt_elem_ops*   ops,
                                  const void*          key,
                                  const rt_key_table*  t,
                                  const rt_alloc_site* site) {
    const EncodedKey k = encode_key(t, key);
    return k.valid ? rt_assoc_put_ptr(h, ops, k.ptr, k.len, site) : nullptr;
}

extern "C" int rt_assoc_exists_raw(rt_assoc* h, const void* key, const rt_key_table* t) {
    const EncodedKey k = encode_key(t, key);
    return k.valid ? rt_assoc_exists(h, k.ptr, k.len) : 0;
}

extern "C" void rt_assoc_delete_raw(rt_assoc* h, const rt_elem_ops* ops, const void* key, const rt_key_table* t) {
    const EncodedKey k = encode_key(t, key);
    if (k.valid) {
        rt_assoc_delete_key(h, ops, k.ptr, k.len);
    }
}

extern "C" int rt_assoc_step_raw(rt_assoc*            h,
                                 void*                key,
                                 const rt_key_table*  t,
                                 uint32_t             step,
                                 const rt_alloc_site* site) {
    const uint8_t* found = nullptr;
    uint32_t       len   = 0;
    int            got   = 0;
    if (step == rt_assoc_step_first) {
        got = rt_assoc_first(h, &found, &len);
    } else if (step == rt_assoc_step_last) {
        got = rt_assoc_last(h, &found, &len);
    } else if (const EncodedKey k = encode_key(t, key); k.valid) {
        got = step == rt_assoc_step_next ? rt_assoc_next(h, k.ptr, k.len, &found, &len)
                                         : rt_assoc_prev(h, k.ptr, k.len, &found, &len);
    }
    if (got != 0) {
        rt_key_decode(t, found, len, key, site);
    }
    return got;
}
