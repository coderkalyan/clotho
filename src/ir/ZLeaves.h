// The parts of a design's variables that can each hold z or not.

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <tuple>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/Module.h"

namespace clotho::ir {

// Numbers the leaves of every signal, of every local and the result of every function, and of
// every property of a class, which has the same ones in all objects. A member of an unpacked
// struct is a leaf, or several if it is a struct itself. The elements of an array share their
// leaves, whether it is fixed, dynamic, a queue or associative; the keys of an associative array
// have none. Anything else is one leaf. The leaves of a type are numbered in the order
// InternPool::with_z reads them.
class ZLeaves {
public:
    struct Range {
        enum class Kind : uint8_t {
            // Storage no leaf stands for, or no storage at all.
            Unknown,
            // The leaves of a variable or a part of one.
            Variable,
            // The leaves of an interface member reached through a handle, in the instance
            // that represents its definition (LRM 25.9).
            Interface,
        };
        Kind     kind  = Kind::Unknown;
        uint32_t first = 0;
        uint32_t count = 0;
    };

    explicit ZLeaves(const Module& m);

    uint32_t size() const {
        return static_cast<uint32_t>(four_state_.size());
    }

    // Whether values of the leaf's type have x and z at all.
    bool four_state(uint32_t leaf) const {
        return four_state_[leaf] != 0;
    }

    Range signal(Signal s) const {
        return variable(signals_[static_cast<uint32_t>(s)], m_->signal(s).type);
    }
    // A formal is the local of its index.
    Range local(FunctionId f, size_t k) const {
        return variable(locals_[functions_[static_cast<uint32_t>(f)] + k], m_->function(f).local_types[k]);
    }
    Range result(FunctionId f) const {
        const Function& fn = m_->function(f);
        return variable(locals_[functions_[static_cast<uint32_t>(f)] + fn.local_types.size()], fn.return_type);
    }

    // Every class type that has properties numbered.
    std::vector<Ref> classes() const;
    // Property `field` of an object of class `class_ref`. Classes whose objects one piece of code
    // may run on have the same leaves for it: a class and those derived from it, and the classes
    // of one declaration (ClassDesc::decl_id) if the property has the same shape in them. Of the
    // latter, code that goes through a virtual interface (LRM 25.9) names one for all instances.
    Range property(Ref class_ref, size_t field) const;

    // What the lvalue `lv` of `body` names. `fn` is the function `body` belongs to, if any.
    Range place(const Ir& body, std::optional<FunctionId> fn, Index lv) const;

    // How many leaves a variable of type `type` has.
    uint32_t count(Ref type) const;

private:
    // The first leaf of a property by the declaration of its class, its name and, for each of its
    // leaves, four_state.
    using DeclaredProperties = std::map<std::tuple<uint32_t, std::string_view, std::vector<uint8_t>>, uint32_t>;

    Range variable(uint32_t first, Ref type) const {
        return { Range::Kind::Variable, first, count(type) };
    }
    // Where the leaves of each member of the unpacked struct `type` start, counted from the
    // struct's first leaf, and last the number of its leaves. Valid until the next call.
    const std::vector<uint32_t>& member_leaves(Ref type) const;
    uint32_t add(Ref type);
    void                         number_classes();
    std::vector<uint32_t>        number_properties(Ref class_ref, uint32_t decl, DeclaredProperties& known);

    const Module*         m_;
    std::vector<uint32_t> signals_;   // first leaf, by signal
    std::vector<uint32_t> functions_; // index in locals_ of the first local, by function
    std::vector<uint32_t> locals_;    // first leaf, each function's locals and then its result
    std::vector<uint8_t>  four_state_;
    // The first leaf of each property, by class type.
    ankerl::unordered_dense::map<uint32_t, std::vector<uint32_t>> properties_;
    // member_leaves by struct type, filled on first use: a sweep asks for every select.
    mutable ankerl::unordered_dense::map<uint32_t, std::vector<uint32_t>> members_;
};

} // namespace clotho::ir
