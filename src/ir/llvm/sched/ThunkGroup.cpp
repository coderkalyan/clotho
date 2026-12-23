#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// A simple always-with-sensitivity group lowers to a plain function (thunk)
// rather than a coroutine: it carries no state across activations.
llvm::Function* BodyEmitter::emit_thunk_group(const std::vector<uint32_t>&         members,
                                          uint32_t                             g,
                                          const std::string&                   name,
                                          const std::function<void()>&         begin_activation,
                                          const std::function<void(uint32_t)>& emit_member) {
    auto* ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto* fnty   = llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty, ptr_ty }, false);
    fn_          = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, name, env_->llmod);
    fn_->getArg(0)->setName("ctx");
    wheel_ = fn_->getArg(1);
    wheel_->setName("wheel");
    if (own_anchor_ != SignalSlot::no_anchor) {
        fn_->addParamAttr(0, llvm::Attribute::NoAlias);
    }
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn_));
    // The state callees take is root's. A thunk cannot draw, so the RNG pointer
    // is never dereferenced.
    state_     = design_.sym(design_.state_global_);
    rng_slot_  = design_.sym(design_.rng_global_);
    own_ctx_   = own_anchor_ != SignalSlot::no_anchor ? fn_->getArg(0) : nullptr;
    sched_ptr_ = nullptr;
    begin_activation();
    emit_group_count(g);
    if (design_.sched_state_.group_comb[g]) {
        for (const uint32_t m : members) {
            for (const Signal s : design_.facts_.processes[m].body.writes) {
                const auto si = static_cast<uint32_t>(s);
                if (design_.sched_state_.local_net[si] == 0 || local_alloca_.contains(si)) {
                    continue;
                }
                if (design_.signal_has_waiters(s) || design_.port_of(design_.slots_[si]) != nullptr) {
                    throw BackendError{ ErrorReason::Internal,
                                        "internal: local net '" + mod_.signal(s).name + "' has a waiter or a port" };
                }
                local_alloca_[si] = entry_alloca(design_.slots_[si].storage_ty, "net");
            }
        }
    }
    open_group_triggers(members);
    for (const uint32_t m : members) {
        emit_member(m);
    }
    design_.close_group_triggers();
    b_.CreateRetVoid();
    return fn_;
}

} // namespace clotho::ir::backend
