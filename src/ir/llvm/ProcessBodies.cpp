// Process groups: the coroutine or plain function that each one lowers to.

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
    emit_nba_commits(body);
    return body;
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
    std::string    name =
      design_.tree_.code_symbol(ua) + ".p" +
      std::to_string(ua != SignalSlot::no_anchor ? design_.sched_state_.proc_sched_ord[proc_index] : proc_index);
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
        member_.caller          = all[m].names_caller ? all[m].caller_kind : CallerKind::Allowed;
        member_.checks_schedule = all[m].checks_schedule;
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
                release_body_values();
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

    auto* entry = llvm::BasicBlock::Create(ctx_, "entry", fn_);
    b_.SetInsertPoint(entry);
    materialize_group_ctx();
    open_coroutine(
      std::ranges::any_of(members, [&](uint32_t m) { return design_.queries_->frame_may_hold_gc_ref(all[m]); }));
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

    cur_program_inst_ = in_program_body_ ? design_.program_inst_of(proc_index) : kNoProgramInst;
    suspend_ramp();
    // Branch to final suspend, not cleanup, so the drain loop does not use-after-free the frame.
    coro().exit_bb = llvm::BasicBlock::Create(ctx_, "coro.final", fn_, b_.GetInsertBlock());
    // LRM 24.3. Program `initial` aborts count as reaching their end and branch here.
    // $finish branches straight to coro.final and is not counted.
    coro().program_end_bb =
      in_program_body_ ? llvm::BasicBlock::Create(ctx_, "program.end", fn_, b_.GetInsertBlock()) : nullptr;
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
    if (in_program_body_) {
        emit_kill_check();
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
            internal_error("internal: a fused, continuously active or reactive-home process parks at an "
                           "intra-body control");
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

    b_.CreateBr(coro().exit_bb);
    b_.SetInsertPoint(coro().exit_bb);
    release_body_values();
    // Off the thread's activation list: the frame is freed, and the control block outlives it.
    emit_pcb_acts_unlink();
    emit_fork_record_abandon();
    // LRM 9.7.
    emit_proc_complete();
    close_coroutine();
    return fn_;
}

} // namespace clotho::ir::backend
