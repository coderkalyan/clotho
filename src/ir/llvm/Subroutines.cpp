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
    emit_nba_commits(body);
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

    b_.CreateBr(coro().final_bb);
    b_.SetInsertPoint(coro().final_bb);
    deinit_body_strings();
    // Off the thread's activation list: the frame is freed, and the control block outlives it.
    emit_pcb_acts_unlink();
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

BodyEmitter::Caller BodyEmitter::this_caller() {
    return { .rng = rng_slot_, .wheel = wheel_, .process = proc_arg(), .home = callee_home() };
}

BodyEmitter::CallArgs BodyEmitter::begin_call(const Signature& sig, const Caller& caller, llvm::Value* resume) {
    CallArgs call{ .sig = sig, .argv = std::vector<llvm::Value*>(sig.params.size(), nullptr), .written = {} };
    call.argv[sig.rng] = caller.rng;
    if (sig.wheel != Signature::none) {
        call.argv[sig.wheel] = caller.wheel;
    }
    call.argv[sig.process] = caller.process;
    call.argv[sig.home]    = caller.home;
    if (sig.caller != Signature::none) {
        call.argv[sig.caller] = resume;
    }
    return call;
}

void BodyEmitter::pass_value(CallArgs& call, const Formal& formal, Plane value) {
    assert(formal.how == Passing::Value);
    if (value.fp != nullptr) {
        value = real_to_planes(fp_of(value));
    }
    emit_encoding_check(value, abi_four_state(formal.type), cur_inst_);
    call.argv[formal.first] = value.mm;
    if (formal.z != Formal::none) {
        call.argv[formal.z] = value.z;
    }
}

void BodyEmitter::pass_actuals(CallArgs& call, const std::string& callee, std::span<const Index> actuals) {
    if (actuals.size() != call.sig.formals.size()) {
        throw BackendError{ ErrorReason::Internal,
                            std::format("internal: call to '{}' passes {} arguments for {} formals",
                                        callee,
                                        actuals.size(),
                                        call.sig.formals.size()) };
    }
    // A container is written through its address, so what waits on it is woken at the return
    // (LRM 9.4.3).
    const auto container_written = [&](const Guarded& lv) {
        if (lv.ref_wake_fn != nullptr || lv.chg != nullptr || lv.is_signal || lv.mut_sig_valid) {
            call.written.emplace_back(lv, ServiceSnapshot{ .container = true });
        }
    };
    for (size_t k = 0; k < actuals.size(); ++k) {
        const Formal& formal = call.sig.formals[k];
        llvm::Value*& first  = call.argv[formal.first];
        switch (formal.how) {
            case Passing::Value:
                pass_value(call, formal, value_of(actuals[k]));
                break;
            case Passing::Planes: {
                const LValue lv = place(actuals[k], Access::Create).unguarded();
                assert(lv.four_state == abi_four_state(formal.type) &&
                       "an out / inout temp is the native slot of its domain");
                assert(lv.has_z == (formal.z != Formal::none) &&
                       "an actual passed by address has the formal's layout (mark_never_z)");
                first = lv_mm_ptr(lv);
                if (formal.z != Formal::none) {
                    call.argv[formal.z] = lv_z_ptr(lv);
                }
                break;
            }
            case Passing::Storage: {
                const Guarded lv = place(actuals[k], arg_access(formal.dir));
                first            = agg_arg_ptr(lv, formal.type, formal.dir);
                assert((formal.dir == ArgDir::In || lv.epoch_chain.empty()) &&
                       "an aggregate output actual is a caller temp, not a place in a container's payload");
                break;
            }
            case Passing::String:
                // The temporary of an output is a frame local or a signal, so its address
                // survives the suspends of a task.
                first = formal.dir == ArgDir::In ? str_of(actuals[k])
                                                 : lv_string_ptr(place(actuals[k], Access::Create), StringUse::Place);
                break;
            case Passing::Container: {
                const Guarded lv = place(actuals[k], arg_access(formal.dir));
                first            = container_ptr(lv, formal.type, HandleUse::Place);
                if (formal.dir != ArgDir::In) {
                    assert(lv.epoch_chain.empty() && "a container output actual is not inside a container's payload");
                    container_written(lv);
                }
                break;
            }
            case Passing::Ref: {
                const Guarded lv = place(actuals[k], Access::Create);
                // The callee's own barrier logs stores through ref formals via emit_gc_note_ref_store.
                const RefActual actual  = ref_actual_arg(lv, formal.type);
                first                   = actual.slot;
                call.argv[formal.chain] = ref_witness_chain(actual);
                if (formal.bound != Formal::none) {
                    call.argv[formal.bound] = queue_bound_of(lv);
                }
                if (pass_wake(call, formal, lv)) {
                    break;
                }
                if (is_handle_type(formal.type)) {
                    container_written(lv);
                } else {
                    call.written.emplace_back(lv, service_snapshot(lv));
                }
                break;
            }
        }
    }
}

llvm::CallInst* BodyEmitter::emit_call(CallArgs& call, llvm::Value* callee, llvm::Value* record) {
    call.argv[call.sig.record] = record;
    assert(std::ranges::none_of(call.argv, [](const llvm::Value* v) { return v == nullptr; }) &&
           "a call passes every parameter");
    return b_.CreateCall(design_.function_ty(call.sig), callee, call.argv);
}

Plane BodyEmitter::call_result(const Signature& sig, llvm::Value* returned) {
    const ValueType t      = value_type_of(mod_.pool, sig.return_type);
    const Plane     planes = has_z_word(sig.return_type)
                               ? Plane{ b_.CreateExtractValue(returned, { 0 }), b_.CreateExtractValue(returned, { 1 }) }
                             : t.four_state ? Plane{ returned, zero(t.width) }
                                            : two_val(returned);
    return t.is_real ? real_plane(planes_to_real(planes, t.width)) : planes;
}

void BodyEmitter::service_call(const CallArgs& call) {
    for (const auto& [lv, snapshot] : call.written) {
        service_after_write(lv, snapshot);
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
            internal_error("internal: DPI vec / open array has no by-value C type");
    }
    internal_error("internal: unknown DPI C type");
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

llvm::FunctionType* DesignEmitter::function_ty(const Signature& sig) {
    auto* const              ptr = raw_ptr_ty();
    std::vector<llvm::Type*> params;
    params.reserve(sig.params.size());
    for (const uint32_t bits : sig.params) {
        params.push_back(bits == Signature::address ? ptr : static_cast<llvm::Type*>(int_ty(bits)));
    }
    // A task returns its coroutine.
    llvm::Type* const result = sig.caller != Signature::none   ? ptr
                               : sig.result != Signature::none ? b_.getVoidTy()
                                                               : fn_return_ty(sig.return_type);
    return llvm::FunctionType::get(result, params, false);
}

llvm::Function* DesignEmitter::declare_function(FunctionId id) {
    const Function& f = mod_.function(id);
    if (f.is_dpi) {
        return declare_dpi_import(id);
    }
    const Signature& sig = signature(id);
    auto* const      fn =
      llvm::Function::Create(function_ty(sig),
                             f.is_task ? llvm::Function::ExternalLinkage : llvm::Function::InternalLinkage,
                             subroutine_symbol(f, f.is_task ? ".task." : ".fn."),
                             env_->llmod);
    if (f.is_task) {
        fn->setPresplitCoroutine();
    }
    fn->addParamAttr(sig.record, llvm::Attribute::NoAlias);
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
        const Instance& inst = design_.tree_[own_anchor_];
        const auto      it   = inst.fn_extern_at.find(static_cast<uint32_t>(fid));
        if (it != inst.fn_extern_at.end()) {
            LoweredBody& body = design_.recording();
            assert(body.anchor == own_anchor_ && "the imports are the instance's of the body");
            body.fbinds.resize(inst.decl.fn_externs.size(), 0);
            body.fbinds[it->second] = 1;
            return own_field(RecordPart::FunctionRecord, it->second);
        }
    }
    return design_.ensure_ctx(callee);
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
        args[design_.signature(fid).record] = design_.ensure_ctx(anchor);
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
            ensure_ctx(anchor);
        }
    }
}

void BodyEmitter::build_frame_layout(const Function& f) {
    const size_t n = f.local_types.size();
    frame_slots_.assign(n, FrameSlot{});
    ref_ptr_.assign(n, RefBinding{});
    // A field for each local, so that a local's number is its field's. Nothing uses a ref
    // formal's: local_lvalue rebases onto the passed pointer.
    StorageStruct frame;
    for (uint32_t i = 0; i < n; ++i) {
        const Layout      lay        = mod_.pool.layout(f.local_types[i]);
        llvm::Type* const storage_ty = design_.agg_storage_ty(f.local_types[i]);
        frame.add(storage_.extent(f.local_types[i]), storage_ty);
        frame_slots_[i].ir_type    = f.local_types[i];
        frame_slots_[i].width      = lay.width == 0 ? 1 : lay.width;
        frame_slots_[i].four_state = lay.domain == Domain::Four;
        frame_slots_[i].is_ref     = i < f.arg_dirs.size() && f.arg_dirs[i] == ArgDir::Ref;
        if (needs_agg_storage(f.local_types[i]) || is_agg_abi(f.local_types[i])) {
            frame_slots_[i].is_agg     = true;
            frame_slots_[i].storage_ty = storage_ty;
            continue;
        }
        // init_frame and deinit_body_strings skip is_ref locals.
        if (is_string_type(f.local_types[i])) {
            frame_slots_[i].is_string = true;
            frame_slots_[i].slot_ty   = str_slot_ty();
            continue;
        }
        // init_frame and deinit_body_strings skip is_ref locals.
        if (is_handle_type(f.local_types[i])) {
            frame_slots_[i].is_dynarr   = is_dynarr_type(f.local_types[i]);
            frame_slots_[i].is_queue    = is_queue_type(f.local_types[i]);
            frame_slots_[i].is_assoc    = is_assoc_type(f.local_types[i]);
            frame_slots_[i].handle_type = f.local_types[i];
            frame_slots_[i].slot_ty     = handle_slot_ty(f.local_types[i]);
            continue;
        }
        frame_slots_[i].slot_ty = llvm::cast<llvm::StructType>(storage_ty);
        frame_slots_[i].has_z   = lay.may_z;
    }
    frame_ty_ = storage_struct(std::move(frame), design_.subroutine_base(f) + ".fn." + f.name + ".frame");
}

// 4-state locals power up X, 2-state 0.
void BodyEmitter::init_frame() {
    for (uint32_t i = 0; i < frame_slots_.size(); ++i) {
        const FrameSlot& s    = frame_slots_[i];
        // A ref formal's field is dead (accesses redirect to the actual); no init.
        if (s.is_ref) {
            continue;
        }
        llvm::Value*     slot = frame_field(i);
        if (s.is_agg) {
            // Zero the slot first because frames are allocas, not zeroinitialized globals (LRM 6.21, Table 6-7).
            const Extent extent = storage_.extent(s.ir_type);
            b_.CreateMemSet(slot, b_.getInt8(0), extent.bytes, llvm::Align(extent.align));
            std::vector<llvm::Value*> path;
            emit_agg_init(s.ir_type, slot, path, s.storage_ty);
            // Paired with Remove in deinit_body_strings.
            emit_gc_container_roots(GcRootOp::Add, s.ir_type, slot);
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
            emit_gc_container_roots(GcRootOp::Add, s.ir_type, slot);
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
                visit(frame_field(i));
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
            llvm::Value* slot = frame_field(i);
            emit_gc_container_roots(GcRootOp::Remove, frame_slots_[i].ir_type, slot);
            emit_handle_delete(slot, frame_slots_[i].handle_type);
        } else if (frame_slots_[i].is_agg && has_heap_leaf(frame_slots_[i].ir_type)) {
            // Unregister every container leaf before emit_agg_deinit frees it.
            llvm::Value* slot = frame_field(i);
            emit_gc_container_roots(GcRootOp::Remove, frame_slots_[i].ir_type, slot);
            std::vector<llvm::Value*> path;
            emit_agg_deinit(frame_slots_[i].ir_type, slot, path, frame_slots_[i].storage_ty);
        }
    }
    for (const auto& [temp, type] : member_.dynarr_temps) {
        emit_gc_container_roots(GcRootOp::Remove, type, temp);
        emit_handle_delete(temp, type);
    }
    for (const auto& [temp, type] : member_.agg_elem_temps) {
        if (is_handle_type(type)) {
            emit_gc_container_roots(GcRootOp::Remove, type, temp);
            emit_handle_delete(temp, type);
            continue;
        }
        if (!has_heap_leaf(type)) {
            continue;
        }
        emit_gc_container_roots(GcRootOp::Remove, type, temp);
        std::vector<llvm::Value*> path;
        emit_agg_deinit(type, temp, path, design_.agg_storage_ty(type));
    }
}

void BodyEmitter::begin_subroutine(FunctionId id) {
    const Function& f = mod_.function(id);
    cur_fn_           = &f;
    sig_              = &design_.signature(id);
    own_anchor_       = design_.subroutine_anchor(f);
    cur_sub_ordinal_  = design_.tree_.function_home(id).ordinal;
    // LRM 24.3.1.
    in_reactive_home_fn_ = design_.queries_->is_reactive_home_fn(id);
    cur_program_inst_    = design_.program_exit_owner_of(id);
    // Take the home from the calling thread when reached from both reactive and ordinary
    // code (LRM 24.3.1), or when an `expect` can move it mid-body (LRM 16.17).
    body_home_is_runtime_ = design_.queries_->is_shared_home_fn(id) || design_.queries_->ir_has_expect_wait(f.ir);
    build_frame_layout(f);

    fn_ = design_.fn_decls_[static_cast<uint32_t>(id)];
    begin_member(f.ir);
    member_.caller          = f.names_caller ? f.caller_kind : CallerKind::Allowed;
    member_.checks_schedule = f.checks_schedule;

    llvm::Argument* const record = fn_->getArg(sig_->record);
    if (own_anchor_ != SignalSlot::no_anchor) {
        record->setName("ctx");
        own_ctx_ = record;
        state_   = design_.sym(design_.state_global_);
    } else {
        record->setName("state");
        state_ = record;
    }
    rng_slot_ = fn_->getArg(sig_->rng);
    rng_slot_->setName("rng");
    fn_->getArg(sig_->process)->setName("proc");
    fn_->getArg(sig_->home)->setName("home");
    // Spilled to the frame of a coroutine by home_ptr, so that it survives every suspend.
    if (design_.queries_->design_uses_home_arg()) {
        home_arg_ = fn_->getArg(sig_->home);
    }
}

void BodyEmitter::open_frame() {
    // Bind ref formals before build_str_temps so concat forwarding uses the passed pointer.
    bind_ref_formals();
    init_frame();
    emit_agg_copyin();
    build_str_temps();
    build_dynarr_temps();
    build_agg_elem_temps();
    emit_copyin();
}

// Lower a function body. Every exit goes through one epilogue: `fn.copyout` copies
// output / inout formals back (LRM 13.5) and falls into `fn.teardown`.
void BodyEmitter::lower_function(FunctionId id) {
    const Function& f = mod_.function(id);
    if (f.is_dpi) {
        return;
    }
    fn_exit_.emplace();
    begin_subroutine(id);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn_));
    if (design_.design_uses_process_) {
        pcb_ = fn_->getArg(sig_->process);
    }
    wheel_ = design_.sched_state_.wheel_gv != nullptr ? design_.sym(design_.sched_state_.wheel_gv) : nullptr;

    frame_                = entry_alloca(frame_ty_, "frame");
    fn_exit_->result      = fn_->getReturnType()->isVoidTy() ? nullptr : entry_alloca(fn_->getReturnType(), "result");
    fn_exit_->copyout_bb  = llvm::BasicBlock::Create(ctx_, "fn.copyout");
    fn_exit_->teardown_bb = llvm::BasicBlock::Create(ctx_, "fn.teardown");
    open_frame();

    lower_region(ir_->root());
    if (!b_.GetInsertBlock()->hasTerminator()) {
        if (fn_exit_->result != nullptr) {
            b_.CreateStore(llvm::Constant::getNullValue(fn_->getReturnType()), fn_exit_->result);
        }
        b_.CreateBr(fn_exit_->copyout_bb);
    }

    fn_exit_->copyout_bb->insertInto(fn_);
    b_.SetInsertPoint(fn_exit_->copyout_bb);
    emit_copyout();
    b_.CreateBr(fn_exit_->teardown_bb);
    fn_exit_->teardown_bb->insertInto(fn_);
    b_.SetInsertPoint(fn_exit_->teardown_bb);
    deinit_body_strings();
    // Every way out of the function ends here, a $finish, kill or disable included.
    if (fn_exit_->rand_session != nullptr) {
        llvm::Value* const session = b_.CreateLoad(b_.getInt64Ty(), fn_exit_->rand_session);
        auto* const        end     = llvm::BasicBlock::Create(ctx_, "rand.end", fn_);
        auto* const        done    = llvm::BasicBlock::Create(ctx_, "rand.done", fn_);
        b_.CreateCondBr(b_.CreateICmpNE(session, b_.getInt64(0)), end, done);
        b_.SetInsertPoint(end);
        b_.CreateCall(RUNTIME_FN(rt_rand_end), { session });
        b_.CreateBr(done);
        b_.SetInsertPoint(done);
    }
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
void BodyEmitter::emit_agg_copyin() {
    for (uint32_t k = 0; k < sig_->formals.size(); ++k) {
        const Formal& formal = sig_->formals[k];
        if (formal.how == Passing::Storage && formal.dir != ArgDir::Out) {
            emit_agg_storage_copy(frame_field(k), fn_->getArg(formal.first), formal.type);
        }
    }
}

void BodyEmitter::lower_task(FunctionId id) {
    const Function& f = mod_.function(id);
    coro_.emplace();
    begin_subroutine(id);
    auto* const ptr_ty = raw_ptr_ty();
    wheel_             = fn_->getArg(sig_->wheel);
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
    const DesignQueries::BodyRun run = design_.queries_->body_run(id);
    // LRM 16.4.2. Read in the ramp while the caller is running; republish after each park. A
    // runtime-ramped body publishes null, so that it never inherits a stale generation.
    if (decls_.gen_gv != nullptr && design_.fn_needs_gen(id)) {
        gen_slot_ = entry_alloca(raw_ptr_ty(), "gen");
        llvm::Value* init;
        if (f.is_fork_child && design_.facts_.fn_report[static_cast<uint32_t>(id)] != 0) {
            init           = b_.CreateCall(RUNTIME_FN(rt_gen_cell_alloc), {});
            owns_gen_cell_ = true;
        } else if (run != DesignQueries::BodyRun::Called) {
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
    if (design_.queries_->fn_owns_rng(id)) {
        llvm::Value* seed = emit_xoshiro_next(rng_slot_);
        rng_slot_         = entry_alloca(llvm::ArrayType::get(b_.getInt64Ty(), 4), "urng");
        b_.CreateCall(RUNTIME_FN(rt_urandom_seed), { rng_slot_, seed });
    }
    // Process control (LRM 9.7). A fork child takes a pooled control block linked
    // as a child of the spawning thread, and a $strobe or $monitor body one with no
    // parent: it runs in Postponed, where the thread that scheduled it may have
    // ended, and $monitor has none. A plain task carries the caller's block (LRM 13.3). So
    // does an assertion action block, and the block it gets is that of the property's process,
    // which has finished by the time the action runs (#623).
    const bool postponed   = run == DesignQueries::BodyRun::Postponed;
    const bool own_process = f.is_fork_child || postponed;
    if (design_.design_uses_process_) {
        llvm::Value* caller = fn_->getArg(sig_->process);
        if (postponed) {
            caller = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
            // The block names the body's generator, so it cannot be the caller's, which may
            // not outlive the ramp. A body that draws has its own already.
            if (!design_.queries_->fn_owns_rng(id)) {
                auto* const state = llvm::ArrayType::get(b_.getInt64Ty(), 4);
                llvm::Value* copy = entry_alloca(state, "urng");
                b_.CreateStore(b_.CreateLoad(state, rng_slot_), copy);
                rng_slot_ = copy;
            }
        }
        pcb_ = own_process ? b_.CreateCall(RUNTIME_FN(rt_proc_alloc), { caller }) : caller;
        if (own_process) {
            emit_proc_publish_rng();
        }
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
    open_frame();
    // LRM 9.6.2.
    if (f.disable_target != kNoDisableTarget) {
        emit_disable_link(f.disable_target, coro().disable_node, nullptr, f.is_fork_child);
    }
    emit_pcb_acts_link();
    // A fork child or a runtime-ramped body is its own thread: publish its generation.
    if (gen_slot_ != nullptr && run != DesignQueries::BodyRun::Called) {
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
    if (f.is_fork_child) {
        emit_kill_check();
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
            llvm::Value* ctlp = pcb_field<&rt_proc::ctl>(pcb_);
            llvm::Value* flag = b_.CreateSelect(
              b_.CreateICmpNE(aborted, b_.getInt32(0)), b_.getInt32(RT_PROC_DISABLED_TASK), b_.getInt32(0));
            b_.CreateStore(b_.CreateOr(b_.CreateAnd(b_.CreateLoad(b_.getInt32Ty(), ctlp),
                                                    b_.getInt32(~uint32_t{ RT_PROC_DISABLED_TASK })),
                                       flag),
                           ctlp);
        }
        b_.CreateCondBr(b_.CreateICmpNE(aborted, b_.getInt32(0)), skip, copy);
        b_.SetInsertPoint(copy);
        emit_copyout();
        b_.CreateBr(skip);
        b_.SetInsertPoint(skip);
    } else {
        emit_copyout();
    }
    deinit_body_strings(); // string locals + temps die with the call
    // Off the thread's activation stack before the frame goes away: a `kill`
    // walking it must never reach a dead frame.
    emit_pcb_acts_unlink();
    emit_fork_record_abandon();
    if (f.is_fork_child) {
        // A fork child is a thread (LRM 9.7): publish FINISHED, wake `await`ers and a
        // parent in `wait fork`. A `disable`-ended one is KILLED.
        emit_proc_disable_kill();
    }
    if (own_process) {
        emit_proc_complete();
    }
    llvm::Value* rec    = fn_->getArg(sig_->caller);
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
        if (llvm::BasicBlock* skip = emit_unless_finishing(); skip != nullptr) {
            llvm::IRBuilderBase::InsertPointGuard guard(b_);
            b_.SetInsertPoint(skip);
            b_.CreateBr(after);
        }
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
void BodyEmitter::bind_ref_formals() {
    for (uint32_t k = 0; k < sig_->formals.size(); ++k) {
        const Formal& formal = sig_->formals[k];
        if (formal.how != Passing::Ref) {
            continue;
        }
        RefBinding& ref = ref_ptr_[k];
        ref.slot        = fn_->getArg(formal.first);
        ref.chain       = fn_->getArg(formal.chain);
        if (formal.bound != Formal::none) {
            ref.bound = fn_->getArg(formal.bound);
        }
        if (formal.wake != Formal::none) {
            ref.wake_fn  = fn_->getArg(formal.wake);
            ref.wake_ctx = fn_->getArg(formal.wake + 1);
        }
        // `formal` names the binding in a staleness report. It is a property of
        // the CALLEE, so it is held here rather than shipped per call.
        ref.formal = cur_fn_->name + " argument " + std::to_string(k + 1);
    }
}

// The value a scalar input formal is passed.
Plane BodyEmitter::formal_plane(uint32_t k) {
    const Formal& formal = sig_->formals[k];
    llvm::Value*  mm     = fn_->getArg(formal.first);
    if (!abi_four_state(formal.type)) {
        return two_val(mm);
    }
    return { mm,
             formal.z != Formal::none ? static_cast<llvm::Value*>(fn_->getArg(formal.z))
                                      : zero(width_of(formal.type)) };
}

void BodyEmitter::emit_copyin() {
    for (uint32_t k = 0; k < sig_->formals.size(); ++k) {
        const Formal& formal = sig_->formals[k];
        if (formal.dir == ArgDir::Out) {
            continue;
        }
        switch (formal.how) {
            case Passing::Ref:
            case Passing::Storage: // emit_agg_copyin
                break;
            case Passing::Container:
                // A bounded formal truncates what the actual holds. No call site is in
                // scope in a prologue, so the report points at the subroutine.
                emit_handle_assign(frame_field(k),
                                   fn_->getArg(formal.first),
                                   formal.type,
                                   resolve_ ? resolve_(cur_fn_->span) : SourceText{ .where = "<unknown>" },
                                   cur_fn_->name + " argument " + std::to_string(k + 1));
                break;
            case Passing::String:
                b_.CreateCall(RUNTIME_FN(rt_string_assign),
                              { frame_field(k),
                                fn_->getArg(formal.first),
                                alloc_site_global(SourceText{ .where = "<unknown>" }, "string") });
                break;
            case Passing::Value:
                lower_store(local_lvalue(k), formal_plane(k));
                break;
            case Passing::Planes: {
                const uint32_t w = width_of(formal.type);
                if (!abi_four_state(formal.type)) {
                    lower_store(local_lvalue(k), two_val(b_.CreateLoad(int_ty(w), fn_->getArg(formal.first))));
                    break;
                }
                llvm::Value* mm = b_.CreateLoad(int_ty(2 * w), fn_->getArg(formal.first));
                llvm::Value* z  = formal.z != Formal::none
                                    ? static_cast<llvm::Value*>(b_.CreateLoad(int_ty(w), fn_->getArg(formal.z)))
                                    : zero(w);
                lower_store(local_lvalue(k), Plane{ mm, z });
                break;
            }
        }
    }
}

// LRM 13.5.
void BodyEmitter::emit_copyout() {
    for (uint32_t k = 0; k < sig_->formals.size(); ++k) {
        const Formal& formal = sig_->formals[k];
        // A ref formal is the actual itself.
        if (formal.dir == ArgDir::In || formal.dir == ArgDir::Ref) {
            continue;
        }
        llvm::Value* const out = fn_->getArg(formal.first);
        // The actual may be a class property or design state, which the caller
        // cannot have remembered for a store that happens now.
        const auto note = [&] {
            if (design_.queries_->reaches_class_handle(formal.type)) {
                emit_gc_note_ref_store(out, nullptr, storage_.extent(formal.type).bytes);
            }
        };
        switch (formal.how) {
            case Passing::Storage:
                note();
                emit_agg_storage_copy(out, frame_field(k), formal.type);
                break;
            case Passing::Container:
                note();
                emit_handle_assign(out, frame_field(k), formal.type);
                break;
            case Passing::String:
                // Safe to move instead of copy because copy-out immediately precedes deinit_body_strings.
                b_.CreateCall(RUNTIME_FN(rt_string_move), { out, frame_field(k) });
                break;
            case Passing::Planes: {
                const Plane v = lower_load(local_lvalue(k));
                note();
                b_.CreateStore(v.mm, out);
                if (formal.z != Formal::none) {
                    b_.CreateStore(v.z, fn_->getArg(formal.z));
                }
                break;
            }
            case Passing::Value:
            case Passing::Ref:
                llvm_unreachable("an output is passed by address");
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
    if (sig_->result != Signature::none) {
        llvm::Value* const out = fn_->getArg(sig_->result);
        if (sig_->returns == Passing::String) {
            // The value may be one of the body's strings, which the epilogue releases.
            b_.CreateCall(RUNTIME_FN(rt_string_assign),
                          { out, str_of(value), alloc_site_global(loc_text(value), "string") });
        } else if (sig_->returns == Passing::Storage) {
            emit_agg_storage_copy(
              out, agg_read_ptr(place(value, Access::Read), cur_fn_->return_type), cur_fn_->return_type);
        } else {
            // Deep-copy before the epilogue frees body handles.
            emit_handle_assign(out,
                               container_ptr(place(value, Access::Read), cur_fn_->return_type, HandleUse::Read),
                               cur_fn_->return_type,
                               loc_text(value),
                               cur_fn_->name + " result");
        }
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
        emit_stop_check(design_.queries_->call_stops(*ir_, i));
        return;
    }
    llvm::Function* cf = design_.sym(design_.fn_decls_[static_cast<uint32_t>(ci.func)]);
    lower_call_common(i, ci.func, cf, callee_record(ci.func), ci.args);
    emit_stop_check(design_.queries_->call_stops(*ir_, i));
}

// Lower a virtual method call (LRM 8.20). The null guard matches LRM 8.4.
llvm::Value* BodyEmitter::load_vtable_callee(const VirtualCallInfo& vci, Index at) {
    const std::span<const Index> args   = ir_->region(vci.args);
    llvm::Value*                 handle = must_of(args[0]);
    emit_null_handle_check(handle, at);
    llvm::Value* body = b_.CreateIntToPtr(handle, raw_ptr_ty());
    // The vptr is the first word of every object, so a receiver of any class needs no layout.
    llvm::Value* vptr = b_.CreateLoad(
      raw_ptr_ty(),
      vci.iface_index == kAnyClass ? body : b_.CreateStructGEP(design_.members_ty(vci.class_ref), body, 0));
    if (vci.via_iface()) {
        // LRM 8.26. The interface method table sits at a constant negative offset from the vptr.
        const int64_t off = desc_field_vptr_offset(/*field=*/0) +
                            static_cast<int64_t>(vci.iface_index) * 8;
        llvm::Value* entry = b_.CreateGEP(b_.getInt8Ty(), vptr, b_.getInt64(off));
        return b_.CreateLoad(raw_ptr_ty(), entry);
    }
    llvm::Value* slot = b_.CreateGEP(raw_ptr_ty(), vptr, { b_.getInt32(vci.slot) });
    return b_.CreateLoad(raw_ptr_ty(), slot);
}

llvm::Value* BodyEmitter::load_iface_method(llvm::Value* record, uint32_t method) {
    const uint32_t anchor = design_.subroutine_anchor(mod_.function(mod_.vif_methods[method].front()));
    const uint32_t field = design_.record_layout(anchor).field(RecordPart::IfaceMethod, design_.method_fields_[method]);
    return b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(design_.record_ty(anchor), record, field));
}

std::pair<llvm::Value*, llvm::Value*> BodyEmitter::dispatched_callee(const VirtualCallInfo& vci, Index at) {
    if (!vci.via_handle()) {
        llvm::Value* const callee = load_vtable_callee(vci, at);
        return { callee, design_.dispatch_record() };
    }
    // LRM 25.9. The handle is the record of the instance, which the body takes as a direct
    // call of it does.
    llvm::Value* const handle = must_of(ir_->region(vci.args)[0]);
    emit_null_handle_check(handle, at, NullKind::Iface);
    llvm::Value* const record = b_.CreateIntToPtr(handle, raw_ptr_ty());

    const std::vector<FunctionId>& targets = mod_.vif_methods[vci.slot];
    const auto                     body    = [&](FunctionId f) { return design_.fn_decls_[static_cast<uint32_t>(f)]; };
    // With no instance the handle is null, and the call is never reached.
    llvm::Function* const first = body(targets.empty() ? vci.func : targets.front());
    // Instances that share their code are called directly.
    if (std::ranges::all_of(targets, [&](FunctionId f) { return body(f) == first; })) {
        return { design_.sym(first), record };
    }
    return { load_iface_method(record, vci.slot), record };
}

void BodyEmitter::lower_virtual_call_inst(Index i) {
    const auto vci = ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra);
    if (vci.via_handle() && !mod_.vif_methods[vci.slot].empty()) {
        const FunctionId first = mod_.vif_methods[vci.slot].front();
        const Function&  f     = mod_.function(first);
        if (f.is_dpi) {
            // One C function serves every instance; only a context import is told which.
            llvm::Value* const handle = must_of(ir_->region(vci.args)[0]);
            emit_null_handle_check(handle, i, NullKind::Iface);
            llvm::Value* const scope =
              f.dpi_context ? b_.CreatePtrToInt(load_iface_method(b_.CreateIntToPtr(handle, raw_ptr_ty()), vci.slot),
                                                b_.getInt32Ty())
                            : nullptr;
            lower_dpi_call(i, CallInfo{ first, vci.actuals() }, f, scope);
            emit_stop_check(design_.queries_->call_stops(*ir_, i));
            return;
        }
    }
    // Every body it can run has the signature of vci.func.
    const auto [callee, record] = dispatched_callee(vci, i);
    lower_call_common(i, vci.func, callee, record, vci.actuals());
    emit_stop_check(design_.queries_->call_stops(*ir_, i));
}

void BodyEmitter::lower_call_common(Index        i,
                                    FunctionId   id,
                                    llvm::Value* callee,
                                    llvm::Value* record,
                                    ExtraSlice   actuals) {
    const Signature& sig  = design_.signature(id);
    CallArgs         call = begin_call(sig, this_caller());
    pass_actuals(call, mod_.function(id).name, ir_->region(actuals));
    if (sig.result != Signature::none) {
        llvm::Value*& out = call.argv[sig.result];
        if (sig.returns == Passing::String) {
            out = str_of(i);
        } else {
            LValue lv{};
            lv.type = sig.return_type;
            if (sig.returns == Passing::Storage) {
                // Managed-leaf results use a body-lifetime buffer so leaves are constructed and released at exit.
                lv.root_ty = design_.agg_storage_ty(sig.return_type);
                lv.base    = member_.agg_elem_rets[static_cast<uint32_t>(i)];
                lv.is_agg  = true;
                if (lv.base == nullptr) {
                    lv.base = entry_alloca(lv.root_ty, "call.agg.ret");
                }
            } else {
                lv.base    = member_.dynarr_rets[static_cast<uint32_t>(i)];
                lv.slot_ty = handle_slot_ty(sig.return_type);
            }
            out = lv.base;
            set_lvalue(i, lv);
        }
    }
    llvm::Value* const returned = emit_call(call, callee, record);
    service_call(call);
    if (sig.returns == Passing::Value) {
        set_value(i, call_result(sig, returned));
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
    const auto          vci      = virt ? ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra) : VirtualCallInfo{};
    const FunctionId    fid      = virt ? vci.func : ir_->extra_data<TaskCallInfo>(ir_->payload(i).extra).func;
    const ExtraSlice    argslice = virt ? vci.actuals() : ir_->extra_data<TaskCallInfo>(ir_->payload(i).extra).args;
    const Function&     tf       = mod_.function(fid);
    llvm::Value*        cf       = nullptr;
    llvm::Value*        owner    = nullptr;
    if (virt) {
        std::tie(cf, owner) = dispatched_callee(vci, i);
    } else {
        cf = design_.sym(design_.fn_decls_[static_cast<uint32_t>(fid)]);
    }
    auto*           ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto*           null   = llvm::ConstantPointerNull::get(ptr_ty);

    // Reset the record so a synchronous task reads a null parent (no enqueue).
    llvm::Value* record = record_slot();
    b_.CreateStore(null, record);

    const std::span<const Index> args = ir_->region(argslice);
    // TODO: a task writing a ref signal across #delay wakes waiters only once at completion.
    if (!virt) {
        owner = callee_record(fid);
    }
    CallArgs call = begin_call(design_.signature(fid), this_caller(), record);
    pass_actuals(call, tf.name, args);

    // The callee may store a handle into this frame while this coroutine is parked in the call.
    const bool opens_frame = coro().gc_frame_node != nullptr && task_call_opens_frame(tf, args);

    llvm::Value* task_hdl = emit_call(call, cf, owner);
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
    service_call(call);
    // A `kill` is polled after every instruction that parks, this one included.
    if (design_.queries_->call_stops(*ir_, i).finish) {
        emit_finish_check();
    }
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
        // FmtArg::unwatched (signs bit 1) becomes rt_arg flags bit 3.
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
