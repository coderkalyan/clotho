#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

llvm::Function* BodyEmitter::run_once_fn() {
    if (decls_.run_once_fn != nullptr) {
        return decls_.run_once_fn;
    }
    InRoot in_root(*this);
    auto* const ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* const i32  = b_.getInt32Ty();
    auto* const ramp = llvm::FunctionType::get(ptr, { ptr, ptr }, false);
    decls_.run_once_fn =
      llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), { ptr, i32, ptr, b_.getInt1Ty() }, false),
                             llvm::Function::InternalLinkage,
                             "clotho.run_once",
                             env_->llmod);
    decls_.run_once_fn->addFnAttr(llvm::Attribute::NoInline);
    llvm::Value* const table = decls_.run_once_fn->getArg(0);
    llvm::Value* const count = decls_.run_once_fn->getArg(1);
    llvm::Value* const wheel = decls_.run_once_fn->getArg(2);
    llvm::Value* const finals = decls_.run_once_fn->getArg(3);
    table->setName("table");
    count->setName("count");
    wheel->setName("wheel");
    finals->setName("finals");

    LlvmBuilder       tb(ctx_);
    auto* const       entry = llvm::BasicBlock::Create(ctx_, "entry", decls_.run_once_fn);
    auto* const       head  = llvm::BasicBlock::Create(ctx_, "once.head", decls_.run_once_fn);
    auto* const       body  = llvm::BasicBlock::Create(ctx_, "once.body", decls_.run_once_fn);
    auto* const       done  = llvm::BasicBlock::Create(ctx_, "once.done", decls_.run_once_fn);
    auto* const       live =
      design_.queries_->design_has_finish() ? llvm::BasicBlock::Create(ctx_, "once.live", decls_.run_once_fn) : body;
    tb.SetInsertPoint(entry);
    tb.CreateBr(head);
    tb.SetInsertPoint(head);
    auto* const i = tb.CreatePHI(i32, 2);
    i->addIncoming(tb.getInt32(0), entry);
    tb.CreateCondBr(tb.CreateICmpULT(i, count), live, done);
    if (live != body) {
        tb.SetInsertPoint(live);
        llvm::Value* const finishing = tb.CreateICmpNE(tb.CreateLoad(tb.getInt8Ty(), finishing_gv()), tb.getInt8(0));
        tb.CreateCondBr(finishing, done, body);
    }
    tb.SetInsertPoint(body);
    auto* const  row = wait_elem_ty();
    llvm::Value* r   = tb.CreateInBoundsGEP(row, table, i);
    llvm::Value* fn  = tb.CreateLoad(ptr, tb.CreateStructGEP(row, r, 0));
    llvm::Value* arg = tb.CreateLoad(ptr, tb.CreateStructGEP(row, r, 1));
    llvm::Value* hdl = tb.CreateCall(ramp, fn, { arg, wheel });
    emit_trace_spawn(tb, hdl, RT_TRACE_ORG_PROCESS, "<run-once process>", nullptr);
    emit_trace_dispatch(tb, hdl, RT_TRACE_RUN_ONCE);
    tb.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { hdl });
    tb.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { hdl });
    if (design_.queries_->design_has_finish()) {
        // A $stop ends the final procedure that takes it, not the others (LRM 9.2.3).
        llvm::Value* const state   = tb.CreateLoad(tb.getInt8Ty(), finishing_gv());
        llvm::Value* const stopped = tb.CreateICmpEQ(state, tb.getInt8(rt_finishing_stop));
        tb.CreateStore(tb.CreateSelect(tb.CreateAnd(finals, stopped), tb.getInt8(0), state), finishing_gv());
    }
    i->addIncoming(tb.CreateAdd(i, tb.getInt32(1)), body);
    tb.CreateBr(head);
    tb.SetInsertPoint(done);
    tb.CreateRetVoid();
    return decls_.run_once_fn;
}

void BodyEmitter::emit_run_once(Activation which, llvm::Value* wheel, const std::vector<llvm::Function*>& procs) {
    auto it = design_.sched_state_.run_tables.find(which);
    if (it == design_.sched_state_.run_tables.end()) {
        const auto                   all = mod_.processes();
        std::vector<llvm::Constant*> rows;
        for (uint32_t g = 0; g < procs.size(); ++g) {
            if (all[design_.sched_state_.sched[g].front].activation != which) {
                continue;
            }
            rows.push_back(llvm::ConstantStruct::get(wait_elem_ty(), { design_.sym(procs[g]), design_.ramp_arg(g) }));
        }
        llvm::GlobalVariable* table = nullptr;
        if (!rows.empty()) {
            auto* const arr = llvm::ArrayType::get(wait_elem_ty(), rows.size());
            table           = new llvm::GlobalVariable(root_env_.llmod, arr, /*isConstant=*/true,
                                                       llvm::GlobalValue::PrivateLinkage, llvm::ConstantArray::get(arr, rows),
                                                       "clotho.run." + std::to_string(static_cast<unsigned>(which)));
        }
        it = design_.sched_state_.run_tables.emplace(which, std::make_pair(table, static_cast<uint32_t>(rows.size()))).first;
    }
    const auto& [table, count] = it->second;
    if (table == nullptr) {
        return;
    }
    uint32_t once = 0;
    switch (which) {
        case Activation::PreInit: once = RT_TRACE_ORG_PREINIT; break;
        case Activation::Preponed: once = RT_TRACE_ORG_PREPONED; break;
        case Activation::Observed: once = RT_TRACE_ORG_OBSERVED; break;
        case Activation::ReNba: once = RT_TRACE_ORG_RE_NBA; break;
        case Activation::Final: once = RT_TRACE_ORG_FINAL; break;
        case Activation::Initial:
        case Activation::Reactive:
        case Activation::Always: break;
    }
    emit_trace_once(once);
    b_.CreateCall(run_once_fn(), { table, b_.getInt32(count), wheel, b_.getInt1(which == Activation::Final) });
    emit_trace_once(0);
}

} // namespace clotho::ir::backend
