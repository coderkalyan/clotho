// Process groups, functions and tasks: frames, arguments and calls.

#include "ir/llvm/BodyEmitter.h"

#include <llvm/Analysis/ValueTracking.h>
#include <llvm/IR/MDBuilder.h>

namespace clotho::ir::backend {

// Tell LLVM what a thunk group's memory accesses can overlap. Three alias scopes:
// own state, foreign state, and the instance record. Wake-service calls are noalias.
static void annotate_signal_scope(llvm::Function& fn, llvm::Value* ctx) {
    const auto is_state_gv = [](const llvm::Value* v) {
        const auto* gv = llvm::dyn_cast<llvm::GlobalVariable>(v);
        if (gv == nullptr) {
            return false;
        }
        const llvm::StringRef n = gv->getName();
        return n == "clotho.state" || n.ends_with(".state") || n.ends_with(".shadow");
    };
    const auto is_sched_gv = [](const llvm::Value* v) {
        const auto* gv = llvm::dyn_cast<llvm::GlobalVariable>(v);
        if (gv == nullptr) {
            return false;
        }
        const llvm::StringRef n = gv->getName();
        return n == "clotho.wake" || n == "clotho.wake.mask" || n == "clotho.active" ||
               n == "clotho.active_tail" || n == "clotho.ring_mask";
    };
    // Own state: through a base load tagged `clotho.base` "own". Foreign state:
    // through "foreign". A state global is in both state scopes.
    const unsigned base_kind = fn.getContext().getMDKindID("clotho.base");
    const auto record_mem = [&](const llvm::Value* p) {
        return ctx != nullptr && llvm::getUnderlyingObject(p, 16) == ctx;
    };
    // 0 not signal state, 1 own, 2 foreign, 3 either.
    const auto state_kind = [&](const llvm::Value* p) -> int {
        const llvm::Value* u = llvm::getUnderlyingObject(p, 16);
        if (is_state_gv(u)) {
            return 3;
        }
        const auto* li = llvm::dyn_cast<llvm::LoadInst>(u);
        if (li == nullptr || ctx == nullptr || llvm::getUnderlyingObject(li->getPointerOperand(), 16) != ctx) {
            return 0;
        }
        const llvm::MDNode* tag = li->getMetadata(base_kind);
        if (tag == nullptr) {
            return 3;
        }
        return llvm::cast<llvm::MDString>(tag->getOperand(0))->getString() == "own" ? 1 : 2;
    };
    llvm::LLVMContext&  c      = fn.getContext();
    llvm::MDBuilder     mdb(c);
    llvm::MDNode* const domain  = mdb.createAliasScopeDomain("clotho.memory");
    llvm::MDNode* const own     = llvm::MDNode::get(c, { mdb.createAliasScope("own state", domain) });
    llvm::MDNode* const foreign = llvm::MDNode::get(c, { mdb.createAliasScope("foreign state", domain) });
    llvm::MDNode* const rec     = llvm::MDNode::get(c, { mdb.createAliasScope("instance record", domain) });
    llvm::MDNode* const state   = llvm::MDNode::concatenate(own, foreign);
    llvm::MDNode* const all     = llvm::MDNode::concatenate(state, rec);
    const auto add = [&](llvm::Instruction& i, unsigned kind, llvm::MDNode* list) {
        i.setMetadata(kind, llvm::MDNode::concatenate(i.getMetadata(kind), list));
    };
    for (llvm::BasicBlock& bb : fn) {
        for (llvm::Instruction& i : bb) {
            const llvm::Value* ptr = nullptr;
            if (auto* l = llvm::dyn_cast<llvm::LoadInst>(&i)) {
                ptr = l->getPointerOperand();
            } else if (auto* s = llvm::dyn_cast<llvm::StoreInst>(&i)) {
                ptr = s->getPointerOperand();
            } else if (auto* call = llvm::dyn_cast<llvm::CallInst>(&i)) {
                const llvm::Function* f = call->getCalledFunction();
                if (f == nullptr) {
                    continue;
                }
                // `notify` touches only wake slots and the ring; the others also
                // write records (port lists, NBA bookkeeping), never signal state.
                if (f->getName().starts_with("clotho.notify")) {
                    add(i, llvm::LLVMContext::MD_noalias, all);
                } else if (f->getName().starts_with("clotho.store.bound") ||
                           f->getName() == "clotho.nba_block_enqueue") {
                    add(i, llvm::LLVMContext::MD_noalias, state);
                }
                continue;
            } else {
                continue;
            }
            switch (state_kind(ptr)) {
                case 1:
                    add(i, llvm::LLVMContext::MD_alias_scope, own);
                    add(i, llvm::LLVMContext::MD_noalias, llvm::MDNode::concatenate(foreign, rec));
                    continue;
                case 2:
                    add(i, llvm::LLVMContext::MD_alias_scope, foreign);
                    add(i, llvm::LLVMContext::MD_noalias, llvm::MDNode::concatenate(own, rec));
                    continue;
                case 3:
                    add(i, llvm::LLVMContext::MD_alias_scope, state);
                    add(i, llvm::LLVMContext::MD_noalias, rec);
                    continue;
                default:
                    break;
            }
            if (record_mem(ptr)) {
                add(i, llvm::LLVMContext::MD_alias_scope, rec);
                add(i, llvm::LLVMContext::MD_noalias, state);
            } else if (is_sched_gv(llvm::getUnderlyingObject(ptr, 16))) {
                add(i, llvm::LLVMContext::MD_noalias, all);
            }
        }
    }
}

// Lower one fusion group. A coroutine group lowers to one coroutine whose members
// share a frame and run back-to-back per wake. A thunk group lowers to one plain function.
Emitter::LoweredBody DesignEmitter::lower_group(uint32_t g) {
    LoweredBody body;
    body.anchor = sched_state_.group_unit_anchor[g];
    const Recording recording(*this, body);
    body.fn = BodyEmitter(*this, BodyKind::Process).lower_group_body(sched_state_.groups[g]);
    emit_block_commits(body);
    return body;
}

void BodyEmitter::begin_member(const Ir& ir) {
    const size_t n = ir.inst_count();
    ir_            = &ir;
    cur_inst_      = Index{ 0 };
    member_        = MemberState{};
    member_.types  = value_types(mod_, ir);
    member_.values.resize(n);
    member_.lvals.resize(n);
    member_.strs.resize(n);
    member_.dynarr_rets.resize(n);
    member_.agg_elem_rets.resize(n);
}

llvm::Function* BodyEmitter::lower_group_body(const std::vector<uint32_t>& members) {
    const auto     all        = mod_.processes();
    const uint32_t proc_index = members.front();
    const Process& proc       = all[proc_index];
    ir_                       = &proc.ir;

    const uint32_t g_ = design_.sched_state_.group_of[proc_index];
    own_anchor_       = design_.sched_state_.group_unit_anchor[g_];
    if (own_anchor_ != SignalSlot::no_anchor) {
        own_ordinal_ = design_.sched_state_.proc_sched_ord[proc_index];
    }
    sched_ptr_ = own_anchor_ != SignalSlot::no_anchor ? nullptr : design_.sched_flag_ptr(proc_index);

    // LRM 16.4, 16.4.2. Per-process generation counter drops reports from superseded activations.
    if (std::any_of(members.begin(), members.end(),
                    [&](uint32_t m) { return design_.facts_.processes[m].gen_counter; })) {
        cur_defer_group_ = static_cast<int32_t>(g_);
    }
    // An activation start is a flush point of the group's reports (LRM 16.4.2), and the
    // group is the running thread from here until it parks, so it publishes its counter.
    const auto begin_activation = [&] {
        emit_defer_gen_bump();
        if (decls_.gen_gv != nullptr && cur_defer_group_ >= 0) {
            store_gen(defer_gen_ptr());
        }
    };

    const uint32_t ua   = design_.sched_state_.group_unit_anchor[g_];
    std::string    name = ua != SignalSlot::no_anchor
                            ? unit_symbol(design_.anchors_[ua]) + ".p" + std::to_string(design_.sched_state_.proc_sched_ord[proc_index])
                            : std::string(kRootSymbol) + ".p" + std::to_string(proc_index);
    if (members.size() > 1) {
        name += ".f" + std::to_string(members.size());
    }
    SourceText trace_at;
    if (trace_on()) {
        trace_at = trace_process_text(proc);
        if (!resolve_) {
            trace_at.where = name;
        }
    }

    const auto build_member = [&](uint32_t m) {
        cur_proc_scope_ = all[m].scope;
        begin_member(all[m].ir);
        build_str_temps();
        build_dynarr_temps();
        build_agg_elem_temps();
    };
    const auto lower_member_body = [&](uint32_t m) {
        const Activation a = all[m].activation;
        runs_once_         = a == Activation::Initial || a == Activation::Reactive || a == Activation::Final;
        lower_region(ir_->root());
        runs_once_ = false;
    };
    const auto run_member = [&](uint32_t m, auto&& lower) {
        llvm::Value* const run = member_runs(m);
        if (run == nullptr) {
            lower();
            return;
        }
        auto* const body = llvm::BasicBlock::Create(ctx_, "member.run", fn_);
        auto* const next = llvm::BasicBlock::Create(ctx_, "member.next", fn_);
        b_.CreateCondBr(run, body, next);
        b_.SetInsertPoint(body);
        lower();
        branch_to(next);
        b_.SetInsertPoint(next);
    };

    if (design_.sched_state_.thunk_group[g_]) {
        const auto emit_member = [&](uint32_t m) {
            run_member(m, [&] {
                build_member(m);
                lower_member_body(m);
                deinit_body_strings();
            });
        };
        llvm::Function* const f = emit_thunk_group(members, g_, name, begin_activation, emit_member);
        annotate_signal_scope(*f, own_anchor_ != SignalSlot::no_anchor ? f->getArg(0) : nullptr);
        return f;
    }

    // A process lowers to a switched-resume LLVM coroutine. The ramp runs the body
    // until the first #delay (or to completion) and returns the handle.
    auto* ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto* fnty   = llvm::FunctionType::get(ptr_ty, { ptr_ty, ptr_ty }, false);
    fn_          = llvm::Function::Create(fnty, llvm::Function::ExternalLinkage, name, env_->llmod);
    fn_->setPresplitCoroutine();
    if (own_anchor_ != SignalSlot::no_anchor) {
        own_ctx_ = fn_->getArg(0);
        own_ctx_->setName("ctx");
        state_ = design_.sym(design_.state_global_);
    } else {
        state_ = fn_->getArg(0);
        state_->setName("state");
    }
    wheel_ = fn_->getArg(1);
    wheel_->setName("wheel");
    // Instance ramps cannot mark the record noalias because wakers write the wake word through other pointers.
    if (own_anchor_ == SignalSlot::no_anchor) {
        fn_->addParamAttr(0, llvm::Attribute::NoAlias);
    }
    coro_.emplace();
    // PreInit stores must not wake processes.
    silent_stores_ = proc.activation == Activation::PreInit ||
                     proc.activation == Activation::Preponed;
    // A program block's `initial` (LRM 24.3). Drives the region-restoring
    // resume in emit_suspend and the 24.3 implicit finish below.
    in_program_body_ = proc.activation == Activation::Reactive;
    // A continuous process declared inside a program (LRM 24.3.1): reactive-home
    // but NOT counted for the implicit-finish countdown.
    in_reactive_home_body_ = proc.reactive_home;
    // An `expect` (LRM 16.17) permanently moves the thread to Reactive, so home_ptr must be read at each park.
    body_home_is_runtime_ = design_.queries_->ir_has_expect_wait(proc.ir);

    auto* none     = llvm::ConstantTokenNone::get(ctx_);
    auto* null     = llvm::ConstantPointerNull::get(ptr_ty);
    auto* entry    = llvm::BasicBlock::Create(ctx_, "entry", fn_);
    auto* alloc_bb = llvm::BasicBlock::Create(ctx_, "coro.alloc", fn_);
    auto* begin_bb = llvm::BasicBlock::Create(ctx_, "coro.begin", fn_);

    b_.SetInsertPoint(entry);
    materialize_group_ctx();
    auto* id   = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_id), { b_.getInt32(0), null, null, null });
    auto* need = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_alloc), { id });
    // Over-allocate by coro.align because CoroSplit lays out fields past coro.size for over-aligned frames.
    llvm::Value* size  = nullptr;
    llvm::Value* align = nullptr;
    const auto   frame_bytes = [&] {
        size  = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_size, { b_.getInt64Ty() }), {});
        align = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_align, { b_.getInt64Ty() }), {});
    };
    const bool gc_frame =
      std::ranges::any_of(members, [&](uint32_t m) { return design_.queries_->frame_may_hold_gc_ref(all[m]); });
    if (gc_frame) {
        frame_bytes();
    }
    b_.CreateCondBr(need, alloc_bb, begin_bb);

    // Dynamic frame: rt_alloc(coro.size). The sim owns frame memory so a frame
    // outlives the ramp while the process is suspended on the wheel.
    b_.SetInsertPoint(alloc_bb);
    if (!gc_frame) {
        frame_bytes();
    }
    auto* mem = b_.CreateCall(RUNTIME_FN(rt_alloc), { b_.CreateAdd(size, align) });
    b_.CreateBr(begin_bb);

    b_.SetInsertPoint(begin_bb);
    auto* frame = b_.CreatePHI(ptr_ty, 2);
    frame->addIncoming(null, entry);
    frame->addIncoming(mem, alloc_bb);
    coro().handle = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_begin), { id, frame });
    if (gc_frame) {
        emit_gc_frame_link(size);
    }
    // String rvalue temporaries live in the coroutine frame, constructed once in
    // the ramp, one per member.
    std::vector<MemberState> built;
    built.reserve(members.size());
    for (const uint32_t m : members) {
        build_member(m);
        built.push_back(std::move(member_));
    }
    ir_       = &proc.ir;
    cur_inst_ = Index{ 0 };
    // Goes on with members[i], in order: the last one's temporaries are what the final suspend releases.
    const auto resume_member = [&](size_t i) {
        ir_             = &all[members[i]].ir;
        cur_inst_       = Index{ 0 };
        cur_proc_scope_ = all[members[i]].scope;
        member_         = std::move(built[i]);
    };

    // ends the coroutine and returns the handle to whoever resumed it.
    auto* trap_bb     = llvm::BasicBlock::Create(ctx_, "coro.trap", fn_);
    auto* free_bb     = llvm::BasicBlock::Create(ctx_, "coro.free", fn_);
    coro().cleanup_bb = llvm::BasicBlock::Create(ctx_, "coro.cleanup", fn_);
    coro().ret_bb     = llvm::BasicBlock::Create(ctx_, "coro.ret", fn_);
    // Branch to final suspend, not cleanup, so the drain loop does not use-after-free the frame.
    coro().final_bb = llvm::BasicBlock::Create(ctx_, "coro.final", fn_);
    // LRM 24.3. Program `initial` aborts count as reaching their end and branch here.
    // $finish branches straight to coro.final and is not counted.
    coro().program_end_bb = in_program_body_ ? llvm::BasicBlock::Create(ctx_, "program.end", fn_) : nullptr;
    cur_program_inst_ = in_program_body_ ? design_.program_inst_of(proc_index) : kNoProgramInst;

    b_.SetInsertPoint(coro().cleanup_bb);
    if (gc_frame) {
        emit_gc_frame_unlink();
    }
    auto* freed = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_free), { id, coro().handle });
    b_.CreateCondBr(b_.CreateICmpNE(freed, null), free_bb, coro().ret_bb);

    b_.SetInsertPoint(free_bb);
    b_.CreateCall(RUNTIME_FN(rt_free), { freed });
    b_.CreateBr(coro().ret_bb);

    b_.SetInsertPoint(coro().ret_bb);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_end), { coro().handle, b_.getFalse(), none });
    b_.CreateRet(coro().handle);

    // Initial suspend: the ramp suspends before running the body, returning the handle.
    // "Create a process" and "wake a process" are both a coro.resume.
    b_.SetInsertPoint(begin_bb);
    auto* start_bb = llvm::BasicBlock::Create(ctx_, "coro.start", fn_);
    auto* init     = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { none, b_.getFalse() });
    auto* sw_init  = b_.CreateSwitch(init, coro().ret_bb, 2);
    sw_init->addCase(b_.getInt8(0), start_bb);
    sw_init->addCase(b_.getInt8(1), coro().cleanup_bb);

    b_.SetInsertPoint(start_bb);
    // Per-process $urandom state (LRM 18.13): seeded in the ramp, framed by CoroSplit.
    if (design_.queries_->proc_draws_rng(proc_index)) {
        rng_slot_ = entry_alloca(llvm::ArrayType::get(b_.getInt64Ty(), 4), "urng");
        b_.CreateCall(RUNTIME_FN(rt_urandom_seed), { rng_slot_, b_.CreateZExt(proc_index_value(proc_index), b_.getInt64Ty()) });
    } else {
        rng_slot_ = design_.sym(design_.rng_global_);
    }
    // LRM 9.7.
    pcb_ = design_.design_uses_process_ ? proc_pcb_slot(proc_index) : nullptr;
    emit_proc_publish_rng();
    emit_pcb_acts_link();
    // LRM 24.7. pcb->acts is linked after the initial suspend, so a queued program initial has no activation.
    if (in_program_body_ && pcb_ != nullptr) {
        auto*        live = llvm::BasicBlock::Create(ctx_, "program.initial.live", fn_);
        llvm::Value* ctl  = b_.CreateLoad(b_.getInt32Ty(), pcb_field(pcb_, kPcbCtl));
        b_.CreateCondBr(
          b_.CreateICmpNE(b_.CreateAnd(ctl, b_.getInt32(kProcAbort)), b_.getInt32(0)), coro().program_end_bb, live);
        b_.SetInsertPoint(live);
    }
    if (design_.subscribed_statically(proc_index)) {
        assert(std::ranges::all_of(members, [&](uint32_t m) { return design_.subscribed_statically(m); }) &&
               "the members of a fused group are all simple_always, so none arms its wake word");
        // An always block with a sensitivity list runs body-first: resumes on a
        // trigger, runs all members, re-arms the flag, then parks again.
        auto* loop_bb = llvm::BasicBlock::Create(ctx_, "always.loop", fn_);
        b_.CreateBr(loop_bb);
        b_.SetInsertPoint(loop_bb);
        begin_activation(); // activation start = flush point
        static_sub_body_ = true; // until it parks, below
        open_group_triggers(members);
        for (size_t i = 0; i < members.size(); ++i) {
            run_member(members[i], [&] {
                resume_member(i);
                lower_region(ir_->root()); // member body (per trigger)
            });
        }
        design_.close_group_triggers();
        static_sub_body_ = false;
        b_.CreateStore(b_.getInt64(0), sched_ptr_); // re-arm: ready to be woken
        emit_wait_suspend({ .kind = RT_TRACE_CTL_STATIC, .where = &trace_at }); // park until next trigger
        // LRM 9.7. Poll kill and suspend here so a killed process exits instead of running its body once more.
        emit_resume_polls();
        b_.CreateBr(loop_bb);
        // The forever back-edge means the shared final-suspend tail below is
        // unreachable; build it in a dead block so the IR stays well-formed.
        b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "always.exit", fn_));
    } else if (design_.waits_at_head(proc_index)) {
        // LRM 9.2.2, 9.4.2. Never fused, continuously active, or reactive-home.
        if (members.size() != 1 || proc.self_start || proc.starts_after_procedures || proc.reactive_home) {
            throw BackendError{ ErrorReason::Internal,
                                "internal: a fused, continuously active or reactive-home process parks at an "
                                "intra-body control" };
        }
        std::vector<WaitEdge> head;
        head.reserve(proc.wait_events.size());
        for (const WaitEvent& w : proc.wait_events) {
            head.push_back(WaitEdge{ .signal = w.signal, .edge = static_cast<uint32_t>(w.edge) });
        }
        resume_member(0);
        auto* loop_bb = llvm::BasicBlock::Create(ctx_, "always.head", fn_);
        b_.CreateBr(loop_bb);
        b_.SetInsertPoint(loop_bb);
        lower_wait_edges(head, &trace_at);
        emit_resume_polls();
        emit_defer_gen_bump(); // activation start = deferred-assertion flush point
        lower_region(ir_->root());
        b_.CreateBr(loop_bb);
        b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "always.exit", fn_));
    } else {
        // Never fused: a non-always (or sensitivity-less) group is a singleton.
        begin_activation(); // single-shot body: one activation, one flush point
        resume_member(0);
        lower_member_body(proc_index);
    }

    // Final suspend: the default edge returns the done handle to the resumer.
    if (in_program_body_) {
        b_.CreateBr(coro().program_end_bb);
        b_.SetInsertPoint(coro().program_end_bb);
        emit_program_end(proc_index);
    }

    b_.CreateBr(coro().final_bb);
    b_.SetInsertPoint(coro().final_bb);
    deinit_body_strings();
    emit_fork_record_abandon();
    // LRM 9.7.
    emit_proc_complete();
    emit_trace_end(coro().handle);
    auto* res = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { none, b_.getTrue() });
    auto* sw  = b_.CreateSwitch(res, coro().ret_bb, 2);
    sw->addCase(b_.getInt8(0), trap_bb);
    sw->addCase(b_.getInt8(1), coro().cleanup_bb);

    b_.SetInsertPoint(trap_bb);
    b_.CreateUnreachable();
    return fn_;
}

bool Emitter::is_void(Ref type) const {
    return type == mod_.pool.void_type;
}

bool Emitter::abi_four_state(Ref type) const {
    return mod_.pool.layout(type).domain == Domain::Four;
}

bool Emitter::has_z_word(Ref type) const {
    return mod_.pool.layout(type).may_z;
}

void BodyEmitter::push_scalar_arg(std::vector<llvm::Value*>& argv, Plane pl, Ref formal) {
    if (pl.fp != nullptr) {
        pl = real_to_planes(fp_of(pl));
    }
    emit_encoding_check(pl, abi_four_state(formal), cur_inst_);
    argv.push_back(pl.mm);
    if (has_z_word(formal)) {
        argv.push_back(pl.z);
    }
}

void BodyEmitter::push_scalar_out_arg(std::vector<llvm::Value*>& argv, const LValue& lv, Ref formal) {
    assert(lv.four_state == abi_four_state(formal) && "an out / inout temp is the native slot of its domain");
    assert(lv.has_z == has_z_word(formal) && "an actual passed by address has the formal's layout (mark_never_z)");
    argv.push_back(lv_mm_ptr(lv));
    if (has_z_word(formal)) {
        argv.push_back(lv_z_ptr(lv));
    }
}

llvm::Type* Emitter::fn_return_ty(Ref return_type) {
    if (is_void(return_type)) {
        return b_.getVoidTy();
    }
    const uint32_t w = width_of(return_type);
    llvm::Type* const mm = int_ty(abi_four_state(return_type) ? 2 * w : w);
    return has_z_word(return_type) ? llvm::StructType::get(ctx_, { mm, int_ty(w) }) : mm;
}

// The native LLVM type of a DPI-C scalar (LRM 35.5.6): the by-value C type
// each SV scalar maps to. Wider SV types never reach here (frontend-guarded).
llvm::Type* Emitter::dpi_c_llvm_ty(DpiCType t) {
    switch (t) {
        case DpiCType::Void:
            return b_.getVoidTy();
        case DpiCType::Byte:
        case DpiCType::BitScalar:   // svBit
        case DpiCType::LogicScalar: // svLogic
            return b_.getInt8Ty();
        case DpiCType::Shortint:
            return b_.getInt16Ty();
        case DpiCType::Int:
            return b_.getInt32Ty();
        case DpiCType::Longint:
            return b_.getInt64Ty();
        case DpiCType::Real:
            return b_.getDoubleTy();
        case DpiCType::Shortreal:
            return b_.getFloatTy();
        case DpiCType::Chandle:
            return raw_ptr_ty(); // void*
        case DpiCType::String:
            return raw_ptr_ty(); // char* (input const char* by value; return char*)
        case DpiCType::BitVec:
        case DpiCType::LogicVec:
        case DpiCType::OpenArray:
            throw BackendError{ ErrorReason::Internal, "internal: DPI vec / open array has no by-value C type" };
    }
    throw BackendError{ ErrorReason::Internal, "internal: unknown DPI C type" };
}

bool Emitter::is_dpi_vec(DpiCType ct) {
    return ct == DpiCType::BitVec || ct == DpiCType::LogicVec;
}

// Declare a DPI-C import (LRM 35) as an external C function. A `pure` import
// is marked readnone + willreturn + nounwind.
llvm::Function* Emitter::declare_dpi_import(FunctionId id) {
    const Function&          f   = mod_.function(id);
    auto*                    ptr = llvm::PointerType::getUnqual(ctx_);
    std::vector<llvm::Type*> params;
    params.reserve(f.dpi_arg_ctypes.size());
    for (size_t k = 0; k < f.dpi_arg_ctypes.size(); ++k) {
        const ArgDir   dir = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[k];
        const DpiCType ct  = f.dpi_arg_ctypes[k];
        const bool by_ptr = is_dpi_vec(ct) || ct == DpiCType::OpenArray || dir != ArgDir::In;
        params.push_back(by_ptr ? ptr : dpi_c_llvm_ty(ct));
    }
    // An import task returns `int` even though the SV task has no return value
    // (LRM 35.8). The SV side ignores it; reading it is the disable protocol (LRM 35.9).
    llvm::Type* rty  = f.is_dpi_task ? b_.getInt32Ty() : dpi_c_llvm_ty(f.dpi_ret_ctype);
    auto* fnty   = llvm::FunctionType::get(rty, params, false);
    auto  callee = env_->llmod.getOrInsertFunction(f.extern_name, fnty);
    auto* fn     = llvm::dyn_cast<llvm::Function>(callee.getCallee());
    if (fn == nullptr) {
        throw BackendError{ ErrorReason::Unsupported,
                            "DPI import '" + f.extern_name +
                              "' conflicts with an existing symbol of a different type" };
    }
    if (f.is_pure) {
        fn->setDoesNotAccessMemory();
        fn->setWillReturn();
        fn->setDoesNotThrow();
    }
    return fn;
}

llvm::Function* DesignEmitter::declare_function(FunctionId id) {
    const Function& f = mod_.function(id);
    if (f.is_dpi) {
        return declare_dpi_import(id);
    }
    if (f.is_task) {
        return declare_task(id);
    }
    auto*                    ptr = llvm::PointerType::getUnqual(ctx_);
    std::vector<llvm::Type*> params;
    params.push_back(ptr); // state
    // The caller's RNG state (LRM 18.13). Unconditional so every vtable entry
    // and $monitor body shares one FunctionType.
    params.push_back(ptr); // rng
    // The calling thread's process control block (LRM 9.7): `process::self()` inside
    // a subroutine names the caller. Always present so the signature does not vary.
    params.push_back(ptr); // proc
    // The calling thread's scheduling home region (LRM 24.3.1). A function cannot
    // suspend, so this only matters for a fork child it spawns (LRM 13.4.4).
    params.push_back(llvm::Type::getInt8Ty(ctx_)); // home
    for (size_t k = 0; k < f.param_types.size(); ++k) {
        const Ref     pt  = f.param_types[k];
        const ArgDir dir = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[k];
        if (dir == ArgDir::Ref) {
            params.push_back(ptr); // &actual storage
            params.push_back(ptr); // witness chain, or null
            if (is_queue_type(pt)) {
                params.push_back(b_.getInt64Ty()); // the actual's bound
            }
            if (design_ref_wake_) {
                params.push_back(ptr); // wake thunk, or null
                params.push_back(ptr); // its context
            }
            continue;
        }
        if (is_handle_type(pt)) {
            params.push_back(ptr); // &actual (rt_dynarr* / rt_queue*)
            continue;
        }
        if ((dir == ArgDir::Out || dir == ArgDir::Inout) && !is_agg_abi(pt) && !is_string_type(pt)) {
            params.push_back(ptr); // &caller_temp's value word
            if (has_z_word(pt)) {
                params.push_back(ptr); // &caller_temp.z (copy-out at each return)
            }
            continue;
        }
        if (is_string_type(pt) || is_agg_abi(pt)) {
            // A string or aggregate passes by one pointer in every direction.
            params.push_back(ptr);
            continue;
        }
        const uint32_t w    = width_of(pt);
        const bool     four = abi_four_state(pt);
        params.push_back(int_ty(four ? 2 * w : w)); // the value, or must|may
        if (has_z_word(pt)) {
            params.push_back(int_ty(w)); // z
        }
    }
    // A string, aggregate, or handle result returns through a trailing out-param.
    llvm::Type* rty = fn_return_ty(f.return_type);
    if (is_string_type(f.return_type) || is_agg_abi(f.return_type) ||
        is_handle_type(f.return_type)) {
        rty = b_.getVoidTy();
        params.push_back(ptr);
    }
    auto* fnty = llvm::FunctionType::get(rty, params, false);
    auto* fn   = llvm::Function::Create(fnty, llvm::Function::InternalLinkage,
                                        subroutine_symbol(f, ".fn."), env_->llmod);
    fn->addParamAttr(0, llvm::Attribute::NoAlias);
    return fn;
}

llvm::Function* DesignEmitter::declare_task(FunctionId id) {
    const Function&          f   = mod_.function(id);
    auto*                    ptr = llvm::PointerType::getUnqual(ctx_);
    std::vector<llvm::Type*> params;
    params.push_back(ptr); // state
    params.push_back(ptr); // rng
    params.push_back(ptr); // wheel
    params.push_back(ptr); // proc — the calling thread's control block
    // The calling thread's home region (LRM 24.3.1). A task shared between reactive
    // and ordinary callers cannot fold a lexical home, so park sites read it at runtime.
    params.push_back(llvm::Type::getInt8Ty(ctx_)); // home
    for (size_t k = 0; k < f.param_types.size(); ++k) {
        if (f.arg_dirs[k] == ArgDir::Ref) {
            params.push_back(ptr); // &actual storage
            params.push_back(ptr); // witness chain, or null
            if (is_queue_type(f.param_types[k])) {
                params.push_back(b_.getInt64Ty()); // the actual's bound
            }
            if (design_ref_wake_) {
                params.push_back(ptr); // wake thunk, or null
                params.push_back(ptr); // its context
            }
        } else if (is_handle_type(f.param_types[k])) {
            params.push_back(ptr); // &actual (rt_dynarr* / rt_queue*), any direction
        } else if (is_agg_abi(f.param_types[k])) {
            // An unpacked struct: one storage pointer in every direction.
            params.push_back(ptr);
        } else if (is_string_type(f.param_types[k])) {
            // One rt_string handle pointer in every direction.
            params.push_back(ptr);
        } else if (f.arg_dirs[k] == ArgDir::In) {
            const uint32_t w    = width_of(f.param_types[k]);
            const bool     four = abi_four_state(f.param_types[k]);
            params.push_back(int_ty(four ? 2 * w : w)); // the value, or must|may
            if (has_z_word(f.param_types[k])) {
                params.push_back(int_ty(w)); // z
            }
        } else {
            params.push_back(ptr); // &caller_temp's value word
            if (has_z_word(f.param_types[k])) {
                params.push_back(ptr); // &caller_temp.z
            }
        }
    }
    params.push_back(ptr); // record { ptr parent }
    auto* fnty = llvm::FunctionType::get(ptr, params, false);
    auto* fn   = llvm::Function::Create(fnty, llvm::Function::ExternalLinkage,
                                        subroutine_symbol(f, ".task."), env_->llmod);
    fn->setPresplitCoroutine();
    fn->addParamAttr(0, llvm::Attribute::NoAlias);
    return fn;
}

uint32_t DesignEmitter::subroutine_anchor(const Function& f) const {
    return tree_.of_scope(f.scope);
}

llvm::Value* BodyEmitter::callee_record(FunctionId fid) {
    const uint32_t callee = design_.subroutine_anchor(mod_.function(fid));
    if (callee == SignalSlot::no_anchor) {
        return design_.sym(design_.state_global_);
    }
    if (callee == own_anchor_ && own_ctx_ != nullptr) {
        return own_ctx_;
    }
    if (own_anchor_ != SignalSlot::no_anchor && own_ctx_ != nullptr) {
        Anchor&    a  = design_.anchors_[own_anchor_];
        const auto it = a.inst.fn_extern_at.find(static_cast<uint32_t>(fid));
        if (it != a.inst.fn_extern_at.end()) {
            LoweredBody& body = design_.recording();
            assert(body.anchor == own_anchor_ && "the imports are the instance's of the body");
            body.fbinds.resize(a.inst.decl.fn_externs.size(), 0);
            body.fbinds[it->second] = 1;
            return own_field(a.ctx_fbind_base + it->second, llvm::PointerType::getUnqual(ctx_));
        }
    }
    return design_.ensure_ctx(design_.anchors_[callee]);
}

llvm::Value* DesignEmitter::dispatch_record() {
    return sym(state_global_);
}

llvm::Function* DesignEmitter::vtable_entry(FunctionId fid) {
    if (subroutine_anchor(mod_.function(fid)) == SignalSlot::no_anchor) {
        return sym(fn_decls_[static_cast<uint32_t>(fid)]);
    }
    return sym(vtable_thunks_.at(static_cast<uint32_t>(fid)));
}

// A virtual call cannot name the record of the instance its callee belongs to, so
// a method of an instance is entered through a thunk that supplies the record.
void BodyEmitter::make_vtable_entries() {
    ModuleEnv* const real_env = env_;
    env_                      = &root_env_;
    const auto make           = [&](FunctionId fid) {
        const Function& f      = mod_.function(fid);
        const uint32_t  anchor = design_.subroutine_anchor(f);
        if (anchor == SignalSlot::no_anchor || f.is_dpi || design_.vtable_thunks_.contains(static_cast<uint32_t>(fid))) {
            return;
        }
        llvm::Function* callee = design_.fn_decls_[static_cast<uint32_t>(fid)];
        auto*           thunk  = llvm::Function::Create(callee->getFunctionType(), llvm::Function::InternalLinkage,
                                                        callee->getName() + ".vt", env_->llmod);
        LlvmBuilder     tb(llvm::BasicBlock::Create(ctx_, "entry", thunk));
        std::vector<llvm::Value*> args;
        for (llvm::Argument& arg : thunk->args()) {
            args.push_back(&arg);
        }
        args[0]    = design_.ensure_ctx(design_.anchors_[anchor]);
        auto* call = tb.CreateCall(callee->getFunctionType(), design_.sym(callee), args);
        if (callee->getReturnType()->isVoidTy()) {
            tb.CreateRetVoid();
        } else {
            tb.CreateRet(call);
        }
        design_.vtable_thunks_.emplace(static_cast<uint32_t>(fid), thunk);
    };
    for (const ClassDesc& cd : mod_.class_descs()) {
        for (const FunctionId fid : cd.slots) {
            make(fid);
        }
        for (const FunctionId fid : cd.iface_slots) {
            make(fid);
        }
    }
    env_ = real_env;
}

void DesignEmitter::reserve_export_records() {
    for (const DpiExport& e : mod_.dpi_exports) {
        if (const uint32_t anchor = subroutine_anchor(mod_.function(e.func)); anchor != SignalSlot::no_anchor) {
            ensure_ctx(anchors_[anchor]);
        }
    }
}

uint32_t DesignEmitter::formal_param_count(const Function& f, size_t k) const {
    if (!f.arg_dirs.empty() && f.arg_dirs[k] == ArgDir::Ref) {
        return 2 + (is_queue_type(f.param_types[k]) ? 1 : 0) + (design_ref_wake_ ? 2 : 0);
    }
    if (is_agg_abi(f.param_types[k])) {
        return 1;
    }
    if (is_handle_type(f.param_types[k])) {
        return 1;
    }
    if (is_string_type(f.param_types[k])) {
        return 1;
    }
    return has_z_word(f.param_types[k]) ? 2 : 1;
}

// LLVM arg index of the `home` parameter. Both `proc` and `home` are always present
// so no body's formal position depends on what the rest of the design does.
uint32_t Emitter::home_param_index(bool is_task) const {
    return is_task ? 4u : 3u;
}

std::vector<uint32_t> DesignEmitter::param_indices(const Function& f) const {
    std::vector<uint32_t> idx(f.param_types.size());
    uint32_t              cur = home_param_index(f.is_task) + 1;
    for (size_t k = 0; k < f.param_types.size(); ++k) {
        idx[k] = cur;
        cur += formal_param_count(f, k);
    }
    return idx;
}

uint32_t DesignEmitter::task_record_param(const Function& f) const {
    const auto idx = param_indices(f);
    if (idx.empty()) {
        return home_param_index(/*is_task=*/true) + 1;
    }
    return idx.back() + formal_param_count(f, f.param_types.size() - 1);
}

void BodyEmitter::build_frame_layout(const Function& f) {
    const size_t n = f.local_types.size();
    frame_slots_.assign(n, FrameSlot{});
    ref_ptr_.assign(n, RefBinding{});
    std::vector<llvm::Type*> fields(n);
    for (uint32_t i = 0; i < n; ++i) {
        const Layout lay           = mod_.pool.layout(f.local_types[i]);
        frame_slots_[i].ir_type    = f.local_types[i];
        frame_slots_[i].width      = lay.width == 0 ? 1 : lay.width;
        frame_slots_[i].four_state = lay.domain == Domain::Four;
        // Dead frame field kept for index alignment. Ref redirects GEP a packed slot.
        const bool is_ref_formal = i < f.arg_dirs.size() && f.arg_dirs[i] == ArgDir::Ref;
        frame_slots_[i].is_ref   = is_ref_formal;
        // For a ref formal the frame field is unused and local_lvalue rebases onto the passed pointer.
        if (needs_agg_storage(f.local_types[i]) || is_agg_abi(f.local_types[i])) {
            frame_slots_[i].is_agg     = true;
            frame_slots_[i].storage_ty = design_.agg_storage_ty(f.local_types[i]);
            fields[i]                  = frame_slots_[i].storage_ty;
            continue;
        }
        // init_frame and deinit_body_strings skip is_ref locals.
        if (is_string_type(f.local_types[i])) {
            frame_slots_[i].is_string = true;
            frame_slots_[i].slot_ty   = str_slot_ty();
            fields[i]                 = frame_slots_[i].slot_ty;
            continue;
        }
        // init_frame and deinit_body_strings skip is_ref locals.
        if (is_handle_type(f.local_types[i])) {
            frame_slots_[i].is_dynarr   = is_dynarr_type(f.local_types[i]);
            frame_slots_[i].is_queue    = is_queue_type(f.local_types[i]);
            frame_slots_[i].is_assoc    = is_assoc_type(f.local_types[i]);
            frame_slots_[i].handle_type = f.local_types[i];
            frame_slots_[i].slot_ty     = handle_slot_ty(f.local_types[i]);
            fields[i]                   = frame_slots_[i].slot_ty;
            continue;
        }
        frame_slots_[i].slot_ty = design_.agg_leaf_slot_ty(f.local_types[i]);
        frame_slots_[i].has_z   = lay.may_z;
        fields[i]               = frame_slots_[i].slot_ty;
    }
    frame_ty_ = llvm::StructType::create(ctx_, fields, design_.subroutine_base(f) + ".fn." + f.name + ".frame");
}

// 4-state locals power up X, 2-state 0.
void BodyEmitter::init_frame() {
    for (uint32_t i = 0; i < frame_slots_.size(); ++i) {
        const FrameSlot& s    = frame_slots_[i];
        // A ref formal's field is dead (accesses redirect to the actual); no init.
        if (s.is_ref) {
            continue;
        }
        llvm::Value*     slot = b_.CreateStructGEP(frame_ty_, frame_, i);
        if (s.is_agg) {
            // Zero the slot first because frames are allocas, not zeroinitialized globals (LRM 6.21, Table 6-7).
            const llvm::DataLayout& dl = env_->llmod.getDataLayout();
            b_.CreateMemSet(slot, b_.getInt8(0), dl.getTypeAllocSize(s.storage_ty), dl.getABITypeAlign(s.storage_ty));
            std::vector<llvm::Value*> path;
            emit_agg_init(s.ir_type, slot, path, s.storage_ty);
            // Paired with Remove in deinit_body_strings.
            emit_gc_container_roots(GcRootOp::Add, s.ir_type, slot, s.storage_ty);
            continue;
        }
        if (s.is_string) {
            emit_str_init(slot);
            continue;
        }
        if (s.is_dynarr || s.is_queue || s.is_assoc) {
            // Empty handle ({0}): the frame alloca is not zeroed, so store the
            // empty handle (null buffer pointer, zero length).
            b_.CreateStore(llvm::Constant::getNullValue(s.slot_ty), slot);
            // Paired with Remove in deinit_body_strings.
            emit_gc_container_roots(GcRootOp::Add, s.ir_type, slot, s.slot_ty);
            continue;
        }
        if (!s.four_state) {
            b_.CreateStore(zero(s.width), b_.CreateStructGEP(s.slot_ty, slot, 0));
            continue;
        }
        llvm::Value*     mm   = x_mm(s.width);
        b_.CreateStore(mm, b_.CreateStructGEP(s.slot_ty, slot, 0));
        if (s.has_z) {
            b_.CreateStore(zero(s.width), b_.CreateStructGEP(s.slot_ty, slot, 1));
        }
    }
}

// Release every string and container local owned by the current body. Strings are
// tested together: their flag bytes are OR-ed to skip releases when none owns a buffer.
void BodyEmitter::deinit_body_strings() {
    const auto each_string = [&](const auto& visit) {
        for (uint32_t i = 0; i < frame_slots_.size(); ++i) {
            // Ref formals borrow the caller's storage and must not be freed here.
            if (frame_slots_[i].is_string && !frame_slots_[i].is_ref) {
                visit(b_.CreateStructGEP(frame_ty_, frame_, i));
            }
        }
        for (llvm::Value* temp : member_.str_temps) {
            visit(temp);
        }
    };
    auto* const  i8  = b_.getInt8Ty();
    llvm::Value* any = nullptr;
    each_string([&](llvm::Value* slot) {
        llvm::Value* flag = b_.CreateLoad(i8, b_.CreateConstInBoundsGEP1_64(i8, slot, sizeof(rt_string) - 1));
        any               = any == nullptr ? flag : b_.CreateOr(any, flag);
    });
    if (any != nullptr) {
        auto* fn      = b_.GetInsertBlock()->getParent();
        auto* release = llvm::BasicBlock::Create(ctx_, "str.release", fn);
        auto* done    = llvm::BasicBlock::Create(ctx_, "str.done", fn);
        auto* owns    = b_.CreateICmpNE(b_.CreateAnd(any, b_.getInt8(rt_string_heap_flag)), b_.getInt8(0));
        auto* br      = b_.CreateCondBr(owns, release, done);
        br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));
        b_.SetInsertPoint(release);
        each_string([&](llvm::Value* slot) { b_.CreateCall(RUNTIME_FN(rt_string_deinit), { slot }); });
        b_.CreateBr(done);
        b_.SetInsertPoint(done);
    }
    for (uint32_t i = 0; i < frame_slots_.size(); ++i) {
        if (frame_slots_[i].is_ref) {
            continue;
        }
        if (frame_slots_[i].is_dynarr || frame_slots_[i].is_queue || frame_slots_[i].is_assoc) {
            // Unregister from the collector before freeing.
            llvm::Value* slot = b_.CreateStructGEP(frame_ty_, frame_, i);
            emit_gc_container_roots(GcRootOp::Remove, frame_slots_[i].ir_type, slot,
                                    frame_slots_[i].slot_ty);
            emit_handle_delete(slot, frame_slots_[i].handle_type);
        } else if (frame_slots_[i].is_agg && has_heap_leaf(frame_slots_[i].ir_type)) {
            // Unregister every container leaf before emit_agg_deinit frees it.
            llvm::Value* slot = b_.CreateStructGEP(frame_ty_, frame_, i);
            emit_gc_container_roots(GcRootOp::Remove, frame_slots_[i].ir_type, slot,
                                    frame_slots_[i].storage_ty);
            std::vector<llvm::Value*> path;
            emit_agg_deinit(frame_slots_[i].ir_type, slot, path, frame_slots_[i].storage_ty);
        }
    }
    for (const auto& [temp, type] : member_.dynarr_temps) {
        emit_gc_container_roots(GcRootOp::Remove, type, temp, handle_slot_ty(type));
        emit_handle_delete(temp, type);
    }
    for (const auto& [temp, type] : member_.agg_elem_temps) {
        if (is_handle_type(type)) {
            emit_gc_container_roots(GcRootOp::Remove, type, temp, handle_slot_ty(type));
            emit_handle_delete(temp, type);
            continue;
        }
        if (!has_heap_leaf(type)) {
            continue;
        }
        // The aggregate case: agg_storage_ty is the same mirror build_agg_elem_temps
        // allocated the buffer as, so the container-leaf offsets match the Add's.
        emit_gc_container_roots(GcRootOp::Remove, type, temp, design_.agg_storage_ty(type));
        std::vector<llvm::Value*> path;
        emit_agg_deinit(type, temp, path, design_.agg_storage_ty(type));
    }
}

// Lower a function body. Every exit goes through one epilogue: `fn.copyout` copies
// output / inout formals back (LRM 13.5) and falls into `fn.teardown`.
void BodyEmitter::lower_function(FunctionId id) {
    const Function& f = mod_.function(id);
    if (f.is_dpi) {
        return;
    }
    fn_exit_.emplace();
    own_anchor_      = design_.subroutine_anchor(f);
    cur_fn_          = &f;
    cur_sub_ordinal_ = design_.tree_.function_home(id).ordinal;
    // LRM 24.3.1.
    in_reactive_home_fn_ = design_.queries_->is_reactive_home_fn(id);
    cur_program_inst_    = design_.program_exit_owner_of(id);
    // Take the home from the calling thread when reached from both reactive and ordinary
    // code (LRM 24.3.1), or when an `expect` can move it mid-body (LRM 16.17).
    body_home_is_runtime_ = design_.queries_->is_shared_home_fn(id) || design_.queries_->ir_has_expect_wait(f.ir);
    param_llvm_index_     = design_.param_indices(f);
    build_frame_layout(f);

    fn_ = design_.fn_decls_[static_cast<uint32_t>(id)];
    begin_member(f.ir);

    auto* entry = llvm::BasicBlock::Create(ctx_, "entry", fn_);
    b_.SetInsertPoint(entry);
    if (own_anchor_ != SignalSlot::no_anchor) {
        own_ctx_ = fn_->getArg(0);
        own_ctx_->setName("ctx");
        state_ = design_.sym(design_.state_global_);
    } else {
        state_ = fn_->getArg(0);
        state_->setName("state");
    }
    rng_slot_ = fn_->getArg(1);
    rng_slot_->setName("rng");
    fn_->getArg(2)->setName("proc");
    if (design_.design_uses_process_) {
        pcb_ = fn_->getArg(2);
    }
    fn_->getArg(home_param_index(/*is_task=*/false))->setName("home");
    if (design_.queries_->design_uses_home_arg()) {
        home_arg_ = fn_->getArg(home_param_index(/*is_task=*/false));
    }
    wheel_ = design_.sched_state_.wheel_gv != nullptr ? design_.sym(design_.sched_state_.wheel_gv) : nullptr;

    frame_                = entry_alloca(frame_ty_, "frame");
    fn_exit_->result      = fn_->getReturnType()->isVoidTy() ? nullptr : entry_alloca(fn_->getReturnType(), "result");
    fn_exit_->copyout_bb  = llvm::BasicBlock::Create(ctx_, "fn.copyout");
    fn_exit_->teardown_bb = llvm::BasicBlock::Create(ctx_, "fn.teardown");
    // Bind ref formals before build_str_temps so concat forwarding uses the passed pointer.
    bind_ref_formals(f);
    init_frame();
    emit_agg_copyin(f);
    build_str_temps();
    build_dynarr_temps();
    build_agg_elem_temps();
    emit_copyin(f);
    arm_body_ctx();

    lower_region(ir_->root());
    if (!b_.GetInsertBlock()->hasTerminator()) {
        if (fn_exit_->result != nullptr) {
            b_.CreateStore(llvm::Constant::getNullValue(fn_->getReturnType()), fn_exit_->result);
        }
        b_.CreateBr(fn_exit_->copyout_bb);
    }

    fn_exit_->copyout_bb->insertInto(fn_);
    b_.SetInsertPoint(fn_exit_->copyout_bb);
    emit_copyout(f);
    b_.CreateBr(fn_exit_->teardown_bb);
    fn_exit_->teardown_bb->insertInto(fn_);
    b_.SetInsertPoint(fn_exit_->teardown_bb);
    deinit_body_strings();
    if (fn_exit_->result == nullptr) {
        b_.CreateRetVoid();
    } else if (auto* rty = llvm::dyn_cast<llvm::StructType>(fn_->getReturnType())) {
        llvm::Value* agg = llvm::UndefValue::get(rty);
        for (unsigned plane = 0; plane < 2; ++plane) {
            llvm::Value* v =
              b_.CreateLoad(rty->getElementType(plane), b_.CreateStructGEP(rty, fn_exit_->result, plane));
            agg            = b_.CreateInsertValue(agg, v, { plane });
        }
        b_.CreateRet(agg);
    } else {
        b_.CreateRet(b_.CreateLoad(fn_->getReturnType(), fn_exit_->result));
    }
}

// LRM 13.5.
void BodyEmitter::emit_agg_copyin(const Function& f) {
    for (uint32_t k = 0; k < f.param_types.size(); ++k) {
        if (!is_agg_abi(f.param_types[k])) {
            continue;
        }
        // A ref formal has no frame storage to seed: it aliases the actual, so
        // there is nothing to copy either way.
        if (f.arg_dirs[k] == ArgDir::Ref) {
            continue;
        }
        // LRM 13.5.
        if (f.arg_dirs[k] == ArgDir::Out) {
            continue;
        }
        emit_agg_storage_copy(b_.CreateStructGEP(frame_ty_, frame_, k),
                              fn_->getArg(param_llvm_index_[k]), f.param_types[k]);
    }
}

// LRM 25.9. A subroutine called through a virtual interface runs against the record it is passed.
void BodyEmitter::arm_body_ctx() {
    if (!cur_fn_->takes_iface_ctx) {
        return;
    }
    const SignalSlot& s = design_.slot_of(cur_fn_->ctx_member);
    // Read the handle from its frame Local, not the raw packed ABI parameter.
    llvm::Value* handle =
      b_.CreateLoad(int_ty(64), b_.CreateStructGEP(frame_ty_, frame_, 0), "vif.ctx");
    emit_null_handle_check(handle, Index{ 0 }, NullKind::Iface);
    ctx_override_        = b_.CreateIntToPtr(handle, raw_ptr_ty());
    ctx_override_anchor_ = s.anchor;
}

void BodyEmitter::lower_task(FunctionId id) {
    const Function& f = mod_.function(id);
    coro_.emplace();
    cur_fn_           = &f;
    cur_sub_ordinal_  = design_.tree_.function_home(id).ordinal;
    in_reactive_home_fn_  = design_.queries_->is_reactive_home_fn(id);
    cur_program_inst_     = design_.program_exit_owner_of(id);
    body_home_is_runtime_ = design_.queries_->is_shared_home_fn(id) || design_.queries_->ir_has_expect_wait(f.ir);
    param_llvm_index_     = design_.param_indices(f);
    build_frame_layout(f);

    fn_ = design_.fn_decls_[static_cast<uint32_t>(id)];
    begin_member(f.ir);

    auto* ptr_ty = llvm::PointerType::getUnqual(ctx_);
    own_anchor_  = design_.subroutine_anchor(f);
    if (own_anchor_ != SignalSlot::no_anchor) {
        own_ctx_ = fn_->getArg(0);
        own_ctx_->setName("ctx");
        state_ = design_.sym(design_.state_global_);
    } else {
        state_ = fn_->getArg(0);
        state_->setName("state");
    }
    wheel_ = fn_->getArg(2);
    wheel_->setName("wheel");

    auto* none     = llvm::ConstantTokenNone::get(ctx_);
    auto* null     = llvm::ConstantPointerNull::get(ptr_ty);
    auto* entry    = llvm::BasicBlock::Create(ctx_, "entry", fn_);
    auto* alloc_bb = llvm::BasicBlock::Create(ctx_, "coro.alloc", fn_);
    auto* begin_bb = llvm::BasicBlock::Create(ctx_, "coro.begin", fn_);

    b_.SetInsertPoint(entry);
    auto* cid  = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_id), { b_.getInt32(0), null, null, null });
    auto* need = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_alloc), { cid });
    // Over-allocate by coro.align (LLVM coroutine contract). Hoisted to entry
    // when registered, so the frame registry reads the byte count on the elided path.
    llvm::Value* size        = nullptr;
    llvm::Value* align       = nullptr;
    const auto   frame_bytes = [&] {
        size  = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_size, { b_.getInt64Ty() }), {});
        align = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_align, { b_.getInt64Ty() }), {});
    };
    const bool gc_frame = design_.queries_->frame_may_hold_gc_ref(f);
    if (gc_frame) {
        frame_bytes();
    }
    b_.CreateCondBr(need, alloc_bb, begin_bb);

    b_.SetInsertPoint(alloc_bb);
    if (!gc_frame) {
        frame_bytes();
    }
    auto* mem = b_.CreateCall(RUNTIME_FN(rt_alloc), { b_.CreateAdd(size, align) });
    b_.CreateBr(begin_bb);

    b_.SetInsertPoint(begin_bb);
    auto* frame_phi = b_.CreatePHI(ptr_ty, 2);
    frame_phi->addIncoming(null, entry);
    frame_phi->addIncoming(mem, alloc_bb);
    coro().handle = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_begin), { cid, frame_phi });
    if (gc_frame) {
        emit_gc_frame_link(size);
    }

    frame_     = entry_alloca(frame_ty_, "frame");
    sched_ptr_ = entry_alloca(sched_word_ty(), "task_sched");
    // LRM 16.4.2. Read in the ramp while the caller is running; republish after each park.
    if (decls_.gen_gv != nullptr && design_.fn_needs_gen(id)) {
        gen_slot_ = entry_alloca(raw_ptr_ty(), "gen");
        llvm::Value* init;
        if (f.is_fork_child && design_.facts_.fn_report[static_cast<uint32_t>(id)] != 0) {
            init           = b_.CreateCall(RUNTIME_FN(rt_gen_cell_alloc), {});
            owns_gen_cell_ = true;
        } else if (f.is_fork_child || design_.gen_root_[static_cast<uint32_t>(id)] != 0) {
            init = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
        } else {
            init = load_gen();
        }
        b_.CreateStore(init, gen_slot_);
    }
    // And, for a task some `disable` names, this activation's list node.
    coro().disable_node =
      f.disable_target != kNoDisableTarget ? entry_alloca(design_.disable_node_ty(), "disable_node") : nullptr;
    // The RNG (LRM 18.13). A fork child or runtime-ramped body seeds its own state
    // from one draw (LRM 18.14.1), since it can outlive the ramp.
    rng_slot_ = fn_->getArg(1);
    rng_slot_->setName("rng");
    if (design_.queries_->fn_owns_rng(id)) {
        llvm::Value* seed = emit_xoshiro_next(rng_slot_);
        rng_slot_         = entry_alloca(llvm::ArrayType::get(b_.getInt64Ty(), 4), "urng");
        b_.CreateCall(RUNTIME_FN(rt_urandom_seed), { rng_slot_, seed });
    }
    // Process control (LRM 9.7). A fork child takes a pooled control block linked
    // as a child of the spawning thread. A plain task carries the caller's block (LRM 13.3).
    fn_->getArg(3)->setName("proc");
    if (design_.design_uses_process_) {
        llvm::Value* caller = fn_->getArg(3);
        pcb_ = f.is_fork_child ? b_.CreateCall(RUNTIME_FN(rt_proc_alloc), { caller }) : caller;
        if (f.is_fork_child) {
            emit_proc_publish_rng();
        }
    }
    // The calling thread's home region (LRM 24.3.1). Read in the ramp; spilled to
    // the frame by home_ptr so it survives every suspend.
    fn_->getArg(home_param_index(/*is_task=*/true))->setName("home");
    if (design_.queries_->design_uses_home_arg()) {
        home_arg_ = fn_->getArg(home_param_index(/*is_task=*/true));
    }
    // LRM 9.6.2. Join enclosing block target lists in the ramp so a disable hits queued children.
    // Publish a 1 scheduled flag while queued so force-wake only marks without double-pushing.
    if (f.is_fork_child && design_.design_uses_disable_ && !f.fork_targets.empty()) {
        LlvmBuilder        ab(coro().handle->getParent(), std::next(coro().handle->getIterator()));
        llvm::Value* const spawn_sched = entry_alloca(sched_word_ty(), "spawn_sched");
        b_.CreateStore(b_.getInt64(1), spawn_sched);
        for (const uint32_t target : f.fork_targets) {
            llvm::Value* node = entry_alloca(design_.disable_node_ty(), "fork_node");
            emit_disable_link(target, node, spawn_sched, /*ends_thread=*/true);
            coro().fork_disable_nodes.emplace_back(target, node);
        }
        begin_bb = b_.GetInsertBlock();
    }

    auto* trap_bb    = llvm::BasicBlock::Create(ctx_, "coro.trap", fn_);
    auto* free_bb    = llvm::BasicBlock::Create(ctx_, "coro.free", fn_);
    coro().cleanup_bb = llvm::BasicBlock::Create(ctx_, "coro.cleanup", fn_);
    coro().ret_bb     = llvm::BasicBlock::Create(ctx_, "coro.ret", fn_);

    b_.SetInsertPoint(coro().cleanup_bb);
    if (gc_frame) {
        emit_gc_frame_unlink();
    }
    if (owns_gen_cell_) {
        // The child ends: its pending reports can no longer be flushed and mature. That it ended by
        // `kill`, `disable fork` or a `disable` around the fork is no flush point (LRM 16.4.2).
        b_.CreateCall(RUNTIME_FN(rt_gen_cell_free), { b_.CreateLoad(raw_ptr_ty(), gen_slot_) });
    }
    auto* freed = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_free), { cid, coro().handle });
    b_.CreateCondBr(b_.CreateICmpNE(freed, null), free_bb, coro().ret_bb);

    b_.SetInsertPoint(free_bb);
    b_.CreateCall(RUNTIME_FN(rt_free), { freed });
    b_.CreateBr(coro().ret_bb);

    b_.SetInsertPoint(coro().ret_bb);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_end), { coro().handle, b_.getFalse(), none });
    b_.CreateRet(coro().handle);

    b_.SetInsertPoint(begin_bb);
    auto* start_bb = llvm::BasicBlock::Create(ctx_, "coro.start", fn_);
    auto* init     = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { none, b_.getFalse() });
    auto* sw_init  = b_.CreateSwitch(init, coro().ret_bb, 2);
    sw_init->addCase(b_.getInt8(0), start_bb);
    sw_init->addCase(b_.getInt8(1), coro().cleanup_bb);

    // The completion epilogue and the final suspend are shared by the
    // fall-through end and every explicit `return` (lower_ret branches here).
    auto* epilogue_bb = llvm::BasicBlock::Create(ctx_, "task.epilogue", fn_);
    auto* final_bb    = llvm::BasicBlock::Create(ctx_, "coro.final", fn_);
    coro().epilogue_bb = epilogue_bb;

    b_.SetInsertPoint(start_bb);
    bind_ref_formals(f);
    init_frame();
    emit_agg_copyin(f);
    build_str_temps();
    build_dynarr_temps();
    build_agg_elem_temps();
    emit_copyin(f);
    arm_body_ctx();
    // LRM 9.6.2.
    if (f.disable_target != kNoDisableTarget) {
        emit_disable_link(f.disable_target, coro().disable_node, nullptr, f.is_fork_child);
    }
    emit_pcb_acts_link();
    // A fork child or a runtime-ramped body is its own thread: publish its generation.
    if (gen_slot_ != nullptr && (f.is_fork_child || design_.gen_root_[static_cast<uint32_t>(id)] != 0)) {
        store_gen(b_.CreateLoad(raw_ptr_ty(), gen_slot_));
    }
    if (!coro().fork_disable_nodes.empty()) {
        // The body is starting: publish the real scheduled flag in place of the one the
        // ramp held at 1 ...
        for (const auto& [target, node] : coro().fork_disable_nodes) {
            b_.CreateStore(sched_ptr_, b_.CreateStructGEP(design_.disable_node_ty(), node, 4));
        }
        // Exit immediately if disabled while queued, before any other poll runs.
        for (const auto& [target, node] : coro().fork_disable_nodes) {
            auto*        alive = llvm::BasicBlock::Create(ctx_, "fork.child.enabled", fn_);
            llvm::Value* mark  = b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(design_.disable_node_ty(), node, 5));
            b_.CreateCondBr(b_.CreateICmpNE(mark, b_.getInt32(0)), epilogue_bb, alive);
            b_.SetInsertPoint(alive);
        }
    }
    // LRM 24.3. pcb->acts is null while queued.
    if (f.is_fork_child && pcb_ != nullptr) {
        auto*        alive = llvm::BasicBlock::Create(ctx_, "fork.child.alive", fn_);
        llvm::Value* ctl   = b_.CreateLoad(b_.getInt32Ty(), pcb_field(pcb_, kPcbCtl));
        b_.CreateCondBr(
          b_.CreateICmpNE(b_.CreateAnd(ctl, b_.getInt32(kProcAbort)), b_.getInt32(0)), epilogue_bb, alive);
        b_.SetInsertPoint(alive);
    }
    lower_region(ir_->root());
    branch_to(epilogue_bb);

    // Epilogue: copy output / inout formals back, then resume the caller.
    b_.SetInsertPoint(epilogue_bb);
    // Off every list this child joined in its ramp, before anything can wake it.
    for (const auto& [target, node] : coro().fork_disable_nodes) {
        emit_disable_unlink(target, node);
    }
    if (f.disable_target != kNoDisableTarget) {
        emit_disable_unlink(f.disable_target, coro().disable_node);
        // LRM 9.6.2. Skip copy-out on abort; still resume the caller.
        auto* skip = llvm::BasicBlock::Create(ctx_, "task.copyout.skip", fn_);
        auto* copy = llvm::BasicBlock::Create(ctx_, "task.copyout", fn_);
        llvm::Value* aborted =
          b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(design_.disable_node_ty(), coro().disable_node, 5));
        if (design_.design_uses_status_ && pcb_ != nullptr && !f.is_fork_child) {
            // Tell a fork branch that is directly this task (emit_proc_disable_kill) whether a
            // `disable` ended the activation: its thread was then terminated, not finished.
            llvm::Value* ctlp = pcb_field(pcb_, kPcbCtl);
            llvm::Value* flag = b_.CreateSelect(b_.CreateICmpNE(aborted, b_.getInt32(0)),
                                                b_.getInt32(kProcDisabledTask), b_.getInt32(0));
            b_.CreateStore(b_.CreateOr(b_.CreateAnd(b_.CreateLoad(b_.getInt32Ty(), ctlp),
                                                     b_.getInt32(~kProcDisabledTask)),
                                       flag),
                           ctlp);
        }
        b_.CreateCondBr(b_.CreateICmpNE(aborted, b_.getInt32(0)), skip, copy);
        b_.SetInsertPoint(copy);
        emit_copyout(f);
        b_.CreateBr(skip);
        b_.SetInsertPoint(skip);
    } else {
        emit_copyout(f);
    }
    deinit_body_strings(); // string locals + temps die with the call
    // Off the thread's activation stack before the frame goes away: a `kill`
    // walking it must never reach a dead frame.
    emit_pcb_acts_unlink();
    emit_fork_record_abandon();
    if (f.is_fork_child) {
        // A fork child is a thread (LRM 9.7): publish FINISHED, re-parent children,
        // wake `await`ers. A `disable`-ended one is KILLED.
        emit_proc_disable_kill();
        emit_proc_complete();
    }
    llvm::Value* rec    = fn_->getArg(design_.task_record_param(f));
    auto*        has_bb = llvm::BasicBlock::Create(ctx_, "task.wake", fn_);
    if (f.is_fork_child) {
        // Fork-child epilogue (LRM 9.3.2). Decrement the shared live count and
        // resume the parent iff this is the due completion.
        const bool   heap   = f.fork_kind != ForkKind::Join || design_.design_uses_process_;
        auto*        rty    = design_.fork_record_ty(heap);
        auto*        cntp   = b_.CreateStructGEP(rty, rec, 0);
        llvm::Value* cnt    = b_.CreateSub(b_.CreateLoad(b_.getInt32Ty(), cntp), b_.getInt32(1));
        // The completion is reported to the record before it is counted, so before the wake it may
        // make (R22).
        emit_trace_child_done(coro().handle, rec);
        b_.CreateStore(cnt, cntp);
        llvm::Value* parent = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(rty, rec, 1));
        llvm::Value* due    = heap
          ? b_.CreateICmpEQ(cnt, b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(rty, rec, 2)))
          : b_.CreateICmpEQ(cnt, b_.getInt32(0));
        llvm::Value* wake   = b_.CreateAnd(due, b_.CreateICmpNE(parent, null));
        auto*        after  = heap ? llvm::BasicBlock::Create(ctx_, "fork.child.release", fn_)
                                   : final_bb;
        b_.CreateCondBr(wake, has_bb, after);
        b_.SetInsertPoint(has_bb);
        emit_wake_push(b_, parent, { .kind = RT_TRACE_CHILD, .obj = rec });
        b_.CreateBr(after);
        if (heap) {
            b_.SetInsertPoint(after);
            emit_fork_record_release(b_, rec);
            b_.CreateBr(final_bb);
        }
    } else {
        llvm::Value* parent = b_.CreateLoad(ptr_ty, rec);
        b_.CreateCondBr(b_.CreateICmpNE(parent, null), has_bb, final_bb);
        b_.SetInsertPoint(has_bb);
        emit_wake_push(b_, parent, { .kind = RT_TRACE_CALLEE, .obj = rec });
        b_.CreateBr(final_bb);
    }

    b_.SetInsertPoint(final_bb);
    emit_trace_end(coro().handle);
    auto* res = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { none, b_.getTrue() });
    auto* sw  = b_.CreateSwitch(res, coro().ret_bb, 2);
    sw->addCase(b_.getInt8(0), trap_bb);
    sw->addCase(b_.getInt8(1), coro().cleanup_bb);

    b_.SetInsertPoint(trap_bb);
    b_.CreateUnreachable();
}

// Record each ref formal's pointer and witness chain into ref_ptr_ so local_lvalue
// aliases the actual's storage live. A ref formal takes no copy-in / copy-out.
void BodyEmitter::bind_ref_formals(const Function& f) {
    for (uint32_t k = 0; k < f.param_types.size(); ++k) {
        if (f.arg_dirs.empty() || f.arg_dirs[k] != ArgDir::Ref) {
            continue;
        }
        const uint32_t p  = param_llvm_index_[k];
        ref_ptr_[k].slot  = fn_->getArg(p);
        ref_ptr_[k].chain = fn_->getArg(p + 1);
        uint32_t next     = p + 2;
        if (is_queue_type(f.param_types[k])) {
            ref_ptr_[k].bound = fn_->getArg(next++);
        }
        if (design_.design_ref_wake_) {
            ref_ptr_[k].wake_fn  = fn_->getArg(next);
            ref_ptr_[k].wake_ctx = fn_->getArg(next + 1);
        }
        // `formal` names the binding in a staleness report. It is a property of
        // the CALLEE, so it is held here rather than shipped per call.
        ref_ptr_[k].formal = f.name + " argument " + std::to_string(k + 1);
    }
}

// The value a scalar input formal is passed.
Plane BodyEmitter::formal_plane(uint32_t k) {
    const Ref      type = cur_fn_->param_types[k];
    const uint32_t base = param_llvm_index_[k];
    llvm::Value*   mm   = fn_->getArg(base);
    if (!abi_four_state(type)) {
        return two_val(mm);
    }
    return { mm, has_z_word(type) ? static_cast<llvm::Value*>(fn_->getArg(base + 1)) : zero(width_of(type)) };
}

void BodyEmitter::emit_copyin(const Function& f) {
    for (uint32_t k = 0; k < f.param_types.size(); ++k) {
        if (is_agg_abi(f.param_types[k])) {
            continue;
        }
        const uint32_t w    = width_of(f.param_types[k]);
        const uint32_t base = param_llvm_index_[k];
        if (f.arg_dirs[k] == ArgDir::Ref) {
            continue;
        }
        if (is_handle_type(f.param_types[k])) {
            if (f.arg_dirs[k] == ArgDir::In || f.arg_dirs[k] == ArgDir::Inout) {
                // A bounded formal truncates what the actual holds. No call site is in
                // scope in a prologue, so the report points at the subroutine.
                emit_handle_assign(b_.CreateStructGEP(frame_ty_, frame_, k), fn_->getArg(base), f.param_types[k],
                                   resolve_ ? resolve_(f.span) : SourceText{ .where = "<unknown>" },
                                   f.name + " argument " + std::to_string(k + 1));
            }
            continue;
        }
        if (is_string_type(f.param_types[k])) {
            if (f.arg_dirs[k] == ArgDir::In || f.arg_dirs[k] == ArgDir::Inout) {
                b_.CreateCall(RUNTIME_FN(rt_string_assign),
                              { b_.CreateStructGEP(frame_ty_, frame_, k),
                                fn_->getArg(base),
                                alloc_site_global(SourceText{ .where = "<unknown>" }, "string") });
            }
            continue;
        }
        const bool four = abi_four_state(f.param_types[k]);
        const bool z_in = has_z_word(f.param_types[k]);
        if (f.arg_dirs[k] == ArgDir::In) {
            lower_store(local_lvalue(k), formal_plane(k));
        } else if (f.arg_dirs[k] == ArgDir::Inout) {
            if (four) {
                llvm::Value* mm = b_.CreateLoad(int_ty(2 * w), fn_->getArg(base));
                llvm::Value* z =
                  z_in ? static_cast<llvm::Value*>(b_.CreateLoad(int_ty(w), fn_->getArg(base + 1))) : zero(w);
                lower_store(local_lvalue(k), Plane{ mm, z });
            } else {
                lower_store(local_lvalue(k), two_val(b_.CreateLoad(int_ty(w), fn_->getArg(base))));
            }
        }
    }
}

// LRM 13.5.
void BodyEmitter::emit_copyout(const Function& f) {
    for (uint32_t k = 0; k < f.param_types.size(); ++k) {
        // In needs no copy-out; a ref formal is live (aliased), never copied back.
        if (f.arg_dirs[k] == ArgDir::In || f.arg_dirs[k] == ArgDir::Ref) {
            continue;
        }
        const uint32_t base = param_llvm_index_[k];
        if (is_agg_abi(f.param_types[k])) {
            // The actual may be a class property or design state, which the caller
            // cannot have remembered for a store that happens now.
            if (design_.queries_->reaches_class_handle(f.param_types[k])) {
                emit_gc_note_ref_store(fn_->getArg(base),
                                       nullptr,
                                       env_->llmod.getDataLayout().getTypeAllocSize(design_.agg_storage_ty(f.param_types[k])));
            }
            emit_agg_storage_copy(fn_->getArg(base),
                                  b_.CreateStructGEP(frame_ty_, frame_, k), f.param_types[k]);
            continue;
        }
        if (is_handle_type(f.param_types[k])) {
            if (design_.queries_->reaches_class_handle(f.param_types[k])) {
                emit_gc_note_ref_store(fn_->getArg(base),
                                       nullptr,
                                       env_->llmod.getDataLayout().getTypeAllocSize(handle_slot_ty(f.param_types[k])));
            }
            emit_handle_assign(fn_->getArg(base), b_.CreateStructGEP(frame_ty_, frame_, k),
                               f.param_types[k]);
            continue;
        }
        // Safe to move instead of copy because copy-out immediately precedes deinit_body_strings.
        if (is_string_type(f.param_types[k])) {
            b_.CreateCall(RUNTIME_FN(rt_string_move), { fn_->getArg(base), b_.CreateStructGEP(frame_ty_, frame_, k) });
            continue;
        }
        const Plane v = lower_load(local_lvalue(k));
        // A class or event handle is one word stored through the caller's pointer, which in a
        // process is a state signal, so the store is logged here (rt_gc_note_ref_store).
        if (design_.queries_->reaches_class_handle(f.param_types[k])) {
            emit_gc_note_ref_store(fn_->getArg(base), nullptr, sizeof(void*));
        }
        b_.CreateStore(v.mm, fn_->getArg(base));
        if (has_z_word(f.param_types[k])) {
            b_.CreateStore(v.z, fn_->getArg(base + 1));
        }
    }
}

void BodyEmitter::lower_ret_void() {
    if (kind_ == BodyKind::Task) {
        b_.CreateBr(leave_blocks(0, coro().epilogue_bb));
        return;
    }
    b_.CreateBr(fn_exit_->copyout_bb);
}

// LRM 13.5.1. Deliver the result before copying out output and inout formals.
void BodyEmitter::lower_ret(Index value) {
    if (is_string_type(cur_fn_->return_type) && !is_agg_abi(cur_fn_->return_type)) {
        // The value may be one of the body's strings, which the epilogue releases.
        b_.CreateCall(RUNTIME_FN(rt_string_assign), { fn_->getArg(fn_->arg_size() - 1), str_of(value),
                                         alloc_site_global(loc_text(value), "string") });
        b_.CreateBr(fn_exit_->copyout_bb);
        return;
    }
    if (is_agg_abi(cur_fn_->return_type)) {
        const Guarded src = place(value, Access::Read);
        assert((src.is_agg || src.is_string ||
                design_.agg_leaf_slot_ty(leaf_type(src.type)) ==
                  design_.agg_leaf_slot_ty(leaf_type(cur_fn_->return_type))) &&
               "a returned array has the layout of the caller's temporary (mark_never_z)");
        emit_agg_storage_copy(fn_->getArg(fn_->arg_size() - 1), agg_read_ptr(src), cur_fn_->return_type);
        b_.CreateBr(fn_exit_->copyout_bb);
        return;
    }
    if (is_handle_type(cur_fn_->return_type)) {
        // Deep-copy before the epilogue frees body handles.
        emit_handle_assign(fn_->getArg(fn_->arg_size() - 1),
                           lv_handle_ptr(place(value, Access::Read), HandleUse::Read),
                           cur_fn_->return_type,
                           loc_text(value),
                           cur_fn_->name + " result");
        b_.CreateBr(fn_exit_->copyout_bb);
        return;
    }
    Plane pl = value_of(value);
    if (pl.fp != nullptr) {
        pl = real_to_planes(fp_of(pl));
    }
    emit_encoding_check(pl, abi_four_state(cur_fn_->return_type), cur_inst_);
    if (!has_z_word(cur_fn_->return_type)) {
        b_.CreateStore(pl.mm, fn_exit_->result);
    } else {
        auto* rty = llvm::cast<llvm::StructType>(fn_->getReturnType());
        b_.CreateStore(pl.mm, b_.CreateStructGEP(rty, fn_exit_->result, 0));
        b_.CreateStore(pl.z, b_.CreateStructGEP(rty, fn_exit_->result, 1));
    }
    b_.CreateBr(fn_exit_->copyout_bb);
}

void BodyEmitter::lower_call_inst(Index i) {
    const auto      ci = ir_->extra_data<CallInfo>(ir_->payload(i).extra);
    const Function& f  = mod_.function(ci.func);
    if (f.is_dpi) {
        lower_dpi_call(i, ci, f);
        // A DPI import can call back into an export that calls $finish, so test rt_finishing after it.
        emit_finish_check(design_.callee_may_finish(ci.func));
        return;
    }
    llvm::Function* cf = design_.sym(design_.fn_decls_[static_cast<uint32_t>(ci.func)]);
    lower_call_common(i, f, cf->getFunctionType(), cf, callee_record(ci.func), ci.args);
    emit_finish_check(design_.callee_may_finish(ci.func));
}

// Lower a virtual method call (LRM 8.20). The null guard matches LRM 8.4.
llvm::Value* BodyEmitter::load_vtable_callee(const VirtualCallInfo& vci, Index at) {
    const std::span<const Index> args   = ir_->region(vci.args);
    llvm::Value*                 handle = must_of(args[0]);
    emit_null_handle_check(handle, at);
    llvm::Value* body = b_.CreateIntToPtr(handle, raw_ptr_ty());
    llvm::Value* vptr = b_.CreateLoad(
        raw_ptr_ty(), b_.CreateStructGEP(design_.class_body_ty(vci.class_ref), body, 0));
    if (vci.iface_index != kNoIface) {
        // LRM 8.26. The interface method table sits at a constant negative offset from the vptr.
        const int64_t off = desc_field_vptr_offset(/*field=*/0) +
                            static_cast<int64_t>(vci.iface_index) * 8;
        llvm::Value* entry = b_.CreateGEP(b_.getInt8Ty(), vptr, b_.getInt64(off));
        return b_.CreateLoad(raw_ptr_ty(), entry);
    }
    llvm::Value* slot = b_.CreateGEP(raw_ptr_ty(), vptr, { b_.getInt32(vci.slot) });
    return b_.CreateLoad(raw_ptr_ty(), slot);
}

void BodyEmitter::lower_virtual_call_inst(Index i) {
    const auto      vci  = ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra);
    const Function& f    = mod_.function(vci.func); // signature shared by all overrides
    llvm::FunctionType* fnty =
        design_.fn_decls_[static_cast<uint32_t>(vci.func)]->getFunctionType();
    lower_call_common(i, f, fnty, load_vtable_callee(vci, i), design_.dispatch_record(), vci.args);
    emit_finish_check(design_.virtual_call_may_finish());
}

void BodyEmitter::lower_call_common(Index               i,
                                const Function&     f,
                                llvm::FunctionType* fnty,
                                llvm::Value*        callee,
                                llvm::Value*        record,
                                ExtraSlice          arg_slice) {
    if (ir_->region(arg_slice).size() != f.param_types.size()) {
        throw BackendError{ ErrorReason::Internal,
                            std::format("internal: call to '{}' passes {} arguments for {} formals",
                                        f.name,
                                        ir_->region(arg_slice).size(),
                                        f.param_types.size()) };
    }
    std::vector<llvm::Value*> argv;
    argv.push_back(record);
    argv.push_back(rng_slot_);
    argv.push_back(proc_arg());
    // LRM 24.3.1.
    argv.push_back(callee_home());
    std::vector<std::pair<Guarded, ServiceSnapshot>> ref_svc;
    size_t k = 0;
    for (Index a : ir_->region(arg_slice)) {
        const ArgDir dir = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[k];
        if (dir == ArgDir::Ref) {
            const Guarded lv = place(a, Access::Create);
            // The callee's own barrier logs stores through ref formals via emit_gc_note_ref_store.
            const RefActual rb = ref_actual_arg(lv, f.param_types[k]);
            argv.push_back(rb.slot);
            argv.push_back(ref_witness_chain(rb));
            if (is_queue_type(f.param_types[k])) {
                argv.push_back(ref_queue_bound(lv, a));
            }
            const bool woken = push_ref_wake(argv, lv, f.param_types[k]);
            if (woken) {
            } else if (!is_handle_type(f.param_types[k])) {
                ref_svc.emplace_back(lv, service_snapshot(lv));
            } else if (lv.chg != nullptr || lv.is_signal || lv.mut_sig_valid) {
                // Notify at return because a ref container is mutated through a raw alias (LRM 9.4.3).
                ref_svc.emplace_back(lv, ServiceSnapshot{ .container = true });
            }
        } else if (is_handle_type(f.param_types[k])) {
            const Guarded alv = place(a, arg_access(dir));
            argv.push_back(lv_handle_ptr(alv, HandleUse::Place));
            // Out/inout container actuals cannot live inside another container's payload.
            if (dir == ArgDir::Out || dir == ArgDir::Inout) {
                assert(alv.epoch_chain.empty() && "a container output actual is not inside a container's payload");
                if (alv.chg != nullptr || alv.is_signal || alv.mut_sig_valid) {
                    ref_svc.emplace_back(alv, ServiceSnapshot{ .container = true });
                }
            }
        } else if (is_string_type(f.param_types[k]) && !is_agg_abi(f.param_types[k])) {
            argv.push_back(dir == ArgDir::In ? str_of(a) : lv_string_ptr(place(a, Access::Create), StringUse::Place));
        } else if ((dir == ArgDir::Out || dir == ArgDir::Inout) && !is_agg_abi(f.param_types[k])) {
            push_scalar_out_arg(argv, place(a, Access::Create).unguarded(), f.param_types[k]);
        } else if (is_agg_abi(f.param_types[k])) {
            const Guarded alv = place(a, arg_access(dir));
            argv.push_back(agg_arg_ptr(alv, f.param_types[k], dir));
            assert((dir == ArgDir::In || alv.epoch_chain.empty()) &&
                   "an aggregate output actual is a caller temp, not a place in a container's payload");
        } else {
            push_scalar_arg(argv, value_of(a), f.param_types[k]);
        }
        ++k;
    }
    if (is_agg_abi(f.return_type)) {
        // Managed-leaf results use a body-lifetime buffer so leaves are constructed and released at exit.
        auto*        st  = design_.agg_storage_ty(f.return_type);
        llvm::Value* tmp = member_.agg_elem_rets[static_cast<uint32_t>(i)];
        if (tmp == nullptr) {
            tmp = entry_alloca(st, "call.agg.ret");
        }
        argv.push_back(tmp);
        b_.CreateCall(fnty, callee, argv);
        LValue lv{};
        lv.type    = f.return_type;
        lv.base    = tmp;
        lv.root_ty = st;
        lv.is_agg  = true;
        set_lvalue(i, lv);
        return;
    }
    if (is_string_type(f.return_type)) {
        argv.push_back(str_of(i));
        b_.CreateCall(fnty, callee, argv);
        for (auto& [lv, snap] : ref_svc) {
            service_after_write(lv, snap);
        }
        return;
    }
    if (is_handle_type(f.return_type)) {
        llvm::Value* temp = member_.dynarr_rets[static_cast<uint32_t>(i)];
        LValue       lv;
        lv.type    = f.return_type;
        lv.base    = temp;
        lv.slot_ty = handle_slot_ty(f.return_type);
        set_lvalue(i, lv);
        argv.push_back(temp);
        b_.CreateCall(fnty, callee, argv);
        for (auto& [lv2, snap] : ref_svc) {
            service_after_write(lv2, snap);
        }
        return;
    }
    llvm::Value* r = b_.CreateCall(fnty, callee, argv);
    for (auto& [lv, snap] : ref_svc) {
        service_after_write(lv, snap);
    }
    if (f.return_type != mod_.pool.void_type) {
        const ValueType t  = value_type_of(mod_.pool, f.return_type);
        Plane pl = has_z_word(f.return_type) ? Plane{ b_.CreateExtractValue(r, { 0 }), b_.CreateExtractValue(r, { 1 }) }
                   : t.four_state            ? Plane{ r, zero(t.width) }
                                             : two_val(r);
        if (t.is_real) {
            pl = real_plane(planes_to_real(pl, t.width));
        }
        set_value(i, pl);
    }
}

// Whether a task enable passes the callee a pointer into this frame that the callee
// can store a class handle through while this coroutine is parked.
bool BodyEmitter::task_call_opens_frame(const Function& tf, std::span<const Index> args) {
    for (uint32_t k = 0; k < args.size(); ++k) {
        if (tf.arg_dirs[k] == ArgDir::In) {
            continue;
        }
        const Ref type = tf.param_types[k];
        if (!design_.queries_->reaches_class_handle(type) || is_handle_type(type)) {
            continue;
        }
        // The object or signal a place lies in is its root's, whatever is selected of it.
        const Guarded& lv = path_root(args[k]);
        if (lv.gc_owner != nullptr || lv.gc_state_base != nullptr) {
            continue;
        }
        return true;
    }
    return false;
}

// LRM 13.3.
void BodyEmitter::lower_task_call_inst(Index i) {
    const bool          virt = ir_->tag(i) == Inst::Tag::TaskCallVirtual;
    const FunctionId    fid  = virt ? ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra).func
                                    : ir_->extra_data<TaskCallInfo>(ir_->payload(i).extra).func;
    const ExtraSlice    argslice = virt ? ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra).args
                                        : ir_->extra_data<TaskCallInfo>(ir_->payload(i).extra).args;
    const Function&     tf   = mod_.function(fid);
    llvm::FunctionType* fnty = design_.fn_decls_[static_cast<uint32_t>(fid)]->getFunctionType();
    llvm::Value*        cf =
        virt ? load_vtable_callee(ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra), i)
             : static_cast<llvm::Value*>(design_.sym(design_.fn_decls_[static_cast<uint32_t>(fid)]));
    auto*           ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto*           null   = llvm::ConstantPointerNull::get(ptr_ty);

    // Reset the record so a synchronous task reads a null parent (no enqueue).
    llvm::Value* record = record_slot();
    b_.CreateStore(null, record);

    const std::span<const Index> args = ir_->region(argslice);
    if (args.size() != tf.param_types.size()) {
        throw BackendError{ ErrorReason::Internal,
                            std::format("internal: task enable of '{}' passes {} arguments for {} formals",
                                        tf.name,
                                        args.size(),
                                        tf.param_types.size()) };
    }
    std::vector<llvm::Value*>    argv;
    argv.push_back(virt ? design_.dispatch_record() : callee_record(fid));
    argv.push_back(rng_slot_);
    argv.push_back(wheel_);
    argv.push_back(proc_arg());
    // LRM 24.5. Propagate the caller's home region.
    argv.push_back(callee_home());
    // TODO: a task writing a ref signal across #delay wakes waiters only once at completion.
    std::vector<std::pair<Guarded, ServiceSnapshot>> ref_svc;
    for (uint32_t k = 0; k < args.size(); ++k) {
        if (tf.arg_dirs[k] == ArgDir::Ref) {
            const Guarded lv = place(args[k], Access::Create);
            // The callee's own barrier logs stores through ref formals via emit_gc_note_ref_store.
            const RefActual rb = ref_actual_arg(lv, tf.param_types[k]);
            argv.push_back(rb.slot);
            argv.push_back(ref_witness_chain(rb));
            if (is_queue_type(tf.param_types[k])) {
                argv.push_back(ref_queue_bound(lv, args[k]));
            }
            const bool woken = push_ref_wake(argv, lv, tf.param_types[k]);
            if (woken) {
            } else if (!is_handle_type(tf.param_types[k])) {
                ref_svc.emplace_back(lv, service_snapshot(lv));
            } else if (lv.chg != nullptr || lv.is_signal || lv.mut_sig_valid) {
                // Notify at cont_bb after the task's suspends.
                ref_svc.emplace_back(lv, ServiceSnapshot{ .container = true });
            }
        } else if (is_handle_type(tf.param_types[k])) {
            const Guarded alv = place(args[k], arg_access(tf.arg_dirs[k]));
            argv.push_back(lv_handle_ptr(alv, HandleUse::Place));
            if (tf.arg_dirs[k] == ArgDir::Out || tf.arg_dirs[k] == ArgDir::Inout) {
                assert(alv.epoch_chain.empty() && "a container output actual is not inside a container's payload");
                if (alv.chg != nullptr || alv.is_signal || alv.mut_sig_valid) {
                    ref_svc.emplace_back(alv, ServiceSnapshot{ .container = true });
                }
            }
        } else if (is_agg_abi(tf.param_types[k])) {
            const Guarded alv = place(args[k], arg_access(tf.arg_dirs[k]));
            argv.push_back(agg_arg_ptr(alv, tf.param_types[k], tf.arg_dirs[k]));
            assert((tf.arg_dirs[k] == ArgDir::In || alv.epoch_chain.empty()) &&
                   "an aggregate output actual is a caller temp, not a place in a container's payload");
        } else if (is_string_type(tf.param_types[k])) {
            // Out/inout string temps must be frame locals or signals so pointers survive suspends.
            argv.push_back(tf.arg_dirs[k] == ArgDir::In
                             ? str_of(args[k])
                             : lv_string_ptr(place(args[k], Access::Create), StringUse::Place));
        } else if (tf.arg_dirs[k] == ArgDir::In) {
            push_scalar_arg(argv, value_of(args[k]), tf.param_types[k]);
        } else {
            push_scalar_out_arg(argv, place(args[k], Access::Create).unguarded(), tf.param_types[k]);
        }
    }
    argv.push_back(record);

    // The callee may store a handle into this frame while this coroutine is parked in the call.
    const bool opens_frame = coro().gc_frame_node != nullptr && task_call_opens_frame(tf, args);

    llvm::Value* task_hdl = b_.CreateCall(fnty, cf, argv);
    emit_trace_spawn(b_, task_hdl, RT_TRACE_ORG_TASK, trace_here(), in_coroutine_body() ? coro().handle : nullptr);
    // Hold the scheduled flag set during the inline run so a disable or kill only marks
    // without double-pushing this frame onto the drain.
    if (design_.park_claim_wanted() && sched_ptr_ != nullptr) {
        b_.CreateStore(b_.getInt64(1), sched_ptr_);
    }
    emit_trace_dispatch(b_, task_hdl, RT_TRACE_INLINE);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { task_hdl });
    llvm::Value* done = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_done), { task_hdl });

    auto* sync_bb  = llvm::BasicBlock::Create(ctx_, "task.sync", fn_);
    auto* async_bb = llvm::BasicBlock::Create(ctx_, "task.async", fn_);
    auto* cont_bb  = llvm::BasicBlock::Create(ctx_, "task.cont", fn_);
    b_.CreateCondBr(done, sync_bb, async_bb);

    b_.SetInsertPoint(sync_bb);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { task_hdl });
    b_.CreateBr(cont_bb);

    b_.SetInsertPoint(async_bb);
    b_.CreateStore(parked_handle(b_, coro().handle), record);
    if (opens_frame) {
        emit_gc_frame_open(true);
    }
    emit_suspend("task.resume", { .kind = RT_TRACE_CTL_CALL, .rec = record });
    if (opens_frame) {
        emit_gc_frame_open(false);
    }
    b_.CreateBr(cont_bb);

    b_.SetInsertPoint(cont_bb);
    for (auto& [lv, snap] : ref_svc) {
        service_after_write(lv, snap);
    }
    emit_finish_check(virt ? design_.virtual_call_may_finish() : design_.callee_may_finish(fid));
}

// Build the runtime rt_arg[] descriptor array for every $display-family call.
// Returns the descriptor array pointer (null when there are no operands).
llvm::Value* BodyEmitter::build_rt_args(std::span<const Index> args, std::span<const uint32_t> signs) {
    const auto n = static_cast<uint32_t>(args.size());
    assert(signs.size() == args.size());
    if (n == 0) {
        return llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    }

    std::vector<uint32_t> words(n, 0);
    uint32_t              total = 0;
    for (uint32_t k = 0; k < n; ++k) {
        const ValueType t = type_of(args[k]);
        if (t.is_string) {
            continue;
        }
        if (t.is_real) {
            words[k] = 1;
            total += 1;
            continue;
        }
        words[k] = (t.width + 63) / 64;
        total += 3 * words[k];
    }

    llvm::StructType* sty    = arg_struct_ty();
    llvm::Value*      arr    = shared_alloca(llvm::ArrayType::get(sty, n), "fmt_args");
    auto*             i64    = b_.getInt64Ty();
    llvm::Value*      planes = total != 0 ? shared_alloca(llvm::ArrayType::get(i64, total), "fmt_planes") : nullptr;
    auto*             null   = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));

    uint32_t off = 0;
    auto     put = [&](llvm::Value* plane, uint32_t nwords) {
        llvm::Value* ep = b_.CreateConstInBoundsGEP1_32(i64, planes, off);
        b_.CreateAlignedStore(b_.CreateZExtOrBitCast(plane, int_ty(nwords * 64)), ep, llvm::Align(8));
        off += nwords;
        return ep;
    };

    for (uint32_t k = 0; k < n; ++k) {
        const Plane   p    = value_of(args[k]);
        const ValueType t    = type_of(args[k]);
        llvm::Value*  elt  = b_.CreateConstInBoundsGEP1_32(sty, arr, k);
        // FmtArg::is_time (signs bit 1) becomes rt_arg flags bit 3.
        const uint32_t time_flag = (signs[k] & 2u) << 2;
        if (t.is_string) {
            // A string-object argument (%s): flag bit 1, val = the rt_string
            // handle pointer itself; the width / plane fields are unused.
            store_field(sty, elt, 0, b_.getInt32(0));
            store_field(sty, elt, 1, b_.getInt32(2u | time_flag));
            store_field(sty, elt, 2, str_of(args[k]));
            store_field(sty, elt, 3, null);
            store_field(sty, elt, 4, null);
            continue;
        }
        if (t.is_real) {
            // Shortreal widens to double. Flags bit 2 marks a real.
            llvm::Value* fv = fp_of(p);
            if (t.width == 32) {
                fv = b_.CreateFPExt(fv, b_.getDoubleTy());
            }
            store_field(sty, elt, 0, b_.getInt32(64));
            store_field(sty, elt, 1, b_.getInt32(0b101u | time_flag | (t.width == 32 ? 0b10000u : 0u)));
            store_field(sty, elt, 2, put(b_.CreateBitCast(fv, i64), 1));
            store_field(sty, elt, 3, null);
            store_field(sty, elt, 4, null);
            continue;
        }
        emit_encoding_check(p, t.four_state, cur_inst_);
        // xz = must ^ may marks every unknown bit (X and Z); z marks the Z
        // subset. The runtime distinguishes them per bit.
        llvm::Value* must = must_of(p, t.four_state);
        llvm::Value* xz   = b_.CreateXor(must, may_of(p, t.four_state));
        store_field(sty, elt, 0, b_.getInt32(t.width));
        store_field(sty, elt, 1, b_.getInt32((signs[k] & 1u) | time_flag));
        store_field(sty, elt, 2, put(must, words[k]));
        store_field(sty, elt, 3, put(xz, words[k]));
        store_field(sty, elt, 4, put(z_of(p, t.four_state), words[k]));
    }
    return arr;
}

} // namespace clotho::ir::backend
