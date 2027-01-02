// Places a store or load resolves to, and how an access uses them.

#pragma once

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

#include <llvm/IR/MDBuilder.h>

#include "ir/Ir.h"
#include "ir/Module.h"
#include "ir/llvm/LlvmBuilder.h"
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

// What an access or a wake acts on: a signal the code reaches itself, or a member reached
// through a virtual interface handle (LRM 25.9), with the instance record the handle names.
// A member can be another signal in each instance, which only the record tells, so the
// routines that form an address or wake a waiter take a Target and not a Signal.
class Target {
public:
    Target() = default;
    explicit Target(Signal sig)
      : rep_(sig) {}

    // The signal, or the representative of the member: for facts about the type and the
    // analyses, which every signal a member can be has alike.
    Signal rep() const {
        return rep_;
    }
    // Null when not through a handle.
    llvm::Value* record() const {
        return record_;
    }
    // With a record: the member in Module::vif_slots, kNoVifSlot for a state signal every
    // instance defines itself.
    uint32_t slot() const {
        return slot_;
    }
    // The same member of the handle whose record `record` is in another function.
    Target in(llvm::Value* record) const {
        assert(record_ != nullptr && record != nullptr && "only a handle's record is replaced");
        return { record, slot_, rep_ };
    }

private:
    friend class BodyEmitter; // BodyEmitter::handle_target checks the slot
    Target(llvm::Value* record, uint32_t slot, Signal rep)
      : rep_(rep)
      , record_(record)
      , slot_(slot) {}

    Signal       rep_{ 0 };
    llvm::Value* record_ = nullptr;
    uint32_t     slot_   = kNoVifSlot;
};

// A resolved assignment target without the pointer it is rooted at. Nothing here
// can be dereferenced: an LValue adds the root pointer and a Guarded keeps it private.
struct LValueInfo {
    // The type of the storage selected so far, bit and part selects aside; for a slice, of
    // the array it is cut from. A select takes the type of what it selects from here, never
    // from the type its instruction names.
    Ref               type       = Ref::Invalid;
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
    Target sig;
    // String target: widths, bit_off, and has_z are meaningless.
    bool is_string = false;
    // Handle leaf in an aggregate or class body; plane Load/Store traps.
    bool is_handle = false;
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
    // Inside an entry of an associative array, whose waiters were told when the entry was
    // found: the operation does not tell them again.
    bool in_entry = false;
    // -- Generational write barrier -------
    //
    // Owner object body pointer; non-null means a store may need rt_gc_remember.
    // Set at exactly one place (HandleDeref); cleared by agg_member for non-handle-reaching members.
    llvm::Value* gc_owner = nullptr;
    // `ref` formal aliasing unknown storage. Never set together with gc_owner.
    llvm::Value* gc_ref_slot  = nullptr;
    llvm::Value* gc_ref_chain = nullptr;
    // Design-state signal whose storage this place is inside; stores log a GC card.
    // Never set together with gc_owner or gc_ref_slot.
    llvm::Value* gc_state_base = nullptr;
    Target       gc_state_sig;
    // -- Class-property change notifier (LRM 9.4.2) ------
    //
    // Set at exactly one place (agg_member). Property is one variable (LRM 9.4.2.2).
    const ChangeNotify* chg         = nullptr;
    llvm::Value*        chg_body    = nullptr;
    llvm::Type*         chg_body_ty = nullptr;
    // Signal whose Any bucket a change of the associative array this place is inside must wake.
    // Cannot use is_signal: an entry is not plane-addressable signal storage.
    bool   mut_sig_valid = false;
    Target mut_sig;
    // Wake thunk a `ref` write calls. Null when the actual has no waiters or VCD (design_ref_wake_).
    llvm::Value* ref_wake_fn  = nullptr;
    llvm::Value* ref_wake_ctx = nullptr;

    bool masked() const {
        return range_mask != nullptr || dyn_sel;
    }

    // Selects an element or a slice of the array this place is. A slice is still an
    // array of the same dimension, so a position in it adds to its start.
    void select_position(LlvmBuilder& b, PathStep::Kind kind, llvm::Value* pos) {
        assert(kind != PathStep::Kind::Field && "a member is not a position");
        if (!path.empty() && path.back().kind == PathStep::Kind::Slice) {
            path.back() = { kind, b.CreateAdd(path.back().index, pos) };
            return;
        }
        path.push_back({ kind, pos });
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
    void require(LlvmBuilder& b, llvm::Value* ok) {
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
    void when_valid(LlvmBuilder& b, Emit&& emit) const {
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
    Plane read_or(LlvmBuilder& b, Read&& read, const Plane& otherwise) const {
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
    llvm::Value* pointer_or(LlvmBuilder& b, Form&& form, Fallback&& fallback) const {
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

// What an operation does to the place it names, which decides what an absent entry of an
// associative array on the way there becomes (LRM 7.8.6, 7.8.7), and whether element [$+1]
// of a queue is appended (7.10.1).
enum class Access : uint8_t {
    // Reads, and allocates nothing.
    Read,
    // Writes the place, and allocates the entry or appends the element.
    Create,
    // Passes the place by reference. It allocates the entry (LRM 7.8.7) and appends nothing:
    // passing a reference is not a write (docs/LRM_NOTES.md, note 226).
    Reference,
    // Changes the place if it is there, and allocates nothing.
    Existing,
    // Only asks whether a store to the place would take effect, so it allocates, wakes
    // and reports nothing. An entry that a store would allocate is valid, and the path
    // below it continues from what that entry would hold.
    Probe,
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
