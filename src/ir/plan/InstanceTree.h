// The instances of a design and what each one owns. A function of the module alone: nothing
// here depends on how state is laid out, or on the backend.

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/Ir.h"
#include "ir/Module.h"

namespace clotho::ir {

// One instance of a module, interface or program.
struct Instance {
    const InstanceScope& decl;
    std::string          path;      // its hierarchical name, from the top
    std::string          hier_path; // as `%m` prints it (LRM 23.6); empty when equal to `path`
    const std::string&   escaped_path() const {
        return hier_path.empty() ? path : hier_path;
    }
    // The signals it defines, in its unit's order.
    std::span<const Signal> signals;
    // The signals its unit's code imports, in the unit's order without those that name no
    // storage, and the position of each. Two declarations can import one signal (an inout
    // port and the contribution a child drives through it): the first stands for both.
    std::vector<Signal>                              externs;
    ankerl::unordered_dense::map<uint32_t, uint32_t> extern_at;
    // The position of each function in decl.fn_externs.
    ankerl::unordered_dense::map<uint32_t, uint32_t> fn_extern_at;
    // Of its own monitors, the `expect`s, and of its own functions, the context DPI imports
    // (LRM 35.5.3).
    std::vector<uint32_t>   expects;
    std::vector<FunctionId> dpi_context_imports;
};

// What the symbols of the code of no instance, and of the link glue, start with. A unit named like
// the design cannot be it.
inline constexpr std::string_view kRootSymbol = "clotho.root";

class InstanceTree {
public:
    // For what no instance owns.
    static constexpr uint32_t none = ~0u;

    // The instance that declares something, and its position among that instance's own.
    struct Home {
        uint32_t instance = none;
        uint32_t ordinal  = 0;
    };

    // Whose a piece of code is: its unit and, when the unit has instances, one of
    // them. The symbols of the code and its LLVM module follow from this.
    struct CodeOwner {
        uint32_t unit     = InstanceScope::no_unit;
        uint32_t instance = none;
    };

    explicit InstanceTree(const Module& mod);

    uint32_t size() const {
        return static_cast<uint32_t>(instances_.size());
    }
    // A parent comes before its children.
    const Instance& operator[](uint32_t i) const {
        return instances_[i];
    }
    // Of the code of instance `i`, or of no instance and no unit for `none`.
    CodeOwner code_owner(uint32_t i) const;
    CodeOwner code_owner(const Function& f) const;
    // What the symbols of code start with: its unit's name; without a unit the instance's own, and
    // kRootSymbol for no instance.
    std::string code_symbol(const CodeOwner& owner) const;
    std::string code_symbol(uint32_t i) const {
        return code_symbol(code_owner(i));
    }
    // Children before their parent, siblings in declaration order.
    std::span<const uint32_t> bottom_up() const {
        return bottom_up_;
    }

    // By InstanceScope::id, or Process::no_scope.
    uint32_t of_scope(uint32_t scope) const {
        return scope < of_scope_.size() ? of_scope_[scope] : none;
    }
    uint32_t owner(Signal sig) const {
        return owner_[static_cast<uint32_t>(sig)];
    }

    // How many instances have the unit of instance `i`, itself included.
    uint32_t unit_size(uint32_t i) const;

    // Of a function of a unit; `none` for any other.
    Home function_home(FunctionId id) const {
        return function_home_[static_cast<uint32_t>(id)];
    }
    Home disable_home(uint32_t target) const {
        return disable_home_[target];
    }
    Home cover_home(uint32_t type) const {
        return cover_home_[type];
    }
    // The ordinals of these two are positions in Instance::expects and dpi_context_imports.
    Home expect_home(uint32_t monitor) const {
        return expect_home_[monitor];
    }
    Home dpi_context_home(FunctionId id) const {
        return dpi_context_home_[static_cast<uint32_t>(id)];
    }

private:
    void add(const Module& mod, const InstanceScope& scope, std::string path, std::string hier_path);

    const std::vector<std::string>&                  unit_names_;
    std::vector<Instance>                            instances_;
    std::vector<uint32_t>                            bottom_up_;
    std::vector<uint32_t>                            of_scope_;
    std::vector<uint32_t>                            owner_;
    ankerl::unordered_dense::map<uint32_t, uint32_t> unit_size_;
    std::vector<Home>                                function_home_;
    std::vector<Home>                                disable_home_;
    std::vector<Home>                                cover_home_;
    std::vector<Home>                                expect_home_;
    std::vector<Home>                                dpi_context_home_;
};

} // namespace clotho::ir
