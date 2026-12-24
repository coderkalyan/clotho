#include "ir/BuilderImpl.h"

namespace clotho::ir {

template class BasicBuilder<Inst>;

Index Builder::arg(uint32_t position, Ref type, SourceLoc loc) {
    return emit({ Inst::Tag::Arg, Inst::Payload{ .arg = { position, type } } }, loc);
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
