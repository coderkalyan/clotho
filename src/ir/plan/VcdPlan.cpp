#include "ir/plan/VcdPlan.h"

#include <algorithm>
#include <cassert>
#include <string_view>

#include "ir/TypeModel.h"

namespace clotho::ir {

namespace {

// The items of one scope of the dump, by the scopes its declarations name.
struct DumpNode {
    // `alias` is null for a signal.
    struct Item {
        Signal                      sig{ 0 };
        const InstanceScope::Alias* alias = nullptr;
    };

    DumpScope                         step;
    std::vector<Item>                 items;
    std::vector<DumpNode>             nodes;
    std::vector<const InstanceScope*> instances;
};

std::string_view dump_leaf(std::string_view name) {
    const auto dot = name.rfind('.');
    return dot == std::string_view::npos ? name : name.substr(dot + 1);
}

std::vector<DumpScope> dump_generate_path(std::string_view name) {
    std::vector<DumpScope> path;
    for (auto dot = name.find('.'); dot != std::string_view::npos; dot = name.find('.')) {
        path.push_back({ DumpScope::Kind::Generate, std::string(name.substr(0, dot)) });
        name.remove_prefix(dot + 1);
    }
    return path;
}

DumpNode& dump_node(DumpNode& root, const std::vector<DumpScope>& path) {
    DumpNode* n = &root;
    for (const DumpScope& step : path) {
        auto it = std::ranges::find(n->nodes, step, &DumpNode::step);
        if (it == n->nodes.end()) {
            it = n->nodes.insert(n->nodes.end(), DumpNode{ .step = step, .items = {}, .nodes = {}, .instances = {} });
        }
        n = &*it;
    }
    return *n;
}

DumpNode dump_tree(const Module& mod, const InstanceScope& sc) {
    DumpNode root;
    size_t   next_alias = 0;
    for (uint32_t k = 0; k <= sc.signals.size(); ++k) {
        for (; next_alias < sc.aliases.size() && sc.aliases[next_alias].pos == k; ++next_alias) {
            const InstanceScope::Alias& a = sc.aliases[next_alias];
            dump_node(root, a.info.dump_scope).items.push_back({ .sig = Signal{ 0 }, .alias = &a });
        }
        // An automatic variable makes no item, so a block that holds nothing else makes no scope.
        if (k < sc.signals.size() && !mod.signal(sc.signals[k]).automatic) {
            dump_node(root, mod.signal(sc.signals[k]).dump_scope)
              .items.push_back({ .sig = sc.signals[k], .alias = nullptr });
        }
    }
    for (const InstanceScope& child : sc.children) {
        dump_node(root, dump_generate_path(child.name)).instances.push_back(&child);
    }
    return root;
}

// The variables of the packages and `$unit`, one child per package. No instance
// scope lists them; lowering gives the package's scope to those the dump takes,
// and to unpacked structs, which are not written.
DumpNode dump_package_tree(const Module& mod) {
    DumpNode root;
    for (uint32_t i = 0; i < mod.signals().size(); ++i) {
        const Signal      sig{ i };
        const SignalInfo& info = mod.signal(sig);
        if (!info.declared_static() || info.dump_scope.empty() ||
            info.dump_scope.front().kind != DumpScope::Kind::Package ||
            types::vcd_form(mod.pool, info.type, info.vcd.var_type) != types::VcdForm::Value) {
            continue;
        }
        dump_node(root, info.dump_scope).items.push_back({ .sig = sig, .alias = nullptr });
    }
    return root;
}

// Why the dump cannot write the signal, or nullopt if it writes it or leaves it out.
std::optional<std::string> var_refusal(const Module& m, const SignalInfo& info, types::VcdForm form) {
    if (const char* what = types::vcd_element_refusal(form); what != nullptr) {
        // Compiler-synthesized temporaries (SourceLoc{0}) are skipped.
        if (info.loc == SourceLoc{ 0 }) {
            return std::nullopt;
        }
        return std::string("VCD dump of ") + what + " signal '" + info.name + "' is not supported";
    }
    // TODO: multidimensional arrays need per-dimension index naming.
    if (form == types::VcdForm::Multidimensional && !types::signal_in_agg_storage(m.pool, info.type, info.force_agg)) {
        return "VCD dump of multidimensional array '" + info.name + "' is not supported";
    }
    return std::nullopt;
}

// Scans function bodies too, as a task or function may control the dump.
bool controls_dump(const Module& m) {
    const auto scan = [](const Ir& ir) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            switch (ir.tag(static_cast<Index>(k))) {
                case Inst::Tag::DumpFile:
                case Inst::Tag::DumpVars:
                case Inst::Tag::DumpLimit:
                case Inst::Tag::DumpControl:
                    return true;
                default:
                    break;
            }
        }
        return false;
    };
    for (const Process& p : m.processes()) {
        if (scan(p.ir)) {
            return true;
        }
    }
    for (uint32_t f = 0; f < m.function_count(); ++f) {
        if (scan(m.function(static_cast<FunctionId>(f)).ir)) {
            return true;
        }
    }
    return false;
}

class Planner {
public:
    explicit Planner(const Module& m)
      : mod_(m) {}

    VcdPlan run() {
        plan_.index.assign(mod_.signals().size(), -1);
        const auto tops = mod_.tops();
        if (tops.empty()) {
            plan_.steps.emplace_back(VcdModule{ mod_.name });
            for (uint32_t s = 0; s < mod_.signals().size(); ++s) {
                number(static_cast<Signal>(s));
                var(static_cast<Signal>(s));
            }
            end_scope();
            return std::move(plan_);
        }
        hidden_.assign(mod_.signals().size(), 0);
        const auto mark = [&](auto&& self, const InstanceScope& sc) -> void {
            for (const InstanceScope::Alias& a : sc.aliases) {
                hidden_[static_cast<uint32_t>(a.target)] = kAliased;
            }
            for (const InstanceScope& child : sc.children) {
                self(self, child);
            }
        };
        for (const InstanceScope& top : tops) {
            mark(mark, top);
        }
        for (const InstanceScope& top : tops) {
            number_scope(top);
        }
        const DumpNode packages      = dump_package_tree(mod_);
        const auto     index_package = [&](auto&& self, const DumpNode& n) -> void {
            for (const DumpNode::Item& item : n.items) {
                number(item.sig);
            }
            for (const DumpNode& sub : n.nodes) {
                self(self, sub);
            }
        };
        index_package(index_package, packages);
        // An alias target outside every instance and outside the dumped packages
        // (e.g. a package variable connected to a port under $dumpvars(0, top))
        // still needs a hidden dump var so the port alias has an index (LRM 21.7.1.2).
        for (uint32_t si = 0; si < mod_.signals().size(); ++si) {
            if (hidden_[si] == kAliased && plan_.index[si] < 0) {
                const uint32_t before = next_;
                number(static_cast<Signal>(si));
                if (next_ != before) {
                    hidden_[si] = kHiddenOutside;
                }
            }
        }
        for (const InstanceScope& top : tops) {
            scope_tree(top);
        }
        // Each package and `$unit` is a scope beside the top instances (LRM 21.7.1.2:
        // "all the variables in the model").
        package_node(packages);
        for (uint32_t si = 0; si < mod_.signals().size(); ++si) {
            if (hidden_[si] == kHiddenOutside) {
                var(static_cast<Signal>(si), /*hidden=*/true);
            }
        }
        return std::move(plan_);
    }

private:
    // The values of hidden_, 0 for a signal no alias shares.
    static constexpr uint8_t kAliased       = 1; // named by a scope alias
    static constexpr uint8_t kHiddenInScope = 2; // hidden in its instance scope
    static constexpr uint8_t kHiddenOutside = 3; // hidden after the packages

    void number(Signal sig) {
        const SignalInfo& info = mod_.signal(sig);
        if (info.name.empty()) {
            return;
        }
        const types::VcdForm form = types::vcd_form(mod_.pool, info.type, info.vcd.var_type);
        if (form == types::VcdForm::Omitted || types::vcd_element_refusal(form) != nullptr) {
            return;
        }
        plan_.index[static_cast<uint32_t>(sig)] = static_cast<int32_t>(next_);
        const bool array = types::type_of(mod_.pool, info.type).kind == Type::Kind::UnpackedArray &&
                           !types::signal_in_agg_storage(mod_.pool, info.type, info.force_agg);
        next_ += array ? types::array_leaf_count(mod_.pool, info.type) : 1;
    }

    void number_scope(const InstanceScope& sc) {
        bool       first = true;
        const auto index = [&](Signal sig) {
            const uint32_t before = next_;
            number(sig);
            if (next_ != before && first) {
                plan_.scope_first.emplace_back(sc.id, before);
                first = false;
            }
        };
        const DumpNode      tree = dump_tree(mod_, sc);
        std::vector<Signal> declared_nested;
        const auto          collect_nested = [&](auto&& self, const DumpNode& n) -> void {
            for (const DumpNode::Item& item : n.items) {
                if (item.alias == nullptr) {
                    declared_nested.push_back(item.sig);
                }
            }
            for (const DumpNode& sub : n.nodes) {
                self(self, sub);
            }
        };
        for (const DumpNode& sub : tree.nodes) {
            collect_nested(collect_nested, sub);
        }
        std::sort(declared_nested.begin(), declared_nested.end());
        const auto index_node = [&](auto&& self, const DumpNode& n, bool root) -> void {
            for (const DumpNode::Item& item : n.items) {
                if (item.alias == nullptr) {
                    index(item.sig);
                }
            }
            if (root) {
                for (const Signal sig : sc.locals) {
                    const auto si = static_cast<uint32_t>(sig);
                    if (hidden_[si] == kAliased && plan_.index[si] < 0 &&
                        !std::binary_search(declared_nested.begin(), declared_nested.end(), sig)) {
                        index(sig);
                        hidden_[si] = kHiddenInScope;
                    }
                }
            }
            for (const DumpNode& sub : n.nodes) {
                self(self, sub, false);
            }
            for (const InstanceScope* child : n.instances) {
                number_scope(*child);
            }
        };
        index_node(index_node, tree, true);
    }

    // Plans the variable of a signal, which is numbered, if the dump writes it.
    void var(Signal sig, bool hidden = false) {
        const SignalInfo& info = mod_.signal(sig);
        if (info.name.empty()) {
            return;
        }
        const types::VcdForm form = types::vcd_form(mod_.pool, info.type, info.vcd.var_type);
        if (form == types::VcdForm::Omitted) {
            return;
        }
        if (std::optional<std::string> refusal = var_refusal(mod_, info, form)) {
            if (!plan_.refusal) {
                plan_.refusal = std::move(refusal);
            }
            return;
        }
        // Left without a refusal and without a `$var` form: a compiler-synthesized temporary.
        if (types::vcd_element_refusal(form) != nullptr) {
            return;
        }
        const int32_t index = plan_.index[static_cast<uint32_t>(sig)];
        assert(index >= 0 && "a variable the dump writes is numbered");
        plan_.steps.emplace_back(VcdVar{ sig, static_cast<uint32_t>(index), hidden });
    }

    void end_scope() {
        plan_.steps.emplace_back(VcdEndScope{});
    }

    void package_node(const DumpNode& n) {
        for (const DumpNode::Item& item : n.items) {
            var(item.sig);
        }
        for (const DumpNode& sub : n.nodes) {
            plan_.steps.emplace_back(VcdScope{ sub.step.kind, sub.step.name });
            package_node(sub);
            end_scope();
        }
    }

    void scope_tree(const InstanceScope& sc) {
        plan_.steps.emplace_back(VcdModule{ std::string(dump_leaf(sc.name)) });
        const auto plan_node = [&](auto&& self, const DumpNode& n, bool root) -> void {
            for (const DumpNode::Item& item : n.items) {
                if (item.alias != nullptr) {
                    plan_.steps.emplace_back(VcdAlias{ *item.alias });
                } else {
                    var(item.sig);
                }
            }
            if (root) {
                for (const Signal sig : sc.locals) {
                    if (hidden_[static_cast<uint32_t>(sig)] == kHiddenInScope) {
                        var(sig, /*hidden=*/true);
                    }
                }
            }
            for (const DumpNode& sub : n.nodes) {
                plan_.steps.emplace_back(VcdScope{ sub.step.kind, sub.step.name });
                self(self, sub, false);
                end_scope();
            }
            for (const InstanceScope* child : n.instances) {
                scope_tree(*child);
            }
        };
        plan_node(plan_node, dump_tree(mod_, sc), true);
        end_scope();
    }

    const Module&        mod_;
    VcdPlan              plan_;
    std::vector<uint8_t> hidden_;
    uint32_t             next_ = 0;
};

} // namespace

std::optional<VcdPlan> plan_vcd(const Module& m) {
    if (!controls_dump(m)) {
        return std::nullopt;
    }
    return Planner(m).run();
}

} // namespace clotho::ir
