#include "ir/CallGraph.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <numeric>
#include <optional>
#include <ranges>

#include <ankerl/unordered_dense.h>

#include "ir/Ir.h"

namespace clotho::ir {

namespace {

// The bodies a virtual call can dispatch to. Slot numbers are per inheritance hierarchy and
// interface method indices are per interface, so the receiver's static class selects the
// descriptors that count. No object is of an abstract class (LRM 8.21), so its table is
// never dispatched through.
class Dispatch {
public:
    explicit Dispatch(const Module& mod)
      : mod_(mod) {
        // A class interned by several tops has several Refs and one type id.
        for (const ClassDesc& desc : mod.class_descs()) {
            type_ids_.emplace(static_cast<uint32_t>(desc.class_ref), desc.type_id);
        }
        for (const ClassDesc& desc : mod.class_descs()) {
            if (desc.is_abstract) {
                continue;
            }
            // LRM 8.13. A class is dispatched to through itself and every base.
            for (Ref k = desc.class_ref; k != Ref::Invalid; k = std::get<Type>(mod.pool.get(k)).element) {
                if (const std::optional<uint32_t> id = type_id(k)) {
                    classes_[*id].push_back(&desc.slots);
                }
            }
            for (const IfaceTable& t : desc.ifaces) {
                ifaces_[t.table_id].push_back(&t.methods);
            }
        }
    }

    // Names what `vci` dispatches on: two calls with one key can run the same bodies.
    // Nullopt for a class with no descriptor, which a failed lowering leaves behind.
    std::optional<uint64_t> key(const VirtualCallInfo& vci) const {
        if (vci.via_handle()) {
            return uint64_t{ 1 } << 62 | vci.slot;
        }
        if (vci.iface_index == kAnyClass) {
            return uint64_t{ 1 } << 61 | vci.slot;
        }
        const std::optional<uint32_t> id = receiver(vci);
        if (!id) {
            return std::nullopt;
        }
        return uint64_t{ vci.via_iface() } << 63 | uint64_t{ *id } << 32 | position(vci);
    }

    // Appends each body once.
    void targets(const VirtualCallInfo& vci, std::vector<FunctionId>& out) const {
        const size_t first = out.size();
        if (vci.via_handle()) {
            const std::vector<FunctionId>& instances = mod_.vif_methods[vci.slot];
            out.insert(out.end(), instances.begin(), instances.end());
        } else {
            override_targets(vci, out);
        }
        const auto begin = out.begin() + static_cast<std::ptrdiff_t>(first);
        std::sort(begin, out.end());
        out.erase(std::unique(begin, out.end()), out.end());
    }

private:
    // The entry of `vci` in the table of each class its receiver can be.
    void override_targets(const VirtualCallInfo& vci, std::vector<FunctionId>& out) const {
        if (vci.iface_index == kAnyClass) {
            for (const ClassDesc& desc : mod_.class_descs()) {
                if (!desc.is_abstract && vci.slot < desc.slots.size()) {
                    out.push_back(desc.slots[vci.slot]);
                }
            }
            return;
        }
        const std::optional<uint32_t> id = receiver(vci);
        if (!id) {
            return;
        }
        const Tables& tables = vci.via_iface() ? ifaces_ : classes_;
        if (const auto it = tables.find(*id); it != tables.end()) {
            const uint32_t slot = position(vci);
            for (const std::vector<FunctionId>* table : it->second) {
                if (slot < table->size()) {
                    out.push_back((*table)[slot]);
                }
            }
        }
    }

    // The key of the receiver's static class in classes_, or in ifaces_.
    std::optional<uint32_t> receiver(const VirtualCallInfo& vci) const {
        if (!vci.via_iface()) {
            return type_id(vci.class_ref);
        }
        const Module::IfaceClass* const iface = mod_.iface_class(vci.class_ref);
        return iface == nullptr ? std::nullopt : std::optional{ iface->table_id };
    }

    // Of the body in the tables of the receiver's static class.
    static uint32_t position(const VirtualCallInfo& vci) {
        return vci.via_iface() ? vci.iface_index : vci.slot;
    }

    std::optional<uint32_t> type_id(Ref class_ref) const {
        const auto it = type_ids_.find(static_cast<uint32_t>(class_ref));
        assert((it != type_ids_.end() || mod_.incomplete()) && "every class has a descriptor");
        return it == type_ids_.end() ? std::nullopt : std::optional{ it->second };
    }

    const Module&                                    mod_;
    ankerl::unordered_dense::map<uint32_t, uint32_t> type_ids_;
    // The method tables of the classes a receiver can be of, by the type id of its static class
    // or, for an interface class, IfaceClass::table_id.
    using Tables = ankerl::unordered_dense::map<uint32_t, std::vector<const std::vector<FunctionId>*>>;
    Tables classes_;
    Tables ifaces_;
};

} // namespace

std::optional<Stop> stop_of(const Ir& ir, Index i) {
    switch (ir.tag(i)) {
        case Inst::Tag::Finish:
            return Stop::Run;
        case Inst::Tag::ProgramExit:
            return Stop::Thread;
        case Inst::Tag::DisableRemote:
            return Stop::Block;
        case Inst::Tag::ProcCtl: {
            const ProcOp op = ir.extra_data<ProcCtlInfo>(ir.payload(i).extra).op;
            if (op == ProcOp::Kill) {
                return Stop::Thread;
            }
            if (op == ProcOp::Suspend) {
                return Stop::Suspend;
            }
            return std::nullopt;
        }
        default:
            return std::nullopt;
    }
}

CallGraph::CallGraph(const Module& mod)
  : mod_(mod) {
    const Dispatch dispatch{ mod };
    // Per dispatch key, the set of the calls that share it.
    ankerl::unordered_dense::map<uint64_t, uint32_t> dispatched;

    // A set of the targets appended since `first`.
    const auto close_set = [this](size_t first) {
        for (size_t k = first; k < targets_.size(); ++k) {
            assert(static_cast<size_t>(targets_[k]) < mod_.function_count() && "a call edge names a function");
        }
        assert(targets_.size() <= std::numeric_limits<uint32_t>::max() && "target offsets are 32 bits");
        sets_.push_back({ static_cast<uint32_t>(first), static_cast<uint32_t>(targets_.size() - first) });
        return static_cast<uint32_t>(sets_.size() - 1);
    };
    // The set of the one body a call names, shared by every site that names it.
    constexpr uint32_t    kNoSet = UINT32_MAX;
    std::vector<uint32_t> single(mod.function_count(), kNoSet);
    const auto            set_of = [&](FunctionId to) {
        assert(static_cast<size_t>(to) < single.size() && "a call edge names a function");
        uint32_t& set = single[static_cast<size_t>(to)];
        if (set == kNoSet) {
            targets_.push_back(to);
            set = close_set(targets_.size() - 1);
        }
        return set;
    };
    const auto scan = [&](const Ir& ir) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto           i   = static_cast<Index>(k);
            const Inst::Payload& p   = ir.payload(i);
            const auto add = [&](uint32_t set, EdgeKind kind) { sites_.push_back({ i, ir.loc(i), set, kind }); };
            switch (ir.tag(i)) {
                case Inst::Tag::Call:
                    add(set_of(ir.extra_data<CallInfo>(p.extra).func), EdgeKind::Direct);
                    break;
                case Inst::Tag::TaskCall:
                    add(set_of(ir.extra_data<TaskCallInfo>(p.extra).func), EdgeKind::Direct);
                    break;
                case Inst::Tag::CallVirtual:
                case Inst::Tag::TaskCallVirtual: {
                    const auto vci = ir.extra_data<VirtualCallInfo>(p.extra);
                    add(set_of(vci.func), EdgeKind::VirtualHead);
                    // Through a handle, the bodies are those of the instances, all known:
                    // followed as a direct call is.
                    const EdgeKind                kind  = vci.via_handle() ? EdgeKind::Direct : EdgeKind::VirtualAll;
                    const std::optional<uint64_t> key   = dispatch.key(vci);
                    const auto                    known = key ? dispatched.find(*key) : dispatched.end();
                    if (known != dispatched.end()) {
                        add(known->second, kind);
                        break;
                    }
                    const size_t first = targets_.size();
                    dispatch.targets(vci, targets_);
                    const uint32_t set = close_set(first);
                    if (key) {
                        dispatched.emplace(*key, set);
                    }
                    add(set, kind);
                    break;
                }
                case Inst::Tag::Fork:
                    // ForkInfo::children holds FunctionIds as raw u32s, one per child body.
                    for (const Index kid : ir.region(ir.extra_data<ForkInfo>(p.extra).children)) {
                        add(set_of(static_cast<FunctionId>(kid)), EdgeKind::ForkChild);
                    }
                    break;
                case Inst::Tag::StrobePend:
                    add(set_of(ir.extra_data<StrobePendInfo>(p.extra).func), EdgeKind::Strobe);
                    break;
                case Inst::Tag::ReactivePend:
                    add(set_of(ir.extra_data<StrobePendInfo>(p.extra).func), EdgeKind::Reactive);
                    break;
                case Inst::Tag::MonitorSet:
                    add(set_of(ir.extra_data<StrobePendInfo>(p.extra).func), EdgeKind::Monitor);
                    break;
                default:
                    break;
            }
        }
    };
    const auto end_body = [this] {
        assert(sites_.size() <= std::numeric_limits<uint32_t>::max() && "site offsets are 32 bits");
        first_.push_back(static_cast<uint32_t>(sites_.size()));
    };

    const size_t nfn = mod.function_count();
    first_.reserve(nfn + mod.processes().size() + 1);
    first_.push_back(0);
    // Every export, which the C code of any import can call.
    uint32_t exports = kNoSet;
    if (!mod.dpi_exports.empty() && std::ranges::any_of(std::views::iota(size_t{ 0 }, nfn), [&](size_t f) {
            return mod.function(static_cast<FunctionId>(f)).is_dpi;
        })) {
        const size_t first = targets_.size();
        for (const DpiExport& ex : mod.dpi_exports) {
            targets_.push_back(ex.func);
        }
        exports = close_set(first);
    }
    for (size_t f = 0; f < nfn; ++f) {
        const Function& fn = mod.function(static_cast<FunctionId>(f));
        scan(fn.ir);
        if (fn.is_dpi && exports != kNoSet) {
            sites_.push_back({ kNoIndex, SourceLoc{ 0 }, exports, EdgeKind::DpiExport });
        }
        end_body();
    }
    for (const Process& p : mod.processes()) {
        scan(p.ir);
        end_body();
    }
    build_reverse();
}

void CallGraph::build_reverse() {
    const size_t nfn = mod_.function_count();
    // Files what `each` yields, as (key, value) pairs, in two passes over it.
    const auto group = [](auto& out, size_t keys, const auto& each) {
        out.first.assign(keys + 1, 0);
        each([&](size_t key, const auto&) { ++out.first[key + 1]; });
        std::partial_sum(out.first.begin(), out.first.end(), out.first.begin());
        out.values.resize(out.first.back());
        std::vector<uint32_t> at(out.first.begin(), out.first.end() - 1);
        each([&](size_t key, const auto& value) { out.values[at[key]++] = value; });
    };
    group(callers_, sets_.size(), [&](const auto& file) {
        for (size_t f = 0; f < nfn; ++f) {
            for (const CallSite& site : body_sites(f)) {
                file(site.set, Caller{ static_cast<uint32_t>(f), site.kind });
            }
        }
    });
    group(member_of_, nfn, [&](const auto& file) {
        for (uint32_t s = 0; s < sets_.size(); ++s) {
            for (uint32_t k = 0; k < sets_[s].count; ++k) {
                file(static_cast<size_t>(targets_[sets_[s].first + k]), s);
            }
        }
    });
}

size_t CallGraph::body_of(const Process& p) const {
    const auto k = static_cast<size_t>(&p - mod_.processes().data());
    assert(k < mod_.processes().size() && "the process belongs to this module");
    return mod_.function_count() + k;
}

std::span<const CallSite> CallGraph::body_sites(size_t body) const {
    assert(body + 1 < first_.size() && "a body of this module");
    return std::span{ sites_ }.subspan(first_[body], first_[body + 1] - first_[body]);
}

std::span<const CallSite> CallGraph::sites(FunctionId from) const {
    assert(static_cast<size_t>(from) < mod_.function_count() && "a function of this module");
    return body_sites(static_cast<size_t>(from));
}

std::span<const CallSite> CallGraph::sites(const Process& from) const {
    return body_sites(body_of(from));
}

std::span<const FunctionId> CallGraph::targets(const CallSite& site) const {
    const Set s = sets_[site.set];
    return std::span{ targets_ }.subspan(s.first, s.count);
}

void CallGraph::append(size_t body, EdgeKind mask, std::vector<FunctionId>& out) const {
    for (const CallSite& site : body_sites(body)) {
        if (intersects(site.kind, mask)) {
            const std::span<const FunctionId> to = targets(site);
            out.insert(out.end(), to.begin(), to.end());
        }
    }
}

void CallGraph::callees(FunctionId from, EdgeKind mask, std::vector<FunctionId>& out) const {
    assert(static_cast<size_t>(from) < mod_.function_count() && "a function of this module");
    append(static_cast<size_t>(from), mask, out);
}

void CallGraph::callees(const Process& from, EdgeKind mask, std::vector<FunctionId>& out) const {
    append(body_of(from), mask, out);
}

std::vector<bool> CallGraph::reach(std::vector<FunctionId> seeds, EdgeKind mask) const {
    std::vector<bool> seen(mod_.function_count(), false);
    std::vector<bool> expanded(sets_.size(), false);
    while (!seeds.empty()) {
        const auto f = static_cast<size_t>(seeds.back());
        seeds.pop_back();
        if (seen[f]) {
            continue;
        }
        seen[f] = true;
        for (const CallSite& site : body_sites(f)) {
            if (intersects(site.kind, mask) && !expanded[site.set]) {
                expanded[site.set]                   = true;
                const std::span<const FunctionId> to = targets(site);
                seeds.insert(seeds.end(), to.begin(), to.end());
            }
        }
    }
    return seen;
}

BodyWalk::BodyWalk(const CallGraph& calls, EdgeKind mask)
  : calls_(calls)
  , mask_(mask)
  , expanded_(calls.set_count(), 0) {}

void BodyWalk::follow(std::span<const CallSite> sites) {
    for (const CallSite& site : sites) {
        if (!intersects(site.kind, mask_) || expanded_[site.set] == walk_) {
            continue;
        }
        expanded_[site.set] = walk_;
        for (const FunctionId f : calls_.targets(site)) {
            const auto i = static_cast<size_t>(f);
            if (i >= seen_.size()) {
                seen_.resize(i + 1, 0);
            }
            if (seen_[i] != walk_) {
                seen_[i] = walk_;
                pending_.push_back(f);
            }
        }
    }
}

void BodyWalk::from(std::span<const CallSite> root, const std::function<bool(FunctionId)>& visit) {
    ++walk_;
    pending_.clear();
    follow(root);
    while (!pending_.empty()) {
        const FunctionId f = pending_.back();
        pending_.pop_back();
        if (!visit(f)) {
            return;
        }
        follow(calls_.sites(f));
    }
}

std::vector<bool> CallGraph::reached_by(std::span<const FunctionId> seeds, EdgeKind mask) const {
    const std::vector<FunctionId> found = reaching(seeds, mask);
    std::vector<bool>             seen(found.size());
    for (size_t f = 0; f < found.size(); ++f) {
        seen[f] = found[f] != kNoFunction;
    }
    return seen;
}

std::vector<FunctionId> CallGraph::reaching(std::span<const FunctionId> seeds, EdgeKind mask) const {
    const size_t            nfn = mod_.function_count();
    std::vector<bool>       expanded(sets_.size(), false);
    std::vector<FunctionId> found(nfn, kNoFunction);
    std::vector<uint32_t>   work;
    const auto              visit = [&](uint32_t f, FunctionId seed) {
        if (found[f] == kNoFunction) {
            found[f] = seed;
            work.push_back(f);
        }
    };
    for (const FunctionId s : seeds) {
        visit(static_cast<uint32_t>(s), s);
    }
    while (!work.empty()) {
        const uint32_t f = work.back();
        work.pop_back();
        for (const uint32_t s : member_of_.at(f)) {
            if (!expanded[s]) {
                expanded[s] = true;
                for (const Caller& caller : callers_.at(s)) {
                    if (intersects(caller.kind, mask)) {
                        visit(caller.function, found[f]);
                    }
                }
            }
        }
    }
    return found;
}

} // namespace clotho::ir
