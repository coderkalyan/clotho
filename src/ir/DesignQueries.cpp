#include "ir/DesignQueries.h"

#include <algorithm>
#include <cassert>

#include "ir/Analysis.h"
#include "ir/TypeModel.h"

namespace clotho::ir {

// Whether a value of `type` can transitively REACH a class or event handle: one in
// its own inline storage, one in the elements of a container it holds at any
// nesting depth, or -- for an associative array -- one in its KEY, which LRM 7.8.3
// makes a strong reference.
//
// This is the collector's REACHABILITY question, and it is deliberately wider
// than the storage question collect_class_handles answers. Since P4 a container
// element may be a class handle, so a frame slot holding a queue of handles holds
// a reference with no handle word inline anywhere
// (docs/design/garbage-collection.md). It backs the frame-registration
// predicate (frame_may_hold_gc_ref) and the container-root selection in both root
// paths, which is why a false positive here costs only a needless registration
// while a false negative is a use-after-free.
//
// A Class node answers true WITHOUT descending into its properties: an object's
// own fields are traced from its rt_gc_map, not from whoever holds the handle.
// That is also exactly what makes the walk terminate on the self-referential
// `class C; C next; endclass`.
//
// A pure TYPE walk, unlike holds_class_handle before it, so it never asks
// agg_storage_ty for a storage mirror and never mints a StructType to answer a
// predicate. Memoized anyway, because the frame predicate asks once per local of
// every body; keyed by the Ref's u32, as class_body_ty_ is.
//
// Explicit worklist, never recursion (TigerStyle): a queue of dynamic
// arrays of structs of queues nests arbitrarily deep.
bool DesignQueries::reaches_class_handle(Ref type) {
    assert(type != Ref::Invalid && "reachability needs a real type");
    const uint32_t key = static_cast<uint32_t>(type);
    if (const auto it = reaches_class_handle_.find(key); it != reaches_class_handle_.end()) {
        return it->second;
    }
    // Every step pops one node of the type DAG and a Class node never expands, so
    // the walk terminates for any type the frontend can build; the cap turns a
    // malformed cyclic type graph into a loud crash rather than a hang
    // (TigerStyle).
    [[maybe_unused]] static constexpr uint32_t kWalkStepsMax = 1u << 20;
    std::vector<Ref>          work{ type };
    [[maybe_unused]] uint32_t steps = 0;
    bool                      found = false;
    while (!work.empty() && !found) {
        ++steps;
        assert(steps < kWalkStepsMax && "type reachability walk did not converge");
        const Ref   r = work.back();
        work.pop_back();
        const Type& t = std::get<Type>(mod_.pool.get(r));
        switch (t.kind) {
            case Type::Kind::Class:
            case Type::Kind::Event:
                found = true;
                break;
            case Type::Kind::UnpackedArray:
            case Type::Kind::DynArray:
            case Type::Kind::Queue:
                work.push_back(t.element);
                break;
            case Type::Kind::Assoc:
                work.push_back(t.element);
                // `fields_id` stashes the interned KEY type and `right` flags a
                // wildcard, whose key type is a canonical unsigned integral
                // placeholder and so never a handle (InternPool.h:114-122,
                // lower/Types.cpp, lower_type).
                if (t.right == 0) {
                    work.push_back(static_cast<Ref>(t.fields_id));
                }
                break;
            case Type::Kind::Struct:
                // A PACKED struct / union is one bit vector (LRM 7.2.1), and a
                // class handle is not integral, so only the unpacked form can
                // hold one.
                if (!t.is_packed) {
                    for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
                        work.push_back(fld.type);
                    }
                }
                break;
            default:
                break; // scalar, real, string, chandle, virtual interface
        }
    }
    assert((!types::is_object_handle(mod_.pool, type) || found) &&
           "a handle-typed value is itself a reference");
    reaches_class_handle_.emplace(key, found);
    return found;
}

// Subroutines reachable from program code (LRM 24.3) -- a program block's
// `initial`, or a program's continuous assign / port copy. One of the two
// reactive-home closures build_shared_home_fns intersects against ordinary
// code to find the bodies whose home region has to travel with the thread;
// the other is build_reactive_fns'. Also counts the program `initial`
// procedures for the 24.3 implicit-finish countdown.
void DesignQueries::build_program_fns() {
    const size_t nfn = mod_.function_count();
    program_fns_.assign(nfn, false);
    program_proc_count_ = 0;

    std::vector<FunctionId> work;
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Reactive) {
            // One process per group: a sensitivity-less body is never fused
            // (see lower_group), so this also counts the emitted bodies, which
            // is what the 24.3 countdown needs.
            ++program_proc_count_;
            collect_callees(p.ir, work);
        } else if (p.reactive_home) {
            // Program code as well, so a function it calls is program-reachable
            // and its suspends answer to the same refusal. Deliberately NOT
            // counted: LRM 24.3 scopes the countdown to `initial` procedures --
            // the simulation ends "immediately after all the threads and all
            // their descendent threads originating from all initial procedures
            // within all programs have ended" -- and a continuously-active
            // process is not one and never ends, so counting it would hold the
            // counter permanently above zero and the implicit $finish would
            // never fire.
            collect_callees(p.ir, work);
        }
    }
    while (!work.empty()) {
        const auto f = static_cast<uint32_t>(work.back());
        work.pop_back();
        if (program_fns_[f]) {
            continue;
        }
        program_fns_[f] = true;
        collect_callees(mod_.function(static_cast<FunctionId>(f)).ir, work);
    }
}

// Whether `id` is reachable from a program block (build_program_fns).
bool DesignQueries::is_program_fn(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < program_fns_.size() && program_fns_[k];
}

// Every call edge of `ir`, with virtual dispatch expanded to EVERY body that
// can occupy the slot rather than only to the statically named target
// `ir::collect_callees` follows.
//
// The union is required here, and in both directions. LRM 24.3.1 makes the home
// region a property of the calling thread, so the question this walk answers is
// "which bodies can a reactive thread reach" -- and a virtual task call reaches
// whichever override the handle holds, which no static target names. Following
// the static target alone would leave an override reached only through a handle
// in NEITHER closure, and it would then fold the Active home and resume a
// program's thread in the wrong region, silently. Because the same union is
// taken from the ordinary roots too, an over-approximation cannot go wrong the
// other way either: a slot both kinds of code dispatch on puts all of its
// overrides in both closures, i.e. marks them shared, and a shared body asks
// the caller instead of folding anything.
//
// build_rng_fns builds the same two tables for the same reason (an override's
// $urandom draw); kept local to each because they are cheap and the two passes
// run at different points of run().
void DesignQueries::collect_home_callees(const Ir&                                   ir,
                                   const std::vector<std::vector<FunctionId>>& slot_fns,
                                   const std::vector<std::vector<FunctionId>>& iface_fns,
                                   std::vector<FunctionId>&                    out) const {
    collect_callees(ir, out);
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        if (ir.tag(i) != Inst::Tag::CallVirtual && ir.tag(i) != Inst::Tag::TaskCallVirtual) {
            continue;
        }
        const auto vci = ir.extra_data<VirtualCallInfo>(ir.payload(i).extra);
        // Two numbering spaces: ordinary vtable slots, and the design-wide
        // interface-method indices an interface-handle dispatch uses (LRM 8.26).
        const std::vector<std::vector<FunctionId>>& table = vci.iface_index != kNoIface ? iface_fns : slot_fns;
        const uint32_t                              idx = vci.iface_index != kNoIface ? vci.iface_index : vci.slot;
        if (idx < table.size()) {
            out.insert(out.end(), table[idx].begin(), table[idx].end());
        }
    }
}

// Which subroutines have a home region that must travel with the calling
// THREAD instead of being folded into the body -- LRM 24.3.1:
//
//   Once a program process starts a thread of execution, all subsequent
//   blocking statements in that thread are scheduled in the Reactive region.
//   This includes subroutine code called by the thread, even if the subroutine
//   code is declared in a module, package, or interface. Effectively, a section
//   of sequential code anywhere in the design or testbench inherits the
//   scheduling region of the thread that calls it.
//
// and 24.5, which states the same rule for the one shape it is easiest to hit:
// "When a task within a design module is called from a program, it shall use
// the reactive region set for its scheduling activities."
//
// That is exactly an INTERSECTION. A body only reactive-home code reaches is
// reactive-home for good, a body only ordinary code reaches is active-home for
// good, and each folds its answer at every park (reactive_home). A body BOTH
// reach has no lexical answer at all -- it is lowered once, and 24.5's own
// example is a `task T` a module declares, one program calling it and one
// module `initial` calling it in the same design -- so it reads its home from
// the calling thread instead (body_home_is_runtime_ / home_ptr), which is the
// clause's own wording made operational.
//
// The two closures:
//   R  reactive-home. Seeded from build_program_fns' and build_reactive_fns'
//      results (a program `initial`, a program's continuous assign / port copy,
//      an assertion action block, and everything they statically call) PLUS the
//      virtual-dispatch union out of every reactive-home PROCESS body, which
//      those two passes cannot see because they never walk a process with this
//      walker.
//   A  active-home. Every other process, plus the same catch-all
//      build_reactive_fns used: a function OUTSIDE R contributes its callees,
//      so a chain nothing else reaches still lands somewhere.
//
// A body in neither closure is unreachable -- nothing calls it and no dispatch
// site can land in it -- so its folded Active home can never be observed, and
// it deliberately does not turn the ramp parameter on.
void DesignQueries::build_shared_home_fns() {
    const size_t nfn = mod_.function_count();
    shared_home_fns_.assign(nfn, false);
    reactive_home_fns_.assign(nfn, false);
    design_uses_home_arg_ = false;

    std::vector<std::vector<FunctionId>> slot_fns;
    std::vector<std::vector<FunctionId>> iface_fns;
    const auto collect = [](std::vector<std::vector<FunctionId>>& into, const std::vector<FunctionId>& from) {
        if (into.size() < from.size()) {
            into.resize(from.size());
        }
        for (size_t s = 0; s < from.size(); ++s) {
            into[s].push_back(from[s]);
        }
    };
    for (const ClassDesc& vt : mod_.class_descs()) {
        collect(slot_fns, vt.slots);
        collect(iface_fns, vt.iface_slots);
    }
    // Drain `seeds` into `into`, walking each newly added body's own call edges.
    const auto close = [&](std::vector<bool>& into, std::vector<FunctionId>& seeds) {
        while (!seeds.empty()) {
            const auto f = static_cast<uint32_t>(seeds.back());
            seeds.pop_back();
            if (into[f]) {
                continue;
            }
            into[f] = true;
            collect_home_callees(mod_.function(static_cast<FunctionId>(f)).ir, slot_fns, iface_fns, seeds);
        }
    };

    std::vector<FunctionId> work;
    for (size_t k = 0; k < nfn; ++k) {
        const auto id = static_cast<FunctionId>(k);
        if (is_program_fn(id) || is_reactive_fn(id)) {
            work.push_back(id);
        }
    }
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Reactive || p.reactive_home) {
            collect_home_callees(p.ir, slot_fns, iface_fns, work);
        }
    }
    close(reactive_home_fns_, work);

    std::vector<bool> active(nfn, false);
    for (const Process& p : mod_.processes()) {
        if (p.activation != Activation::Reactive && !p.reactive_home) {
            collect_home_callees(p.ir, slot_fns, iface_fns, work);
        }
    }
    for (size_t k = 0; k < nfn; ++k) {
        if (!reactive_home_fns_[k]) {
            collect_home_callees(mod_.function(static_cast<FunctionId>(k)).ir, slot_fns, iface_fns, work);
        }
    }
    close(active, work);

    for (size_t k = 0; k < nfn; ++k) {
        shared_home_fns_[k]   = reactive_home_fns_[k] && active[k];
        design_uses_home_arg_ = design_uses_home_arg_ || shared_home_fns_[k];
        // A reactive-home subroutine may now suspend, so its `#0` can park in
        // the re-inactive batch (emit_zero_delay_push) -- for a shared body at
        // run time, on the branch emit_by_home picks. Decided here because
        // run() has to create the batch before any body lowers: lower_finish
        // empties whichever queues exist, whatever order the bodies came in.
        if (reactive_home_fns_[k] && ir_has_delay(mod_.function(static_cast<FunctionId>(k)).ir)) {
            reactive_has_delay_ = true;
        }
    }
}

// Whether `id`'s LEXICAL home is Reactive, i.e. whether reactive-home code
// reaches it (build_shared_home_fns). Bounds-checked like is_program_fn: the
// table is only sized for a design that has reactive code at all.
bool DesignQueries::is_reactive_home_fn(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < reactive_home_fns_.size() && reactive_home_fns_[k];
}

// Whether `id` is reached from BOTH reactive-home and ordinary code, and so has
// no lexical home at all (build_shared_home_fns).
bool DesignQueries::is_shared_home_fn(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < shared_home_fns_.size() && shared_home_fns_[k];
}

// Classify every function reachable as reactive code -- the action-block
// tasks a ReactivePend names, plus their transitive callees. The set is also
// one of build_shared_home_fns' two seeds, which is what actually decides the
// region a #0 inside one of them parks in (emit_zero_delay_push). What the
// reactive region set cannot yet run is refused by
// reject_unsupported_reactive_code, over this classification.
//
// Virtual dispatch is followed through its statically named target only. An
// action block that reached an override through a class handle would have its
// body missed here; the frontend cannot currently produce one (an action block
// lowers to severity tasks and $display), so this is a documented bound rather
// than a silent one -- and it bounds only the REJECTIONS, since
// build_shared_home_fns re-closes the same seed over the whole vtable slot
// before answering the home question.
void DesignQueries::build_reactive_fns() {
    const size_t nfn = mod_.function_count();
    reactive_fns_.assign(nfn, false);

    std::vector<FunctionId> work;
    const auto seed = [&work](const Ir& ir) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto i = static_cast<Index>(k);
            if (ir.tag(i) == Inst::Tag::ReactivePend) {
                work.push_back(ir.extra_data<StrobePendInfo>(ir.payload(i).extra).func);
            }
        }
    };
    for (const Process& p : mod_.processes()) {
        seed(p.ir);
    }
    for (size_t k = 0; k < nfn; ++k) {
        seed(mod_.function(static_cast<FunctionId>(k)).ir);
    }
    while (!work.empty()) {
        const auto f = static_cast<uint32_t>(work.back());
        work.pop_back();
        if (reactive_fns_[f]) {
            continue;
        }
        reactive_fns_[f] = true;
        collect_callees(mod_.function(static_cast<FunctionId>(f)).ir, work);
    }

    // A #0 in reactive code parks in the re-inactive batch, which has to exist
    // before any body lowers (see run()).
    for (size_t k = 0; k < nfn; ++k) {
        if (reactive_fns_[k] && ir_has_delay(mod_.function(static_cast<FunctionId>(k)).ir)) {
            reactive_has_delay_ = true;
        }
    }
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Observed || p.activation == Activation::ReNba) {
            continue;
        }
        if (p.activation == Activation::Reactive || p.reactive_home) {
            // A program `initial` (LRM 24.3) is reactive-home too, and its #0
            // parks in the re-inactive batch exactly as an action block's does.
            // Noted here, before ensure_re_inactive_queue runs, so the batch
            // exists whatever order the bodies lower in -- lower_finish empties
            // whichever queues were created and must see this one.
            //
            // A reactive-home CONTINUOUS process (24.3.1) is scanned on the same
            // terms. No such body can hold a Delay today -- a continuous assign
            // lowers to a store, and `assign #d` to an inertial store, neither of
            // which suspends -- so this is the local statement of the invariant
            // emit_zero_delay_push depends on rather than a live case. The
            // SUBROUTINE half of the same invariant is build_shared_home_fns',
            // which scans every reactive-home body it classifies for a Delay.
            if (ir_has_delay(p.ir)) {
                reactive_has_delay_ = true;
            }
        }
    }
}

// Whether `ir` holds a `Fork`, or calls something that does. A `Fork` used to
// be possible only in a coroutine body, so a syntactic scan of the process was
// enough; LRM 13.4.4 allows `fork … join_none` in a plain FUNCTION, so the scan
// has to close over calls or a fork reached one call deep goes unseen. The
// frontend refuses this with a source location (check_spawn_roots); this is the
// independent backstop, so the two are kept in agreement deliberately.
bool DesignQueries::reaches_fork(const Ir& ir) {
    const auto holds_fork = [](const Ir& body) {
        for (uint32_t k = 0; k < body.inst_count(); ++k) {
            if (body.tag(static_cast<Index>(k)) == Inst::Tag::Fork) {
                return true;
            }
        }
        return false;
    };
    if (holds_fork(ir)) {
        return true;
    }
    std::vector<uint8_t>    seen(mod_.function_count(), 0);
    std::vector<FunctionId> work;
    collect_callees(ir, work);
    while (!work.empty()) {
        const auto f = static_cast<uint32_t>(work.back());
        work.pop_back();
        if (f >= seen.size() || seen[f] != 0) {
            continue;
        }
        seen[f]          = 1;
        const Ir& body   = mod_.function(static_cast<FunctionId>(f)).ir;
        if (holds_fork(body)) {
            return true;
        }
        collect_callees(body, work);
    }
    return false;
}

// True when instruction `i` in `ir` is an array shuffle (DynArrayShuffle /
// QueueShuffle), which draws from the thread's RNG like $urandom.
bool DesignQueries::is_shuffle(const Ir& ir, Index i) {
    const Inst::Tag tag = ir.tag(i);
    return tag == Inst::Tag::DynArrayShuffle || tag == Inst::Tag::QueueShuffle;
}

// True when a body draws from an RNG state directly: the $urandom family, or
// an array shuffle (which advances the same state, through the runtime rather
// than inline -- see rt_dynarr_shuffle). The seed set of build_rng_fns.
bool DesignQueries::ir_draws_rng(const Ir& ir) {
    for (size_t k = 0; k < ir.inst_count(); ++k) {
        const auto idx = static_cast<Index>(k);
        switch (ir.tag(idx)) {
            case Inst::Tag::Urandom:
            case Inst::Tag::UrandomSeeded:
            case Inst::Tag::UrandomRange:
                return true;
            default:
                if (is_shuffle(ir, idx)) {
                    return true;
                }
                break;
        }
    }
    return false;
}

// May-finish closure (`--stat=finish`), measurement only.
//
// Sizing study for the cooperative-$finish migration
// (docs/design/cooperative-finish.md). Replacing rt_finish's longjmp with an
// ordinary return means a call that can reach a $finish must be followed by
// a test of the finishing flag, so the caller can return too. That test is
// the whole cost of the scheme in designs that never finish, and it is only
// needed at call sites whose callee can actually reach a $finish — which is
// what this counts.
//
// A subroutine is may-finish if its own body contains a Finish ($finish,
// $stop, or the finish $fatal appends) or if it calls a may-finish callee.
// A virtual call can dispatch to any override, so once anything in the design
// finishes, a body that makes a virtual call is may-finish too (matching
// virtual_call_may_finish at the call site itself).
//
// Scan one body for a Finish, collecting its call edges on the way. The edges
// are ir::collect_callees', so a `$finish` inside a fork child marks the
// forking body may-finish: a child is a body of its parent, and the parent
// blocks on it at a `join`.
bool DesignQueries::scan_finish(const Ir& ir, std::vector<FunctionId>* out) {
    bool finishes = false;
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto idx = static_cast<Index>(k);
        if (ir.tag(idx) == Inst::Tag::Finish) {
            finishes = true;
        }
        if (out != nullptr) {
            inst_callees(ir, idx, *out);
        }
    }
    return finishes;
}

// Which subroutines can reach a $finish, directly or through a callee. A call
// to one of these needs a post-call test of rt_finishing so the caller can
// leave too; every other call site is untouched. `direct_out`, when given,
// receives the un-closed seeds (the stat report distinguishes them).
std::vector<uint8_t> DesignQueries::compute_may_finish(std::vector<uint8_t>* direct_out) const {
    const auto                           nf = static_cast<uint32_t>(mod_.function_count());
    std::vector<uint8_t>                 direct(nf, 0);
    std::vector<std::vector<FunctionId>> callees(nf);
    for (uint32_t f = 0; f < nf; ++f) {
        direct[f] = scan_finish(mod_.function(static_cast<FunctionId>(f)).ir, &callees[f]) ? 1 : 0;
    }
    // A DPI import has no IR body, so the scan above gives it no callees at all
    // -- yet its native C can call straight back into any `export "DPI-C"`
    // subroutine, and an exported body is ordinary SV that may `$finish`. Add
    // that edge explicitly: without it, an import whose C reaches a $finish is
    // not in the closure, its call site emits no post-call rt_finishing test,
    // and the finish does not unwind -- the caller runs on past a $finish, which
    // is a wrong answer rather than a missing optimization. Which export the C
    // picks is unknowable here, so the edge goes to every one; that is exact
    // whenever no export finishes (the overwhelmingly common case adds nothing)
    // and conservative otherwise. This matters most for an import TASK, whose
    // whole purpose is to reach an exported task, but an import FUNCTION calling
    // an exported function has always had the same reachability.
    if (!mod_.dpi_exports.empty()) {
        for (uint32_t f = 0; f < nf; ++f) {
            if (!mod_.function(static_cast<FunctionId>(f)).is_dpi) {
                continue;
            }
            for (const DpiExport& ex : mod_.dpi_exports) {
                callees[f].push_back(ex.func);
            }
        }
    }
    // Seeds first, then the closure below.
    std::vector<uint8_t> may(direct);
    // Seeded before the closure so a virtual call's may-finish reaches every
    // caller up the chain. Without it the call site tested rt_finishing and left,
    // but its caller, not in the closure, ran on with whatever the abandoned call
    // returned -- a garbage class handle in UVM, after a stubbed method's $fatal.
    if (std::any_of(direct.begin(), direct.end(), [](uint8_t v) { return v != 0; })) {
        for (uint32_t f = 0; f < nf; ++f) {
            const Ir& ir = mod_.function(static_cast<FunctionId>(f)).ir;
            for (uint32_t k = 0; k < ir.inst_count() && may[f] == 0; ++k) {
                const Inst::Tag tag = ir.tag(static_cast<Index>(k));
                if (tag == Inst::Tag::CallVirtual || tag == Inst::Tag::TaskCallVirtual) {
                    may[f] = 1;
                }
            }
        }
    }
    // Close over the call graph backwards from the may-finish bodies: a caller of
    // a may-finish body is may-finish. A worklist fixpoint, not a memoized DFS --
    // a DFS that meets a cycle gives the in-progress callee only what it has so
    // far and then freezes it, so with f -> {g, h}, g -> f and h finishing, g was
    // finished before f learned about h and stayed clean, and the code after a call
    // to g ran on past a $finish. Each body enters the list at most once (when it
    // first becomes may-finish), so the loop is bounded by nf pops.
    std::vector<std::vector<uint32_t>> callers(nf);
    for (uint32_t f = 0; f < nf; ++f) {
        for (const FunctionId c : callees[f]) {
            callers[static_cast<uint32_t>(c)].push_back(f);
        }
    }
    std::vector<uint32_t> work;
    work.reserve(nf);
    for (uint32_t f = 0; f < nf; ++f) {
        if (may[f] != 0) {
            work.push_back(f);
        }
    }
    for (size_t next = 0; next < work.size(); ++next) {
        for (const uint32_t caller : callers[work[next]]) {
            if (may[caller] == 0) {
                may[caller] = 1;
                work.push_back(caller);
            }
        }
    }
    assert(work.size() <= nf && "each body is queued at most once");
    if (direct_out != nullptr) {
        *direct_out = std::move(direct);
    }
    return may;
}

// The active task queue: ready-to-run coroutine handles held in a fixed-size
// global used as a FIFO ring (active events may fire in any order per the LRM,
// so the discipline is free). FIFO over LIFO is deliberate: wakes enqueue
// behind the current batch, so combinational cascades settle breadth-first —
// each process runs at most once per wave and the worst case is bounded by
// net depth, where LIFO's depth-first re-entry is exponential on dense
// fan-in. It also runs same-instant processes in declaration order. Created
// once, lazily, so the timer callback (built while lowering a process) and
// emit_active_run share it.
// Number of fork-child bodies in the design = Σ fork widths (each fork child
// is one Function). Says whether the design forks at all; the ring bound needs
// the per-body activation counts below, not this raw total.
size_t DesignQueries::fork_child_count() const {
    size_t n = 0;
    for (size_t k = 0; k < mod_.function_count(); ++k) {
        if (mod_.function(static_cast<FunctionId>(k)).is_fork_child) {
            ++n;
        }
    }
    return n;
}

// Whether the design forks at all. Memoized: every ring push asks, and the
// answer cannot change once the module is built.
bool DesignQueries::design_forks() {
    if (!design_forks_.has_value()) {
        design_forks_ = fork_child_count() != 0;
    }
    return *design_forks_;
}

DesignQueries::BodyActivations DesignQueries::body_activations() const {
    const size_t nfn = mod_.function_count();
    // Edges into each function, as (source, callee) pairs. kProcessSource is
    // the source for a process body, whose multiplicity is fixed at one.
    static constexpr uint32_t kProcessSource = ~0u;
    // Spawned by a fork whose parent does not wait for it, so the number that
    // can be live at once is a run-time quantity: contributes the ceiling.
    static constexpr uint32_t kUnboundedSource = ~1u;
    struct Edge {
        uint32_t from;
        uint32_t to;
    };
    std::vector<Edge> edges;
    bool              imprecise = false;
    const auto        walk      = [&](const Ir& ir, uint32_t from) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto           i = static_cast<Index>(k);
            const Inst::Payload& p = ir.payload(i);
            switch (ir.tag(i)) {
                case Inst::Tag::TaskCall:
                    edges.push_back({ from, static_cast<uint32_t>(ir.extra_data<TaskCallInfo>(p.extra).func) });
                    break;
                case Inst::Tag::Call:
                    edges.push_back({ from, static_cast<uint32_t>(ir.extra_data<CallInfo>(p.extra).func) });
                    break;
                case Inst::Tag::TaskCallVirtual:
                case Inst::Tag::CallVirtual:
                    edges.push_back({ from, static_cast<uint32_t>(ir.extra_data<VirtualCallInfo>(p.extra).func) });
                    imprecise = true;
                    break;
                case Inst::Tag::Fork: {
                    // `join` blocks the parent until every child is done, so a
                    // site contributes one live child per activation of the body
                    // containing it. The other two kinds do not wait, so a loop
                    // around the fork can have any number live at once.
                    const auto& info = ir.extra_data<ForkInfo>(p.extra);
                    const uint32_t src =
                      info.kind == ForkKind::Join ? from : kUnboundedSource;
                    for (const Index kid : ir.region(info.children)) {
                        edges.push_back({ src, static_cast<uint32_t>(kid) });
                    }
                    break;
                }
                default:
                    break;
            }
        }
    };
    for (const Process& p : mod_.processes()) {
        walk(p.ir, kProcessSource);
    }
    for (size_t f = 0; f < nfn; ++f) {
        walk(mod_.function(static_cast<FunctionId>(f)).ir, static_cast<uint32_t>(f));
    }

    // Reachable-from-a-fork-child, relaxed over the same edge set. Seeded with
    // the fork children themselves; a body a child calls is just as uncounted
    // by the process-chain bound as the child is.
    std::vector<uint8_t> from_fork(nfn, 0);
    for (size_t f = 0; f < nfn; ++f) {
        from_fork[f] = mod_.function(static_cast<FunctionId>(f)).is_fork_child ? 1 : 0;
    }
    const auto synthetic = [](uint32_t from) {
        return from == kProcessSource || from == kUnboundedSource;
    };
    for (bool grew = true; grew;) {
        grew = false;
        for (const Edge& e : edges) {
            // A child of an unbounded fork is a fork child itself, so it is
            // already seeded; only real body-to-body edges propagate.
            if (!synthetic(e.from) && from_fork[e.from] != 0 && from_fork[e.to] == 0) {
                from_fork[e.to] = 1;
                grew            = true;
            }
        }
    }

    std::vector<size_t> mult(nfn, 0);
    bool                converged = false;
    for (size_t round = 0; !converged && round <= nfn; ++round) {
        std::vector<size_t> next(nfn, 0);
        for (const Edge& e : edges) {
            const size_t src = e.from == kProcessSource     ? 1
                             : e.from == kUnboundedSource   ? kMaxForkRingSlots
                                                            : mult[e.from];
            next[e.to]       = std::min(next[e.to] + src, kMaxForkRingSlots);
        }
        converged = next == mult;
        mult      = std::move(next);
    }
    if (!converged || imprecise) {
        return { std::vector<size_t>(nfn, kMaxForkRingSlots), std::move(from_fork), false };
    }
    return { std::move(mult), std::move(from_fork), true };
}

// The ring slots `fork … join` needs beyond the one-per-process baseline:
// Σ over fork-child bodies of their live activations (see body_activations).
size_t DesignQueries::fork_ring_slots() const {
    if (fork_child_count() == 0) {
        return 0;
    }
    const BodyActivations act = body_activations();
    if (!act.exact) {
        return kMaxForkRingSlots;
    }
    size_t slots = 0;
    for (size_t f = 0; f < mod_.function_count(); ++f) {
        if (mod_.function(static_cast<FunctionId>(f)).is_fork_child) {
            slots = std::min(slots + act.mult[f], kMaxForkRingSlots);
        }
    }
    return slots;
}

// Whether a coroutine frame for this body can hold a reference into the collected
// heap, and therefore MUST be registered. Deliberately asymmetric: a false
// positive costs two out-of-line calls per activation, a false negative is a
// use-after-free the first time a collection runs while the frame holds the only
// reference to an object -- so anything not provably safe answers true.
//
// A frame word comes to hold a heap reference through exactly five doors, and the
// list is exhaustive because a coroutine frame holds precisely the coroutine's
// allocas plus the SSA values live across a suspend, nothing else:
//
//   1. a declared local, whose alloca CoroSplit hoists into the frame;
//   2. a formal, including a method's implicit `this` (lower/Subroutines.cpp, splice_this). The
//      parameter copies are frame locals as well, but an output / inout / ref
//      formal's slot holds a pointer instead of the value, so both lists are
//      walked rather than assuming one covers the other;
//   3. a `ref` formal, whose ACTUAL the callee cannot see. A `ref` bound to a
//      class property is a raw interior pointer into an object body that passes
//      no witness chain (StateLayout.cpp, ref_actual_arg) -- a reference the frame
//      holds with no class-typed value anywhere in sight, and one
//      rt_gc_find_object resolves back to its object precisely so it needs no
//      epoch machinery (Gc.h:281-287). Unconditional, because the direction is
//      caller-chosen:
//      that includes a fork child, whose every formal is an ArgDir::Ref capture
//      of an enclosing frame slot (lower/Statements.cpp, lower_fork) and which may capture a
//      formal that is itself a `ref` bound to an object interior;
//   4. an SSA temporary CoroSplit spills at an offset nobody controls, which is
//      why the last test is over VALUES and not only over declared storage;
//   5. a local or formal whose type is, or contains, a CONTAINER whose contents
//      can reach a class handle. This door was closed by fiat until P4: the shape
//      was refused outright, so an earlier draft of this comment could argue that
//      no container element is ever a reference. elem_ops_for now describes it
//      instead (docs/design/garbage-collection.md), so the door is real, and
//      it is a door of its own rather than a case of 1 and 2 because the reference
//      is not IN the frame at all: the frame holds a handle to a malloc'd payload
//      that holds the handles, which a conservative scan of the frame cannot
//      follow (Gc.h:228-232). Registering the frame is still required, because the
//      container's own rt_gc_container registration covers the payload while the
//      SAME activation may separately spill a bare handle loaded out of it.
//
// Doors 1, 2 and 5 are one test: reaches_class_handle is the transitive question,
// so it answers true for a bare handle, for a handle inside an aggregate, AND for
// a container whose elements or keys can reach one. It replaced a storage-only
// walk (holds_class_handle) that answered false for `Cell q[$]` -- which was
// sound only while the shape was refused.
bool DesignQueries::frame_may_hold_gc_ref(const Function& f) {
    assert((f.arg_dirs.empty() || f.arg_dirs.size() == f.param_types.size()) &&
           "arg_dirs is absent or parallel to param_types (Module.h:534-537)");
    if (std::ranges::find(f.arg_dirs, ArgDir::Ref) != f.arg_dirs.end()) {
        return true; // door 3
    }
    for (const Ref t : f.local_types) {
        if (reaches_class_handle(t)) {
            return true; // doors 1 and 5
        }
    }
    for (const Ref t : f.param_types) {
        if (reaches_class_handle(t)) {
            return true; // doors 2 and 5
        }
    }
    return ir_may_hold_gc_ref(f.ir); // door 4
}

// The same question for a process body. A process declares no formal and no frame
// local -- its variables are module signals, which is why frame_slots_ is empty
// for one (:3677) and why the precise global root tables already cover that
// storage -- so the only door left open is door 4, the spilled temporary.
bool DesignQueries::frame_may_hold_gc_ref(const Process& p) {
    return ir_may_hold_gc_ref(p.ir);
}

// Door 4: does any instruction of this body produce or consume a value that is,
// or points into, a class object?
//
// Every handle-typed value in a body traces back to one of six producers, so
// testing those plus the class-specific consumers covers every temporary
// CoroSplit could spill:
//   * `new` (ClassNew), and the object of an automatic `event` (EventNew);
//   * a read of handle-typed module storage (Signal -- a module-scope handle
//     variable, a declared event, or a static class property block);
//   * a call whose return type is a handle (Call), or any virtual dispatch;
//   * a reference to a formal or a declared local of handle type (Arg / Local);
//   * `process::self()` (ProcQuery), which reads no storage and calls nothing: its
//     object is a collected class body (docs/design/process-class.md) that only
//     a handle in a frame word may keep alive across a suspend;
//   * a wait on a declared event (Wait), whose frame-resident node names the
//     object without the body ever reading the variable.
// Everything else -- HandleDeref, ClassIsA, a store, a `$cast`, passing an
// argument -- can only forward a handle one of those already produced. TaskCall
// needs no case of its own: a task returns nothing (LRM 13.3) and writes its
// output / inout formals through pointers to the CALLER's storage, which the
// caller names with its own Local / Arg / Signal.
//
// A flat scan of the instruction column, like ir_has_expect_wait (:9942): the
// region tree is irrelevant here, only whether a tag occurs at all.
bool DesignQueries::ir_may_hold_gc_ref(const Ir& ir) {
    const size_t n = ir.inst_count();
    for (size_t k = 0; k < n; ++k) {
        const auto           i = static_cast<Index>(k);
        const Inst::Payload& p = ir.payload(i);
        switch (ir.tag(i)) {
            case Inst::Tag::HandleDeref:
            case Inst::Tag::ClassIsA:
            case Inst::Tag::ClassImplements:
            // A virtual dispatch loads the vtable out of its receiver's object
            // body (load_vtable_callee), so it always has a handle in hand.
            case Inst::Tag::CallVirtual:
            case Inst::Tag::TaskCallVirtual:
                return true;
            case Inst::Tag::Signal:
                if (reaches_class_handle(mod_.signal(p.signal).type)) {
                    return true;
                }
                break;
            case Inst::Tag::Local:
            case Inst::Tag::Arg:
                // Redundant for a task, whose local_types / param_types the
                // caller already walked, but NOT for a process: a process has no
                // frame-local table (:3313), so an `automatic` handle in an always
                // block reaches its frame as a spilled temporary and this is the
                // only place its declared type is visible.
                if (reaches_class_handle(ir.tag(i) == Inst::Tag::Local ? p.local.type
                                                                      : p.arg.type)) {
                    return true;
                }
                break;
            case Inst::Tag::Call: {
                const Ref ret =
                  mod_.function(ir.extra_data<CallInfo>(p.extra).func).return_type;
                // A void return has no type image to walk at all; any other return
                // type is a value the caller holds.
                if (ret != mod_.pool.void_type && reaches_class_handle(ret)) {
                    return true;
                }
                break;
            }
            case Inst::Tag::ProcQuery:
                // Only `self()` yields a handle; `status()` is a state number and
                // `get_randstate()` a string.
                if (ir.extra_data<ProcCtlInfo>(p.extra).op == ProcOp::Self) {
                    return true;
                }
                break;
            case Inst::Tag::EventNew:
                return true;
            case Inst::Tag::Wait:
                // A wait on a declared event parks a node of this frame on the
                // object the variable names, and the node's owner word is then
                // what keeps that object alive if the variable is reassigned
                // meanwhile. The frontend reads the variable ahead of the wait
                // today, which the Signal case already answers, but nothing in
                // the wait itself needs that read, so this does not rely on it.
                for (const WaitEdge& e : ir.wait_edges(p.extra)) {
                    if (e.inst == kNoWaitHandle && e.handle == kNoWaitHandle &&
                        mod_.signal(e.signal).is_event) {
                        return true;
                    }
                }
                break;
            default:
                break;
        }
    }
    return false;
}

// Does any process or subroutine in the design contain a $finish / $stop --
// or can the design end by LRM 24.3's implicit one? Gates the drain loop's
// finished test; memoized, since emit_active_run asks once per unit module.
//
// A program `initial` counts even though no body holds an Inst::Tag::Finish:
// 24.3's "the entire simulation shall terminate by means of an implicit call
// to the $finish system task" is emitted by emit_program_end, and it stops the
// run the same cooperative way an explicit $finish does -- set rt_finishing,
// empty the rings, and let each drain notice on its empty edge. Without this
// the drains never test the flag, so a design whose only way to end is the
// implicit finish (no explicit $finish anywhere) ran forever.
bool DesignQueries::design_has_finish() {
    if (!design_has_finish_.has_value()) {
        const auto scan = [](const Ir& ir) {
            for (size_t k = 0; k < ir.inst_count(); ++k) {
                if (ir.tag(static_cast<Index>(k)) == Inst::Tag::Finish) {
                    return true;
                }
            }
            return false;
        };
        bool found = has_program_initial();
        for (const Process& p : mod_.processes()) {
            found = found || scan(p.ir);
        }
        for (uint32_t f = 0; f < mod_.function_count() && !found; ++f) {
            found = found || scan(mod_.function(static_cast<FunctionId>(f)).ir);
        }
        design_has_finish_ = found;
    }
    return *design_has_finish_;
}

// Whether the design has anything to sample. A design with no concurrent
// assertions must pay nothing for this region existing.
bool DesignQueries::has_preponed() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Preponed) {
            return true;
        }
    }
    return false;
}

// Whether any Final process files a `cover` site's counts. Only asked with `--coverage` on.
bool DesignQueries::has_cover_sites() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation != Activation::Final) {
            continue;
        }
        for (size_t i = 0; i < p.ir.inst_count(); ++i) {
            const auto at = static_cast<Index>(i);
            if (p.ir.tag(at) == Inst::Tag::Severity &&
                p.ir.extra_data<SeverityInfo>(p.ir.payload(at).extra).level == static_cast<uint32_t>(Severity::Cover)) {
                return true;
            }
        }
    }
    return false;
}

// Whether any process runs in the Observed region. A design with no
// concurrent assertions must pay nothing for the region existing.
bool DesignQueries::has_observed() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Observed) {
            return true;
        }
    }
    return false;
}

// Whether any process belongs to the reactive region set by being program
// code (LRM 24.3): a program block's `initial`, or a continuous construct
// declared inside a program, whose home is Reactive too (24.3.1). Either
// presence alone means the design needs the reactive region set even with no
// concurrent assertion anywhere -- and a program whose only member is an
// `assign` has no Activation::Reactive process at all, so both arms are
// load-bearing. A design with no program pays nothing, exactly like
// has_observed.
bool DesignQueries::has_program() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Reactive || p.reactive_home) {
            return true;
        }
    }
    return false;
}

// Whether any process is a reactive-home CONTINUOUS one: a program's port copy,
// `assign`, or the resolver of a net a program drives (LRM 24.3.1, 24.3.2).
// Narrower than has_program(), which a program with only `initial`s satisfies as
// well: only a continuous process needs the reactive continuous ring, and a
// design without one emits the two-ring scheduler it always did.
// ir::Process::reactive_home is set on Activation::Always processes only, so this
// is "any reactive-home process that is not an `initial`".
bool DesignQueries::has_reactive_continuous() const {
    for (const Process& p : mod_.processes()) {
        if (p.reactive_home) {
            return true;
        }
    }
    return false;
}

// Whether any process is a program block's `initial` PROCEDURE (LRM 24.3).
// Deliberately narrower than has_program(): the clause's two rules -- terminate
// a program's descendant threads when all its `initial`s have ended, then end
// the simulation when every program's have -- count `initial` procedures, and a
// program's reactive-home continuous code (24.3.1) is not one and never reaches
// an end. Keyed on the activation alone so it cannot start answering yes for
// one.
bool DesignQueries::has_program_initial() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Reactive) {
            return true;
        }
    }
    return false;
}

// Whether any process runs in the Re-NBA region. A design with no clocking
// block pays nothing for the region existing, exactly like has_observed.
bool DesignQueries::has_renba() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::ReNba) {
            return true;
        }
    }
    return false;
}

// Whether `id` is reachable as reactive code (build_reactive_fns).
bool DesignQueries::is_reactive_fn(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < reactive_fns_.size() && reactive_fns_[k];
}

// Whether `ir` executes an `expect`, i.e. whether its home region can change
// while it runs. Direct occurrences only: an expect inside a task would need
// the region to travel up the call chain to the process's frame, which this
// per-frame slot cannot do, and the `expect` lowering refuses that shape.
bool DesignQueries::ir_has_expect_wait(const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        if (ir.tag(static_cast<Index>(k)) == Inst::Tag::ExpectWait) {
            return true;
        }
    }
    return false;
}

// Whether `ir` holds a `#delay`. Asked of a reactive-home body so run() knows
// to create the re-inactive batch before anything lowers: a `#0` in reactive
// code parks there rather than in the inactive queue (emit_zero_delay_push),
// and lower_finish has to see the batch to empty it.
bool DesignQueries::ir_has_delay(const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        if (ir.tag(static_cast<Index>(k)) == Inst::Tag::Delay) {
            return true;
        }
    }
    return false;
}

} // namespace clotho::ir
