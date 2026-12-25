// Fork, disable, the process class, and semaphore and mailbox synchronization.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// The caller's task-call record: a frame-resident alloca reused per call. On a blocking call
// the caller stores its handle here before suspending; the task reads it to resume the caller.
llvm::Value* BodyEmitter::record_slot() {
    if (coro().record == nullptr) {
        coro().record = entry_alloca(llvm::PointerType::getUnqual(ctx_), "task_record");
    }
    return coro().record;
}

// Fork join-record type: { i32 count, ptr parent, i32 wake_at, i32 refs }. `wake_at` is the
// only run-time distinction: 0 for `join`, W-1 for `join_any`. `join` gets the short two-field
// record (frame slot, no refcount); `join_any`/`join_none` get the heap, refcounted form because
// their parent may return before children finish.
llvm::StructType* DesignEmitter::fork_record_ty(bool detached) {
    auto*& cached = detached ? fork_record_ty_detached_ : fork_record_ty_;
    if (cached == nullptr) {
        auto* i32 = b_.getInt32Ty();
        auto* ptr = llvm::PointerType::getUnqual(ctx_);
        cached    = detached ? llvm::StructType::create(ctx_, { i32, ptr, i32, i32 },
                                                        "clotho.fork_record.detached")
                             : llvm::StructType::create(ctx_, { i32, ptr }, "clotho.fork_record");
    }
    return cached;
}

// Frame-resident `join` record slot, reused across this coroutine's join sites (sound because
// a `join` completes before the next fork at the same level). For process control: also the
// heap join record an aborted parent can find to detach from still-live children.
llvm::Value* BodyEmitter::fork_live_slot() {
    if (coro().fork_live == nullptr) {
        LlvmBuilder       ab(coro().handle->getParent(), std::next(coro().handle->getIterator()));
        auto*             ptr = llvm::PointerType::getUnqual(ctx_);
        coro().fork_live      = entry_alloca(ptr, "fork_live");
        ab.CreateStore(llvm::ConstantPointerNull::get(ptr), coro().fork_live);
    }
    return coro().fork_live;
}

// Null the record's `parent` so a surviving child wakes nobody, then drop the reference.
void BodyEmitter::emit_fork_record_abandon() {
    if (!design_.design_uses_process_ || coro().fork_live == nullptr) {
        return;
    }
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* rty  = design_.fork_record_ty(true);
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    llvm::Value* rec  = b_.CreateLoad(ptr, coro().fork_live);
    auto*        drop = llvm::BasicBlock::Create(ctx_, "fork.abandon", fn);
    auto*        cont = llvm::BasicBlock::Create(ctx_, "fork.abandon.done", fn);
    b_.CreateCondBr(b_.CreateICmpNE(rec, null), drop, cont);
    b_.SetInsertPoint(drop);
    b_.CreateStore(null, b_.CreateStructGEP(rty, rec, 1));
    b_.CreateStore(null, coro().fork_live);
    emit_fork_record_release(b_, rec);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

llvm::Value* BodyEmitter::fork_record_slot() {
    if (coro().fork_record == nullptr) {
        coro().fork_record = entry_alloca(design_.fork_record_ty(false), "fork_record");
    }
    return coro().fork_record;
}

// Drop one reference to a heap fork record, freeing it at zero. Never emitted for `join`.
// Nothing may touch the record after this call.
void BodyEmitter::emit_fork_record_release(LlvmBuilder& b, llvm::Value* rec) {
    auto*           rty  = design_.fork_record_ty(true);
    auto*           i32  = b.getInt32Ty();
    llvm::Value*    rp   = b.CreateStructGEP(rty, rec, 3);
    llvm::Value*    left = b.CreateSub(b.CreateLoad(i32, rp), b.getInt32(1));
    b.CreateStore(left, rp);
    llvm::Function* fn   = b.GetInsertBlock()->getParent();
    auto*           dead = llvm::BasicBlock::Create(ctx_, "fork.rec.free", fn);
    auto*           live = llvm::BasicBlock::Create(ctx_, "fork.rec.live", fn);
    b.CreateCondBr(b.CreateICmpEQ(left, b.getInt32(0)), dead, live);
    b.SetInsertPoint(dead);
    b.CreateCall(RUNTIME_FN(rt_free), { rec });
    b.CreateBr(live);
    b.SetInsertPoint(live);
}

// Lower a `Fork` (LRM 9.3.2). `join` runs children inline and parks until all finish;
// `join_any` runs children until one finishes; `join_none` queues all and continues.
void BodyEmitter::lower_fork_inst(Index i) {
    const auto fi     = ir_->extra_data<ForkInfo>(ir_->payload(i).extra);
    const auto kids   = ir_->region(fi.children); // FunctionId u32s
    auto*      ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto*      null   = llvm::ConstantPointerNull::get(ptr_ty);
    auto*      i32    = b_.getInt32Ty();
    const auto width  = static_cast<uint32_t>(kids.size());
    const bool none   = fi.kind == ForkKind::JoinNone;
    const bool any    = fi.kind == ForkKind::JoinAny;
    // `kill` can abort the parent with children still live, so with process control every kind
    // uses a heap refcounted record to avoid a use-after-free.
    const bool heap   = fi.kind != ForkKind::Join || design_.design_uses_process_;
    auto*      rty    = design_.fork_record_ty(heap);

    llvm::Value* rec = nullptr;
    if (heap) {
        const uint64_t rsize = env_->llmod.getDataLayout().getTypeAllocSize(rty);
        rec                  = b_.CreateCall(RUNTIME_FN(rt_alloc), { b_.getInt64(rsize) });
        b_.CreateStore(b_.getInt32(any ? width - 1 : 0), b_.CreateStructGEP(rty, rec, 2));
        b_.CreateStore(b_.getInt32(width + 1), b_.CreateStructGEP(rty, rec, 3));
        // Published in a frame slot so an abort can find the record (emit_fork_record_abandon).
        // Only for a parking kind: join_none has no suspend for an abort to land in (LRM 13.4.4).
        if (design_.design_uses_process_ && !none) {
            b_.CreateStore(rec, fork_live_slot());
        }
    } else {
        rec = fork_record_slot();
    }
    b_.CreateStore(b_.getInt32(width), b_.CreateStructGEP(rty, rec, 0));
    b_.CreateStore(null, b_.CreateStructGEP(rty, rec, 1));
    emit_trace_fork(rec, none ? RT_TRACE_JOIN_NONE : any ? RT_TRACE_JOIN_ANY : RT_TRACE_JOIN_ALL, width);

    // A capture is a GC box handle by value: no binding, no relocation epoch, no snapshot needed.
    const std::span<const Index> caps = ir_->region(fi.args);
    // The children have one signature, with the captures as formals. Each seeds its own random state
    // at its ramp, as a join_none/join_any child can outlive this frame, links itself as a
    // descendant of the process (LRM 9.6.3), and inherits the home region (LRM 24.3.1).
    std::optional<CallArgs> call;
    if (!kids.empty()) {
        const auto first = static_cast<FunctionId>(static_cast<uint32_t>(kids[0]));
        call.emplace(begin_call(design_.signature(first), this_caller(), rec));
        pass_actuals(*call, mod_.function(first).name, caps);
    }

    // Ramp all siblings before running any when a targeted block is involved (LRM 9.6.2), or
    // one of them may kill the parent: the walk then marks the siblings that have not run, and
    // each leaves as it starts (LRM 9.7).
    const bool ramp_first =
      !kids.empty() &&
      (!mod_.function(static_cast<FunctionId>(static_cast<uint32_t>(kids[0]))).fork_targets.empty() ||
       (design_.design_uses_process_ && std::ranges::any_of(kids, [&](Index kid) {
            return design_.callee_stops(static_cast<FunctionId>(static_cast<uint32_t>(kid))).kill;
        })));
    const std::string fork_where = trace_here();
    const auto        ramp       = [&](Index kid) {
        llvm::Function*           cf = design_.sym(design_.fn_decls_[static_cast<uint32_t>(kid)]);
        llvm::Value* const        record = callee_record(static_cast<FunctionId>(static_cast<uint32_t>(kid)));
        llvm::Value*              child  = emit_call(*call, cf, record);
        emit_trace_spawn(b_, child, RT_TRACE_ORG_FORK, fork_where, in_coroutine_body() ? coro().handle : nullptr);
        if (trace_on() && design_.design_uses_disable_) {
            for (const uint32_t t : mod_.function(static_cast<FunctionId>(static_cast<uint32_t>(kid))).fork_targets) {
                emit_trace_block(child, disable_head_ptr(b_, t), RT_TRACE_BLOCK_INHERIT);
            }
        }
        return child;
    };
    std::vector<llvm::Value*> ramped;
    if (ramp_first) {
        for (const Index kid : kids) {
            ramped.push_back(ramp(kid));
        }
    }
    // Children running inline execute with the flag clear. Hold it set to prevent a force-wake
    // from pushing a second copy while this body is on the stack.
    if (!none && design_.park_claim_wanted() && sched_ptr_ != nullptr) {
        b_.CreateStore(b_.getInt64(1), sched_ptr_);
    }
    uint32_t next_child = 0;
    for (const Index kid : kids) {
        llvm::Value* hdl = ramp_first ? ramped[next_child++] : ramp(kid);
        if (none) {
            emit_region_push(b_, hdl);
            continue;
        }
        // `join_any` stops running children the moment one has finished (LRM 9.3.2).
        llvm::BasicBlock* joined = nullptr;
        if (any) {
            llvm::Value* cnt  = b_.CreateLoad(i32, b_.CreateStructGEP(rty, rec, 0));
            auto*        run  = llvm::BasicBlock::Create(ctx_, "fork.child.run", fn_);
            auto*        park = llvm::BasicBlock::Create(ctx_, "fork.child.queue", fn_);
            joined            = llvm::BasicBlock::Create(ctx_, "fork.child.spawned", fn_);
            b_.CreateCondBr(b_.CreateICmpEQ(cnt, b_.getInt32(width)), run, park);
            b_.SetInsertPoint(park);
            emit_region_push(b_, hdl);
            b_.CreateBr(joined);
            b_.SetInsertPoint(run);
        }
        // Resume inline; destroy the frame of a synchronously completing child.
        emit_trace_dispatch(b_, hdl, RT_TRACE_INLINE);
        b_.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { hdl });
        llvm::Value* done = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_done), { hdl });
        auto*        dz   = llvm::BasicBlock::Create(ctx_, "fork.child.done", fn_);
        auto*        nx   = llvm::BasicBlock::Create(ctx_, "fork.child.next", fn_);
        b_.CreateCondBr(done, dz, nx);
        b_.SetInsertPoint(dz);
        b_.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { hdl });
        b_.CreateBr(nx);
        b_.SetInsertPoint(nx);
        // LRM 20.2. A child that finished the run stops the parent too, and its siblings.
        if (design_.callee_stops(static_cast<FunctionId>(static_cast<uint32_t>(kid))).finish) {
            emit_finish_check();
        }
        if (joined != nullptr) {
            b_.CreateBr(joined);
            b_.SetInsertPoint(joined);
        }
    }
    // An inline child published its own generation (it is a thread of its own, LRM 16.4.2).
    if (!none && decls_.gen_gv != nullptr) {
        if (llvm::Value* gen = body_gen(); gen != nullptr) {
            store_gen(gen);
        }
    }

    if (!none) {
        // Park unless the due wake has already arrived.
        llvm::Value* cnt  = b_.CreateLoad(i32, b_.CreateStructGEP(rty, rec, 0));
        auto*        susp = llvm::BasicBlock::Create(ctx_, "fork.join.suspend", fn_);
        auto*        cont = llvm::BasicBlock::Create(ctx_, "fork.join.cont", fn_);
        llvm::Value* got  = any ? b_.CreateICmpULT(cnt, b_.getInt32(width))
                                : b_.CreateICmpEQ(cnt, b_.getInt32(0));
        b_.CreateCondBr(got, cont, susp);

        b_.SetInsertPoint(susp);
        b_.CreateStore(parked_handle(b_, coro().handle), b_.CreateStructGEP(rty, rec, 1));
        // Hold the flag set: the child's wake is unconditional, but a force-wake (kill,
        // disable) must stand down rather than push a second copy.
        if (design_.park_claim_wanted() && sched_ptr_ != nullptr) {
            b_.CreateStore(b_.getInt64(1), sched_ptr_);
        }
        emit_suspend("fork.join.resume", { .kind = RT_TRACE_CTL_JOIN, .rec = rec });
        b_.CreateBr(cont);

        b_.SetInsertPoint(cont);
    }
    if (!none) {
        emit_trace_join(rec);
    }
    // Drop our reference to the heap record. `join` has no refcount.
    if (heap) {
        if (design_.design_uses_process_ && !none) {
            b_.CreateStore(llvm::ConstantPointerNull::get(ptr_ty), fork_live_slot());
        }
        emit_fork_record_release(b_, rec);
    }
}

// Remote `disable` (LRM 9.6.2): wake the target activation exactly once. On a #delay, claim the
// park record so the timer does not push a second copy. Otherwise use the scheduled flag.
void BodyEmitter::lower_disable_remote(Index i) {
    lower_disable_list(ir_->payload(i).label);
}

// Force-wake the activation `node` exactly once, then branch to `after`. On a #delay, claim the
// per-arm heap park record: the trampoline skips if claimed. Otherwise use the
// scheduled flag. Shared by remote `disable` (LRM 9.6.2), `kill`, and `disable fork` (LRM 9.7, 9.6.3).
void BodyEmitter::emit_node_force_wake(llvm::Value* node, llvm::Value* hdl, llvm::BasicBlock* after) {
    auto* nty    = design_.disable_node_ty();
    auto* aw     = design_.awaiter_ty();
    auto* ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto* null   = llvm::ConstantPointerNull::get(ptr_ty);
    auto* fn     = b_.GetInsertBlock()->getParent();

    auto* timed = llvm::BasicBlock::Create(ctx_, "wake.timed", fn);
    auto* take  = llvm::BasicBlock::Create(ctx_, "wake.claim", fn);
    auto* evt   = llvm::BasicBlock::Create(ctx_, "wake.evented", fn);
    auto* push  = llvm::BasicBlock::Create(ctx_, "wake.push", fn);

    llvm::Value* slot = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(nty, node, 3));
    llvm::Value* rec  = b_.CreateLoad(ptr_ty, slot);
    b_.CreateCondBr(b_.CreateICmpNE(rec, null), timed, evt);

    b_.SetInsertPoint(timed);
    llvm::Value* claim = b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(aw, rec, DesignEmitter::kParkState));
    b_.CreateCondBr(b_.CreateICmpEQ(claim, b_.getInt32(0)), take, after);

    b_.SetInsertPoint(take);
    b_.CreateStore(b_.getInt32(1), b_.CreateStructGEP(aw, rec, DesignEmitter::kParkState));
    b_.CreateStore(null, slot);
    b_.CreateBr(push);

    b_.SetInsertPoint(evt);
    llvm::Value* flag = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(nty, node, 4));
    b_.CreateCondBr(b_.CreateICmpEQ(b_.CreateLoad(sched_word_ty(), flag), b_.getInt64(0)), push, after);

    b_.SetInsertPoint(push);
    emit_wake_push(b_, hdl, { .kind = RT_TRACE_FORCE });
    b_.CreateStore(b_.getInt64(1), b_.CreateLoad(ptr_ty, b_.CreateStructGEP(nty, node, 4)));
    b_.CreateBr(after);
}

void BodyEmitter::lower_disable_list(uint32_t target) {
    auto* nty    = design_.disable_node_ty();
    auto* ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto* null   = llvm::ConstantPointerNull::get(ptr_ty);
    auto* fn     = b_.GetInsertBlock()->getParent();

    auto* head  = llvm::BasicBlock::Create(ctx_, "disable.walk", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "disable.node", fn);
    auto* self  = llvm::BasicBlock::Create(ctx_, "disable.node.wake", fn);
    auto* step  = llvm::BasicBlock::Create(ctx_, "disable.node.next", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "disable.walk.done", fn);

    llvm::Value* list  = disable_head_ptr(b_, target);
    emit_trace_disable(list);
    llvm::Value* first = b_.CreateLoad(ptr_ty, list);
    auto*        entry = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    llvm::PHINode* n = b_.CreatePHI(ptr_ty, 2);
    n->addIncoming(first, entry);
    b_.CreateCondBr(b_.CreateICmpNE(n, null), body, done);

    // Read `next` before marking: the activation may unlink itself as soon as it runs.
    b_.SetInsertPoint(body);
    llvm::Value* next = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(nty, n, 0));
    b_.CreateStore(b_.getInt32(1), b_.CreateStructGEP(nty, n, 5));
    llvm::Value* hdl = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(nty, n, 2));
    emit_trace_abort(hdl, list, RT_TRACE_ABORT_DISABLE);
    llvm::Value* mine = coro_.has_value() ? b_.CreateICmpEQ(hdl, parked_handle(b_, coro().handle)) : b_.getFalse();
    b_.CreateCondBr(mine, step, self);

    b_.SetInsertPoint(self);
    if (design_.design_uses_suspend_) {
        // A suspended thread is terminated here directly (not via force-wake) and pushed to abort.
        auto*        kill  = llvm::BasicBlock::Create(ctx_, "disable.kill.suspended", fn);
        auto*        force = llvm::BasicBlock::Create(ctx_, "disable.force", fn);
        auto*        mid   = llvm::BasicBlock::Create(ctx_, "disable.kill.check", fn);
        llvm::Value* pcb   = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(nty, n, 6));
        b_.CreateCondBr(b_.CreateICmpNE(pcb, null), mid, force);
        b_.SetInsertPoint(mid);
        llvm::Value* ctlp    = pcb_field<&rt_proc::ctl>(pcb);
        llvm::Value* ctl  = b_.CreateLoad(b_.getInt32Ty(), ctlp);
        llvm::Value* in_loop = b_.CreateAnd(
          b_.CreateICmpNE(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_WAKE_PENDING | RT_PROC_SELF_PARKED)), b_.getInt32(0)),
          b_.CreateICmpEQ(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_ABORT)), b_.getInt32(0)));
        b_.CreateCondBr(in_loop, kill, force);
        b_.SetInsertPoint(kill);
        b_.CreateStore(b_.CreateOr(b_.CreateAnd(ctl, b_.getInt32(~uint32_t{ RT_PROC_STATE_MASK })),
                                   b_.getInt32(RT_PROC_KILLED | RT_PROC_ABORT)),
                       ctlp);
        emit_wake_push(b_, hdl, { .kind = RT_TRACE_FORCE });
        b_.CreateStore(b_.getInt64(1), b_.CreateLoad(ptr_ty, b_.CreateStructGEP(nty, n, 4)));
        b_.CreateBr(step);
        b_.SetInsertPoint(force);
    }
    emit_node_force_wake(n, hdl, step);

    b_.SetInsertPoint(step);
    b_.CreateBr(head);
    n->addIncoming(next, step);

    b_.SetInsertPoint(done);
}

// If a `disable` marked this activation while parked, leave through the epilogue.
void BodyEmitter::emit_task_abort_poll() {
    if (coro().disable_node == nullptr && coro().fork_disable_nodes.empty()) {
        return;
    }
    auto*      fn   = b_.GetInsertBlock()->getParent();
    const auto poll = [&](llvm::Value* node) {
        llvm::Value* abort = b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(design_.disable_node_ty(), node, 5));
        auto*        cont  = llvm::BasicBlock::Create(ctx_, "disable.task.resume", fn);
        b_.CreateCondBr(b_.CreateICmpNE(abort, b_.getInt32(0)), leave_blocks(0, coro().epilogue_bb), cont);
        b_.SetInsertPoint(cont);
    };
    if (coro().disable_node != nullptr) {
        poll(coro().disable_node);
    }
    for (const auto& [target, node] : coro().fork_disable_nodes) {
        poll(node);
    }
}

// After a suspend in a remotely-named block: take the structured exit if a `disable` marked us.
// Runs after the suspending op's own resume bookkeeping (after bucket compaction).
void BodyEmitter::emit_disable_poll() {
    for (size_t j = 0; j < block_targets_.size(); ++j) {
        emit_disable_poll_block(j);
    }
}

void BodyEmitter::emit_disable_poll_block(size_t j) {
    if (block_targets_[j].remote == kNoDisableTarget) {
        return;
    }
    llvm::Value* pend =
      b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(design_.disable_node_ty(), block_targets_[j].node, 5));
    auto* cont = llvm::BasicBlock::Create(ctx_, "disable.resume", b_.GetInsertBlock()->getParent());
    // Leaving block j leaves every inner block too; a thread's outermost block exits as KILLED.
    llvm::BasicBlock* to = block_targets_[j].ends_thread ? disable_kill_landing(j) : block_targets_[j].end;
    b_.CreateCondBr(b_.CreateICmpNE(pend, b_.getInt32(0)), leave_blocks(j + 1, to), cont);

    b_.SetInsertPoint(cont);
}

// Whether a `disable` of `blk` ends this thread (LRM 9.7, 9.6.3) and the thread has a state that
// records it (disable_kill_landing). True when the block is the entire thread body. A
// self-disable counts equally.
bool BodyEmitter::thread_ends_with_block(Index blk) const {
    const bool reads_status = design_.design_uses_status_ && pcb_ != nullptr;
    if ((!reads_status && !owns_gen_cell_) || !coro_.has_value() || !block_targets_.empty()) {
        return false;
    }
    if (!(in_subroutine() ? cur_fn_->is_fork_child : runs_once_)) {
        return false;
    }
    bool found = false;
    for (const Index k : ir_->root()) {
        if (k == blk) {
            found = true;
        } else if (ir_->tag(k) != Inst::Tag::RetVoid) {
            return false;
        }
    }
    return found;
}

llvm::BasicBlock* BodyEmitter::disable_kill_landing(size_t j) {
    OpenNamedBlock& blk = block_targets_[j];
    if (blk.kill == nullptr) {
        blk.kill = llvm::BasicBlock::Create(ctx_, "disable.kill", b_.GetInsertBlock()->getParent());
        llvm::IRBuilderBase::InsertPointGuard guard(b_);
        b_.SetInsertPoint(blk.kill);
        if (design_.design_uses_status_ && pcb_ != nullptr) {
            llvm::Value* ctlp = pcb_field<&rt_proc::ctl>(pcb_);
            b_.CreateStore(b_.CreateOr(b_.CreateLoad(b_.getInt32Ty(), ctlp), b_.getInt32(RT_PROC_ABORT)), ctlp);
        }
        if (owns_gen_cell_) {
            // LRM 16.4.2: the disabled block is the outermost scope of this process.
            emit_defer_gen_bump_at(b_.CreateLoad(raw_ptr_ty(), gen_slot_), kGenDisableBump);
        }
        b_.CreateBr(blk.end);
    }
    return blk.kill;
}

const Function* BodyEmitter::direct_task_callee() const {
    const Function* callee = nullptr;
    for (const Index k : ir_->root()) {
        if (ir_->tag(k) == Inst::Tag::TaskCall && callee == nullptr) {
            callee = &mod_.function(ir_->extra_data<TaskCallInfo>(ir_->payload(k).extra).func);
        } else if (const Inst::Tag t = ir_->tag(k);
                   t != Inst::Tag::RetVoid && t != Inst::Tag::Constant && t != Inst::Tag::ZExt && t != Inst::Tag::SExt) {
            return nullptr;
        }
    }
    return callee;
}

// Set ABORT on the control block when a `disable` ended this fork child (LRM 9.6.2), so the
// following completion publishes KILLED.
void BodyEmitter::emit_proc_disable_kill() {
    if (!design_.design_uses_status_ || pcb_ == nullptr) {
        return;
    }
    llvm::Value* hit  = nullptr;
    const auto   fold = [&](llvm::Value* node) {
        llvm::Value* mark = b_.CreateICmpNE(
          b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(design_.disable_node_ty(), node, 5)), b_.getInt32(0));
        hit = hit == nullptr ? mark : b_.CreateOr(hit, mark);
    };
    if (coro().disable_node != nullptr) {
        fold(coro().disable_node);
    }
    for (const auto& [target, node] : coro().fork_disable_nodes) {
        fold(node);
    }
    llvm::Value* ctlp = pcb_field<&rt_proc::ctl>(pcb_);
    // A branch that is directly one task enable: a `disable` of that task ended this activation (LRM 9.6.3).
    if (const Function* callee = direct_task_callee()) {
        if (callee->disable_target != kNoDisableTarget) {
            llvm::Value* ended = b_.CreateICmpNE(
              b_.CreateAnd(b_.CreateLoad(b_.getInt32Ty(), ctlp), b_.getInt32(RT_PROC_DISABLED_TASK)), b_.getInt32(0));
            hit = hit == nullptr ? ended : b_.CreateOr(hit, ended);
        }
    }
    if (hit == nullptr) {
        return;
    }
    b_.CreateStore(b_.CreateOr(b_.CreateLoad(b_.getInt32Ty(), ctlp),
                               b_.CreateSelect(hit, b_.getInt32(RT_PROC_ABORT), b_.getInt32(0))),
                   ctlp);
}

// Polls after a park: check for a remote `disable` (LRM 9.6.2) or `kill` (LRM 9.7).
void BodyEmitter::emit_resume_polls() {
    if (!coro_.has_value()) {
        return; // a function's fork is a join_none (LRM 13.4.4), which does not park
    }
    if (design_.design_uses_suspend_ && design_.design_uses_process_ && pcb_ != nullptr && proc_abort_exit() != nullptr) {
        emit_polls_with_suspend();
        return;
    }
    if (design_.design_uses_disable_) {
        emit_disable_poll();
        emit_task_abort_poll();
    }
    if (design_.design_uses_process_) {
        emit_proc_abort_poll();
    }
}

// Whether an abort (kill, disable fork, remote disable) has landed while this activation was
// parked. Used by retry-loop ops (await, wait fork) that re-park before reaching lower_region's poll.
llvm::Value* BodyEmitter::emit_abort_pending() {
    llvm::Value* any = nullptr;
    const auto   fold = [&](llvm::Value* bit) {
        any = any == nullptr ? bit : b_.CreateOr(any, bit);
    };
    if (design_.design_uses_process_ && pcb_ != nullptr) {
        llvm::Value* ctl = b_.CreateLoad(b_.getInt32Ty(), pcb_field<&rt_proc::ctl>(pcb_));
        fold(b_.CreateICmpNE(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_ABORT)), b_.getInt32(0)));
    }
    if (design_.design_uses_disable_) {
        const auto node_abort = [&](llvm::Value* node) {
            llvm::Value* mark = b_.CreateLoad(
              b_.getInt32Ty(), b_.CreateStructGEP(design_.disable_node_ty(), node, 5));
            fold(b_.CreateICmpNE(mark, b_.getInt32(0)));
        };
        if (coro().disable_node != nullptr) {
            node_abort(coro().disable_node);
        }
        for (const auto& [target, node] : coro().fork_disable_nodes) {
            node_abort(node);
        }
        for (const OpenNamedBlock& blk : block_targets_) {
            if (blk.remote != kNoDisableTarget) {
                node_abort(blk.node);
            }
        }
    }
    return any;
}

// -- Process control (the `process` class, LRM 9.7) --
// A thread's control block. Native storage; not traced.
llvm::StructType* Emitter::pcb_ty() {
    if (decls_.pcb_ty == nullptr) {
        decls_.pcb_ty = rt_mirror_literal<rt_proc>();
    }
    return decls_.pcb_ty;
}

// The image of a block in no list, with one reference.
llvm::Constant* Emitter::pcb_image(uint32_t ctl) {
    std::vector<llvm::Constant*> fields;
    for (llvm::Type* const field : pcb_ty()->elements()) {
        fields.push_back(llvm::Constant::getNullValue(field));
    }
    fields[rt_types::field_index<&rt_proc::ctl>]  = b_.getInt32(ctl);
    fields[rt_types::field_index<&rt_proc::refs>] = b_.getInt32(1);
    return llvm::ConstantStruct::get(pcb_ty(), fields);
}

llvm::Value* BodyEmitter::proc_arg() {
    return pcb_ != nullptr ? pcb_
                           : static_cast<llvm::Value*>(
                               llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_)));
}

// Static control blocks: one per process, constant address. The initializer carries the starting
// state so no startup code is needed; every block is valid from time zero.
llvm::GlobalVariable* Emitter::proc_pcb_table() {
    if (decls_.proc_pcb_gv == nullptr) {
        const auto n  = std::max<size_t>(mod_.processes().size(), 1);
        auto*      ty = llvm::ArrayType::get(pcb_ty(), n);
        auto*      one         = pcb_image(RT_PROC_RUNNING | RT_PROC_STATIC);
        decls_.proc_pcb_arr_ty = ty;
        decls_.proc_pcb_gv =
          new llvm::GlobalVariable(root_env_.llmod, ty, false, llvm::GlobalValue::InternalLinkage,
                                   llvm::ConstantArray::get(ty, std::vector<llvm::Constant*>(n, one)),
                                   "clotho.proc_pcb");
    }
    return decls_.proc_pcb_gv;
}

llvm::Value* BodyEmitter::proc_index_value(uint32_t k) {
    const uint32_t pa = design_.sched_state_.proc_sched_anchor[k];
    if (pa != SignalSlot::no_anchor && pa == own_anchor_ && own_ctx_ != nullptr &&
        design_.record_layout(pa).count(RecordPart::ProcessIndex) != 0) {
        return ctx_field(pa, RecordPart::ProcessIndex, design_.sched_state_.proc_sched_ord[k]);
    }
    if (pa != SignalSlot::no_anchor) {
        design_.taint("names a process of another instance");
    }
    return b_.getInt32(k);
}

llvm::Value* BodyEmitter::proc_pcb_slot(uint32_t proc_index) {
    auto* gv = proc_pcb_table();
    return b_.CreateInBoundsGEP(decls_.proc_pcb_arr_ty, design_.sym(gv), { b_.getInt32(0), proc_index_value(proc_index) });
}

// Move this thread's state from `from` to `to` (LRM 9.7). Conditional, not unconditional: an
// unconditional store would erase a SUSPENDED or KILLED set by another thread.
void BodyEmitter::emit_proc_state(uint32_t from, uint32_t to) {
    if (pcb_ == nullptr) {
        return;
    }
    auto*        i32 = b_.getInt32Ty();
    llvm::Value* p     = pcb_field<&rt_proc::ctl>(pcb_);
    llvm::Value* cur = b_.CreateLoad(i32, p);
    llvm::Value* is    = b_.CreateICmpEQ(b_.CreateAnd(cur, b_.getInt32(RT_PROC_STATE_MASK)), b_.getInt32(from));
    llvm::Value* moved = b_.CreateOr(b_.CreateAnd(cur, b_.getInt32(~uint32_t{ RT_PROC_STATE_MASK })), b_.getInt32(to));
    b_.CreateStore(b_.CreateSelect(is, moved, cur), p);
}

uint32_t Emitter::proc_status_notify() const {
    for (const Ref r : mod_.process_classes()) {
        if (const ChangeNotify* cn = mod_.change_notify(r, 0); cn != nullptr && cn->shared != kNoNotify) {
            return cn->shared;
        }
    }
    return kNoNotify;
}

// Wake waiters on `status()` (LRM 9.7, 9.4.2, 9.4.3). One notifier serves all threads.
void BodyEmitter::emit_proc_status_notify(llvm::Value* pcb, llvm::Value* skip_flag) {
    const uint32_t k = proc_status_notify();
    if (k == kNoNotify) {
        return;
    }
    auto*        ptr  = llvm::PointerType::getUnqual(ctx_);
    auto*        fn   = b_.GetInsertBlock()->getParent();
    auto*        fire = llvm::BasicBlock::Create(ctx_, "status.fire", fn);
    auto*        cont = llvm::BasicBlock::Create(ctx_, "status.cont", fn);
    llvm::Value* obj  = b_.CreateLoad(ptr, pcb_field<&rt_proc::obj>(pcb));
    b_.CreateCondBr(b_.CreateICmpNE(obj, llvm::ConstantPointerNull::get(ptr)), fire, cont);
    b_.SetInsertPoint(fire);
    llvm::Value* ev = event_obj_live(b_.CreateLoad(b_.getInt64Ty(), design_.chg_shared_slot(k)));
    emit_event_wake_list(ev, { .kind = RT_TRACE_EVENT, .obj = ev }, skip_flag);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

// Notify status waiters only on the first park since RUNNING: notifying every park would let
// two threads waiting on each other's status wake each other indefinitely.
void BodyEmitter::emit_proc_park_notify() {
    if (pcb_ == nullptr || proc_status_notify() == kNoNotify) {
        return;
    }
    auto*        i32  = b_.getInt32Ty();
    auto*        fn   = b_.GetInsertBlock()->getParent();
    auto*        note = llvm::BasicBlock::Create(ctx_, "status.park", fn);
    auto*        cont = llvm::BasicBlock::Create(ctx_, "status.parked", fn);
    llvm::Value* ctlp = pcb_field<&rt_proc::ctl>(pcb_);
    llvm::Value* ctl  = b_.CreateLoad(i32, ctlp);
    b_.CreateCondBr(b_.CreateICmpEQ(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_STATE_MASK | RT_PROC_SEEN_WAIT)),
                                    b_.getInt32(RT_PROC_WAITING)),
                    note,
                    cont);
    b_.SetInsertPoint(note);
    b_.CreateStore(b_.CreateOr(ctl, b_.getInt32(RT_PROC_SEEN_WAIT)), ctlp);
    emit_proc_status_notify(pcb_, sched_ptr_);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

// The `process` object naming `pcb`, created on first demand. One per thread keeps handle
// identity a pointer compare. The memo is weak (PCB is native storage); a dropped handle lets
// the object die.
llvm::Value* BodyEmitter::emit_proc_object(llvm::Value* pcb, Ref class_ref) {
    assert(mod_.is_process_class(class_ref) && "a process object is an instance of the process class");
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* ptr   = llvm::PointerType::getUnqual(ctx_);
    auto* null  = llvm::ConstantPointerNull::get(ptr);
    auto* slot  = pcb_field<&rt_proc::obj>(pcb);
    auto* have  = b_.CreateLoad(ptr, slot);
    auto* make  = llvm::BasicBlock::Create(ctx_, "proc.obj.new", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "proc.obj", fn);
    auto* entry = b_.GetInsertBlock();
    b_.CreateCondBr(b_.CreateICmpEQ(have, null), make, done);

    b_.SetInsertPoint(make);
    llvm::Type*  body_ty = design_.members_ty(class_ref);
    llvm::Value* obj     = emit_gc_alloc_fast(class_ref, nullptr);
    b_.CreateStore(design_.class_vptr(class_ref), b_.CreateStructGEP(body_ty, obj, 0));
    b_.CreateStore(b_.CreatePtrToInt(pcb, b_.getInt64Ty()), proc_obj_pcb_slot(class_ref, obj));
    b_.CreateStore(obj, slot);
    b_.CreateCall(RUNTIME_FN(rt_proc_obj_retain), { pcb });
    auto* made = b_.GetInsertBlock();
    b_.CreateBr(done);

    b_.SetInsertPoint(done);
    llvm::PHINode* result = b_.CreatePHI(ptr, 2);
    result->addIncoming(have, entry);
    result->addIncoming(obj, made);
    return b_.CreatePtrToInt(result, b_.getInt64Ty());
}

llvm::Value* BodyEmitter::proc_pcb_of(llvm::Value* handle, Index at) {
    emit_null_handle_check(handle, at);
    llvm::Value* obj = b_.CreateIntToPtr(handle, raw_ptr_ty());
    assert(!mod_.process_classes().empty() && "a process handle has the process class");
    llvm::Value* w = b_.CreateLoad(b_.getInt64Ty(), proc_obj_pcb_slot(mod_.process_classes().front(), obj));
    return b_.CreateIntToPtr(w, raw_ptr_ty());
}

// Where a `process` object keeps its PCB pointer: its first property, a chandle, which the
// collector never follows.
llvm::Value* BodyEmitter::proc_obj_pcb_slot(Ref class_ref, llvm::Value* obj) {
    return b_.CreateStructGEP(design_.members_ty(class_ref), obj, design_.member_element(class_ref, 0));
}

// Wake every thread parked in `p.await()`. Reads `next` before the wake; uses the scheduled flag.
void BodyEmitter::emit_wake_list(llvm::Value* head, llvm::function_ref<void(llvm::Value* thread)> push) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = event_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    auto* walk = llvm::BasicBlock::Create(ctx_, "await.walk", fn);
    auto* body = llvm::BasicBlock::Create(ctx_, "await.node", fn);
    auto* wake = llvm::BasicBlock::Create(ctx_, "await.wake", fn);
    auto* step = llvm::BasicBlock::Create(ctx_, "await.next", fn);
    auto* done = llvm::BasicBlock::Create(ctx_, "await.done", fn);

    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(walk);

    b_.SetInsertPoint(walk);
    llvm::PHINode* n = b_.CreatePHI(ptr, 2);
    n->addIncoming(head, entry);
    b_.CreateCondBr(b_.CreateICmpNE(n, null), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* next = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, n, kNodeNext));
    llvm::Value* hdl  = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, n, kNodeHandle));
    llvm::Value* flag = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, n, kNodeFlag));
    // Off the list: the waiter reads this and does not touch the list again, which may be in
    // a control block that is another thread's by the time it runs.
    b_.CreateStore(null, b_.CreateStructGEP(nty, n, kNodeOwner));
    b_.CreateCondBr(b_.CreateICmpEQ(b_.CreateLoad(sched_word_ty(), flag), b_.getInt64(0)), wake, step);

    b_.SetInsertPoint(wake);
    push(hdl);
    b_.CreateStore(b_.getInt64(1), flag);
    b_.CreateBr(step);

    b_.SetInsertPoint(step);
    b_.CreateBr(walk);
    n->addIncoming(next, step);

    b_.SetInsertPoint(done);
}

void BodyEmitter::emit_proc_wake_waiters(llvm::Value* head, llvm::Value* who) {
    emit_wake_list(head, [&](llvm::Value* thread) {
        emit_wake_push(b_, thread, { .kind = RT_TRACE_AWAIT, .obj = who });
    });
}

// Past a `$finish` nothing more runs (LRM 20.2), so an ending thread wakes nobody: the
// waiters' frames are destroyed with the run.
llvm::BasicBlock* BodyEmitter::emit_unless_finishing() {
    if (!design_.queries_->design_has_finish() && !design_.queries_->has_program_initial()) {
        return nullptr;
    }
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* go   = llvm::BasicBlock::Create(ctx_, "running", fn);
    auto* skip = llvm::BasicBlock::Create(ctx_, "finishing", fn);
    b_.CreateCondBr(
      b_.CreateICmpEQ(b_.CreateLoad(b_.getInt8Ty(), finishing_gv()), b_.getInt8(0)), go, skip);
    b_.SetInsertPoint(go);
    return skip;
}

// End the calling thread: publish final state, wake `await`ers and a parent in `wait fork`.
void BodyEmitter::emit_proc_complete() {
    if (pcb_ == nullptr) {
        return;
    }
    // FINISHED or KILLED is decided by the runtime from the abort mark; one hook for both.
    llvm::Value* forkw = entry_alloca(llvm::PointerType::getUnqual(ctx_), "fork_waiters");
    // Notify before the state is written: a woken thread cannot run until this one has left.
    llvm::BasicBlock* skip = emit_unless_finishing();
    emit_proc_status_notify(pcb_);
    if (skip != nullptr) {
        b_.CreateBr(skip);
        b_.SetInsertPoint(skip);
    }
    llvm::Value* waiters    = b_.CreateCall(RUNTIME_FN(rt_proc_complete), { pcb_, forkw });
    skip = emit_unless_finishing();
    emit_proc_wake_waiters(waiters, pcb_);
    emit_proc_wake_waiters(b_.CreateLoad(llvm::PointerType::getUnqual(ctx_), forkw), nullptr);
    if (skip != nullptr) {
        b_.CreateBr(skip);
        b_.SetInsertPoint(skip);
    }
    b_.CreateCall(RUNTIME_FN(rt_proc_thread_done), { pcb_ });
}

// Publish this activation on its thread's activation stack (LRM 9.7). Uses disable_node_ty so
// the same force-wake protocol serves both activation lists and block targets.
void BodyEmitter::emit_pcb_acts_link() {
    if (pcb_ == nullptr || !coro_.has_value()) {
        return;
    }
    auto* nty  = design_.disable_node_ty();
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    coro().acts_node = entry_alloca(nty, "acts_node");

    b_.CreateStore(parked_handle(b_, coro().handle), b_.CreateStructGEP(nty, coro().acts_node, 2));
    b_.CreateStore(awaiter(), b_.CreateStructGEP(nty, coro().acts_node, 3));
    b_.CreateStore(sched_ptr_, b_.CreateStructGEP(nty, coro().acts_node, 4));
    b_.CreateStore(b_.getInt32(0), b_.CreateStructGEP(nty, coro().acts_node, 5));

    llvm::Value* headp = pcb_field<&rt_proc::acts>(pcb_);
    llvm::Value* old   = b_.CreateLoad(ptr, headp);
    b_.CreateStore(null, b_.CreateStructGEP(nty, coro().acts_node, 1));
    b_.CreateStore(old, b_.CreateStructGEP(nty, coro().acts_node, 0));
    auto* fix  = llvm::BasicBlock::Create(ctx_, "acts.link.fix", fn);
    auto* tail = llvm::BasicBlock::Create(ctx_, "acts.link.done", fn);
    b_.CreateCondBr(b_.CreateICmpNE(old, null), fix, tail);
    b_.SetInsertPoint(fix);
    b_.CreateStore(coro().acts_node, b_.CreateStructGEP(nty, old, 1));
    b_.CreateBr(tail);
    b_.SetInsertPoint(tail);
    b_.CreateStore(coro().acts_node, headp);
    // To the checker a list like a `disable` target's: no activation ends while on one (R23.1).
    emit_trace_block(coro().handle, headp, RT_TRACE_BLOCK_ENTER);
}

void BodyEmitter::emit_pcb_acts_unlink() {
    if (pcb_ == nullptr || coro().acts_node == nullptr) {
        return;
    }
    auto* nty  = design_.disable_node_ty();
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    llvm::Value* prev     = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, coro().acts_node, 1));
    llvm::Value* next     = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, coro().acts_node, 0));
    auto* has_prev = llvm::BasicBlock::Create(ctx_, "acts.unlink.prev", fn);
    auto* no_prev  = llvm::BasicBlock::Create(ctx_, "acts.unlink.head", fn);
    auto* mid      = llvm::BasicBlock::Create(ctx_, "acts.unlink.mid", fn);
    auto* has_next = llvm::BasicBlock::Create(ctx_, "acts.unlink.next", fn);
    auto* tail     = llvm::BasicBlock::Create(ctx_, "acts.unlink.done", fn);
    b_.CreateCondBr(b_.CreateICmpNE(prev, null), has_prev, no_prev);
    b_.SetInsertPoint(has_prev);
    b_.CreateStore(next, b_.CreateStructGEP(nty, prev, 0));
    b_.CreateBr(mid);
    b_.SetInsertPoint(no_prev);
    b_.CreateStore(next, pcb_field<&rt_proc::acts>(pcb_));
    b_.CreateBr(mid);
    b_.SetInsertPoint(mid);
    b_.CreateCondBr(b_.CreateICmpNE(next, null), has_next, tail);
    b_.SetInsertPoint(has_next);
    b_.CreateStore(prev, b_.CreateStructGEP(nty, next, 1));
    b_.CreateBr(tail);
    b_.SetInsertPoint(tail);
    emit_trace_block(coro().handle, pcb_field<&rt_proc::acts>(pcb_), RT_TRACE_BLOCK_EXIT);
}

// The exit block when this thread is killed. A process body takes the final-suspend path; a
// task or fork child takes the ordinary epilogue, a function its teardown. Null in a thunk,
// which is no thread that can be killed.
llvm::BasicBlock* BodyEmitter::proc_abort_exit() const {
    if (kind_ == BodyKind::Task) {
        return coro().epilogue_bb;
    }
    if (!coro_.has_value()) {
        return in_subroutine() ? fn_exit_->teardown_bb : nullptr;
    }
    // An aborted program `initial` has reached its end for LRM 24.3 purposes.
    return coro().program_end_bb != nullptr ? coro().program_end_bb : coro().final_bb;
}

void BodyEmitter::emit_kill_check() {
    llvm::BasicBlock* exit = proc_abort_exit();
    if (pcb_ == nullptr || exit == nullptr) {
        return;
    }
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* alive = llvm::BasicBlock::Create(ctx_, "kill.alive", fn);
    if (!coro_.has_value()) {
        // A function also runs in no thread: from a continuous assignment or a DPI export.
        auto* threaded = llvm::BasicBlock::Create(ctx_, "kill.thread", fn);
        b_.CreateCondBr(b_.CreateIsNotNull(pcb_), threaded, alive);
        b_.SetInsertPoint(threaded);
    }
    llvm::Value* ctl = b_.CreateLoad(b_.getInt32Ty(), pcb_field<&rt_proc::ctl>(pcb_));
    b_.CreateCondBr(b_.CreateICmpNE(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_ABORT)), b_.getInt32(0)),
                    leave_blocks(0, exit), alive);
    b_.SetInsertPoint(alive);
}

void BodyEmitter::emit_proc_abort_poll() {
    llvm::BasicBlock* exit = proc_abort_exit();
    if (pcb_ == nullptr || exit == nullptr) {
        return;
    }
    auto*        fn   = b_.GetInsertBlock()->getParent();
    llvm::Value* ctl  = b_.CreateLoad(b_.getInt32Ty(), pcb_field<&rt_proc::ctl>(pcb_));
    llvm::Value* kill = b_.CreateAnd(ctl, b_.getInt32(RT_PROC_ABORT));
    auto*        cont = llvm::BasicBlock::Create(ctx_, "proc.alive", fn);
    b_.CreateCondBr(b_.CreateICmpNE(kill, b_.getInt32(0)), leave_blocks(0, exit), cont);
    b_.SetInsertPoint(cont);
    // Suspended while we were parked (LRM 9.7): park again, remembering that the
    // wake already arrived, until `resume`.
    emit_proc_park_while_suspended();
}

// Polls after a park in a design that can suspend threads (LRM 9.7). Tests suspension before
// `disable` polls (a mark is taken when the thread runs again). Holds the flag set across the
// re-park to prevent a force-wake from pushing a second copy.
void BodyEmitter::emit_polls_with_suspend() {
    llvm::BasicBlock* exit = proc_abort_exit();
    auto*             fn   = b_.GetInsertBlock()->getParent();
    auto*             i32  = b_.getInt32Ty();
    auto*             top  = llvm::BasicBlock::Create(ctx_, "poll.top", fn);
    auto*             kill = llvm::BasicBlock::Create(ctx_, "proc.kill", fn);
    auto*             live = llvm::BasicBlock::Create(ctx_, "proc.alive", fn);
    auto*             park = llvm::BasicBlock::Create(ctx_, "susp.park", fn);
    auto*             done = llvm::BasicBlock::Create(ctx_, "susp.done", fn);
    b_.CreateBr(top);

    b_.SetInsertPoint(top);
    llvm::Value* ctlp = pcb_field<&rt_proc::ctl>(pcb_);
    llvm::Value* ctl  = b_.CreateLoad(i32, ctlp);
    b_.CreateCondBr(b_.CreateICmpNE(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_ABORT)), b_.getInt32(0)), kill, live);

    // A `disable` ends a suspended thread the way `kill` does (lower_disable_list).
    b_.SetInsertPoint(kill);
    if (!block_targets_.empty() && block_targets_.front().ends_thread) {
        emit_disable_poll_block(0);
    }
    b_.CreateBr(leave_blocks(0, exit));

    b_.SetInsertPoint(live);
    b_.CreateCondBr(
      b_.CreateICmpEQ(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_STATE_MASK)), b_.getInt32(RT_PROC_SUSPENDED)), park, done);

    b_.SetInsertPoint(park);
    // Record that the wake was delivered so `resume` pushes rather than waiting for a source.
    b_.CreateStore(b_.CreateOr(ctl, b_.getInt32(RT_PROC_WAKE_PENDING)), ctlp);
    if (sched_ptr_ != nullptr) {
        b_.CreateStore(b_.CreateOr(b_.CreateLoad(sched_word_ty(), sched_ptr_), b_.getInt64(1)), sched_ptr_);
    }
    emit_suspend("susp.resume", { .kind = RT_TRACE_CTL_SUSPENDED });
    b_.CreateBr(top);

    b_.SetInsertPoint(done);
    if (design_.design_uses_disable_) {
        emit_disable_poll();
        emit_task_abort_poll();
    }
}

llvm::Value* BodyEmitter::emit_proc_mark_kill(llvm::Value* target, bool with_self, llvm::Value* chain) {
    if (chain == nullptr) {
        chain = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    }
    return b_.CreateCall(RUNTIME_FN(rt_proc_mark_kill), { target, b_.getInt32(with_self ? 1 : 0), chain });
}

// Wake the threads `chain` marked, each once, so that each reaches its poll (LRM 9.7, 9.6.3).
// A thread in the suspension loop is pushed (like `resume` does); the calling thread is skipped.
void BodyEmitter::emit_proc_wake_marked(llvm::Value* chain) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = design_.disable_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    auto* walk = llvm::BasicBlock::Create(ctx_, "kill.walk", fn);
    auto* body = llvm::BasicBlock::Create(ctx_, "kill.node", fn);
    auto* wake = llvm::BasicBlock::Create(ctx_, "kill.wake", fn);
    auto* step = llvm::BasicBlock::Create(ctx_, "kill.next", fn);
    auto* done = llvm::BasicBlock::Create(ctx_, "kill.done", fn);

    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(walk);

    b_.SetInsertPoint(walk);
    llvm::PHINode* p = b_.CreatePHI(ptr, 2);
    p->addIncoming(chain, entry);
    b_.CreateCondBr(b_.CreateICmpNE(p, null), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* next = b_.CreateLoad(ptr, pcb_field<&rt_proc::next_marked>(p));
    llvm::Value* acts = b_.CreateLoad(ptr, pcb_field<&rt_proc::acts>(p));
    // No live activation: either this thread (handled below) or one that never entered a frame.
    llvm::Value* mine = pcb_ != nullptr ? b_.CreateICmpEQ(p, pcb_) : b_.getFalse();
    b_.CreateCondBr(b_.CreateOr(b_.CreateICmpEQ(acts, null), mine), step, wake);

    b_.SetInsertPoint(wake);
    llvm::Value* hdl = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, acts, 2));
    emit_trace_abort(hdl, nullptr, RT_TRACE_ABORT_KILL);
    if (design_.design_uses_suspend_) {
        auto*        push  = llvm::BasicBlock::Create(ctx_, "kill.suspended", fn);
        auto*        force = llvm::BasicBlock::Create(ctx_, "kill.force", fn);
        llvm::Value* ctl   = b_.CreateLoad(b_.getInt32Ty(), pcb_field<&rt_proc::ctl>(p));
        llvm::Value* in_loop =
          b_.CreateICmpNE(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_WAKE_PENDING | RT_PROC_SELF_PARKED)), b_.getInt32(0));
        b_.CreateCondBr(in_loop, push, force);

        b_.SetInsertPoint(push);
        emit_wake_push(b_, hdl, { .kind = RT_TRACE_FORCE });
        b_.CreateStore(b_.getInt64(1),
                       b_.CreateLoad(ptr, b_.CreateStructGEP(nty, acts, 4)));
        b_.CreateBr(step);

        b_.SetInsertPoint(force);
    }
    emit_node_force_wake(acts, hdl, step);

    b_.SetInsertPoint(step);
    b_.CreateBr(walk);
    p->addIncoming(next, step);

    b_.SetInsertPoint(done);
}

// `kill` and `disable fork`. The calling thread, when the kill marked it (it is `target` or
// one of its descendants), takes its own abort exit: nothing else will resume it to notice.
void BodyEmitter::lower_proc_kill(llvm::Value* target, bool with_self) {
    emit_proc_wake_marked(emit_proc_mark_kill(target, with_self));
    if (with_self) {
        emit_kill_check();
    }
}

llvm::Value* BodyEmitter::proc_wait_node() {
    return entry_alloca(event_node_ty(), "await_node");
}

// `process::self()`, `p.status()`, `p.get_randstate()` (LRM 9.7).
void BodyEmitter::lower_proc_query(Index i) {
    const auto  info = ir_->extra_data<ProcCtlInfo>(ir_->payload(i).extra);
    const auto  args = ir_->region(info.args);
    auto*       i32  = b_.getInt32Ty();
    switch (info.op) {
        case ProcOp::Self: {
            if (pcb_ == nullptr) {
                internal_error("internal: process::self() with no calling thread");
            }
            set_value(i, two_val(emit_proc_object(pcb_, info.type)));
            return;
        }
        case ProcOp::Status: {
            llvm::Value* pcb = proc_pcb_of(must_of(args[0]), i);
            llvm::Value* ctl = b_.CreateLoad(i32, pcb_field<&rt_proc::ctl>(pcb));
            set_value(i, two_val(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_STATE_MASK))));
            return;
        }
        case ProcOp::StateFormat: {
            // obj.get_randstate() (LRM 18.13.4): the same 64 hex digits, from the caller-side copy of the four words.
            llvm::Value* state = slot_ptr(place(args[0], Access::Read).unguarded());
            b_.CreateCall(RUNTIME_FN(rt_proc_randstate_get), { str_of(i), state, alloc_site_global(loc_text(i), "string") });
            return;
        }
        case ProcOp::RandstateGet: {
            llvm::Value* rng = proc_rng_of(proc_pcb_of(must_of(args[0]), i));
            b_.CreateCall(RUNTIME_FN(rt_proc_randstate_get),
                          { str_of(i), rng, alloc_site_global(loc_text(i), "string") });
            return;
        }
        default:
            internal_error("internal: non-query op on a proc_query");
    }
}

// Park while SUSPENDED (LRM 9.7). The source stays armed; `resume` pushes the thread when the
// condition fires or the delay expires. This loop is dead in a design that never suspends.
void BodyEmitter::emit_proc_park_while_suspended() {
    if (pcb_ == nullptr || !coro_.has_value()) {
        return;
    }
    auto* i32  = b_.getInt32Ty();
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* test  = llvm::BasicBlock::Create(ctx_, "susp.test", fn);
    auto* park  = llvm::BasicBlock::Create(ctx_, "susp.park", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "susp.done", fn);
    b_.CreateBr(test);

    b_.SetInsertPoint(test);
    llvm::Value* ctlp = pcb_field<&rt_proc::ctl>(pcb_);
    llvm::Value* ctl  = b_.CreateLoad(i32, ctlp);
    llvm::Value* susp =
      b_.CreateICmpEQ(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_STATE_MASK)), b_.getInt32(RT_PROC_SUSPENDED));
    b_.CreateCondBr(susp, park, done);

    b_.SetInsertPoint(park);
    // Record that the wake was delivered so `resume` pushes rather than waiting.
    b_.CreateStore(b_.CreateOr(b_.CreateLoad(i32, ctlp), b_.getInt32(RT_PROC_WAKE_PENDING)), ctlp);
    emit_suspend("susp.resume", { .kind = RT_TRACE_CTL_SUSPENDED });
    b_.CreateBr(test);

    b_.SetInsertPoint(done);
}

// `p.suspend()` (LRM 9.7). On another thread, one store. On this thread, parks immediately.
void BodyEmitter::emit_proc_suspend(llvm::Value* pcb) {
    auto* i32  = b_.getInt32Ty();
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* set  = llvm::BasicBlock::Create(ctx_, "susp.set", fn);
    auto* skip = llvm::BasicBlock::Create(ctx_, "susp.skip", fn);

    llvm::Value* ctlp  = pcb_field<&rt_proc::ctl>(pcb);
    llvm::Value* ctl   = b_.CreateLoad(i32, ctlp);
    llvm::Value* state = b_.CreateAnd(ctl, b_.getInt32(RT_PROC_STATE_MASK));
    // A completed thread cannot be suspended: LRM 9.7 has no transition out of
    // FINISHED or KILLED.
    llvm::Value* over = b_.CreateOr(b_.CreateICmpEQ(state, b_.getInt32(RT_PROC_FINISHED)),
                                    b_.CreateICmpEQ(state, b_.getInt32(RT_PROC_KILLED)));
    b_.CreateCondBr(over, skip, set);

    b_.SetInsertPoint(set);
    llvm::Value* self = pcb_ != nullptr ? b_.CreateICmpEQ(pcb, pcb_) : b_.getFalse();
    llvm::Value* mask =
      b_.CreateOr(b_.CreateAnd(ctl, b_.getInt32(~uint32_t{ RT_PROC_STATE_MASK })), b_.getInt32(RT_PROC_SUSPENDED));
    // A self-suspend also records that no source can wake it.
    b_.CreateStore(b_.CreateOr(mask, b_.CreateSelect(self, b_.getInt32(RT_PROC_SELF_PARKED), b_.getInt32(0))), ctlp);
    emit_proc_status_notify(pcb);
    if (pcb_ != nullptr && coro_.has_value()) {
        auto* mine = llvm::BasicBlock::Create(ctx_, "susp.self", fn);
        b_.CreateCondBr(self, mine, skip);
        b_.SetInsertPoint(mine);
        assert(design_.design_uses_suspend_ && "a suspend op sets DesignUses::process_suspend");
        emit_polls_with_suspend();
        b_.CreateBr(skip);
    } else {
        b_.CreateBr(skip);
    }
    b_.SetInsertPoint(skip);
}

// `p.resume()` (LRM 9.7). Push the thread if its wake already arrived; otherwise resensitize.
void BodyEmitter::emit_proc_resume(llvm::Value* pcb) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* nty  = design_.disable_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    auto* go   = llvm::BasicBlock::Create(ctx_, "resume.go", fn);
    auto* push = llvm::BasicBlock::Create(ctx_, "resume.push", fn);
    auto* skip = llvm::BasicBlock::Create(ctx_, "resume.skip", fn);

    llvm::Value* ctlp = pcb_field<&rt_proc::ctl>(pcb);
    llvm::Value* ctl  = b_.CreateLoad(i32, ctlp);
    b_.CreateCondBr(
      b_.CreateICmpEQ(b_.CreateAnd(ctl, b_.getInt32(RT_PROC_STATE_MASK)), b_.getInt32(RT_PROC_SUSPENDED)), go, skip);

    b_.SetInsertPoint(go);
    llvm::Value* pend = b_.CreateAnd(ctl, b_.getInt32(RT_PROC_WAKE_PENDING | RT_PROC_SELF_PARKED));
    llvm::Value* acts = b_.CreateLoad(ptr, pcb_field<&rt_proc::acts>(pcb));
    // A suspended-while-blocked thread is resensitized: it stays WAITING until the wake (LRM 9.7).
    llvm::Value* runs = b_.CreateOr(b_.CreateICmpNE(pend, b_.getInt32(0)), b_.CreateICmpEQ(acts, null));
    llvm::Value* rest = b_.CreateAnd(
      ctl,
      b_.getInt32(~uint32_t{ RT_PROC_STATE_MASK | RT_PROC_WAKE_PENDING | RT_PROC_SELF_PARKED | RT_PROC_SEEN_WAIT }));
    b_.CreateStore(
      b_.CreateOr(
        rest, b_.CreateSelect(runs, b_.getInt32(RT_PROC_RUNNING), b_.getInt32(RT_PROC_WAITING | RT_PROC_SEEN_WAIT))),
      ctlp);
    emit_proc_status_notify(pcb);
    b_.CreateCondBr(b_.CreateAnd(b_.CreateICmpNE(pend, b_.getInt32(0)),
                                 b_.CreateICmpNE(acts, null)),
                    push, skip);

    b_.SetInsertPoint(push);
    llvm::Value* hdl = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, acts, 2));
    emit_wake_push(b_, hdl, { .kind = RT_TRACE_PROC });
    b_.CreateStore(b_.getInt64(1), b_.CreateLoad(ptr, b_.CreateStructGEP(nty, acts, 4)));
    b_.CreateBr(skip);

    b_.SetInsertPoint(skip);
}

// The end of a park by `await` or `wait fork`. `detached` says the waker took the node off, so
// what was waited for has happened. A wake that left it on is a `kill` or a `disable`, which
// leaves here after `drop` takes the node off (parking again would never end), or is stale.
void BodyEmitter::emit_proc_wait_woken(llvm::Value*               detached,
                                       llvm::function_ref<void()> drop,
                                       llvm::BasicBlock*          park,
                                       llvm::BasicBlock*          done) {
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* early = llvm::BasicBlock::Create(ctx_, "proc.wait.early", fn);
    b_.CreateCondBr(detached, done, early);
    b_.SetInsertPoint(early);
    llvm::Value* pend = emit_abort_pending();
    if (pend == nullptr) {
        b_.CreateBr(park);
        return;
    }
    auto* leave = llvm::BasicBlock::Create(ctx_, "proc.wait.abort", fn);
    b_.CreateCondBr(pend, leave, park);
    b_.SetInsertPoint(leave);
    drop();
    b_.CreateBr(done);
}

// `wait fork` (LRM 9.6.1): park until every immediate child of this thread has completed. The
// node is in this thread's `fork_waiter`, which the last child's completion takes.
void BodyEmitter::lower_wait_fork() {
    if (pcb_ == nullptr || !coro_.has_value()) {
        internal_error("internal: `wait fork` with no calling thread");
    }
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* nty  = event_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    llvm::Value* node = proc_wait_node();
    auto*        arm  = llvm::BasicBlock::Create(ctx_, "waitfork.arm", fn);
    auto*        park = llvm::BasicBlock::Create(ctx_, "waitfork.park", fn);
    auto*        done = llvm::BasicBlock::Create(ctx_, "waitfork.done", fn);
    llvm::Value* kids = b_.CreateLoad(i32, pcb_field<&rt_proc::live_children>(pcb_));
    b_.CreateCondBr(b_.CreateICmpEQ(kids, b_.getInt32(0)), done, arm);

    b_.SetInsertPoint(arm);
    llvm::Value* slot = pcb_field<&rt_proc::fork_waiter>(pcb_);
    b_.CreateStore(parked_handle(b_, coro().handle), b_.CreateStructGEP(nty, node, kNodeHandle));
    b_.CreateStore(sched_ptr_, b_.CreateStructGEP(nty, node, kNodeFlag));
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kNodeNext));
    b_.CreateStore(node, slot);
    b_.CreateBr(park);

    b_.SetInsertPoint(park);
    emit_arm_wake_word();
    emit_suspend("waitfork.resume", { .kind = RT_TRACE_CTL_WAIT_FORK, .rec = pcb_ });
    // The block is this thread's own, so it is still this thread's.
    emit_proc_wait_woken(b_.CreateICmpEQ(b_.CreateLoad(ptr, slot), null),
                         [&] { b_.CreateStore(null, slot); }, park, done);

    b_.SetInsertPoint(done);
}

void BodyEmitter::emit_proc_publish_rng() {
    if (pcb_ == nullptr || rng_slot_ == nullptr) {
        return;
    }
    b_.CreateStore(rng_slot_, pcb_field<&rt_proc::rng>(pcb_));
}

llvm::Value* BodyEmitter::proc_rng_of(llvm::Value* pcb) {
    return b_.CreateLoad(llvm::PointerType::getUnqual(ctx_), pcb_field<&rt_proc::rng>(pcb));
}

void BodyEmitter::lower_proc_ctl(Index i) {
    const auto info = ir_->extra_data<ProcCtlInfo>(ir_->payload(i).extra);
    const auto args = ir_->region(info.args);
    switch (info.op) {
        case ProcOp::Kill:
            lower_proc_kill(proc_pcb_of(must_of(args[0]), i), /*with_self=*/true);
            return;
        case ProcOp::DisableFork:
            if (pcb_ == nullptr) {
                internal_error("internal: `disable fork` with no calling thread");
            }
            // Descendants only: 9.6.3 kills what the caller forked, not the caller.
            lower_proc_kill(pcb_, /*with_self=*/false);
            return;
        case ProcOp::Suspend:
            emit_proc_suspend(proc_pcb_of(must_of(args[0]), i));
            return;
        case ProcOp::Resume:
            emit_proc_resume(proc_pcb_of(must_of(args[0]), i));
            return;
        case ProcOp::Srandom: {
            // LRM 18.14: seed that thread's generator. Same splitmix64 expansion
            // `$urandom(seed)` uses, so a seed means the same thing either way.
            llvm::Value* rng = proc_rng_of(proc_pcb_of(must_of(args[0]), i));
            b_.CreateCall(RUNTIME_FN(rt_urandom_seed),
                          { rng, b_.CreateZExt(cast(must_of(args[1]), 32, false),
                                               b_.getInt64Ty()) });
            return;
        }
        case ProcOp::StateParse: {
            // obj.set_randstate(s) (LRM 18.13.5): parse into the caller-side copy.
            llvm::Value* state = slot_ptr(place(args[0], Access::Read).unguarded());
            llvm::Value* now   = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
            b_.CreateCall(RUNTIME_FN(rt_proc_randstate_set), { state, str_of(args[1]), loc_global(loc_text(i)), now });
            return;
        }
        case ProcOp::RandstateSet: {
            llvm::Value* rng = proc_rng_of(proc_pcb_of(must_of(args[0]), i));
            llvm::Value* now = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
            b_.CreateCall(RUNTIME_FN(rt_proc_randstate_set), { rng, str_of(args[1]), loc_global(loc_text(i)), now });
            return;
        }
        default:
            internal_error("internal: unimplemented process control op");
    }
}

// `p.await()` (LRM 9.7): park until the target thread completes. A loop so a spurious wake
// re-tests.
void BodyEmitter::lower_proc_wait(Index i) {
    const auto info = ir_->extra_data<ProcCtlInfo>(ir_->payload(i).extra);
    const auto args = ir_->region(info.args);
    if (info.op == ProcOp::WaitFork) {
        lower_wait_fork();
        return;
    }
    if (info.op != ProcOp::Await) {
        internal_error("internal: unimplemented process wait op");
    }
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* nty  = event_node_ty();
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* null = llvm::ConstantPointerNull::get(ptr);

    llvm::Value* pcb = proc_pcb_of(must_of(args[0]), i);
    // LRM 9.7: error to await the current process. Checked dynamically.
    if (pcb_ != nullptr) {
        auto* bad  = llvm::BasicBlock::Create(ctx_, "await.self", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "await.other", fn);
        b_.CreateCondBr(b_.CreateICmpEQ(pcb, pcb_), bad, cont);
        b_.SetInsertPoint(bad);
        llvm::Value* now = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
        auto*        call = b_.CreateCall(RUNTIME_FN(rt_proc_await_self), { loc_global(loc_text(i)), now });
        call->addFnAttr(llvm::Attribute::NoReturn);
        call->addFnAttr(llvm::Attribute::Cold);
        b_.CreateUnreachable();
        b_.SetInsertPoint(cont);
    }

    llvm::Value* node = proc_wait_node();
    auto*        link = llvm::BasicBlock::Create(ctx_, "await.link", fn);
    auto*        park = llvm::BasicBlock::Create(ctx_, "await.park", fn);
    auto*        done = llvm::BasicBlock::Create(ctx_, "await.over", fn);
    llvm::Value* state =
      b_.CreateAnd(b_.CreateLoad(i32, pcb_field<&rt_proc::ctl>(pcb)), b_.getInt32(RT_PROC_STATE_MASK));
    // FINISHED (0) or KILLED (4) both mean "completed" for await's purposes.
    llvm::Value* over = b_.CreateOr(b_.CreateICmpEQ(state, b_.getInt32(RT_PROC_FINISHED)),
                                    b_.CreateICmpEQ(state, b_.getInt32(RT_PROC_KILLED)));
    b_.CreateCondBr(over, done, link);

    b_.SetInsertPoint(link);
    emit_wait_link(node, pcb_field<&rt_proc::waiters>(pcb));
    b_.CreateBr(park);

    b_.SetInsertPoint(park);
    // Arm the wake word: parked here this thread is in no other queue.
    emit_arm_wake_word();
    emit_suspend("await.resume", { .kind = RT_TRACE_CTL_AWAIT, .rec = pcb });
    llvm::Value* owner = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kNodeOwner));
    emit_proc_wait_woken(b_.CreateICmpEQ(owner, null), [&] { emit_proc_unlink_node(node); }, park, done);

    b_.SetInsertPoint(done);
}

// Link `node` for this thread at the head of the waiter list whose head word is at `headp`.
void BodyEmitter::emit_wait_link(llvm::Value* node, llvm::Value* headp) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = event_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    llvm::Value* old = b_.CreateLoad(ptr, headp);
    b_.CreateStore(parked_handle(b_, coro().handle), b_.CreateStructGEP(nty, node, kNodeHandle));
    b_.CreateStore(sched_ptr_, b_.CreateStructGEP(nty, node, kNodeFlag));
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kNodePrev));
    b_.CreateStore(old, b_.CreateStructGEP(nty, node, kNodeNext));
    b_.CreateStore(headp, b_.CreateStructGEP(nty, node, kNodeOwner));
    auto* fixup = llvm::BasicBlock::Create(ctx_, "wait.link.fix", fn);
    auto* armed = llvm::BasicBlock::Create(ctx_, "wait.linked", fn);
    b_.CreateCondBr(b_.CreateICmpNE(old, null), fixup, armed);
    b_.SetInsertPoint(fixup);
    b_.CreateStore(node, b_.CreateStructGEP(nty, old, kNodePrev));
    b_.CreateBr(armed);
    b_.SetInsertPoint(armed);
    b_.CreateStore(node, headp);
}

void BodyEmitter::emit_proc_unlink_node(llvm::Value* node) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = event_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    llvm::Value* owner = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kNodeOwner));
    llvm::Value* prev  = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kNodePrev));
    llvm::Value* next  = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kNodeNext));

    auto* has_prev = llvm::BasicBlock::Create(ctx_, "await.unlink.prev", fn);
    auto* no_prev  = llvm::BasicBlock::Create(ctx_, "await.unlink.head", fn);
    auto* mid      = llvm::BasicBlock::Create(ctx_, "await.unlink.mid", fn);
    auto* has_next = llvm::BasicBlock::Create(ctx_, "await.unlink.next", fn);
    auto* tail     = llvm::BasicBlock::Create(ctx_, "await.unlink.done", fn);

    b_.CreateCondBr(b_.CreateICmpNE(prev, null), has_prev, no_prev);
    b_.SetInsertPoint(has_prev);
    b_.CreateStore(next, b_.CreateStructGEP(nty, prev, kNodeNext));
    b_.CreateBr(mid);
    b_.SetInsertPoint(no_prev);
    b_.CreateStore(next, owner);
    b_.CreateBr(mid);
    b_.SetInsertPoint(mid);
    b_.CreateCondBr(b_.CreateICmpNE(next, null), has_next, tail);
    b_.SetInsertPoint(has_next);
    b_.CreateStore(prev, b_.CreateStructGEP(nty, next, kNodePrev));
    b_.CreateBr(tail);
    b_.SetInsertPoint(tail);
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kNodePrev));
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kNodeNext));
}

// -- Wait queue of a built-in synchronization object (LRM 15.3, 15.4) --
// A `semaphore` or `mailbox` is an ordinary class object; its wait queues are two-word FIFO
// (head, tail) members the collector never sees. The node is an event waiter node plus the
// two queue words, so `Leave` can repair the tail.
llvm::StructType* Emitter::sync_node_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(ctx_, { ptr, ptr, ptr, ptr, ptr, ptr });
}

// Frame-resident sync wait node, hoisted to the ramp so CoroSplit spills it. Zeroed at
// allocation because the enqueue guard reads `q_head` before anything has written it.
llvm::Value* BodyEmitter::sync_wait_node(uint32_t site) {
    auto [it, fresh] = coro().sync_nodes.try_emplace(site, nullptr);
    if (fresh) {
        LlvmBuilder  ab(coro().handle->getParent(), std::next(coro().handle->getIterator()));
        llvm::Value* node = entry_alloca(sync_node_ty(), "sync_node");
        ab.CreateStore(llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_)),
                       ab.CreateStructGEP(sync_node_ty(), node, kSyncQHead));
        it->second = node;
    }
    return it->second;
}

llvm::Value* BodyEmitter::sync_word_ptr(Index lv) {
    return lv_handle_ptr(place(lv, Access::Read), HandleUse::Place);
}

llvm::Value* BodyEmitter::sync_word_load(llvm::Value* word) {
    return b_.CreateIntToPtr(b_.CreateLoad(b_.getInt64Ty(), word), llvm::PointerType::getUnqual(ctx_));
}

void BodyEmitter::sync_word_store(llvm::Value* word, llvm::Value* node) {
    b_.CreateStore(b_.CreatePtrToInt(node, b_.getInt64Ty()), word);
}

// Link `node` at the tail (FIFO, LRM 15.3.3 / 15.4.5). A node already on the queue is left
// in place: a woken waiter that re-tests must not go to the back of the line.
void BodyEmitter::emit_sync_enqueue(llvm::Value* node, llvm::Value* qhead, llvm::Value* qtail) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = sync_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    auto*        link = llvm::BasicBlock::Create(ctx_, "sync.link", fn);
    auto*        done = llvm::BasicBlock::Create(ctx_, "sync.linked", fn);
    llvm::Value* onq  = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kSyncQHead));
    b_.CreateCondBr(b_.CreateICmpEQ(onq, null), link, done);

    b_.SetInsertPoint(link);
    b_.CreateStore(parked_handle(b_, coro().handle), b_.CreateStructGEP(nty, node, kSyncHandle));
    b_.CreateStore(sched_ptr_, b_.CreateStructGEP(nty, node, kSyncFlag));
    b_.CreateStore(qhead, b_.CreateStructGEP(nty, node, kSyncQHead));
    b_.CreateStore(qtail, b_.CreateStructGEP(nty, node, kSyncQTail));
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kSyncNext));
    llvm::Value* tail = sync_word_load(qtail);
    b_.CreateStore(tail, b_.CreateStructGEP(nty, node, kSyncPrev));
    auto* append = llvm::BasicBlock::Create(ctx_, "sync.append", fn);
    auto* first  = llvm::BasicBlock::Create(ctx_, "sync.first", fn);
    auto* settle = llvm::BasicBlock::Create(ctx_, "sync.settle", fn);
    b_.CreateCondBr(b_.CreateICmpNE(tail, null), append, first);
    b_.SetInsertPoint(append);
    b_.CreateStore(node, b_.CreateStructGEP(nty, tail, kSyncNext));
    b_.CreateBr(settle);
    b_.SetInsertPoint(first);
    sync_word_store(qhead, node);
    b_.CreateBr(settle);
    b_.SetInsertPoint(settle);
    sync_word_store(qtail, node);
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
}

void BodyEmitter::emit_sync_unlink(llvm::Value* node) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = sync_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    llvm::Value* qhead = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kSyncQHead));
    auto*        work  = llvm::BasicBlock::Create(ctx_, "sync.unlink", fn);
    auto*        skip  = llvm::BasicBlock::Create(ctx_, "sync.unlinked", fn);
    b_.CreateCondBr(b_.CreateICmpNE(qhead, null), work, skip);

    b_.SetInsertPoint(work);
    llvm::Value* qtail = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kSyncQTail));
    llvm::Value* prev  = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kSyncPrev));
    llvm::Value* next  = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, kSyncNext));

    auto* has_prev = llvm::BasicBlock::Create(ctx_, "sync.un.prev", fn);
    auto* no_prev  = llvm::BasicBlock::Create(ctx_, "sync.un.head", fn);
    auto* mid      = llvm::BasicBlock::Create(ctx_, "sync.un.mid", fn);
    b_.CreateCondBr(b_.CreateICmpNE(prev, null), has_prev, no_prev);
    b_.SetInsertPoint(has_prev);
    b_.CreateStore(next, b_.CreateStructGEP(nty, prev, kSyncNext));
    b_.CreateBr(mid);
    b_.SetInsertPoint(no_prev);
    sync_word_store(qhead, next);
    b_.CreateBr(mid);

    b_.SetInsertPoint(mid);
    auto* has_next = llvm::BasicBlock::Create(ctx_, "sync.un.next", fn);
    auto* no_next  = llvm::BasicBlock::Create(ctx_, "sync.un.tail", fn);
    auto* tail     = llvm::BasicBlock::Create(ctx_, "sync.un.done", fn);
    b_.CreateCondBr(b_.CreateICmpNE(next, null), has_next, no_next);
    b_.SetInsertPoint(has_next);
    b_.CreateStore(prev, b_.CreateStructGEP(nty, next, kSyncPrev));
    b_.CreateBr(tail);
    b_.SetInsertPoint(no_next);
    sync_word_store(qtail, prev);
    b_.CreateBr(tail);

    b_.SetInsertPoint(tail);
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kSyncPrev));
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kSyncNext));
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kSyncQHead));
    b_.CreateBr(skip);
    b_.SetInsertPoint(skip);
}

// Wake the queue's head, or every waiter. Each woken thread re-tests; a spurious wake costs
// one activation.
void BodyEmitter::emit_sync_wake(llvm::Value* qhead, bool all) {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* nty  = sync_node_ty();
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    const auto wake_one = [&](llvm::Value* n) {
        auto* push = llvm::BasicBlock::Create(ctx_, "sync.wake.push", fn);
        auto* skip = llvm::BasicBlock::Create(ctx_, "sync.wake.skip", fn);
        llvm::Value* hdl  = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, n, kSyncHandle));
        llvm::Value* flag = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, n, kSyncFlag));
        b_.CreateCondBr(b_.CreateICmpEQ(b_.CreateLoad(sched_word_ty(), flag), b_.getInt64(0)), push,
                        skip);
        b_.SetInsertPoint(push);
        emit_wake_push(b_, hdl, { .kind = RT_TRACE_SYNC, .obj = qhead });
        b_.CreateStore(b_.getInt64(1), flag);
        b_.CreateBr(skip);
        b_.SetInsertPoint(skip);
    };

    if (!all) {
        auto*        one  = llvm::BasicBlock::Create(ctx_, "sync.wake.one", fn);
        auto*        done = llvm::BasicBlock::Create(ctx_, "sync.wake.done", fn);
        llvm::Value* head = sync_word_load(qhead);
        b_.CreateCondBr(b_.CreateICmpNE(head, null), one, done);
        b_.SetInsertPoint(one);
        wake_one(head);
        b_.CreateBr(done);
        b_.SetInsertPoint(done);
        return;
    }

    auto*        walk  = llvm::BasicBlock::Create(ctx_, "sync.wake.walk", fn);
    auto*        body  = llvm::BasicBlock::Create(ctx_, "sync.wake.node", fn);
    auto*        done  = llvm::BasicBlock::Create(ctx_, "sync.wake.done", fn);
    llvm::Value* first = sync_word_load(qhead);
    auto*        pre   = b_.GetInsertBlock();
    b_.CreateBr(walk);

    b_.SetInsertPoint(walk);
    llvm::PHINode* n = b_.CreatePHI(ptr, 2, "n");
    n->addIncoming(first, pre);
    b_.CreateCondBr(b_.CreateICmpNE(n, null), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* nxt = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, n, kSyncNext));
    wake_one(n);
    n->addIncoming(nxt, b_.GetInsertBlock());
    b_.CreateBr(walk);

    b_.SetInsertPoint(done);
}

// Park on a sync queue. The abort test is here rather than lower_region's poll because the
// retest loop re-parks without reaching the instruction end.
void BodyEmitter::lower_sync_wait(Index i) {
    if (!coro_.has_value() || sched_ptr_ == nullptr) {
        internal_error("internal: a blocking synchronization method with no thread");
    }
    const auto info = ir_->extra_data<SyncInfo>(ir_->payload(i).extra);
    const auto args = ir_->region(info.args);
    if (args.size() != 2) {
        internal_error("internal: sync_wait takes a head and a tail word");
    }
    llvm::Value* qhead = sync_word_ptr(args[0]);
    llvm::Value* qtail = sync_word_ptr(args[1]);
    llvm::Value* node  = sync_wait_node(info.site);

    emit_sync_enqueue(node, qhead, qtail);
    emit_arm_wake_word();
    emit_suspend("coro.sync_resume", { .kind = RT_TRACE_CTL_SYNC, .rec = qhead });
    if (llvm::Value* aborting = emit_abort_pending(); aborting != nullptr) {
        auto* fn    = b_.GetInsertBlock()->getParent();
        auto* leave = llvm::BasicBlock::Create(ctx_, "sync.abort", fn);
        auto* alive = llvm::BasicBlock::Create(ctx_, "sync.alive", fn);
        b_.CreateCondBr(aborting, leave, alive);
        b_.SetInsertPoint(leave);
        // Off the queue before the poll exits: nothing may point into an unwinding frame.
        emit_sync_unlink(node);
        // Hand off: an aborting thread may be the head; the resource it was about to take stays.
        emit_sync_wake(qhead, /*all=*/false);
        b_.CreateBr(alive);
        b_.SetInsertPoint(alive);
    }
    llvm::Value* head = b_.CreateICmpEQ(sync_word_load(qhead), node);
    set_value(i, two_val(head));
}

void BodyEmitter::lower_sync_ctl(Index i) {
    const auto info = ir_->extra_data<SyncInfo>(ir_->payload(i).extra);
    const auto args = ir_->region(info.args);
    if (args.size() != 2) {
        internal_error("internal: sync_ctl takes a head and a tail word");
    }
    llvm::Value* qhead = sync_word_ptr(args[0]);
    switch (info.op) {
        case SyncOp::Leave:
            emit_sync_unlink(sync_wait_node(info.site));
            // A `put` of several keys may satisfy several waiters; only the leaver knows.
            emit_sync_wake(qhead, /*all=*/false);
            return;
        case SyncOp::WakeHead:
            emit_sync_wake(qhead, /*all=*/false);
            return;
        case SyncOp::WakeAll:
            emit_sync_wake(qhead, /*all=*/true);
            return;
        case SyncOp::Park:
            internal_error("internal: Park is SyncWait's op, not SyncCtl's");
    }
}

llvm::GlobalVariable* Emitter::disable_table(llvm::GlobalVariable*& gv,
                                             const char*            name,
                                             llvm::Type*            elem,
                                             llvm::Constant*        init) {
    if (gv == nullptr) {
        const auto n  = static_cast<size_t>(mod_.disable_targets);
        auto*      ty = llvm::ArrayType::get(elem, n);
        // Defined in the root unit and referenced through sym() to avoid cross-module references.
        gv = new llvm::GlobalVariable(root_env_.llmod, ty, false, llvm::GlobalValue::InternalLinkage,
                                      llvm::ConstantArray::get(ty, std::vector<llvm::Constant*>(n, init)),
                                      std::string("clotho.disable.") + name);
    }
    return gv;
}

llvm::Value* BodyEmitter::disable_target_value(uint32_t t) {
    const auto [owner, ordinal] = design_.tree_.disable_home(t);
    if (owner == SignalSlot::no_anchor) {
        return b_.getInt32(t);
    }
    if (owner == own_anchor_ && own_ctx_ != nullptr) {
        return ctx_field(owner, RecordPart::Disable, ordinal);
    }
    design_.taint("names a disable target of another instance");
    return b_.getInt32(t);
}

llvm::Value* BodyEmitter::disable_slot(LlvmBuilder&           b,
                                       llvm::GlobalVariable*& gv,
                                       const char*            name,
                                       llvm::Type*            elem,
                                       llvm::Constant*        init,
                                       uint32_t               target) {
    auto* ty = llvm::ArrayType::get(elem, static_cast<size_t>(mod_.disable_targets));
    return b.CreateInBoundsGEP(ty, design_.sym(disable_table(gv, name, elem, init)),
                               { b.getInt32(0), disable_target_value(target) });
}

// One live activation of a disable-targeted task (LRM 9.6.2): { next, prev, handle, park_slot,
// sched_flag, abort }. A list (not a single slot) is what 'all activations' requires.
llvm::StructType* DesignEmitter::disable_node_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    // With process suspend: add the PCB for disable-of-suspended-thread handling.
    if (design_uses_suspend_) {
        return llvm::StructType::get(ctx_, { ptr, ptr, ptr, ptr, ptr, b_.getInt32Ty(), ptr });
    }
    return llvm::StructType::get(ctx_, { ptr, ptr, ptr, ptr, ptr, b_.getInt32Ty() });
}

llvm::Value* BodyEmitter::disable_head_ptr(LlvmBuilder& b, uint32_t t) {
    auto* ptr_ty = llvm::PointerType::getUnqual(ctx_);
    return disable_slot(b, decls_.disable_head_gv, "head", ptr_ty, llvm::ConstantPointerNull::get(ptr_ty), t);
}

void BodyEmitter::emit_disable_link(uint32_t target, llvm::Value* node, llvm::Value* flag, bool ends_thread) {
    auto* nty  = design_.disable_node_ty();
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    llvm::Value* head = disable_head_ptr(b_, target);
    llvm::Value* old  = b_.CreateLoad(ptr, head);
    b_.CreateStore(parked_handle(b_, coro().handle), b_.CreateStructGEP(nty, node, 2));
    b_.CreateStore(awaiter(), b_.CreateStructGEP(nty, node, 3));
    b_.CreateStore(flag != nullptr ? flag : sched_ptr_, b_.CreateStructGEP(nty, node, 4));
    b_.CreateStore(b_.getInt32(0), b_.CreateStructGEP(nty, node, 5));
    if (design_.design_uses_suspend_) {
        b_.CreateStore(ends_thread && pcb_ != nullptr ? static_cast<llvm::Value*>(pcb_) : null,
                       b_.CreateStructGEP(nty, node, 6));
    }
    b_.CreateStore(old, b_.CreateStructGEP(nty, node, 0));
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, 1));

    auto* has  = llvm::BasicBlock::Create(ctx_, "disable.link.prev", fn);
    auto* done = llvm::BasicBlock::Create(ctx_, "disable.link.done", fn);
    b_.CreateCondBr(b_.CreateICmpNE(old, null), has, done);
    b_.SetInsertPoint(has);
    b_.CreateStore(node, b_.CreateStructGEP(nty, old, 1));
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
    b_.CreateStore(node, head);
    emit_trace_block(coro().handle, head, flag != nullptr ? RT_TRACE_BLOCK_RAMP : RT_TRACE_BLOCK_ENTER);
}

void BodyEmitter::emit_disable_unlink(uint32_t target, llvm::Value* node) {
    auto* nty  = design_.disable_node_ty();
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* null = llvm::ConstantPointerNull::get(ptr);
    auto* fn   = b_.GetInsertBlock()->getParent();

    llvm::Value* next = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, 0));
    llvm::Value* prev = b_.CreateLoad(ptr, b_.CreateStructGEP(nty, node, 1));

    auto* has_prev = llvm::BasicBlock::Create(ctx_, "disable.unlink.prev", fn);
    auto* no_prev  = llvm::BasicBlock::Create(ctx_, "disable.unlink.head", fn);
    auto* tail     = llvm::BasicBlock::Create(ctx_, "disable.unlink.next", fn);
    b_.CreateCondBr(b_.CreateICmpNE(prev, null), has_prev, no_prev);

    b_.SetInsertPoint(has_prev);
    b_.CreateStore(next, b_.CreateStructGEP(nty, prev, 0));
    b_.CreateBr(tail);

    b_.SetInsertPoint(no_prev);
    b_.CreateStore(next, disable_head_ptr(b_, target));
    b_.CreateBr(tail);

    b_.SetInsertPoint(tail);
    auto* has_next = llvm::BasicBlock::Create(ctx_, "disable.unlink.back", fn);
    auto* done     = llvm::BasicBlock::Create(ctx_, "disable.unlink.done", fn);
    b_.CreateCondBr(b_.CreateICmpNE(next, null), has_next, done);
    b_.SetInsertPoint(has_next);
    b_.CreateStore(prev, b_.CreateStructGEP(nty, next, 1));
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
    emit_trace_block(coro().handle, disable_head_ptr(b_, target), RT_TRACE_BLOCK_EXIT);
}

} // namespace clotho::ir::backend
