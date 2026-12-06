// Steady-state census in the LLVM backend (experiment only; ir/Census.h).

#include "ir/llvm/Backend.h"

#include <sstream>

#include <llvm/IR/Dominators.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/MDBuilder.h>

namespace clotho::ir::backend {

namespace {

bool is_store_tag(Inst::Tag t) {
    switch (t) {
        case Inst::Tag::Store:
        case Inst::Tag::StoreNb:
        case Inst::Tag::StoreNbGated:
        case Inst::Tag::StoreNbDelay:
        case Inst::Tag::StoreNbEvent:
        case Inst::Tag::StoreInertialDelay:
        case Inst::Tag::AggCopy:
            return true;
        default:
            return false;
    }
}

} // namespace

void Backend::plan_census() {
    if (config_.census_report.empty()) {
        return;
    }
    const auto where = [&](SourceSpan span) { return resolve_ ? resolve_(span).where : std::string("<unknown>"); };
    const auto procs = mod_.processes();
    std::vector<int64_t> group_of(procs.size(), -1);
    for (uint32_t g = 0; g < groups_.size(); ++g) {
        for (const uint32_t m : groups_[g]) {
            group_of[m] = g;
        }
    }
    std::vector<ModuleEnv*>                                         envs;
    ankerl::unordered_dense::map<std::string, uint32_t>             owner_of;
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, uint32_t>    body_of;
    const auto add = [&](uint32_t anchor, uint32_t kind, uint32_t ordinal, const Ir& ir, SourceSpan span,
                         ModuleEnv* env, census::BodyClass cls) {
        std::string symbol =
          (anchor != SignalSlot::no_anchor ? unit_symbol(anchors_[anchor]) : std::string(kRootSymbol)) + ".cs";
        const auto [oit, fresh_owner] = owner_of.try_emplace(symbol, static_cast<uint32_t>(census_.owners.size()));
        if (fresh_owner) {
            census_.owners.push_back(census::Owner{ .symbol = std::move(symbol) });
            envs.push_back(env);
        }
        const uint32_t o           = oit->second;
        const auto [bit, fresh]    = body_of.try_emplace(std::tuple(o, kind, ordinal),
                                                         static_cast<uint32_t>(census_.bodies.size()));
        const uint32_t n           = static_cast<uint32_t>(ir.inst_count());
        if (fresh) {
            census::Body b{ .owner   = o,
                            .kind    = static_cast<uint8_t>(kind),
                            .ordinal = ordinal,
                            .where   = where(span),
                            .cls     = cls,
                            .base    = census_.owners[o].counters };
            b.insts.resize(n);
            for (uint32_t k = 0; k < n; ++k) {
                const auto         i  = static_cast<Index>(k);
                census::InstInfo&  in = b.insts[k];
                in.tag                = ir.tag(i);
                in.pure               = tag_info(in.tag).pure;
                in.is_load            = in.tag == Inst::Tag::Load;
                in.is_store           = is_store_tag(in.tag);
                ir.for_each_operand(i, [&](Index d) { in.deps.push_back(static_cast<uint32_t>(d)); });
                if (in.tag == Inst::Tag::SelectLazy) {
                    const auto sel = ir.extra_data<SelectLazy>(ir.payload(i).op_extra.extra);
                    in.deps.push_back(static_cast<uint32_t>(sel.then_val));
                    in.deps.push_back(static_cast<uint32_t>(sel.else_val));
                } else if (in.tag == Inst::Tag::Loop) {
                    in.deps.push_back(static_cast<uint32_t>(ir.extra_data<LoopInfo>(ir.payload(i).extra).pred));
                }
            }
            census_.owners[o].counters += 2 * n;
            census_.bodies.push_back(std::move(b));
        } else if (census_.bodies[bit->second].insts.size() != n) {
            // Not the same body after all: leave this one uninstrumented.
            return;
        }
        census_of_.emplace(&ir, bit->second);
    };
    for (uint32_t k = 0; k < procs.size(); ++k) {
        const Process& p   = procs[k];
        census::BodyClass cls = census::BodyClass::Other;
        if (group_of[k] >= 0 && group_comb_[static_cast<size_t>(group_of[k])]) {
            cls = census::BodyClass::Comb;
        } else if (std::ranges::any_of(p.wait_events, [](const WaitEvent& e) { return e.edge != Edge::Any; })) {
            cls = census::BodyClass::Clocked;
        }
        const uint32_t a = process_anchor(p);
        add(a, 0, proc_sched_ord_[k], p.ir, p.span, home_env(a), cls);
    }
    for (uint32_t f = 0; f < mod_.function_count(); ++f) {
        const auto      id = static_cast<FunctionId>(f);
        const Function& fn = mod_.function(id);
        if (fn.is_dpi) {
            continue;
        }
        const uint32_t a       = subroutine_anchor(fn);
        const uint32_t ordinal = a != SignalSlot::no_anchor ? subroutine_home_[f].ordinal : f;
        add(a, 1, ordinal, fn.ir, fn.span, subroutine_env(id), census::BodyClass::Function);
    }
    census_gvs_.reserve(census_.owners.size());
    for (size_t o = 0; o < census_.owners.size(); ++o) {
        const census::Owner& owner = census_.owners[o];
        auto* const          ty    = llvm::ArrayType::get(b_.getInt64Ty(), std::max<uint32_t>(owner.counters, 1));
        auto* const          gv    = new llvm::GlobalVariable(envs[o]->llmod,
                                                  ty,
                                                  false,
                                                  llvm::GlobalValue::ExternalLinkage,
                                                  llvm::ConstantAggregateZero::get(ty),
                                                  owner.symbol);
        gv->setAlignment(llvm::Align(8));
        gv->setDSOLocal(true);
        census_gvs_.push_back(gv);
    }
}

llvm::Value* Backend::census_slot(uint32_t owner, uint32_t slot) {
    return b_.CreateConstInBoundsGEP1_32(b_.getInt64Ty(), sym(census_gvs_[owner]), slot, "cs");
}

// Report `addr` to the host when it differs from the last address this site touched.
void Backend::emit_census_addr(uint32_t owner, uint32_t slot, llvm::Value* addr) {
    auto* const       ptr  = llvm::PointerType::getUnqual(ctx_);
    const std::string name = "census.a." + std::to_string(owner) + "." + std::to_string(slot);
    llvm::GlobalVariable* g = env_->llmod.getNamedGlobal(name);
    if (g == nullptr) {
        g = new llvm::GlobalVariable(env_->llmod, ptr, false, llvm::GlobalValue::InternalLinkage,
                                     llvm::ConstantPointerNull::get(ptr), name);
    }
    auto* const fn   = b_.GetInsertBlock()->getParent();
    auto* const call = llvm::BasicBlock::Create(ctx_, "cs.addr", fn);
    auto* const cont = llvm::BasicBlock::Create(ctx_, "cs.addr.cont", fn);
    b_.CreateCondBr(b_.CreateICmpNE(b_.CreateLoad(ptr, g), addr), call, cont,
                    llvm::MDBuilder(ctx_).createUnlikelyBranchWeights());
    b_.SetInsertPoint(call);
    b_.CreateStore(addr, g);
    b_.CreateCall(rt_fn("clotho_census_addr", b_.getVoidTy(), { b_.getInt64Ty(), ptr }),
                  { b_.getInt64(census::site_id(owner, slot)), addr });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

void Backend::emit_census_pre(Index i) {
    const auto it = census_of_.find(ir_);
    if (it == census_of_.end()) {
        return;
    }
    census::Body&   body = census_.bodies[it->second];
    const Inst::Tag t    = ir_->tag(i);
    if (t == Inst::Tag::Signal || t == Inst::Tag::Local) {
        return;
    }
    census::InstInfo& in   = body.insts[static_cast<uint32_t>(i)];
    in.counted             = true;
    const uint32_t     slot = body.base + 2 * static_cast<uint32_t>(i);
    auto* const        i64  = b_.getInt64Ty();
    auto* const        ptr  = llvm::PointerType::getUnqual(ctx_);
    llvm::Value* const cp   = census_slot(body.owner, slot);
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(i64, cp), b_.getInt64(1)), cp);

    const Inst::Payload& p = ir_->payload(i);
    // The root storage a place names, null where it has none the host could match
    // (an associative element, a local net's alloca, a frame local).
    const auto root_of = [&](const Guarded& g, bool signals_only) -> llvm::Value* {
        if (g.is_assoc || (signals_only && !g.is_signal)) {
            return nullptr;
        }
        llvm::Value* const null = llvm::ConstantPointerNull::get(ptr);
        llvm::Value* const base = g.pointer_or(
          b_,
          [&](const LValue& v) -> llvm::Value* { return v.base != nullptr ? v.base : null; },
          [&]() -> llvm::Value* { return null; });
        if (base == nullptr || llvm::isa<llvm::ConstantPointerNull>(base) ||
            llvm::isa<llvm::AllocaInst>(base->stripPointerCasts())) {
            return nullptr;
        }
        return base;
    };
    if (in.is_load) {
        const Guarded& raw = lvalue_of(p.unary);
        CtxOverride    ov(*this, raw.vif_ctx, lvalue_ctx_anchor(raw));
        if (llvm::Value* const addr = root_of(raw, true)) {
            emit_census_addr(body.owner, slot, addr);
        }
        return;
    }
    if (!in.is_store) {
        return;
    }
    Index lv_i  = p.op_extra.op;
    Index rhs_i = Index{ UINT32_MAX };
    switch (t) {
        case Inst::Tag::Store:
        case Inst::Tag::StoreNb:
            lv_i  = p.binary.l;
            rhs_i = p.binary.r;
            break;
        case Inst::Tag::StoreNbGated:
            rhs_i = ir_->extra_data<StoreNbGatedInfo>(p.op_extra.extra).value;
            break;
        default:
            break;
    }
    const Guarded& raw = lvalue_of(lv_i);
    CtxOverride    ov(*this, raw.vif_ctx, lvalue_ctx_anchor(raw));
    // Whether this execution changes the place: the value it writes against the
    // place's value now. Shapes the census does not compare count as a change.
    llvm::Value* ne         = nullptr;
    bool         comparable = rhs_i != Index{ UINT32_MAX } && !raw.is_assoc && !raw.is_string && !raw.is_handle;
    if (comparable) {
        const Plane r = value_of(rhs_i);
        comparable    = r.mm != nullptr || r.fp != nullptr;
    }
    if (comparable) {
        Plane rhs = value_of(rhs_i);
        if (rhs.fp != nullptr) {
            rhs = real_to_planes(fp_of(rhs));
        }
        const Plane cur = load_guarded(raw);
        if (cur.mm != nullptr && rhs.mm != nullptr && cur.mm->getType() == rhs.mm->getType() &&
            cur.mm->getType()->isIntegerTy()) {
            ne = b_.CreateICmpNE(cur.mm, rhs.mm);
            if (cur.z != nullptr || rhs.z != nullptr) {
                llvm::Type* const zt = cur.z != nullptr ? cur.z->getType() : rhs.z->getType();
                llvm::Value*      za = cur.z != nullptr ? cur.z : llvm::Constant::getNullValue(zt);
                llvm::Value*      zb = rhs.z != nullptr ? rhs.z : llvm::Constant::getNullValue(zt);
                if (za->getType() == zb->getType()) {
                    ne = b_.CreateOr(ne, b_.CreateICmpNE(za, zb));
                } else {
                    ne = nullptr;
                }
            }
        }
    }
    if (ne == nullptr) {
        ne = b_.getTrue();
    }
    llvm::Value* const chp = census_slot(body.owner, slot + 1);
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(i64, chp), b_.CreateZExt(ne, i64)), chp);
    llvm::Value* const addr = root_of(raw, false);
    if (addr == nullptr) {
        return;
    }
    emit_census_addr(body.owner, slot, addr);
    auto* const fn   = b_.GetInsertBlock()->getParent();
    auto* const call = llvm::BasicBlock::Create(ctx_, "cs.write", fn);
    auto* const cont = llvm::BasicBlock::Create(ctx_, "cs.write.cont", fn);
    b_.CreateCondBr(ne, call, cont, llvm::MDBuilder(ctx_).createUnlikelyBranchWeights());
    b_.SetInsertPoint(call);
    b_.CreateCall(rt_fn("clotho_census_write", b_.getVoidTy(), { ptr }), { addr });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

void Backend::emit_census_post(Index i) {
    const auto it = census_of_.find(ir_);
    if (it == census_of_.end()) {
        return;
    }
    census::Body&     body = census_.bodies[it->second];
    census::InstInfo& in   = body.insts[static_cast<uint32_t>(i)];
    const auto        merge = [&](census::ValKind vk) { in.vk = std::max(in.vk, vk); };
    if (lvals_[static_cast<uint32_t>(i)].has_value()) {
        merge(census::ValKind::LValue);
        return;
    }
    if (!in.counted) {
        return;
    }
    const Plane                       v = value_of(i);
    llvm::SmallVector<llvm::Value*, 3> parts;
    for (llvm::Value* const part : { v.mm, v.z, v.fp }) {
        if (part != nullptr) {
            parts.push_back(part);
        }
    }
    if (parts.empty()) {
        merge(str_vals_.size() > static_cast<uint32_t>(i) && str_vals_[static_cast<uint32_t>(i)] != nullptr
                ? census::ValKind::Unprof
                : census::ValKind::None);
        return;
    }
    if (std::ranges::all_of(parts, [](llvm::Value* x) { return llvm::isa<llvm::Constant>(x); })) {
        merge(census::ValKind::Const);
        return;
    }
    if (!std::ranges::all_of(parts, [](llvm::Value* x) {
            llvm::Type* const ty = x->getType();
            return ty->isIntegerTy() || ty->isFloatTy() || ty->isDoubleTy() || ty->isPointerTy();
        })) {
        merge(census::ValKind::Unprof);
        return;
    }
    merge(census::ValKind::Prof);
    auto* const    i64  = b_.getInt64Ty();
    const uint32_t slot = body.base + 2 * static_cast<uint32_t>(i);
    llvm::Value*   ne   = b_.getFalse();
    const bool     record = in.part_bits.empty();
    for (size_t k = 0; k < parts.size(); ++k) {
        llvm::Value* x  = parts[k];
        llvm::Type*  ty = x->getType();
        const bool   fp = ty->isFloatTy() || ty->isDoubleTy();
        if (fp) {
            ty = b_.getIntNTy(ty->getPrimitiveSizeInBits());
            x  = b_.CreateBitCast(x, ty);
        }
        const uint32_t bits = ty->isPointerTy() ? 0 : ty->getIntegerBitWidth();
        if (record) {
            in.part_bits.push_back(bits);
            in.part_fp.push_back(fp ? 1 : 0);
        }
        // External, so the host can read the last value after the run (the
        // speculation file); one body is lowered into one module.
        const std::string     name = census::value_global(it->second, static_cast<uint32_t>(i), k, bits);
        llvm::GlobalVariable* g    = env_->llmod.getNamedGlobal(name);
        if (g == nullptr) {
            g = new llvm::GlobalVariable(env_->llmod, ty, false, llvm::GlobalValue::ExternalLinkage,
                                         llvm::Constant::getNullValue(ty), name);
            g->setDSOLocal(true);
        }
        ne = b_.CreateOr(ne, b_.CreateICmpNE(b_.CreateLoad(ty, g), x));
        b_.CreateStore(x, g);
    }
    // The first execution has nothing to differ from.
    llvm::Value* const seen = b_.CreateICmpUGT(b_.CreateLoad(i64, census_slot(body.owner, slot)), b_.getInt64(1));
    llvm::Value* const chp  = census_slot(body.owner, slot + 1);
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(i64, chp), b_.CreateZExt(b_.CreateAnd(ne, seen), i64)), chp);
}

} // namespace clotho::ir::backend

namespace clotho::ir::backend {

void Backend::plan_spec() {
    if (config_.spec_file.empty()) {
        return;
    }
    std::FILE* const f = std::fopen(config_.spec_file.c_str(), "rb");
    if (f == nullptr) {
        throw BackendError{ .message = "CLOTHO_SPEC_FILE: cannot read '" + config_.spec_file + "'" };
    }
    std::string text;
    char        buf[65536];
    for (size_t n = 0; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) {
        text.append(buf, n);
    }
    std::fclose(f);
    // load <owner> <kind> <ordinal> <inst> <nparts> {<bits> <fp> <hex>}...
    // store <owner> <kind> <ordinal> <inst>
    size_t loads = 0, stores = 0;
    for (size_t pos = 0; pos < text.size();) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::istringstream in(text.substr(pos, end - pos));
        pos = end + 1;
        std::string what, owner;
        uint32_t    kind = 0, ordinal = 0, inst = 0;
        if (!(in >> what >> owner >> kind >> ordinal >> inst)) {
            continue;
        }
        SpecBody& body = spec_bodies_[owner + " " + std::to_string(kind) + " " + std::to_string(ordinal)];
        if (what == "store") {
            body.stores.insert(inst);
            ++stores;
            continue;
        }
        size_t nparts = 0;
        in >> nparts;
        std::vector<SpecPart> parts;
        for (size_t k = 0; k < nparts; ++k) {
            SpecPart    p;
            uint32_t    fp = 0;
            std::string hex;
            in >> p.bits >> fp >> hex;
            p.fp    = fp != 0;
            p.value = llvm::APInt(p.bits, hex, 16);
            parts.push_back(std::move(p));
        }
        body.loads.emplace(inst, std::move(parts));
        ++loads;
    }
    const auto key_of = [&](uint32_t anchor, uint32_t kind, uint32_t ordinal) {
        return (anchor != SignalSlot::no_anchor ? unit_symbol(anchors_[anchor]) : std::string(kRootSymbol)) + ".cs " +
               std::to_string(kind) + " " + std::to_string(ordinal);
    };
    const auto procs = mod_.processes();
    for (uint32_t k = 0; k < procs.size(); ++k) {
        if (const auto it = spec_bodies_.find(key_of(process_anchor(procs[k]), 0, proc_sched_ord_[k]));
            it != spec_bodies_.end()) {
            spec_of_.emplace(&procs[k].ir, &it->second);
        }
    }
    for (uint32_t fi = 0; fi < mod_.function_count(); ++fi) {
        const Function& fn = mod_.function(static_cast<FunctionId>(fi));
        if (fn.is_dpi) {
            continue;
        }
        const uint32_t a       = subroutine_anchor(fn);
        const uint32_t ordinal = a != SignalSlot::no_anchor ? subroutine_home_[fi].ordinal : fi;
        if (const auto it = spec_bodies_.find(key_of(a, 1, ordinal)); it != spec_bodies_.end()) {
            spec_of_.emplace(&fn.ir, &it->second);
        }
    }
    std::fprintf(stderr, "spec: %zu loads, %zu stores in %zu bodies; %zu lowered bodies matched\n", loads, stores,
                 spec_bodies_.size(), spec_of_.size());
}

namespace {

constexpr llvm::StringLiteral kSpec         = "clotho.spec";
constexpr llvm::StringLiteral kSpecConflict = "clotho.spec.conflict";
constexpr llvm::StringLiteral kSpecOld      = "clotho.spec.old";
constexpr llvm::StringLiteral kSpecNew      = "clotho.spec.new";

} // namespace

void Backend::emit_spec_tags(Index i) {
    const auto it = spec_of_.find(ir_);
    if (it == spec_of_.end() || ir_->tag(i) != Inst::Tag::Load) {
        return;
    }
    const auto lit = it->second->loads.find(static_cast<uint32_t>(i));
    if (lit == it->second->loads.end()) {
        return;
    }
    const Plane                        v = value_of(i);
    llvm::SmallVector<llvm::Value*, 3> parts;
    for (llvm::Value* const part : { v.mm, v.z, v.fp }) {
        if (part != nullptr) {
            parts.push_back(part);
        }
    }
    if (parts.size() != lit->second.size()) {
        return;
    }
    for (size_t k = 0; k < parts.size(); ++k) {
        auto* const inst = llvm::dyn_cast<llvm::Instruction>(parts[k]);
        if (inst == nullptr) {
            continue;
        }
        const SpecPart& sp = lit->second[k];
        llvm::Constant* c  = llvm::ConstantInt::get(ctx_, sp.value);
        if (sp.fp) {
            c = llvm::ConstantExpr::getBitCast(c, inst->getType());
        }
        if (c->getType() != inst->getType()) {
            continue;
        }
        if (llvm::MDNode* const have = inst->getMetadata(kSpec)) {
            if (llvm::cast<llvm::ConstantAsMetadata>(have->getOperand(0))->getValue() != c) {
                inst->setMetadata(kSpecConflict, llvm::MDNode::get(ctx_, {}));
            }
            continue;
        }
        inst->setMetadata(kSpec, llvm::MDNode::get(ctx_, { llvm::ConstantAsMetadata::get(c) }));
    }
}

bool Backend::spec_store_here() const {
    const auto it = spec_of_.find(ir_);
    return it != spec_of_.end() && it->second->stores.contains(static_cast<uint32_t>(cur_inst_));
}

void Backend::spec_tag_pair(llvm::Value* old_v, llvm::Value* new_v) {
    auto* const o = llvm::dyn_cast_or_null<llvm::Instruction>(old_v);
    auto* const n = llvm::dyn_cast_or_null<llvm::Instruction>(new_v);
    if (o == nullptr || n == nullptr || o->getType() != n->getType() || o->getMetadata(kSpecOld) != nullptr) {
        return;
    }
    llvm::Metadata* const id = llvm::ConstantAsMetadata::get(b_.getInt32(spec_pairs_++));
    o->setMetadata(kSpecOld, llvm::MDNode::get(ctx_, { id }));
    n->setMetadata(kSpecNew, llvm::MDNode::get(ctx_, { id }));
}

} // namespace clotho::ir::backend

namespace clotho::ir {

void apply_speculation(llvm::Module& m, SpecStats& stats) {
    const auto id_of = [](llvm::MDNode* md) {
        return static_cast<uint32_t>(
          llvm::cast<llvm::ConstantInt>(llvm::cast<llvm::ConstantAsMetadata>(md->getOperand(0))->getValue())
            ->getZExtValue());
    };
    for (llvm::Function& f : m) {
        if (f.isDeclaration()) {
            continue;
        }
        std::vector<std::pair<llvm::Instruction*, llvm::Constant*>> loads;
        std::unordered_map<uint32_t, llvm::Instruction*>            olds, news;
        for (llvm::Instruction& inst : llvm::instructions(f)) {
            if (llvm::MDNode* const md = inst.getMetadata("clotho.spec")) {
                if (inst.getMetadata("clotho.spec.conflict") != nullptr) {
                    ++stats.conflicts;
                } else {
                    loads.emplace_back(&inst, llvm::cast<llvm::ConstantAsMetadata>(md->getOperand(0))->getValue());
                }
            }
            if (llvm::MDNode* const md = inst.getMetadata("clotho.spec.old")) {
                olds[id_of(md)] = &inst;
            }
            if (llvm::MDNode* const md = inst.getMetadata("clotho.spec.new")) {
                news[id_of(md)] = &inst;
            }
        }
        for (const auto& [inst, c] : loads) {
            inst->replaceAllUsesWith(c);
            ++stats.loads;
        }
        if (olds.empty()) {
            continue;
        }
        llvm::DominatorTree dt(f);
        for (const auto& [id, o] : olds) {
            const auto nit = news.find(id);
            if (nit == news.end()) {
                ++stats.pairs_skipped;
                continue;
            }
            llvm::Instruction* const n  = nit->second;
            const bool               ok = std::ranges::all_of(o->uses(), [&](const llvm::Use& u) { return dt.dominates(n, u); });
            if (!ok) {
                ++stats.pairs_skipped;
                continue;
            }
            o->replaceAllUsesWith(n);
            ++stats.pairs;
        }
    }
}

} // namespace clotho::ir

namespace clotho::ir::backend {

// Guard experiment (CLOTHO_SPEC_GUARDS): the cost of a speculation guard on every
// write that can change a scalar state slot, watch flags all clear.
int64_t Backend::spec_guard_key(const SignalSlot& s) {
    if (s.slot_ty == nullptr || s.is_array || s.is_string || s.is_agg || slot_dropped(s) || s.path.empty()) {
        return -1;
    }
    const bool  scoped = s.anchor != SignalSlot::no_anchor;
    llvm::Type* ty     = scoped ? static_cast<llvm::Type*>(anchors_[s.anchor].ty) : state_ty_;
    if (ty == nullptr) {
        return -1;
    }
    const llvm::DataLayout& dl     = root_env_->llmod.getDataLayout();
    uint64_t                offset = 0;
    for (const uint32_t f : s.path) {
        auto* const st = llvm::cast<llvm::StructType>(ty);
        offset += dl.getStructLayout(st)->getElementOffset(f);
        ty = st->getElementType(f);
    }
    const std::string unit = scoped ? unit_symbol(anchors_[s.anchor]) : std::string(kRootSymbol);
    const auto [it, fresh] =
      spec_guard_keys_.try_emplace(std::pair(unit, offset), static_cast<uint32_t>(spec_guard_keys_.size()));
    return it->second;
}

void Backend::emit_spec_guard(int64_t key, llvm::Value* old_mm, llvm::Value* new_mm, llvm::Value* old_z,
                              llvm::Value* new_z) {
    llvm::Value* changed = b_.CreateICmpNE(old_mm, new_mm);
    if (old_z != nullptr && new_z != nullptr) {
        changed = b_.CreateOr(changed, b_.CreateICmpNE(old_z, new_z));
    }
    auto* const fn   = b_.GetInsertBlock()->getParent();
    auto* const chk  = llvm::BasicBlock::Create(ctx_, "guard.changed", fn);
    auto* const fire = llvm::BasicBlock::Create(ctx_, "guard.fire", fn);
    auto* const cont = llvm::BasicBlock::Create(ctx_, "guard.cont", fn);
    b_.CreateCondBr(changed, chk, cont, llvm::MDBuilder(ctx_).createUnlikelyBranchWeights());
    b_.SetInsertPoint(chk);
    llvm::Constant* const watch = env_->llmod.getOrInsertGlobal("clotho.spec.watch", b_.getInt8Ty());
    llvm::Value* const    w     = b_.CreateLoad(b_.getInt8Ty(), b_.CreateConstGEP1_64(b_.getInt8Ty(), watch, key));
    b_.CreateCondBr(b_.CreateICmpNE(w, b_.getInt8(0)), fire, cont, llvm::MDBuilder(ctx_).createUnlikelyBranchWeights());
    b_.SetInsertPoint(fire);
    b_.CreateCall(rt_fn("clotho_spec_fire", b_.getVoidTy(), { b_.getInt32Ty() }),
                  { b_.getInt32(static_cast<uint32_t>(key)) });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

void Backend::finalize_spec_guards() {
    if (!spec_guards_) {
        return;
    }
    llvm::Module& root = root_env_->llmod;
    auto* const   ty   = llvm::ArrayType::get(b_.getInt8Ty(), std::max<size_t>(spec_guard_keys_.size(), 1));
    auto* const   gv   = new llvm::GlobalVariable(root, ty, false, llvm::GlobalValue::ExternalLinkage,
                                                  llvm::ConstantAggregateZero::get(ty));
    if (llvm::GlobalVariable* const old = root.getNamedGlobal("clotho.spec.watch")) {
        gv->takeName(old);
        old->replaceAllUsesWith(gv);
        old->eraseFromParent();
    } else {
        gv->setName("clotho.spec.watch");
    }
    std::fprintf(stderr, "spec guards: %zu watch keys\n", spec_guard_keys_.size());
}

} // namespace clotho::ir::backend
