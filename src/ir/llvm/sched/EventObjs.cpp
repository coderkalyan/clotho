#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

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

llvm::Value* Backend::event_obj_for(Signal sig) {
    return event_obj_of(load_event_handle(sig));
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

} // namespace clotho::ir::backend
