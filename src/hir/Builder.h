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

// What finish() needs of the lowering of a body, to give a value storage of its own.
class Storage {
public:
    // The scope and frame a body is lowered in.
    struct Site {
        const void* scope = nullptr;
        const void* frame = nullptr;

        bool operator==(const Site&) const = default;
    };
    // Those being lowered now.
    [[nodiscard]] virtual Site site() const = 0;
    // A new variable of `type`, in that scope and frame, that only the body `mir` names.
    virtual ir::Place temporary(ir::Ref type, ir::Builder& mir, ir::SourceLoc loc) = 0;
    // Whether the frame Local `index` is storage somebody else names (a `ref` formal).
    [[nodiscard]] virtual bool is_ref(uint32_t index) const = 0;
    // Report that the value computed at `loc`, which only assign, make and fill take, was
    // handed to another instruction.
    [[noreturn]] virtual void misused_value(ir::SourceLoc loc) = 0;

protected:
    ~Storage() = default;
};

// Builds the body of one process or subroutine in HIR, and hands it on as MIR.
class Builder : public ir::BasicBuilder<Inst> {
public:
    // `storage` is that of the body being lowered. A body that holds no value of a struct,
    // array or container, nor a string that has to be copied, needs none.
    explicit Builder(ir::Module& m, Storage* storage = nullptr)
      : BasicBuilder(m)
      , storage_(storage)
      , site_(storage != nullptr ? storage->site() : Storage::Site{}) {}

    // The body belongs to the scope and frame being lowered now, not to those it was made in.
    void move_to_current_site() {
        site_ = storage_->site();
    }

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
    // The instruction at the root of `p`'s select chain (lvalue_root).
    [[nodiscard]] ir::Index root(ir::Place p) const {
        return ir::lvalue_root(*this, ir::place_as_value(p)).root;
    }

    // `place = value`, or `place <= value`; `value` has the type of `place`. While a `force` or a
    // procedural `assign` owns the variable, the update is dropped (LRM 10.6), unless
    // mark_override names the write as one of theirs: that one is never tested.
    ir::Index assign(ir::Place place, ir::Index value, ir::SourceLoc loc, When when = When::Now);

    // The struct or array of `type` whose members or elements are `values`, in declaration
    // order or from the left bound.
    ir::Index make(std::span<const ir::Index> values, ir::Ref type, ir::SourceLoc loc);
    // The array of `type` whose elements all have the value `value`.
    ir::Index fill(ir::Index value, ir::Ref type, ir::SourceLoc loc);
    // The place of `value`, if it is the load of a function's result: storage that nothing
    // writes again.
    [[nodiscard]] std::optional<ir::Place> result_of(ir::Index value) const;

    // The `force_site` of each variable the body assigns by name that has force state, once each,
    // in the order of the first assignments, marked writes aside: what a continuous assignment
    // also waits on, so that a release reestablishes it (LRM 10.6.2).
    [[nodiscard]] std::vector<ir::Signal> force_sites() const;

    using BasicBuilder::finish; // $finish
    // Convert the body to MIR. The builder is spent afterwards, and the HIR goes with it. The
    // module's force_states must hold every variable the body assigns that has one, and the
    // storage's site must be the builder's.
    ir::Ir finish();

private:
    // What finish() adds for the values that are not one MIR value.
    class Values;
    // The variable a place lies in, as far as one instruction after another can tell.
    struct Root;

    // The force state that gates the `assign` or `assign_nb` at instruction `k`, or null: that of the variable
    // its place is rooted at, unless mark_override names the write. `handle` gets the virtual
    // interface handle the place reaches the variable through, or kNoIndex.
    [[nodiscard]] const ir::ForceState* gate_of(size_t k, ir::Index& handle) const;
    // The type of `place` if it holds a struct, a fixed-size array or a container, else
    // Ref::Invalid.
    [[nodiscard]] ir::Ref whole_type(ir::Index place) const;
    // Whether `value` is of one of those types.
    [[nodiscard]] bool is_whole(ir::Index value) const;
    [[nodiscard]] Root root_of(ir::Index place) const;

    Storage*      storage_;
    Storage::Site site_;
};

} // namespace clotho::hir
