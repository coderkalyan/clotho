#include "ir/DesignQueries.h"

#include <algorithm>
#include <cassert>

#include "ir/Analysis.h"
#include "ir/TypeModel.h"

namespace clotho::ir {

// Whether a value of `type` can reach a class or event handle, directly, through container
// elements, or through an associative-array key (LRM 7.8.3). A class's own fields are not
// followed: the collector traces those from the object itself, and stopping there also keeps a
// self-referential class from looping.
bool DesignQueries::reaches_class_handle(Ref type) {
    assert(type != Ref::Invalid && "reachability needs a real type");
    const uint32_t key = static_cast<uint32_t>(type);
    if (const auto it = reaches_class_handle_.find(key); it != reaches_class_handle_.end()) {
        return it->second;
    }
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
                // For an associative array, `fields_id` holds the key type. A wildcard key
                // (`right != 0`) is never a handle.
                if (t.right == 0) {
                    work.push_back(static_cast<Ref>(t.fields_id));
                }
                break;
            case Type::Kind::Struct:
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

// Finds the subroutines reachable from program code (LRM 24.3), and counts the program `initial`
// procedures.
void DesignQueries::build_program_fns() {
    const size_t nfn = mod_.function_count();
    program_fns_.assign(nfn, false);
    program_proc_count_ = 0;

    std::vector<FunctionId> work;
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Reactive) {
            // Counted for the LRM 24.3 implicit $finish.
            ++program_proc_count_;
            collect_callees(p.ir, work);
        } else if (p.reactive_home) {
            // Continuous program code is reachable but never ends, so it is not counted (LRM 24.3).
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

bool DesignQueries::is_program_fn(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < program_fns_.size() && program_fns_[k];
}

// Call edges of `ir`, with a virtual call expanded to every body its slot can hold. The static
// target alone would miss an override reached through a handle, which would then run in the
// wrong region (LRM 24.3.1).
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
        // Interface dispatch (LRM 8.26) indexes its own table.
        const std::vector<std::vector<FunctionId>>& table = vci.iface_index != kNoIface ? iface_fns : slot_fns;
        const uint32_t                              idx = vci.iface_index != kNoIface ? vci.iface_index : vci.slot;
        if (idx < table.size()) {
            out.insert(out.end(), table[idx].begin(), table[idx].end());
        }
    }
}

DesignQueries::DispatchTables DesignQueries::dispatch_tables() const {
    DispatchTables tables;
    const auto collect = [](std::vector<std::vector<FunctionId>>& into, const std::vector<FunctionId>& from) {
        if (into.size() < from.size()) {
            into.resize(from.size());
        }
        for (size_t s = 0; s < from.size(); ++s) {
            into[s].push_back(from[s]);
        }
    };
    for (const ClassDesc& vt : mod_.class_descs()) {
        collect(tables.slot_fns, vt.slots);
        collect(tables.iface_fns, vt.iface_slots);
    }
    return tables;
}

// Finds the subroutines that take their scheduling region from the calling thread (LRM 24.3.1,
// 24.5). These are the ones reached both from reactive-home code (program code and action
// blocks) and from ordinary code. A subroutine reached from only one kind has a fixed region.
void DesignQueries::build_shared_home_fns() {
    const size_t nfn = mod_.function_count();
    shared_home_fns_.assign(nfn, false);
    reactive_home_fns_.assign(nfn, false);
    design_uses_home_arg_ = false;

    const auto [slot_fns, iface_fns] = dispatch_tables();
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
        // A reactive-home body's #0 needs the re-inactive batch, which must exist before any body
        // lowers.
        if (reactive_home_fns_[k] && ir_has_delay(mod_.function(static_cast<FunctionId>(k)).ir)) {
            reactive_has_delay_ = true;
        }
    }
}

bool DesignQueries::is_reactive_home_fn(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < reactive_home_fns_.size() && reactive_home_fns_[k];
}

bool DesignQueries::is_shared_home_fn(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < shared_home_fns_.size() && shared_home_fns_[k];
}

// Finds the functions reachable from an action block (ReactivePend). A virtual call is followed
// to its static target only.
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

    // A #0 in reactive code needs the re-inactive batch, which must exist before any body lowers.
    for (size_t k = 0; k < nfn; ++k) {
        if (reactive_fns_[k] && ir_has_delay(mod_.function(static_cast<FunctionId>(k)).ir)) {
            reactive_has_delay_ = true;
        }
    }
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Observed || p.activation == Activation::ReNba) {
            continue;
        }
        if (p.activation == Activation::Reactive || p.reactive_home || ir_has_expect_wait(p.ir)) {
            // Program code (LRM 24.3) and expect bodies park #0 in the re-inactive batch too.
            if (ir_has_delay(p.ir)) {
                reactive_has_delay_ = true;
            }
        }
    }
}

// Whether `ir` forks, or calls something that does (LRM 13.4.4 allows a fork in a function).
// check_spawn_roots in the frontend reports the same shapes as errors. This is a second check.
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

bool DesignQueries::is_shuffle(const Ir& ir, Index i) {
    const Inst::Tag tag = ir.tag(i);
    return tag == Inst::Tag::DynArrayShuffle || tag == Inst::Tag::QueueShuffle;
}

// Whether `ir` draws from its thread's RNG: the $urandom family and array shuffles.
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

// Finds the functions and processes that draw from the RNG, closed over callers, and the
// functions that need a generator state of their own.
void DesignQueries::build_rng_fns(bool process_randstate) {
    const size_t      nfn   = mod_.function_count();
    const auto        procs = mod_.processes();
    std::vector<bool> draws(nfn, false);
    // LRM 9.3.2, 18.14.1. Bodies that outlive their caller own and seed their own RNG.
    std::vector<bool> detached(nfn, false);
    rng_procs_.assign(procs.size(), false);

    // LRM 8.26. Virtual calls reach every override in the slot.
    const auto [slot_fns, iface_fns] = dispatch_tables();

    // MonitorSet is excluded (ramped from main with the fallback state).
    const auto callees = [&](const Ir& ir, std::vector<FunctionId>& out) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto           i = static_cast<Index>(k);
            const Inst::Payload& p = ir.payload(i);
            switch (ir.tag(i)) {
                case Inst::Tag::Call:
                    out.push_back(ir.extra_data<CallInfo>(p.extra).func);
                    break;
                case Inst::Tag::TaskCall:
                    out.push_back(ir.extra_data<TaskCallInfo>(p.extra).func);
                    break;
                case Inst::Tag::CallVirtual:
                case Inst::Tag::TaskCallVirtual: {
                    const auto                                  vci = ir.extra_data<VirtualCallInfo>(p.extra);
                    const std::vector<std::vector<FunctionId>>& table =
                      vci.iface_index != kNoIface ? iface_fns : slot_fns;
                    const uint32_t idx = vci.iface_index != kNoIface ? vci.iface_index : vci.slot;
                    if (idx < table.size()) {
                        out.insert(out.end(), table[idx].begin(), table[idx].end());
                    }
                    break;
                }
                case Inst::Tag::Fork:
                    for (const Index kid : ir.region(ir.extra_data<ForkInfo>(p.extra).children)) {
                        out.push_back(static_cast<FunctionId>(kid));
                    }
                    break;
                case Inst::Tag::StrobePend:
                case Inst::Tag::ReactivePend:
                    out.push_back(ir.extra_data<StrobePendInfo>(p.extra).func);
                    break;
                default:
                    break;
            }
        }
    };

    const auto note_detached = [&](const Ir& ir) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto i = static_cast<Index>(k);
            switch (ir.tag(i)) {
                case Inst::Tag::StrobePend:
                case Inst::Tag::ReactivePend:
                case Inst::Tag::MonitorSet:
                    detached[static_cast<uint32_t>(ir.extra_data<StrobePendInfo>(ir.payload(i).extra).func)] = true;
                    break;
                default:
                    break;
            }
        }
    };

    std::vector<std::vector<uint32_t>> callers(nfn);
    std::vector<FunctionId>            tmp;
    std::vector<uint32_t>              work;
    for (uint32_t f = 0; f < nfn; ++f) {
        const Function& fu = mod_.function(static_cast<FunctionId>(f));
        detached[f]        = detached[f] || fu.is_fork_child;
        if (ir_draws_rng(fu.ir)) {
            draws[f] = true;
            work.push_back(f);
        }
        note_detached(fu.ir);
        tmp.clear();
        callees(fu.ir, tmp);
        for (const FunctionId c : tmp) {
            callers[static_cast<uint32_t>(c)].push_back(f);
        }
    }
    while (!work.empty()) {
        const uint32_t f = work.back();
        work.pop_back();
        for (const uint32_t c : callers[f]) {
            if (!draws[c]) {
                draws[c] = true;
                work.push_back(c);
            }
        }
    }
    for (size_t k = 0; k < procs.size(); ++k) {
        note_detached(procs[k].ir);
        if (ir_draws_rng(procs[k].ir)) {
            rng_procs_[k] = true;
            continue;
        }
        tmp.clear();
        callees(procs[k].ir, tmp);
        rng_procs_[k] =
          std::any_of(tmp.begin(), tmp.end(), [&](FunctionId c) { return draws[static_cast<uint32_t>(c)]; });
    }
    // LRM 9.7, 18.14. Dynamic process::srandom/set_randstate forces per-thread RNG states.
    if (process_randstate) {
        std::fill(rng_procs_.begin(), rng_procs_.end(), true);
        for (uint32_t f = 0; f < nfn; ++f) {
            if (mod_.function(static_cast<FunctionId>(f)).is_fork_child) {
                detached[f] = true;
                draws[f]    = true;
            }
        }
    }
    rng_own_fns_.assign(nfn, false);
    for (uint32_t f = 0; f < nfn; ++f) {
        rng_own_fns_[f] = detached[f] && draws[f];
    }
}

bool DesignQueries::fn_owns_rng(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    assert(k < rng_own_fns_.size() && "build_rng_fns runs first");
    return rng_own_fns_[k];
}

bool DesignQueries::proc_draws_rng(size_t proc) const {
    assert(proc < rng_procs_.size() && "build_rng_fns runs first");
    return rng_procs_[proc];
}

bool DesignQueries::any_proc_draws_rng() const {
    return std::find(rng_procs_.begin(), rng_procs_.end(), true) != rng_procs_.end();
}

// Whether `ir` contains a Finish ($finish, $stop, or a fatal $fatal). Also appends its call edges
// to `out`.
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

// Which subroutines can reach a $finish. If `direct_out` is given, it receives the ones that
// finish directly.
std::vector<uint8_t> DesignQueries::compute_may_finish(std::vector<uint8_t>* direct_out) const {
    const auto                           nf = static_cast<uint32_t>(mod_.function_count());
    std::vector<uint8_t>                 direct(nf, 0);
    std::vector<std::vector<FunctionId>> callees(nf);
    for (uint32_t f = 0; f < nf; ++f) {
        direct[f] = scan_finish(mod_.function(static_cast<FunctionId>(f)).ir, &callees[f]) ? 1 : 0;
    }
    // A DPI import's C code can call any export, so it gets an edge to each.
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
    std::vector<uint8_t> may(direct);
    // Once anything finishes, any virtual call may reach it.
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
    // Close backwards over callers with a worklist. A memoized DFS would be wrong on recursion.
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

size_t DesignQueries::fork_child_count() const {
    size_t n = 0;
    for (size_t k = 0; k < mod_.function_count(); ++k) {
        if (mod_.function(static_cast<FunctionId>(k)).is_fork_child) {
            ++n;
        }
    }
    return n;
}

bool DesignQueries::design_forks() {
    if (!design_forks_.has_value()) {
        design_forks_ = fork_child_count() != 0;
    }
    return *design_forks_;
}

DesignQueries::BodyActivations DesignQueries::body_activations() const {
    const size_t nfn = mod_.function_count();
    // Edge source for a process body, which runs once.
    static constexpr uint32_t kProcessSource = ~0u;
    // Edge source for a child of join_any or join_none, which can have any number of live copies.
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
                    // Only `join` waits for its children, so only its children are bounded.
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

    // Bodies reachable from a fork child.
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

// Ring slots the fork children need beyond one per process.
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

// Whether a coroutine frame of `f` can hold a reference to a collected object, and so must be
// registered with the collector. If that cannot be ruled out, it returns true. A frame can hold
// such a reference through a local or formal whose type reaches a handle, through a `ref` formal,
// or through a spilled temporary (ir_may_hold_gc_ref).
bool DesignQueries::frame_may_hold_gc_ref(const Function& f) {
    assert((f.arg_dirs.empty() || f.arg_dirs.size() == f.param_types.size()) &&
           "arg_dirs is absent or parallel to param_types (Module.h:534-537)");
    if (std::ranges::find(f.arg_dirs, ArgDir::Ref) != f.arg_dirs.end()) {
        return true;
    }
    for (const Ref t : f.local_types) {
        if (reaches_class_handle(t)) {
            return true;
        }
    }
    for (const Ref t : f.param_types) {
        if (reaches_class_handle(t)) {
            return true;
        }
    }
    return ir_may_hold_gc_ref(f.ir);
}

// A process has no formals or frame locals, so only a spilled temporary can hold a reference.
bool DesignQueries::frame_may_hold_gc_ref(const Process& p) {
    return ir_may_hold_gc_ref(p.ir);
}

// Whether any instruction of `ir` produces or uses an object handle, which could be spilled into
// the coroutine frame. An instruction not listed below can only pass on a handle that a listed
// one produced.
bool DesignQueries::ir_may_hold_gc_ref(const Ir& ir) {
    const size_t n = ir.inst_count();
    for (size_t k = 0; k < n; ++k) {
        const auto           i = static_cast<Index>(k);
        const Inst::Payload& p = ir.payload(i);
        switch (ir.tag(i)) {
            case Inst::Tag::HandleDeref:
            case Inst::Tag::ClassIsA:
            case Inst::Tag::ClassImplements:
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
                // A process has no frame-local table, so its locals' types are only seen here.
                if (reaches_class_handle(ir.tag(i) == Inst::Tag::Local ? p.local.type
                                                                      : p.arg.type)) {
                    return true;
                }
                break;
            case Inst::Tag::Call: {
                const Ref ret =
                  mod_.function(ir.extra_data<CallInfo>(p.extra).func).return_type;
                if (ret != mod_.pool.void_type && reaches_class_handle(ret)) {
                    return true;
                }
                break;
            }
            case Inst::Tag::ProcQuery:
                if (ir.extra_data<ProcCtlInfo>(p.extra).op == ProcOp::Self) {
                    return true;
                }
                break;
            case Inst::Tag::EventNew:
                return true;
            case Inst::Tag::Wait:
                // The wait's node keeps the event object alive even if the variable is reassigned.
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

// Whether the design can finish: some body contains a Finish, or the design has a program
// `initial`, which ends the simulation implicitly (LRM 24.3).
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

bool DesignQueries::has_preponed() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Preponed) {
            return true;
        }
    }
    return false;
}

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

bool DesignQueries::has_observed() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Observed) {
            return true;
        }
    }
    return false;
}

// Whether the design has program code (LRM 24.3): an `initial` or a continuous construct (24.3.1).
bool DesignQueries::has_program() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Reactive || p.reactive_home) {
            return true;
        }
    }
    return false;
}

// Whether the design has a reactive-home continuous process: a program's port copy, `assign` or
// net resolver (LRM 24.3.1).
bool DesignQueries::has_reactive_continuous() const {
    for (const Process& p : mod_.processes()) {
        if (p.reactive_home) {
            return true;
        }
    }
    return false;
}

// Whether the design has a program `initial` procedure (LRM 24.3). Continuous program code is
// excluded because it never ends.
bool DesignQueries::has_program_initial() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Reactive) {
            return true;
        }
    }
    return false;
}

bool DesignQueries::has_renba() const {
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::ReNba) {
            return true;
        }
    }
    return false;
}

bool DesignQueries::is_reactive_fn(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < reactive_fns_.size() && reactive_fns_[k];
}

// Whether `ir` itself executes an `expect`. Calls are not followed, because an `expect` reached
// through a call is an error in the lowering.
bool DesignQueries::ir_has_expect_wait(const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        if (ir.tag(static_cast<Index>(k)) == Inst::Tag::ExpectWait) {
            return true;
        }
    }
    return false;
}

bool DesignQueries::ir_has_delay(const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        if (ir.tag(static_cast<Index>(k)) == Inst::Tag::Delay) {
            return true;
        }
    }
    return false;
}

} // namespace clotho::ir
