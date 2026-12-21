// Design analyses run by the backend: reachability, fusion groups, subscription order, reactive and program closures.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

// Append the byte offset of every class-handle word in `type`'s INLINE storage
// to `out`, `base` being the offset of that storage. Covers a bare handle, and
// handles nested inside fixed unpacked arrays and unpacked structs; it does not
// descend through a dynamic array / queue / associative array, whose elements
// live in a separate heap buffer this table cannot address. Those elements ARE
// traced since P4, by their own rt_elem_ops (`handles` / `inner`, elem_ops_for),
// reached either from a container root table or from an owning object's map
// leaves (docs/design/garbage-collection.md) -- so a container handle is a
// BOUNDARY here, not a hole. reaches_class_handle answers the transitive
// question.
//
// "Class handle" here means any handle to a collected object, which an event
// handle is too (types::is_object_handle). That predicate is precisely what
// keeps a `chandle` out of the table: chandle lowers to a plain unsigned 64-bit
// integer type (lower/Types.cpp, lower_type). Tracing one would hand the
// collector a foreign DPI pointer, which it never allocated
// (docs/design/garbage-collection.md, "Never in scope").
//
// Explicit worklist, never recursion (TigerStyle): the storage tree of an
// array-of-struct-of-array property is arbitrarily deep.
void Backend::collect_class_handles(Ref type, uint64_t base, llvm::Type* storage, std::vector<uint32_t>& out) {
    // Every step pops one node of a finite storage tree, so the walk terminates
    // for any type the frontend can build; the cap turns a malformed type graph
    // (a struct transitively containing itself BY VALUE) into a loud crash
    // rather than a hang (TigerStyle).
    [[maybe_unused]] static constexpr uint32_t kWalkStepsMax = 1u << 24;
    struct Node {
        Ref         type;
        uint64_t    base;
        llvm::Type* storage;
    };
    assert(storage != nullptr && "a storage mirror is required to read offsets");
    const llvm::DataLayout& dl = env_->llmod.getDataLayout();
    std::vector<Node>       work{ { type, base, storage } };
    [[maybe_unused]] uint32_t steps = 0;
    while (!work.empty()) {
        ++steps;
        assert(steps < kWalkStepsMax && "class storage walk did not converge");
        const Node  n = work.back();
        work.pop_back();
        const Type& t = std::get<Type>(mod_.pool.get(n.type));
        if (types::is_object_handle(mod_.pool, n.type)) {
            assert(n.base % 8 == 0 && "a handle word is 8-byte aligned");
            out.push_back(static_cast<uint32_t>(n.base));
            continue;
        }
        if (t.kind == Type::Kind::UnpackedArray) {
            auto*          arr    = llvm::cast<llvm::ArrayType>(n.storage);
            llvm::Type*    et     = arr->getElementType();
            const uint64_t stride = dl.getTypeAllocSize(et);
            for (uint64_t k = 0; k < arr->getNumElements(); ++k) {
                work.push_back({ t.element, n.base + k * stride, et });
            }
            continue;
        }
        if (t.kind == Type::Kind::Struct && !t.is_packed) {
            auto*       st = llvm::cast<llvm::StructType>(n.storage);
            const auto* sl = dl.getStructLayout(st);
            uint32_t    f  = 0;
            for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
                work.push_back({ fld.type, n.base + sl->getElementOffset(f), st->getElementType(f) });
                ++f;
            }
        }
        // Anything else -- a scalar, a real, a string, a container handle -- owns
        // no inline class handle. A container's ELEMENTS may, and they are traced
        // through that container's own rt_elem_ops rather than from here.
    }
}

// Which members a nonblocking write through a handle targets. The write names
// one representative instance's signal; the mark is spread across the
// definition, because the handle may name any instance and every writer of the
// member has to agree on the path.
void Backend::collect_vif_nba() {
    const auto n = mod_.signals().size();
    vif_nba_.assign(n, false);
    bool any = false;
    // A write whose lvalue reaches through a handle names it syntactically.
    const auto scan = [&](const Ir& ir, bool whole_body_is_vif) {
        for (size_t k = 0; k < ir.inst_count(); ++k) {
            const auto idx = static_cast<Index>(k);
            // The deferred stores count too (`vif.sig <= #d x` / `<= @e x`): the
            // mark is what gives their records the resolved instance, and it also
            // has to move the member's plain NBAs onto the same pointer-carrying
            // path so the two agree on where the member lives. So does a
            // whole-container NBA (`vif.q <= rhs`), whose record then carries the
            // instance its commit wakes.
            const bool deferred =
              ir.tag(idx) == Inst::Tag::StoreNbDelay || ir.tag(idx) == Inst::Tag::StoreNbEvent;
            const bool gated  = ir.tag(idx) == Inst::Tag::StoreNbGated;
            const bool handle = ir.tag(idx) == Inst::Tag::HandleCopyNb;
            if (ir.tag(idx) != Inst::Tag::StoreNb && !deferred && !gated && !handle) {
                continue;
            }
            const LvalueRoot r =
              lvalue_root(ir, deferred || gated || handle ? ir.payload(idx).op_extra.op : ir.payload(idx).binary.l);
            if (ir.tag(r.root) == Inst::Tag::IfaceSignal) {
                vif_nba_[static_cast<uint32_t>(
                  ir.extra_data<IfaceMember>(ir.payload(r.root).op_extra.extra).signal)] = true;
                any = true;
                continue;
            }
            // Inside a subroutine reached through a handle, a bare member
            // reference IS a write through a handle -- the instance is the one
            // formal 0 named, not the one the body was lowered against. Its
            // lvalue is an ordinary Signal, so nothing about the statement says
            // so; the body does. Without this the write stages into the
            // representative's block shadow and commits into the wrong instance.
            if (whole_body_is_vif && ir.tag(r.root) == Inst::Tag::Signal) {
                vif_nba_[static_cast<uint32_t>(ir.payload(r.root).signal)] = true;
                any = true;
            }
        }
    };
    for (const Process& pr : mod_.processes()) {
        scan(pr.ir, /*whole_body_is_vif=*/false);
    }
    for (size_t f = 0; f < mod_.function_count(); ++f) {
        const Function& fn = mod_.function(static_cast<FunctionId>(f));
        scan(fn.ir, fn.takes_iface_ctx);
    }
    if (any) {
        spread_by_definition(vif_nba_);
    }
}

// Spread a per-signal mark across every instance of each definition, by
// (definition name, index within its own scope) -- the pair that identifies a
// member independently of which instance it belongs to.
void Backend::spread_by_definition(std::vector<bool>& mark) {
    ankerl::unordered_dense::map<std::string, std::vector<bool>> want;
    const auto note = [&](auto&& self, const InstanceScope& sc) -> void {
        auto& w = want[sc.def_name];
        w.resize(std::max(w.size(), sc.signals.size()), false);
        for (uint32_t k = 0; k < sc.signals.size(); ++k) {
            w[k] = w[k] || mark[static_cast<uint32_t>(sc.signals[k])];
        }
        for (const InstanceScope& c : sc.children) {
            self(self, c);
        }
    };
    const auto apply = [&](auto&& self, const InstanceScope& sc) -> void {
        const auto& w = want[sc.def_name];
        for (uint32_t k = 0; k < sc.signals.size() && k < w.size(); ++k) {
            mark[static_cast<uint32_t>(sc.signals[k])] =
              mark[static_cast<uint32_t>(sc.signals[k])] || w[k];
        }
        for (const InstanceScope& c : sc.children) {
            self(self, c);
        }
    };
    for (const InstanceScope& top : mod_.tops()) {
        note(note, top);
    }
    for (const InstanceScope& top : mod_.tops()) {
        apply(apply, top);
    }
}

// Which (member, edge) pairs a `@(edge vif.sig)` parks on. The wait names one
// representative instance's signal; every instance of that definition needs the
// head, because the handle may name any of them, so the mark is spread by
// definition exactly as DesignFacts::vif_reachable is.
void Backend::collect_vif_waits() {
    const auto n = mod_.signals().size();
    vif_wait_.assign(n, { false, false, false });
    vif_head_ord_.assign(n, { ~0u, ~0u, ~0u });
    const auto scan = [&](const Ir& ir) {
        for (size_t k = 0; k < ir.inst_count(); ++k) {
            const auto idx = static_cast<Index>(k);
            if (ir.tag(idx) != Inst::Tag::Wait) {
                continue;
            }
            for (const WaitEdge& we : ir.wait_edges(ir.payload(idx).extra)) {
                if (we.inst != kNoWaitHandle) {
                    vif_wait_[static_cast<uint32_t>(we.signal)][we.edge] = true;
                }
            }
        }
    };
    for (const Process& pr : mod_.processes()) {
        scan(pr.ir);
    }
    for (size_t f = 0; f < mod_.function_count(); ++f) {
        scan(mod_.function(static_cast<FunctionId>(f)).ir);
    }
    // Spread each mark across the definition: a representative's def-local
    // position is shared by its twins, and the layout must be too.
    std::array<bool, 3> any{ false, false, false };
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t e = 0; e < 3; ++e) {
            any[e] = any[e] || vif_wait_[i][e];
        }
    }
    if (!any[0] && !any[1] && !any[2]) {
        return;
    }
    // Index within its own scope -> the edges wanted, per definition name.
    ankerl::unordered_dense::map<std::string, std::vector<std::array<bool, 3>>> want;
    const auto note = [&](auto&& self, const InstanceScope& sc) -> void {
        auto& w = want[sc.def_name];
        w.resize(std::max(w.size(), sc.signals.size()), { false, false, false });
        for (uint32_t k = 0; k < sc.signals.size(); ++k) {
            const auto si = static_cast<uint32_t>(sc.signals[k]);
            for (uint32_t e = 0; e < 3; ++e) {
                w[k][e] = w[k][e] || vif_wait_[si][e];
            }
        }
        for (const InstanceScope& c : sc.children) {
            self(self, c);
        }
    };
    const auto apply = [&](auto&& self, const InstanceScope& sc) -> void {
        const auto& w = want[sc.def_name];
        for (uint32_t k = 0; k < sc.signals.size() && k < w.size(); ++k) {
            const auto si = static_cast<uint32_t>(sc.signals[k]);
            for (uint32_t e = 0; e < 3; ++e) {
                vif_wait_[si][e] = vif_wait_[si][e] || w[k][e];
            }
        }
        for (const InstanceScope& c : sc.children) {
            self(self, c);
        }
    };
    for (const InstanceScope& top : mod_.tops()) {
        note(note, top);
    }
    for (const InstanceScope& top : mod_.tops()) {
        apply(apply, top);
    }
}

// Reject what the reactive region set cannot yet run: in the bodies
// build_reactive_fns classified as reactive, and in the resume-once region
// processes.
void Backend::reject_unsupported_reactive_code() {
    for (size_t k = 0; k < mod_.function_count(); ++k) {
        if (queries_.is_reactive_fn(static_cast<FunctionId>(k))) {
            const Function& f = mod_.function(static_cast<FunctionId>(k));
            reject_unsupported_reactive(f.name, f.ir);
        }
    }
    for (const Process& p : mod_.processes()) {
        if (p.activation == Activation::Observed) {
            reject_resume_once(p.ir, "Observed", "property evaluation, LRM 4.4.2.5");
        } else if (p.activation == Activation::ReNba) {
            reject_resume_once(p.ir, "Re-NBA", "clocking block drives, LRM 4.4.2.8");
        }
    }
}

// What reactive code may not contain. Every rejection here is a hole in the
// region set, not a source error, so each names what is missing. The
// frontend's ReactiveSafetyChecker refuses the same shapes with a source
// location; this is the backend's independent backstop and the two are kept
// in agreement deliberately.
void Backend::reject_unsupported_reactive(const std::string& where, const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        switch (ir.tag(static_cast<Index>(k))) {
            case Inst::Tag::StoreNbDelay:
            case Inst::Tag::StoreNbEvent:
            case Inst::Tag::StoreInertialDelay:
                // TODO: no longer a wake-path problem -- none of these three
                // suspends the issuing process, so the parked handle has
                // nothing to say about them. What is unsettled is the COMMIT
                // region. A plain `x <= y` issued in Reactive commits in
                // Re-NBA (re_nba.commit in emit_active_run). These carry their
                // own timing, so the update lands in a LATER time slot, where
                // emit_intra_commit runs it in that slot's ordinary NBA region
                // -- not its Re-NBA one. LRM 4.4.2.8 describes Re-NBA as the
                // region for nonblocking updates issued from the reactive
                // region set, without saying which slot's region a delayed one
                // belongs to, and the LRM does not settle it. Refused rather than
                // guessed.
                throw BackendError{ "a delayed or event-controlled nonblocking assignment in "
                                    "reactive code (the action block of a concurrent assertion, "
                                    "here in '" +
                                    where + "') is not supported" };
            case Inst::Tag::ExpectWait:
                // Owned by the `expect` lowering (ExpectStmt); recorded here
                // because this function is the backend's single backstop for
                // what reactive code may contain. ExpectWake needs no case: it
                // is emitted only by emit_monitor into its own Observed
                // process and can never appear in a body a user wrote.
                throw BackendError{ "an `expect` inside reactive code (the action block of a "
                                    "concurrent assertion) is not supported: it blocks the "
                                    "executing process until its property completes, and an "
                                    "action block is a zero-time thunk the reactive drain "
                                    "resumes exactly once" };
            default:
                break;
        }
    }
}

// What a resume-once region process may not contain -- an Observed body
// (an emit_run_once region) or a Re-NBA one (the same). Both are run to
// completion by a single resume at a point where the NBA region has already
// committed, so neither may suspend, and neither is in the reactive region set
// that LRM 4.4.2.8 scopes the update region to.
void Backend::reject_resume_once(const Ir& ir, std::string_view region, std::string_view what) {
    if (queries_.reaches_fork(ir)) {
        // Same reason as the Delay / Wait case below, one call deep: a spawned
        // child would be pushed onto a ring this region's straight-line run never
        // drains. LRM 13.4.4 refuses the source shape too (check_spawn_roots).
        throw BackendError{ "a fork in a " + std::string(region) + "-region process (" +
                            std::string(what) + ") is not supported" };
    }
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        switch (ir.tag(static_cast<Index>(k))) {
            case Inst::Tag::Delay:
            case Inst::Tag::Wait:
                // TODO: a body that suspends needs its region to be a queue that
                // can be re-entered, not a straight-line run. Resuming it once
                // would silently truncate the body.
                throw BackendError{ "a timing control in a " + std::string(region) + "-region process (" +
                                    std::string(what) + ") is not supported" };
            case Inst::Tag::StoreNb:
            case Inst::Tag::StoreNbGated:
            case Inst::Tag::StoreNbDelay:
            case Inst::Tag::StoreNbEvent:
            case Inst::Tag::StoreInertialDelay:
            case Inst::Tag::EventTriggerNb:
            case Inst::Tag::EventTriggerNbDelayed:
                // LRM 4.4.2.8 scopes the update region to nonblocking assignments
                // made from the REACTIVE region set, and neither of these
                // processes is in it; committing one there would be clotho
                // inventing a schedule the LRM does not give. A clocking block
                // drive is not one of these: LRM 14.16 puts the value change
                // itself in Re-NBA, which is where that body already runs, so it
                // stores directly.
                throw BackendError{ "a nonblocking assignment in a " + std::string(region) +
                                    "-region process (" + std::string(what) + ") is not supported" };
            default:
                break;
        }
    }
}

// Static-subscription order: a topological sort of processes over the
// blocking-write wake graph (edge P -> Q iff P blocking-writes a signal in
// Q's sensitivity list). Wait-queue bucket entries fill in subscription
// order and the FIFO drain pops in bucket order, so subscribing in this
// order runs producers before consumers within a settle wave: an acyclic
// blocking cascade settles in one wave regardless of source order.
//
// NBA writes are deliberately not edges — a commit lands between drains and
// starts a fresh wave, so they cannot cause same-wave re-evaluation, and
// excluding them removes the clocked feedback that would otherwise make
// every sequential design one big SCC.
//
// Cycles (combinational loops): Tarjan SCC + condensation order, so only
// the processes inside a loop keep declaration order among themselves;
// everything downstream of the loop is still placed after it. Convergence
// is unaffected either way — re-wake-on-change still iterates SCCs.
//
// Mixed home regions need nothing here. An edge whose endpoints sit in
// different rings (a program's reactive-home continuous assign feeding a
// design process, LRM 24.3.2) can never be a same-wave ordering constraint:
// the two rings drain in separate passes, and the reader is only reached by
// the active re-settle after the whole reactive drain (emit_active_run), which
// is exactly 24.3.2's "next iteration of the overall scheduling loop". So a
// cross-home edge costs at worst a conservative rank, never a lost wave. The
// other consumer of these edges, comb fusion, refuses to merge across homes
// outright (compute_fusion_groups).
void Backend::compute_subscription_order() {
    const auto     all    = mod_.processes();
    const auto     nprocs = static_cast<uint32_t>(all.size());
    const uint32_t nsigs  = static_cast<uint32_t>(mod_.signals().size());
    sub_order_.resize(nprocs);
    for (uint32_t k = 0; k < nprocs; ++k) {
        sub_order_[k] = k;
    }
    wake_adj_.assign(nprocs, {});
    scc_nontrivial_.assign(nprocs, 0);
    if (nprocs < 2) {
        return;
    }

    // Blocking-written signals of one IR body: Store roots plus out/inout
    // TaskCall actuals (copy-out writes the actual in the caller). Roots
    // that are not signals (function locals / formals) are skipped.

    // Per-function write sets, closed transitively over calls (memoized
    // DFS; an in-progress callee — recursion — contributes what it has so
    // far, an over- or under-approximation that only perturbs ordering).
    const auto                       nf = static_cast<uint32_t>(mod_.function_count());
    std::vector<std::vector<Signal>> fn_writes(nf);
    std::vector<uint8_t>             fn_state(nf, 0); // 0 new, 1 visiting, 2 done
    const auto close_fn = [&](this const auto& self, uint32_t f) -> void {
        if (fn_state[f] != 0) {
            return;
        }
        fn_state[f] = 1;
        const BodyFacts& bf = facts_.functions[f];
        fn_writes[f].insert(fn_writes[f].end(), bf.writes.begin(), bf.writes.end());
        for (const FunctionId c : bf.calls) {
            self(static_cast<uint32_t>(c));
            const auto& cw = fn_writes[static_cast<uint32_t>(c)];
            fn_writes[f].insert(fn_writes[f].end(), cw.begin(), cw.end());
        }
        fn_state[f] = 2;
    };

    // Readers: processes woken by each signal (any edge). One that waits at its head
    // (waits_at_head) counts like a statically subscribed one: the same writes wake it,
    // and the order only ranks.
    std::vector<std::vector<uint32_t>> readers(nsigs);
    for (uint32_t k = 0; k < nprocs; ++k) {
        if (all[k].activation != Activation::Always) {
            continue;
        }
        for (const WaitEvent& w : all[k].wait_events) {
            readers[static_cast<uint32_t>(w.signal)].push_back(k);
        }
    }

    // Adjacency, deduplicated with a per-source stamp. Kept as a member:
    // the comb-fusion pass reuses these edges for component grouping.
    std::vector<std::vector<uint32_t>>& adj = wake_adj_;
    std::vector<uint32_t>               stamp(nprocs, UINT32_MAX);
    for (uint32_t k = 0; k < nprocs; ++k) {
        std::vector<Signal> writes = facts_.processes[k].body.writes;
        for (const FunctionId c : facts_.processes[k].body.calls) {
            close_fn(static_cast<uint32_t>(c));
            const auto& cw = fn_writes[static_cast<uint32_t>(c)];
            writes.insert(writes.end(), cw.begin(), cw.end());
        }
        for (const Signal s : writes) {
            for (const uint32_t q : readers[static_cast<uint32_t>(s)]) {
                if (q == k || stamp[q] == k) {
                    continue;
                }
                stamp[q] = k;
                adj[k].push_back(q);
            }
        }
    }

    // Iterative Tarjan. SCCs complete in reverse condensation-topo order
    // (an SCC finishes only after everything it reaches), so assigning
    // descending ranks as they complete numbers SCCs in topo order.
    std::vector<uint32_t> scc_rank(nprocs, 0);
    uint32_t              next_rank = nprocs; // descending as SCCs complete
    {
        constexpr uint32_t    none = UINT32_MAX;
        std::vector<uint32_t> index(nprocs, none);
        std::vector<uint32_t> low(nprocs, 0);
        std::vector<uint8_t>  on_stack(nprocs, 0);
        std::vector<uint32_t> stack;
        uint32_t              next_index = 0;
        struct Frame {
            uint32_t v;
            uint32_t child;
        };
        std::vector<Frame> dfs;
        for (uint32_t root = 0; root < nprocs; ++root) {
            if (index[root] != none) {
                continue;
            }
            dfs.push_back({ root, 0 });
            index[root] = low[root] = next_index++;
            stack.push_back(root);
            on_stack[root] = 1;
            while (!dfs.empty()) {
                Frame& f = dfs.back();
                if (f.child < adj[f.v].size()) {
                    const uint32_t w = adj[f.v][f.child++];
                    if (index[w] == none) {
                        index[w] = low[w] = next_index++;
                        stack.push_back(w);
                        on_stack[w] = 1;
                        dfs.push_back({ w, 0 });
                    }
                    else if (on_stack[w]) {
                        low[f.v] = std::min(low[f.v], index[w]);
                    }
                    continue;
                }
                const uint32_t v = f.v;
                dfs.pop_back();
                if (!dfs.empty()) {
                    low[dfs.back().v] = std::min(low[dfs.back().v], low[v]);
                }
                if (low[v] == index[v]) {
                    --next_rank;
                    uint32_t w;
                    do {
                        w = stack.back();
                        stack.pop_back();
                        on_stack[w] = 0;
                        scc_rank[w] = next_rank;
                    } while (w != v);
                }
            }
        }
    }

    // Nontrivial SCC membership (multi-process combinational loop): those
    // processes have no producer-before-consumer order, so comb fusion
    // must leave them on the re-wake iteration path.
    {
        std::vector<uint32_t> scc_size(nprocs, 0);
        for (uint32_t k = 0; k < nprocs; ++k) {
            scc_size[scc_rank[k]]++;
        }
        for (uint32_t k = 0; k < nprocs; ++k) {
            scc_nontrivial_[k] = scc_size[scc_rank[k]] > 1 ? 1 : 0;
        }
    }

    // Order by longest-path level in the condensation, not by raw SCC
    // number: distinct SCC numbers would also order UNRELATED processes by
    // arbitrary DFS completion, gratuitously shuffling them against
    // declaration order (measured as a few percent of extra comb
    // re-evaluation on picorv32). Levels give every process the earliest
    // slot its producers allow; everything else keeps declaration order
    // via the stable sort.
    const uint32_t        nscc = nprocs - next_rank;
    const auto            dense = [&](uint32_t p) { return scc_rank[p] - next_rank; };
    std::vector<uint32_t> level(nscc, 0);
    std::vector<uint32_t> by_rank = sub_order_;
    std::stable_sort(by_rank.begin(), by_rank.end(),
                     [&](uint32_t a, uint32_t b) { return scc_rank[a] < scc_rank[b]; });
    // Cross-SCC edges always point to a higher rank (the successor SCC
    // completed first), so one ascending pass relaxes in topo order.
    for (const uint32_t u : by_rank) {
        for (const uint32_t v : adj[u]) {
            if (dense(v) != dense(u)) {
                level[dense(v)] = std::max(level[dense(v)], level[dense(u)] + 1);
            }
        }
    }
    std::stable_sort(sub_order_.begin(), sub_order_.end(),
                     [&](uint32_t a, uint32_t b) { return level[dense(a)] < level[dense(b)]; });
}

// Which bodies can reach an RNG draw, and which own their state.
//
// The `ptr rng` ABI parameter itself is unconditional (declare_function), so
// this decides only where a state is MATERIALIZED: a process allocates and
// seeds one in its coroutine frame iff it can reach a draw, and everything
// else hands callees the module-wide fallback. Must run before
// compute_fusion_groups, which reads rng_procs_ to keep a reaching process
// off the thunk path.
void Backend::build_rng_fns() {
    const size_t nfn   = mod_.function_count();
    const auto   procs = mod_.processes();
    rng_fns_.assign(nfn, false);
    rng_own_.assign(nfn, false);
    rng_procs_.assign(procs.size(), false);

    // Virtual dispatch picks the body out of a vtable SLOT at run time, so a
    // virtual call reaches every function that can occupy that slot -- the same
    // union the ref ABI takes (Analysis.cpp). Following the statically named
    // target alone, as collect_callees does, would miss an override's draw and
    // silently leave its caller without a state to hand it.
    // Two numbering spaces: ordinary vtable slots, and the design-wide
    // interface-method indices an interface-handle dispatch uses (LRM 8.26).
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

    // Every body whose draws are charged to `ir`'s own state: its callees, the
    // fork children it spawns and the deferred bodies it ramps (both seed
    // themselves from this state at the ramp, so this body needs one).
    // Deliberately NOT MonitorSet: that only registers the body, which the
    // Postponed drain ramps from main against the module-wide state.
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
                    const auto vci = ir.extra_data<VirtualCallInfo>(p.extra);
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

    // A body that can outlive the pointer it was handed owns its state instead
    // of sharing it: a fork child (its parent's frame goes away under join_none
    // / join_any) and a deferred $strobe / $monitor / action body (ramped now,
    // resumed in a later region, possibly from main).
    const auto note_detached = [&](const Ir& ir) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto i = static_cast<Index>(k);
            switch (ir.tag(i)) {
                case Inst::Tag::StrobePend:
                case Inst::Tag::ReactivePend:
                case Inst::Tag::MonitorSet:
                    rng_own_[static_cast<uint32_t>(
                      ir.extra_data<StrobePendInfo>(ir.payload(i).extra).func)] = true;
                    break;
                default:
                    break;
            }
        }
    };

    // Reverse edges, then a worklist from every direct drawer: `rng_fns_[f]`
    // ends up true iff f can reach a draw.
    std::vector<std::vector<uint32_t>> callers(nfn);
    std::vector<FunctionId>            tmp;
    std::vector<uint32_t>              work;
    for (uint32_t f = 0; f < nfn; ++f) {
        const Function& fu = mod_.function(static_cast<FunctionId>(f));
        rng_own_[f]        = rng_own_[f] || fu.is_fork_child;
        if (queries_.ir_draws_rng(fu.ir)) {
            rng_fns_[f] = true;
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
            if (!rng_fns_[c]) {
                rng_fns_[c] = true;
                work.push_back(c);
            }
        }
    }
    for (size_t k = 0; k < procs.size(); ++k) {
        note_detached(procs[k].ir);
        if (queries_.ir_draws_rng(procs[k].ir)) {
            rng_procs_[k] = true;
            continue;
        }
        tmp.clear();
        callees(procs[k].ir, tmp);
        rng_procs_[k] = std::any_of(tmp.begin(), tmp.end(), [&](FunctionId c) {
            return rng_fns_[static_cast<uint32_t>(c)];
        });
    }
    // `p.srandom(seed)` / `p.set_randstate(s)` name their target through a HANDLE,
    // so which thread gets reseeded is not statically known (LRM 9.7, 18.14). A
    // design that uses any of the three therefore gives every thread its own
    // generator state instead of letting one share the module-wide fallback --
    // reseeding that would perturb every other sharer's stream.
    if (facts_.uses.process_randstate) {
        std::fill(rng_procs_.begin(), rng_procs_.end(), true);
        for (uint32_t f = 0; f < nfn; ++f) {
            if (mod_.function(static_cast<FunctionId>(f)).is_fork_child) {
                rng_own_[f] = true;
                rng_fns_[f] = true;
            }
        }
    }
}

// The module-wide fallback xoshiro256++ state. Created once in run() so main
// can seed it before anything runs; 32 bytes and one splitmix64 call, paid
// unconditionally so that every context without a process of its own -- a DPI
// export thunk, the $monitor ramp -- has a defined stream.
void Backend::build_rng_global() {
    auto* arrty = llvm::ArrayType::get(llvm::Type::getInt64Ty(ctx_), 4);
    rng_global_ = new llvm::GlobalVariable(env_->llmod, arrty, false,
                                           llvm::GlobalValue::InternalLinkage,
                                           llvm::ConstantAggregateZero::get(arrty), "clotho.rng");
}

} // namespace clotho::ir::backend
