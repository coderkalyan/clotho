// Scheduler trace emission: calls into runtime/Trace.h for each activation event.
// Planted only when CLOTHO_EXTRA_ASSERTS and SimulationConfig::trace_check; otherwise no-ops.

#include "ir/llvm/BodyEmitter.h"

#include "runtime/Trace.h"

#include <bit>

namespace clotho::ir::backend {

// The runtime's edge numbers are ir::Edge's, so a list entry names its edge by it.
static_assert(RT_TRACE_POS == static_cast<uint32_t>(Edge::Positive));
static_assert(RT_TRACE_NEG == static_cast<uint32_t>(Edge::Negative));
static_assert(RT_TRACE_ANY == static_cast<uint32_t>(Edge::Any));

// The runtime's override kinds are ir::OverrideKind's, in order, so a mark names the kind of its site by it.
static_assert(RT_TRACE_OVR_ASSIGN_STATE == RT_TRACE_OVR_FORCE_STATE + static_cast<uint32_t>(OverrideKind::AssignState));
static_assert(RT_TRACE_OVR_SITE_STATE == RT_TRACE_OVR_FORCE_STATE + static_cast<uint32_t>(OverrideKind::SiteState));
static_assert(RT_TRACE_OVR_FORCE_APPLY == RT_TRACE_OVR_FORCE_STATE + static_cast<uint32_t>(OverrideKind::ForceApply));
static_assert(RT_TRACE_OVR_ASSIGN_APPLY == RT_TRACE_OVR_FORCE_STATE + static_cast<uint32_t>(OverrideKind::AssignApply));
static_assert(RT_TRACE_OVR_RESOLVE == RT_TRACE_OVR_FORCE_STATE + static_cast<uint32_t>(OverrideKind::Resolve));

bool Emitter::trace_on() const {
#ifdef CLOTHO_EXTRA_ASSERTS
    return config_.trace_check;
#else
    return false;
#endif
}

// Where the instruction being lowered is. Without a resolver (the tests) a location is
// "<unknown>", which would make every control of one kind the same one, so the body and the
// instruction stand in for it.
std::string BodyEmitter::trace_here() {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return {};
    }
    // A commit function, a dispatcher or main is lowered from no instruction.
    const bool from_inst = ir_ != nullptr;
    if (!resolve_ || !from_inst) {
        // Twin instances lower a function under names that differ by the ".N" LLVM makes a name
        // unique with, which a commit function has in the middle: it is named after its body.
        std::string name;
        for (const llvm::StringRef part : llvm::split(b_.GetInsertBlock()->getParent()->getName(), '.')) {
            if (part.empty() || part.find_first_not_of("0123456789") != llvm::StringRef::npos) {
                name += name.empty() ? "" : ".";
                name += part;
            }
        }
        return from_inst ? name + "#" + std::to_string(static_cast<uint32_t>(cur_inst_)) : name;
    }
    return loc_text(cur_inst_).where;
#else
    return {};
#endif
}

std::string BodyEmitter::trace_where(const TracePark& park) {
    return park.where != nullptr ? park.where->where : trace_here();
}

SourceText Emitter::trace_process_text(const Process& proc) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (trace_on() && resolve_ && proc.span.valid()) {
        return resolve_(proc.span);
    }
#endif
    (void)proc;
    return SourceText{ .where = "<unknown>" };
}

llvm::Constant* Emitter::trace_string(llvm::Module& m, const std::string& text) {
#ifdef CLOTHO_EXTRA_ASSERTS
    const auto key = std::make_pair(static_cast<const llvm::Module*>(&m), text);
    if (const auto it = decls_.trace_strings.find(key); it != decls_.trace_strings.end()) {
        return it->second;
    }
    llvm::Constant* init = llvm::ConstantDataArray::getString(ctx_, text);
    auto*           gv   = new llvm::GlobalVariable(m, init->getType(), /*isConstant=*/true,
                                                    llvm::GlobalValue::PrivateLinkage, init, "clotho.trace.str");
    gv->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
    decls_.trace_strings.emplace(key, gv);
    return gv;
#else
    (void)m;
    (void)text;
    return nullptr;
#endif
}

llvm::Constant* Emitter::trace_control(llvm::Module& m, uint32_t kind, const std::string& where) {
#ifdef CLOTHO_EXTRA_ASSERTS
    const auto key = std::make_tuple(static_cast<const llvm::Module*>(&m), kind, where);
    if (const auto it = decls_.trace_controls.find(key); it != decls_.trace_controls.end()) {
        return it->second;
    }
    auto* const i32  = llvm::Type::getInt32Ty(ctx_);
    auto* const ty   = rt_mirror_literal<rt_trace_control>();
    auto* const init = llvm::ConstantStruct::get(ty, { trace_string(m, where), llvm::ConstantInt::get(i32, kind) });
    auto*       gv   = new llvm::GlobalVariable(m, ty, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init,
                                                "clotho.trace.ctl");
    gv->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
    decls_.trace_controls.emplace(key, gv);
    return gv;
#else
    (void)m;
    (void)kind;
    (void)where;
    return nullptr;
#endif
}

// A signal's name carries its instance path, which shared code must not bake, so the name is the
// part after the last dot; a signal the body reaches through a binding has none.
llvm::Constant* BodyEmitter::trace_signal_name(Signal sig) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (binding_of(design_.slot_of(sig)) != no_bind) {
        return llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    }
    const std::string& full = mod_.signal(sig).name;
    const size_t       dot  = full.rfind('.');
    return trace_string(*b_.GetInsertBlock()->getModule(), dot == std::string::npos ? full : full.substr(dot + 1));
#else
    (void)sig;
    return nullptr;
#endif
}

BodyEmitter::TraceEntry BodyEmitter::trace_entry(const WaitEdge& e) {
#ifdef CLOTHO_EXTRA_ASSERTS
    auto* const    none = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    llvm::Module&  m    = *b_.GetInsertBlock()->getModule();
    if (e.inst != kNoWaitHandle) {
        llvm::Value* ctx = b_.CreateIntToPtr(must_of(e.inst), raw_ptr_ty());
        CtxOverride  ov(*this, ctx, design_.slot_of(e.signal).anchor);
        return { storage_ptr(design_.slot_of(e.signal)), trace_signal_name(e.signal), e.edge, design_.trace_shape(m, e.signal) };
    }
    if (e.handle != kNoWaitHandle) {
        return { event_obj_of(must_of(e.handle)), none, RT_TRACE_OBJ, none };
    }
    if (mod_.signal(e.signal).is_event) {
        return { event_obj_for(e.signal), trace_signal_name(e.signal), RT_TRACE_OBJ, none };
    }
    return { storage_ptr(design_.slot_of(e.signal)), trace_signal_name(e.signal), e.edge, design_.trace_shape(m, e.signal) };
#else
    (void)e;
    return {};
#endif
}

llvm::Constant* DesignEmitter::trace_shape(llvm::Module& m, Signal sig) {
#ifdef CLOTHO_EXTRA_ASSERTS
    auto* const none = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    if (!trace_on() || mod_.signal(sig).is_event) {
        return none;
    }
    const SignalSlot& s = slot_of(sig);
    if (s.slot_ty == nullptr || s.is_agg || s.is_string || s.is_dynarr || s.is_queue || s.is_assoc) {
        return none;
    }
    const auto key = std::make_pair(static_cast<const llvm::Module*>(&m), static_cast<uint32_t>(sig));
    if (const auto it = decls_.trace_shapes.find(key); it != decls_.trace_shapes.end()) {
        return it->second;
    }
    const FieldLayout&      planes = layout_of(s.slot_ty);
    const uint64_t          stride = planes.extent().bytes;
    const uint64_t          count  = s.is_array ? s.elem_count : 1;
    // The park copies these bytes and the slot poll reads them: a storage past this size is not
    // read (a large memory), which R6b says it skips.
    constexpr uint64_t max_bytes = 2048;
    llvm::Constant*    result    = none;
    if (stride * count <= max_bytes) {
        const uint32_t bits0 = s.four_state ? 2 * s.width : s.width;
        const uint32_t bits1 = s.four_state && s.has_z ? s.width : 0;
        const uint32_t z_off = bits1 != 0 ? static_cast<uint32_t>(planes.offset(1)) : 0;
        auto* const    i32   = llvm::Type::getInt32Ty(ctx_);
        auto* const    ty    = rt_mirror_literal<rt_trace_shape>();
        auto* const    init  = llvm::ConstantStruct::get(
          ty, { llvm::ConstantInt::get(i32, s.width), llvm::ConstantInt::get(i32, bits0), llvm::ConstantInt::get(i32, bits1),
                llvm::ConstantInt::get(i32, z_off), llvm::ConstantInt::get(i32, static_cast<uint32_t>(stride)),
                llvm::ConstantInt::get(i32, static_cast<uint32_t>(count)) });
        auto* gv = new llvm::GlobalVariable(m, ty, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init,
                                            "clotho.trace.shape");
        gv->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
        result = gv;
    }
    decls_.trace_shapes.emplace(key, result);
    return result;
#else
    (void)m;
    (void)sig;
    return nullptr;
#endif
}

BodyEmitter::TraceSeen BodyEmitter::trace_seen_words(llvm::Value* old_mm, llvm::Value* new_mm, llvm::Value* old_z,
                                             llvm::Value* new_z, uint32_t width, bool four, bool has_z) {
    TraceSeen t;
#ifdef CLOTHO_EXTRA_ASSERTS
    auto* const i1 = b_.getInt1Ty();
    t.four         = four;
    t.has_z        = has_z;
    t.old_must     = b_.CreateTrunc(old_mm, i1);
    t.new_must     = b_.CreateTrunc(new_mm, i1);
    if (four) {
        auto* const sh = llvm::ConstantInt::get(old_mm->getType(), width);
        t.old_may      = b_.CreateTrunc(b_.CreateLShr(old_mm, sh), i1);
        t.new_may      = b_.CreateTrunc(b_.CreateLShr(new_mm, sh), i1);
    }
    t.diff = b_.CreateICmpNE(old_mm, new_mm);
    if (old_z != nullptr && new_z != nullptr) {
        t.zdiff = b_.CreateICmpNE(old_z, new_z);
    }
#else
    (void)old_mm;
    (void)new_mm;
    (void)old_z;
    (void)new_z;
    (void)width;
    (void)four;
    (void)has_z;
#endif
    return t;
}

void BodyEmitter::emit_trace_change(uint32_t path, std::optional<Signal> sig, llvm::Value* x, const TraceSeen& t) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    auto* const    ptr   = llvm::PointerType::getUnqual(ctx_);
    auto* const    i32   = b_.getInt32Ty();
    llvm::Module&  m     = *b_.GetInsertBlock()->getModule();
    llvm::Constant* name = sig.has_value() ? trace_signal_name(*sig) : llvm::ConstantPointerNull::get(ptr);
    const std::string where = trace_here();
    const auto        key   = std::make_tuple(static_cast<const llvm::Module*>(&m), where, static_cast<const llvm::Constant*>(name), path);
    llvm::Constant*   site  = nullptr;
    if (const auto it = decls_.trace_change_sites.find(key); it != decls_.trace_change_sites.end()) {
        site = it->second;
    } else {
        auto* const ty   = rt_mirror_literal<rt_trace_change_site>();
        auto* const init = llvm::ConstantStruct::get(ty, { trace_string(m, where), name, llvm::ConstantInt::get(i32, path) });
        auto*       gv   = new llvm::GlobalVariable(m, ty, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init,
                                                    "clotho.trace.chg");
        gv->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
        decls_.trace_change_sites.emplace(key, gv);
        site = gv;
    }
    uint32_t     flags = 0;
    llvm::Value* dyn   = nullptr;
    const auto   add   = [&](llvm::Value* v, uint32_t bit) {
        llvm::Value* bitv = b_.CreateShl(b_.CreateZExt(v, i32), std::countr_zero(bit));
        dyn               = dyn != nullptr ? b_.CreateOr(dyn, bitv) : bitv;
    };
    if (t.four) {
        flags |= RT_TRACE_SEEN_FOUR;
    }
    if (t.has_z) {
        flags |= RT_TRACE_SEEN_HAS_Z;
    }
    if (t.level) {
        flags |= RT_TRACE_SEEN_LEVEL;
    } else {
        if (t.old_must != nullptr && t.new_must != nullptr) {
            flags |= RT_TRACE_SEEN_BIT0;
            add(t.old_must, RT_TRACE_SEEN_OLD_MUST);
            add(t.new_must, RT_TRACE_SEEN_NEW_MUST);
            if (t.four) {
                add(t.old_may, RT_TRACE_SEEN_OLD_MAY);
                add(t.new_may, RT_TRACE_SEEN_NEW_MAY);
            }
        }
        if (t.diff != nullptr) {
            flags |= RT_TRACE_SEEN_DIFF_KNOWN;
            add(t.diff, RT_TRACE_SEEN_DIFF);
        }
        if (t.zdiff != nullptr) {
            flags |= RT_TRACE_SEEN_ZDIFF_KNOWN;
            add(t.zdiff, RT_TRACE_SEEN_ZDIFF);
        }
        if (t.pos != nullptr) {
            flags |= RT_TRACE_SEEN_POS_KNOWN;
            add(t.pos, RT_TRACE_SEEN_POS);
        }
        if (t.neg != nullptr) {
            flags |= RT_TRACE_SEEN_NEG_KNOWN;
            add(t.neg, RT_TRACE_SEEN_NEG);
        }
        if (t.any != nullptr) {
            flags |= RT_TRACE_SEEN_ANY_KNOWN;
            add(t.any, RT_TRACE_SEEN_ANY);
        }
    }
    llvm::Value* seen = b_.getInt32(flags);
    if (dyn != nullptr) {
        seen = b_.CreateOr(seen, dyn);
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_change),
                  { site, x != nullptr ? x : llvm::ConstantPointerNull::get(ptr), seen });
#else
    (void)path;
    (void)sig;
    (void)x;
    (void)t;
#endif
}

void BodyEmitter::emit_trace_spawn(LlvmBuilder&       b,
                                   llvm::Value*       a,
                                   uint32_t           origin,
                                   const std::string& where,
                                   llvm::Value*       parent) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    auto* const ptr  = llvm::PointerType::getUnqual(ctx_);
    llvm::Value* org = trace_control(*b.GetInsertBlock()->getModule(), origin, where);
    b.CreateCall(RUNTIME_FN(rt_trace_spawn),
                 { a, org, parent != nullptr ? parent : llvm::ConstantPointerNull::get(ptr) });
#else
    (void)b;
    (void)a;
    (void)origin;
    (void)where;
    (void)parent;
#endif
}

llvm::Constant* BodyEmitter::emit_trace_park(const TracePark& park) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return nullptr;
    }
    auto* const     i64 = b_.getInt64Ty();
    llvm::Constant* ctl = trace_control(*b_.GetInsertBlock()->getModule(), park.kind, trace_where(park));
    for (const WaitEdge& e : park.edges) {
        emit_where_bound(e, [&] {
            const TraceEntry t = trace_entry(e);
            b_.CreateCall(RUNTIME_FN(rt_trace_waits_for), { coro().handle, t.x, t.name, b_.getInt64(t.edge), t.shape });
        });
    }
    llvm::Value* arg = park.delay != nullptr ? park.delay
                       : park.rec != nullptr ? b_.CreatePtrToInt(park.rec, i64)
                                             : static_cast<llvm::Value*>(b_.getInt64(0));
    b_.CreateCall(RUNTIME_FN(rt_trace_park), { parked_handle(b_, coro().handle), ctl, arg });
    return ctl;
#else
    (void)park;
    return nullptr;
#endif
}

void BodyEmitter::emit_trace_wake(LlvmBuilder& b, llvm::Value* a, const TraceCause& why) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    auto* const  ptr = llvm::PointerType::getUnqual(ctx_);
    llvm::Value* x   = llvm::ConstantPointerNull::get(ptr);
    if (why.sig.has_value()) {
        assert(&b == &b_ && "a signal cause is emitted by the body's own builder");
        x = storage_ptr(design_.slot_of(*why.sig));
    } else if (why.obj != nullptr) {
        x = why.obj;
    }
    llvm::Value* cause = b.getInt32(why.kind);
    if (why.ring != nullptr) {
        cause = b.CreateOr(cause, b.CreateShl(why.ring, RT_TRACE_QUEUE_SHIFT));
    }
    b.CreateCall(RUNTIME_FN(rt_trace_wake), { a, cause, x, b.getInt32(why.fact) });
#else
    (void)b;
    (void)a;
    (void)why;
#endif
}

llvm::Value* BodyEmitter::emit_trace_dispatch(LlvmBuilder& b, llvm::Value* a, uint32_t how) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return nullptr;
    }
    llvm::Value* go  = b.CreateCall(RUNTIME_FN(rt_trace_dispatch), { a, b.getInt32(how) });
    return b.CreateICmpNE(go, b.getInt32(0));
#else
    (void)b;
    (void)a;
    (void)how;
    return nullptr;
#endif
}

void BodyEmitter::emit_trace_resume(llvm::Value* a, llvm::Constant* control) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (control == nullptr) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_resume), { a, control });
#else
    (void)a;
    (void)control;
#endif
}

void BodyEmitter::emit_trace_end(llvm::Value* a) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_end), { a });
#else
    (void)a;
#endif
}

void BodyEmitter::emit_trace_block(llvm::Value* a, llvm::Value* list, uint32_t how) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on() || a == nullptr) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_block), { a, list, b_.getInt32(how) });
#else
    (void)a;
    (void)list;
    (void)how;
#endif
}

void BodyEmitter::emit_trace_disable(llvm::Value* list) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    auto* const ptr = llvm::PointerType::getUnqual(ctx_);
    b_.CreateCall(
      RUNTIME_FN(rt_trace_disable),
      { coro_.has_value() ? static_cast<llvm::Value*>(coro().handle) : llvm::ConstantPointerNull::get(ptr), list });
#else
    (void)list;
#endif
}

void BodyEmitter::emit_trace_abort(llvm::Value* a, llvm::Value* list, uint32_t kind) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    auto* const ptr = llvm::PointerType::getUnqual(ctx_);
    b_.CreateCall(RUNTIME_FN(rt_trace_abort),
                  { a, list != nullptr ? list : llvm::ConstantPointerNull::get(ptr), b_.getInt32(kind) });
#else
    (void)a;
    (void)list;
    (void)kind;
#endif
}

void BodyEmitter::emit_trace_fork(llvm::Value* rec, uint32_t kind, uint32_t width) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    auto* const ptr = llvm::PointerType::getUnqual(ctx_);
    // A function has no activation: a fork there can only be a join_none, which parks nobody.
    llvm::Value* a =
      in_coroutine_body() ? static_cast<llvm::Value*>(coro().handle) : llvm::ConstantPointerNull::get(ptr);
    b_.CreateCall(RUNTIME_FN(rt_trace_fork),
                  { a, rec, b_.getInt32(kind), b_.getInt32(width) });
#else
    (void)rec;
    (void)kind;
    (void)width;
#endif
}

void BodyEmitter::emit_trace_child_done(llvm::Value* a, llvm::Value* rec) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_child_done), { a, rec });
#else
    (void)a;
    (void)rec;
#endif
}

void BodyEmitter::emit_trace_join(llvm::Value* rec) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_join), { coro().handle, rec });
#else
    (void)rec;
#endif
}

void BodyEmitter::emit_trace_once(uint32_t kind) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_once), { b_.getInt32(kind) });
#else
    (void)kind;
#endif
}

// A thunk group is an activation named by the address of its wake slot with bit 0 set, which
// is also what the seed hands out; its entry returns to its leading control.
void BodyEmitter::emit_trace_thunk_park(llvm::Value* wake, const std::string& where) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    auto* const  ptr = llvm::PointerType::getUnqual(ctx_);
    auto* const  i64 = b_.getInt64Ty();
    llvm::Value* a   = b_.CreateIntToPtr(b_.CreateOr(b_.CreatePtrToInt(wake, i64), b_.getInt64(1)), ptr);
    llvm::Value* ctl = trace_control(*b_.GetInsertBlock()->getModule(), RT_TRACE_CTL_STATIC, where);
    b_.CreateCall(RUNTIME_FN(rt_trace_park), { a, ctl, b_.getInt64(0) });
#else
    (void)wake;
    (void)where;
#endif
}

void BodyEmitter::emit_trace_seed_row(llvm::Value* h, llvm::Value* origin, llvm::Value* ctl, llvm::Value* list,
                                  llvm::Value* n, llvm::Value* parked_now) {
#ifdef CLOTHO_EXTRA_ASSERTS
    auto* const ptr  = llvm::PointerType::getUnqual(ctx_);
    b_.CreateCall(RUNTIME_FN(rt_trace_spawn),
                  { h, origin, llvm::ConstantPointerNull::get(ptr) });
    b_.CreateCall(RUNTIME_FN(rt_trace_subscribe), { h, list, n });
    llvm::Function* fn   = b_.GetInsertBlock()->getParent();
    auto* const     park = llvm::BasicBlock::Create(ctx_, "trace.park", fn);
    auto* const     done = llvm::BasicBlock::Create(ctx_, "trace.parked", fn);
    b_.CreateCondBr(parked_now, park, done);
    b_.SetInsertPoint(park);
    b_.CreateCall(RUNTIME_FN(rt_trace_park), { h, ctl, b_.getInt64(0) });
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
#else
    (void)h;
    (void)origin;
    (void)ctl;
    (void)list;
    (void)n;
    (void)parked_now;
#endif
}

void BodyEmitter::emit_trace_inertial_arm(llvm::Value* idx, llvm::Value* rec, llvm::Value* ticks, llvm::Value* epoch) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_inertial_arm),
                  { idx, rec, ticks, epoch });
#else
    (void)idx;
    (void)rec;
    (void)ticks;
    (void)epoch;
#endif
}

void BodyEmitter::emit_trace_subscribe_event(llvm::Value* h, llvm::Value* obj, llvm::Value* name) {
#ifdef CLOTHO_EXTRA_ASSERTS
    b_.CreateCall(RUNTIME_FN(rt_trace_subscribe_event), { h, obj, name });
#else
    (void)h;
    (void)obj;
    (void)name;
#endif
}

llvm::Constant* BodyEmitter::trace_nba_site(llvm::Module& m, const TraceNba& t, uint32_t path) {
#ifdef CLOTHO_EXTRA_ASSERTS
    const std::string where = trace_here();
    const uint32_t    flags = path | t.flags;
    const auto        key   = std::make_tuple(static_cast<const llvm::Module*>(&m), where,
                                              static_cast<const llvm::Constant*>(t.name), flags, t.bits0, t.bits1);
    if (const auto it = decls_.trace_nba_sites.find(key); it != decls_.trace_nba_sites.end()) {
        return it->second;
    }
    auto* const     ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* const     i32  = llvm::Type::getInt32Ty(ctx_);
    auto* const     ty   = rt_mirror_literal<rt_trace_nba_site>();
    llvm::Constant* name = t.name != nullptr ? t.name : llvm::ConstantPointerNull::get(ptr);
    auto* const     init = llvm::ConstantStruct::get(
      ty, { trace_string(m, where), name, llvm::ConstantInt::get(i32, flags), llvm::ConstantInt::get(i32, t.bits0),
            llvm::ConstantInt::get(i32, t.bits1) });
    auto* gv = new llvm::GlobalVariable(m, ty, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init, "clotho.trace.nba");
    gv->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
    decls_.trace_nba_sites.emplace(key, gv);
    return gv;
#else
    (void)m;
    (void)t;
    (void)path;
    return nullptr;
#endif
}

BodyEmitter::TraceNba BodyEmitter::trace_nba_of(const LValue& lv, Plane rhs, bool gated) {
    TraceNba t;
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return t;
    }
    t.on    = true;
    t.flags = gated ? RT_TRACE_NBA_GATED : 0;
    // A write through a handle names the member, whatever the code binds of the instance whose
    // signal stands for it.
    const CtxOverride ov(*this, lv.vif_ctx, design_.lvalue_ctx_anchor(lv));
    t.name  = lv.is_signal ? trace_signal_name(lv.sig) : nullptr;
    t.dst0  = lv_mm_ptr(lv);
    constexpr uint32_t max_bits = 1024;
    if (lv.wide_dyn || (lv.four_state ? 2 * lv.store_width : lv.store_width) > max_bits) {
        // A runtime-offset select of a very wide vector uses rt_wide_ins, which builds no mask;
        // a plane this wide is not spilled.
        t.flags |= RT_TRACE_NBA_OPAQUE;
        return t;
    }
    if (rhs.fp != nullptr) {
        rhs = real_to_planes(fp_of(rhs));
    }
    const uint32_t W    = lv.store_width;
    llvm::Value*   mask = selects_whole(lv) ? nullptr : store_mask(lv, W);
    const auto     spill = [&](llvm::Value* v, uint32_t bits) -> llvm::Value* {
        llvm::AllocaInst* buf = sel_plane_buf(bits, "nba.img");
        b_.CreateStore(cast(v, sel_buf_bits(bits), false), buf);
        return buf;
    };
    if (!lv.four_state) {
        t.bits0 = W;
        t.val0  = spill(place_val(lv, must_of(rhs, false), W), W);
        t.mask0 = mask != nullptr ? spill(mask, W) : nullptr;
        return t;
    }
    llvm::Value* must = place_val(lv, must_of(rhs, true), W);
    llvm::Value* may  = place_val(lv, may_of(rhs, true), W);
    t.bits0           = 2 * W;
    t.val0            = spill(packed(must, may, zero(W)).mm, 2 * W);
    t.mask0           = mask != nullptr ? spill(packed(mask, mask, zero(W)).mm, 2 * W) : nullptr;
    if (lv.has_z) {
        t.dst1  = lv_z_ptr(lv);
        t.bits1 = W;
        t.val1  = spill(place_val(lv, rhs.z != nullptr ? rhs.z : zero(W), W), W);
        t.mask1 = mask != nullptr ? spill(mask, W) : nullptr;
    }
#else
    (void)lv;
    (void)rhs;
    (void)gated;
#endif
    return t;
}

void BodyEmitter::emit_trace_nba(llvm::Value* rec, const TraceNba& t, uint32_t path, llvm::Value* ticks) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!t.on) {
        return;
    }
    auto* const     ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* const     none = llvm::ConstantPointerNull::get(ptr);
    llvm::Constant* site = trace_nba_site(*b_.GetInsertBlock()->getModule(), t, path);
    const auto      or_none = [&](llvm::Value* v) { return v != nullptr ? v : static_cast<llvm::Value*>(none); };
    if (rec == nullptr) {
        b_.CreateCall(RUNTIME_FN(rt_trace_nba_create),
                      { site, t.dst0, or_none(t.dst1), or_none(t.val0), or_none(t.mask0), or_none(t.val1), or_none(t.mask1) });
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_nba_stage),
                  { rec, ticks != nullptr ? ticks : b_.getInt64(0), site, t.dst0, or_none(t.dst1), or_none(t.val0),
                    or_none(t.mask0), or_none(t.val1), or_none(t.mask1) });
#else
    (void)rec;
    (void)t;
    (void)path;
    (void)ticks;
#endif
}

void BodyEmitter::emit_trace_nba_events(llvm::Value* rec, llvm::Value* count, llvm::ArrayRef<TraceTrigger> trigs) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    for (const TraceTrigger& t : trigs) {
        b_.CreateCall(RUNTIME_FN(rt_trace_nba_event),
                      { rec, count, t.x, b_.getInt32(t.edge) });
    }
#else
    (void)rec;
    (void)count;
    (void)trigs;
#endif
}

void BodyEmitter::emit_trace_region(uint32_t region) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_region), { b_.getInt32(region) });
#else
    (void)region;
#endif
}

void BodyEmitter::emit_trace_nba_pass(bool begin, uint32_t region) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_nba_pass), { b_.getInt32(begin ? 1 : 0), b_.getInt32(region) });
#else
    (void)begin;
    (void)region;
#endif
}

void BodyEmitter::emit_trace_pend(llvm::Value* obj) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_pend), { obj });
#else
    (void)obj;
#endif
}

void BodyEmitter::emit_trace_trigger(llvm::Value* obj, uint32_t kind) {
#ifdef CLOTHO_EXTRA_ASSERTS
    if (!trace_on()) {
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_trace_trigger),
                  { obj, b_.getInt32(kind) });
#else
    (void)obj;
    (void)kind;
#endif
}

void BodyEmitter::emit_trace_override(Index store, const OverrideMark& mark, const Guarded& g) {
#ifdef CLOTHO_EXTRA_ASSERTS
    (void)store;
    const bool apply = mark.kind == OverrideKind::ForceApply || mark.kind == OverrideKind::AssignApply;
    const bool plain = g.valid() == nullptr && !g.never_valid() && g.is_signal && !g.is_agg && !g.is_string &&
                       g.path.empty() && !design_.slot_of(g.sig).is_array;
    if (!trace_on() || (!plain && !apply)) {
        return;
    }
    auto* const           ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* const           i32  = b_.getInt32Ty();
    auto* const           none = llvm::ConstantPointerNull::get(ptr);
    llvm::Module&         m    = *b_.GetInsertBlock()->getModule();
    llvm::Constant* const site = trace_control(m, RT_TRACE_OVR_FORCE_STATE + static_cast<uint32_t>(mark.kind), trace_here());
    const auto            apply_fn = [&] {
        return RUNTIME_FN(rt_trace_override_apply);
    };
    if (apply) {
        const LValue state = place(mark.state, Access::Read).unguarded();
        if (!plain) {
            b_.CreateCall(apply_fn(), { site, slot_ptr(state), none, none, none, b_.getInt32(0), b_.getInt32(0) });
            return;
        }
    }
    const LValue lv = g.unguarded();
    switch (mark.kind) {
        case OverrideKind::ForceState:
        case OverrideKind::AssignState:
        case OverrideKind::SiteState:
            b_.CreateCall(RUNTIME_FN(rt_trace_override_state), { site, slot_ptr(lv) });
            return;
        case OverrideKind::ForceApply:
        case OverrideKind::AssignApply: {
            const LValue state = place(mark.state, Access::Read).unguarded();
            b_.CreateCall(apply_fn(),
                          { site,
                            slot_ptr(state),
                            slot_ptr(lv),
                            trace_signal_name(lv.sig),
                            design_.trace_shape(m, lv.sig),
                            b_.CreateTrunc(lv.bit_off, i32),
                            b_.getInt32(lv.width) });
            return;
        }
        case OverrideKind::Resolve: {
            // The store of a plain net names the mask of its forced bits and their value.
            const LValue flag   = place(mark.state, Access::Read).unguarded();
            const LValue forced = place(mark.shadow, Access::Read).unguarded();
            b_.CreateCall(RUNTIME_FN(rt_trace_override_resolve),
                          { site,
                            slot_ptr(lv),
                            trace_signal_name(lv.sig),
                            design_.trace_shape(m, lv.sig),
                            slot_ptr(flag),
                            slot_ptr(forced),
                            design_.trace_shape(m, forced.sig) });
            return;
        }
    }
#else
    (void)store;
    (void)mark;
    (void)g;
#endif
}

} // namespace clotho::ir::backend
