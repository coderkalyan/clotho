// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// EXPERIMENT (branch string-stats, not for main). Counts what a run does with
// `string` values and with finalizers, to decide whether string buffers should
// be shared rather than deep-copied on assignment. Printed with --gc-stats.

#pragma once

#include "Runtime.h"

#include <cstdint>
#include <cstring>

namespace rt_internal {

// Length classes. The first is the inline form, which owns no buffer and which
// sharing would not change.
constexpr uint32_t kStrBuckets = 6;

inline uint32_t str_bucket(uint64_t n) {
    return n <= rt_string_inline_cap ? 0 : n <= 64 ? 1 : n <= 128 ? 2 : n <= 256 ? 3 : n <= 1024 ? 4 : 5;
}

// Why a value was copied: the statement kind the backend emitted the copy for.
enum StrCopyKind : uint32_t {
    kStrCopyAssign,
    kStrCopyArgument,
    kStrCopyResult,
    kStrCopyNonblocking,
    kStrCopyMember,
    kStrCopyWatch,
    kStrCopyElement,
    kStrCopyKinds,
};

// Read off the site's diagnostic noun: the backend names each copy site
// "string", "string argument", "string result", "string nonblocking",
// "string member" or "string watch", and a container's element copy carries the
// container's noun.
inline StrCopyKind str_copy_kind(const rt_alloc_site* site) {
    if (site == nullptr || std::strncmp(site->what, "string", 6) != 0) {
        return kStrCopyElement;
    }
    if (site->what[6] == 0) {
        return kStrCopyAssign;
    }
    switch (site->what[7]) {
        case 'a': return kStrCopyArgument;
        case 'r': return kStrCopyResult;
        case 'n': return kStrCopyNonblocking;
        case 'm': return kStrCopyMember;
        case 'w': return kStrCopyWatch;
        default: return kStrCopyAssign;
    }
}

struct StrStats {
    // rt_string_assign with distinct handles: a copy of an existing value, which
    // sharing would turn into a pointer copy.
    uint64_t copy[kStrCopyKinds][kStrBuckets];
    // Of the copies above the inline form: bytes copied, and how many had to
    // allocate the destination's buffer rather than reuse its capacity.
    uint64_t copy_bytes[kStrCopyKinds];
    uint64_t copy_alloc[kStrCopyKinds];
    // rt_string_assign_bytes: a literal, or an associative-array key read back.
    uint64_t from_bytes[kStrBuckets];
    // Every str_assign, the two above included; the rest is text the runtime
    // produced (formatting, substr, conversions, a concatenation through scratch).
    uint64_t write[kStrBuckets];
    // rt_string_concat building its result directly in the destination.
    uint64_t build[kStrBuckets];

    uint64_t allocs;
    uint64_t alloc_bytes;
    uint64_t frees;
    uint64_t free_bytes;
    uint64_t moves;
    uint64_t moves_heap;
    uint64_t deinits;
    uint64_t deinits_heap;

    // Writes into a string's existing bytes, which a shared buffer would have to
    // copy first: putc, toupper / tolower onto itself, and s = {s, ...}.
    uint64_t putc;
    uint64_t recase;
    uint64_t append;

    // Finalizers run, by [a collection | teardown] and by what the object owned:
    // [nothing out of line | string buffers only | a container buffer].
    uint64_t fin[2][3];

    uint64_t collect_ns;
    uint64_t finalize_ns;
    // CLOCK_MONOTONIC at rt_gc_init, to cut a perf profile down to the simulation.
    uint64_t run_begin_ns;
};

extern StrStats g_strstat;

} // namespace rt_internal
