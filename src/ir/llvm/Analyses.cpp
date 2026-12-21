
#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

// Container handles are boundaries (traced via rt_elem_ops). `chandle` is excluded.
void Backend::collect_class_handles(Ref type, uint64_t base, llvm::Type* storage, std::vector<uint32_t>& out) {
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
    }
}

// Spread marks across every instance of each definition.
void Backend::collect_vif_nba() {
    const auto n = mod_.signals().size();
    vif_nba_.assign(n, false);
    bool any = false;
    const auto scan = [&](const Ir& ir, bool whole_body_is_vif) {
        for (size_t k = 0; k < ir.inst_count(); ++k) {
            const auto idx = static_cast<Index>(k);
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
            // Inside handle-dispatched subroutines, bare member references are handle writes.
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
    std::array<bool, 3> any{ false, false, false };
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t e = 0; e < 3; ++e) {
            any[e] = any[e] || vif_wait_[i][e];
        }
    }
    if (!any[0] && !any[1] && !any[2]) {
        return;
    }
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

// Independent backend backstop mirroring ReactiveSafetyChecker.
void Backend::reject_unsupported_reactive(const std::string& where, const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        switch (ir.tag(static_cast<Index>(k))) {
            case Inst::Tag::StoreNbDelay:
            case Inst::Tag::StoreNbEvent:
            case Inst::Tag::StoreInertialDelay:
                // TODO: delayed/event NBA in Reactive (LRM 4.4.2.8 does not settle which slot's region commits it).
                throw BackendError{ "a delayed or event-controlled nonblocking assignment in "
                                    "reactive code (the action block of a concurrent assertion, "
                                    "here in '" +
                                    where + "') is not supported" };
            case Inst::Tag::ExpectWait:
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

// LRM 4.4.2.8. Resume-once processes may not suspend or stage NBAs.
void Backend::reject_resume_once(const Ir& ir, std::string_view region, std::string_view what) {
    if (queries_.reaches_fork(ir)) {
        // LRM 13.4.4.
        throw BackendError{ "a fork in a " + std::string(region) + "-region process (" +
                            std::string(what) + ") is not supported" };
    }
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        switch (ir.tag(static_cast<Index>(k))) {
            case Inst::Tag::Delay:
            case Inst::Tag::Wait:
                // TODO: suspendable Observed/Re-NBA bodies.
                throw BackendError{ "a timing control in a " + std::string(region) + "-region process (" +
                                    std::string(what) + ") is not supported" };
            case Inst::Tag::StoreNb:
            case Inst::Tag::StoreNbGated:
            case Inst::Tag::StoreNbDelay:
            case Inst::Tag::StoreNbEvent:
            case Inst::Tag::StoreInertialDelay:
            case Inst::Tag::EventTriggerNb:
            case Inst::Tag::EventTriggerNbDelayed:
                // LRM 4.4.2.8, 14.16.
                throw BackendError{ "a nonblocking assignment in a " + std::string(region) +
                                    "-region process (" + std::string(what) + ") is not supported" };
            default:
                break;
        }
    }
}

// LRM 24.3.2. NBA writes are excluded from wake edges so clocked feedback does not form SCCs.
void Backend::compute_subscription_order() {
    const auto     all    = mod_.processes();
    const auto     nprocs = static_cast<uint32_t>(all.size());
    const uint32_t nsigs  = static_cast<uint32_t>(mod_.signals().size());
    sched_state_.sub_order.resize(nprocs);
    for (uint32_t k = 0; k < nprocs; ++k) {
        sched_state_.sub_order[k] = k;
    }
    sched_state_.wake_adj.assign(nprocs, {});
    sched_state_.scc_nontrivial.assign(nprocs, 0);
    if (nprocs < 2) {
        return;
    }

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

    std::vector<std::vector<uint32_t>> readers(nsigs);
    for (uint32_t k = 0; k < nprocs; ++k) {
        if (all[k].activation != Activation::Always) {
            continue;
        }
        for (const WaitEvent& w : all[k].wait_events) {
            readers[static_cast<uint32_t>(w.signal)].push_back(k);
        }
    }

    std::vector<std::vector<uint32_t>>& adj = sched_state_.wake_adj;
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

    // Iterative Tarjan.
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

    {
        std::vector<uint32_t> scc_size(nprocs, 0);
        for (uint32_t k = 0; k < nprocs; ++k) {
            scc_size[scc_rank[k]]++;
        }
        for (uint32_t k = 0; k < nprocs; ++k) {
            sched_state_.scc_nontrivial[k] = scc_size[scc_rank[k]] > 1 ? 1 : 0;
        }
    }

    // Order by condensation longest-path level to avoid shuffling unrelated processes.
    const uint32_t        nscc = nprocs - next_rank;
    const auto            dense = [&](uint32_t p) { return scc_rank[p] - next_rank; };
    std::vector<uint32_t> level(nscc, 0);
    std::vector<uint32_t> by_rank = sched_state_.sub_order;
    std::stable_sort(by_rank.begin(), by_rank.end(),
                     [&](uint32_t a, uint32_t b) { return scc_rank[a] < scc_rank[b]; });
    for (const uint32_t u : by_rank) {
        for (const uint32_t v : adj[u]) {
            if (dense(v) != dense(u)) {
                level[dense(v)] = std::max(level[dense(v)], level[dense(u)] + 1);
            }
        }
    }
    std::stable_sort(sched_state_.sub_order.begin(), sched_state_.sub_order.end(),
                     [&](uint32_t a, uint32_t b) { return level[dense(a)] < level[dense(b)]; });
}

// Must run before compute_fusion_groups.
void Backend::build_rng_fns() {
    const size_t nfn   = mod_.function_count();
    const auto   procs = mod_.processes();
    rng_fns_.assign(nfn, false);
    rng_own_.assign(nfn, false);
    rng_procs_.assign(procs.size(), false);

    // LRM 8.26. Virtual calls reach every override in the slot.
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
    // LRM 9.7, 18.14. Dynamic process::srandom/set_randstate forces per-thread RNG states.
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

void Backend::build_rng_global() {
    auto* arrty = llvm::ArrayType::get(llvm::Type::getInt64Ty(ctx_), 4);
    rng_global_ = new llvm::GlobalVariable(env_->llmod, arrty, false,
                                           llvm::GlobalValue::InternalLinkage,
                                           llvm::ConstantAggregateZero::get(arrty), "clotho.rng");
}

} // namespace clotho::ir::backend
