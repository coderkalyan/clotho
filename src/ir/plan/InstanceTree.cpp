#include "ir/plan/InstanceTree.h"

#include <cassert>
#include <utility>

namespace clotho::ir {

InstanceTree::CodeOwner InstanceTree::code_owner(uint32_t i) const {
    return i == none ? CodeOwner{} : CodeOwner{ .unit = instances_[i].decl.unit, .instance = i };
}

InstanceTree::CodeOwner InstanceTree::code_owner(const Function& f) const {
    const uint32_t i = of_scope(f.scope);
    return i == none ? CodeOwner{ .unit = f.unit } : code_owner(i);
}

std::string InstanceTree::code_symbol(const CodeOwner& owner) const {
    if (owner.unit != InstanceScope::no_unit) {
        return unit_names_.at(owner.unit);
    }
    return owner.instance == none ? std::string(kRootSymbol) : "clotho.inst." + instances_[owner.instance].path;
}

InstanceTree::InstanceTree(const Module& mod)
  : unit_names_(mod.unit_names)
  , owner_(mod.signals().size(), none)
  , function_home_(mod.function_count())
  , disable_home_(mod.disable_targets)
  , cover_home_(mod.cover_types.size())
  , expect_home_(mod.monitors.size())
  , dpi_context_home_(mod.function_count()) {
    for (const InstanceScope& top : mod.tops()) {
        add(mod, top, top.name, top.escaped_name());
    }
}

void InstanceTree::add(const Module& mod, const InstanceScope& scope, std::string path, std::string hier_path) {
    if (hier_path == path) {
        hier_path.clear();
    }
    const uint32_t id = size();
    if (scope.id >= of_scope_.size()) {
        of_scope_.resize(scope.id + 1, none);
    }
    of_scope_[scope.id] = id;

    const bool has_unit = scope.unit != InstanceScope::no_unit;
    Instance   inst{ .decl      = scope,
                     .path      = std::move(path),
                     .hier_path = std::move(hier_path),
                     .signals   = has_unit ? scope.locals : scope.signals };
    for (const Signal s : inst.signals) {
        uint32_t& owner = owner_.at(static_cast<uint32_t>(s));
        assert(owner == none && "an instance defines a signal that another one defines");
        owner = id;
    }
    for (const Signal s : scope.externs) {
        if (s != InstanceScope::no_extern) {
            inst.extern_at.try_emplace(static_cast<uint32_t>(s), static_cast<uint32_t>(inst.externs.size()));
            inst.externs.push_back(s);
        }
    }
    for (uint32_t k = 0; k < scope.fn_externs.size(); ++k) {
        inst.fn_extern_at.try_emplace(static_cast<uint32_t>(scope.fn_externs[k]), k);
    }
    if (has_unit) {
        ++unit_size_[scope.unit];
    }
    for (uint32_t k = 0; k < scope.fn_locals.size(); ++k) {
        const FunctionId f = scope.fn_locals[k];
        if (has_unit) {
            function_home_.at(static_cast<uint32_t>(f)) = { id, k };
        }
        if (const Function& fn = mod.function(f); fn.is_dpi && fn.dpi_context) {
            const auto ordinal = static_cast<uint32_t>(inst.dpi_context_imports.size());
            dpi_context_home_.at(static_cast<uint32_t>(f)) = { id, ordinal };
            inst.dpi_context_imports.push_back(f);
        }
    }
    for (uint32_t k = 0; k < scope.disable_locals.size(); ++k) {
        disable_home_.at(scope.disable_locals[k]) = { id, k };
    }
    for (uint32_t k = 0; k < scope.cover_locals.size(); ++k) {
        cover_home_.at(scope.cover_locals[k]) = { id, k };
    }
    for (uint32_t m = scope.monitor_base; m < scope.monitor_base + scope.monitor_count; ++m) {
        if (mod.monitors[m].kind == AssertionKind::Expect) {
            expect_home_.at(m) = { id, static_cast<uint32_t>(inst.expects.size()) };
            inst.expects.push_back(m);
        }
    }
    instances_.push_back(std::move(inst));

    for (const InstanceScope& child : scope.children) {
        add(mod,
            child,
            instances_[id].path + "." + child.name,
            instances_[id].escaped_path() + "." + child.escaped_name());
    }
    bottom_up_.push_back(id);
}

uint32_t InstanceTree::unit_size(uint32_t i) const {
    const uint32_t unit = instances_[i].decl.unit;
    return unit == InstanceScope::no_unit ? 1 : unit_size_.at(unit);
}

} // namespace clotho::ir
