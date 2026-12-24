#include "ir/plan/FeedbackPlan.h"

#include <algorithm>
#include <utility>

namespace clotho::ir {

namespace {

constexpr uint32_t none = InstanceTree::none;

// Whether the instruction can end its body, or the run, before what follows it.
bool may_leave(const Ir& ir, Index i, const DesignQueries& queries) {
    switch (ir.tag(i)) {
        case Inst::Tag::Finish:
        case Inst::Tag::DisableAbort:
        case Inst::Tag::Ret:
        case Inst::Tag::RetVoid:
            return true;
        default:
            return queries.call_may_finish(ir, i);
    }
}

} // namespace

FeedbackPlan::FeedbackPlan(const Module&                                 mod,
                           const InstanceTree&                           tree,
                           const DesignQueries&                          queries,
                           const Groups&                                 groups,
                           const std::function<std::string(SourceSpan)>& where) {
    // Code is one unit's: the instances of a unit share it, an instance of no unit has its own, and
    // so has root.
    ankerl::unordered_dense::map<std::string, uint32_t> units;
    const auto                                          unit_of = [&](uint32_t instance) {
        const std::string symbol = instance != none ? unit_symbol(tree[instance]) : std::string(kRootSymbol);
        return units.try_emplace(symbol, static_cast<uint32_t>(units.size())).first->second;
    };
    const auto            procs = mod.processes();
    std::vector<uint32_t> unit(procs.size());
    for (size_t k = 0; k < procs.size(); ++k) {
        unit[k] = unit_of(tree.of_scope(procs[k].scope));
    }

    // The groups of the instances of a unit have one counter where they have the same members.
    std::vector<std::vector<uint32_t>> ordinals(groups.members.size());
    for (size_t g = 0; g < ordinals.size(); ++g) {
        for (const uint32_t p : groups.members[g]) {
            ordinals[g].push_back(groups.ordinals[p]);
        }
    }
    const auto alike = [&](uint32_t a, uint32_t b) {
        return a == b || (a != none && b != none && ordinals[a] == ordinals[b]);
    };

    // The group whose activations are the executions of a process: for the members of a group up to
    // the first that can leave early.
    std::vector<uint32_t> entered_by(procs.size(), none);
    for (uint32_t g = 0; g < groups.members.size(); ++g) {
        if (!groups.in_turn[g]) {
            continue;
        }
        for (const uint32_t p : groups.members[g]) {
            entered_by[p] = g;
            const Ir& ir  = procs[p].ir;
            bool      leaves = false;
            for (uint32_t i = 0; i < ir.inst_count() && !leaves; ++i) {
                leaves = may_leave(ir, static_cast<Index>(i), queries);
            }
            if (leaves) {
                break;
            }
        }
    }
    // A process of a unit is grouped alike in every instance, or counts its own executions.
    std::map<std::pair<uint32_t, uint32_t>, std::pair<uint32_t, bool>> agreed;
    for (size_t k = 0; k < procs.size(); ++k) {
        auto& [group, same] = agreed.try_emplace(std::pair(unit[k], groups.ordinals[k]), entered_by[k], true).first->second;
        same                = same && alike(group, entered_by[k]);
    }

    std::vector<uint32_t>                                        owner_of; // by unit
    std::map<std::pair<uint32_t, feedback::BodyKey>, Place>      known;
    std::map<std::pair<uint32_t, std::vector<uint32_t>>, uint32_t> group_slot; // by owner and members
    const auto hosts_gen = [](const Ir& ir) {
        // Any instruction with an effect can lower to a branch on whether a store
        // changed what it wrote (service_after_write).
        return [&ir](Index i) { return !tag_info(ir.tag(i)).pure; };
    };
    const auto add = [&](const Ir& ir, SourceSpan span, uint32_t instance, uint32_t of, feedback::BodyKey key, uint32_t group) {
        const auto [it, fresh] = known.try_emplace(std::pair(of, key), Place{ .owner = none });
        if (fresh) {
            const auto           ends   = [&](Index i) { return queries.call_may_finish(ir, i); };
            feedback::BodyLayout layout = feedback::layout_body(ir, ends, hosts_gen(ir), group != none);
            if (layout.sites.empty() && layout.reach.empty()) {
                return;
            }
            owner_of.resize(std::max<size_t>(owner_of.size(), of + 1), none);
            uint32_t& o = owner_of[of];
            if (o == none) {
                o = static_cast<uint32_t>(map_.owners.size());
                map_.owners.push_back({ .symbol = (instance != none ? unit_symbol(tree[instance]) : std::string(kRootSymbol)) + ".fb" });
                instances_.push_back(instance);
            }
            feedback::Owner& owner = map_.owners[o];
            feedback::Body&  body  = owner.bodies.emplace_back();
            body.key               = key;
            body.where             = where(span);
            body.base              = owner.counters;
            body.site_where.reserve(layout.sites.size());
            for (const feedback::BranchSite& s : layout.sites) {
                body.site_where.push_back(where(SourceSpan{ ir.loc(s.inst), ir.end(s.inst) }));
            }
            owner.counters += static_cast<uint32_t>(layout.probes.size());
            if (group != none) {
                const auto [slot, first] = group_slot.try_emplace(std::pair(o, ordinals[group]), owner.counters);
                owner.counters += first ? 1 : 0;
                body.entry_from = slot->second;
            }
            body.layout = std::move(layout);
            it->second  = Place{ .owner = o, .body = static_cast<uint32_t>(owner.bodies.size() - 1) };
        }
        if (it->second.owner != none) {
            places_.emplace(&ir, it->second);
        }
    };

    for (size_t k = 0; k < procs.size(); ++k) {
        const auto [group, same] = agreed.at(std::pair(unit[k], groups.ordinals[k]));
        add(procs[k].ir, procs[k].span, tree.of_scope(procs[k].scope), unit[k],
            { feedback::BodyKey::Kind::Process, groups.ordinals[k] }, same ? group : none);
    }
    for (uint32_t f = 0; f < mod.function_count(); ++f) {
        const Function& fn = mod.function(static_cast<FunctionId>(f));
        if (fn.is_dpi) {
            continue;
        }
        // Root's functions are never shared, so each goes by its id.
        const uint32_t instance = tree.of_scope(fn.scope);
        const uint32_t ordinal  = instance != none ? tree.function_home(static_cast<FunctionId>(f)).ordinal : f;
        add(fn.ir, fn.span, instance, unit_of(instance), { feedback::BodyKey::Kind::Function, ordinal }, none);
    }

    groups_.resize(groups.members.size());
    for (size_t g = 0; g < groups_.size(); ++g) {
        const uint32_t of = unit[groups.members[g].front()];
        if (!groups.in_turn[g] || of >= owner_of.size() || owner_of[of] == none) {
            continue;
        }
        if (const auto slot = group_slot.find(std::pair(owner_of[of], ordinals[g])); slot != group_slot.end()) {
            groups_[g] = Counter{ .owner = owner_of[of], .slot = slot->second };
        }
    }
}

FeedbackPlan::Counter FeedbackPlan::gen_site(const Place& place, Index inst, uint32_t ordinal, const std::string& where) {
    feedback::Owner& owner = map_.owners[place.owner];
    const auto [it, fresh] =
      gen_.try_emplace(std::tuple(place.owner, place.body, static_cast<uint32_t>(inst), ordinal), owner.counters);
    if (fresh) {
        feedback::Body& body = owner.bodies[place.body];
        body.gen.push_back(feedback::GenSite{ .inst = inst, .ordinal = ordinal, .slot = owner.counters++ });
        body.gen_where.push_back(where);
    }
    return { .owner = place.owner, .slot = it->second };
}

} // namespace clotho::ir
