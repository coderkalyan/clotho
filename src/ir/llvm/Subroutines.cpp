// Functions and tasks: frames, arguments and calls. Also the parts that process bodies share
// with them: starting a body and releasing its values.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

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
        internal_error(std::format("internal: call to '{}' passes {} arguments for {} formals",
                                   callee,
                                   actuals.size(),
                                   call.sig.formals.size()));
    }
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
                assert((formal.dir == ArgDir::In || lv.epoch_chain.empty()) &&
                       "a container output actual is a caller temp, not a place in a container's payload");
                break;
            }
            case Passing::Ref: {
                const Guarded lv = place(actuals[k], Access::Reference);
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
                    // A container is written through its address, so what waits on it is woken
                    // at the return (LRM 9.4.3).
                    if (lv.watch.ref_wake_fn != nullptr || lv.watch.chg != nullptr || lv.watch.signal) {
                        call.written.emplace_back(lv, ServiceSnapshot{ .container = true });
                    }
                } else {
                    call.written.emplace_back(lv, service_snapshot(lv));
                }
                break;
            }
        }
    }
    // Forming a reference to an associative entry can create it (LRM 7.8.7), which holds the event
    // nets. The call follows, and a task can suspend in it, so the hold ends here.
    if (std::exchange(holds_event_nets_, false)) {
        emit_event_net_release(NetHold::Change);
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
        for (const IfaceTable& t : cd.ifaces) {
            std::ranges::for_each(t.methods, make);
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
        if (types::local_in_agg_storage(mod_.pool, f.local_types[i])) {
            frame_slots_[i].is_agg     = true;
            frame_slots_[i].storage_ty = storage_ty;
            continue;
        }
        // init_frame and release_body_values skip is_ref locals.
        if (is_string_type(f.local_types[i])) {
            frame_slots_[i].is_string = true;
            frame_slots_[i].slot_ty   = str_slot_ty();
            continue;
        }
        // init_frame and release_body_values skip is_ref locals.
        if (is_handle_type(f.local_types[i])) {
            frame_slots_[i].slot_ty = handle_slot_ty(f.local_types[i]);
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
        llvm::Value* slot = frame_field(i);
        init_value(s.ir_type, slot);
        // Paired with Remove in release_body_values.
        emit_gc_container_roots(GcRootOp::Add, s.ir_type, slot);
    }
}

// Release what the frame and the body's temporaries own. Strings are tested together: their
// flag bytes are OR-ed to skip releases when none owns a buffer.
void BodyEmitter::release_body_values() {
    const auto is_string = [&](Ref type) {
        return types::storage_class(mod_.pool, type) == types::StorageClass::String;
    };
    const auto each_string = [&](const auto& visit) {
        for (uint32_t i = 0; i < frame_slots_.size(); ++i) {
            // Ref formals borrow the caller's storage and must not be freed here.
            if (frame_slots_[i].is_string && !frame_slots_[i].is_ref) {
                visit(frame_field(i));
            }
        }
        for (const auto& [temp, type] : member_.temps) {
            if (is_string(type)) {
                visit(temp);
            }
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
        each_string([&](llvm::Value* slot) { destroy_value(mod_.pool.string_type, slot); });
        b_.CreateBr(done);
        b_.SetInsertPoint(done);
    }
    const auto release_rest = [&](Ref type, llvm::Value* slot) {
        // Unregister every container from the collector before freeing it.
        emit_gc_container_roots(GcRootOp::Remove, type, slot);
        destroy_value(type, slot);
    };
    for (uint32_t i = 0; i < frame_slots_.size(); ++i) {
        const FrameSlot& s = frame_slots_[i];
        if (!s.is_ref && !s.is_string && has_heap_leaf(s.ir_type)) {
            release_rest(s.ir_type, frame_field(i));
        }
    }
    for (const auto& [temp, type] : member_.temps) {
        if (!is_string(type) && has_heap_leaf(type)) {
            release_rest(type, temp);
        }
    }
}

void BodyEmitter::begin_subroutine(FunctionId id) {
    const Function& f = mod_.function(id);
    cur_fn_           = &f;
    body_facts_       = &design_.facts_.functions[static_cast<uint32_t>(id)];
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
    release_body_values();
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

void BodyEmitter::lower_task(FunctionId id) {
    const Function& f = mod_.function(id);
    coro_.emplace();
    begin_subroutine(id);
    auto* const ptr_ty = raw_ptr_ty();
    wheel_             = fn_->getArg(sig_->wheel);
    wheel_->setName("wheel");

    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn_));
    open_coroutine(design_.queries_->frame_may_hold_gc_ref(f));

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
    assert((f.disable_target == kNoDisableTarget || !f.is_fork_child) && (f.fork_targets.empty() || f.is_fork_child) &&
           "a `disable` target is a called task, and only a fork branch joins the lists around a fork");
    if (f.disable_target != kNoDisableTarget) {
        coro().disable_nodes.emplace_back(f.disable_target, entry_alloca(design_.disable_node_ty(), "disable_node"));
    }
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
    completes_pcb_         = f.is_fork_child || postponed;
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
        pcb_ = completes_pcb_ ? b_.CreateCall(RUNTIME_FN(rt_proc_alloc), { caller }) : caller;
        if (completes_pcb_) {
            emit_proc_publish_rng();
        }
    }
    // LRM 9.6.2. Join enclosing block target lists in the ramp so a disable hits queued children.
    // Publish a 1 scheduled flag while queued so force-wake only marks without double-pushing.
    if (f.is_fork_child && design_.design_uses_disable_ && !f.fork_targets.empty()) {
        llvm::Value* const spawn_sched = entry_alloca(sched_word_ty(), "spawn_sched");
        b_.CreateStore(b_.getInt64(1), spawn_sched);
        for (const uint32_t target : f.fork_targets) {
            llvm::Value* node = entry_alloca(design_.disable_node_ty(), "fork_node");
            emit_disable_link(target, node, spawn_sched, /*ends_thread=*/true);
            coro().disable_nodes.emplace_back(target, node);
        }
    }

    suspend_ramp();
    // The completion epilogue and the final suspend are shared by the
    // fall-through end and every explicit `return` (lower_ret branches here).
    auto* epilogue_bb = llvm::BasicBlock::Create(ctx_, "task.epilogue", fn_);
    auto* final_bb    = llvm::BasicBlock::Create(ctx_, "coro.final", fn_);
    coro().exit_bb    = epilogue_bb;

    open_frame();
    open_activation();
    // A fork child or a runtime-ramped body is its own thread: publish its generation.
    if (gen_slot_ != nullptr && run != DesignQueries::BodyRun::Called) {
        store_gen(b_.CreateLoad(raw_ptr_ty(), gen_slot_));
    }
    if (f.is_fork_child && !coro().disable_nodes.empty()) {
        // The body is starting: publish the real scheduled flag in place of the one the
        // ramp held at 1 ...
        for (const auto& [target, node] : coro().disable_nodes) {
            b_.CreateStore(sched_ptr_, b_.CreateStructGEP(design_.disable_node_ty(), node, 4));
        }
        // Exit immediately if disabled while queued, before any other poll runs.
        for (const auto& [target, node] : coro().disable_nodes) {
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
    close_activation([&] {
        if (f.disable_target == kNoDisableTarget) {
            emit_copyout();
            return;
        }
        // LRM 9.6.2. Skip copy-out on abort; still resume the caller.
        auto* skip = llvm::BasicBlock::Create(ctx_, "task.copyout.skip", fn_);
        auto* copy = llvm::BasicBlock::Create(ctx_, "task.copyout", fn_);
        llvm::Value* aborted = b_.CreateLoad(
          b_.getInt32Ty(), b_.CreateStructGEP(design_.disable_node_ty(), coro().disable_nodes.front().second, 5));
        if (design_.design_uses_status_ && pcb_ != nullptr) {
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
    });
    auto* const  null   = llvm::ConstantPointerNull::get(ptr_ty);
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
    close_coroutine();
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
                break;
            case Passing::Container:
                // What an inout is passed is a temporary of the caller with no use until the
                // copy-out, so its elements can move in, unless a `disable` of this subroutine
                // skips the copy-out (LRM 9.6.2): the actual then gets what is left there.
                if (formal.dir == ArgDir::Inout && cur_fn_->disable_target == kNoDisableTarget &&
                    (!is_queue_type(formal.type) || queue_type_bound(formal.type) == 0)) {
                    move_value(formal.type, frame_field(k), fn_->getArg(formal.first));
                    break;
                }
                // A bounded formal truncates what the actual holds. No call site is in
                // scope in a prologue, so the report points at the subroutine.
                assign_value(formal.type,
                             frame_field(k),
                             fn_->getArg(formal.first),
                             { .at   = resolve_ ? resolve_(cur_fn_->span) : SourceText{ .where = "<unknown>" },
                               .name = cur_fn_->name + " argument " + std::to_string(k + 1) });
                break;
            case Passing::Storage:
            case Passing::String:
                assign_value(formal.type, frame_field(k), fn_->getArg(formal.first), {});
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
        if (!formal.copied_out()) {
            continue;
        }
        llvm::Value* const out = fn_->getArg(formal.first);
        // The caller's temporary may be design state, which the caller cannot have
        // remembered for a store that happens now.
        const auto note = [&] {
            if (design_.queries_->reaches_class_handle(formal.type)) {
                emit_gc_note_ref_store(out, nullptr, storage_.extent(formal.type).bytes);
            }
        };
        switch (formal.how) {
            case Passing::Storage:
            case Passing::Container:
            case Passing::String:
                note();
                // Nothing reads the formal after this: the epilogue only releases it.
                move_value(formal.type, out, frame_field(k));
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
        b_.CreateBr(leave_blocks(0, coro().exit_bb));
        return;
    }
    b_.CreateBr(leave_blocks(0, fn_exit_->copyout_bb));
}

// Whether the string, container or aggregate of `value`, at `src`, can be moved into a
// result of type `type`: nothing reads it once the body has returned, and the assignment
// would leave all of it.
bool BodyEmitter::dies_at_return(Index value, const llvm::Value* src, Ref type) const {
    // What a call, a pop or a string operator produced is in a temporary of the body's.
    for (const auto& [temp, held] : member_.temps) {
        if (temp == src) {
            return assignment_keeps_value(type, held);
        }
    }
    // Otherwise only a whole local dies with the body. A string's value is a load of the
    // variable; anything else is the variable's place.
    const Index place = ir_->tag(value) == Inst::Tag::Load ? ir_->payload(value).unary : value;
    if (ir_->tag(place) != Inst::Tag::Local) {
        return false;
    }
    const uint32_t k = ir_->payload(place).local.index;
    // A ref formal is the caller's variable, and an output or inout formal is still to be
    // copied out.
    const bool copied_out = k < sig_->formals.size() && sig_->formals[k].copied_out();
    return !frame_slots_[k].is_ref && !copied_out && assignment_keeps_value(type, cur_fn_->local_types[k]);
}

// LRM 13.5.1. Deliver the result before copying out output and inout formals.
void BodyEmitter::lower_ret(Index value) {
    if (sig_->result != Signature::none) {
        llvm::Value* const out  = fn_->getArg(sig_->result);
        const Ref          type = cur_fn_->return_type;
        llvm::Value* const src  = value_ptr(value, type);
        // Otherwise the value may be one the epilogue releases, so it is copied now.
        if (dies_at_return(value, src, type)) {
            move_value(type, out, src);
        } else if (sig_->returns == Passing::Storage) {
            // A struct or array result reports a failed allocation without a location.
            assign_value(type, out, src, {});
        } else {
            assign_value(type, out, src, { .at = loc_text(value), .name = cur_fn_->name + " result" });
        }
        b_.CreateBr(leave_blocks(0, fn_exit_->copyout_bb));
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
    b_.CreateBr(leave_blocks(0, fn_exit_->copyout_bb));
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
        // The receiver implements the interface, since its handle has that type (LRM 8.26.5).
        llvm::Constant* iface   = design_.iface_table_identity(mod_.iface_class(vci.class_ref)->table_id);
        llvm::Value*    methods = b_.CreateCall(RUNTIME_FN(rt_iface_methods), { load_ifaces(vptr), iface });
        return b_.CreateLoad(raw_ptr_ty(), b_.CreateConstInBoundsGEP1_32(raw_ptr_ty(), methods, vci.iface_index));
    }
    llvm::Value* slot = b_.CreateGEP(raw_ptr_ty(), vptr, { b_.getInt32(vci.slot) });
    return b_.CreateLoad(raw_ptr_ty(), slot);
}

llvm::Value* BodyEmitter::load_ifaces(llvm::Value* vptr) {
    return b_.CreateLoad(raw_ptr_ty(),
                         b_.CreateGEP(b_.getInt8Ty(), vptr, b_.getInt64(desc_field_vptr_offset(kDescIfaces))));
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

} // namespace clotho::ir::backend
