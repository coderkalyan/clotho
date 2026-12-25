
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// With a remote `disable`, each arm allocates a fresh heap record so an abandoned timer
// cannot alias a later delay, and `state` claims the park (0 armed, 1 claimed) because
// the scheduled flag stays set mid-body.
llvm::StructType* DesignEmitter::awaiter_ty() {
    auto* ptr   = llvm::PointerType::getUnqual(ctx_);
    auto* timer = rt_mirror_literal<rt_timer>();
    if (!park_claim_wanted()) {
        return llvm::StructType::get(ctx_, { timer, ptr });
    }
    return llvm::StructType::get(ctx_, { timer, ptr, ptr, b_.getInt32Ty() });
}

llvm::Value* BodyEmitter::awaiter() {
    if (coro().awaiter == nullptr) {
        if (design_.park_claim_wanted()) {
            coro().awaiter = entry_alloca(llvm::PointerType::getUnqual(ctx_), "park_rec");
            // Use the block+iterator form so this works when coro.begin is the last instruction.
            LlvmBuilder ab(coro().handle->getParent(), std::next(coro().handle->getIterator()));
            ab.CreateStore(llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_)), coro().awaiter);
        } else {
            coro().awaiter = entry_alloca(design_.awaiter_ty(), "awaiter");
        }
    }
    return coro().awaiter;
}

// JIT-local forwarder for a native wheel-expiry callback: JITLink mis-relocates a
// runtime symbol address stored in memory on AArch64 COFF, so materialize this local
// wrapper instead.
llvm::Function* BodyEmitter::native_cb_trampoline(const char* name, llvm::FunctionCallee target, llvm::Function*& cache) {
    if (cache == nullptr) {
        InRoot in_root(*this);
        auto*  ptr  = llvm::PointerType::getUnqual(ctx_);
        auto*  fnty = llvm::FunctionType::get(b_.getVoidTy(), { ptr, ptr }, false);
        cache       = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, name, env_->llmod);

        LlvmBuilder tb(ctx_);
        tb.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", cache));
        tb.CreateCall(env_->llmod.getOrInsertFunction(target.getCallee()->getName(), target.getFunctionType()),
                      { cache->getArg(0), cache->getArg(1) });
        tb.CreateRetVoid();
    }
    return design_.sym(cache);
}

llvm::Function* BodyEmitter::intra_cb_trampoline() {
    return native_cb_trampoline("clotho.intra_cb", RUNTIME_FN(rt_intra_cb), decls_.intra_cb_tramp);
}

llvm::Function* BodyEmitter::inertial_cb_trampoline() {
    return native_cb_trampoline("clotho.inertial_cb", RUNTIME_FN(rt_inertial_cb), decls_.inertial_cb_tramp);
}

llvm::Function* DesignEmitter::enqueue_trampoline() {
    if (decls_.enqueue_fn == nullptr) {
        InRoot in_root(*this);
        BodyEmitter(*this).build_enqueue_trampoline();
    }
    return sym(decls_.enqueue_fn);
}

void BodyEmitter::build_enqueue_trampoline() {
    auto* ptr   = llvm::PointerType::getUnqual(ctx_);
    auto* fnty  = llvm::FunctionType::get(b_.getVoidTy(), { ptr, ptr }, false);
    decls_.enqueue_fn = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, "clotho.enqueue_timer", env_->llmod);

    LlvmBuilder tb(ctx_);
    tb.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", decls_.enqueue_fn));
    if (!design_.park_claim_wanted()) {
        llvm::Value* hp =
          tb.CreateStructGEP(design_.awaiter_ty(), decls_.enqueue_fn->getArg(0), DesignEmitter::kParkHandle);
        llvm::Value* hdl = tb.CreateLoad(ptr, hp);
        emit_wake_push(tb, hdl, { .kind = RT_TRACE_TIMER });
        tb.CreateRetVoid();
        return;
    }
    // With a remote `disable`, whoever claims the record pushes; the loser only frees it.
    auto*        rec   = decls_.enqueue_fn->getArg(0);
    auto*        aw    = design_.awaiter_ty();
    auto*        fn    = decls_.enqueue_fn;
    auto*        mine  = llvm::BasicBlock::Create(ctx_, "timer.claim", fn);
    auto*        done  = llvm::BasicBlock::Create(ctx_, "timer.done", fn);
    llvm::Value* state = tb.CreateLoad(tb.getInt32Ty(), tb.CreateStructGEP(aw, rec, DesignEmitter::kParkState));
    tb.CreateCondBr(tb.CreateICmpEQ(state, tb.getInt32(0)), mine, done);

    tb.SetInsertPoint(mine);
    tb.CreateStore(tb.getInt32(1), tb.CreateStructGEP(aw, rec, DesignEmitter::kParkState));
    // Mark the activation parked so a later `disable` uses the scheduled flag.
    tb.CreateStore(llvm::ConstantPointerNull::get(ptr),
                   tb.CreateLoad(ptr, tb.CreateStructGEP(aw, rec, DesignEmitter::kParkSlot)));
    emit_wake_push(
      tb, tb.CreateLoad(ptr, tb.CreateStructGEP(aw, rec, DesignEmitter::kParkHandle)), { .kind = RT_TRACE_TIMER });
    tb.CreateBr(done);

    tb.SetInsertPoint(done);
    tb.CreateCall(RUNTIME_FN(rt_free), { rec });
    tb.CreateRetVoid();
}

// LRM 24.3.1, 24.5. Shared bodies read the calling thread's home region at each park.
void BodyEmitter::emit_suspend(const char* label, const TracePark& park) {
    // LRM 9.7.
    emit_proc_state(RT_PROC_RUNNING, RT_PROC_WAITING);
    llvm::Constant* control = emit_trace_park(park);
    emit_proc_park_notify();
    auto* save   = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_save), { coro().handle });
    auto* susp   = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { save, b_.getFalse() });
    auto* resume = llvm::BasicBlock::Create(ctx_, label, fn_);
    auto* sw     = b_.CreateSwitch(susp, coro().ret_bb, 2);
    sw->addCase(b_.getInt8(0), resume);
    sw->addCase(b_.getInt8(1), coro().cleanup_bb);
    b_.SetInsertPoint(resume);
    emit_proc_state(RT_PROC_WAITING, RT_PROC_RUNNING);
    // Re-link the frame for young collection if a collection retired it while parked.
    emit_gc_frame_resumed();
    if (decls_.gen_gv != nullptr) {
        if (llvm::Value* gen = body_gen(); gen != nullptr) {
            store_gen(gen);
        }
    }
    emit_trace_resume(coro().handle, control);
}

llvm::Constant* DesignEmitter::ramp_arg(uint32_t s) {
    const uint32_t aid = sched_state_.group_unit_anchor[sched_state_.sched[s].rows.front()];
    if (sched_state_.sched[s].thunk || aid == SignalSlot::no_anchor) {
        return sym(state_global_);
    }
    return ensure_ctx(aid);
}

// LRM 24.3. Design-wide count of incomplete program `initial` procedures.
llvm::Constant* DesignEmitter::program_live_ptr() {
    if (decls_.program_live_gv == nullptr) {
        auto* i32        = llvm::Type::getInt32Ty(ctx_);
        decls_.program_live_gv = new llvm::GlobalVariable(root_env_.llmod,
                                                          i32,
                                                          false,
                                                          llvm::GlobalValue::InternalLinkage,
                                                          llvm::ConstantInt::get(i32, queries_->program_proc_count()),
                                                          "clotho.program_live");
    }
    return sym(decls_.program_live_gv);
}

// LRM 24.3. Partitioned per program instance (`Process::scope`).
void DesignEmitter::build_program_instances() {
    const auto   all   = mod_.processes();
    const size_t nproc = all.size();
    sched_state_.program_inst_procs.clear();
    sched_state_.program_inst_of_proc.clear();
    if (!queries_->has_program_initial()) {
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
void DesignEmitter::build_program_exit_owners() {
    const size_t nfn = mod_.function_count();
    if (sched_state_.program_inst_procs.empty()) {
        sched_state_.program_exit_owner.assign(nfn, kNoProgramInst);
        return;
    }
    const CallGraph& calls  = queries_->call_graph();
    const auto       owners = [&](EdgeKind edges) {
        std::vector<uint32_t> owner_of(nfn, kNoProgramInst);
        for (uint32_t inst = 0; inst < sched_state_.program_inst_procs.size(); ++inst) {
            std::vector<FunctionId> seeds;
            for (const uint32_t p : sched_state_.program_inst_procs[inst]) {
                calls.callees(mod_.processes()[p], edges, seeds);
            }
            const std::vector<bool> reached = calls.reach(std::move(seeds), edges);
            for (size_t f = 0; f < nfn; ++f) {
                if (reached[f]) {
                    owner_of[f] = owner_of[f] == kNoProgramInst ? inst : kAmbiguousProgramInst;
                }
            }
        }
        // LRM 24.7, 24.3.1. Non-`initial` processes (including reactive continuous ones) seed the ignored arm.
        std::vector<FunctionId> seeds;
        for (const Process& p : mod_.processes()) {
            if (p.activation != Activation::Reactive) {
                calls.callees(p, edges, seeds);
            }
        }
        const std::vector<bool> from_design = calls.reach(std::move(seeds), edges);
        for (size_t f = 0; f < nfn; ++f) {
            if (from_design[f] && owner_of[f] != kNoProgramInst) {
                owner_of[f] = kAmbiguousProgramInst;
            }
        }
        return owner_of;
    };
    // LRM 35.8, 24.7. An export runs in the thread that called an import.
    sched_state_.program_exit_owner = owners(EdgeKind::Calls | EdgeKind::DpiExport);
    if (mod_.dpi_exports.empty()) {
        return;
    }
    // Any import's C code can call any export. Where that alone makes the owner ambiguous,
    // a task, and a function that no `initial` calls from SystemVerilog, keep the owner the
    // SystemVerilog calls give.
    const std::vector<uint32_t> called = owners(EdgeKind::Calls);
    for (size_t f = 0; f < nfn; ++f) {
        if (sched_state_.program_exit_owner[f] == kAmbiguousProgramInst &&
            (called[f] == kNoProgramInst || mod_.function(static_cast<FunctionId>(f)).is_task)) {
            sched_state_.program_exit_owner[f] = called[f];
        }
    }
}

uint32_t DesignEmitter::program_exit_owner_of(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < sched_state_.program_exit_owner.size() ? sched_state_.program_exit_owner[k] : kNoProgramInst;
}

uint32_t DesignEmitter::program_inst_anchor(uint32_t inst) const {
    const uint32_t first = sched_state_.program_inst_procs[inst].front();
    return sched_state_.proc_sched_anchor[first];
}

uint32_t DesignEmitter::program_exit_relation(FunctionId id, uint32_t anchor) const {
    const uint32_t owner = program_exit_owner_of(id);
    if (owner == kNoProgramInst || owner == kAmbiguousProgramInst) {
        return owner;
    }
    return program_inst_anchor(owner) == anchor ? kOwnProgramInst : owner;
}

llvm::Value* BodyEmitter::program_inst_value(uint32_t inst) {
    const uint32_t pa = design_.program_inst_anchor(inst);
    if (pa != SignalSlot::no_anchor && pa == own_anchor_ && own_ctx_ != nullptr) {
        return ctx_field(pa, RecordPart::Program);
    }
    if (pa != SignalSlot::no_anchor) {
        design_.taint("names a program instance of another instance");
    }
    return b_.getInt32(inst);
}

// LRM 24.7. Do not decrement counters here; every marked `initial` reaches program.end
// through its abort exit and is counted once.
void BodyEmitter::lower_program_exit(Index i) {
    (void)i; // no payload: the owner is a property of the body, not of the call
    if (cur_program_inst_ == kNoProgramInst) {
        // LRM 24.7. No program `initial` reaches this subroutine, so ignore.
        return;
    }
    if (cur_program_inst_ == kAmbiguousProgramInst) {
        // TODO: `$exit` in a subroutine reached by multiple thread origins (LRM 24.7).
        throw BackendError{ ErrorReason::Unsupported,
                            "`$exit` in a subroutine reachable from more than one program "
                            "instance's `initial` procedures, or from an `initial` and from "
                            "code that is not one, is not supported: LRM 24.7 answers by "
                            "where the calling thread originates and this body is lowered "
                            "once for every caller" };
    }
    llvm::BasicBlock* exit = proc_abort_exit();
    if (exit == nullptr) {
        internal_error("internal: `$exit` in a body no thread of a program runs");
    }
    if (pcb_ == nullptr) {
        internal_error("internal: `$exit` with no thread control block");
    }
    // LRM 24.7. with_self marks the `initial`s themselves.
    emit_program_kill(cur_program_inst_, /*with_self=*/true);
    // The running caller exits through program.end or its epilogue because kill skips its own block.
    b_.CreateBr(leave_blocks(0, exit));
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "exit.dead", fn_));
}

llvm::GlobalVariable* BodyEmitter::program_initials_table() {
    if (decls_.program_initials_gv != nullptr) {
        return decls_.program_initials_gv;
    }
    auto* const                  ptr    = raw_ptr_ty();
    llvm::GlobalVariable* const  blocks = proc_pcb_table();
    std::vector<llvm::Constant*> rows;
    for (const std::vector<uint32_t>& procs : design_.sched_state_.program_inst_procs) {
        std::vector<llvm::Constant*> row;
        row.reserve(procs.size());
        for (const uint32_t p : procs) {
            llvm::Constant* at[] = { b_.getInt32(0), b_.getInt32(p) };
            row.push_back(llvm::ConstantExpr::getInBoundsGetElementPtr(decls_.proc_pcb_arr_ty, blocks, at));
        }
        auto* ty = llvm::ArrayType::get(ptr, row.size());
        rows.push_back(new llvm::GlobalVariable(root_env_.llmod, ty, true, llvm::GlobalValue::InternalLinkage,
                                                llvm::ConstantArray::get(ty, row), "clotho.program_initials.row"));
    }
    auto* ty                   = llvm::ArrayType::get(ptr, rows.size());
    decls_.program_initials_gv = new llvm::GlobalVariable(root_env_.llmod, ty, true,
                                                          llvm::GlobalValue::InternalLinkage,
                                                          llvm::ConstantArray::get(ty, rows),
                                                          "clotho.program_initials");
    return decls_.program_initials_gv;
}

// One walk over a table, so that each site costs the same however many `initial`s there are.
void BodyEmitter::emit_program_kill(uint32_t inst, bool with_self) {
    auto* const table = design_.sym(program_initials_table());
    auto* const row   = b_.CreateLoad(
      raw_ptr_ty(), b_.CreateInBoundsGEP(raw_ptr_ty(), table, program_inst_value(inst)));
    const auto n = static_cast<uint32_t>(design_.sched_state_.program_inst_procs[inst].size());
    emit_proc_wake_marked(b_.CreateCall(RUNTIME_FN(rt_proc_mark_kill_list),
                                        { row, b_.getInt32(n), b_.getInt32(with_self ? 1 : 0) }));
}

uint32_t DesignEmitter::program_inst_of(uint32_t proc_index) const {
    return proc_index < sched_state_.program_inst_of_proc.size() ? sched_state_.program_inst_of_proc[proc_index] : kNoProgramInst;
}

// LRM 24.3.
llvm::Value* BodyEmitter::program_inst_live_ptr(llvm::Value* inst) {
    if (decls_.program_inst_live_gv == nullptr) {
        auto* i32 = llvm::Type::getInt32Ty(ctx_);
        auto* ty  = llvm::ArrayType::get(i32, std::max<size_t>(design_.sched_state_.program_inst_procs.size(), 1));
        std::vector<llvm::Constant*> init;
        init.reserve(design_.sched_state_.program_inst_procs.size());
        for (const std::vector<uint32_t>& procs : design_.sched_state_.program_inst_procs) {
            init.push_back(llvm::ConstantInt::get(i32, procs.size()));
        }
        if (init.empty()) {
            init.push_back(llvm::ConstantInt::get(i32, 0));
        }
        decls_.program_inst_live_arr_ty = ty;
        decls_.program_inst_live_gv     = new llvm::GlobalVariable(root_env_.llmod,
                                                             ty,
                                                             false,
                                                             llvm::GlobalValue::InternalLinkage,
                                                             llvm::ConstantArray::get(ty, init),
                                                             "clotho.program_inst_live");
    }
    return b_.CreateInBoundsGEP(decls_.program_inst_live_arr_ty, design_.sym(decls_.program_inst_live_gv), { b_.getInt32(0), inst });
}

// LRM 24.3.
void BodyEmitter::emit_program_end(uint32_t proc_index) {
    auto*          i32  = b_.getInt32Ty();
    const uint32_t inst = design_.program_inst_of(proc_index);
    if (inst == kNoProgramInst) {
        internal_error("internal: a program `initial` with no program instance");
    }

    // Emitted only when design_uses_process_ is true.
    if (pcb_ != nullptr) {
        llvm::Value* ilive = program_inst_live_ptr(program_inst_value(inst));
        llvm::Value* ni    = b_.CreateSub(b_.CreateLoad(i32, ilive), b_.getInt32(1));
        b_.CreateStore(ni, ilive);
        auto* term = llvm::BasicBlock::Create(ctx_, "program.inst.last", fn_);
        auto* rest = llvm::BasicBlock::Create(ctx_, "program.inst.more", fn_);
        b_.CreateCondBr(b_.CreateICmpEQ(ni, b_.getInt32(0)), term, rest);

        b_.SetInsertPoint(term);
        // LRM 9.7, 9.6.3. Run before the implicit $finish below. Every `initial` of the
        // instance has ended, this one too but for publishing it, so none is marked itself.
        emit_program_kill(inst, /*with_self=*/false);
        b_.CreateBr(rest);
        b_.SetInsertPoint(rest);
    }

    llvm::Value* live = design_.program_live_ptr();
    llvm::Value* n    = b_.CreateSub(b_.CreateLoad(i32, live), b_.getInt32(1));
    b_.CreateStore(n, live);
    auto* last = llvm::BasicBlock::Create(ctx_, "program.last", fn_);
    auto* more = llvm::BasicBlock::Create(ctx_, "program.more", fn_);
    b_.CreateCondBr(b_.CreateICmpEQ(n, b_.getInt32(0)), last, more);

    b_.SetInsertPoint(last);
    llvm::Value* now = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    b_.CreateCall(RUNTIME_FN(rt_finish_coop),
                  { b_.CreateGlobalString("implicit $finish from program"), now, b_.getInt32(0) });
    if (design_.sched_state_.active_head_gv != nullptr) {
        b_.CreateStore(b_.CreateLoad(i32, design_.sym(design_.sched_state_.active_tail_gv)), design_.sym(design_.sched_state_.active_head_gv));
    }
    if (design_.sched_state_.reactive_head_gv != nullptr) {
        b_.CreateStore(b_.CreateLoad(i32, design_.sym(design_.sched_state_.reactive_tail_gv)), design_.sym(design_.sched_state_.reactive_head_gv));
    }
    if (design_.sched_state_.reactive_cont_head_gv != nullptr) {
        b_.CreateStore(b_.CreateLoad(i32, design_.sym(design_.sched_state_.reactive_cont_tail_gv)), design_.sym(design_.sched_state_.reactive_cont_head_gv));
    }
    if (design_.sched_state_.re_inactive_top_gv != nullptr) {
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.re_inactive_top_gv));
    }
    b_.CreateBr(more);
    b_.SetInsertPoint(more);
}

// -- Top-level entry --
void BodyEmitter::emit_main(const std::vector<llvm::Function*>& procs) {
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

    {
        auto* top     = llvm::ConstantDataArray::getString(ctx_, mod_.top_name);
        auto* top_var = new llvm::GlobalVariable(
          env_->llmod, top->getType(), true, llvm::GlobalValue::PrivateLinkage, top, "clotho.design.top");
        top_var->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
        auto* design_ty = rt_mirror_literal<rt_design>();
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
    b_.CreateCall(RUNTIME_FN(rt_run_init), { design_.sym(design_.sched_state_.event_pend_head_gv) });
    // LRM 19. Must run before any `new` registers a covergroup instance.
    if (!mod_.cover_types.empty() || (!config_.coverage_report.empty() && design_.queries_->has_cover_sites())) {
        b_.CreateCall(RUNTIME_FN(rt_cover_init), { cover_config_global() });
    }
    emit_gc_root_tables();
    // LRM 18.13. Seeded outside the process-index range.
    b_.CreateCall(RUNTIME_FN(rt_urandom_seed), { design_.sym(design_.rng_global_), b_.getInt64(~0ull) });

    // 64-byte aligned to cover any packed-vector alignment in the state struct.
    llvm::Value* state = design_.sym(design_.state_global_);
    design_.fill_instance_records(procs);
    init_state();
    if (design_.shadow_global_ != nullptr && design_.shadow_base_gv_ != nullptr) {
        b_.CreateStore(design_.sym(design_.shadow_global_), design_.sym(design_.shadow_base_gv_));
    }
    for (const Shadow& shadow : design_.shadows_) {
        if (shadow.base_gv != nullptr) {
            b_.CreateStore(design_.sym(shadow.gv), design_.sym(shadow.base_gv));
        }
    }

    emit_ref_name_table();

    // LRM 35.5.3. Index 0 clears the runtime table; always register at least one scope.
    if (design_uses_dpi()) {
        const llvm::FunctionCallee reg = RUNTIME_FN(rt_svdpi_scope_register);
        for (uint32_t k = 0; k < design_.dpi_scope_names_.size(); ++k) {
            const std::string& name = design_.dpi_scope_names_[k];
            b_.CreateCall(reg, { b_.CreateGlobalString(name),
                                 b_.getInt32(static_cast<uint32_t>(name.size())),
                                 b_.getInt32(k) });
        }
    }

    // Global so plain functions (which have no wheel parameter) can read the clock.
    llvm::Value* wheel = design_.sym(design_.sched_state_.wheel_gv);
    b_.CreateCall(RUNTIME_FN(rt_wheel_init), { wheel });

    b_.CreateCall(RUNTIME_FN(rt_timeformat_init),
                  { b_.getInt64(mod_.tick_fs), b_.getInt32(static_cast<uint32_t>(mod_.timeformat_units)) });

    b_.CreateCall(RUNTIME_FN(rt_sim_run), { state, wheel, drain, finals });

    runs_once_ = true;
    for (const SignalSlot& s : design_.slots_) {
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

void DesignEmitter::ensure_active_queue() {
    if (sched_state_.active_gv != nullptr) {
        return;
    }
    auto*      ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto*      i32    = llvm::Type::getInt32Ty(ctx_);
    // LRM 9.3.2. Capacity is rounded up to a power of two so monotone indices wrap with a mask.
    const auto cap = std::bit_ceil(std::max<size_t>(mod_.processes().size() + queries_->fork_ring_slots(), 1));
    sched_state_.active_mask   = static_cast<uint32_t>(cap - 1);
    sched_state_.ring_mask_gv  = new llvm::GlobalVariable(root_env_.llmod, i32, true, llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantInt::get(i32, sched_state_.active_mask), "clotho.ring_mask");

    sched_state_.queue_arr_ty = llvm::ArrayType::get(ptr_ty, cap);
    sched_state_.active_gv    = new llvm::GlobalVariable(root_env_.llmod, sched_state_.queue_arr_ty, false, llvm::GlobalValue::InternalLinkage,
                                             llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty), "clotho.active");
    sched_state_.active_head_gv = new llvm::GlobalVariable(root_env_.llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                               llvm::ConstantInt::get(i32, 0), "clotho.active_head");
    sched_state_.active_tail_gv = new llvm::GlobalVariable(root_env_.llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                               llvm::ConstantInt::get(i32, 0), "clotho.active_tail");
    auto* i64      = llvm::Type::getInt64Ty(ctx_);
    sched_state_.osc_count_gv  = new llvm::GlobalVariable(root_env_.llmod, i64, false, llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantInt::get(i64, 0), "clotho.osc_count");
}

// Threaded dispatch between thunk entries; returns null to fall back to the drain loop.
llvm::Function* BodyEmitter::active_next_fn() {
    if (decls_.active_next_fn != nullptr) {
        return decls_.active_next_fn;
    }
    design_.ensure_active_queue();
    auto*         ptr  = llvm::PointerType::getUnqual(ctx_);
    auto*         i8   = llvm::Type::getInt8Ty(ctx_);
    auto*         i32  = llvm::Type::getInt32Ty(ctx_);
    auto*         i64  = llvm::Type::getInt64Ty(ctx_);
    llvm::Module& root = root_env_.llmod;
    design_.sched_state_.active_chain_gv   = new llvm::GlobalVariable(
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
    LlvmBuilder       tb(entry);
    tb.CreateCondBr(tb.CreateICmpNE(tb.CreateLoad(i8, design_.sched_state_.active_chain_gv), tb.getInt8(0)), head, none);

    tb.SetInsertPoint(head);
    llvm::Value* const hd = tb.CreateLoad(i32, design_.sched_state_.active_head_gv);
    tb.CreateCondBr(tb.CreateICmpNE(hd, tb.CreateLoad(i32, design_.sched_state_.active_tail_gv)), slot, none);

    tb.SetInsertPoint(slot);
    llvm::Value* const idx = tb.CreateAnd(hd, tb.getInt32(design_.sched_state_.active_mask));
    llvm::Value* const hdl =
      tb.CreateLoad(ptr, tb.CreateInBoundsGEP(design_.sched_state_.queue_arr_ty, design_.sched_state_.active_gv, { tb.getInt32(0), idx }));
    llvm::Value* const addr = tb.CreatePtrToInt(hdl, i64);
    tb.CreateCondBr(tb.CreateTrunc(addr, tb.getInt1Ty()), count, none);

    tb.SetInsertPoint(count);
    llvm::Value* const n = tb.CreateAdd(tb.CreateLoad(i64, design_.sched_state_.osc_count_gv), tb.getInt64(1));
    tb.CreateCondBr(tb.CreateICmpUGT(n, tb.getInt64(config_.activation_limit)),
                    none,
                    pop,
                    llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    tb.SetInsertPoint(pop);
    tb.CreateStore(n, design_.sched_state_.osc_count_gv);
    tb.CreateStore(tb.CreateAdd(hd, tb.getInt32(1)), design_.sched_state_.active_head_gv);
    llvm::Value* const next = tb.CreateIntToPtr(tb.CreateAnd(addr, ~static_cast<uint64_t>(1)), ptr);
    ModuleEnv* const   home = env_;
    env_                    = &root_env_;
    llvm::Value* const go   = emit_trace_dispatch(tb, hdl, RT_TRACE_RING);
    env_                    = home;
    tb.CreateRet(go != nullptr ? tb.CreateSelect(go, next, llvm::ConstantPointerNull::get(ptr)) : next);

    tb.SetInsertPoint(none);
    tb.CreateRet(llvm::ConstantPointerNull::get(ptr));
    return f;
}

void BodyEmitter::emit_thunk_return() {
    auto* const        ptr  = llvm::PointerType::getUnqual(ctx_);
    llvm::Value* const next = b_.CreateCall(design_.sym(active_next_fn()), {});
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

void DesignEmitter::ensure_inactive_queue() {
    if (sched_state_.inactive_gv != nullptr) {
        return;
    }
    ensure_active_queue(); // sched_state_.queue_arr_ty is shared by both queues
    auto* i32    = llvm::Type::getInt32Ty(ctx_);
    sched_state_.inactive_gv = new llvm::GlobalVariable(root_env_.llmod, sched_state_.queue_arr_ty, false, llvm::GlobalValue::InternalLinkage,
                                            llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty), "clotho.inactive");
    sched_state_.inactive_top_gv = new llvm::GlobalVariable(root_env_.llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                                llvm::ConstantInt::get(i32, 0), "clotho.inactive_top");
}

// Emitted only when overflow guards are needed (fork or remote `disable`).
void BodyEmitter::emit_ring_full_check(LlvmBuilder& b, llvm::Value* head_ptr, llvm::Value* tail, llvm::Value* ring) {
    if (!design_.ring_guard_wanted()) {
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

llvm::Value* BodyEmitter::ring_mask(LlvmBuilder& b) {
    if (env_->is_root) {
        return b.getInt32(design_.sched_state_.active_mask);
    }
    return b.CreateLoad(b.getInt32Ty(), design_.sym(design_.sched_state_.ring_mask_gv));
}

void BodyEmitter::emit_len_full_check(LlvmBuilder& b, llvm::Value* len, llvm::Value* cap, uint32_t which) {
    if (!design_.ring_guard_wanted()) {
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
bool DesignEmitter::ring_guard_wanted() {
    return queries_->design_forks() || design_uses_disable_ || design_uses_process_;
}

// LRM 9.6.2, 9.6.3, 9.7.
bool DesignEmitter::park_claim_wanted() const {
    return design_uses_disable_ || design_uses_process_;
}

void BodyEmitter::emit_active_push(LlvmBuilder& b, llvm::Value* handle) {
    design_.ensure_active_queue();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* tl   = b.CreateLoad(i32, design_.sym(design_.sched_state_.active_tail_gv));
    emit_ring_full_check(b, design_.sym(design_.sched_state_.active_head_gv), tl, b.getInt32(RT_RING_ACTIVE));
    llvm::Value* idx  = b.CreateAnd(tl, ring_mask(b));
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), design_.sym(design_.sched_state_.active_gv), idx);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(tl, b.getInt32(1)), design_.sym(design_.sched_state_.active_tail_gv));
}

void BodyEmitter::emit_inactive_push(LlvmBuilder& b, llvm::Value* handle) {
    design_.ensure_inactive_queue();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* sp   = b.CreateLoad(i32, design_.sym(design_.sched_state_.inactive_top_gv));
    emit_len_full_check(b, sp, b.CreateAdd(ring_mask(b), b.getInt32(1)), RT_RING_INACTIVE);
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), design_.sym(design_.sched_state_.inactive_gv), sp);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(sp, b.getInt32(1)), design_.sym(design_.sched_state_.inactive_top_gv));
}

// LRM 4.4.2.6, 24.3.
// TODO: blocking action blocks can queue an unbounded number of ready reactive frames;
// needs a growable ring.
void DesignEmitter::ensure_reactive_queue() {
    if (sched_state_.reactive_gv != nullptr) {
        return;
    }
    ensure_active_queue(); // sched_state_.queue_arr_ty and sched_state_.active_mask are shared
    auto* i32         = llvm::Type::getInt32Ty(ctx_);
    sched_state_.reactive_gv      = new llvm::GlobalVariable(root_env_.llmod, sched_state_.queue_arr_ty, false,
                                                 llvm::GlobalValue::InternalLinkage,
                                                 llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty),
                                                 "clotho.reactive");
    sched_state_.reactive_head_gv = new llvm::GlobalVariable(root_env_.llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                                 llvm::ConstantInt::get(i32, 0), "clotho.reactive_head");
    sched_state_.reactive_tail_gv = new llvm::GlobalVariable(root_env_.llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                                 llvm::ConstantInt::get(i32, 0), "clotho.reactive_tail");
}

// LRM 24.3.1, 4.7. Drained before the reactive ring so continuous updates settle first.
void DesignEmitter::ensure_reactive_cont_queue() {
    if (sched_state_.reactive_cont_gv != nullptr) {
        return;
    }
    ensure_reactive_queue(); // sched_state_.queue_arr_ty and sched_state_.active_mask are shared
    auto* i32              = llvm::Type::getInt32Ty(ctx_);
    sched_state_.reactive_cont_gv      = new llvm::GlobalVariable(root_env_.llmod,
                                                      sched_state_.queue_arr_ty,
                                                      false,
                                                      llvm::GlobalValue::InternalLinkage,
                                                      llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty),
                                                      "clotho.reactive_cont");
    sched_state_.reactive_cont_head_gv = new llvm::GlobalVariable(root_env_.llmod,
                                                      i32,
                                                      false,
                                                      llvm::GlobalValue::InternalLinkage,
                                                      llvm::ConstantInt::get(i32, 0),
                                                      "clotho.reactive_cont_head");
    sched_state_.reactive_cont_tail_gv = new llvm::GlobalVariable(root_env_.llmod,
                                                      i32,
                                                      false,
                                                      llvm::GlobalValue::InternalLinkage,
                                                      llvm::ConstantInt::get(i32, 0),
                                                      "clotho.reactive_cont_tail");
}

// LRM 4.4.2.7.
void DesignEmitter::ensure_re_inactive_queue() {
    if (sched_state_.re_inactive_gv != nullptr) {
        return;
    }
    ensure_reactive_queue(); // sched_state_.queue_arr_ty is shared by every queue
    auto* i32           = llvm::Type::getInt32Ty(ctx_);
    sched_state_.re_inactive_gv     = new llvm::GlobalVariable(root_env_.llmod, sched_state_.queue_arr_ty, false,
                                                   llvm::GlobalValue::InternalLinkage,
                                                   llvm::ConstantAggregateZero::get(sched_state_.queue_arr_ty),
                                                   "clotho.re_inactive");
    sched_state_.re_inactive_top_gv = new llvm::GlobalVariable(root_env_.llmod, i32, false, llvm::GlobalValue::InternalLinkage,
                                                   llvm::ConstantInt::get(i32, 0), "clotho.re_inactive_top");
}

void BodyEmitter::emit_reactive_push(LlvmBuilder& b, llvm::Value* handle) {
    design_.ensure_reactive_queue();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* tl   = b.CreateLoad(i32, design_.sym(design_.sched_state_.reactive_tail_gv));
    emit_ring_full_check(b, design_.sym(design_.sched_state_.reactive_head_gv), tl, b.getInt32(RT_RING_REACTIVE));
    llvm::Value* idx  = b.CreateAnd(tl, ring_mask(b));
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), design_.sym(design_.sched_state_.reactive_gv), idx);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(tl, b.getInt32(1)), design_.sym(design_.sched_state_.reactive_tail_gv));
}

void BodyEmitter::emit_reactive_cont_push(LlvmBuilder& b, llvm::Value* handle) {
    design_.ensure_reactive_cont_queue();
    auto*        i32 = b.getInt32Ty();
    llvm::Value* tl  = b.CreateLoad(i32, design_.sym(design_.sched_state_.reactive_cont_tail_gv));
    emit_ring_full_check(b, design_.sym(design_.sched_state_.reactive_cont_head_gv), tl, b.getInt32(RT_RING_REACTIVE));
    llvm::Value* idx  = b.CreateAnd(tl, ring_mask(b));
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), design_.sym(design_.sched_state_.reactive_cont_gv), idx);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(tl, b.getInt32(1)), design_.sym(design_.sched_state_.reactive_cont_tail_gv));
}

void BodyEmitter::emit_re_inactive_push(LlvmBuilder& b, llvm::Value* handle) {
    design_.ensure_re_inactive_queue();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* sp   = b.CreateLoad(i32, design_.sym(design_.sched_state_.re_inactive_top_gv));
    emit_len_full_check(b, sp, b.CreateAdd(ring_mask(b), b.getInt32(1)), RT_RING_RE_INACTIVE);
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), design_.sym(design_.sched_state_.re_inactive_gv), sp);
    b.CreateStore(handle, slot);
    b.CreateStore(b.CreateAdd(sp, b.getInt32(1)), design_.sym(design_.sched_state_.re_inactive_top_gv));
}

// LRM 24.3, 24.3.1. Valid only when body_home_is_runtime_ is false.
bool BodyEmitter::reactive_home() const {
    return in_program_body_ || in_reactive_home_body_ || in_reactive_home_fn_;
}

// Only the seed loop uses this. `continuous` sets kReactiveContTag (bit 2).
llvm::Value* BodyEmitter::tag_reactive_home(LlvmBuilder& b, llvm::Value* handle, bool reactive, bool continuous) {
    if (!reactive || !design_.design_uses_reactive_) {
        return handle;
    }
    assert((!continuous || design_.design_uses_reactive_cont_) && "a continuous tag needs the continuous ring's strip");
    auto* i64 = b.getInt64Ty();
    return b.CreateIntToPtr(b.CreateOr(b.CreatePtrToInt(handle, i64),
                                       llvm::ConstantInt::get(i64, continuous ? kReactiveContTag : kReactiveHomeTag)),
                            llvm::PointerType::getUnqual(ctx_));
}

// LRM 24.3.1, 16.17. Spilled into the coroutine frame so it survives suspends.
llvm::Value* BodyEmitter::home_ptr() {
    if (coro().home_ptr == nullptr) {
        coro().home_ptr = entry_alloca(b_.getInt8Ty(), "home_region");
        LlvmBuilder ab(coro().handle->getParent(), std::next(coro().handle->getIterator()));
        ab.CreateStore(home_arg_ != nullptr
                         ? home_arg_
                         : static_cast<llvm::Value*>(ab.getInt8(reactive_home() ? kReactiveHomeTag : 0)),
                       coro().home_ptr);
    }
    return coro().home_ptr;
}

llvm::Value* BodyEmitter::current_home(LlvmBuilder& b) {
    if (!body_home_is_runtime_) {
        return b.getInt8(reactive_home() ? kReactiveHomeTag : 0);
    }
    return in_coroutine_body() ? b.CreateLoad(b.getInt8Ty(), home_ptr()) : home_arg_;
}

// False in a function emitted from within a coroutine's body (emit_ref_wake_thunk).
bool BodyEmitter::in_coroutine_body() const {
    return coro_.has_value() && coro_->handle->getFunction() == fn_;
}

// LRM 24.3.1.
llvm::Value* BodyEmitter::callee_home() {
    return current_home(b_);
}

llvm::Value* BodyEmitter::parked_handle(LlvmBuilder& b, llvm::Value* handle) {
    // Both emit and strip read design_uses_reactive_ so the tag cannot be left on a handle.
    if (!design_.design_uses_reactive_) {
        return handle;
    }
    if (!body_home_is_runtime_) {
        return reactive_home() ? tag_reactive_home(b, handle, /*reactive=*/true) : handle;
    }
    auto*        i64 = b.getInt64Ty();
    llvm::Value* tag = b.CreateZExt(current_home(b), i64);
    return b.CreateIntToPtr(b.CreateOr(b.CreatePtrToInt(handle, i64), tag), llvm::PointerType::getUnqual(ctx_));
}

void BodyEmitter::emit_wake_push(LlvmBuilder& b, llvm::Value* parked, const TraceCause& why) {
    if (!design_.design_uses_reactive_) {
        emit_trace_wake(b, parked, why);
        emit_active_push(b, parked);
        return;
    }
    design_.ensure_active_queue();
    design_.ensure_reactive_queue();
    auto*        i64  = b.getInt64Ty();
    auto*        i32  = b.getInt32Ty();
    llvm::Value* addr = b.CreatePtrToInt(parked, i64);
    llvm::Value* home = b.CreateICmpEQ(b.CreateAnd(addr, llvm::ConstantInt::get(i64, 3)),
                                       llvm::ConstantInt::get(i64, kReactiveHomeTag));
    const uint64_t strip = design_.design_uses_reactive_cont_ ? kReactiveContTag : kReactiveHomeTag;
    llvm::Value*   bare  = b.CreateAnd(addr, llvm::ConstantInt::get(i64, ~strip));
    llvm::Value* hdl  = b.CreateIntToPtr(b.CreateSelect(home, bare, addr),
                                         llvm::PointerType::getUnqual(ctx_));
    llvm::Value* arr  = b.CreateSelect(home, design_.sym(design_.sched_state_.reactive_gv), design_.sym(design_.sched_state_.active_gv));
    llvm::Value* tp   = b.CreateSelect(home, design_.sym(design_.sched_state_.reactive_tail_gv), design_.sym(design_.sched_state_.active_tail_gv));
    llvm::Value* hp   = b.CreateSelect(home, design_.sym(design_.sched_state_.reactive_head_gv), design_.sym(design_.sched_state_.active_head_gv));
    llvm::Value* cont = nullptr;
    if (design_.design_uses_reactive_cont_) {
        design_.ensure_reactive_cont_queue();
        cont = b.CreateICmpEQ(b.CreateAnd(addr, llvm::ConstantInt::get(i64, 7)),
                              llvm::ConstantInt::get(i64, kReactiveContTag));
        arr  = b.CreateSelect(cont, design_.sym(design_.sched_state_.reactive_cont_gv), arr);
        tp   = b.CreateSelect(cont, design_.sym(design_.sched_state_.reactive_cont_tail_gv), tp);
        hp   = b.CreateSelect(cont, design_.sym(design_.sched_state_.reactive_cont_head_gv), hp);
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
    emit_ring_full_check(b, hp, tl, b.CreateSelect(home, b.getInt32(RT_RING_REACTIVE), b.getInt32(RT_RING_ACTIVE)));
    llvm::Value* idx  = b.CreateAnd(tl, ring_mask(b));
    llvm::Value* slot = b.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), arr, idx);
    b.CreateStore(hdl, slot);
    b.CreateStore(b.CreateAdd(tl, b.getInt32(1)), tp);
}

// LRM 4.4.2.7. Ring entries are untagged handles.
void BodyEmitter::emit_zero_delay_push(LlvmBuilder& b, llvm::Value* handle) {
    // Set the scheduled flag so a `disable` cannot double-push a `#0`-parked activation.
    if (design_.park_claim_wanted() && sched_ptr_ != nullptr) {
        b.CreateStore(b.getInt64(1), sched_ptr_);
    }
    emit_by_home(b, [&] { emit_re_inactive_push(b, handle); }, [&] { emit_inactive_push(b, handle); });
}

// LRM 9.3.2.
void BodyEmitter::emit_region_push(LlvmBuilder& b, llvm::Value* handle) {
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

void BodyEmitter::emit_active_run(llvm::Value* state, llvm::Value* wheel, const std::vector<llvm::Function*>& procs) {
    design_.ensure_active_queue();
    auto* ptr_ty        = llvm::PointerType::getUnqual(ctx_);
    auto* i32           = b_.getInt32Ty();
    const bool uses_vcd = design_uses_vcd();

    // Subscribe static always blocks without resuming them so coro-elide is preserved.
    b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.active_head_gv));
    b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.active_tail_gv));
    b_.CreateStore(b_.getInt64(0), design_.sym(design_.sched_state_.osc_count_gv));
    const bool has_inactive = design_.sched_state_.inactive_gv != nullptr; // some #0 was lowered
    if (has_inactive) {
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.inactive_top_gv));
    }
    if (design_.sched_state_.reactive_gv != nullptr) {
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.reactive_head_gv));
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.reactive_tail_gv));
    }
    if (design_.sched_state_.reactive_cont_gv != nullptr) {
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.reactive_cont_head_gv));
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.reactive_cont_tail_gv));
    }
    if (design_.sched_state_.re_inactive_gv != nullptr) {
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.re_inactive_top_gv));
    }
    // Clear residual array-NBA buffers left by a prior run in this process.
    if (!design_.array_nba_sigs_.empty() || !design_.agg_nba_sigs_.empty() || !design_.handle_nba_sigs_.empty() ||
        !design_.string_nba_sigs_.empty()) {
        b_.CreateCall(RUNTIME_FN(rt_nba_arr_reset), {});
    }
    // Reclaim residual intra-assignment records left by a prior run.
    if (!design_.intra_nba_sigs_.empty()) {
        b_.CreateCall(RUNTIME_FN(rt_intra_reset), {});
    }

    // LRM 6.8. Run before process creation so initializers generate no events. A function an
    // initializer calls stores as it does at any time, so until the processes exist every
    // wake word reads as already claimed, and no store queues one.
    const bool preinit = std::ranges::any_of(
      mod_.processes(), [](const Process& p) { return p.activation == Activation::PreInit; });
    const auto claim_all = [&](uint64_t word) {
        auto* const gv = design_.sched_state_.wake_gv;
        if (!preinit || gv == nullptr) {
            return;
        }
        auto* const array = llvm::cast<llvm::ArrayType>(gv->getValueType());
        auto* const fn    = b_.GetInsertBlock()->getParent();
        auto* const entry = b_.GetInsertBlock();
        auto* const loop  = llvm::BasicBlock::Create(ctx_, "wake.claim", fn);
        auto* const done  = llvm::BasicBlock::Create(ctx_, "wake.claimed", fn);
        b_.CreateBr(loop);
        b_.SetInsertPoint(loop);
        auto* const i = b_.CreatePHI(b_.getInt32Ty(), 2);
        i->addIncoming(b_.getInt32(0), entry);
        llvm::Value* const element =
          b_.CreateInBoundsGEP(array, design_.sym(gv), { b_.getInt32(0), i, b_.getInt32(0) });
        b_.CreateStore(b_.getInt64(word), element);
        llvm::Value* const next = b_.CreateAdd(i, b_.getInt32(1));
        i->addIncoming(next, loop);
        b_.CreateCondBr(b_.CreateICmpULT(next, b_.getInt32(array->getNumElements())), loop, done);
        b_.SetInsertPoint(done);
    };
    claim_all(~uint64_t{ 0 });
    emit_run_once(Activation::PreInit, wheel, procs);
    claim_all(0);

    // A $finish taken by an initializer ends the run before anything starts.
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* wdone = llvm::BasicBlock::Create(ctx_, "wheel.done", fn);
    if (design_.queries_->design_has_finish()) {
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
    const bool has_thunk = std::any_of(design_.sched_state_.sched.begin(), design_.sched_state_.sched.end(),
                                        [](const SchedGroup& sg) { return sg.thunk; });
    auto* thunk_fnty = llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty, ptr_ty, ptr_ty }, false);
    const auto call_thunk = [&](llvm::Value* addr) {
        auto* const wake  = b_.CreateIntToPtr(b_.CreateAnd(addr, ~static_cast<uint64_t>(1)), ptr_ty);
        auto* const entry = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(wake_ty(), wake, 2));
        auto* const rec   = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(wake_ty(), wake, 3));
        b_.CreateCall(thunk_fnty, entry, { wake, rec, wheel });
    };
    const bool has_nba = !design_.array_nba_sigs_.empty() || !design_.agg_nba_sigs_.empty() || !design_.handle_nba_sigs_.empty() ||
                         !design_.string_nba_sigs_.empty() || !design_.block_commits_.empty() || design_.design_uses_nb_events_ ||
                         !design_.intra_nba_sigs_.empty();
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
    llvm::Value* hd = b_.CreateLoad(i32, design_.sym(design_.sched_state_.active_head_gv));
    llvm::Value* tl = b_.CreateLoad(i32, design_.sym(design_.sched_state_.active_tail_gv));
    // Keep the $finish check on the queue-empty edge (lower_finish empties the queue).
    if (design_.queries_->design_has_finish()) {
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
        llvm::Value* n  = b_.CreateAdd(b_.CreateLoad(i64, design_.sym(design_.sched_state_.osc_count_gv)), b_.getInt64(1));
        b_.CreateStore(n, design_.sym(design_.sched_state_.osc_count_gv));
        b_.CreateCondBr(b_.CreateICmpUGT(n, b_.getInt64(config_.activation_limit)), osc_abort, osc_ok);
        b_.SetInsertPoint(osc_abort);
        b_.CreateCall(RUNTIME_FN(rt_oscillation_abort), { wheel });
        b_.CreateUnreachable();
        b_.SetInsertPoint(osc_ok);
    }
    b_.CreateStore(b_.CreateAdd(hd, b_.getInt32(1)), design_.sym(design_.sched_state_.active_head_gv));
    llvm::Value* idx  = b_.CreateAnd(hd, b_.getInt32(design_.sched_state_.active_mask));
    llvm::Value* slot = b_.CreateInBoundsGEP(design_.sched_state_.queue_arr_ty, design_.sym(design_.sched_state_.active_gv), { b_.getInt32(0), idx });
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
        if (design_.sched_state_.active_chain_gv != nullptr) {
            b_.CreateStore(b_.getInt8(1), design_.sched_state_.active_chain_gv);
        }
        call_thunk(addr);
        if (design_.sched_state_.active_chain_gv != nullptr) {
            b_.CreateStore(b_.getInt8(0), design_.sched_state_.active_chain_gv);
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
        llvm::Value* n = b_.CreateLoad(i32, design_.sym(design_.sched_state_.inactive_top_gv));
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
        llvm::Value* src = b_.CreateInBoundsGEP(design_.sched_state_.queue_arr_ty, design_.sym(design_.sched_state_.inactive_gv), { b_.getInt32(0), i });
        llvm::Value* dst = b_.CreateInBoundsGEP(design_.sched_state_.queue_arr_ty, design_.sym(design_.sched_state_.active_gv), { b_.getInt32(0), i });
        llvm::Value* parked = b_.CreateLoad(ptr_ty, src);
        emit_trace_wake(b_, parked, { .kind = RT_TRACE_INACTIVE });
        b_.CreateStore(parked, dst);
        i->addIncoming(b_.CreateAdd(i, b_.getInt32(1)), pbody);
        b_.CreateBr(phead);

        b_.SetInsertPoint(pdone);
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.active_head_gv));
        b_.CreateStore(n, design_.sym(design_.sched_state_.active_tail_gv));
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.inactive_top_gv));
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
    if (design_.queries_->has_observed() || design_.design_uses_observed_ || design_.design_uses_defer_) {
        emit_trace_region(RT_TRACE_REG_OBSERVED);
    }
    // LRM 4.4.2.5. Observed stores are ordinary writes and may re-wake Active processes.
    if (design_.queries_->has_observed()) {
        emit_run_once(Activation::Observed, wheel, procs);
        // Re-settle Active before Reactive if Observed woke any process.
        auto*        settled = llvm::BasicBlock::Create(ctx_, "observed.settled", fn);
        llvm::Value* ohd     = b_.CreateLoad(i32, design_.sym(design_.sched_state_.active_head_gv));
        llvm::Value* otl     = b_.CreateLoad(i32, design_.sym(design_.sched_state_.active_tail_gv));
        b_.CreateCondBr(b_.CreateICmpNE(ohd, otl), active_in, settled);
        b_.SetInsertPoint(settled);
    }
    // LRM 4.4.2.4, 12.4.2, 12.5.3, 16.4.
    if (design_.design_uses_observed_ || design_.design_uses_defer_) {
        b_.CreateCall(RUNTIME_FN(rt_observed_flush), {});
    }
    // LRM 4.4.2.6, 4.4.2.7.
    if (design_.design_uses_reactive_) {
        auto* rcheck    = llvm::BasicBlock::Create(ctx_, "reactive.check", fn);
        auto* rbody     = llvm::BasicBlock::Create(ctx_, "reactive.body", fn);
        auto* rdestroy  = llvm::BasicBlock::Create(ctx_, "reactive.destroy", fn);
        auto* rcont     = llvm::BasicBlock::Create(ctx_, "reactive.cont", fn);
        auto* rdone     = llvm::BasicBlock::Create(ctx_, "reactive.done", fn);
        const bool has_re_inactive = design_.sched_state_.re_inactive_gv != nullptr; // some #0 in reactive code
        // LRM 4.4.2.8.
        auto* rncheck = (has_nba || design_.queries_->has_renba()) ? llvm::BasicBlock::Create(ctx_, "re_nba.check", fn) : rdone;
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
        llvm::Value* rhd = b_.CreateLoad(i32, design_.sym(design_.sched_state_.reactive_head_gv));
        llvm::Value* rtl = b_.CreateLoad(i32, design_.sym(design_.sched_state_.reactive_tail_gv));
        // LRM 4.7. Continuous reactive ring has strict priority over reactive.
        llvm::Value* ready     = b_.CreateICmpNE(rhd, rtl);
        llvm::Value* from_cont = nullptr;
        llvm::Value* chd       = nullptr;
        if (design_.sched_state_.reactive_cont_gv != nullptr) {
            chd       = b_.CreateLoad(i32, design_.sym(design_.sched_state_.reactive_cont_head_gv));
            from_cont = b_.CreateICmpNE(chd, b_.CreateLoad(i32, design_.sym(design_.sched_state_.reactive_cont_tail_gv)));
            ready     = b_.CreateOr(ready, from_cont);
        }
        if (design_.queries_->design_has_finish()) {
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
            llvm::Value* n         = b_.CreateAdd(b_.CreateLoad(i64, design_.sym(design_.sched_state_.osc_count_gv)), b_.getInt64(1));
            b_.CreateStore(n, design_.sym(design_.sched_state_.osc_count_gv));
            b_.CreateCondBr(b_.CreateICmpUGT(n, b_.getInt64(config_.activation_limit)), osc_abort, osc_ok);
            b_.SetInsertPoint(osc_abort);
            b_.CreateCall(RUNTIME_FN(rt_oscillation_abort), { wheel });
            b_.CreateUnreachable();
            b_.SetInsertPoint(osc_ok);
        }
        llvm::Value* rpop  = rhd;
        llvm::Value* rhead = design_.sym(design_.sched_state_.reactive_head_gv);
        llvm::Value* rring = design_.sym(design_.sched_state_.reactive_gv);
        if (from_cont != nullptr) {
            rpop  = b_.CreateSelect(from_cont, chd, rhd);
            rhead = b_.CreateSelect(from_cont, design_.sym(design_.sched_state_.reactive_cont_head_gv), rhead);
            rring = b_.CreateSelect(from_cont, design_.sym(design_.sched_state_.reactive_cont_gv), rring);
        }
        b_.CreateStore(b_.CreateAdd(rpop, b_.getInt32(1)), rhead);
        llvm::Value* ridx  = b_.CreateAnd(rpop, b_.getInt32(design_.sched_state_.active_mask));
        llvm::Value* rslot = b_.CreateInBoundsGEP(design_.sched_state_.queue_arr_ty, rring, { b_.getInt32(0), ridx });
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
            llvm::Value* rn = b_.CreateLoad(i32, design_.sym(design_.sched_state_.re_inactive_top_gv));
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
            llvm::Value* rsrc = b_.CreateInBoundsGEP(design_.sched_state_.queue_arr_ty, design_.sym(design_.sched_state_.re_inactive_gv), { b_.getInt32(0), rk });
            llvm::Value* rdst = b_.CreateInBoundsGEP(design_.sched_state_.queue_arr_ty, design_.sym(design_.sched_state_.reactive_gv), { b_.getInt32(0), rk });
            llvm::Value* rparked = b_.CreateLoad(ptr_ty, rsrc);
            emit_trace_wake(b_, rparked, { .kind = RT_TRACE_INACTIVE, .ring = b_.getInt32(RT_TRACE_QUEUE_REACTIVE) });
            b_.CreateStore(rparked, rdst);
            rk->addIncoming(b_.CreateAdd(rk, b_.getInt32(1)), rpbody);
            b_.CreateBr(rphead);

            b_.SetInsertPoint(rpdone);
            b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.reactive_head_gv));
            b_.CreateStore(rn, design_.sym(design_.sched_state_.reactive_tail_gv));
            b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.re_inactive_top_gv));
            b_.CreateBr(reactive_in);
        }

        if (has_nba || design_.queries_->has_renba()) {
            // LRM 4.4.2.8. Reuses active staging state because the earlier commit consumed it.
            b_.SetInsertPoint(rncheck);
            // LRM 14.16, 14.16.2, 4.4.2.8.
            if (design_.queries_->has_renba()) {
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
        llvm::Value* rahd     = b_.CreateLoad(i32, design_.sym(design_.sched_state_.active_head_gv));
        llvm::Value* ratl     = b_.CreateLoad(i32, design_.sym(design_.sched_state_.active_tail_gv));
        b_.CreateCondBr(b_.CreateICmpNE(rahd, ratl), active_in, rsettled);
        b_.SetInsertPoint(rsettled);
    }
    // LRM 21.7, 16.4.
    if (design_.design_uses_defer_ || uses_vcd || design_.design_uses_strobe_ || design_.design_uses_monitor_) {
        emit_trace_region(RT_TRACE_REG_POSTPONED);
    }
    if (design_.design_uses_defer_) {
        b_.CreateCall(RUNTIME_FN(rt_defer_flush_final), {});
    }
    if (uses_vcd) {
        b_.CreateCall(RUNTIME_FN(rt_vcd_flush), { b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel }) });
    }
    // LRM 21.2.2. Strobe bodies never suspend.
    if (design_.design_uses_strobe_) {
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
    if (design_.design_uses_monitor_) {
        auto* fn      = b_.GetInsertBlock()->getParent();
        auto* run_bb  = llvm::BasicBlock::Create(ctx_, "monitor.run", fn);
        auto* cont_bb = llvm::BasicBlock::Create(ctx_, "monitor.cont", fn);
        auto* ptr_ty  = llvm::PointerType::getUnqual(ctx_);
        llvm::Value* ramp = b_.CreateCall(RUNTIME_FN(rt_monitor_active_ramp), {});
        b_.CreateCondBr(b_.CreateICmpNE(ramp, llvm::ConstantPointerNull::get(ptr_ty)),
                        run_bb, cont_bb);
        b_.SetInsertPoint(run_bb);
        llvm::Value* record = entry_alloca(ptr_ty, "monitor.record");
        b_.CreateStore(llvm::ConstantPointerNull::get(ptr_ty), record);
        const Signature sig    = plain_task_convention(mod_);
        llvm::Value*    active = b_.CreateCall(RUNTIME_FN(rt_monitor_active_record), {});
        CallArgs        call   = begin_call(sig,
                                            { .rng     = design_.sym(design_.rng_global_),
                                              .wheel   = wheel,
                                              .process = llvm::ConstantPointerNull::get(ptr_ty),
                                              .home    = b_.getInt8(0) },
                                            record);
        llvm::Value*    hdl    = emit_call(call, ramp, active);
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
    b_.CreateStore(b_.getInt64(0), design_.sym(design_.sched_state_.osc_count_gv));
    // LRM 4.4.2.1, 10.3.3. Preponed must run before inertial CA release.
    const bool preponed = design_.queries_->has_preponed();
    if (preponed || !design_.inertial_sigs_.empty()) {
        emit_trace_region(RT_TRACE_REG_PREPONED);
    }
    if (preponed) {
        // LRM 4.4.2.1.
        emit_run_once(Activation::Preponed, wheel, procs);
    }
    // LRM 10.3.3.
    for (const Signal sig : design_.inertial_sigs_) {
        emit_intra_commit(sig);
    }
    b_.CreateBr(active_in);

    b_.SetInsertPoint(wtick); // unreachable now; kept so block wiring stays valid
    b_.CreateBr(wdone);

    b_.SetInsertPoint(wdone);
}

// Global so function bodies (which have no wheel parameter) can read the clock.
void DesignEmitter::build_wheel_global() {
    auto* wheel_ty = llvm::ArrayType::get(b_.getInt8Ty(), sizeof(rt_wheel));
    sched_state_.wheel_gv      = new llvm::GlobalVariable(env_->llmod, wheel_ty, false,
                                              llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantAggregateZero::get(wheel_ty),
                                              "clotho.wheel");
    sched_state_.wheel_gv->setAlignment(llvm::Align(alignof(rt_wheel)));
}

} // namespace clotho::ir::backend
