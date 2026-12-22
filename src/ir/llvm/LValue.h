// Places a store or load resolves to, and how an access uses them.

#pragma once

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/MDBuilder.h>

#include "ir/Ir.h"
#include "ir/Module.h"
#include "ir/llvm/Plane.h"

namespace clotho::ir::backend {

struct BoundsCheck {
    // i1: in-range verdict; built from the same predicate the LRM behavior uses.
    llvm::Value* inrange = nullptr;
    llvm::Value* index = nullptr;
    // i1: index carried x/z bits, making `index` meaningless. Null for 2-state expressions.
    llvm::Value* unknown = nullptr;
    // i64: runtime size. Null for a declared range.
    llvm::Value* extent = nullptr;
    // i1: only part of an indexed part-select fell outside (LRM 11.5.1 keeps the
    // in-range bits). Null for an all-or-nothing access.
    llvm::Value* partial = nullptr;
    llvm::Constant* site = nullptr;
};

// Runtime-offset bit/part select threshold (above: word-indexed helper; at or below: inline shift).
constexpr uint32_t wide_dyn_select_bits = 256;

// Multiply/divide/modulo threshold (above: runtime helpers; at or below: LLVM native lowering).
constexpr uint32_t wide_arith_bits = 128;

// One selection between the storage a place is rooted at and the place itself.
struct PathStep {
    enum class Kind : uint8_t {
        Field,   // a struct or class member; `index` is a constant
        Element, // one element of a fixed array
        Slice,   // the run of elements starting at `index`; an Element after it counts from there
    };
    Kind         kind;
    llvm::Value* index; // never null; position 0 is a step like any other
};

// A resolved assignment target without the pointer it is rooted at. Nothing here
// can be dereferenced: an LValue adds the root pointer and a Guarded keeps it private.
struct LValueInfo {
    llvm::StructType* slot_ty = nullptr;
    bool four_state = true;
    // 4-state slot not proven never-z. Stores drop the z plane when false.
    bool has_z = true;
    // The selections applied to the storage at `base`, outermost first; empty when the
    // place is that storage itself. An element of a container is not a step: `base` is
    // the element's own address.
    std::vector<PathStep> path;
    // Type of the storage at `base`; set wherever a step can be added.
    llvm::Type*  root_ty     = nullptr;
    uint32_t     store_width = 0;
    llvm::Value* bit_off = nullptr;
    uint32_t width = 0;
    // In-range mask (LRM 11.5.1). Null when all selected bits are in range or none is.
    llvm::Value* range_mask = nullptr;
    // range_mask covers the whole enclosing window; a write must narrow it to its own bits.
    bool range_mask_outer = false;
    // Runtime-index select shifted inline. sel_off/sel_width/sel_base/sel_cwidth record the bounds;
    // dyn_fast means every level lies inside the vector.
    bool         dyn_sel   = false;
    bool         dyn_fast  = false;
    llvm::Value* sel_off   = nullptr;
    uint32_t     sel_width = 0;
    // i1: every dynamic select so far has a valid index. Null before any dynamic select.
    llvm::Value* nest_valid = nullptr;
    // Runtime-offset select too wide to shift inline; uses rt_wide_sel/rt_wide_ins.
    // sel_unknown replaces range_mask.
    bool         wide_dyn    = false;
    llvm::Value* sel_base    = nullptr;
    uint32_t     sel_cwidth  = 0;
    llvm::Value* sel_unknown = nullptr;
    // A module signal (not a frame local). `sig` is meaningful only then.
    bool   is_signal = false;
    Signal sig{ 0 };
    // Virtual interface context record (LRM 25.9). `sig` is a representative of the member;
    // this pointer gives the instance that actually owns the storage. Null for ordinary signals.
    llvm::Value* vif_ctx = nullptr;
    // String target: widths, bit_off, and has_z are meaningless.
    bool is_string = false;
    // Handle leaf in an aggregate or class body; plane Load/Store traps.
    bool is_handle = false;
    // Element type. Only set for a container element, not a handle leaf inside an aggregate.
    Ref handle_type{};
    // Queue bound from a `ref` formal's actual (i64, 0 = unbounded). Null for other queues.
    llvm::Value* queue_bound = nullptr;
    // Inside storage laid out by agg_storage_ty rather than by a signal's own slot type.
    bool is_agg = false;
    // An is_agg place that has reached a scalar/string leaf.
    bool agg_leaf = false;
    // Always empty unless --sanitize=bounds is on; byte-identical code without it.
    std::vector<BoundsCheck> bounds_checks;
    // Relocation-epoch witnesses of the containers this place is nested inside,
    // OUTERMOST FIRST; empty when the place is stable. A chain (not a single
    // pointer) because level n's witness lives in level n-1's buffer, so it is
    // only safe to read after the outer check passes.
    std::vector<llvm::Value*> epoch_chain;
    // An associative-array element target (LRM 7.8/7.9). The element pointer is
    // not yet resolved: get_ptr (read) vs put_ptr (write) depends on Load/Store
    // context. The key is normalized inside assoc_elem_lvalue rather than here
    // because a variable key normalizes into shared scratch that a second resolution
    // of the same AssocSelect could overwrite. A Load resolves via rt_assoc_get_ptr
    // (absent -> element default); a Store via rt_assoc_put_ptr.
    bool            is_assoc       = false;
    llvm::Value*    assoc_handle   = nullptr;
    Index           assoc_key_arg  = Index{ 0 };
    Ref             assoc_key_type = Ref::Invalid;
    llvm::Constant* assoc_ops      = nullptr;
    // Value element type; event's Table 7-1 default is not a constant image.
    Ref             assoc_elem_type = Ref::Invalid;
    // Both false for integral/real values.
    bool assoc_val_string = false;
    bool assoc_val_handle = false;
    // The array's `'{default: v}` slot rather than a keyed entry (LRM 7.9.11):
    // resolved through rt_assoc_default_ptr, which always yields a live slot, so
    // there is no key span and no found-check.
    bool assoc_default = false;
    // The place is the receiver of a delete method: resolving it for write changes the
    // entry that is there and allocates none (LRM 7.8.7).
    bool assoc_erase = false;
    // -- Generational write barrier -------
    //
    // Owner object body pointer; non-null means a store may need rt_gc_remember.
    // Set at exactly one place (HandleDeref); cleared by agg_member for non-handle-reaching members.
    llvm::Value* gc_owner = nullptr;
    bool assoc_put_handle = false;
    // `ref` formal aliasing unknown storage. Never set together with gc_owner.
    llvm::Value* gc_ref_slot  = nullptr;
    llvm::Value* gc_ref_chain = nullptr;
    // Design-state signal whose storage this place is inside; stores log a GC card.
    // Never set together with gc_owner or gc_ref_slot.
    llvm::Value* gc_state_base = nullptr;
    Signal       gc_state_sig{ 0 };
    // -- Class-property change notifier (LRM 9.4.2) ------
    //
    // Set at exactly one place (agg_member). Property is one variable (LRM 9.4.2.2).
    const ChangeNotify* chg         = nullptr;
    llvm::Value*        chg_body    = nullptr;
    llvm::Type*         chg_body_ty = nullptr;
    // Signal whose Any bucket a mutation must wake when deferring into signal storage.
    // Cannot use is_signal: a deferred assoc element is not plane-addressable signal storage.
    bool   mut_sig_valid = false;
    Signal mut_sig{ 0 };
    // Wake thunk a `ref` write calls. Null when the actual has no waiters or VCD (design_ref_wake_).
    llvm::Value* ref_wake_fn  = nullptr;
    llvm::Value* ref_wake_ctx = nullptr;

    bool masked() const {
        return range_mask != nullptr || dyn_sel;
    }

    // Selects an element or a slice of the array this place is. A slice is still an
    // array of the same dimension, so a position in it adds to its start.
    void select_position(llvm::IRBuilder<>& b, PathStep::Kind kind, llvm::Value* pos) {
        assert(kind != PathStep::Kind::Field && "a member is not a position");
        if (!path.empty() && path.back().kind == PathStep::Kind::Slice) {
            path.back() = { kind, b.CreateAdd(path.back().index, pos) };
            return;
        }
        path.push_back({ kind, pos });
    }

    // Only member selects: a static leaf commits via the block-commit shadow.
    bool only_fields() const {
        return std::ranges::all_of(path, [](const PathStep& s) { return s.kind == PathStep::Kind::Field; });
    }
};

struct LValue : LValueInfo {
    // Pointer to the storage `path` selects from.
    llvm::Value* base = nullptr;
};

// An lvalue whose select may be invalid at run time (LRM 7.4.5, 7.8.6, 7.10.1).
// The pointer is private: no raw primitive accepts a Guarded and no address can
// be formed from one. This guarantees invalid places are never dereferenced.
// A constant verdict is settled immediately, not left to the optimizer.
class Guarded : public LValueInfo {
public:
    Guarded() = default;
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

    llvm::Value* valid() const {
        return valid_;
    }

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
    template<class Emit>
    void when_valid(llvm::IRBuilder<>& b, Emit&& emit) const {
        // Must skip statically-invalid bodies: block_register coalesces NBA enqueues
        // per source segment, so emitting in a dead arm drops later live NBAs.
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

    template<class Read>
    Plane read_or(llvm::IRBuilder<>& b, Read&& read, const Plane& otherwise) const {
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
    template<class Form, class Fallback>
    llvm::Value* pointer_or(llvm::IRBuilder<>& b, Form&& form, Fallback&& fallback) const {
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

// Not defaulted: `Mutate` fires a class-property change notifier (LRM 9.4.3);
// every call site must state the intent.
enum class HandleUse : uint8_t {
    Read,
    Mutate,
    // Handing the pointer to someone who mutates LATER; fires nothing here.
    Place,
};

// Not defaulted: `Write` checks against a str_chg bracket (LRM 9.4.2 / 6.16);
// a site that forgets the bracket fails at compile time.
enum class StringUse : uint8_t {
    Read,
    // The op about to run replaces the string's content. Must sit inside a
    // str_chg_snapshot / str_chg_after bracket.
    Write,
    // Handing the pointer to someone who writes LATER; fires nothing here.
    Place,
};

} // namespace clotho::ir::backend
