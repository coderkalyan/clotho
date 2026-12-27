#include "ir/DesignQueries.h"

#include <algorithm>
#include <cassert>
#include <utility>

#include "ir/Analysis.h"
#include "ir/TypeModel.h"

namespace clotho::ir {

DesignQueries::DesignQueries(const Module& mod, bool process_randstate)
  : mod_(mod)
  , calls_(mod) {
    build_shared_home_fns();
    build_body_runs();
    build_rng_fns(process_randstate);
    build_may_stop();

    design_forks_ = fork_child_count() != 0;

    design_has_finish_ = has_program_initial();
    for (const Process& p : mod_.processes()) {
        design_has_finish_ = design_has_finish_ || ir_finishes(p.ir);
    }
    for (uint32_t f = 0; f < mod_.function_count() && !design_has_finish_; ++f) {
        design_has_finish_ = ir_finishes(mod_.function(static_cast<FunctionId>(f)).ir);
    }
}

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

bool DesignQueries::is_gc_container(Ref type) {
    return types::is_container(mod_.pool, type) && reaches_class_handle(type);
}

// Finds the subroutines that take their scheduling region from the calling thread (LRM 24.3.1,
// 24.5). These are the ones reached both from reactive-home code (program code and action
// blocks) and from ordinary code. A subroutine reached from only one kind has a fixed region.
void DesignQueries::build_shared_home_fns() {
    const size_t nfn = mod_.function_count();
    shared_home_fns_.assign(nfn, false);
    design_uses_home_arg_ = false;

    // Reactive-home code is program code (LRM 24.3) and action blocks, with all they call.
    std::vector<FunctionId> work;
    const auto              pend_targets = [&](auto&& body) { calls_.callees(body, EdgeKind::Reactive, work); };
    for (size_t k = 0; k < nfn; ++k) {
        pend_targets(static_cast<FunctionId>(k));
    }
    program_proc_count_ = 0;
    for (const Process& p : mod_.processes()) {
        pend_targets(p);
        // Only an `initial` ends, so only those count for the implicit $finish (LRM 24.3).
        program_proc_count_ += p.activation == Activation::Reactive ? 1 : 0;
        const bool program_code = p.activation == Activation::Reactive || p.reactive_home;
        if (program_code) {
            calls_.callees(p, EdgeKind::Calls, work);
        }
        // Program code (LRM 24.3) and expect bodies park #0 in the re-inactive batch, which must
        // exist before any body lowers.
        if (p.activation != Activation::ReNba && p.activation != Activation::Observed &&
            (program_code || ir_has_expect_wait(p.ir)) && ir_has_delay(p.ir)) {
            reactive_has_delay_ = true;
        }
    }
    reactive_home_fns_ = calls_.reach(std::move(work), EdgeKind::Calls);
    for (size_t k = 0; k < nfn; ++k) {
        if (reactive_home_fns_[k] && ir_has_delay(mod_.function(static_cast<FunctionId>(k)).ir)) {
            reactive_has_delay_ = true;
        }
    }
    // With no reactive-home body nothing can be shared.
    if (std::ranges::find(reactive_home_fns_, true) == reactive_home_fns_.end()) {
        return;
    }

    std::vector<FunctionId> ordinary;
    for (const Process& p : mod_.processes()) {
        if (p.activation != Activation::Reactive && !p.reactive_home) {
            calls_.callees(p, EdgeKind::Calls, ordinary);
        }
    }
    for (size_t k = 0; k < nfn; ++k) {
        if (!reactive_home_fns_[k]) {
            calls_.callees(static_cast<FunctionId>(k), EdgeKind::Calls, ordinary);
        }
    }
    const std::vector<bool> active = calls_.reach(std::move(ordinary), EdgeKind::Calls);

    for (size_t k = 0; k < nfn; ++k) {
        shared_home_fns_[k]   = reactive_home_fns_[k] && active[k];
        design_uses_home_arg_ = design_uses_home_arg_ || shared_home_fns_[k];
    }
}

bool DesignQueries::is_reactive_home_fn(FunctionId id) const {
    return reactive_home_fns_[static_cast<uint32_t>(id)];
}

bool DesignQueries::is_shared_home_fn(FunctionId id) const {
    return shared_home_fns_[static_cast<uint32_t>(id)];
}

std::vector<bool> DesignQueries::find_reactive_fns(const Module& mod, const CallGraph& calls) {
    std::vector<FunctionId> work;
    for (const Process& p : mod.processes()) {
        calls.callees(p, EdgeKind::Reactive, work);
    }
    for (size_t k = 0; k < mod.function_count(); ++k) {
        calls.callees(static_cast<FunctionId>(k), EdgeKind::Reactive, work);
    }
    return calls.reach(std::move(work), EdgeKind::Calls);
}

// Whether `ir` draws from its thread's RNG: the $urandom family and array shuffles.
bool DesignQueries::ir_draws_rng(const Ir& ir) {
    for (size_t k = 0; k < ir.inst_count(); ++k) {
        const auto idx = static_cast<Index>(k);
        switch (ir.tag(idx)) {
            case Inst::Tag::Urandom:
            case Inst::Tag::UrandomSeeded:
            case Inst::Tag::UrandomRange:
            case Inst::Tag::ContainerShuffle:
                return true;
            default:
                break;
        }
    }
    return false;
}

void DesignQueries::build_body_runs() {
    body_runs_.assign(mod_.function_count(), BodyRun::Called);
    std::vector<FunctionId> targets;
    const auto              note = [&](const auto& body) {
        for (const auto& [edges, run] :
             { std::pair{ EdgeKind::Strobe | EdgeKind::Monitor, BodyRun::Postponed },
               std::pair{ EdgeKind::Reactive, BodyRun::Reactive } }) {
            targets.clear();
            calls_.callees(body, edges, targets);
            for (const FunctionId f : targets) {
                BodyRun& of = body_runs_[static_cast<uint32_t>(f)];
                assert((of == BodyRun::Called || of == run) && "a body is run one way");
                of = run;
            }
        }
    };
    for (uint32_t f = 0; f < mod_.function_count(); ++f) {
        const auto id = static_cast<FunctionId>(f);
        if (mod_.function(id).is_fork_child) {
            body_runs_[f] = BodyRun::Forked;
        }
        note(id);
    }
    for (const Process& p : mod_.processes()) {
        note(p);
    }
}

// Finds the functions and processes that draw from the RNG, closed over callers, and the
// functions that need a generator state of their own.
void DesignQueries::build_rng_fns(bool process_randstate) {
    const size_t      nfn   = mod_.function_count();
    const auto        procs = mod_.processes();
    rng_procs_.assign(procs.size(), false);

    // LRM 8.26: a virtual call reaches every override, not the static target. MonitorSet is
    // excluded (ramped from main with the fallback state).
    constexpr EdgeKind edges = EdgeKind::Direct | EdgeKind::VirtualAll | EdgeKind::ForkChild | EdgeKind::Pend;

    std::vector<FunctionId> drawers;
    for (uint32_t f = 0; f < nfn; ++f) {
        if (ir_draws_rng(mod_.function(static_cast<FunctionId>(f)).ir)) {
            drawers.push_back(static_cast<FunctionId>(f));
        }
    }
    std::vector<bool>       draws = calls_.reached_by(drawers, edges);
    std::vector<FunctionId> tmp;
    for (size_t k = 0; k < procs.size(); ++k) {
        if (ir_draws_rng(procs[k].ir)) {
            rng_procs_[k] = true;
            continue;
        }
        tmp.clear();
        calls_.callees(procs[k], edges, tmp);
        rng_procs_[k] =
          std::any_of(tmp.begin(), tmp.end(), [&](FunctionId c) { return draws[static_cast<uint32_t>(c)]; });
    }
    // LRM 9.7, 18.14. Dynamic process::srandom/set_randstate forces per-thread RNG states.
    if (process_randstate) {
        std::fill(rng_procs_.begin(), rng_procs_.end(), true);
        for (uint32_t f = 0; f < nfn; ++f) {
            if (mod_.function(static_cast<FunctionId>(f)).is_fork_child) {
                draws[f] = true;
            }
        }
    }
    // LRM 9.3.2, 18.14.1. Bodies that outlive their caller own and seed their own RNG.
    rng_own_fns_.assign(nfn, false);
    for (uint32_t f = 0; f < nfn; ++f) {
        rng_own_fns_[f] = body_runs_[f] != BodyRun::Called && draws[f];
    }
}

DesignQueries::BodyRun DesignQueries::body_run(FunctionId id) const {
    return body_runs_[static_cast<uint32_t>(id)];
}

bool DesignQueries::fn_owns_rng(FunctionId id) const {
    return rng_own_fns_[static_cast<uint32_t>(id)];
}

bool DesignQueries::proc_draws_rng(size_t proc) const {
    return rng_procs_[proc];
}

bool DesignQueries::any_proc_draws_rng() const {
    return std::find(rng_procs_.begin(), rng_procs_.end(), true) != rng_procs_.end();
}

bool DesignQueries::ir_finishes(const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        if (stop_of(ir, static_cast<Index>(k)) == Stop::Run) {
            return true;
        }
    }
    return false;
}

// Which subroutines can reach a $finish, which a `kill` or `$exit`, and which act on the
// thread running them.
void DesignQueries::build_may_stop() {
    const size_t            nf = mod_.function_count();
    std::vector<FunctionId> finishing;
    std::vector<FunctionId> killing;
    std::vector<FunctionId> own_thread;
    for (size_t f = 0; f < nf; ++f) {
        const auto id       = static_cast<FunctionId>(f);
        const Ir&  ir       = mod_.function(id).ir;
        bool       finishes = false;
        bool       kills    = false;
        bool       acts     = false;
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto                i    = static_cast<Index>(k);
            const std::optional<Stop> stop = stop_of(ir, i);
            finishes                       = finishes || stop == Stop::Run;
            kills                          = kills || stop == Stop::Thread;
            if (const Inst::Tag t = ir.tag(i); t == Inst::Tag::ProcCtl || t == Inst::Tag::ProcQuery) {
                const ProcOp op = ir.extra_data<ProcCtlInfo>(ir.payload(i).extra).op;
                acts            = acts || op == ProcOp::Self || op == ProcOp::DisableFork;
            }
        }
        if (finishes) {
            finishing.push_back(id);
        }
        if (kills) {
            killing.push_back(id);
        }
        if (acts) {
            own_thread.push_back(id);
        }
    }
    any_fn_may_finish_ = !finishing.empty();
    any_fn_may_kill_   = !killing.empty();
    // A DPI import's C code can call any export, hence EdgeKind::DpiExport.
    may_finish_ = calls_.reached_by(finishing, EdgeKind::Calls | EdgeKind::DpiExport);
    may_kill_   = calls_.reached_by(killing, EdgeKind::Calls | EdgeKind::DpiExport);
    if (!own_thread.empty()) {
        needs_thread_ = calls_.reached_by(own_thread, EdgeKind::Calls | EdgeKind::DpiExport);
    }
}

bool DesignQueries::proc_needs_thread(const Process& p) const {
    return !needs_thread_.empty() && std::ranges::any_of(calls_.sites(p), [&](const CallSite& site) {
        return intersects(site.kind, EdgeKind::Calls) && std::ranges::any_of(calls_.targets(site), [&](FunctionId f) {
                   return needs_thread_[static_cast<uint32_t>(f)];
               });
    });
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
                case Inst::Tag::CallVirtual: {
                    const VirtualCallInfo vci = ir.extra_data<VirtualCallInfo>(p.extra);
                    if (vci.via_handle()) {
                        for (const FunctionId f : mod_.vif_methods[vci.slot]) {
                            edges.push_back({ from, static_cast<uint32_t>(f) });
                        }
                        break;
                    }
                    edges.push_back({ from, static_cast<uint32_t>(vci.func) });
                    imprecise = true;
                    break;
                }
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
    std::vector<FunctionId> children;
    for (size_t f = 0; f < nfn; ++f) {
        if (mod_.function(static_cast<FunctionId>(f)).is_fork_child) {
            children.push_back(static_cast<FunctionId>(f));
        }
    }
    const std::vector<bool> reached = calls_.reach(std::move(children), EdgeKind::Calls);
    std::vector<uint8_t>    from_fork(reached.begin(), reached.end());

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
                return true;
            case Inst::Tag::CallVirtual:
            case Inst::Tag::TaskCallVirtual: {
                // A dispatch can pick a class method, whose `this` is a handle. A call through
                // an interface handle passes none, and hands one on only as its result.
                const VirtualCallInfo vci = ir.extra_data<VirtualCallInfo>(p.extra);
                const Ref             ret = mod_.function(vci.func).return_type;
                if (!vci.via_handle() || (ret != mod_.pool.void_type && reaches_class_handle(ret))) {
                    return true;
                }
                break;
            }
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

DesignQueries::ProgramExits DesignQueries::find_program_exits(const Module& mod, const CallGraph& calls) {
    ProgramExits out;
    const auto   all   = mod.processes();
    const size_t nproc = all.size();
    if (std::ranges::none_of(all, [](const Process& p) { return p.activation == Activation::Reactive; })) {
        return out;
    }
    out.inst_of_proc.assign(nproc, kNoProgramInst);
    std::vector<uint32_t> scope_of_inst;
    for (uint32_t k = 0; k < nproc; ++k) {
        if (all[k].activation != Activation::Reactive) {
            continue;
        }
        uint32_t inst = kNoProgramInst;
        for (uint32_t i = 0; i < scope_of_inst.size(); ++i) {
            if (scope_of_inst[i] == all[k].scope) {
                inst = i;
                break;
            }
        }
        if (inst == kNoProgramInst) {
            inst = static_cast<uint32_t>(scope_of_inst.size());
            scope_of_inst.push_back(all[k].scope);
            out.inst_procs.emplace_back();
        }
        out.inst_of_proc[k] = inst;
        out.inst_procs[inst].push_back(k);
    }

    // LRM 24.7. kNoProgramInst (ignored), <inst> (owned), or kAmbiguousProgramInst (refused).
    const size_t nfn = mod.function_count();
    out.fn_owner.assign(nfn, kNoProgramInst);
    for (uint32_t inst = 0; inst < out.inst_procs.size(); ++inst) {
        std::vector<FunctionId> seeds;
        for (const uint32_t p : out.inst_procs[inst]) {
            calls.callees(all[p], EdgeKind::Calls, seeds);
        }
        const std::vector<bool> reached = calls.reach(std::move(seeds), EdgeKind::Calls);
        for (size_t f = 0; f < nfn; ++f) {
            if (reached[f]) {
                uint32_t& owner = out.fn_owner[f];
                owner           = owner == kNoProgramInst ? inst : kAmbiguousProgramInst;
            }
        }
    }
    // LRM 24.7, 24.3.1. Non-`initial` processes (including reactive continuous ones) seed the ignored arm.
    std::vector<FunctionId> seeds;
    for (const Process& p : all) {
        if (p.activation != Activation::Reactive) {
            calls.callees(p, EdgeKind::Calls, seeds);
        }
    }
    const std::vector<bool> from_design = calls.reach(std::move(seeds), EdgeKind::Calls);
    // LRM 35.8. C code can call an export in any thread, so a function reached from one has no
    // single owner either. A task keeps the answer of its SystemVerilog calls (#1077).
    std::vector<FunctionId> exports;
    for (const DpiExport& ex : mod.dpi_exports) {
        exports.push_back(ex.func);
    }
    const std::vector<bool> from_c = calls.reach(std::move(exports), EdgeKind::Calls);
    for (size_t f = 0; f < nfn; ++f) {
        const bool outside = from_design[f] || (from_c[f] && !mod.function(static_cast<FunctionId>(f)).is_task);
        if (outside && out.fn_owner[f] != kNoProgramInst) {
            out.fn_owner[f] = kAmbiguousProgramInst;
        }
    }
    return out;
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
