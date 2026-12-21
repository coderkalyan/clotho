// Places a store or load resolves to, and how an access uses them.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/MDBuilder.h>

#include "ir/Ir.h"
#include "ir/Module.h"
#include "ir/llvm/Plane.h"

namespace clotho::ir::backend {

// One pending `--sanitize=bounds` check: an index the backend could not prove
// inside the bounds of what it indexes. Recorded where the access is built --
// the only place that knows the container's identity and bounds -- and reported
// where the access finally happens, which is the only place that knows whether
// it is a read or a write. An access whose direction is known at the point it
// is built (a string putc, a queue method) skips the LValue and reports on the
// spot through emit_bounds_report.
struct BoundsCheck {
    // i1: the index landed inside the bounds. Literally the predicate the LRM
    // behaviour is built from wherever one already exists, so the report can
    // never disagree with what the access then does.
    llvm::Value* inrange = nullptr;
    // i64: the index as the design wrote it, in the container's own coordinates
    // and extended with the index expression's own signedness.
    llvm::Value* index = nullptr;
    // i1: the index carried x/z bits, which makes `index` meaningless. Null
    // where the index cannot be unknown (a 2-state expression).
    llvm::Value* unknown = nullptr;
    // i64: the container's size at the moment of the access, for one bounded by
    // a runtime length (dynamic array, queue, string). Null for a declared
    // range, which lives in the site record instead.
    llvm::Value* extent = nullptr;
    // i1: only part of an indexed part-select fell outside (LRM 11.5.1 keeps the
    // in-range bits). Null for an all-or-nothing access.
    llvm::Value* partial = nullptr;
    // ptr: the site's constant rt_bounds_site record (file, source line, name,
    // index kind, declared bounds). Everything compile-time about the access
    // lives there, so only the runtime values travel as call arguments.
    llvm::Constant* site = nullptr;
};

// Storage width above which a runtime-offset bit / part select is done by the
// runtime (word-indexed) instead of inline (whole-value variable shift). The inline
// form costs O(width) instructions and the helper a flat 117-141, so a write crosses
// between 256 and 384 bits and a read only near 1 Kbit; wide_dyn_storage has the
// measurements and why the threshold is where it is. A select with a constant offset
// never reaches the helper's call.
constexpr uint32_t wide_dyn_select_bits = 256;

// Operand width above which multiply, divide and modulo are runtime calls
// (rt_wide_mul, rt_wide_udiv, ...) instead of LLVM's own lowering; at or below it
// they are native two-register arithmetic. LLVM lowers a wider `udiv` to a bit-serial
// loop (3.5 us at 256 bits against 34 ns at 128, 3.3 ms at 4096) and a wider `mul` to
// every partial product, whose compile time grows 12x per doubling past 4096 bits.
// One threshold serves all three: a 128-bit value is two registers, and the runtime
// call costs more than the native sequence there.
constexpr uint32_t wide_arith_bits = 128;

// What a resolved assignment target is, without the pointer it is rooted at: a
// `{ i(2W) must|may, iW z }` slot somewhere in typed storage (the module state
// struct for a signal, or the per-call frame struct for a function local) plus a
// bit offset / width selecting part of it. `bit_off` is an i32; a whole-storage
// target has offset 0 and width == store_width.
//
// Nothing here can be dereferenced, which is why it is a type of its own: an
// LValue adds the root pointer and a Guarded keeps it private (see Guarded).
struct LValueInfo {
    // The leaf slot type `{ i(2W), iW }` of the addressed storage.
    llvm::StructType* slot_ty = nullptr;
    // The domain of the addressed slot: a 4-state slot is `{ i(2W) must|may [, iW z] }`,
    // a 2-state one the native `{ iW }`, whose loads yield a 2-state plane and whose
    // stores write the iW value. It follows the IR type of the storage.
    bool four_state = true;
    // Whether the slot stores a z word (field 1): a 4-state slot the may-z analysis
    // could not prove never-z. A never-z slot loads a zero z plane and its stores
    // drop theirs.
    bool has_z = true;
    // The `[N x slot]` storage type when `base` addresses a whole memory; null
    // for plain scalar storage.
    llvm::ArrayType* array_ty = nullptr;
    // Flat leaf-element index (i32) into `array_ty`, accumulated across nested
    // ElemSelects; null when the target is a plain signal / frame local.
    llvm::Value* elem_idx = nullptr;
    // Full storage width in bits (the leaf element width for a memory).
    uint32_t store_width = 0;
    // Bit offset of the selection within the storage (i64).
    llvm::Value* bit_off = nullptr;
    // Selected width in bits (== store_width for a whole-storage target).
    uint32_t width = 0;
    // Storage-width in-range mask for a bit/part select that may hang outside its
    // container or the vector (LRM 11.5.1): 1 for each selected bit that is in range,
    // at every level of a nested select. For a dynamic select it is built at the
    // select; for a constant one that hangs over (`v[11:8]` of 8 bits) it is a
    // constant. Null when every selected bit is in range (whole storage, or a
    // constant in-range select) and when none is (the place is then never valid, see
    // Guarded). A read forces x/0 outside it and a write is restricted to it.
    llvm::Value* range_mask = nullptr;
    // `range_mask` was set by an enclosing dynamic select and this lvalue is a
    // constant part-select inside that select's window (`a[i][3:0]`, `sa[i].lo`),
    // so the mask still covers the whole enclosing window. A read only looks at
    // the selected bits and uses it as is; a write has to narrow it to its own
    // bits (store_mask), or it would clear the rest of the window (LRM 11.5.1).
    bool range_mask_outer = false;
    // A select with a run-time index on storage shifted inline: the range mask is not
    // built at the select but where it is used (window_mask), from the select's own
    // offset and width and the container it was clamped to, which are recorded in
    // `sel_off` / `sel_width` and the `sel_base` / `sel_cwidth` / `sel_unknown`
    // below. `dyn_fast` says every level of it lies inside the vector, so that
    // `nest_valid` alone tells an access whether it may skip the mask.
    bool         dyn_sel   = false;
    bool         dyn_fast  = false;
    llvm::Value* sel_off   = nullptr;
    uint32_t     sel_width = 0;
    // i1: every dynamic select on the way to here (`a[i][j]`, `sa[i].f[j]`) has a
    // known index and a window inside its container. A select nested in an invalid
    // one is invalid, so set_select_bounds folds this into its own verdict. Null
    // when no dynamic select has been applied yet.
    llvm::Value* nest_valid = nullptr;
    // A runtime-offset select on storage too wide to shift inline: the load / store
    // goes through rt_wide_sel / rt_wide_ins, which index the containing 64-bit word.
    // `sel_base` / `sel_cwidth` are the container the selection is clamped to (the
    // whole slot for a direct select, the inner select's span for a nested one) and
    // `sel_unknown` is the i1 "wholly invalid" flag: an index has an x/z bit, at
    // this select or at one it is nested in, or an enclosing select is out of
    // range. Set instead of `range_mask`, whose construction is itself O(storage
    // width).
    bool         wide_dyn    = false;
    llvm::Value* sel_base    = nullptr;
    uint32_t     sel_cwidth  = 0;
    llvm::Value* sel_unknown = nullptr;
    // A module signal (not a frame local): its store services wait queues. `sig`
    // is meaningful only then.
    bool   is_signal = false;
    Signal sig{ 0 };
    // Reached through a virtual interface handle (LRM 25.9): the runtime address
    // of the owning instance's context record. `sig` is then a REPRESENTATIVE of
    // the member -- some instance's copy, naming which member and supplying every
    // def-local constant -- and this pointer says which instance actually owns the
    // storage, the wait buckets, the NBA shadow and the dump-var base. Null for an
    // ordinary signal, whose owner is fixed at compile time. A deferred assoc
    // element of a map reached through a handle carries it too, for `mut_sig`.
    llvm::Value* vif_ctx = nullptr;
    // A string target: `base` (indexed by elem_idx for an array) is the
    // rt_string handle; widths / bit_off / has_z are meaningless.
    bool is_string = false;
    // A dynamic-array / queue handle leaf (inside an aggregate or a class
    // body). Addressed via lv_handle_ptr by the queue / dynamic-array ops;
    // plane Load/Store on it traps (the frontend never emits one).
    bool is_handle = false;
    // The element / leaf type behind `is_handle`, needed to reach its rt_elem_ops
    // and its out-of-range sink. Only set for a container ELEMENT; a handle leaf
    // inside an aggregate leaves it invalid.
    Ref handle_type{};
    // A queue reached through a `ref` formal: the max index of the queue the ACTUAL is
    // (i64, 0 unbounded), passed beside the reference, since the formal's own type says
    // nothing of it (slang does not make the bound part of a queue's type). Null for any
    // other queue, whose bound is its type's.
    llvm::Value* queue_bound = nullptr;
    // Recursive aggregate addressing (a signal whose type contains an unpacked
    // struct). `root_ty` is the signal's whole storage type; `agg_path` is the
    // GEP index vector from `base` to the current sub-object (a leaf slot once a
    // select chain resolves to a scalar/string). A struct field is a constant
    // index, an array element a runtime index — composed uniformly, so arbitrary
    // nesting works. `is_agg` selects this addressing in lv_field_ptr.
    bool                      is_agg  = false;
    llvm::Type*               root_ty = nullptr;
    std::vector<llvm::Value*> agg_path;
    // True once `agg_path` has reached a scalar/string leaf (leaf metadata is
    // filled); false while the lvalue still designates an interior aggregate that
    // a further select must descend.
    bool agg_leaf = false;
    // Whether the aggregate path is fully STATIC (struct fields only, no runtime
    // array index): a static leaf commits via the block-commit shadow, a runtime
    // one via the deferred path. `agg_field_path` records the constant field
    // indices so the target static leaf can be matched in SignalSlot::static_leaves.
    bool                  agg_static = true;
    std::vector<uint32_t> agg_field_path;
    // Pending `--sanitize=bounds` reports, one per runtime array index taken on
    // the way to this element. Always empty unless the sanitizer is on, so an
    // unsanitized build emits byte-identical code. Drained by the load / store
    // lowering into rt_bounds_report calls; purely a report channel, the LRM's
    // own out-of-range behaviour is the Guarded verdict's.
    std::vector<BoundsCheck> bounds_checks;
    // Relocation-epoch witnesses of the containers this place is nested inside,
    // OUTERMOST FIRST; empty when the place is stable (a module signal, a frame
    // local, a fixed unpacked array element, a class property).
    //
    // Only `ref` consumes it: forming a ref through a heap-rooted place records
    // these pointers and their current values in the fat ref, so the callee detects
    // a restructuring that happened while the ref was live
    // (docs/design/data-model.md). One entry is appended per container element
    // select / assoc entry; subsequent member / bit steps carry the chain unchanged,
    // since those only extend `agg_path` and `bit_off`.
    //
    // A CHAIN rather than one pointer because level n's witness lives in level n-1's
    // buffer: `a[k][i]`'s inner queue handle sits in the map's payload, so reading
    // its epoch is only safe once the map's own epoch has been checked. Appending
    // (rather than overwriting, which is what a single field forced) is what makes
    // the nested place checkable at all — see emit_ref_epoch_check.
    std::vector<llvm::Value*> epoch_chain;
    // An associative-array element target (LRM 7.8/7.9). Unlike dyn/queue the
    // element pointer is not yet resolved: the get_ptr (read) vs put_ptr (write)
    // choice depends on Load/Store context, so it is deferred. `assoc_handle` is
    // the rt_assoc handle pointer. The key is normalized LAZILY, inside
    // assoc_elem_lvalue, from `assoc_key_arg` / `assoc_key_type` (the un-normalized
    // key expression and the assoc's own type) rather than eagerly here at
    // AssocSelect-lowering time: a VARIABLE key (docs/design/assoc-keys.md P1)
    // normalizes into the shared rt_keybuf_* scratch, and this deferred lvalue can
    // be resolved TWICE for one AssocSelect (`a[k] += 1` reads via get_ptr, then
    // writes via put_ptr) with unrelated code -- another assoc access, most
    // plainly -- possibly running in between; a span built once and cached across
    // that gap could be overwritten before the second resolution reads it. Building
    // it fresh inside each resolution keeps every rt_keybuf_begin/append/span/end
    // call self-contained, so no span the backend hands to the runtime ever
    // outlives its one consuming call. `assoc_ops` is the value element's
    // rt_elem_ops descriptor. The value element slot facts (slot_ty / four_state /
    // has_z / width / store_width / bit_off / array_ty) are filled as for a dyn
    // element. A Load resolves via rt_assoc_get_ptr (absent -> element default); a
    // Store via rt_assoc_put_ptr.
    bool            is_assoc       = false;
    llvm::Value*    assoc_handle   = nullptr;
    Index           assoc_key_arg  = Index{ 0 };
    Ref             assoc_key_type = Ref::Invalid;
    llvm::Constant* assoc_ops      = nullptr;
    // The assoc's VALUE element type, so the resolver can ask type-level questions
    // about it (an event element's Table 7-1 default is not a constant image).
    Ref             assoc_elem_type = Ref::Invalid;
    // Value element kind for a managed (string / nested-container) assoc value.
    // Set on the deferred lvalue; assoc_elem_lvalue lifts them onto the resolved
    // element lvalue (is_string / is_handle) so the Load/Store dispatch routes a
    // handle instead of a plane. Both false for an integral / real value.
    bool assoc_val_string = false;
    bool assoc_val_handle = false;
    // The array's `'{default: v}` slot rather than a keyed entry (LRM 7.9.11):
    // resolved through rt_assoc_default_ptr, which always yields a live slot, so
    // there is no key span and no found-check.
    bool assoc_default = false;
    // -- Generational write barrier (docs/design/garbage-collection.md) -------
    //
    // The class object this place lives INSIDE, as a raw body pointer, or null when
    // the place is not inside one. Non-null means a store here can put a class handle
    // into memory that a YOUNG collection does not scan: the owner may be OLD, and an
    // OLD object is treated as live-and-opaque rather than traced (Gc.h:80-95). Such a
    // store therefore needs rt_gc_remember on the owner (emit_gc_barrier).
    //
    // Set at exactly one place -- the HandleDeref that turns a handle into an object
    // lvalue -- which is what makes "no barrier for design state, statics or frame
    // locals" true by construction rather than by enumerating them: none of those
    // lvalues is rooted at a HandleDeref, so none can carry an owner. Cleared by
    // agg_member when the selected member cannot reach a class handle, so
    // `obj.count = 5` emits nothing, and carried unchanged through every element step
    // (which only extend agg_path / elem_idx) exactly as epoch_ptr is.
    //
    // The invariant, which every propagation site preserves: non-null implies a class
    // handle can land at or under this place, inside that owner.
    llvm::Value* gc_owner = nullptr;
    // Creating an entry of this assoc stores a handle into the map -- a key that holds a class
    // or event handle (rt_elem_ops carries its key shape, `assoc_key_shape`), or a value that
    // can (an entry's value is constructed, and an event's construction makes an object) -- a
    // reference the place's owner acquires even when the value stored afterwards is an int, and
    // one that no further member selection is party to. Lifted onto the assoc lvalue at
    // AssocSelect and consumed by assoc_elem_lvalue's put_ptr path, which is where the entry is
    // created.
    bool assoc_put_handle = false;
    // The place is reached through a `ref` formal, which aliases storage the callee
    // cannot attribute to an owner statically: an object's body, design state, a frame, or
    // an element of a container some object owns. `gc_ref_slot` is the aliased address
    // and `gc_ref_chain` the witness chain the call passed (null for a place that cannot
    // move), which together let the runtime find the owner when a store lands
    // (rt_gc_note_ref_store). Set only where the formal's type can hold a class handle,
    // and cleared by agg_member for a member that cannot, as `gc_owner` is. Never set
    // together with `gc_owner`: a HandleDeref starts a new place.
    llvm::Value* gc_ref_slot  = nullptr;
    llvm::Value* gc_ref_chain = nullptr;
    // The place is inside the storage of design-state signal `gc_state_sig`, whose first byte is
    // `gc_state_base`, and a class handle can land at or under it (docs/design/garbage-collection.md).
    // Such a store is logged in the card of the region it lands in (emit_gc_state_barrier).
    // Set at exactly one place, signal_lvalue; cleared by agg_member for a member that cannot reach
    // a handle; carried by carry_gc_place through every element step. For a place inside a
    // container's payload the card is the one of the outermost container, `epoch_chain.front()`.
    // Never set together with `gc_owner` or `gc_ref_slot`.
    llvm::Value* gc_state_base = nullptr;
    Signal       gc_state_sig{ 0 };
    // -- Class-property change notifier (LRM 9.4.2, docs/design/classes.md) ------
    //
    // The notifiers of the class property this place selects, or lies inside, when some
    // `@` / `wait` in the design waits on it, plus the object body they live in. Null for
    // every other place -- and null for EVERY place in a design that waits on no property,
    // which is what makes that design pay nothing.
    //
    // Set at exactly one place, agg_member, off the interned class Ref plus the
    // property's field index, and kept by every select inside an AGGREGATE property
    // (a member, an element): the property is one variable (LRM 9.4.2.2), and a store to
    // any leaf of it is a change of it. A blocking store then classifies its own old ->
    // new transition and wakes the notifiers whose edge it produced -- literally
    // service_wait_queue's job, with the waiter lists reached through the object
    // instead of through per-signal globals. A whole-object copy (AggCopy) compares the
    // bytes, and a container inside the aggregate fires on every mutation.
    const ChangeNotify* chg         = nullptr;
    llvm::Value*        chg_body    = nullptr;
    llvm::Type*         chg_body_ty = nullptr;
    // The SIGNAL whose Any bucket a mutation of this place must wake, when the
    // place defers into a container living in signal storage -- a module-level
    // assoc array, or one in a static class property's shared slot. The
    // signal-side analog of `chg`, carried onto the deferred assoc element at
    // exactly the two sites `chg` is, and consumed by notify_container_mutation.
    // `is_signal` itself cannot carry this: a deferred assoc ELEMENT is not
    // plane-addressable signal storage, and setting it would send Store servicing
    // down the mm-snapshot path with a null base.
    bool   mut_sig_valid = false;
    Signal mut_sig{ 0 };
    // A write through a `ref` formal wakes the waiters of the actual, and marks a dumped actual
    // for the VCD, at the write, by calling the wake thunk the call passed (null at run time
    // when the actual has neither):
    // `void(ptr ctx, old mm, [old z,] new mm, [new z])`. Set only on the lvalue of a scalar ref
    // formal, in a design where some ref actual has waiters or is dumped (design_ref_wake_).
    llvm::Value* ref_wake_fn  = nullptr;
    llvm::Value* ref_wake_ctx = nullptr;

    // Whether a range mask decides which of the selected bits are in range.
    bool masked() const {
        return range_mask != nullptr || dyn_sel;
    }
};

// An lvalue that can be dereferenced: the pointer its selection is rooted at, plus
// everything LValueInfo says about the selection. Every raw primitive (lv_mm_ptr,
// lower_load, lower_store, ...) takes one, so none can be handed a place whose
// select may be invalid.
struct LValue : LValueInfo {
    // Pointer to the slot struct -- or, for an unpacked-array signal, to the whole
    // `[N x slot]` storage (`elem_idx` then selects the leaf).
    llvm::Value* base = nullptr;
};

// An lvalue whose select may be invalid at run time: an element index outside its
// container or with an x/z bit, or an associative-array key that is invalid or
// absent (LRM 7.4.5, 7.8.6, 7.10.1). Reading such a place yields the element
// default (Table 7-1) and writing it does nothing, so the storage behind it must
// never be touched: with a wild index the address points at nothing.
//
// The type guarantees that, not each consumer remembering to. The pointer the
// selection is rooted at is private, so a Guarded is not an LValue: no raw
// primitive accepts one and no address can be formed from one. The three openers
// below are the only way out; each tests the verdict before it hands over an
// LValue, and a place that cannot be invalid opens at no cost, emitting exactly
// what the primitives alone would. Nor can a producer drop a verdict it was
// handed: it only ever narrows it (`require`). An LValue converts to a Guarded
// implicitly and never back (`unguarded` asserts that no verdict is carried).
//
// A constant verdict is settled when it is required, not left to the optimizer: a
// constant index inside its container adds no verdict and its place opens at no
// cost, and one outside it makes the place never valid, which the openers then
// answer with the default or with nothing, emitting no branch and no access.
class Guarded : public LValueInfo {
public:
    Guarded() = default;
    // A place that cannot be invalid.
    Guarded(const LValue& lv)
      : LValueInfo(lv)
      , base_(lv.base) {}

    // The select is valid only where `ok` holds as well. Verdicts compose -- a
    // select nested in an invalid one is invalid -- so a producer adds its own with
    // this and never assigns one. A null `ok` (an index that cannot be invalid)
    // changes nothing.
    void require(llvm::IRBuilder<>& b, llvm::Value* ok) {
        if (ok == nullptr || never_valid()) {
            return;
        }
        if (const auto* c = llvm::dyn_cast<llvm::ConstantInt>(ok)) {
            if (c->isZero()) {
                valid_ = ok;
            }
            return;
        }
        valid_ = valid_ != nullptr ? b.CreateAnd(valid_, ok) : ok;
    }

    // The i1 verdict, null for a place that cannot be invalid. Reading it opens
    // nothing; it is for a consumer deciding whether it needs a guard at all.
    llvm::Value* valid() const {
        return valid_;
    }

    // Whether the place is invalid whatever the run time holds (a constant index
    // outside its container).
    bool never_valid() const {
        const auto* c = llvm::dyn_cast_or_null<llvm::ConstantInt>(valid_);
        return c != nullptr && c->isZero();
    }

    // The same selection rooted at another pointer, verdict carried: an
    // associative-array place is rooted at its entry only once the entry resolves.
    Guarded rooted_at(llvm::Value* base) const {
        Guarded g = *this;
        g.base_   = base;
        return g;
    }

    // The place as an LValue, for one the frontend never selects with an index that
    // can be invalid (a call's out temp, a whole array handed to DPI). That is an
    // assumption about the producer, so a wrong one stops the compiler here rather
    // than the simulation later.
    LValue unguarded() const {
        assert(valid_ == nullptr && "an LValue is wanted of a place that can be invalid");
        return open();
    }

    // `emit(lv)` on the path where the place is valid, nothing on the other: a
    // write, and everything that must not happen for a dropped one (waking
    // waiters, staging a deferred record).
    template <class Emit>
    void when_valid(llvm::IRBuilder<>& b, Emit&& emit) const {
        if (never_valid()) {
            return;
        }
        const LValue lv = open();
        if (valid_ == nullptr) {
            emit(lv);
            return;
        }
        auto* fn   = b.GetInsertBlock()->getParent();
        auto* then = llvm::BasicBlock::Create(b.getContext(), "valid.do", fn);
        auto* cont = llvm::BasicBlock::Create(b.getContext(), "valid.cont", fn);
        // An invalid select (an index out of range or unknown) is the rare path, as
        // the X paths are: block placement keeps the valid path falling through.
        b.CreateCondBr(valid_, then, cont, llvm::MDBuilder(b.getContext()).createBranchWeights(1u << 20, 1));
        b.SetInsertPoint(then);
        emit(lv);
        b.CreateBr(cont);
        b.SetInsertPoint(cont);
    }

    // `read(lv)` where the place is valid and `otherwise` where not. The memory is
    // read on the valid path only; the planes of `otherwise` are those `read` returns.
    template <class Read>
    Plane read_or(llvm::IRBuilder<>& b, Read&& read, const Plane& otherwise) const {
        if (never_valid()) {
            return otherwise;
        }
        const LValue lv = open();
        if (valid_ == nullptr) {
            return read(lv);
        }
        auto* fn   = b.GetInsertBlock()->getParent();
        auto* then = llvm::BasicBlock::Create(b.getContext(), "valid.read", fn);
        auto* none = llvm::BasicBlock::Create(b.getContext(), "valid.default", fn);
        auto* cont = llvm::BasicBlock::Create(b.getContext(), "valid.cont", fn);
        b.CreateCondBr(valid_, then, none, llvm::MDBuilder(b.getContext()).createBranchWeights(1u << 20, 1));
        b.SetInsertPoint(then);
        const Plane value = read(lv);
        auto*       end   = b.GetInsertBlock();
        b.CreateBr(cont);
        b.SetInsertPoint(none);
        b.CreateBr(cont);
        b.SetInsertPoint(cont);
        const auto merge = [&](llvm::Value* read_value, llvm::Value* default_value) -> llvm::Value* {
            if (read_value == nullptr) {
                assert(default_value == nullptr && "the default has a plane the read does not");
                return nullptr;
            }
            assert(default_value != nullptr && "the read has a plane the default does not");
            auto* phi = b.CreatePHI(read_value->getType(), 2);
            phi->addIncoming(read_value, end);
            phi->addIncoming(default_value, none);
            return phi;
        };
        return { merge(value.mm, otherwise.mm), merge(value.z, otherwise.z),
                 merge(value.fp, otherwise.fp) };
    }

    // The pointer `form(lv)` computes where the place is valid and `fallback()`
    // where not, so it can be dereferenced either way: for a consumer that needs an
    // address on both paths (a `ref` bound for a whole call, a string element).
    // `fallback` runs only for a place that can be invalid, so one that cannot emits
    // no sink.
    template <class Form, class Fallback>
    llvm::Value* pointer_or(llvm::IRBuilder<>& b, Form&& form, Fallback&& fallback) const {
        if (never_valid()) {
            return fallback();
        }
        llvm::Value* ptr = form(open());
        return valid_ == nullptr ? ptr : b.CreateSelect(valid_, ptr, fallback());
    }

private:
    LValue open() const {
        LValue lv;
        static_cast<LValueInfo&>(lv) = *this;
        lv.base                      = base_;
        return lv;
    }

    llvm::Value* base_  = nullptr;
    llvm::Value* valid_ = nullptr;
};

// Why a container handle pointer is being taken (lv_handle_ptr).
//
// Not cosmetic and not defaulted: `Mutate` is where a waited-on CONTAINER class
// property fires its change notifier (LRM 9.4.3), so every call site -- present
// and future -- has to answer the question. That is what keeps the mutation
// surface closed, since a mutation classified as a read is a permanent park.
enum class HandleUse : uint8_t {
    // The container's contents are only read through this pointer. Resolves an
    // absent associative-array entry with get_ptr, creating nothing (LRM 7.8.6).
    Read,
    // The op about to run replaces, extends, shrinks or reorders the container.
    Mutate,
    // Addressing a place INSIDE the container, or handing the pointer to someone
    // who mutates LATER. Resolves for write, like `Mutate`, but fires nothing:
    // whoever performs the mutation notifies at the point it happens.
    Place,
};

// Why an rt_string handle pointer is being taken (lv_string_ptr).
//
// The same device HandleUse is, for the same reason and with the same absence of a
// default. A waited-on STRING class property fires its change notifier from a
// content comparison bracketing the write (LRM 9.4.2 / 6.16), so every call site
// has to say whether it is about to write; `Write` is checked against an open
// bracket, so a site that forgets one fails loudly at compile time instead of
// parking a waiter forever.
enum class StringUse : uint8_t {
    // The characters are only read through this pointer.
    Read,
    // The op about to run replaces the string's content. Must sit inside a
    // str_chg_snapshot / str_chg_after bracket.
    Write,
    // Handing the pointer to someone who writes LATER -- a `ref` / `out` / `inout`
    // formal, a forwarded concat target, an NBA staging record. Fires nothing here:
    // whoever performs the write notifies, or the call bracket does.
    Place,
};

} // namespace clotho::ir::backend
