#include "ir/BuilderImpl.h"

namespace clotho::ir {

template class BasicBuilder<Inst>;

Index Builder::arg(uint32_t position, Ref type, SourceLoc loc) {
    return emit({ Inst::Tag::Arg, Inst::Payload{ .arg = { position, type } } }, loc);
}

Index Builder::store(Place place, Index value, SourceLoc loc) {
    return emit({ Inst::Tag::Store, InstPayload{ .binary = { place_as_value(place), value } } }, loc);
}

Index Builder::store_nb(Place place, Index value, SourceLoc loc) {
    return emit({ Inst::Tag::StoreNb, InstPayload{ .binary = { place_as_value(place), value } } }, loc);
}

Index Builder::store_nb_gated(Place                lvalue,
                              Index                value,
                              Place                force_site,
                              std::optional<Place> assign_site,
                              SourceLoc            loc) {
    const ExtraIndex extra = add_extra(
      StoreNbGatedInfo{ value, place_as_value(force_site), assign_site ? place_as_value(*assign_site) : kNoIndex });

    return emit({ Inst::Tag::StoreNbGated, InstPayload{ .op_extra = { place_as_value(lvalue), extra } } }, loc);
}

Ir Builder::finish() {
    // Whatever remains in scratch_ is the root region.
    const ExtraSlice root = add_slice(std::span<const Index>(scratch_));

    return Ir(pool_,
              std::move(tags_),
              std::move(payloads_),
              std::move(locs_),
              std::move(ends_),
              std::move(override_marks_),
              std::move(extra_),
              root);
}

} // namespace clotho::ir
