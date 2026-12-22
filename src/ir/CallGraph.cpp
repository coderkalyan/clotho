#include "ir/CallGraph.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <optional>

#include <ankerl/unordered_dense.h>

#include "ir/Ir.h"

namespace clotho::ir {

namespace {

// The bodies a virtual call can dispatch to. Slot numbers are per inheritance hierarchy and
// interface method indices are per method name, so the receiver's static class selects the
// descriptors that count.
class Dispatch {
public:
    explicit Dispatch(const Module& mod)
      : mod_(mod) {
        // A class interned by several tops has several Refs and one type id.
        for (const ClassDesc& desc : mod.class_descs()) {
            type_ids_.emplace(static_cast<uint32_t>(desc.class_ref), desc.type_id);
        }
        for (const ClassDesc& desc : mod.class_descs()) {
            // LRM 8.13. A class is dispatched to through itself and every base.
            for (Ref k = desc.class_ref; k != Ref::Invalid; k = std::get<Type>(mod.pool.get(k)).element) {
                subclasses_[type_id(k)].push_back(&desc);
            }
            for (const uint32_t id : desc.iface_ids) {
                implementers_[id].push_back(&desc);
            }
        }
    }

    // Appends each body once.
    void targets(const VirtualCallInfo& vci, std::vector<FunctionId>& out) const {
        const size_t first = out.size();
        if (vci.iface_index != kNoIface) {
            // LRM 8.26.
            const std::optional<uint32_t> id = mod_.iface_type_id(vci.class_ref);
            assert(id.has_value() && "an interface dispatch names an interface class");
            if (const auto it = implementers_.find(*id); it != implementers_.end()) {
                for (const ClassDesc* desc : it->second) {
                    if (vci.iface_index < desc->iface_slots.size()) {
                        out.push_back(desc->iface_slots[vci.iface_index]);
                    }
                }
            }
        } else if (const auto it = subclasses_.find(type_id(vci.class_ref)); it != subclasses_.end()) {
            for (const ClassDesc* desc : it->second) {
                if (vci.slot < desc->slots.size()) {
                    out.push_back(desc->slots[vci.slot]);
                }
            }
        }
        const auto begin = out.begin() + static_cast<std::ptrdiff_t>(first);
        std::sort(begin, out.end());
        out.erase(std::unique(begin, out.end()), out.end());
    }

private:
    uint32_t type_id(Ref class_ref) const {
        const auto it = type_ids_.find(static_cast<uint32_t>(class_ref));
        assert(it != type_ids_.end() && "every class has a descriptor");
        return it->second;
    }

    const Module&                                                        mod_;
    ankerl::unordered_dense::map<uint32_t, uint32_t>                      type_ids_;
    ankerl::unordered_dense::map<uint32_t, std::vector<const ClassDesc*>> subclasses_;
    ankerl::unordered_dense::map<uint32_t, std::vector<const ClassDesc*>> implementers_;
};

} // namespace

CallGraph::CallGraph(const Module& mod)
  : mod_(mod) {
    const Dispatch          dispatch{ mod };
    std::vector<FunctionId> overrides;

    const auto add = [this](FunctionId to, EdgeKind kind) {
        assert(static_cast<size_t>(to) < mod_.function_count() && "a call edge names a function");
        edges_.push_back({ to, kind });
    };
    const auto scan = [&](const Ir& ir) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto           i = static_cast<Index>(k);
            const Inst::Payload& p = ir.payload(i);
            switch (ir.tag(i)) {
                case Inst::Tag::Call:
                    add(ir.extra_data<CallInfo>(p.extra).func, kDirect);
                    break;
                case Inst::Tag::TaskCall:
                    add(ir.extra_data<TaskCallInfo>(p.extra).func, kDirect);
                    break;
                case Inst::Tag::CallVirtual:
                case Inst::Tag::TaskCallVirtual: {
                    const auto vci = ir.extra_data<VirtualCallInfo>(p.extra);
                    add(vci.func, kVirtualHead);
                    overrides.clear();
                    dispatch.targets(vci, overrides);
                    for (const FunctionId to : overrides) {
                        add(to, kVirtualAll);
                    }
                    break;
                }
                case Inst::Tag::Fork:
                    // ForkInfo::children holds FunctionIds as raw u32s, one per child body.
                    for (const Index kid : ir.region(ir.extra_data<ForkInfo>(p.extra).children)) {
                        add(static_cast<FunctionId>(kid), kForkChild);
                    }
                    break;
                case Inst::Tag::StrobePend:
                    add(ir.extra_data<StrobePendInfo>(p.extra).func, kStrobe);
                    break;
                case Inst::Tag::ReactivePend:
                    add(ir.extra_data<StrobePendInfo>(p.extra).func, kReactive);
                    break;
                case Inst::Tag::MonitorSet:
                    add(ir.extra_data<StrobePendInfo>(p.extra).func, kMonitor);
                    break;
                default:
                    break;
            }
        }
    };
    const auto end_body = [this] {
        assert(edges_.size() <= std::numeric_limits<uint32_t>::max() && "edge offsets are 32 bits");
        first_.push_back(static_cast<uint32_t>(edges_.size()));
    };

    const size_t nfn = mod.function_count();
    first_.reserve(nfn + mod.processes().size() + 1);
    first_.push_back(0);
    for (size_t f = 0; f < nfn; ++f) {
        const Function& fn = mod.function(static_cast<FunctionId>(f));
        scan(fn.ir);
        if (fn.is_dpi) {
            for (const DpiExport& ex : mod.dpi_exports) {
                add(ex.func, kDpiExport);
            }
        }
        end_body();
    }
    for (const Process& p : mod.processes()) {
        scan(p.ir);
        end_body();
    }
}

size_t CallGraph::body_of(const Process& p) const {
    const auto k = static_cast<size_t>(&p - mod_.processes().data());
    assert(k < mod_.processes().size() && "the process belongs to this module");
    return mod_.function_count() + k;
}

std::span<const CallGraph::Edge> CallGraph::edges(size_t body) const {
    assert(body + 1 < first_.size() && "a body of this module");
    return std::span{ edges_ }.subspan(first_[body], first_[body + 1] - first_[body]);
}

void CallGraph::append(size_t body, EdgeMask mask, std::vector<FunctionId>& out) const {
    for (const Edge& e : edges(body)) {
        if ((e.kind & mask) != 0) {
            out.push_back(e.to);
        }
    }
}

void CallGraph::callees(FunctionId from, EdgeMask mask, std::vector<FunctionId>& out) const {
    assert(static_cast<size_t>(from) < mod_.function_count() && "a function of this module");
    append(static_cast<size_t>(from), mask, out);
}

void CallGraph::callees(const Process& from, EdgeMask mask, std::vector<FunctionId>& out) const {
    append(body_of(from), mask, out);
}

bool CallGraph::has_edge(FunctionId from, EdgeMask mask) const {
    assert(static_cast<size_t>(from) < mod_.function_count() && "a function of this module");
    for (const Edge& e : edges(static_cast<size_t>(from))) {
        if ((e.kind & mask) != 0) {
            return true;
        }
    }
    return false;
}

bool CallGraph::has_edge(const Process& from, EdgeMask mask) const {
    for (const Edge& e : edges(body_of(from))) {
        if ((e.kind & mask) != 0) {
            return true;
        }
    }
    return false;
}

std::vector<bool> CallGraph::reach(std::vector<FunctionId> seeds, EdgeMask mask) const {
    std::vector<bool> seen(mod_.function_count(), false);
    while (!seeds.empty()) {
        const auto f = static_cast<size_t>(seeds.back());
        seeds.pop_back();
        if (seen[f]) {
            continue;
        }
        seen[f] = true;
        append(f, mask, seeds);
    }
    return seen;
}

std::vector<bool> CallGraph::reached_by(std::span<const FunctionId> seeds, EdgeMask mask) const {
    const size_t nfn = mod_.function_count();
    // Callers of each function, as offsets into one array.
    std::vector<uint32_t> first(nfn + 1, 0);
    for (size_t f = 0; f < nfn; ++f) {
        for (const Edge& e : edges(f)) {
            if ((e.kind & mask) != 0) {
                ++first[static_cast<size_t>(e.to) + 1];
            }
        }
    }
    for (size_t f = 0; f < nfn; ++f) {
        first[f + 1] += first[f];
    }
    std::vector<uint32_t> callers(first[nfn]);
    std::vector<uint32_t> next(first.begin(), first.end() - 1);
    for (size_t f = 0; f < nfn; ++f) {
        for (const Edge& e : edges(f)) {
            if ((e.kind & mask) != 0) {
                callers[next[static_cast<size_t>(e.to)]++] = static_cast<uint32_t>(f);
            }
        }
    }

    std::vector<bool>     seen(nfn, false);
    std::vector<uint32_t> work;
    const auto            visit = [&](uint32_t f) {
        if (!seen[f]) {
            seen[f] = true;
            work.push_back(f);
        }
    };
    for (const FunctionId s : seeds) {
        visit(static_cast<uint32_t>(s));
    }
    while (!work.empty()) {
        const uint32_t f = work.back();
        work.pop_back();
        for (uint32_t c = first[f]; c < first[f + 1]; ++c) {
            visit(callers[c]);
        }
    }
    return seen;
}

} // namespace clotho::ir
