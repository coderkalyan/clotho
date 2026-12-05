// Branch feedback in the LLVM backend: where each owner's counters live and the
// increment a probe runs (docs/design/feedback.md). Where the probes go and what
// they mean is decided by ir/Feedback.h, which knows nothing of LLVM.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

void Backend::plan_feedback() {
    const bool collect = !config_.feedback_report.empty() || !config_.feedback_save.empty();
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
            throw BackendError{ .message = "--feedback-use: cannot read '" + config_.feedback_use + "'" };
        }
        std::string                           error;
        std::optional<feedback::SavedProfile> parsed = feedback::parse_profile(text, error);
        if (!parsed) {
            throw BackendError{ .message = "--feedback-use: '" + config_.feedback_use + "', " + error };
        }
        saved = std::move(*parsed);
    }
    // What the saved profile covered, reported once: a body it has whose layout
    // changed since, or none at all, simply gets no weights.
    uint32_t used    = 0;
    uint32_t stale   = 0;
    uint32_t missing = 0;
    // A body's weights, shared by its instances' Irs, by (owner symbol, key).
    std::map<std::pair<std::string, feedback::BodyKey>, const ProfileBody*> weights_of;

    // The module each owner's array is defined in, and each owner's bodies by key.
    std::vector<ModuleEnv*>                             envs;
    std::vector<std::map<feedback::BodyKey, uint32_t>>  body_of;
    ankerl::unordered_dense::map<std::string, uint32_t> owner_of;
    const auto add = [&](uint32_t anchor, feedback::BodyKey key, const Ir& ir, SourceSpan span, ModuleEnv* env) {
        // A call returns to its caller unless the callee can end the run, which the
        // call's lowering tests for (emit_finish_check) with the same answer.
        const auto may_end_run = [&](Index i) {
            switch (ir.tag(i)) {
                case Inst::Tag::Call:
                    return callee_may_finish(ir.extra_data<CallInfo>(ir.payload(i).extra).func);
                case Inst::Tag::CallVirtual:
                    return virtual_call_may_finish();
                default:
                    return false;
            }
        };
        // Any instruction with an effect can lower to a branch on whether a store
        // changed what it wrote (service_after_write).
        const auto           hosts_gen = [&](Index i) { return !tag_info(ir.tag(i)).pure; };
        feedback::BodyLayout layout    = feedback::layout_body(ir, may_end_run, hosts_gen);
        if (layout.sites.empty() && layout.reach.empty()) {
            return;
        }
        // An instance of a unit shares the unit's owner; one of no unit is an owner
        // of its own (unit_symbol), and code of no instance is root's.
        std::string symbol =
          (anchor != SignalSlot::no_anchor ? unit_symbol(anchors_[anchor]) : std::string(kRootSymbol)) + ".fb";
        if (use) {
            const auto key_of = std::pair(symbol, key);
            auto [wit, fresh] = weights_of.try_emplace(key_of, nullptr);
            if (fresh) {
                const auto sit = saved.bodies.find(key_of);
                if (sit == saved.bodies.end()) {
                    ++missing;
                } else if (sit->second.fingerprint != feedback::fingerprint(layout) ||
                           sit->second.counts.size() != layout.probes.size()) {
                    ++stale;
                } else {
                    ++used;
                    auto pb   = std::make_unique<ProfileBody>();
                    pb->edges = feedback::edge_counts(layout, sit->second.counts);
                    for (const feedback::BranchSite& s : layout.sites) {
                        pb->insts.push_back(s.inst);
                    }
                    for (const auto& [inst, expr] : layout.reach) {
                        pb->reach.emplace(static_cast<uint32_t>(inst), feedback::evaluate(expr, sit->second.counts));
                    }
                    pb->gen     = sit->second.gen;
                    wit->second = profile_bodies_.emplace_back(std::move(pb)).get();
                }
            }
            if (wit->second != nullptr) {
                profile_of_.emplace(&ir, wit->second);
            }
        }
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

    const auto procs = mod_.processes();
    for (uint32_t k = 0; k < procs.size(); ++k) {
        const uint32_t a = process_anchor(procs[k]);
        add(a, { feedback::BodyKey::Kind::Process, proc_sched_ord_[k] }, procs[k].ir, procs[k].span, home_env(a));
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
        const uint32_t ordinal = a != SignalSlot::no_anchor ? subroutine_home_[f].ordinal : f;
        add(a, { feedback::BodyKey::Kind::Function, ordinal }, fn.ir, fn.span, subroutine_env(id));
    }
    if (use) {
        std::fprintf(stderr,
                     "--feedback-use: %u bodies weighted, %u changed since the profile, %u not in it\n",
                     used,
                     stale,
                     missing);
    }

    feedback_gvs_.reserve(feedback_.owners.size());
    for (size_t o = 0; o < feedback_.owners.size(); ++o) {
        const feedback::Owner& owner = feedback_.owners[o];
        auto* const            ty    = llvm::ArrayType::get(b_.getInt64Ty(), owner.counters);
        // External: the JIT reads the counters back by this name after the run.
        // Defined here, so local to whatever links it: under a small code model an
        // optimizing tier bumps a counter with one `inc` of a pc-relative address.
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

const std::vector<uint64_t>* Backend::profile_edges(Index inst) const {
    const auto it = profile_of_.find(ir_);
    if (it == profile_of_.end()) {
        return nullptr;
    }
    const ProfileBody& pb = *it->second;
    const auto         at = std::ranges::lower_bound(pb.insts, inst);
    if (at == pb.insts.end() || *at != inst) {
        return nullptr;
    }
    return &pb.edges[static_cast<size_t>(at - pb.insts.begin())];
}

llvm::MDNode* Backend::profile_weights(std::span<const uint64_t> counts) {
    const uint64_t                 most  = counts.empty() ? 0 : *std::ranges::max_element(counts);
    const uint64_t                 scale = most / UINT32_MAX + 1;
    llvm::SmallVector<uint32_t, 4> weights;
    for (const uint64_t n : counts) {
        weights.push_back(static_cast<uint32_t>(n / scale));
    }
    return llvm::MDBuilder(ctx_).createBranchWeights(weights);
}

Backend::GenBranch Backend::gen_branch(llvm::MDNode* fallback) {
    GenBranch g{ .weights = fallback };
    if (gen_inst_ == kNoGenInst) {
        return g;
    }
    const uint32_t ordinal = gen_seq_++;
    if (const auto pit = profile_of_.find(ir_); pit != profile_of_.end()) {
        const ProfileBody& pb  = *pit->second;
        const auto         git = pb.gen.find(std::pair(gen_inst_, ordinal));
        const auto         rit = pb.reach.find(gen_inst_);
        if (git != pb.gen.end() && rit != pb.reach.end()) {
            // The common edge is what reached the instruction less the taken edge;
            // an upper bound when a guard can skip the branch, which is fine for a weight.
            const uint64_t taken     = git->second;
            const uint64_t counts[2] = { taken, rit->second > taken ? rit->second - taken : 0 };
            g.weights                = profile_weights(counts);
        }
    }
    if (const auto fit = feedback_of_.find(ir_); fit != feedback_of_.end()) {
        const uint32_t   o     = fit->second.owner;
        feedback::Owner& owner = feedback_.owners[o];
        feedback::Body&  body  = owner.bodies[fit->second.body];
        const auto [it, fresh] = gen_of_[o].try_emplace(std::tuple(fit->second.body, gen_inst_, ordinal),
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

void Backend::emit_gen_taken(const GenBranch& g) {
    if (g.slot < 0) {
        return;
    }
    llvm::Value* const slot = b_.CreateConstInBoundsGEP1_32(
      b_.getInt64Ty(), sym(feedback_gvs_[g.owner]), static_cast<uint32_t>(g.slot), "fb.gen");
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), slot), b_.getInt64(1)), slot);
}

void Backend::finalize_feedback() {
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

bool Backend::has_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge) const {
    const auto it = feedback_of_.find(ir_);
    return it != feedback_of_.end() &&
           feedback::find_probe(
             feedback_.owners[it->second.owner].bodies[it->second.body].layout.probes, inst, kind, edge) != nullptr;
}

void Backend::emit_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge) {
    const auto it = feedback_of_.find(ir_);
    if (it == feedback_of_.end()) {
        return;
    }
    const feedback::Body&  body  = feedback_.owners[it->second.owner].bodies[it->second.body];
    const feedback::Probe* probe = feedback::find_probe(body.layout.probes, inst, kind, edge);
    if (probe == nullptr) {
        return;
    }
    // One thread runs every process, so a plain increment counts exactly.
    llvm::Value* const slot = b_.CreateConstInBoundsGEP1_32(
      b_.getInt64Ty(), sym(feedback_gvs_[it->second.owner]), body.base + probe->slot, "fb");
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), slot), b_.getInt64(1)), slot);
}

} // namespace clotho::ir::backend
