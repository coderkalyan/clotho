#include <algorithm>
#include <utility>

#include "ir/llvm/BodyEmitter.h"

// Event nets: the nets that event controls over an expression wait on (Process::event_net).
//
// A process waits only from when it reaches its event control (LRM 9.4.2), so a change made
// before that must reach the net before that. The scan of an operand's waiters therefore
// evaluates the net itself, through its thunk entry, where it queues any other waiter.
//
// An operation on a container tells the waiters before the change is made, so it holds the
// evaluation until it is done. The NBA region holds it as well, since its updates are of one
// moment for the processes, none of which runs before it is over. But a net that releases an
// update is evaluated after each update (docs/LRM_NOTES.md, note 51).
//
// The wake word of an event net always has kEventNet set, which the scan reads as already
// queued, so a design's other wakes cost what they cost without event nets.

namespace clotho::ir::backend {

namespace {

constexpr uint64_t kEventNet     = uint64_t{ 1 } << 63;
constexpr uint64_t kEventNetBusy = uint64_t{ 1 } << 62; // held or being evaluated
constexpr uint64_t kEventNetInPass = uint64_t{ 1 } << 61; // evaluated during a pass

} // namespace

bool DesignEmitter::needs_no_thread(uint32_t k) const {
    return facts_.processes[k].simple_always && !queries_->proc_needs_thread(mod_.processes()[k]);
}

void DesignEmitter::classify_event_nets() {
    const auto all = mod_.processes();
    sched_state_.event_net.assign(all.size(), false);
    sched_state_.event_net_in_pass.assign(all.size(), false);
    sched_state_.event_net_target.assign(mod_.signals().size(), false);
    sched_state_.n_event_nets       = 0;
    sched_state_.event_net_triggers = false;
    for (uint32_t k = 0; k < all.size(); ++k) {
        // A body that draws a random number needs a frame for the stream, and a named event has
        // a waiter list of its own. Such a net is an ordinary continuous process.
        const bool in_place =
          all[k].event_net && needs_no_thread(k) && !queries_->proc_draws_rng(k) &&
          std::ranges::none_of(all[k].wait_events, [&](const WaitEvent& w) {
              return w.handle != kNoWaitHandle || w.inst != kNoWaitHandle || mod_.signal(w.signal).is_event;
          });
        if (!in_place) {
            continue;
        }
        sched_state_.event_net[k] = true;
        ++sched_state_.n_event_nets;
        for (const Signal s : facts_.processes[k].body.writes) {
            sched_state_.event_net_target[static_cast<uint32_t>(s)] = true;
            if (nba_.releases(s)) {
                sched_state_.event_net_in_pass[k] = true;
                sched_state_.event_net_triggers   = true;
            }
        }
    }
}

void BodyEmitter::emit_event_net_call(LlvmBuilder& b, llvm::Value* wake) {
    auto* const        ptr   = llvm::PointerType::getUnqual(ctx_);
    llvm::Value* const entry = b.CreateLoad(ptr, b.CreateStructGEP(wake_ty(), wake, 2));
    llvm::Value* const rec   = b.CreateLoad(ptr, b.CreateStructGEP(wake_ty(), wake, 3));
    // The net runs inside the write that changed an operand, on whatever thread wrote. It is
    // not that thread (LRM 13.4.4); it names itself around its own calls.
    ModuleEnv* const home  = std::exchange(env_, &root_env_);
    llvm::Value*     outer = nullptr;
    if (mod_.names_callers()) {
        outer = b.CreateCall(RUNTIME_FN(rt_caller_swap),
                             { design_.sched_state_.wheel_gv, llvm::ConstantPointerNull::get(ptr) });
    }
    llvm::Value* moment = nullptr;
    if (design_.sched_state_.event_net_triggers) {
        moment = b.CreateCall(RUNTIME_FN(rt_nba_net_enter), {});
    }
    b.CreateCall(llvm::FunctionType::get(b.getVoidTy(), { ptr, ptr, ptr }, false),
                 entry,
                 { wake, rec, design_.sched_state_.wheel_gv });
    if (moment != nullptr) {
        b.CreateCall(RUNTIME_FN(rt_nba_net_leave), { moment });
    }
    if (outer != nullptr) {
        b.CreateCall(RUNTIME_FN(rt_caller_swap), { design_.sched_state_.wheel_gv, outer });
    }
    env_ = home;
}

// The functions of root that evaluate event nets, and what they share.
const EventNetFns& BodyEmitter::event_net_fns() {
    EventNetFns& fns = decls_.event_net_fns;
    if (fns.visit != nullptr) {
        return fns;
    }
    auto* const   ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* const   i32  = llvm::Type::getInt32Ty(ctx_);
    llvm::Module& root = root_env_.llmod;
    const auto    var  = [&](llvm::Type* ty, const char* name) {
        return new llvm::GlobalVariable(
          root, ty, false, llvm::GlobalValue::InternalLinkage, llvm::Constant::getNullValue(ty), name);
    };
    // A ring: a net is on it at most once.
    const uint32_t cap     = design_.sched_state_.n_event_nets;
    auto* const    held_ty = llvm::ArrayType::get(ptr, cap);
    auto* const    held    = var(held_ty, "clotho.event_net.held");
    auto* const    head    = var(i32, "clotho.event_net.head");
    auto* const    tail    = var(i32, "clotho.event_net.tail");
    auto* const    hold    = var(i32, "clotho.event_net.hold");

    design_.sched_state_.event_net_hold_gv = hold;
    const auto fn = [&](std::vector<llvm::Type*> params, const char* name) {
        auto* const f = llvm::Function::Create(llvm::FunctionType::get(llvm::Type::getVoidTy(ctx_), params, false),
                                               llvm::Function::InternalLinkage,
                                               name,
                                               root);
        f->addFnAttr(llvm::Attribute::NoInline);
        f->addFnAttr(llvm::Attribute::NoUnwind);
        return f;
    };
    const auto block   = [&](llvm::Function* f, const char* name) { return llvm::BasicBlock::Create(ctx_, name, f); };
    const auto slot_at = [&](LlvmBuilder& b, llvm::Value* i) {
        return b.CreateInBoundsGEP(held_ty, held, { b.getInt32(0), b.CreateURem(i, b.getInt32(cap)) });
    };

    // visit(wake): an operand of the net changed.
    fns.visit = fn({ ptr }, "clotho.event_net");
    {
        llvm::Value* const wake = fns.visit->getArg(0);
        LlvmBuilder        b(block(fns.visit, "entry"));
        auto* const        idle = block(fns.visit, "idle");
        auto* const        put  = block(fns.visit, "hold");
        auto* const        now  = block(fns.visit, "evaluate");
        auto* const        done = block(fns.visit, "done");
        llvm::Value* const word = b.CreateLoad(sched_word_ty(), wake);
        // A net held already is evaluated later, and one that its own expression changes is not
        // waiting for that change.
        b.CreateCondBr(b.CreateICmpNE(b.CreateAnd(word, b.getInt64(kEventNetBusy)), b.getInt64(0)), done, idle);
        b.SetInsertPoint(idle);
        b.CreateStore(b.CreateOr(word, b.getInt64(kEventNetBusy)), wake);
        llvm::Value* const by =
          b.CreateSelect(b.CreateICmpNE(b.CreateAnd(word, b.getInt64(kEventNetInPass)), b.getInt64(0)),
                         b.getInt32(static_cast<uint32_t>(NetHold::Change)),
                         b.getInt32(~0u));
        b.CreateCondBr(b.CreateICmpNE(b.CreateAnd(b.CreateLoad(i32, hold), by), b.getInt32(0)), put, now);
        b.SetInsertPoint(put);
        llvm::Value* const t = b.CreateLoad(i32, tail);
        b.CreateStore(wake, slot_at(b, t));
        b.CreateStore(b.CreateAdd(t, b.getInt32(1)), tail);
        b.CreateBr(done);
        b.SetInsertPoint(now);
        emit_event_net_call(b, wake);
        b.CreateStore(word, wake);
        b.CreateBr(done);
        b.SetInsertPoint(done);
        b.CreateRetVoid();
    }

    // release(by): that hold is over.
    fns.release = fn({ i32 }, "clotho.event_net.release");
    {
        LlvmBuilder b(block(fns.release, "entry"));
        auto* const some = block(fns.release, "some");
        auto* const loop = block(fns.release, "loop");
        auto* const one  = block(fns.release, "one");
        auto* const done = block(fns.release, "done");
        const auto  left = [&] { return b.CreateICmpNE(b.CreateLoad(i32, head), b.CreateLoad(i32, tail)); };
        llvm::Value* const still = b.CreateAnd(b.CreateLoad(i32, hold), b.CreateNot(fns.release->getArg(0)));
        b.CreateStore(still, hold);
        b.CreateCondBr(b.CreateAnd(b.CreateICmpEQ(still, b.getInt32(0)), left()), some, done);
        b.SetInsertPoint(some);
        if (design_.sched_state_.event_net_triggers) {
            ModuleEnv* const home = std::exchange(env_, &root_env_);
            b.CreateCall(RUNTIME_FN(rt_nba_moment), {});
            env_ = home;
        }
        b.CreateBr(loop);
        b.SetInsertPoint(loop);
        b.CreateCondBr(left(), one, done);
        b.SetInsertPoint(one);
        llvm::Value* const h    = b.CreateLoad(i32, head);
        llvm::Value* const wake = b.CreateLoad(ptr, slot_at(b, h));
        b.CreateStore(b.CreateAdd(h, b.getInt32(1)), head);
        emit_event_net_call(b, wake);
        b.CreateStore(b.CreateAnd(b.CreateLoad(sched_word_ty(), wake), b.getInt64(~kEventNetBusy)), wake);
        b.CreateBr(loop);
        b.SetInsertPoint(done);
        b.CreateRetVoid();
    }
    return fns;
}

// In the scan of a static list: `old` is the nonzero wake word at `wake`. Evaluates an event net,
// then goes on at `cont`. The builder is left where the waiter is known to be another process.
void BodyEmitter::emit_event_net_visit(llvm::Value* wake, llvm::Value* old, llvm::BasicBlock* cont) {
    auto* const fn  = b_.GetInsertBlock()->getParent();
    auto* const net = llvm::BasicBlock::Create(ctx_, "nsta.net", fn);
    auto* const no  = llvm::BasicBlock::Create(ctx_, "nsta.other", fn);
    b_.CreateCondBr(b_.CreateICmpSLT(old, b_.getInt64(0)), net, no);
    b_.SetInsertPoint(net);
    b_.CreateCall(event_net_fns().visit->getFunctionType(), design_.sym(event_net_fns().visit), { wake });
    b_.CreateBr(cont);
    b_.SetInsertPoint(no);
}

void BodyEmitter::emit_event_net_hold(NetHold by) {
    if (design_.sched_state_.n_event_nets == 0) {
        return;
    }
    event_net_fns();
    llvm::Value* hold = design_.sym(design_.sched_state_.event_net_hold_gv);
    b_.CreateStore(b_.CreateOr(b_.CreateLoad(b_.getInt32Ty(), hold), b_.getInt32(static_cast<uint32_t>(by))), hold);
}

void BodyEmitter::emit_event_net_release(NetHold by) {
    if (design_.sched_state_.n_event_nets == 0) {
        return;
    }
    b_.CreateCall(event_net_fns().release->getFunctionType(),
                  design_.sym(event_net_fns().release),
                  { b_.getInt32(static_cast<uint32_t>(by)) });
}

// In the seed, before any process is queued: gives each net the value its expression has after
// the declaration initializers, which is not an event (LRM 6.8), and marks its wake word.
void BodyEmitter::emit_event_net_seed(const std::vector<std::pair<uint32_t, llvm::Constant*>>& nets) {
    if (nets.empty()) {
        return;
    }
    auto* const        fn     = b_.GetInsertBlock()->getParent();
    auto* const        ptr    = llvm::PointerType::getUnqual(ctx_);
    auto* const        i32    = b_.getInt32Ty();
    auto* const                  i64    = b_.getInt64Ty();
    auto* const                  net_ty = llvm::StructType::get(ctx_, { ptr, i64 });
    std::vector<llvm::Constant*> rows;
    for (const auto& [k, wake] : nets) {
        const uint64_t mark = kEventNet | (design_.sched_state_.event_net_in_pass[k] ? kEventNetInPass : 0);
        rows.push_back(llvm::ConstantStruct::get(net_ty, { wake, llvm::ConstantInt::get(i64, mark) }));
    }
    auto* const        all_ty = llvm::ArrayType::get(net_ty, rows.size());
    auto* const        table  = new llvm::GlobalVariable(root_env_.llmod,
                                                         all_ty,
                                                         /*isConstant=*/true,
                                                         llvm::GlobalValue::PrivateLinkage,
                                                         llvm::ConstantArray::get(all_ty, rows),
                                                         "clotho.seed.nets");
    const auto         each   = [&](uint32_t n, const char* name, auto&& body) {
        auto* const pre  = b_.GetInsertBlock();
        auto* const loop = llvm::BasicBlock::Create(ctx_, name, fn);
        auto* const done = llvm::BasicBlock::Create(ctx_, std::string(name) + ".done", fn);
        b_.CreateBr(loop);
        b_.SetInsertPoint(loop);
        auto* const i = b_.CreatePHI(i32, 2);
        i->addIncoming(b_.getInt32(0), pre);
        body(static_cast<llvm::Value*>(i));
        llvm::Value* const next = b_.CreateAdd(i, b_.getInt32(1));
        i->addIncoming(next, b_.GetInsertBlock());
        b_.CreateCondBr(b_.CreateICmpULT(next, b_.getInt32(n)), loop, done);
        b_.SetInsertPoint(done);
    };
    const auto word_of = [&](llvm::Value* i) {
        return b_.CreateInBoundsGEP(design_.sched_state_.wake_gv->getValueType(),
                                    design_.sched_state_.wake_gv,
                                    { b_.getInt32(0), i, b_.getInt32(0) });
    };
    const auto net_field = [&](llvm::Value* i, uint32_t f) {
        return b_.CreateLoad(net_ty->getElementType(f),
                             b_.CreateInBoundsGEP(all_ty, table, { b_.getInt32(0), i, b_.getInt32(f) }));
    };
    // A nonzero word keeps the waiters of a net from being queued.
    each(design_.sched_state_.n_wake, "nets.mute", [&](llvm::Value* i) { b_.CreateStore(b_.getInt64(1), word_of(i)); });
    const auto n = static_cast<uint32_t>(nets.size());
    each(n, "nets.first", [&](llvm::Value* i) { emit_event_net_call(b_, net_field(i, 0)); });
    each(design_.sched_state_.n_wake, "nets.unmute", [&](llvm::Value* i) {
        b_.CreateStore(b_.getInt64(0), word_of(i));
    });
    each(n, "nets.mark", [&](llvm::Value* i) { b_.CreateStore(net_field(i, 1), net_field(i, 0)); });
}

} // namespace clotho::ir::backend
