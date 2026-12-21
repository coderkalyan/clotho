// Events and waits: delays, wait queues, edge detection, event objects and wakeups.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

// Lower a #delay. Zero goes to the inactive queue; reactive code uses the re-inactive batch
// (LRM 4.4.2.7) so a yield returns to Reactive (LRM 4.4.2.6). Nonzero goes to a wheel timer.
// A compile-time constant emits only the taken path.
void Backend::lower_delay(Index amount) {
    llvm::Value* ticks = cast(must_of(amount), 64, false);

    if (auto* c = llvm::dyn_cast<llvm::ConstantInt>(ticks)) {
        if (c->isZero()) {
            emit_zero_delay_push(b_, hdl_);
        } else {
            emit_delay_timer(ticks);
        }
        emit_suspend("coro.resume", { .kind = RT_TRACE_CTL_DELAY, .delay = ticks });
        return;
    }

    auto* zero  = llvm::BasicBlock::Create(ctx_, "delay.zero", fn_);
    auto* timer = llvm::BasicBlock::Create(ctx_, "delay.timer", fn_);
    auto* susp  = llvm::BasicBlock::Create(ctx_, "delay.susp", fn_);
    b_.CreateCondBr(b_.CreateICmpEQ(ticks, b_.getInt64(0)), zero, timer);

    b_.SetInsertPoint(zero);
    emit_zero_delay_push(b_, hdl_);
    b_.CreateBr(susp);

    b_.SetInsertPoint(timer);
    emit_delay_timer(ticks);
    b_.CreateBr(susp);

    b_.SetInsertPoint(susp);
    emit_suspend("coro.resume", { .kind = RT_TRACE_CTL_DELAY, .delay = ticks });
}

// When park_claim_wanted(), allocates a fresh heap record per arm: a force-woken process can
// carry on with its old timer still armed, so a reused record would have two owners.
//
// The scheduled flag is held SET: a force-wake reads the flag after the park record is gone.
// Without this, an activation that had never waited on an event would have the flag clear and
// a force-wake would push a second copy of its handle, resuming it twice.
void Backend::emit_delay_timer(llvm::Value* ticks) {
    auto*        aw_ty = awaiter_ty();
    auto*        slot  = awaiter();
    llvm::Value* aw    = slot;
    if (park_claim_wanted()) {
        const uint64_t size = env_->llmod.getDataLayout().getTypeAllocSize(aw_ty);
        aw                  = b_.CreateCall(RUNTIME_FN(rt_alloc), { b_.getInt64(size) });
        b_.CreateStore(slot, b_.CreateStructGEP(aw_ty, aw, 3));
        b_.CreateStore(b_.getInt32(0), b_.CreateStructGEP(aw_ty, aw, 4));
        b_.CreateStore(aw, slot);
        if (sched_ptr_ != nullptr) {
            b_.CreateStore(b_.getInt64(1), sched_ptr_);
        }
    }
    b_.CreateStore(parked_handle(b_, hdl_), b_.CreateStructGEP(aw_ty, aw, 2));
    b_.CreateCall(RUNTIME_FN(rt_wheel_schedule_rel), { wheel_, aw, ticks, enqueue_trampoline() });
}

void Backend::emit_entry(llvm::Value* q, llvm::Value* slot_idx, llvm::Value* handle, llvm::Value* flag_ptr) {
    llvm::StructType* elem = wait_elem_ty();
    llvm::Value*      slot = b_.CreateInBoundsGEP(elem, q, slot_idx);
    b_.CreateStore(handle, b_.CreateStructGEP(elem, slot, 0));
    b_.CreateStore(flag_ptr, b_.CreateStructGEP(elem, slot, 1));
}

// Persistent subscription, planned: writes a wake slot and trigger bits into the constant table.
// For events, links onto the event object's waiter list; the current handle is used so an
// initializer (event e2 = e1) is reflected.
Backend::StaticSub Backend::plan_static_subscribe(Signal sig, uint32_t edge, uint32_t wake_slot, uint32_t trigger) {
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
    assert((triggers_ || trigger == 0) && "trigger bits only where some comb member is gated");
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
void Backend::emit_dynamic_register(Signal sig, uint32_t edge) {
    const auto        i       = static_cast<uint32_t>(sig);
    const SignalSlot& s       = slots_[i];
    llvm::Value*      len_ptr = wait_base(WaitPart::DynamicLen, sig, edge);
    llvm::Value*      q       = wait_base(WaitPart::Dynamic, sig, edge);
    auto*             i32     = b_.getInt32Ty();
    llvm::Value*      len     = b_.CreateLoad(i32, len_ptr);
    llvm::Value* cap =
      port_reachable(s) && binding_of(s) != no_bind
        ? static_cast<llvm::Value*>(b_.CreateLoad(i32, port_elem_ptr(s, port_of(s)->dyn[edge].cap)))
        : b_.getInt32(static_cast<uint32_t>(sched_state_.wait_dyn_ty[i][edge]->getNumElements()));
    emit_len_full_check(b_, len, cap, kRingWaitDynamic);
    emit_entry(q, len, parked_handle(b_, hdl_), sched_ptr_);
    b_.CreateStore(b_.CreateAdd(len, b_.getInt32(1)), len_ptr);
}

void Backend::emit_wait_suspend(const TracePark& park) {
    emit_suspend("coro.wait_resume", park);
}

// Register on every listed (signal, edge)'s dynamic queue, arm the scheduled flag, then suspend.
//
// Flag arming: a waker reads the flag before pushing, so it must be 0 before suspending. A
// statically subscribed body must not park here: its static entry reads the same flag and would
// spuriously wake it at this park (B51).
//
// Multi-signal eager removal: on resume the firing bucket is cleared but others still hold the
// stale entry; without removal they would spuriously wake and overflow in a loop.
void Backend::lower_wait(ExtraIndex info) {
    lower_wait_edges(ir_->wait_edges(info));
}

void Backend::lower_wait_edges(std::span<const WaitEdge> events, const SourceText* where) {
    uint32_t ev_k = 0;
    for (const WaitEdge& e : events) {
        if (e.inst != kNoWaitHandle) {
            llvm::Value* ctx = b_.CreateIntToPtr(must_of(e.inst), raw_ptr_ty());
            CtxOverride  ov(*this, ctx, slot_of(e.signal).anchor);
            emit_event_link(vif_head_ptr(e.signal, e.edge), event_wait_node(ev_k++),
                            parked_handle(b_, hdl_), sched_ptr_);
        } else if (e.handle != kNoWaitHandle) {
            emit_event_link(event_obj_of(must_of(e.handle)), event_wait_node(ev_k++),
                            parked_handle(b_, hdl_), sched_ptr_);
        } else if (mod_.signal(e.signal).is_event) {
            // Resolve the variable's CURRENT handle: after `a = b`, `@(a)` must
            // park on b's object (LRM 15.5.5).
            emit_event_link(event_obj_for(e.signal), event_wait_node(ev_k++),
                            parked_handle(b_, hdl_), sched_ptr_);
        } else {
            emit_dynamic_register(e.signal, e.edge);
        }
    }
    emit_arm_wake_word(); // ready to be woken
    emit_wait_suspend({ .kind = RT_TRACE_CTL_EVENT, .edges = events, .where = where }); // park until any event fires
    // A remote `disable` does not clear the bucket, so with one in the design a single-signal
    // wait must compact itself out too. An event node is always unlinked: firing does not clear
    // the list (each waiter owns its node).
    const bool remove_sigs = events.size() > 1 || park_claim_wanted();
    ev_k                   = 0;
    for (const WaitEdge& e : events) {
        if (e.inst != kNoWaitHandle) {
            // The head is read back from the node, like an event's: the handle
            // may have been retargeted while we were parked.
            emit_event_unlink(event_wait_node(ev_k++));
        } else if (e.handle != kNoWaitHandle) {
            // The object is read back from the node: the expression may not be evaluable here.
            emit_event_unlink(event_wait_node(ev_k++));
        } else if (mod_.signal(e.signal).is_event) {
            // Read back from the node: the variable may have been reassigned while parked.
            emit_event_unlink(event_wait_node(ev_k++));
        } else if (remove_sigs) {
            emit_dynamic_remove(e.signal, e.edge);
        }
    }
}

// Store 0 to the wake word so a waker of the queue sees "not queued" and pushes this activation.
// A statically subscribed body must not call this: its static entry reads the word and would
// spuriously wake it at this park (B51).
void Backend::emit_arm_wake_word() {
    assert(!static_sub_body_ && "a statically subscribed body parks where its own static entry wakes it (B51): "
                                "the op is missing TagInfo::arms_wake");
    b_.CreateStore(b_.getInt64(0), sched_ptr_);
}

bool Backend::edge_is_handle(const WaitEdge& e) {
    return e.handle != kNoWaitHandle;
}

Backend::WaitCounts Backend::wait_counts() const {
    const auto n = mod_.signals().size();
    WaitCounts c{ std::vector<std::array<uint32_t, 3>>(n, { 0, 0, 0 }),
                  std::vector<std::array<uint32_t, 3>>(n, { 0, 0, 0 }) };
    // Static capacities count what the seed loop will actually subscribe:
    // one entry per schedule group (signal, edge) — a fused group subscribes
    // its canonical set once, not once per member, and the groups of several
    // instances that share a wake set subscribe once between them. The scan
    // reads every slot up to the capacity, so over-allocation would read a
    // null flag ptr.
    for (const SchedGroup& sg : sched_) {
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
    if (queries_.fork_child_count() != 0) {
        const DesignQueries::BodyActivations            act = queries_.body_activations();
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
llvm::StructType* Backend::wait_elem_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(ctx_, { ptr, ptr });
}

// The event object (LRM 15.5): { ptr vptr, i64 trig, ptr waiters, ptr next_pend, i32 vcd,
// i32 trig_id, i8 pending }. An event owns a waiter list rather than fixed-capacity buckets
// because a trigger has no value transition and a handle-reached event's waiter set is dynamic.
llvm::StructType* Backend::event_obj_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(
      ctx_, { ptr, b_.getInt64Ty(), ptr, ptr, b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt8Ty() });
}

// One waiter on an event: { ptr next, ptr prev, ptr handle, ptr flag, ptr owner }. The `flag`
// pointer is an address; never interpret its value. The two links give an unbounded waiter set
// in O(1) link/unlink without capacity.
llvm::StructType* Backend::event_node_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(ctx_, { ptr, ptr, ptr, ptr, ptr });
}

// The object an event handle names, or the null object for a null handle. A null handle names
// nothing: LRM 15.5.5's `@(null)` parks forever and `null.triggered` reads 0.
llvm::Value* Backend::event_obj_of(llvm::Value* handle) {
    return b_.CreateSelect(b_.CreateICmpEQ(handle, b_.getInt64(0)), sym(sched_state_.event_null_gv),
                           event_obj_live(handle));
}

llvm::Value* Backend::event_obj_live(llvm::Value* handle) {
    return b_.CreateIntToPtr(handle, llvm::PointerType::getUnqual(ctx_));
}

llvm::Value* Backend::load_event_handle(Signal sig) {
    return b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(slot_of(sig).slot_ty,
                                                             storage_ptr(slot_of(sig)), 0));
}

llvm::Value* Backend::event_field(llvm::Value* obj, uint32_t field) {
    return b_.CreateStructGEP(event_obj_ty(), obj, field);
}

const char* Backend::edge_suffix(uint32_t edge) {
    switch (static_cast<Edge>(edge)) {
        case Edge::Positive: return "pos";
        case Edge::Negative: return "neg";
        case Edge::Any: return "any";
    }
    return "any";
}

llvm::Value* Backend::event_obj_for(Signal sig) {
    return event_obj_of(load_event_handle(sig));
}

// Builds per-signal wait queues split by edge, each only when it has a subscriber.
void Backend::build_wait_queues() {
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
    anchor_signals_.assign(anchors_.size(), {});
    std::vector<std::vector<Signal>>& by_anchor = anchor_signals_;
    {
        for (uint32_t i = 0; i < sigs.size(); ++i) {
            const SignalSlot& sl = slots_[i];
            if (sl.anchor == SignalSlot::no_anchor) {
                continue;
            }
            const auto k = sl.path.back();
            auto&      v = by_anchor[sl.anchor];
            if (k >= v.size()) {
                v.resize(k + 1, Signal{ ~0u });
            }
            v[k] = static_cast<Signal>(i);
        }
        ankerl::unordered_dense::map<llvm::StructType*, std::vector<uint32_t>> groups;
        for (uint32_t a = 0; a < anchors_.size(); ++a) {
            groups[anchors_[a].ty].push_back(a);
        }
        for (const auto& [ty, members] : groups) {
            if (members.size() < 2) {
                continue;
            }
            // Module-dedup: every twin instance gets the per-definition maximum capacity.
            const size_t nsig = by_anchor[members.front()].size();
            for (size_t j = 0; j < nsig; ++j) {
                for (uint32_t e = 0; e < 3; ++e) {
                    uint32_t max_dyn = 0;
                    bool     any_sta = false;
                    for (const uint32_t a : members) {
                        const auto si = static_cast<uint32_t>(by_anchor[a][j]);
                        max_dyn       = std::max(max_dyn, c.dyn[si][e]);
                        any_sta       = any_sta || sched_state_.sta_has[si][e];
                    }
                    for (const uint32_t a : members) {
                        const auto si = static_cast<uint32_t>(by_anchor[a][j]);
                        c.dyn[si][e]  = max_dyn;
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
    auto* obj_ty = event_obj_ty();
    auto* nullp  = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    // The object a null handle resolves to (event_obj_of): never triggered, never
    // dumped, and not a collected object, since no handle holds its address.
    sched_state_.event_null_gv = new llvm::GlobalVariable(
      env_->llmod, obj_ty, false, llvm::GlobalValue::InternalLinkage,
      llvm::ConstantStruct::get(obj_ty, { nullp, llvm::ConstantInt::get(b_.getInt64Ty(), ~uint64_t{ 0 }),
                                          nullp, nullp,
                                          llvm::ConstantInt::get(b_.getInt32Ty(), ~uint32_t{ 0 }),
                                          llvm::ConstantInt::get(b_.getInt32Ty(), 0),
                                          llvm::ConstantInt::get(b_.getInt8Ty(), 0) }),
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
                sched_state_.wait_dyn_len_gv[i][e] = new llvm::GlobalVariable(
                  env_->llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                  llvm::ConstantInt::get(i32, 0), base + "dyn." + edge_suffix(e) + ".len");
            }
        }
    }
}

int32_t Backend::trigger_id(Signal sig, uint32_t edge) const {
    return trigger_id_.empty() ? -1 : trigger_id_[static_cast<uint32_t>(sig)][edge];
}

bool Backend::signal_has_waiters(Signal sig) const {
    const auto i = static_cast<uint32_t>(sig);
    if (uniform(sig)) {
        return true;
    }
    for (uint32_t e = 0; e < 3; ++e) {
        // A `<= @e` trigger has no coroutine waiter but its edge must still be
        // watched so a store/commit fires its deferred records.
        if (sched_state_.sta_has[i][e] || sched_state_.wait_dyn_gv[i][e] != nullptr ||
            vif_wait_[i][e] || trigger_id(sig, e) >= 0) {
            return true;
        }
    }
    return false;
}

bool Backend::signal_has_level_waiters(Signal sig) const {
    const auto i = static_cast<uint32_t>(sig);
    const auto e = static_cast<uint32_t>(Edge::Any);
    return uniform(sig) || sched_state_.sta_has[i][e] || sched_state_.wait_dyn_gv[i][e] != nullptr;
}

bool Backend::signal_has_bucket(Signal sig, Edge e) const {
    const auto i = static_cast<uint32_t>(sig);
    const auto k = static_cast<uint32_t>(e);
    return uniform(sig) || sched_state_.sta_has[i][k] || sched_state_.wait_dyn_gv[i][k] != nullptr || vif_wait_[i][k] ||
           trigger_id(sig, k) >= 0;
}

llvm::Value* Backend::load_mm(Signal sig) {
    const SignalSlot& s      = slot_of(sig);
    llvm::Value*      mm_ptr = b_.CreateStructGEP(s.slot_ty, storage_ptr(s), 0);
    return b_.CreateAlignedLoad(
      int_ty(2 * s.width), mm_ptr,
      env_->llmod.getDataLayout().getABITypeAlign(int_ty(2 * s.width)));
}

uint32_t Backend::slot_mm_bits(const LValueInfo& lv) const {
    return lv.four_state ? 2 * lv.store_width : lv.store_width;
}

llvm::Value* Backend::load_lv_mm(const LValue& lv) {
    return b_.CreateLoad(int_ty(slot_mm_bits(lv)), lv_mm_ptr(lv));
}

llvm::Value* Backend::load_lv_z(const LValue& lv) {
    return b_.CreateLoad(int_ty(lv.store_width), lv_z_ptr(lv));
}

// Snapshot the selected storage before a blocking write, for queue servicing after. Empty for
// a target that never wakes anyone. For an invalid element select, reads through the stand-in
// so the old value is defined.
// changes nothing and wakes nobody.
Backend::ServiceSnapshot Backend::service_snapshot(const Guarded& g) {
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
        if (const auto it = chg_track_.find(static_cast<uint32_t>(g.sig)); it != chg_track_.end()) {
            track = it->second;
        }
    }
    if (!g.is_signal || (track == nullptr && !signal_has_waiters(g.sig))) {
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
    if (lv.has_z && (track != nullptr || signal_has_level_waiters(lv.sig))) {
        old.z = load_lv_z(lv);
    }
    return old;
}

void Backend::service_after_write(const Guarded& g, ServiceSnapshot old) {
    g.when_valid(b_, [&](const LValue& lv) {
        CtxOverride ov(*this, lv.vif_ctx, lvalue_ctx_anchor(lv));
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
                if (!signal_has_waiters(lv.sig)) {
                    vcd_touch_lvalue(lv);
                    return;
                }
            }
            const int32_t fold = design_uses_vcd_ && !silent_stores_ && lv.is_signal && !slot_of(lv.sig).is_array
                                   ? vcd_index_[static_cast<uint32_t>(lv.sig)]
                                   : -1;
            if (service_wait_queue(lv.sig, old.mm, new_mm, old.z, new_z, RT_TRACE_CHG_STORE, fold)) {
                return;
            }
        }
        vcd_touch_lvalue(lv);
    });
}

// Classify a store's old -> new transition per LRM 9.4.2 / Table 9-2. The edge lattice is
// 0 < x/z < 1 (x and z encode identically in the planes); posedge is any move up, negedge any
// move down. Edge is detected only on the LSB (LRM 9.4.2).
Backend::EdgeFacts Backend::emit_edge_facts(llvm::Value* old_mm,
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
Backend::EdgeFacts Backend::emit_edge_bits(llvm::Value* old_m,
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
std::optional<Backend::WideWindow> Backend::wide_window_snapshot(const LValue& lv) {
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
    w.need_any  = signal_has_bucket(lv.sig, Edge::Any);
    w.need_edge = signal_has_bucket(lv.sig, Edge::Positive) || signal_has_bucket(lv.sig, Edge::Negative);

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
        if (lv.has_z && signal_has_level_waiters(lv.sig)) {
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

void Backend::load_wide_window(WideWindow& w) {
    const auto load = [&](llvm::Value* p, uint32_t words) {
        return b_.CreateAlignedLoad(int_ty(64 * words), p, llvm::Align(8));
    };
    w.mm      = w.mm_ptr != nullptr ? load(w.mm_ptr, w.words) : nullptr;
    w.may     = w.may_ptr != nullptr ? load(w.may_ptr, w.words) : nullptr;
    w.z       = w.z_ptr != nullptr ? load(w.z_ptr, w.words) : nullptr;
    w.lsb_mm  = w.lsb_mm_ptr != nullptr ? load(w.lsb_mm_ptr, 1) : nullptr;
    w.lsb_may = w.lsb_may_ptr != nullptr ? load(w.lsb_may_ptr, 1) : nullptr;
}

void Backend::service_wide_window(const LValue& lv, const WideWindow& old) {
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
        const EdgeFacts e = emit_edge_bits(old_m, new_m, old_may, new_may,
                                           signal_has_bucket(lv.sig, Edge::Positive),
                                           signal_has_bucket(lv.sig, Edge::Negative));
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
        emit_trace_change(RT_TRACE_CHG_WINDOW, lv.sig, storage_ptr(slot_of(lv.sig)), t);
    }
    service_wake_buckets(lv.sig, f);
}

// Service a signal's wait queues after a blocking assignment (LRM 9.4.2). The three buckets are
// independent (not else-if): a 0->1 LSB transition satisfies both Any and Positive.
bool Backend::service_wait_queue(Signal       sig,
                                 llvm::Value* old_mm,
                                 llvm::Value* new_mm,
                                 llvm::Value* old_z,
                                 llvm::Value* new_z,
                                 uint32_t     path,
                                 int32_t      fold_vcd) {
    if (!signal_has_waiters(sig)) {
        return false;
    }
    const SignalSlot& slot = slot_of(sig);
    if (uniform(sig) && port_reachable(slot)) {
        // Bound storage: hand the shared bound_store_fn the LSB planes to classify.
        const PortLayout&  pl = *port_of(slot);
        llvm::Value* const x  = trace_on() ? storage_ptr(slot) : nullptr;
        if (pl.need == 0 && x == nullptr) {
            return true;
        }
        const EdgeFacts f =
          emit_edge_facts(old_mm, new_mm, slot.width, slot.four_state, old_z, new_z, false, false, true);
        if (x != nullptr) {
            TraceSeen t = trace_seen_words(old_mm, new_mm, old_z, new_z, slot.width, slot.four_state, slot.has_z);
            t.any       = f.changed;
            emit_trace_change(path, sig, x, t);
            if (pl.need == 0) {
                return true;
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
        llvm::Value* const mask = b_.CreateLoad(i32, port_elem_ptr(slot, pl.mask));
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
        llvm::SmallVector<llvm::Value*, 4> args{ port_elem_ptr(slot, 0), mask, edges };
        if (x != nullptr) {
            args.push_back(x);
        }
        b_.CreateCall(bound_store_fn(pl, slot.four_state), args);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
        return true;
    }
    const EdgeFacts   f =
      emit_edge_facts(old_mm, new_mm, slot.width, slot.four_state, old_z, new_z,
                      signal_has_bucket(sig, Edge::Positive), signal_has_bucket(sig, Edge::Negative),
                      signal_has_bucket(sig, Edge::Any));
    if (trace_on()) {
        TraceSeen t = trace_seen_words(old_mm, new_mm, old_z, new_z, slot.width, slot.four_state, slot.has_z);
        t.pos       = f.pos;
        t.neg       = f.neg;
        t.any       = f.changed;
        emit_trace_change(path, sig, storage_ptr(slot), t);
    }
    // Saved, not asserted empty: a wake this one emits may service another signal's queues.
    const std::optional<VcdFold> outer = std::exchange(vcd_fold_, std::nullopt);
    if (fold_vcd >= 0 && !uniform(sig)) {
        vcd_fold_ = VcdFold{ .sig = sig, .base = fold_vcd };
    }
    service_wake_buckets(sig, f);
    const bool taken = vcd_fold_.has_value() && vcd_fold_->taken;
    vcd_fold_        = outer;
    return taken;
}

void Backend::service_wake_buckets(Signal sig, const EdgeFacts& f) {
    const auto i     = static_cast<uint32_t>(sig);
    const bool canon = uniform(sig) && port_reachable(slot_of(sig));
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
        if (sched_state_.sta_has[i][e]) {
            service_static_queue(sig, e);
        }
        if (sched_state_.wait_dyn_gv[i][e] != nullptr) {
            service_dynamic_queue(sig, e);
        }
        if (vif_wait_[i][e]) {
            emit_event_wake_list(vif_head_ptr(sig, e), { .kind = RT_TRACE_VIF, .sig = sig, .fact = e });
        }
        fire_event_trigger(sig, e);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

void Backend::emit_bound_notify(Signal sig, const EdgeFacts& f, llvm::Value* mask) {
    assert(f.changed != nullptr && f.pos != nullptr && f.neg != nullptr && "bound storage classifies every edge");
    const SignalSlot& s  = slot_of(sig);
    const PortLayout& pl = *port_of(s);
    if ((pl.need & ~(1u << PortLayout::mask_vcd)) == 0) {
        return;
    }
    auto* const       i32   = b_.getInt32Ty();
    llvm::Value*      edges = b_.CreateOr(
      b_.CreateZExt(f.pos, i32),
      b_.CreateOr(b_.CreateShl(b_.CreateZExt(f.neg, i32), b_.getInt32(1)),
                  b_.CreateShl(b_.CreateZExt(f.changed, i32), b_.getInt32(2))));
    edges = b_.CreateOr(edges, b_.CreateOr(b_.CreateShl(edges, b_.getInt32(PortLayout::mask_dyn)),
                                           b_.CreateShl(edges, b_.getInt32(PortLayout::mask_trig))));
    if (mask == nullptr) {
        mask = b_.CreateLoad(i32, port_elem_ptr(s, pl.mask));
    }
    llvm::Value* const want = b_.CreateAnd(edges, mask);
    auto* const        fn   = b_.GetInsertBlock()->getParent();
    auto* const        body = llvm::BasicBlock::Create(ctx_, "bound.notify", fn);
    auto* const        cont = llvm::BasicBlock::Create(ctx_, "bound.cont", fn);
    b_.CreateCondBr(b_.CreateICmpNE(want, b_.getInt32(0)), body, cont);
    b_.SetInsertPoint(body);
    llvm::SmallVector<llvm::Value*, 3> args{ port_elem_ptr(s, 0), want };
    if (trace_on()) {
        args.push_back(storage_ptr(s));
    }
    b_.CreateCall(bound_notify_fn(pl), args);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

llvm::Value* Backend::port_trigger_id(Signal sig, uint32_t edge) {
    const auto family = static_cast<IdFamily>(static_cast<uint32_t>(IdFamily::TrigPos) + edge);
    return id_value(sig, family, no_id);
}

void Backend::fire_port_trigger(Signal sig, uint32_t edge) {
    if (trigger_id_.empty()) {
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

llvm::Function* Backend::bound_notify_fn(const PortLayout& pl) {
    llvm::Module* const m   = &env_->llmod;
    const auto          key = std::make_tuple(m, pl.ty, pl.need, pl.all);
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
    module_helpers_.insert(f);

    const llvm::IRBuilderBase::InsertPointGuard guard(b_);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", f));
    emit_bound_wake(pl, f->getArg(0), f->getArg(1), trace_on() ? f->getArg(2) : nullptr);
    b_.CreateRetVoid();
    return f;
}

void Backend::emit_bound_wake(const PortLayout& pl, llvm::Value* port, llvm::Value* want, llvm::Value* x) {
    auto* const ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* const i32  = b_.getInt32Ty();
    auto* const i64  = b_.getInt64Ty();
    auto* const f    = b_.GetInsertBlock()->getParent();
    const auto  elem = [&](llvm::Type* ty, uint32_t k) { return b_.CreateLoad(ty, b_.CreateStructGEP(pl.ty, port, k)); };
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
    if (!intra_trigger_edge_.empty()) {
        wake(7u << PortLayout::mask_trig, false, "moment", [&] { b_.CreateCall(RUNTIME_FN(rt_intra_moment), {}); });
    }
    for (const uint32_t e : { static_cast<uint32_t>(Edge::Any), static_cast<uint32_t>(Edge::Positive),
                              static_cast<uint32_t>(Edge::Negative) }) {
        const bool any = e == static_cast<uint32_t>(Edge::Any);
        wake(1u << (PortLayout::mask_sta + e), any, "sta", [&] {
            emit_static_scan_rt(elem(ptr, pl.sta[e]), { .kind = RT_TRACE_STATIC, .fact = e, .obj = x });
        });
        wake(1u << (PortLayout::mask_dyn + e), any, "dyn", [&] {
            emit_dynamic_scan_rt(
              elem(ptr, pl.dyn[e].base), elem(ptr, pl.dyn[e].len), { .kind = RT_TRACE_DYNAMIC, .fact = e, .obj = x });
        });
        if (!trigger_id_.empty()) {
            wake(1u << (PortLayout::mask_trig + e), any, "trig", [&] {
                emit_trigger_fire(elem(i32, pl.id[static_cast<uint32_t>(IdFamily::TrigPos) + e]));
            });
        }
    }
}

llvm::Function* Backend::bound_store_fn(const PortLayout& pl, bool four) {
    llvm::Module* const m   = &env_->llmod;
    const auto          key = std::make_tuple(m, pl.ty, four, pl.need, pl.all);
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
    module_helpers_.insert(f);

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
    edges = b_.CreateOr(edges, b_.CreateOr(b_.CreateShl(edges, PortLayout::mask_dyn),
                                           b_.CreateShl(edges, PortLayout::mask_trig)));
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
                              (1u << (PortLayout::mask_trig + static_cast<uint32_t>(Edge::Any)));
    const uint32_t vcd_bit  = 1u << PortLayout::mask_vcd;
    if ((pl.all & any_bits) != 0) {
        emit_bound_wake(pl, port, want, x);
    } else if ((pl.need & ~vcd_bit) != 0) {
        when(b_.CreateICmpNE(want, b_.getInt32(0)), "wake", [&] { emit_bound_wake(pl, port, want, x); });
    }
    if (pl.vcd != no_port_elem && (pl.need & vcd_bit) != 0) {
        const auto touch = [&] {
            emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch), [&] {
                return llvm::SmallVector<llvm::Value*, 2>{ b_.CreateLoad(i32,
                                                                         b_.CreateStructGEP(pl.ty, port, pl.vcd)) };
            });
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
void Backend::service_change_notify(const LValue& lv,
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

// Start a release moment when a change satisfies an edge that some `<= @(...)` control lists.
// Records commit in statement execution order, not in the order Any/Pos/Neg buckets are scanned.
void Backend::emit_release_moment(Signal sig, const EdgeFacts& f, bool canon) {
    if (intra_trigger_edge_.empty()) {
        return;
    }
    const auto&  listed = intra_trigger_edge_[static_cast<uint32_t>(sig)];
    llvm::Value* hit    = nullptr;
    const auto   add    = [&](Edge e, llvm::Value* fact) {
        if (fact == nullptr) {
            return;
        }
        if (canon) {
            fact = b_.CreateAnd(
              fact, b_.CreateICmpNE(port_trigger_id(sig, static_cast<uint32_t>(e)), b_.getInt32(no_id)));
        } else if (!listed[static_cast<uint32_t>(e)]) {
            return;
        }
        hit = hit != nullptr ? b_.CreateOr(hit, fact) : fact;
    };
    add(Edge::Any, f.changed);
    add(Edge::Positive, f.pos);
    add(Edge::Negative, f.neg);
    if (hit == nullptr) {
        return;
    }
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* body = llvm::BasicBlock::Create(ctx_, "moment.body", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "moment.cont", fn);
    b_.CreateCondBr(hit, body, cont);
    b_.SetInsertPoint(body);
    b_.CreateCall(RUNTIME_FN(rt_intra_moment), {});
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

void Backend::fire_event_trigger(Signal sig, uint32_t edge) {
    if (trigger_id(sig, edge) < 0) {
        return;
    }
    emit_trigger_fire(trigger_id_value(sig, edge));
}

void Backend::emit_trigger_fire(llvm::Value* trig_id) {
    b_.CreateCall(RUNTIME_FN(rt_intra_event_fire), { trig_id });
    // Detached `->> @(x) e` subscriptions are pended, not fired (LRM 15.5.1).
    if (!design_uses_detached_events_) {
        return;
    }
    auto* i32  = b_.getInt32Ty();
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* head = llvm::BasicBlock::Create(ctx_, "evdet.head", fn);
    auto* body = llvm::BasicBlock::Create(ctx_, "evdet.body", fn);
    auto* done = llvm::BasicBlock::Create(ctx_, "evdet.done", fn);
    llvm::Value* n     = b_.CreateCall(RUNTIME_FN(rt_event_detach_fire), { trig_id });
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(head);
    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(i32, 2);
    idx->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, n), body, done);
    b_.SetInsertPoint(body);
    emit_event_pend_guarded(b_.CreateCall(RUNTIME_FN(rt_event_detach_ready), { idx }));
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);
}

llvm::Value* Backend::wait_base(WaitPart part, Signal sig, uint32_t edge) {
    const auto        i = static_cast<uint32_t>(sig);
    const SignalSlot& s = slots_[i];
    if (port_reachable(s)) {
        const PortLayout& pl   = *port_of(s);
        const uint32_t    elem = part == WaitPart::Dynamic ? pl.dyn[edge].base : pl.dyn[edge].len;
        return b_.CreateLoad(llvm::PointerType::getUnqual(ctx_), port_elem_ptr(s, elem));
    }
    if (s.anchor != SignalSlot::no_anchor) {
        taint("names a wait bucket of one instance");
    }
    return sym(part == WaitPart::Dynamic ? sched_state_.wait_dyn_gv[i][edge] : sched_state_.wait_dyn_len_gv[i][edge]);
}

llvm::Value* Backend::static_list_ptr(Signal sig, uint32_t edge) {
    const auto        i = static_cast<uint32_t>(sig);
    const SignalSlot& s = slots_[i];
    if (port_reachable(s)) {
        return b_.CreateLoad(llvm::PointerType::getUnqual(ctx_), port_elem_ptr(s, port_of(s)->sta[edge]));
    }
    if (s.anchor != SignalSlot::no_anchor) {
        taint("names a static waiter list of one instance");
    }
    return llvm::ConstantExpr::getInBoundsGetElementPtr(sched_state_.sta_table_gv->getValueType(), sym(sched_state_.sta_table_gv),
                                                        llvm::ArrayRef<llvm::Constant*>{
                                                          b_.getInt32(0), b_.getInt32(sched_state_.sta_list[i][edge]) });
}

// Static list scan: each store site holds one call to the shared scan function, which reads
// the count and trigger bits from the list's header.
void Backend::service_static_queue(Signal sig, uint32_t edge) {
    const SignalSlot&                  s    = slots_[static_cast<uint32_t>(sig)];
    llvm::Value* const                 list = static_list_ptr(sig, edge);
    llvm::SmallVector<llvm::Value*, 4> args{ list };
    bool                               vcd = false;
    if (port_reachable(s)) {
        vcd = vcd_fold_.has_value() && vcd_fold_->sig == sig && edge == static_cast<uint32_t>(Edge::Any);
        if (vcd) {
            args.push_back(vcd_index_value(sig, vcd_fold_->base));
            vcd_fold_->taken = true;
        }
    }
    if (trace_on()) {
        // The storage the writer reaches, as the waiter's list names it.
        args.push_back(storage_ptr(slot_of(sig)));
    }
    llvm::Function* const scan = static_scan_fn(vcd, edge);
    if (!uniform(sig) || !port_reachable(s)) {
        b_.CreateCall(scan, args);
        return;
    }
    // Bound storage has every list in its port, most of them empty in a given
    // instance: one that is names the empty list at the table's start, so the
    // call is skipped without reading the table.
    auto* const fn   = b_.GetInsertBlock()->getParent();
    auto* const body = llvm::BasicBlock::Create(ctx_, "nsta.call", fn);
    auto* const cont = llvm::BasicBlock::Create(ctx_, "nsta.skip", fn);
    b_.CreateCondBr(b_.CreateICmpNE(list, sym(sched_state_.sta_table_gv)), body, cont);
    b_.SetInsertPoint(body);
    b_.CreateCall(scan, args);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

void Backend::service_dynamic_queue(Signal sig, uint32_t edge) {
    emit_dynamic_scan_rt(wait_base(WaitPart::Dynamic, sig, edge), wait_base(WaitPart::DynamicLen, sig, edge),
                         { .kind = RT_TRACE_DYNAMIC, .sig = sig, .fact = edge });
}

// The design's one thunk for `->> #d e`. On timer expiry, pends the event for the NBA region
// (LRM 15.5.1). Defined in root and reached through sym() to avoid cross-module global references.
llvm::Function* Backend::event_delay_thunk() {
    if (decls_.event_delay_thunk == nullptr) {
        InRoot in_root(*this);
        build_event_delay_thunk();
    }
    return sym(decls_.event_delay_thunk);
}

void Backend::build_event_delay_thunk() {
    auto*             ptr  = raw_ptr_ty();
    auto*             fnty = llvm::FunctionType::get(b_.getVoidTy(), { ptr, ptr }, false);
    llvm::IRBuilder<> save(ctx_);
    auto*             saved_bb = b_.GetInsertBlock();
    auto              saved_pt = b_.GetInsertPoint();
    decls_.event_delay_thunk =
      llvm::Function::Create(fnty, llvm::Function::InternalLinkage, "clotho.ev_delay", env_->llmod);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", decls_.event_delay_thunk));
    emit_event_pend_guarded(b_.CreateCall(RUNTIME_FN(rt_event_timer_take), { decls_.event_delay_thunk->getArg(0) }));
    b_.CreateRetVoid();
    if (saved_bb != nullptr) {
        b_.SetInsertPoint(saved_bb, saved_pt);
    }
}

// Link an event object onto the NBA pending chain (LRM 15.5.1) unless already on it.
// `next_pend` doubles as the on-chain marker: linked stores the next pointer, unlinked stores null.
void Backend::emit_event_pend_guarded(llvm::Value* handle) {
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* pend = llvm::BasicBlock::Create(ctx_, "evpend.live", fn);
    auto* skip = llvm::BasicBlock::Create(ctx_, "evpend.null", fn);
    b_.CreateCondBr(b_.CreateICmpNE(handle, b_.getInt64(0)), pend, skip);
    b_.SetInsertPoint(pend);
    emit_event_pend(event_obj_live(handle));
    b_.CreateBr(skip);
    b_.SetInsertPoint(skip);
}

void Backend::emit_event_pend(llvm::Value* obj) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* link = llvm::BasicBlock::Create(ctx_, "evpend.link", fn);
    auto* done = llvm::BasicBlock::Create(ctx_, "evpend.done", fn);

    llvm::Value* pendp = event_field(obj, kEventPending);
    b_.CreateCondBr(b_.CreateICmpEQ(b_.CreateLoad(b_.getInt8Ty(), pendp), b_.getInt8(0)), link, done);

    b_.SetInsertPoint(link);
    b_.CreateStore(b_.getInt8(1), pendp);
    llvm::Value* headp = sym(sched_state_.event_pend_head_gv);
    b_.CreateStore(b_.CreateLoad(ptr, headp), event_field(obj, kEventNextPend));
    b_.CreateStore(obj, headp);
    emit_trace_pend(obj);
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
    (void)null;
}

// Drain the NBA pending chain: fire each `->> e` staged this instant in statement order
// (LRM 15.5.1). The chain links newest first, so it is reversed before the walk.
// before the walk. Reads `next` before firing, because a waiter woken by the fire may
// itself `->>` another event -- that link goes onto the (now empty) head and is drained
// by the NBA region's next pass, which is the deferral LRM 15.5.1 asks for.
void Backend::emit_event_pend_drain(llvm::Value* wheel) {
    auto* ptr   = llvm::PointerType::getUnqual(ctx_);
    auto* null  = llvm::ConstantPointerNull::get(ptr);
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* flip  = llvm::BasicBlock::Create(ctx_, "evpend.flip", fn);
    auto* relnk = llvm::BasicBlock::Create(ctx_, "evpend.relink", fn);
    auto* head  = llvm::BasicBlock::Create(ctx_, "evpend.walk", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "evpend.fire", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "evpend.drained", fn);

    llvm::Value* headp  = sym(sched_state_.event_pend_head_gv);
    llvm::Value* newest = b_.CreateLoad(ptr, headp);
    b_.CreateStore(null, headp);
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(flip);

    b_.SetInsertPoint(flip);
    llvm::PHINode* cur          = b_.CreatePHI(ptr, 2);
    llvm::PHINode* oldest_first = b_.CreatePHI(ptr, 2);
    cur->addIncoming(newest, entry);
    oldest_first->addIncoming(null, entry);
    b_.CreateCondBr(b_.CreateICmpNE(cur, null), relnk, head);

    b_.SetInsertPoint(relnk);
    llvm::Value* older = b_.CreateLoad(ptr, event_field(cur, kEventNextPend));
    b_.CreateStore(oldest_first, event_field(cur, kEventNextPend));
    cur->addIncoming(older, relnk);
    oldest_first->addIncoming(cur, relnk);
    b_.CreateBr(flip);

    b_.SetInsertPoint(head);
    llvm::PHINode* n = b_.CreatePHI(ptr, 2);
    n->addIncoming(oldest_first, flip);
    b_.CreateCondBr(b_.CreateICmpNE(n, null), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* next = b_.CreateLoad(ptr, event_field(n, kEventNextPend));
    b_.CreateStore(null, event_field(n, kEventNextPend));
    b_.CreateStore(b_.getInt8(0), event_field(n, kEventPending));
    emit_event_fire(n, wheel, RT_TRACE_TRIGGER_NB);
    n->addIncoming(next, b_.GetInsertBlock());
    b_.CreateBr(head);

    b_.SetInsertPoint(done);
}

// Stamp the event object's trigger time and wake every waiter on its list.
void Backend::emit_event_fire(llvm::Value* obj, llvm::Value* wheel, uint32_t trigger) {
    emit_trace_trigger(obj, trigger);
    b_.CreateStore(b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel }), event_field(obj, kEventTrig));
    vcd_touch_event_obj(obj);
    emit_event_wake_list(obj, { .kind = RT_TRACE_EVENT, .obj = obj });
    // A `@`/`wait` on an event property (LRM 9.4.2) re-evaluates on every trigger.
    if (const ChangeNotify* cn = mod_.change_notify(mod_.pool.event_type, 0);
        cn != nullptr && cn->shared != kNoNotify) {
        llvm::Value* any = event_obj_live(b_.CreateLoad(b_.getInt64Ty(), chg_shared_slot(cn->shared)));
        emit_event_wake_list(any, { .kind = RT_TRACE_EVENT, .obj = any });
    }
    // Fire the trigger id for `<= @e` / `->> @(e)` controls registered on this object.
    if (!design_uses_event_triggers_) {
        return;
    }
    auto*        fn   = b_.GetInsertBlock()->getParent();
    auto*        ctrl = llvm::BasicBlock::Create(ctx_, "ev.control", fn);
    auto*        done = llvm::BasicBlock::Create(ctx_, "ev.fired", fn);
    llvm::Value* id   = b_.CreateLoad(b_.getInt32Ty(), event_field(obj, kEventTrigId));
    b_.CreateCondBr(b_.CreateICmpNE(id, b_.getInt32(0)), ctrl, done);
    b_.SetInsertPoint(ctrl);
    // One occurrence of the event is one release moment for the records it matures.
    if (design_uses_intra_event_objs_) {
        b_.CreateCall(RUNTIME_FN(rt_intra_moment), {});
    }
    emit_trigger_fire(b_.CreateOr(id, b_.getInt32(RT_TRIG_EVENT)));
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
}

// Skip the fire for a null handle (LRM 15.5.5): `null.triggered` must stay 0.
void Backend::emit_event_fire_guarded(llvm::Value* handle, llvm::Value* wheel, uint32_t trigger) {
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* fire = llvm::BasicBlock::Create(ctx_, "ev.fire", fn);
    auto* skip = llvm::BasicBlock::Create(ctx_, "ev.null", fn);
    b_.CreateCondBr(b_.CreateICmpNE(handle, b_.getInt64(0)), fire, skip);
    b_.SetInsertPoint(fire);
    emit_event_fire(event_obj_live(handle), wheel, trigger);
    b_.CreateBr(skip);
    b_.SetInsertPoint(skip);
}

// Wake every waiter on an event object's list. A trigger has no edge facts so every waiter is
// woken unconditionally. `next` is read before the wake because a woken activation unlinks its
// own node. The scheduled flag is the one-wake-per-process token; one-shot nodes unlink on resume.
void Backend::emit_event_wake_list(llvm::Value* obj, const TraceCause& why, llvm::Value* skip_flag) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = event_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    auto* head = llvm::BasicBlock::Create(ctx_, "ev.walk", fn);
    auto* body = llvm::BasicBlock::Create(ctx_, "ev.node", fn);
    auto* wake = llvm::BasicBlock::Create(ctx_, "ev.wake", fn);
    auto* step = llvm::BasicBlock::Create(ctx_, "ev.next", fn);
    auto* done = llvm::BasicBlock::Create(ctx_, "ev.done", fn);

    llvm::Value* first = b_.CreateLoad(ptr, event_field(obj, kEventWaiters));
    auto*        entry = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    llvm::PHINode* n = b_.CreatePHI(ptr, 2);
    n->addIncoming(first, entry);
    b_.CreateCondBr(b_.CreateICmpNE(n, null), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* next = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, n, kNodeNext));
    llvm::Value* hdl  = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, n, kNodeHandle));
    llvm::Value* flag = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, n, kNodeFlag));
    llvm::Value* armed = b_.CreateICmpEQ(b_.CreateLoad(sched_word_ty(), flag), b_.getInt64(0));
    if (skip_flag != nullptr) {
        armed = b_.CreateAnd(armed, b_.CreateICmpNE(flag, skip_flag));
    }
    b_.CreateCondBr(armed, wake, step);

    b_.SetInsertPoint(wake);
    emit_wake_push(b_, hdl, why);
    b_.CreateStore(b_.getInt64(1), flag);
    b_.CreateBr(step);

    b_.SetInsertPoint(step);
    b_.CreateBr(head);
    n->addIncoming(next, step);

    b_.SetInsertPoint(done);
}

// Link `node` at the front of `obj`'s waiter list. Wake order is unspecified (LRM 4.7). For a
// parked waiter, the recorded owner keeps the object alive when no variable names it.
void Backend::emit_event_link(llvm::Value* obj,
                              llvm::Value* node,
                              llvm::Value* handle,
                              llvm::Value* flag,
                              bool         record_owner) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = event_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    b_.CreateStore(handle, b_.CreateStructGEP(nty, node, kNodeHandle));
    b_.CreateStore(flag, b_.CreateStructGEP(nty, node, kNodeFlag));
    if (record_owner) {
        b_.CreateStore(obj, b_.CreateStructGEP(nty, node, kNodeOwner));
    }
    llvm::Value* headp = event_field(obj, kEventWaiters);
    llvm::Value* old   = b_.CreateLoad(ptr, headp);
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kNodePrev));
    b_.CreateStore(old, b_.CreateStructGEP(nty, node, kNodeNext));

    auto* fix  = llvm::BasicBlock::Create(ctx_, "ev.link.fix", fn);
    auto* tail = llvm::BasicBlock::Create(ctx_, "ev.link.done", fn);
    b_.CreateCondBr(b_.CreateICmpNE(old, null), fix, tail);
    b_.SetInsertPoint(fix);
    b_.CreateStore(node, b_.CreateStructGEP(nty, old, kNodePrev));
    b_.CreateBr(tail);
    b_.SetInsertPoint(tail);
    b_.CreateStore(node, headp);
}

// Unlink `node` from the waiter list it is on, and null its links. The object is read back from
// the node: the variable may name another object by now.
void Backend::emit_event_unlink(llvm::Value* node) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = event_node_ty();
    llvm::Value* obj = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kNodeOwner));
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    llvm::Value* prev = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kNodePrev));
    llvm::Value* next = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kNodeNext));

    auto* has_prev = llvm::BasicBlock::Create(ctx_, "ev.unlink.prev", fn);
    auto* no_prev  = llvm::BasicBlock::Create(ctx_, "ev.unlink.head", fn);
    auto* mid      = llvm::BasicBlock::Create(ctx_, "ev.unlink.mid", fn);
    auto* has_next = llvm::BasicBlock::Create(ctx_, "ev.unlink.next", fn);
    auto* tail     = llvm::BasicBlock::Create(ctx_, "ev.unlink.done", fn);

    b_.CreateCondBr(b_.CreateICmpNE(prev, null), has_prev, no_prev);
    b_.SetInsertPoint(has_prev);
    b_.CreateStore(next, b_.CreateStructGEP(nty, prev, kNodeNext));
    b_.CreateBr(mid);
    b_.SetInsertPoint(no_prev);
    b_.CreateStore(next, event_field(obj, kEventWaiters));
    b_.CreateBr(mid);

    b_.SetInsertPoint(mid);
    b_.CreateCondBr(b_.CreateICmpNE(next, null), has_next, tail);
    b_.SetInsertPoint(has_next);
    b_.CreateStore(prev, b_.CreateStructGEP(nty, next, kNodePrev));
    b_.CreateBr(tail);

    b_.SetInsertPoint(tail);
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kNodeNext));
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kNodePrev));
}

// Lower `e.triggered` (LRM 15.5.3): 1 iff the last trigger tick equals the current tick.
Plane Backend::lower_event_triggered(llvm::Value* obj) {
    llvm::Value* stamp = b_.CreateLoad(b_.getInt64Ty(), event_field(obj, kEventTrig));
    llvm::Value* now   = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    return two_val(b_.CreateICmpEQ(stamp, now));
}

// Compact this coroutine's entry out of one dynamic bucket on resume. Comparison uses the
// PARKED form of the handle, matching what emit_dynamic_register wrote.
void Backend::emit_dynamic_remove(Signal sig, uint32_t edge) {
    llvm::Value*      q      = wait_base(WaitPart::Dynamic, sig, edge);
    llvm::Value*      len_gv = wait_base(WaitPart::DynamicLen, sig, edge);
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
    llvm::Value* mine = b_.CreateICmpEQ(h, parked_handle(b_, hdl_));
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
void Backend::emit_static_scan_rt(llvm::Value* list, const TraceCause& why) {
    auto*              ptr     = llvm::PointerType::getUnqual(ctx_);
    auto*              i32     = b_.getInt32Ty();
    auto*              ety     = sta_word_ty();
    auto*              word    = sched_word_ty();
    auto* slot_ty = wake_ty();
    auto*              fn      = b_.GetInsertBlock()->getParent();
    auto*              body    = llvm::BasicBlock::Create(ctx_, "nsta.body", fn);
    auto*              wake    = llvm::BasicBlock::Create(ctx_, "nsta.wake", fn);
    auto*              cont    = llvm::BasicBlock::Create(ctx_, "nsta.cont", fn);
    auto*              done    = llvm::BasicBlock::Create(ctx_, "nsta.done", fn);
    llvm::Value* const count   = b_.CreateZExtOrTrunc(b_.CreateLoad(ety, list), i32);
    llvm::Value* const first   = b_.CreateConstInBoundsGEP1_32(ety, list, kListHeader);
    llvm::Value* const slots = sym(sched_state_.wake_gv);
    auto*              entry = b_.GetInsertBlock();
    b_.CreateCondBr(b_.CreateICmpNE(count, b_.getInt32(0)), body, done);

    b_.SetInsertPoint(body);
    auto* cur  = b_.CreatePHI(ptr, 2);
    auto* left = b_.CreatePHI(i32, 2);
    cur->addIncoming(first, entry);
    left->addIncoming(count, entry);
    llvm::Value* const sub = b_.CreateLoad(ety, cur);
    llvm::Value* const index =
      triggers_ ? b_.CreateAnd(sub, b_.getInt64(0xffffffffu)) : b_.CreateZExt(sub, b_.getInt64Ty());
    llvm::Value* const trigger = triggers_ ? b_.CreateLShr(sub, b_.getInt64(32)) : nullptr;
    llvm::Value* const slot    = b_.CreateInBoundsGEP(slot_ty, slots, index);
    llvm::Value* const fptr    = b_.CreateStructGEP(slot_ty, slot, 0);
    llvm::Value* const old     = b_.CreateLoad(word, fptr);
    auto* const        queued  = b_.CreateICmpNE(old, b_.getInt64(0));
    llvm::BasicBlock*  bits    = cont;
    if (triggers_) {
        bits = llvm::BasicBlock::Create(ctx_, "nsta.bits", fn);
    }
    b_.CreateCondBr(queued, bits, wake);
    b_.SetInsertPoint(wake);
    b_.CreateStore(triggers_ ? b_.CreateOr(trigger, b_.getInt64(1)) : b_.getInt64(1), fptr);
    emit_wake_push(b_, b_.CreateLoad(ptr, b_.CreateStructGEP(slot_ty, slot, 1)), why);
    b_.CreateBr(cont);
    if (triggers_) {
        b_.SetInsertPoint(bits);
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

llvm::IntegerType* Backend::sta_word_ty() {
    return triggers_ ? b_.getInt64Ty() : b_.getInt32Ty();
}

namespace {

llvm::Function* shared_fn(llvm::Module& m, llvm::FunctionType* ty, const std::string& name) {
    auto* const f = llvm::Function::Create(ty, llvm::Function::InternalLinkage, name, m);
    f->addFnAttr(llvm::Attribute::NoInline);
    f->addFnAttr(llvm::Attribute::NoUnwind);
    return f;
}

} // namespace

llvm::Function* Backend::static_scan_fn(bool vcd, uint32_t edge) {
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
    module_helpers_.insert(f);

    const llvm::IRBuilderBase::InsertPointGuard guard(b_);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", f));
    TraceCause why{ .kind = RT_TRACE_STATIC, .fact = edge };
    if (traced) {
        why.obj = f->getArg(f->arg_size() - 1);
    }
    emit_static_scan_rt(f->getArg(0), why);
    if (vcd) {
        llvm::Value* const idx = f->getArg(1);
        emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch), [&] { return llvm::SmallVector<llvm::Value*, 2>{ idx }; });
    }
    b_.CreateRetVoid();
    return f;
}

void Backend::emit_dynamic_scan_rt(llvm::Value* base, llvm::Value* lenptr, const TraceCause& why) {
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

void Backend::service_any_waiters(Signal sig) {
    const auto i = static_cast<uint32_t>(sig);
    const auto e = static_cast<uint32_t>(Edge::Any);
    if (trace_on()) {
        TraceSeen t;
        t.level = true;
        emit_trace_change(RT_TRACE_CHG_LEVEL, sig, storage_ptr(slot_of(sig)), t);
    }
    if (sched_state_.sta_has[i][e]) {
        service_static_queue(sig, e);
    }
    if (sched_state_.wait_dyn_gv[i][e] != nullptr) {
        service_dynamic_queue(sig, e);
    }
}

// Frame-resident waiter node for the k-th event of an intra-body wait, allocated next to
// coro_begin_ so it spills into the coroutine frame. Shared by index across wait sites:
// at most one site's nodes are live per activation.
llvm::Value* Backend::event_wait_node(uint32_t k) {
    auto* owner      = coro_begin_->getFunction();
    auto [it, fresh] = event_wait_nodes_.try_emplace(k, nullptr);
    if (fresh || llvm::cast<llvm::Instruction>(it->second)->getFunction() != owner) {
        llvm::IRBuilder<> ab(coro_begin_->getParent(), std::next(coro_begin_->getIterator()));
        it->second = ab.CreateAlloca(event_node_ty(), nullptr, "event_wait_node");
    }
    return it->second;
}

// Wake thunk for a `ref` formal: called after each write through the formal (LRM 9.4.2,
// 13.5.2). Does not set the comb-group change flag: a tracked signal already has waiters.
llvm::Function* Backend::emit_ref_wake_thunk(const LValueInfo& lv) {
    auto*                          ptr = llvm::PointerType::getUnqual(ctx_);
    auto*                          i1  = b_.getInt1Ty();
    const std::vector<llvm::Type*> pt{ ptr, i1, i1, i1 };
    const std::string name = fn_->getName().str() + ".refwake" + std::to_string(ref_wake_seq_[fn_]++);
    auto*             th   = llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), pt, false),
                                                    llvm::Function::InternalLinkage, name, env_->llmod);

    llvm::IRBuilderBase::InsertPoint saved_ip     = b_.saveIP();
    llvm::Function* const            saved_fn     = fn_;
    llvm::Value* const               saved_state  = state_;
    const uint32_t                   saved_anchor = own_anchor_;
    llvm::Value* const               saved_ctx    = own_ctx_;
    llvm::Value* const               saved_ovr    = ctx_override_;
    const uint32_t                   saved_ovr_a  = ctx_override_anchor_;
    const bool                       saved_silent = silent_stores_;
    fn_                  = th;
    state_               = sym(state_global_);
    ctx_override_        = nullptr;
    ctx_override_anchor_ = SignalSlot::no_anchor;
    silent_stores_       = false;
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", th));
    llvm::Value* ctx_arg = th->getArg(0);
    if (lv.chg != nullptr || lv.vif_ctx != nullptr || saved_ctx == nullptr) {
        own_anchor_ = SignalSlot::no_anchor;
        own_ctx_    = nullptr;
    } else {
        own_ctx_ = ctx_arg;
    }
    {
        CtxOverride ov(*this, lv.vif_ctx != nullptr ? ctx_arg : nullptr, lvalue_ctx_anchor(lv));
        llvm::Value* const changed = th->getArg(1);
        llvm::Value* const pos     = th->getArg(2);
        llvm::Value* const neg     = th->getArg(3);
        if (lv.chg != nullptr) {
            LValueInfo li;
            li.chg         = lv.chg;
            li.chg_body    = ctx_arg;
            li.chg_body_ty = lv.chg_body_ty;
            const std::array<std::pair<Edge, llvm::Value*>, 3> notifiers = {
                std::make_pair(Edge::Any, changed),
                std::make_pair(Edge::Positive, pos),
                std::make_pair(Edge::Negative, neg),
            };
            for (const auto& [edge, fact] : notifiers) {
                if (!lv.chg->wants(edge)) {
                    continue;
                }
                auto* body = llvm::BasicBlock::Create(ctx_, "chg.body", th);
                auto* cont = llvm::BasicBlock::Create(ctx_, "chg.cont", th);
                b_.CreateCondBr(fact, body, cont);
                b_.SetInsertPoint(body);
                fire_prop_notifier(li, edge);
                b_.CreateBr(cont);
                b_.SetInsertPoint(cont);
            }
        } else {
            const Signal sig = lv.is_signal ? lv.sig : lv.mut_sig;
            EdgeFacts    f;
            f.changed = signal_has_bucket(sig, Edge::Any) ? changed : nullptr;
            f.pos     = signal_has_bucket(sig, Edge::Positive) ? pos : nullptr;
            f.neg     = signal_has_bucket(sig, Edge::Negative) ? neg : nullptr;
            if (trace_on()) {
                TraceSeen t;
                t.pos = f.pos;
                t.neg = f.neg;
                t.any = f.changed;
                emit_trace_change(RT_TRACE_CHG_REF, sig, storage_ptr(slot_of(sig)), t);
            }
            service_wake_buckets(sig, f);
            if (slot_of(sig).is_array) {
                vcd_touch_array(sig);
            } else {
                vcd_touch_signal(sig);
            }
        }
        b_.CreateRetVoid();
    }
    silent_stores_       = saved_silent;
    ctx_override_anchor_ = saved_ovr_a;
    ctx_override_        = saved_ovr;
    own_ctx_             = saved_ctx;
    own_anchor_          = saved_anchor;
    state_               = saved_state;
    fn_                  = saved_fn;
    b_.restoreIP(saved_ip);

    return th;
}

void Backend::emit_ref_wake_call(llvm::Value* fn, llvm::Value* ctx, llvm::Value* changed, llvm::Value* pos,
                                 llvm::Value* neg) {
    auto* f    = b_.GetInsertBlock()->getParent();
    auto* call = llvm::BasicBlock::Create(ctx_, "refwake.call", f);
    auto* cont = llvm::BasicBlock::Create(ctx_, "refwake.cont", f);
    b_.CreateCondBr(b_.CreateIsNotNull(fn), call, cont);
    b_.SetInsertPoint(call);
    auto* i1  = b_.getInt1Ty();
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    b_.CreateCall(llvm::FunctionType::get(b_.getVoidTy(), { ptr, i1, i1, i1 }, false), fn,
                  { ctx, changed, pos, neg });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

bool Backend::push_ref_wake(std::vector<llvm::Value*>& argv, const Guarded& lv, Ref) {
    if (!design_ref_wake_) {
        return false;
    }
    auto* null = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    if (lv.ref_wake_fn != nullptr) {
        argv.push_back(lv.ref_wake_fn);
        argv.push_back(lv.ref_wake_ctx);
        return true;
    }
    const auto wakes     = [&](Signal s) { return signal_has_waiters(s) || signal_dumped(s); };
    const bool by_signal = (lv.is_signal && wakes(lv.sig)) || (!lv.is_signal && lv.mut_sig_valid && wakes(lv.mut_sig));
    if (silent_stores_ || lv.is_assoc || (lv.chg == nullptr && !by_signal)) {
        argv.push_back(null);
        argv.push_back(null);
        return false;
    }
    llvm::Function* th  = emit_ref_wake_thunk(lv);
    llvm::Value*    ctx = lv.chg != nullptr       ? lv.chg_body
                          : lv.vif_ctx != nullptr ? lv.vif_ctx
                          : own_ctx_ != nullptr   ? own_ctx_
                                                  : static_cast<llvm::Value*>(null);
    argv.push_back(th);
    argv.push_back(ctx);
    return true;
}

} // namespace clotho::ir::backend
