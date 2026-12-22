#include "ir/CallGraph.h"

#include <cassert>
#include <limits>

#include "ir/Ir.h"

namespace clotho::ir {

CallGraph::CallGraph(const Module& mod)
  : mod_(mod) {
    // LRM 8.20, 8.26. Per virtual slot and per interface slot, every class's implementation.
    std::vector<std::vector<FunctionId>> slot_fns;
    std::vector<std::vector<FunctionId>> iface_fns;
    const auto collect = [](std::vector<std::vector<FunctionId>>& into, const std::vector<FunctionId>& from) {
        if (into.size() < from.size()) {
            into.resize(from.size());
        }
        for (size_t s = 0; s < from.size(); ++s) {
            into[s].push_back(from[s]);
        }
    };
    for (const ClassDesc& desc : mod.class_descs()) {
        collect(slot_fns, desc.slots);
        collect(iface_fns, desc.iface_slots);
    }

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
                    add(ir.extra_data<CallInfo>(p.extra).func, EdgeKind::Direct);
                    break;
                case Inst::Tag::TaskCall:
                    add(ir.extra_data<TaskCallInfo>(p.extra).func, EdgeKind::Direct);
                    break;
                case Inst::Tag::CallVirtual:
                case Inst::Tag::TaskCallVirtual: {
                    const auto vci = ir.extra_data<VirtualCallInfo>(p.extra);
                    add(vci.func, EdgeKind::VirtualHead);
                    // Interface dispatch (LRM 8.26) indexes its own table.
                    const bool     iface = vci.iface_index != kNoIface;
                    const auto&    table = iface ? iface_fns : slot_fns;
                    const uint32_t slot  = iface ? vci.iface_index : vci.slot;
                    if (slot < table.size()) {
                        for (const FunctionId to : table[slot]) {
                            add(to, EdgeKind::VirtualAll);
                        }
                    }
                    break;
                }
                case Inst::Tag::Fork:
                    // ForkInfo::children holds FunctionIds as raw u32s, one per child body.
                    for (const Index kid : ir.region(ir.extra_data<ForkInfo>(p.extra).children)) {
                        add(static_cast<FunctionId>(kid), EdgeKind::ForkChild);
                    }
                    break;
                case Inst::Tag::StrobePend:
                case Inst::Tag::ReactivePend:
                    add(ir.extra_data<StrobePendInfo>(p.extra).func, EdgeKind::Pend);
                    break;
                case Inst::Tag::MonitorSet:
                    add(ir.extra_data<StrobePendInfo>(p.extra).func, EdgeKind::Monitor);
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
                add(ex.func, EdgeKind::DpiExport);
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

void CallGraph::append(size_t body, EdgeKind mask, std::vector<FunctionId>& out) const {
    for (const Edge& e : edges(body)) {
        if (intersects(e.kind, mask)) {
            out.push_back(e.to);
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

bool CallGraph::has_edge(FunctionId from, EdgeKind mask) const {
    assert(static_cast<size_t>(from) < mod_.function_count() && "a function of this module");
    for (const Edge& e : edges(static_cast<size_t>(from))) {
        if (intersects(e.kind, mask)) {
            return true;
        }
    }
    return false;
}

bool CallGraph::has_edge(const Process& from, EdgeKind mask) const {
    for (const Edge& e : edges(body_of(from))) {
        if (intersects(e.kind, mask)) {
            return true;
        }
    }
    return false;
}

std::vector<bool> CallGraph::reach(std::vector<FunctionId> seeds, EdgeKind mask) const {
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

std::vector<bool> CallGraph::reached_by(std::span<const FunctionId> seeds, EdgeKind mask) const {
    const size_t nfn = mod_.function_count();
    // Callers of each function, as offsets into one array.
    std::vector<uint32_t> first(nfn + 1, 0);
    for (size_t f = 0; f < nfn; ++f) {
        for (const Edge& e : edges(f)) {
            if (intersects(e.kind, mask)) {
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
            if (intersects(e.kind, mask)) {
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
