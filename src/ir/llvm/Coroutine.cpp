// The parts every coroutine has: its frame and the collector's link to it, the cleanup, the
// switch at each suspend, and the lists its activation is on while the body runs. A process
// and a task differ in what they put between these.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// The sim owns frame memory, so that a frame outlives the call that makes it while the
// coroutine is suspended.
void BodyEmitter::open_coroutine(bool may_hold_gc_ref) {
    auto* const ptr_ty   = raw_ptr_ty();
    auto* const null     = llvm::ConstantPointerNull::get(ptr_ty);
    auto* const entry    = b_.GetInsertBlock();
    auto* const alloc_bb = llvm::BasicBlock::Create(ctx_, "coro.alloc", fn_);
    auto* const begin_bb = llvm::BasicBlock::Create(ctx_, "coro.begin", fn_);

    coro().id  = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_id), { b_.getInt32(0), null, null, null });
    auto* need = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_alloc), { coro().id });
    // Over-allocate by coro.align because CoroSplit lays out fields past coro.size for
    // over-aligned frames. The collector's link needs the byte count also where the
    // allocation is elided, so it is then computed in the entry block.
    llvm::Value* size        = nullptr;
    llvm::Value* align       = nullptr;
    const auto   frame_bytes = [&] {
        size  = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_size, { b_.getInt64Ty() }), {});
        align = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_align, { b_.getInt64Ty() }), {});
    };
    if (may_hold_gc_ref) {
        frame_bytes();
    }
    b_.CreateCondBr(need, alloc_bb, begin_bb);

    b_.SetInsertPoint(alloc_bb);
    if (!may_hold_gc_ref) {
        frame_bytes();
    }
    auto* mem = b_.CreateCall(RUNTIME_FN(rt_alloc), { b_.CreateAdd(size, align) });
    b_.CreateBr(begin_bb);

    b_.SetInsertPoint(begin_bb);
    auto* frame = b_.CreatePHI(ptr_ty, 2);
    frame->addIncoming(null, entry);
    frame->addIncoming(mem, alloc_bb);
    coro().handle = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_begin), { coro().id, frame });
    if (may_hold_gc_ref) {
        emit_gc_frame_link(size);
    }
}

void BodyEmitter::suspend_ramp() {
    auto* const ramp_end = b_.GetInsertBlock();
    auto* const none     = llvm::ConstantTokenNone::get(ctx_);
    auto* const null     = llvm::ConstantPointerNull::get(raw_ptr_ty());

    coro().trap_bb    = llvm::BasicBlock::Create(ctx_, "coro.trap", fn_);
    auto* free_bb     = llvm::BasicBlock::Create(ctx_, "coro.free", fn_);
    coro().cleanup_bb = llvm::BasicBlock::Create(ctx_, "coro.cleanup", fn_);
    coro().ret_bb     = llvm::BasicBlock::Create(ctx_, "coro.ret", fn_);

    b_.SetInsertPoint(coro().cleanup_bb);
    if (coro().gc_frame_node != nullptr) {
        emit_gc_frame_unlink();
    }
    if (owns_gen_cell_) {
        // The child ends: its pending reports can no longer be flushed and mature. That it ended by
        // `kill` or `disable fork` is no flush point (docs/lrm/18.md). A `disable` around the fork
        // is one, but until #705 is fixed the reports are kept then too.
        b_.CreateCall(RUNTIME_FN(rt_gen_cell_free), { b_.CreateLoad(raw_ptr_ty(), gen_slot_) });
    }
    auto* freed = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_free), { coro().id, coro().handle });
    b_.CreateCondBr(b_.CreateICmpNE(freed, null), free_bb, coro().ret_bb);

    b_.SetInsertPoint(free_bb);
    b_.CreateCall(RUNTIME_FN(rt_free), { freed });
    b_.CreateBr(coro().ret_bb);

    // Ends the coroutine and returns the handle to whoever resumed it.
    b_.SetInsertPoint(coro().ret_bb);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_end), { coro().handle, b_.getFalse(), none });
    b_.CreateRet(coro().handle);

    // The ramp suspends before the body and returns the handle, so that starting a coroutine
    // and waking it are both a coro.resume.
    b_.SetInsertPoint(ramp_end);
    auto* start_bb = llvm::BasicBlock::Create(ctx_, "coro.start", fn_);
    emit_coro_suspend(none, /*final=*/false, start_bb);
    b_.SetInsertPoint(start_bb);
}

void BodyEmitter::open_activation() {
    // LRM 9.6.2. A fork branch joins its lists in the ramp instead, so that a `disable`
    // reaches it while it is queued.
    if (in_subroutine() && cur_fn_->disable_target != kNoDisableTarget) {
        emit_disable_link(cur_fn_->disable_target, coro().disable_nodes.front().second, nullptr, /*ends_thread=*/false);
    }
    emit_pcb_acts_link();
}

void BodyEmitter::close_activation(llvm::function_ref<void()> copy_out) {
    // Off every `disable` list before anything can wake the thread.
    for (const auto& [target, node] : coro().disable_nodes) {
        emit_disable_unlink(target, node);
    }
    copy_out();
    release_body_values(); // the copy-out reads them
    // Off the thread's activation stack before the frame goes away: a `kill` walking it must
    // never reach a dead frame.
    emit_pcb_acts_unlink();
    emit_fork_record_abandon();
    if (in_subroutine() && cur_fn_->is_fork_child) {
        // A fork child is a thread (LRM 9.7): publish FINISHED, wake `await`ers and a parent
        // in `wait fork`. A `disable`-ended one is KILLED.
        emit_proc_disable_kill();
    }
    if (completes_pcb_) {
        emit_proc_complete();
    }
}

void BodyEmitter::close_coroutine() {
    emit_trace_end(coro().handle);
    emit_coro_suspend(llvm::ConstantTokenNone::get(ctx_), /*final=*/true, coro().trap_bb);
    b_.SetInsertPoint(coro().trap_bb);
    b_.CreateUnreachable();
}

void BodyEmitter::emit_coro_suspend(llvm::Value* save, bool final, llvm::BasicBlock* resumed) {
    auto* susp = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { save, b_.getInt1(final) });
    auto* sw   = b_.CreateSwitch(susp, coro().ret_bb, 2);
    sw->addCase(b_.getInt8(0), resumed);
    sw->addCase(b_.getInt8(1), coro().cleanup_bb);
}

} // namespace clotho::ir::backend
