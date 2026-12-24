#pragma once

#include "hir/Ir.h"
#include "ir/Builder.h"

namespace clotho::ir {
extern template class BasicBuilder<clotho::hir::Inst>;
} // namespace clotho::ir

namespace clotho::hir {

// Builds the body of one process or subroutine in HIR, and hands it on as MIR.
class Builder : public ir::BasicBuilder<Inst> {
public:
    explicit Builder(ir::Module& m)
      : BasicBuilder(m) {}

    // -- Partial-emission rollback --
    // A record of every growable column's length, for discarding a self-contained
    // run of emission that turned out to be unusable.
    //
    // This exists for error recovery in lowering. A lowering guard throws from
    // arbitrary depth, and most of the time that abandons a Builder local to one
    // process, so the partial emission dies with it. But declaration and static
    // class property initializers all share ONE pre-init Builder across every
    // member of a scope, so a guard tripping inside one would otherwise leave its
    // half-emitted instructions -- and, worse, any region it opened -- in a
    // builder that later members keep writing to. `finish()` treats whatever
    // remains in `scratch_` as the root region, so an unclosed region is not a
    // crash: it silently absorbs its contents into the body. Rolling back is what
    // keeps that from happening.
    struct Mark {
        uint32_t insts;
        uint32_t extra;
        uint32_t scratch;
        uint32_t regions;
    };

    // The tag and payload of an instruction already emitted, for lowering to look back at
    // an lvalue it built.
    [[nodiscard]] Tag tag(ir::Index i) const {
        return tags_[static_cast<uint32_t>(i)];
    }
    [[nodiscard]] const ir::InstPayload& payload(ir::Index i) const {
        return payloads_[static_cast<uint32_t>(i)];
    }
    // The instruction at the root of `p`'s select chain (lvalue_root).
    [[nodiscard]] ir::Index root(ir::Place p) const {
        return ir::lvalue_root(*this, ir::place_as_value(p)).root;
    }

    [[nodiscard]] Mark mark() const {
        return { static_cast<uint32_t>(tags_.size()),
                 static_cast<uint32_t>(extra_.size()),
                 static_cast<uint32_t>(scratch_.size()),
                 static_cast<uint32_t>(region_starts_.size()) };
    }

    // Discard everything emitted since `m`. Sound only when the discarded run is
    // self-contained -- no instruction at or after `m.insts` may be referenced
    // from before it, which holds for an abandoned member because its result was
    // never handed to anything earlier. Callers outside that situation have no
    // business here.
    void rollback(Mark m);

    using BasicBuilder::finish; // $finish
    // Convert the body to MIR. The builder is spent afterwards, and the HIR goes with it.
    ir::Ir finish();
};

} // namespace clotho::hir
