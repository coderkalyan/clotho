// A module's part of a recompile of the whole design within the run
// (docs/design/TIERING.md, "Swapping code"): all of its code, bound to the first
// compilation's data, which stays linked.

#include "ir/llvm/Backend.h"

#include <llvm/IR/Operator.h>

namespace clotho::ir {

namespace {

// Drop every store to the counter array `gv`; the loads and adds that fed them
// are dead and go with the optimizer.
void drop_counter_stores(llvm::GlobalVariable& gv) {
    llvm::SmallVector<llvm::StoreInst*, 64> dead;
    llvm::SmallVector<llvm::Value*, 16>     work{ &gv };
    while (!work.empty()) {
        llvm::Value* const v = work.pop_back_val();
        for (llvm::User* const u : v->users()) {
            if (auto* const st = llvm::dyn_cast<llvm::StoreInst>(u)) {
                if (st->getPointerOperand() == v) {
                    dead.push_back(st);
                }
            } else if (llvm::isa<llvm::GEPOperator>(u)) {
                work.push_back(u);
            }
        }
    }
    for (llvm::StoreInst* const st : dead) {
        st->eraseFromParent();
    }
}

} // namespace

void make_whole_copy(llvm::Module& m, std::span<const std::string> counters) {
    for (const std::string& name : counters) {
        if (llvm::GlobalVariable* const gv = m.getNamedGlobal(name)) {
            drop_counter_stores(*gv);
        }
    }
    for (llvm::GlobalVariable& gv : llvm::make_early_inc_range(m.globals())) {
        if (gv.isDeclaration()) {
            continue;
        }
        if (gv.hasLocalLinkage()) {
            // The copy holds a copy of it: sound only for a constant whose address
            // does not matter, which is all Backend::run leaves local to a module.
            assert(gv.isConstant() && gv.hasGlobalUnnamedAddr() &&
                   "a recompile duplicates only constants whose address does not matter");
            continue;
        }
        if (gv.hasAppendingLinkage()) {
            gv.eraseFromParent();
            continue;
        }
        gv.setComdat(nullptr);
        if (gv.isConstant()) {
            // Its initializer stays for the optimizer to fold loads from, as the
            // first compilation did; its address is still the first compilation's.
            gv.setLinkage(llvm::GlobalValue::AvailableExternallyLinkage);
            continue;
        }
        gv.setInitializer(nullptr);
        gv.setLinkage(llvm::GlobalValue::ExternalLinkage);
    }
}

} // namespace clotho::ir
