#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

// Lower a #delay. Zero goes to the inactive queue; reactive code uses the re-inactive batch
// (LRM 4.4.2.7) so a yield returns to Reactive (LRM 4.4.2.6). Nonzero goes to a wheel timer.
// A compile-time constant emits only the taken path.
void Backend::lower_delay(Index amount) {
    llvm::Value* ticks = cast(must_of(amount), 64, false);

    if (const auto kind = peepholes::classify_zero_branch(ticks); kind != peepholes::ConstZeroBranch::Dynamic) {
        if (kind == peepholes::ConstZeroBranch::Zero) {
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

Plane Backend::lower_event_triggered(llvm::Value* obj) {
    llvm::Value* stamp = b_.CreateLoad(b_.getInt64Ty(), event_field(obj, kEventTrig));
    llvm::Value* now   = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    return two_val(b_.CreateICmpEQ(stamp, now));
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
