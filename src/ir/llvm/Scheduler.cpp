
#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

// With a remote `disable`, each arm allocates a fresh heap record so an abandoned timer
// cannot alias a later delay, and `state` claims the park (0 armed, 1 claimed) because
// the scheduled flag stays set mid-body.
llvm::StructType* Backend::awaiter_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    if (!park_claim_wanted()) {
        return llvm::StructType::get(ctx_, { ptr, ptr, ptr });
    }
    return llvm::StructType::get(ctx_, { ptr, ptr, ptr, ptr, b_.getInt32Ty() });
}

// Placed after coro.begin so CoroSplit spills it into the frame.
llvm::Value* Backend::awaiter() {
    if (awaiter_ == nullptr) {
        // Use the block+iterator form so this works when coro.begin is the last instruction.
        llvm::IRBuilder<> ab(coro_begin_->getParent(), std::next(coro_begin_->getIterator()));
        if (park_claim_wanted()) {
            awaiter_ = ab.CreateAlloca(llvm::PointerType::getUnqual(ctx_), nullptr, "park_rec");
            ab.CreateStore(llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_)), awaiter_);
        } else {
            awaiter_ = ab.CreateAlloca(awaiter_ty(), nullptr, "awaiter");
        }
    }
    return awaiter_;
}

// JIT-local forwarder for a native wheel-expiry callback: JITLink mis-relocates a
// runtime symbol address stored in memory on AArch64 COFF, so materialize this local
// wrapper instead.
llvm::Function* Backend::native_cb_trampoline(const char* name, llvm::FunctionCallee target, llvm::Function*& cache) {
    if (cache == nullptr) {
        InRoot in_root(*this);
        auto*  ptr  = llvm::PointerType::getUnqual(ctx_);
        auto*  fnty = llvm::FunctionType::get(b_.getVoidTy(), { ptr, ptr }, false);
        cache       = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, name, env_->llmod);

        llvm::IRBuilder<> tb(ctx_);
        tb.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", cache));
        tb.CreateCall(env_->llmod.getOrInsertFunction(target.getCallee()->getName(), target.getFunctionType()),
                      { cache->getArg(0), cache->getArg(1) });
        tb.CreateRetVoid();
    }
    return sym(cache);
}

llvm::Function* Backend::intra_cb_trampoline() {
    return native_cb_trampoline("clotho.intra_cb", RUNTIME_FN(rt_intra_cb), decls_.intra_cb_tramp);
}

llvm::Function* Backend::inertial_cb_trampoline() {
    return native_cb_trampoline("clotho.inertial_cb", RUNTIME_FN(rt_inertial_cb), decls_.inertial_cb_tramp);
}

llvm::Function* Backend::enqueue_trampoline() {
    if (decls_.enqueue_fn == nullptr) {
        InRoot in_root(*this);
        build_enqueue_trampoline();
    }
    return sym(decls_.enqueue_fn);
}

void Backend::build_enqueue_trampoline() {
    auto* ptr   = llvm::PointerType::getUnqual(ctx_);
    auto* fnty  = llvm::FunctionType::get(b_.getVoidTy(), { ptr, ptr }, false);
    decls_.enqueue_fn = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, "clotho.enqueue_timer", env_->llmod);

    llvm::IRBuilder<> tb(ctx_);
    tb.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", decls_.enqueue_fn));
    if (!park_claim_wanted()) {
        llvm::Value* hp  = tb.CreateStructGEP(awaiter_ty(), decls_.enqueue_fn->getArg(0), 2);
        llvm::Value* hdl = tb.CreateLoad(ptr, hp);
        emit_wake_push(tb, hdl, { .kind = RT_TRACE_TIMER });
        tb.CreateRetVoid();
        return;
    }
    // With a remote `disable`, whoever claims the record pushes; the loser only frees it.
    auto*        rec   = decls_.enqueue_fn->getArg(0);
    auto*        aw    = awaiter_ty();
    auto*        fn    = decls_.enqueue_fn;
    auto*        mine  = llvm::BasicBlock::Create(ctx_, "timer.claim", fn);
    auto*        done  = llvm::BasicBlock::Create(ctx_, "timer.done", fn);
    llvm::Value* state = tb.CreateLoad(tb.getInt32Ty(), tb.CreateStructGEP(aw, rec, 4));
    tb.CreateCondBr(tb.CreateICmpEQ(state, tb.getInt32(0)), mine, done);

    tb.SetInsertPoint(mine);
    tb.CreateStore(tb.getInt32(1), tb.CreateStructGEP(aw, rec, 4));
    // Mark the activation parked so a later `disable` uses the scheduled flag.
    tb.CreateStore(llvm::ConstantPointerNull::get(ptr),
                   tb.CreateLoad(ptr, tb.CreateStructGEP(aw, rec, 3)));
    emit_wake_push(tb, tb.CreateLoad(ptr, tb.CreateStructGEP(aw, rec, 2)), { .kind = RT_TRACE_TIMER });
    tb.CreateBr(done);

    tb.SetInsertPoint(done);
    tb.CreateCall(RUNTIME_FN(rt_free), { rec });
    tb.CreateRetVoid();
}

// LRM 24.3.1, 24.5. Shared bodies read the calling thread's home region at each park.
void Backend::emit_suspend(const char* label, const TracePark& park) {
    // LRM 9.7.
    emit_proc_state(kProcRunning, kProcWaiting);
    llvm::Constant* control = emit_trace_park(park);
    emit_proc_park_notify();
    auto* save   = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_save), { hdl_ });
    auto* susp   = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { save, b_.getFalse() });
    auto* resume = llvm::BasicBlock::Create(ctx_, label, fn_);
    auto* sw     = b_.CreateSwitch(susp, coro_ret_bb_, 2);
    sw->addCase(b_.getInt8(0), resume);
    sw->addCase(b_.getInt8(1), coro_cleanup_bb_);
    b_.SetInsertPoint(resume);
    emit_proc_state(kProcWaiting, kProcRunning);
    // Re-link the frame for young collection if a collection retired it while parked.
    emit_gc_frame_resumed();
    if (decls_.gen_gv != nullptr) {
        if (llvm::Value* gen = body_gen(); gen != nullptr) {
            store_gen(gen);
        }
    }
    emit_trace_resume(hdl_, control);
}

llvm::Constant* Backend::ramp_arg(uint32_t s) {
    const uint32_t aid = group_unit_anchor_[sched_[s].rows.front()];
    if (sched_[s].thunk || aid == SignalSlot::no_anchor) {
        return sym(state_global_);
    }
    return ensure_ctx(anchors_[aid]);
}

// LRM 24.3. Design-wide count of incomplete program `initial` procedures.
llvm::Constant* Backend::program_live_ptr() {
    if (decls_.program_live_gv == nullptr) {
        auto* i32        = llvm::Type::getInt32Ty(ctx_);
        decls_.program_live_gv = new llvm::GlobalVariable(root_env_->llmod, i32, false,
                                                    llvm::GlobalValue::InternalLinkage,
                                                    llvm::ConstantInt::get(i32, queries_.program_proc_count()),
                                                    "clotho.program_live");
    }
    return sym(decls_.program_live_gv);
}

// LRM 24.3. Partitioned per program instance (`Process::scope`).
void Backend::build_program_instances() {
    const auto   all   = mod_.processes();
    const size_t nproc = all.size();
    sched_state_.program_inst_procs.clear();
    sched_state_.program_inst_of_proc.clear();
    if (!queries_.has_program_initial()) {
        return;
    }
    sched_state_.program_inst_of_proc.assign(nproc, kNoProgramInst);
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
            sched_state_.program_inst_procs.emplace_back();
        }
        sched_state_.program_inst_of_proc[k] = inst;
        sched_state_.program_inst_procs[inst].push_back(k);
    }
}

// LRM 24.7. kNoProgramInst (ignored), <inst> (owned), or kAmbiguousProgramInst (refused).
void Backend::build_program_exit_owners() {
    const size_t nfn = mod_.function_count();
    sched_state_.program_exit_owner.assign(nfn, kNoProgramInst);
    if (sched_state_.program_inst_procs.empty()) {
        return;
    }
    std::vector<FunctionId> work;
    // Per-instance visit stamp so an ambiguous node does not hide functions behind it.
    std::vector<uint32_t> stamp(nfn, kNoProgramInst);
    for (uint32_t inst = 0; inst < sched_state_.program_inst_procs.size(); ++inst) {
        work.clear();
        for (const uint32_t p : sched_state_.program_inst_procs[inst]) {
            collect_callees(mod_.processes()[p].ir, work);
        }
        while (!work.empty()) {
            const auto f = static_cast<uint32_t>(work.back());
            work.pop_back();
            if (stamp[f] == inst) {
                continue;
            }
            stamp[f]               = inst;
            sched_state_.program_exit_owner[f] = sched_state_.program_exit_owner[f] == kNoProgramInst ? inst : kAmbiguousProgramInst;
            collect_callees(mod_.function(static_cast<FunctionId>(f)).ir, work);
        }
    }
    // LRM 24.7, 24.3.1. Non-`initial` processes (including reactive continuous ones) seed the ignored arm.
    work.clear();
    for (const Process& p : mod_.processes()) {
        if (p.activation != Activation::Reactive) {
            collect_callees(p.ir, work);
        }
    }
    std::vector<bool> from_design(nfn, false);
    while (!work.empty()) {
        const auto f = static_cast<uint32_t>(work.back());
        work.pop_back();
        if (from_design[f]) {
            continue;
        }
        from_design[f] = true;
        if (sched_state_.program_exit_owner[f] != kNoProgramInst) {
            sched_state_.program_exit_owner[f] = kAmbiguousProgramInst;
        }
        collect_callees(mod_.function(static_cast<FunctionId>(f)).ir, work);
    }
}

uint32_t Backend::program_exit_owner_of(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < sched_state_.program_exit_owner.size() ? sched_state_.program_exit_owner[k] : kNoProgramInst;
}

uint32_t Backend::program_inst_anchor(uint32_t inst) const {
    const uint32_t first = sched_state_.program_inst_procs[inst].front();
    return proc_sched_anchor_[first];
}

uint32_t Backend::program_exit_relation(FunctionId id, uint32_t anchor) const {
    const uint32_t owner = program_exit_owner_of(id);
    if (owner == kNoProgramInst || owner == kAmbiguousProgramInst) {
        return owner;
    }
    return program_inst_anchor(owner) == anchor ? kOwnProgramInst : owner;
}

llvm::Value* Backend::program_inst_value(uint32_t inst) {
    const uint32_t pa = program_inst_anchor(inst);
    if (pa != SignalSlot::no_anchor && pa == own_anchor_ && own_ctx_ != nullptr) {
        Anchor& a = anchors_[pa];
        return ctx_field(a, a.ctx_prog_base, b_.getInt32Ty());
    }
    if (pa != SignalSlot::no_anchor) {
        taint("names a program instance of another instance");
    }
    return b_.getInt32(inst);
}

// LRM 24.7. Do not decrement counters here; every marked `initial` reaches program.end
// through its abort exit and is counted once.
void Backend::lower_program_exit(Index i) {
    (void)i; // no payload: the owner is a property of the body, not of the call
    if (cur_program_inst_ == kNoProgramInst) {
        // LRM 24.7. No program `initial` reaches this subroutine, so ignore.
        return;
    }
    if (cur_program_inst_ == kAmbiguousProgramInst) {
        // TODO: `$exit` in a subroutine reached by multiple thread origins (LRM 24.7).
        throw BackendError{ "`$exit` in a subroutine reachable from more than one program "
                            "instance's `initial` procedures, or from an `initial` and from "
                            "code that is not one, is not supported: LRM 24.7 answers by "
                            "where the calling thread originates and this body is lowered "
                            "once for every caller" };
    }
    llvm::BasicBlock* exit = proc_abort_exit();
    if (exit == nullptr) {
        // TODO: `$exit` inside a function (needs a caller poll like may_finish_).
        throw BackendError{ "`$exit` inside a function is not supported: the function has no "
                            "abort exit, so its caller would keep running past the point "
                            "LRM 24.7 ends the thread" };
    }
    if (pcb_ == nullptr) {
        throw BackendError{ "internal: `$exit` with no thread control block" };
    }
    // LRM 24.7. with_self marks the `initial` itself; suppress branch_on_self to finish all walks.
    for (const uint32_t p : sched_state_.program_inst_procs[cur_program_inst_]) {
        lower_proc_kill(proc_pcb_slot(p), /*with_self=*/true, /*branch_on_self=*/false);
    }
    lower_proc_kill(program_root_pcb(program_inst_value(cur_program_inst_)),
                    /*with_self=*/false,
                    /*branch_on_self=*/false);
    // The running caller exits through program.end or its epilogue because kill skips its own block.
    b_.CreateBr(leave_blocks(0, exit));
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "exit.dead", fn_));
}

uint32_t Backend::program_inst_of(uint32_t proc_index) const {
    return proc_index < sched_state_.program_inst_of_proc.size() ? sched_state_.program_inst_of_proc[proc_index] : kNoProgramInst;
}

// LRM 24.3.
llvm::Value* Backend::program_inst_live_ptr(llvm::Value* inst) {
    if (decls_.program_inst_live_gv == nullptr) {
        auto* i32 = llvm::Type::getInt32Ty(ctx_);
        auto* ty  = llvm::ArrayType::get(i32, std::max<size_t>(sched_state_.program_inst_procs.size(), 1));
        std::vector<llvm::Constant*> init;
        init.reserve(sched_state_.program_inst_procs.size());
        for (const std::vector<uint32_t>& procs : sched_state_.program_inst_procs) {
            init.push_back(llvm::ConstantInt::get(i32, procs.size()));
        }
        if (init.empty()) {
            init.push_back(llvm::ConstantInt::get(i32, 0));
        }
        decls_.program_inst_live_arr_ty = ty;
        decls_.program_inst_live_gv     = new llvm::GlobalVariable(root_env_->llmod,
                                                             ty,
                                                             false,
                                                             llvm::GlobalValue::InternalLinkage,
                                                             llvm::ConstantArray::get(ty, init),
                                                             "clotho.program_inst_live");
    }
    return b_.CreateInBoundsGEP(decls_.program_inst_live_arr_ty, sym(decls_.program_inst_live_gv), { b_.getInt32(0), inst });
}

// LRM 24.3.
void Backend::emit_program_end(uint32_t proc_index) {
    auto*          i32  = b_.getInt32Ty();
    const uint32_t inst = program_inst_of(proc_index);
    if (inst == kNoProgramInst) {
        throw BackendError{ "internal: a program `initial` with no program instance" };
    }

    // Emitted only when design_uses_process_ is true.
    if (pcb_ != nullptr) {
        // Re-parent live descendants onto the instance's termination root before testing the count,
        // so rt_proc_complete does not lose them and one subtree walk covers them all.
        llvm::Value* inst_value = program_inst_value(inst);
        llvm::Value* root       = program_root_pcb(inst_value);
        b_.CreateCall(RUNTIME_FN(rt_proc_adopt), { root, pcb_ });
        llvm::Value* ilive = program_inst_live_ptr(inst_value);
        llvm::Value* ni    = b_.CreateSub(b_.CreateLoad(i32, ilive), b_.getInt32(1));
        b_.CreateStore(ni, ilive);
        auto* term = llvm::BasicBlock::Create(ctx_, "program.inst.last", fn_);
        auto* rest = llvm::BasicBlock::Create(ctx_, "program.inst.more", fn_);
        b_.CreateCondBr(b_.CreateICmpEQ(ni, b_.getInt32(0)), term, rest);

        b_.SetInsertPoint(term);
        // LRM 9.7, 9.6.3. Run before the implicit $finish below.
        lower_proc_kill(root, /*with_self=*/false);
        b_.CreateBr(rest);
        b_.SetInsertPoint(rest);
    }

    llvm::Value* live = program_live_ptr();
    llvm::Value* n    = b_.CreateSub(b_.CreateLoad(i32, live), b_.getInt32(1));
    b_.CreateStore(n, live);
    auto* last = llvm::BasicBlock::Create(ctx_, "program.last", fn_);
    auto* more = llvm::BasicBlock::Create(ctx_, "program.more", fn_);
    b_.CreateCondBr(b_.CreateICmpEQ(n, b_.getInt32(0)), last, more);

    b_.SetInsertPoint(last);
    llvm::Value* now = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    b_.CreateCall(RUNTIME_FN(rt_finish_coop),
                  { b_.CreateGlobalString("implicit $finish from program"), now, b_.getInt32(0) });
    if (sched_state_.active_head_gv != nullptr) {
        b_.CreateStore(b_.CreateLoad(i32, sym(sched_state_.active_tail_gv)), sym(sched_state_.active_head_gv));
    }
    if (sched_state_.reactive_head_gv != nullptr) {
        b_.CreateStore(b_.CreateLoad(i32, sym(sched_state_.reactive_tail_gv)), sym(sched_state_.reactive_head_gv));
    }
    if (sched_state_.reactive_cont_head_gv != nullptr) {
        b_.CreateStore(b_.CreateLoad(i32, sym(sched_state_.reactive_cont_tail_gv)), sym(sched_state_.reactive_cont_head_gv));
    }
    if (sched_state_.re_inactive_top_gv != nullptr) {
        b_.CreateStore(b_.getInt32(0), sym(sched_state_.re_inactive_top_gv));
    }
    b_.CreateBr(more);
    b_.SetInsertPoint(more);
}

// -- Top-level entry --
void Backend::emit_main(const std::vector<llvm::Function*>& procs) {
    own_anchor_ = SignalSlot::no_anchor; // startup code addresses absolutely
    auto* ptr_ty  = llvm::PointerType::getUnqual(ctx_);
    auto* subfnty = llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty, ptr_ty }, false);

    // Split out so rt_sim_run can run final blocks on both natural drain and $finish.
    auto* drain = llvm::Function::Create(subfnty, llvm::Function::InternalLinkage, "sim_drain", env_->llmod);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", drain));
    emit_active_run(drain->getArg(0), drain->getArg(1), procs);
    b_.CreateRetVoid();

    // LRM 9.2.3.
    auto* finals = llvm::Function::Create(subfnty, llvm::Function::InternalLinkage, "sim_finals", env_->llmod);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", finals));
    emit_run_once(Activation::Final, finals->getArg(1), procs);
    b_.CreateRetVoid();

    // Mirrors `rt_design` in Runtime.h.
    {
        auto* top     = llvm::ConstantDataArray::getString(ctx_, mod_.top_name);
        auto* top_var = new llvm::GlobalVariable(
          env_->llmod, top->getType(), true, llvm::GlobalValue::PrivateLinkage, top, "clotho.design.top");
        top_var->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
        auto* design_ty =
          llvm::StructType::get(ctx_, { b_.getInt64Ty(), b_.getInt32Ty(), llvm::PointerType::getUnqual(ctx_) });
        auto* design = llvm::ConstantStruct::get(
          design_ty,
          { b_.getInt64(mod_.tick_fs), b_.getInt32(static_cast<uint32_t>(config_.allow_system)), top_var });
        new llvm::GlobalVariable(
          env_->llmod, design_ty, true, llvm::GlobalValue::ExternalLinkage, design, "clotho_design");
    }

    auto* i32  = llvm::Type::getInt32Ty(ctx_);
    auto* fnty = llvm::FunctionType::get(i32, false);
    auto* main = llvm::Function::Create(fnty, llvm::Function::ExternalLinkage, "clotho_main", env_->llmod);

    auto* entry = llvm::BasicBlock::Create(ctx_, "entry", main);
    b_.SetInsertPoint(entry);
    // Must run before anything allocates so rt_gc_init validates our DataLayout offsets.
    b_.CreateCall(RUNTIME_FN(rt_gc_init), { gc_config_global() });
    // Reset global runtime pools before any allocation or wait-queue setup.
    b_.CreateCall(RUNTIME_FN(rt_run_init), { sym(sched_state_.event_pend_head_gv) });
    // LRM 19. Must run before any `new` registers a covergroup instance.
    if (!mod_.cover_types.empty() || (!config_.coverage_report.empty() && queries_.has_cover_sites())) {
        b_.CreateCall(RUNTIME_FN(rt_cover_init), { cover_config_global() });
    }
    emit_gc_root_tables();
    // LRM 18.13. Seeded outside the process-index range.
    b_.CreateCall(RUNTIME_FN(rt_urandom_seed), { sym(rng_global_), b_.getInt64(~0ull) });

    // 64-byte aligned to cover any packed-vector alignment in the state struct.
    llvm::Value* state = sym(state_global_);
    fill_instance_records(procs);
    init_state();
    if (shadow_global_ != nullptr && shadow_base_gv_ != nullptr) {
        b_.CreateStore(sym(shadow_global_), sym(shadow_base_gv_));
    }
    for (Anchor& a : anchors_) {
        if (a.shadow_base_gv != nullptr) {
            b_.CreateStore(sym(a.shadow_gv), sym(a.shadow_base_gv));
        }
    }

    emit_ref_name_table();

    // LRM 35.5.3. Index 0 clears the runtime table; always register at least one scope.
    if (design_uses_dpi()) {
        const llvm::FunctionCallee reg = RUNTIME_FN(rt_svdpi_scope_register);
        for (uint32_t k = 0; k < dpi_scope_names_.size(); ++k) {
            const std::string& name = dpi_scope_names_[k];
            b_.CreateCall(reg, { b_.CreateGlobalString(name),
                                 b_.getInt32(static_cast<uint32_t>(name.size())),
                                 b_.getInt32(k) });
        }
    }

    // Global so plain functions (which have no wheel parameter) can read the clock.
    llvm::Value* wheel = sym(sched_state_.wheel_gv);
    b_.CreateCall(RUNTIME_FN(rt_wheel_init), { wheel });

    b_.CreateCall(RUNTIME_FN(rt_timeformat_init),
                  { b_.getInt64(mod_.tick_fs), b_.getInt32(static_cast<uint32_t>(mod_.timeformat_units)) });

    b_.CreateCall(RUNTIME_FN(rt_sim_run), { state, wheel, drain, finals });

    for (const SignalSlot& s : slots_) {
        if (s.is_string) {
            emit_string_slot_op(s, RUNTIME_FN(rt_string_deinit));
        } else if (s.is_dynarr || s.is_queue || s.is_assoc) {
            emit_handle_delete(storage_ptr(s), s.ir_type);
        } else if (s.is_agg && has_heap_leaf(s.ir_type)) {
            std::vector<llvm::Value*> path;
            emit_agg_deinit(s.ir_type, storage_ptr(s), path, s.storage_ty);
        }
    }
    // Runs after signal teardown so finalizers and signal deinits do not double-free.
    b_.CreateCall(RUNTIME_FN(rt_gc_shutdown), {});

    b_.CreateCall(RUNTIME_FN(rt_wheel_deinit), { wheel });
    b_.CreateRet(llvm::ConstantInt::get(i32, 0));
}

void Backend::ensure_active_queue() {
    if (sched_state_.active_gv != nullptr) {
        return;
    }
    auto*      ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto*      i32    = llvm::Type::getInt32Ty(ctx_);
    // LRM 9.3.2. Capacity is rounded up to a power of two so monotone indices wrap with a mask.
    const auto cap =
      std::bit_ceil(std::max<size_t>(mod_.processes().size() + queries_.fork_ring_slots(), 1));
    sched_state_.active_mask   = static_cast<uint32_t>(cap - 1);
    sched_state_.ring_mask_gv  = new llvm::GlobalVariable(root_env_->llmod, i32, true, llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantInt::get(i32, sched_state_.active_mask), "clotho.ring_mask");

    sched_state_.queue_arr_ty = llvm::ArrayType::get(ptr_ty, cap);
    sched_state_.active_gv    = new llvm::GlobalVariable(root_env_->llmod, sched_state_.queue_arr_ty, false, llvm::GlobalValue::InternalLinkage,
                                             llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty), "clotho.active");
    sched_state_.active_head_gv = new llvm::GlobalVariable(root_env_->llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                               llvm::ConstantInt::get(i32, 0), "clotho.active_head");
    sched_state_.active_tail_gv = new llvm::GlobalVariable(root_env_->llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                               llvm::ConstantInt::get(i32, 0), "clotho.active_tail");
    auto* i64      = llvm::Type::getInt64Ty(ctx_);
    sched_state_.osc_count_gv  = new llvm::GlobalVariable(root_env_->llmod, i64, false, llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantInt::get(i64, 0), "clotho.osc_count");
}

// Threaded dispatch between thunk entries; returns null to fall back to the drain loop.
llvm::Function* Backend::active_next_fn() {
    if (decls_.active_next_fn != nullptr) {
        return decls_.active_next_fn;
    }
    ensure_active_queue();
    auto*         ptr  = llvm::PointerType::getUnqual(ctx_);
    auto*         i8   = llvm::Type::getInt8Ty(ctx_);
    auto*         i32  = llvm::Type::getInt32Ty(ctx_);
    auto*         i64  = llvm::Type::getInt64Ty(ctx_);
    llvm::Module& root = root_env_->llmod;
    sched_state_.active_chain_gv   = new llvm::GlobalVariable(
      root, i8, false, llvm::GlobalValue::InternalLinkage, llvm::ConstantInt::get(i8, 0), "clotho.active_chain");
    auto* f = llvm::Function::Create(
      llvm::FunctionType::get(ptr, {}, false), llvm::Function::InternalLinkage, "clotho.active_next", root);
    f->addFnAttr(llvm::Attribute::NoInline);
    f->addFnAttr(llvm::Attribute::NoUnwind);
    decls_.active_next_fn = f;

    const auto        block = [&](const char* name) { return llvm::BasicBlock::Create(ctx_, name, f); };
    auto*             entry = block("entry");
    auto*             head  = block("next.head");
    auto*             slot  = block("next.slot");
    auto*             count = block("next.count");
    auto*             pop   = block("next.pop");
    auto*             none  = block("next.none");
    llvm::IRBuilder<> tb(entry);
    tb.CreateCondBr(tb.CreateICmpNE(tb.CreateLoad(i8, sched_state_.active_chain_gv), tb.getInt8(0)), head, none);

    tb.SetInsertPoint(head);
    llvm::Value* const hd = tb.CreateLoad(i32, sched_state_.active_head_gv);
    tb.CreateCondBr(tb.CreateICmpNE(hd, tb.CreateLoad(i32, sched_state_.active_tail_gv)), slot, none);

    tb.SetInsertPoint(slot);
    llvm::Value* const idx = tb.CreateAnd(hd, tb.getInt32(sched_state_.active_mask));
    llvm::Value* const hdl =
      tb.CreateLoad(ptr, tb.CreateInBoundsGEP(sched_state_.queue_arr_ty, sched_state_.active_gv, { tb.getInt32(0), idx }));
    llvm::Value* const addr = tb.CreatePtrToInt(hdl, i64);
    tb.CreateCondBr(tb.CreateTrunc(addr, tb.getInt1Ty()), count, none);

    tb.SetInsertPoint(count);
    llvm::Value* const n = tb.CreateAdd(tb.CreateLoad(i64, sched_state_.osc_count_gv), tb.getInt64(1));
    tb.CreateCondBr(tb.CreateICmpUGT(n, tb.getInt64(kOscillationLimit)),
                    none,
                    pop,
                    llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    tb.SetInsertPoint(pop);
    tb.CreateStore(n, sched_state_.osc_count_gv);
    tb.CreateStore(tb.CreateAdd(hd, tb.getInt32(1)), sched_state_.active_head_gv);
    llvm::Value* const next = tb.CreateIntToPtr(tb.CreateAnd(addr, ~static_cast<uint64_t>(1)), ptr);
    ModuleEnv* const   home = env_;
    env_                    = root_env_.get();
    llvm::Value* const go   = emit_trace_dispatch(tb, hdl, RT_TRACE_RING);
    env_                    = home;
    tb.CreateRet(go != nullptr ? tb.CreateSelect(go, next, llvm::ConstantPointerNull::get(ptr)) : next);

    tb.SetInsertPoint(none);
    tb.CreateRet(llvm::ConstantPointerNull::get(ptr));
    return f;
}

void Backend::emit_thunk_return() {
    auto* const        ptr  = llvm::PointerType::getUnqual(ctx_);
    llvm::Value* const next = b_.CreateCall(sym(active_next_fn()), {});
    auto* const        fn   = b_.GetInsertBlock()->getParent();
    auto* const        tail = llvm::BasicBlock::Create(ctx_, "chain.next", fn);
    auto* const        done = llvm::BasicBlock::Create(ctx_, "chain.done", fn);
    b_.CreateCondBr(b_.CreateICmpEQ(next, llvm::ConstantPointerNull::get(ptr)), done, tail);

    b_.SetInsertPoint(tail);
    llvm::Value* const entry = b_.CreateLoad(ptr, b_.CreateStructGEP(wake_ty(), next, 2));
    llvm::Value* const rec   = b_.CreateLoad(ptr, b_.CreateStructGEP(wake_ty(), next, 3));
    auto* const        call  = b_.CreateCall(fn->getFunctionType(), entry, { next, rec, wheel_ });
    call->setTailCallKind(llvm::CallInst::TCK_MustTail);
    b_.CreateRetVoid();

    b_.SetInsertPoint(done);
    b_.CreateRetVoid();
}

void Backend::ensure_inactive_queue() {
    if (sched_state_.inactive_gv != nullptr) {
        return;
    }
    ensure_active_queue(); // sched_state_.queue_arr_ty is shared by both queues
    auto* i32    = llvm::Type::getInt32Ty(ctx_);
    sched_state_.inactive_gv = new llvm::GlobalVariable(root_env_->llmod, sched_state_.queue_arr_ty, false, llvm::GlobalValue::InternalLinkage,
                                            llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty), "clotho.inactive");
    sched_state_.inactive_top_gv = new llvm::GlobalVariable(root_env_->llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                                llvm::ConstantInt::get(i32, 0), "clotho.inactive_top");
}

// Emitted only when overflow guards are needed (fork or remote `disable`).
void Backend::emit_ring_full_check(llvm::IRBuilder<>& b, llvm::Value* head_ptr, llvm::Value* tail, llvm::Value* ring) {
    if (!ring_guard_wanted()) {
        return;
    }
    llvm::Function* fn   = b.GetInsertBlock()->getParent();
    llvm::Value*    cap  = b.CreateAdd(ring_mask(b), b.getInt32(1));
    llvm::Value*    live = b.CreateSub(tail, b.CreateLoad(b.getInt32Ty(), head_ptr));
    auto*           bad  = llvm::BasicBlock::Create(ctx_, "ring.overflow", fn);
    auto*           ok   = llvm::BasicBlock::Create(ctx_, "ring.push", fn);
    b.CreateCondBr(b.CreateICmpUGE(live, cap), bad, ok);
    b.SetInsertPoint(bad);
    b.CreateCall(RUNTIME_FN(rt_ring_overflow), { ring, cap });
    b.CreateUnreachable();
    b.SetInsertPoint(ok);
}

llvm::Value* Backend::ring_mask(llvm::IRBuilder<>& b) {
    if (env_->is_root) {
        return b.getInt32(sched_state_.active_mask);
    }
    return b.CreateLoad(b.getInt32Ty(), sym(sched_state_.ring_mask_gv));
}

void Backend::emit_len_full_check(llvm::IRBuilder<>& b, llvm::Value* len, llvm::Value* cap, uint32_t which) {
    if (!ring_guard_wanted()) {
        return;
    }
    llvm::Function* fn  = b.GetInsertBlock()->getParent();
    auto*           bad = llvm::BasicBlock::Create(ctx_, "ring.overflow", fn);
    auto*           ok  = llvm::BasicBlock::Create(ctx_, "ring.push", fn);
    b.CreateCondBr(b.CreateICmpUGE(len, cap), bad, ok);
    b.SetInsertPoint(bad);
    b.CreateCall(RUNTIME_FN(rt_ring_overflow), { b.getInt32(which), cap });
    b.CreateUnreachable();
    b.SetInsertPoint(ok);
}

// Required for both forks and remote `disable` (LRM 9.6.2).
bool Backend::ring_guard_wanted() {
    return queries_.design_forks() || design_uses_disable_ || design_uses_process_;
}

// LRM 9.6.2, 9.6.3, 9.7.
bool Backend::park_claim_wanted() const {
    return design_uses_disable_ || design_uses_process_;
}

void Backend::emit_active_push(llvm::IRBuilder<>& b, llvm::Value* handle) {
    ensure_active_queue();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* tl   = b.CreateLoad(i32, sym(sched_state_.active_tail_gv));
    emit_ring_full_check(b, sym(sched_state_.active_head_gv), tl, b.getInt32(kRingActive));
    llvm::Value* idx  = b.CreateAnd(tl, ring_mask(b));
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), sym(sched_state_.active_gv), idx);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(tl, b.getInt32(1)), sym(sched_state_.active_tail_gv));
}

void Backend::emit_inactive_push(llvm::IRBuilder<>& b, llvm::Value* handle) {
    ensure_inactive_queue();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* sp   = b.CreateLoad(i32, sym(sched_state_.inactive_top_gv));
    emit_len_full_check(b, sp, b.CreateAdd(ring_mask(b), b.getInt32(1)), kRingInactive);
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), sym(sched_state_.inactive_gv), sp);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(sp, b.getInt32(1)), sym(sched_state_.inactive_top_gv));
}

// LRM 4.4.2.6, 24.3.
// TODO: blocking action blocks can queue an unbounded number of ready reactive frames;
// needs a growable ring.
void Backend::ensure_reactive_queue() {
    if (sched_state_.reactive_gv != nullptr) {
        return;
    }
    ensure_active_queue(); // sched_state_.queue_arr_ty and sched_state_.active_mask are shared
    auto* i32         = llvm::Type::getInt32Ty(ctx_);
    sched_state_.reactive_gv      = new llvm::GlobalVariable(root_env_->llmod, sched_state_.queue_arr_ty, false,
                                                 llvm::GlobalValue::InternalLinkage,
                                                 llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty),
                                                 "clotho.reactive");
    sched_state_.reactive_head_gv = new llvm::GlobalVariable(root_env_->llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                                 llvm::ConstantInt::get(i32, 0), "clotho.reactive_head");
    sched_state_.reactive_tail_gv = new llvm::GlobalVariable(root_env_->llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                                 llvm::ConstantInt::get(i32, 0), "clotho.reactive_tail");
}

// LRM 24.3.1, 4.7. Drained before the reactive ring so continuous updates settle first.
void Backend::ensure_reactive_cont_queue() {
    if (sched_state_.reactive_cont_gv != nullptr) {
        return;
    }
    ensure_reactive_queue(); // sched_state_.queue_arr_ty and sched_state_.active_mask are shared
    auto* i32              = llvm::Type::getInt32Ty(ctx_);
    sched_state_.reactive_cont_gv      = new llvm::GlobalVariable(root_env_->llmod,
                                                      sched_state_.queue_arr_ty,
                                                      false,
                                                      llvm::GlobalValue::InternalLinkage,
                                                      llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty),
                                                      "clotho.reactive_cont");
    sched_state_.reactive_cont_head_gv = new llvm::GlobalVariable(root_env_->llmod,
                                                      i32,
                                                      false,
                                                      llvm::GlobalValue::InternalLinkage,
                                                      llvm::ConstantInt::get(i32, 0),
                                                      "clotho.reactive_cont_head");
    sched_state_.reactive_cont_tail_gv = new llvm::GlobalVariable(root_env_->llmod,
                                                      i32,
                                                      false,
                                                      llvm::GlobalValue::InternalLinkage,
                                                      llvm::ConstantInt::get(i32, 0),
                                                      "clotho.reactive_cont_tail");
}

// LRM 4.4.2.7.
void Backend::ensure_re_inactive_queue() {
    if (sched_state_.re_inactive_gv != nullptr) {
        return;
    }
    ensure_reactive_queue(); // sched_state_.queue_arr_ty is shared by every queue
    auto* i32           = llvm::Type::getInt32Ty(ctx_);
    sched_state_.re_inactive_gv     = new llvm::GlobalVariable(root_env_->llmod, sched_state_.queue_arr_ty, false,
                                                   llvm::GlobalValue::InternalLinkage,
                                                   llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty),
                                                   "clotho.re_inactive");
    sched_state_.re_inactive_top_gv = new llvm::GlobalVariable(root_env_->llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                                   llvm::ConstantInt::get(i32, 0), "clotho.re_inactive_top");
}

void Backend::emit_reactive_push(llvm::IRBuilder<>& b, llvm::Value* handle) {
    ensure_reactive_queue();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* tl   = b.CreateLoad(i32, sym(sched_state_.reactive_tail_gv));
    emit_ring_full_check(b, sym(sched_state_.reactive_head_gv), tl, b.getInt32(kRingReactive));
    llvm::Value* idx  = b.CreateAnd(tl, ring_mask(b));
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), sym(sched_state_.reactive_gv), idx);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(tl, b.getInt32(1)), sym(sched_state_.reactive_tail_gv));
}

void Backend::emit_reactive_cont_push(llvm::IRBuilder<>& b, llvm::Value* handle) {
    ensure_reactive_cont_queue();
    auto*        i32 = b.getInt32Ty();
    llvm::Value* tl  = b.CreateLoad(i32, sym(sched_state_.reactive_cont_tail_gv));
    emit_ring_full_check(b, sym(sched_state_.reactive_cont_head_gv), tl, b.getInt32(kRingReactive));
    llvm::Value* idx  = b.CreateAnd(tl, ring_mask(b));
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), sym(sched_state_.reactive_cont_gv), idx);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(tl, b.getInt32(1)), sym(sched_state_.reactive_cont_tail_gv));
}

void Backend::emit_re_inactive_push(llvm::IRBuilder<>& b, llvm::Value* handle) {
    ensure_re_inactive_queue();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* sp   = b.CreateLoad(i32, sym(sched_state_.re_inactive_top_gv));
    emit_len_full_check(b, sp, b.CreateAdd(ring_mask(b), b.getInt32(1)), kRingReInactive);
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), sym(sched_state_.re_inactive_gv), sp);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(sp, b.getInt32(1)), sym(sched_state_.re_inactive_top_gv));
}

// LRM 24.3, 24.3.1. Valid only when body_home_is_runtime_ is false.
bool Backend::reactive_home() const {
    return in_program_body_ || in_reactive_home_body_ || in_reactive_home_fn_;
}

// Only the seed loop uses this. `continuous` sets kReactiveContTag (bit 2).
llvm::Value* Backend::tag_reactive_home(llvm::IRBuilder<>& b, llvm::Value* handle, bool reactive, bool continuous) {
    if (!reactive || !design_uses_reactive_) {
        return handle;
    }
    assert((!continuous || design_uses_reactive_cont_) && "a continuous tag needs the continuous ring's strip");
    auto* i64 = b.getInt64Ty();
    return b.CreateIntToPtr(b.CreateOr(b.CreatePtrToInt(handle, i64),
                                       llvm::ConstantInt::get(i64, continuous ? kReactiveContTag : kReactiveHomeTag)),
                            llvm::PointerType::getUnqual(ctx_));
}

// LRM 24.3.1, 16.17. Spilled into the coroutine frame so it survives suspends.
llvm::Value* Backend::home_ptr() {
    if (home_ptr_ == nullptr) {
        llvm::IRBuilder<> ab(coro_begin_->getParent(), std::next(coro_begin_->getIterator()));
        home_ptr_ = ab.CreateAlloca(ab.getInt8Ty(), nullptr, "home_region");
        ab.CreateStore(home_arg_ != nullptr
                         ? home_arg_
                         : static_cast<llvm::Value*>(ab.getInt8(reactive_home() ? kReactiveHomeTag : 0)),
                       home_ptr_);
    }
    return home_ptr_;
}

llvm::Value* Backend::current_home(llvm::IRBuilder<>& b) {
    if (!body_home_is_runtime_) {
        return b.getInt8(reactive_home() ? kReactiveHomeTag : 0);
    }
    return in_coroutine_body() ? b.CreateLoad(b.getInt8Ty(), home_ptr()) : home_arg_;
}

// Check coro_begin_'s parent function because coro_begin_ is not cleared between bodies.
bool Backend::in_coroutine_body() const {
    return coro_begin_ != nullptr && coro_begin_->getFunction() == fn_;
}

// LRM 24.3.1.
llvm::Value* Backend::callee_home() {
    return current_home(b_);
}

llvm::Value* Backend::parked_handle(llvm::IRBuilder<>& b, llvm::Value* handle) {
    // Both emit and strip read design_uses_reactive_ so the tag cannot be left on a handle.
    if (!design_uses_reactive_) {
        return handle;
    }
    if (!body_home_is_runtime_) {
        return reactive_home() ? tag_reactive_home(b, handle, /*reactive=*/true) : handle;
    }
    auto*        i64 = b.getInt64Ty();
    llvm::Value* tag = b.CreateZExt(current_home(b), i64);
    return b.CreateIntToPtr(b.CreateOr(b.CreatePtrToInt(handle, i64), tag), llvm::PointerType::getUnqual(ctx_));
}

void Backend::emit_wake_push(llvm::IRBuilder<>& b, llvm::Value* parked, const TraceCause& why) {
    if (!design_uses_reactive_) {
        emit_trace_wake(b, parked, why);
        emit_active_push(b, parked);
        return;
    }
    ensure_active_queue();
    ensure_reactive_queue();
    auto*        i64  = b.getInt64Ty();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* addr = b.CreatePtrToInt(parked, i64);
    llvm::Value* home = b.CreateICmpEQ(b.CreateAnd(addr, llvm::ConstantInt::get(i64, 3)),
                                       llvm::ConstantInt::get(i64, kReactiveHomeTag));
    const uint64_t strip = design_uses_reactive_cont_ ? kReactiveContTag : kReactiveHomeTag;
    llvm::Value*   bare  = b.CreateAnd(addr, llvm::ConstantInt::get(i64, ~strip));
    llvm::Value* hdl  = b.CreateIntToPtr(b.CreateSelect(home, bare, addr),
                                         llvm::PointerType::getUnqual(ctx_));
    llvm::Value* arr  = b.CreateSelect(home, sym(sched_state_.reactive_gv), sym(sched_state_.active_gv));
    llvm::Value* tp   = b.CreateSelect(home, sym(sched_state_.reactive_tail_gv), sym(sched_state_.active_tail_gv));
    llvm::Value* hp   = b.CreateSelect(home, sym(sched_state_.reactive_head_gv), sym(sched_state_.active_head_gv));
    llvm::Value* cont = nullptr;
    if (design_uses_reactive_cont_) {
        ensure_reactive_cont_queue();
        cont = b.CreateICmpEQ(b.CreateAnd(addr, llvm::ConstantInt::get(i64, 7)),
                              llvm::ConstantInt::get(i64, kReactiveContTag));
        arr  = b.CreateSelect(cont, sym(sched_state_.reactive_cont_gv), arr);
        tp   = b.CreateSelect(cont, sym(sched_state_.reactive_cont_tail_gv), tp);
        hp   = b.CreateSelect(cont, sym(sched_state_.reactive_cont_head_gv), hp);
    }
    if (trace_on()) {
        TraceCause pushed = why;
        pushed.ring       = b.CreateZExt(home, i32);
        if (cont != nullptr) {
            pushed.ring = b.CreateSelect(cont, b.getInt32(RT_TRACE_QUEUE_CONT), pushed.ring);
        }
        emit_trace_wake(b, parked, pushed);
    }
    llvm::Value* tl   = b.CreateLoad(i32, tp);
    emit_ring_full_check(b, hp, tl,
                         b.CreateSelect(home, b.getInt32(kRingReactive), b.getInt32(kRingActive)));
    llvm::Value* idx  = b.CreateAnd(tl, ring_mask(b));
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), arr, idx);
    b.CreateStore(hdl, slot);
    b.CreateStore(b.CreateAdd(tl, b.getInt32(1)), tp);
}

// LRM 4.4.2.7. Ring entries are untagged handles.
void Backend::emit_zero_delay_push(llvm::IRBuilder<>& b, llvm::Value* handle) {
    // Set the scheduled flag so a `disable` cannot double-push a `#0`-parked activation.
    if (park_claim_wanted() && sched_ptr_ != nullptr) {
        b.CreateStore(b.getInt64(1), sched_ptr_);
    }
    emit_by_home(b, [&] { emit_re_inactive_push(b, handle); }, [&] { emit_inactive_push(b, handle); });
}

// LRM 9.3.2.
void Backend::emit_region_push(llvm::IRBuilder<>& b, llvm::Value* handle) {
    emit_by_home(
      b,
      [&] {
          emit_trace_wake(b, handle, { .kind = RT_TRACE_SPAWN, .ring = b.getInt32(RT_TRACE_QUEUE_REACTIVE) });
          emit_reactive_push(b, handle);
      },
      [&] {
          emit_trace_wake(b, handle, { .kind = RT_TRACE_SPAWN });
          emit_active_push(b, handle);
      });
}

void Backend::emit_active_run(llvm::Value* state, llvm::Value* wheel, const std::vector<llvm::Function*>& procs) {
    ensure_active_queue();
    auto* ptr_ty        = llvm::PointerType::getUnqual(ctx_);
    auto* i32           = b_.getInt32Ty();
    const bool uses_vcd = design_uses_vcd();

    // Subscribe static always blocks without resuming them so coro-elide is preserved.
    b_.CreateStore(b_.getInt32(0), sym(sched_state_.active_head_gv));
    b_.CreateStore(b_.getInt32(0), sym(sched_state_.active_tail_gv));
    b_.CreateStore(b_.getInt64(0), sym(sched_state_.osc_count_gv));
    const bool has_inactive = sched_state_.inactive_gv != nullptr; // some #0 was lowered
    if (has_inactive) {
        b_.CreateStore(b_.getInt32(0), sym(sched_state_.inactive_top_gv));
    }
    if (sched_state_.reactive_gv != nullptr) {
        b_.CreateStore(b_.getInt32(0), sym(sched_state_.reactive_head_gv));
        b_.CreateStore(b_.getInt32(0), sym(sched_state_.reactive_tail_gv));
    }
    if (sched_state_.reactive_cont_gv != nullptr) {
        b_.CreateStore(b_.getInt32(0), sym(sched_state_.reactive_cont_head_gv));
        b_.CreateStore(b_.getInt32(0), sym(sched_state_.reactive_cont_tail_gv));
    }
    if (sched_state_.re_inactive_gv != nullptr) {
        b_.CreateStore(b_.getInt32(0), sym(sched_state_.re_inactive_top_gv));
    }
    // Clear residual array-NBA buffers left by a prior run in this process.
    if (!array_nba_sigs_.empty() || !agg_nba_sigs_.empty() || !handle_nba_sigs_.empty() ||
        !string_nba_sigs_.empty()) {
        b_.CreateCall(RUNTIME_FN(rt_nba_arr_reset), {});
    }
    // Reclaim residual intra-assignment records left by a prior run.
    if (!intra_nba_sigs_.empty()) {
        b_.CreateCall(RUNTIME_FN(rt_intra_reset), {});
    }

    // LRM 6.8. Run before process creation so initializers generate no events.
    emit_run_once(Activation::PreInit, wheel, procs);

    // A $finish taken by an initializer ends the run before anything starts.
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* wdone = llvm::BasicBlock::Create(ctx_, "wheel.done", fn);
    if (queries_.design_has_finish()) {
        auto* started = llvm::BasicBlock::Create(ctx_, "preinit.done", fn);
        b_.CreateCondBr(b_.CreateICmpNE(b_.CreateLoad(b_.getInt8Ty(), finishing_gv()), b_.getInt8(0)), wdone, started);
        b_.SetInsertPoint(started);
    }

    // LRM 16.5.1. Time-zero Preponed sample runs after PreInit and before process seeding.
    emit_run_once(Activation::Preponed, wheel, procs);

    // Static subscriptions are seeded in topological order so acyclic cascades settle in one wave.
    emit_seed(wheel, procs);

    auto* check   = llvm::BasicBlock::Create(ctx_, "active.check", fn);
    auto* body    = llvm::BasicBlock::Create(ctx_, "active.body", fn);
    auto* destroy = llvm::BasicBlock::Create(ctx_, "active.destroy", fn);
    auto* cont    = llvm::BasicBlock::Create(ctx_, "active.cont", fn);
    auto* wcheck  = llvm::BasicBlock::Create(ctx_, "wheel.check", fn);
    auto* wtick   = llvm::BasicBlock::Create(ctx_, "wheel.tick", fn);
    auto* active_in = trace_on() ? llvm::BasicBlock::Create(ctx_, "active.enter", fn) : check;
    const bool has_thunk = std::any_of(sched_.begin(), sched_.end(),
                                        [](const SchedGroup& sg) { return sg.thunk; });
    auto* thunk_fnty = llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty, ptr_ty, ptr_ty }, false);
    const auto call_thunk = [&](llvm::Value* addr) {
        auto* const wake  = b_.CreateIntToPtr(b_.CreateAnd(addr, ~static_cast<uint64_t>(1)), ptr_ty);
        auto* const entry = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(wake_ty(), wake, 2));
        auto* const rec   = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(wake_ty(), wake, 3));
        b_.CreateCall(thunk_fnty, entry, { wake, rec, wheel });
    };
    const bool has_nba = !array_nba_sigs_.empty() || !agg_nba_sigs_.empty() || !handle_nba_sigs_.empty() ||
                         !string_nba_sigs_.empty() || !block_commits_.empty() || design_uses_nb_events_ ||
                         !intra_nba_sigs_.empty();
    auto*      ncheck  = has_nba ? llvm::BasicBlock::Create(ctx_, "nba.check", fn) : wcheck;
    auto*      ncommit = has_nba ? llvm::BasicBlock::Create(ctx_, "nba.commit", fn) : nullptr;
    auto* icheck   = has_inactive ? llvm::BasicBlock::Create(ctx_, "inactive.check", fn) : ncheck;
    auto* ipromote = has_inactive ? llvm::BasicBlock::Create(ctx_, "inactive.promote", fn) : nullptr;
    b_.CreateBr(active_in);
    if (trace_on()) {
        b_.SetInsertPoint(active_in);
        emit_trace_region(RT_TRACE_REG_ACTIVE);
        b_.CreateBr(check);
    }

    b_.SetInsertPoint(check);
    llvm::Value* hd = b_.CreateLoad(i32, sym(sched_state_.active_head_gv));
    llvm::Value* tl = b_.CreateLoad(i32, sym(sched_state_.active_tail_gv));
    // Keep the $finish check on the queue-empty edge (lower_finish empties the queue).
    if (queries_.design_has_finish()) {
        auto* fincheck = llvm::BasicBlock::Create(ctx_, "active.finished", fn);
        b_.CreateCondBr(b_.CreateICmpNE(hd, tl), body, fincheck);
        b_.SetInsertPoint(fincheck);
        b_.CreateCondBr(
          b_.CreateICmpNE(b_.CreateLoad(b_.getInt8Ty(), finishing_gv()), b_.getInt8(0)), wdone,
          icheck);
    } else {
        b_.CreateCondBr(b_.CreateICmpNE(hd, tl), body, icheck);
    }

    b_.SetInsertPoint(body);
    // LRM 9.4.2.2.
    {
        auto* osc_ok    = llvm::BasicBlock::Create(ctx_, "active.osc_ok", fn);
        auto* osc_abort = llvm::BasicBlock::Create(ctx_, "active.osc_abort", fn);
        auto* i64       = b_.getInt64Ty();
        llvm::Value* n  = b_.CreateAdd(b_.CreateLoad(i64, sym(sched_state_.osc_count_gv)), b_.getInt64(1));
        b_.CreateStore(n, sym(sched_state_.osc_count_gv));
        b_.CreateCondBr(b_.CreateICmpUGT(n, b_.getInt64(kOscillationLimit)), osc_abort, osc_ok);
        b_.SetInsertPoint(osc_abort);
        b_.CreateCall(RUNTIME_FN(rt_oscillation_abort), { wheel });
        b_.CreateUnreachable();
        b_.SetInsertPoint(osc_ok);
    }
    b_.CreateStore(b_.CreateAdd(hd, b_.getInt32(1)), sym(sched_state_.active_head_gv));
    llvm::Value* idx  = b_.CreateAnd(hd, b_.getInt32(sched_state_.active_mask));
    llvm::Value* slot = b_.CreateInBoundsGEP(sched_state_.queue_arr_ty, sym(sched_state_.active_gv), { b_.getInt32(0), idx });
    llvm::Value* hdl  = b_.CreateLoad(ptr_ty, slot);
    if (llvm::Value* go = emit_trace_dispatch(b_, hdl, RT_TRACE_RING)) {
        auto* dispatch = llvm::BasicBlock::Create(ctx_, "active.dispatch", fn);
        b_.CreateCondBr(go, dispatch, cont);
        b_.SetInsertPoint(dispatch);
    }
    if (has_thunk) {
        auto* thunk_bb = llvm::BasicBlock::Create(ctx_, "active.thunk", fn);
        auto* coro_bb  = llvm::BasicBlock::Create(ctx_, "active.coro", fn);
        auto* addr     = b_.CreatePtrToInt(hdl, b_.getInt64Ty());
        b_.CreateCondBr(b_.CreateTrunc(addr, b_.getInt1Ty()), thunk_bb, coro_bb);

        b_.SetInsertPoint(thunk_bb);
        if (sched_state_.active_chain_gv != nullptr) {
            b_.CreateStore(b_.getInt8(1), sched_state_.active_chain_gv);
        }
        call_thunk(addr);
        if (sched_state_.active_chain_gv != nullptr) {
            b_.CreateStore(b_.getInt8(0), sched_state_.active_chain_gv);
        }
        b_.CreateBr(cont);

        b_.SetInsertPoint(coro_bb);
    }
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { hdl });
    llvm::Value* fin = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_done), { hdl });
    b_.CreateCondBr(fin, destroy, cont);

    b_.SetInsertPoint(destroy);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { hdl });
    b_.CreateBr(cont);

    b_.SetInsertPoint(cont);
    b_.CreateBr(check);

    if (has_inactive) {
        b_.SetInsertPoint(icheck);
        llvm::Value* n = b_.CreateLoad(i32, sym(sched_state_.inactive_top_gv));
        b_.CreateCondBr(b_.CreateICmpNE(n, b_.getInt32(0)), ipromote, ncheck);

        auto* phead = llvm::BasicBlock::Create(ctx_, "inactive.copy", fn);
        auto* pbody = llvm::BasicBlock::Create(ctx_, "inactive.copy.body", fn);
        auto* pdone = llvm::BasicBlock::Create(ctx_, "inactive.copy.done", fn);
        b_.SetInsertPoint(ipromote);
        emit_trace_region(RT_TRACE_REG_INACTIVE);
        b_.CreateBr(phead);

        b_.SetInsertPoint(phead);
        auto* i = b_.CreatePHI(i32, 2);
        i->addIncoming(b_.getInt32(0), ipromote);
        b_.CreateCondBr(b_.CreateICmpULT(i, n), pbody, pdone);

        b_.SetInsertPoint(pbody);
        llvm::Value* src = b_.CreateInBoundsGEP(sched_state_.queue_arr_ty, sym(sched_state_.inactive_gv), { b_.getInt32(0), i });
        llvm::Value* dst = b_.CreateInBoundsGEP(sched_state_.queue_arr_ty, sym(sched_state_.active_gv), { b_.getInt32(0), i });
        llvm::Value* parked = b_.CreateLoad(ptr_ty, src);
        emit_trace_wake(b_, parked, { .kind = RT_TRACE_INACTIVE });
        b_.CreateStore(parked, dst);
        i->addIncoming(b_.CreateAdd(i, b_.getInt32(1)), pbody);
        b_.CreateBr(phead);

        b_.SetInsertPoint(pdone);
        b_.CreateStore(b_.getInt32(0), sym(sched_state_.active_head_gv));
        b_.CreateStore(n, sym(sched_state_.active_tail_gv));
        b_.CreateStore(b_.getInt32(0), sym(sched_state_.inactive_top_gv));
        b_.CreateBr(active_in);
    }

    if (has_nba) {
        b_.SetInsertPoint(ncheck);
        llvm::Value* any = emit_nba_any_staged();
        b_.CreateCondBr(any, ncommit, wcheck);

        b_.SetInsertPoint(ncommit);
        emit_nba_commit(state, wheel, RT_TRACE_REG_NBA);
        b_.CreateBr(active_in);
    }

    b_.SetInsertPoint(wcheck);
    if (queries_.has_observed() || design_uses_observed_ || design_uses_defer_) {
        emit_trace_region(RT_TRACE_REG_OBSERVED);
    }
    // LRM 4.4.2.5. Observed stores are ordinary writes and may re-wake Active processes.
    if (queries_.has_observed()) {
        emit_run_once(Activation::Observed, wheel, procs);
        // Re-settle Active before Reactive if Observed woke any process.
        auto*        settled = llvm::BasicBlock::Create(ctx_, "observed.settled", fn);
        llvm::Value* ohd     = b_.CreateLoad(i32, sym(sched_state_.active_head_gv));
        llvm::Value* otl     = b_.CreateLoad(i32, sym(sched_state_.active_tail_gv));
        b_.CreateCondBr(b_.CreateICmpNE(ohd, otl), active_in, settled);
        b_.SetInsertPoint(settled);
    }
    // LRM 4.4.2.4, 12.4.2, 12.5.3, 16.4.
    if (design_uses_observed_) {
        b_.CreateCall(RUNTIME_FN(rt_observed_flush), {});
    }
    if (design_uses_defer_) {
        b_.CreateCall(RUNTIME_FN(rt_defer_flush_observed), {});
    }
    // LRM 4.4.2.6, 4.4.2.7.
    if (design_uses_reactive_) {
        auto* rcheck    = llvm::BasicBlock::Create(ctx_, "reactive.check", fn);
        auto* rbody     = llvm::BasicBlock::Create(ctx_, "reactive.body", fn);
        auto* rdestroy  = llvm::BasicBlock::Create(ctx_, "reactive.destroy", fn);
        auto* rcont     = llvm::BasicBlock::Create(ctx_, "reactive.cont", fn);
        auto* rdone     = llvm::BasicBlock::Create(ctx_, "reactive.done", fn);
        const bool has_re_inactive = sched_state_.re_inactive_gv != nullptr; // some #0 in reactive code
        // LRM 4.4.2.8.
        auto* rncheck   = (has_nba || queries_.has_renba()) ? llvm::BasicBlock::Create(ctx_, "re_nba.check", fn) : rdone;
        auto* rncommit  = has_nba ? llvm::BasicBlock::Create(ctx_, "re_nba.commit", fn) : nullptr;
        auto* ripromote = has_re_inactive
          ? llvm::BasicBlock::Create(ctx_, "re_inactive.promote", fn) : nullptr;
        auto* richeck   = has_re_inactive
          ? llvm::BasicBlock::Create(ctx_, "re_inactive.check", fn) : rncheck;
        auto* reactive_in = trace_on() ? llvm::BasicBlock::Create(ctx_, "reactive.enter", fn) : rcheck;
        b_.CreateBr(reactive_in);
        if (trace_on()) {
            b_.SetInsertPoint(reactive_in);
            emit_trace_region(RT_TRACE_REG_REACTIVE);
            b_.CreateBr(rcheck);
        }

        b_.SetInsertPoint(rcheck);
        llvm::Value* rhd = b_.CreateLoad(i32, sym(sched_state_.reactive_head_gv));
        llvm::Value* rtl = b_.CreateLoad(i32, sym(sched_state_.reactive_tail_gv));
        // LRM 4.7. Continuous reactive ring has strict priority over reactive.
        llvm::Value* ready     = b_.CreateICmpNE(rhd, rtl);
        llvm::Value* from_cont = nullptr;
        llvm::Value* chd       = nullptr;
        if (sched_state_.reactive_cont_gv != nullptr) {
            chd       = b_.CreateLoad(i32, sym(sched_state_.reactive_cont_head_gv));
            from_cont = b_.CreateICmpNE(chd, b_.CreateLoad(i32, sym(sched_state_.reactive_cont_tail_gv)));
            ready     = b_.CreateOr(ready, from_cont);
        }
        if (queries_.design_has_finish()) {
            auto* rfin = llvm::BasicBlock::Create(ctx_, "reactive.finished", fn);
            b_.CreateCondBr(ready, rbody, rfin);
            b_.SetInsertPoint(rfin);
            b_.CreateCondBr(
              b_.CreateICmpNE(b_.CreateLoad(b_.getInt8Ty(), finishing_gv()), b_.getInt8(0)), wdone,
              richeck);
        } else {
            b_.CreateCondBr(ready, rbody, richeck);
        }

        b_.SetInsertPoint(rbody);
        {
            auto*        osc_ok    = llvm::BasicBlock::Create(ctx_, "reactive.osc_ok", fn);
            auto*        osc_abort = llvm::BasicBlock::Create(ctx_, "reactive.osc_abort", fn);
            auto*        i64       = b_.getInt64Ty();
            llvm::Value* n         = b_.CreateAdd(b_.CreateLoad(i64, sym(sched_state_.osc_count_gv)), b_.getInt64(1));
            b_.CreateStore(n, sym(sched_state_.osc_count_gv));
            b_.CreateCondBr(b_.CreateICmpUGT(n, b_.getInt64(kOscillationLimit)), osc_abort, osc_ok);
            b_.SetInsertPoint(osc_abort);
            b_.CreateCall(RUNTIME_FN(rt_oscillation_abort), { wheel });
            b_.CreateUnreachable();
            b_.SetInsertPoint(osc_ok);
        }
        llvm::Value* rpop  = rhd;
        llvm::Value* rhead = sym(sched_state_.reactive_head_gv);
        llvm::Value* rring = sym(sched_state_.reactive_gv);
        if (from_cont != nullptr) {
            rpop  = b_.CreateSelect(from_cont, chd, rhd);
            rhead = b_.CreateSelect(from_cont, sym(sched_state_.reactive_cont_head_gv), rhead);
            rring = b_.CreateSelect(from_cont, sym(sched_state_.reactive_cont_gv), rring);
        }
        b_.CreateStore(b_.CreateAdd(rpop, b_.getInt32(1)), rhead);
        llvm::Value* ridx  = b_.CreateAnd(rpop, b_.getInt32(sched_state_.active_mask));
        llvm::Value* rslot = b_.CreateInBoundsGEP(sched_state_.queue_arr_ty, rring, { b_.getInt32(0), ridx });
        llvm::Value* rhdl  = b_.CreateLoad(ptr_ty, rslot);
        if (llvm::Value* go = emit_trace_dispatch(b_, rhdl, RT_TRACE_RING)) {
            auto* rdispatch = llvm::BasicBlock::Create(ctx_, "reactive.dispatch", fn);
            b_.CreateCondBr(go, rdispatch, rcont);
            b_.SetInsertPoint(rdispatch);
        }
        if (has_thunk) {
            auto* rthunk = llvm::BasicBlock::Create(ctx_, "reactive.thunk", fn);
            auto* rcoro  = llvm::BasicBlock::Create(ctx_, "reactive.coro", fn);
            auto* raddr  = b_.CreatePtrToInt(rhdl, b_.getInt64Ty());
            b_.CreateCondBr(b_.CreateTrunc(raddr, b_.getInt1Ty()), rthunk, rcoro);

            b_.SetInsertPoint(rthunk);
            call_thunk(raddr);
            b_.CreateBr(rcont);

            b_.SetInsertPoint(rcoro);
        }
        b_.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { rhdl });
        llvm::Value* rfin = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_done), { rhdl });
        b_.CreateCondBr(rfin, rdestroy, rcont);

        b_.SetInsertPoint(rdestroy);
        b_.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { rhdl });
        b_.CreateBr(rcont);

        b_.SetInsertPoint(rcont);
        b_.CreateBr(rcheck);

        if (has_re_inactive) {
            b_.SetInsertPoint(richeck);
            llvm::Value* rn = b_.CreateLoad(i32, sym(sched_state_.re_inactive_top_gv));
            b_.CreateCondBr(b_.CreateICmpNE(rn, b_.getInt32(0)), ripromote, rncheck);

            auto* rphead = llvm::BasicBlock::Create(ctx_, "re_inactive.copy", fn);
            auto* rpbody = llvm::BasicBlock::Create(ctx_, "re_inactive.copy.body", fn);
            auto* rpdone = llvm::BasicBlock::Create(ctx_, "re_inactive.copy.done", fn);
            b_.SetInsertPoint(ripromote);
            emit_trace_region(RT_TRACE_REG_RE_INACTIVE);
            b_.CreateBr(rphead);

            b_.SetInsertPoint(rphead);
            auto* rk = b_.CreatePHI(i32, 2);
            rk->addIncoming(b_.getInt32(0), ripromote);
            b_.CreateCondBr(b_.CreateICmpULT(rk, rn), rpbody, rpdone);

            b_.SetInsertPoint(rpbody);
            llvm::Value* rsrc = b_.CreateInBoundsGEP(sched_state_.queue_arr_ty, sym(sched_state_.re_inactive_gv), { b_.getInt32(0), rk });
            llvm::Value* rdst = b_.CreateInBoundsGEP(sched_state_.queue_arr_ty, sym(sched_state_.reactive_gv), { b_.getInt32(0), rk });
            llvm::Value* rparked = b_.CreateLoad(ptr_ty, rsrc);
            emit_trace_wake(b_, rparked, { .kind = RT_TRACE_INACTIVE, .ring = b_.getInt32(RT_TRACE_QUEUE_REACTIVE) });
            b_.CreateStore(rparked, rdst);
            rk->addIncoming(b_.CreateAdd(rk, b_.getInt32(1)), rpbody);
            b_.CreateBr(rphead);

            b_.SetInsertPoint(rpdone);
            b_.CreateStore(b_.getInt32(0), sym(sched_state_.reactive_head_gv));
            b_.CreateStore(rn, sym(sched_state_.reactive_tail_gv));
            b_.CreateStore(b_.getInt32(0), sym(sched_state_.re_inactive_top_gv));
            b_.CreateBr(reactive_in);
        }

        if (has_nba || queries_.has_renba()) {
            // LRM 4.4.2.8. Reuses active staging state because the earlier commit consumed it.
            b_.SetInsertPoint(rncheck);
            // LRM 14.16, 14.16.2, 4.4.2.8.
            if (queries_.has_renba()) {
                emit_run_once(Activation::ReNba, wheel, procs);
            }
            if (has_nba) {
                b_.CreateCondBr(emit_nba_any_staged(), rncommit, rdone);

                b_.SetInsertPoint(rncommit);
                emit_nba_commit(state, wheel, RT_TRACE_REG_RE_NBA);
                b_.CreateBr(reactive_in);
            } else {
                b_.CreateBr(rdone);
            }
        }

        b_.SetInsertPoint(rdone);
        // LRM 4.4.2. Re-settle Active if Reactive woke any process.
        auto*        rsettled = llvm::BasicBlock::Create(ctx_, "reactive.settled", fn);
        llvm::Value* rahd     = b_.CreateLoad(i32, sym(sched_state_.active_head_gv));
        llvm::Value* ratl     = b_.CreateLoad(i32, sym(sched_state_.active_tail_gv));
        b_.CreateCondBr(b_.CreateICmpNE(rahd, ratl), active_in, rsettled);
        b_.SetInsertPoint(rsettled);
    }
    // LRM 21.7, 16.4.
    if (design_uses_defer_ || uses_vcd || design_uses_strobe_ || design_uses_monitor_) {
        emit_trace_region(RT_TRACE_REG_POSTPONED);
    }
    if (design_uses_defer_) {
        b_.CreateCall(RUNTIME_FN(rt_defer_flush_final), {});
    }
    if (uses_vcd) {
        b_.CreateCall(RUNTIME_FN(rt_vcd_flush), { b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel }) });
    }
    // LRM 21.2.2. Strobe bodies never suspend.
    if (design_uses_strobe_) {
        auto* fn      = b_.GetInsertBlock()->getParent();
        auto* pop_bb  = llvm::BasicBlock::Create(ctx_, "strobe.pop", fn);
        auto* run_bb  = llvm::BasicBlock::Create(ctx_, "strobe.run", fn);
        auto* done_bb = llvm::BasicBlock::Create(ctx_, "strobe.done", fn);
        b_.CreateBr(pop_bb);
        b_.SetInsertPoint(pop_bb);
        llvm::Value* hdl = b_.CreateCall(RUNTIME_FN(rt_strobe_pop), {});
        b_.CreateCondBr(
          b_.CreateICmpNE(hdl, llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_))),
          run_bb, done_bb);
        b_.SetInsertPoint(run_bb);
        emit_trace_dispatch(b_, hdl, RT_TRACE_RUN_ONCE);
        b_.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { hdl });
        b_.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { hdl });
        b_.CreateBr(pop_bb);
        b_.SetInsertPoint(done_bb);
    }
    // LRM 21.2.2. Monitor bodies never suspend.
    if (design_uses_monitor_) {
        auto* fn      = b_.GetInsertBlock()->getParent();
        auto* run_bb  = llvm::BasicBlock::Create(ctx_, "monitor.run", fn);
        auto* cont_bb = llvm::BasicBlock::Create(ctx_, "monitor.cont", fn);
        auto* ptr_ty  = llvm::PointerType::getUnqual(ctx_);
        llvm::Value* ramp = b_.CreateCall(RUNTIME_FN(rt_monitor_active_ramp), {});
        b_.CreateCondBr(b_.CreateICmpNE(ramp, llvm::ConstantPointerNull::get(ptr_ty)),
                        run_bb, cont_bb);
        b_.SetInsertPoint(run_bb);
        llvm::Value* record = b_.CreateAlloca(ptr_ty, nullptr, "monitor.record");
        b_.CreateStore(llvm::ConstantPointerNull::get(ptr_ty), record);
        // Must match declare_task's parameter list.
        auto* rampty = llvm::FunctionType::get(
          ptr_ty, { ptr_ty, ptr_ty, ptr_ty, ptr_ty, llvm::Type::getInt8Ty(ctx_), ptr_ty }, false);
        std::vector<llvm::Value*> margv{ b_.CreateCall(RUNTIME_FN(rt_monitor_active_record), {}), sym(rng_global_), wheel,
                                         llvm::ConstantPointerNull::get(ptr_ty), b_.getInt8(0), record };
        llvm::Value* hdl = b_.CreateCall(rampty, ramp, margv);
        emit_trace_spawn(b_, hdl, RT_TRACE_ORG_MONITOR, "<$monitor>", nullptr);
        emit_trace_dispatch(b_, hdl, RT_TRACE_RUN_ONCE);
        b_.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { hdl });
        b_.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { hdl });
        b_.CreateBr(cont_bb);
        b_.SetInsertPoint(cont_bb);
    }
    llvm::Value* ticked = b_.CreateCall(RUNTIME_FN(rt_wheel_advance), { wheel, wheel });
    // Not a safepoint because the wheel is idle and teardown immediately frees every object.
    auto* live = llvm::BasicBlock::Create(ctx_, "wheel.ticked", fn);
    b_.CreateCondBr(b_.CreateICmpNE(ticked, b_.getInt32(0)), live, wdone);
    b_.SetInsertPoint(live);
    // Safepoint after rt_wheel_advance so fired timers have already enqueued their handles
    // onto the active ring where the root scan reaches them.
    emit_gc_safepoint(wheel);
    b_.CreateStore(b_.getInt64(0), sym(sched_state_.osc_count_gv));
    // LRM 4.4.2.1, 10.3.3. Preponed must run before inertial CA release.
    const bool preponed = queries_.has_preponed();
    if (preponed || !inertial_sigs_.empty()) {
        emit_trace_region(RT_TRACE_REG_PREPONED);
    }
    if (preponed) {
        // LRM 4.4.2.1.
        emit_run_once(Activation::Preponed, wheel, procs);
    }
    // LRM 10.3.3.
    for (const Signal sig : inertial_sigs_) {
        emit_intra_commit(sig);
    }
    b_.CreateBr(active_in);

    b_.SetInsertPoint(wtick); // unreachable now; kept so block wiring stays valid
    b_.CreateBr(wdone);

    b_.SetInsertPoint(wdone);
    if (uses_vcd) {
        b_.CreateCall(RUNTIME_FN(rt_vcd_close), {});
    }
}

// Global so function bodies (which have no wheel parameter) can read the clock.
void Backend::build_wheel_global() {
    auto* wheel_ty = llvm::ArrayType::get(b_.getInt8Ty(), sizeof(rt_wheel));
    sched_state_.wheel_gv      = new llvm::GlobalVariable(env_->llmod, wheel_ty, false,
                                              llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantAggregateZero::get(wheel_ty),
                                              "clotho.wheel");
    sched_state_.wheel_gv->setAlignment(llvm::Align(alignof(rt_wheel)));
}

// LRM 20.15.2.
llvm::FunctionCallee Backend::dist_callee(uint32_t fn) {
    switch (static_cast<DistOp>(fn)) {
        case DistOp::Uniform:
            return RUNTIME_FN(rt_dist_uniform);
        case DistOp::Normal:
            return RUNTIME_FN(rt_dist_normal);
        case DistOp::Exponential:
            return RUNTIME_FN(rt_dist_exponential);
        case DistOp::Poisson:
            return RUNTIME_FN(rt_dist_poisson);
        case DistOp::ChiSquare:
            return RUNTIME_FN(rt_dist_chi_square);
        case DistOp::StudentT:
            return RUNTIME_FN(rt_dist_t);
        case DistOp::Erlang:
            return RUNTIME_FN(rt_dist_erlang);
    }
    throw BackendError{ "internal: unknown dist op" };
}

} // namespace clotho::ir::backend
