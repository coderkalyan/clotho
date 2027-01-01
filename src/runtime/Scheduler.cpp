// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Simulation kernel: time wheel, run loop, processes, nonblocking updates, finish.

#include "Element.h"
#include "Gc.h"
#include "RuntimeInternal.h"
#include "Trace.h"

using namespace rt_internal;

namespace {

const RuntimeWheel* unwrap(const rt_wheel* w) {
    return &reinterpret_cast<const WheelState*>(w->storage)->wheel;
}

clotho::Timer& unwrap(rt_timer* t) {
    return *reinterpret_cast<clotho::Timer*>(t);
}

struct NbaChunk {
    std::unique_ptr<uint8_t[]> bytes;
    size_t                     size = 0;
    uint8_t*                   used = nullptr; // the end of its records, once another chunk follows
};

constexpr size_t nba_chunk_bytes = size_t{ 64 } << 10;
// Left free at the end of a chunk, so that the end of its records is an address in it and not that
// of a chunk allocated right behind it: rt_nba_log compares such addresses.
constexpr size_t nba_chunk_tail = 8;

std::vector<NbaChunk> nba_chunks; // oldest first; records are appended to the last
std::vector<NbaChunk> nba_spare;  // all of nba_chunk_bytes

// What rt_nba_wake_later was asked for in this pass, in the order of the first request of each.
using NbaWake = std::pair<void (*)(void*), void*>;
ankerl::unordered_dense::set<NbaWake> nba_wakes;

// Recent requests, in front of the set: a loop that writes two arrays asks for the same wakes once
// for each element.
struct NbaWakeSeen {
    NbaWake  wake;
    uint64_t pass = 0;
};
std::array<NbaWakeSeen, 256> nba_wakes_seen;
uint64_t                     nba_pass = 1; // never that of an entry left by an earlier pass or run

} // namespace

extern "C" {
rt_nba_log_state rt_nba_log = {};
}

extern "C" void* rt_nba_grow(uint32_t size) {
    assert(size % 8 == 0 && size >= sizeof(rt_nba_rec) && "a record has a header and keeps the next one aligned");
    const bool idle = rt_nba_log.at == rt_nba_log.start;
    if (idle) {
        // The records of the first chunk start at rt_nba_log.start, so an empty one cannot stay.
        assert(nba_chunks.size() <= 1 && "a commit keeps only the chunks that hold records, or one");
        for (NbaChunk& empty : nba_chunks) {
            if (empty.size == nba_chunk_bytes) {
                nba_spare.push_back(std::move(empty));
            }
        }
        nba_chunks.clear();
    } else {
        nba_chunks.back().used = rt_nba_log.at;
    }
    if (size + nba_chunk_tail <= nba_chunk_bytes && !nba_spare.empty()) {
        nba_chunks.push_back(std::move(nba_spare.back()));
        nba_spare.pop_back();
    } else {
        const size_t bytes = std::max(size + nba_chunk_tail, nba_chunk_bytes);
        nba_chunks.push_back({ .bytes = std::make_unique_for_overwrite<uint8_t[]>(bytes), .size = bytes });
    }
    uint8_t* const rec = nba_chunks.back().bytes.get();
    if (idle) {
        rt_nba_log.start = rec;
    }
    rt_nba_log.at  = rec + size;
    rt_nba_log.end = rec + nba_chunks.back().size - nba_chunk_tail;
    return rec;
}

namespace {

// The end of a pass: what rt_nba_wake_later was asked for, and the released updates it performed.
void run_nba_wakes() {
    // Clearing the set takes time in its capacity, which one large pass can leave big.
    if (!nba_wakes.empty()) {
        for (const auto& [wake, owner] : nba_wakes) {
            wake(owner);
        }
        nba_wakes.clear();
        ++nba_pass;
    }
}

void forget_performed_updates();
void close_nba_batch();

} // namespace

extern "C" void rt_nba_commit(void* to) {
    close_nba_batch();
    uint8_t* const stop = static_cast<uint8_t*>(to);
    size_t         done = 0; // chunks with nothing left
    for (uint8_t* rec = rt_nba_log.start;; rec = nba_chunks[done].bytes.get()) {
        // A commit appends, which can add chunks, so none is held by reference across one.
        uint8_t* const first = nba_chunks[done].bytes.get();
        const bool     last  = stop > first && stop < first + nba_chunks[done].size;
        uint8_t* const end   = last ? stop : nba_chunks[done].used;
        while (rec != end) {
            assert(rec < end && "a commit function stops at the end it was given");
            rec = static_cast<uint8_t*>(reinterpret_cast<const rt_nba_rec*>(rec)->kind->commit(rec, end));
        }
        if (last) {
            break;
        }
        ++done;
    }
    rt_nba_log.start = stop;
    if (rt_nba_log.at == stop) {
        rt_nba_log.at = rt_nba_log.start = nba_chunks[done].bytes.get();
    } else if (done + 1 < nba_chunks.size() && nba_chunks[done].used == stop) {
        ++done;
        rt_nba_log.start = nba_chunks[done].bytes.get();
    }
    for (size_t k = 0; k < done; ++k) {
        if (nba_chunks[k].size == nba_chunk_bytes) {
            nba_spare.push_back(std::move(nba_chunks[k]));
        }
    }
    nba_chunks.erase(nba_chunks.begin(), nba_chunks.begin() + static_cast<ptrdiff_t>(done));
    forget_performed_updates();
    run_nba_wakes();
}

extern "C" void rt_nba_wake_later(void (*wake)(void* owner), void* owner) {
    // Both are aligned addresses, so their low bits say little.
    const auto    bits = (reinterpret_cast<uintptr_t>(wake) >> 4) ^ (reinterpret_cast<uintptr_t>(owner) >> 6);
    NbaWakeSeen&  seen = nba_wakes_seen[bits % nba_wakes_seen.size()];
    const NbaWake request{ wake, owner };
    if (seen.pass == nba_pass && seen.wake == request) {
        return;
    }
    seen = { .wake = request, .pass = nba_pass };
    nba_wakes.insert(request);
}

namespace {

// A record of the log on its own, from the statement that fills it to its release (Runtime.h,
// rt_nba_wait). The record follows, and then the ids of the triggers it waits for.
struct NbaWaiting {
    rt_timer timer; // first: the wheel hands it back
    union {
        // Of the list of records that are roots of the collector.
        struct {
            NbaWaiting* prev;
            NbaWaiting* next;
        } root;
        // Of a continuous assignment (LRM 10.3.3), marked `delayed`, which is never a root.
        struct {
            uint64_t epoch;
            uint32_t site;
        } inertial;
    };
    uint64_t count;       // of the occurrences left
    uint32_t bytes;       // of the block
    uint32_t seq;         // the order the statements executed in
    uint32_t n_ids   : 30; // of the triggers
    uint32_t rooted  : 1;  // on the list
    uint32_t delayed : 1;  // of a continuous assignment

    rt_nba_rec* update() {
        return reinterpret_cast<rt_nba_rec*>(this + 1);
    }
    uint32_t* ids() {
        return reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(this + 1) + update()->kind->size);
    }
    static NbaWaiting* of(void* rec) {
        return static_cast<NbaWaiting*>(rec) - 1;
    }
};
static_assert(sizeof(NbaWaiting) % 8 == 0, "the record is aligned as in the log");

constexpr size_t nba_block_step = 16;

std::vector<std::unique_ptr<uint8_t[]>> nba_blocks;      // all ever made in the run
std::vector<std::vector<NbaWaiting*>>   nba_blocks_free; // by size in steps
NbaWaiting*                             nba_rooted = nullptr;
uint32_t                                nba_seq    = 0;
uint32_t                                nba_moments    = 0; // how many there were
uint32_t                                nba_moment     = 0; // the present one
uint32_t                                nba_net_moment = 0; // the one the event net being evaluated belongs to

// The updates released at one moment are one record of the log, a batch of members of
// `nba_released`, so that they can be put in order when it is performed.
struct NbaBatch {
    rt_nba_rec header;
    uint64_t   first;
    uint32_t   count;
    uint32_t   sorted;
};
std::vector<NbaWaiting*> nba_released;
uint64_t                 nba_released_base = 0; // the number of its first
uint64_t                 nba_performed     = 0; // the number after the last one performed

// The batch that a release of the same moment joins, while it is the last record of the log.
struct OpenBatch {
    NbaBatch* batch;
    uint32_t  moment;
};
std::optional<OpenBatch> nba_open;

void* perform_batch(void* rec, void* end);

const rt_nba_kind nba_batch_kind{ .commit         = perform_batch,
                                  .size           = sizeof(NbaBatch),
                                  .leaf           = 0,
                                  .roots          = RT_NBA_NO_ROOTS,
                                  .offset         = 0,
                                  .container_kind = 0,
                                  .ops            = nullptr };

// Its commit is the design's (rt_run_init).
rt_nba_kind nba_event_kind{ .commit         = nullptr,
                            .size           = sizeof(rt_nba_rec),
                            .leaf           = 0,
                            .roots          = RT_NBA_EVENT,
                            .offset         = 0,
                            .container_kind = 0,
                            .ops            = nullptr };

void* nba_append(uint32_t size) {
    if (static_cast<size_t>(rt_nba_log.end - rt_nba_log.at) < size) {
        return rt_nba_grow(size);
    }
    void* const rec = rt_nba_log.at;
    rt_nba_log.at += size;
    return rec;
}

void nba_root(NbaWaiting* w) {
    w->rooted    = 1;
    w->root.prev = nullptr;
    w->root.next = nba_rooted;
    if (nba_rooted != nullptr) {
        nba_rooted->root.prev = w;
    }
    nba_rooted = w;
}

void nba_unroot(NbaWaiting* w) {
    if (w->rooted == 0) {
        return;
    }
    const auto [prev, next]                          = w->root;
    (prev != nullptr ? prev->root.next : nba_rooted) = next;
    if (next != nullptr) {
        next->root.prev = prev;
    }
    w->rooted = 0;
}

// Calls `visit` on every record of the log that is not performed yet, oldest first, but not on
// the members of a batch.
void nba_visit_log(void (*visit)(rt_nba_rec* rec)) {
    for (size_t c = 0; c < nba_chunks.size(); ++c) {
        uint8_t* const end = c + 1 == nba_chunks.size() ? rt_nba_log.at : nba_chunks[c].used;
        for (uint8_t* rec = c == 0 ? rt_nba_log.start : nba_chunks[c].bytes.get(); rec != end;) {
            auto* const header = reinterpret_cast<rt_nba_rec*>(rec);
            visit(header);
            rec += header->kind->size;
        }
    }
}

// Releases the memory of an update that is never performed.
void nba_discard(rt_nba_rec* rec) {
    const rt_nba_kind& kind = *rec->kind;
    if (kind.ops != nullptr) {
        destroy_element(kind.ops, reinterpret_cast<uint8_t*>(rec) + kind.offset);
    }
}

void nba_free(NbaWaiting* w) {
    nba_unroot(w);
    nba_blocks_free[w->bytes / nba_block_step].push_back(w);
}

#ifdef CLOTHO_EXTRA_ASSERTS
void trace_release(NbaWaiting* w, uint32_t path, uint32_t moment) {
    rt_nba_rec* const rec = w->update();
    if (rec->kind == &nba_event_kind) {
        rt_trace_pend(rec->owner, w->seq, moment);
    } else if (rec->kind->ops == nullptr) { // the trace follows no string or container
        rt_trace_nba_release(rec, path, moment);
    }
}
#endif

// Creates the update of `w`. `moment` is 0 for one that is a moment of its own.
void nba_release(NbaWaiting* w, uint32_t moment) {
    nba_unroot(w); // the log keeps what its records hold
    if (nba_open && nba_open->moment == moment && rt_nba_log.at == reinterpret_cast<uint8_t*>(nba_open->batch + 1)) {
        NbaBatch& b = *nba_open->batch;
        if (nba_released.back()->seq > w->seq) {
            b.sorted = 0;
        }
        ++b.count;
    } else {
        auto* const b = static_cast<NbaBatch*>(nba_append(sizeof(NbaBatch)));
        *b            = { .header = { .kind = &nba_batch_kind, .owner = nullptr },
                          .first  = nba_released_base + nba_released.size(),
                          .count  = 1,
                          .sorted = 1 };
        nba_open.reset();
        if (moment != 0) {
            nba_open = OpenBatch{ .batch = b, .moment = moment };
        }
    }
    nba_released.push_back(w);
}

// Performs the update of `w` and ends its life.
void nba_perform(NbaWaiting* w) {
    rt_nba_rec* const rec  = w->update();
    const uint32_t    size = rec->kind->size;
    rec->kind->commit(rec, reinterpret_cast<uint8_t*>(rec) + size);
#ifdef CLOTHO_EXTRA_ASSERTS
    rt_trace_inertial_applied(rec);
#endif
    nba_free(w);
}

void sort_by_statement(std::span<NbaWaiting*> updates) {
    std::ranges::sort(updates, {}, &NbaWaiting::seq);
}

// Whether no later evaluation has descheduled the delayed update `w`. Defined with the
// sites below.
bool inertial_current(const NbaWaiting* w);

void* perform_batch(void* rec, void*) {
    auto* const batch = static_cast<NbaBatch*>(rec);
    const auto  first = static_cast<size_t>(batch->first - nba_released_base);
    if (batch->sorted == 0) {
        sort_by_statement(std::span(nba_released).subspan(first, batch->count));
    }
    for (uint32_t k = 0; k < batch->count; ++k) {
        // An update can release others, which grows the list.
        NbaWaiting* const w = nba_released[first + k];
        ++nba_performed;
        if (w->delayed != 0) {
            // A delay of zero ticks: the update can be descheduled after its release too.
            const bool current = inertial_current(w);
#ifdef CLOTHO_EXTRA_ASSERTS
            rt_trace_inertial_fire(w->update(), current ? 1 : 0);
#endif
            if (!current) {
                nba_free(w);
                continue;
            }
        }
        nba_perform(w);
    }
    return batch + 1;
}

// Those released from now on belong to a later pass.
void close_nba_batch() {
    nba_open.reset();
}

void forget_performed_updates() {
    const auto done = static_cast<ptrdiff_t>(nba_performed - nba_released_base);
    nba_released.erase(nba_released.begin(), nba_released.begin() + done);
    nba_released_base = nba_performed;
}

// One occurrence of an event is counted by every record that waits for its trigger.
struct NbaWait {
    NbaWaiting* waiting;
    // It waits for event objects alone, so the collector reaches it from them and not as a root.
    bool weak;
};
// A dense (signal, edge) id indexes the first, and one with RT_TRIG_EVENT, by the rest, the second.
std::vector<std::vector<NbaWait>> nba_waits;
std::vector<std::vector<NbaWait>> nba_waits_event;

std::vector<NbaWait>& nba_waits_of(uint32_t id) {
    auto&          v   = (id & RT_TRIG_EVENT) != 0 ? nba_waits_event : nba_waits;
    const uint32_t idx = id & ~static_cast<uint32_t>(RT_TRIG_EVENT);
    if (idx >= v.size()) {
        v.resize(idx + 1);
    }
    return v[idx];
}

// Whether `w` waits for a trigger other than `id`.
bool nba_waits_elsewhere(NbaWaiting* w, uint32_t id) {
    return std::ranges::any_of(std::span(w->ids(), w->n_ids), [&](uint32_t other) {
        return other != id && std::ranges::contains(nba_waits_of(other), w, &NbaWait::waiting);
    });
}

// Per inertial continuous-assignment site (LRM 10.3.3): the current deschedule
// epoch and whether a store is currently in flight (so a same-value change
// keeps its timer, LRM 10.3.3 step b). The pending VALUE itself lives in
// `inertial_bufs` below, not here — this struct never sizes with the site's
// width, so it stays fixed-size regardless of net width.
struct InertialState {
    uint64_t epoch   = 0;
    bool     pending = false;
};
std::vector<InertialState> inertial_states; // indexed by dense site id

// Per inertial site, the persistent byte buffer holding the last value armed
// (rt_inertial_buf). Sized once, on the site's first call — a site's width is
// fixed after elaboration, so this never resizes again. The backend owns the
// byte layout (mm plane [+ z plane]) and does every value compare itself via
// `icmp` on values loaded from this buffer; the runtime never interprets these
// bytes.
std::vector<std::unique_ptr<unsigned char[]>> inertial_bufs;      // indexed by dense site id
std::vector<uint32_t>                         inertial_buf_bytes; // allocated size of each, parallel
std::vector<NbaWaiting*>                      inertial_due;       // of this tick

bool inertial_current(const NbaWaiting* w) {
    return w->inertial.epoch == inertial_states[w->inertial.site].epoch;
}

} // namespace

extern "C" void* rt_nba_wait(uint32_t size, uint32_t events) {
    const size_t need = sizeof(NbaWaiting) + size + events * sizeof(uint32_t);
    const size_t step = (need + nba_block_step - 1) / nba_block_step;
    if (step >= nba_blocks_free.size()) {
        nba_blocks_free.resize(step + 1);
    }
    std::vector<NbaWaiting*>& free = nba_blocks_free[step];
    void*                     block;
    if (free.empty()) {
        nba_blocks.push_back(std::make_unique_for_overwrite<uint8_t[]>(step * nba_block_step));
        block = nba_blocks.back().get();
    } else {
        block = free.back();
        free.pop_back();
    }
    auto* const w = new (block) NbaWaiting{};
    w->bytes      = static_cast<uint32_t>(step * nba_block_step);
    w->seq        = nba_seq++;
    return w->update();
}

namespace {

void nba_timer_fired(rt_timer* timer, void*) {
    auto* const w = reinterpret_cast<NbaWaiting*>(timer);
#ifdef CLOTHO_EXTRA_ASSERTS
    trace_release(w, RT_TRACE_NBA_TIMER, nba_moment);
#endif
    nba_release(w, nba_moment);
}

} // namespace

extern "C" void rt_nba_after(rt_wheel* wheel, void* rec, uint64_t ticks) {
    NbaWaiting* const w = NbaWaiting::of(rec);
    if (ticks == 0) {
#ifdef CLOTHO_EXTRA_ASSERTS
        trace_release(w, RT_TRACE_NBA_TIMER, 0);
#endif
        nba_release(w, 0);
        return;
    }
    if (w->update()->kind->roots != RT_NBA_NO_ROOTS) {
        nba_root(w);
    }
    rt_wheel_schedule_rel(wheel, &w->timer, ticks, nba_timer_fired);
}

extern "C" void rt_nba_on_any(void* rec, uint64_t count, const uint32_t* ids, uint32_t n) {
    NbaWaiting* const w = NbaWaiting::of(rec);
    w->count            = count;
    if (count == 0) {
#ifdef CLOTHO_EXTRA_ASSERTS
        trace_release(w, RT_TRACE_NBA_EVENT, 0);
#endif
        nba_release(w, 0);
        return;
    }
    // Two listed events can be one object (LRM 15.5.5.1), whose occurrence counts once.
    for (const uint32_t id : std::span(ids, n)) {
        if (!std::ranges::contains(std::span(w->ids(), w->n_ids), id)) {
            w->ids()[w->n_ids++] = id;
        }
    }
    const std::span<const uint32_t> waits(w->ids(), w->n_ids);
    // One that waits for event objects alone can only be released through one of them. As a root,
    // a record whose value leads back to its own event would hold both for the rest of the run.
    const bool weak = std::ranges::all_of(waits, [](uint32_t id) { return (id & RT_TRIG_EVENT) != 0; });
    if (!weak && w->update()->kind->roots != RT_NBA_NO_ROOTS) {
        nba_root(w);
    }
    for (const uint32_t id : waits) {
        nba_waits_of(id).push_back({ w, weak });
    }
}

extern "C" void rt_nba_on(void* rec, uint64_t count, uint32_t id) {
    rt_nba_on_any(rec, count, &id, 1);
}

extern "C" void rt_nba_trigger(uint32_t id) {
    size_t kept = 0;
    // A release takes the record off its other lists, never off this one.
    for (size_t k = 0; k < nba_waits_of(id).size(); ++k) {
        const NbaWait     wait = nba_waits_of(id)[k];
        NbaWaiting* const w    = wait.waiting;
        if (--w->count != 0) {
            nba_waits_of(id)[kept++] = wait;
            continue;
        }
#ifdef CLOTHO_EXTRA_ASSERTS
        trace_release(w, RT_TRACE_NBA_EVENT, nba_moment);
#endif
        nba_release(w, nba_moment);
        for (const uint32_t other : std::span(w->ids(), w->n_ids)) {
            if (other != id) {
                std::erase_if(nba_waits_of(other), [&](const NbaWait& o) { return o.waiting == w; });
            }
        }
    }
    nba_waits_of(id).resize(kept);
}

extern "C" void rt_nba_moment(void) {
    nba_moment = ++nba_moments;
}

extern "C" uint32_t rt_nba_net_enter(void) {
    return std::exchange(nba_net_moment, nba_moment);
}

extern "C" void rt_nba_net_changed(void) {
    nba_moment = nba_net_moment;
}

extern "C" void rt_nba_net_leave(uint32_t outer) {
    nba_moment     = nba_net_moment;
    nba_net_moment = outer;
}

extern "C" void rt_nba_event(uint64_t event) {
    if (event == 0) {
        return;
    }
#ifdef CLOTHO_EXTRA_ASSERTS
    rt_trace_pend(reinterpret_cast<const void*>(event), 0, 0);
#endif
    *static_cast<rt_nba_rec*>(nba_append(sizeof(rt_nba_rec))) = { .kind  = &nba_event_kind,
                                                                  .owner = reinterpret_cast<void*>(event) };
}

extern "C" void rt_nba_event_after(rt_wheel* wheel, uint64_t event, uint64_t ticks) {
    if (ticks == 0) {
        rt_nba_event(event);
        return;
    }
    if (event == 0) {
        return;
    }
    auto* const rec = static_cast<rt_nba_rec*>(rt_nba_wait(sizeof(rt_nba_rec), 0));
    *rec            = { .kind = &nba_event_kind, .owner = reinterpret_cast<void*>(event) };
    rt_nba_after(wheel, rec, ticks);
}

extern "C" void rt_nba_event_on(uint64_t event, uint64_t count, uint32_t id) {
    if (event == 0) {
        return;
    }
    auto* const rec = static_cast<rt_nba_rec*>(rt_nba_wait(sizeof(rt_nba_rec), 1));
    *rec            = { .kind = &nba_event_kind, .owner = reinterpret_cast<void*>(event) };
    rt_nba_on(rec, count, id);
}

extern "C" void* rt_inertial_buf(uint32_t idx, uint32_t nbytes) {
    if (idx >= inertial_bufs.size()) {
        inertial_bufs.resize(idx + 1);
        inertial_buf_bytes.resize(inertial_bufs.size(), 0);
    }
    if (!inertial_bufs[idx] || inertial_buf_bytes[idx] < nbytes) {
        // The buffers outlive a design: one
        // is sized to the site's monomorphized pending-value width, and the next
        // design reuses the dense id for a possibly wider one.
        inertial_bufs[idx]     = std::make_unique<unsigned char[]>(nbytes);
        inertial_buf_bytes[idx] = nbytes;
    }
    return inertial_bufs[idx].get();
}

namespace {

// The decision of rt_inertial_decide, before the trace is told of it.
uint64_t inertial_decide(uint32_t idx, uint32_t same_as_pending, uint32_t same_as_cur) {
    if (idx >= inertial_states.size()) {
        inertial_states.resize(idx + 1);
    }
    InertialState& s = inertial_states[idx];
    // LRM 10.3.3 step b: if the new RHS equals the value already scheduled to
    // propagate, keep the existing timer running — do not reschedule.
    if (s.pending && same_as_pending) {
        return 0;
    }
    // Any other change deschedules the pending store: bump the epoch so a stale
    // record still on the wheel is dropped when it fires (inertial_fired).
    s.epoch++;
    // LRM 10.3.3 step c: the new RHS already equals the current net value, so
    // schedule nothing (and there is no longer a pending store).
    if (same_as_cur) {
        s.pending = false;
        return 0;
    }
    // LRM 10.3.3 step d: arm a fresh store; the caller stamps this epoch and
    // stores the new planes into rt_inertial_buf's buffer.
    s.pending = true;
    return s.epoch;
}

} // namespace

extern "C" uint64_t rt_inertial_decide(uint32_t idx, uint32_t same_as_pending, uint32_t same_as_cur) {
    const uint64_t epoch = inertial_decide(idx, same_as_pending, same_as_cur);
#ifdef CLOTHO_EXTRA_ASSERTS
    // Whether this is LRM 10.3.3 is the trace's to say (TraceCheck.cpp, R16).
    rt_trace_inertial_decide(idx, same_as_pending, same_as_cur, epoch);
#endif
    return epoch;
}

namespace {

void inertial_fired(rt_timer* timer, void*) {
    auto* const w       = reinterpret_cast<NbaWaiting*>(timer);
    const bool  current = inertial_current(w);
#ifdef CLOTHO_EXTRA_ASSERTS
    rt_trace_inertial_fire(w->update(), current ? 1 : 0);
#endif
    if (current) {
        inertial_due.push_back(w);
    } else {
        nba_free(w); // descheduled by a later change
    }
}

} // namespace

extern "C" void rt_inertial_after(rt_wheel* wheel, void* rec, uint64_t ticks, uint32_t idx, uint64_t epoch) {
    NbaWaiting* const w = NbaWaiting::of(rec);
    w->inertial         = { .epoch = epoch, .site = idx };
    assert(w->update()->kind->roots == RT_NBA_NO_ROOTS && "a net holds no handle");
    if (ticks == 0) {
        // LRM 10.3.3 names no region for the update of a zero delay. It is performed in the NBA region of
        // the time step (#856).
        w->delayed = 1;
        nba_release(w, 0);
        return;
    }
    rt_wheel_schedule_rel(wheel, &w->timer, ticks, inertial_fired);
}

extern "C" void rt_inertial_commit(void) {
    if (inertial_due.empty()) {
        return;
    }
    sort_by_statement(inertial_due);
    for (NbaWaiting* const w : inertial_due) {
        nba_perform(w);
    }
    inertial_due.clear();
    run_nba_wakes();
}

namespace {

// Discards every update that is not performed, those in the log and those that wait. Only for the
// end of a run, while the design's element descriptors still exist; rt_nba_reset forgets them.
void nba_discard_pending() {
    nba_visit_log(nba_discard);
    ankerl::unordered_dense::set<const void*> free;
    for (const std::vector<NbaWaiting*>& blocks : nba_blocks_free) {
        free.insert(blocks.begin(), blocks.end());
    }
    // Every other block holds an update: waiting, or released and not yet performed.
    for (const std::unique_ptr<uint8_t[]>& block : nba_blocks) {
        if (!free.contains(block.get())) {
            nba_discard(reinterpret_cast<NbaWaiting*>(block.get())->update());
        }
    }
}

} // namespace

extern "C" void rt_nba_reset(void) {
    nba_chunks.clear();
    nba_spare.clear();
    nba_wakes.clear();
    ++nba_pass;
    rt_nba_log = {};
    nba_blocks_free.clear();
    nba_blocks.clear();
    nba_rooted = nullptr;
    nba_seq    = 0;
    nba_moments    = 0;
    nba_moment     = 0;
    nba_net_moment = 0;
    nba_released.clear();
    nba_released_base = 0;
    nba_performed     = 0;
    nba_open.reset();
    nba_waits.clear();
    nba_waits_event.clear();
    inertial_states.clear();
    inertial_due.clear();
}

void rt_internal::nba_visit(void (*visit)(rt_nba_rec* rec)) {
    nba_visit_log(visit);
    for (size_t k = static_cast<size_t>(nba_performed - nba_released_base); k < nba_released.size(); ++k) {
        visit(nba_released[k]->update());
    }
    for (NbaWaiting* w = nba_rooted; w != nullptr; w = w->root.next) {
        visit(w->update());
    }
}

extern "C" void rt_wheel_init(rt_wheel* wheel) {
    new (wheel->storage) WheelState;
}

extern "C" void rt_wheel_deinit(rt_wheel* wheel) {
    state_of(wheel)->~WheelState();
}

extern "C" uint64_t rt_wheel_now(const rt_wheel* wheel) {
    return unwrap(wheel)->now();
}

extern "C" void rt_wheel_schedule(rt_wheel* wheel, rt_timer* timer, uint64_t deadline, rt_timer_fn on_expire) {
    unwrap(wheel)->schedule(unwrap(timer), deadline, on_expire);
}

extern "C" void rt_wheel_schedule_rel(rt_wheel* wheel, rt_timer* timer, uint64_t delay, rt_timer_fn on_expire) {
    // now + delay computed runtime-side so a #delay crosses the ABI once, not
    // twice (rt_wheel_now then rt_wheel_schedule).
    //
    // The sum saturates at the last instant, 2**64 - 1: a delay that would land past
    // the end of time is never reached, and wrapping it would fire it in the past
    // (a delay of 2**64 - 1 at time 5 would fire at 4). A saturated timer fires at
    // the last instant, after everything else. At the last instant itself nothing
    // lies ahead, so the timer is not armed and its waiter stays parked. Only the
    // overflow test is on the hot path: it is the carry of the add.
    RuntimeWheel&  w        = *unwrap(wheel);
    const uint64_t now      = w.now();
    uint64_t       deadline = now + delay;
    if (deadline < now) [[unlikely]] {
        if (now == UINT64_MAX) {
            return;
        }
        deadline = UINT64_MAX;
    }
    w.schedule(unwrap(timer), deadline, on_expire);
}

extern "C" void rt_wheel_tick(rt_wheel* wheel, void* ctx) {
    rt_nba_moment(); // what one tick releases
    unwrap(wheel)->tick(ctx);
}
namespace {

// Why rt_wheel_advance refused to start the next time step, for rt_sim_run to tell
// the ways a run ends from outside the design apart.
enum class Halt : uint8_t { None, StopTime, Interrupt, Trace };

Halt g_halt = Halt::None;

// The stop tick of "no stop time armed". An armed stop tick is clamped below it
// (rt_run), so it is never confused with one. The last instant is a time a step can
// reach (a delay past the end of time saturates there, rt_wheel_schedule_rel), so
// "no tick can reach it" is not what makes it a sentinel.
constexpr uint64_t kNoStopTick = RuntimeWheel::never;

// The last tick that runs once `--stop-time` has armed one (rt_run).
uint64_t g_stop_tick = kNoStopTick;

// The host's step hook and its argument (rt_run_config::step_hook).
void (*g_step_hook)(void*) = nullptr;
void* g_step_hook_arg      = nullptr;

// Set by the SIGINT handler rt_sim_run installs and read at the time-step
// boundary. volatile sig_atomic_t is the one type the language lets a signal
// handler write.
volatile std::sig_atomic_t g_interrupt = 0;

} // namespace

extern "C" int rt_wheel_advance(rt_wheel* wheel, void* ctx) {
    RuntimeWheel& w = *unwrap(wheel);
#ifdef CLOTHO_EXTRA_ASSERTS
    // Every region is empty: nothing may be left staged for one that has passed (R12, R20).
    rt_trace_slot_end();
#endif
    // The boundary between two time steps: the one that just settled is complete
    // and sampled, and nothing of the next has run. It is the only point a run can
    // be ended from outside the design without leaving a step half done, so it is
    // where an interrupt and the stop time are acted on. A run that uses neither
    // pays two predictable tests per step.
    if (g_interrupt != 0) [[unlikely]] {
        g_halt = Halt::Interrupt;
        return 0;
    }
    if (g_stop_tick != kNoStopTick) [[unlikely]] {
        // Every event at or before the stop tick runs. When the next one is past
        // it, the run ends at the stop tick itself rather than at the last step
        // that ran, so the finals and the report read the time the user asked for.
        // An idle wheel has no next step: the design ended first, and that is
        // not a stop. `never` is what next_tick reports for an idle wheel but also
        // the tick of a timer at the last instant, so idleness is asked of empty().
        // That runs only when the next step is past the stop tick.
        const uint64_t next = w.next_tick();
        if (next > g_stop_tick && !w.empty()) {
            w.skip_to(g_stop_tick);
            g_halt = Halt::StopTime;
            return 0;
        }
    }
#ifdef CLOTHO_EXTRA_ASSERTS
    // The scheduler trace's checker found a violation (TraceCheck.cpp): the
    // run ends here, before any consequence of it, without the finals.
    if (rt_trace_halted() != 0) [[unlikely]] {
        g_halt = Halt::Trace;
        return 0;
    }
#endif
    if (g_step_hook != nullptr) [[unlikely]] {
        g_step_hook(g_step_hook_arg);
    }
#ifdef CLOTHO_EXTRA_ASSERTS
    // Time moves to the next tick before the timers of that tick fire, so the checker knows the
    // time a timer wake happens at. An idle wheel moves to no tick.
    if (const uint64_t next = w.next_tick(); !w.empty()) {
        rt_trace_slot(next);
    }
#endif
    rt_nba_moment(); // what one tick releases
    return w.advance(ctx) ? 1 : 0;
}
namespace rt_internal {

// Where rt_finish returns control: the run_jit frame that started the
// simulation, or null when the design runs standalone.
// Append the simulation time `now` (in design ticks) as "<value> <unit>",
// reduced to the largest SI unit that divides it evenly (fs / ps / ns / us / ms
// / s). A unitless design (tick_fs == 0) prints the raw tick count. Used only by
// the $finish banner, so a plain best-effort rendering — not the %t format.
void append_finish_time(std::string& out, uint64_t now) {
    const uint64_t tick_fs = timeformat.tick_fs;
    if (tick_fs == 0) {
        out += fmt::to_string(now);
        return;
    }
    // Total femtoseconds; 128-bit to avoid overflow on a coarse precision.
    const unsigned __int128 fs = static_cast<unsigned __int128>(now) * tick_fs;
    static const struct {
        uint64_t    div;
        const char* unit;
    } table[] = { { 1000000000000000ull, "s" }, { 1000000000000ull, "ms" },
                  { 1000000000ull, "us" },       { 1000000ull, "ns" },
                  { 1000ull, "ps" },             { 1ull, "fs" } };
    // At now == 0 every unit divides; pick the design precision's unit so the
    // output reads "0 <precision-unit>" rather than "0 s".
    const unsigned __int128 pick = fs == 0 ? tick_fs : fs;
    for (const auto& e : table) {
        if (pick % e.div == 0) {
            out += fmt::to_string(static_cast<uint64_t>(fs / e.div));
            out += ' ';
            out += e.unit;
            return;
        }
    }
}

} // namespace rt_internal
namespace {

// Peak resident set (in kilobytes) and total process CPU time, for the
// $finish(2) resource line. Normalizing the unit here matters: getrusage
// reports ru_maxrss in kilobytes on Linux but in *bytes* on the BSDs (macOS
// included), so reading the field raw would overstate macOS by 1024x. Windows
// has no getrusage at all and goes through the Win32 equivalents.
struct FinishStats {
    uint64_t peak_rss_kb;
    double   cpu_seconds;
};

FinishStats finish_stats() {
#if defined(_WIN32)
    // FILETIME counts 100-nanosecond ticks; the creation/exit pair is unused.
    FILETIME creation = {}, exited = {}, kernel = {}, user = {};
    double   cpu = 0.0;
    if (GetProcessTimes(GetCurrentProcess(), &creation, &exited, &kernel, &user)) {
        const auto ticks = [](const FILETIME& ft) {
            return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
        };
        cpu = static_cast<double>(ticks(kernel) + ticks(user)) / 1e7;
    }
    PROCESS_MEMORY_COUNTERS pmc = {};
    uint64_t                rss_kb = 0;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        rss_kb = static_cast<uint64_t>(pmc.PeakWorkingSetSize) / 1024;
    }
    return {rss_kb, cpu};
#else
    rusage ru = {};
    getrusage(RUSAGE_SELF, &ru);
    const double cpu = static_cast<double>(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) +
                       static_cast<double>(ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
#if defined(__APPLE__)
    const uint64_t rss_kb = static_cast<uint64_t>(ru.ru_maxrss) / 1024;
#else
    const uint64_t rss_kb = static_cast<uint64_t>(ru.ru_maxrss);
#endif
    return {rss_kb, cpu};
#endif
}

} // namespace

unsigned char rt_finishing = 0;
namespace {

// Everything a $finish does before control leaves: the Observed drain, the
// banner, and closing the dump.
void finish_report(const char* banner, uint64_t now, int32_t arg) {
    // $finish / $stop: print the exit banner (LRM Table 20-1), then end the
    // simulation. arg 0 prints nothing; 1 prints time + location; 2 adds a
    // resource-usage line. The banner is a simulator diagnostic (not design
    // output), so it goes to stderr, keeping it out of the design's stdout data
    // stream. LRM Table 20-1 fixes the content (time + location) but not the
    // stream; iverilog puts it on stdout, but per PRINCIPLES.md strict equivalence
    // on LRM-unspecified behavior is not required, and stderr keeps captured
    // $display output clean. Flush stdout first so any buffered $display text
    // is committed before the banner.
    //
    // $finish ends the current time step, so drain any Observed-region case
    // violations queued this instant before we stop — the sim loop's own
    // Observed flush at the settled point is never reached on this path.
    // Deferred immediate assertion reports (LRM 16.4) are deliberately NOT
    // flushed here: they mature only IN the Observed / Postponed region, so a
    // $finish that preempts that region discards the un-matured reports, which
    // is what the LRM 16.4.1 maturation model implies.
    flush_violations();
    if (arg >= 1) {
        std::fflush(stdout);
        std::string line = banner;
        line += " called at ";
        append_finish_time(line, now);
        if (arg >= 2) {
            const FinishStats st = finish_stats();
            char              stats[128];
            std::snprintf(stats, sizeof(stats),
                          "\n  Memory: %" PRIu64 " KB  CPU time: %.3f seconds", st.peak_rss_kb,
                          st.cpu_seconds);
            line += stats;
        }
        line += '\n';
        std::fputs(line.c_str(), stderr);
        std::fflush(stderr);
    }
}

} // namespace

extern "C" void rt_finish_coop(const char* banner, uint64_t now, int32_t arg) {
#ifdef CLOTHO_EXTRA_ASSERTS
    rt_trace_finish();
#endif
    finish_report(banner, now, arg);
    rt_finishing = 1;
    // Returns. The caller is a JIT'd body, which leaves through its own
    // epilogue; each frame between here and the drain loop is released by its
    // owner, and the drain sees rt_finishing and stops.
}

extern "C" void rt_oscillation_abort(const rt_wheel* wheel) {
    // Read `now` from the wheel here rather than materializing it in the JIT'd
    // drain loop: this abort is a cold error path, and keeping rt_wheel_now out
    // of the generated IR preserves the delay path's single-ABI-crossing shape
    // (rt_wheel_schedule_rel only; see the drain-loop guard).
    const uint64_t now = rt_wheel_now(wheel);
    // A single time step activated more than the delta-cycle limit of processes
    // without settling: a zero-delay oscillation the scheduler cannot converge
    // (e.g. two `always @*` blocks writing a shared variable each is sensitive
    // to). clotho's per-store wake semantics do not coalesce transient writes the
    // way a net-change scheduler would, so such a design fails to converge.
    // Terminate loudly instead of hanging (a diagnostic, not a design value).
    std::fflush(stdout);
    std::string line = "FATAL: simulation did not converge at ";
    append_finish_time(line, now);
    line += " (zero-delay oscillation: delta-cycle activation limit exceeded)\n";
    std::fputs(line.c_str(), stderr);
    std::fflush(stderr);
    fatal_exit();
}

extern "C" void rt_ring_overflow(uint32_t ring, uint32_t capacity) {
    // The scheduler's queues are sized statically from the design
    // (ensure_active_queue, wait_counts): one slot per process, plus one per
    // concurrently-live `fork` child. Reaching this means that count was too small
    // -- an unbounded shape the static bound saturates on (recursion into a forking
    // task), or a bug in the bound itself. The alternative to reporting is a store
    // past the end of the buffer, overwriting a live coroutine handle or whatever
    // global follows it, which corrupts the scheduler and surfaces as a hang or a
    // wrong answer with no diagnostic.
    static constexpr const char* kNames[RT_RING_COUNT] = {
        "active scheduler ring",        "reactive scheduler ring", "inactive (#0) batch",
        "reactive inactive (#0) batch", "event wait queue",
    };
    const uint64_t now = rt_diag_now();
    std::fflush(stdout);
    std::string line = "FATAL: the ";
    line += ring < std::size(kNames) ? kNames[ring] : "scheduler queue";
    line += " overflowed at ";
    append_finish_time(line, now);
    line += fmt::format(" (capacity {} entries)\n", capacity);
    std::fputs(line.c_str(), stderr);
    std::fflush(stderr);
    fatal_exit();
}

// LRM 9.7: "it shall be an error to call this task on the current process, i.e., a
// process cannot wait for its own completion." Dynamic, because the target is a
// handle value -- so this is the report.
extern "C" void rt_proc_await_self(const rt_loc* site, uint64_t now) {
    std::string when;
    append_finish_time(when, now);
    fatal_report({ .kind     = ReportKind::Fatal,
                   .headline = "process::await() on the current process",
                   .loc      = site,
                   .notes    = { fmt::format("the handle names the thread that is awaiting at {}, which can never "
                                             "complete while it waits",
                                             when),
                                 "LRM 9.7 makes awaiting the current process an error" } });
}
namespace {

// Return the process-global simulation state to its power-on condition. Called
// at the end of every run, so the next simulation in this process starts clean.
//
// This matters because several of these outlive the JIT session that created
// their contents: g_monitor.ramp is a function pointer INTO the JIT'd code, and
// g_strobe_queue holds coroutine handles. run_jit destroys the LLJIT when it
// returns, so anything left here dangles, and the next simulation's Postponed
// drain would call or resume it. Only a host that runs more than one simulation
// per process can observe that -- the CLI runs exactly one -- but clotho_test
// runs it a thousand times over.
void sim_teardown() {
    g_monitor = MonitorState{};
    g_strobe_queue.clear();
    g_strobe_read = 0;
    deferred_reset();
    nba_discard_pending();
    rt_nba_reset();
    // A stop time belongs to the run it was armed for.
    g_stop_tick = kNoStopTick;
    g_step_hook = nullptr;
    // Functional coverage (LRM 19): drop the model and every instance now that
    // the report is written. The model is emitted as JIT-owned constant data, so
    // holding a pointer to it past the run would dangle the moment the host tears
    // the JIT down -- and a NEXT design in the same process, one with no
    // covergroup and therefore no rt_cover_init, would otherwise inherit this
    // one's model and re-report it. The CLI runs one simulation per process;
    // clotho_test runs thousands.
    rt_cover_shutdown();
}

#if !defined(_WIN32)
// A first Ctrl-C is acted on between two time steps, which a long solve keeps a run
// from: this says at once which randomize() call it is in. It does only what a signal
// handler may, on strings that are made already.
void report_solving() {
    const char* const   name = g_solving_class.load(std::memory_order_relaxed);
    const rt_loc* const call = g_solving_call.load(std::memory_order_relaxed);
    if (name == nullptr || call == nullptr) {
        return;
    }
    const int  saved = errno;
    const auto put   = [](const char* text, size_t length) { [[maybe_unused]] auto n = write(2, text, length); };
    const auto text  = [&](const char* s) { put(s, std::strlen(s)); };
    // "<file>:<line>:<column>", of which the column is left out.
    const char* const column = std::strrchr(call->where, ':');
    // A std::randomize() call has no class.
    if (*name != '\0') {
        text("clotho: still in randomize() of class ");
        text(name);
    } else {
        text("clotho: still in std::randomize()");
    }
    text(" at ");
    put(call->where, column != nullptr ? static_cast<size_t>(column - call->where) : std::strlen(call->where));
    text("\n");
    errno = saved;
}
#endif

void on_sigint(int) {
    g_interrupt = 1;
#if !defined(_WIN32)
    // On Windows a handler runs on a thread of its own, beside the one that solves.
    report_solving();
#endif
}

} // namespace

extern "C" void rt_catch_fatal_signals(void (*handler)(int)) {
#if defined(_WIN32)
    constexpr int kSignals[] = { SIGABRT, SIGSEGV, SIGILL, SIGFPE };
    for (int sig : kSignals) {
        std::signal(sig, handler);
    }
#else
    constexpr int kSignals[] = { SIGABRT, SIGSEGV, SIGILL, SIGFPE, SIGBUS, SIGTRAP };
    static char   alt_stack[64 * 1024];
    stack_t       ss = {};
    ss.ss_sp         = alt_stack;
    ss.ss_size       = sizeof(alt_stack);
    sigaltstack(&ss, nullptr);
    struct sigaction act = {};
    act.sa_handler       = handler;
    act.sa_flags         = SA_RESETHAND | SA_NODEFER | SA_ONSTACK;
    sigemptyset(&act.sa_mask);
    for (int sig : kSignals) {
        sigaction(sig, &act, nullptr);
    }
#endif
}

namespace {

// Catches SIGINT for the span of one drain, so that Ctrl-C ends the run at the
// next time-step boundary (rt_wheel_advance) instead of killing it mid-step with
// a dump half written. The handler only sets a flag: nothing else a simulator
// does is async-signal-safe.
//
// The handler is one-shot on purpose. A design that never reaches a boundary, a
// process spinning with no timing control, would otherwise leave Ctrl-C with
// nothing to do, so the SECOND SIGINT meets the default action and ends the
// process at once. SA_RESETHAND gives POSIX that; the Windows C runtime resets a
// signal() handler itself before calling it.
//
// The previous disposition comes back when the guard ends, because the JIT also
// runs inside the test runner and the language server, whose handlers must not
// be left replaced. A SIGINT that was ignored on entry (a command a
// non-interactive shell put in the background) stays ignored.
class InterruptGuard {
public:
    InterruptGuard() {
        g_interrupt = 0;
#if defined(_WIN32)
        previous_ = std::signal(SIGINT, on_sigint);
        if (previous_ == SIG_ERR) {
            return;
        }
        if (previous_ == SIG_IGN) {
            std::signal(SIGINT, SIG_IGN);
            return;
        }
        installed_ = true;
#else
        struct sigaction current = {};
        if (sigaction(SIGINT, nullptr, &current) != 0 || current.sa_handler == SIG_IGN) {
            return;
        }
        struct sigaction act = {};
        act.sa_handler       = on_sigint;
        act.sa_flags         = SA_RESETHAND | SA_RESTART;
        sigemptyset(&act.sa_mask);
        installed_ = sigaction(SIGINT, &act, &previous_) == 0;
#endif
    }

    ~InterruptGuard() {
        if (!installed_) {
            return;
        }
#if defined(_WIN32)
        std::signal(SIGINT, previous_);
#else
        sigaction(SIGINT, &previous_, nullptr);
#endif
    }

    InterruptGuard(const InterruptGuard&)            = delete;
    InterruptGuard& operator=(const InterruptGuard&) = delete;

private:
#if defined(_WIN32)
    void (*previous_)(int) = SIG_DFL;
#else
    struct sigaction previous_ = {};
#endif
    bool installed_ = false;
};

// "clotho: <what> <time>" on stderr: the simulator saying why it stopped, after
// the design's own buffered output. The time is the one the run stopped at.
void report_halt(const char* what) {
    std::fflush(stdout);
    std::string line = what;
    append_finish_time(line, rt_diag_now());
    line += '\n';
    std::fputs(line.c_str(), stderr);
    std::fflush(stderr);
}

// The exit status of the last run, which rt_run returns.
int32_t g_run_status = 0;

// The exit status of an interrupted run: 128 + SIGINT, which is what a shell
// reports for a process that SIGINT killed.
constexpr int32_t kInterruptedStatus = 130;

#ifdef CLOTHO_EXTRA_ASSERTS
// The exit status of a run the scheduler trace's checker ended (TraceCheck.cpp):
// its own, so that a script tells it from a design's `$fatal` (1) and from an interrupt.
constexpr int32_t kTraceViolationStatus = 99;

// What the checker found, on stderr after the design's own output, and in the file
// CLOTHO_TRACE_REPORT names, which the test runner's child processes use to hand it to their
// parent. It is a Clotho bug or a rule that needs rewording, never a property of the design.
void report_trace_violation() {
    const char* const rule = rt_trace_rule();
    if (rule == nullptr) {
        return;
    }
    std::fflush(stdout);
    std::fputs("clotho: scheduler trace violation:\n", stderr);
    std::fputs(rt_trace_report(), stderr);
    std::fflush(stderr);
    if (const char* const path = std::getenv("CLOTHO_TRACE_REPORT"); path != nullptr && path[0] != '\0') {
        if (std::FILE* const file = std::fopen(path, "w")) {
            std::fprintf(file, "%s\n%s", rule, rt_trace_report());
            std::fclose(file);
        }
    }
}
#endif

} // namespace

extern "C" void rt_sim_run(void* state, void* wheel, void (*drain)(void*, void*),
                           void (*finals)(void*, void*)) {
    // Run the simulation, then the `final` blocks (LRM 9.2.3), so the finals see
    // the settled design state on every exit path. `drain` returns normally
    // whether it ran out of work, a $finish stopped it or the run was ended from
    // outside the design (rt_wheel_advance), so there is one path; only an
    // interrupt skips the finals.
    rt_finishing = 0; // a prior run in this process may have set it
    g_halt       = Halt::None;
    g_fatal_seen = false;
    // Publish the wheel so a cold diagnostic (an allocation failure) can report
    // the simulation time without every allocating call carrying one.
    g_diag_wheel = static_cast<const rt_wheel*>(wheel);
    // Everything the design runs below this frame -- the drain and the final blocks -- may
    // allocate a class object, and an allocation that has outrun its budget collects from
    // inside itself, scanning the native stack up to here (garbage-collection.md).
    rt_gc_run_enter(__builtin_frame_address(0));
    {
        const InterruptGuard sigint;
        drain(state, wheel);
    }
    // The drain stopped at a time-step boundary, so the design's state is settled
    // and the dump has every step that ran, whichever way it ended.
    const Halt halt = g_halt;
#ifdef CLOTHO_EXTRA_ASSERTS
    const bool traced_early = rt_trace_halted() != 0;
#else
    const bool traced_early = false;
#endif
    if (halt == Halt::Interrupt) {
        // The user asked for the run to end, not for it to wrap up: no finals.
        report_halt("clotho: interrupted at ");
    } else if (traced_early) {
        // The checker ended the run at a violation: the design is not in a state the finals
        // could be asked to observe.
    } else {
        if (halt == Halt::StopTime) {
            // As a $finish at the stop time would, the finals follow the report.
            report_halt("clotho: stopped at --stop-time ");
        }
#ifdef CLOTHO_EXTRA_ASSERTS
        // The finals run: what a `$finish` held back it holds back no longer (R24).
        rt_trace_region(RT_TRACE_REG_FINAL);
#endif
        // A `$finish` that ended the drain does not keep the finals from running;
        // one that a final block takes ends the simulation at once (LRM 9.2.3).
        rt_finishing = 0;
        finals(state, wheel);
    }
    // The dump closes after the final blocks, so what they write (a $dumpall, a value they change)
    // is dumped at the end time (LRM 9.2.3). The fatal exits close it themselves.
    rt_vcd_close();
#ifdef CLOTHO_EXTRA_ASSERTS
    // A final block is a trace too, so the checker is asked again.
    const bool traced = rt_trace_halted() != 0;
    if (traced) {
        report_trace_violation();
    }
#else
    const bool traced = false;
#endif
    rt_gc_run_leave();
    // Functional coverage (LRM 19.9: the database is written "at the end of a
    // simulation run"). Here rather than from a synthesized `final` process
    // because every exit path -- natural drain, $finish, interrupt, stop time --
    // passes through this one point, and because the report must not be able to
    // observe a design that a `final` block is still changing. A design with no
    // covergroup writes nothing: rt_cover_report returns immediately on an empty
    // model. An interrupted run reports what it covered so far.
    rt_cover_report();
    if (halt != Halt::None || traced) {
        // The dump was closed above; this is every other open file, which the
        // process would flush on exit but a host that keeps running would not.
        std::fflush(nullptr);
    }
    g_run_status = halt == Halt::Interrupt ? kInterruptedStatus : (g_fatal_seen ? 1 : 0);
#ifdef CLOTHO_EXTRA_ASSERTS
    if (traced && halt != Halt::Interrupt) {
        g_run_status = kTraceViolationStatus;
    }
#endif
    g_diag_wheel = nullptr;
    sim_teardown();
}
namespace {

// Coroutine frames may be over-aligned (16-byte plane spills) and malloc
// guarantees only 16, so allocate with an explicit alignment (Os.h). rt_alloc
// returns null on failure rather than throwing: it is called from JIT'd code
// across a C ABI with no unwind tables.
constexpr size_t kFrameAlign = 64;

// A process pool chunk. The pool has no way to hand a failed allocation back to
// the design, so running out of memory here ends the run.
void* alloc_pool_chunk(size_t bytes) {
    void* chunk = clotho::rt::os_aligned_alloc(bytes, kFrameAlign);
    if (chunk == nullptr) {
        format_fatal(fmt::format("out of memory: the system refused {} bytes for the scheduler's pools", bytes));
    }
    return chunk;
}

// -- Named event objects (LRM 15.5) --
//
// An event object is a collected object that only the runtime allocates, so the
// runtime owns its descriptor: the word a handle points at leads to the trace map
// exactly as a class object's vptr does (Gc.cpp, map_probe). The map lists no
// handle. `next_pend` links the events a collection triggers, only from that collection
// to the end of the safepoint that ran it (event_pend).

constexpr uint64_t kEventBytes = (sizeof(rt_event) + RT_GC_ALIGN - 1) / RT_GC_ALIGN * RT_GC_ALIGN;
constexpr rt_gc_map kEventMap   = { kEventBytes, 0, 0, nullptr, nullptr, nullptr, 0, 0, nullptr };

// The descriptor: the map pointer, the display that separates it from the word an object's
// vptr names (rt_gc_map_vptr_offset), and that word. Filled by rt_run_init.
alignas(void*) uint8_t g_event_desc[sizeof(void*) * (2 + RT_CLASS_DISPLAY_LENGTH)];
const void*            g_event_vptr = nullptr;

// The address of the head of the design's chain of events a collection triggers; null before
// the first run.
void** g_event_pend_head = nullptr;
// The events that are a control, by trigger id (rt_event::trig). Weak: the collector
// clears the entry of an event it did not reach and hands the id out again
// (event_gc_release_dead). Entry 0 is never used: id 0 means "never a control".
std::vector<rt_event*> g_event_controls;
std::vector<uint32_t>  g_event_trig_free;
// The events a dump watches, kept for the run (event_keep).
std::vector<void*> g_event_kept;

rt_event* event_init(void* body) {
    assert(g_event_vptr != nullptr && "rt_run_init builds the event descriptor before any event exists");
    // The collector zeroed the body: no waiter, not pending, never a control.
    auto* e      = static_cast<rt_event*>(body);
    e->vptr      = g_event_vptr;
    e->last_trig = ~uint64_t{ 0 }; // never triggered; `.triggered` reads 0
    e->vcd       = -1;             // not dumped
    return e;
}

} // namespace

extern "C" uint64_t rt_event_new(void) {
    return reinterpret_cast<uint64_t>(
      event_init(rt_gc_alloc(rt_gc_mutator_current(), kEventMap.size, &kEventMap, nullptr)));
}

// The collector retires the id of an event it did not reach, so the caller must
// register on the id before anything allocates from the collector. Both callers
// do: the id is the last thing they compute (ir/llvm/Inst.cpp, BodyEmitter::write_on and
// EventDetach).
extern "C" uint32_t rt_event_trig_id(void* obj) {
    auto* e = static_cast<rt_event*>(obj);
    if (e->trig == 0) {
        assert(!g_event_controls.empty() && "rt_run_init reserves id 0 before any event exists");
        if (g_event_trig_free.empty()) {
            if ((g_event_controls.size() & RT_TRIG_EVENT) != 0) {
                format_fatal("more than 2^31 events are the control of an assignment or a trigger at once");
            }
            g_event_trig_free.push_back(static_cast<uint32_t>(g_event_controls.size()));
            g_event_controls.push_back(nullptr);
        }
        e->trig = g_event_trig_free.back();
        g_event_trig_free.pop_back();
        assert(e->trig != 0 && g_event_controls[e->trig] == nullptr && "a free trigger id names no event");
        g_event_controls[e->trig] = e;
    }
    return RT_TRIG_EVENT | e->trig;
}

extern "C" uint32_t rt_event_control_count(void) {
    return g_event_controls.empty()
             ? 0
             : static_cast<uint32_t>(g_event_controls.size() - 1 - g_event_trig_free.size());
}

namespace rt_internal {

void event_gc_roots(void (*visit)(void* handle)) {
    // The head of the chain is a JIT global and its links are in the objects, which the trace
    // map does not list.
    if (g_event_pend_head != nullptr) {
        for (void* p = *g_event_pend_head; p != nullptr; p = static_cast<rt_event*>(p)->next_pend) {
            visit(p);
        }
    }
    for (void* e : g_event_kept) {
        visit(e);
    }
}

void event_gc_waiting(bool (*reached)(void* handle), void (*visit)(rt_nba_rec* rec)) {
    const size_t n = std::min(g_event_controls.size(), nba_waits_event.size());
    for (size_t trig = 1; trig < n; ++trig) {
        if (g_event_controls[trig] == nullptr || !reached(g_event_controls[trig])) {
            continue;
        }
        for (const NbaWait& wait : nba_waits_event[trig]) {
            if (wait.weak) {
                visit(wait.waiting->update());
            }
        }
    }
}

void event_gc_release_dead(bool (*reached)(void* handle)) {
    for (uint32_t trig = 1; trig < g_event_controls.size(); ++trig) {
        if (g_event_controls[trig] == nullptr || reached(g_event_controls[trig])) {
            continue;
        }
        // Nothing can trigger this event again, so what waits for it alone is never released.
        // Emptied first: a record on several dead events is freed by the last of them, which is
        // the one that finds it on no other list.
        const std::vector<NbaWait> waits = std::move(nba_waits_of(RT_TRIG_EVENT | trig));
        nba_waits_of(RT_TRIG_EVENT | trig).clear();
        for (const NbaWait& wait : waits) {
            if (!nba_waits_elsewhere(wait.waiting, RT_TRIG_EVENT | trig)) {
                assert(wait.waiting->rooted == 0 && "a record that is still a root waits for a signal too");
                nba_discard(wait.waiting->update());
                nba_free(wait.waiting);
            }
        }
        g_event_controls[trig] = nullptr;
        g_event_trig_free.push_back(trig);
    }
}

void event_pend(void* handle) {
    assert(handle != nullptr && "an event object is pended, not null");
    assert(g_event_pend_head != nullptr && "an event is pended during a run");
    auto* const e = static_cast<rt_event*>(handle);
    if (e->pending != 0) {
        return; // already on the chain, which holds an event once
    }
    e->pending         = 1;
    e->next_pend       = *g_event_pend_head;
    *g_event_pend_head = e;
}

void event_keep(rt_event* e) {
    assert(e != nullptr && "only an event object can be kept");
    g_event_kept.push_back(e);
}

} // namespace rt_internal
namespace {

// -- Process control blocks (the `process` class, LRM 9.7) --
//
// A chunked pool with a freelist, for the one tier that is dynamic: fork children.
// A statically created process's block lives in the backend's `clotho.proc_pcb`
// array and never comes from here (RT_PROC_STATIC marks it, so a reference count
// reaching zero on one is not a free). Chunks are never resized or moved, so a
// block address stays valid across growth while a thread is parked on it or an
// object names it. See docs/design/processes.md.

constexpr uint32_t kProcChunk = 64;

std::vector<rt_proc*> g_proc_chunks;
uint32_t              g_proc_used = 0;        // blocks handed out of the last chunk
rt_proc*              g_proc_free = nullptr;  // freelist, threaded through next_sib

rt_proc* proc_take() {
    if (g_proc_free != nullptr) {
        rt_proc* p  = g_proc_free;
        g_proc_free = p->next_sib;
        std::memset(p, 0, sizeof(rt_proc));
        return p;
    }
    if (g_proc_chunks.empty() || g_proc_used == kProcChunk) {
        g_proc_chunks.push_back(static_cast<rt_proc*>(alloc_pool_chunk(sizeof(rt_proc) * kProcChunk)));
        std::memset(g_proc_chunks.back(), 0, sizeof(rt_proc) * kProcChunk);
        g_proc_used = 0;
    }
    return g_proc_chunks.back() + g_proc_used++;
}

// Unlink `p` from its parent's child list. Leaves `p`'s own links dangling; every
// caller either frees `p` or re-links it immediately.
void proc_unlink(rt_proc* p) {
    if (p->prev_sib != nullptr) {
        p->prev_sib->next_sib = p->next_sib;
    } else if (p->parent != nullptr) {
        p->parent->first_child = p->next_sib;
    }
    if (p->next_sib != nullptr) {
        p->next_sib->prev_sib = p->prev_sib;
    }
}

void proc_link_child(rt_proc* parent, rt_proc* child) {
    child->parent   = parent;
    child->prev_sib = nullptr;
    child->next_sib = parent != nullptr ? parent->first_child : nullptr;
    if (child->next_sib != nullptr) {
        child->next_sib->prev_sib = child;
    }
    if (parent != nullptr) {
        parent->first_child = child;
    }
}

void proc_maybe_free(rt_proc* p) {
    if (p->refs != 0 || (p->ctl & RT_PROC_STATIC) != 0) {
        return;
    }
    // Back on the freelist, threaded through next_sib. The block is memset on
    // reuse, so no field needs clearing here.
    p->next_sib = g_proc_free;
    g_proc_free = p;
}

// Take each completed block that the tree no longer needs out of it, from `p`
// upward (see rt_proc_thread_done in Runtime.h). A static block has no parent
// and is never taken out.
void proc_retire(rt_proc* p) {
    while (p != nullptr && (p->ctl & (RT_PROC_DONE | RT_PROC_STATIC)) == RT_PROC_DONE) {
        rt_proc* const parent = p->parent;
        if (p->first_child != nullptr) {
            if (p->obj != nullptr) {
                return;
            }
            while (rt_proc* const child = p->first_child) {
                proc_unlink(child);
                child->ctl |= RT_PROC_ADOPTED;
                proc_link_child(parent, child);
            }
        }
        proc_unlink(p);
        p->parent   = nullptr;
        p->next_sib = nullptr;
        p->prev_sib = nullptr;
        p->ctl &= ~static_cast<uint32_t>(RT_PROC_DONE);
        assert(p->refs != 0 && "a block in the tree holds a reference for its thread");
        p->refs -= 1;
        proc_maybe_free(p);
        p = parent;
    }
}

} // namespace

// Every process-global growable pool back to power-on (declared Runtime.h:1472).
// The backend emits one call at the top of the design's main, before anything can
// allocate. Frees run before re-registrations, and the pointer that came out of
// the incoming JIT module is installed last.
//
// Why a run-START seam and not sim_teardown (:4534). Teardown runs inside
// rt_sim_run, strictly BEFORE the emitted signal deinit and rt_gc_shutdown, and a
// process object's finalizer calls rt_proc_obj_release out of exactly that later
// window; $finish leaves suspended child frames whose blocks still carry
// refs != 0; and the fatal paths (rt_oscillation_abort :3496, rt_null_handle,
// alloc_fatal :4325) std::exit(1) without ever reaching rt_sim_run's tail.
// Teardown drops what would dangle into dead JIT code the moment a run ends;
// run-init guarantees a clean start on the paths teardown never reaches. Neither
// subsumes the other, so both stay -- as does rt_sim_run's own `rt_finishing = 0`.
//
// Deliberately NOT reset here. GC state belongs to rt_gc_init (emitted right
// beside this call), which preserves g.stats on purpose so a finished run leaves
// a readable oracle -- the same run-start rule this seam generalises
// (Gc.cpp:2984-2987). VCD belongs to rt_vcd_close / vcd_shutdown_writer. And the
// host-armed configuration -- g_plusargs, g_system_access, g_ref_stale_warn -- is
// installed by the embedder BEFORE the module runs (src/ir/Jit.cpp:681/686/692),
// so touching it here would discard the run's own options.
extern "C" void rt_run_init(void* event_pend_head, void* (*trigger_event)(void* rec, void* end)) {
    // 1. Process control blocks, first: the only pool that can hold pointers into
    // the outgoing module, since rt_proc::parent chains through blocks a dead
    // design's fork tree linked. proc_take (:5824) allocates chunks and never
    // frees them, which is a leak.
    // There is no static first chunk to preserve: a statically created process
    // lives in the backend's clotho.proc_pcb array, is addressed by direct GEP,
    // and is kept off the freelist by RT_PROC_STATIC (Runtime.h:1520-1530), so
    // every chunk here came from this pool.
    for (rt_proc* chunk : g_proc_chunks) {
        clotho::rt::os_aligned_free(chunk);
    }
    g_proc_chunks.clear();
    g_proc_used = 0;
    g_proc_free = nullptr;

    // 2. Event objects. They are the collector's, which rt_gc_init (emitted just
    // before this call) has already reset, so what is left is the runtime's own
    // record of them: the descriptor every object names, the head of the incoming
    // module's chain, the trigger ids and the dump's list.
    const auto map_off = static_cast<size_t>(-rt_gc_map_vptr_offset());
    assert(map_off + sizeof(void*) <= sizeof(g_event_desc) && "the event descriptor has room for a vptr word");
    const rt_gc_map* const map = &kEventMap;
    std::memcpy(g_event_desc, &map, sizeof(map));
    g_event_vptr      = g_event_desc + map_off;
    g_event_pend_head = static_cast<void**>(event_pend_head);
    g_event_controls.assign(1, nullptr);
    g_event_trig_free.clear();
    g_event_kept.clear();

    // 3. The nonblocking updates. The end of a run drops them as well (sim_teardown), but a run
    // that takes a fatal exit does not get there.
    rt_nba_reset();
    rt_internal::rand_reset();
    nba_event_kind.commit = trigger_event;
    if (rt_internal::g_crv_reset != nullptr) {
        rt_internal::g_crv_reset();
    }

    // 4. File I/O. An unclosed $fopen holds its channel forever and the MCD space
    // is 30 wide, so ~30 leaky designs in one process make $fopen return 0 for
    // every design after them. Close what the design left open, then return both
    // tables to power-on so io_ensure_init (:539) re-primes them lazily -- which
    // requires mcd_channels[0] to end up null, since it doubles as the init flag.
    // Only the design's own streams are closed: mcd_channels[0] IS stdout and
    // fd_streams[0..2] are stdin/stdout/stderr (:529-535), and closing those would
    // take the process's own output down with them.
    for (int b = 1; b < 31; ++b) {
        if (mcd_channels[b].file != nullptr) {
            std::fclose(mcd_channels[b].file);
        }
    }
    mcd_channels = {};
    for (size_t i = 3; i < fd_streams.size(); ++i) {
        if (fd_streams[i].file != nullptr) {
            std::fclose(fd_streams[i].file);
        }
    }
    fd_streams.clear();
    zero_fd_error = 0;

    // 5. Per-site diagnostic suppression. Both are keyed on the addresses of JIT
    // globals, so carrying them across runs grows them without bound AND charges a
    // new design's first report against a dead design's count.
    g_report_hits.clear();

    // 6. The unseeded $random stream, back to the 0 that :4904-4906 says makes an
    // unseeded run draw the same sequence every time -- which held only for the
    // first design in a process, since rt_random (:4937) mutates the state in
    // place and nothing else ever writes it.
    g_random_seed = 0;
}

extern "C" void* rt_proc_alloc(void* parent) {
    rt_proc* p = proc_take();
    p->ctl     = RT_PROC_RUNNING;
    p->refs    = 1; // the live thread
    proc_link_child(static_cast<rt_proc*>(parent), p);
    if (parent != nullptr) {
        static_cast<rt_proc*>(parent)->live_children += 1;
    }
    return p;
}

namespace {

// Mark the live blocks of `root`'s subtree and prepend them to `chain`.
rt_proc* proc_mark_kill(rt_proc* root, bool with_self, rt_proc* chain) {
    // Depth-first over the subtree, using `parent` to backtrack rather than a stack:
    // the tree is arbitrarily deep (a UVM phase forks per component) and this runs
    // inside a simulation step.
    rt_proc* p = with_self ? root : root->first_child;
    while (p != nullptr) {
        const uint32_t state = p->ctl & RT_PROC_STATE_MASK;
        if (state != RT_PROC_FINISHED && state != RT_PROC_KILLED && (p->ctl & RT_PROC_ABORT) == 0) {
            // KILLED at the instant `kill` runs, not when the thread gets round to
            // unwinding: LRM 9.7 defines the state as "process was forcibly killed",
            // and a caller that kills a thread and then reads its status must not see
            // WAITING. The thread still has to reach its own poll point to release its
            // frames, which is what the ABORT flag drives.
            p->ctl = (p->ctl & ~static_cast<uint32_t>(RT_PROC_STATE_MASK)) | RT_PROC_KILLED |
                     RT_PROC_ABORT;
            p->next_marked = chain;
            chain          = p;
        }
        if (p->first_child != nullptr) {
            p = p->first_child;
            continue;
        }
        while (p != root && p->next_sib == nullptr) {
            p = p->parent;
        }
        if (p == root) {
            break;
        }
        p = p->next_sib;
    }
    return chain;
}

} // namespace

extern "C" void* rt_proc_mark_kill(void* pcb, uint32_t with_self) {
    return proc_mark_kill(static_cast<rt_proc*>(pcb), with_self != 0, nullptr);
}

extern "C" void* rt_proc_mark_kill_list(void* const* pcbs, uint32_t n, uint32_t with_self) {
    rt_proc* chain = nullptr;
    for (uint32_t i = 0; i < n; ++i) {
        chain = proc_mark_kill(static_cast<rt_proc*>(pcbs[i]), with_self != 0, chain);
    }
    return chain;
}

extern "C" void* rt_proc_complete(void* pcb, void** fork_waiter_out) {
    auto*          p       = static_cast<rt_proc*>(pcb);
    const uint32_t killed  = p->ctl & RT_PROC_ABORT;
    p->ctl  = (p->ctl & ~static_cast<uint32_t>(RT_PROC_STATE_MASK | RT_PROC_ABORT)) |
             (killed != 0 ? RT_PROC_KILLED : RT_PROC_FINISHED);
    *fork_waiter_out      = nullptr;
    rt_proc* const parent = p->parent;
    if (parent != nullptr && (p->ctl & RT_PROC_ADOPTED) == 0 && --parent->live_children == 0) {
        *fork_waiter_out    = parent->fork_waiter;
        parent->fork_waiter = nullptr;
    }
    void* w    = p->waiters;
    p->waiters = nullptr;
    return w;
}

extern "C" void rt_proc_thread_done(void* pcb) {
    auto* p = static_cast<rt_proc*>(pcb);
    p->ctl |= RT_PROC_DONE;
    proc_retire(p);
}

extern "C" void rt_proc_obj_retain(void* pcb) {
    static_cast<rt_proc*>(pcb)->refs += 1;
}

// The finalizer's half of the object <-> block pair (docs/design/processes.md):
// the object is being reclaimed, so the block's weak memo of it stops naming
// it -- a later `self()` then mints a fresh object instead of returning a dead one --
// and the reference the object held on the block drops. The block returns to the
// pool when that was the last reference, i.e. the thread has completed too.
extern "C" void rt_proc_obj_release(void* pcb, [[maybe_unused]] void* obj) {
    auto* p = static_cast<rt_proc*>(pcb);
    // emit_proc_object mints an object only while the memo is null, so the memo names
    // the finalizing object from its creation until here.
    assert(p->obj == obj && "a process object finalizes while it is its block's memo");
    p->obj = nullptr;
    assert(p->refs != 0);
    p->refs -= 1;
    if ((p->ctl & RT_PROC_DONE) != 0) {
        proc_retire(p); // frees it if it leaves the tree
    } else {
        proc_maybe_free(p);
    }
}

extern "C" uint32_t rt_proc_pool_blocks(void) {
    if (g_proc_chunks.empty()) {
        return 0;
    }
    return static_cast<uint32_t>((g_proc_chunks.size() - 1) * kProcChunk + g_proc_used);
}

#ifdef CLOTHO_EXTRA_ASSERTS
// NOTE: Under extra asserts a frame carries its size in a kFrameAlign-byte
// header, and rt_free overwrites the whole frame with kFreedFrame before
// releasing it. Code that reads a frame after its coroutine was destroyed then
// reads a non-null wild pointer and fails at once, instead of depending on
// whether something reused the memory in between.
constexpr uint8_t kFreedFrame = 0xA5;

extern "C" void* rt_alloc(uint64_t size) {
    auto* base =
      static_cast<uint8_t*>(clotho::rt::os_aligned_alloc(static_cast<size_t>(size) + kFrameAlign, kFrameAlign));
    if (base == nullptr) {
        return nullptr;
    }
    std::memcpy(base, &size, sizeof size);
    return base + kFrameAlign;
}

extern "C" void rt_free(void* p) {
    if (p == nullptr) {
        return;
    }
    uint8_t* base = static_cast<uint8_t*>(p) - kFrameAlign;
    uint64_t size = 0;
    std::memcpy(&size, base, sizeof size);
    std::memset(p, kFreedFrame, static_cast<size_t>(size));
    clotho::rt::os_aligned_free(base);
}
#else
extern "C" void* rt_alloc(uint64_t size) {
    return clotho::rt::os_aligned_alloc(static_cast<size_t>(size), kFrameAlign);
}

extern "C" void rt_free(void* p) {
    clotho::rt::os_aligned_free(p);
}
#endif

// ---- Host entry ----

// Defined last so every process-global it arms is in scope.
int32_t rt_run(const rt_run_config* config, int32_t (*design_main)(void)) {
#ifdef CLOTHO_EXTRA_ASSERTS
    // Every activation of the last run is gone, and so is its violation.
    rt_trace_begin();
#endif
    g_plusargs.clear();
    g_plusargs.reserve(config->plusarg_count);
    for (uint32_t k = 0; k < config->plusarg_count; ++k) {
        g_plusargs.emplace_back(config->plusargs[k], config->plusarg_lens[k]);
    }
    g_system_access  = config->system_access;
    g_ref_stale_warn = config->loose_stale_ref;
    g_stop_tick      = kNoStopTick;
    g_step_hook      = config->step_hook;
    g_step_hook_arg  = config->step_hook_arg;
    if (config->has_stop_time != 0) {
        // A unitless design has no tick size to divide by: it counts in
        // femtoseconds, as rt_timeformat_init does.
        const uint64_t tick  = config->tick_fs == 0 ? 1 : config->tick_fs;
        // Rounded up: a stop time between two ticks cannot run the step it falls
        // short of, and stopping a tick early would drop events the user asked for.
        const uint64_t ticks = config->stop_fs / tick + (config->stop_fs % tick != 0 ? 1 : 0);
        g_stop_tick          = std::min(ticks, kNoStopTick - 1);
    }

    // The design's main returns 0 whichever way the run ended; a $fatal (LRM
    // 20.10) or an interrupt is the runtime's to report.
    const int32_t rc = design_main();
    return rc != 0 ? rc : g_run_status;
}
namespace {

// A unit `--stop-time` accepts, and how many femtoseconds it is.
struct TimeUnit {
    std::string_view name;
    uint64_t         femtoseconds;
};

constexpr uint64_t kFemtosecondsPerSecond = 1'000'000'000'000'000;

constexpr TimeUnit kTimeUnits[] = {
    { "fs", 1 },
    { "ps", 1'000 },
    { "ns", 1'000'000 },
    { "us", 1'000'000'000 },
    { "ms", 1'000'000'000'000 },
    { "s", kFemtosecondsPerSecond },
};

// The units as a sentence lists them.
constexpr std::string_view kTimeUnitList = "fs, ps, ns, us, ms or s";

} // namespace

int32_t rt_parse_stop_time(const char* text, uint64_t len, uint64_t* femtoseconds, char* error, uint64_t cap) {
    const std::string_view value(text, static_cast<size_t>(len));
    const auto             fail = [&](std::string_view why) {
        if (cap > 0) {
            const auto end =
              fmt::format_to_n(error, static_cast<size_t>(cap - 1), "invalid --stop-time '{}': {}", value, why);
            *end.out = '\0';
        }
        return 0;
    };

    // Digits only: no sign and no space.
    size_t   digits   = 0;
    uint64_t count    = 0;
    bool     overflow = false;
    while (digits < value.size() && value[digits] >= '0' && value[digits] <= '9') {
        const uint64_t d = static_cast<uint64_t>(value[digits] - '0');
        overflow         = overflow || count > (UINT64_MAX - d) / 10;
        count            = count * 10 + d;
        ++digits;
    }
    if (digits == 0) {
        return fail(fmt::format("write an integer and a unit, e.g. 100ns or 5us (units: {})", kTimeUnitList));
    }
    const std::string_view unit_name = value.substr(digits);
    if (unit_name.empty()) {
        return fail(fmt::format("the unit is missing; write e.g. {}ns (units: {})", value, kTimeUnitList));
    }
    const TimeUnit* unit = nullptr;
    for (const TimeUnit& u : kTimeUnits) {
        if (u.name == unit_name) {
            unit = &u;
        }
    }
    if (unit == nullptr) {
        return fail(fmt::format("unknown unit '{}' (units: {})", unit_name, kTimeUnitList));
    }
    // An out-of-range count is also too large, whatever the unit.
    if (overflow || count > UINT64_MAX / unit->femtoseconds) {
        return fail(fmt::format("too large; the longest time is about {} s", UINT64_MAX / kFemtosecondsPerSecond));
    }
    if (count == 0) {
        return fail("must be greater than zero");
    }
    *femtoseconds = count * unit->femtoseconds;
    return 1;
}
