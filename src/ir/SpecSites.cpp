// Guard experiment (branch steady-census, not for merge; ir/SpecSites.h): the
// placeholders' first-compilation reading, their recompile resolution, and the fire.

#include "ir/SpecSites.h"

#include <algorithm>
#include <unordered_set>

#include <llvm/IR/Constants.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/Utils/BasicBlockUtils.h>

extern "C" {
uint8_t clotho_spec_broken = 0;
}

namespace clotho::ir::spec {

namespace {

void (*g_handler)(void*, uint32_t) = nullptr;
void* g_handler_arg                = nullptr;
void (*g_watch)(void*, uint32_t)   = nullptr;
void* g_watch_arg                  = nullptr;

enum class Kind : uint8_t { None, Load, Ne, Fire };

Kind kind_of(const llvm::CallInst& call) {
    const llvm::Function* const f = call.getCalledFunction();
    if (f == nullptr || !f->isDeclaration()) {
        return Kind::None;
    }
    const llvm::StringRef name = f->getName();
    if (name.starts_with(kLoad)) {
        return Kind::Load;
    }
    if (name.starts_with(kNe)) {
        return Kind::Ne;
    }
    if (name == kFire) {
        return Kind::Fire;
    }
    return Kind::None;
}

uint32_t site_of(const llvm::CallInst& call, unsigned arg = 0) {
    return static_cast<uint32_t>(llvm::cast<llvm::ConstantInt>(call.getArgOperand(arg))->getZExtValue());
}

void erase_declarations(llvm::Module& m) {
    std::vector<llvm::Function*> dead;
    for (llvm::Function& f : m) {
        if (f.isDeclaration() &&
            (f.getName().starts_with(kLoad) || f.getName().starts_with(kNe) || f.getName() == kFire)) {
            dead.push_back(&f);
        }
    }
    for (llvm::Function* const f : dead) {
        if (f->use_empty()) {
            f->eraseFromParent();
        }
    }
}

// Every placeholder call of `f`, by kind.
struct Calls {
    std::vector<llvm::CallInst*> loads, nes, fires;
};

Calls calls_of(llvm::Function& f) {
    Calls c;
    for (llvm::Instruction& inst : llvm::instructions(f)) {
        auto* const call = llvm::dyn_cast<llvm::CallInst>(&inst);
        if (call == nullptr) {
            continue;
        }
        switch (kind_of(*call)) {
            case Kind::Load:
                c.loads.push_back(call);
                break;
            case Kind::Ne:
                c.nes.push_back(call);
                break;
            case Kind::Fire:
                c.fires.push_back(call);
                break;
            case Kind::None:
                break;
        }
    }
    return c;
}

} // namespace

void strip(llvm::Module& m) {
    for (llvm::Function& f : m) {
        if (f.isDeclaration()) {
            continue;
        }
        const Calls c = calls_of(f);
        for (llvm::CallInst* const call : c.loads) {
            call->replaceAllUsesWith(call->getArgOperand(1));
            call->eraseFromParent();
        }
        for (llvm::CallInst* const call : c.nes) {
            call->replaceAllUsesWith(llvm::ConstantInt::getTrue(m.getContext()));
            call->eraseFromParent();
        }
        for (llvm::CallInst* const call : c.fires) {
            call->eraseFromParent();
        }
    }
    erase_declarations(m);
}

void resolve(llvm::Module& m, const Plan& plan, Stats& stats) {
    llvm::LLVMContext& ctx    = m.getContext();
    auto* const        i8     = llvm::Type::getInt8Ty(ctx);
    auto* const        i32    = llvm::Type::getInt32Ty(ctx);
    llvm::Constant*    broken = m.getOrInsertGlobal("clotho_spec_broken", i8);
    if (auto* const gv = llvm::dyn_cast<llvm::GlobalVariable>(broken)) {
        gv->setDSOLocal(false);
    }
    const llvm::FunctionCallee fire2 = m.getOrInsertFunction(
      "clotho_spec_fire2", llvm::FunctionType::get(llvm::Type::getVoidTy(ctx), { i32, i32 }, false));
    const llvm::FunctionCallee watch =
      m.getOrInsertFunction("clotho_spec_watch", llvm::FunctionType::get(llvm::Type::getVoidTy(ctx), { i32 }, false));
    const auto speculated = [&](uint32_t site) { return plan.value.contains(site); };
    for (llvm::Function& f : m) {
        if (f.isDeclaration()) {
            continue;
        }
        const Calls c = calls_of(f);
        // The rows this function's sunk stores may write: a load of one keeps reading memory.
        std::unordered_set<uint32_t> written;
        for (llvm::CallInst* const call : c.nes) {
            const uint32_t site = site_of(*call);
            const bool     sunk = llvm::cast<llvm::ConstantInt>(call->getArgOperand(2))->isOne();
            if (sunk && speculated(site) && !plan.exit_model) {
                const std::vector<uint32_t>& rows = plan.rows.at(site);
                written.insert(rows.begin(), rows.end());
            }
        }
        for (llvm::CallInst* const call : c.loads) {
            const uint32_t site = site_of(*call);
            llvm::Value*   v    = call->getArgOperand(1);
            if (speculated(site) && !plan.watch) {
                const std::vector<uint32_t>& rows = plan.rows.at(site);
                if (std::ranges::none_of(rows, [&](uint32_t r) { return written.contains(r); })) {
                    v = llvm::ConstantInt::get(ctx, plan.value.at(site));
                    ++stats.loads;
                } else {
                    ++stats.loads_kept;
                }
            }
            call->replaceAllUsesWith(v);
            call->eraseFromParent();
        }
        for (llvm::CallInst* const call : c.nes) {
            const uint32_t site = site_of(*call);
            const bool     sunk = llvm::cast<llvm::ConstantInt>(call->getArgOperand(2))->isOne();
            llvm::Value*   ne   = llvm::ConstantInt::getTrue(ctx);
            if (plan.watch && speculated(site)) {
                // Every store as written, and a call where it differs from the assumption.
                llvm::IRBuilder<>  b(call);
                llvm::Value* const differs =
                  b.CreateICmpNE(call->getArgOperand(1), llvm::ConstantInt::get(ctx, plan.value.at(site)));
                llvm::Instruction* const then = llvm::SplitBlockAndInsertIfThen(differs, call->getIterator(), false);
                llvm::IRBuilder<>(then).CreateCall(watch, { call->getArgOperand(0) });
                ++(sunk ? stats.sunk : stats.guarded);
            } else if (plan.guards && speculated(site)) {
                llvm::IRBuilder<> b(call);
                ne = b.CreateICmpNE(call->getArgOperand(1), llvm::ConstantInt::get(ctx, plan.value.at(site)));
                if (sunk && !plan.exit_model) {
                    ne = b.CreateOr(ne, b.CreateICmpNE(b.CreateLoad(i8, broken), b.getInt8(0)));
                }
                ++(sunk ? stats.sunk : stats.guarded);
            }
            call->replaceAllUsesWith(ne);
            call->eraseFromParent();
        }
        for (llvm::CallInst* const call : c.fires) {
            const uint32_t site   = site_of(*call);
            const uint32_t site_z = site_of(*call, 1);
            if (!plan.watch && plan.guards && speculated(site) && (site_z == kNoSite || speculated(site_z))) {
                llvm::IRBuilder<> b(call);
                b.CreateCall(fire2, { call->getArgOperand(0), call->getArgOperand(1) });
            }
            call->eraseFromParent();
        }
    }
    erase_declarations(m);
}

void set_fire_handler(void (*handler)(void*, uint32_t), void* arg) {
    g_handler     = handler;
    g_handler_arg = arg;
}

void set_watch_handler(void (*handler)(void*, uint32_t), void* arg) {
    g_watch     = handler;
    g_watch_arg = arg;
}

} // namespace clotho::ir::spec

extern "C" void clotho_spec_fire2(uint32_t site, uint32_t site_z) {
    (void)site_z;
    clotho_spec_broken = 1;
    if (clotho::ir::spec::g_handler != nullptr) {
        clotho::ir::spec::g_handler(clotho::ir::spec::g_handler_arg, site);
    }
}

extern "C" void clotho_spec_watch(uint32_t site) {
    if (clotho::ir::spec::g_watch != nullptr) {
        clotho::ir::spec::g_watch(clotho::ir::spec::g_watch_arg, site);
    }
}
