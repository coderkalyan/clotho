#include "ir/plan/NbaPlan.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <utility>

#include "ir/TypeModel.h"

namespace clotho::ir {

namespace {

// The signal a nonblocking target lies in; through a handle, the one that stands for the member.
std::optional<Signal> target_signal(const Ir& body, Index lv) {
    const Index root = lvalue_root(body, lv).root;
    if (body.tag(root) == Inst::Tag::IfaceSignal) {
        return body.extra_data<IfaceMember>(body.payload(root).op_extra.extra).signal.rep;
    }
    return body.tag(root) == Inst::Tag::Signal ? std::optional(body.payload(root).signal) : std::nullopt;
}

NbaLeaf join(const NbaLeaf& a, const NbaLeaf& b) {
    return { .route         = std::max(a.route, b.route),
             .partial       = a.partial || b.partial,
             .run_time_bits = a.run_time_bits || b.run_time_bits,
             .timed         = a.timed || b.timed,
             .timed_partial = a.timed_partial || b.timed_partial };
}

} // namespace

SelectShape select_shape(const Ir& body, Index lv) {
    SelectShape shape;
    for (Index base = select_base(body, lv); base != kNoIndex; base = select_base(body, lv)) {
        switch (body.tag(lv)) {
            case Inst::Tag::ElemSelect:
            case Inst::Tag::ArrSlice:
                shape.element = true;
                break;
            case Inst::Tag::BitSelect:
            case Inst::Tag::DynPartSelect:
                shape.partial       = true;
                shape.run_time_bits = true;
                break;
            case Inst::Tag::PartSelect:
                shape.partial = true;
                break;
            default:
                break;
        }
        lv = base;
    }
    return shape;
}

NbaPlan::NbaPlan(const Module& m, const DesignFacts& facts)
  : leaves_(m)
  , plan_(leaves_.size())
  , releasing_(m.signals().size(), false) {
    for (uint32_t s = 0; s < releasing_.size(); ++s) {
        const auto any = [](const std::array<bool, 3>& edges) { return edges[0] || edges[1] || edges[2]; };
        releasing_[s]  = any(facts.releases_update[s]) || any(facts.triggers_event[s]);
    }
    for (const Process& p : m.processes()) {
        scan(m, facts, p.ir);
    }
    for (uint32_t f = 0; f < m.function_count(); ++f) {
        scan(m, facts, m.function(static_cast<FunctionId>(f)).ir);
    }
    join_instances(m, facts);
}

void NbaPlan::scan(const Module& m, const DesignFacts& facts, const Ir& body) {
    for (size_t k = 0; k < body.inst_count(); ++k) {
        const auto i     = static_cast<Index>(k);
        const Inst::Tag tag   = body.tag(i);
        const bool      timed =
          tag == Inst::Tag::StoreNbDelay || tag == Inst::Tag::StoreNbEvent || tag == Inst::Tag::StoreInertialDelay;
        if (!timed && tag != Inst::Tag::StoreNb && tag != Inst::Tag::StoreNbGated) {
            continue;
        }
        const Index lv = tag == Inst::Tag::StoreNb ? body.payload(i).binary.l : body.payload(i).op_extra.op;
        const std::optional<Signal> sig = target_signal(body, lv);
        if (!sig) {
            continue; // the backend refuses it
        }
        const ZLeaves::Range range = leaves_.place(body, std::nullopt, lv);
        assert(range.count == 1 && "an assignment of a whole struct is one store for each leaf");
        const SelectShape shape = select_shape(body, lv);
        if (timed) {
            plan_[range.first] = join(plan_[range.first], { .timed = true, .timed_partial = shape.partial });
            continue;
        }
        const bool        bits  = types::storage_class(m.pool, place_type(m, nullptr, body, lv)) == types::StorageClass::Plane;
        // The elements of an array share a leaf, and so do the instances a handle can name.
        const bool one_address = !shape.element && !facts.vif_nba[static_cast<uint32_t>(*sig)];
        const bool ordered     = releases(*sig);
        NbaLeaf&   leaf        = plan_[range.first];
        leaf                   = join(leaf,
                                      { bits && one_address && !ordered ? NbaRoute::Shadow : NbaRoute::Record,
                                        shape.partial,
                                        shape.run_time_bits });
    }
}

// Instances that run one code, or that one handle can name, stage a leaf alike.
void NbaPlan::join_instances(const Module& m, const DesignFacts& facts) {
    for (const std::vector<Signal>& twins : facts.unit_twins) {
        const uint32_t count = leaves_.signal(twins.front()).count;
        for (uint32_t k = 0; k < count; ++k) {
            NbaLeaf all;
            for (const Signal sig : twins) {
                all = join(all, plan_[leaves_.signal(sig).first + k]);
            }
            for (const Signal sig : twins) {
                plan_[leaves_.signal(sig).first + k] = all;
            }
        }
    }
    if (std::ranges::none_of(facts.vif_nba, [](bool b) { return b; })) {
        return;
    }
    std::vector<std::vector<NbaLeaf>> marks(m.signals().size());
    const auto each_member = [&](const auto& visit) {
        for (uint32_t s = 0; s < marks.size(); ++s) {
            if (facts.vif_nba[s]) {
                visit(marks[s], std::span(plan_).subspan(leaves_.signal(Signal{ s }).first, leaves_.signal(Signal{ s }).count));
            }
        }
    };
    each_member([](std::vector<NbaLeaf>& mark, std::span<NbaLeaf> own) { mark.assign(own.begin(), own.end()); });
    spread_over_vif_members(m, marks, [](std::vector<NbaLeaf> a, const std::vector<NbaLeaf>& b) {
        a.resize(std::max(a.size(), b.size()));
        for (size_t k = 0; k < b.size(); ++k) {
            a[k] = join(a[k], b[k]);
        }
        return a;
    });
    each_member([](const std::vector<NbaLeaf>& mark, std::span<NbaLeaf> own) {
        // Storage the compiler numbers within an instance can give one member types with different
        // leaves. No code reaches both through one handle, so a leaf one of them lacks is no concern
        // of it, and a mask too many is harmless.
        std::copy_n(mark.begin(), own.size(), own.begin());
    });
}

uint32_t NbaPlan::leaf_of(const Ir& body, Index lv) const {
    const std::optional<Signal> sig = target_signal(body, lv);
    assert(sig && "a nonblocking target lies in a signal");
    return leaves_.place(body, std::nullopt, lv).first - leaves_.signal(*sig).first;
}

void NbaPlan::add_staging(Signal sig, std::vector<uint64_t>& key) const {
    uint64_t word = releases(sig) ? 1 : 0;
    uint32_t used = 1;
    for (const NbaLeaf& l : of(sig)) {
        if (used + 6 > 64) {
            key.push_back(std::exchange(word, 0));
            used = 0;
        }
        const uint64_t bits = static_cast<uint64_t>(l.route) | uint64_t{ l.partial } << 2 |
                              uint64_t{ l.run_time_bits } << 3 | uint64_t{ l.timed } << 4 |
                              uint64_t{ l.timed_partial } << 5;
        word |= bits << used;
        used += 6;
    }
    key.push_back(word);
}

bool NbaPlan::masks_timed_records(Signal sig) const {
    return std::ranges::any_of(of(sig), [](const NbaLeaf& l) { return l.partial || l.timed_partial; });
}

} // namespace clotho::ir
