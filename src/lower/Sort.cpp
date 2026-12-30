// The array ordering methods sort and rsort.

#include "lower/Lowerer.h"

namespace clotho::lower {

// Loud guard for the array ordering methods sort()/rsort() (LRM 7.12.2). The
// clause requires the relational operators (<, >, ==) to be defined for
// whatever is ordered: the ELEMENT type for the bare form, and the `with`
// expression's type when one is given ("If a with clause is specified, the
// relational operators shall be defined for the type of the expression").
// That admits an integral of any width, a real and a string; an enum is
// integral, so it orders by its base value.
//
// A 4-state element or key is ORDERED, not refused. LRM 11.4.4 makes `<`
// yield x when either operand carries an unknown, which is not a strict weak
// ordering and therefore not something a comparison sort can be driven by at
// all; clotho defines a total order instead of refusing (unknown before every
// defined value, all unknowns mutually equal). See docs/design/containers.md.
void Lowerer::guard_ordering_sort(std::string_view name, const CallExpression& call) {
    const auto&             sci  = std::get<CallExpression::SystemCallInfo>(call.subroutine);
    const Expression* const iter = sci.getIteratorInfo().first;
    const slang::ast::Type& kty =
      iter != nullptr ? *iter->type : *call.arguments()[0]->type->getArrayElementType();
    const slang::ast::Type& kc   = kty.getCanonicalType();
    const std::string       what = iter != nullptr ? "`with` clause key" : "element";
    if (kc.isIntegral() || kc.isFloating() || kc.isString()) {
        return;
    }
    // 7.12.2: the clause "shall be" one the relational operators are defined for.
    illegal(E(93),
            "'" + std::string(name) + "' needs an " + what +
              " with the relational operators (<, >, ==) defined (LRM 7.12.2), not '" + kty.toString() + "'");
}

Lowerer::DeclIndexMap Lowerer::decl_index_map(const Expression& recv) {
    return decl_index_map(*recv.type);
}

Lowerer::DeclIndexMap Lowerer::decl_index_map(const slang::ast::Type& type) {
    DeclIndexMap m;
    const auto*  arr = type.getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>();
    if (arr == nullptr) {
        return m;
    }
    const slang::ConstantRange r = arr->range;
    m.fixed                      = true;
    m.first                      = r.left;
    m.step                       = r.left <= r.right ? 1 : -1;
    m.fixed_count                = r.width();
    return m;
}

// The declared index of iteration position `pos`, as a 32-bit value. Emits
// nothing at all for a 0-based ascending receiver, so the queue and
// dynamic-array paths keep the code they had.
ir::Index Lowerer::decl_index_at(const DeclIndexMap& m, ir::Index pos, ir::Ref i32, hir::Builder& b, ir::SourceLoc l) {
    using T = hir::Inst::Tag;
    if (m.first == 0 && m.step == 1) {
        return pos;
    }
    const ir::Index first = iconst(i32, static_cast<uint64_t>(static_cast<uint32_t>(m.first)), b, l);
    return m.step == 1 ? b.binary(T::Add, pos, first, l) : b.binary(T::Sub, first, pos, l);
}

// arr.sort() and arr.rsort() (LRM 7.12.2). `arr` is the receiver. `sorted` is the queue or
// dynamic array to reorder: `arr` itself, or the copy that stands for an array of fixed size.
//
// The `with` clause is evaluated once for each element, in order, into an array of keys (LRM
// 7.12: a method iterates over the elements to evaluate the clause). The runtime then sorts
// by those, so it runs no part of the design while it holds the elements.
ir::Place Lowerer::lower_array_sort(std::string_view      name,
                                    const CallExpression& call,
                                    ir::Place             arr,
                                    ir::Place             sorted,
                                    hir::Builder&         b,
                                    ir::SourceLoc         l) {
    guard_ordering_sort(name, call);
    const bool              descending = name == "rsort";
    const auto&             sci        = std::get<CallExpression::SystemCallInfo>(call.subroutine);
    const Expression* const clause     = sci.getIteratorInfo().first;
    if (clause == nullptr) {
        b.container_sort(sorted, std::nullopt, descending, l);
        return arr;
    }
    const ir::Ref     type = dyn_array_type(lower_type(*clause->type), clause->type->isSigned());
    const ir::Place   keys = make_arg_temp(type, b, l);
    const ElementWalk w    = open_element_walk(call, arr, b, l);
    b.dyn_array_new(keys, b.load(w.bound.lv(b, l), l), std::nullopt, type, l);
    emit_element_walk(
      w,
      [&](ir::Index k) {
          const ir::Index key = walk_key(w, k, b, l);
          b.assign(b.elem_select(keys, k, type, l), key, l);
      },
      b,
      l);
    b.container_sort(sorted, keys, descending, l);
    b.container_delete(keys, l);
    return arr;
}

} // namespace clotho::lower
