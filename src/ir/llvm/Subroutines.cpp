// Process groups, functions and tasks: frames, arguments and calls.

#include "ir/llvm/Backend.h"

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
llvm::Function* Backend::lower_group(const std::vector<uint32_t>& members) {
    const auto     all        = mod_.processes();
    const uint32_t proc_index = members.front();
    const Process& proc       = all[proc_index];
    ir_                       = &proc.ir;
    cur_inst_                 = Index{ 0 };
    frame_slots_.clear(); // a process has no frame; deinit sees only temps
    const auto first_block = static_cast<uint32_t>(block_commits_.size());

    // A group of an instance addresses everything of that instance through its
    // record. A coroutine group's flag is its own wake word, in the slot at the
    // record's wake base plus the def-local ordinal (materialize_group_ctx) --
    // while a thunk row touches no flag but the wake word it is handed. An
    // unscoped group has no record and keeps the folded constant.
    const uint32_t g_ = group_of_[proc_index];
    own_anchor_       = group_unit_anchor_[g_];
    own_ctx_          = nullptr;
    if (own_anchor_ != SignalSlot::no_anchor) {
        own_ordinal_ = proc_sched_ord_[proc_index];
    }
    sched_ptr_ = own_anchor_ != SignalSlot::no_anchor ? nullptr : sched_flag_ptr(proc_index);

    // Deferred immediate assertion (LRM 16.4): a group carrying one gets a
    // per-process generation counter, bumped at each activation, that tags
    // its queued reports so a superseded activation's reports are dropped at
    // maturation (the flush of LRM 16.4.2). The counter of a group of an
    // instance is a field of the instance's record (defer_gen_ptr_for), so the
    // group is the same code in every instance of its unit.
    cur_defer_group_ = -1;
    if (std::any_of(members.begin(), members.end(),
                    [&](uint32_t m) { return facts_.processes[m].gen_counter; })) {
        cur_defer_group_ = static_cast<int32_t>(g_);
    }
    gen_slot_ = nullptr;
    // An activation start is a flush point of the group's reports (LRM 16.4.2), and the
    // group is the running thread from here until it parks, so it publishes its counter.
    const auto begin_activation = [&] {
        emit_defer_gen_bump();
        if (decls_.gen_gv != nullptr && cur_defer_group_ >= 0) {
            store_gen(defer_gen_ptr());
        }
    };

    // Same-eligibility NBA prep: the function's block registrations pass
    // (instance block base + function-local ordinal) instead of the absolute
    // block id — identical value (a function's blocks are id-contiguous by
    // construction: block_register only runs while it lowers), in the
    // def-relative form shared code needs. Main stores the base into the
    // instance record after lowering, once the ids are known (ctx_blk_fills_).
    group_first_block_ = -1;

    const uint32_t ua   = group_unit_anchor_[g_];
    std::string    name = ua != SignalSlot::no_anchor
                            ? unit_symbol(anchors_[ua]) + ".p" + std::to_string(proc_sched_ord_[proc_index])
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

    const auto select_member = [&](uint32_t m) {
        ir_             = &all[m].ir;
        cur_inst_       = Index{ 0 };
        cur_proc_scope_ = all[m].scope;
        const size_t n = ir_->inst_count();
        values_.assign(n, Plane{});
        lvals_.assign(n, std::optional<Guarded>{});
        types_ = value_types(mod_, *ir_);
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

    // A simple always-with-sensitivity group lowers to a plain function (thunk)
    // rather than a coroutine: it carries no state across activations.

    // A thunk group is not a thread: proc_arg passes null. Reset pcb_ here, ahead of
    // both thunk paths, because they return before the coroutine path's reset. A leftover
    // value from a previous lowering would name the wrong thread's block.
    pcb_ = nullptr;
    const auto reset_thunk_state = [&] {
        awaiter_       = nullptr;
        record_        = nullptr;
        fork_record_   = nullptr;
        fork_live_     = nullptr;
        disable_node_  = nullptr;
        fork_disable_nodes_.clear();
        spawn_sched_   = nullptr;
        block_nodes_.clear();
        event_wait_nodes_.clear();
        sync_nodes_.clear();
        cur_is_task_   = false;
        silent_stores_ = false;
        hdl_           = nullptr;
    };
    if (thunk_group_[g_]) {
        auto* ptr_ty = llvm::PointerType::getUnqual(ctx_);
        auto* fnty   = llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty, ptr_ty }, false);
        fn_ = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, name, env_->llmod);
        fn_->getArg(0)->setName("ctx");
        wheel_ = fn_->getArg(1);
        wheel_->setName("wheel");
        if (own_anchor_ != SignalSlot::no_anchor) {
            fn_->addParamAttr(0, llvm::Attribute::NoAlias);
        }
        reset_thunk_state();
        b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn_));
        // The state callees take is root's. A thunk cannot draw, so the RNG pointer
        // is never dereferenced.
        state_     = sym(state_global_);
        rng_slot_  = sym(rng_global_);
        own_ctx_   = own_anchor_ != SignalSlot::no_anchor ? fn_->getArg(0) : nullptr;
        sched_ptr_ = nullptr;
        begin_activation();
        emit_group_count(g_);
        local_alloca_.clear();
        if (group_comb_[g_]) {
            for (const uint32_t m : members) {
                for (const Signal s : facts_.processes[m].body.writes) {
                    const auto si = static_cast<uint32_t>(s);
                    if (local_net_[si] == 0 || local_alloca_.contains(si)) {
                        continue;
                    }
                    if (signal_has_waiters(s) || port_of(slots_[si]) != nullptr) {
                        throw BackendError{ "internal: local net '" + mod_.signal(s).name +
                                            "' has a waiter or a port" };
                    }
                    local_alloca_[si] = b_.CreateAlloca(slots_[si].storage_ty, nullptr, "net");
                }
            }
        }
        open_group_triggers(members);
        for (size_t i = 0; i < members.size(); ++i) {
            run_member(members[i], [&] {
                select_member(members[i]);
                str_vals_.assign(ir_->inst_count(), nullptr);
                build_str_temps();
                build_dynarr_temps();
                build_agg_elem_temps();
                lower_member_body(members[i]);
                deinit_body_strings();
            });
        }
        close_group_triggers();
        local_alloca_.clear();
        b_.CreateRetVoid();
        annotate_signal_scope(*fn_, own_ctx_);
        own_ctx_   = nullptr;
        sched_ptr_ = nullptr;
        emit_block_commits(first_block, fn_);
        return fn_;
    }

    // A process lowers to a switched-resume LLVM coroutine. The ramp runs the body
    // until the first #delay (or to completion) and returns the handle.
    auto* ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto* fnty   = llvm::FunctionType::get(ptr_ty, { ptr_ty, ptr_ty }, false);
    fn_          = llvm::Function::Create(fnty, llvm::Function::ExternalLinkage, name, env_->llmod);
    fn_->setPresplitCoroutine();
    // The ramp of a group of an instance takes the record of the instance it
    // runs for (ramp_arg), like a thunk row, so one ramp serves every instance of
    // its unit; any other group takes the root state pointer.
    if (own_anchor_ != SignalSlot::no_anchor) {
        own_ctx_ = fn_->getArg(0);
        own_ctx_->setName("ctx");
        state_ = sym(state_global_);
    } else {
        state_ = fn_->getArg(0);
        state_->setName("state");
    }
    wheel_ = fn_->getArg(1);
    wheel_->setName("wheel");
    // The state pointer is the sole module memory a root process touches; noalias
    // lets the allocator rematerialize signal loads instead of spilling them. An
    // instance's ramp reaches its wake word through the record, which wakers
    // write through pointers of their own, so its record cannot claim it.
    if (own_anchor_ == SignalSlot::no_anchor) {
        fn_->addParamAttr(0, llvm::Attribute::NoAlias);
    }
    awaiter_          = nullptr;
    record_           = nullptr;
    fork_record_      = nullptr;
    fork_live_        = nullptr;
    disable_node_     = nullptr;
    fork_disable_nodes_.clear();
    spawn_sched_      = nullptr;
    cur_is_task_      = false;
    // PreInit applies declaration initializers and Preponed captures sampled
    // values; neither is a design-visible write, so neither may wake a
    // process. Everything downstream keys on this rather than on the
    // activation, because the property is "this store generates no event".
    silent_stores_ = proc.activation == Activation::PreInit ||
                     proc.activation == Activation::Preponed;
    // A program block's `initial` (LRM 24.3). Drives the region-restoring
    // resume in emit_suspend and the 24.3 implicit finish below.
    in_program_body_ = proc.activation == Activation::Reactive;
    // A continuous process declared inside a program (LRM 24.3.1): reactive-home
    // but NOT counted for the implicit-finish countdown.
    in_reactive_home_body_ = proc.reactive_home;
    // A process is a thread ROOT: it has no caller to inherit a home from, so
    // its lexical answer above is the whole truth and home_ptr, if one is
    // needed at all, seeds from it. The one thing that can still change it is
    // an `expect` (LRM 16.17), which moves the thread to Reactive for good and
    // so has to be read at each park rather than folded (see home_ptr).
    body_home_is_runtime_ = queries_.ir_has_expect_wait(proc.ir);
    home_ptr_             = nullptr;
    home_arg_             = nullptr;

    auto* none     = llvm::ConstantTokenNone::get(ctx_);
    auto* null     = llvm::ConstantPointerNull::get(ptr_ty);
    auto* entry    = llvm::BasicBlock::Create(ctx_, "entry", fn_);
    auto* alloc_bb = llvm::BasicBlock::Create(ctx_, "coro.alloc", fn_);
    auto* begin_bb = llvm::BasicBlock::Create(ctx_, "coro.begin", fn_);

    b_.SetInsertPoint(entry);
    materialize_group_ctx();
    auto* id   = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_id), { b_.getInt32(0), null, null, null });
    auto* need = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_alloc), { id });
    // Over-allocate by coro.align: CoroSplit lays out fields past coro.size for
    // over-aligned frames unless the allocation covers the slack (LLVM coroutine contract).
    // When the frame is registered, coro.size/align are hoisted to entry for the registry.
    llvm::Value* size  = nullptr;
    llvm::Value* align = nullptr;
    const auto   frame_bytes = [&] {
        size  = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_size, { b_.getInt64Ty() }), {});
        align = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_align, { b_.getInt64Ty() }), {});
    };
    // Register this frame only when it can hold a reference into the collected
    // heap. A fused group's members share one coroutine, so any member that can
    // decides for the whole frame.
    const bool gc_frame = std::ranges::any_of(members, [&](uint32_t m) {
                              return queries_.frame_may_hold_gc_ref(all[m]);
                          });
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
    auto* mem = b_.CreateCall(alloc_fn(), { b_.CreateAdd(size, align) });
    b_.CreateBr(begin_bb);

    b_.SetInsertPoint(begin_bb);
    auto* frame = b_.CreatePHI(ptr_ty, 2);
    frame->addIncoming(null, entry);
    frame->addIncoming(mem, alloc_bb);
    hdl_        = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_begin), { id, frame });
    coro_begin_ = llvm::cast<llvm::Instruction>(hdl_);
    gc_frame_node_ = nullptr;
    if (gc_frame) {
        emit_gc_frame_link(size);
    }
    // String rvalue temporaries live in the coroutine frame, constructed once in
    // the ramp, one per member.
    std::vector<std::vector<llvm::Value*>> member_strs;
    std::vector<std::vector<llvm::Value*>> member_dynarr;
    std::vector<std::vector<llvm::Value*>> member_agg_elem;
    for (const uint32_t m : members) {
        select_member(m); // sizes the type cache build_str_temps consults
        str_vals_.assign(ir_->inst_count(), nullptr);
        build_str_temps();
        build_dynarr_temps();
        build_agg_elem_temps();
        member_strs.push_back(str_vals_);
        member_dynarr.push_back(dynarr_ret_);
        member_agg_elem.push_back(agg_elem_ret_);
    }
    ir_ = &proc.ir;
    cur_inst_ = Index{ 0 };

    // ends the coroutine and returns the handle to whoever resumed it.
    auto* trap_bb     = llvm::BasicBlock::Create(ctx_, "coro.trap", fn_);
    auto* free_bb     = llvm::BasicBlock::Create(ctx_, "coro.free", fn_);
    coro_cleanup_bb_  = llvm::BasicBlock::Create(ctx_, "coro.cleanup", fn_);
    coro_ret_bb_      = llvm::BasicBlock::Create(ctx_, "coro.ret", fn_);
    // Created up front, not at the end of the body, because a cooperative
    // $finish branches here too (lower_finish): the process must reach its
    // FINAL SUSPEND so the resumer's coro.done sees it and destroys the frame
    // once. Branching to coro.cleanup instead would free the frame underneath
    // the drain loop, which then reads it — a use-after-free.
    coro_final_bb_    = llvm::BasicBlock::Create(ctx_, "coro.final", fn_);
    // Where a program `initial` counts itself down and terminates its program's
    // descendant threads (LRM 24.3, emit_program_end). Its own block rather than
    // the fallthrough because an `initial` aborted by `disable` or
    // `process::kill` has "reached its end" for the clause and must count too,
    // so proc_abort_exit sends a program body here instead of straight to
    // coro.final. A $finish still branches straight there (emit_finish_exit) and
    // is deliberately not counted -- it has already ended the simulation.
    program_end_bb_ = in_program_body_ ? llvm::BasicBlock::Create(ctx_, "program.end", fn_) : nullptr;
    cur_program_inst_ = in_program_body_ ? program_inst_of(proc_index) : kNoProgramInst;

    b_.SetInsertPoint(coro_cleanup_bb_);
    if (gc_frame) {
        emit_gc_frame_unlink();
    }
    auto* freed = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_free), { id, hdl_ });
    b_.CreateCondBr(b_.CreateICmpNE(freed, null), free_bb, coro_ret_bb_);

    b_.SetInsertPoint(free_bb);
    b_.CreateCall(free_fn(), { freed });
    b_.CreateBr(coro_ret_bb_);

    b_.SetInsertPoint(coro_ret_bb_);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_end), { hdl_, b_.getFalse(), none });
    b_.CreateRet(hdl_);

    // Initial suspend: the ramp suspends before running the body, returning the handle.
    // "Create a process" and "wake a process" are both a coro.resume.
    b_.SetInsertPoint(begin_bb);
    auto* start_bb = llvm::BasicBlock::Create(ctx_, "coro.start", fn_);
    auto* init     = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { none, b_.getFalse() });
    auto* sw_init  = b_.CreateSwitch(init, coro_ret_bb_, 2);
    sw_init->addCase(b_.getInt8(0), start_bb);
    sw_init->addCase(b_.getInt8(1), coro_cleanup_bb_);

    b_.SetInsertPoint(start_bb);
    // Per-process $urandom state (LRM 18.13): seeded in the ramp, framed by CoroSplit.
    if (rng_procs_[proc_index]) {
        rng_slot_ = b_.CreateAlloca(llvm::ArrayType::get(b_.getInt64Ty(), 4), nullptr, "urng");
        b_.CreateCall(urandom_seed_fn(), { rng_slot_, b_.CreateZExt(proc_index_value(proc_index), b_.getInt64Ty()) });
    } else {
        rng_slot_ = sym(rng_global_);
    }
    // This thread's control block (LRM 9.7): a statically created process has a
    // constant slot in clotho.proc_pcb, whose initializer already holds the
    // starting state, so this costs one GEP and no stores.
    pcb_       = design_uses_process_ ? proc_pcb_slot(proc_index) : nullptr;
    emit_proc_publish_rng();
    acts_node_ = nullptr;
    emit_pcb_acts_link();
    // A program `initial` can be killed by `$exit` (LRM 24.7) before it has run:
    // pcb->acts is linked after the initial suspend, so it has no activation the mark
    // walk can force-wake.
    //
    if (in_program_body_ && pcb_ != nullptr) {
        auto*        live = llvm::BasicBlock::Create(ctx_, "program.initial.live", fn_);
        llvm::Value* ctl  = b_.CreateLoad(b_.getInt32Ty(), pcb_field(pcb_, kPcbCtl));
        b_.CreateCondBr(
          b_.CreateICmpNE(b_.CreateAnd(ctl, b_.getInt32(kProcAbort)), b_.getInt32(0)), program_end_bb_, live);
        b_.SetInsertPoint(live);
    }
    static_sub_body_ = false; // set only while a statically subscribed body lowers, below
    if (subscribed_statically(proc_index)) {
        assert(std::ranges::all_of(members, [&](uint32_t m) { return subscribed_statically(m); }) &&
               "the members of a fused group are all simple_always, so none arms its wake word");
        // An always block with a sensitivity list runs body-first: resumes on a
        // trigger, runs all members, re-arms the flag, then parks again.
        auto* loop_bb = llvm::BasicBlock::Create(ctx_, "always.loop", fn_);
        b_.CreateBr(loop_bb);
        b_.SetInsertPoint(loop_bb);
        begin_activation(); // activation start = flush point
        static_sub_body_ = true;
        open_group_triggers(members);
        for (size_t i = 0; i < members.size(); ++i) {
            run_member(members[i], [&] {
                select_member(members[i]);
                str_vals_     = member_strs[i];
                dynarr_ret_   = member_dynarr[i];
                agg_elem_ret_ = member_agg_elem[i];
                lower_region(ir_->root()); // member body (per trigger)
            });
        }
        close_group_triggers();
        static_sub_body_ = false;
        b_.CreateStore(b_.getInt64(0), sched_ptr_); // re-arm: ready to be woken
        emit_wait_suspend({ .kind = RT_TRACE_CTL_STATIC, .where = &trace_at }); // park until next trigger
        // A `kill` of this thread (LRM 9.7) force-wakes the process here, and so does a `suspend`
        // that has landed since: the polls every other park gets, so that a killed process ends
        // instead of running its body once more and going back to wait (R23 x S1).
        emit_resume_polls();
        b_.CreateBr(loop_bb);
        // The forever back-edge means the shared final-suspend tail below is
        // unreachable; build it in a dead block so the IR stays well-formed.
        b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "always.exit", fn_));
    } else if (waits_at_head(proc_index)) {
        // An always whose body parks at an intra-body @event (LRM 9.2.2, 9.4.2).
        // The leading list cannot be a static subscription (S1, B51).
        //
        // Never fused: a fused member is simple_always, and none of these is. Nor
        // continuously active or reactive-home, which have no intra-body park.
        if (members.size() != 1 || proc.self_start || proc.starts_after_procedures || proc.reactive_home) {
            throw BackendError{ "internal: a fused, continuously active or reactive-home process parks at an "
                                "intra-body control" };
        }
        std::vector<WaitEdge> head;
        head.reserve(proc.wait_events.size());
        for (const WaitEvent& w : proc.wait_events) {
            head.push_back(WaitEdge{ .signal = w.signal, .edge = static_cast<uint32_t>(w.edge) });
        }
        select_member(proc_index);
        str_vals_     = member_strs.front();
        dynarr_ret_   = member_dynarr.front();
        agg_elem_ret_ = member_agg_elem.front();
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
        select_member(proc_index);
        str_vals_     = member_strs.front();
        dynarr_ret_   = member_dynarr.front();
        agg_elem_ret_ = member_agg_elem.front();
        lower_member_body(proc_index);
    }

    // Final suspend: the default edge returns the done handle to the resumer.
    if (in_program_body_) {
        b_.CreateBr(program_end_bb_);
        b_.SetInsertPoint(program_end_bb_);
        emit_program_end(proc_index);
    }

    b_.CreateBr(coro_final_bb_);
    b_.SetInsertPoint(coro_final_bb_);
    deinit_body_strings();
    emit_fork_record_abandon();
    // ... and stops being a thread (LRM 9.7): FINISHED, children re-parented,
    // `await`ers woken. An `always` body reaches this only through $finish, which
    // is also the end of its thread, so the hook is right for both shapes.
    emit_proc_complete();
    emit_trace_end(hdl_);
    auto* res = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { none, b_.getTrue() });
    auto* sw  = b_.CreateSwitch(res, coro_ret_bb_, 2);
    sw->addCase(b_.getInt8(0), trap_bb);
    sw->addCase(b_.getInt8(1), coro_cleanup_bb_);

    b_.SetInsertPoint(trap_bb);
    b_.CreateUnreachable();
    in_program_body_ = false;
    in_reactive_home_body_ = false;
    body_home_is_runtime_ = false;
    home_ptr_             = nullptr;
    // Blocks of a finished function must never be reachable from the next body's
    // lowering, the event_wait_node hazard: proc_abort_exit reads this one.
    program_end_bb_   = nullptr;
    cur_program_inst_ = kNoProgramInst;
    own_ctx_ = nullptr;
    emit_block_commits(first_block, fn_);
    return fn_;
}

bool Backend::is_void(Ref type) const {
    return type == mod_.pool.void_type;
}

bool Backend::abi_four_state(Ref type) const {
    return mod_.pool.layout(type).domain == Domain::Four;
}

void Backend::push_scalar_arg(std::vector<llvm::Value*>& argv, Plane pl, bool four) {
    if (pl.fp != nullptr) {
        pl = real_to_planes(fp_of(pl));
    }
    emit_encoding_check(pl, four, cur_inst_);
    argv.push_back(pl.mm);
    if (four) {
        argv.push_back(pl.z);
    }
}

void Backend::push_scalar_out_arg(std::vector<llvm::Value*>& argv, const LValue& lv, bool four) {
    assert(lv.four_state == four && "an out / inout temp is the native slot of its domain");
    argv.push_back(lv_mm_ptr(lv));
    if (four) {
        argv.push_back(lv_z_ptr(lv));
    }
}

llvm::Type* Backend::fn_return_ty(Ref return_type) {
    if (is_void(return_type)) {
        return b_.getVoidTy();
    }
    const uint32_t w = width_of(return_type);
    if (!abi_four_state(return_type)) {
        return int_ty(w);
    }
    return llvm::StructType::get(ctx_, { int_ty(2 * w), int_ty(w) });
}

// The native LLVM type of a DPI-C scalar (LRM 35.5.6): the by-value C type
// each SV scalar maps to. Wider SV types never reach here (frontend-guarded).
llvm::Type* Backend::dpi_c_llvm_ty(DpiCType t) {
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
            throw BackendError{ "internal: DPI vec / open array has no by-value C type" };
    }
    throw BackendError{ "internal: unknown DPI C type" };
}

bool Backend::is_dpi_vec(DpiCType ct) {
    return ct == DpiCType::BitVec || ct == DpiCType::LogicVec;
}

// Declare a DPI-C import (LRM 35) as an external C function. A `pure` import
// is marked readnone + willreturn + nounwind.
llvm::Function* Backend::declare_dpi_import(FunctionId id) {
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
        throw BackendError{ "DPI import '" + f.extern_name +
                            "' conflicts with an existing symbol of a different type" };
    }
    if (f.is_pure) {
        fn->setDoesNotAccessMemory();
        fn->setWillReturn();
        fn->setDoesNotThrow();
    }
    return fn;
}

llvm::Function* Backend::declare_function(FunctionId id) {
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
            if (abi_four_state(pt)) {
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
        if (four) {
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

llvm::Function* Backend::declare_task(FunctionId id) {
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
            if (four) {
                params.push_back(int_ty(w)); // z
            }
        } else {
            params.push_back(ptr); // &caller_temp's value word
            if (abi_four_state(f.param_types[k])) {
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

uint32_t Backend::subroutine_anchor(const Function& f) const {
    return f.scope != Process::no_scope && f.scope < anchor_of_scope_.size() ? anchor_of_scope_[f.scope]
                                                                              : SignalSlot::no_anchor;
}

llvm::Value* Backend::callee_record(FunctionId fid) {
    const uint32_t callee = subroutine_anchor(mod_.function(fid));
    if (callee == SignalSlot::no_anchor) {
        return sym(state_global_);
    }
    if (callee == own_anchor_ && own_ctx_ != nullptr) {
        return own_ctx_;
    }
    if (own_anchor_ != SignalSlot::no_anchor && own_ctx_ != nullptr) {
        Anchor&    a  = anchors_[own_anchor_];
        const auto it = a.fn_bind_of.find(static_cast<uint32_t>(fid));
        if (it != a.fn_bind_of.end()) {
            a.fbind_used.resize(a.fn_externs.size(), 0);
            a.fbind_used[it->second] = 1;
            return own_field(a.ctx_fbind_base + it->second, llvm::PointerType::getUnqual(ctx_));
        }
    }
    return ensure_ctx(anchors_[callee]);
}

llvm::Value* Backend::dispatch_record() {
    return sym(state_global_);
}

llvm::Function* Backend::vtable_entry(FunctionId fid) {
    if (subroutine_anchor(mod_.function(fid)) == SignalSlot::no_anchor) {
        return sym(fn_decls_[static_cast<uint32_t>(fid)]);
    }
    return sym(vtable_thunks_.at(static_cast<uint32_t>(fid)));
}

// A virtual call cannot name the record of the instance its callee belongs to, so
// a method of an instance is entered through a thunk that supplies the record.
void Backend::make_vtable_entries() {
    ModuleEnv* const real_env = env_;
    env_                      = root_env_.get();
    const auto make           = [&](FunctionId fid) {
        const Function& f      = mod_.function(fid);
        const uint32_t  anchor = subroutine_anchor(f);
        if (anchor == SignalSlot::no_anchor || f.is_dpi || vtable_thunks_.contains(static_cast<uint32_t>(fid))) {
            return;
        }
        llvm::Function* callee = fn_decls_[static_cast<uint32_t>(fid)];
        auto*           thunk  = llvm::Function::Create(callee->getFunctionType(), llvm::Function::InternalLinkage,
                                                        callee->getName() + ".vt", env_->llmod);
        llvm::IRBuilder<> tb(llvm::BasicBlock::Create(ctx_, "entry", thunk));
        std::vector<llvm::Value*> args;
        for (llvm::Argument& arg : thunk->args()) {
            args.push_back(&arg);
        }
        args[0]    = ensure_ctx(anchors_[anchor]);
        auto* call = tb.CreateCall(callee->getFunctionType(), sym(callee), args);
        if (callee->getReturnType()->isVoidTy()) {
            tb.CreateRetVoid();
        } else {
            tb.CreateRet(call);
        }
        vtable_thunks_.emplace(static_cast<uint32_t>(fid), thunk);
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

void Backend::reserve_export_records() {
    for (const DpiExport& e : mod_.dpi_exports) {
        if (const uint32_t anchor = subroutine_anchor(mod_.function(e.func)); anchor != SignalSlot::no_anchor) {
            ensure_ctx(anchors_[anchor]);
        }
    }
}

uint32_t Backend::formal_param_count(const Function& f, size_t k) const {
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
    return abi_four_state(f.param_types[k]) ? 2 : 1;
}

// LLVM arg index of the `home` parameter. Both `proc` and `home` are always present
// so no body's formal position depends on what the rest of the design does.
uint32_t Backend::home_param_index(bool is_task) const {
    return is_task ? 4u : 3u;
}

std::vector<uint32_t> Backend::param_indices(const Function& f) const {
    std::vector<uint32_t> idx(f.param_types.size());
    uint32_t              cur = home_param_index(f.is_task) + 1;
    for (size_t k = 0; k < f.param_types.size(); ++k) {
        idx[k] = cur;
        cur += formal_param_count(f, k);
    }
    return idx;
}

uint32_t Backend::task_record_param(const Function& f) const {
    const auto idx = param_indices(f);
    if (idx.empty()) {
        return home_param_index(/*is_task=*/true) + 1;
    }
    return idx.back() + formal_param_count(f, f.param_types.size() - 1);
}

void Backend::build_frame_layout(const Function& f) {
    const size_t n = f.local_types.size();
    frame_slots_.assign(n, FrameSlot{});
    ref_ptr_.assign(n, RefBinding{});
    std::vector<llvm::Type*> fields(n);
    for (uint32_t i = 0; i < n; ++i) {
        const Layout lay           = mod_.pool.layout(f.local_types[i]);
        frame_slots_[i].ir_type    = f.local_types[i];
        frame_slots_[i].width      = lay.width == 0 ? 1 : lay.width;
        frame_slots_[i].four_state = lay.domain == Domain::Four;
        // A ref formal (local k for formal k) has no own storage: its dead field
        // is kept for index alignment and loads / stores redirect to the passed
        // actual pointer. The redirect GEPs a packed slot, so force one here.
        const bool is_ref_formal = i < f.arg_dirs.size() && f.arg_dirs[i] == ArgDir::Ref;
        frame_slots_[i].is_ref   = is_ref_formal;
        // A fixed unpacked array or unpacked struct — including a ref formal of
        // one — takes the canonical aggregate storage mirror, so element and
        // member addressing, copy-in and whole-object copies all reuse the
        // aggregate path. For a ref formal the frame field stays dead and
        // local_lvalue re-bases onto the passed pointer, which the ABI
        // guarantees has this exact canonical layout.
        if (needs_agg_storage(f.local_types[i]) || is_agg_abi(f.local_types[i])) {
            frame_slots_[i].is_agg     = true;
            frame_slots_[i].storage_ty = agg_storage_ty(f.local_types[i]);
            fields[i]                  = frame_slots_[i].storage_ty;
            continue;
        }
        // A ref string formal aliases the caller's handle rather than owning
        // one, so it must not be init'd or deinit'd as a body string; the
        // is_string shape is still what load / store needs, and init_frame /
        // deinit_body_strings already skip every is_ref local.
        if (is_string_type(f.local_types[i])) {
            frame_slots_[i].is_string = true;
            frame_slots_[i].slot_ty   = str_slot_ty();
            fields[i]                 = frame_slots_[i].slot_ty;
            continue;
        }
        // A container local, including a ref formal of one: the ref's frame
        // field stays dead and local_lvalue re-bases onto the passed handle
        // pointer, but the handle slot shape is still what every consumer
        // needs. init_frame and deinit_body_strings skip every is_ref local, so
        // a borrowed handle is neither emptied on entry nor freed on exit.
        if (is_handle_type(f.local_types[i])) {
            frame_slots_[i].is_dynarr   = is_dynarr_type(f.local_types[i]);
            frame_slots_[i].is_queue    = is_queue_type(f.local_types[i]);
            frame_slots_[i].is_assoc    = is_assoc_type(f.local_types[i]);
            frame_slots_[i].handle_type = f.local_types[i];
            frame_slots_[i].slot_ty     = handle_slot_ty(f.local_types[i]);
            fields[i]                   = frame_slots_[i].slot_ty;
            continue;
        }
        // A local is the slot its domain gives it: a 2-state one the native iW, a
        // 4-state one the packed word plus its z field. That is also what an
        // out / inout pointer ABI addresses, and what a ref formal takes: the
        // CANONICAL type-derived shape, exactly what an aggregate leaf of the same
        // type gets (agg_leaf_slot_ty), the one rule that makes both sides of an
        // alias agree without either side knowing the other (the actual is forced
        // to the same shape, see DesignFacts::ref_arg).
        frame_slots_[i].slot_ty = slot_type(frame_slots_[i].width, frame_slots_[i].four_state,
                                            frame_slots_[i].four_state);
        fields[i]               = frame_slots_[i].slot_ty;
    }
    frame_ty_ = llvm::StructType::create(ctx_, fields, subroutine_base(f) + ".fn." + f.name + ".frame");
}

// Power up the frame: 4-state locals come up X (must 0, may 1), 2-state 0; z
// is cleared. Formal-parameter locals are immediately overwritten by copy-in;
// an unwritten return variable thus reads X (its uninitialized value).
void Backend::init_frame() {
    for (uint32_t i = 0; i < frame_slots_.size(); ++i) {
        const FrameSlot& s    = frame_slots_[i];
        // A ref formal's field is dead (accesses redirect to the actual); no init.
        if (s.is_ref) {
            continue;
        }
        llvm::Value*     slot = b_.CreateStructGEP(frame_ty_, frame_, i);
        if (s.is_agg) {
            // Zero the whole slot first, then the typed fill below. emit_agg_init
            // leaves a 2-state or real leaf alone because a signal's storage is a
            // zeroinitializer global, but a frame is an alloca: without this a
            // 2-state member powers up as whatever the stack held (LRM 6.21: an
            // automatic variable is initialized on each entry; Table 6-7: 0).
            const llvm::DataLayout& dl = env_->llmod.getDataLayout();
            b_.CreateMemSet(slot, b_.getInt8(0), dl.getTypeAllocSize(s.storage_ty), dl.getABITypeAlign(s.storage_ty));
            std::vector<llvm::Value*> path;
            emit_agg_init(s.ir_type, slot, path, s.storage_ty);
            // Any handle-bearing container leaf is now an empty container at a
            // stable frame address: a root for this activation. Paired with the
            // Remove in deinit_body_strings' matching arm.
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
            // A container local whose elements can reach a class handle is a
            // root while this activation lives; nothing else names the
            // malloc'd payload (Gc.h). Paired with the Remove in
            // deinit_body_strings' matching arm.
            emit_gc_container_roots(GcRootOp::Add, s.ir_type, slot, s.slot_ty);
            continue;
        }
        if (!s.four_state) {
            b_.CreateStore(zero(s.width), b_.CreateStructGEP(s.slot_ty, slot, 0));
            continue;
        }
        llvm::Value*     mm   = x_mm(s.width);
        b_.CreateStore(mm, b_.CreateStructGEP(s.slot_ty, slot, 0));
        b_.CreateStore(zero(s.width), b_.CreateStructGEP(s.slot_ty, slot, 1));
    }
}

// Release every string and container local owned by the current body. Strings are
// tested together: their flag bytes are OR-ed to skip releases when none owns a buffer.
void Backend::deinit_body_strings() {
    const auto each_string = [&](const auto& visit) {
        for (uint32_t i = 0; i < frame_slots_.size(); ++i) {
            // A ref formal owns nothing: it borrows the actual's storage, which the
            // caller still owns and will release itself. Freeing through it would
            // destroy a live caller value.
            if (frame_slots_[i].is_string && !frame_slots_[i].is_ref) {
                visit(b_.CreateStructGEP(frame_ty_, frame_, i));
            }
        }
        for (llvm::Value* temp : str_temp_list_) {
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
        each_string([&](llvm::Value* slot) { b_.CreateCall(str_deinit_fn(), { slot }); });
        b_.CreateBr(done);
        b_.SetInsertPoint(done);
    }
    for (uint32_t i = 0; i < frame_slots_.size(); ++i) {
        if (frame_slots_[i].is_ref) {
            continue;
        }
        if (frame_slots_[i].is_dynarr || frame_slots_[i].is_queue || frame_slots_[i].is_assoc) {
            // A dynamic-array / queue / associative-array local owns its heap
            // storage (value semantics): free it at every body exit. Unregister
            // BEFORE the free, or the collector holds an entry naming a released
            // ring -- the Add is in init_frame's matching arm.
            llvm::Value* slot = b_.CreateStructGEP(frame_ty_, frame_, i);
            emit_gc_container_roots(GcRootOp::Remove, frame_slots_[i].ir_type, slot,
                                    frame_slots_[i].slot_ty);
            emit_handle_delete(slot, frame_slots_[i].handle_type);
        } else if (frame_slots_[i].is_agg && has_heap_leaf(frame_slots_[i].ir_type)) {
            // An aggregate local with string / handle leaves owns their heap
            // buffers at any nesting depth: recursive teardown. Same ordering rule
            // -- unregister every container leaf before emit_agg_deinit frees it.
            llvm::Value* slot = b_.CreateStructGEP(frame_ty_, frame_, i);
            emit_gc_container_roots(GcRootOp::Remove, frame_slots_[i].ir_type, slot,
                                    frame_slots_[i].storage_ty);
            std::vector<llvm::Value*> path;
            emit_agg_deinit(frame_slots_[i].ir_type, slot, path, frame_slots_[i].storage_ty);
        }
    }
    for (const auto& [temp, type] : dynarr_temp_list_) {
        emit_gc_container_roots(GcRootOp::Remove, type, temp, handle_slot_ty(type));
        emit_handle_delete(temp, type);
    }
    for (const auto& [temp, type] : agg_elem_temp_list_) {
        // A popped element was RELOCATED into this buffer, so whatever heap
        // storage it carries is ours to free: a nested container's buffer, or an
        // aggregate's string / container leaves (a POD-leaf element owns nothing).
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
        emit_gc_container_roots(GcRootOp::Remove, type, temp, agg_storage_ty(type));
        std::vector<llvm::Value*> path;
        emit_agg_deinit(type, temp, path, agg_storage_ty(type));
    }
}

// Lower a function body. Every exit goes through one epilogue: `fn.copyout` copies
// output / inout formals back (LRM 13.5) and falls into `fn.teardown`.
void Backend::lower_function(FunctionId id) {
    const Function& f = mod_.function(id);
    // A subroutine reached through a virtual interface handle addresses its
    // interface's signals through the instance formal 0 names, for the whole
    // body (LRM 25.9). Scoped to this lowering, and to that interface's anchor:
    // any other signal the body touches keeps the absolute form.
    const BodyCtx body_ctx(*this, f);
    if (f.is_dpi) {
        return;
    }
    own_anchor_ = subroutine_anchor(f);
    own_ctx_    = nullptr;
    ir_ = &f.ir;
    cur_inst_ = Index{ 0 };
    cur_fn_           = &f;
    cur_sub_ordinal_  = subroutine_home_[static_cast<uint32_t>(id)].ordinal;
    group_first_block_ = -1;
    // The body's LEXICAL home region (LRM 24.3.1): Reactive when reactive code
    // -- a program block, an assertion action block -- is what reaches it. Only
    // meaningful for a body one KIND of caller reaches; see reactive_home.
    in_reactive_home_fn_ = queries_.is_reactive_home_fn(id);
    cur_program_inst_    = program_exit_owner_of(id);
    // Take the home from the calling thread when reached from both reactive and ordinary
    // code (LRM 24.3.1), or when an `expect` can move it mid-body (LRM 16.17).
    body_home_is_runtime_ = queries_.is_shared_home_fn(id) || queries_.ir_has_expect_wait(f.ir);
    home_ptr_         = nullptr;
    cur_is_task_      = false;
    gen_slot_         = nullptr;
    runs_once_        = false; // a function runs as often as it is called
    param_llvm_index_ = param_indices(f);
    build_frame_layout(f);

    fn_            = fn_decls_[static_cast<uint32_t>(id)];
    const size_t n = ir_->inst_count();
    values_.assign(n, Plane{});
    lvals_.assign(n, std::optional<Guarded>{});
    types_ = value_types(mod_, *ir_);
    str_vals_.assign(n, nullptr);

    auto* entry = llvm::BasicBlock::Create(ctx_, "entry", fn_);
    b_.SetInsertPoint(entry);
    if (own_anchor_ != SignalSlot::no_anchor) {
        own_ctx_ = fn_->getArg(0);
        own_ctx_->setName("ctx");
        state_ = sym(state_global_);
    } else {
        state_ = fn_->getArg(0);
        state_->setName("state");
    }
    rng_slot_ = fn_->getArg(1);
    rng_slot_->setName("rng");
    pcb_ = nullptr;
    fn_->getArg(2)->setName("proc");
    if (design_uses_process_) {
        pcb_ = fn_->getArg(2);
    }
    home_arg_ = nullptr;
    fn_->getArg(home_param_index(/*is_task=*/false))->setName("home");
    if (queries_.design_uses_home_arg()) {
        home_arg_ = fn_->getArg(home_param_index(/*is_task=*/false));
    }
    wheel_ = wheel_gv_ != nullptr ? sym(wheel_gv_) : nullptr;

    frame_ = b_.CreateAlloca(frame_ty_, nullptr, "frame");
    fn_result_      = fn_->getReturnType()->isVoidTy() ? nullptr
                                                       : b_.CreateAlloca(fn_->getReturnType(), nullptr, "result");
    fn_copyout_bb_  = llvm::BasicBlock::Create(ctx_, "fn.copyout");
    fn_teardown_bb_ = llvm::BasicBlock::Create(ctx_, "fn.teardown");
    // Ref formals bind FIRST: they emit no code, but build_str_temps resolves
    // local lvalues (to forward a concat straight into its target handle), and
    // a ref local's address is the passed pointer rather than a frame field.
    bind_ref_formals(f);
    init_frame();
    emit_agg_copyin(f);
    build_str_temps();
    build_dynarr_temps();
    build_agg_elem_temps();
    emit_copyin(f);
    arm_body_ctx();

    lower_region(ir_->root());
    // The frontend appends a trailing Ret, so the entry path always terminates;
    // guard defensively in case a body lowered to nothing (an implicit return
    // still copies output / inout formals back).
    if (!b_.GetInsertBlock()->hasTerminator()) {
        if (fn_result_ != nullptr) {
            b_.CreateStore(llvm::Constant::getNullValue(fn_->getReturnType()), fn_result_);
        }
        b_.CreateBr(fn_copyout_bb_);
    }

    fn_copyout_bb_->insertInto(fn_);
    b_.SetInsertPoint(fn_copyout_bb_);
    emit_copyout(f);
    b_.CreateBr(fn_teardown_bb_);
    fn_teardown_bb_->insertInto(fn_);
    b_.SetInsertPoint(fn_teardown_bb_);
    deinit_body_strings();
    if (fn_result_ == nullptr) {
        b_.CreateRetVoid();
    } else if (auto* rty = llvm::dyn_cast<llvm::StructType>(fn_->getReturnType())) {
        llvm::Value* agg = llvm::UndefValue::get(rty);
        for (unsigned plane = 0; plane < 2; ++plane) {
            llvm::Value* v = b_.CreateLoad(rty->getElementType(plane), b_.CreateStructGEP(rty, fn_result_, plane));
            agg            = b_.CreateInsertValue(agg, v, { plane });
        }
        b_.CreateRet(agg);
    } else {
        b_.CreateRet(b_.CreateLoad(fn_->getReturnType(), fn_result_));
    }

    cur_fn_ = nullptr;
    in_reactive_home_fn_  = false;
    cur_program_inst_     = kNoProgramInst;
    body_home_is_runtime_ = false;
    home_ptr_ = nullptr;
    home_arg_             = nullptr;
    frame_  = nullptr;
    fn_result_      = nullptr;
    fn_copyout_bb_  = nullptr;
    fn_teardown_bb_ = nullptr;
    own_anchor_ = SignalSlot::no_anchor;
    own_ctx_    = nullptr;
}

// Copy each aggregate input / inout formal's caller storage (passed by pointer)
// into its frame slot at entry (LRM 13.5 pass-by-value). Scalar / string formals
// copy in via emit_copyin, which reads their parameters directly; an aggregate
// formal's copy is the whole storage image, so it is done here. Shared by
// functions (entry) and tasks (the body's start block, after the ramp's initial
// suspend).
void Backend::emit_agg_copyin(const Function& f) {
    for (uint32_t k = 0; k < f.param_types.size(); ++k) {
        if (!is_agg_abi(f.param_types[k])) {
            continue;
        }
        // A ref formal has no frame storage to seed: it aliases the actual, so
        // there is nothing to copy either way.
        if (f.arg_dirs[k] == ArgDir::Ref) {
            continue;
        }
        // An output formal is written by the body, not seeded from the caller
        // (LRM 13.5): copy in only input / inout. Its frame Local starts at the
        // init_frame default until the body assigns it.
        if (f.arg_dirs[k] == ArgDir::Out) {
            continue;
        }
        emit_agg_storage_copy(b_.CreateStructGEP(frame_ty_, frame_, k),
                              fn_->getArg(param_llvm_index_[k]), f.param_types[k]);
    }
}

void Backend::arm_body_ctx() {
    if (body_ctx_fn_ == nullptr) {
        return;
    }
    const SignalSlot& s = slot_of(body_ctx_fn_->ctx_member);
    // Formal 0 is the handle. Read it from its frame Local rather than the raw
    // argument: the parameter travels in the packed scalar ABI, and the copy-in
    // has already narrowed it to the 64-bit value the frame slot holds.
    llvm::Value* handle =
      b_.CreateLoad(int_ty(64), b_.CreateStructGEP(frame_ty_, frame_, 0), "vif.ctx");
    emit_null_handle_check(handle, Index{ 0 }, NullKind::Iface);
    ctx_override_        = b_.CreateIntToPtr(handle, raw_ptr_ty());
    ctx_override_anchor_ = s.anchor;
}

void Backend::lower_task(FunctionId id) {
    const Function& f = mod_.function(id);
    const BodyCtx   body_ctx(*this, f);
    ir_               = &f.ir;
    cur_inst_         = Index{ 0 };
    cur_fn_           = &f;
    cur_sub_ordinal_  = subroutine_home_[static_cast<uint32_t>(id)].ordinal;
    in_reactive_home_fn_  = queries_.is_reactive_home_fn(id);
    cur_program_inst_     = program_exit_owner_of(id);
    body_home_is_runtime_ = queries_.is_shared_home_fn(id) || queries_.ir_has_expect_wait(f.ir);
    home_ptr_         = nullptr;
    cur_is_task_      = true;
    runs_once_        = false; // and a task
    param_llvm_index_ = param_indices(f);
    build_frame_layout(f);

    fn_            = fn_decls_[static_cast<uint32_t>(id)];
    const size_t n = ir_->inst_count();
    values_.assign(n, Plane{});
    lvals_.assign(n, std::optional<Guarded>{});
    types_ = value_types(mod_, *ir_);
    str_vals_.assign(n, nullptr);

    auto* ptr_ty = llvm::PointerType::getUnqual(ctx_);
    own_anchor_  = subroutine_anchor(f);
    own_ctx_     = nullptr;
    if (own_anchor_ != SignalSlot::no_anchor) {
        own_ctx_ = fn_->getArg(0);
        own_ctx_->setName("ctx");
        state_ = sym(state_global_);
    } else {
        state_ = fn_->getArg(0);
        state_->setName("state");
    }
    wheel_ = fn_->getArg(2);
    wheel_->setName("wheel");
    awaiter_ = nullptr;
    record_  = nullptr;
    // Reset per llvm::Function, like record_: a task may contain a fork, and the
    // slot is an alloca hoisted into THIS coroutine's frame. Keeping a previous
    // body's alloca would name storage in another function.
    fork_record_ = nullptr;
    disable_node_ = nullptr;
    fork_disable_nodes_.clear();
    spawn_sched_ = nullptr;
    block_nodes_.clear();
    event_wait_nodes_.clear();
    sync_nodes_.clear();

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
    // Register this frame only when it can hold a reference into the collected
    // heap (frame_may_hold_gc_ref); a task whose frame cannot holds nothing the
    // collector needs to find, so it pays neither the link nor the unlink.
    const bool gc_frame = queries_.frame_may_hold_gc_ref(f);
    if (gc_frame) {
        frame_bytes();
    }
    b_.CreateCondBr(need, alloc_bb, begin_bb);

    b_.SetInsertPoint(alloc_bb);
    if (!gc_frame) {
        frame_bytes();
    }
    auto* mem = b_.CreateCall(alloc_fn(), { b_.CreateAdd(size, align) });
    b_.CreateBr(begin_bb);

    b_.SetInsertPoint(begin_bb);
    auto* frame_phi = b_.CreatePHI(ptr_ty, 2);
    frame_phi->addIncoming(null, entry);
    frame_phi->addIncoming(mem, alloc_bb);
    hdl_           = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_begin), { cid, frame_phi });
    coro_begin_    = llvm::cast<llvm::Instruction>(hdl_);
    gc_frame_node_ = nullptr;
    if (gc_frame) {
        emit_gc_frame_link(size);
    }

    // Frame buffer and the task's own scheduled flag, placed just after
    // coro.begin so CoroSplit spills them into the coroutine frame (both live
    // across suspends; the frame's address escapes to callees). The flag backs
    // intra-body @event waits, exactly like a process's wake slot.
    frame_     = b_.CreateAlloca(frame_ty_, nullptr, "frame");
    sched_ptr_ = b_.CreateAlloca(sched_word_ty(), nullptr, "task_sched");
    group_first_block_ = -1;
    // The report generation of the thread this task runs in (LRM 16.4.2), read in the RAMP
    // while the caller is still the running thread. A task that waits resumes its CALLER's
    // thread, so it republishes this after each park (emit_suspend) and bumps it where the
    // wait resumes (DeferFlush). A fork child is a thread of its own: it takes a counter
    // cell of its own when it can reach a report, else publishes null; so does a body the
    // runtime ramps itself.
    gen_slot_        = nullptr;
    cur_defer_group_ = -1;
    llvm::Value* gen_cell = nullptr;
    if (decls_.gen_gv != nullptr && fn_needs_gen(id)) {
        gen_slot_ = b_.CreateAlloca(raw_ptr_ty(), nullptr, "gen");
        llvm::Value* init;
        if (f.is_fork_child && facts_.fn_report[static_cast<uint32_t>(id)] != 0) {
            gen_cell = init = b_.CreateCall(gen_cell_alloc_fn(), {});
        } else if (f.is_fork_child || gen_root_[static_cast<uint32_t>(id)] != 0) {
            init = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
        } else {
            init = load_gen();
        }
        b_.CreateStore(init, gen_slot_);
    }
    // And, for a task some `disable` names, this activation's list node — same
    // placement and for the same reason: a `disable` reads it while we are parked.
    disable_node_ = f.disable_target != kNoDisableTarget
      ? b_.CreateAlloca(disable_node_ty(), nullptr, "disable_node") : nullptr;
    // The RNG (LRM 18.13). A fork child or runtime-ramped body seeds its own state
    // from one draw (LRM 18.14.1), since it can outlive the ramp.
    rng_slot_ = fn_->getArg(1);
    rng_slot_->setName("rng");
    if (rng_own_[static_cast<uint32_t>(id)] && rng_fns_[static_cast<uint32_t>(id)]) {
        llvm::Value* seed = emit_xoshiro_next(rng_slot_);
        rng_slot_ = b_.CreateAlloca(llvm::ArrayType::get(b_.getInt64Ty(), 4), nullptr, "urng");
        b_.CreateCall(urandom_seed_fn(), { rng_slot_, seed });
    }
    // Process control (LRM 9.7). A fork child takes a pooled control block linked
    // as a child of the spawning thread. A plain task carries the caller's block (LRM 13.3).
    pcb_ = nullptr;
    fn_->getArg(3)->setName("proc");
    if (design_uses_process_) {
        llvm::Value* caller = fn_->getArg(3);
        pcb_ = f.is_fork_child ? b_.CreateCall(proc_alloc_fn(), { caller }) : caller;
        if (f.is_fork_child) {
            emit_proc_publish_rng();
        }
    }
    // The calling thread's home region (LRM 24.3.1). Read in the ramp; spilled to
    // the frame by home_ptr so it survives every suspend.
    home_arg_ = nullptr;
    fn_->getArg(home_param_index(/*is_task=*/true))->setName("home");
    if (queries_.design_uses_home_arg()) {
        home_arg_ = fn_->getArg(home_param_index(/*is_task=*/true));
    }
    acts_node_ = nullptr;
    fork_live_ = nullptr;
    // A fork child enclosed in targeted blocks (Function::fork_targets) is an
    // activation of each of them (LRM 9.6.2: "all activities enabled within the named
    // block ... shall be terminated as well"), so it joins their lists HERE, in the
    // ramp, not when its body starts: a `join_none` / `join_any` sibling sits queued
    // before it has run, and a `disable` landing then must still find it. The nodes
    // publish a word held at 1 as their scheduled flag for that window, so the
    // force-wake marks the child without pushing it onto a ring it is already on; the
    // body replaces it with the real flag when it starts.
    if (f.is_fork_child && design_uses_disable_ && !f.fork_targets.empty()) {
        llvm::IRBuilder<> ab(coro_begin_->getParent(), std::next(coro_begin_->getIterator()));
        spawn_sched_ = ab.CreateAlloca(sched_word_ty(), nullptr, "spawn_sched");
        b_.CreateStore(b_.getInt64(1), spawn_sched_);
        for (const uint32_t target : f.fork_targets) {
            llvm::Value* node = ab.CreateAlloca(disable_node_ty(), nullptr, "fork_node");
            emit_disable_link(target, node, spawn_sched_, /*ends_thread=*/true);
            fork_disable_nodes_.emplace_back(target, node);
        }
        begin_bb = b_.GetInsertBlock();
    }

    auto* trap_bb    = llvm::BasicBlock::Create(ctx_, "coro.trap", fn_);
    auto* free_bb    = llvm::BasicBlock::Create(ctx_, "coro.free", fn_);
    coro_cleanup_bb_ = llvm::BasicBlock::Create(ctx_, "coro.cleanup", fn_);
    coro_ret_bb_     = llvm::BasicBlock::Create(ctx_, "coro.ret", fn_);

    b_.SetInsertPoint(coro_cleanup_bb_);
    if (gc_frame) {
        emit_gc_frame_unlink();
    }
    if (gen_cell != nullptr) {
        // The child ends: its pending reports can no longer be flushed and mature.
        b_.CreateCall(gen_cell_free_fn(), { b_.CreateLoad(raw_ptr_ty(), gen_slot_) });
    }
    auto* freed = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_free), { cid, hdl_ });
    b_.CreateCondBr(b_.CreateICmpNE(freed, null), free_bb, coro_ret_bb_);

    b_.SetInsertPoint(free_bb);
    b_.CreateCall(free_fn(), { freed });
    b_.CreateBr(coro_ret_bb_);

    b_.SetInsertPoint(coro_ret_bb_);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_end), { hdl_, b_.getFalse(), none });
    b_.CreateRet(hdl_);

    b_.SetInsertPoint(begin_bb);
    auto* start_bb = llvm::BasicBlock::Create(ctx_, "coro.start", fn_);
    auto* init     = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { none, b_.getFalse() });
    auto* sw_init  = b_.CreateSwitch(init, coro_ret_bb_, 2);
    sw_init->addCase(b_.getInt8(0), start_bb);
    sw_init->addCase(b_.getInt8(1), coro_cleanup_bb_);

    // The completion epilogue and the final suspend are shared by the
    // fall-through end and every explicit `return` (lower_ret branches here).
    auto* epilogue_bb = llvm::BasicBlock::Create(ctx_, "task.epilogue", fn_);
    auto* final_bb    = llvm::BasicBlock::Create(ctx_, "coro.final", fn_);
    task_epilogue_bb_ = epilogue_bb;

    b_.SetInsertPoint(start_bb);
    bind_ref_formals(f);
    init_frame();
    emit_agg_copyin(f);
    build_str_temps();
    build_dynarr_temps();
    build_agg_elem_temps();
    emit_copyin(f);
    arm_body_ctx();
    // On the target's activation list before the body can park, off it again in
    // the epilogue: a `disable` must see every activation that is live, and none
    // that is not (LRM 9.6.2).
    if (f.disable_target != kNoDisableTarget) {
        emit_disable_link(f.disable_target, disable_node_, nullptr, f.is_fork_child);
    }
    emit_pcb_acts_link();
    // A fork child or a runtime-ramped body is its own thread: publish its generation.
    if (gen_slot_ != nullptr && (f.is_fork_child || gen_root_[static_cast<uint32_t>(id)] != 0)) {
        store_gen(b_.CreateLoad(raw_ptr_ty(), gen_slot_));
    }
    if (!fork_disable_nodes_.empty()) {
        // The body is starting: publish the real scheduled flag in place of the one the
        // ramp held at 1 ...
        for (const auto& [target, node] : fork_disable_nodes_) {
            b_.CreateStore(sched_ptr_, b_.CreateStructGEP(disable_node_ty(), node, 4));
        }
        // ... and give up at once if a `disable` already ended this child while it was
        // queued. The mark is the only thing that reached it: it never parked, so no
        // other abort poll would run before its first statement.
        for (const auto& [target, node] : fork_disable_nodes_) {
            auto*        alive = llvm::BasicBlock::Create(ctx_, "fork.child.enabled", fn_);
            llvm::Value* mark  = b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(disable_node_ty(), node, 5));
            b_.CreateCondBr(b_.CreateICmpNE(mark, b_.getInt32(0)), epilogue_bb, alive);
            b_.SetInsertPoint(alive);
        }
    }
    // A fork child can be killed (LRM 24.3) before it has run: pcb->acts is linked
    // in the body, so it is null while queued. Without this check such a child would
    // run up to its first park.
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
    for (const auto& [target, node] : fork_disable_nodes_) {
        emit_disable_unlink(target, node);
    }
    if (f.disable_target != kNoDisableTarget) {
        emit_disable_unlink(f.disable_target, disable_node_);
        // A disabled activation skips copy-out and nothing else: LRM 9.6.2 leaves
        // "results of output and inout arguments" unspecified, and the caller
        // resume this epilogue owes is exactly what 9.6.2 asks for -- execution
        // continues after the task-enabling statement.
        auto* skip = llvm::BasicBlock::Create(ctx_, "task.copyout.skip", fn_);
        auto* copy = llvm::BasicBlock::Create(ctx_, "task.copyout", fn_);
        llvm::Value* aborted =
          b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(disable_node_ty(), disable_node_, 5));
        if (design_uses_status_ && pcb_ != nullptr && !f.is_fork_child) {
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
    llvm::Value* rec    = fn_->getArg(task_record_param(f));
    auto*        has_bb = llvm::BasicBlock::Create(ctx_, "task.wake", fn_);
    if (f.is_fork_child) {
        // Fork-child epilogue (LRM 9.3.2). Decrement the shared live count and
        // resume the parent iff this is the due completion.
        const bool   heap   = f.fork_kind != ForkKind::Join || design_uses_process_;
        auto*        rty    = fork_record_ty(heap);
        auto*        cntp   = b_.CreateStructGEP(rty, rec, 0);
        llvm::Value* cnt    = b_.CreateSub(b_.CreateLoad(b_.getInt32Ty(), cntp), b_.getInt32(1));
        // The completion is reported to the record before it is counted, so before the wake it may
        // make (R22).
        emit_trace_child_done(hdl_, rec);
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
    emit_trace_end(hdl_);
    auto* res = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_suspend), { none, b_.getTrue() });
    auto* sw  = b_.CreateSwitch(res, coro_ret_bb_, 2);
    sw->addCase(b_.getInt8(0), trap_bb);
    sw->addCase(b_.getInt8(1), coro_cleanup_bb_);

    b_.SetInsertPoint(trap_bb);
    b_.CreateUnreachable();

    cur_fn_           = nullptr;
    in_reactive_home_fn_  = false;
    cur_program_inst_     = kNoProgramInst;
    body_home_is_runtime_ = false;
    home_ptr_         = nullptr;
    home_arg_             = nullptr;
    cur_is_task_      = false;
    gen_slot_         = nullptr;
    frame_            = nullptr;
    task_epilogue_bb_ = nullptr;
    own_anchor_       = SignalSlot::no_anchor;
    own_ctx_          = nullptr;
}

// Record each ref formal's pointer and witness chain into ref_ptr_ so local_lvalue
// aliases the actual's storage live. A ref formal takes no copy-in / copy-out.
void Backend::bind_ref_formals(const Function& f) {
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
        if (design_ref_wake_) {
            ref_ptr_[k].wake_fn  = fn_->getArg(next);
            ref_ptr_[k].wake_ctx = fn_->getArg(next + 1);
        }
        // `formal` names the binding in a staleness report. It is a property of
        // the CALLEE, so it is held here rather than shipped per call.
        ref_ptr_[k].formal = f.name + " argument " + std::to_string(k + 1);
    }
}

void Backend::emit_copyin(const Function& f) {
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
                b_.CreateCall(str_assign_fn(),
                              { b_.CreateStructGEP(frame_ty_, frame_, k),
                                fn_->getArg(base),
                                alloc_site_global(SourceText{ .where = "<unknown>" }, "string") });
            }
            continue;
        }
        const bool four = abi_four_state(f.param_types[k]);
        if (f.arg_dirs[k] == ArgDir::In) {
            lower_store(local_lvalue(k),
                        four ? Plane{ fn_->getArg(base), fn_->getArg(base + 1) } : two_val(fn_->getArg(base)));
        } else if (f.arg_dirs[k] == ArgDir::Inout) {
            if (four) {
                llvm::Value* mm = b_.CreateLoad(int_ty(2 * w), fn_->getArg(base));
                llvm::Value* z  = b_.CreateLoad(int_ty(w), fn_->getArg(base + 1));
                lower_store(local_lvalue(k), Plane{ mm, z });
            } else {
                lower_store(local_lvalue(k), two_val(b_.CreateLoad(int_ty(w), fn_->getArg(base))));
            }
        }
    }
}

// Copy each output / inout formal's frame Local back through its caller pointer
// (LRM 13.5 copy-out at completion). Runs once per body: in a task's completion
// epilogue, and in a function's (lower_function), after any `return` has
// delivered its result.
void Backend::emit_copyout(const Function& f) {
    for (uint32_t k = 0; k < f.param_types.size(); ++k) {
        // In needs no copy-out; a ref formal is live (aliased), never copied back.
        if (f.arg_dirs[k] == ArgDir::In || f.arg_dirs[k] == ArgDir::Ref) {
            continue;
        }
        const uint32_t base = param_llvm_index_[k];
        if (is_agg_abi(f.param_types[k])) {
            // The actual may be a class property or design state, which the caller
            // cannot have remembered for a store that happens now.
            if (queries_.reaches_class_handle(f.param_types[k])) {
                emit_gc_note_ref_store(fn_->getArg(base),
                                       nullptr,
                                       env_->llmod.getDataLayout().getTypeAllocSize(agg_storage_ty(f.param_types[k])));
            }
            emit_agg_storage_copy(fn_->getArg(base),
                                  b_.CreateStructGEP(frame_ty_, frame_, k), f.param_types[k]);
            continue;
        }
        if (is_handle_type(f.param_types[k])) {
            if (queries_.reaches_class_handle(f.param_types[k])) {
                emit_gc_note_ref_store(fn_->getArg(base),
                                       nullptr,
                                       env_->llmod.getDataLayout().getTypeAllocSize(handle_slot_ty(f.param_types[k])));
            }
            emit_handle_assign(fn_->getArg(base), b_.CreateStructGEP(frame_ty_, frame_, k),
                               f.param_types[k]);
            continue;
        }
        // A string output / inout formal transfers its frame handle into the
        // caller's (the single passed pointer): rt_string_move releases the
        // caller's old buffer, takes the frame slot's image whole, and re-inits
        // the frame slot. Legal here — and cheaper than a deep copy — because
        // copy-out is immediately followed by deinit_body_strings in both
        // epilogues, and a function's result was read out before it, so nothing
        // reads the frame slot again and its own deinit finds an empty string.
        if (is_string_type(f.param_types[k])) {
            b_.CreateCall(str_move_fn(), { fn_->getArg(base), b_.CreateStructGEP(frame_ty_, frame_, k) });
            continue;
        }
        const Plane v = lower_load(local_lvalue(k));
        // A class or event handle is one word stored through the caller's pointer, which in a
        // process is a state signal, so the store is logged here (rt_gc_note_ref_store).
        if (queries_.reaches_class_handle(f.param_types[k])) {
            emit_gc_note_ref_store(fn_->getArg(base), nullptr, sizeof(void*));
        }
        b_.CreateStore(v.mm, fn_->getArg(base));
        if (abi_four_state(f.param_types[k])) {
            b_.CreateStore(v.z, fn_->getArg(base + 1));
        }
    }
}

void Backend::lower_ret_void() {
    if (cur_is_task_) {
        b_.CreateBr(leave_blocks(0, task_epilogue_bb_));
        return;
    }
    b_.CreateBr(fn_copyout_bb_);
}

// Lower a non-void function `return`. The result is delivered before the epilogue
// copies output / inout formals back (LRM 13.5.1): an output formal is a local
// variable of the subroutine until return passes it back.
void Backend::lower_ret(Index value) {
    if (is_string_type(cur_fn_->return_type) && !is_agg_abi(cur_fn_->return_type)) {
        // The value may be one of the body's strings, which the epilogue releases.
        b_.CreateCall(str_assign_fn(), { fn_->getArg(fn_->arg_size() - 1), str_of(value),
                                         alloc_site_global(loc_text(value), "string") });
        b_.CreateBr(fn_copyout_bb_);
        return;
    }
    if (is_agg_abi(cur_fn_->return_type)) {
        emit_agg_ret_copy(fn_->getArg(fn_->arg_size() - 1), lvalue_of(value),
                          cur_fn_->return_type);
        b_.CreateBr(fn_copyout_bb_);
        return;
    }
    if (is_handle_type(cur_fn_->return_type)) {
        // Deep-copy the returned handle (an lvalue) into the caller's result
        // handle (the trailing out-param), before the epilogue frees the body's
        // handles (the value may be a frame local or a call result temp). Resolved
        // through lv_handle_ptr so returning a struct member, class property
        // or container element copies THAT handle, not its parent's root.
        emit_handle_assign(fn_->getArg(fn_->arg_size() - 1), lv_handle_ptr(lvalue_of(value), HandleUse::Read),
                           cur_fn_->return_type, loc_text(value), cur_fn_->name + " result");
        b_.CreateBr(fn_copyout_bb_);
        return;
    }
    Plane pl = value_of(value);
    if (pl.fp != nullptr) {
        pl = real_to_planes(fp_of(pl));
    }
    emit_encoding_check(pl, abi_four_state(cur_fn_->return_type), cur_inst_);
    if (!abi_four_state(cur_fn_->return_type)) {
        b_.CreateStore(pl.mm, fn_result_);
    } else {
        auto* rty = llvm::cast<llvm::StructType>(fn_->getReturnType());
        b_.CreateStore(pl.mm, b_.CreateStructGEP(rty, fn_result_, 0));
        b_.CreateStore(pl.z, b_.CreateStructGEP(rty, fn_result_, 1));
    }
    b_.CreateBr(fn_copyout_bb_);
}

void Backend::lower_call_inst(Index i) {
    const auto      ci = ir_->extra_data<CallInfo>(ir_->payload(i).extra);
    const Function& f  = mod_.function(ci.func);
    if (f.is_dpi) {
        lower_dpi_call(i, ci, f);
        // A DPI import needs the post-call rt_finishing test as much as an SV
        // callee does: its native C can call back into an `export "DPI-C"`
        // subroutine whose SV body reaches $finish, and compute_may_finish
        // models exactly that edge. Without this the finish would set the flag
        // and then the caller would run on past the call site.
        emit_finish_check(callee_may_finish(ci.func));
        return;
    }
    llvm::Function* cf = sym(fn_decls_[static_cast<uint32_t>(ci.func)]);
    lower_call_common(i, f, cf->getFunctionType(), cf, callee_record(ci.func), ci.args);
    emit_finish_check(callee_may_finish(ci.func));
}

// Lower a virtual method call (LRM 8.20). The null guard matches LRM 8.4.
llvm::Value* Backend::load_vtable_callee(const VirtualCallInfo& vci, Index at) {
    const std::span<const Index> args   = ir_->region(vci.args);
    llvm::Value*                 handle = must_of(args[0]);
    emit_null_handle_check(handle, at);
    llvm::Value* body = b_.CreateIntToPtr(handle, raw_ptr_ty());
    llvm::Value* vptr = b_.CreateLoad(
        raw_ptr_ty(), b_.CreateStructGEP(class_body_ty(vci.class_ref), body, 0));
    if (vci.iface_index != kNoIface) {
        // A dispatch through an interface-class handle (LRM 8.26) indexes the
        // interface-method table instead, which sits at a design-wide constant
        // NEGATIVE offset from the vptr. Same instruction count as an ordinary
        // virtual call: one vptr load, one callee load, both at constant offsets
        //..
        const int64_t off = desc_field_vptr_offset(/*field=*/0) +
                            static_cast<int64_t>(vci.iface_index) * 8;
        llvm::Value* entry = b_.CreateGEP(b_.getInt8Ty(), vptr, b_.getInt64(off));
        return b_.CreateLoad(raw_ptr_ty(), entry);
    }
    llvm::Value* slot = b_.CreateGEP(raw_ptr_ty(), vptr, { b_.getInt32(vci.slot) });
    return b_.CreateLoad(raw_ptr_ty(), slot);
}

void Backend::lower_virtual_call_inst(Index i) {
    const auto      vci  = ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra);
    const Function& f    = mod_.function(vci.func); // signature shared by all overrides
    llvm::FunctionType* fnty =
        fn_decls_[static_cast<uint32_t>(vci.func)]->getFunctionType();
    lower_call_common(i, f, fnty, load_vtable_callee(vci, i), dispatch_record(), vci.args);
    emit_finish_check(virtual_call_may_finish());
}

void Backend::lower_call_common(Index               i,
                                const Function&     f,
                                llvm::FunctionType* fnty,
                                llvm::Value*        callee,
                                llvm::Value*        record,
                                ExtraSlice          arg_slice) {
    // Every arm of the marshaling loop indexes the signature by the actual's
    // position, so an actual list that is not exactly as long as `param_types`
    // reads a neighbouring formal's direction, or off the end of the vector.
    // Checked once here rather than trusted at each of the seven indexing sites:
    // the frontend splicing a receiver the callee has no formal for is exactly
    // how it went wrong, and it cost a segfault with no diagnostic.
    if (ir_->region(arg_slice).size() != f.param_types.size()) {
        throw BackendError{ std::format("internal: call to '{}' passes {} arguments for {} formals",
                                        f.name, ir_->region(arg_slice).size(),
                                        f.param_types.size()) };
    }
    std::vector<llvm::Value*> argv;
    argv.push_back(record);
    argv.push_back(rng_slot_);
    argv.push_back(proc_arg());
    // ... and its scheduling region, for the same reason (LRM 24.3.1). A
    // function cannot suspend, so this only matters for a `fork ... join_none`
    // child it spawns.
    argv.push_back(callee_home());
    // A ref actual that is a signal with waiters: the callee writes it live, so
    // its wait queue must be serviced with the call's net old -> new transition.
    // Snapshot each before the (atomic, zero-time) function call; service after.
    std::vector<std::pair<Guarded, ServiceSnapshot>> ref_svc;
    size_t k = 0;
    for (Index a : ir_->region(arg_slice)) {
        const ArgDir dir = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[k];
        if (dir == ArgDir::Ref) {
            const Guarded&   lv = lvalue_of(a);
            // A `ref` formal is a raw interior pointer into the actual's storage that
            // the CALLEE writes through. The callee's own barrier finds the owner from
            // that address at each store (emit_gc_note_ref_store), so nothing is
            // recorded here: a record made at the call is consumed by any collection
            // that runs before the store.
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
                // A `ref` to a waited-on container property: the callee mutates
                // through a raw aliased pointer and never copies back, so the
                // notify can only be at the call's RETURN. The fire is then one
                // per call rather than one per mutation inside it, which a level
                // `wait` absorbs -- it re-tests the condition once (LRM 9.4.3).
                ref_svc.emplace_back(lv, ServiceSnapshot{ .container = true });
            }
        } else if (is_handle_type(f.param_types[k])) {
            const Guarded& alv = lvalue_of(a);
            argv.push_back(lv_handle_ptr(alv, HandleUse::Place));
            // An out / inout container actual is filled BY THE CALLEE through this
            // handle pointer, which finds the owner from the address when it copies
            // out (emit_copyout). The frontend never hands it a place inside another
            // container's payload, which has no owner the address can name.
            if (dir == ArgDir::Out || dir == ArgDir::Inout) {
                assert(alv.epoch_chain.empty() && "a container output actual is not inside a container's payload");
                if (alv.chg != nullptr || alv.is_signal || alv.mut_sig_valid) {
                    ref_svc.emplace_back(alv, ServiceSnapshot{ .container = true });
                }
            }
        } else if (is_string_type(f.param_types[k]) && !is_agg_abi(f.param_types[k])) {
            // One rt_string handle pointer in every direction (data-model.md):
            // In passes the actual's handle and the callee deep-copies it into
            // its frame slot; out / inout passes the caller TEMP's handle, which
            // the callee moves its frame slot into at completion (the frontend
            // then copies the temp to the actual — emit_call_copyouts). No GC
            // barrier: a string leaf can never hold a class handle, so the
            // caller's storage acquires no reference through this write.
            argv.push_back(dir == ArgDir::In ? str_of(a) : lv_string_ptr(lvalue_of(a), StringUse::Place));
        } else if ((dir == ArgDir::Out || dir == ArgDir::Inout) && !is_agg_abi(f.param_types[k])) {
            push_scalar_out_arg(argv, lvalue_of(a).unguarded(), abi_four_state(f.param_types[k]));
        } else if (is_agg_abi(f.param_types[k])) {
            argv.push_back(agg_arg_ptr(lvalue_of(a), f.param_types[k], dir));
            assert((dir == ArgDir::In || lvalue_of(a).epoch_chain.empty()) &&
                   "an aggregate output actual is a caller temp, not a place in a container's payload");
        } else {
            push_scalar_arg(argv, value_of(a), abi_four_state(f.param_types[k]));
        }
        ++k;
    }
    if (is_agg_abi(f.return_type)) {
        // Safe-temp aggregate return: the callee copies its result into a caller
        // temp we pass as the trailing out-param; the call result is that temp
        // lvalue (the frontend copies it into the target). A plane-only result is
        // a plain stack alloca — its byte image is its value and it owns nothing.
        // A MANAGED-LEAF result instead uses the body-lifetime buffer
        // build_agg_elem_temps made for this call: the callee's copy-out is
        // per-leaf, so it needs constructed leaves to assign over, and the heap
        // it hands back has to be released at a body exit rather than leaked with
        // the stack slot.
        auto*        st  = agg_storage_ty(f.return_type);
        llvm::Value* tmp = agg_elem_ret_[static_cast<uint32_t>(i)];
        if (tmp == nullptr) {
            tmp = b_.CreateAlloca(st, nullptr, "call.agg.ret");
        }
        argv.push_back(tmp);
        b_.CreateCall(fnty, callee, argv);
        LValue lv{};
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
        // The callee copies its return handle into this call's result handle
        // (the trailing out-param, alloc'd by build_dynarr_temps). Publish it as
        // the call's lvalue so downstream consumers (assign / .size() / element)
        // read it directly.
        llvm::Value* temp = dynarr_ret_[static_cast<uint32_t>(i)];
        LValue       lv;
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
        Plane           pl = t.four_state ? Plane{ b_.CreateExtractValue(r, { 0 }), b_.CreateExtractValue(r, { 1 }) }
                                          : two_val(r);
        if (t.is_real) {
            pl = real_plane(planes_to_real(pl, t.width));
        }
        set_value(i, pl);
    }
}

// Whether a task enable passes the callee a pointer into this frame that the callee
// can store a class handle through while this coroutine is parked.
bool Backend::task_call_opens_frame(const Function& tf, std::span<const Index> args) {
    for (uint32_t k = 0; k < args.size(); ++k) {
        if (tf.arg_dirs[k] == ArgDir::In) {
            continue;
        }
        const Ref type = tf.param_types[k];
        if (!queries_.reaches_class_handle(type) || is_handle_type(type)) {
            continue;
        }
        const Guarded& lv = lvalue_of(args[k]);
        if (lv.gc_owner != nullptr || lv.gc_state_base != nullptr) {
            continue;
        }
        return true;
    }
    return false;
}

// Lower a task enable (LRM 13.3). Create the task coroutine, copy inputs in /
// pass output-inout temp pointers, drive it once, and either finish inline (the
// task consumed no time) or park the caller until the task completes and resumes
// it. Only valid inside a coroutine — the frontend never emits a TaskCall in a
// plain function.
void Backend::lower_task_call_inst(Index i) {
    const bool          virt = ir_->tag(i) == Inst::Tag::TaskCallVirtual;
    const FunctionId    fid  = virt ? ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra).func
                                    : ir_->extra_data<TaskCallInfo>(ir_->payload(i).extra).func;
    const ExtraSlice    argslice = virt ? ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra).args
                                        : ir_->extra_data<TaskCallInfo>(ir_->payload(i).extra).args;
    const Function&     tf   = mod_.function(fid);
    llvm::FunctionType* fnty = fn_decls_[static_cast<uint32_t>(fid)]->getFunctionType();
    llvm::Value*        cf =
        virt ? load_vtable_callee(ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra), i)
             : static_cast<llvm::Value*>(sym(fn_decls_[static_cast<uint32_t>(fid)]));
    auto*           ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto*           null   = llvm::ConstantPointerNull::get(ptr_ty);

    // Reset the record so a synchronous task reads a null parent (no enqueue).
    llvm::Value* record = record_slot();
    b_.CreateStore(null, record);

    const std::span<const Index> args = ir_->region(argslice);
    // The same signature-arity check lower_call_common makes, for the same
    // reason: the loop below indexes tf.arg_dirs / tf.param_types by the
    // actual's position, and a task enable is marshaled from the same
    // frontend argument list a function call is.
    if (args.size() != tf.param_types.size()) {
        throw BackendError{ std::format("internal: task enable of '{}' passes {} arguments for {} formals",
                                        tf.name, args.size(), tf.param_types.size()) };
    }
    std::vector<llvm::Value*>    argv;
    argv.push_back(virt ? dispatch_record() : callee_record(fid));
    argv.push_back(rng_slot_);
    argv.push_back(wheel_);
    argv.push_back(proc_arg());
    // ... and its home region, which is the whole of LRM 24.5: "when a task
    // within a design module is called from a program, it shall use the reactive
    // region set for its scheduling activities". callee_home() is this thread's
    // answer at this call, so a task calling a task passes on what it inherited
    // rather than what its own declaration would say.
    argv.push_back(callee_home());
    // Snapshot each ref-actual signal with waiters before the call; the wait
    // queue is serviced at the continuation with the net old -> new transition.
    // NOTE: a task that writes the same ref signal across a #delay (multiple time
    // steps) wakes level/edge waiters only once, at task completion, with the net
    // transition — not per intermediate write. Correct for a whole-signal ref
    // written in one time step (the common case) and for functions (atomic).
    // Per-write mid-suspend waking needs callee-side servicing (a generic
    // runtime wake keyed by signal id); TODO once that exists.
    std::vector<std::pair<Guarded, ServiceSnapshot>> ref_svc;
    for (uint32_t k = 0; k < args.size(); ++k) {
        if (tf.arg_dirs[k] == ArgDir::Ref) {
            const Guarded&   lv = lvalue_of(args[k]);
            // Nothing is recorded for the owner here. The callee writes through a raw
            // interior pointer, and a record made at the call is consumed by any
            // collection that runs while the task is suspended, before its store. The
            // callee's own barrier finds the owner from the address at each store
            // (emit_gc_note_ref_store), and the owner of an element of a container
            // from the witness chain, so the store is logged whenever it happens.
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
                // See the function-call site: a `ref` container is mutated
                // through a raw pointer, so the notify lands at cont_bb, past
                // every suspend the task took.
                ref_svc.emplace_back(lv, ServiceSnapshot{ .container = true });
            }
        } else if (is_handle_type(tf.param_types[k])) {
            const Guarded& alv = lvalue_of(args[k]);
            argv.push_back(lv_handle_ptr(alv, HandleUse::Place));
            if (tf.arg_dirs[k] == ArgDir::Out || tf.arg_dirs[k] == ArgDir::Inout) {
                assert(alv.epoch_chain.empty() && "a container output actual is not inside a container's payload");
                if (alv.chg != nullptr || alv.is_signal || alv.mut_sig_valid) {
                    ref_svc.emplace_back(alv, ServiceSnapshot{ .container = true });
                }
            }
        } else if (is_agg_abi(tf.param_types[k])) {
            argv.push_back(agg_arg_ptr(lvalue_of(args[k]), tf.param_types[k], tf.arg_dirs[k]));
            assert((tf.arg_dirs[k] == ArgDir::In || lvalue_of(args[k]).epoch_chain.empty()) &&
                   "an aggregate output actual is a caller temp, not a place in a container's payload");
        } else if (is_string_type(tf.param_types[k])) {
            // One rt_string handle pointer in every direction: In passes the
            // actual's handle (deep-copied into the frame slot at body start),
            // out / inout passes the caller temp's handle, which the completion
            // epilogue moves the frame slot into. The temp is a caller frame Local
            // or a module signal — never a short-lived alloca — so the pointer
            // stays valid across the task's suspends, like the aggregate case
            // above. No GC barrier: a string can never hold a class handle.
            argv.push_back(tf.arg_dirs[k] == ArgDir::In ? str_of(args[k])
                                                        : lv_string_ptr(lvalue_of(args[k]), StringUse::Place));
        } else if (tf.arg_dirs[k] == ArgDir::In) {
            push_scalar_arg(argv, value_of(args[k]), abi_four_state(tf.param_types[k]));
        } else {
            push_scalar_out_arg(argv, lvalue_of(args[k]).unguarded(), abi_four_state(tf.param_types[k]));
        }
    }
    argv.push_back(record);

    // The callee may store a handle into this frame while this coroutine is parked in the call.
    const bool opens_frame = gc_frame_node_ != nullptr && task_call_opens_frame(tf, args);

    llvm::Value* task_hdl = b_.CreateCall(fnty, cf, argv);
    emit_trace_spawn(b_, task_hdl, RT_TRACE_ORG_TASK, trace_here(), in_coroutine_body() ? hdl_ : nullptr);
    // The callee runs INLINE, with this body on the stack and its scheduled flag clear. A
    // `disable` of a block this body is an occupant of, or a `kill` of this thread, issued
    // by the callee would force-wake it -- push its handle while it is running -- and the
    // drain would resume it a second time. Hold the flag set, as a fork's inline run does
    // (lower_fork_inst): the wake stands down, only the mark lands, and the poll after the
    // call takes the exit. Every later park re-arms it before it suspends.
    if (park_claim_wanted() && sched_ptr_ != nullptr) {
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
    b_.CreateStore(parked_handle(b_, hdl_), record);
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
    emit_finish_check(virt ? virtual_call_may_finish() : callee_may_finish(fid));
}

// Build the runtime rt_arg[] descriptor array for every $display-family call.
// Returns the descriptor array pointer (null when there are no operands).
llvm::Value* Backend::build_rt_args(std::span<const Index> args, std::span<const uint32_t> signs) {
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
    llvm::Value*      arr    = b_.CreateAlloca(sty, b_.getInt32(n), "fmt_args");
    auto*             i64    = b_.getInt64Ty();
    llvm::Value*      planes = total != 0 ? b_.CreateAlloca(i64, b_.getInt32(total), "fmt_planes") : nullptr;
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
            // A real rides one `val` word as a double bit pattern (flags bit
            // 2); a shortreal widens to double first so the runtime handles
            // one representation. Reals are signed and have no x/z.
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
