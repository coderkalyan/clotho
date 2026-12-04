// Branch feedback in the LLVM backend: where each owner's counters live and the
// increment a probe runs (docs/design/feedback.md). Where the probes go and what
// they mean is decided by ir/Feedback.h, which knows nothing of LLVM.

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
        feedback::BodyLayout layout = feedback::layout_body(ir, may_end_run);
        if (layout.sites.empty()) {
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
