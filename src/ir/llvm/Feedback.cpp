// Branch feedback in the LLVM backend: where each owner's counters live and the
// increment a counted branch edge runs (docs/design/feedback.md). What a counter
// means is decided by ir/Feedback.h, which knows nothing of LLVM.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

void Backend::plan_feedback() {
    if (config_.feedback_report.empty()) {
        return;
    }
    const auto where = [&](SourceSpan span) { return resolve_ ? resolve_(span).where : std::string("<unknown>"); };

    // The module each owner's array is defined in, and each owner's bodies by key.
    std::vector<ModuleEnv*>                             envs;
    std::vector<std::map<feedback::BodyKey, uint32_t>>  body_of;
    ankerl::unordered_dense::map<std::string, uint32_t> owner_of;
    const auto add = [&](uint32_t anchor, feedback::BodyKey key, const Ir& ir, SourceSpan span, ModuleEnv* env) {
        std::vector<feedback::BranchSite> sites = feedback::branch_sites(ir);
        if (sites.empty()) {
            return;
        }
        // An instance of a unit shares the unit's owner; one of no unit is an owner
        // of its own (unit_symbol), and code of no instance is root's.
        std::string symbol =
          (anchor != SignalSlot::no_anchor ? unit_symbol(anchors_[anchor]) : std::string(kRootSymbol)) + ".fb";
        const auto [oit, fresh_owner] = owner_of.try_emplace(symbol, static_cast<uint32_t>(feedback_.owners.size()));
        if (fresh_owner) {
            feedback_.owners.push_back(feedback::Owner{ .symbol = std::move(symbol) });
            envs.push_back(env);
            body_of.emplace_back();
        }
        const uint32_t   o           = oit->second;
        feedback::Owner& owner       = feedback_.owners[o];
        const auto [bit, fresh_body] = body_of[o].try_emplace(key, static_cast<uint32_t>(owner.bodies.size()));
        if (fresh_body) {
            feedback::Body body{ .key = key, .where = where(span), .base = owner.counters };
            body.site_where.reserve(sites.size());
            for (const feedback::BranchSite& s : sites) {
                body.site_where.push_back(where(SourceSpan{ ir.loc(s.inst), ir.end(s.inst) }));
            }
            owner.counters += sites.back().first + sites.back().edges;
            body.sites = std::move(sites);
            owner.bodies.push_back(std::move(body));
        } else {
            // Another instance's copy of a body the owner has: the same instruction
            // indices, so the same sites and counters.
            [[maybe_unused]] const std::vector<feedback::BranchSite>& have = owner.bodies[bit->second].sites;
            assert(std::ranges::equal(have,
                                      sites,
                                      [](const feedback::BranchSite& a, const feedback::BranchSite& b) {
                                          return a.inst == b.inst && a.kind == b.kind && a.edges == b.edges;
                                      }) &&
                   "bodies with one owner and key have the same branches");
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

    feedback_gvs_.reserve(feedback_.owners.size());
    for (size_t o = 0; o < feedback_.owners.size(); ++o) {
        const feedback::Owner& owner = feedback_.owners[o];
        auto* const            ty    = llvm::ArrayType::get(b_.getInt64Ty(), owner.counters);
        // External: the JIT reads the counters back by this name after the run.
        auto* const gv = new llvm::GlobalVariable(envs[o]->llmod,
                                                  ty,
                                                  false,
                                                  llvm::GlobalValue::ExternalLinkage,
                                                  llvm::ConstantAggregateZero::get(ty),
                                                  owner.symbol);
        gv->setAlignment(llvm::Align(8));
        assert(gv->getName() == owner.symbol && "an owner's symbol names nothing else");
        feedback_gvs_.push_back(gv);
    }
}

const feedback::BranchSite* Backend::feedback_site(Index inst) const {
    const auto it = feedback_of_.find(ir_);
    if (it == feedback_of_.end()) {
        return nullptr;
    }
    return feedback::find_site(feedback_.owners[it->second.owner].bodies[it->second.body].sites, inst);
}

void Backend::emit_feedback_edge(const feedback::BranchSite& site, uint32_t edge) {
    assert(edge < site.edges && "a site has `edges` edges");
    const FeedbackBody    fb   = feedback_of_.at(ir_);
    const feedback::Body& body = feedback_.owners[fb.owner].bodies[fb.body];
    // One thread runs every process, so a plain increment counts exactly.
    llvm::Value* const slot =
      b_.CreateConstInBoundsGEP1_32(b_.getInt64Ty(), sym(feedback_gvs_[fb.owner]), body.base + site.first + edge, "fb");
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), slot), b_.getInt64(1)), slot);
}

} // namespace clotho::ir::backend
