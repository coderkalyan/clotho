#include "ir/TypingImpl.h"

namespace clotho::ir {

ValueType value_type_of(const InternPool& pool, Ref type) {
    const Type& t = std::get<Type>(pool.get(type));
    if (t.kind == Type::Kind::String) {
        return { 0, false, true };
    }
    const Layout lay = pool.layout(type);
    const bool   fl  = pool.is_float(type);
    return { lay.width == 0 ? 1 : lay.width, lay.domain == Domain::Four, false, fl };
}

template ValueType compute_type<Inst>(const Module&, const IrView&, Index, std::span<const ValueType>);

std::vector<ValueType> value_types(const Module& m, const Ir& ir) {
    std::vector<ValueType> done;
    done.reserve(ir.inst_count());
    const IrView view = ir.view();
    for (size_t k = 0; k < ir.inst_count(); ++k) {
        done.push_back(compute_type(m, view, static_cast<Index>(k), done));
    }
    return done;
}

} // namespace clotho::ir
