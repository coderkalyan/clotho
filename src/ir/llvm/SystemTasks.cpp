
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// -- Functional coverage (LRM 19) --
// rt_cover_init validates these struct sizes against Coverage.h.

static uint32_t cover_bin_kind(CoverBinKind kind) {
    switch (kind) {
        case CoverBinKind::Normal:
            return RT_COVER_BIN_NORMAL;
        case CoverBinKind::Ignore:
            return RT_COVER_BIN_IGNORE;
        case CoverBinKind::Illegal:
            return RT_COVER_BIN_ILLEGAL;
        case CoverBinKind::Default:
            return RT_COVER_BIN_DEFAULT;
    }
    llvm_unreachable("every bin kind has a runtime kind");
}

// Empty list yields null (paired with a zero count).
llvm::Constant* Emitter::cover_array(llvm::StructType*                   row_ty,
                                     const std::vector<llvm::Constant*>& rows,
                                     const std::string&                  nm) {
    if (rows.empty()) {
        return llvm::Constant::getNullValue(raw_ptr_ty());
    }
    auto* arr_ty = llvm::ArrayType::get(row_ty, rows.size());
    return new llvm::GlobalVariable(env_->llmod,
                                    arr_ty,
                                    /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage,
                                    llvm::ConstantArray::get(arr_ty, rows),
                                    nm);
}

// Null comment means none; null name means unset (use generated name).
llvm::Constant* BodyEmitter::cover_string(const std::string& s) {
    if (s.empty()) {
        return llvm::Constant::getNullValue(raw_ptr_ty());
    }
    return b_.CreateGlobalString(s);
}

llvm::Constant* BodyEmitter::cover_config_global() {
    if (auto* g = env_->llmod.getNamedGlobal("clotho.cover.config")) {
        return g;
    }
    std::vector<llvm::Constant*> types;
    types.reserve(mod_.cover_types.size());
    for (size_t ti = 0; ti < mod_.cover_types.size(); ++ti) {
        const CoverType&             ct = mod_.cover_types[ti];
        const std::string            tn = "clotho.cover." + std::to_string(ti);
        std::vector<llvm::Constant*> points;
        points.reserve(ct.points.size());
        for (size_t pi = 0; pi < ct.points.size(); ++pi) {
            const CoverPoint&            cp = ct.points[pi];
            const std::string            pn = tn + "." + std::to_string(pi);
            std::vector<llvm::Constant*> bins;
            bins.reserve(cp.bins.size());
            for (size_t bi = 0; bi < cp.bins.size(); ++bi) {
                const CoverBin&              cb = cp.bins[bi];
                std::vector<llvm::Constant*> ranges;
                ranges.reserve(cb.ranges.size());
                for (const CoverRange& r : cb.ranges) {
                    ranges.push_back(
                      llvm::ConstantStruct::get(cover_range_ty(), { b_.getInt64(r.lo), b_.getInt64(r.hi) }));
                }
                bins.push_back(llvm::ConstantStruct::get(
                  cover_bin_ty(),
                  { b_.CreateGlobalString(cb.name),
                    b_.getInt32(cover_bin_kind(cb.kind)),
                    b_.getInt32(static_cast<uint32_t>(cb.ranges.size())),
                    cover_array(cover_range_ty(), ranges, pn + "." + std::to_string(bi) + ".ranges") }));
            }
            points.push_back(llvm::ConstantStruct::get(cover_point_ty(),
                                                       { b_.CreateGlobalString(cp.name),
                                                         b_.CreateGlobalString(cp.banner),
                                                         b_.getInt32(static_cast<uint32_t>(cp.bins.size())),
                                                         cover_array(cover_bin_ty(), bins, pn + ".bins"),
                                                         b_.getInt32(cp.weight),
                                                         b_.getInt32(cp.goal),
                                                         b_.getInt32(cp.at_least),
                                                         b_.getInt32(cp.is_signed ? 1u : 0u),
                                                         cover_string(cp.inst_comment),
                                                         cover_string(cp.type_comment),
                                                         b_.getInt32(cp.type_weight),
                                                         b_.getInt32(cp.type_goal) }));
        }
        types.push_back(llvm::ConstantStruct::get(
          cover_type_ty(),
          { b_.CreateGlobalString(ct.name),
            b_.CreateGlobalString(ct.banner),
            b_.getInt32(static_cast<uint32_t>(ct.points.size())),
            cover_array(cover_point_ty(), points, tn + ".points"),
            b_.getInt32(ct.weight),
            b_.getInt32(ct.type_weight),
            b_.getInt32(ct.goal),
            b_.getInt32(ct.per_instance ? 1u : 0u),
            b_.getInt32(ct.at_least),
            // An empty option.name is still a name; only an unset one is null.
            ct.inst_name.has_value() ? static_cast<llvm::Constant*>(b_.CreateGlobalString(*ct.inst_name))
                                     : llvm::Constant::getNullValue(raw_ptr_ty()),
            cover_string(ct.inst_comment),
            cover_string(ct.type_comment),
            b_.getInt32(ct.type_goal) }));
    }
    llvm::Constant* path = config_.coverage_report.empty()
                             ? llvm::Constant::getNullValue(raw_ptr_ty())
                             : llvm::cast<llvm::Constant>(b_.CreateGlobalString(config_.coverage_report));
    auto*           dl   = &env_->llmod.getDataLayout();
    auto*           init =
      llvm::ConstantStruct::get(cover_config_ty(),
                                { cover_array(cover_type_ty(), types, "clotho.cover.types"),
                                  b_.getInt32(static_cast<uint32_t>(types.size())),
                                  b_.getInt32(static_cast<uint32_t>(dl->getTypeAllocSize(cover_type_ty()))),
                                  b_.getInt32(static_cast<uint32_t>(dl->getTypeAllocSize(cover_point_ty()))),
                                  b_.getInt32(static_cast<uint32_t>(dl->getTypeAllocSize(cover_bin_ty()))),
                                  b_.getInt32(static_cast<uint32_t>(dl->getTypeAllocSize(cover_range_ty()))),
                                  path });
    return new llvm::GlobalVariable(env_->llmod, cover_config_ty(), /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage, init,
                                    "clotho.cover.config");
}

void BodyEmitter::lower_timeformat(Index i) {
    const auto   info  = ir_->extra_data<TimeFormatInfo>(ir_->payload(i).extra);
    llvm::Value* units = cast(must_of(info.units), 32, true);
    llvm::Value* prec  = cast(must_of(info.precision), 32, true);
    llvm::Value* width = cast(must_of(info.min_width), 32, true);

    llvm::Value* sfx_ptr = nullptr;
    llvm::Value* sfx_len = nullptr;
    if (info.suffix_value != kNoFormatValue) {
        llvm::Value* handle = str_of(info.suffix_value);
        sfx_ptr             = b_.CreateCall(RUNTIME_FN(rt_string_data), { handle });
        sfx_len             = b_.CreateTrunc(b_.CreateCall(RUNTIME_FN(rt_string_len), { handle }), b_.getInt32Ty());
    } else {
        const TextArg suffix = const_text(ir_->extra_bytes(info.suffix, info.suffix_len));
        sfx_ptr              = suffix.ptr;
        sfx_len              = suffix.len;
    }
    b_.CreateCall(RUNTIME_FN(rt_timeformat_set), { units, prec, sfx_ptr, sfx_len, width });
}

// LRM 21.2.2. Ramp only; resumed in Postponed. Uses the shared null record.
void BodyEmitter::lower_strobe_pend(Index i) {
    const auto      info = ir_->extra_data<StrobePendInfo>(ir_->payload(i).extra);
    llvm::Function* cf   = design_.sym(design_.fn_decls_[static_cast<uint32_t>(info.func)]);

    llvm::Value* const record  = callee_record(info.func);
    const Caller       caller  = this_caller();
    CallArgs           call    = begin_call(design_.signature(info.func), caller, design_.pend_record_slot());
    llvm::Value*       hdl     = emit_call(call, cf, record);
    emit_trace_spawn(b_, hdl, RT_TRACE_ORG_STROBE, trace_here(), in_coroutine_body() ? coro().handle : nullptr);
    b_.CreateCall(RUNTIME_FN(rt_strobe_pend), { hdl });
}

// LRM 4.4.2.5. Ramp only; pushed to the reactive ring. Uses the shared null record.
void BodyEmitter::lower_reactive_pend(Index i) {
    const auto      info = ir_->extra_data<StrobePendInfo>(ir_->payload(i).extra);
    llvm::Function* cf   = design_.sym(design_.fn_decls_[static_cast<uint32_t>(info.func)]);

    llvm::Value* const record = callee_record(info.func);
    // LRM 4.4.2.5. Action blocks are always reactive-home, not inherited from Observed.
    const Caller caller{
        .rng = rng_slot_, .wheel = wheel_, .process = proc_arg(), .home = b_.getInt8(kReactiveHomeTag)
    };
    CallArgs     call = begin_call(design_.signature(info.func), caller, design_.pend_record_slot());
    llvm::Value* hdl  = emit_call(call, cf, record);
    emit_trace_spawn(b_, hdl, RT_TRACE_ORG_PEND, trace_here(), in_coroutine_body() ? coro().handle : nullptr);
    emit_trace_wake(b_, hdl, { .kind = RT_TRACE_PEND, .ring = b_.getInt32(RT_TRACE_QUEUE_REACTIVE) });
    emit_reactive_push(b_, hdl);
}

// LRM 21.2.3. $monitoron displays the active list at once. rt_monitor_on returns the
// body of that list, or null when none is set up; the body runs here, as the
// Postponed drain runs it (monitor bodies never suspend), and its emit prints it
// unconditionally. The flag is set even when no body runs.
void BodyEmitter::lower_monitor_on() {
    llvm::Value* ramp = b_.CreateCall(RUNTIME_FN(rt_monitor_on), {});
    if (!design_.design_uses_monitor_) {
        return;
    }
    auto*        fn      = b_.GetInsertBlock()->getParent();
    auto*        run_bb  = llvm::BasicBlock::Create(ctx_, "monitoron.run", fn);
    auto*        cont_bb = llvm::BasicBlock::Create(ctx_, "monitoron.cont", fn);
    auto*        ptr_ty  = llvm::PointerType::getUnqual(ctx_);
    llvm::Value* null    = llvm::ConstantPointerNull::get(ptr_ty);
    b_.CreateCondBr(b_.CreateICmpNE(ramp, null), run_bb, cont_bb);
    b_.SetInsertPoint(run_bb);
    // Same caller as the Postponed drain's monitor run, rather than this process's.
    const Caller caller{
        .rng = design_.sym(design_.rng_global_), .wheel = wheel_, .process = null, .home = b_.getInt8(0)
    };
    // The body never suspends, so the call needs no coroutine slot: an always body that is not a
    // coroutine has none.
    llvm::Value* record = entry_alloca(ptr_ty, "monitor.record");
    b_.CreateStore(null, record);
    // CallArgs refers to its signature, so the signature is a named local.
    const Signature sig    = plain_task_convention(mod_);
    CallArgs        call   = begin_call(sig, caller, record);
    llvm::Value*    active = b_.CreateCall(RUNTIME_FN(rt_monitor_active_record), {});
    llvm::Value*    hdl    = emit_call(call, ramp, active);
    emit_trace_spawn(b_, hdl, RT_TRACE_ORG_MONITOR, trace_here(), in_coroutine_body() ? coro().handle : nullptr);
    emit_trace_dispatch(b_, hdl, RT_TRACE_INLINE);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { hdl });
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { hdl });
    b_.CreateBr(cont_bb);
    b_.SetInsertPoint(cont_bb);
}

// LRM 16.17. Drained whole and emptied (not a ring).
llvm::GlobalVariable* DesignEmitter::expect_queue(uint32_t monitor) {
    if (const auto it = decls_.expect_queue.find(monitor); it != decls_.expect_queue.end()) {
        return it->second;
    }
    ensure_reactive_queue();
    auto* ty = llvm::PointerType::getUnqual(ctx_);
    auto* gv = new llvm::GlobalVariable(root_env_.llmod, ty, false, llvm::GlobalValue::InternalLinkage,
                                        llvm::ConstantPointerNull::get(ty),
                                        "clotho.expect" + std::to_string(monitor));
    decls_.expect_queue.emplace(monitor, gv);
    return gv;
}

llvm::Value* BodyEmitter::expect_queue_ptr(uint32_t monitor) {
    const auto [owner, ordinal] = design_.tree_.expect_home(monitor);
    if (owner == SignalSlot::no_anchor) {
        return design_.sym(design_.expect_queue(monitor));
    }
    if (owner != own_anchor_) {
        design_.taint("names the `expect` queue of another instance");
        return design_.sym(design_.expect_queue(monitor));
    }
    design_.ensure_reactive_queue();
    return own_field(RecordPart::Expect, ordinal);
}

llvm::Value* BodyEmitter::expect_trace_id(uint32_t monitor) {
    const auto [owner, ordinal] = design_.tree_.expect_home(monitor);
    (void)ordinal;
    if (owner != SignalSlot::no_anchor && owner == own_anchor_) {
        return own_ctx_ != nullptr ? static_cast<llvm::Value*>(own_ctx_)
                                   : static_cast<llvm::Value*>(design_.ensure_ctx(owner));
    }
    return expect_queue_ptr(monitor);
}

// LRM 16.17. Stored untagged because lower_expect_wake always pushes to the reactive ring.
void BodyEmitter::lower_expect_wait(Index i) {
    if (in_subroutine()) {
        internal_error("internal: `expect` inside a task or function"); // lowering refuses it
    }
    const auto info = ir_->extra_data<ExpectInfo>(ir_->payload(i).extra);
    llvm::Value* q  = expect_queue_ptr(info.monitor);

    auto*        ptr  = llvm::PointerType::getUnqual(ctx_);
    auto*        null = llvm::ConstantPointerNull::get(ptr);
    llvm::Value* node = proc_wait_node();
    auto*        park = llvm::BasicBlock::Create(ctx_, "expect.park", fn_);
    auto*        done = llvm::BasicBlock::Create(ctx_, "expect.over", fn_);
    // Untagged: the wake pushes onto the reactive ring whatever region the thread runs in.
    emit_wait_link(node, q, coro().handle);
    b_.CreateBr(park);

    b_.SetInsertPoint(park);
    // Clear scheduled flag so a later event wake is not dropped.
    emit_arm_wake_word();
    emit_suspend("expect.resume", { .kind = RT_TRACE_CTL_EXPECT, .rec = trace_on() ? expect_trace_id(info.monitor) : nullptr });
    llvm::Value* owner = b_.CreateLoad(ptr, b_.CreateStructGEP(event_node_ty(), node, kNodeOwner));
    emit_proc_wait_woken(b_.CreateICmpEQ(owner, null), [&] { emit_proc_unlink_node(node); }, park, done);

    b_.SetInsertPoint(done);
    // LRM 24.3.1. Update home region after the suspend so subsequent parks stay in Reactive.
    b_.CreateStore(b_.getInt8(kReactiveHomeTag), home_ptr());
}

// Pushed after the step's action blocks so `expect` actions run before waiters resume.
void BodyEmitter::lower_expect_wake(Index i) {
    const auto&  p      = ir_->payload(i).op_monitor;
    auto*        ptr_ty = llvm::PointerType::getUnqual(ctx_);

    auto* drain = llvm::BasicBlock::Create(ctx_, "expect.drain", fn_);
    auto* done  = llvm::BasicBlock::Create(ctx_, "expect.drain.done", fn_);

    b_.CreateCondBr(b_.CreateICmpNE(must_of(p.op), zero(1)), drain, done);

    b_.SetInsertPoint(drain);
    llvm::Value* q        = expect_queue_ptr(p.monitor);
    llvm::Value* trace_id = trace_on() ? expect_trace_id(p.monitor) : nullptr;
    llvm::Value* first    = b_.CreateLoad(ptr_ty, q);
    // Empty the list before waking, so a woken process re-entering `expect` is not swallowed.
    b_.CreateStore(llvm::ConstantPointerNull::get(ptr_ty), q);
    emit_wake_list(first, [&](llvm::Value* parked) {
        emit_trace_wake(b_, parked, { .kind = RT_TRACE_EXPECT, .obj = trace_id, .ring = b_.getInt32(RT_TRACE_QUEUE_REACTIVE) });
        emit_reactive_push(b_, parked);
    });
    b_.CreateBr(done);

    b_.SetInsertPoint(done);
}

// Pended bodies have no caller; the shared null slot avoids reading a freed parent frame.
llvm::Value* DesignEmitter::pend_record_slot() {
    if (decls_.pend_record_gv == nullptr) {
        auto* ptr_ty    = llvm::PointerType::getUnqual(ctx_);
        decls_.pend_record_gv = new llvm::GlobalVariable(root_env_.llmod,
                                                   ptr_ty,
                                                   false,
                                                   llvm::GlobalValue::InternalLinkage,
                                                   llvm::ConstantPointerNull::get(ptr_ty),
                                                   "clotho.pend_record");
    }
    return sym(decls_.pend_record_gv);
}

void BodyEmitter::emit_finish_exit() {
    has_finish_exit_ = true;
    if (coro_.has_value()) {
        b_.CreateBr(leave_blocks(0, coro().exit_bb));
        return;
    }
    if (!in_subroutine()) {
        llvm::Function* const fn = b_.GetInsertBlock()->getParent();
        if (member_.finish_bb == nullptr) {
            const llvm::IRBuilderBase::InsertPointGuard guard(b_);
            member_.finish_bb = llvm::BasicBlock::Create(ctx_, "finish.exit", fn);
            b_.SetInsertPoint(member_.finish_bb);
            release_body_values();
            b_.CreateRetVoid();
        }
        b_.CreateBr(leave_blocks(0, member_.finish_bb));
        return;
    }
    b_.CreateBr(leave_blocks(0, fn_exit_->teardown_bb));
}

void BodyEmitter::emit_stop_check(DesignQueries::Stops stops) {
    if (stops.finish) {
        emit_finish_check();
    }
    if (stops.kill) {
        emit_kill_check();
    }
}

void BodyEmitter::emit_finish_check() {
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* leave = llvm::BasicBlock::Create(ctx_, "finish.leave", fn);
    auto* go    = llvm::BasicBlock::Create(ctx_, "finish.cont", fn);
    b_.CreateCondBr(
      b_.CreateICmpNE(b_.CreateLoad(b_.getInt8Ty(), finishing_gv()), b_.getInt8(0)), leave, go);
    b_.SetInsertPoint(leave);
    emit_finish_exit();
    b_.SetInsertPoint(go);
}

void BodyEmitter::lower_finish(Index i) {
    const auto        info   = ir_->extra_data<FinishInfo>(ir_->payload(i).extra);
    const std::string banner = ir_->extra_bytes(info.banner, info.banner_len);
    llvm::Value*      now    = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    llvm::Value* args[] = { b_.CreateGlobalString(banner), now, b_.getInt32(info.arg) };

    b_.CreateCall(RUNTIME_FN(rt_finish_coop), args);
    if (info.stop != 0) {
        b_.CreateStore(b_.getInt8(rt_finishing_stop), finishing_gv());
    }
    // Emptying the active ring stops the settle wave at the drain's queue-empty edge.
    design_.ensure_active_queue();
    b_.CreateStore(b_.CreateLoad(b_.getInt32Ty(), design_.sym(design_.sched_state_.active_tail_gv)), design_.sym(design_.sched_state_.active_head_gv));
    if (design_.sched_state_.reactive_head_gv != nullptr) {
        b_.CreateStore(b_.CreateLoad(b_.getInt32Ty(), design_.sym(design_.sched_state_.reactive_tail_gv)),
                       design_.sym(design_.sched_state_.reactive_head_gv));
    }
    if (design_.sched_state_.reactive_cont_head_gv != nullptr) {
        b_.CreateStore(b_.CreateLoad(b_.getInt32Ty(), design_.sym(design_.sched_state_.reactive_cont_tail_gv)), design_.sym(design_.sched_state_.reactive_cont_head_gv));
    }
    if (design_.sched_state_.re_inactive_top_gv != nullptr) {
        b_.CreateStore(b_.getInt32(0), design_.sym(design_.sched_state_.re_inactive_top_gv));
    }
    emit_finish_exit();
    // LRM 20.2.
    auto* dead = llvm::BasicBlock::Create(ctx_, "finish.dead", fn_);
    b_.SetInsertPoint(dead);
}

// LRM 12.4.2, 12.5.3, 16.4.2.
void BodyEmitter::lower_case_viol(Index i) {
    const auto        info   = ir_->extra_data<CaseViolInfo>(ir_->payload(i).extra);
    const std::string banner = ir_->extra_bytes(info.banner, info.banner_len);
    llvm::Value*      now    = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    llvm::Value*      gen    = decls_.gen_gv != nullptr ? load_gen()
                                                  : llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    b_.CreateCall(RUNTIME_FN(rt_observed_case_violation),
                  { b_.CreateGlobalString(banner), now, b_.getInt32(info.kind), gen });
}

static_assert(static_cast<int>(Severity::Info) == RT_SEVERITY_INFO &&
              static_cast<int>(Severity::Warning) == RT_SEVERITY_WARNING &&
              static_cast<int>(Severity::Error) == RT_SEVERITY_ERROR &&
              static_cast<int>(Severity::Fatal) == RT_SEVERITY_FATAL &&
              static_cast<int>(Severity::Cover) == RT_SEVERITY_COVER);

// Banner pieces are joined by the runtime only when the report fires.
void BodyEmitter::lower_severity(Index i) {
    const auto        info   = ir_->extra_data<SeverityInfo>(ir_->payload(i).extra);
    // A check written out as a report: in an `attempt` body it always fails. The report is still
    // lowered, in code that does not run, for what follows it uses its values.
    if (info.fault != FaultKind::None) {
        check_attempt(info.fault, [&] { return b_.getFalse(); });
    }
    const std::string banner = ir_->extra_bytes(info.banner, info.banner_len);
    const std::string tail   = ir_->extra_bytes(info.tail, info.tail_len);
    const std::string fmt    = ir_->extra_bytes(info.fmt, info.fmt_len);

    auto*        null = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    llvm::Value* path = info.path != kNoIndex ? str_of(info.path) : static_cast<llvm::Value*>(null);
    llvm::Value* text = tail.empty() ? static_cast<llvm::Value*>(null) : b_.CreateGlobalString(tail);
    const std::span<const Index> args = ir_->region(info.args);
    llvm::Value*                 arr  = build_rt_args(args, ir_->words(info.signs));
    const TextArg                format = const_text(fmt);
    // Mark reports `cold` so block placement keeps them off the fall-through.
    const auto mark_cold = [&](llvm::CallInst* call) {
        if (info.level != static_cast<uint32_t>(Severity::Cover)) {
            call->addFnAttr(llvm::Attribute::Cold);
        }
    };
    if (info.defer == 0) {
        mark_cold(b_.CreateCall(RUNTIME_FN(rt_severity),
                                { b_.getInt32(static_cast<int32_t>(info.level)),
                                  b_.CreateGlobalString(banner),
                                  path,
                                  text,
                                  format.ptr,
                                  format.len,
                                  b_.getInt32(static_cast<uint32_t>(args.size())),
                                  arr }));
        return;
    }
    // LRM 16.4. defer==2 selects Postponed (final); defer==1 selects Observed (`#0`).
    llvm::Value* gen     = !in_subroutine()           ? defer_gen_ptr()
                           : decls_.gen_gv == nullptr ? nullptr
                           : gen_slot_ != nullptr ? static_cast<llvm::Value*>(b_.CreateLoad(raw_ptr_ty(), gen_slot_))
                                                  : load_gen();
    auto*        i64 = b_.getInt64Ty();
    llvm::Value* gen_val = static_cast<llvm::Value*>(b_.getInt64(0));
    if (gen != nullptr && !in_subroutine()) {
        gen_val = b_.CreateLoad(i64, gen);
    } else if (gen != nullptr) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* load = llvm::BasicBlock::Create(ctx_, "gen.load", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "gen.cont", fn);
        auto* pre  = b_.GetInsertBlock();
        b_.CreateCondBr(b_.CreateIsNull(gen), cont, load);
        b_.SetInsertPoint(load);
        llvm::Value* loaded = b_.CreateLoad(i64, gen);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
        llvm::PHINode* phi = b_.CreatePHI(i64, 2, "gen.val");
        phi->addIncoming(b_.getInt64(0), pre);
        phi->addIncoming(loaded, load);
        gen_val = phi;
    }
    llvm::Value* gen_arg =
      gen != nullptr ? gen
                     : static_cast<llvm::Value*>(null);
    mark_cold(b_.CreateCall(RUNTIME_FN(rt_defer_report),
                            { b_.getInt32(static_cast<int32_t>(info.level)),
                              b_.getInt64(info.defer == 2 ? 1 : 0),
                              gen_arg,
                              gen_val,
                              b_.CreateGlobalString(banner),
                              path,
                              text,
                              format.ptr,
                              format.len,
                              b_.getInt32(static_cast<uint32_t>(args.size())),
                              arr }));
}

void BodyEmitter::lower_fflush(Index i) {
    const auto&  p       = ir_->payload(i).op_imm;
    llvm::Value* desc    = cast(must_of(p.op), 32, true);
    llvm::Value* has_arg = b_.getInt32(p.imm != 0 ? 1 : 0);
    b_.CreateCall(RUNTIME_FN(rt_fflush), { desc, has_arg });
}

void BodyEmitter::lower_fopen_fd(Index i) {
    const auto&    p    = ir_->payload(i).binary;
    const AsciiArg n    = spill_ascii_arg(p.l, "fopen.name");
    const AsciiArg m    = spill_ascii_arg(p.r, "fopen.mode");
    llvm::Value*   desc = b_.CreateCall(RUNTIME_FN(rt_fopen_fd), { n.ptr, n.len, n.fwd, m.ptr, m.len, m.fwd });
    set_value(i, two_val(desc));
}

void BodyEmitter::lower_fopen_mcd(Index i) {
    const AsciiArg n    = spill_ascii_arg(ir_->payload(i).unary, "fopen.name");
    llvm::Value*   desc = b_.CreateCall(RUNTIME_FN(rt_fopen_mcd), { n.ptr, n.len, n.fwd });
    set_value(i, two_val(desc));
}

// imm==0 is no-arg $system() (passes has_arg=0).
void BodyEmitter::lower_system(Index i) {
    const auto&    p       = ir_->payload(i).op_imm;
    const AsciiArg c       = spill_ascii_arg(p.op, "system.cmd");
    llvm::Value*   has_arg = b_.getInt32(p.imm != 0 ? 1 : 0);
    llvm::Value*   rc      = b_.CreateCall(RUNTIME_FN(rt_system), { c.ptr, c.len, c.fwd, has_arg });
    set_value(i, two_val(rc));
}

// -- Functional coverage (LRM 19, 19.11.3) --
// Handles are opaque 2-state words and never traced roots.

llvm::Value* BodyEmitter::cover_type_value(uint32_t t) {
    const auto [owner, ordinal] = design_.tree_.cover_home(t);
    if (owner == SignalSlot::no_anchor) {
        return b_.getInt32(t);
    }
    if (owner == own_anchor_ && own_ctx_ != nullptr) {
        return ctx_field(owner, RecordPart::Cover, ordinal);
    }
    design_.taint("names a covergroup type of another instance");
    return b_.getInt32(t);
}

// The rt_crv_model of a CrvPart, from the CrvModelInfo its instruction holds.
llvm::Constant* BodyEmitter::crv_model_global(const RandInfo& info) {
    const CrvModelInfo model  = ir_->extra_data<CrvModelInfo>(info.model);
    auto* const        ptr    = llvm::PointerType::getUnqual(ctx_);
    auto* const        i32    = b_.getInt32Ty();
    auto* const        i64    = b_.getInt64Ty();
    const auto         global = [&](llvm::Constant* init, const char* label) {
        return new llvm::GlobalVariable(
          env_->llmod, init->getType(), /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init, label);
    };

    const std::string serialized = ir_->extra_bytes(model.model, model.model_size);
    auto* const       bytes      = llvm::ConstantDataArray::get(
      ctx_, llvm::ArrayRef(reinterpret_cast<const uint8_t*>(serialized.data()), serialized.size()));
    auto* const                  entry = llvm::StructType::get(ctx_, { ptr, ptr });
    std::vector<llvm::Constant*> entries;
    for (const CrvConstraintInfo& c : decode_run(ir_->extra_raw(), model.constraints)) {
        const auto       word = [](uint32_t low, uint32_t high) { return low | (static_cast<uint64_t>(high) << 32); };
        const SourceSpan span{ SourceLoc{ word(c.start_low, c.start_high) }, SourceLoc{ word(c.end_low, c.end_high) } };
        const SourceText text = resolve_ ? resolve_(span) : SourceText{ .where = "<unknown>" };
        entries.push_back(llvm::ConstantStruct::get(
          entry, { b_.CreateGlobalString(ir_->extra_bytes(c.block, c.block_size), "crv.block"), loc_global(text) }));
    }
    const std::string            all = ir_->extra_bytes(model.names, model.names_size);
    std::vector<llvm::Constant*> names;
    for (size_t at = 0; at < all.size(); at = all.find('\0', at) + 1) {
        names.push_back(b_.CreateGlobalString(all.c_str() + at, "crv.name"));
    }
    llvm::Constant* const name_table =
      names.empty() ? llvm::cast<llvm::Constant>(llvm::ConstantPointerNull::get(ptr))
                    : llvm::cast<llvm::Constant>(
                        global(llvm::ConstantArray::get(llvm::ArrayType::get(ptr, names.size()), names), "crv.names"));
    auto* const table = llvm::ConstantArray::get(llvm::ArrayType::get(entry, entries.size()), entries);
    return global(llvm::ConstantStruct::getAnon(
                    { global(bytes, "crv.bytes"),
                      llvm::ConstantInt::get(i64, model.model_size),
                      b_.CreateGlobalString(ir_->extra_bytes(model.class_name, model.class_size), "crv.class"),
                      global(table, "crv.constraints"),
                      llvm::ConstantInt::get(i32, entries.size()),
                      llvm::ConstantInt::get(i32, model.variables),
                      llvm::ConstantInt::get(i32, model.blocks),
                      name_table,
                      llvm::ConstantInt::get(i32, names.size()),
                      llvm::ConstantInt::get(i32, model.chooses_sizes),
                      llvm::ConstantInt::get(i32, model.rank),
                      llvm::ConstantInt::get(i32, model.soft) }),
                  "crv.model");
}

// A step of a randomize() session: a call into runtime/Randomize.cpp.
void BodyEmitter::lower_rand(Index i) {
    const auto                   info = ir_->extra_data<RandInfo>(ir_->payload(i).extra);
    const std::span<const Index> args = ir_->region(info.args);
    const auto                   word = [&](size_t k) { return cast(must_of(args[k]), 64, false); };
    const auto                   u32  = [&](size_t k) { return cast(must_of(args[k]), 32, false); };
    const auto                   addr = [&](size_t k) { return slot_ptr(place(args[k], Access::Create).unguarded()); };
    const auto                   call = [&](llvm::FunctionCallee f, llvm::ArrayRef<llvm::Value*> a) {
        llvm::Value* const result = b_.CreateCall(f, a);
        if (ir_->tag(i) == Inst::Tag::RandQuery) {
            set_value(i, two_val(result));
        }
        return result;
    };
    // Every exit ends the session until its End (leave_blocks).
    const auto begin = [&](llvm::FunctionCallee f, llvm::ArrayRef<llvm::Value*> a) {
        llvm::AllocaInst* const token = entry_alloca(b_.getInt64Ty(), "rand.session");
        LlvmBuilder             ab(token->getParent(), std::next(token->getIterator()));
        ab.CreateStore(ab.getInt64(0), token);
        b_.CreateStore(call(f, a), token);
        open_sessions_.push_back({ .token = token });
    };
    switch (info.op) {
        case RandOp::Call: {
            llvm::Constant* names = llvm::ConstantPointerNull::get(raw_ptr_ty());
            if (args.size() > 1) {
                std::vector<llvm::Constant*> words;
                words.reserve(args.size() - 1);
                for (size_t k = 1; k < args.size(); ++k) {
                    words.push_back(llvm::cast<llvm::Constant>(word(k)));
                }
                auto* const type = llvm::ArrayType::get(b_.getInt64Ty(), words.size());
                names            = new llvm::GlobalVariable(env_->llmod,
                                                            type,
                                                            /*isConstant=*/true,
                                                            llvm::GlobalValue::PrivateLinkage,
                                                            llvm::ConstantArray::get(type, words),
                                                            "rand.names");
            }
            const bool            located = !llvm::cast<llvm::ConstantInt>(word(0))->isZero();
            llvm::Constant* const at = located ? loc_global(loc_text(i)) : llvm::ConstantPointerNull::get(raw_ptr_ty());
            auto* const           record = llvm::ConstantStruct::getAnon({ at, names });
            auto* const table  = new llvm::GlobalVariable(env_->llmod,
                                                          record->getType(),
                                                          /*isConstant=*/true,
                                                          llvm::GlobalValue::PrivateLinkage,
                                                          record,
                                                          "rand.call");
            set_value(i, two_val(b_.CreatePtrToInt(table, b_.getInt64Ty())));
            return;
        }
        case RandOp::Begin:
            begin(RUNTIME_FN(rt_rand_begin), { b_.CreateIntToPtr(word(0), raw_ptr_ty()), word(1), addr(2) });
            return;
        case RandOp::BeginScope:
            begin(RUNTIME_FN(rt_rand_begin_scope), { b_.CreateIntToPtr(word(0), raw_ptr_ty()), word(1) });
            return;
        case RandOp::End:
            assert(!open_sessions_.empty() && "a session is open");
            emit_rand_end(word(0), word(1));
            b_.CreateStore(b_.getInt64(0), open_sessions_.back().token);
            open_sessions_.pop_back();
            return;
        case RandOp::Next:
            call(RUNTIME_FN(rt_rand_next), { word(0) });
            return;
        case RandOp::Ask:
            call(RUNTIME_FN(rt_rand_ask), { word(0) });
            return;
        case RandOp::Key:
            call(RUNTIME_FN(rt_rand_key), { word(0) });
            return;
        case RandOp::Index:
            call(RUNTIME_FN(rt_rand_index), { word(0) });
            return;
        case RandOp::Hook:
            call(RUNTIME_FN(rt_rand_hook), { word(0) });
            return;
        case RandOp::Rewalk:
            call(RUNTIME_FN(rt_rand_rewalk), { word(0) });
            return;
        case RandOp::At:
            call(RUNTIME_FN(rt_rand_at), { word(0), word(1) });
            return;
        case RandOp::Named:
            call(RUNTIME_FN(rt_rand_named), { word(0), word(1) });
            return;
        case RandOp::NameWord:
            call(RUNTIME_FN(rt_rand_names), { word(0), u32(1), u32(2) });
            return;
        case RandOp::LeftOut:
            call(RUNTIME_FN(rt_rand_left_out), { word(0), addr(1) });
            return;
        case RandOp::Take:
            call(RUNTIME_FN(rt_rand_take), { word(0), addr(1) });
            return;
        case RandOp::Writable: {
            // What the store would test: an index or key on the way (LRM 7.4.5, 7.8.6).
            llvm::Value* const valid = place(args[0], Access::Probe).valid();
            set_value(i, two_val(valid != nullptr ? cast(valid, 64, false) : b_.getInt64(1)));
            return;
        }
        case RandOp::Root:
            call(RUNTIME_FN(rt_rand_root), { word(0), word(1) });
            return;
        case RandOp::Link:
            call(RUNTIME_FN(rt_rand_link), { word(0), word(1), u32(2), word(3) });
            return;
        case RandOp::Answer:
            call(RUNTIME_FN(rt_rand_answer), { word(0), word(1) });
            return;
        case RandOp::LeaveOut:
            call(RUNTIME_FN(rt_rand_leave_out), { word(0), addr(1) });
            return;
        case RandOp::SwapRng:
            call(RUNTIME_FN(rt_rand_swap), { word(0), addr(1) });
            return;
        case RandOp::QueueBound:
            set_value(i, two_val(queue_bound_of(place(args[0], Access::Probe))));
            return;
        case RandOp::CrvBegin:
            call(RUNTIME_FN(rt_crv_begin), { u32(0) });
            return;
        case RandOp::CrvRef:
            call(RUNTIME_FN(rt_crv_ref), { u32(0), word(1), u32(2), word(3), u32(4), u32(5), word(6) });
            return;
        case RandOp::CrvPut:
            call(RUNTIME_FN(rt_crv_put), { u32(0), word(1) });
            return;
        case RandOp::CrvDep:
            call(RUNTIME_FN(rt_crv_dep), { u32(0), u32(1), u32(2) });
            return;
        case RandOp::CrvSize:
            call(RUNTIME_FN(rt_crv_size), { u32(0), word(1), u32(2) });
            return;
        case RandOp::CrvBlock:
            call(RUNTIME_FN(rt_crv_block), { u32(0), word(1) });
            return;
        case RandOp::CrvMember:
            call(RUNTIME_FN(rt_crv_member), { word(0), u32(1) });
            return;
        case RandOp::CrvPart:
            call(RUNTIME_FN(rt_crv_part), { crv_model_global(info), word(0), word(1) });
            return;
        case RandOp::CrvShare:
            for (size_t k = 3; k < args.size(); ++k) {
                call(RUNTIME_FN(rt_crv_share_value), { word(k) });
            }
            call(RUNTIME_FN(rt_crv_share), { word(0), word(1), u32(2) });
            return;
        case RandOp::CrvHeld:
            call(RUNTIME_FN(rt_crv_held), { word(0) });
            return;
        case RandOp::CrvSolve:
            call(RUNTIME_FN(rt_crv_solve), { word(0), addr(1) });
            return;
        case RandOp::CrvResult:
            call(RUNTIME_FN(rt_crv_result), { word(0), word(1), u32(2), word(3), u32(4) });
            return;
        case RandOp::CrvValue:
            call(RUNTIME_FN(rt_crv_value), { word(0) });
            return;
        case RandOp::UseRng:
            call(RUNTIME_FN(rt_rand_use_rng), { word(0), addr(1) });
            return;
        case RandOp::CrvForget:
            call(RUNTIME_FN(rt_crv_forget), { word(0) });
            return;
        case RandOp::CrvMissing:
            call(RUNTIME_FN(rt_crv_missing), { u32(0) });
            return;
        case RandOp::NotCompiled: {
            const auto model = ir_->extra_data<CrvModelInfo>(info.model);
            call(RUNTIME_FN(rt_rand_not_compiled),
                 { b_.CreateGlobalString(ir_->extra_bytes(model.class_name, model.class_size)) });
            return;
        }
    }
}

void BodyEmitter::emit_rand_end(llvm::Value* session, llvm::Value* succeeded) {
    b_.CreateCall(RUNTIME_FN(rt_rand_end), { session, succeeded });
}

void BodyEmitter::lower_cover_query(Index i) {
    const auto info = ir_->extra_data<CoverInfo>(ir_->payload(i).extra);
    const auto args = ir_->region(info.args);
    const auto handle = [&]() -> llvm::Value* {
        if (args.empty()) {
            internal_error("internal: cover_query with no handle operand");
        }
        return cast(must_of(args[0]), 64, false);
    };
    const auto ival = [&](llvm::Value* v) { set_value(i, two_val(v)); };
    const auto hval = [&](llvm::Value* v) { set_value(i, two_val(v)); };
    switch (info.op) {
        case CoverOp::New: {
            if (args.empty() || args.size() > 2) {
                internal_error("internal: cover_query new takes a context and at most an instance path");
            }
            const std::string text = ir_->extra_bytes(info.text, info.text_len);
            llvm::Value* path = args.size() == 2 ? str_of(args[1])
                                                 : static_cast<llvm::Value*>(llvm::ConstantPointerNull::get(
                                                     llvm::PointerType::getUnqual(ctx_)));
            hval(b_.CreateCall(RUNTIME_FN(rt_cover_new),
                               { cover_type_value(info.type_idx),
                                 cast(must_of(args[0]), 64, false),
                                 path,
                                 b_.CreateGlobalString(text),
                                 b_.getInt64(text.size()) }));
            return;
        }
        case CoverOp::Ctx:
            hval(b_.CreateCall(RUNTIME_FN(rt_cover_ctx), { handle() }));
            return;
        case CoverOp::First:
            hval(b_.CreateCall(RUNTIME_FN(rt_cover_first), { cover_type_value(info.type_idx) }));
            return;
        case CoverOp::Next:
            hval(b_.CreateCall(RUNTIME_FN(rt_cover_next), { handle() }));
            return;
        case CoverOp::InstCoverage:
            set_value(i, real_plane(b_.CreateCall(RUNTIME_FN(rt_cover_inst_coverage), { handle() })));
            return;
        case CoverOp::InstCovered:
            ival(b_.CreateCall(RUNTIME_FN(rt_cover_inst_covered), { handle() }));
            return;
        case CoverOp::InstTotal:
            ival(b_.CreateCall(RUNTIME_FN(rt_cover_inst_total), { handle() }));
            return;
        case CoverOp::PointCoverage:
            set_value(i, real_plane(b_.CreateCall(RUNTIME_FN(rt_cover_point_coverage),
                                                  { handle(), b_.getInt32(info.point) })));
            return;
        case CoverOp::PointCovered:
            ival(b_.CreateCall(RUNTIME_FN(rt_cover_point_covered), { handle(), b_.getInt32(info.point) }));
            return;
        case CoverOp::PointTotal:
            ival(b_.CreateCall(RUNTIME_FN(rt_cover_point_total), { handle(), b_.getInt32(info.point) }));
            return;
        case CoverOp::TypeCoverage:
            set_value(i, real_plane(b_.CreateCall(RUNTIME_FN(rt_cover_type_coverage),
                                                  { cover_type_value(info.type_idx) })));
            return;
        case CoverOp::TypeCovered:
            ival(b_.CreateCall(RUNTIME_FN(rt_cover_type_covered), { cover_type_value(info.type_idx) }));
            return;
        case CoverOp::TypeTotal:
            ival(b_.CreateCall(RUNTIME_FN(rt_cover_type_total), { cover_type_value(info.type_idx) }));
            return;
        case CoverOp::TypePointCoverage:
            set_value(i, real_plane(b_.CreateCall(RUNTIME_FN(rt_cover_type_point_coverage),
                                                  { cover_type_value(info.type_idx), b_.getInt32(info.point) })));
            return;
        case CoverOp::TypePointCovered:
            ival(b_.CreateCall(RUNTIME_FN(rt_cover_type_point_covered),
                               { cover_type_value(info.type_idx), b_.getInt32(info.point) }));
            return;
        case CoverOp::TypePointTotal:
            ival(b_.CreateCall(RUNTIME_FN(rt_cover_type_point_total),
                               { cover_type_value(info.type_idx), b_.getInt32(info.point) }));
            return;
        case CoverOp::OptGet:
            if (args.size() != 2) {
                internal_error("internal: cover_query opt_get takes an option id");
            }
            set_value(i, two_val(b_.CreateCall(RUNTIME_FN(rt_cover_opt_get),
                                               { handle(), b_.getInt32(info.point), cast(must_of(args[1]), 32, false) })));
            return;
        case CoverOp::OptGetStr:
            if (args.size() != 2) {
                internal_error("internal: cover_query opt_get_str takes an option id");
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_opt_get_str),
                          { str_of(i), handle(), b_.getInt32(info.point), cast(must_of(args[1]), 32, false),
                            alloc_site_global(loc_text(i), "string") });
            return;
        case CoverOp::TypeOptGet:
            if (args.size() != 1) {
                internal_error("internal: cover_query type_opt_get takes an option id");
            }
            set_value(i, two_val(b_.CreateCall(RUNTIME_FN(rt_cover_type_opt_get),
                                               { cover_type_value(info.type_idx), b_.getInt32(info.point),
                                                 cast(must_of(args[0]), 32, false) })));
            return;
        case CoverOp::TypeOptGetStr:
            if (args.size() != 1) {
                internal_error("internal: cover_query type_opt_get_str takes an option id");
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_type_opt_get_str),
                          { str_of(i), cover_type_value(info.type_idx), b_.getInt32(info.point),
                            cast(must_of(args[0]), 32, false), alloc_site_global(loc_text(i), "string") });
            return;
        case CoverOp::DesignCoverage:
            set_value(i, real_plane(b_.CreateCall(RUNTIME_FN(rt_cover_design_coverage), {})));
            return;
        default:
            internal_error("internal: non-query op on a cover_query");
    }
}

void BodyEmitter::lower_cover_ctl(Index i) {
    const auto info = ir_->extra_data<CoverInfo>(ir_->payload(i).extra);
    const auto args = ir_->region(info.args);
    if (args.empty()) {
        internal_error("internal: cover_ctl with no handle operand");
    }
    llvm::Value* h = cast(must_of(args[0]), 64, false);
    switch (info.op) {
        case CoverOp::Check:
            emit_null_handle_check(h, i, NullKind::Covergroup);
            return;
        case CoverOp::Hit: {
            if (args.size() != 3) {
                internal_error("internal: cover_ctl hit takes a value and an x mask");
            }
            // LRM 19.5.3. Unknown-bit mask excludes x/z from automatic bins.
            b_.CreateCall(RUNTIME_FN(rt_cover_hit),
                          { h, b_.getInt32(info.point), cast(must_of(args[1]), 64, false),
                            cast(must_of(args[2]), 64, false) });
            return;
        }
        case CoverOp::Start:
            if (args.size() != 2) {
                internal_error("internal: cover_ctl start takes an enable");
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_start),
                          { h, cast(must_of(args[1]), 32, false) });
            return;
        case CoverOp::StartPoint:
            if (args.size() != 2) {
                internal_error("internal: cover_ctl start_point takes an enable");
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_start_point),
                          { h, b_.getInt32(info.point), cast(must_of(args[1]), 32, false) });
            return;
        case CoverOp::OptSet:
            if (args.size() != 3) {
                internal_error("internal: cover_ctl opt_set takes an option id and a value");
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_opt_set),
                          { h, b_.getInt32(info.point), cast(must_of(args[1]), 32, false), cast(must_of(args[2]), 64, true) });
            return;
        case CoverOp::OptSetStr: {
            if (args.size() != 3) {
                internal_error("internal: cover_ctl opt_set_str takes an option id and a string");
            }
            const AsciiArg s = spill_ascii_arg(args[2], "cover.opt");
            b_.CreateCall(RUNTIME_FN(rt_cover_opt_set_str),
                          { h, b_.getInt32(info.point), cast(must_of(args[1]), 32, false), s.ptr,
                            b_.CreateZExt(s.len, b_.getInt64Ty()) });
            return;
        }
        case CoverOp::TypeOptSet:
            if (args.size() != 2) {
                internal_error("internal: cover_ctl type_opt_set takes an option id and a value");
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_type_opt_set),
                          { cover_type_value(info.type_idx), b_.getInt32(info.point),
                            cast(must_of(args[0]), 32, false), cast(must_of(args[1]), 64, true) });
            return;
        case CoverOp::TypeOptSetStr: {
            if (args.size() != 2) {
                internal_error("internal: cover_ctl type_opt_set_str takes an option id and a string");
            }
            const AsciiArg s = spill_ascii_arg(args[1], "cover.type_opt");
            b_.CreateCall(RUNTIME_FN(rt_cover_type_opt_set_str),
                          { cover_type_value(info.type_idx), b_.getInt32(info.point),
                            cast(must_of(args[0]), 32, false), s.ptr, b_.CreateZExt(s.len, b_.getInt64Ty()) });
            return;
        }
        case CoverOp::SetName: {
            if (args.size() != 2) {
                internal_error("internal: cover_ctl set_inst_name takes a string");
            }
            const AsciiArg s = spill_ascii_arg(args[1], "cover.name");
            b_.CreateCall(RUNTIME_FN(rt_cover_set_inst_name),
                          { h, s.ptr, b_.CreateZExt(s.len, b_.getInt64Ty()) });
            return;
        }
        default:
            internal_error("internal: non-statement op on a cover_ctl");
    }
}

void BodyEmitter::lower_fclose(Index i) {
    llvm::Value* desc = cast(must_of(ir_->payload(i).unary), 32, true);
    b_.CreateCall(RUNTIME_FN(rt_fclose), { desc });
}

void BodyEmitter::lower_file_unary(Index i, llvm::FunctionCallee callee) {
    llvm::Value* fd = cast(must_of(ir_->payload(i).unary), 32, true);
    llvm::Value* r  = b_.CreateCall(callee, { fd });
    set_value(i, two_val(r));
}

void BodyEmitter::lower_ungetc(Index i) {
    const auto&  p  = ir_->payload(i).binary;
    llvm::Value* c  = cast(must_of(p.l), 32, true);
    llvm::Value* fd = cast(must_of(p.r), 32, true);
    llvm::Value* r  = b_.CreateCall(RUNTIME_FN(rt_ungetc), { c, fd });
    set_value(i, two_val(r));
}

void BodyEmitter::lower_fseek(Index i) {
    const auto&  p    = ir_->payload(i).op_extra;
    const auto   info = ir_->extra_data<FseekInfo>(p.extra);
    llvm::Value* fd   = cast(must_of(p.op), 32, true);
    llvm::Value* off  = cast(must_of(info.offset), 32, true);
    llvm::Value* op   = cast(must_of(info.operation), 32, true);
    llvm::Value* r    = b_.CreateCall(RUNTIME_FN(rt_fseek), { fd, off, op });
    set_value(i, two_val(r));
}

void BodyEmitter::lower_fgets(Index i) {
    const auto&    p    = ir_->payload(i).op_extra;
    const auto     info = ir_->extra_data<FgetsInfo>(p.extra);
    const TaskDest dst  = task_dest(p.op);
    llvm::Value*   fd   = cast(must_of(info.fd), 32, true);
    llvm::Value*   r    = nullptr;
    if (const auto* s = std::get_if<StringDest>(&dst)) {
        r = b_.CreateCall(RUNTIME_FN(rt_fgets_str),
                          { s->str, fd, b_.getInt32(info.limit), alloc_site_global(loc_text(i), "string") });
    } else {
        const auto& v = std::get<VectorDest>(dst);
        r             = b_.CreateCall(RUNTIME_FN(rt_fgets),
                                      { v.mm, v.z, b_.getInt32(v.width), fd, b_.getInt32(v.two_state ? 1u : 0u) });
    }
    set_value(i, two_val(r));
}

// Where a system task writes its result: the temporary the frontend made for it, which nothing
// waits on and which it assigns to the task's argument afterwards.
BodyEmitter::TaskDest BodyEmitter::task_dest(Index i) {
    assert((ir_->tag(i) == Inst::Tag::Local || ir_->tag(i) == Inst::Tag::Signal) && "a system task writes a variable");
    const LValue lv = place(i, Access::Create).unguarded();
    if (lv.is_string) {
        return StringDest{ lv_string_ptr(lv, StringUse::Write) };
    }
    llvm::Value* const mm = lv_mm_ptr(lv);
    if (const ValueType type = type_of(i); type.is_real) {
        return RealDest{ mm, type.width };
    }
    llvm::Value* const z =
      lv.has_z ? lv_z_ptr(lv) : llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    return VectorDest{ mm, z, lv.store_width, !lv.four_state };
}

BodyEmitter::TextArg BodyEmitter::const_text(const std::string& text) {
    return { b_.CreateGlobalString(text), b_.getInt32(static_cast<uint32_t>(text.size())) };
}

BodyEmitter::FormatArg BodyEmitter::format_arg(Index i, Index fmt_value, ExtraIndex fmt, uint32_t fmt_len, TickScale scale) {
    if (fmt_value == kNoFormatValue) {
        const TextArg text = const_text(ir_->extra_bytes(fmt, fmt_len));
        return { text.ptr, text.len, llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_)) };
    }
    llvm::StructType* sty = fmt_dyn_struct_ty();
    llvm::Value*      ctx = entry_alloca(sty, "fmt_dyn");
    b_.CreateStore(b_.getInt64(scale.value()), b_.CreateStructGEP(sty, ctx, 0));
    b_.CreateStore(alloc_site_global(loc_text(i), "format string"), b_.CreateStructGEP(sty, ctx, 1));
    llvm::Value* text = str_of(fmt_value);
    return { b_.CreateCall(RUNTIME_FN(rt_string_data), { text }),
             b_.CreateTrunc(b_.CreateCall(RUNTIME_FN(rt_string_len), { text }), b_.getInt32Ty()),
             ctx };
}

void BodyEmitter::lower_sformat(Index i) {
    const auto info = ir_->extra_data<SformatInfo>(ir_->payload(i).extra);

    const std::span<const Index> args = ir_->region(info.args);
    llvm::Value*                 arr  = build_rt_args(args, ir_->words(info.signs));
    llvm::Value*                 argc = b_.getInt32(static_cast<uint32_t>(args.size()));
    const FormatArg              f    = format_arg(i, info.fmt_value, info.fmt, info.fmt_len, info.tick_scale);
    // A string destination is the temporary for an array of byte: a string variable
    // takes the value of a sformatf.
    const TaskDest dest = task_dest(info.dst);
    if (const auto* s = std::get_if<StringDest>(&dest)) {
        b_.CreateCall(
          RUNTIME_FN(rt_sformat_str),
          { s->str, f.fmt, f.len, argc, arr, alloc_site_global(loc_text(i), "string"), f.dyn, b_.getInt32(1) });
        return;
    }
    const VectorDest dst = std::get<VectorDest>(dest);
    b_.CreateCall(
      RUNTIME_FN(rt_sformat),
      { dst.mm, dst.z, b_.getInt32(dst.width), f.fmt, f.len, argc, arr, b_.getInt32(dst.two_state ? 1u : 0u), f.dyn });
}

void BodyEmitter::lower_sformatf(Index i) {
    const auto info = ir_->extra_data<SformatfInfo>(ir_->payload(i).extra);

    const std::span<const Index> args = ir_->region(info.args);
    llvm::Value*                 arr  = build_rt_args(args, ir_->words(info.signs));
    const FormatArg f = format_arg(i, info.fmt_value, info.fmt, info.fmt_len, info.tick_scale);
    b_.CreateCall(RUNTIME_FN(rt_sformat_str),
                  { str_of(i),
                    f.fmt,
                    f.len,
                    b_.getInt32(static_cast<uint32_t>(args.size())),
                    arr,
                    alloc_site_global(loc_text(i), "string"),
                    f.dyn,
                    b_.getInt32(0) });
}

void BodyEmitter::lower_ferror(Index i) {
    const TaskDest dst = task_dest(ir_->payload(i).binary.l);
    llvm::Value*   fd  = cast(must_of(ir_->payload(i).binary.r), 32, true);
    llvm::Value*   r   = nullptr;
    if (const auto* s = std::get_if<StringDest>(&dst)) {
        r = b_.CreateCall(RUNTIME_FN(rt_ferror_str), { fd, s->str, alloc_site_global(loc_text(i), "string") });
    } else {
        const auto& v = std::get<VectorDest>(dst);
        r             = b_.CreateCall(RUNTIME_FN(rt_ferror),
                                      { fd, v.mm, v.z, b_.getInt32(v.width), b_.getInt32(v.two_state ? 1u : 0u) });
    }
    set_value(i, two_val(r));
}

// Fills the rt_scan_arg at `arg`. A 2-state target is narrow: it takes only the value (parsed
// x/z digits drop to 0, LRM 6.3.1).
void BodyEmitter::store_scan_arg(Index i, llvm::Value* arg, const TaskDest& dst) {
    llvm::StructType* const sty   = scan_arg_struct_ty();
    llvm::Value* const      none  = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    const auto              store = [&](uint32_t field, llvm::Value* v) {
        b_.CreateStore(v, b_.CreateStructGEP(sty, arg, field));
    };
    const auto              fill  = [&](const VectorDest& v, uint32_t flags, llvm::Value* str, llvm::Value* site) {
        store(rt_types::field_index<&rt_scan_arg::mm>, v.mm);
        store(rt_types::field_index<&rt_scan_arg::z>, v.z);
        store(rt_types::field_index<&rt_scan_arg::width>, b_.getInt32(v.width));
        store(rt_types::field_index<&rt_scan_arg::flags>, b_.getInt32(flags));
        store(rt_types::field_index<&rt_scan_arg::str>, str);
        store(rt_types::field_index<&rt_scan_arg::site>, site);
    };
    if (const auto* s = std::get_if<StringDest>(&dst)) {
        fill({ none, none, 0, false }, rt_scan_string, s->str, alloc_site_global(loc_text(i), "string"));
    } else if (const auto* r = std::get_if<RealDest>(&dst)) {
        fill({ r->real, none, r->width, false }, rt_scan_real, none, none);
    } else {
        const auto& v = std::get<VectorDest>(dst);
        fill(v, v.two_state ? rt_scan_narrow : 0, none, none);
    }
}

// Lower a $fscanf / $sscanf: build the rt_scan_arg[] array from the output variables, then
// call the runtime scanner with the source (an FD, or a spilled string for $sscanf).
void BodyEmitter::lower_scanf(Index i) {
    const auto        info = ir_->extra_data<ScanfInfo>(ir_->payload(i).extra);
    const std::string fmt  = ir_->extra_bytes(info.fmt, info.fmt_len);

    const std::span<const Index> outs = ir_->region(info.args);
    const auto                   n    = static_cast<uint32_t>(outs.size());
    llvm::StructType*            sty  = scan_arg_struct_ty();
    llvm::Value*                 arr  = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    if (n > 0) {
        arr = entry_alloca(llvm::ArrayType::get(sty, n), "scan_args");
        for (uint32_t k = 0; k < n; ++k) {
            store_scan_arg(i, b_.CreateConstInBoundsGEP1_32(sty, arr, k), task_dest(outs[k]));
        }
    }

    const TextArg format = const_text(fmt);
    llvm::Value*  r      = nullptr;
    if (ir_->tag(i) == Inst::Tag::Sscanf) {
        const AsciiArg s = spill_ascii_arg(info.source, "sscanf.buf");
        // A string has no unknown bits.
        llvm::Value* unknown = type_of(info.source).is_string ? b_.getFalse() : any_unknown(info.source);
        r                    = b_.CreateCall(RUNTIME_FN(rt_sscanf),
                                             { s.ptr,
                                               s.len,
                                               s.fwd,
                                               b_.CreateZExt(unknown, b_.getInt32Ty()),
                                               format.ptr,
                                               format.len,
                                               b_.getInt32(n),
                                               arr });
    } else {
        llvm::Value* fd = cast(must_of(info.source), 32, true);
        r               = b_.CreateCall(RUNTIME_FN(rt_fscanf), { fd, format.ptr, format.len, b_.getInt32(n), arr });
    }
    set_value(i, two_val(r));
}

void BodyEmitter::lower_test_plusargs(Index i) {
    const auto        info = ir_->extra_data<TestPlusArgsInfo>(ir_->payload(i).extra);
    const std::string str  = ir_->extra_bytes(info.str, info.str_len);
    const TextArg     text = const_text(str);
    llvm::Value*      r    = b_.CreateCall(RUNTIME_FN(rt_test_plusargs), { text.ptr, text.len });
    set_value(i, two_val(r));
}

// LRM 21.6.
void BodyEmitter::lower_value_plusargs(Index i) {
    const auto        info       = ir_->extra_data<ValuePlusArgsInfo>(ir_->payload(i).op_extra.extra);
    const std::string prefix     = ir_->extra_bytes(info.prefix, info.prefix_len);
    const TextArg     text       = const_text(prefix);
    llvm::Value*      conv       = b_.getInt32(info.conv);
    llvm::Value*      arg        = entry_alloca(scan_arg_struct_ty(), "plusarg_val");
    store_scan_arg(i, arg, task_dest(ir_->payload(i).op_extra.op));
    set_value(i, two_val(b_.CreateCall(RUNTIME_FN(rt_value_plusargs), { text.ptr, text.len, conv, arg })));
}

std::pair<llvm::Value*, uint32_t> BodyEmitter::spill_ascii(Index v, const char* name) {
    const uint32_t bytes = std::max<uint32_t>((type_of(v).width + 7) / 8, 1);
    llvm::Value*   buf   = entry_alloca(llvm::ArrayType::get(b_.getInt8Ty(), bytes), name);
    b_.CreateAlignedStore(must_of(v), buf, llvm::Align(1));
    return { buf, bytes };
}

BodyEmitter::AsciiArg BodyEmitter::spill_ascii_arg(Index v, const char* name) {
    if (type_of(v).is_string) {
        llvm::Value* h = str_of(v);
        return { b_.CreateCall(RUNTIME_FN(rt_string_data), { h }),
                 b_.CreateTrunc(b_.CreateCall(RUNTIME_FN(rt_string_len), { h }), b_.getInt32Ty()),
                 b_.getInt32(1) };
    }
    const auto [ptr, len] = spill_ascii(v, name);
    return { ptr, b_.getInt32(len), b_.getInt32(0) };
}

// LRM 21.4.3.
std::pair<llvm::Value*, uint32_t> Emitter::mem_inner_dims(Ref array_type) {
    std::vector<llvm::Constant*> bounds;
    for (Ref e = std::get<Type>(mod_.pool.get(array_type)).element;;) {
        const Type t = std::get<Type>(mod_.pool.get(e));
        if (t.kind != Type::Kind::UnpackedArray) {
            break;
        }
        bounds.push_back(b_.getInt64(t.left));
        bounds.push_back(b_.getInt64(t.right));
        e = t.element;
    }
    if (bounds.empty()) {
        return { llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_)), 0 };
    }
    auto* arr_ty = llvm::ArrayType::get(b_.getInt64Ty(), bounds.size());
    auto* gv     = new llvm::GlobalVariable(env_->llmod, arr_ty, /*isConstant=*/true,
                                            llvm::GlobalValue::PrivateLinkage,
                                            llvm::ConstantArray::get(arr_ty, bounds), "clotho.mem.dims");
    return { gv, static_cast<uint32_t>(bounds.size() / 2) };
}

// LRM 21.4, 21.3.4.4, 7.4.5, 7.10.1, 21.4.1.
BodyEmitter::MemTarget BodyEmitter::resolve_mem_target(Index                               target,
                                                       Ref                                 type,
                                                       Ref                                 base_type,
                                                       uint32_t                            slice,
                                                       Index                               slice_base,
                                                       Index                               slice_end,
                                                       const char*                         task,
                                                       Access                              access,
                                                       llvm::SmallVectorImpl<QueueAppend>* appends) {
    // A task that only reads the array creates no entry and fires no change.
    const bool      writes = access != Access::Read;
    const HandleUse use    = writes ? HandleUse::Place : HandleUse::Read;
    const Guarded   g      = appends != nullptr ? place_for_load(target, *appends) : place(target, access);
    emit_bounds_reports(g, writes);

    const Ref  named     = slice != kMemSliceNone ? base_type : type;
    const Type named_ty  = std::get<Type>(mod_.pool.get(named));
    const Type loaded    = std::get<Type>(mod_.pool.get(type));
    const bool queue     = named_ty.kind == Type::Kind::Queue;
    const bool assoc     = named_ty.kind == Type::Kind::Assoc;
    const bool container = queue || assoc || named_ty.kind == Type::Kind::DynArray;
    if (slice != kMemSliceNone && (slice == kMemSliceQueue) != queue) {
        internal_error("internal: a slice of a queue is a queue slice, and no other slice is");
    }
    if (const auto refusal = mem_target_refusal(mod_.pool, task, named, type, g.is_agg)) {
        internal_error("internal: " + refusal->message);
    }

    const bool        flat = !container && !g.is_agg;
    llvm::StructType* slot_ty;
    bool              four_state;
    bool              has_z;
    uint32_t          width;
    if (flat) {
        // Flat storage is a signal's: a local array, an element of a container and a member are
        // all in aggregate storage.
        if (!g.is_signal || !design_.slot_of(g.sig).is_array) {
            internal_error("internal: a memory in flat storage is not a module signal");
        }
        slot_ty    = g.slot_ty;
        four_state = g.four_state;
        has_z      = g.has_z;
        width      = g.store_width;
    } else {
        const Ref    leaf = types::leaf_type(mod_.pool, container ? named_ty.element : type);
        const Layout lay = mod_.pool.layout(leaf);
        width            = lay.width == 0 ? 1 : lay.width;
        four_state       = lay.domain == Domain::Four;
        has_z            = lay.may_z;
        slot_ty          = design_.agg_leaf_slot_ty(leaf);
    }

    if (assoc) {
        const AssocKeyInfo key = assoc_key_info(named);
        if (key.is_string || key.is_agg) {
            internal_error("internal: the index of an associative array a memory load fills is not integral");
        }
        const FieldLayout& planes = layout_of(slot_ty);
        MemTarget          t;
        t.assoc        = true;
        t.assoc_handle = lv_handle_ptr(g, use);
        t.assoc_ops    = design_.elem_ops_global(named);
        t.key_width    = key.W;
        t.key_signed   = key.is_signed;
        t.stride       = static_cast<uint32_t>(planes.extent().bytes);
        t.width        = width;
        t.four_state   = four_state;
        t.z_off        = has_z ? static_cast<uint32_t>(planes.offset(1)) : 0;
        t.inner        = mem_inner_dims(type);
        t.assoc_valid  = g.valid();
        t.place        = static_cast<const LValueInfo&>(g);
        t.container    = true;
        return t;
    }

    const auto dim = [](const Type& t) -> int64_t {
        return (t.left <= t.right ? int64_t{ t.right } - t.left : int64_t{ t.left } - t.right) + 1;
    };
    llvm::Value* zero = b_.getInt64(0);
    SequenceFields seq;
    if (container) {
        seq = load_sequence(lv_handle_ptr(g, use), g.type);
    }
    const int64_t words = dim(loaded);
    llvm::Value*  size       = container ? seq.len : b_.getInt64(dim(named_ty));
    llvm::Value*  count      = container && slice == kMemSliceNone ? seq.len : b_.getInt64(words);
    llvm::Value*  lo    = zero;
    llvm::Value* left_addr  = container && slice == kMemSliceNone ? zero : b_.getInt64(loaded.left);
    llvm::Value*  right_addr =
      container && slice == kMemSliceNone ? b_.CreateSub(seq.len, b_.getInt64(1)) : b_.getInt64(loaded.right);
    llvm::Value*  first      = zero; // leaves from the start of the target
    llvm::Value*  ring_first = seq.ring ? seq.ring->head : zero;
    if (slice == kMemSliceQueue) {
        // LRM 7.10.1.
        llvm::Value* from = select_index(value_of(slice_base), type_of(slice_base));
        llvm::Value* to   = select_index(value_of(slice_end), type_of(slice_end));
        left_addr         = smax(from, zero);
        right_addr        = smin(to, b_.CreateSub(seq.len, b_.getInt64(1)));
        count             = b_.CreateSelect(b_.CreateICmpSLE(left_addr, right_addr),
                                            b_.CreateAdd(b_.CreateSub(right_addr, left_addr), b_.getInt64(1)), zero);
        count = b_.CreateSelect(b_.CreateOr(any_unknown(slice_base), any_unknown(slice_end)), zero, count);
        ring_first        = sequence_slot(seq, left_addr);
    } else if (slice != kMemSliceNone) {
        // LRM 7.5.
        const bool     ascending   = container || named_ty.left <= named_ty.right;
        const int64_t  left        = container ? 0 : int64_t{ named_ty.left };
        const uint32_t word_leaves = array_leaf_count(named_ty.element);
        llvm::Value*   at          = select_index(value_of(slice_base), type_of(slice_base));
        // LRM 11.5.1.
        llvm::Value* low = slice == kMemSliceUp ? at : b_.CreateSub(at, b_.getInt64(words - 1));
        // LRM 21.4.
        llvm::Value* high = b_.CreateAdd(low, b_.getInt64(words - 1));
        left_addr         = ascending ? low : high;
        right_addr        = ascending ? high : low;
        llvm::Value* pos = ascending ? b_.CreateSub(low, b_.getInt64(left))
                                     : b_.CreateSub(b_.getInt64(left), b_.CreateAdd(low, b_.getInt64(words - 1)));
        llvm::Value* wlo = smax(zero, b_.CreateNeg(pos));
        llvm::Value* whi = smin(b_.getInt64(words), b_.CreateSub(size, pos));
        count            = b_.CreateSelect(b_.CreateICmpSGT(whi, wlo), b_.CreateSub(whi, wlo), zero);
        llvm::Value* unknown = any_unknown(slice_base);
        count                = b_.CreateSelect(unknown, zero, count);
        // The addresses of a slice at an unknown base are unknown too; a write counts its words.
        left_addr        = b_.CreateSelect(unknown, b_.getInt64(loaded.left), left_addr);
        right_addr       = b_.CreateSelect(unknown, b_.getInt64(loaded.right), right_addr);
        lo               = wlo;
        first = b_.CreateAdd(first, b_.CreateMul(b_.CreateAdd(pos, wlo), b_.getInt64(word_leaves)));
    }
    if (llvm::Value* ok = g.valid()) {
        count = b_.CreateSelect(ok, count, zero);
    }
    // Empty targets point at leaf 0 so no out-of-bounds address is formed.
    first = b_.CreateSelect(b_.CreateICmpSGT(count, zero), first, zero);

    const auto scratch = [&]() -> llvm::Value* {
        return entry_alloca(slot_ty, "mem.scratch");
    };
    // Null z_base when z is elided.
    llvm::Value* no_z = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    MemTarget    t;
    if (flat) {
        llvm::Value* slot = g.pointer_or(
          b_,
          [&](const LValue& lv) -> llvm::Value* { return b_.CreateInBoundsGEP(lv.slot_ty, slot_ptr(lv), first); },
          scratch);
        LValue leaf = slot_lvalue(g, slot);
        leaf.type   = types::leaf_type(mod_.pool, g.type);
        t.mm_base   = lv_mm_ptr(leaf);
        t.z_base    = has_z ? lv_z_ptr(leaf) : no_z;
    } else {
        llvm::Value* slot = seq.data;
        if (!queue) {
            llvm::Value* array =
              container ? seq.data
                        : g.pointer_or(b_, [&](const LValue& lv) -> llvm::Value* { return slot_ptr(lv); }, scratch);
            slot = b_.CreateInBoundsGEP(slot_ty, array, { first });
        }
        t.mm_base = slot;
        t.z_base  = has_z ? b_.CreateStructGEP(slot_ty, slot, 1) : no_z;
    }
    t.stride     = static_cast<uint32_t>(layout_of(slot_ty).extent().bytes);
    t.width      = width;
    t.four_state = four_state;
    t.inner      = mem_inner_dims(type);
    t.left       = left_addr;
    t.right      = right_addr;
    t.lo_word    = lo;
    t.word_count = count;
    t.ring_head  = ring_first;
    t.ring_cap   = seq.ring ? seq.ring->cap : zero;
    t.place      = static_cast<const LValueInfo&>(g);
    t.container  = container;
    return t;
}

void BodyEmitter::finish_mem_load(const MemTarget& t, llvm::Value* changed, const char* prefix) {
    if (silent_stores_) {
        return;
    }
    const LValueInfo& p = t.place;
    CtxOverride ov(*this, p.vif_ctx, design_.lvalue_ctx_anchor(p));
    const bool waited_signal = p.is_signal && design_.signal_has_waiters(p.sig);
    const bool wakes = p.ref_wake_fn != nullptr ||
                       ((t.container && p.chg != nullptr) ? p.chg->container : waited_signal);
    if (wakes) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* svc  = llvm::BasicBlock::Create(ctx_, std::string(prefix) + ".svc", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, std::string(prefix) + ".cont", fn);
        b_.CreateCondBr(b_.CreateICmpNE(changed, b_.getInt32(0)), svc, cont);
        b_.SetInsertPoint(svc);
        if (t.container || p.ref_wake_fn != nullptr) {
            notify_container_mutation(p);
        } else {
            service_level_change(p.sig, b_.getTrue());
        }
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
    if (!t.container && p.is_signal) {
        vcd_touch_array(p.sig);   // bulk write: mark the array for the dump
    }
}

void BodyEmitter::lower_fread_word(Index i) {
    const VectorDest dst  = std::get<VectorDest>(task_dest(ir_->payload(i).binary.l));
    llvm::Value*     fd   = cast(must_of(ir_->payload(i).binary.r), 32, true);
    auto* const      none = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    // A memory of one word.
    llvm::Value* r = b_.CreateCall(RUNTIME_FN(rt_fread),
                                   { fd,
                                     dst.mm,
                                     dst.z,
                                     b_.getInt32(0),
                                     b_.getInt32(dst.width),
                                     b_.getInt32(dst.two_state ? 0u : 1u),
                                     none,
                                     b_.getInt32(0),
                                     b_.getInt64(0),
                                     b_.getInt64(0),
                                     b_.getInt64(0),
                                     b_.getInt64(1),
                                     b_.getInt64(0),
                                     b_.getInt64(0),
                                     b_.getInt64(0),
                                     b_.getInt64(0),
                                     b_.getInt32(dst.two_state ? 4u : 0u),
                                     none,
                                     b_.getInt64(0) });
    set_value(i, two_val(r));
}

void BodyEmitter::lower_fread_mem(Index i) {
    const Index fdi  = ir_->payload(i).op_extra.op;
    const auto  info = ir_->extra_data<FreadMemInfo>(ir_->payload(i).op_extra.extra);
    llvm::SmallVector<QueueAppend, 1> appends;
    const MemTarget                   t = resolve_mem_target(info.target,
                                                             info.type,
                                                             info.base_type,
                                                             info.slice,
                                                             info.slice_base,
                                                             info.slice_end,
                                                             "$fread",
                                                             Access::Create,
                                                             &appends);

    llvm::Value* fd        = cast(must_of(fdi), 32, true);
    const auto   i64_of    = [&](Index idx) { return cast(must_of(idx), 64, true); };
    const bool   has_start = info.start != kNoIndex;
    const bool   has_count = info.count != kNoIndex;
    llvm::Value* start     = has_start ? i64_of(info.start) : b_.getInt64(0);
    // docs/LRM_NOTES.md note 55: an x or z bit in count reads as 0; an x or z bit
    // in start names no element (flag bit 6), so nothing is read and 0 is returned.
    llvm::Value* cnt =
      has_count ? b_.CreateSelect(any_unknown(info.count), b_.getInt64(0), i64_of(info.count)) : b_.getInt64(0);
    llvm::Value* flags = b_.getInt32((has_start ? 1u : 0u) | (has_count ? 2u : 0u) | (!t.four_state ? 4u : 0u));
    if (has_start) {
        flags = b_.CreateOr(flags, b_.CreateSelect(any_unknown(info.start), b_.getInt32(64u), b_.getInt32(0u)));
    }

    if (t.assoc) {
        llvm::Value* aflags = b_.CreateOr(flags, b_.getInt32((t.four_state ? 8u : 0u) | (t.key_signed ? 16u : 0u)));
        if (t.assoc_valid != nullptr) {
            aflags = b_.CreateOr(aflags, b_.CreateSelect(t.assoc_valid, b_.getInt32(0), b_.getInt32(32)));
        }
        llvm::Value* r = b_.CreateCall(RUNTIME_FN(rt_fread_assoc),
                                       { fd,
                                         t.assoc_handle,
                                         t.assoc_ops,
                                         b_.getInt32(t.key_width),
                                         b_.getInt32(t.stride),
                                         b_.getInt32(t.width),
                                         b_.getInt32(t.z_off),
                                         t.inner.first,
                                         b_.getInt32(t.inner.second),
                                         start,
                                         cnt,
                                         aflags,
                                         alloc_site_global(loc_text(i), "associative array"),
                                         loc_global(loc_text(i)) });
        finish_mem_load(t, r, "fread");
        undo_appends(appends, b_.CreateICmpNE(r, b_.getInt32(0)));
        set_value(i, two_val(r));
        return;
    }

    llvm::Value* now = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    llvm::Value* r   = b_.CreateCall(RUNTIME_FN(rt_fread),
                                     { fd,
                                       t.mm_base,
                                       t.z_base,
                                       b_.getInt32(t.stride),
                                       b_.getInt32(t.width),
                                       b_.getInt32(t.four_state ? 1u : 0u),
                                       t.inner.first,
                                       b_.getInt32(t.inner.second),
                                       t.left,
                                       t.right,
                                       t.lo_word,
                                       t.word_count,
                                       t.ring_head,
                                       t.ring_cap,
                                       start,
                                       cnt,
                                       flags,
                                       loc_global(loc_text(i)),
                                       now });
    finish_mem_load(t, r, "fread");
    undo_appends(appends, b_.CreateICmpNE(r, b_.getInt32(0)));
    set_value(i, two_val(r));
}

// $readmemh / $readmemb (LRM 21.4) and $writememh / $writememb (LRM 21.5): one runtime call
// with the same arguments. A write (flag bit9) only reads the array.
void BodyEmitter::lower_readmem(Index i) {
    const auto      info  = ir_->extra_data<ReadMemInfo>(ir_->payload(i).op_extra.extra);
    const Index     fname = ir_->payload(i).op_extra.op;
    const bool      write = ir_->tag(i) == Inst::Tag::WriteMem;
    llvm::SmallVector<QueueAppend, 1> appends;
    const MemTarget                   t = resolve_mem_target(info.target,
                                                             info.type,
                                                             info.base_type,
                                                             info.slice,
                                                             info.slice_base,
                                                             info.slice_end,
                                                             write ? "$writemem" : "$readmem",
                                                             write ? Access::Read : Access::Create,
                                                             write ? nullptr : &appends);

    // LRM 21.4. Flags bit 4 skips packed-vector byte reversal for string-object filenames.
    const ValueType fty          = type_of(fname);
    llvm::Value*  path         = nullptr;
    llvm::Value*  path_len     = nullptr;
    const bool    fname_is_str = fty.is_string;
    if (fname_is_str) {
        llvm::Value* handle = str_of(fname);
        path                = b_.CreateCall(RUNTIME_FN(rt_string_data), { handle });
        path_len            = b_.CreateTrunc(b_.CreateCall(RUNTIME_FN(rt_string_len), { handle }), b_.getInt32Ty());
    } else {
        const uint32_t fbytes = std::max<uint32_t>((fty.width + 7) / 8, 1);
        path                  = entry_alloca(llvm::ArrayType::get(b_.getInt8Ty(), fbytes), "readmem.path");
        path_len              = b_.getInt32(fbytes);
        b_.CreateAlignedStore(must_of(fname), path, llvm::Align(1));
    }

    const auto   i64_of     = [&](Index idx) { return cast(must_of(idx), 64, true); };
    const bool   has_start  = info.start != kNoIndex;
    const bool   has_finish = info.finish != kNoIndex;
    llvm::Value* start      = has_start ? i64_of(info.start) : b_.getInt64(0);
    llvm::Value* finish     = has_finish ? i64_of(info.finish) : b_.getInt64(0);

    // A write reads its array, so it has a word, x, for each address of a fixed-size array or
    // indexed slice that has no storage (LRM 7.4.5); a queue slice and a whole container have
    // only the elements they hold.
    const bool fixed =
      info.slice == kMemSliceUp || info.slice == kMemSliceDown || (info.slice == kMemSliceNone && !t.container);
    const uint32_t flags = (info.hex ? rt_mem_hex : 0u) | (has_start ? rt_mem_start : 0u) |
                           (has_finish ? rt_mem_finish : 0u) | (t.four_state ? rt_mem_four_state : 0u) |
                           (fname_is_str ? rt_mem_path_forward : 0u) | (!t.four_state ? rt_mem_narrow : 0u) |
                           (info.slice != kMemSliceNone ? rt_mem_slice : 0u) | (write ? rt_mem_write : 0u) |
                           (write && fixed ? rt_mem_fixed : 0u);
    // For a write, an address with an x or z bit, or one that 64 bits do not hold, is an error
    // (bit11). The addresses of an unsigned associative index are unsigned numbers.
    const bool unsigned_index = t.assoc && !t.key_signed;
    const auto with_bad       = [&](uint32_t bits) -> llvm::Value* {
        llvm::Value* f = b_.getInt32(bits);
        for (const Index at : { info.start, info.finish }) {
            if (!write || at == kNoIndex) {
                continue;
            }
            llvm::Value* const v    = must_of(at);
            llvm::Value* const fits = unsigned_index
                                        ? b_.CreateIsNull(b_.CreateLShr(v, 64))
                                        : b_.CreateICmpEQ(b_.CreateSExt(cast(v, 64, true), v->getType()), v);
            llvm::Value* const bad  = b_.CreateOr(any_unknown(at), b_.CreateNot(fits));
            f = b_.CreateOr(f, b_.CreateSelect(bad, b_.getInt32(rt_mem_bad_address), b_.getInt32(0)));
        }
        return f;
    };

    if (t.assoc) {
        llvm::Value* aflags = with_bad(flags | (t.key_signed ? rt_mem_signed_index : 0u));
        // An entry that is not there reads as an empty array (LRM Table 7-1), so a write
        // empties the file; a load has nothing to fill.
        if (!write && t.assoc_valid != nullptr) {
            aflags = b_.CreateOr(aflags, b_.CreateSelect(t.assoc_valid, b_.getInt32(0), b_.getInt32(rt_mem_no_array)));
        }
        llvm::Value* changed = b_.CreateCall(RUNTIME_FN(rt_readmem_assoc),
                                             { path,
                                               path_len,
                                               t.assoc_handle,
                                               t.assoc_ops,
                                               b_.getInt32(t.key_width),
                                               b_.getInt32(t.stride),
                                               b_.getInt32(t.width),
                                               b_.getInt32(t.z_off),
                                               t.inner.first,
                                               b_.getInt32(t.inner.second),
                                               start,
                                               finish,
                                               aflags,
                                               alloc_site_global(loc_text(i), "associative array"),
                                               loc_global(loc_text(i)) });
        if (!write) {
            finish_mem_load(t, changed, "readmem");
            undo_appends(appends, b_.CreateICmpNE(changed, b_.getInt32(0)));
        }
        return;
    }

    // Whether the load stored a word, which `changed` does not tell.
    llvm::Value* stored = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    if (!appends.empty()) {
        stored = entry_alloca(b_.getInt8Ty(), "readmem.stored");
        b_.CreateStore(b_.getInt8(0), stored);
    }
    llvm::Value* changed = b_.CreateCall(RUNTIME_FN(rt_readmem),
                                         { path,
                                           path_len,
                                           t.mm_base,
                                           t.z_base,
                                           b_.getInt32(t.stride),
                                           b_.getInt32(t.width),
                                           t.inner.first,
                                           b_.getInt32(t.inner.second),
                                           t.left,
                                           t.right,
                                           t.lo_word,
                                           t.word_count,
                                           t.ring_head,
                                           t.ring_cap,
                                           start,
                                           finish,
                                           with_bad(flags),
                                           loc_global(loc_text(i)),
                                           stored });
    if (!write) {
        finish_mem_load(t, changed, "readmem");
    }
    if (!appends.empty()) {
        undo_appends(appends, b_.CreateICmpNE(b_.CreateLoad(b_.getInt8Ty(), stored), b_.getInt8(0)));
    }
}

llvm::Constant* Emitter::finishing_gv() {
    return RUNTIME_VAR(rt_finishing);
}

llvm::Value* BodyEmitter::defer_gen_ptr() {
    return cur_defer_group_ < 0 ? nullptr : defer_gen_ptr_for(static_cast<uint32_t>(cur_defer_group_));
}

// A record has no counters when nothing in the design reports deferred.
llvm::Value* BodyEmitter::defer_gen_ptr_of(uint32_t process) {
    return design_.facts_.processes[process].gen_counter ? defer_gen_ptr_for(design_.sched_state_.group_of[process])
                                                         : nullptr;
}

// LRM 16.4.4.
llvm::Value* BodyEmitter::defer_gen_ptr_for(uint32_t g) {
    const uint32_t ga = design_.sched_state_.group_unit_anchor[g];
    if (ga != SignalSlot::no_anchor) {
        llvm::Value* rec = nullptr;
        if (ga == own_anchor_ && own_ctx_ != nullptr) {
            rec = own_ctx_;
        } else {
            design_.taint("names the deferred-assertion counter of another instance");
            rec = design_.ensure_ctx(ga);
        }
        const uint32_t process = design_.sched_state_.proc_sched_ord[design_.sched_state_.groups[g].front()];
        return b_.CreateInBoundsGEP(
          design_.record_ty(ga),
          rec,
          { b_.getInt32(0), b_.getInt32(design_.record_layout(ga).field(RecordPart::DeferGeneration, process)) });
    }
    if (decls_.defer_gen_gv.size() <= g) {
        decls_.defer_gen_gv.resize(g + 1, nullptr);
    }
    if (decls_.defer_gen_gv[g] == nullptr) {
        decls_.defer_gen_gv[g] = new llvm::GlobalVariable(
          root_env_.llmod, b_.getInt64Ty(), false, llvm::GlobalValue::InternalLinkage,
          b_.getInt64(0), "clotho.defer.gen." + std::to_string(g));
    }
    return design_.sym(decls_.defer_gen_gv[g]);
}

// LRM 16.4.2.
void BodyEmitter::emit_defer_gen_bump() {
    emit_defer_gen_bump_at(defer_gen_ptr());
}

void BodyEmitter::emit_defer_gen_bump_at(llvm::Value* gen, uint64_t delta) {
    if (gen == nullptr) {
        return;
    }
    auto* i64 = b_.getInt64Ty();
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(i64, gen), b_.getInt64(delta)), gen);
}

llvm::Value* DesignEmitter::gen_global() {
    if (decls_.gen_gv == nullptr) {
        auto* null = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
        decls_.gen_gv    = new llvm::GlobalVariable(root_env_.llmod, raw_ptr_ty(), false,
                                              llvm::GlobalValue::InternalLinkage, null, "clotho.gen");
    }
    return sym(decls_.gen_gv);
}

llvm::Value* BodyEmitter::load_gen() {
    return b_.CreateLoad(raw_ptr_ty(), design_.gen_global());
}

void BodyEmitter::store_gen(llvm::Value* gen) {
    b_.CreateStore(gen, design_.gen_global());
}

llvm::Value* BodyEmitter::body_gen() {
    if (gen_slot_ != nullptr) {
        return b_.CreateLoad(raw_ptr_ty(), gen_slot_);
    }
    if (!in_subroutine() && cur_defer_group_ >= 0) {
        return defer_gen_ptr();
    }
    return nullptr;
}

bool DesignEmitter::fn_needs_gen(FunctionId id) const {
    const auto k = static_cast<uint32_t>(id);
    return k < facts_.fn_gen.size() && facts_.fn_gen[k] != 0;
}

void BodyEmitter::lower_display(Index i) {
    emit_display(ir_->extra_data<DisplayInfo>(ir_->payload(i).extra), b_.getInt32(1));
}

void BodyEmitter::lower_fdisplay(Index i) {
    const auto& p = ir_->payload(i).op_extra;
    emit_display(ir_->extra_data<DisplayInfo>(p.extra), cast(must_of(p.op), 32, true));
}

void BodyEmitter::emit_display(const DisplayInfo& info, llvm::Value* desc) {
    emit_display_to(info, desc, RUNTIME_FN(rt_fwrite));
}

void BodyEmitter::emit_display_to(const DisplayInfo& info, llvm::Value* desc, llvm::FunctionCallee sink) {
    std::string fmt = ir_->extra_bytes(info.fmt, info.fmt_len);
    if (info.newline) {
        fmt += '\n';
    }
    const std::span<const Index> args   = ir_->region(info.args);
    llvm::Value*                 arr    = build_rt_args(args, ir_->words(info.signs));
    const TextArg                format = const_text(fmt);
    b_.CreateCall(sink, { desc, format.ptr, format.len, b_.getInt32(static_cast<uint32_t>(args.size())), arr });
}

// LRM 20.15.2.
llvm::FunctionCallee Emitter::dist_callee(uint32_t fn) {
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
    internal_error("internal: unknown dist op");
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
