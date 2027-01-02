#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// Lower a #delay. Zero goes to the inactive queue; reactive code uses the re-inactive batch
// (LRM 4.4.2.7) so a yield returns to Reactive (LRM 4.4.2.6). Nonzero goes to a wheel timer.
// A compile-time constant emits only the taken path.
void BodyEmitter::lower_delay(Index amount) {
    llvm::Value* ticks = cast(must_of(amount), 64, false);

    auto* zero  = llvm::BasicBlock::Create(ctx_, "delay.zero", fn_);
    auto* timer = llvm::BasicBlock::Create(ctx_, "delay.timer", fn_);
    auto* susp  = llvm::BasicBlock::Create(ctx_, "delay.susp", fn_);
    b_.CreateCondBr(b_.CreateICmpEQ(ticks, b_.getInt64(0)), zero, timer);

    b_.SetInsertPoint(zero);
    emit_zero_delay_push(b_, coro().handle);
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
void BodyEmitter::emit_delay_timer(llvm::Value* ticks) {
    auto*        aw_ty = design_.awaiter_ty();
    auto*        slot  = awaiter();
    llvm::Value* aw    = slot;
    if (design_.park_claim_wanted()) {
        const uint64_t size = env_->llmod.getDataLayout().getTypeAllocSize(aw_ty);
        aw                  = b_.CreateCall(RUNTIME_FN(rt_alloc), { b_.getInt64(size) });
        b_.CreateStore(slot, b_.CreateStructGEP(aw_ty, aw, DesignEmitter::kParkSlot));
        b_.CreateStore(b_.getInt32(0), b_.CreateStructGEP(aw_ty, aw, DesignEmitter::kParkState));
        b_.CreateStore(aw, slot);
        if (sched_ptr_ != nullptr) {
            b_.CreateStore(b_.getInt64(1), sched_ptr_);
        }
    }
    b_.CreateStore(parked_handle(b_, coro().handle), b_.CreateStructGEP(aw_ty, aw, DesignEmitter::kParkHandle));
    b_.CreateCall(RUNTIME_FN(rt_wheel_schedule_rel), { wheel_, aw, ticks, design_.enqueue_trampoline() });
}

void BodyEmitter::emit_wait_suspend(const TracePark& park) {
    emit_suspend("coro.wait_resume", park);
}

// Register on every listed (signal, edge)'s dynamic queue, arm the scheduled flag, then suspend.
//
// Flag arming: a waker reads the flag before pushing, so it must be 0 before suspending. A
// statically subscribed body must not park here: its static entry reads the same flag and would
// spuriously wake it at this park.
//
// Multi-signal eager removal: on resume the firing bucket is cleared but others still hold the
// stale entry; without removal they would spuriously wake and overflow in a loop.
void BodyEmitter::lower_wait(ExtraIndex info) {
    lower_wait_edges(ir_->wait_edges(info));
}

void BodyEmitter::lower_wait_edges(std::span<const WaitEdge> events, const SourceText* where) {
    uint32_t ev_k = 0;
    for (const WaitEdge& e : events) {
        if (e.inst != kNoWaitHandle) {
            llvm::Value* node = event_wait_node(ev_k++);
            emit_where_bound(e, [&] {
                llvm::Value* ctx = b_.CreateIntToPtr(must_of(e.inst), raw_ptr_ty());
                CtxOverride  ov(*this, ctx, design_.slot_of(e.signal).anchor);
                emit_event_link(vif_head_ptr(e.signal, e.edge), node, parked_handle(b_, coro().handle), sched_ptr_);
            });
        } else if (e.handle != kNoWaitHandle) {
            emit_event_link(
              event_obj_of(must_of(e.handle)), event_wait_node(ev_k++), parked_handle(b_, coro().handle), sched_ptr_);
        } else if (mod_.signal(e.signal).is_event) {
            // Resolve the variable's CURRENT handle: after `a = b`, `@(a)` must
            // park on b's object (LRM 15.5.5).
            emit_event_link(
              event_obj_for(e.signal), event_wait_node(ev_k++), parked_handle(b_, coro().handle), sched_ptr_);
        } else {
            emit_dynamic_register(e.signal, e.edge);
        }
    }
    emit_arm_wake_word(); // ready to be woken
    emit_wait_suspend({ .kind = RT_TRACE_CTL_EVENT, .edges = events, .where = where }); // park until any event fires
    // A remote `disable` does not clear the bucket, so with one in the design a single-signal
    // wait must compact itself out too. An event node is always unlinked: firing does not clear
    // the list (each waiter owns its node).
    const bool remove_sigs = events.size() > 1 || design_.park_claim_wanted();
    ev_k                   = 0;
    for (const WaitEdge& e : events) {
        if (e.inst != kNoWaitHandle) {
            // The head is read back from the node, like an event's: the handle
            // may have been retargeted while we were parked. A null handle linked
            // nothing, and the value tested is the one tested at the link.
            llvm::Value* node = event_wait_node(ev_k++);
            emit_where_bound(e, [&] { emit_event_unlink(node); });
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

void BodyEmitter::emit_where_bound(const WaitEdge& e, llvm::function_ref<void()> body) {
    if (e.inst == kNoWaitHandle || e.inst_nullable == 0) {
        body();
        return;
    }
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* bound = llvm::BasicBlock::Create(ctx_, "vif.bound", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "vif.done", fn);
    b_.CreateCondBr(b_.CreateIsNotNull(must_of(e.inst)), bound, done);
    b_.SetInsertPoint(bound);
    body();
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
}

// Store 0 to the wake word so a waker of the queue sees "not queued" and pushes this activation.
// A statically subscribed body must not call this: its static entry reads the word and would
// spuriously wake it at this park.
void BodyEmitter::emit_arm_wake_word() {
    assert(!static_sub_body_ && "a statically subscribed body parks where its own static entry wakes it: "
                                "the op is missing TagInfo::arms_wake");
    b_.CreateStore(b_.getInt64(0), sched_ptr_);
}

bool Emitter::edge_is_handle(const WaitEdge& e) {
    return e.handle != kNoWaitHandle;
}

Plane BodyEmitter::lower_event_triggered(llvm::Value* obj) {
    llvm::Value* stamp = b_.CreateLoad(b_.getInt64Ty(), event_field<&rt_event::last_trig>(obj));
    llvm::Value* now   = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    return two_val(b_.CreateICmpEQ(stamp, now));
}

// Wake thunk for a `ref` formal: called after each write through the formal (LRM 9.4.2,
// 13.5.2). Does not set the comb-group change flag: a tracked signal already has waiters.
llvm::Function* BodyEmitter::emit_ref_wake_thunk(const LValueInfo& lv) {
    // The writer's own signal is named through its record, any other by its symbol.
    const bool     own    = lv.watch.chg == nullptr && lv.vif_ctx == nullptr && own_ctx_ != nullptr;
    const uint32_t anchor = own ? own_anchor_ : SignalSlot::no_anchor;
    // Calls that wake the same thing share one thunk: a callee that calls back through the same
    // pointer from every call keeps its indirect call predictable, and the code stays small.
    llvm::Function*& shared = env_->ref_wakes[{ lv.watch.chg,
                                                lv.watch.signal ? static_cast<uint32_t>(*lv.watch.signal) : ~0U,
                                                anchor,
                                                lv.vif_ctx != nullptr,
                                                trace_on() ? static_cast<const void*>(ir_) : nullptr,
                                                trace_on() ? static_cast<uint32_t>(cur_inst_) : 0 }];
    if (shared != nullptr) {
        return shared;
    }
    auto*                          ptr = llvm::PointerType::getUnqual(ctx_);
    auto*                          i1  = b_.getInt1Ty();
    const std::vector<llvm::Type*> pt{ ptr, i1, i1, i1 };
    const std::string name = fn_->getName().str() + ".refwake" + std::to_string(n_ref_wakes_++);
    auto*             th   = llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), pt, false),
                                                    llvm::Function::InternalLinkage, name, env_->llmod);

    shared = th;
    BodyEmitter wake(design_);
    // Its reports name the instruction that passes the reference.
    wake.ir_       = ir_;
    wake.cur_inst_ = cur_inst_;
    wake.emit_ref_wake_body(th, lv, anchor);
    return th;
}

void BodyEmitter::emit_ref_wake_body(llvm::Function* th, const LValueInfo& lv, uint32_t anchor) {
    fn_    = th;
    state_ = design_.sym(design_.state_global_);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", th));
    llvm::Value* ctx_arg = th->getArg(0);
    if (anchor != SignalSlot::no_anchor) {
        own_anchor_ = anchor;
        own_ctx_    = ctx_arg;
    }
    {
        // Through a virtual interface `ctx` is the instance's record, also for an entry or an element.
        const uint32_t vif_anchor =
          lv.vif_ctx != nullptr && lv.watch.signal ? design_.slot_of(*lv.watch.signal).anchor : SignalSlot::no_anchor;
        CtxOverride ov(*this, lv.vif_ctx != nullptr ? ctx_arg : nullptr, vif_anchor);
        llvm::Value* const changed = th->getArg(1);
        llvm::Value* const pos     = th->getArg(2);
        llvm::Value* const neg     = th->getArg(3);
        if (lv.watch.chg != nullptr) {
            LValueInfo li;
            li.watch.chg         = lv.watch.chg;
            li.watch.chg_body    = ctx_arg;
            li.watch.chg_body_ty = lv.watch.chg_body_ty;
            const std::array<std::pair<Edge, llvm::Value*>, 3> notifiers = {
                std::make_pair(Edge::Any, changed),
                std::make_pair(Edge::Positive, pos),
                std::make_pair(Edge::Negative, neg),
            };
            for (const auto& [edge, fact] : notifiers) {
                if (!lv.watch.chg->wants(edge)) {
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
            const Signal sig = lv.watch.signal.value();
            EdgeFacts    f;
            f.changed = design_.signal_has_bucket(sig, Edge::Any) ? changed : nullptr;
            f.pos     = design_.signal_has_bucket(sig, Edge::Positive) ? pos : nullptr;
            f.neg     = design_.signal_has_bucket(sig, Edge::Negative) ? neg : nullptr;
            if (trace_on()) {
                TraceSeen t;
                t.pos = f.pos;
                t.neg = f.neg;
                t.any = f.changed;
                emit_trace_change(RT_TRACE_CHG_REF, sig, storage_ptr(design_.slot_of(sig)), t);
            }
            service_wake_buckets(sig, f);
            if (design_.slot_of(sig).is_array) {
                vcd_touch_array(sig);
            } else {
                vcd_touch_signal(sig);
            }
        }
        b_.CreateRetVoid();
    }
}

void BodyEmitter::if_ref_called(llvm::Value* fn, llvm::function_ref<void()> then,
                                llvm::function_ref<void()> otherwise) {
    auto* f    = b_.GetInsertBlock()->getParent();
    auto* call = llvm::BasicBlock::Create(ctx_, "refwake.call", f);
    auto* none = otherwise ? llvm::BasicBlock::Create(ctx_, "refwake.none", f) : nullptr;
    auto* cont = llvm::BasicBlock::Create(ctx_, "refwake.cont", f);
    b_.CreateCondBr(b_.CreateIsNotNull(fn), call, none != nullptr ? none : cont);
    b_.SetInsertPoint(call);
    then();
    b_.CreateBr(cont);
    if (none != nullptr) {
        b_.SetInsertPoint(none);
        otherwise();
        b_.CreateBr(cont);
    }
    b_.SetInsertPoint(cont);
}

void BodyEmitter::emit_ref_wake_call(llvm::Value* fn, llvm::Value* ctx, llvm::Value* changed, llvm::Value* pos,
                                 llvm::Value* neg) {
    if_ref_called(fn, [&] {
        auto* i1  = b_.getInt1Ty();
        auto* ptr = llvm::PointerType::getUnqual(ctx_);
        b_.CreateCall(llvm::FunctionType::get(b_.getVoidTy(), { ptr, i1, i1, i1 }, false), fn,
                      { ctx, changed, pos, neg });
    });
}

bool BodyEmitter::pass_wake(CallArgs& call, const Formal& formal, const Guarded& lv) {
    if (formal.wake == Formal::none) {
        return false;
    }
    const auto pass = [&](llvm::Value* fn, llvm::Value* ctx) {
        call.argv[formal.wake]     = fn;
        call.argv[formal.wake + 1] = ctx;
    };
    if (lv.watch.ref_wake_fn != nullptr) {
        pass(lv.watch.ref_wake_fn, lv.watch.ref_wake_ctx);
        return true;
    }
    auto* const null      = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    const auto  wakes     = [&](Signal s) { return design_.signal_has_waiters(s) || design_.signal_dumped(s); };
    const bool  by_signal = lv.watch.signal && wakes(*lv.watch.signal);
    // Also for an entry: a write through the reference comes after the array's waiters were told
    // that the entry was found.
    if (silent_stores_ || (lv.watch.chg == nullptr && !by_signal)) {
        pass(null, null);
        return false;
    }
    llvm::Function* const thunk = emit_ref_wake_thunk(lv);
    pass(thunk,
         lv.watch.chg != nullptr       ? lv.watch.chg_body
         : lv.vif_ctx != nullptr ? lv.vif_ctx
         : own_ctx_ != nullptr   ? own_ctx_
                                 : static_cast<llvm::Value*>(null));
    return true;
}

} // namespace clotho::ir::backend
