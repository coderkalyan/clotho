#include "ir/plan/FeedbackPlan.h"

#include <algorithm>
#include <cassert>
#include <utility>

namespace clotho::ir {

namespace {

constexpr uint32_t none = InstanceTree::none;

// Whether the instruction can end its body, or the run, before what follows it.
bool may_leave(const Ir& ir, Index i, const DesignQueries& queries) {
    return ends_body(ir.tag(i)) || queries.call_stops(ir, i).any();
}

} // namespace

FeedbackPlan::FeedbackPlan(const Module&                                 mod,
                           const InstanceTree&                           tree,
                           const DesignQueries&                          queries,
                           const Groups&                                 groups,
                           const std::function<std::string(SourceSpan)>& where) {
    // Whose code is (InstanceTree::code_owner): a unit's, which its instances share, an instance's of
    // no unit, or root's.
    ankerl::unordered_dense::map<std::string, uint32_t> units;
    const auto                                          unit_of = [&](const InstanceTree::CodeOwner& owner) {
        return units.try_emplace(tree.code_symbol(owner), static_cast<uint32_t>(units.size())).first->second;
    };
    const auto            procs = mod.processes();
    std::vector<uint32_t> unit(procs.size());
    for (size_t k = 0; k < procs.size(); ++k) {
        unit[k] = unit_of(tree.code_owner(tree.of_scope(procs[k].scope)));
    }

    // The groups of the instances of a unit have one counter where they have the same members, so
    // a group goes by its list of those.
    std::map<std::vector<uint32_t>, uint32_t> lists;
    std::vector<uint32_t>                     list_of;
    list_of.reserve(groups.members.size());
    for (const std::vector<uint32_t>& members : groups.members) {
        std::vector<uint32_t> ordinals;
        ordinals.reserve(members.size());
        for (const uint32_t p : members) {
            ordinals.push_back(groups.ordinals[p]);
        }
        list_of.push_back(lists.try_emplace(std::move(ordinals), static_cast<uint32_t>(lists.size())).first->second);
    }

    // The group whose activations are the executions of a process: for the members of a group up to
    // the first that can leave early.
    std::vector<uint32_t> entered_by(procs.size(), none);
    for (uint32_t g = 0; g < groups.members.size(); ++g) {
        if (!groups.in_turn[g]) {
            continue;
        }
        for (const uint32_t p : groups.members[g]) {
            entered_by[p]    = list_of[g];
            const Ir& ir     = procs[p].ir;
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
        auto& [list, same] =
          agreed.try_emplace(std::pair(unit[k], groups.ordinals[k]), entered_by[k], true).first->second;
        same = same && list == entered_by[k];
    }

    // A process or function of a unit, with its Ir in each instance.
    struct Code {
        SourceSpan             span;
        InstanceTree::CodeOwner owner; // with the first instance
        uint32_t               unit     = 0;
        feedback::BodyKey      key;
        uint32_t               list = none; // of the group that counts its executions
        std::vector<const Ir*> irs;
    };
    std::vector<Code>                                          codes;
    std::map<std::pair<uint32_t, feedback::BodyKey>, uint32_t> code_of;
    const auto                                                 add = [&](const Ir& ir, const Code& code) {
        const auto [it, fresh] =
          code_of.try_emplace(std::pair(code.unit, code.key), static_cast<uint32_t>(codes.size()));
        if (fresh) {
            codes.push_back(code);
        }
        std::vector<const Ir*>& irs = codes[it->second].irs;
        irs.push_back(&ir);
        assert(ir.inst_count() == irs.front()->inst_count() && "the instances of a unit have the same code");
    };
    for (size_t k = 0; k < procs.size(); ++k) {
        const auto [list, same] = agreed.at(std::pair(unit[k], groups.ordinals[k]));
        add(procs[k].ir,
            { .span  = procs[k].span,
              .owner = tree.code_owner(tree.of_scope(procs[k].scope)),
              .unit  = unit[k],
              .key   = { feedback::BodyKey::Kind::Process, groups.ordinals[k] },
              .list  = same ? list : none });
    }
    ankerl::unordered_dense::map<uint32_t, uint32_t> functions; // of a unit without instances, so far
    for (uint32_t f = 0; f < mod.function_count(); ++f) {
        const Function& fn = mod.function(static_cast<FunctionId>(f));
        if (fn.is_dpi) {
            continue;
        }
        const InstanceTree::CodeOwner owner = tree.code_owner(fn);
        const uint32_t                home  = unit_of(owner);
        // Without instances, one body has each function, which goes by its place among those.
        const uint32_t ordinal =
          owner.instance != none ? tree.function_home(static_cast<FunctionId>(f)).ordinal : functions[home]++;
        add(fn.ir,
            { .span = fn.span, .owner = owner, .unit = home, .key = { feedback::BodyKey::Kind::Function, ordinal } });
    }

    std::vector<uint32_t>                             owner_of(units.size(), none); // by unit
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> list_slot;                    // by owner and list
    for (const Code& code : codes) {
        const Ir& ir = *code.irs.front();
        // The functions an instance calls can be its own, through a port or an upward name, and
        // only those of some may reach a $finish. The counters are those that all of them need.
        const auto ends = [&](Index i) {
            return queries.call_stops(ir, i).any() ||
                   (ir.tag(i) == Inst::Tag::Call &&
                    std::ranges::any_of(code.irs, [&](const Ir* of) { return queries.call_stops(*of, i).any(); }));
        };
        // Any instruction with an effect can lower to a branch on whether a store
        // changed what it wrote (service_after_write).
        const auto           hosts_gen = [&](Index i) { return !tag_info(ir.tag(i)).pure; };
        // A blocking write is tested where it runs; the instances of a unit are held alike.
        const auto may_drop = [&](Index i) {
            const std::optional<ResolvedWrite> w = mod.write_of(ir, i);
            return w && w->when == WriteWhen::Now && w->hold;
        };
        feedback::BodyLayout layout = feedback::layout_body(ir, ends, hosts_gen, may_drop, code.list != none);
        if (layout.sites.empty() && layout.reach.empty()) {
            continue;
        }
        uint32_t& o = owner_of[code.unit];
        if (o == none) {
            o = static_cast<uint32_t>(map_.owners.size());
            map_.owners.push_back({ .symbol = tree.code_symbol(code.owner) + ".fb" });
            code_owners_.push_back(code.owner);
        }
        feedback::Owner& owner = map_.owners[o];
        const Place      place{ .owner = o, .body = static_cast<uint32_t>(owner.bodies.size()) };
        feedback::Body&  body = owner.bodies.emplace_back();
        body.key              = code.key;
        body.where            = where(code.span);
        body.base             = owner.counters;
        body.site_where.reserve(layout.sites.size());
        for (const feedback::BranchSite& s : layout.sites) {
            body.site_where.push_back(where(SourceSpan{ ir.loc(s.inst), ir.end(s.inst) }));
        }
        owner.counters += static_cast<uint32_t>(layout.probes.size());
        if (code.list != none) {
            const auto [slot, first] = list_slot.try_emplace(std::pair(o, code.list), owner.counters);
            owner.counters += first ? 1 : 0;
            body.entry_from = slot->second;
        }
        body.layout = std::move(layout);
        for (const Ir* const of : code.irs) {
            places_.emplace(of, place);
        }
    }

    groups_.resize(groups.members.size());
    for (size_t g = 0; g < groups_.size(); ++g) {
        const uint32_t o = owner_of[unit[groups.members[g].front()]];
        if (!groups.in_turn[g] || o == none) {
            continue;
        }
        if (const auto slot = list_slot.find(std::pair(o, list_of[g])); slot != list_slot.end()) {
            groups_[g] = Counter{ .owner = o, .slot = slot->second };
        }
    }
}

FeedbackPlan::Counter FeedbackPlan::gen_site(const Place&                        place,
                                             Index                               inst,
                                             uint32_t                            ordinal,
                                             const std::function<std::string()>& where) {
    feedback::Owner& owner = map_.owners[place.owner];
    const auto [it, fresh] =
      gen_.try_emplace(std::tuple(place.owner, place.body, static_cast<uint32_t>(inst), ordinal), owner.counters);
    if (fresh) {
        feedback::Body& body = owner.bodies[place.body];
        body.gen.push_back(feedback::GenSite{ .inst = inst, .ordinal = ordinal, .slot = owner.counters++ });
        body.gen_where.push_back(where());
    }
    return { .owner = place.owner, .slot = it->second };
}

} // namespace clotho::ir
