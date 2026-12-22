#pragma once

#include <llvm/IR/IRBuilder.h>

namespace clotho::ir::backend {

// The IRBuilder every emitter uses. It offers no CreateAlloca: an alloca outside a
// function's entry block takes new stack each time it runs and gives it back only at
// return, so a slot made in a loop overflows the stack. BodyEmitter::entry_alloca is the one
// way to make a slot.
class LlvmBuilder : public llvm::IRBuilder<> {
public:
    using llvm::IRBuilder<>::IRBuilder;

    template <typename... Args>
    llvm::AllocaInst* CreateAlloca(Args&&...) = delete;
};

} // namespace clotho::ir::backend
