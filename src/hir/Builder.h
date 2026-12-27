#pragma once

#include <vector>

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
    using BasicBuilder::Mark;
    using BasicBuilder::mark;
    using BasicBuilder::rollback;

    // The tag and payload of an instruction already emitted, for lowering to look back at
    // an lvalue it built.
    [[nodiscard]] Tag tag(ir::Index i) const {
        return tags_[static_cast<uint32_t>(i)];
    }
    [[nodiscard]] const ir::InstPayload& payload(ir::Index i) const {
        return payloads_[static_cast<uint32_t>(i)];
    }
    // A record or a run of operands of an instruction already emitted.
    template<ir::ExtraPayload T>
    [[nodiscard]] T extra_data(ir::ExtraIndex at) const {
        return ir::decode_extra<T>(extra_, at);
    }
    template<class T>
    [[nodiscard]] std::span<const T> run(ir::ExtraRun<T> r) const {
        return ir::decode_run(std::span<const uint32_t>(extra_), r);
    }
    // The instruction at the root of `p`'s select chain (lvalue_root).
    [[nodiscard]] ir::Index root(ir::Place p) const {
        return ir::lvalue_root(*this, ir::place_as_value(p)).root;
    }

    // `place = value`, or `place <= value`; `value` has the type of `place`. While a `force` or a
    // procedural `assign` owns the variable, the update is dropped (LRM 10.6), unless
    // mark_override names the write as one of theirs: that one is never tested.
    ir::Index assign(ir::Place place, ir::Index value, ir::SourceLoc loc, When when = When::Now);

    // The `force_site` of each variable the body assigns by name that has force state, once each,
    // in the order of the first assignments, marked writes aside: what a continuous assignment
    // also waits on, so that a release reestablishes it (LRM 10.6.2).
    [[nodiscard]] std::vector<ir::Signal> force_sites() const;

    // The nets whose drivers this body writes and that have driver storage of their own
    // (ir::Module::net_driver_storage).
    [[nodiscard]] std::vector<ir::Signal> redirected_nets() const;

    using BasicBuilder::finish; // $finish
    // Convert the body to MIR. The builder is spent afterwards, and the HIR goes with it. The
    // module's force_states must hold every variable that has one and that the body assigns, at once
    // or with intra-assignment timing.
    ir::Ir finish();

private:
    // The force state that gates instruction `k`, or null: for an assignment, also one with
    // intra-assignment timing, that of the variable its place is rooted at, unless mark_override names the write.
    // `handle` gets the virtual interface handle the place reaches the variable through, or kNoIndex.
    [[nodiscard]] const ir::ForceState* gate_of(size_t k, ir::Index& handle) const;

    // The signal instruction at the root of the place instruction `k` writes, when
    // that is a net whose drivers write other storage (ir::Module::net_driver_storage)
    // and the write is not marked; kNoIndex otherwise.
    [[nodiscard]] ir::Index redirected_write(size_t k) const;
};

} // namespace clotho::hir
