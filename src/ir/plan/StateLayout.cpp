#include "ir/plan/StateLayout.h"

#include <algorithm>
#include <cassert>
#include <functional>
#include <map>
#include <numeric>
#include <string_view>
#include <utility>

#include "ir/TypeModel.h"

namespace clotho::ir {

StateLayout::StateLayout(const Module&                        mod,
                         const InstanceTree&                  tree,
                         StorageLayout&                       storage,
                         DesignQueries&                       queries,
                         std::span<const std::array<bool, 3>> vif_wait,
                         std::span<const uint8_t>             unneeded)
  : region_of_(tree.size())
  , places_(mod.signals().size()) {
    // What a region depends on in each of its signals.
    struct Part {
        Ref                 type;
        uint32_t            flags; // how many
        std::array<bool, 3> wait;
        bool                handle; // reaches a class handle
    };
    const auto part_of = [&](Signal sig) {
        const Ref  type   = mod.signal(sig).type;
        const bool handle = queries.reaches_class_handle(type);
        const bool container =
          handle && types::any_leaf(mod.pool, type, [&](Ref leaf) { return queries.is_gc_container(leaf); });
        const uint64_t flags =
          container ? (storage.extent(type).bytes + (1u << kGcFlagShift) - 1) >> kGcFlagShift : 0;
        return Part{ type, static_cast<uint32_t>(flags), vif_wait[static_cast<uint32_t>(sig)], handle };
    };

    // Lays out a region of `parts`, whose signals have their fields in the order `order` gives.
    // `places` says which are stored, and gets the rest.
    const auto lay_out = [&](std::span<const Part> parts, std::span<const uint32_t> order, std::vector<Place>& places) {
        StateRegion region;
        for (const uint32_t k : order) {
            if (places[k].stored) {
                places[k].field = region.fields.add(storage.extent(parts[k].type));
                region.types.push_back(parts[k].type);
            }
        }
        for (size_t k = 0; k < parts.size(); ++k) {
            for (uint32_t e = 0; e < 3; ++e) {
                if (parts[k].wait[e]) {
                    places[k].heads[e] = region.fields.add(kEventObjectExtent);
                    ++region.heads;
                }
            }
        }
        if (std::ranges::any_of(parts, &Part::handle)) {
            const uint64_t end = region.fields.end();
            assert(end != 0 && end < UINT32_MAX / 2 && "a region that holds a handle has a field, and less than 2 GiB");
            region.cards = region.fields.add({ ((end - 1) >> kGcCardShift) + 1, 1 });
        }
        uint32_t flags = 0;
        for (size_t k = 0; k < parts.size(); ++k) {
            if (parts[k].flags != 0) {
                places[k].flag = flags;
                flags += parts[k].flags;
            }
        }
        if (flags != 0) {
            assert(region.cards != none && "a container of handles reaches a handle");
            region.flags = region.fields.add({ flags, 1 });
        }
        uint32_t next = region.fields.size();
        for (Place& place : places) {
            if (!place.stored) {
                place.field = next++;
            }
        }
        return region;
    };

    // The instances of a region: `parts` and `places` go by a signal's position in the unit.
    struct Group {
        uint32_t             instance;
        std::vector<Part>    parts;
        std::vector<uint8_t> unneeded; // by all of them
    };
    std::vector<Group>                                                   groups;
    std::map<std::pair<std::string_view, std::vector<uint32_t>>, uint32_t> known;

    // The instances one type of handle can name are one group, whatever each of them holds: a
    // region has a signal's position for every member of the type (Module::vif_members), and an
    // instance without the member leaves its field unused.
    constexpr uint32_t    none_of_these = ~0u;
    std::vector<uint32_t> handle_type; // by instance; empty without virtual interfaces
    std::vector<uint32_t> column;      // by signal, among the members of its instance's type
    if (!mod.vif_scopes.empty()) {
        handle_type.assign(tree.size(), none_of_these);
        for (const VifScope& v : mod.vif_scopes) {
            if (const uint32_t a = tree.of_scope(v.scope); a != InstanceTree::none) {
                handle_type[a] = v.type;
            }
        }
        column.assign(mod.signals().size(), none_of_these);
        std::map<uint32_t, uint32_t> columns; // by type
        // A member's columns by shape: what the compiler numbers within an instance can give
        // one name to storage of two shapes.
        std::vector<std::pair<uint32_t, uint32_t>> shapes;
        for (const std::vector<Signal>& member : mod.vif_members) {
            uint32_t& next = columns[handle_type[tree.owner(member.front())]];
            shapes.clear();
            for (const Signal sig : member) {
                const uint32_t shape = storage.shape(mod.signal(sig).type);
                auto           it    = std::ranges::find(shapes, shape, &std::pair<uint32_t, uint32_t>::first);
                if (it == shapes.end()) {
                    it = shapes.insert(shapes.end(), { shape, next++ });
                }
                column[static_cast<uint32_t>(sig)] = it->second;
            }
        }
    }
    const auto named_by_handle = [&](uint32_t a) { return !handle_type.empty() && handle_type[a] != none_of_these; };
    std::map<uint32_t, uint32_t> of_type; // the group of each type of handle

    for (const uint32_t a : tree.bottom_up()) {
        const std::span<const Signal> signals = tree[a].signals;
        if (named_by_handle(a)) {
            const auto [it, fresh] = of_type.try_emplace(handle_type[a], static_cast<uint32_t>(groups.size()));
            if (fresh) {
                groups.push_back({ a, {}, {} });
            }
            region_of_[a] = it->second;
            Group& group  = groups[it->second];
            for (const Signal sig : signals) {
                const uint32_t k = column[static_cast<uint32_t>(sig)];
                assert(k != none_of_these && "a signal of an instance a handle can name is a member");
                if (k >= group.parts.size()) {
                    group.parts.resize(k + 1, Part{ Ref::Invalid, 0, {}, false });
                    group.unneeded.resize(k + 1, 1);
                }
                const Part p   = part_of(sig);
                Part&      all = group.parts[k];
                if (all.type == Ref::Invalid) {
                    all = p;
                } else {
                    assert(storage.shape(all.type) == storage.shape(p.type) && "a member is stored alike");
                    for (uint32_t e = 0; e < 3; ++e) {
                        all.wait[e] = all.wait[e] || p.wait[e];
                    }
                    all.flags  = std::max(all.flags, p.flags);
                    all.handle = all.handle || p.handle;
                }
                if (unneeded[static_cast<uint32_t>(sig)] == 0) {
                    group.unneeded[k] = 0;
                }
            }
            continue;
        }
        std::vector<Part>             parts;
        std::vector<uint32_t>         key;
        parts.reserve(signals.size());
        key.reserve(3 * signals.size());
        for (const Signal sig : signals) {
            const Part& p = parts.emplace_back(part_of(sig));
            key.push_back(storage.shape(p.type));
            key.push_back(p.flags);
            key.push_back((p.wait[0] ? 1u : 0u) | (p.wait[1] ? 2u : 0u) | (p.wait[2] ? 4u : 0u) | (p.handle ? 8u : 0u));
        }
        const auto [it, fresh] =
          known.try_emplace({ tree[a].decl.def_name, std::move(key) }, static_cast<uint32_t>(groups.size()));
        if (fresh) {
            groups.push_back({ a, std::move(parts), std::vector<uint8_t>(signals.size(), 1) });
        }
        region_of_[a] = it->second;
        for (size_t k = 0; k < signals.size(); ++k) {
            if (unneeded[static_cast<uint32_t>(signals[k])] == 0) {
                groups[it->second].unneeded[k] = 0;
            }
        }
    }

    std::vector<uint32_t>           order;
    std::vector<std::vector<Place>> places(groups.size());
    for (size_t g = 0; g < groups.size(); ++g) {
        const Group& group = groups[g];
        places[g].resize(group.parts.size());
        for (size_t k = 0; k < group.parts.size(); ++k) {
            places[g][k].stored = group.unneeded[k] == 0 || group.parts[k].handle;
        }
        // An extent is a multiple of its alignment, so this leaves no padding between signals.
        order.resize(group.parts.size());
        std::iota(order.begin(), order.end(), 0u);
        std::ranges::stable_sort(
          order, std::greater{}, [&](uint32_t k) { return storage.extent(group.parts[k].type).align; });
        regions_.push_back(lay_out(group.parts, order, places[g]));
        regions_.back().instance = group.instance;
    }
    for (uint32_t a = 0; a < tree.size(); ++a) {
        const bool named = named_by_handle(a);
        for (size_t k = 0; k < tree[a].signals.size(); ++k) {
            const auto s = static_cast<uint32_t>(tree[a].signals[k]);
            places_[s]   = places[region_of_[a]][named ? column[s] : k];
        }
    }

    std::vector<Part>   parts;
    std::vector<Signal> of_none;
    for (uint32_t s = 0; s < places_.size(); ++s) {
        if (tree.owner(Signal{ s }) == InstanceTree::none) {
            of_none.push_back(Signal{ s });
            parts.push_back(part_of(Signal{ s }));
        }
    }
    order.resize(parts.size());
    std::iota(order.begin(), order.end(), 0u);
    std::vector<Place> of_root(parts.size());
    root_ = lay_out(parts, order, of_root);
    for (size_t k = 0; k < of_none.size(); ++k) {
        places_[static_cast<uint32_t>(of_none[k])] = of_root[k];
    }
}

} // namespace clotho::ir
