// Branch feedback in the LLVM backend: where each owner's counters live and the increment a probe runs.

#include "ir/llvm/BodyEmitter.h"

#include <llvm/IR/MDBuilder.h>

namespace clotho::ir::backend {

void DesignEmitter::plan_feedback() {
    const bool collect =
      !config_.feedback_report.empty() || !config_.feedback_save.empty() || config_.tier_up_after.has_value();
    const bool use     = !config_.feedback_use.empty();
    if (!collect && !use) {
        return;
    }
    const auto where = [&](SourceSpan span) { return resolve_ ? resolve_(span).where : std::string("<unknown>"); };

    feedback::SavedProfile saved;
    if (use) {
        std::string text;
        if (std::FILE* const f = std::fopen(config_.feedback_use.c_str(), "rb")) {
            char   buf[65536];
            size_t n = 0;
            while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
                text.append(buf, n);
            }
            std::fclose(f);
        } else {
            throw BackendError{ ErrorReason::Unsupported,
                                "--feedback-use: cannot read '" + config_.feedback_use + "'" };
        }
        std::string                           error;
        std::optional<feedback::SavedProfile> parsed = feedback::parse_profile(text, error);
        if (!parsed) {
            throw BackendError{ ErrorReason::Unsupported, "--feedback-use: '" + config_.feedback_use + "', " + error };
        }
        saved = std::move(*parsed);
    }
    uint32_t used    = 0;
    uint32_t stale   = 0;
    uint32_t missing = 0;
    // Each body's site node, shared by its instances' Irs, by (owner symbol, key).
    std::map<std::pair<std::string, feedback::BodyKey>, llvm::MDNode*> site_body;

    // An instance of a unit shares the unit's owner; one of no unit is an owner of
    // its own (unit_symbol), and code of no instance is root's.
    const auto owner_symbol = [&](uint32_t anchor) {
        return (anchor != SignalSlot::no_anchor ? unit_symbol(anchors_[anchor]) : std::string(kRootSymbol)) + ".fb";
    };
    const auto may_end_run = [&](const Ir& ir, Index i) {
        switch (ir.tag(i)) {
            case Inst::Tag::Call:
                return callee_may_finish(ir.extra_data<CallInfo>(ir.payload(i).extra).func);
            case Inst::Tag::CallVirtual:
                return virtual_call_may_finish();
            default:
                return false;
        }
    };

    // A thunk group counts one activation per all its members unless a member can exit early;
    // later members then count their own.
    const auto procs = mod_.processes();
    using Members    = std::vector<uint32_t>;
    std::vector<Members> entry_group(procs.size());
    for (uint32_t g = 0; g < sched_state_.groups.size(); ++g) {
        if (!sched_state_.thunk_group[g]) {
            continue;
        }
        Members ords;
        for (const uint32_t m : sched_state_.groups[g]) {
            ords.push_back(sched_state_.proc_sched_ord[m]);
        }
        for (const uint32_t m : sched_state_.groups[g]) {
            entry_group[m]  = ords;
            const Ir& ir    = procs[m].ir;
            bool      leave = false;
            for (uint32_t i = 0; i < ir.inst_count() && !leave; ++i) {
                const auto      idx = static_cast<Index>(i);
                const Inst::Tag t   = ir.tag(idx);
                leave               = t == Inst::Tag::Finish || t == Inst::Tag::DisableAbort || t == Inst::Tag::Ret ||
                                      t == Inst::Tag::RetVoid || may_end_run(ir, idx);
            }
            if (leave) {
                break;
            }
        }
    }
    {
        std::map<std::pair<std::string, uint32_t>, std::optional<Members>> agreed;
        for (uint32_t k = 0; k < procs.size(); ++k) {
            const auto [it, fresh] =
              agreed.try_emplace(std::pair(owner_symbol(process_anchor(procs[k])), sched_state_.proc_sched_ord[k]), entry_group[k]);
            if (!fresh && it->second != entry_group[k]) {
                it->second = std::nullopt;
            }
        }
        for (uint32_t k = 0; k < procs.size(); ++k) {
            const auto& a = agreed.at(std::pair(owner_symbol(process_anchor(procs[k])), sched_state_.proc_sched_ord[k]));
            if (!a) {
                entry_group[k].clear();
            }
        }
    }
    std::map<std::pair<uint32_t, Members>, uint32_t> group_counter;

    std::vector<ModuleEnv*>                             envs;
    std::vector<std::map<feedback::BodyKey, uint32_t>>  body_of;
    ankerl::unordered_dense::map<std::string, uint32_t> owner_of;
    const auto                                          add = [&](uint32_t          anchor,
                                                                  feedback::BodyKey key,
                                                                  const Ir&         ir,
                                                                  SourceSpan        span,
                                                                  ModuleEnv*        env,
                                                                  const Members&    group) {
        // Any instruction with an effect can lower to a branch on whether a store
        // changed what it wrote (service_after_write).
        const auto           hosts_gen = [&](Index i) { return !tag_info(ir.tag(i)).pure; };
        const auto           ends      = [&](Index i) { return may_end_run(ir, i); };
        feedback::BodyLayout layout    = feedback::layout_body(ir, ends, hosts_gen, !group.empty());
        if (layout.sites.empty() && layout.reach.empty()) {
            return;
        }
        std::string symbol = owner_symbol(anchor);
        const auto key_of = std::pair(symbol, key);
        auto [sit, fresh] = site_body.try_emplace(key_of, nullptr);
        if (fresh) {
            sit->second =
              llvm::MDNode::get(ctx_,
                                { llvm::MDString::get(ctx_, symbol),
                                  llvm::ConstantAsMetadata::get(b_.getInt32(static_cast<uint32_t>(key.kind))),
                                  llvm::ConstantAsMetadata::get(b_.getInt32(key.ordinal)) });
            if (use) {
                const auto saved_it = saved.bodies.find(key_of);
                if (saved_it == saved.bodies.end()) {
                    ++missing;
                } else if (std::optional<feedback::BodyWeights> w = feedback::weights_of(layout, saved_it->second)) {
                    ++used;
                    profile_.bodies.emplace(key_of, std::move(*w));
                } else {
                    ++stale;
                }
            }
        }
        site_body_of_.emplace(&ir, sit->second);
        if (!collect) {
            return;
        }
        const auto [oit, fresh_owner] = owner_of.try_emplace(symbol, static_cast<uint32_t>(feedback_.owners.size()));
        if (fresh_owner) {
            feedback_.owners.push_back(feedback::Owner{ .symbol = std::move(symbol) });
            envs.push_back(env);
            body_of.emplace_back();
            gen_of_.emplace_back();
        }
        const uint32_t   o           = oit->second;
        feedback::Owner& owner       = feedback_.owners[o];
        const auto [bit, fresh_body] = body_of[o].try_emplace(key, static_cast<uint32_t>(owner.bodies.size()));
        if (fresh_body) {
            feedback::Body body{ .key = key, .where = where(span), .base = owner.counters };
            body.site_where.reserve(layout.sites.size());
            for (const feedback::BranchSite& s : layout.sites) {
                body.site_where.push_back(where(SourceSpan{ ir.loc(s.inst), ir.end(s.inst) }));
            }
            owner.counters += static_cast<uint32_t>(layout.probes.size());
            if (!group.empty()) {
                const auto [git, fresh_group] = group_counter.try_emplace(std::pair(o, group), owner.counters);
                if (fresh_group) {
                    ++owner.counters;
                }
                body.entry_from = git->second;
            }
            body.layout = std::move(layout);
            owner.bodies.push_back(std::move(body));
        } else {
            // Another instance's copy of a body the owner has: the same instruction
            // indices, so the same probes.
            [[maybe_unused]] const std::vector<feedback::Probe>& have = owner.bodies[bit->second].layout.probes;
            assert(std::ranges::equal(have,
                                      layout.probes,
                                      [](const feedback::Probe& a, const feedback::Probe& b) {
                                          return a.inst == b.inst && a.kind == b.kind && a.edge == b.edge &&
                                                 a.slot == b.slot;
                                      }) &&
                   "bodies with one owner and key have the same probes");
        }
        feedback_of_.emplace(&ir, FeedbackBody{ .owner = o, .body = bit->second });
    };

    for (uint32_t k = 0; k < procs.size(); ++k) {
        const uint32_t a = process_anchor(procs[k]);
        add(a,
            { feedback::BodyKey::Kind::Process, sched_state_.proc_sched_ord[k] },
            procs[k].ir,
            procs[k].span,
            home_env(a),
            entry_group[k]);
    }
    for (uint32_t f = 0; f < mod_.function_count(); ++f) {
        const auto      id = static_cast<FunctionId>(f);
        const Function& fn = mod_.function(id);
        if (fn.is_dpi) {
            continue;
        }
        // A function of an instance by its ordinal in the unit, which every
        // instance agrees on; root's are never shared, so by their id.
        const uint32_t a       = subroutine_anchor(fn);
        const uint32_t ordinal = a != SignalSlot::no_anchor ? tree_.function_home(static_cast<FunctionId>(f)).ordinal : f;
        add(a, { feedback::BodyKey::Kind::Function, ordinal }, fn.ir, fn.span, subroutine_env(id), Members{});
    }
    if (use) {
        std::fprintf(stderr,
                     "--feedback-use: %u bodies weighted, %u changed since the profile, %u not in it\n",
                     used,
                     stale,
                     missing);
    }
    group_fb_.assign(sched_state_.groups.size(), FeedbackCounter{});
    for (uint32_t g = 0; g < sched_state_.groups.size(); ++g) {
        const Members& ords = entry_group[sched_state_.groups[g].front()];
        const auto     oit  = owner_of.find(owner_symbol(process_anchor(procs[sched_state_.groups[g].front()])));
        if (!sched_state_.thunk_group[g] || oit == owner_of.end()) {
            continue;
        }
        Members all;
        for (const uint32_t m : sched_state_.groups[g]) {
            all.push_back(sched_state_.proc_sched_ord[m]);
        }
        assert((ords.empty() || ords == all) && "a counted member names its own group");
        if (const auto cit = group_counter.find(std::pair(oit->second, all)); cit != group_counter.end()) {
            group_fb_[g] = FeedbackCounter{ .owner = oit->second, .slot = static_cast<int64_t>(cit->second) };
        }
    }

    feedback_gvs_.reserve(feedback_.owners.size());
    for (size_t o = 0; o < feedback_.owners.size(); ++o) {
        const feedback::Owner& owner = feedback_.owners[o];
        auto* const            ty    = llvm::ArrayType::get(b_.getInt64Ty(), owner.counters);
        auto* const gv = new llvm::GlobalVariable(envs[o]->llmod,
                                                  ty,
                                                  false,
                                                  llvm::GlobalValue::ExternalLinkage,
                                                  llvm::ConstantAggregateZero::get(ty),
                                                  owner.symbol);
        gv->setAlignment(llvm::Align(8));
        gv->setDSOLocal(true);
        assert(gv->getName() == owner.symbol && "an owner's symbol names nothing else");
        feedback_gvs_.push_back(gv);
    }
}

void BodyEmitter::emit_group_count(uint32_t g) {
    if (g >= design_.group_fb_.size() || design_.group_fb_[g].slot < 0) {
        return;
    }
    const FeedbackCounter& c    = design_.group_fb_[g];
    llvm::Value* const     slot = b_.CreateConstInBoundsGEP1_32(
      b_.getInt64Ty(), design_.sym(design_.feedback_gvs_[c.owner]), static_cast<uint32_t>(c.slot), "fb.group");
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), slot), b_.getInt64(1)), slot);
}

namespace {

constexpr uint32_t kIrSite = UINT32_MAX;

constexpr llvm::StringLiteral kSiteKind = "clotho.site";

} // namespace

void BodyEmitter::tag_site(llvm::Instruction* br, Index inst, std::span<const uint32_t> case_arms) {
    const auto it = design_.site_body_of_.find(ir_);
    if (it == design_.site_body_of_.end()) {
        return;
    }
    llvm::SmallVector<llvm::Metadata*, 4> ops{ it->second,
                                               llvm::ConstantAsMetadata::get(b_.getInt32(static_cast<uint32_t>(inst))),
                                               llvm::ConstantAsMetadata::get(b_.getInt32(kIrSite)) };
    if (!case_arms.empty()) {
        llvm::SmallVector<llvm::Metadata*, 16> arms;
        for (const uint32_t a : case_arms) {
            arms.push_back(llvm::ConstantAsMetadata::get(b_.getInt32(a)));
        }
        ops.push_back(llvm::MDNode::get(ctx_, arms));
    }
    br->setMetadata(kSiteKind, llvm::MDNode::get(ctx_, ops));
}

BodyEmitter::GenBranch BodyEmitter::gen_cond_br(llvm::Value*      cond,
                                        llvm::BasicBlock* taken,
                                        llvm::BasicBlock* other,
                                        llvm::MDNode*     fallback) {
    llvm::CondBrInst* const br = b_.CreateCondBr(cond, taken, other, fallback);
    GenBranch               g;
    if (gen_inst_ == kNoGenInst) {
        return g;
    }
    const uint32_t ordinal = gen_seq_++;
    if (const auto sit = design_.site_body_of_.find(ir_); sit != design_.site_body_of_.end()) {
        br->setMetadata(kSiteKind,
                        llvm::MDNode::get(ctx_,
                                          { sit->second,
                                            llvm::ConstantAsMetadata::get(b_.getInt32(gen_inst_)),
                                            llvm::ConstantAsMetadata::get(b_.getInt32(ordinal)) }));
    }
    if (const auto fit = design_.feedback_of_.find(ir_); fit != design_.feedback_of_.end()) {
        const uint32_t   o     = fit->second.owner;
        feedback::Owner& owner = design_.feedback_.owners[o];
        feedback::Body&  body  = owner.bodies[fit->second.body];
        const auto [it, fresh] = design_.gen_of_[o].try_emplace(std::tuple(fit->second.body, gen_inst_, ordinal),
                                                        static_cast<uint32_t>(body.gen.size()));
        if (fresh) {
            const auto inst = static_cast<Index>(gen_inst_);
            body.gen.push_back(feedback::GenSite{ .inst = inst, .ordinal = ordinal, .slot = owner.counters++ });
            body.gen_where.push_back(loc_text(inst).where);
        }
        g.slot  = body.gen[it->second].slot;
        g.owner = o;
    }
    return g;
}

void BodyEmitter::emit_gen_taken(const GenBranch& g) {
    if (g.slot < 0) {
        return;
    }
    llvm::Value* const slot = b_.CreateConstInBoundsGEP1_32(
      b_.getInt64Ty(), design_.sym(design_.feedback_gvs_[g.owner]), static_cast<uint32_t>(g.slot), "fb.gen");
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), slot), b_.getInt64(1)), slot);
}

void DesignEmitter::finalize_feedback() {
    for (size_t o = 0; o < feedback_gvs_.size(); ++o) {
        llvm::GlobalVariable* const old   = feedback_gvs_[o];
        const uint32_t              total = feedback_.owners[o].counters;
        if (llvm::cast<llvm::ArrayType>(old->getValueType())->getNumElements() == total) {
            continue;
        }
        // The GenSites lowering added sit past the layouts' counters; the array grows
        // to hold them, under the same symbol, which every other module names unsized.
        auto* const ty = llvm::ArrayType::get(b_.getInt64Ty(), total);
        auto* const gv = new llvm::GlobalVariable(
          *old->getParent(), ty, false, llvm::GlobalValue::ExternalLinkage, llvm::ConstantAggregateZero::get(ty));
        gv->takeName(old);
        gv->setAlignment(llvm::Align(8));
        gv->setDSOLocal(true);
        old->replaceAllUsesWith(gv);
        old->eraseFromParent();
        feedback_gvs_[o] = gv;
    }
}

bool BodyEmitter::has_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge) const {
    const auto it = design_.feedback_of_.find(ir_);
    return it != design_.feedback_of_.end() &&
           feedback::find_probe(
             design_.feedback_.owners[it->second.owner].bodies[it->second.body].layout.probes, inst, kind, edge) != nullptr;
}

void BodyEmitter::emit_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge) {
    const auto it = design_.feedback_of_.find(ir_);
    if (it == design_.feedback_of_.end()) {
        return;
    }
    const feedback::Body&  body  = design_.feedback_.owners[it->second.owner].bodies[it->second.body];
    const feedback::Probe* probe = feedback::find_probe(body.layout.probes, inst, kind, edge);
    if (probe == nullptr) {
        return;
    }
    // One thread runs every process, so a plain increment counts exactly.
    llvm::Value* const slot = b_.CreateConstInBoundsGEP1_32(
      b_.getInt64Ty(), design_.sym(design_.feedback_gvs_[it->second.owner]), body.base + probe->slot, "fb");
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), slot), b_.getInt64(1)), slot);
}

} // namespace clotho::ir::backend

namespace clotho::ir {

namespace {

llvm::MDNode* branch_weights(llvm::LLVMContext& ctx, std::span<const uint64_t> counts) {
    const uint64_t                 most  = counts.empty() ? 0 : *std::ranges::max_element(counts);
    const uint64_t                 scale = most / UINT32_MAX + 1;
    llvm::SmallVector<uint32_t, 4> weights;
    for (const uint64_t n : counts) {
        weights.push_back(static_cast<uint32_t>(n / scale));
    }
    return llvm::MDBuilder(ctx).createBranchWeights(weights);
}

uint32_t md_u32(const llvm::MDOperand& op) {
    return static_cast<uint32_t>(llvm::mdconst::extract<llvm::ConstantInt>(op)->getZExtValue());
}

} // namespace

void apply_profile(llvm::Module& m, const feedback::Weights& weights) {
    if (weights.bodies.empty()) {
        return;
    }
    llvm::LLVMContext& ctx  = m.getContext();
    const unsigned     kind = ctx.getMDKindID(backend::kSiteKind);
    const llvm::MDNode*          last_body = nullptr;
    const feedback::BodyWeights* bw        = nullptr;
    for (llvm::Function& f : m) {
        for (llvm::BasicBlock& bb : f) {
            llvm::Instruction* const term = bb.getTerminatorOrNull();
            const llvm::MDNode*      site = term != nullptr ? term->getMetadata(kind) : nullptr;
            if (site == nullptr) {
                continue;
            }
            const auto* body = llvm::cast<llvm::MDNode>(site->getOperand(0));
            if (body != last_body) {
                last_body         = body;
                const auto symbol = llvm::cast<llvm::MDString>(body->getOperand(0))->getString();
                const auto it     = weights.bodies.find(std::pair(
                  symbol.str(),
                  feedback::BodyKey{ .kind    = static_cast<feedback::BodyKey::Kind>(md_u32(body->getOperand(1))),
                                     .ordinal = md_u32(body->getOperand(2)) }));
                bw                = it != weights.bodies.end() ? &it->second : nullptr;
            }
            if (bw == nullptr) {
                continue;
            }
            const uint32_t inst = md_u32(site->getOperand(1));
            const uint32_t gen  = md_u32(site->getOperand(2));
            if (gen != backend::kIrSite) {
                if (const auto git = bw->gen.find(std::pair(inst, gen)); git != bw->gen.end()) {
                    term->setMetadata(llvm::LLVMContext::MD_prof, branch_weights(ctx, git->second));
                }
                continue;
            }
            const auto sit = bw->sites.find(inst);
            if (sit == bw->sites.end()) {
                continue;
            }
            const std::vector<uint64_t>& edges = sit->second;
            if (site->getNumOperands() < 4) {
                term->setMetadata(llvm::LLVMContext::MD_prof, branch_weights(ctx, edges));
                continue;
            }
            // A switch's successors are its default, then one per case value; an
            // arm's count is shared among the values that select it.
            const auto* const               arms = llvm::cast<llvm::MDNode>(site->getOperand(3));
            llvm::SmallVector<uint32_t, 16> values_of(edges.size(), 0);
            for (const llvm::MDOperand& a : arms->operands()) {
                ++values_of[md_u32(a)];
            }
            llvm::SmallVector<uint64_t, 16> counts{ edges.back() };
            for (const llvm::MDOperand& a : arms->operands()) {
                counts.push_back(edges[md_u32(a)] / values_of[md_u32(a)]);
            }
            term->setMetadata(llvm::LLVMContext::MD_prof, branch_weights(ctx, counts));
        }
    }
}

} // namespace clotho::ir
