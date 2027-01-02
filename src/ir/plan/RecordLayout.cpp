#include "ir/plan/RecordLayout.h"

#include <algorithm>
#include <map>
#include <numeric>
#include <utility>

#include "ir/FindRoot.h"

namespace clotho::ir {

FieldLayout PortLayout::fields() const {
    FieldLayout fields;
    for (const Cell cell : cells) {
        fields.add(cell_extent(cell));
    }
    return fields;
}

namespace {

// What the signals at one place of a region need, over all instances that have the region.
struct Needs {
    PortFacts           facts;
    std::array<bool, 3> vif{};
};

PortLayout lay_out(const Needs& needs) {
    const PortFacts& f = needs.facts;
    PortLayout       port;
    const auto       add = [&](Cell cell) {
        port.cells.push_back(cell);
        return static_cast<uint32_t>(port.cells.size() - 1);
    };
    if (f.uniform) {
        port.mask = add(Cell::Int32);
    }
    for (uint32_t e = 0; e < 3; ++e) {
        if (f.sta[e]) {
            port.sta[e] = add(Cell::Pointer);
        }
        if (f.dyn[e]) {
            port.dyn[e].base = add(Cell::Pointer);
            port.dyn[e].len  = add(Cell::Pointer);
            port.dyn[e].cap  = add(Cell::Int32);
        }
    }
    for (uint32_t k = 0; k < kIdFamilies; ++k) {
        if (f.id[k]) {
            port.id[k] = add(Cell::Int32);
        }
    }
    for (uint32_t e = 0; e < 3; ++e) {
        if (needs.vif[e]) {
            port.vif[e] = add(Cell::Pointer);
        }
    }
    if (f.dumped) {
        port.vcd = add(Cell::Int32);
    }
    if (f.card) {
        port.card = add(Cell::Pointer);
    }
    if (f.flag) {
        port.flag = add(Cell::Pointer);
    }
    if (f.shadow != 0) {
        port.shadow   = static_cast<uint32_t>(port.cells.size());
        port.n_shadow = f.shadow;
        port.cells.insert(port.cells.end(), f.shadow, Cell::Pointer);
    }
    return port;
}

} // namespace

PortPlan::PortPlan(const Module&              mod,
                   const InstanceTree&        tree,
                   const StateLayout&         state,
                   std::span<const PortFacts> facts,
                   bool                       dumps,
                   bool                       join_wake)
  : places_(facts.size())
  , of_region_(state.regions().size()) {
    const auto need = [&](Needs& n, Signal sig) {
        const PortFacts& f = facts[static_cast<uint32_t>(sig)];
        for (uint32_t e = 0; e < 3; ++e) {
            n.facts.sta[e] = n.facts.sta[e] || f.sta[e];
            n.facts.dyn[e] = n.facts.dyn[e] || f.dyn[e];
            n.vif[e]       = n.vif[e] || state.head(sig, e) != StateLayout::none;
        }
        for (uint32_t k = 0; k < kIdFamilies; ++k) {
            n.facts.id[k] = n.facts.id[k] || f.id[k];
        }
        n.facts.dumped = n.facts.dumped || f.dumped;
        n.facts.card   = n.facts.card || f.card;
        n.facts.flag   = n.facts.flag || f.flag;
        n.facts.shadow = std::max(n.facts.shadow, f.shadow);
        if (f.uniform) {
            // A wake mask, every list and bucket, every id, the dump index if the design
            // dumps, and an address for each field that can be staged (must and may, z,
            // dirty mask). For what the signal lacks, the record has a null, no_id, or the
            // empty list.
            n.facts.uniform = true;
            n.facts.sta.fill(true);
            n.facts.dyn.fill(true);
            n.facts.id.fill(true);
            n.facts.dumped  = n.facts.dumped || dumps;
            const bool four = mod.pool.layout(mod.signal(sig).type).domain == Domain::Four;
            n.facts.shadow  = std::max(n.facts.shadow, four ? 3u : 2u);
        }
    };
    // By StateLayout::field: code lowered for one instance of a region runs on the record of
    // another, so what any of them needs, all have.
    std::vector<std::vector<Needs>> needs(state.regions().size());
    for (uint32_t a = 0; a < tree.size(); ++a) {
        std::vector<Needs>& of_region = needs[state.region_of(a)];
        for (const Signal sig : tree[a].signals) {
            if (state.field(sig) >= of_region.size()) {
                of_region.resize(state.field(sig) + 1);
            }
            need(of_region[state.field(sig)], sig);
        }
    }

    std::vector<std::vector<Place>> places(needs.size());
    for (size_t r = 0; r < needs.size(); ++r) {
        for (const Needs& n : needs[r]) {
            PortLayout port = lay_out(n);
            if (port.cells.empty()) {
                places[r].push_back({});
                continue;
            }
            port.index  = static_cast<uint32_t>(layouts_.size());
            port.extent = port.fields().extent();
            places[r].push_back({ port.index, static_cast<uint32_t>(of_region_[r].size()) });
            of_region_[r].push_back(port.index);
            layouts_.push_back(std::move(port));
        }
    }
    for (uint32_t a = 0; a < tree.size(); ++a) {
        for (const Signal sig : tree[a].signals) {
            places_[static_cast<uint32_t>(sig)] = places[state.region_of(a)][state.field(sig)];
        }
    }
    // A signal of no instance has no record to hold a port: only one that a handle reaches
    // needs one.
    for (uint32_t k = 0; k < facts.size(); ++k) {
        const Signal sig{ k };
        if (!facts[k].uniform || tree.owner(sig) != InstanceTree::none) {
            continue;
        }
        Needs n;
        need(n, sig);
        PortLayout port = lay_out(n);
        port.index      = static_cast<uint32_t>(layouts_.size());
        port.extent     = port.fields().extent();
        places_[k]      = { port.index, none };
        layouts_.push_back(std::move(port));
    }
    if (join_wake) {
        join_wake_bits(mod, tree, facts);
    }
}

// Code that stores to a port is shared two ways: the instances of the port's own unit share
// their code, and the instances of a unit that imports the signal share theirs, reaching whatever
// signal binding k names in each through the record. The layout of a parent's signal is per
// position in the parent, so two instances of one child can be bound to signals of different
// layouts, and code lowered for the first must be right for the second. So the bits are joined
// over every signal of the layout, and then over every layout that one import of a unit names in
// any instance.
void PortPlan::join_wake_bits(const Module& mod, const InstanceTree& tree, std::span<const PortFacts> facts) {
    std::vector<uint8_t> seen(layouts_.size(), 0);
    for (uint32_t s = 0; s < mod.signals().size(); ++s) {
        if (places_[s].layout == none || layouts_[places_[s].layout].mask == no_port_elem) {
            continue;
        }
        PortLayout& port = layouts_[places_[s].layout];
        if (seen[port.index] == 0) {
            seen[port.index] = 1;
            port.need        = 0;
            port.all         = ~0u;
        }
        port.need |= facts[s].wake;
        port.all &= facts[s].wake;
    }

    std::vector<uint32_t> root(layouts_.size());
    std::iota(root.begin(), root.end(), 0u);
    const auto find = [&](uint32_t p) { return find_root(root, p); };
    // Of each unit, the layout that import k names in the first instance seen.
    ankerl::unordered_dense::map<uint32_t, std::vector<uint32_t>> first;
    for (uint32_t a = 0; a < tree.size(); ++a) {
        if (tree[a].decl.unit == InstanceScope::no_unit) {
            continue;
        }
        std::vector<uint32_t>& at = first[tree[a].decl.unit];
        if (at.size() < tree[a].externs.size()) {
            at.resize(tree[a].externs.size(), none);
        }
        for (uint32_t k = 0; k < tree[a].externs.size(); ++k) {
            const uint32_t p = places_[static_cast<uint32_t>(tree[a].externs[k])].layout;
            if (p == none || layouts_[p].mask == no_port_elem) {
                continue;
            }
            if (at[k] == none) {
                at[k] = p;
            } else {
                root[find(p)] = find(at[k]);
            }
        }
    }
    // The code of an access through a handle is shared by whatever the member is in each
    // instance.
    for (const VifSlot& slot : mod.vif_slots) {
        uint32_t with = none;
        for (const VifSlot::Target& t : slot.targets) {
            const uint32_t p = places_[static_cast<uint32_t>(t.signal)].layout;
            if (p == none || layouts_[p].mask == no_port_elem) {
                continue;
            }
            if (with == none) {
                with = p;
            } else {
                root[find(p)] = find(with);
            }
        }
    }
    std::vector<uint32_t> need(layouts_.size(), 0);
    std::vector<uint32_t> all(layouts_.size(), ~0u);
    for (const PortLayout& port : layouts_) {
        need[find(port.index)] |= port.need;
        all[find(port.index)] &= port.all;
    }
    for (PortLayout& port : layouts_) {
        port.need = need[find(port.index)];
        port.all  = all[find(port.index)];
    }
}

RecordLayout::RecordLayout(uint32_t                  instance,
                           const Counts&             counts,
                           std::span<const uint32_t> ports,
                           const PortPlan&           plan)
  : instance_(instance)
  , counts_(counts)
  , ports_(ports) {
    assert(ports_.size() == count(RecordPart::Port) && "a layout for each port");
    for (size_t p = 0; p < kRecordParts; ++p) {
        first_[p]                      = fields_.size();
        const std::optional<Cell> cell = cell_of(static_cast<RecordPart>(p));
        for (uint32_t k = 0; k < counts_[p]; ++k) {
            fields_.add(cell.has_value() ? cell_extent(*cell) : plan.layouts()[ports_[k]].extent);
        }
    }
}

RecordPlan::RecordPlan(const InstanceTree&       tree,
                       const StateLayout&        state,
                       const PortPlan&           ports,
                       std::span<const uint32_t> owned,
                       std::span<const uint32_t> methods,
                       std::span<const uint32_t> members,
                       const Uses&               uses) {
    // Instances of a region have as many processes unless one of them degenerated. Code is
    // shared between them either way.
    std::vector<uint32_t> processes(state.regions().size(), 0);
    for (uint32_t a = 0; a < tree.size(); ++a) {
        processes[state.region_of(a)] = std::max(processes[state.region_of(a)], owned[a]);
    }
    // By unit as well: two units can lay their signals out alike, as one definition with
    // different parameters, and import different things.
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> known;
    of_.reserve(tree.size());
    for (uint32_t a = 0; a < tree.size(); ++a) {
        const Instance&      inst   = tree[a];
        const uint32_t       region = state.region_of(a);
        RecordLayout::Counts counts{};
        const auto           set = [&](RecordPart part, size_t n) {
            counts[static_cast<size_t>(part)] = static_cast<uint32_t>(n);
        };
        set(RecordPart::FirstDump, 1);
        set(RecordPart::Shadow, 1);
        set(RecordPart::State, 1);
        set(RecordPart::Block, processes[region]);
        set(RecordPart::WakeBase, 1);
        set(RecordPart::Port, ports.of_region(region).size());
        // The instances a handle can name share a region, so what leads up to here is at
        // one place in each of their records, whatever their units import.
        set(RecordPart::IfaceMethod, methods[a]);
        set(RecordPart::MemberBind, kBindFields * members[a]);
        set(RecordPart::Bind, kBindFields * inst.externs.size());
        set(RecordPart::FunctionRecord, inst.decl.fn_externs.size());
        set(RecordPart::Name, 1);
        set(RecordPart::DeferGeneration, uses.defer ? processes[region] : 0);
        set(RecordPart::ProcessIndex, uses.processes ? processes[region] : 0);
        set(RecordPart::Program, uses.program ? 1 : 0);
        set(RecordPart::Disable, inst.decl.disable_locals.size());
        set(RecordPart::Cover, inst.decl.cover_locals.size());
        set(RecordPart::SubroutineBlock, inst.decl.fn_locals.size());
        set(RecordPart::Expect, inst.expects.size());
        set(RecordPart::DpiScope, inst.dpi_context_imports.size());
        const auto [it, fresh] =
          known.try_emplace({ region, inst.decl.unit }, static_cast<uint32_t>(layouts_.size()));
        if (fresh) {
            layouts_.emplace_back(a, counts, ports.of_region(region), ports);
        }
        assert(layouts_[it->second].counts() == counts && "instances of one unit lay their records out alike");
        of_.push_back(it->second);
    }
}

} // namespace clotho::ir
