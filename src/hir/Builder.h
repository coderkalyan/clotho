#pragma once

#include <optional>
#include <span>
#include <vector>

#include "hir/Ir.h"
#include "ir/Builder.h"

namespace clotho::ir {
extern template class BasicBuilder<clotho::hir::Inst>;
} // namespace clotho::ir

namespace clotho::hir {

// What finish() needs of the lowering of a body, to copy a value.
class Storage {
public:
    // A new variable of `type`, in the scope and frame being lowered, that only the body
    // `mir` names.
    virtual ir::Place temporary(ir::Ref type, ir::Builder& mir, ir::SourceLoc loc) = 0;

protected:
    ~Storage() = default;
};

// Builds the body of one process or subroutine in HIR, and hands it on as MIR.
class Builder : public ir::BasicBuilder<Inst> {
public:
    // `storage` is that of the body being lowered. A body in which finish() copies no value
    // needs none.
    explicit Builder(ir::Module& m, Storage* storage = nullptr)
      : BasicBuilder(m)
      , storage_(storage) {}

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
    using BasicBuilder::AtRoot;
    using BasicBuilder::Mark;
    using BasicBuilder::mark;
    using BasicBuilder::rollback;

    // A run of operands of an instruction already emitted.
    template<class T>
    [[nodiscard]] std::span<const T> run(ir::ExtraRun<T> r) const {
        return ir::decode_run(std::span<const uint32_t>(extra_), r);
    }

    // The instruction at the root of `p`'s select chain (lvalue_root).
    [[nodiscard]] ir::Index root(ir::Place p) const {
        return ir::lvalue_root(*this, ir::place_as_value(p)).root;
    }

    // The one way lowering writes a whole value: `from` to `dst`, at `time`. A value has the type
    // of `dst`, and is converted here to the domain of the storage. A struct or fixed array is
    // written at once as a copy or a value, later in the NBA region as a value, and with
    // intra-assignment timing or an inertial delay not at all: the caller writes its elements. While a `force` or a
    // procedural `assign` owns the variable, an `=` or a `<=` of a value and a write with
    // intra-assignment timing are dropped (LRM 10.6), unless `by` says the write is one of theirs:
    // that one is never tested.
    ir::Index write(ir::Place                        dst,
                    ir::WriteFrom                    from,
                    ir::SourceLoc                    loc,
                    ir::WriteTime                    time = {},
                    std::optional<ir::OverrideWrite> by   = std::nullopt);

    // The struct or array of `type` whose members or elements are `values`, in declaration
    // order or from the left bound. A value of an array may be an array of its elements, all
    // of which join it (LRM 10.10); it is a load.
    ir::Index make(std::span<const ir::Index> values, ir::Ref type, ir::SourceLoc loc);
    // The array of `type` whose elements all have the value `value`.
    ir::Index fill(ir::Index value, ir::Ref type, ir::SourceLoc loc);
    // The place of `value`, if it is a load from a function's result or a queue pop: storage
    // that nothing writes again.
    [[nodiscard]] std::optional<ir::Place> result_of(ir::Index value) const;

    // The `releases` of each variable the body assigns by name that has force state, once each,
    // in the order of the first assignments: what a continuous assignment or a procedural
    // `assign` also waits on, so that a release reestablishes it (LRM 10.6.2). The writes that
    // a `force` or a net resolver marks as its own are not among them.
    [[nodiscard]] std::vector<ir::Signal> release_events() const;

    // The nets whose drivers this body writes and that have driver storage of their own
    // (ir::Module::net_driver_storage).
    [[nodiscard]] std::vector<ir::Signal> redirected_nets() const;

    using BasicBuilder::finish; // $finish
    // Convert the body to MIR. The builder is spent afterwards, and the HIR goes with it. The
    // module's force_states must hold every variable that has one and that the body assigns, at once
    // or with intra-assignment timing, and the scope and frame of the body must be the ones being
    // lowered, since its temporaries are made there.
    ir::Ir finish();

private:
    // A mark is given with its write.
    using BasicBuilder::mark_override;

    // What finish() adds for the values that are not one MIR value.
    class Values;

    // The force state that gates instruction `k`, or null: for an assignment, also one with
    // intra-assignment timing, that of the variable its place is rooted at, unless the write is one of theirs.
    // `handle` gets the virtual interface handle the place reaches the variable through, or kNoIndex.
    [[nodiscard]] const ir::ForceState* gate_of(size_t k, ir::Index& handle) const;
    // The force state of the variable that `place` is rooted at, or null; `handle` as for
    // gate_of.
    [[nodiscard]] const ir::ForceState* state_at(ir::Index place, ir::Index& handle) const;
    // The type of `place` if it holds a struct, a fixed-size array or a container, else
    // Ref::Invalid.
    [[nodiscard]] ir::Ref whole_type(ir::Index place) const;

    // `value` in the domain of the storage `dst` names.
    ir::Index in_storage_domain(ir::Place dst, ir::Index value, ir::SourceLoc loc);

    // The signal instruction at the root of the place instruction `k` writes, when
    // that is a net whose drivers write other storage (ir::Module::net_driver_storage)
    // and the write is not marked; kNoIndex otherwise.
    [[nodiscard]] ir::Index redirected_write(size_t k) const;

    Storage* storage_;
};

} // namespace clotho::hir
