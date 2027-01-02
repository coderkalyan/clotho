#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

void BodyEmitter::emit_entry(llvm::Value* q, llvm::Value* slot_idx, llvm::Value* handle, llvm::Value* flag_ptr) {
    llvm::StructType* elem = wait_elem_ty();
    llvm::Value*      slot = b_.CreateInBoundsGEP(elem, q, slot_idx);
    b_.CreateStore(handle, b_.CreateStructGEP(elem, slot, 0));
    b_.CreateStore(flag_ptr, b_.CreateStructGEP(elem, slot, 1));
}

// Persistent subscription, planned: writes a wake slot and trigger bits into the constant table.
// For events, links onto the event object's waiter list; the current handle is used so an
// initializer (event e2 = e1) is reflected.
Emitter::StaticSub DesignEmitter::plan_static_subscribe(Signal sig, uint32_t edge, uint32_t wake_slot, uint32_t trigger) {
    const auto i = static_cast<uint32_t>(sig);
    StaticSub  sub;
    if (mod_.signal(sig).is_event) {
        sub.is_event = true;
        sub.slot     = llvm::ConstantExpr::getInBoundsGetElementPtr(
          sched_state_.event_nodes_arr_ty, sched_state_.event_nodes_gv,
          llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(sched_state_.event_node_next++) });
        sub.handle = storage_address(slots_[i]);
        return sub;
    }
    const uint32_t list = sched_state_.sta_list[i][edge];
    assert(list != 0 && sched_state_.sta_next[i][edge] < sched_state_.sta_table[list] && "a subscription has an entry of its list");
    assert((trigger & 1u) == 0 && "bit 0 of a wake word is the queued flag, which every entry sets");
    assert((sched_state_.triggers || trigger == 0) && "trigger bits only where some comb member is gated");
    sched_state_.sta_table[list + kListHeader + sched_state_.sta_next[i][edge]++] = wake_slot | (static_cast<uint64_t>(trigger) << 32);
    return sub;
}

// The capacity guard makes a miscount a located FATAL instead of a silent store past the end.
// Gated on design_forks() so a design with no fork emits nothing.
//
//
// TODO: the other non-chain waiter is an action block pended by a concurrent
// assertion -- lower_reactive_pend builds a FRESH frame per failing attempt,
// and nothing serializes them, so N attempts that each park on the same
// (signal, edge) hold N slots at once, which no static count bounds. That one
// still needs a growable bucket, and in a design without a fork it is
// unguarded. Sizing it to a constant would only move the cliff.
void BodyEmitter::emit_dynamic_register(Signal sig, uint32_t edge) {
    const auto        i       = static_cast<uint32_t>(sig);
    const SignalSlot& s       = design_.slots_[i];
    llvm::Value*      len_ptr = wait_base(WaitPart::DynamicLen, Target{ sig }, edge);
    llvm::Value*      q       = wait_base(WaitPart::Dynamic, Target{ sig }, edge);
    auto*             i32     = b_.getInt32Ty();
    llvm::Value*      len     = b_.CreateLoad(i32, len_ptr);
    llvm::Value*      cap =
      port_reachable(Target{ sig }) && binding_of(Target{ sig })
        ? static_cast<llvm::Value*>(b_.CreateLoad(i32, port_elem_ptr(Target{ sig }, design_.port_of(s)->dyn[edge].cap)))
        : b_.getInt32(static_cast<uint32_t>(design_.sched_state_.wait_dyn_ty[i][edge]->getNumElements()));
    emit_len_full_check(b_, len, cap, RT_RING_EVENT_WAIT);
    emit_entry(q, len, parked_handle(b_, coro().handle), sched_ptr_);
    b_.CreateStore(b_.CreateAdd(len, b_.getInt32(1)), len_ptr);
}

DesignEmitter::WaitCounts DesignEmitter::wait_counts() const {
    const auto n = mod_.signals().size();
    WaitCounts c{ std::vector<std::array<uint32_t, 3>>(n, { 0, 0, 0 }),
                  std::vector<std::array<uint32_t, 3>>(n, { 0, 0, 0 }) };
    // Static capacities count what the seed loop will actually subscribe:
    // one entry per schedule group (signal, edge) — a fused group subscribes
    // its canonical set once, not once per member, and the groups of several
    // instances that share a wake set subscribe once between them. The scan
    // reads every slot up to the capacity, so over-allocation would read a
    // null flag ptr.
    for (const SchedGroup& sg : sched_state_.sched) {
        for (const WaitEvent& w : sg.events) {
            c.sta[static_cast<uint32_t>(w.signal)][static_cast<uint32_t>(w.edge)]++;
        }
    }
    const auto procs = mod_.processes();
    for (uint32_t k = 0; k < procs.size(); ++k) {
        const Process& p = procs[k];
        std::vector<std::pair<Signal, uint32_t>> seen;
        if (waits_at_head(k)) {
            for (const WaitEvent& w : p.wait_events) {
                const std::pair<Signal, uint32_t> key{ w.signal, static_cast<uint32_t>(w.edge) };
                if (!std::ranges::contains(seen, key)) {
                    seen.push_back(key);
                    c.dyn[static_cast<uint32_t>(w.signal)][static_cast<uint32_t>(w.edge)]++;
                }
            }
        }
        for (size_t i = 0; i < p.ir.inst_count(); ++i) {
            const auto idx = static_cast<Index>(i);
            if (p.ir.tag(idx) != Inst::Tag::Wait) {
                continue;
            }
            for (const WaitEdge& we : p.ir.wait_edges(p.ir.payload(idx).extra)) {
                if (edge_is_handle(we)) {
                    continue; // parks on an object, not a signal bucket
                }
                const std::pair<Signal, uint32_t> key{ we.signal, we.edge };
                if (!std::ranges::contains(seen, key)) {
                    seen.push_back(key);
                    c.dyn[static_cast<uint32_t>(we.signal)][we.edge]++;
                }
            }
        }
    }

    // Tasks create a coroutine per call. Without fork, one task frame per process chain is parked
    // on a given (signal, edge) at once -- bound by chains.
    const auto chains = static_cast<uint32_t>(mod_.processes().size());
    if (chains > 0) {
        std::vector<std::array<bool, 3>> task_waits(n, { false, false, false });
        for (size_t fi = 0; fi < mod_.function_count(); ++fi) {
            const Function& f = mod_.function(static_cast<FunctionId>(fi));
            if (!f.is_task) {
                continue;
            }
            for (size_t i = 0; i < f.ir.inst_count(); ++i) {
                const auto idx = static_cast<Index>(i);
                if (f.ir.tag(idx) != Inst::Tag::Wait) {
                    continue;
                }
                for (const WaitEdge& we : f.ir.wait_edges(f.ir.payload(idx).extra)) {
                    if (edge_is_handle(we)) {
                        continue; // parks on an object, not a signal bucket
                    }
                    task_waits[static_cast<uint32_t>(we.signal)][we.edge] = true;
                }
            }
        }
        for (uint32_t s = 0; s < n; ++s) {
            for (uint32_t e = 0; e < 3; ++e) {
                if (task_waits[s][e]) {
                    c.dyn[s][e] += chains;
                }
            }
        }
    }

    // Fork children are not process chains, so the chain term misses them. Count by activations
    // over the call/spawn graph (additive, so a design without fork keeps its previous capacities).
    if (queries_->fork_child_count() != 0) {
        const DesignQueries::BodyActivations act = queries_->body_activations();
        std::vector<std::array<size_t, 3>> fork_dyn(n, { 0, 0, 0 });
        for (size_t fi = 0; fi < mod_.function_count(); ++fi) {
            const Function& f = mod_.function(static_cast<FunctionId>(fi));
            if (!f.is_task || act.from_fork[fi] == 0) {
                continue;
            }
            std::vector<std::pair<Signal, uint32_t>> seen;
            for (size_t i = 0; i < f.ir.inst_count(); ++i) {
                const auto idx = static_cast<Index>(i);
                if (f.ir.tag(idx) != Inst::Tag::Wait) {
                    continue;
                }
                for (const WaitEdge& we : f.ir.wait_edges(f.ir.payload(idx).extra)) {
                    if (edge_is_handle(we)) {
                        continue; // parks on an object, not a signal bucket
                    }
                    const std::pair<Signal, uint32_t> key{ we.signal, we.edge };
                    if (std::ranges::contains(seen, key)) {
                        continue;
                    }
                    seen.push_back(key);
                    auto& slot = fork_dyn[static_cast<uint32_t>(we.signal)][we.edge];
                    slot       = std::min(slot + act.mult[fi], DesignQueries::kMaxForkRingSlots);
                }
            }
        }
        for (uint32_t s = 0; s < n; ++s) {
            for (uint32_t e = 0; e < 3; ++e) {
                c.dyn[s][e] += static_cast<uint32_t>(fork_dyn[s][e]);
            }
        }
    }
    return c;
}

// One dynamic wait-queue entry: { ptr handle, ptr flag_ptr }. The edge is encoded by which
// per-edge sub-queue the entry lives in, not by a per-entry field.
llvm::StructType* Emitter::wait_elem_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(ctx_, { ptr, ptr });
}

const char* Emitter::edge_suffix(uint32_t edge) {
    switch (static_cast<Edge>(edge)) {
        case Edge::Positive: return "pos";
        case Edge::Negative: return "neg";
        case Edge::Any: return "any";
    }
    return "any";
}

// Builds per-signal wait queues split by edge, each only when it has a subscriber.
void DesignEmitter::build_wait_queues() {
    const auto sigs = mod_.signals();
    WaitCounts c    = wait_counts();

    sched_state_.sta_list.assign(sigs.size(), { 0, 0, 0 });
    sched_state_.sta_has.assign(sigs.size(), { false, false, false });
    sched_state_.sta_next.assign(sigs.size(), { 0, 0, 0 });
    sched_state_.sta_table.assign(kListHeader, 0);
    for (uint32_t i = 0; i < sigs.size(); ++i) {
        if (sigs[i].is_event) {
            continue;
        }
        for (uint32_t e = 0; e < 3; ++e) {
            if (c.sta[i][e] == 0) {
                continue;
            }
            sched_state_.sta_list[i][e] = static_cast<uint32_t>(sched_state_.sta_table.size());
            sched_state_.sta_has[i][e]  = true;
            sched_state_.sta_table.push_back(c.sta[i][e]);
            sched_state_.sta_table.resize(sched_state_.sta_table.size() + c.sta[i][e], 0);
        }
    }
    auto* const table_ty = llvm::ArrayType::get(sta_word_ty(), sched_state_.sta_table.size());
    sched_state_.sta_table_gv = new llvm::GlobalVariable(env_->llmod, table_ty, false, llvm::GlobalValue::InternalLinkage,
                                             llvm::ConstantAggregateZero::get(table_ty), "clotho.wait.static");
    sched_state_.sta_table_gv->setAlignment(llvm::Align(8));
    anchor_signals_.assign(tree_.size(), {});
    std::vector<std::vector<Signal>>& by_anchor = anchor_signals_;
    {
        for (uint32_t i = 0; i < sigs.size(); ++i) {
            const SignalSlot& sl = slots_[i];
            if (sl.anchor == SignalSlot::no_anchor) {
                continue;
            }
            const auto k = sl.field;
            auto&      v = by_anchor[sl.anchor];
            if (k >= v.size()) {
                v.resize(k + 1, Signal{ ~0u });
            }
            v[k] = static_cast<Signal>(i);
        }
        std::vector<std::vector<uint32_t>> groups(layout_->regions().size());
        for (uint32_t a = 0; a < tree_.size(); ++a) {
            groups[layout_->region_of(a)].push_back(a);
        }
        for (const std::vector<uint32_t>& members : groups) {
            if (members.size() < 2) {
                continue;
            }
            // Module-dedup: every twin instance gets the per-definition maximum capacity.
            size_t nfields = 0;
            for (const uint32_t a : members) {
                nfields = std::max(nfields, by_anchor[a].size());
            }
            std::vector<uint32_t> at; // the signals of one field
            for (size_t j = 0; j < nfields; ++j) {
                // None for a field that is no signal's: the collector's bytes, or a waiter-list
                // head. Not every instance has a signal for a field (StateLayout).
                at.clear();
                for (const uint32_t a : members) {
                    if (j < by_anchor[a].size() && by_anchor[a][j] != Signal{ ~0u }) {
                        at.push_back(static_cast<uint32_t>(by_anchor[a][j]));
                    }
                }
                for (uint32_t e = 0; e < 3; ++e) {
                    uint32_t max_dyn = 0;
                    bool     any_sta = false;
                    for (const uint32_t si : at) {
                        max_dyn = std::max(max_dyn, c.dyn[si][e]);
                        any_sta = any_sta || sched_state_.sta_has[si][e];
                    }
                    for (const uint32_t si : at) {
                        c.dyn[si][e]                = max_dyn;
                        sched_state_.sta_has[si][e] = any_sta;
                    }
                }
            }
        }
    }
    sched_state_.wait_dyn_gv.assign(sigs.size(), { nullptr, nullptr, nullptr });
    sched_state_.wait_dyn_ty.assign(sigs.size(), { nullptr, nullptr, nullptr });
    sched_state_.wait_dyn_len_gv.assign(sigs.size(), { nullptr, nullptr, nullptr });

    uint32_t nnodes = 0;
    for (uint32_t i = 0; i < sigs.size(); ++i) {
        if (sigs[i].is_event) {
            nnodes += c.sta[i][static_cast<uint32_t>(Edge::Any)];
        }
    }
    auto*                        obj_ty = event_obj_ty();
    std::vector<llvm::Constant*> null_event;
    for (llvm::Type* const field : obj_ty->elements()) {
        null_event.push_back(llvm::Constant::getNullValue(field));
    }
    null_event[rt_types::field_index<&rt_event::last_trig>] = b_.getInt64(~uint64_t{ 0 });
    null_event[rt_types::field_index<&rt_event::vcd>]       = b_.getInt32(~uint32_t{ 0 });
    // The object a null handle resolves to (event_obj_of): never triggered, never
    // dumped, and not a collected object, since no handle holds its address.
    sched_state_.event_null_gv      = new llvm::GlobalVariable(env_->llmod,
                                                               obj_ty,
                                                               false,
                                                               llvm::GlobalValue::InternalLinkage,
                                                               llvm::ConstantStruct::get(obj_ty, null_event),
                                                               "clotho.event_null");
    sched_state_.event_pend_head_gv = new llvm::GlobalVariable(
      env_->llmod, llvm::PointerType::getUnqual(ctx_), false, llvm::GlobalValue::InternalLinkage,
      llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_)),
      "clotho.event_pend_head");
    uint32_t nshared = 0;
    for (const SignalInfo& s : sigs) {
        if (s.shared_notify != kNoNotify) {
            nshared = std::max(nshared, s.shared_notify + 1);
        }
    }
    if (nshared != 0) {
        sched_state_.chg_shared_ty = llvm::ArrayType::get(b_.getInt64Ty(), nshared);
        sched_state_.chg_shared_gv = new llvm::GlobalVariable(env_->llmod,
                                                  sched_state_.chg_shared_ty,
                                                  false,
                                                  llvm::GlobalValue::InternalLinkage,
                                                  llvm::ConstantAggregateZero::get(sched_state_.chg_shared_ty),
                                                  "clotho.chg_shared");
    }
    sched_state_.event_nodes_arr_ty = llvm::ArrayType::get(event_node_ty(), nnodes);
    sched_state_.event_nodes_gv =
      nnodes == 0 ? nullptr
                  : new llvm::GlobalVariable(env_->llmod, sched_state_.event_nodes_arr_ty, false,
                                             llvm::GlobalValue::InternalLinkage,
                                             llvm::ConstantAggregateZero::get(sched_state_.event_nodes_arr_ty),
                                             "clotho.event_nodes");
    sched_state_.event_node_next = 0;

    auto* i32  = llvm::Type::getInt32Ty(ctx_);
    auto* elem = wait_elem_ty();
    for (uint32_t i = 0; i < sigs.size(); ++i) {
        if (sigs[i].is_event) {
            continue;
        }
        for (uint32_t e = 0; e < 3; ++e) {
            const std::string base = "clotho.wait." + sigs[i].name + "." ;
            if (c.dyn[i][e] > 0) {
                auto* arr          = llvm::ArrayType::get(elem, c.dyn[i][e]);
                sched_state_.wait_dyn_ty[i][e] = arr;
                sched_state_.wait_dyn_gv[i][e] = new llvm::GlobalVariable(
                  env_->llmod, arr, false, llvm::GlobalValue::InternalLinkage,
                  llvm::ConstantAggregateZero::get(arr), base + "dyn." + edge_suffix(e));
                sched_state_.wait_dyn_len_gv[i][e] = new llvm::GlobalVariable(env_->llmod,
                                                                              i32,
                                                                              false,
                                                                              llvm::GlobalValue::InternalLinkage,
                                                                              llvm::ConstantInt::get(i32, 0),
                                                                              base + "dyn." + edge_suffix(e) + ".len");
            }
        }
    }
}

int32_t DesignEmitter::trigger_id(Signal sig, uint32_t edge) const {
    return trigger_id_.empty() ? -1 : trigger_id_[static_cast<uint32_t>(sig)][edge];
}

bool DesignEmitter::signal_has_waiters(Signal sig) const {
    const auto i = static_cast<uint32_t>(sig);
    if (full_port(sig)) {
        // The wake bits of a connected variable's port are joined over all that the code using
        // it can reach. Without one nothing waits, and a write need not tell whether it changed
        // a string or an aggregate.
        const PortLayout* const pl = handle_bound(sig) ? port_of(slot_of(sig)) : nullptr;
        return pl == nullptr || (pl->need & ~(1u << PortLayout::mask_vcd)) != 0;
    }
    for (uint32_t e = 0; e < 3; ++e) {
        // A `<= @e` trigger has no coroutine waiter but its edge must still be
        // watched so a store/commit fires its deferred records.
        if (sched_state_.sta_has[i][e] || sched_state_.wait_dyn_gv[i][e] != nullptr || facts_.vif_wait[i][e] ||
            trigger_id(sig, e) >= 0) {
            return true;
        }
    }
    return false;
}

bool DesignEmitter::signal_has_level_waiters(Signal sig) const {
    const auto i = static_cast<uint32_t>(sig);
    const auto e = static_cast<uint32_t>(Edge::Any);
    return full_port(sig) || sched_state_.sta_has[i][e] || sched_state_.wait_dyn_gv[i][e] != nullptr;
}

bool DesignEmitter::signal_has_bucket(Signal sig, Edge e) const {
    const auto i = static_cast<uint32_t>(sig);
    const auto k = static_cast<uint32_t>(e);
    return full_port(sig) || sched_state_.sta_has[i][k] || sched_state_.wait_dyn_gv[i][k] != nullptr ||
           facts_.vif_wait[i][k] || trigger_id(sig, k) >= 0;
}

uint32_t Emitter::slot_mm_bits(const LValueInfo& lv) const {
    return lv.four_state ? 2 * lv.store_width : lv.store_width;
}

llvm::Value* BodyEmitter::load_lv_mm(const LValue& lv) {
    return b_.CreateLoad(int_ty(slot_mm_bits(lv)), lv_mm_ptr(lv));
}

llvm::Value* BodyEmitter::load_lv_z(const LValue& lv) {
    return b_.CreateLoad(int_ty(lv.store_width), lv_z_ptr(lv));
}

// Snapshot the selected storage before a blocking write, for queue servicing after. Empty for
// a target that never wakes anyone. For an invalid element select, reads through the stand-in
// so the old value is defined.
// changes nothing and wakes nobody.
BodyEmitter::ServiceSnapshot BodyEmitter::service_snapshot(const Guarded& g) {
    if (silent_stores_) {
        return {};
    }
    if (g.ref_wake_fn != nullptr && !g.is_string) {
        const LValue    lv = safe_lvalue(g);
        ServiceSnapshot old;
        old.mm      = load_lv_mm(lv);
        old.z       = lv.has_z ? load_lv_z(lv) : nullptr;
        old.ref_fn  = g.ref_wake_fn;
        old.ref_ctx = g.ref_wake_ctx;
        return old;
    }
    if (g.is_string) {
        // A string's value is its content, not the handle word; copy it out before the write.
        return ServiceSnapshot{ .str = str_chg_snapshot(g) };
    }
    if (g.chg != nullptr && g.chg->container) {
        return ServiceSnapshot{ .mm = nullptr, .z = nullptr, .container = true };
    }
    if (g.chg != nullptr) {
        // A waited-on class property (LRM 9.4.2). Snapshot unconditionally.
        const LValue    lv = safe_lvalue(g);
        ServiceSnapshot old;
        old.mm = load_lv_mm(lv);
        old.z  = lv.has_z ? load_lv_z(lv) : nullptr;
        return old;
    }
    llvm::Value* track = nullptr;
    if (g.is_signal) {
        if (const auto it = design_.sched_state_.chg_track.find(static_cast<uint32_t>(g.sig.rep()));
            it != design_.sched_state_.chg_track.end()) {
            track = it->second;
        }
    }
    if (!g.is_signal || (track == nullptr && !design_.signal_has_waiters(g.sig.rep()))) {
        return {};
    }
    const LValue lv = safe_lvalue(g);
    if (lv.wide_dyn && track == nullptr) {
        if (std::optional<WideWindow> win = wide_window_snapshot(lv)) {
            ServiceSnapshot old;
            old.wide = std::move(win);
            return old;
        }
    }
    ServiceSnapshot old;
    old.mm    = load_lv_mm(lv);
    old.track = track;
    // A tracked signal's reader is a level waiter, for which x <-> z is a change.
    if (lv.has_z && (track != nullptr || design_.signal_has_level_waiters(lv.sig.rep()))) {
        old.z = load_lv_z(lv);
    }
    return old;
}

void BodyEmitter::service_after_write(const Guarded& g, ServiceSnapshot old) {
    g.when_valid(b_, [&](const LValue& lv) {
        if (old.ref_fn != nullptr) {
            llvm::Value* new_mm = load_lv_mm(lv);
            llvm::Value* new_z  = old.z != nullptr ? load_lv_z(lv) : nullptr;
            const EdgeFacts f   = emit_edge_facts(old.mm, new_mm, lv.store_width, lv.four_state, old.z,
                                                  new_z, true, true, true);
            if (trace_on()) {
                TraceSeen t = trace_seen_words(old.mm, new_mm, old.z, new_z, lv.store_width, lv.four_state, lv.has_z);
                t.pos       = f.pos;
                t.neg       = f.neg;
                t.any       = f.changed;
                emit_trace_change(RT_TRACE_CHG_REF, std::nullopt, nullptr, t);
            }
            emit_ref_wake_call(old.ref_fn, old.ref_ctx, f.changed, f.pos, f.neg);
        } else if (old.str != nullptr) {
            str_chg_after(lv, old.str);
        } else if (old.container) {
            notify_container_mutation(lv);
        } else if (old.wide) {
            service_wide_window(lv, *old.wide);
        } else if (old.mm != nullptr && lv.chg != nullptr) {
            service_change_notify(lv, old.mm, load_lv_mm(lv), old.z,
                                  old.z != nullptr ? load_lv_z(lv) : nullptr);
        } else if (old.mm != nullptr) {
            llvm::Value* const new_mm = load_lv_mm(lv);
            llvm::Value* const new_z  = old.z != nullptr ? load_lv_z(lv) : nullptr;
            if (old.track != nullptr) {
                // Every changing store is an event for the gated reader (LRM 4.3).
                const EdgeFacts f =
                  emit_edge_facts(old.mm, new_mm, lv.store_width, lv.four_state, old.z, new_z, false, false, true);
                b_.CreateStore(b_.CreateOr(b_.CreateLoad(b_.getInt1Ty(), old.track), f.changed), old.track);
                if (!design_.signal_has_waiters(lv.sig.rep())) {
                    vcd_touch_lvalue(lv, 1);
                    return;
                }
            }
            const int32_t fold =
              design_.design_uses_vcd_ && !silent_stores_ && lv.is_signal && !design_.slot_of(lv.sig.rep()).is_array
                ? design_.vcd_index_[static_cast<uint32_t>(lv.sig.rep())]
                : -1;
            if (service_wait_queue(lv.sig, old.mm, new_mm, old.z, new_z, RT_TRACE_CHG_STORE, fold)) {
                return;
            }
        }
        vcd_touch_lvalue(lv, 1);
    });
}

// Classify a store's old -> new transition per LRM 9.4.2 / Table 9-2. The edge lattice is
// 0 < x/z < 1 (x and z encode identically in the planes); posedge is any move up, negedge any
// move down. Edge is detected only on the LSB (LRM 9.4.2).
BodyEmitter::EdgeFacts BodyEmitter::emit_edge_facts(llvm::Value* old_mm,
                                            llvm::Value* new_mm,
                                            uint32_t     width,
                                            bool         four_state,
                                            llvm::Value* old_z,
                                            llvm::Value* new_z,
                                            bool         need_pos,
                                            bool         need_neg,
                                            bool         need_any) {
    auto*     i1 = b_.getInt1Ty();
    EdgeFacts f;
    if (need_pos || need_neg) {
        llvm::Value* old_m   = b_.CreateTrunc(old_mm, i1); // must LSB
        llvm::Value* new_m   = b_.CreateTrunc(new_mm, i1);
        llvm::Value* old_may = nullptr;
        llvm::Value* new_may = nullptr;
        if (four_state) {
            auto* sh = llvm::ConstantInt::get(old_mm->getType(), width);
            old_may  = b_.CreateTrunc(b_.CreateLShr(old_mm, sh), i1);
            new_may  = b_.CreateTrunc(b_.CreateLShr(new_mm, sh), i1);
        }
        f = emit_edge_bits(old_m, new_m, old_may, new_may, need_pos, need_neg);
    }
    if (need_any) {
        f.changed = b_.CreateICmpNE(old_mm, new_mm);
        if (old_z != nullptr) {
            f.changed = b_.CreateOr(f.changed, b_.CreateICmpNE(old_z, new_z));
        }
    }
    return f;
}

// Table 9-2 posedge / negedge from the LSBs. `old_may`/`new_may` are null for a 2-state slot.
BodyEmitter::EdgeFacts BodyEmitter::emit_edge_bits(llvm::Value* old_m,
                                           llvm::Value* new_m,
                                           llvm::Value* old_may,
                                           llvm::Value* new_may,
                                           bool         need_pos,
                                           bool         need_neg) {
    EdgeFacts f;
    if (old_may != nullptr) {
        if (need_pos) {
            f.pos = b_.CreateAnd(b_.CreateAnd(b_.CreateNot(old_m), new_may),
                                 b_.CreateOr(b_.CreateNot(old_may), new_m));
        }
        if (need_neg) {
            f.neg = b_.CreateAnd(b_.CreateAnd(old_may, b_.CreateNot(new_m)),
                                 b_.CreateOr(b_.CreateNot(new_may), old_m));
        }
    } else {
        if (need_pos) {
            f.pos = b_.CreateAnd(b_.CreateNot(old_m), new_m);
        }
        if (need_neg) {
            f.neg = b_.CreateAnd(old_m, b_.CreateNot(new_m));
        }
    }
    return f;
}

// The portion of a wide-select store's target the store can change: K consecutive 64-bit words
// of each plane starting at the offset word. Edge bits 0 are snapshotted at their fixed place
// (not from the window), so pos/neg imply changed even when the window misses bit 0.
std::optional<BodyEmitter::WideWindow> BodyEmitter::wide_window_snapshot(const LValue& lv) {
    const uint32_t W     = lv.store_width;
    const uint32_t K     = ((lv.width + 62) >> 6) + 1;
    const uint32_t nw    = (W + 63) / 64; // words of one W-bit plane
    const uint32_t total = lv.four_state ? (2 * W + 63) / 64 : nw;
    if (K > nw) {
        return std::nullopt;
    }
    WideWindow w;
    w.words     = K;
    w.width     = W;
    w.four      = lv.four_state;
    w.need_any  = design_.signal_has_bucket(lv.sig.rep(), Edge::Any);
    w.need_edge = design_.signal_has_bucket(lv.sig.rep(), Edge::Positive) ||
                  design_.signal_has_bucket(lv.sig.rep(), Edge::Negative);

    auto*        i64 = b_.getInt64Ty();
    llvm::Value* mm  = lv_mm_ptr(lv);
    const auto   at  = [&](llvm::Value* base, llvm::Value* word) {
        return b_.CreateInBoundsGEP(i64, base, word);
    };
    if (w.need_any) {
        llvm::Value* off = b_.CreateSExt(lv.bit_off, i64);
        llvm::Value* o   = smax(smin(off, llvm::ConstantInt::get(i64, W - 1)), llvm::ConstantInt::get(i64, 0));
        const auto   clamp = [&](llvm::Value* word, uint32_t last) {
            llvm::Value* hi = llvm::ConstantInt::get(i64, last);
            return b_.CreateSelect(b_.CreateICmpULT(word, hi), word, hi);
        };
        llvm::Value* wm = clamp(b_.CreateLShr(o, 6), nw - K);
        w.mm_ptr        = at(mm, wm);
        if (w.four) {
            w.may_ptr = at(mm, clamp(b_.CreateLShr(b_.CreateAdd(o, llvm::ConstantInt::get(i64, W)), 6), total - K));
        }
        if (lv.has_z && design_.signal_has_level_waiters(lv.sig.rep())) {
            w.z_ptr = at(lv_z_ptr(lv), wm);
        }
    }
    if (w.need_edge) {
        w.lsb_mm_ptr = mm;
        if (w.four) {
            w.lsb_may_ptr = at(mm, llvm::ConstantInt::get(i64, W >> 6));
        }
    }
    load_wide_window(w);
    return w;
}

void BodyEmitter::load_wide_window(WideWindow& w) {
    const auto load = [&](llvm::Value* p, uint32_t words) {
        return b_.CreateAlignedLoad(int_ty(64 * words), p, llvm::Align(8));
    };
    w.mm      = w.mm_ptr != nullptr ? load(w.mm_ptr, w.words) : nullptr;
    w.may     = w.may_ptr != nullptr ? load(w.may_ptr, w.words) : nullptr;
    w.z       = w.z_ptr != nullptr ? load(w.z_ptr, w.words) : nullptr;
    w.lsb_mm  = w.lsb_mm_ptr != nullptr ? load(w.lsb_mm_ptr, 1) : nullptr;
    w.lsb_may = w.lsb_may_ptr != nullptr ? load(w.lsb_may_ptr, 1) : nullptr;
}

void BodyEmitter::service_wide_window(const LValue& lv, const WideWindow& old) {
    WideWindow now = old;
    load_wide_window(now);

    EdgeFacts f;
    if (old.need_any) {
        f.changed = b_.CreateICmpNE(old.mm, now.mm);
        if (old.may != nullptr) {
            f.changed = b_.CreateOr(f.changed, b_.CreateICmpNE(old.may, now.may));
        }
        if (old.z != nullptr) {
            f.changed = b_.CreateOr(f.changed, b_.CreateICmpNE(old.z, now.z));
        }
    }
    if (old.need_edge) {
        auto*        i1      = b_.getInt1Ty();
        llvm::Value* old_m   = b_.CreateTrunc(old.lsb_mm, i1);
        llvm::Value* new_m   = b_.CreateTrunc(now.lsb_mm, i1);
        llvm::Value* old_may = nullptr;
        llvm::Value* new_may = nullptr;
        if (old.four) {
            auto* sh = llvm::ConstantInt::get(b_.getInt64Ty(), old.width & 63);
            old_may  = b_.CreateTrunc(b_.CreateLShr(old.lsb_may, sh), i1);
            new_may  = b_.CreateTrunc(b_.CreateLShr(now.lsb_may, sh), i1);
        }
        const EdgeFacts e = emit_edge_bits(old_m,
                                           new_m,
                                           old_may,
                                           new_may,
                                           design_.signal_has_bucket(lv.sig.rep(), Edge::Positive),
                                           design_.signal_has_bucket(lv.sig.rep(), Edge::Negative));
        f.pos = e.pos;
        f.neg = e.neg;
    }
    if (trace_on()) {
        TraceSeen t;
        t.four  = old.four;
        t.has_z = lv.has_z;
        if (old.need_edge) {
            auto*        i1 = b_.getInt1Ty();
            t.old_must      = b_.CreateTrunc(old.lsb_mm, i1);
            t.new_must      = b_.CreateTrunc(now.lsb_mm, i1);
            if (old.four) {
                auto* sh   = llvm::ConstantInt::get(b_.getInt64Ty(), old.width & 63);
                t.old_may  = b_.CreateTrunc(b_.CreateLShr(old.lsb_may, sh), i1);
                t.new_may  = b_.CreateTrunc(b_.CreateLShr(now.lsb_may, sh), i1);
            }
        }
        if (old.need_any) {
            t.diff = b_.CreateICmpNE(old.mm, now.mm);
            if (old.may != nullptr) {
                t.diff = b_.CreateOr(t.diff, b_.CreateICmpNE(old.may, now.may));
            }
            if (old.z != nullptr) {
                t.zdiff = b_.CreateICmpNE(old.z, now.z);
            }
        }
        t.pos = f.pos;
        t.neg = f.neg;
        t.any = f.changed;
        emit_trace_change(RT_TRACE_CHG_WINDOW, lv.sig, storage_ptr(lv.sig), t);
    }
    service_wake_buckets(lv.sig, f);
}

// Service a signal's wait queues after a blocking assignment (LRM 9.4.2). The three buckets are
// independent (not else-if): a 0->1 LSB transition satisfies both Any and Positive.
bool BodyEmitter::service_wait_queue(const Target& sig,
                                     llvm::Value*  old_mm,
                                     llvm::Value*  new_mm,
                                     llvm::Value*  old_z,
                                     llvm::Value*  new_z,
                                     uint32_t      path,
                                     int32_t       fold_vcd) {
    if (!design_.signal_has_waiters(sig.rep())) {
        return false;
    }
    const SignalSlot& slot = design_.slot_of(sig.rep());
    if (design_.full_port(sig.rep()) && port_reachable(sig)) {
        // Bound storage: hand the shared bound_store_fn the LSB planes to classify.
        // The shared function marks the signal's own dump variable; which element of an array
        // changed only the caller knows.
        const PortLayout&  pl = *design_.port_of(slot);
        llvm::Value* const x  = trace_on() ? storage_ptr(sig) : nullptr;
        if (pl.need == 0 && x == nullptr) {
            return !slot.is_array;
        }
        const EdgeFacts f =
          emit_edge_facts(old_mm, new_mm, slot.width, slot.four_state, old_z, new_z, false, false, true);
        if (x != nullptr) {
            TraceSeen t = trace_seen_words(old_mm, new_mm, old_z, new_z, slot.width, slot.four_state, slot.has_z);
            t.any       = f.changed;
            emit_trace_change(path, sig, x, t);
            if (pl.need == 0) {
                return !slot.is_array;
            }
        }
        auto* const i32  = b_.getInt32Ty();
        auto* const fn   = b_.GetInsertBlock()->getParent();
        auto* const chg  = llvm::BasicBlock::Create(ctx_, "bound.changed", fn);
        auto* const call = llvm::BasicBlock::Create(ctx_, "bound.notify", fn);
        auto* const cont = llvm::BasicBlock::Create(ctx_, "bound.cont", fn);
        const GenBranch g = gen_cond_br(f.changed, chg, cont, llvm::MDBuilder(ctx_).createUnlikelyBranchWeights());
        b_.SetInsertPoint(chg);
        emit_gen_taken(g);
        llvm::Value* const mask = b_.CreateLoad(i32, port_elem_ptr(sig, pl.mask));
        if (pl.all != 0) {
            b_.CreateBr(call);
        } else {
            b_.CreateCondBr(b_.CreateICmpNE(mask, b_.getInt32(0)), call, cont);
        }
        b_.SetInsertPoint(call);
        const auto lsb = [&](llvm::Value* mm) {
            llvm::Value* const bits = b_.CreateZExt(b_.CreateTrunc(mm, b_.getInt1Ty()), i32);
            if (!slot.four_state) {
                return bits;
            }
            llvm::Value* const may = b_.CreateTrunc(b_.CreateLShr(mm, slot.width), b_.getInt1Ty());
            return b_.CreateOr(bits, b_.CreateShl(b_.CreateZExt(may, i32), b_.getInt32(1)));
        };
        llvm::Value* const edges = b_.CreateOr(lsb(old_mm), b_.CreateShl(lsb(new_mm), b_.getInt32(2)));
        llvm::SmallVector<llvm::Value*, 4> args{ port_elem_ptr(sig, 0), mask, edges };
        if (x != nullptr) {
            args.push_back(x);
        }
        b_.CreateCall(bound_store_fn(pl, slot.four_state), args);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
        return !slot.is_array;
    }
    const EdgeFacts f = emit_edge_facts(old_mm,
                                        new_mm,
                                        slot.width,
                                        slot.four_state,
                                        old_z,
                                        new_z,
                                        design_.signal_has_bucket(sig.rep(), Edge::Positive),
                                        design_.signal_has_bucket(sig.rep(), Edge::Negative),
                                        design_.signal_has_bucket(sig.rep(), Edge::Any));
    if (trace_on()) {
        TraceSeen t = trace_seen_words(old_mm, new_mm, old_z, new_z, slot.width, slot.four_state, slot.has_z);
        t.pos       = f.pos;
        t.neg       = f.neg;
        t.any       = f.changed;
        emit_trace_change(path, sig, storage_ptr(sig), t);
    }
    // Saved, not asserted empty: a wake this one emits may service another signal's queues.
    const std::optional<VcdFold> outer = std::exchange(vcd_fold_, std::nullopt);
    if (fold_vcd >= 0 && !design_.full_port(sig.rep())) {
        vcd_fold_ = VcdFold{ .sig = sig.rep(), .base = fold_vcd };
    }
    service_wake_buckets(sig, f);
    const bool taken = vcd_fold_.has_value() && vcd_fold_->taken;
    vcd_fold_        = outer;
    return taken;
}

void BodyEmitter::service_wake_buckets(const Target& sig, const EdgeFacts& f) {
    const auto i     = static_cast<uint32_t>(sig.rep());
    const bool canon = design_.full_port(sig.rep()) && port_reachable(sig);
    if (canon) {
        emit_bound_notify(sig, f, nullptr);
        return;
    }

    // One change is one release moment for the `<= @` records it matures.
    emit_release_moment(sig, f, canon);

    const std::array<std::pair<uint32_t, llvm::Value*>, 3> buckets = {
        std::make_pair(static_cast<uint32_t>(Edge::Any), f.changed),
        std::make_pair(static_cast<uint32_t>(Edge::Positive), f.pos),
        std::make_pair(static_cast<uint32_t>(Edge::Negative), f.neg),
    };
    for (const auto& [e, fact] : buckets) {
        if (fact == nullptr) {
            continue;
        }
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* body = llvm::BasicBlock::Create(ctx_, "wait.body", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "wait.cont", fn);
        const GenBranch g = gen_cond_br(fact, body, cont, llvm::MDBuilder(ctx_).createUnlikelyBranchWeights());

        b_.SetInsertPoint(body);
        emit_gen_taken(g);
        if (canon) {
            service_static_queue(sig, e);
            service_dynamic_queue(sig, e);
            fire_port_trigger(sig, e);
            b_.CreateBr(cont);
            b_.SetInsertPoint(cont);
            continue;
        }
        if (design_.sched_state_.sta_has[i][e]) {
            service_static_queue(sig, e);
        }
        if (design_.sched_state_.wait_dyn_gv[i][e] != nullptr) {
            service_dynamic_queue(sig, e);
        }
        if (design_.facts_.vif_wait[i][e]) {
            emit_event_wake_list(vif_head_ptr(sig, e), { .kind = RT_TRACE_VIF, .sig = sig, .fact = e });
        }
        fire_event_trigger(sig, e);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

llvm::Value* BodyEmitter::spread_wake_edges(const PortLayout& pl, llvm::Value* edges) {
    llvm::Value* kinds = b_.CreateOr(b_.CreateShl(edges, b_.getInt32(PortLayout::mask_dyn)),
                                     b_.CreateShl(edges, b_.getInt32(PortLayout::mask_trig)));
    if (pl.handle_waits()) {
        kinds = b_.CreateOr(kinds, b_.CreateShl(edges, b_.getInt32(PortLayout::mask_vif)));
    }
    return b_.CreateOr(edges, kinds);
}

void BodyEmitter::emit_bound_notify(const Target& sig, const EdgeFacts& f, llvm::Value* mask) {
    assert(f.changed != nullptr && f.pos != nullptr && f.neg != nullptr && "bound storage classifies every edge");
    const SignalSlot& s  = design_.slot_of(sig.rep());
    const PortLayout& pl = *design_.port_of(s);
    if ((pl.need & ~(1u << PortLayout::mask_vcd)) == 0) {
        return;
    }
    auto* const       i32   = b_.getInt32Ty();
    llvm::Value*      edges = b_.CreateOr(
      b_.CreateZExt(f.pos, i32),
      b_.CreateOr(b_.CreateShl(b_.CreateZExt(f.neg, i32), b_.getInt32(1)),
                  b_.CreateShl(b_.CreateZExt(f.changed, i32), b_.getInt32(2))));
    edges = spread_wake_edges(pl, edges);
    if (mask == nullptr) {
        mask = b_.CreateLoad(i32, port_elem_ptr(sig, pl.mask));
    }
    llvm::Value* const want = b_.CreateAnd(edges, mask);
    auto* const        fn   = b_.GetInsertBlock()->getParent();
    auto* const        body = llvm::BasicBlock::Create(ctx_, "bound.notify", fn);
    auto* const        cont = llvm::BasicBlock::Create(ctx_, "bound.cont", fn);
    b_.CreateCondBr(b_.CreateICmpNE(want, b_.getInt32(0)), body, cont);
    b_.SetInsertPoint(body);
    llvm::SmallVector<llvm::Value*, 3> args{ port_elem_ptr(sig, 0), want };
    if (trace_on()) {
        args.push_back(storage_ptr(sig));
    }
    b_.CreateCall(bound_notify_fn(pl), args);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

llvm::Value* BodyEmitter::port_trigger_id(const Target& sig, uint32_t edge) {
    const auto family = static_cast<IdFamily>(static_cast<uint32_t>(IdFamily::TrigPos) + edge);
    return id_value(sig, family, no_id);
}

void BodyEmitter::fire_port_trigger(const Target& sig, uint32_t edge) {
    if (design_.trigger_id_.empty()) {
        return;
    }
    llvm::Value* const id   = port_trigger_id(sig, edge);
    auto* const        fn   = b_.GetInsertBlock()->getParent();
    auto* const        body = llvm::BasicBlock::Create(ctx_, "trig.body", fn);
    auto* const        cont = llvm::BasicBlock::Create(ctx_, "trig.cont", fn);
    b_.CreateCondBr(b_.CreateICmpNE(id, b_.getInt32(no_id)), body, cont);
    b_.SetInsertPoint(body);
    emit_trigger_fire(id);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

llvm::Function* BodyEmitter::bound_notify_fn(const PortLayout& pl) {
    llvm::Module* const m   = &env_->llmod;
    const auto          key = std::make_tuple(m, design_.port_ty(pl), pl.need, pl.all);
    if (const auto it = decls_.bound_notify_fns.find(key); it != decls_.bound_notify_fns.end()) {
        return it->second;
    }
    auto* const              ptr = llvm::PointerType::getUnqual(ctx_);
    auto* const              i32 = b_.getInt32Ty();
    std::vector<llvm::Type*> params{ ptr, i32 };
    if (trace_on()) {
        params.push_back(ptr);
    }
    llvm::Function* const f = llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), params, false),
                                                     llvm::Function::InternalLinkage,
                                                     "clotho.notify.bound",
                                                     *m);
    f->addFnAttr(llvm::Attribute::NoInline);
    f->addFnAttr(llvm::Attribute::NoUnwind);
    decls_.bound_notify_fns.emplace(key, f);
    design_.module_helpers_.insert(f);

    const llvm::IRBuilderBase::InsertPointGuard guard(b_);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", f));
    emit_bound_wake(pl, f->getArg(0), f->getArg(1), trace_on() ? f->getArg(2) : nullptr);
    b_.CreateRetVoid();
    return f;
}

void BodyEmitter::emit_bound_wake(const PortLayout& pl, llvm::Value* port, llvm::Value* want, llvm::Value* x) {
    auto* const f    = b_.GetInsertBlock()->getParent();
    const auto  elem = [&](uint32_t k) { return port_cell(pl, port, k); };
    const auto  when = [&](llvm::Value* cond, const char* label, auto&& emit) {
        auto* const body = llvm::BasicBlock::Create(ctx_, label, f);
        auto* const cont = llvm::BasicBlock::Create(ctx_, std::string(label) + ".cont", f);
        b_.CreateCondBr(cond, body, cont);
        b_.SetInsertPoint(body);
        emit();
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    };
    const auto has = [&](uint32_t bit) { return b_.CreateICmpNE(b_.CreateAnd(want, b_.getInt32(bit)), b_.getInt32(0)); };
    const auto wake = [&](uint32_t bit, bool any, const char* label, auto&& emit) {
        if ((pl.need & bit) == 0) {
            return;
        }
        if (any && (pl.all & bit) == bit) {
            emit();
            return;
        }
        when(has(bit), label, emit);
    };
    if (design_.sched_state_.event_net_triggers) {
        b_.CreateCall(RUNTIME_FN(rt_nba_moment), {});
    } else if (!design_.trigger_id_.empty()) {
        wake(7u << PortLayout::mask_trig, false, "moment", [&] { b_.CreateCall(RUNTIME_FN(rt_nba_moment), {}); });
    }
    for (const uint32_t e : { static_cast<uint32_t>(Edge::Any), static_cast<uint32_t>(Edge::Positive),
                              static_cast<uint32_t>(Edge::Negative) }) {
        const bool any = e == static_cast<uint32_t>(Edge::Any);
        wake(1u << (PortLayout::mask_sta + e), any, "sta", [&] {
            emit_static_scan_rt(elem(pl.sta[e]), { .kind = RT_TRACE_STATIC, .fact = e, .obj = x });
        });
        wake(1u << (PortLayout::mask_dyn + e), any, "dyn", [&] {
            emit_dynamic_scan_rt(
              elem(pl.dyn[e].base), elem(pl.dyn[e].len), { .kind = RT_TRACE_DYNAMIC, .fact = e, .obj = x });
        });
        if (pl.vif[e] != no_port_elem) {
            wake(1u << (PortLayout::mask_vif + e), any, "vif", [&] {
                emit_event_wake_list(elem(pl.vif[e]), { .kind = RT_TRACE_VIF, .fact = e, .obj = x });
            });
        }
        if (!design_.trigger_id_.empty()) {
            wake(1u << (PortLayout::mask_trig + e), any, "trig", [&] {
                emit_trigger_fire(elem(pl.id[static_cast<uint32_t>(IdFamily::TrigPos) + e]));
            });
        }
    }
}

llvm::Function* BodyEmitter::bound_store_fn(const PortLayout& pl, bool four) {
    llvm::Module* const m   = &env_->llmod;
    const auto          key = std::make_tuple(m, design_.port_ty(pl), four, pl.need, pl.all);
    if (const auto it = decls_.bound_store_fns.find(key); it != decls_.bound_store_fns.end()) {
        return it->second;
    }
    auto* const              i32 = b_.getInt32Ty();
    auto* const              ptr = llvm::PointerType::getUnqual(ctx_);
    std::vector<llvm::Type*> params{ ptr, i32, i32 };
    if (trace_on()) {
        params.push_back(ptr);
    }
    llvm::Function* const f = llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), params, false),
                                                     llvm::Function::InternalLinkage,
                                                     "clotho.store.bound",
                                                     *m);
    f->addFnAttr(llvm::Attribute::NoInline);
    f->addFnAttr(llvm::Attribute::NoUnwind);
    decls_.bound_store_fns.emplace(key, f);
    design_.module_helpers_.insert(f);

    const llvm::IRBuilderBase::InsertPointGuard guard(b_);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", f));
    llvm::Value* const port = f->getArg(0);
    llvm::Value* const mask = f->getArg(1);
    llvm::Value* const lsb  = f->getArg(2);
    llvm::Value* const x    = trace_on() ? f->getArg(3) : nullptr;
    llvm::Type* const  bit  = b_.getIntNTy(four ? 2 : 1);
    const EdgeFacts    e    = emit_edge_facts(b_.CreateTrunc(lsb, bit), b_.CreateTrunc(b_.CreateLShr(lsb, 2), bit), 1, four,
                                              nullptr, nullptr, true, true, false);
    llvm::Value* edges = b_.CreateOr(b_.CreateOr(b_.CreateZExt(e.pos, i32), b_.CreateShl(b_.CreateZExt(e.neg, i32), 1)),
                                     b_.getInt32(1u << static_cast<uint32_t>(Edge::Any)));
    edges                   = spread_wake_edges(pl, edges);
    llvm::Value* const want = b_.CreateAnd(edges, mask);
    const auto         when = [&](llvm::Value* cond, const char* label, auto&& emit) {
        auto* const body = llvm::BasicBlock::Create(ctx_, label, f);
        auto* const cont = llvm::BasicBlock::Create(ctx_, std::string(label) + ".cont", f);
        b_.CreateCondBr(cond, body, cont);
        b_.SetInsertPoint(body);
        emit();
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    };
    // `edges` always has the Any bit: a binding mask with an Any bit makes `want`
    // nonzero. What no binding has is not emitted (PortLayout::need, all).
    const uint32_t any_bits = (1u << (PortLayout::mask_sta + static_cast<uint32_t>(Edge::Any))) |
                              (1u << (PortLayout::mask_dyn + static_cast<uint32_t>(Edge::Any))) |
                              (1u << (PortLayout::mask_trig + static_cast<uint32_t>(Edge::Any))) |
                              (1u << (PortLayout::mask_vif + static_cast<uint32_t>(Edge::Any)));
    const uint32_t vcd_bit  = 1u << PortLayout::mask_vcd;
    if ((pl.all & any_bits) != 0) {
        emit_bound_wake(pl, port, want, x);
    } else if ((pl.need & ~vcd_bit) != 0) {
        when(b_.CreateICmpNE(want, b_.getInt32(0)), "wake", [&] { emit_bound_wake(pl, port, want, x); });
    }
    if (pl.vcd != no_port_elem && (pl.need & vcd_bit) != 0) {
        const auto touch = [&] {
            emit_guarded_vcd_touch(
              RUNTIME_FN(rt_vcd_touch),
              [&] { return llvm::SmallVector<llvm::Value*, 2>{ port_cell(pl, port, pl.vcd) }; },
              nullptr);
        };
        if ((pl.all & vcd_bit) != 0) {
            touch();
        } else {
            when(b_.CreateICmpNE(b_.CreateAnd(mask, b_.getInt32(vcd_bit)), b_.getInt32(0)), "dumped", touch);
        }
    }
    b_.CreateRetVoid();
    return f;
}

// Service a waited-on class property's change notifiers after a write (LRM 9.4.2). Classifying
// at the write makes the waiter side trivial: `p = p` wakes nothing. The three notifiers are
// independent, not else-if.
void BodyEmitter::service_change_notify(const LValue& lv,
                                    llvm::Value*  old_mm,
                                    llvm::Value*  new_mm,
                                    llvm::Value*  old_z,
                                    llvm::Value*  new_z) {
    const ChangeNotify& cn   = *lv.chg;
    const auto          have = [&](Edge e) { return cn.wants(e); };
    // `four_state` is "the mm word is the packed must|may pair", which is what
    // emit_edge_facts means by four_state (slot_mm_bits reads the same flag).
    const EdgeFacts                                    f         = emit_edge_facts(old_mm,
                                                                                   new_mm,
                                                                                   lv.store_width,
                                                                                   lv.four_state,
                                                                                   old_z,
                                                                                   new_z,
                                                                                   have(Edge::Positive),
                                                                                   have(Edge::Negative),
                                                                                   have(Edge::Any));
    if (trace_on()) {
        TraceSeen t = trace_seen_words(old_mm, new_mm, old_z, new_z, lv.store_width, lv.four_state, lv.has_z);
        t.pos       = f.pos;
        t.neg       = f.neg;
        t.any       = f.changed;
        emit_trace_change(RT_TRACE_CHG_PROPERTY, std::nullopt, lv_mm_ptr(lv), t);
    }
    const std::array<std::pair<Edge, llvm::Value*>, 3> notifiers = {
        std::make_pair(Edge::Any, f.changed),
        std::make_pair(Edge::Positive, f.pos),
        std::make_pair(Edge::Negative, f.neg),
    };
    for (const auto& [edge, fact] : notifiers) {
        if (fact == nullptr) {
            continue;
        }
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* body = llvm::BasicBlock::Create(ctx_, "chg.body", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "chg.cont", fn);
        b_.CreateCondBr(fact, body, cont);

        b_.SetInsertPoint(body);
        fire_prop_notifier(lv, edge);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

// A change that satisfies an edge with a trigger is one moment: what it releases is performed in the
// order the statements executed, whatever the order of the triggers below (LRM_NOTES 51).
void BodyEmitter::emit_release_moment(const Target& sig, const EdgeFacts& f, bool canon) {
    // The change of an event net is the change of its operand.
    if (design_.sched_state_.event_net_target[static_cast<uint32_t>(sig.rep())]) {
        if (design_.nba_.releases(sig.rep())) {
            b_.CreateCall(RUNTIME_FN(rt_nba_net_changed), {});
        }
        return;
    }
    llvm::Value* hit    = nullptr;
    const auto   add    = [&](Edge e, llvm::Value* fact) {
        if (fact == nullptr) {
            return;
        }
        if (canon) {
            fact = b_.CreateAnd(
              fact, b_.CreateICmpNE(port_trigger_id(sig, static_cast<uint32_t>(e)), b_.getInt32(no_id)));
        } else if (design_.trigger_id(sig.rep(), static_cast<uint32_t>(e)) < 0) {
            return;
        }
        hit = hit != nullptr ? b_.CreateOr(hit, fact) : fact;
    };
    add(Edge::Any, f.changed);
    add(Edge::Positive, f.pos);
    add(Edge::Negative, f.neg);
    if (design_.sched_state_.event_net_triggers && f.changed != nullptr) {
        hit = f.changed;
    }
    if (hit == nullptr) {
        return;
    }
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* body = llvm::BasicBlock::Create(ctx_, "moment.body", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "moment.cont", fn);
    b_.CreateCondBr(hit, body, cont);
    b_.SetInsertPoint(body);
    b_.CreateCall(RUNTIME_FN(rt_nba_moment), {});
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

void BodyEmitter::fire_event_trigger(const Target& sig, uint32_t edge) {
    if (design_.trigger_id(sig.rep(), edge) < 0) {
        return;
    }
    emit_trigger_fire(trigger_id_value(sig, edge));
}

void BodyEmitter::emit_trigger_fire(llvm::Value* trig_id) {
    b_.CreateCall(RUNTIME_FN(rt_nba_trigger), { trig_id });
}

llvm::Value* BodyEmitter::wait_base(WaitPart part, const Target& sig, uint32_t edge) {
    const auto        i = static_cast<uint32_t>(sig.rep());
    const SignalSlot& s = design_.slots_[i];
    if (port_reachable(sig)) {
        const PortLayout& pl   = *design_.port_of(s);
        const uint32_t    elem = part == WaitPart::Dynamic ? pl.dyn[edge].base : pl.dyn[edge].len;
        return b_.CreateLoad(llvm::PointerType::getUnqual(ctx_), port_elem_ptr(sig, elem));
    }
    if (s.anchor != SignalSlot::no_anchor) {
        design_.taint("names a wait bucket of one instance");
    }
    return design_.sym(part == WaitPart::Dynamic ? design_.sched_state_.wait_dyn_gv[i][edge] : design_.sched_state_.wait_dyn_len_gv[i][edge]);
}

llvm::Value* BodyEmitter::static_list_ptr(const Target& sig, uint32_t edge) {
    const auto        i = static_cast<uint32_t>(sig.rep());
    const SignalSlot& s = design_.slots_[i];
    if (port_reachable(sig)) {
        return b_.CreateLoad(llvm::PointerType::getUnqual(ctx_), port_elem_ptr(sig, design_.port_of(s)->sta[edge]));
    }
    if (s.anchor != SignalSlot::no_anchor) {
        design_.taint("names a static waiter list of one instance");
    }
    return llvm::ConstantExpr::getInBoundsGetElementPtr(design_.sched_state_.sta_table_gv->getValueType(), design_.sym(design_.sched_state_.sta_table_gv),
                                                        llvm::ArrayRef<llvm::Constant*>{
                                                          b_.getInt32(0), b_.getInt32(design_.sched_state_.sta_list[i][edge]) });
}

// Static list scan: each store site holds one call to the shared scan function, which reads
// the count and trigger bits from the list's header.
void BodyEmitter::service_static_queue(const Target& sig, uint32_t edge) {
    const SignalSlot&                  s    = design_.slots_[static_cast<uint32_t>(sig.rep())];
    llvm::Value* const                 list = static_list_ptr(sig, edge);
    llvm::SmallVector<llvm::Value*, 4> args{ list };
    bool                               vcd = false;
    if (port_reachable(sig)) {
        vcd = vcd_fold_.has_value() && vcd_fold_->sig == sig.rep() && edge == static_cast<uint32_t>(Edge::Any);
        if (vcd) {
            args.push_back(vcd_index_value(sig, vcd_fold_->base));
            vcd_fold_->taken = true;
        }
    }
    if (trace_on()) {
        // The storage the writer reaches, as the waiter's list names it.
        args.push_back(storage_ptr(sig));
    }
    llvm::Function* const scan = static_scan_fn(vcd, edge);
    if (!design_.full_port(sig.rep()) || !port_reachable(sig)) {
        b_.CreateCall(scan, args);
        return;
    }
    // Bound storage has every list in its port, most of them empty in a given
    // instance: one that is names the empty list at the table's start, so the
    // call is skipped without reading the table.
    auto* const fn   = b_.GetInsertBlock()->getParent();
    auto* const body = llvm::BasicBlock::Create(ctx_, "nsta.call", fn);
    auto* const cont = llvm::BasicBlock::Create(ctx_, "nsta.skip", fn);
    b_.CreateCondBr(b_.CreateICmpNE(list, design_.sym(design_.sched_state_.sta_table_gv)), body, cont);
    b_.SetInsertPoint(body);
    b_.CreateCall(scan, args);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

void BodyEmitter::service_dynamic_queue(const Target& sig, uint32_t edge) {
    emit_dynamic_scan_rt(wait_base(WaitPart::Dynamic, sig, edge), wait_base(WaitPart::DynamicLen, sig, edge),
                         { .kind = RT_TRACE_DYNAMIC, .sig = sig, .fact = edge });
}

// Compact this coroutine's entry out of one dynamic bucket on resume. Comparison uses the
// PARKED form of the handle, matching what emit_dynamic_register wrote.
void BodyEmitter::emit_dynamic_remove(Signal sig, uint32_t edge) {
    llvm::Value*      q      = wait_base(WaitPart::Dynamic, Target{ sig }, edge);
    llvm::Value*      len_gv = wait_base(WaitPart::DynamicLen, Target{ sig }, edge);
    llvm::StructType* elem   = wait_elem_ty();
    auto*             ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto*             i32    = b_.getInt32Ty();

    llvm::Value* n     = b_.CreateLoad(i32, len_gv);
    auto*        fn    = b_.GetInsertBlock()->getParent();
    auto*        head  = llvm::BasicBlock::Create(ctx_, "rm.head", fn);
    auto*        body  = llvm::BasicBlock::Create(ctx_, "rm.body", fn);
    auto*        keep  = llvm::BasicBlock::Create(ctx_, "rm.keep", fn);
    auto*        cont  = llvm::BasicBlock::Create(ctx_, "rm.cont", fn);
    auto*        done  = llvm::BasicBlock::Create(ctx_, "rm.done", fn);
    auto*        entry = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(i32, 2);
    auto* w   = b_.CreatePHI(i32, 2);
    idx->addIncoming(b_.getInt32(0), entry);
    w->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, n), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* src  = b_.CreateInBoundsGEP(elem, q, idx);
    llvm::Value* h    = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(elem, src, 0));
    llvm::Value* f    = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(elem, src, 1));
    llvm::Value* mine = b_.CreateICmpEQ(h, parked_handle(b_, coro().handle));
    b_.CreateCondBr(mine, cont, keep); // ours -> drop; else -> keep

    b_.SetInsertPoint(keep);
    llvm::Value* dst = b_.CreateInBoundsGEP(elem, q, w);
    b_.CreateStore(h, b_.CreateStructGEP(elem, dst, 0));
    b_.CreateStore(f, b_.CreateStructGEP(elem, dst, 1));
    llvm::Value* w_keep = b_.CreateAdd(w, b_.getInt32(1));
    b_.CreateBr(cont);

    b_.SetInsertPoint(cont);
    auto* w_next = b_.CreatePHI(i32, 2);
    w_next->addIncoming(w, body);
    w_next->addIncoming(w_keep, keep);
    llvm::Value* idx_next = b_.CreateAdd(idx, b_.getInt32(1));
    b_.CreateBr(head);
    idx->addIncoming(idx_next, cont);
    w->addIncoming(w_next, cont);

    b_.SetInsertPoint(done);
    b_.CreateStore(w, len_gv);
}

// -- Wait-queue scans --

// Static list scan: each entry wakes its group only if the slot word is 0 (one-wake-per-group
// token), then sets it and pushes the handle. With trigger bits: set them whether queued already,
// so a gated member learns which inputs changed.
void BodyEmitter::emit_static_scan_rt(llvm::Value* list, const TraceCause& why) {
    auto*              ptr     = llvm::PointerType::getUnqual(ctx_);
    auto*              i32     = b_.getInt32Ty();
    auto*              ety     = design_.sta_word_ty();
    auto*              word    = sched_word_ty();
    auto* slot_ty = wake_ty();
    auto*              fn      = b_.GetInsertBlock()->getParent();
    auto*              body    = llvm::BasicBlock::Create(ctx_, "nsta.body", fn);
    auto*              wake    = llvm::BasicBlock::Create(ctx_, "nsta.wake", fn);
    auto*              cont    = llvm::BasicBlock::Create(ctx_, "nsta.cont", fn);
    auto*              done    = llvm::BasicBlock::Create(ctx_, "nsta.done", fn);
    llvm::Value* const count   = b_.CreateZExtOrTrunc(b_.CreateLoad(ety, list), i32);
    llvm::Value* const first   = b_.CreateConstInBoundsGEP1_32(ety, list, kListHeader);
    llvm::Value* const slots = design_.sym(design_.sched_state_.wake_gv);
    auto*              entry = b_.GetInsertBlock();
    b_.CreateCondBr(b_.CreateICmpNE(count, b_.getInt32(0)), body, done);

    b_.SetInsertPoint(body);
    auto* cur  = b_.CreatePHI(ptr, 2);
    auto* left = b_.CreatePHI(i32, 2);
    cur->addIncoming(first, entry);
    left->addIncoming(count, entry);
    llvm::Value* const sub = b_.CreateLoad(ety, cur);
    llvm::Value* const index =
      design_.sched_state_.triggers ? b_.CreateAnd(sub, b_.getInt64(0xffffffffu)) : b_.CreateZExt(sub, b_.getInt64Ty());
    llvm::Value* const trigger = design_.sched_state_.triggers ? b_.CreateLShr(sub, b_.getInt64(32)) : nullptr;
    llvm::Value* const slot    = b_.CreateInBoundsGEP(slot_ty, slots, index);
    llvm::Value* const fptr    = b_.CreateStructGEP(slot_ty, slot, 0);
    llvm::Value* const old     = b_.CreateLoad(word, fptr);
    auto* const        queued  = b_.CreateICmpNE(old, b_.getInt64(0));
    const bool         nets    = design_.sched_state_.n_event_nets != 0;
    llvm::BasicBlock*  bits    = cont;
    if (design_.sched_state_.triggers || nets) {
        bits = llvm::BasicBlock::Create(ctx_, "nsta.bits", fn);
    }
    b_.CreateCondBr(queued, bits, wake);
    b_.SetInsertPoint(wake);
    b_.CreateStore(design_.sched_state_.triggers ? b_.CreateOr(trigger, b_.getInt64(1)) : b_.getInt64(1), fptr);
    emit_wake_push(b_, b_.CreateLoad(ptr, b_.CreateStructGEP(slot_ty, slot, 1)), why);
    b_.CreateBr(cont);
    if (bits != cont) {
        b_.SetInsertPoint(bits);
    }
    if (nets) {
        emit_event_net_visit(slot, old, cont);
    }
    if (bits != cont && !design_.sched_state_.triggers) {
        b_.CreateBr(cont);
    }
    if (design_.sched_state_.triggers) {
        auto* const set = llvm::BasicBlock::Create(ctx_, "nsta.set", fn);
        b_.CreateCondBr(b_.CreateICmpEQ(trigger, b_.getInt64(0)), cont, set);
        b_.SetInsertPoint(set);
        b_.CreateStore(b_.CreateOr(old, trigger), fptr);
        b_.CreateBr(cont);
    }

    b_.SetInsertPoint(cont);
    cur->addIncoming(b_.CreateConstInBoundsGEP1_32(ety, cur, 1), cont);
    llvm::Value* next = b_.CreateSub(left, b_.getInt32(1));
    left->addIncoming(next, cont);
    b_.CreateCondBr(b_.CreateICmpNE(next, b_.getInt32(0)), body, done);

    b_.SetInsertPoint(done);
}

llvm::IntegerType* DesignEmitter::sta_word_ty() {
    return sched_state_.triggers ? b_.getInt64Ty() : b_.getInt32Ty();
}

namespace {

llvm::Function* shared_fn(llvm::Module& m, llvm::FunctionType* ty, const std::string& name) {
    auto* const f = llvm::Function::Create(ty, llvm::Function::InternalLinkage, name, m);
    f->addFnAttr(llvm::Attribute::NoInline);
    f->addFnAttr(llvm::Attribute::NoUnwind);
    return f;
}

} // namespace

llvm::Function* BodyEmitter::static_scan_fn(bool vcd, uint32_t edge) {
    const bool          traced = trace_on();
    llvm::Module* const m      = &env_->llmod;
    const auto          key    = std::make_tuple(m, vcd, traced ? edge : 0u);
    if (const auto it = decls_.static_scan_fns.find(key); it != decls_.static_scan_fns.end()) {
        return it->second;
    }
    auto* const              ptr = llvm::PointerType::getUnqual(ctx_);
    std::vector<llvm::Type*> params{ ptr };
    if (vcd) {
        params.push_back(b_.getInt32Ty());
    }
    if (traced) {
        params.push_back(ptr);
    }
    std::string name = vcd ? "clotho.notify.vcd" : "clotho.notify";
    if (traced) {
        name += ".e" + std::to_string(edge);
    }
    llvm::Function* const f = shared_fn(*m, llvm::FunctionType::get(b_.getVoidTy(), params, false), name);
    decls_.static_scan_fns.emplace(key, f);
    design_.module_helpers_.insert(f);

    const llvm::IRBuilderBase::InsertPointGuard guard(b_);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", f));
    TraceCause why{ .kind = RT_TRACE_STATIC, .fact = edge };
    if (traced) {
        why.obj = f->getArg(f->arg_size() - 1);
    }
    emit_static_scan_rt(f->getArg(0), why);
    if (vcd) {
        llvm::Value* const idx = f->getArg(1);
        emit_guarded_vcd_touch(
          RUNTIME_FN(rt_vcd_touch), [&] { return llvm::SmallVector<llvm::Value*, 2>{ idx }; }, nullptr);
    }
    b_.CreateRetVoid();
    return f;
}

void BodyEmitter::emit_dynamic_scan_rt(llvm::Value* base, llvm::Value* lenptr, const TraceCause& why) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* elem = wait_elem_ty();
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* chk   = llvm::BasicBlock::Create(ctx_, "ndyn.chk", fn);
    auto* head  = llvm::BasicBlock::Create(ctx_, "ndyn.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "ndyn.body", fn);
    auto* wake  = llvm::BasicBlock::Create(ctx_, "ndyn.wake", fn);
    auto* cont  = llvm::BasicBlock::Create(ctx_, "ndyn.cont", fn);
    auto* reset = llvm::BasicBlock::Create(ctx_, "ndyn.reset", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "ndyn.done", fn);
    b_.CreateCondBr(b_.CreateICmpNE(base, llvm::ConstantPointerNull::get(ptr)), chk, done);

    b_.SetInsertPoint(chk);
    llvm::Value* n = b_.CreateLoad(i32, lenptr);
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(i32, 2);
    idx->addIncoming(b_.getInt32(0), chk);
    b_.CreateCondBr(b_.CreateICmpULT(idx, n), body, reset);

    b_.SetInsertPoint(body);
    llvm::Value* src  = b_.CreateInBoundsGEP(elem, base, idx);
    llvm::Value* h    = b_.CreateLoad(ptr, b_.CreateStructGEP(elem, src, 0));
    llvm::Value* fptr = b_.CreateLoad(ptr, b_.CreateStructGEP(elem, src, 1));
    // No trigger bits: a dynamic entry is an intra-body park (`@(...)`, a
    // task wait), and a guarded group is suspension-free by construction, so
    // no entry here can name one.
    b_.CreateCondBr(b_.CreateICmpNE(b_.CreateLoad(sched_word_ty(), fptr), b_.getInt64(0)), cont, wake);

    b_.SetInsertPoint(wake);
    emit_wake_push(b_, h, why);
    b_.CreateStore(b_.getInt64(1), fptr);
    b_.CreateBr(cont);

    b_.SetInsertPoint(cont);
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), cont);
    b_.CreateBr(head);

    b_.SetInsertPoint(reset);
    b_.CreateStore(b_.getInt32(0), lenptr);
    b_.CreateBr(done);

    b_.SetInsertPoint(done);
}

void BodyEmitter::service_level_change(const Target& sig, llvm::Value* changed) {
    if (const auto* known = llvm::dyn_cast<llvm::ConstantInt>(changed); known != nullptr && known->isZero()) {
        return;
    }
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* wake = llvm::BasicBlock::Create(ctx_, "level.wake", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "level.cont", fn);
    b_.CreateCondBr(changed, wake, cont);
    b_.SetInsertPoint(wake);
    if (trace_on()) {
        TraceSeen t;
        t.level = true;
        emit_trace_change(RT_TRACE_CHG_LEVEL, sig, storage_ptr(sig), t);
    }
    service_wake_buckets(sig, { .pos = b_.getFalse(), .neg = b_.getFalse(), .changed = b_.getTrue() });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

} // namespace clotho::ir::backend
