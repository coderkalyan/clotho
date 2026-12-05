// The code a recompile within the run replaces a unit's entries with
// (docs/design/TIERING.md, "Swapping code"): a copy of the unit module that keeps
// only the bodies the entries reach and binds everything else to the first
// compilation, which stays linked.

#include "ir/llvm/Backend.h"

#include <llvm/IR/InstIterator.h>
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

// Every function a kept body or kept initializer names, through constants.
void reach(llvm::Constant*                            c,
           llvm::SmallPtrSetImpl<llvm::Constant*>&    seen,
           llvm::SmallVectorImpl<llvm::GlobalValue*>& out) {
    if (!seen.insert(c).second) {
        return;
    }
    if (auto* const gv = llvm::dyn_cast<llvm::GlobalValue>(c)) {
        out.push_back(gv);
        return;
    }
    for (llvm::Value* const op : c->operands()) {
        reach(llvm::cast<llvm::Constant>(op), seen, out);
    }
}

} // namespace

void make_swap_copy(llvm::Module& m, std::span<const std::string> entries, std::span<const std::string> counters) {
    for (const std::string& name : counters) {
        if (llvm::GlobalVariable* const gv = m.getNamedGlobal(name)) {
            drop_counter_stores(*gv);
        }
    }

    // What the entries reach: functions through their bodies, and the module's
    // own (local) globals through their initializers, which the copy keeps.
    llvm::SmallPtrSet<llvm::GlobalValue*, 32>    kept;
    llvm::SmallVector<llvm::GlobalValue*, 64>    work;
    llvm::SmallPtrSet<llvm::Constant*, 32>       seen;
    llvm::SmallPtrSet<const llvm::Function*, 16> is_entry;
    for (const std::string& name : entries) {
        llvm::Function* const f = m.getFunction(name);
        assert(f != nullptr && !f->isDeclaration() && "a swap entry is defined in its unit module");
        is_entry.insert(f);
        work.push_back(f);
    }
    while (!work.empty()) {
        llvm::GlobalValue* const g = work.pop_back_val();
        if (g->isDeclaration() || !kept.insert(g).second) {
            continue;
        }
        if (auto* const f = llvm::dyn_cast<llvm::Function>(g)) {
            for (llvm::Instruction& inst : llvm::instructions(*f)) {
                for (llvm::Value* const op : inst.operands()) {
                    if (auto* const c = llvm::dyn_cast<llvm::Constant>(op)) {
                        reach(c, seen, work);
                    }
                }
            }
        } else if (auto* const gv = llvm::dyn_cast<llvm::GlobalVariable>(g); gv != nullptr && gv->hasLocalLinkage()) {
            // The copy holds a copy of it: sound only for a constant whose address
            // does not matter, which is all Backend::run leaves local to a unit.
            assert(gv->isConstant() && gv->hasGlobalUnnamedAddr() &&
                   "a swap copy duplicates only constants whose address does not matter");
            reach(gv->getInitializer(), seen, work);
        }
    }

    // Every global the module defines for all to see is the first compilation's.
    for (llvm::GlobalVariable& gv : llvm::make_early_inc_range(m.globals())) {
        if (gv.isDeclaration() || gv.hasLocalLinkage()) {
            continue;
        }
        if (gv.hasAppendingLinkage()) {
            gv.eraseFromParent();
            continue;
        }
        gv.setInitializer(nullptr);
        gv.setLinkage(llvm::GlobalValue::ExternalLinkage);
        gv.setComdat(nullptr);
    }
    // A kept function the module exports is the first compilation's too, but its
    // body stays for inlining; a coroutine's is not split again, so it is called.
    for (llvm::Function& f : m) {
        if (f.isDeclaration() || f.hasLocalLinkage() || is_entry.contains(&f) || !kept.contains(&f)) {
            continue;
        }
        if (f.isPresplitCoroutine()) {
            f.deleteBody();
        } else {
            f.setLinkage(llvm::GlobalValue::AvailableExternallyLinkage);
            f.setComdat(nullptr);
        }
    }
    // What the entries do not reach goes. Every reference out of it is dropped
    // first, so a local definition nothing kept names has no use left: it is
    // erased, and an exported one becomes a declaration.
    llvm::SmallVector<llvm::GlobalValue*, 64> dead;
    for (llvm::Function& f : m) {
        if (!f.isDeclaration() && !kept.contains(&f)) {
            f.dropAllReferences();
            if (f.hasLocalLinkage()) {
                dead.push_back(&f);
            } else {
                f.setLinkage(llvm::GlobalValue::ExternalLinkage);
                f.setComdat(nullptr);
            }
        }
    }
    for (llvm::GlobalVariable& gv : m.globals()) {
        if (gv.hasLocalLinkage() && !kept.contains(&gv)) {
            gv.dropAllReferences();
            dead.push_back(&gv);
        }
    }
    for (llvm::GlobalValue* const g : dead) {
        // A constant expression over it outlives the bodies that used it.
        g->removeDeadConstantUsers();
        assert(g->use_empty() && "nothing the entries reach names what they do not");
        g->eraseFromParent();
    }
}

} // namespace clotho::ir
