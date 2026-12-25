
#include "ir/Printer.h"
#include "ir/Schedules.h"
#include "ir/llvm/BodyEmitter.h"
#include "ir/llvm/EncodingCheck.h"

namespace clotho::ir::backend {

// Widen with the index's own signedness so a report prints -1 rather than 4294967295.
llvm::Value* BodyEmitter::bounds_index(Index idx_expr) {
    return cast(must_of(idx_expr), 64, true);
}

llvm::Constant* BodyEmitter::loc_global(const SourceText& at) {
    auto* const i32  = b_.getInt32Ty();
    auto* const rec  = loc_ty();
    auto*       init = llvm::ConstantStruct::get(rec,
                                                 { b_.CreateGlobalString(at.where, "loc.at"),
                                                   b_.CreateGlobalString(at.line, "loc.src"),
                                                   llvm::ConstantInt::get(i32, at.line_no),
                                                   llvm::ConstantInt::get(i32, at.column),
                                                   llvm::ConstantInt::get(i32, at.end_column) });
    return new llvm::GlobalVariable(
      env_->llmod, rec, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init, "clotho.loc");
}

// Pass the same SourceText for `idx` and `acc` when there is no separate index.
llvm::Constant* BodyEmitter::bounds_site_global(const SourceText&  idx,
                                            const SourceText&  acc,
                                            const std::string& name,
                                            BoundsWhat         what,
                                            int32_t            left,
                                            int32_t            right,
                                            int32_t            width) {
    auto*       i32 = b_.getInt32Ty();
    auto* const rec  = bounds_site_ty();
    auto*       init = llvm::ConstantStruct::get(rec,
                                                 { loc_global(idx),
                                                   loc_global(acc),
                                                   b_.CreateGlobalString(name, "bounds.of"),
                                                   llvm::ConstantInt::get(i32, static_cast<int32_t>(what)),
                                                   llvm::ConstantInt::get(i32, static_cast<uint32_t>(left)),
                                                   llvm::ConstantInt::get(i32, static_cast<uint32_t>(right)),
                                                   llvm::ConstantInt::get(i32, static_cast<uint32_t>(width)) });
    return new llvm::GlobalVariable(env_->llmod, rec, /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage, init, "clotho.bounds.site");
}

std::string Emitter::bounds_name(const LValueInfo& lv) const {
    return lv.is_signal ? mod_.signal(lv.sig).name : std::string("<local>");
}

std::string Emitter::queue_site_name(const LValueInfo& lv) const {
    if (!lv.is_signal || !is_queue_type(lv.type) || queue_type_bound(lv.type) == 0) {
        return {};
    }
    // Declared name alone so shared code bakes no instance path.
    const std::string& full = mod_.signal(lv.sig).name;
    return full.substr(full.rfind('.') == std::string::npos ? 0 : full.rfind('.') + 1);
}

void BodyEmitter::add_elem_bounds_check(LValueInfo&       target,
                                    Index             at,
                                    const LValueInfo& named,
                                    Index             idx_expr,
                                    llvm::Value*      inrange,
                                    llvm::Value*      unknown,
                                    llvm::Value*      extent,
                                    int32_t           left,
                                    int32_t           right) {
    // A place need not be loaded or stored to be used, so an `attempt` is left where it is formed.
    if (in_attempt()) {
        fail_attempt_unless(inrange, FaultKind::Index);
        return;
    }
    if (!sanitizer_on(config_.sanitizers, Sanitizer::Bounds)) {
        return;
    }
    target.bounds_checks.push_back(BoundsCheck{
      .inrange = inrange,
      .index   = bounds_index(idx_expr),
      .unknown = unknown,
      .extent  = extent,
      .site    = bounds_site_global(loc_text(idx_expr), loc_text(at), bounds_name(named),
                                    BoundsWhat::Element, left, right),
    });
}

// LRM 11.5.1. TODO(xsan): carry the declared [msb:lsb] range on select records.
void BodyEmitter::add_select_bounds_check(LValueInfo&          target,
                                      Index                at,
                                      Index                off_expr,
                                      const SelectVerdict& v,
                                      BoundsWhat           what,
                                      uint32_t             container_width,
                                      uint32_t             sel_width) {
    if (in_attempt()) {
        fail_attempt_unless(v.fully, FaultKind::Index);
        return;
    }
    if (!sanitizer_on(config_.sanitizers, Sanitizer::Bounds)) {
        return;
    }
    target.bounds_checks.push_back(BoundsCheck{
      .inrange = v.fully,
      .index   = bounds_index(off_expr),
      .unknown = any_unknown(off_expr),
      .extent  = b_.getInt64(container_width),
      .partial = v.partial,
      .site    = bounds_site_global(loc_text(off_expr), loc_text(at), bounds_name(target), what,
                                    0, 0, static_cast<int32_t>(sel_width)),
    });
}

// LRM 6.16.2, 6.16.3.
void BodyEmitter::emit_string_bounds_check(Index              at,
                                       llvm::Value*       str,
                                       Index              idx_expr,
                                       const std::string& name,
                                       bool               is_write) {
    if (!checks_bounds()) {
        return;
    }
    llvm::Value* len   = b_.CreateCall(RUNTIME_FN(rt_string_len), { str });
    llvm::Value* index = bounds_index(idx_expr);
    llvm::Value* inrange = b_.CreateAnd(b_.CreateICmpSGE(index, b_.getInt64(0)), b_.CreateICmpSLT(index, len));
    if (in_attempt()) {
        fail_attempt_unless(b_.CreateAnd(inrange, b_.CreateNot(any_unknown(idx_expr))), FaultKind::Index);
        return;
    }
    emit_bounds_report(
      BoundsCheck{
        .inrange = inrange,
        .index   = index,
        .unknown = any_unknown(idx_expr),
        .extent  = len,
        .site    = bounds_site_global(loc_text(idx_expr), loc_text(at), name, BoundsWhat::Char, 0, 0),
      },
      is_write);
}

// LRM 7.10.2.2 - 7.10.2.5. `limit` is `len` for insert, `len - 1` for delete.
void BodyEmitter::emit_queue_bounds_check(Index             at,
                                      llvm::Value*      handle,
                                      Index             idx_expr,
                                      const LValueInfo& named,
                                      bool              allow_append) {
    if (!checks_bounds()) {
        return;
    }
    llvm::Value* len   = container_len(handle, named.type);
    llvm::Value* index = bounds_index(idx_expr);
    llvm::Value* hi    = allow_append ? b_.CreateICmpSLE(index, len) : b_.CreateICmpSLT(index, len);
    llvm::Value* inrange = b_.CreateAnd(b_.CreateICmpSGE(index, b_.getInt64(0)), hi);
    if (in_attempt()) {
        fail_attempt_unless(b_.CreateAnd(inrange, b_.CreateNot(any_unknown(idx_expr))), FaultKind::Index);
        return;
    }
    emit_bounds_report(
      BoundsCheck{
        .inrange = inrange,
        .index   = index,
        .unknown = any_unknown(idx_expr),
        .extent  = len,
        .site    = bounds_site_global(loc_text(idx_expr), loc_text(at), bounds_name(named), BoundsWhat::QueueOp, 0, 0),
      },
      /*is_write=*/true);
}

// LRM 7.10.2.4, 7.10.2.5, Table 7-1.
void BodyEmitter::emit_empty_pop_bounds_check(Index at, llvm::Value* handle, const LValueInfo& named) {
    if (!checks_bounds()) {
        return;
    }
    llvm::Value* len = container_len(handle, named.type);
    emit_bounds_report(BoundsCheck{
                         .inrange = b_.CreateICmpNE(len, b_.getInt64(0)),
                         .index   = b_.getInt64(0),
                         .extent  = len,
                         .site    = bounds_site_global(loc_text(at), loc_text(at),
                                                       bounds_name(named), BoundsWhat::EmptyPop,
                                                       0, 0),
                       },
                       /*is_write=*/false);
}

// LRM 7.8.6. Warning is emitted only under --sanitize=bounds; null `kvalid` means statically valid.
void BodyEmitter::emit_assoc_key_bounds_check(llvm::Value* kvalid, const LValueInfo& map, Index key, bool is_write) {
    if (!checks_bounds() || kvalid == nullptr) {
        return;
    }
    emit_bounds_report(
      BoundsCheck{
        .inrange = kvalid,
        .index   = b_.getInt64(0),
        .unknown = b_.getInt1(true),
        .extent  = b_.getInt64(0),
        .site    = bounds_site_global(loc_text(key), loc_text(key), bounds_name(map), BoundsWhat::AssocKey, 0, 0),
      },
      is_write);
}

void BodyEmitter::lower_report_if(Index i) {
    const auto& p = ir_->payload(i).op_imm;
    switch (static_cast<ReportKind>(p.imm)) {
        case ReportKind::QueryDimForbidden:
            if (!sanitizer_on(config_.sanitizers, Sanitizer::Bounds)) {
                return;
            }
            emit_report_when(
              b_.CreateNot(b_.CreateIsNull(must_of(value_of(p.op), type_of(p.op).four_state))),
              RUNTIME_FN(rt_query_dim_report),
              i);
            return;
    }
}

// A cold branch that calls `report` with the source position of `at` and the time when
// `hit` is true, and carries on.
void BodyEmitter::emit_report_when(llvm::Value* hit, llvm::FunctionCallee report, Index at) {
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* bad  = llvm::BasicBlock::Create(ctx_, "report.bad", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "report.ok", fn);
    auto* br   = b_.CreateCondBr(hit, bad, cont);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    b_.SetInsertPoint(bad);
    llvm::Value* now = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    b_.CreateCall(report, { loc_global(loc_text(at)), now });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

void BodyEmitter::fail_attempt_unless(llvm::Value* ok, FaultKind kind) {
    if (const auto* c = llvm::dyn_cast<llvm::ConstantInt>(ok); c != nullptr && c->isOne()) {
        return;
    }
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* bad  = llvm::BasicBlock::Create(ctx_, "attempt.fail", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "attempt.ok", fn);
    b_.CreateCondBr(ok, cont, bad, llvm::MDBuilder(ctx_).createBranchWeights(1u << 20, 1));
    b_.SetInsertPoint(bad);
    leave_attempt(kind);
    b_.SetInsertPoint(cont);
}

// What the rest of the instruction would have undone is undone here.
void BodyEmitter::leave_attempt(FaultKind kind) {
    assert(in_attempt() && "a check is left only from an attempt body");
    if (holds_event_nets_) {
        emit_event_net_release();
    }
    for (llvm::Value* snap : str_chg_open_) {
        b_.CreateCall(RUNTIME_FN(rt_string_deinit), { snap });
    }
    if (caller_outer_ != nullptr) {
        b_.CreateCall(RUNTIME_FN(rt_caller_swap), { wheel_, caller_outer_ });
    }
    attempt_->kind->addIncoming(b_.getInt32(static_cast<uint32_t>(kind)), b_.GetInsertBlock());
    b_.CreateBr(leave_blocks(attempt_->block_depth, attempt_->end));
    // The rest of the body may not run, so its NBAs from here on need a block of their own.
    ++cur_seg_epoch_;
}

// Emitted before the access so the report fires regardless of whether the access proceeds.
void BodyEmitter::emit_bounds_report(const BoundsCheck& bc, bool is_write) {
    if (in_attempt()) {
        fail_attempt_unless(bc.inrange, FaultKind::Index);
        return;
    }
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* bad  = llvm::BasicBlock::Create(ctx_, "bounds.bad", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "bounds.ok", fn);
    b_.CreateCondBr(bc.inrange, cont, bad);

    b_.SetInsertPoint(bad);
    auto* const  i32   = b_.getInt32Ty();
    // Bits: 0=write, 1=x/z index, 2=partial part-select.
    llvm::Value* flags = b_.getInt32(is_write ? 1 : 0);
    if (bc.unknown != nullptr) {
        flags = b_.CreateOr(flags, b_.CreateShl(b_.CreateZExt(bc.unknown, i32), b_.getInt32(1)));
    }
    if (bc.partial != nullptr) {
        flags = b_.CreateOr(flags, b_.CreateShl(b_.CreateZExt(bc.partial, i32), b_.getInt32(2)));
    }
    // -1 means bounded by the declared range in the site record.
    llvm::Value* extent = bc.extent != nullptr ? bc.extent : b_.getInt64(-1);
    llvm::Value* now    = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
    b_.CreateCall(RUNTIME_FN(rt_bounds_report), { bc.site, bc.index, extent, flags, now });
    b_.CreateBr(cont);

    b_.SetInsertPoint(cont);
}

void BodyEmitter::emit_bounds_reports(const LValueInfo& lv, bool is_write) {
    for (const BoundsCheck& bc : lv.bounds_checks) {
        emit_bounds_report(bc, is_write);
    }
}

llvm::Constant* BodyEmitter::null_site_global(const SourceText& at, NullKind kind) {
    auto* const i32  = b_.getInt32Ty();
    auto* const rec  = null_site_ty();
    auto*       init =
      llvm::ConstantStruct::get(rec, { loc_global(at), llvm::ConstantInt::get(i32, static_cast<int32_t>(kind)) });
    return new llvm::GlobalVariable(env_->llmod, rec, /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage, init,
                                    "clotho.null.site");
}

llvm::GlobalVariable* BodyEmitter::caller_record(CallerKind kind) {
    const std::string name = "clotho.caller." + std::to_string(static_cast<unsigned>(kind));
    if (auto* const made = env_->llmod.getGlobalVariable(name, /*AllowInternal=*/true)) {
        return made;
    }
    const CallerDesc& desc = describe(kind);
    auto* const       text = b_.CreateGlobalString(desc.name, "clotho.caller.name", 0, &env_->llmod);
    auto* const       init =
      llvm::ConstantStruct::getAnon({ llvm::cast<llvm::Constant>(text), b_.getInt32(desc.forks_only ? 1 : 0) });
    return new llvm::GlobalVariable(
      env_->llmod, init->getType(), /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init, name);
}

std::optional<llvm::Value*> BodyEmitter::emit_schedule_guard(Index i) {
    const Inst::Tag t     = ir_->tag(i);
    const bool      fork  = t == Inst::Tag::Fork;
    // A final block's statements are a function's (LRM 9.2.3), so they are checked as one's.
    const bool                  function_body = cur_fn_ != nullptr || member_.caller == CallerKind::Final;
    const bool                  checked       = member_.checks_schedule && forbidden_in(mod_, *ir_, i, function_body);
    std::optional<llvm::Value*> outer;
    // The check reads the caller the thread set, so a statement that is checked sets it too.
    if (member_.caller != CallerKind::Allowed && (fork || tag_info(t).calls || checked)) {
        outer = b_.CreateCall(RUNTIME_FN(rt_caller_swap), { wheel_, caller_record(member_.caller) });
    }
    if (checked) {
        b_.CreateCall(RUNTIME_FN(rt_schedule_check), { wheel_, loc_global(loc_text(i)), b_.getInt32(fork ? 1 : 0) });
    }
    return outer;
}

// LRM 8.4.
void BodyEmitter::emit_null_handle_check(llvm::Value* handle, Index at, NullKind kind) {
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* bad  = llvm::BasicBlock::Create(ctx_, "null.deref", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "deref.ok", fn);
    auto* br   = b_.CreateCondBr(b_.CreateICmpEQ(handle, b_.getInt64(0)), bad, cont);
    br->setMetadata(llvm::LLVMContext::MD_prof,
                    llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    b_.SetInsertPoint(bad);
    end_failed(FaultKind::NullHandle, [&] {
        llvm::Value* now = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
        return b_.CreateCall(RUNTIME_FN(rt_null_handle), { null_site_global(loc_text(at), kind), now });
    });

    b_.SetInsertPoint(cont);
}

void BodyEmitter::emit_divzero_check(llvm::Value* divisor_zero) {
    if (sanitizer_on(config_.sanitizers, Sanitizer::DivZero)) {
        emit_report_when(divisor_zero, RUNTIME_FN(rt_divzero_report), cur_inst_);
    }
}

// Emitted only under CLOTHO_EXTRA_ASSERTS.
void BodyEmitter::emit_encoding_check(Plane v, bool four, Index at) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!four || v.fp != nullptr) {
        return;
    }
    llvm::Value* z   = v.z != nullptr ? v.z : zero(v.mm->getType()->getIntegerBitWidth() / 2);
    llvm::Value* bad  = encoding_violated(b_, v.mm, z);
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* fail = llvm::BasicBlock::Create(ctx_, "encoding.bad", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "encoding.ok", fn);
    auto* br   = b_.CreateCondBr(bad, fail, cont);
    br->setMetadata(llvm::LLVMContext::MD_prof,
                    llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));
    b_.SetInsertPoint(fail);
    // Use rt_diag_now because function bodies have no wheel argument.
    llvm::Value* now  = b_.CreateCall(RUNTIME_FN(rt_diag_now), {});
    auto*        call = b_.CreateCall(RUNTIME_FN(rt_encoding_violation), { loc_global(loc_text(at)), now });
    call->addFnAttr(llvm::Attribute::NoReturn);
    call->addFnAttr(llvm::Attribute::Cold);
    b_.CreateUnreachable();
    b_.SetInsertPoint(cont);
#else
    (void)v;
    (void)four;
    (void)at;
#endif
}

// Only 4-state packed values are audited.
void BodyEmitter::emit_xz_audit(Index i) {
    if (!config_.xz_audit) {
        return;
    }
    const auto found = design_.audit_bits_.find(ir_);
    assert(found != design_.audit_bits_.end() && "the x/z audit lowers a body the value sweep never swept");
    const ValueBits& bits = *found->second;
    const auto       k    = static_cast<uint32_t>(i);
    const Plane      v    = value_of(i);
    if (v.mm == nullptr || v.fp != nullptr || !type_of(i).four_state) {
        return;
    }
    const bool claim_x = !bits.x[k];
    const bool claim_z = !bits.z[k];
    if (!claim_x && !claim_z) {
        return;
    }
    const uint32_t w       = v.mm->getType()->getIntegerBitWidth() / 2;
    llvm::Value*   unknown = b_.CreateAnd(may_of(v, true), b_.CreateNot(must_of(v, true)));
    llvm::Value*   z       = v.z != nullptr ? v.z : zero(w);
    llvm::Value*   x_bad   = claim_x ? b_.CreateICmpNE(b_.CreateAnd(unknown, b_.CreateNot(z)), zero(w)) : b_.getFalse();
    llvm::Value*   z_bad   = claim_z ? b_.CreateICmpNE(z, zero(w)) : b_.getFalse();
    emit_xz_audit_trap(x_bad, z_bad, i);
}

void BodyEmitter::emit_xz_audit_trap(llvm::Value* x_bad, llvm::Value* z_bad, Index at) {
    llvm::Value* bad  = b_.CreateOr(x_bad, z_bad);
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* fail = llvm::BasicBlock::Create(ctx_, "xz_audit.bad", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "xz_audit.ok", fn);
    auto* br   = b_.CreateCondBr(bad, fail, cont);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));
    b_.SetInsertPoint(fail);
    llvm::Value* planes =
      b_.CreateOr(b_.CreateZExt(x_bad, b_.getInt32Ty()), b_.CreateShl(b_.CreateZExt(z_bad, b_.getInt32Ty()), 1));
    // Use rt_diag_now because function bodies have no wheel argument.
    llvm::Value* now  = b_.CreateCall(RUNTIME_FN(rt_diag_now), {});
    auto*        call = b_.CreateCall(
      RUNTIME_FN(rt_xz_audit_violation),
      { loc_global(loc_text(at)), b_.CreateGlobalString(tag_name(ir_->tag(at)), "xz_audit.inst"), planes, now });
    call->addFnAttr(llvm::Attribute::NoReturn);
    call->addFnAttr(llvm::Attribute::Cold);
    b_.CreateUnreachable();
    b_.SetInsertPoint(cont);
}

llvm::Constant* BodyEmitter::ref_site_global(const SourceText& at, std::string_view formal) {
    auto* const rec  = ref_site_ty();
    auto*       init = llvm::ConstantStruct::get(rec, { loc_global(at), b_.CreateGlobalString(formal, "ref.formal") });
    return new llvm::GlobalVariable(env_->llmod, rec, /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage, init,
                                    "clotho.ref.site");
}

// Signal handles only; containers in class bodies or other containers have no fixed address.
void BodyEmitter::emit_ref_name_table() {
    if (!design_.facts_.uses.ref_epoch) {
        return;
    }
    auto* const                  rec = ref_name_ty();
    std::vector<llvm::Constant*> rows;
    for (uint32_t i = 0; i < mod_.signals().size(); ++i) {
        const auto        sig  = static_cast<Signal>(i);
        const SignalInfo& info = mod_.signal(sig);
        if (!is_handle_type(info.type)) {
            continue;
        }
        auto* const epoch = llvm::dyn_cast<llvm::Constant>(b_.CreateStructGEP(
          handle_slot_ty(info.type), signal_lvalue(sig).base, handle_epoch_field(info.type)));
        if (epoch == nullptr) {
            continue;
        }
        rows.push_back(llvm::ConstantStruct::get(
          rec, { epoch, b_.CreateGlobalString(info.name, "ref.container") }));
    }
    if (rows.empty()) {
        return;
    }
    auto* const arr = llvm::ArrayType::get(rec, rows.size());
    auto* const gv =
      new llvm::GlobalVariable(env_->llmod, arr, /*isConstant=*/true,
                               llvm::GlobalValue::PrivateLinkage,
                               llvm::ConstantArray::get(arr, rows), "clotho.ref.names");
    b_.CreateCall(RUNTIME_FN(rt_ref_names), { gv, b_.getInt64(rows.size()) });
}

// Check the outermost witness inline; walk deeper levels in rt_ref_check (which may return in warn mode).
void BodyEmitter::emit_ref_epoch_check(const RefBinding& rb) {
    if (rb.chain == nullptr) {
        return;
    }
    auto* const fn   = b_.GetInsertBlock()->getParent();
    auto* const ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* const null = llvm::ConstantPointerNull::get(ptr);
    auto* const pair = ref_witness_ty();
    auto* const i64  = b_.getInt64Ty();
    auto* const check = llvm::BasicBlock::Create(ctx_, "ref.check", fn);
    auto* const moved = llvm::BasicBlock::Create(ctx_, "ref.moved", fn);
    auto* const done  = llvm::BasicBlock::Create(ctx_, "ref.ok", fn);
    const auto  rare_true = llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20);

    auto* br = b_.CreateCondBr(b_.CreateICmpNE(rb.chain, null), check, done);
    br->setMetadata(llvm::LLVMContext::MD_prof, rare_true);

    b_.SetInsertPoint(check);
    llvm::Value* const ep0  = b_.CreateLoad(ptr, b_.CreateInBoundsGEP(pair, rb.chain, { b_.getInt32(0), b_.getInt32(0) }));
    llvm::Value* const exp0 = b_.CreateLoad(i64, b_.CreateInBoundsGEP(pair, rb.chain, { b_.getInt32(0), b_.getInt32(1) }));
    llvm::Value* const cur  = b_.CreateLoad(i64, ep0, "ref.epoch");
    llvm::Value* const next = b_.CreateLoad(ptr, b_.CreateInBoundsGEP(pair, rb.chain, { b_.getInt32(1), b_.getInt32(0) }));
    llvm::Value* const bad  = b_.CreateOr(b_.CreateICmpNE(cur, exp0), b_.CreateICmpNE(next, null));
    auto*              br2  = b_.CreateCondBr(bad, moved, done);
    br2->setMetadata(llvm::LLVMContext::MD_prof, rare_true);

    b_.SetInsertPoint(moved);
    if (in_attempt()) {
        // A deeper chain comes here with every level current too.
        llvm::Value* const stale = b_.CreateCall(RUNTIME_FN(rt_ref_moved), { rb.chain });
        fail_attempt_unless(b_.CreateICmpEQ(stale, b_.getInt32(0)), FaultKind::StaleRef);
    } else {
        llvm::Constant* const site = ref_site_global(loc_text(cur_inst_), rb.formal);
        b_.CreateCall(RUNTIME_FN(rt_ref_check), { site, rb.chain, wheel_ })->addFnAttr(llvm::Attribute::Cold);
    }
    b_.CreateBr(done);

    b_.SetInsertPoint(done);
}

// LRM 11.9.
void BodyEmitter::lower_tagged_check(Index i) {
    const auto& p    = ir_->payload(i);
    const auto  info = ir_->extra_data<TaggedCheckInfo>(p.op_extra.extra);
    const Plane pl   = value_of(p.op_extra.op);
    const bool  four = type_of(p.op_extra.op).four_state;
    llvm::Value* const must = must_of(pl, four);
    llvm::Value* const may  = may_of(pl, four);

    // LRM 11.9. Reject x/z tag bits (must != may).
    llvm::Value* const defined = b_.CreateICmpEQ(must, may);
    llvm::Value* const hit =
      b_.CreateICmpEQ(must, llvm::ConstantInt::get(must->getType(), info.expected));
    llvm::Value* const ok = b_.CreateAnd(defined, hit);

    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* bad  = llvm::BasicBlock::Create(ctx_, "tagged.mismatch", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "tagged.ok", fn);
    auto* br   = b_.CreateCondBr(ok, cont, bad);
    br->setMetadata(llvm::LLVMContext::MD_prof,
                    llvm::MDBuilder(ctx_).createBranchWeights(1u << 20, 1));

    b_.SetInsertPoint(bad);
    end_failed(FaultKind::TagMismatch, [&] {
        llvm::Value* now = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
        return b_.CreateCall(RUNTIME_FN(rt_tagged_access),
                             { tagged_site_global(loc_text(i), info),
                               b_.CreateZExt(must, b_.getInt64Ty()),
                               b_.CreateZExt(b_.CreateNot(defined), b_.getInt32Ty()),
                               now });
    });

    b_.SetInsertPoint(cont);
}

llvm::Constant* BodyEmitter::tagged_site_global(const SourceText& at, const TaggedCheckInfo& info) {
    auto* const i32 = b_.getInt32Ty();
    auto* const rec = tagged_site_ty();

    constexpr uint32_t stride = sizeof(TaggedNameEntry) / sizeof(uint32_t);
    std::vector<llvm::Constant*> names, lens;
    for (uint32_t w = static_cast<uint32_t>(info.names.start);
         w < static_cast<uint32_t>(info.names.end); w += stride) {
        const auto e = ir_->extra_data<TaggedNameEntry>(static_cast<ExtraIndex>(w));
        names.push_back(b_.CreateGlobalString(ir_->extra_bytes(e.name_at, e.name_len)));
        lens.push_back(llvm::ConstantInt::get(i32, e.name_len));
    }
    const auto count = static_cast<uint32_t>(names.size());

    auto* const nty = llvm::ArrayType::get(raw_ptr_ty(), count);
    auto* const lty = llvm::ArrayType::get(i32, count);
    auto* const ng  = new llvm::GlobalVariable(env_->llmod, nty, /*isConstant=*/true,
                                               llvm::GlobalValue::PrivateLinkage,
                                               llvm::ConstantArray::get(nty, names),
                                               "clotho.tagged.names");
    auto* const lg  = new llvm::GlobalVariable(env_->llmod, lty, /*isConstant=*/true,
                                               llvm::GlobalValue::PrivateLinkage,
                                               llvm::ConstantArray::get(lty, lens),
                                               "clotho.tagged.lens");

    auto* init =
      llvm::ConstantStruct::get(rec,
                                { loc_global(at),
                                  b_.CreateGlobalString(ir_->extra_bytes(info.name_at, info.name_len), "tagged.member"),
                                  ng,
                                  lg,
                                  llvm::ConstantInt::get(i32, count),
                                  llvm::ConstantInt::get(i32, info.is_write) });
    return new llvm::GlobalVariable(env_->llmod, rec, /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage, init,
                                    "clotho.tagged.site");
}

// Empty `name` stores a null pointer in the record.
llvm::Constant* BodyEmitter::alloc_site_global(const SourceText& at, std::string_view what, std::string_view name) {
    auto* const rec  = alloc_site_ty();
    llvm::Constant* name_ptr = name.empty()
                                 ? static_cast<llvm::Constant*>(llvm::ConstantPointerNull::get(llvm::cast<llvm::PointerType>(raw_ptr_ty())))
                                 : static_cast<llvm::Constant*>(b_.CreateGlobalString(name, "alloc.name"));
    auto*           init =
      llvm::ConstantStruct::get(rec, { loc_global(at), b_.CreateGlobalString(what, "alloc.what"), name_ptr });
    return new llvm::GlobalVariable(env_->llmod, rec, /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage, init,
                                    "clotho.alloc.site");
}

} // namespace clotho::ir::backend
