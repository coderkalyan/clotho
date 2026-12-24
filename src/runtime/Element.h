// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Creating, copying and destroying one element of a container, as its descriptor
// (rt_elem_ops) says.
//
// Also compiled into the runtime bitcode (BitcodeImage.cpp), so this includes only the
// runtime's C interface and the C library. There the backend makes a copy of rt_elem_copy and
// rt_elem_destroy for an element type (ir/llvm/RuntimeBitcode.cpp). It unrolls the loop over
// the parts and then inlines the call for each part with its kind known, so in the image these
// stay calls.
//
// Containers call copy_element and destroy_element.

#pragma once

#include "Runtime.h"

#include <cassert>
#include <cstdint>
#include <cstring>

#if defined(CLOTHO_BITCODE_IMAGE)
#define RT_ELEM_CALL [[gnu::noinline]]
#else
#define RT_ELEM_CALL
#endif

namespace rt_internal {

// Whether elements need per-element construction and destruction (anything but raw bytes).
inline bool elem_managed(const rt_elem_ops* o) {
    return o->kind != rt_elem_pod;
}

// Copy the plain bytes at [from, to) of an element: often none, and often only a few, which
// is not worth a call where the number is not a constant.
inline void copy_plain(uint8_t* dst, const uint8_t* src, uint64_t from, uint64_t to) {
    if (from == to) {
        return;
    }
#if !defined(CLOTHO_BITCODE_IMAGE)
    if (to - from <= 64) {
        for (; to - from >= 8; from += 8) {
            std::memcpy(dst + from, src + from, 8);
        }
        for (; from < to; ++from) {
            dst[from] = src[from];
        }
        return;
    }
#endif
    std::memcpy(dst + from, src + from, static_cast<size_t>(to - from));
}

// Make the uninitialized slot `dst` a copy of `src`, for an element that is not an aggregate.
RT_ELEM_CALL inline void copy_part(const rt_elem_ops* o, void* dst, const void* src, const rt_alloc_site* site) {
    switch (o->kind) {
        case rt_elem_string:
            std::memcpy(dst, o->proto, sizeof(rt_string));
            rt_string_assign(static_cast<rt_string*>(dst), static_cast<const rt_string*>(src), site);
            return;
        case rt_elem_dynarr:
            std::memcpy(dst, o->proto, sizeof(rt_dynarr));
            rt_dynarr_assign(static_cast<rt_dynarr*>(dst), static_cast<const rt_dynarr*>(src), o->inner, site);
            return;
        case rt_elem_queue:
            std::memcpy(dst, o->proto, sizeof(rt_queue));
            rt_queue_assign(static_cast<rt_queue*>(dst), static_cast<const rt_queue*>(src), o->inner, o->bound, site);
            return;
        case rt_elem_assoc:
            std::memcpy(dst, o->proto, sizeof(rt_assoc));
            rt_assoc_assign(static_cast<rt_assoc*>(dst), static_cast<const rt_assoc*>(src), o->inner, site);
            return;
        case rt_elem_pod:
        case rt_elem_event:
            // An event is a handle: copying it makes both elements name one event (LRM 15.5.5).
            std::memcpy(dst, src, static_cast<size_t>(o->stride));
            return;
        default:
            assert(false && "a part has a kind, and is not an aggregate");
            return;
    }
}

// Release what the element at `slot` owns, for one that is not an aggregate.
RT_ELEM_CALL inline void destroy_part(const rt_elem_ops* o, void* slot) {
    switch (o->kind) {
        case rt_elem_string:
            rt_string_deinit(static_cast<rt_string*>(slot));
            return;
        case rt_elem_dynarr:
            rt_dynarr_delete(static_cast<rt_dynarr*>(slot), o->inner);
            return;
        case rt_elem_queue:
            rt_queue_delete_all(static_cast<rt_queue*>(slot), o->inner);
            return;
        case rt_elem_assoc:
            rt_assoc_reset(static_cast<rt_assoc*>(slot), o->inner);
            return;
        case rt_elem_pod:
        case rt_elem_event:
            // An event belongs to the collector, which reclaims it once no handle names it
            // (LRM 15.5.5.2).
            return;
        default:
            assert(false && "a part has a kind, and is not an aggregate");
            return;
    }
}

// Construct the default value in the uninitialized slot `slot`.
inline void elem_init(const rt_elem_ops* o, void* slot) {
    std::memcpy(slot, o->proto, static_cast<size_t>(o->stride));
    // LRM Table 6-7: an event's default value is a NEW event, the one value no constant image
    // can hold. Making one can collect, so a caller whose container does not name `slot` yet
    // makes it a root first (elem_init_unpublished in Containers.cpp).
    const auto bind_event = [&](uint64_t offset) {
        const uint64_t event = rt_event_new();
        std::memcpy(static_cast<uint8_t*>(slot) + offset, &event, sizeof event);
    };
    if (o->kind == rt_elem_event) {
        bind_event(0);
    }
    for (uint32_t i = 0; i < o->nleaves; ++i) {
        if (o->leaves[i].ops->kind == rt_elem_event) {
            bind_event(o->leaves[i].offset);
        }
    }
}

} // namespace rt_internal

// copy_element for any descriptor.
extern "C" RT_ELEM_CALL inline void rt_elem_copy(const rt_elem_ops*   o,
                                                 void*                dst,
                                                 const void*          src,
                                                 const rt_alloc_site* site) {
    if (o->kind != rt_elem_aggregate) {
        rt_internal::copy_part(o, dst, src, site);
        return;
    }
    // A leaf is never an aggregate, the leaves are in order of offset, and what lies between
    // them is plain bytes (DesignEmitter::collect_elem_leaves).
    uint8_t* const       to   = static_cast<uint8_t*>(dst);
    const uint8_t* const from = static_cast<const uint8_t*>(src);
    uint64_t             pos  = 0;
#if defined(CLOTHO_BITCODE_IMAGE)
#pragma clang loop unroll(full)
#endif
    for (uint32_t i = 0; i < o->nleaves; ++i) {
        const rt_elem_leaf leaf = o->leaves[i];
        rt_internal::copy_plain(to, from, pos, leaf.offset);
        rt_internal::copy_part(leaf.ops, to + leaf.offset, from + leaf.offset, site);
        pos = leaf.offset + leaf.ops->stride;
    }
    rt_internal::copy_plain(to, from, pos, o->stride);
}

// destroy_element for any descriptor.
extern "C" RT_ELEM_CALL inline void rt_elem_destroy(const rt_elem_ops* o, void* slot) {
    if (o->kind != rt_elem_aggregate) {
        rt_internal::destroy_part(o, slot);
        return;
    }
#if defined(CLOTHO_BITCODE_IMAGE)
#pragma clang loop unroll(full)
#endif
    for (uint32_t i = 0; i < o->nleaves; ++i) {
        rt_internal::destroy_part(o->leaves[i].ops, static_cast<uint8_t*>(slot) + o->leaves[i].offset);
    }
}

namespace rt_internal {

// Make the uninitialized slot `dst` an element that holds a copy of the one at `src`. This
// allocates nothing from the collector, which its callers rely on.
inline void copy_element(const rt_elem_ops* o, void* dst, const void* src, const rt_alloc_site* site) {
#if !defined(CLOTHO_BITCODE_IMAGE)
    if (o->copy != nullptr) {
        o->copy(dst, src, site);
        return;
    }
#endif
    rt_elem_copy(o, dst, src, site);
}

// Release what the element in `slot` owns.
inline void destroy_element(const rt_elem_ops* o, void* slot) {
#if !defined(CLOTHO_BITCODE_IMAGE)
    if (o->destroy != nullptr) {
        o->destroy(slot);
        return;
    }
#endif
    rt_elem_destroy(o, slot);
}

} // namespace rt_internal
