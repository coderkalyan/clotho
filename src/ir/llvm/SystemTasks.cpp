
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
                                                         b_.getInt32(cp.is_auto ? 1u : 0u),
                                                         b_.getInt32(cp.auto_total),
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
        const std::string suffix = ir_->extra_bytes(info.suffix, info.suffix_len);
        sfx_ptr                  = b_.CreateGlobalString(suffix);
        sfx_len                  = b_.getInt32(static_cast<uint32_t>(suffix.size()));
    }
    b_.CreateCall(RUNTIME_FN(rt_timeformat_set), { units, prec, sfx_ptr, sfx_len, width });
}

// LRM 21.2.2. Ramp only; resumed in Postponed. Uses the shared null record.
void BodyEmitter::lower_strobe_pend(Index i) {
    const auto      info = ir_->extra_data<StrobePendInfo>(ir_->payload(i).extra);
    llvm::Function* cf   = design_.sym(design_.fn_decls_[static_cast<uint32_t>(info.func)]);

    std::vector<llvm::Value*> argv{ callee_record(info.func), rng_slot_, wheel_ };
    argv.push_back(proc_arg());
    argv.push_back(callee_home());
    argv.push_back(design_.pend_record_slot());
    llvm::Value* hdl = b_.CreateCall(cf->getFunctionType(), cf, argv);
    emit_trace_spawn(b_, hdl, RT_TRACE_ORG_STROBE, trace_here(), in_coroutine_body() ? coro().handle : nullptr);
    b_.CreateCall(RUNTIME_FN(rt_strobe_pend), { hdl });
}

// LRM 4.4.2.5. Ramp only; pushed to the reactive ring. Uses the shared null record.
void BodyEmitter::lower_reactive_pend(Index i) {
    const auto      info = ir_->extra_data<StrobePendInfo>(ir_->payload(i).extra);
    llvm::Function* cf   = design_.sym(design_.fn_decls_[static_cast<uint32_t>(info.func)]);

    std::vector<llvm::Value*> argv{ callee_record(info.func), rng_slot_, wheel_ };
    argv.push_back(proc_arg());
    // LRM 4.4.2.5. Action blocks are always reactive-home, not inherited from Observed.
    argv.push_back(b_.getInt8(kReactiveHomeTag));
    argv.push_back(design_.pend_record_slot());
    llvm::Value* hdl = b_.CreateCall(cf->getFunctionType(), cf, argv);
    emit_trace_spawn(b_, hdl, RT_TRACE_ORG_PEND, trace_here(), in_coroutine_body() ? coro().handle : nullptr);
    emit_trace_wake(b_, hdl, { .kind = RT_TRACE_PEND, .ring = b_.getInt32(RT_TRACE_QUEUE_REACTIVE) });
    emit_reactive_push(b_, hdl);
}

// LRM 16.17. Drained whole and reset to zero (not a ring).
llvm::GlobalVariable* DesignEmitter::expect_queue(uint32_t monitor) {
    if (const auto it = decls_.expect_queue.find(monitor); it != decls_.expect_queue.end()) {
        return it->second;
    }
    ensure_reactive_queue();
    auto* ty = expect_queue_ty();
    auto* gv = new llvm::GlobalVariable(root_env_.llmod, ty, false, llvm::GlobalValue::InternalLinkage,
                                        llvm::ConstantAggregateZero::get(ty),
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
        return own_ctx_ != nullptr ? static_cast<llvm::Value*>(own_ctx_) : static_cast<llvm::Value*>(design_.ensure_ctx(design_.anchors_[owner]));
    }
    return expect_queue_ptr(monitor);
}

llvm::StructType* DesignEmitter::expect_queue_ty() {
    return llvm::StructType::get(ctx_, { llvm::Type::getInt32Ty(ctx_), sched_state_.queue_arr_ty });
}

llvm::Value* BodyEmitter::expect_handle_slot(llvm::Value* queue, llvm::Value* idx) {
    assert(root_env_.llmod.getDataLayout().getStructLayout(design_.expect_queue_ty())->getElementOffset(1) ==
           kExpectHandlesOffset);
    auto* handles = b_.CreateInBoundsGEP(b_.getInt8Ty(), queue, b_.getInt64(kExpectHandlesOffset));
    return b_.CreateInBoundsGEP(llvm::PointerType::getUnqual(ctx_), handles, idx);
}

// LRM 16.17. Stored untagged because lower_expect_wake always pushes to the reactive ring.
void BodyEmitter::lower_expect_wait(Index i) {
    if (in_subroutine()) {
        // TODO: `expect` inside a task (LRM 16.17).
        throw BackendError{ ErrorReason::Unsupported,
                            "an `expect` inside a task or function is not supported: the process it "
                            "blocks would resume in the Active region" };
    }
    const auto info = ir_->extra_data<ExpectInfo>(ir_->payload(i).extra);
    llvm::Value* q  = expect_queue_ptr(info.monitor);

    auto*        i32  = b_.getInt32Ty();
    llvm::Value* sp   = b_.CreateLoad(i32, q);
    llvm::Value* slot = expect_handle_slot(q, sp);
    b_.CreateStore(coro().handle, slot);
    b_.CreateStore(b_.CreateAdd(sp, b_.getInt32(1)), q);
    // Clear scheduled flag so a later event wake is not dropped.
    emit_arm_wake_word();
    emit_suspend("expect.resume", { .kind = RT_TRACE_CTL_EXPECT, .rec = trace_on() ? expect_trace_id(info.monitor) : nullptr });

    // LRM 24.3.1. Update home region after the suspend so subsequent parks stay in Reactive.
    b_.CreateStore(b_.getInt8(kReactiveHomeTag), home_ptr());
}

// Pushed after the step's action blocks so `expect` actions run before waiters resume.
void BodyEmitter::lower_expect_wake(Index i) {
    const auto&  p      = ir_->payload(i).op_monitor;
    auto*        i32    = b_.getInt32Ty();
    auto*        ptr_ty = llvm::PointerType::getUnqual(ctx_);

    auto* drain = llvm::BasicBlock::Create(ctx_, "expect.drain", fn_);
    auto* head  = llvm::BasicBlock::Create(ctx_, "expect.drain.head", fn_);
    auto* body  = llvm::BasicBlock::Create(ctx_, "expect.drain.body", fn_);
    auto* done  = llvm::BasicBlock::Create(ctx_, "expect.drain.done", fn_);

    b_.CreateCondBr(b_.CreateICmpNE(must_of(p.op), zero(1)), drain, done);

    b_.SetInsertPoint(drain);
    llvm::Value* q        = expect_queue_ptr(p.monitor);
    llvm::Value* trace_id = trace_on() ? expect_trace_id(p.monitor) : nullptr;
    llvm::Value* n = b_.CreateLoad(i32, q);
    // Clear the count before pushing so a woken process re-entering `expect` is not swallowed.
    b_.CreateStore(b_.getInt32(0), q);
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    llvm::PHINode* idx = b_.CreatePHI(i32, 2, "waiter");
    idx->addIncoming(b_.getInt32(0), drain);
    b_.CreateCondBr(b_.CreateICmpULT(idx, n), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* slot   = expect_handle_slot(q, idx);
    llvm::Value* parked = b_.CreateLoad(ptr_ty, slot);
    emit_trace_wake(b_, parked, { .kind = RT_TRACE_EXPECT, .obj = trace_id, .ring = b_.getInt32(RT_TRACE_QUEUE_REACTIVE) });
    emit_reactive_push(b_, parked);
    llvm::Value* next = b_.CreateAdd(idx, b_.getInt32(1));
    idx->addIncoming(next, b_.GetInsertBlock());
    b_.CreateBr(head);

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
    if (!in_subroutine()) {
        if (coro_.has_value()) {
            b_.CreateBr(leave_blocks(0, coro().final_bb));
        } else {
            llvm::Function* const fn = b_.GetInsertBlock()->getParent();
            if (member_.finish_bb == nullptr) {
                const llvm::IRBuilderBase::InsertPointGuard guard(b_);
                member_.finish_bb = llvm::BasicBlock::Create(ctx_, "finish.exit", fn);
                b_.SetInsertPoint(member_.finish_bb);
                deinit_body_strings();
                b_.CreateRetVoid();
            }
            b_.CreateBr(member_.finish_bb);
        }
        return;
    }
    if (kind_ == BodyKind::Task) {
        b_.CreateBr(leave_blocks(0, coro().epilogue_bb));
        return;
    }
    b_.CreateBr(fn_exit_->teardown_bb);
}

void BodyEmitter::emit_finish_check(bool callee_may_finish) {
    if (!callee_may_finish) {
        return;
    }
    auto* leave = llvm::BasicBlock::Create(ctx_, "finish.leave", fn_);
    auto* go    = llvm::BasicBlock::Create(ctx_, "finish.cont", fn_);
    b_.CreateCondBr(
      b_.CreateICmpNE(b_.CreateLoad(b_.getInt8Ty(), finishing_gv()), b_.getInt8(0)), leave, go);
    b_.SetInsertPoint(leave);
    emit_finish_exit();
    b_.SetInsertPoint(go);
}

bool DesignEmitter::callee_may_finish(FunctionId id) const {
    return queries_->may_finish(id);
}

// Any virtual call is treated as may-finish when any may-finish subroutine exists.
bool DesignEmitter::virtual_call_may_finish() const {
    return queries_->any_fn_may_finish();
}

void BodyEmitter::lower_finish(Index i) {
    const auto        info   = ir_->extra_data<FinishInfo>(ir_->payload(i).extra);
    const std::string banner = ir_->extra_bytes(info.banner, info.banner_len);
    llvm::Value*      now    = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    llvm::Value* args[] = { b_.CreateGlobalString(banner), now, b_.getInt32(info.arg) };

    b_.CreateCall(RUNTIME_FN(rt_finish_coop), args);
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
    const std::string banner = ir_->extra_bytes(info.banner, info.banner_len);
    const std::string tail   = ir_->extra_bytes(info.tail, info.tail_len);
    const std::string fmt    = ir_->extra_bytes(info.fmt, info.fmt_len);

    auto*        null = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    llvm::Value* path = info.path != kNoIndex ? str_of(info.path) : static_cast<llvm::Value*>(null);
    llvm::Value* text = tail.empty() ? static_cast<llvm::Value*>(null) : b_.CreateGlobalString(tail);
    const std::span<const Index> args = ir_->region(info.args);
    llvm::Value*                 arr  = build_rt_args(args, ir_->words(info.signs));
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
                                  b_.CreateGlobalString(fmt),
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
                              b_.CreateGlobalString(fmt),
                              b_.getInt32(static_cast<uint32_t>(args.size())),
                              arr }));
}

void BodyEmitter::lower_fflush(Index i) {
    llvm::Value* desc = cast(must_of(ir_->payload(i).unary), 32, true);
    b_.CreateCall(RUNTIME_FN(rt_fflush), { desc });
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
        Anchor& a = design_.anchors_[owner];
        return ctx_field(a, RecordPart::Cover, ordinal);
    }
    design_.taint("names a covergroup type of another instance");
    return b_.getInt32(t);
}

void BodyEmitter::lower_cover_query(Index i) {
    const auto info = ir_->extra_data<CoverInfo>(ir_->payload(i).extra);
    const auto args = ir_->region(info.args);
    const auto handle = [&]() -> llvm::Value* {
        if (args.empty()) {
            throw BackendError{ ErrorReason::Internal, "internal: cover_query with no handle operand" };
        }
        return cast(must_of(args[0]), 64, false);
    };
    const auto ival = [&](llvm::Value* v) { set_value(i, two_val(v)); };
    const auto hval = [&](llvm::Value* v) { set_value(i, two_val(v)); };
    switch (info.op) {
        case CoverOp::New: {
            if (args.empty() || args.size() > 2) {
                throw BackendError{ ErrorReason::Internal,
                                    "internal: cover_query new takes a context and at most an instance path" };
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
                throw BackendError{ ErrorReason::Internal, "internal: cover_query opt_get takes an option id" };
            }
            set_value(i, two_val(b_.CreateCall(RUNTIME_FN(rt_cover_opt_get),
                                               { handle(), b_.getInt32(info.point), cast(must_of(args[1]), 32, false) })));
            return;
        case CoverOp::OptGetStr:
            if (args.size() != 2) {
                throw BackendError{ ErrorReason::Internal, "internal: cover_query opt_get_str takes an option id" };
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_opt_get_str),
                          { str_of(i), handle(), b_.getInt32(info.point), cast(must_of(args[1]), 32, false),
                            alloc_site_global(loc_text(i), "string") });
            return;
        case CoverOp::TypeOptGet:
            if (args.size() != 1) {
                throw BackendError{ ErrorReason::Internal, "internal: cover_query type_opt_get takes an option id" };
            }
            set_value(i, two_val(b_.CreateCall(RUNTIME_FN(rt_cover_type_opt_get),
                                               { cover_type_value(info.type_idx), b_.getInt32(info.point),
                                                 cast(must_of(args[0]), 32, false) })));
            return;
        case CoverOp::TypeOptGetStr:
            if (args.size() != 1) {
                throw BackendError{ ErrorReason::Internal,
                                    "internal: cover_query type_opt_get_str takes an option id" };
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_type_opt_get_str),
                          { str_of(i), cover_type_value(info.type_idx), b_.getInt32(info.point),
                            cast(must_of(args[0]), 32, false), alloc_site_global(loc_text(i), "string") });
            return;
        case CoverOp::DesignCoverage:
            set_value(i, real_plane(b_.CreateCall(RUNTIME_FN(rt_cover_design_coverage), {})));
            return;
        default:
            throw BackendError{ ErrorReason::Internal, "internal: non-query op on a cover_query" };
    }
}

void BodyEmitter::lower_cover_ctl(Index i) {
    const auto info = ir_->extra_data<CoverInfo>(ir_->payload(i).extra);
    const auto args = ir_->region(info.args);
    if (args.empty()) {
        throw BackendError{ ErrorReason::Internal, "internal: cover_ctl with no handle operand" };
    }
    llvm::Value* h = cast(must_of(args[0]), 64, false);
    switch (info.op) {
        case CoverOp::Hit: {
            if (args.size() != 3) {
                throw BackendError{ ErrorReason::Internal, "internal: cover_ctl hit takes a value and an x mask" };
            }
            // LRM 19.5.3. Unknown-bit mask excludes x/z from automatic bins.
            b_.CreateCall(RUNTIME_FN(rt_cover_hit),
                          { h, b_.getInt32(info.point), cast(must_of(args[1]), 64, false),
                            cast(must_of(args[2]), 64, false) });
            return;
        }
        case CoverOp::Start:
            if (args.size() != 2) {
                throw BackendError{ ErrorReason::Internal, "internal: cover_ctl start takes an enable" };
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_start),
                          { h, cast(must_of(args[1]), 32, false) });
            return;
        case CoverOp::StartPoint:
            if (args.size() != 2) {
                throw BackendError{ ErrorReason::Internal, "internal: cover_ctl start_point takes an enable" };
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_start_point),
                          { h, b_.getInt32(info.point), cast(must_of(args[1]), 32, false) });
            return;
        case CoverOp::OptSet:
            if (args.size() != 3) {
                throw BackendError{ ErrorReason::Internal,
                                    "internal: cover_ctl opt_set takes an option id and a value" };
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_opt_set),
                          { h, b_.getInt32(info.point), cast(must_of(args[1]), 32, false), cast(must_of(args[2]), 64, true) });
            return;
        case CoverOp::OptSetStr: {
            if (args.size() != 3) {
                throw BackendError{ ErrorReason::Internal,
                                    "internal: cover_ctl opt_set_str takes an option id and a string" };
            }
            const AsciiArg s = spill_ascii_arg(args[2], "cover.opt");
            b_.CreateCall(RUNTIME_FN(rt_cover_opt_set_str),
                          { h, b_.getInt32(info.point), cast(must_of(args[1]), 32, false), s.ptr,
                            b_.CreateZExt(s.len, b_.getInt64Ty()) });
            return;
        }
        case CoverOp::TypeOptSet:
            if (args.size() != 2) {
                throw BackendError{ ErrorReason::Internal,
                                    "internal: cover_ctl type_opt_set takes an option id and a value" };
            }
            b_.CreateCall(RUNTIME_FN(rt_cover_type_opt_set),
                          { cover_type_value(info.type_idx), b_.getInt32(info.point),
                            cast(must_of(args[0]), 32, false), cast(must_of(args[1]), 64, true) });
            return;
        case CoverOp::TypeOptSetStr: {
            if (args.size() != 2) {
                throw BackendError{ ErrorReason::Internal,
                                    "internal: cover_ctl type_opt_set_str takes an option id and a string" };
            }
            const AsciiArg s = spill_ascii_arg(args[1], "cover.type_opt");
            b_.CreateCall(RUNTIME_FN(rt_cover_type_opt_set_str),
                          { cover_type_value(info.type_idx), b_.getInt32(info.point),
                            cast(must_of(args[0]), 32, false), s.ptr, b_.CreateZExt(s.len, b_.getInt64Ty()) });
            return;
        }
        case CoverOp::SetName: {
            if (args.size() != 2) {
                throw BackendError{ ErrorReason::Internal, "internal: cover_ctl set_inst_name takes a string" };
            }
            const AsciiArg s = spill_ascii_arg(args[1], "cover.name");
            b_.CreateCall(RUNTIME_FN(rt_cover_set_inst_name),
                          { h, s.ptr, b_.CreateZExt(s.len, b_.getInt64Ty()) });
            return;
        }
        default:
            throw BackendError{ ErrorReason::Internal, "internal: non-statement op on a cover_ctl" };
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
    const Index  dst = ir_->payload(i).binary.l;
    llvm::Value* fd  = cast(must_of(ir_->payload(i).binary.r), 32, true);
    const OutputArg out = output_arg(dst);
    const Guarded&  lv  = out.lv;
    if (lv.is_string) {
        llvm::Value* const site = alloc_site_global(loc_text(i), "string");
        llvm::Value*       r    = nullptr;
        if (out.str != nullptr) {
            r = b_.CreateCall(RUNTIME_FN(rt_fgets_str), { out.str, fd, site });
            commit_output(out, b_.CreateICmpSGT(r, b_.getInt32(0)));
        } else {
            llvm::Value* const snap = str_chg_snapshot(lv);
            r = b_.CreateCall(RUNTIME_FN(rt_fgets_str), { lv_string_ptr(lv, StringUse::Write), fd, site });
            str_chg_after(lv, snap);
        }
        set_value(i, two_val(r));
        return;
    }
    if (out.vec && lv.width % 8 == 0) {
        const ScratchDest& sd = *out.vec;
        llvm::Value* r = b_.CreateCall(RUNTIME_FN(rt_fgets),
                                       { sd.mm, sd.z, b_.getInt32(sd.width), fd, b_.getInt32(sd.two_state ? 1u : 0u) });
        commit_output(out, b_.CreateICmpSGT(r, b_.getInt32(0)));
        set_value(i, two_val(r));
        return;
    }
    const auto [mm, z, width, flags] = string_dest(lv, "$fgets");
    const ServiceSnapshot old          = service_snapshot(lv);
    llvm::Value* r = b_.CreateCall(RUNTIME_FN(rt_fgets), { mm, z, b_.getInt32(width), fd, b_.getInt32(flags) });
    service_after_write(lv, old);
    set_value(i, two_val(r));
}

// LRM 7.4.5. Flags bit 0 marks a 2-state slot. Invalid targets use a scratch slot.
std::tuple<llvm::Value*, llvm::Value*, uint32_t, uint32_t> BodyEmitter::string_dest(const Guarded& g, const char* who) {
    if (g.is_string) {
        throw BackendError{ ErrorReason::Unsupported, std::string(who) + " into a string object is not supported" };
    }
    if (g.width != g.store_width) {
        // TODO: a select of other than whole bytes: the LRM does not say where the characters go.
        throw BackendError{ ErrorReason::Unsupported,
                            std::string(who) +
                              " into a bit-select or part-select whose width is not a whole number "
                              "of bytes is not supported (the LRM does not say where the characters go)" };
    }
    if (g.store_width % 8 != 0) {
        // TODO: a non-byte-multiple width leaves the must|may plane halves
        // byte-unaligned; targets are byte vectors in practice.
        throw BackendError{ ErrorReason::Unsupported,
                            std::string(who) + " into a variable whose width is not a whole number of bytes is not "
                                               "supported (the LRM does not say where the characters go)" };
    }
    const LValue lv = safe_lvalue(g);
    llvm::Value* mm = lv_mm_ptr(lv);
    llvm::Value* z =
      lv.has_z ? lv_z_ptr(lv) : llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    return { mm, z, lv.store_width, !lv.four_state ? 1u : 0u };
}

// The scratch vector a runtime routine writes in place of a selected place, holding
// the place's current value so that what the routine leaves alone stays as it was.
// A runtime routine writes a whole vector through a pointer; a bit / part select has
// no such pointer. Its width is rounded up to whole bytes for the routines that write
// bytes, and scratch_commit cuts it back to the selection.
BodyEmitter::ScratchDest BodyEmitter::scratch_dest(const Guarded& g) {
    const uint32_t wb   = (g.width + 7) / 8 * 8;
    const bool     four = g.four_state;
    const Plane    cur  = load_guarded(g);
    llvm::Value*   must = cast(must_of(cur, four), wb, false);
    ScratchDest    s{ nullptr, llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_)), wb, !four };
    if (!four) {
        s.mm = entry_alloca(int_ty(wb), "scratch.mm");
        b_.CreateStore(must, s.mm);
        return s;
    }
    llvm::Value* may = cast(may_of(cur, four), wb, false);
    s.mm             = entry_alloca(int_ty(2 * wb), "scratch.mm");
    b_.CreateStore(packed(must, may, zero(wb)).mm, s.mm);
    if (g.has_z) {
        s.z = entry_alloca(int_ty(wb), "scratch.z");
        b_.CreateStore(cast(cur.z, wb, false), s.z);
    }
    return s;
}

// Store what the runtime wrote into a scratch vector through the place, as an
// assignment of that value would: the selection's low bits, in the place's domain.
void BodyEmitter::scratch_commit(const Guarded& g, const ScratchDest& s) {
    const uint32_t w = g.width;
    if (s.two_state) {
        store_guarded(g, two_val(cast(b_.CreateLoad(int_ty(s.width), s.mm), w, false)));
        return;
    }
    llvm::Value* mm = b_.CreateLoad(int_ty(2 * s.width), s.mm);
    Plane        p  = packed(cast(mm, w, false), cast(b_.CreateLShr(mm, s.width), w, false), zero(w));
    if (!llvm::isa<llvm::ConstantPointerNull>(s.z)) {
        p.z = cast(b_.CreateLoad(int_ty(s.width), s.z), w, false);
    }
    store_guarded(g, p);
}

// The runtime writes a target through a pointer. A select has none, and an entry of an
// associative array has none until it is allocated, which a call that writes nothing must
// not do (LRM 7.8.7). For those the call writes a stand-in, and commit_output assigns it.
BodyEmitter::OutputArg BodyEmitter::output_arg(Index i) {
    const bool entry = in_assoc_entry(i);
    OutputArg  out{ .arg = i, .entry = entry, .lv = place(i, entry ? Access::Read : Access::Create) };
    if (out.lv.is_string) {
        if (entry) {
            out.str = entry_alloca(str_slot_ty(), "scratch.str");
            emit_str_init(out.str);
        }
    } else if (entry || is_select(out.lv)) {
        out.vec = scratch_dest(out.lv);
    }
    return out;
}

// Assigns the stand-in to its target where `written` holds.
void BodyEmitter::commit_output(const OutputArg& out, llvm::Value* written) {
    auto* const store = llvm::BasicBlock::Create(ctx_, "output.store", fn_);
    auto* const cont  = llvm::BasicBlock::Create(ctx_, "output.cont", fn_);
    b_.CreateCondBr(written, store, cont);
    b_.SetInsertPoint(store);
    const Guarded lv = out.entry ? place(out.arg, Access::Create) : out.lv;
    if (out.str != nullptr) {
        llvm::Value* const snap = str_chg_snapshot(lv);
        b_.CreateCall(RUNTIME_FN(rt_string_move), { lv_string_ptr(lv, StringUse::Write), out.str });
        str_chg_after(lv, snap);
    } else {
        scratch_commit(lv, *out.vec);
    }
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    if (out.str != nullptr) {
        b_.CreateCall(RUNTIME_FN(rt_string_deinit), { out.str });
    }
}

BodyEmitter::FormatArg BodyEmitter::format_arg(Index i, Index fmt_value, ExtraIndex fmt, uint32_t fmt_len, TickScale scale) {
    if (fmt_value == kNoFormatValue) {
        return { b_.CreateGlobalString(ir_->extra_bytes(fmt, fmt_len)),
                 llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_)) };
    }
    llvm::StructType* sty = fmt_dyn_struct_ty();
    llvm::Value*      ctx = entry_alloca(sty, "fmt_dyn");
    b_.CreateStore(b_.getInt64(scale.value()), b_.CreateStructGEP(sty, ctx, 0));
    b_.CreateStore(alloc_site_global(loc_text(i), "format string"), b_.CreateStructGEP(sty, ctx, 1));
    return { b_.CreateCall(RUNTIME_FN(rt_string_data), { str_of(fmt_value) }), ctx };
}

void BodyEmitter::lower_sformat(Index i) {
    const auto info = ir_->extra_data<SformatInfo>(ir_->payload(i).extra);

    const std::span<const Index> args = ir_->region(info.args);
    llvm::Value*                 arr  = build_rt_args(args, ir_->words(info.signs));
    llvm::Value*                 argc = b_.getInt32(static_cast<uint32_t>(args.size()));
    const FormatArg f = format_arg(i, info.fmt_value, info.fmt, info.fmt_len, info.tick_scale);
    const Guarded                lv   = place(info.dst, Access::Create);
    if (lv.is_string) {
        llvm::Value* snap = str_chg_snapshot(lv);
        b_.CreateCall(RUNTIME_FN(rt_sformat_str), { lv_string_ptr(lv, StringUse::Write), f.fmt, argc, arr,
                                          alloc_site_global(loc_text(i), "string"), f.dyn });
        str_chg_after(lv, snap);
        return;
    }
    if (is_select(lv) || lv.store_width % 8 != 0) {
        const ScratchDest sd = scratch_dest(lv);
        b_.CreateCall(
          RUNTIME_FN(rt_sformat),
          { sd.mm, sd.z, b_.getInt32(sd.width), f.fmt, argc, arr, b_.getInt32(sd.two_state ? 1u : 0u), f.dyn });
        scratch_commit(lv, sd);
        return;
    }
    const auto [mm, z, width, flags] = string_dest(lv, "$sformat / $swrite");
    const ServiceSnapshot old          = service_snapshot(lv);
    b_.CreateCall(RUNTIME_FN(rt_sformat),
                  { mm, z, b_.getInt32(width), f.fmt, argc, arr, b_.getInt32(flags), f.dyn });
    service_after_write(lv, old);
}

void BodyEmitter::lower_sformatf(Index i) {
    const auto info = ir_->extra_data<SformatfInfo>(ir_->payload(i).extra);

    const std::span<const Index> args = ir_->region(info.args);
    llvm::Value*                 arr  = build_rt_args(args, ir_->words(info.signs));
    const FormatArg f = format_arg(i, info.fmt_value, info.fmt, info.fmt_len, info.tick_scale);
    b_.CreateCall(RUNTIME_FN(rt_sformat_str),
                  { str_of(i), f.fmt, b_.getInt32(static_cast<uint32_t>(args.size())), arr,
                    alloc_site_global(loc_text(i), "string"), f.dyn });
}

void BodyEmitter::lower_ferror(Index i) {
    const Index   dst = ir_->payload(i).binary.l;
    llvm::Value*  fd  = cast(must_of(ir_->payload(i).binary.r), 32, true);
    const Guarded lv  = place(dst, Access::Create);
    if (lv.is_string) {
        llvm::Value* snap = str_chg_snapshot(lv);
        llvm::Value* r    = b_.CreateCall(
          RUNTIME_FN(rt_ferror_str), { fd, lv_string_ptr(lv, StringUse::Write), alloc_site_global(loc_text(i), "string") });
        str_chg_after(lv, snap);
        set_value(i, two_val(r));
        return;
    }
    if (is_select(lv) || lv.store_width % 8 != 0) {
        const ScratchDest sd = scratch_dest(lv);
        llvm::Value* r = b_.CreateCall(RUNTIME_FN(rt_ferror),
                                       { fd, sd.mm, sd.z, b_.getInt32(sd.width), b_.getInt32(sd.two_state ? 1u : 0u) });
        scratch_commit(lv, sd);
        set_value(i, two_val(r));
        return;
    }
    const auto [mm, z, width, flags] = string_dest(lv, "$ferror");
    const ServiceSnapshot old          = service_snapshot(lv);
    llvm::Value* r = b_.CreateCall(RUNTIME_FN(rt_ferror), { fd, mm, z, b_.getInt32(width), b_.getInt32(flags) });
    service_after_write(lv, old);
    set_value(i, two_val(r));
}

// Lower a $fscanf / $sscanf: build the rt_scan_arg[] descriptor array from the
// output lvalues, then call the runtime scanner with the source (an FD, or a
// spilled string for $sscanf). A packed target that is not the whole storage goes
// through a scratch vector (scratch_dest); a
// `string` object target rides the descriptor's flags-bit1 variant.
void BodyEmitter::lower_scanf(Index i) {
    const auto        info = ir_->extra_data<ScanfInfo>(ir_->payload(i).extra);
    const std::string fmt  = ir_->extra_bytes(info.fmt, info.fmt_len);

    const std::span<const Index> outs = ir_->region(info.args);
    const auto                   n    = static_cast<uint32_t>(outs.size());
    // The conversion character of each output, as the frontend parsed the format.
    const std::string convs = ir_->extra_bytes(info.convs, n);

    llvm::StructType*         sty = scan_arg_struct_ty();
    llvm::Value*              arr = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    std::vector<ServiceSnapshot> olds(n);
    std::vector<OutputArg>       dests;
    dests.reserve(n);
    if (n > 0) {
        arr = entry_alloca(llvm::ArrayType::get(sty, n), "scan_args");
        for (uint32_t k = 0; k < n; ++k) {
            const OutputArg& out = dests.emplace_back(output_arg(outs[k]));
            const Guarded&   lv  = out.lv;
            llvm::Value*  elt = b_.CreateConstInBoundsGEP1_32(sty, arr, k);
            llvm::Value*  nul = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
            if (lv.is_string) {
                // Open the str_chg bracket before taking the Write-use handle.
                if (out.str == nullptr) {
                    olds[k] = service_snapshot(lv);
                }
                b_.CreateStore(nul, b_.CreateStructGEP(sty, elt, 0));
                b_.CreateStore(nul, b_.CreateStructGEP(sty, elt, 1));
                b_.CreateStore(b_.getInt32(0), b_.CreateStructGEP(sty, elt, 2));
                b_.CreateStore(b_.getInt32(2u), b_.CreateStructGEP(sty, elt, 3));
                b_.CreateStore(out.str != nullptr ? out.str : lv_string_ptr(lv, StringUse::Write),
                               b_.CreateStructGEP(sty, elt, 4));
                b_.CreateStore(alloc_site_global(loc_text(i), "string"), b_.CreateStructGEP(sty, elt, 5));
                continue;
            }
            // A never-z target (z elision) passes a null z pointer. Flags bit0
            // marks a 2-state slot: the runtime writes only the iW value
            // word (parsed x/z digits drop to 0 per LRM 6.3.1). An invalid
            // target hands the runtime a scratch slot (safe_lvalue).
            llvm::Value* mm;
            llvm::Value* z;
            uint32_t     width;
            bool         two_state;
            // TODO: %s into a select: the LRM does not say how the token is justified or cut.
            if (is_select(lv) && convs[k] == 's') {
                throw BackendError{ ErrorReason::Unsupported,
                                    "$fscanf / $sscanf %s into a bit-select or part-select target is not "
                                    "supported (the LRM does not define how the token is justified or cut)" };
            }
            if (out.vec) {
                const ScratchDest& sd = *out.vec;
                mm                    = sd.mm;
                z                     = sd.z;
                width                 = sd.width;
                two_state             = sd.two_state;
            } else {
                const LValue dest = safe_lvalue(lv);
                mm                = lv_mm_ptr(dest);
                z                 = dest.has_z ? lv_z_ptr(dest) : nul;
                width             = dest.store_width;
                two_state         = !dest.four_state;
                olds[k]           = service_snapshot(lv);
            }
            b_.CreateStore(mm, b_.CreateStructGEP(sty, elt, 0));
            b_.CreateStore(z, b_.CreateStructGEP(sty, elt, 1));
            b_.CreateStore(b_.getInt32(width), b_.CreateStructGEP(sty, elt, 2));
            b_.CreateStore(b_.getInt32(two_state ? 1u : 0u), b_.CreateStructGEP(sty, elt, 3));
            b_.CreateStore(nul, b_.CreateStructGEP(sty, elt, 4));
            b_.CreateStore(nul, b_.CreateStructGEP(sty, elt, 5));
        }
    }

    llvm::Value* fmt_ptr = b_.CreateGlobalString(fmt);
    llvm::Value* r       = nullptr;
    if (ir_->tag(i) == Inst::Tag::Sscanf) {
        const AsciiArg s = spill_ascii_arg(info.source, "sscanf.buf");
        r = b_.CreateCall(RUNTIME_FN(rt_sscanf), { s.ptr, s.len, s.fwd, fmt_ptr, b_.getInt32(n), arr });
    } else {
        llvm::Value* fd = cast(must_of(info.source), 32, true);
        r               = b_.CreateCall(RUNTIME_FN(rt_fscanf), { fd, fmt_ptr, b_.getInt32(n), arr });
    }
    // Every conversion has landed; wake anything a written target changed
    // (an unconverted target reloads its old value and stays quiet). The conversions
    // that ran are those of the first `r` arguments (LRM 21.3.4.3).
    for (uint32_t k = 0; k < n; ++k) {
        if (dests[k].str != nullptr || dests[k].vec) {
            commit_output(dests[k], b_.CreateICmpSGT(r, b_.getInt32(k)));
        } else {
            service_after_write(dests[k].lv, olds[k]);
        }
    }
    set_value(i, two_val(r));
}

void BodyEmitter::lower_test_plusargs(Index i) {
    const auto        info = ir_->extra_data<TestPlusArgsInfo>(ir_->payload(i).extra);
    const std::string str  = ir_->extra_bytes(info.str, info.str_len);
    llvm::Value*       str_ptr = b_.CreateGlobalString(str);
    llvm::Value*       r       = b_.CreateCall(
      RUNTIME_FN(rt_test_plusargs), { str_ptr, b_.getInt32(static_cast<uint32_t>(str.size())) });
    set_value(i, two_val(r));
}

// LRM 21.6.
void BodyEmitter::lower_value_plusargs(Index i) {
    const Index dst  = ir_->payload(i).op_extra.op;
    const auto  info = ir_->extra_data<ValuePlusArgsInfo>(ir_->payload(i).op_extra.extra);
    const std::string prefix = ir_->extra_bytes(info.prefix, info.prefix_len);
    llvm::Value*      prefix_ptr = b_.CreateGlobalString(prefix);
    llvm::Value*      prefix_len = b_.getInt32(static_cast<uint32_t>(prefix.size()));

    const OutputArg out = output_arg(dst);
    const Guarded&  lv  = out.lv;
    if (lv.is_string) {
        const auto call = [&](llvm::Value* target) {
            return b_.CreateCall(
              RUNTIME_FN(rt_value_plusargs_str),
              { prefix_ptr, prefix_len, b_.getInt32(info.conv), target, alloc_site_global(loc_text(i), "string") });
        };
        llvm::Value* r = nullptr;
        if (out.str != nullptr) {
            r = call(out.str);
            commit_output(out, b_.CreateICmpSGT(r, b_.getInt32(0)));
        } else {
            llvm::Value* const snap = str_chg_snapshot(lv);
            r                       = call(lv_string_ptr(lv, StringUse::Write));
            str_chg_after(lv, snap);
        }
        set_value(i, two_val(r));
        return;
    }
    // TODO: %s into a select: the LRM does not say which end of the text is kept.
    if (is_select(lv) && info.conv == 's') {
        throw BackendError{ ErrorReason::Unsupported,
                            "$value$plusargs %s into a bit-select or part-select target is not supported "
                            "(the LRM does not say which end of the text is kept)" };
    }
    // An invalid whole target hands the runtime a scratch slot (safe_lvalue).
    const std::optional<ScratchDest>& sd = out.vec;
    llvm::Value*                      mm;
    llvm::Value*                      z;
    uint32_t                          width;
    bool                              two_state;
    if (sd) {
        mm        = sd->mm;
        z         = sd->z;
        width     = sd->width;
        two_state = sd->two_state;
    } else {
        const LValue dest = safe_lvalue(lv);
        mm                = lv_mm_ptr(dest);
        z         = dest.has_z ? lv_z_ptr(dest) : llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
        width     = dest.store_width;
        two_state = !dest.four_state;
    }
    llvm::StructType* sty = scan_arg_struct_ty();
    llvm::Value*      arg = entry_alloca(sty, "plusarg_val");
    b_.CreateStore(mm, b_.CreateStructGEP(sty, arg, 0));
    b_.CreateStore(z, b_.CreateStructGEP(sty, arg, 1));
    b_.CreateStore(b_.getInt32(width), b_.CreateStructGEP(sty, arg, 2));
    b_.CreateStore(b_.getInt32(two_state ? 1u : 0u), b_.CreateStructGEP(sty, arg, 3));

    const ServiceSnapshot old = sd ? ServiceSnapshot{} : service_snapshot(lv);
    llvm::Value*          r =
      b_.CreateCall(RUNTIME_FN(rt_value_plusargs), { prefix_ptr, prefix_len, b_.getInt32(info.conv), arg });
    if (sd) {
        commit_output(out, b_.CreateICmpSGT(r, b_.getInt32(0)));
    } else {
        service_after_write(lv, old);
    }
    set_value(i, two_val(r));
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
BodyEmitter::MemTarget BodyEmitter::resolve_mem_target(Index       target,
                                               Ref         type,
                                               Ref         base_type,
                                               uint32_t    slice,
                                               Index       slice_base,
                                               Index       slice_end,
                                               const char* task) {
    const Guarded g = place(target, Access::Create);
    if (g.is_string) {
        throw BackendError{ ErrorReason::Unsupported,
                            std::string(task) + " target is an array of strings, which is not supported" };
    }
    emit_bounds_reports(g, /*is_write=*/true);

    const Ref  named     = slice != kMemSliceNone ? base_type : type;
    const Type named_ty  = std::get<Type>(mod_.pool.get(named));
    const Type loaded    = std::get<Type>(mod_.pool.get(type));
    const bool queue     = named_ty.kind == Type::Kind::Queue;
    const bool assoc     = named_ty.kind == Type::Kind::Assoc;
    const bool container = queue || assoc || named_ty.kind == Type::Kind::DynArray;
    if (slice != kMemSliceNone && (slice == kMemSliceQueue) != queue) {
        throw BackendError{ ErrorReason::Internal,
                            "internal: a slice of a queue is a queue slice, and no other slice is" };
    }

    const bool        flat = !container && !g.is_agg;
    llvm::StructType* slot_ty;
    bool              four_state;
    bool              has_z;
    uint32_t          width;
    if (flat) {
        if (!g.is_signal || !design_.slot_of(g.sig).is_array) {
            throw BackendError{ ErrorReason::Unsupported,
                                std::string(task) + " target is not a memory held in a module signal" };
        }
        slot_ty    = g.slot_ty;
        four_state = g.four_state;
        has_z      = g.has_z;
        width      = g.store_width;
    } else {
        const Ref  leaf = types::leaf_type(mod_.pool, container ? named_ty.element : type);
        const Type lt   = std::get<Type>(mod_.pool.get(leaf));
        if (lt.kind == Type::Kind::DynArray || lt.kind == Type::Kind::Queue || lt.kind == Type::Kind::Assoc) {
            throw BackendError{ ErrorReason::Unsupported,
                                std::string(task) + " target is an array of dynamic arrays, queues or associative "
                                                    "arrays, which is not supported" };
        }
        const bool plain = lt.kind == Type::Kind::Logic || lt.kind == Type::Kind::LogicNeverZ ||
                           lt.kind == Type::Kind::Bit || lt.kind == Type::Kind::PackedArray ||
                           lt.kind == Type::Kind::Real || lt.kind == Type::Kind::ShortReal ||
                           (lt.kind == Type::Kind::Struct && lt.is_packed);
        if (!plain) {
            throw BackendError{ ErrorReason::Unsupported,
                                std::string(task) + " target's elements are not integral or real values" };
        }
        const Layout lay = mod_.pool.layout(leaf);
        width            = lay.width == 0 ? 1 : lay.width;
        four_state       = lay.domain == Domain::Four;
        has_z            = lay.may_z;
        slot_ty          = design_.agg_leaf_slot_ty(leaf);
    }

    if (assoc) {
        const AssocKeyInfo key = assoc_key_info(named);
        if (key.is_string || key.is_agg) {
            throw BackendError{ ErrorReason::Internal,
                                "internal: the index of an associative array a memory load fills is not integral" };
        }
        const FieldLayout& planes = layout_of(slot_ty);
        MemTarget          t;
        t.assoc        = true;
        t.assoc_handle = lv_handle_ptr(g, HandleUse::Place);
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
    llvm::Value* data = nullptr;
    llvm::Value* head = zero;
    llvm::Value* cap  = zero;
    llvm::Value* len  = nullptr;
    if (container) {
        llvm::Value* h = lv_handle_ptr(g, HandleUse::Place);
        if (queue) {
            data = b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(queue_slot_ty(), h, 0));
            head = b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), h, 1));
            len  = b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), h, 2));
            cap  = b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), h, 3));
        } else {
            data = b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(dynarr_slot_ty(), h, 0));
            len  = b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(dynarr_slot_ty(), h, 1));
        }
    }
    const int64_t words = dim(loaded);
    llvm::Value*  size  = container ? len : b_.getInt64(dim(named_ty));
    llvm::Value*  count = container && slice == kMemSliceNone ? len : b_.getInt64(words);
    llvm::Value*  lo    = zero;
    llvm::Value* left_addr  = container && slice == kMemSliceNone ? zero : b_.getInt64(loaded.left);
    llvm::Value* right_addr = container && slice == kMemSliceNone ? b_.CreateSub(len, b_.getInt64(1))
                                                                   : b_.getInt64(loaded.right);
    llvm::Value*  first      = zero; // leaves from the start of the target
    llvm::Value* ring_first = head;
    if (slice == kMemSliceQueue) {
        // LRM 7.10.1.
        llvm::Value* from = select_index(value_of(slice_base), type_of(slice_base));
        llvm::Value* to   = select_index(value_of(slice_end), type_of(slice_end));
        left_addr         = smax(from, zero);
        right_addr        = smin(to, b_.CreateSub(len, b_.getInt64(1)));
        count             = b_.CreateSelect(b_.CreateICmpSLE(left_addr, right_addr),
                                            b_.CreateAdd(b_.CreateSub(right_addr, left_addr), b_.getInt64(1)), zero);
        count = b_.CreateSelect(b_.CreateOr(any_unknown(slice_base), any_unknown(slice_end)), zero, count);
        llvm::Value* at = b_.CreateAdd(head, left_addr);
        ring_first      = b_.CreateSelect(b_.CreateICmpUGE(at, cap), b_.CreateSub(at, cap), at);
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
        count            = b_.CreateSelect(any_unknown(slice_base), zero, count);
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
        llvm::Value* slot = data;
        if (!queue) {
            llvm::Value* array =
              container ? data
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
    t.ring_head  = queue ? ring_first : zero;
    t.ring_cap   = queue ? cap : zero;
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
            service_signal_container_mutation(p.sig);
        }
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
    if (!t.container && p.is_signal) {
        vcd_touch_array(p.sig);   // bulk write: mark the array for the dump
    }
}

void BodyEmitter::lower_fread_word(Index i) {
    const Index dst = ir_->payload(i).binary.l;

    const OutputArg out = output_arg(dst);
    const Guarded&  lv  = out.lv;
    if (lv.is_string) {
        throw BackendError{ ErrorReason::Unsupported, "$fread into a string object is not supported" };
    }
    if (out.vec) {
        // TODO: a select whose width is not a whole number of bytes: the LRM does not say
        // which byte loses its bits (21.3.4.4).
        if (is_select(lv) && lv.width % 8 != 0) {
            throw BackendError{ ErrorReason::Unsupported,
                                "$fread into a bit-select or part-select whose width is not a whole number of "
                                "bytes is not supported (the LRM does not say which byte loses its bits)" };
        }
        // Read into a scratch vector, then store it through the place.
        const ScratchDest& sd   = *out.vec;
        const auto        none = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
        // clang-format off
        llvm::Value* r = b_.CreateCall(RUNTIME_FN(rt_fread), { cast(must_of(ir_->payload(i).binary.r), 32, true), sd.mm, sd.z,
            b_.getInt32(0), b_.getInt32(sd.width), b_.getInt32(type_of(dst).four_state ? 1u : 0u), none,
            b_.getInt32(0), b_.getInt64(0), b_.getInt64(0), b_.getInt64(0), b_.getInt64(1), b_.getInt64(0),
            b_.getInt64(0), b_.getInt64(0), b_.getInt64(0), b_.getInt32(sd.two_state ? 4u : 0u), none, b_.getInt64(0) });
        // clang-format on
        commit_output(out, b_.CreateICmpSGT(r, b_.getInt32(0)));
        set_value(i, two_val(r));
        return;
    }
    // A never-z target (z elision) passes a null z pointer; a 2-state
    // slot sets flags bit2 so the runtime writes only the iW value word. An
    // invalid target hands the runtime a scratch slot (safe_lvalue).
    const LValue dest = safe_lvalue(lv);
    llvm::Value* mm   = lv_mm_ptr(dest);
    llvm::Value* z  = dest.has_z ? lv_z_ptr(dest) : llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    llvm::Value* fd = cast(must_of(ir_->payload(i).binary.r), 32, true);

    const uint32_t        four   = type_of(dst).four_state ? 1u : 0u;
    const uint32_t        flags  = !dest.four_state ? 4u : 0u;
    const ServiceSnapshot old    = service_snapshot(lv);
    const auto            no_ptr = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    llvm::Value*          r      = b_.CreateCall(RUNTIME_FN(rt_fread),
                                                 { fd,
                                                   mm,
                                                   z,
                                                   b_.getInt32(0),
                                                   b_.getInt32(dest.store_width),
                                                   b_.getInt32(four),
                                                   no_ptr,
                                                   b_.getInt32(0),
                                                   b_.getInt64(0),
                                                   b_.getInt64(0),
                                                   b_.getInt64(0),
                                                   b_.getInt64(1),
                                                   b_.getInt64(0),
                                                   b_.getInt64(0),
                                                   b_.getInt64(0),
                                                   b_.getInt64(0),
                                                   b_.getInt32(flags),
                                                   no_ptr,
                                                   b_.getInt64(0) });
    service_after_write(lv, old);
    set_value(i, two_val(r));
}

void BodyEmitter::lower_fread_mem(Index i) {
    const Index fdi  = ir_->payload(i).op_extra.op;
    const auto  info = ir_->extra_data<FreadMemInfo>(ir_->payload(i).op_extra.extra);
    const MemTarget t = resolve_mem_target(
      info.target, info.type, info.base_type, info.slice, info.slice_base, info.slice_end, "$fread");

    llvm::Value*   fd     = cast(must_of(fdi), 32, true);
    const auto     i64_of = [&](Index idx) { return cast(must_of(idx), 64, true); };
    const bool     has_start = info.start != kNoIndex;
    const bool     has_count = info.count != kNoIndex;
    llvm::Value*   start     = has_start ? i64_of(info.start) : b_.getInt64(0);
    llvm::Value*   cnt       = has_count ? i64_of(info.count) : b_.getInt64(0);
    const uint32_t flags     = (has_start ? 1u : 0u) | (has_count ? 2u : 0u) | (!t.four_state ? 4u : 0u);

    if (t.assoc) {
        llvm::Value* aflags = b_.getInt32(flags | (t.four_state ? 8u : 0u) | (t.key_signed ? 16u : 0u));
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
                                       b_.getInt32(flags),
                                       loc_global(loc_text(i)),
                                       now });
    finish_mem_load(t, r, "fread");
    set_value(i, two_val(r));
}

void BodyEmitter::lower_readmem(Index i) {
    const auto      info  = ir_->extra_data<ReadMemInfo>(ir_->payload(i).op_extra.extra);
    const Index     fname = ir_->payload(i).op_extra.op;
    const MemTarget t = resolve_mem_target(
      info.target, info.type, info.base_type, info.slice, info.slice_base, info.slice_end, "$readmem");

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

    const uint32_t flags = (info.hex ? 1u : 0u) | (has_start ? 2u : 0u) | (has_finish ? 4u : 0u) |
                           (t.four_state ? 8u : 0u) | (fname_is_str ? 16u : 0u) | (!t.four_state ? 32u : 0u) |
                           (info.slice != kMemSliceNone ? 64u : 0u);

    if (t.assoc) {
        llvm::Value* aflags = b_.getInt32(flags | (t.key_signed ? 128u : 0u));
        if (t.assoc_valid != nullptr) {
            aflags = b_.CreateOr(aflags, b_.CreateSelect(t.assoc_valid, b_.getInt32(0), b_.getInt32(256)));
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
        finish_mem_load(t, changed, "readmem");
        return;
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
                                           b_.getInt32(flags),
                                           loc_global(loc_text(i)) });
    finish_mem_load(t, changed, "readmem");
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
        Anchor&      a   = design_.anchors_[ga];
        llvm::Value* rec = nullptr;
        if (ga == own_anchor_ && own_ctx_ != nullptr) {
            rec = own_ctx_;
        } else {
            design_.taint("names the deferred-assertion counter of another instance");
            rec = design_.ensure_ctx(a);
        }
        const uint32_t process = design_.sched_state_.proc_sched_ord[design_.sched_state_.groups[g].front()];
        return b_.CreateInBoundsGEP(
          a.ctx_ty, rec, { b_.getInt32(0), b_.getInt32(a.record->field(RecordPart::DeferGeneration, process)) });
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
    const std::span<const Index> args    = ir_->region(info.args);
    llvm::Value*                 arr     = build_rt_args(args, ir_->words(info.signs));
    llvm::Value*                 fmt_ptr = b_.CreateGlobalString(fmt);
    b_.CreateCall(sink, { desc, fmt_ptr, b_.getInt32(static_cast<uint32_t>(args.size())), arr });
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
    throw BackendError{ ErrorReason::Internal, "internal: unknown dist op" };
}

} // namespace clotho::ir::backend
