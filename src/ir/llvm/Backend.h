// Internal to the LLVM backend: the Backend class and the value helpers its files share.
// Only src/ir/llvm/*.cpp include this.

#pragma once

#include "ir/LlvmBackend.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <chrono>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <ankerl/unordered_dense.h>

#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>

#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/MDBuilder.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/ModuleSlotTracker.h>
#include <llvm/IR/Type.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Linker/Linker.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/Transforms/Utils/Local.h>

#include "ir/Analysis.h"
#include "ir/InternPool.h"
#include "ir/Ir.h"
#include "ir/TypeModel.h"
#include "ir/Typing.h"
#include "runtime/Gc.h"
#include "runtime/Runtime.h"
#include "runtime/Trace.h"

// LLVM backend rationale.
//
// 4-state lowering (must/may/z, three planes). Each bit is carried as a pair of
// monotone planes plus a z marker:
//   * `must` — the bit is definitely 1.
//   * `may`  — the bit could be 1.
//   * `z`    — the bit is high-impedance (collapses to X for logic).
// Per bit: 0 = (must 0, may 0), 1 = (must 1, may 1), X = (must 0, may 1); the
// invariant is must => may. Z is encoded as X in must/may with its z plane set.
// This makes the common logic ops monotone and cheap: AND/OR are just per-plane
// &/|, NOT is a swap+complement. The z plane passes through loads/stores and is
// cleared by the logic ops (their result is never Z).
// To reconstruct canonical 4-state when needed: xz = must ^ may, val = must.
//
// Z elision. The may-z analysis (Analysis.h) proves most signals can never carry a
// z bit; a proven never-z signal stores no z word in its slot (see slot_type)
// and its loads materialize a constant-zero z plane instead. SSA values,
// function ABIs, and frame locals keep their z plane regardless — the zero
// constants fold in LLVM — so only persistent storage changes shape.
//
// State / ABI. Signals are persistent module state laid out with LLVM's type
// system. Every signal owns a `{ i(2W) must|may, iW z }` slot struct — without
// the z word when the signal is proven never-z (an
// unpacked-array signal an `[N x slot]` of leaf slots); every module definition
// gets one identified struct type listing its scope's slots followed by one
// field per child instance (the child definition's struct, replicated per
// instantiation); the root `%clotho.state` composes the top-level instances
// plus the NBA shadow region. Each process takes a `ptr` to the root and
// reaches a field through constant-index GEPs, so LLVM computes and owns all
// offsets/padding (the module carries the target's DataLayout).
//
// Inferred types. The IR stores no per-instruction result type; the shared
// typing (ir/Typing.h) derives width / domain / signedness for each value from
// its operands and declared types, the same derivation the IR verifier checks.
//
// Scope (initial). Nonblocking assignment is lowered identically to blocking
// (no two-phase next-state staging yet); event / sensitivity gating is left
// to a future top-level sim loop; Arg / Ret (functions, tasks), unpacked arrays
// and memories are unsupported and rejected.

namespace clotho::ir::backend {

// A lowered value. A 2-state value is one iW in `mm`. A 4-state value packs the
// must/may planes into one i(2W) integer (low W bits = must / definitely 1, high W
// bits = may / could be 1) and keeps a separate iW `z` (high-impedance marker); the
// packing lets the monotone ops (AND/OR/NOT, select) act on both planes with a
// single instruction.
//
// The plane does not say which it is. The domain is its IR type's (`four_state`),
// the single source of truth, and whoever reads a plane passes it: the accessors
// (must_of / may_of / width_of / any_unknown) and every operator take it from the
// operand's type, and an operator never converts its operands. Storage and the call
// ABI hold a value in the encoding of its type's domain too: a 2-state signal,
// local, member or element is the native iW slot.
struct Plane {
    llvm::Value* mm = nullptr; // 4-state: i(2W) [0,W) must, [W,2W) may. 2-state: iW value.
    llvm::Value* z  = nullptr; // 4-state z plane (iW), or null when never-z. Null for 2-state.
    // Real / shortreal value (double / float). Exactly one of fp and mm is set:
    // a real SSA value carries fp only; its storage form is the raw bit pattern
    // in a 2-state slot (see the real helpers).
    llvm::Value* fp = nullptr;
};

// Single-bit 4-state truth tables, packed into one i32 immediate so a width-1 op
// is a shift+mask instead of an unpack/recombine. A 2-bit `code` carries one bit
// in the Plane encoding: bit0 = must, bit1 = may. Legal codes are 00=0, 11=1,
// 10=X; 01 violates must=>may and is unreachable at runtime.
//
// build_lut packs the 16 (a, b) outcomes at bit (((a<<2)|b)<<1). Illegal operand
// codes fill 0: LLVM has no per-bit poison, and the slot is never indexed because
// the invariant holds, so a harmless 2-state value is fine.
using code = unsigned;

constexpr bool legal(code c) {
    return c != 0b01;
}

template <class F>
constexpr uint32_t build_lut(F f) {
    uint32_t t = 0;
    for (code a = 0; a < 4; ++a) {
        for (code b = 0; b < 4; ++b) {
            const code o = legal(a) && legal(b) ? f(a, b) & 0b11u : 0u;
            t |= o << (((a << 2) | b) << 1);
        }
    }
    return t;
}

// XOR is non-monotone (X ^ anything = X), so the result is X iff either operand
// is X, else the must-bit xor. Same logic as the wide path, evaluated at compile
// time over the 2-bit domain.
constexpr code xor4(code a, code b) {
    const code u = ((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u; // either X -> X
    const code k = (a ^ b) & 1u;                           // value: must ^ must
    return (((u | k) & 1u) << 1) | (~u & k & 1u);          // (may<<1) | must
}

constexpr uint32_t XOR1_LUT = build_lut(xor4); // 0x23A200E0

// 1-bit add/sub truncate the carry/borrow, so the result is the sum bit a^b;
// like all arithmetic, any X operand makes it X. That is exactly the XOR table,
// but derive it independently from the addition so a future encoding change is
// caught rather than silently aliasing.
constexpr code add4(code a, code b) {
    const code u = ((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u; // either X -> X
    const code k = ((a & 1u) + (b & 1u)) & 1u;             // sum bit: must + must
    return (((u | k) & 1u) << 1) | (~u & k & 1u);          // (may<<1) | must
}

constexpr uint32_t ADD1_LUT = build_lut(add4);
static_assert(ADD1_LUT == XOR1_LUT, "1-bit add must equal 1-bit xor");

// 1-bit subtract truncates the borrow, so the result is a^b — again the XOR
// table. Derived from subtraction and asserted equal.
constexpr code sub4(code a, code b) {
    const code u = ((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u; // either X -> X
    const code k = ((a & 1u) - (b & 1u)) & 1u;             // difference bit
    return (((u | k) & 1u) << 1) | (~u & k & 1u);
}

constexpr uint32_t SUB1_LUT = build_lut(sub4);
static_assert(SUB1_LUT == XOR1_LUT, "1-bit sub must equal 1-bit xor");

// 1-bit multiply: the value is a&b, but multiply is arithmetic, so any X operand
// makes the result X (0*x = x, unlike the monotone bitwise AND where 0&x = 0).
// Distinct table.
constexpr code mul4(code a, code b) {
    const code u = ((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u; // arith rule: any X -> X
    const code k = (a & 1u) & (b & 1u);                    // product bit: must * must
    return (((u | k) & 1u) << 1) | (~u & k & 1u);
}

constexpr uint32_t MUL1_LUT = build_lut(mul4); // 0xE0A20020
static_assert(MUL1_LUT != XOR1_LUT, "1-bit mul must differ from xor (0*x = x, not 0)");

// 1-bit divide: a/1 = a, but a zero divisor is X (like any divide-by-zero) and
// any X operand is X. `~b & 1` is the divisor-known-zero term.
constexpr code div4(code a, code b) {
    const code uz = (((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u) | (~b & 1u); // X or b==0
    const code k  = a & 1u;                                               // a / 1 = a
    return (((uz | k) & 1u) << 1) | (~uz & k & 1u);
}

constexpr uint32_t DIV1_LUT = build_lut(div4); // 0xE2A20022

// 1-bit modulo: a % 1 = 0 always; a zero divisor is X; any X operand is X.
constexpr code mod4(code a, code b) {
    const code uz = (((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u) | (~b & 1u); // X or b==0
    const code k  = 0u;                                                   // a % 1 = 0
    return (((uz | k) & 1u) << 1) | (~uz & k & 1u);
}

constexpr uint32_t MOD1_LUT = build_lut(mod4); // 0x22A20022
static_assert(DIV1_LUT != MOD1_LUT, "1-bit div (=a) and mod (=0) must differ");

// 1-bit power (unsigned): exp 0 -> 1, else base^1 = base; any X operand is X.
constexpr code pow4(code a, code b) {
    const code u = ((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u;
    const code k = (b & 1u) ? (a & 1u) : 1u;                              // b ? a : 1
    return (((u | k) & 1u) << 1) | (~u & k & 1u);
}

constexpr uint32_t POW1_LUT = build_lut(pow4); // 0xE3A20023

// 1-bit == is XNOR of the value bits (equal -> 1), with the X rule (any X -> X).
// This is the X-propagating `==`/`!=`, not the case operators `===`/`!==`.
constexpr code eq4(code a, code b) {
    const code u = ((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u;  // either X -> X
    const code k = (~((a & 1u) ^ (b & 1u))) & 1u;           // a == b
    return (((u | k) & 1u) << 1) | (~u & k & 1u);
}

constexpr uint32_t EQ1_LUT = build_lut(eq4); // 0xE0A20023

// 1-bit != is the value xor, with the X rule — the same table as XOR.
constexpr code ne4(code a, code b) {
    const code u = ((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u;
    const code k = ((a & 1u) ^ (b & 1u)) & 1u;              // a != b
    return (((u | k) & 1u) << 1) | (~u & k & 1u);
}

constexpr uint32_t NE1_LUT = build_lut(ne4);
static_assert(NE1_LUT == XOR1_LUT, "1-bit != must equal 1-bit xor");

// 1-bit bitwise xnor is ~(a ^ b) with the X rule — the same table as ==.
constexpr code bxnor4(code a, code b) {
    const code u = ((a ^ (a >> 1)) | (b ^ (b >> 1))) & 1u;
    const code k = (~((a & 1u) ^ (b & 1u))) & 1u;          // ~(a ^ b)
    return (((u | k) & 1u) << 1) | (~u & k & 1u);
}

constexpr uint32_t BXNOR1_LUT = build_lut(bxnor4);
static_assert(BXNOR1_LUT == EQ1_LUT, "1-bit xnor must equal 1-bit ==");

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
    // ordinary signal, whose owner is fixed at compile time.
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
    // A write through a `ref` formal wakes the waiters of the actual at the write, by calling the
    // wake thunk the call passed (null at run time when the actual has none):
    // `void(ptr ctx, old mm, [old z,] new mm, [new z])`. Set only on the lvalue of a scalar ref
    // formal, in a design where some ref actual has waiters (design_ref_wake_).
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

// A scalar / string leaf of an aggregate signal reachable by a STATIC path
// (struct fields only, never an array index), so its location is a compile-time
// constant GEP. Used for nonblocking staging: the block-commit path can shadow
// and commit these leaves because their addresses are known. A leaf under an
// array dimension is not static (its element index is runtime) and takes the
// deferred path instead, so it is not listed here.
struct AggLeaf {
    // Constant GEP field indices from the aggregate storage root to this leaf
    // slot (each a struct field index; no array indices by construction).
    std::vector<uint32_t> path;
    llvm::StructType*     slot_ty    = nullptr;
    uint32_t              width      = 0;
    bool                  four_state = false;
    bool                  has_z      = false;
    bool                  is_string  = false;
    // Shadow-struct field indices for nonblocking staging (mm plane, and z plane
    // when has_z), assigned in build_state_layout when the aggregate is an NBA
    // target. Unused otherwise.
    uint32_t sh_mm_field = 0;
    uint32_t sh_z_field  = 0;
};

// Per-signal placement in the state struct plus its cached layout facts. A
// signal owns one `{ i(2W) must|may, iW z }` slot struct (an unpacked array an
// `[elem_count x slot]` of leaf slots), reached from the root state pointer by
// the constant GEP field indices in `path`.
struct SignalSlot {
    // The leaf slot type `{ i(2W), iW }` (of the element, for a memory).
    llvm::StructType* slot_ty = nullptr;
    // The signal's whole storage: slot_ty, or `[elem_count x slot_ty]`.
    llvm::Type* storage_ty = nullptr;
    // GEP field indices from the root state struct to this signal's storage.
    std::vector<uint32_t> path;
    uint32_t width      = 0;
    // The domain of the signal's type: a 2-state slot is the native `{ iW }`, a
    // 4-state one packs must|may into `i(2W)`, with a z word unless proven never-z.
    bool     four_state = false;
    // Whether the slot stores a z word: a 4-state signal that may carry z
    // (compute_may_z), is passed by pointer (ptr_arg) or is reached through a
    // virtual interface. A never-z 4-state slot is just `{ i(2W) }`; a 2-state
    // slot never has one.
    bool has_z = true;
    // Powers up as z rather than x: an undriven 4-state net (LRM 6.6). Implies
    // has_z (undriven nets are a may-z seed).
    bool init_z = false;
    // Per-bit power-on z mask for a PARTIALLY-driven 4-state net: bit set
    // == undriven == powers on z (its driven bits keep the x default, overwritten
    // by their self-start driver at t0). Empty unless the net is partially driven
    // (compute_partial_undriven); the z-plane initializer uses it in place of the
    // whole-signal init_z / zero. Implies has_z. For an unpacked array the mask
    // spans every leaf, bit `leaf ordinal * width + bit` (emit_array_init).
    std::vector<uint64_t> undriven_mask;
    // Leaf element is real / shortreal: the slot stores the IEEE-754 bit
    // pattern in a 2-state word (has_z is false, four_state is false).
    bool is_real = false;
    // Unpacked array (memory): `width` is the leaf element width; `elem_count`
    // the total leaf-element count (product of all dimensions).
    bool     is_array   = false;
    uint32_t elem_count = 0;
    // Nonblocking-assignment staging. Set only for signals that are NBA targets.
    // A target gets shadow `i(2W)` / `iW` fields mirroring its live slot in the
    // root's shadow struct; a target with any dynamic (runtime-indexed) select site
    // also gets an iW dirty mask field. The sh_* members are field indices into the
    // shadow struct.
    bool     nba           = false;
    bool     nba_partial   = false;
    // Any bit/part-select NBA site with a runtime index/offset (BitSelect /
    // DynPartSelect). Such a signal carries a runtime dirty-mask shadow field
    // (sh_mask_field); a static-only partial target instead gets a compile-time
    // constant mask baked into its per-block commit code, no field.
    bool     nba_dyn       = false;
    // Scalar (non-array) NBA target committed per straight-line block (whole and
    // partial alike). False only for array-element targets, which use the runtime
    // deferred queue.
    bool     nba_block     = false;
    // Array-element NBA target with any within-element bit/part-select site: its
    // deferred records carry a per-write mask (whole-element sites store all-ones).
    // A memory written only whole-element (mem[i] <= x) needs no mask.
    bool     arr_masked    = false;
    // Nonblocking intra-assignment target (`x <= #d y` / `x <= @e y`) with any
    // site that writes less than the whole destination: its deferred records
    // carry a per-write mask and the commit does a read-modify-write. Set by
    // classify_intra_target, which applies the masking rule of the shape's
    // plain-NBA sibling (nba_partial for a scalar, arr_masked / agg_masked for an
    // array element or aggregate leaf).
    bool     intra_masked  = false;
    // Nonblocking intra-assignment target whose destination is NOT a link-time
    // constant address: a member written through a virtual interface handle, where
    // the handle picks the instance. Its deferred records carry the resolved
    // destination pointer (and the instance context for the wake) the way an array
    // element's do, and emit_intra_commit loads them per record instead of hoisting
    // storage_ptr. Set by classify_intra_target from vif_rec, the same fact that
    // routes the member's PLAIN NBA to the pointer-carrying array queue.
    //
    // LRM 10.4.2 is what makes this the semantics and not an optimization: "If
    // variable_lvalue requires an evaluation, such as an index expression, class
    // handle, or virtual interface reference, it shall be evaluated at the same
    // time as the expression on the right-hand side." Capturing the resolved
    // destination at arm time IS that rule.
    bool     intra_ptr     = false;
    // Longest `<= @(a or b)` trigger list over the sites targeting this signal.
    // 0 or 1 means every site names one trigger, and the record carries no trigger
    // array at all -- byte-identical codegen to before multi-trigger support. Above
    // that, each record holds the dense ids IT registered on, so the first trigger
    // to mature it can take it off the others (rt_intra_event_register_group).
    uint32_t intra_trigs   = 0;
    uint32_t sh_mm_field   = 0;
    uint32_t sh_z_field    = 0;
    uint32_t sh_mask_field = 0;
    // The signal's fields of the block shadow are contiguous in its instance's
    // shadow struct: `sh_count` of them from `sh_first` (a scalar's mm plane, then
    // its z plane and its dirty mask as it has them; an aggregate target's leaves'
    // planes in order). 0 for a signal that stages nothing there.
    uint32_t sh_first = 0;
    uint32_t sh_count = 0;
    // A string (or array-of-string) signal: the slot is an opaque rt_string
    // handle (`clotho.string`), has_z is false, and `nba` is never set (the
    // frontend rejects nonblocking assignment to strings).
    bool is_string = false;
    // An aggregate signal (its type contains an unpacked struct at some nesting
    // depth): `storage_ty` is the recursive mirror built by agg_storage_ty
    // (nested StructType / ArrayType / leaf slots), addressed by a GEP path
    // (LValue::agg_path) that a MemberSelect / ElemSelect chain composes. `slot_ty`
    // is null and `width` unused (an aggregate has no flat value); whole-object
    // ops decompose in the frontend. `static_leaves` lists the scalar/string
    // leaves reachable by a struct-field-only (static) path, used for nonblocking
    // staging (a leaf under an array is runtime and takes the deferred path).
    bool                  is_agg = false;
    std::vector<AggLeaf>  static_leaves;
    // The signal's interned IR type (aggregate recursion needs it: emit_agg_init,
    // the deferred-runtime-index guard). Set for every slot.
    Ref ir_type = Ref::Invalid;
    // An aggregate nonblocking target: static leaves are committed from an
    // aggregate shadow (each static leaf owns a shadow slot); the block-commit
    // BlockSig `mask` is reinterpreted as a static-leaf-set (bit k = leaf k
    // written). Set by nba_classify; implies `nba` and `nba_block`.
    bool nba_agg = false;
    // Any deferred aggregate NBA site is a partial (bit/part-select) leaf write:
    // its records carry a per-plane mask and the commit does a byte-wise masked
    // read-modify-write instead of a memcpy (mirrors `arr_masked`). Whole-leaf
    // writes to a masked aggregate use an all-ones mask.
    bool agg_masked = false;
    // A dynamic-array signal: the slot is an opaque rt_dynarr handle
    // (`clotho.dynarr`), has_z is false. Elements live in its heap buffer,
    // reached by the ElemSelect dynarr path; the handle powers on { null, 0 }
    // (an empty array) and is freed at teardown.
    bool is_dynarr = false;
    // A queue signal: the slot is an opaque rt_queue ring handle
    // (`clotho.queue`), has_z is false. Elements live in its heap ring buffer,
    // reached by the ElemSelect queue path; the handle powers on
    // { null, 0, 0, 0 } (an empty queue) and is freed at teardown.
    bool is_queue = false;
    // An associative-array signal: the slot is an opaque rt_assoc handle
    // (`clotho.assoc`), has_z is false. Entries live in its heap map, reached by
    // the AssocSelect path; the handle powers on { null } (an empty map) and is
    // freed at teardown.
    bool is_assoc = false;
    // Index of the instance-scope anchor this signal is addressed through
    // (Anchor / storage_ptr); no_anchor for an unscoped root-level signal,
    // which is addressed directly off @clotho.state.
    static constexpr uint32_t no_anchor = ~0u;
    uint32_t anchor = no_anchor;
    // Index of this signal's first container flag byte among its region's (Gc.h, rt_gc_roots),
    // one byte for each RT_GC_CFLAG_BYTES of its storage; no_flags unless it holds a container
    // that can reach a class handle.
    static constexpr uint32_t no_flags   = ~0u;
    uint32_t                  cflag_base = no_flags;
    // A nonblocking target some virtual interface writes (LRM 25.9). Its writes
    // defer a record carrying the destination pointer AND the instance context,
    // instead of the per-signal block shadow: a handle supplies only a
    // representative of the member, so two handles naming twin instances would
    // stage into one shadow and commit into one instance. Every writer of such a
    // member takes the record path, or the two would commit out of execution
    // order (LRM 10.4.2) -- block commits run before records.
    bool vif_rec = false;
};

// The design-wide id spaces a signal can have an id in, each dense over the
// design: a runtime NBA buffer (arrays, aggregates, containers, strings), the
// intra-assignment record pools, and the `<= @e` triggers of each edge. A
// signal's ids sit in its instance's record, so the code that uses one names
// no number.
enum class IdFamily : uint32_t { Arr, Agg, Handle, Str, Intra, TrigPos, TrigNeg, TrigAny };
inline constexpr uint32_t kIdFamilies = 8;
inline constexpr uint32_t no_id       = ~0u;

// A signal's port: everything the code that WRITES the signal needs of the
// signal's instance, kept in a struct of the signal's own, whose elements are a
// function of the signal's facts alone (which wake buckets it has, which ids,
// whether it is dumped, how many shadow fields): the signal's wake buckets (the
// base of each static and dynamic one, a static one's subscriber count and
// trigger bits, a dynamic one's length cell and capacity), its ids in the
// design-wide id spaces, its dump-var index, the address of each of its shadow
// fields and of the heads of its virtual-interface waiter lists. The instance's
// record holds one port per signal that has any
// of these, and a binding of another unit's signal holds that port's address, so
// code that writes a signal of another instance reads its port and names
// nothing of the owner's record layout: what the owner's unit gains elsewhere
// (a process, an event, a covergroup, another signal) moves the port inside the
// record and no one else's code.
inline constexpr uint32_t no_port_elem = ~0u;
struct PortLayout {
    static constexpr std::array<uint32_t, kIdFamilies> none_ids = { no_port_elem, no_port_elem, no_port_elem, no_port_elem,
                                                                    no_port_elem, no_port_elem, no_port_elem, no_port_elem };
    // The struct, or null when nothing of the signal is reached from outside.
    llvm::StructType* ty = nullptr;
    // Element of each id family's i32.
    std::array<uint32_t, kIdFamilies> id = none_ids;
    // Element of the absolute dump-var index (i32) of a dumped signal.
    uint32_t vcd = no_port_elem;
    // Element of the first of `n_shadow` shadow slot addresses (ptr), one per
    // field of the signal's shadow group (SignalSlot::sh_first + k).
    uint32_t shadow   = no_port_elem;
    uint32_t n_shadow = 0;
    // Per edge (Edge::Any, Positive, Negative): the element (ptr) holding the
    // address of the static waiter list in clotho.wait.static (of the empty list
    // at its start when this instance has none); a dynamic bucket's base and
    // length cell (ptr) and capacity (i32). no_port_elem for a bucket it lacks.
    std::array<uint32_t, 3> sta = { no_port_elem, no_port_elem, no_port_elem };
    struct Dynamic {
        uint32_t base = no_port_elem;
        uint32_t len  = no_port_elem;
        uint32_t cap  = no_port_elem;
    };
    std::array<Dynamic, 3> dyn;
    // Per edge, the element holding the address of the waiter-list head that
    // `@(edge vif.sig)` waiters through a virtual interface park on.
    std::array<uint32_t, 3> vif = { no_port_elem, no_port_elem, no_port_elem };
    // A canonical port's (bound storage, build_ports) wake mask (i32): what this
    // instance has there, so a writer calls bound_store_fn only for a change
    // something can see. Bit e: the static bucket of Edge e has subscribers;
    // 3 + e: the dynamic bucket exists; 6 + e: a `<= @` trigger; 9: the signal is
    // dumped.
    uint32_t mask = no_port_elem;
    static constexpr uint32_t mask_sta  = 0;
    static constexpr uint32_t mask_dyn  = 3;
    static constexpr uint32_t mask_trig = 6;
    static constexpr uint32_t mask_vcd  = 9;
    // Of a canonical port, joined over the signals at its position in every
    // instance of the definition (build_ports, wake_mask): the mask bits some
    // binding sets (`need`) and the bits every binding sets (`all`). The wake code
    // tests only bits in `need`, and of `all` runs untested the Any bits, which
    // every change satisfies; a bit no binding sets can never pass its test. A
    // joined summary of the unit's context (docs/design/modular-compilation.md).
    // Without SimulationConfig::port_wake_needs every bit is needed and none is
    // assumed, which is the code the record's mask alone decides.
    uint32_t need = ~0u;
    uint32_t all  = 0;
};

// The force / procedural-assign state signals a StoreNbGated names (LRM 10.6):
// the NBA region drops the target's update while either is nonzero. `force` is
// no_hold for an ungated target, `assign` for a target no `assign` names.
struct NbaHold {
    static constexpr Signal no_hold = static_cast<Signal>(UINT32_MAX);
    Signal                  force   = no_hold;
    Signal                  assign  = no_hold;

    bool operator==(const NbaHold&) const = default;
};

// The fixed leading fields of an instance record (Anchor, "Instance context");
// every field after them is addressed through its Anchor::ctx_*_base.
inline constexpr uint32_t kCtxFirstVcd = 0;
inline constexpr uint32_t kCtxShadow   = 1;
inline constexpr uint32_t kCtxState    = 2;
inline constexpr uint32_t kCtxFixed    = 3;

// Where the parked handles of an `expect` queue start (Backend::expect_queue_ty).
inline constexpr uint64_t kExpectHandlesOffset = 8;

// The words that lead a static waiter list in clotho.wait.static (sta_word_ty): the
// entry count.
inline constexpr uint32_t kListHeader = 1;

// The wake-word bits a comb group gives its gated members (Backend::trig_bit_),
// bits 1..kTriggerBits: a static list entry carries them in its high half.
inline constexpr uint32_t kTriggerBits = 31;

// One instance-scope occurrence: the addressing anchor for every signal the
// scope declares. Each scope owns its own state global
// (@clotho.inst.<hier>.state, own signals only — children own theirs), so a
// signal access is `scope global + def-local offset`: a real symbol plus a
// def-content-derived addend, the relocation shape per-definition compilation
// units and object caching need. A definition's code never embeds
// whole-design layout. An instance's own single-scope groups address through
// its instance context, whatever the instance count of its unit, so a unit's
// code does not depend on how many times it is instantiated
// (docs/design/modular-compilation.md, "Code generation").
struct Anchor {
    // The scope's own state global (@clotho.inst.<hier>.state), created by
    // emit_state_global.
    llvm::GlobalVariable* state_gv = nullptr;
    // The scope's definition state struct (GEP source type for member access).
    llvm::StructType* ty = nullptr;
    // Hierarchical instance name (diagnostic / symbol naming).
    std::string name;
    // Lowest process index owned by this scope (~0 when it owns none).
    uint32_t first_proc = ~0u;
    // How many processes the scope owns; each has a wake slot in clotho.wake, at
    // wake_base plus its dense def-local ordinal.
    uint32_t n_owned = 0;
    // The index of the scope's first wake slot (build_sched_flags).
    uint32_t wake_base = 0;
    // This scope's NBA shadow: the per-def staging struct type (null when
    // the scope has no NBA shadow fields), its own global
    // (@clotho.inst.<hier>.shadow), and the opaque base-pointer global
    // (@clotho.inst.<hier>.shadow_base, lazy) every unshared shadow access
    // loads — one load, preserving the mis-speculation opacity (see
    // shadow_ptr) with a def-stable symbol.
    llvm::StructType*     shadow_ty      = nullptr;
    llvm::GlobalVariable* shadow_gv      = nullptr;
    llvm::GlobalVariable* shadow_base_gv = nullptr;
    // First state-struct field of the definition's virtual-interface waiter-list
    // heads (see scope_type); equal to the scope's own signal count.
    uint32_t vif_head_base = 0;
    // Lowest VCD dump-var index of the scope's own dumped signals (-1: none).
    // Touch sites address a dumped signal as vcd base + def-local offset.
    int32_t first_vcd = -1;
    // Field of the state struct that holds the card bytes of the region (Gc.h, rt_gc_roots), or
    // no_cards when the scope holds no class handle.
    static constexpr uint32_t no_cards    = ~0u;
    uint32_t                  cards_field = no_cards;
    // Field of the state struct that holds the container flag bytes of the region, after the
    // card bytes, or no_flags when no signal of the scope holds a container of handles.
    static constexpr uint32_t no_flags    = ~0u;
    uint32_t                  flags_field = no_flags;

    // Instance context: ONE per-instance record (@clotho.inst.<hier>.ctx)
    // holding every base a def-relative body needs, laid out per definition so
    // twin instances load identical field constants. It is the record a thunk
    // group's function takes as its first parameter. Filled by main at startup.
    // Layout:
    //   0             i32  first_vcd
    //   1             ptr  shadow sub-struct base (null when no NBA shadows)
    //   2             ptr  state base (the scope's storage)
    //   ctx_blk_base  i32  first NBA block id, one per process the instance
    //                      owns, at its def-local process ordinal: a group's
    //                      field is its front process's
    //                      (0 when the function registers none)
    //   ctx_wake_base i32  the index of the instance's first slot in clotho.wake
    //                      (Anchor::wake_base): an owned process's wake slot, and
    //                      its masks in clotho.wake.mask, are at that index plus
    //                      its def-local ordinal (a group's are its front process's)
    //   ctx_port_base PortLayout::ty  one port per signal of the definition that
    //                      has anything for a writer (see PortLayout), in the
    //                      definition's signal order and the same for every unit
    //                      of one state type (a virtual interface names a member by
    //                      its representative's field): static waiter lists, dynamic
    //                      bucket bases and counts, ids, dump-var index, shadow addresses
    //   ctx_bind_base ptr  three per binding (see n_bind): the address of an
    //                      imported signal's storage, the record of the instance
    //                      that owns it and the address of its port in that record
    //                      (null for a signal of no instance, or with no port)
    //   ctx_fbind_base ptr one per function binding (see n_fbind): the record
    //                      of the instance that owns an imported function
    //                      (null for a function of none)
    // A writer in the instance's own code finds a static waiter list through its
    // port, and a guarded group its masks through the wake base, so neither is
    // baked into unit code: the lists depend on who subscribes and the bits on the
    // design-global colours (compute_trigger_masks), which are other units'
    // business. A writer of another unit's signal reads the signal's port through
    // its binding, never at an offset of the owner's record.
    // ctx_ty is shared across instances of one unit; the global is
    // created lazily by the first def-relative use.
    llvm::StructType*     ctx_ty         = nullptr;
    llvm::GlobalVariable* ctx_gv         = nullptr;
    uint32_t              ctx_blk_base   = 0;
    uint32_t              ctx_wake_base  = 0;
    uint32_t              ctx_port_base  = 0;
    // Def-local count of owned processes (sizes the blk fields) and the number of
    // ports of the definition.
    uint32_t n_blk  = 0;
    uint32_t n_port = 0;
    // Bindings: one per extern signal declaration of the unit that names an
    // instance's storage (InstanceScope::externs), in the unit's order, three
    // record fields each at ctx_bind_base + 3 * ordinal -- the address of the
    // imported signal's storage, the record of the instance that owns it and the
    // address of the signal's port in that record (null for a signal of no
    // instance) -- so every instance of a unit has the same layout whatever its
    // imports resolve to. `externs` is the flat signal each is bound to in THIS
    // instance; bind_of is its inverse, which names a flat signal's binding while
    // the code of this instance is lowered.
    uint32_t ctx_bind_base = 0;
    // Function bindings: one per extern function declaration of the unit
    // (InstanceScope::fn_externs), in the unit's order, one record field each at
    // ctx_fbind_base + ordinal: the record of the instance that owns the
    // function, which a call passes as the callee's first argument, so a unit's
    // code names the function and never the instance it runs on. `fn_externs`
    // is the flat function each is bound to in THIS instance; fn_bind_of is its
    // inverse (the first declaration of a function stands for all that name it),
    // which names a function's binding while the code of this instance is
    // lowered.
    uint32_t                                         ctx_fbind_base = 0;
    uint32_t                                         n_fbind        = 0;
    std::vector<FunctionId>                          fn_externs;
    ankerl::unordered_dense::map<uint32_t, uint32_t> fn_bind_of;
    // The functions the instance defines, in the unit's order (InstanceScope::
    // fn_locals): a function's position is its ordinal in the unit.
    std::vector<FunctionId> fn_locals;
    // Which function bindings the lowered code of this instance reads (only
    // those are filled).
    std::vector<uint8_t> fbind_used;
    // The instance's hierarchical name (`%m`): one ptr field at ctx_name_base, the
    // address of the borrowed string handle of its path (Backend::inst_path_global),
    // filled at startup, so code of the unit reads its instance's name and bakes
    // none. It follows the bindings; later fields append after it.
    uint32_t ctx_name_base = 0;
    // Deferred-assertion generation counters (LRM 16.4.2): one i64 per owned
    // process at ctx_defer_base + its def-local ordinal (that of the front process
    // of a group), n_defer of them (n_blk when the design has a deferred
    // assertion, else 0). The counter is the field itself: a group bumps it at
    // each activation and tags its queued reports with it, so no counter is named
    // by unit code.
    uint32_t ctx_defer_base = 0;
    uint32_t n_defer        = 0;
    // Process identity: one i32 per owned process at ctx_proc_base + its def-local
    // ordinal, the process's design-wide index (n_proc of them: n_blk when the
    // design has control blocks or a per-process random stream, else 0). Code
    // that needs a thread's control block or seeds its random stream reads the
    // index here, so it names no process of the instance it was lowered for.
    uint32_t ctx_proc_base = 0;
    uint32_t n_proc        = 0;
    // The program instance (LRM 24.3) of the instance's program `initial`s: one i32
    // at ctx_prog_base, its index among the design's program instances, when the
    // design has a program `initial` (n_prog 1, else 0).
    uint32_t ctx_prog_base = 0;
    uint32_t n_prog        = 0;
    // The `disable` targets and covergroup types the instance declares (the unit's
    // own, in its order: InstanceScope::disable_locals / cover_locals) and their
    // flat ids, one i32 field each at ctx_dis_base / ctx_cov_base + ordinal, so code
    // of the unit names a target or type by position and the id is data.
    std::vector<uint32_t> disable_locals;
    std::vector<uint32_t> cover_locals;
    uint32_t              ctx_dis_base = 0;
    uint32_t              ctx_cov_base = 0;
    // The first NBA block id of each subroutine the instance defines, one i32 at
    // ctx_subblk_base + the subroutine's ordinal in its unit (fn_locals), like a
    // group's at its process ordinal (ctx_blk_base).
    uint32_t              ctx_subblk_base = 0;
    // The `expect`s the instance's unit declares (the flat monitors of its range
    // whose kind is Expect, in the unit's order) and the address of each one's
    // waiter queue, one ptr field at ctx_expect_base + ordinal, so the wait and
    // the wake of an `expect`, both code of the unit, name no monitor of the design.
    std::vector<uint32_t> expect_locals;
    uint32_t              ctx_expect_base = 0;
    // The `context` DPI imports the instance's unit declares (its functions that are
    // DPI imports with the context property, in the unit's order) and, one i32 field
    // each at ctx_dpi_base + ordinal, the DPI scope each runs in: the index main
    // registers the scope under, which a call of the import makes current (LRM
    // 35.5.3). Data of the record, so the code of a unit that calls one names no scope
    // and is the same for every instance.
    std::vector<FunctionId> dpi_ctx_locals;
    uint32_t                ctx_dpi_base = 0;
    uint32_t n_bind        = 0;
    std::vector<Signal> externs;
    ankerl::unordered_dense::map<uint32_t, uint32_t> bind_of;
    // Which bindings the lowered code of this instance reads (only those are
    // filled).
    std::vector<uint8_t> bind_used;
    // The Design unit the scope expands (InstanceScope::unit).
    uint32_t unit = InstanceScope::no_unit;
    // InstanceScope::unit_key: the name of the unit's module and of its code's
    // symbols. Empty for a scope built without a unit.
    std::string unit_key;
};

// One function-frame local: its slot type and width / domain. A 2-state local is
// `{ iW }`, a 4-state one `{ i(2W), iW }`.
// The frame is an LLVM struct with one field per local, in Local-handle order,
// so the local's index IS its GEP field index. No wait-queue / NBA machinery
// (frame locals have neither).
struct FrameSlot {
    llvm::StructType* slot_ty    = nullptr;
    uint32_t          width      = 0;
    // Set for a 4-state local: `{ i(2W), iW }`. A 2-state one is the native
    // single-iW slot (`{ iW }`), which the call ABI addresses and passes as it is.
    bool              four_state = false;
    // A string local: the slot is an rt_string handle; init/deinit bracket the
    // call.
    bool is_string = false;
    // An aggregate local (its type contains an unpacked struct): `storage_ty` is
    // the recursive mirror (agg_storage_ty), addressed by an is_agg LValue rooted
    // at the frame slot. Passed / returned by pointer; copy-in/out is a whole-
    // object copy. `slot_ty` is null and `width` unused.
    bool        is_agg     = false;
    llvm::Type* storage_ty = nullptr;
    // The local's interned IR type (aggregate recursion needs it).
    Ref ir_type = Ref::Invalid;
    // A dynamic-array, queue, or associative-array local: the slot is a handle;
    // it powers on empty ({0}) and is freed at every body exit, like a string
    // local. `handle_type` is the interned handle type (picks the runtime slot /
    // delete function).
    bool is_dynarr = false;
    bool is_queue  = false;
    bool is_assoc  = false;
    Ref  handle_type = Ref::Invalid;
    // A ref formal: the local has no real frame storage (its dead field is kept
    // only so Local index == field index). Loads / stores redirect to the passed
    // actual pointer, recorded in ref_ptr_ by the callee prologue.
    bool is_ref = false;
};

// What a call passes for a `ref` actual (docs/design/data-model.md). `slot`
// aliases the actual's storage — a plane slot, a managed handle, or an aggregate
// image. `epochs` addresses the relocation epoch of each container the actual was
// nested inside, OUTERMOST FIRST, paired with that epoch's value at the call in
// `expects`; a place that cannot move has none.
struct RefActual {
    llvm::Value*              slot = nullptr;
    std::vector<llvm::Value*> epochs;
    std::vector<llvm::Value*> expects;
};

// A `ref` formal as bound from the callee's parameters. `slot` is the aliased
// storage; `chain` is null for a place that cannot move, else the array of
// (&epoch, expected epoch) pairs the caller built, outermost first and ended by a
// null epoch. Every dereference re-checks the pairs in order and reports through
// a site of its own; the order is what makes a nested witness safe to read, since
// level n's epoch lives in level n-1's buffer.
//
// `formal` is the callee's own name for the binding, used to build the
// per-dereference site record a staleness report prints (docs/design/data-model.md).
struct RefBinding {
    llvm::Value* slot  = nullptr;
    llvm::Value* chain = nullptr;
    // A queue formal's actual's bound, passed as a third word; null for any other.
    llvm::Value* bound = nullptr;
    std::string  formal;
    // The wake thunk and context the call passed (design_ref_wake_ only).
    llvm::Value* wake_fn  = nullptr;
    llvm::Value* wake_ctx = nullptr;
};

// Raised on a construct the backend cannot lower; caught at the top level and
// rendered as an ordinary located diagnostic (report_backend_error).
struct BackendError {
    std::string message;
    // Source extent of the offending construct. Filled in by lower_region for
    // any guard tripped while lowering an instruction, so the ~50 refusals under
    // it need not thread a location by hand -- the same trick lower/Lowerer.h's
    // cur_range_ plays for the frontend's own ~290 lowering guards. Stays
    // invalid for a whole-design guard (an instance-hierarchy or DPI-signature
    // check), which has no construct to point at.
    SourceSpan span{};
};

// Per-compilation-unit emission state: the llvm::Module IR is currently being
// emitted into, plus the memo mapping symbols defined in *other* units to this
// module's local external declarations (Backend::sym). Prep for the
// per-definition module split: today the whole design is one unit and every
// symbol is local, so the memo stays empty; the split instantiates one env per
// unit and swaps the active one between emission passes.
struct ModuleEnv {
    llvm::Module& llmod;
    // Whether this is root's: the module that defines every design-wide global, so
    // a use of one is local and a fact fixed at emission (the ring's mask) is an
    // immediate. A scratch env of the verification is root's when the env it
    // stands in for is.
    bool is_root = false;
    // Defining GlobalValue -> this module's declaration of it. Identity
    // mappings are not stored (sym returns the definition directly).
    ankerl::unordered_dense::map<llvm::GlobalValue*, llvm::GlobalValue*> decls;
    // Internal constants with non-unique names, duplicated per module rather
    // than externalized: rt_elem_ops descriptors keyed by element type Ref,
    // and the write-only string sink. Memoized per env so each unit creates
    // its own copies.
    ankerl::unordered_dense::map<uint32_t, llvm::Constant*> elem_ops;
    // The descriptors' initializers, keyed the same way: what a descriptor says about
    // its element, before it is a global (elem_ops_init), so that the one form a
    // queue uses (elem_ops_kernels) does not leave the plain one behind unused.
    ankerl::unordered_dense::map<uint32_t, llvm::ConstantStruct*> elem_ops_inits;
    // The descriptors a queue is handed for an element that owns heap: the same
    // initializer with its copy / destroy kernels filled in (queue_elem_ops).
    ankerl::unordered_dense::map<uint32_t, llvm::Constant*> elem_ops_kernels;
    // The same descriptors keyed by layout (ElemKernels.cpp append_layout), so that
    // element types that lay out alike share one.
    std::map<std::vector<uint64_t>, llvm::Constant*> elem_ops_layouts;
    llvm::GlobalVariable* str_sink  = nullptr;
    // The read-only empty-string image an ambiguous string ternary yields
    // (str_empty_global).
    llvm::GlobalVariable* str_empty = nullptr;
    // Write-only sink handles for out-of-range nested-container elements, keyed by
    // element type Ref (handle_sink_global).
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> handle_sinks;
    // Writable images of an aggregate type that an out-of-range aggregate `ref` / `out`
    // actual is bound to, keyed by the type Ref (agg_sink_global).
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> agg_sinks;
    // (the borrowed string handle of an instance's path is a global of root, one per
    // anchor: Backend::inst_path_global; the record holds its address.)
};

// Builds the shared state struct and lowers every process. One instance per
// emit; `lower_process` is reused across processes (the per-process value tables
// are reset each time).
class Backend {
public:
    Backend(const Module& mod, llvm::LLVMContext& ctx, llvm::Module& llmod, const SimulationConfig& config,
            const LocResolver& resolve)
      : mod_(mod)
      , ctx_(ctx)
      , root_env_(std::make_unique<ModuleEnv>(llmod))
      , env_(root_env_.get())
      , b_(ctx)
      , config_(config)
      , resolve_(resolve) {
        root_env_->is_root = true;
    }

    std::vector<std::unique_ptr<llvm::Module>> take_unit_modules();
    // What each feedback counter the modules define means (BuiltDesign::feedback).
    feedback::Map take_feedback() {
        return std::move(feedback_);
    }

    census::Map take_census() {
        return std::move(census_);
    }

    // The unit entries a recompile can replace (BuiltDesign::swap_entries).
    std::vector<SwapEntry> take_swap_entries() {
        return std::move(swap_entries_);
    }

    // The slots value stability samples (BuiltDesign::stability).
    stability::Layout take_stability() {
        return std::move(stability_);
    }

    // Guard experiment (BuiltDesign::spec).
    spec::Design take_spec() {
        return std::move(spec_design_);
    }

    void run();

    void build_sched_flags();

    llvm::IntegerType* sched_word_ty();

    // Constant pointer to a field of process k's wake slot in clotho.wake: 0 the wake
    // word (what sched_flag_ptr returns), 1 the handle its static subscriptions push.
    llvm::Constant* sched_wake_ptr(uint32_t k, uint32_t member);

    llvm::Constant* sched_flag_ptr(uint32_t k);

    // A process's wake slot: `{ i64 wake word, ptr handle, ptr entry, ptr record }`,
    // the element of clotho.wake. The handle is the one a static subscription
    // pushes; the entry and record are a thunk group's, what the drain calls and
    // hands it.
    llvm::StructType* wake_ty();

    // The index of process `m`'s wake slot, as the code being lowered names it: the
    // own instance's record holds the base of its slots, so unit code names no slot;
    // code of no instance bakes the index.
    llvm::Value* wake_slot_value(uint32_t m);

private:
    // -- Cross-unit symbol references --

    llvm::Function* sym(llvm::Function* f);
    llvm::GlobalVariable* sym(llvm::GlobalVariable* g);

    // A design-numbering id the code being lowered uses (a runtime buffer index
    // or a trigger id), as an IR value: the field of the record of the instance
    // that owns `sig` -- the own instance's, or the one a binding or an installed
    // context names -- and an immediate where no record describes the signal
    // (code outside a group, a signal of no instance).
    llvm::Value* id_value(Signal sig, IdFamily family, uint32_t id);

    llvm::Value* arr_id_value(Signal sig);

    llvm::Value* agg_id_value(Signal sig);

    llvm::Value* handle_id_value(Signal sig);

    llvm::Value* str_id_value(Signal sig);

    llvm::Value* intra_id_value(Signal sig);

    llvm::Value* trigger_id_value(Signal sig, uint32_t edge);

    // Join which id families each signal has over the signals at one position of
    // a state type, and record each id's value for the fill (build_ports,
    // build_instance_ctx_layout).
    void assign_id_fields();

    ModuleEnv& unit_env(const Anchor& a);

    // The module the code of anchor `a` is emitted into: its unit's when emission
    // is split, root's when it is not or when `a` is no instance. Every site that
    // decides where an instance's group, subroutine or entry goes asks here, so
    // what calls a row and the row agree on the module.
    ModuleEnv* home_env(uint32_t a);

    // A scratch env over `scratch` for the verification, standing in for `real`:
    // code lowered into it is the code `real` would get (see ModuleEnv::is_root).
    ModuleEnv& scratch_env(llvm::Module& scratch, const ModuleEnv& real);

    // Makes root the active module for its scope: what is created for every unit
    // to share (a singleton global, a trampoline) is defined in root whichever
    // unit's code asked for it first, and its body refers to symbols as root's.
    class InRoot {
    public:
        explicit InRoot(Backend& b)
          : b_(b)
          , saved_(b.env_) {
            b.env_ = b.root_env_.get();
        }
        ~InRoot() {
            b_.env_ = saved_;
        }
        InRoot(const InRoot&)            = delete;
        InRoot& operator=(const InRoot&) = delete;

    private:
        Backend&   b_;
        ModuleEnv* saved_;
    };

    // What names the code of the instance of `a` in its unit's module: the
    // unit's key, or the instance's own name for a scope built without a unit,
    // which is a unit of its own.
    std::string unit_symbol(const Anchor& a) const;

    // -- LLVM type helpers --

    llvm::IntegerType* int_ty(uint32_t width) const;
    llvm::ConstantInt* zero(uint32_t width) const;
    llvm::ConstantInt* ones(uint32_t width) const;
    llvm::ConstantInt* x_mm(uint32_t width) const;

    llvm::ConstantInt* init_z_plane(const SignalSlot& s) const;

    llvm::Value* cast(llvm::Value* v, uint32_t to, bool sign);

    // -- State types --

    llvm::StructType* slot_type(uint32_t width, bool four_state, bool has_z);

    llvm::StructType* str_slot_ty();

    llvm::Constant* str_empty_const();

    void emit_str_init(llvm::Value* slot);

    uint32_t handle_epoch_field(Ref type) const;

    bool is_dynarr_type(Ref type) const;

    bool is_assoc_type(Ref type) const;

    // Per-element slot facts for a dynamic array's element (a POD scalar in phase
    // 1). Mirrors the scalar-signal slot choice: 4-state keeps its z plane
    // (`{ i2W, iW }`); 2-state and real take the native single-iW form.
    struct DynElem {
        llvm::StructType* slot_ty    = nullptr;
        uint32_t          width      = 0;
        bool              four_state = false;
        bool              has_z      = false;
        // Managed element shapes: a string handle slot, or a nested container
        // (dynamic array / queue) handle slot. Width / domain fields are
        // meaningless for these.
        bool is_string = false;
        bool is_handle = false;
        // An aggregate (unpacked struct / fixed unpacked array) element. `agg_ty`
        // is its recursive storage type; the slot holds the flat aggregate image.
        // Only trivially-copyable (POD-leaf) aggregates reach here (frontend
        // guard) -- a managed leaf would need the kind-4 rt_elem_ops leaf table.
        bool        is_agg = false;
        llvm::Type* agg_ty = nullptr;
        Ref         elem_type{};
    };
    DynElem elem_desc(Ref elem_type);
    DynElem dynarr_elem(Ref array_type);

    uint64_t dynarr_stride(const DynElem& e);

    // The %p runtime descriptor of a queue / dynamic-array container: the
    // element format facts (kind 0 int / 1 real / 2 string, plane layout) plus
    // the container flavor. Used by rt_container_format_p.
    struct ContainerFmt {
        int32_t  is_queue  = 0;
        int32_t  kind      = 0;
        uint32_t width     = 0;
        uint32_t is_signed = 0;
        uint32_t four      = 0;
        uint32_t has_z     = 0;
        uint32_t z_off     = 0;
        uint64_t stride    = 0;
    };
    ContainerFmt container_fmt(Ref container_type);

    // -- Garbage collection: the rt_gc_* ABI mirrors -----------------------------
    //
    // src/runtime/Gc.h declares these as part of the JIT-callable C ABI, so each
    // gc_*_ty mirror (declared with the runtime ABI below) must match its C struct
    // BIT FOR BIT -- the same "must match the runtime struct exactly" contract
    // elem_ops_ty carries, and the same
    // lockstep two-file edit. The two things that cannot be checked structurally,
    // the vptr-to-map offset and the offset of the request flag generated code
    // polls, are cross-checked at run time by rt_gc_init against
    // gc_map_vptr_offset() and gc_mutator_request_offset() below (Gc.h:167-173).
    //
    // A design that declares no class pays essentially nothing for the collector, and
    // that is by construction rather than by a shortcut. An earlier draft emitted the
    // collector only for a design with a non-empty class table, because
    // examples/wait_bench.v measured +10.3% simulate time with no class anywhere in
    // it, all of it rt_gc_frame_link / rt_gc_frame_unlink per process activation plus
    // one out-of-line rt_gc_safepoint per wheel advance. Both costs are gone now: the
    // safepoint is an inlined load-test-branch (emit_gc_safepoint) and a coroutine
    // frame is registered only when it can hold a reference (frame_may_hold_gc_ref),
    // which no frame of a class-free design can. What the shortcut bought was a
    // discontinuity -- declaring one class turned the full per-activation and
    // per-tick price back on for the whole design -- whereas a design with two
    // long-lived objects and no churn should pay a not-taken branch per wheel advance
    // and nothing per activation (docs/design/garbage-collection.md).

    // rt_gc_frame (Gc.h): { ptr prev, ptr next, ptr base, i64 bytes, i8 ran, i8 open }.
    //
    // Field indices, named for the same reason GcMutField's are: emit_gc_frame_link
    // and emit_gc_frame_unlink write these slots inline, so a reorder here has to be
    // a reorder of names and not of anonymous integers. `prev` being field 0 is load
    // bearing -- both emitters aim a store at &node->prev by using the node pointer
    // itself -- and both assert it against the DataLayout.
    static constexpr unsigned kGcFramePrev  = 0;
    static constexpr unsigned kGcFrameNext  = 1;
    static constexpr unsigned kGcFrameBase  = 2;
    static constexpr unsigned kGcFrameBytes = 3;
    static constexpr unsigned kGcFrameRan   = 4;
    static constexpr unsigned kGcFrameOpen  = 5;

    uint32_t gc_frame_off(unsigned field);

    // Field indices into gc_mutator_ty(), in rt_gc_mutator declaration order
    // (Gc.h:163-182). Named so that every offset below reads as a field name rather
    // than as a magic argument to getElementOffset, and so that inserting a field in
    // the mirror without renumbering here cannot compile to a plausible-looking
    // wrong offset.
    enum class GcMutField : unsigned {
        Cursor     = 0,
        Limit      = 1,
        BudgetLeft = 2,
        Reserved   = 3,
        Request    = 4,
        FramesHead = 5,
    };

    int32_t gc_mutator_bytes();

    uint32_t gc_mut_off(GcMutField f);

    llvm::Value* gc_mut_ptr(GcMutField f, const char* nm);

    int32_t gc_mutator_request_offset();

    llvm::Constant* agg_proto_const(Ref type, llvm::Type* storage);

    llvm::GlobalVariable* agg_proto_global(Ref type);

    llvm::Constant* elem_proto_const(const DynElem& e);

    void collect_elem_leaves(Ref type, uint64_t base, llvm::Type* storage, std::vector<llvm::Constant*>& out);

    llvm::Constant* gc_offsets_global(const std::vector<uint32_t>& offsets,
                                      const std::string&           nm);

    bool key_shape(Ref type, std::vector<uint32_t>& out, size_t& last_skip);

    std::vector<uint32_t> assoc_key_shape(Ref assoc_type);

    bool assoc_key_is_class_handle(Ref assoc_type);

    std::vector<uint32_t> elem_handle_offsets(Ref elem_type, const DynElem& e);

    // What the descriptor of `elem_type` says (ir/llvm/Containers.cpp), and the global
    // that holds it for the containers that interpret it.
    llvm::ConstantStruct* elem_ops_init(Ref elem_type);
    llvm::Constant*       elem_ops_for(Ref elem_type);
    llvm::Constant*       elem_ops_global(Ref container_type);

    // The descriptor of a QUEUE's element, in its one form: the initializer of
    // elem_ops_for plus a copy and a destroy kernel when the element owns heap
    // (ir/llvm/ElemKernels.cpp). Every rt_queue_* function reads the element's
    // lifecycle from these, whether the design calls the runtime or has the function
    // linked in, so a queue is never handed the plain descriptor. `elem_type` is the
    // queue's ELEMENT type.
    llvm::Constant* queue_elem_ops(Ref elem_type);
    // void copy(dst, src, site) / void destroy(slot) for the element `ops` describes,
    // which is a descriptor global or the initializer of one.
    llvm::Function* elem_copy_kernel(const llvm::Constant* ops);
    llvm::Function* elem_destroy_kernel(const llvm::Constant* ops);
    // The kernels' bodies: the interpreter of an element descriptor (the runtime's
    // rt_elem_init / rt_elem_copy / rt_elem_deinit in runtime/Containers.cpp, which the
    // other containers still use), specialized to one descriptor.
    void emit_elem_init(const llvm::Constant* ops, llvm::Value* p);
    void emit_elem_copy(const llvm::Constant* ops, llvm::Value* dst, llvm::Value* src, llvm::Value* site);
    void emit_elem_copy_aggregate(const llvm::Constant* ops, llvm::Value* dst, llvm::Value* src, llvm::Value* site);
    void emit_elem_deinit(const llvm::Constant* ops, llvm::Value* p);
    llvm::Value* elem_byte_ptr(llvm::Value* base, uint64_t offset);
    // An aggregate with more leaves than kElemKernelLeavesUnrolledMax walks its leaf
    // table in a loop instead of one statement per leaf: `body` is emitted once, inside
    // the loop, with the leaf's byte offset, its descriptor pointer and one i64 carried
    // from the previous leaf (`carried_init` for the first), and returns the value to
    // carry on. The loop returns the value after the last leaf and leaves the insert
    // point after it. emit_leaf_dispatch picks the code for a leaf's descriptor among
    // the `types` the table holds, which is as many arms as there are distinct leaf
    // descriptors rather than leaves.
    llvm::Value* emit_leaf_loop(
      const llvm::GlobalVariable* table,
      uint32_t                    nleaves,
      llvm::Value*                carried_init,
      const std::function<llvm::Value*(llvm::Value* offset, llvm::Value* leaf_ops, llvm::Value* carried)>& body);
    void emit_leaf_dispatch(const std::vector<const llvm::GlobalVariable*>&         types,
                            llvm::Value*                                            leaf_ops,
                            const std::function<void(const llvm::GlobalVariable*)>& arm);

    // Sort comparator descriptor for the element of `array_type` (LRM 7.12.2
    // sort()/rsort()). `kind`: 0 = unsigned integral, 1 = signed integral,
    // 2 = real, 3 = unsigned 4-state integral, 4 = signed 4-state integral.
    // Derived from the element value type; the frontend has already restricted the
    // element to an integral of width <= 64 or a real (sort_uses_iter_path routes
    // everything else through the IR permutation sort). The 4-state kinds read the
    // slot's must/may planes, which is why they are separate kinds rather than a
    // flag on the other two -- a 2-state element must not pay a plane test.
    struct SortDesc {
        uint32_t kind;
        uint32_t width;
    };
    SortDesc dynarr_sort_desc(Ref array_type) const;

    bool is_queue_type(Ref type) const;

    bool is_handle_type(Ref type) const;
    llvm::StructType* handle_slot_ty(Ref type);
    void emit_handle_assign(llvm::Value* dst, llvm::Value* src, Ref type,
                            const SourceText& at = SourceText{ .where = "<unknown>" }, std::string_view name = {});
    void emit_handle_delete(llvm::Value* handle, Ref type);
    llvm::Value* handle_sink_global(Ref elem_type);

    llvm::Value* lv_handle_ptr(const Guarded& lv, HandleUse use);

    void notify_container_mutation(const LValueInfo& lv);

    void service_signal_container_mutation(Signal sig);

    void fire_prop_notifier(const LValueInfo& lv, Edge edge);

    // Where the handle of design-wide change notifier `k` is kept
    // (ir::ChangeNotify::shared): an element of clotho.chg_shared.
    llvm::Constant* chg_shared_slot(uint32_t k);

    bool str_signal_waited(const LValueInfo& lv) const;

    llvm::Value* str_chg_snapshot(const Guarded& lv);

    void str_chg_after(const Guarded& lv, llvm::Value* snap);

    bool is_string_type(Ref type) const;

    Ref leaf_type(Ref type) const;

    uint32_t array_leaf_count(Ref type) const;

    bool contains_struct(Ref type) const;

    bool is_agg_abi(Ref type) const;

    bool needs_agg_storage(Ref type) const;

    bool has_heap_leaf(Ref type) const;

    uint32_t array_dim(const Type& t) const;

    llvm::StructType* agg_leaf_slot_ty(Ref type);

    llvm::Type* agg_storage_ty(Ref type);

    uint32_t class_header_words(Ref class_ref) const;

    llvm::StructType* class_body_ty(Ref class_ref);

    llvm::StructType* class_desc_ty(size_t slots);

    uint32_t iface_bitmap_words() const;

    unsigned desc_map_field() const;
    unsigned desc_vtable_field() const;

    int64_t desc_field_vptr_offset(unsigned field);

    int32_t gc_map_vptr_offset();

    llvm::GlobalVariable* class_desc_global(Ref class_ref);

    uint32_t class_depth(Ref class_ref) const;

    llvm::Constant* class_vptr(Ref class_ref);

    llvm::Constant* null_object_global();

    // -- Per-class trace map (docs/design/garbage-collection.md) ------------

    void collect_class_handles(Ref type, uint64_t base, llvm::Type* storage,
                               std::vector<uint32_t>& out);

    bool reaches_class_handle(Ref type);

    // Whether storage of this type holds a dynamic array, queue or associative array that can
    // reach a class handle, through unpacked arrays and structs: a container of design state
    // the collector walks by flag.
    bool holds_gc_container(Ref type);

    std::vector<uint32_t> class_handle_offsets(Ref class_ref);

    std::vector<llvm::Constant*> class_elem_leaves(Ref class_ref);

    llvm::Constant* class_finalizer_fn(Ref class_ref);

    llvm::Constant* class_gc_map_global(Ref class_ref);

    uint64_t gc_object_bytes(Ref class_ref);

    // -- Container roots (docs/design/garbage-collection.md, Gc.h:226-268) ---
    //
    // A container's payload is malloc'd, not GC-heap memory, so neither existing root
    // path finds the handles inside it: a precise root table describes state-buffer
    // WORDS, and a conservative frame scan sees only a pointer to a ring the collector
    // rejects for not being in a block. A handle-bearing container is therefore traced
    // from its handle, precisely, through its element descriptor -- and something has
    // to name that handle.
    //
    // WHICH containers are roots is decided by where the container's own storage
    // lives, and getting it wrong in either direction is a bug: a class-property
    // container registered as a root leaks its whole subtree forever, and a
    // frame-local container left unregistered frees live objects.
    //
    //   design state / static class property -> a root. A constant table registered
    //       once at startup (emit_gc_root_tables); the storage never moves.
    //   frame local, or a body temporary       -> a root while the activation lives.
    //       rt_gc_container_add beside the existing init, _remove beside the existing
    //       deinit (init_frame / build_*_temps and deinit_body_strings).
    //   class property                         -> NOT a root. Reached through the
    //       owning object's rt_gc_map leaves (class_elem_leaves), so a container
    //       inside a dead object keeps nothing alive.
    //
    // The third row is why this walk is NOT wired into emit_agg_init / emit_agg_deinit
    // even though those already visit every container leaf: emit_class_body_init and
    // class_finalizer_fn call them for a class BODY, so a registration hidden in that
    // walk would silently make every class-property container a root. Keeping the
    // registration in its own walk means the class paths cannot register anything by
    // construction, rather than by remembering to pass the right flag at eight call
    // sites.

    // One handle-bearing container inside a storage image: its byte offset from the
    // image base, and its own type -- which names both the runtime kind and the
    // rt_elem_ops descriptor.
    struct GcContainer {
        uint64_t offset;
        Ref      type;
        // Index of the flag byte of the container's first word in its region's flags
        // (gc_roots_global; frame-resident containers have none).
        uint32_t flag = 0;
    };

    void collect_gc_containers(Ref type, uint64_t base, llvm::Type* storage,
                               std::vector<GcContainer>& out);

    uint32_t gc_container_kind(Ref container_type);

    void emit_gc_nba_queues();

    // Register (Add) or unregister (Remove) every handle-bearing container inside a
    // FRAME-RESIDENT image at `base`, whose storage is a root for exactly as long as
    // the activation lives (Gc.h:239-241).
    //
    // Add and Remove share one walk, so they visit the same containers in the same
    // order and the pairing is structural. Statically a body may emit two Removes
    // for one Add -- a thunk-elided process runs deinit_body_strings at its normal
    // end and again in its $finish exit -- but only one exit executes, so
    // dynamically each add is matched exactly once, which is the same discipline
    // the emit_handle_delete calls beside it already rely on.
    enum class GcRootOp : uint8_t { Add, Remove };
    void emit_gc_container_roots(GcRootOp op, Ref type, llvm::Value* base,
                                 llvm::Type* storage);

    void emit_class_body_init(Ref class_ref, llvm::Value* body_ptr);

    void emit_agg_storage_copy(llvm::Value* dst, llvm::Value* src, Ref type);
    void fill_agg_leaf(LValueInfo& lv, Ref leaf_type);

    void collect_static_leaves(Ref type, std::vector<uint32_t>& path, std::vector<AggLeaf>& out);

    bool is_leaf_type(Ref type) const;

    Guarded agg_member(Guarded lv, Ref struct_type, uint32_t field_index);

    Guarded agg_elem(Guarded lv, Ref array_type, uint32_t pos);

    void scope_type(const InstanceScope& scope, std::vector<bool>& claimed, const std::string& hier);
    // The state struct of one instance scope, without the local nets of its comb
    // group (local_net_).
    void build_scope_struct(const InstanceScope& scope, uint32_t aid);
    // Rebuild the state structs once classify_local_nets has run.
    void relayout_local_nets();
    // A local net's slot: no field of its instance's state struct.
    bool slot_dropped(const SignalSlot& s) const;

    void join_twin_slots();

    void collect_vif_nba();

    void spread_by_definition(std::vector<bool>& mark);

    void collect_vif_waits();

    void build_state_types();

    // Walk a StoreNb's lvalue chain to its root signal, reporting whether the
    // target is the whole signal (a bare Signal lvalue) or a bit/part-select.
    struct NbaTarget {
        Signal sig;
        bool   whole;
    };
    NbaTarget nba_target(const Ir& ir, Index lv) const;

    static bool lvalue_has_dynamic_select(const Ir& ir, Index lv);

    static bool lvalue_has_subselect(const Ir& ir, Index lv);

    static bool lvalue_has_elem_select(const Ir& ir, Index lv);

    bool lvalue_is_string_place(const Ir& ir, Index lv) const;

    Ref lvalue_place_type(const Ir& ir, Index lv) const;

    void classify_intra_target(const Ir& ir, Index lv_idx, const NbaTarget& t);

    void classify_ordered_plain(const Ir& ir);

    void nba_classify_ir(const Ir& ir);

    void nba_classify();

    const SignalSlot& slot_of(Signal s) const;

    llvm::Value* storage_ptr(const SignalSlot& s);

    // The binding (an index into the own anchor's externs) through which the
    // code being lowered reaches `s`, or no_bind when it addresses `s` directly:
    // a signal of the own instance, one an installed instance context supplies,
    // and every access outside a group of an instance. Marks the binding used.
    static constexpr uint32_t no_bind = ~0u;
    uint32_t                  binding_of(const SignalSlot& s);

    // One field of the own instance's record, whatever instance context is
    // installed for another instance's signals.
    llvm::Value* own_field(uint32_t field, llvm::Type* ty);

    // The constant address of a signal's storage, as a binding is filled with.
    llvm::Constant* storage_address(const SignalSlot& s);

    // The constant address of `s`'s port in its owner's record, as a binding is
    // filled with. `s` must have a port and an owner instance.
    llvm::Constant* port_address(const SignalSlot& s);

    // The record of the instance that owns `s` when the code reaches it through a
    // binding, else null (the signal is addressed directly, or belongs to no
    // instance). Nothing but the record a deferred write saves (record_ptr)
    // reads it: a writer finds what it needs of `s` in its port.
    llvm::Value* bound_record(const SignalSlot& s);

    // The address of `s`'s port when the code reaches it through a binding, else
    // null.
    llvm::Value* bound_port(const SignalSlot& s);

    // `s`'s port layout, or null when nothing of it is reached from outside.
    const PortLayout* port_of(const SignalSlot& s) const;

    // The wake mask of canonical port layout `pl` for signal `si` (PortLayout::mask):
    // the bits for the buckets, triggers and dump index `si` has.
    uint32_t wake_mask(uint32_t si, const PortLayout& pl) const;

    // Whether the body being lowered reaches `s`'s port: through the own record,
    // an installed instance context, or a binding.
    bool port_reachable(const SignalSlot& s);

    // The address of element `elem` of `s`'s port, wherever the body reaches it
    // (the own record, an installed instance context, a binding, or -- outside
    // any instance's code -- the owner's record global).
    llvm::Value* port_elem_ptr(const SignalSlot& s, uint32_t elem);

    // Lay out each definition's ports (see PortLayout) and give every signal its
    // port and the record field that holds it.
    void build_ports();

    llvm::Value* vif_head_ptr(Signal sig, uint32_t edge);

    bool def_relative_for(const SignalSlot& owner) const;

    llvm::Value* shadow_ptr(const SignalSlot& owner, uint32_t field);

    llvm::GlobalVariable* anchor_shadow_base(Anchor& a);

    void emit_state_global();

    llvm::GlobalVariable* ensure_ctx(Anchor& a);

    llvm::Value* ctx_field(Anchor& a, uint32_t field, llvm::Type* ty);

    // The address of a field of the instance record ctx_field reads.
    llvm::Value* ctx_field_ptr(Anchor& a, uint32_t field);

    // The record of the instance a store to `s` lands in (see record_ptr).
    llvm::Value* record_ptr(const SignalSlot& s, llvm::Value* vif_ctx);

    // The anchor of the instance scope that owns process `p`, or no_anchor.
    uint32_t process_anchor(const Process& p) const;

    // Install a runtime instance context for the duration of one access (see
    // LValue::vif_ctx). Every def-relative base -- storage, NBA shadow, wait
    // buckets, dump-var index -- then resolves against that instance instead of
    // the one whose body is being emitted.
    //
    // The ANCHOR is half the override: a record only describes the definition it
    // was laid out for, so it may serve only signals of that anchor. A body-wide
    // install (a ctx-parameterized subroutine) can otherwise reach a signal of
    // some other scope -- a hierarchical reference out of the interface -- whose
    // ctx_ty is a different layout, and GEP a plausible offset off the wrong
    // record. ctx_override_for is the gate every base consults.
    class CtxOverride {
    public:
        CtxOverride(Backend& be, llvm::Value* ctx, uint32_t anchor)
          : be_(be)
          , saved_(be.ctx_override_)
          , saved_anchor_(be.ctx_override_anchor_) {
            if (ctx != nullptr && anchor != SignalSlot::no_anchor) {
                be_.ctx_override_        = ctx;
                be_.ctx_override_anchor_ = anchor;
            }
        }
        ~CtxOverride() {
            be_.ctx_override_        = saved_;
            be_.ctx_override_anchor_ = saved_anchor_;
        }
        CtxOverride(const CtxOverride&)            = delete;
        CtxOverride& operator=(const CtxOverride&) = delete;

    private:
        Backend&     be_;
        llvm::Value* saved_;
        uint32_t     saved_anchor_;
    };

    uint32_t lvalue_ctx_anchor(const LValueInfo& lv) const;

    bool ctx_override_for(const SignalSlot& owner) const;

    void materialize_group_ctx();

    llvm::GlobalVariable* shadow_base_gv();

    llvm::Value* lv_field_ptr(const LValue& lv, uint32_t field);
    // The address of the leaf slot an lvalue designates, without a field select.
    llvm::Value* slot_ptr(const LValue& lv);
    // The same selection rooted at `slot` itself, as a whole-slot lvalue.
    LValue slot_lvalue(const LValueInfo& sel, llvm::Value* slot);
    // An lvalue that can be dereferenced whether or not `g` is valid: `g` itself when
    // it cannot be invalid, else its leaf slot where valid and a scratch slot (holding
    // the element default) where not. For a runtime routine that writes through raw
    // pointers, and for snapshots taken before such a write.
    LValue safe_lvalue(const Guarded& g);
    llvm::Constant* slot_default_const(llvm::StructType* slot_ty, uint32_t width, bool four_state,
                                       bool has_z);

    RefActual ref_actual_arg(const Guarded& raw, Ref type);

    llvm::Value* ref_witness_chain(const RefActual& ra);

    // The bound word a queue `ref` formal is passed: the actual's own (a ref formal passed
    // on keeps the one it was given), else its declared type's.
    llvm::Value* ref_queue_bound(const Guarded& actual, Index actual_ix);

    // The max index a queue operation on `lv` enforces: the bound a `ref` formal was passed
    // if `lv` is one, else `type_bound`, its declared type's.
    llvm::Value* queue_bound_of(const LValueInfo& lv, uint64_t type_bound);

    llvm::Value* ref_actual_ptr(const Guarded& lv, Ref type);

    llvm::Value* lv_mm_ptr(const LValue& lv);
    llvm::Value* lv_z_ptr(const LValue& lv);

    // -- Per-process lowering --

    llvm::Function* lower_group(const std::vector<uint32_t>& members);

    // -- Functions --
    //
    // Each ir::Function becomes a plain (non-coroutine) LLVM function
    //   <result> @<mod>.fn.<name>(ptr state, ptr rng, <formals...>)
    // where a scalar formal or result crosses by domain: a 2-state one as one iW
    // (one pointer to the iW slot for an out / inout), a 4-state one as the
    // (i(2W), iW) plane pair ((ptr, ptr) for an out / inout; `{ i(2W), iW }` for a
    // result). Void return / no result for a void function. Locals live in a
    // per-call stack frame buffer, so recursion and `automatic` lifetime are just
    // ordinary stack frames; module signals are still reached through `state`.

    uint32_t width_of(Ref type) const;

    bool is_void(Ref type) const;

    llvm::Type* fn_return_ty(Ref return_type);

    bool abi_four_state(Ref type) const;

    void push_scalar_arg(std::vector<llvm::Value*>& argv, Plane pl, bool four);

    void push_scalar_out_arg(std::vector<llvm::Value*>& argv, const LValue& lv, bool four);

    llvm::Type* dpi_c_llvm_ty(DpiCType t);

    static bool is_dpi_vec(DpiCType ct);

    llvm::Function* declare_dpi_import(FunctionId id);

    llvm::Function* declare_function(FunctionId id);

    llvm::Function* declare_task(FunctionId id);

    // -- The record of a subroutine's instance --
    //
    // A function or task of an instance takes that instance's record as its first
    // argument and addresses the instance through it, as a group does: its own
    // storage, ids, wake buckets and the rest from the record, other instances'
    // signals through bindings. One of no instance (a package's, `$unit`'s, a
    // virtual interface body) takes the root state, which nothing reads, and
    // addresses absolutely.

    // The anchor of the instance `f` belongs to, or no_anchor.
    uint32_t subroutine_anchor(const Function& f) const;

    // The first argument of a direct call of `fid`: the record of the instance it
    // belongs to -- the caller's own when it is the same instance, the one its
    // function binding holds (Anchor::fn_externs) when the caller names it by an
    // extern declaration -- else the root state. A caller that names the record
    // of another instance by its symbol cannot be shared (taint).
    llvm::Value* callee_record(FunctionId fid);

    // What a virtual dispatch passes: the callee is chosen at run time, so its
    // record cannot be, and a vtable entry of an instance's method is a thunk
    // that supplies it (vtable_entry). The root state, like any callee that
    // belongs to no instance reads.
    llvm::Value* dispatch_record();

    // The pointer a vtable or an interface-method table holds for `fid`: the
    // function itself, or for one of an instance a root thunk of the same
    // signature that calls it with the instance's record.
    llvm::Function* vtable_entry(FunctionId fid);

    // The thunks of every vtable entry that needs one, made before any body so
    // the records they name exist when main fills them.
    void make_vtable_entries();

    // The records of the instances that export a subroutine to C, created before
    // main fills them: the export thunks come after it.
    void reserve_export_records();


    uint32_t formal_param_count(const Function& f, size_t k) const;

    uint32_t home_param_index(bool is_task) const;

    std::vector<uint32_t> param_indices(const Function& f) const;

    uint32_t task_record_param(const Function& f) const;

    void build_frame_layout(const Function& f);

    void init_frame();

    void deinit_body_strings();

    void lower_function(FunctionId id);

    void emit_agg_copyin(const Function& f);

    // -- Tasks --
    //
    // A task is a switched-resume coroutine (like a process) that also carries a
    // per-call frame (like a function). The ramp builds the frame and parks at the
    // initial suspend; the caller (a process or another task) drives it via
    // lower_task_call_inst. The body may suspend on #delay / @event, in which case
    // the caller suspends too; on completion the task copies output / inout formals
    // back through their pointers and resumes the caller (the record's parent).
    // Installs the instance context of a ctx-parameterized subroutine (see
    // Function::takes_iface_ctx) for its whole body. Held by value in the body
    // lowerer so it unwinds with the frame; the override itself is materialized
    // once the entry block exists, by arm().
    class BodyCtx {
    public:
        BodyCtx(Backend& be, const Function& f)
          : be_(be)
          , saved_(be.body_ctx_fn_) {
            be_.body_ctx_fn_ = f.takes_iface_ctx ? &f : nullptr;
        }
        ~BodyCtx() {
            be_.body_ctx_fn_ = saved_;
            be_.ctx_override_        = nullptr;
            be_.ctx_override_anchor_ = SignalSlot::no_anchor;
        }
        BodyCtx(const BodyCtx&)            = delete;
        BodyCtx& operator=(const BodyCtx&) = delete;

    private:
        Backend&        be_;
        const Function* saved_;
    };

    void arm_body_ctx();

    void lower_task(FunctionId id);

    void bind_ref_formals(const Function& f);

    void emit_copyin(const Function& f);

    void emit_copyout(const Function& f);

    llvm::StructType* awaiter_ty();

    llvm::Value* awaiter();

    llvm::Function* native_cb_trampoline(const char* name, llvm::FunctionCallee target,
                                         llvm::Function*& cache);

    llvm::Function* intra_cb_trampoline();

    llvm::Function* inertial_cb_trampoline();

    llvm::Function* enqueue_trampoline();
    void build_enqueue_trampoline();

    // -- The scheduler trace (docs/design/scheduler-trace.md) --
    //
    // Each emit_trace_* helper plants one call into the runtime's checker (runtime/Trace.h) in a
    // build with CLOTHO_EXTRA_ASSERTS when the config asks for the check, and emits nothing
    // otherwise, so the code a shipped build generates is unchanged. A park site cannot compile
    // without saying what it parks for (TracePark), nor a wake site without its cause
    // (TraceCause).

    // What a park waits for. `kind` is RT_TRACE_CTL_*.
    struct TracePark {
        uint32_t                  kind  = 0;
        // An event control: its list, from the IR facts and not from the buckets.
        std::span<const WaitEdge> edges = {};
        // A delay control: the ticks, an i64 (0: the `#0` region).
        llvm::Value*              delay = nullptr;
        // A park on a record or a queue (a join, a task call, a semaphore or mailbox, `await`,
        // `wait fork`, `expect`): the address that names it, which the wake that ends the park
        // names too (B43).
        llvm::Value*              rec   = nullptr;
        // Where the construct is, when it is not the instruction being lowered.
        const SourceText*         where = nullptr;
    };

    // What pushed an activation: RT_TRACE_*, and what it names -- the signal a store wrote and
    // the change it made (RT_TRACE_POS ...) for a bucket's scan, the object for an event's, the
    // record or queue a park waits on for a completion's, and the ring it pushes onto.
    struct TraceCause {
        uint32_t              kind = 0;
        std::optional<Signal> sig  = std::nullopt;
        uint32_t              fact = 0;
        llvm::Value*          obj  = nullptr;
        // An i32 (RT_TRACE_QUEUE_*); null: the Active ring.
        llvm::Value*          ring = nullptr;
    };

    bool trace_on() const;

    // Where the instruction being lowered is, for a control or an origin.
    std::string trace_here();

    // `where` as the control of a park names it.
    std::string trace_where(const TracePark& park);

    // Where process `proc` is, for the control of its static subscription: its span, resolved.
    SourceText trace_process_text(const Process& proc);

    // A NUL-terminated string constant of module `m`, once per text.
    llvm::Constant* trace_string(llvm::Module& m, const std::string& text);

    // The constant record of a park site or an origin (rt_trace_control), in the module `m`.
    llvm::Constant* trace_control(llvm::Module& m, uint32_t kind, const std::string& where);

    // A signal's name as a constant string for a report, or a null pointer where the code that
    // names it is shared by instances that bind it differently.
    llvm::Constant* trace_signal_name(Signal sig);

    // The entry of a list for one wait edge: the storage or object it names, and its name and
    // edge.
    struct TraceEntry {
        llvm::Value* x;
        llvm::Value* name;
        uint32_t     edge;
        // The rt_trace_shape of the storage (null: the checker reads nothing there).
        llvm::Value* shape;
    };
    TraceEntry trace_entry(const WaitEdge& e);

    // How the checker reads the bytes of signal `sig`'s storage (rt_trace_shape), as a constant of
    // module `m`, or a null pointer for storage it does not read: an event, a string, a container,
    // an aggregate, or one past a size that keeps the park's copy small.
    llvm::Constant* trace_shape(llvm::Module& m, Signal sig);

    // What a bracket saw of one write: i1 values, null where the bracket did not compute or
    // read one (S19 skips what no waiter consumes).
    struct TraceSeen {
        llvm::Value* old_must = nullptr;
        llvm::Value* old_may  = nullptr;
        llvm::Value* new_must = nullptr;
        llvm::Value* new_may  = nullptr;
        llvm::Value* diff     = nullptr; // a must or may bit differs
        llvm::Value* zdiff    = nullptr; // the z word differs
        llvm::Value* pos      = nullptr; // the facts the code computed
        llvm::Value* neg      = nullptr;
        llvm::Value* any      = nullptr;
        bool         four     = false;
        bool         has_z    = false;
        // A write the code does not classify: it wakes every level waiter.
        bool         level    = false;
    };

    // The bits of a write from the words before and after: bit 0 of the planes, whether they
    // differ and whether the z word does.
    TraceSeen trace_seen_words(llvm::Value* old_mm, llvm::Value* new_mm, llvm::Value* old_z, llvm::Value* new_z,
                               uint32_t width, bool four, bool has_z);

    // Report a write of the storage `x` (null: no waiter names it) before its wakes
    // (rt_trace_change); `path` is RT_TRACE_CHG_*.
    void emit_trace_change(uint32_t path, std::optional<Signal> sig, llvm::Value* x, const TraceSeen& seen);

    // A new activation: `a` is the handle its ramp returned, `parent` the creator's (null: none).
    void emit_trace_spawn(llvm::IRBuilder<>& b, llvm::Value* a, uint32_t origin, const std::string& where,
                          llvm::Value* parent);

    // The park of the body being lowered. Returns its control, which the resume names; null when
    // nothing is emitted.
    llvm::Constant* emit_trace_park(const TracePark& park);

    void emit_trace_wake(llvm::IRBuilder<>& b, llvm::Value* a, const TraceCause& why);

    // Whether the dispatch of `a` may go on (an i1), or null when nothing is emitted.
    llvm::Value* emit_trace_dispatch(llvm::IRBuilder<>& b, llvm::Value* a, uint32_t how);

    void emit_trace_resume(llvm::Value* a, llvm::Constant* control);

    void emit_trace_end(llvm::Value* a);

    // The node of activation `a` goes on the list of occupants of a `disable` target (`list`, the
    // address of its head), comes off it, is declared by the IR to be on it for the activation's
    // whole life (a fork child), or is linked by the ramp of a fork child before the spawn that
    // announces it (RT_TRACE_BLOCK_*).
    void emit_trace_block(llvm::Value* a, llvm::Value* list, uint32_t how);

    // A `disable` is about to walk the list of occupants at `list`; the activation running it is
    // this body's own, when it has one.
    void emit_trace_disable(llvm::Value* list);

    // The walk of a `disable` (`list`) or a `kill` (null) marks the activation with handle `a` to
    // leave (RT_TRACE_ABORT_*).
    void emit_trace_abort(llvm::Value* a, llvm::Value* list, uint32_t kind);

    // R22: the body's own activation (null in a function) forks onto the join record `rec`
    // (`kind`: RT_TRACE_JOIN_*, `width` children); fork child `a` completes into `rec`; the
    // activation is past the join of `rec`.
    void emit_trace_fork(llvm::Value* rec, uint32_t kind, uint32_t width);
    void emit_trace_child_done(llvm::Value* a, llvm::Value* rec);
    void emit_trace_join(llvm::Value* rec);

    // clotho.run_once is about to run the bodies of one region (RT_TRACE_ORG_PREINIT ...), or has.
    void emit_trace_once(uint32_t kind);

    // A thunk group parks at its static control when its entry returns: `wake` is its wake slot.
    void emit_trace_thunk_park(llvm::Value* wake, const std::string& where);

    // The seed's reports of one row: the spawn of its handle `h`, its static list (`n` entries at
    // `list`, from the IR's wait events) and, when `parked_now` (an i1), its park at the static
    // control `ctl`, which is where a group that is not queued now waits.
    void emit_trace_seed_row(llvm::Value* h, llvm::Value* origin, llvm::Value* ctl, llvm::Value* list, llvm::Value* n,
                             llvm::Value* parked_now);

    // R16: the generated code armed the inertial record `rec` of site `idx` (the dense id of its target, an
    // i32) for the decision's `epoch` (an i64), `ticks` (an i64) from now.
    void emit_trace_inertial_arm(llvm::Value* idx, llvm::Value* rec, llvm::Value* ticks, llvm::Value* epoch);

    // One event the seed links a persistent waiter onto joins the static list of the group `h`.
    void emit_trace_subscribe_event(llvm::Value* h, llvm::Value* obj, llvm::Value* name);

    // A nonblocking update as the checker is told of it (rt_trace_nba_create): the planes of its
    // target and the bits and mask the statement writes into them, positioned at the target's bit
    // offset, as word buffers of the planes' width rounded up to 64-bit words (a null mask is every
    // bit). Nothing is emitted when `on` is false.
    struct TraceNba {
        bool            on    = false;
        llvm::Value*    dst0  = nullptr;
        llvm::Value*    dst1  = nullptr;
        llvm::Value*    val0  = nullptr;
        llvm::Value*    mask0 = nullptr;
        llvm::Value*    val1  = nullptr;
        llvm::Value*    mask1 = nullptr;
        uint32_t        bits0 = 0;
        uint32_t        bits1 = 0;
        // RT_TRACE_NBA_GATED, RT_TRACE_NBA_OPAQUE.
        uint32_t        flags = 0;
        llvm::Constant* name  = nullptr;
    };

    // The update the store `lv <= rhs` creates, computed from the lvalue and the value the way the
    // staging code computes the bits it writes, whichever path stages it. `gated`: a force or assign
    // can drop it at its commit.
    TraceNba trace_nba_of(const LValue& lv, Plane rhs, bool gated);

    // The statement's constant record (rt_trace_nba_site) in module `m`, once per statement.
    llvm::Constant* trace_nba_site(llvm::Module& m, const TraceNba& t, uint32_t path);

    // Report the update: created now (`rec` null, `path` RT_TRACE_NBA_BLOCK ... RT_TRACE_NBA_ZERO), or
    // armed on the record `rec` for the timer or the event to release (RT_TRACE_NBA_TIMER, _EVENT);
    // a timer's delay is `ticks` (an i64).
    void emit_trace_nba(llvm::Value* rec, const TraceNba& t, uint32_t path, llvm::Value* ticks = nullptr);

    // One event a `<= @e` record waits for: the storage of a signal (`edge` RT_TRACE_POS ...) or an event
    // object (RT_TRACE_OBJ).
    struct TraceTrigger {
        llvm::Value* x;
        uint32_t     edge;
    };

    // The events of the `<= @e` record `rec` just armed, and its repeat count `count` (an i32).
    void emit_trace_nba_events(llvm::Value* rec, llvm::Value* count, llvm::ArrayRef<TraceTrigger> trigs);

    // The scheduler enters `region` (RT_TRACE_REG_*).
    void emit_trace_region(uint32_t region);

    // The NBA or Re-NBA commit begins or ends.
    void emit_trace_nba_pass(bool begin, uint32_t region);

    // A `->>` links event object `obj` onto the pend chain, or `obj` triggers (RT_TRACE_TRIGGER_*).
    void emit_trace_pend(llvm::Value* obj);
    void emit_trace_trigger(llvm::Value* obj, uint32_t kind);

    // Report the store `store` of a force or a procedural `assign` (docs/design/scheduler-trace.md), which
    // its mark says is one (ir::OverrideMark), after it: `lv` is the lvalue it stored.
    void emit_trace_override(Index store, const OverrideMark& mark, const Guarded& lv);

    // Every park of a coroutine goes through here, and says what it parks for.
    void emit_suspend(const char* label, const TracePark& park);

    void lower_delay(Index amount);

    void emit_delay_timer(llvm::Value* ticks);

    void emit_entry(llvm::Value* q, llvm::Value* slot_idx, llvm::Value* handle, llvm::Value* flag_ptr);

    // One persistent subscription as the seed's tables hold it (plan_static_subscribe):
    // an event's node and the variable whose object it links onto. A signal's
    // subscription is an entry of its static waiter list, which plan_static_subscribe
    // writes into the table itself, so it returns no slot.
    struct StaticSub {
        // The node of the persistent pool that links onto the object's list.
        llvm::Constant* slot = nullptr;
        // The address of the variable's handle, which names the object when the
        // links are made.
        llvm::Constant* handle   = nullptr;
        bool            is_event = false;
    };

    // Subscribe the group whose wake slot is `wake_slot` to (sig, edge): the next
    // entry of the signal's static waiter list, or a node of an event's. `trigger`
    // is the wake-word bits the entry sets beside bit 0 (trigger_mask).
    StaticSub plan_static_subscribe(Signal sig, uint32_t edge, uint32_t wake_slot, uint32_t trigger);

    // The trigger bits of the gated members of fusion group `g` that wait on `sig`
    // (trig_bit_): what an event on `sig` sets in the group's wake word. 0 for a
    // group with no gated member.
    uint32_t trigger_mask(uint32_t g, Signal sig) const;

    // The word of clotho.wait.static: i64 in a design with gated comb members
    // (triggers_), whose entries carry trigger bits, i32 otherwise.
    llvm::IntegerType* sta_word_ty();

    void emit_dynamic_register(Signal sig, uint32_t edge);

    void emit_wait_suspend(const TracePark& park);

    void lower_wait(ExtraIndex info);

    // The events of an intra-body wait, from a Wait op (lower_wait) or, for a process that
    // waits at its head (waits_at_head), from its leading list.
    void lower_wait_edges(std::span<const WaitEdge> events, const SourceText* where = nullptr);

    // The one place a body arms its process's wake word before a park (TagInfo::arms_wake).
    void emit_arm_wake_word();

    // How always process `k` waits for its leading list (S1 of docs/design/scheduler-rules.md).
    // Subscribed statically: the seed subscribes it once and the body runs body-first in a
    // forever loop. Waits at its head: its body holds a park that arms its wake word, so
    // the static entry would wake it there (B51); it is started by the seed and waits for the
    // list as an ordinary intra-body control, each time round its loop. Neither for an
    // always with no list, which loops in its body, nor for any other process.
    bool subscribed_statically(uint32_t k) const;
    bool waits_at_head(uint32_t k) const;

    // -- Root from tables (RootTables.cpp) --
    //
    // What differs per instance or per group is data root's loops walk, so the code
    // of root is the same size for any design: the instance records are initializers
    // of their globals, and the creation, start and subscription of every group, the
    // run-once regions and the dump registration are tables behind one loop each.

    // The power-on value of every instance record (and the other link-time constants
    // of root's globals), as the initializers of the globals themselves.
    void fill_instance_records(const std::vector<llvm::Function*>& procs);

    // Run the groups of one activation once each, in order, from a table: a call of
    // `clotho.run_once` and no code of its own per group. Nothing is emitted when the
    // design has none.
    void emit_run_once(Activation which, llvm::Value* wheel, const std::vector<llvm::Function*>& procs);

    llvm::Function* run_once_fn();

    // The seed (emit_active_run): create every group's handle, start the ones that
    // start now and subscribe the sensitive ones, from tables behind `clotho.seed`.
    void emit_seed(llvm::Value* wheel, const std::vector<llvm::Function*>& procs);

    bool has_preponed() const;

    // Whether the design files a `cover` site's counts (ir::Severity::Cover), which is what
    // makes a `--coverage` report worth publishing a model for with no covergroup.
    bool has_cover_sites() const;

    bool has_observed() const;

    bool has_program() const;

    bool has_program_initial() const;

    bool has_reactive_continuous() const;

    bool has_renba() const;

    bool is_reactive_fn(FunctionId id) const;

    void build_program_fns();

    bool is_program_fn(FunctionId id) const;

    void collect_home_callees(const Ir&                                   ir,
                              const std::vector<std::vector<FunctionId>>& slot_fns,
                              const std::vector<std::vector<FunctionId>>& iface_fns,
                              std::vector<FunctionId>&                    out) const;

    void build_shared_home_fns();

    bool is_reactive_home_fn(FunctionId id) const;

    bool is_shared_home_fn(FunctionId id) const;

    llvm::Constant* program_live_ptr();

    void build_program_instances();

    void build_program_exit_owners();

    uint32_t program_exit_owner_of(FunctionId id) const;

    // What a subroutine's key says of the program its `$exit` ends: none or
    // ambiguous as they are, the instance the subroutine belongs to as one value,
    // any other instance as itself.
    uint32_t program_exit_relation(FunctionId id, uint32_t anchor) const;

    // The anchor whose records hold program instance `inst` (that of its processes).
    uint32_t program_inst_anchor(uint32_t inst) const;

    // Program instance `inst` as an IR value: the own record's field when the body
    // being lowered is that instance's, else the constant (which taints).
    llvm::Value* program_inst_value(uint32_t inst);

    // The design-wide index of process `k` as an IR value, read from the record of
    // the instance that owns it when that is the instance being lowered, else a
    // constant (which taints).
    llvm::Value* proc_index_value(uint32_t k);

    // The flat id of `disable` target `t` / covergroup type `t` as an IR value: read
    // from the own record when the instance being lowered declares it, a constant
    // for one of no instance (a package's: the same in every instance), and a
    // constant that taints for another instance's.
    llvm::Value* disable_target_value(uint32_t t);
    llvm::Value* cover_type_value(uint32_t t);

    void lower_program_exit(Index i);

    uint32_t program_inst_of(uint32_t proc_index) const;

    llvm::Value* program_inst_live_ptr(llvm::Value* inst);

    void emit_program_end(uint32_t proc_index);

    void build_reactive_fns();

    void reject_unsupported_reactive(const std::string& where, const Ir& ir);

    bool reaches_fork(const Ir& ir);

    void reject_resume_once(const Ir& ir, std::string_view region, std::string_view what);

    void emit_main(const std::vector<llvm::Function*>& procs);

    // -- Precise global roots (docs/design/garbage-collection.md) -------------

    void emit_gc_root_tables();

    // Emit `body(row)` once for each of `rows`, as one loop over a private
    // constant table of them, `row` being the address of the entry. What root
    // sets up for each instance goes through here, so that root's code is the
    // same size however many instances the design has.
    void emit_rows(const std::vector<llvm::Constant*>& rows, llvm::Type* row_ty, const char* name,
                   llvm::function_ref<void(llvm::Value* row)> body);

    void signal_handle_offsets(const SignalSlot& s, uint64_t base, std::vector<uint32_t>& out);

    void signal_gc_containers(const SignalSlot& s, uint64_t base, std::vector<GcContainer>& out);

    llvm::Constant* gc_roots_global(llvm::Constant*                 base,
                                    const std::vector<uint32_t>&    offsets,
                                    const std::vector<GcContainer>& containers,
                                    uint32_t                        index,
                                    llvm::StructType*               owner,
                                    uint32_t                        cards_field,
                                    uint32_t                        flags_field);

    llvm::Constant* gc_config_global();

    llvm::Constant* cover_array(llvm::StructType*                   row_ty,
                                const std::vector<llvm::Constant*>& rows,
                                const std::string&                  nm);

    llvm::Constant* cover_string(const std::string& s);

    llvm::Constant* cover_config_global();

    // Per-(signal, edge) capacities for the two wait queues. Indexed
    // [signal][static_cast<uint32_t>(edge)] (0=pos, 1=neg, 2=any).
    struct WaitCounts {
        // Static queue: one slot per sensitivity wait event (an always block's
        // @(edge sig)). Membership is fixed for the whole run, so this is exact.
        std::vector<std::array<uint32_t, 3>> sta;
        // Dynamic queue: one slot per distinct process that does an intra-body
        // @(edge sig). A process holds at most one such slot per (signal, edge)
        // at a time.
        std::vector<std::array<uint32_t, 3>> dyn;
    };

    static bool edge_is_handle(const WaitEdge& e);

    WaitCounts wait_counts() const;

    llvm::StructType* wait_elem_ty();

    llvm::StructType* event_obj_ty();

    llvm::StructType* event_node_ty();

    // Field indices of event_obj_ty, the mirror of rt_event. Field 0 is the
    // collector's descriptor word.
    static constexpr uint32_t kEventTrig    = 1;
    static constexpr uint32_t kEventWaiters = 2;
    // Next object on the NBA pending chain, or null when this one is not on it.
    static constexpr uint32_t kEventNextPend = 3;
    // The event's runtime dump-var index, or -1 when it is not dumped. Carried in
    // the object because a fire reached through a handle does not know which
    // declared event it landed on, and the VCD dirty set is index-based.
    static constexpr uint32_t kEventVcd     = 4;
    // The object's id as a `<= @e` / `->> @(e)` control, or 0 (rt_event_trig_id).
    static constexpr uint32_t kEventTrigId  = 5;
    static constexpr uint32_t kEventPending = 6;

    static constexpr uint32_t kNodeNext   = 0;
    static constexpr uint32_t kNodePrev   = 1;
    static constexpr uint32_t kNodeHandle = 2;
    static constexpr uint32_t kNodeFlag   = 3;
    // The object this node is linked onto. Recorded at link time so unlinking is
    // correct even when the event VARIABLE is reassigned while we are parked --
    // `@(a)` captures the object a named when the wait executed (LRM 15.5.5), and
    // the node must come off that object, not off whatever `a` names on resume.
    static constexpr uint32_t kNodeOwner  = 4;

    // The object a handle names (the null object for a null handle), the same for
    // a handle known not to be null, and the object a declared event names now
    // (see Events.cpp).
    llvm::Value* event_obj_of(llvm::Value* handle);

    llvm::Value* event_obj_live(llvm::Value* handle);

    llvm::Value* load_event_handle(Signal sig);

    llvm::Value* event_field(llvm::Value* obj, uint32_t field);

    static const char* edge_suffix(uint32_t edge);

    llvm::Value* event_obj_for(Signal sig);

    void build_wait_queues();

    void build_instance_ctx_layout();

    void compute_subscription_order();

    static bool is_shuffle(const Ir& ir, Index i);

    static bool ir_draws_rng(const Ir& ir);

    void build_rng_fns();

    void build_rng_global();

    // Comb-fusion eligibility (analysis only — grouping lands with the comb
    // fusion phase). A member of a union-sensitivity fused group can be run
    // when its own trigger did NOT fire. Such a spurious run is unobservable —
    // hence LRM-legal under the as-if rule — only when the body is a pure
    // deterministic function of its signal reads and every write is
    // change-detected: unchanged reads recompute unchanged values, and
    // service_wait_queue skips the wake scan when old == new, so nothing
    // downstream can tell the run happened. The verdict enumerates exactly the
    // conditions that argument needs; purity is a whitelist, so a new IR tag
    // defaults to ineligible.

    void report_dedup_stat();

    static std::string normalize_shape(llvm::Function* fn, llvm::ModuleSlotTracker* mst = nullptr,
                                       bool number_inst_symbols = true);

    void report_dedup_shapes(const std::vector<llvm::Function*>& group_fns);

    void report_unit_code(const std::vector<llvm::Function*>& group_fns);

    // -- Code once --

    // The code of a unit's group is lowered once, from the first instance whose
    // imports are alike, and every instance runs it with its own record; the
    // functions and tasks of a unit are lowered once too (below). Lowering that
    // bakes something of the instance it is lowered for (a symbol of its
    // storage, a function copy only it calls, its name, a covergroup index)
    // cannot be shared: it taints the lowering, and the instances lower their
    // own. `taint` is a no-op outside a shared lowering.
    void taint(const char* why);

    // What decides the code of the groups and subroutines of the instance of
    // `anchor`: the owner and position of every signal its bindings name, and
    // which of them alias. Instances with equal keys lower alike.
    std::vector<uint64_t> code_key(uint32_t anchor) const;

    // What decides whether group `g` of the instance of `anchor` lowers like the
    // same group of another instance: its code key, and the functions the group
    // names, as declared. A function is the one declaration to every instance
    // of its family and another to an instance outside it, so instances whose
    // calls land in different functions lower differently.
    std::vector<uint64_t> group_key(uint32_t g, uint32_t anchor) const;

    // -- Subroutines once --
    //
    // The functions and tasks of one unit's instances that lower alike are a
    // family: the code is lowered once, for the first of them, into the unit's
    // module, and every instance's subroutine is that function, called with the
    // record of the instance it belongs to. What decides a family is
    // `subroutine_key`; a subroutine whose key matches no earlier one starts a
    // family, and one whose lowering bakes something of its instance (a taint)
    // stays its own. A caller's key names the functions it calls as they were
    // settled, so subroutines are lowered callees first (`plan_subroutines`: the
    // order of the call graph's strongly connected components); a cycle of
    // subroutines is never shared.

    // Every function `ir` names directly: its call, task enable and fork edges,
    // and the bodies it hands to the Postponed, Reactive and monitor machinery.
    static void direct_callees(const Ir& ir, std::vector<FunctionId>& out);

    // Where each function belongs (subroutine_home_), how many instances each
    // unit has, and the order the functions are lowered in.
    void plan_subroutines();

    // The module a function is emitted into: its unit's, else root.
    ModuleEnv* subroutine_env(FunctionId id);

    // -- Branch feedback (docs/design/feedback.md) --
    //
    // With `config_.feedback_report` set, every body bumps the probes its layout
    // places (feedback::layout_body), and the map states each branch edge's count
    // from them. An owner holds the counters of the code one module holds for one
    // unit (or for one instance of no unit, or root), so the code a unit's instances
    // share names the same counters in every instance, and a body is keyed by its
    // ordinal in the owner, which is the same in every instance.

    // Lay out every body's probes; when collecting, define each owner's counter
    // array, and with `config_.feedback_use`, read each body's saved weights.
    // Before any body lowers.
    void plan_feedback();

    // Steady-state census (experiment, ir/Census.h): lay out every body's counters
    // before any body lowers, then instrument each instruction around its lowering.
    void         plan_census();
    void         emit_census_pre(Index i);
    void         emit_census_post(Index i);
    llvm::Value* census_slot(uint32_t owner, uint32_t slot);
    void         emit_census_addr(uint32_t owner, uint32_t slot, llvm::Value* addr);

    // Speculation proof of concept (ir/Census.h): read CLOTHO_SPEC_FILE, then tag
    // the folding loads' values and the redundant stores' old/new snapshots.
    void plan_spec();
    void emit_spec_tags(Index i);
    void spec_tag_pair(llvm::Value* old_v, llvm::Value* new_v);
    bool spec_store_here() const;

    // Tag the branch `br` lowering the reported branch `inst` of the body being
    // lowered with its site (`!clotho.site`), by which apply_profile weights it
    // after lowering, from a saved profile or a run's counters. `case_arms` gives a
    // switch's arm for each of its case values in order. Nothing outside feedback.
    void tag_site(llvm::Instruction* br, Index inst, std::span<const uint32_t> case_arms = {});

    // A branch the code generator adds on a fact the design's activity decides (a
    // store's change, a wake bucket's edge), from the insert point to `taken` or
    // `other` on `cond`, weighted `fallback` until a profile says otherwise: its
    // taken edge's counter when collecting (feedback::GenSite), and its site's
    // tag. Keyed by the instruction being lowered and the order of such branches
    // within it, which every instance and compilation agree on.
    struct GenBranch {
        int64_t  slot  = -1;
        uint32_t owner = 0;
    };
    GenBranch gen_cond_br(llvm::Value* cond, llvm::BasicBlock* taken, llvm::BasicBlock* other, llvm::MDNode* fallback);

    // Bump `g`'s taken counter at the insert point (the head of its taken edge).
    void emit_gen_taken(const GenBranch& g);

    // Bump the counter of the thunk group `g`'s activations, which its members'
    // Entry probes read (feedback::Body::entry_from), when it has one.
    void emit_group_count(uint32_t g);

    // Grow each owner's counter array to hold the GenSites lowering added.
    void finalize_feedback();

    // The state slots value stability samples, once every state global exists
    // (docs/design/feedback.md, "Value stability"); nothing unless asked for.
    void plan_stability();

    // Whether the body being lowered has the probe (`inst`, `kind`, `edge`).
    bool has_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge = 0) const;

    // Bump the probe (`inst`, `kind`, `edge`) of the body being lowered at the insert
    // point; nothing when the body has no such probe.
    void emit_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge = 0);

    // The symbol of a function or task (`kind` is ".fn." or ".task."): its
    // instance's name and its own, made unique across every module.
    std::string subroutine_symbol(const Function& f, std::string_view kind);

    // The prefix of the symbols of root's own code (what belongs to no unit, and
    // the link glue): a unit named like the design cannot collide with it.
    static constexpr std::string_view kRootSymbol = "clotho.root";

    // What leads the symbol (and frame type name) of subroutine `f`: its unit's
    // key, or root's prefix for one built without a unit.
    std::string subroutine_base(const Function& f);

    // What decides the code of subroutine `f`: its unit and ordinal, the code
    // key of its instance, what the design says of it (home region, random
    // stream, program exit) and the functions it calls as declared, with
    // whether each may finish.
    // `scc` is the cycle `f` is in, when the key is that of a member of one: the
    // members it calls are named by their place in it.
    std::vector<uint64_t> subroutine_key(uint32_t f, const std::vector<uint32_t>& scc = {}) const;

    // Lower the members of one cycle of the call graph (see Families.cpp).
    void lower_cycle(std::vector<uint32_t> members);

    // Lower every function and task, callees first, once per family.
    void lower_subroutines();

    void lower_subroutine(FunctionId id);

    static bool scan_finish(const Ir& ir, std::vector<FunctionId>* out);

    std::vector<uint8_t> compute_may_finish(std::vector<uint8_t>* direct_out = nullptr) const;

    void report_finish_stat() const;
    void report_never_x_stat() const;

    void report_comb_fuse_stat() const;

    void compute_fusion_groups();

    void build_sched_groups(const std::vector<uint32_t>& pos);

    std::vector<llvm::Function*> emit_sched_entries(const std::vector<llvm::Function*>& group_fns);

    llvm::Function* emit_unit_entry(llvm::Function* row, uint32_t g0);

    // Decide which signals live only within one comb group's activation
    // (local_net_), before the state layout is final.
    void classify_local_nets();

    // While a comb group with gated members lowers: open, at the activation's start,
    // the trigger word and one changed flag per signal a gated member reads from an
    // earlier member (chg_track_); close them at its end.
    void open_group_triggers(const std::vector<uint32_t>& members);
    void close_group_triggers();

    // Whether member `m` of the group being lowered runs this activation: an event on
    // one of its own signals set its trigger bit, or an earlier member's store changed
    // a signal it waits on. Null for an ungated member, which always runs.
    llvm::Value* member_runs(uint32_t m);

    void build_nba_state();

    void block_register(Signal sig, const llvm::APInt& mask, bool dynamic);

    llvm::Constant* block_not_queued();

    // The descriptor of an NBA block -- the entry of root's table by block id, and
    // the one argument of its commit function: { the commit function, the record of
    // the instance that writes the block (null when it belongs to none), the next
    // pending block }. A fixed link ABI: a unit's commit function names nothing else
    // of root.
    llvm::StructType* nba_desc_ty();

    void emit_block_commit_tail(llvm::Value* desc);

    // The commit function of each block a lowering from block id `first` on
    // registered, emitted into the module that lowering went into (its unit's, or
    // root's for a body of no instance) and named from `owner`, the function it
    // lowered.
    void emit_block_commits(uint32_t first, llvm::Function* owner);

    void emit_block_commit_fn(uint32_t id, const std::string& name);

    void emit_block_commit_body(uint32_t id);

    llvm::Value* nba_hold_active(const NbaHold& hold);

    static NbaHold nba_hold_of(const Ir& ir, Index store);

    llvm::Value* agg_leaf_ptr(llvm::Value* base, llvm::Type* root_ty,
                              const std::vector<uint32_t>& path, uint32_t field);

    void emit_agg_commit(Signal sig, const llvm::APInt& mask);

    void finalize_block_nba();

    int32_t trigger_id(Signal sig, uint32_t edge) const;

    bool signal_has_waiters(Signal sig) const;

    bool signal_has_level_waiters(Signal sig) const;

    // Whether some waiter of `sig` (a static or dynamic queue entry, a virtual
    // interface waiter, or a `<= @e` trigger) is subscribed to `edge`.
    bool signal_has_bucket(Signal sig, Edge e) const;

    llvm::Value* load_mm(Signal sig);

    uint32_t slot_mm_bits(const LValueInfo& lv) const;

    llvm::Value* load_lv_mm(const LValue& lv);

    llvm::Value* load_lv_z(const LValue& lv);

    // What a store through the wide-select path (LValue::wide_dyn) can change of its
    // target, snapshotted in place of the whole slot: K consecutive 64-bit words
    // around the select's offset in each plane that matters, plus the two words
    // that hold bit 0 of the must and may planes, which is all an edge reads
    // (LRM 9.4.2). A pointer is null for a plane or fact nobody consumes; `mm`,
    // `may`, `z`, `lsb_mm` and `lsb_may` are the values loaded through them
    // (wide_window_snapshot, service_wide_window).
    struct WideWindow {
        uint32_t     words     = 0;
        uint32_t     width     = 0; // the slot's value width W
        bool         four      = false;
        bool         need_any  = false;
        bool         need_edge = false;
        llvm::Value* mm_ptr    = nullptr;
        llvm::Value* may_ptr   = nullptr;
        llvm::Value* z_ptr     = nullptr;
        llvm::Value* lsb_mm_ptr  = nullptr;
        llvm::Value* lsb_may_ptr = nullptr;
        llvm::Value* mm        = nullptr;
        llvm::Value* may       = nullptr;
        llvm::Value* z         = nullptr;
        llvm::Value* lsb_mm    = nullptr;
        llvm::Value* lsb_may   = nullptr;
    };

    // Pre-write snapshot of an lvalue's selected storage, taken so wait-queue
    // servicing can classify the old -> new transition. `mm` is null when the
    // write never wakes anyone; `z` is non-null only when a level waiter exists
    // to consume the z word (a z-only x<->z transition is a value change,
    // LRM 9.4.2, but edges never read z).
    struct ServiceSnapshot {
        llvm::Value* mm = nullptr;
        llvm::Value* z  = nullptr;
        // Whether the target is a change-notified SCALAR class property rather than
        // a signal is read back off the lvalue, which service_after_write holds too;
        // nothing about it can change across the store. That covers every type whose
        // value is one stored word: integral, a class / chandle / virtual interface
        // handle (the word IS the value) and real / shortreal (a 2-state IEEE-754
        // pattern), all classified by the same emit_edge_facts.
        //
        // A waited-on CONTAINER property: there is nothing to snapshot (its value is
        // the container's contents), so the bracket carries only the fact that the
        // notify is owed, and service_after_write fires it unconditionally. Set by
        // the callers that hand a container's handle to a callee, which is the one
        // mutation shape that must notify AFTER the write rather than at it.
        bool container = false;
        // A waited-on STRING property: the pre-write content copy, compared with
        // rt_string_cmp after the write (str_chg_snapshot). Non-null only for a
        // string place carrying a notifier.
        llvm::Value* str = nullptr;
        // The words of a wide-select store's target it can touch, in place of `mm` /
        // `z`, which stay null (wide_window_snapshot).
        std::optional<WideWindow> wide;
        // A write through a `ref` formal: the thunk and context to call after the write; `mm` /
        // `z` hold the old words.
        llvm::Value* ref_fn  = nullptr;
        llvm::Value* ref_ctx = nullptr;
        // A signal a gated member of the comb group being lowered reads from this
        // member: the i1 slot (chg_track_) the write's change sets. `mm` and `z` hold
        // the old words whether or not the signal has waiters.
        llvm::Value* track = nullptr;
        // Speculation guard experiment (CLOTHO_SPEC_GUARDS): the watch key of the
        // written signal, or -1. `mm` and `z` then hold the old words even when the
        // signal has no waiters.
        int64_t      guard   = -1;
        llvm::Value* guard_z = nullptr;
    };

    // Guard experiment: the watch key (unit, byte offset) of a scalar state slot, or
    // -1 for one the guards do not cover; the guard itself; the watch array.
    int64_t      spec_guard_key(const SignalSlot& s);
    void         emit_spec_guard(int64_t key, llvm::Value* old_mm, llvm::Value* new_mm, llvm::Value* old_z,
                                 llvm::Value* new_z);
    void         finalize_spec_guards();
    bool         spec_guards_ = std::getenv("CLOTHO_SPEC_GUARDS") != nullptr;
    std::map<std::pair<std::string, uint64_t>, uint32_t> spec_guard_keys_;

    // Guard experiment (CLOTHO_SPEC_SITES, ir/SpecSites.h): the site of word `field`
    // of `lv`'s storage, or spec::kNoSite for one it does not cover; a load's
    // placeholder; a blocking store emitted by `emit` under its compare, false when
    // the store is not covered; a nonblocking staging's compare after it; a write
    // no compare covers; the sites' names, once lowering is done.
    uint32_t     spec_site(const LValueInfo& lv, uint32_t field);
    uint32_t     spec_intern(uint32_t records, uint32_t ctx_off, llvm::GlobalVariable* gv, uint64_t off, uint32_t bits);
    uint32_t     spec_records(uint32_t anchor, bool shared);
    llvm::Value* spec_load(const LValueInfo& lv, uint32_t field, llvm::Value* v);
    llvm::Value* spec_ne(uint32_t site, llvm::Value* v, bool sunk);
    bool         spec_sunk_store(const LValue& lv, Plane rhs, const std::function<void()>& emit);
    bool         spec_nb_covered(const LValueInfo& lv) const;
    void         spec_nb_guard(const LValueInfo& lv, llvm::Value* mm, llvm::Value* z);
    void         spec_unguarded(const LValueInfo& lv);
    void         spec_write(uint32_t site, spec::WriteKind kind, llvm::Value* stored = nullptr);
    void         finalize_spec_sites();
    const bool   spec_sites_ = std::getenv("CLOTHO_SPEC_SITES") != nullptr;
    // While a sunk store's bracket lowers: its writes are covered.
    bool spec_in_sunk_ = false;
    // While a thunk group's body lowers, and which group.
    bool         spec_thunk_body_ = false;
    uint32_t     spec_group_      = 0;
    spec::Design spec_design_;
    // Per write: the thunk group whose body it is in, or ~0.
    std::vector<uint32_t>                                                                         spec_write_group_;
    std::vector<llvm::GlobalVariable*>                                                            spec_site_gv_;
    std::map<std::tuple<uint32_t, uint32_t, llvm::GlobalVariable*, uint64_t, uint32_t>, uint32_t> spec_site_ids_;
    std::map<uint64_t, uint32_t>                                                                  spec_records_of_;
    std::vector<std::vector<uint32_t>>                                                            spec_record_anchors_;

    // Append the wake thunk and context for ref actual `lv` to `argv` (design_ref_wake_ only).
    // True when the callee wakes at each write, so the call must not service at its return.
    bool push_ref_wake(std::vector<llvm::Value*>& argv, const Guarded& lv, Ref formal_type);

    llvm::Function* emit_ref_wake_thunk(const LValueInfo& lv);

    void emit_ref_wake_call(llvm::Value* fn, llvm::Value* ctx, llvm::Value* changed, llvm::Value* pos,
                            llvm::Value* neg);

    ServiceSnapshot service_snapshot(const Guarded& lv);

    void service_after_write(const Guarded& lv, ServiceSnapshot old);

    std::optional<WideWindow> wide_window_snapshot(const LValue& lv);

    void load_wide_window(WideWindow& w);

    void service_wide_window(const LValue& lv, const WideWindow& old);

    // One old -> new transition's wake facts: which edge buckets fire. A fact is
    // null when its bucket was not requested (no waiters of that kind).
    struct EdgeFacts {
        llvm::Value* pos     = nullptr; // Table 9-2 posedge (a move toward 1)
        llvm::Value* neg     = nullptr; // Table 9-2 negedge (a move toward 0)
        llvm::Value* changed = nullptr; // any value change (level waits)
    };

    EdgeFacts emit_edge_facts(llvm::Value* old_mm, llvm::Value* new_mm, uint32_t width,
                              bool four_state, llvm::Value* old_z, llvm::Value* new_z,
                              bool need_pos, bool need_neg, bool need_any);

    // Table 9-2 posedge / negedge from the LSBs of the must and may planes before
    // and after a store (`old_may` / `new_may` are null for a 2-state slot).
    EdgeFacts emit_edge_bits(llvm::Value* old_m, llvm::Value* new_m, llvm::Value* old_may,
                             llvm::Value* new_may, bool need_pos, bool need_neg);

    // Service `sig`'s waiters after a store; `path` is the write's kind for the
    // trace checker. With `fold_vcd` (the signal's dump-var base) the store's
    // dump-var touch is offered to the Any bucket's shared scan, which makes it
    // only when the value changed (static_scan_fn); true when the scan took
    // it, so the caller must not touch again.
    bool service_wait_queue(Signal sig, llvm::Value* old_mm, llvm::Value* new_mm, llvm::Value* old_z,
                            llvm::Value* new_z, uint32_t path = RT_TRACE_CHG_STORE, int32_t fold_vcd = -1);

    // Fire the buckets a transition's facts select.
    void service_wake_buckets(Signal sig, const EdgeFacts& f);

    void service_change_notify(const LValue& lv,
                               llvm::Value*  old_mm,
                               llvm::Value*  new_mm,
                               llvm::Value*  old_z,
                               llvm::Value*  new_z);

    void fire_event_trigger(Signal sig, uint32_t edge);
    void fire_port_trigger(Signal sig, uint32_t edge);
    llvm::Value* port_trigger_id(Signal sig, uint32_t edge);
    void emit_trigger_fire(llvm::Value* trig_id);

    void emit_release_moment(Signal sig, const EdgeFacts& f, bool canon);
    void emit_bound_notify(Signal sig, const EdgeFacts& f, llvm::Value* mask);

    // The pieces of a (signal, edge) dynamic wake bucket a writer addresses: the
    // waiters' base and their length cell.
    enum class WaitPart : uint8_t { Dynamic, DynamicLen };

    // Where a bucket piece is for the body being lowered: read from the signal's
    // port where the body reaches it, the bucket's own global otherwise.
    llvm::Value* wait_base(WaitPart part, Signal sig, uint32_t edge);

    // The address of the header of (sig, edge)'s static waiter list in
    // clotho.wait.static: through the signal's port where the body reaches it, a
    // constant otherwise.
    llvm::Value* static_list_ptr(Signal sig, uint32_t edge);

    void service_static_queue(Signal sig, uint32_t edge);

    void service_dynamic_queue(Signal sig, uint32_t edge);

    llvm::Function* event_delay_thunk();
    void build_event_delay_thunk();

    void emit_event_pend_guarded(llvm::Value* handle);

    void emit_event_pend(llvm::Value* obj);

    void emit_event_pend_drain(llvm::Value* wheel);

    // `trigger` is RT_TRACE_TRIGGER_NOW for `-> e` and RT_TRACE_TRIGGER_NB for every form of `->>`.
    void emit_event_fire(llvm::Value* obj, llvm::Value* wheel, uint32_t trigger);

    void emit_event_fire_guarded(llvm::Value* handle, llvm::Value* wheel, uint32_t trigger);

    // `skip_flag`: a waiter whose scheduled flag is this one is left alone (the parking thread's own node).
    void emit_event_wake_list(llvm::Value* obj, const TraceCause& why, llvm::Value* skip_flag = nullptr);

    void emit_event_link(llvm::Value* obj, llvm::Value* node, llvm::Value* handle,
                         llvm::Value* flag, bool record_owner = true);

    void emit_event_unlink(llvm::Value* node);

    Plane lower_event_triggered(llvm::Value* obj);

    void emit_dynamic_remove(Signal sig, uint32_t edge);

    size_t fork_child_count() const;

    bool design_forks();

    // Ceiling on the fork-child slots the ring reserves. Two shapes have no static
    // bound at all (below), and a slot is one pointer, so saturating here spends
    // 8 KiB per ring in exchange for never sizing the ring by guesswork.
    static constexpr size_t kMaxForkRingSlots = 1024;

    // Peak number of simultaneously live activations of each function body,
    // relaxed over the static call / spawn graph. Shared by the two bounds that
    // have to stop assuming "one process is one call chain": the active ring's
    // fork-child slots (fork_ring_slots) and the dynamic wait bucket's capacity
    // (wait_counts).
    //
    // A ring entry is the head of one blocked call chain. A process that called a
    // task, or a fork child that called one, has at most ONE resumable coroutine
    // at a time (the caller suspends until the callee completes), so the peak
    // number of live entries is the number of live CHAINS -- and a chain is rooted
    // either at a process (one activation each; a process is ramped once) or at a
    // fork-child activation.
    //
    // A fork-child body belongs to exactly one fork site in exactly one enclosing
    // body, and `join` blocks that body until every child of the site is done, so
    // a site contributes one live child activation per child per live activation
    // of the body containing it -- never accumulating across loop iterations.
    // Hence
    //
    //     mult(process) = 1
    //     mult(f)       = Σ over call / spawn edges (b -> f) of mult(b)
    //
    // where a spawn edge is a Fork naming child f and a call edge is any
    // Call / TaskCall of f. The sum over edges (not over distinct sources) is what
    // makes this survive a shared task body: `fork t(); t(); join` gives t two
    // edges from the same process and so mult(t) = 2, and a width-2 fork inside t
    // then needs 4 slots, not 2. A bound of one slot per child body would assume
    // `join` serialized each fork's reuse, which holds for a single-activation
    // process and is false for a task body shared by several live callers.
    //
    // Relaxed to a fixpoint over the static graph; a DAG converges in at most as
    // many rounds as it has functions. Two shapes make no finite bound possible,
    // and both report `exact = false` with every entry saturated to
    // kMaxForkRingSlots, leaning on the runtime overflow checks rather than
    // pretending to a number:
    //   - recursion (a cycle in the graph): unbounded by construction;
    //   - a virtual task call, followed only to its statically named target (the
    //     bound collect_callees already documents), so a forking override reached
    //     through a handle would otherwise go uncounted.
    //
    // A third shape is unbounded in the child rather than in the graph: a
    // `join_any` / `join_none` site leaves siblings live while the parent walks on,
    // so a loop around the fork accumulates children with no static limit at all.
    // Its children (and everything they call) saturate to the ceiling, which is what
    // sizes every buffer they can occupy -- the rings, the `#0` batches and the
    // dynamic wait buckets. Past the ceiling the guards report; nothing corrupts.
    struct BodyActivations {
        // Live activations per FunctionId.
        std::vector<size_t> mult;
        // Reachable from a fork child through call / spawn edges (a fork child
        // itself included). These are exactly the frames the process-chain bound
        // does not already account for, so a capacity that has a chain term adds
        // only these.
        std::vector<uint8_t> from_fork;
        // False when no finite bound exists and `mult` is saturated throughout.
        bool exact = false;
    };

    BodyActivations body_activations() const;

    size_t fork_ring_slots() const;

    void ensure_active_queue();

    // Threaded dispatch of the active queue (Scheduler.cpp): root's
    // `ptr clotho.active_next()`, which pops the next activation when the active
    // drain is running a chain and it is a thunk, and the return of a thunk entry
    // that tail-calls that activation's entry or returns to the drain.
    llvm::Function* active_next_fn();
    void            emit_thunk_return();

    void ensure_inactive_queue();

    // Buffer selectors for rt_ring_overflow's diagnostic. Kept in step with the
    // names the runtime prints (src/runtime/Scheduler.cpp).
    static constexpr uint32_t kRingActive      = 0;
    static constexpr uint32_t kRingReactive    = 1;
    static constexpr uint32_t kRingInactive    = 2;
    static constexpr uint32_t kRingReInactive  = 3;
    static constexpr uint32_t kRingWaitDynamic = 4;

    void emit_ring_full_check(llvm::IRBuilder<>& b, llvm::Value* head_ptr, llvm::Value* tail,
                              llvm::Value* ring);

    void emit_len_full_check(llvm::IRBuilder<>& b, llvm::Value* len, llvm::Value* cap, uint32_t which);

    // The mask of the scheduler's rings (their capacity - 1) as a value: a constant in
    // root, which owns the rings and is the design's, and a load of root's
    // `clotho.ring_mask` in a unit, whose code must not hold the design's process count.
    llvm::Value* ring_mask(llvm::IRBuilder<>& b);

    bool ring_guard_wanted();

    bool park_claim_wanted() const;

    void emit_active_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void emit_inactive_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void ensure_reactive_queue();

    void ensure_re_inactive_queue();

    void emit_reactive_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void emit_re_inactive_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void ensure_reactive_cont_queue();

    void emit_reactive_cont_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    // -- Where a parked coroutine comes back --
    //
    // A handle parked for a later wake carries its own destination region, in
    // bit 1 of the pointer. Reactive code that blocks -- an action block on an
    // event, a program `initial` on a #delay -- has to be resumed into the
    // REACTIVE ring, and the sites that do the waking cannot work that out for
    // themselves: one static subscription array, one wheel timer callback and
    // one join record each hold handles belonging to bodies with different home
    // regions, so no statically specialized wake site is possible. The
    // suspending body, on the other hand, knows the answer at lowering time.
    //
    // A bit in the pointer rather than a field beside it. The record that
    // decides this is wait_elem_ty: there is one entry per subscription per
    // edge across the whole design, statically sized, so widening it spends
    // real memory in every design -- including every design with no reactive
    // code at all, which is nearly all of them. The tag spends nothing to
    // store, and one `and`, one `icmp` and three `select`s to read, all on a
    // pointer the wake site has already loaded.
    //
    // Bit 1, because bit 0 already means "thunk, not coroutine" (the seed loop
    // in emit_active_run, and the thunk split in both drains). The two tags are
    // mutually exclusive by construction -- a thunk group is elided ordinary
    // code, never reactive -- so the test below is for bit 1 set AND bit 0
    // clear, and the mask is applied only when that holds. A thunk's function
    // pointer therefore never reads as reactive and never has its low bits
    // rewritten, which keeps this free of any alignment assumption beyond the
    // bit-0 one the thunk tag already makes. Coroutine frames come from
    // rt_alloc, whose low three bits are free.
    static constexpr uint64_t kReactiveHomeTag = 2;

    // Bit 2 on top of bit 1: the handle of a reactive-home CONTINUOUS process -- a
    // program's port copy, `assign` or net resolver -- as against program
    // procedural code. emit_wake_push reads it back to pick the reactive
    // CONTINUOUS ring, which the reactive drain empties ahead of the reactive ring,
    // so a program thread never runs while a continuous process that feeds it is
    // still queued (docs/design/program-blocks.md).
    //
    // A refinement of the home tag, not a third region: `(addr & 3) ==
    // kReactiveHomeTag` is still true for it, and `(addr & 7) == kReactiveContTag`
    // is false for a thunk pointer (bit 0) for the same reason the home test is.
    // Set only on the static subscription of such a process (emit_active_run), and
    // read only in a design that has one (design_uses_reactive_cont_), so every
    // other design emits the wake path it always did.
    static constexpr uint64_t kReactiveContTag = kReactiveHomeTag | 4;

    bool reactive_home() const;

    llvm::Value* tag_reactive_home(llvm::IRBuilder<>& b, llvm::Value* handle, bool reactive, bool continuous = false);

    llvm::Value* home_ptr();

    llvm::Value* current_home(llvm::IRBuilder<>& b);

    bool in_coroutine_body() const;

    llvm::Value* callee_home();

    llvm::Value* parked_handle(llvm::IRBuilder<>& b, llvm::Value* handle);

    static bool ir_has_expect_wait(const Ir& ir);

    static bool ir_has_delay(const Ir& ir);

    void emit_wake_push(llvm::IRBuilder<>& b, llvm::Value* parked, const TraceCause& why);

    void emit_zero_delay_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void emit_region_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    // Run the reactive-region arm or the active one according to this body's home.
    // Folded to whichever arm the lexical answer names, except for a body whose
    // home travels with the thread (body_home_is_runtime_: a shared subroutine,
    // LRM 24.3.1, or one that has run an `expect`, 16.17), where it is a branch.
    //
    // A branch and not a select, unlike parked_handle: that one ORs a bit onto a
    // pointer, so both answers are the same instruction. These two destinations are
    // different data structures -- a ring with head/tail versus a batch with a top
    // -- with their own overflow guards, so there is nothing to merge.
    //
    // Each arm may open blocks of its own (the guards do), so the arm's own last
    // block is what branches to the continuation rather than the block created here.
    template<typename Reactive, typename Active>
    void emit_by_home(llvm::IRBuilder<>& b, Reactive&& reactive, Active&& active) {
        // No reactive region set in this design at all: nothing was ever tagged,
        // neither reactive queue exists, and there is no choice to make.
        if (!body_home_is_runtime_ || !design_uses_reactive_) {
            if (reactive_home()) {
                reactive();
            } else {
                active();
            }
            return;
        }
        llvm::Function* fn   = b.GetInsertBlock()->getParent();
        auto*           rbb  = llvm::BasicBlock::Create(ctx_, "home.reactive", fn);
        auto*           abb  = llvm::BasicBlock::Create(ctx_, "home.active", fn);
        auto*           cont = llvm::BasicBlock::Create(ctx_, "home.cont", fn);
        b.CreateCondBr(b.CreateICmpNE(current_home(b), b.getInt8(0)), rbb, abb);
        b.SetInsertPoint(rbb);
        reactive();
        b.CreateBr(cont);
        b.SetInsertPoint(abb);
        active();
        b.CreateBr(cont);
        b.SetInsertPoint(cont);
    }

    // The static wake scan, emitted once per LLVM module and shape and called from
    // every store that wakes a static waiter list (service_static_queue), so a store
    // site holds one call rather than the loop. It takes the address of the list's
    // header. With `vcd` it also takes the store's dump-var index and touches it
    // after the scan. `edge` only shapes the function when the trace checker is on,
    // whose report names the list's edge; the traced form also takes the storage
    // the writer reaches.
    llvm::Function* static_scan_fn(bool vcd, uint32_t edge);
    void            emit_static_scan_rt(llvm::Value* list, const TraceCause& why);

    // A port's storage woken through one shared function per LLVM module and port
    // layout (the bound_notify_fns_ / bound_store_fns_ caches).
    llvm::Function* bound_notify_fn(const PortLayout& pl);
    llvm::Function* bound_store_fn(const PortLayout& pl, bool four);
    void            emit_bound_wake(const PortLayout& pl, llvm::Value* port, llvm::Value* want);

    void emit_dynamic_scan_rt(llvm::Value* base, llvm::Value* lenptr, const TraceCause& why);

    // Run the simulation: seed the active queue with every process, then alternate
    // draining the active queue with ticking the wheel.
    //
    // Draining the queue pops a handle and resumes its coroutine — the first resume
    // runs the body from the start (each process is created suspended at its initial
    // suspend); a later resume continues it past a #delay or @-wait. A resume that
    // finishes the coroutine (coro.done) destroys it (an always block loops forever
    // and never finishes; it just stays suspended in its wait queues).
    //
    // When the queue empties, one rt_wheel_tick advances time to the next instant
    // and fires every timer scheduled there; each timer's callback pushes its
    // handle onto the active queue rather than resuming inline. Control then loops
    // back to drain the queue, so a whole time-instant's worth of woken processes
    // runs together. Repeat until no timers remain.
    // Max process activations at a single time instant before the drain is
    // declared a non-converging zero-delay oscillation and aborted. Far above any
    // real single-instant settle wave (clotho's largest benches settle in well
    // under 500k activations per timestep — combchain ~400k), with a ~25x margin,
    // so it never trips on legitimate designs; low enough to abort in a few
    // seconds (before a typical test-harness timeout mistakes it for a hang).
    static constexpr uint64_t kOscillationLimit = 10'000'000;

    llvm::Value* emit_nba_any_staged();

    // `region` is RT_TRACE_REG_NBA or RT_TRACE_REG_RE_NBA, the pass the commit is.
    void emit_nba_commit(llvm::Value* state, llvm::Value* wheel, uint32_t region);

    void emit_active_run(llvm::Value* state, llvm::Value* wheel, const std::vector<llvm::Function*>& procs);

    // The first argument of the ramp of schedule group `sched`: the record of the
    // instance its code belongs to, or the root state for a group of no instance.
    llvm::Constant* ramp_arg(uint32_t sched);

    // -- Coroutine intrinsics / frame allocator --

    llvm::Function* coro_intr(llvm::Intrinsic::ID id, llvm::ArrayRef<llvm::Type*> tys = {});

    // -- Runtime ABI (runtime/Runtime.h, Gc.h, Coverage.h C ABI; RuntimeAbi.cpp) --
    //
    // rt_fn declares (or fetches) one runtime entry point; each *_fn helper
    // below pins one C signature. Every pointer parameter is an opaque ptr, so
    // the LLVM-side signature is the C one with pointers erased; a helper
    // carries a comment only where the C signature is not obvious from it. Each
    // *_ty below mirrors a runtime C struct and must match it field for field.

    llvm::FunctionCallee rt_fn(const char* name, llvm::Type* ret, llvm::ArrayRef<llvm::Type*> params);
    llvm::Type* raw_ptr_ty();

    llvm::StructType* arg_struct_ty();
    llvm::FunctionCallee fwrite_fn();

    llvm::FunctionCallee strobe_pend_fn();
    llvm::FunctionCallee strobe_pop_fn();

    llvm::FunctionCallee monitor_emit_fn();
    llvm::FunctionCallee monitor_set_fn();
    llvm::FunctionCallee monitor_enable_fn();
    llvm::FunctionCallee monitor_active_ramp_fn();
    llvm::FunctionCallee monitor_active_record_fn();

    llvm::FunctionCallee timeformat_init_fn();
    llvm::FunctionCallee timeformat_set_fn();

    llvm::FunctionCallee finish_coop_fn();
    llvm::FunctionCallee observed_case_violation_fn();
    llvm::FunctionCallee gen_cell_alloc_fn();
    llvm::FunctionCallee gen_cell_free_fn();
    llvm::FunctionCallee observed_flush_fn();
    llvm::FunctionCallee severity_fn();
    llvm::FunctionCallee defer_report_fn();
    llvm::FunctionCallee defer_flush_observed_fn();
    llvm::FunctionCallee defer_flush_final_fn();
    llvm::StructType* bounds_site_ty();
    llvm::FunctionCallee bounds_report_fn();
    llvm::FunctionCallee divzero_report_fn();

    llvm::FunctionCallee wide_sel_fn();
    llvm::FunctionCallee wide_ins_fn();
    llvm::FunctionCallee wide_arith_fn(const char* name);
    llvm::FunctionCallee pow_fn();

    llvm::StructType* null_site_ty();
    llvm::FunctionCallee null_handle_fn();
    llvm::FunctionCallee encoding_violation_fn();
    llvm::FunctionCallee xz_audit_violation_fn();

    // Under CLOTHO_EXTRA_ASSERTS, check a 4-state value's invariants where it is
    // stored, passed or returned (docs/design/kernel.md, Values); emits nothing
    // otherwise. `at` locates the report.
    void emit_encoding_check(Plane v, bool four, Index at);

    // With SimulationConfig::xz_audit, check instruction `i`'s value against the
    // value sweep's claim that it carries no x / no z (DesignFacts ValueBits),
    // after lower_inst has computed it; emits nothing otherwise.
    void emit_xz_audit(Index i);
    // The failing half of an x/z audit check at instruction `at` (emit_xz_audit,
    // and a z an element-wise array copy would drop into a slot with no z word).
    void emit_xz_audit_trap(llvm::Value* x_bad, llvm::Value* z_bad, Index at);

    llvm::StructType* ref_site_ty();
    llvm::StructType* ref_witness_ty();
    llvm::FunctionCallee ref_check_fn();
    llvm::StructType* ref_name_ty();

    llvm::StructType* tagged_site_ty();
    llvm::FunctionCallee tagged_access_fn();

    llvm::StructType* alloc_site_ty();
    llvm::FunctionCallee sim_run_fn();

    llvm::FunctionCallee fopen_mcd_fn();
    llvm::FunctionCallee fopen_fd_fn();
    llvm::FunctionCallee fclose_fn();
    llvm::FunctionCallee system_fn();
    llvm::FunctionCallee fflush_fn();
    llvm::FunctionCallee fgets_fn();
    llvm::FunctionCallee fgets_str_fn();
    llvm::FunctionCallee sformat_fn();
    llvm::FunctionCallee sformat_str_fn();
    llvm::StructType* fmt_dyn_struct_ty();
    llvm::FunctionCallee ferror_fn();
    llvm::FunctionCallee ferror_str_fn();
    llvm::StructType* scan_arg_struct_ty();
    llvm::FunctionCallee fscanf_fn();
    llvm::FunctionCallee sscanf_fn();
    llvm::FunctionCallee readmem_fn();
    llvm::FunctionCallee fread_fn();
    llvm::FunctionCallee readmem_assoc_fn();
    llvm::FunctionCallee fread_assoc_fn();

    llvm::FunctionCallee vcd_open_fn();
    llvm::FunctionCallee vcd_begin_fn();
    llvm::FunctionCallee vcd_scope_fn();
    llvm::FunctionCallee vcd_upscope_fn();
    llvm::FunctionCallee vcd_var_fn();
    llvm::FunctionCallee vcd_array_fn();
    llvm::FunctionCallee vcd_alias_fn();
    llvm::FunctionCallee vcd_start_fn();
    llvm::FunctionCallee vcd_limit_fn();
    llvm::FunctionCallee vcd_touch_fn();
    llvm::FunctionCallee vcd_flush_fn();
    llvm::FunctionCallee vcd_close_fn();
    llvm::FunctionCallee vcd_nullary_fn(const char* name);
    llvm::FunctionCallee vcd_touch_range_fn();

    llvm::FunctionCallee random_fn();

    llvm::FunctionCallee dist_fn(const char* name, unsigned nparam);

    llvm::FunctionCallee urandom_seed_fn();

    llvm::FunctionCallee randc_next_fn();

    llvm::FunctionCallee test_plusargs_fn();
    llvm::FunctionCallee value_plusargs_fn();
    llvm::FunctionCallee value_plusargs_str_fn();

    llvm::FunctionCallee nba_arr_slot_fn();
    llvm::FunctionCallee nba_arr_base_fn();
    llvm::FunctionCallee nba_arr_count_fn();
    llvm::FunctionCallee nba_arr_any_fn();
    llvm::FunctionCallee nba_arr_reset_fn();

    llvm::StructType* elem_ops_ty();
    llvm::StructType* elem_leaf_ty();

    llvm::StructType* dynarr_slot_ty();
    llvm::FunctionCallee dynarr_new_fn();
    llvm::FunctionCallee dynarr_new_copy_fn();
    llvm::FunctionCallee dynarr_delete_fn();
    llvm::FunctionCallee dynarr_assign_fn();
    llvm::FunctionCallee dynarr_move_fn();

    llvm::FunctionCallee dynarr_reverse_fn();
    llvm::FunctionCallee dynarr_sort_fn();
    llvm::FunctionCallee dynarr_shuffle_fn();

    llvm::StructType* queue_slot_ty();
    llvm::FunctionCallee dynarr_assign_queue_fn();
    llvm::FunctionCallee queue_push_fn(bool front);
    llvm::FunctionCallee queue_pop_fn(bool front);
    llvm::FunctionCallee queue_insert_fn();
    llvm::FunctionCallee queue_delete_idx_fn();
    llvm::FunctionCallee queue_delete_all_fn();
    llvm::FunctionCallee queue_assign_dynarr_fn();
    llvm::FunctionCallee queue_assign_fn();
    llvm::FunctionCallee queue_move_fn();
    llvm::FunctionCallee queue_append_range_fn();
    llvm::CallInst*      queue_engine_call(llvm::FunctionCallee callee, llvm::ArrayRef<llvm::Value*> args);
    llvm::FunctionCallee queue_reverse_fn();
    llvm::FunctionCallee queue_sort_fn();
    llvm::FunctionCallee queue_shuffle_fn();
    llvm::FunctionCallee container_fmt_p_fn();
    llvm::FunctionCallee tagged_fmt_p_fn();
    llvm::FunctionCallee container_eq_fn();

    llvm::FunctionCallee keybuf_begin_fn();
    llvm::FunctionCallee keybuf_append_fn();
    llvm::FunctionCallee keybuf_span_fn();
    llvm::FunctionCallee keybuf_end_fn();
    llvm::FunctionCallee key_span_eq_fn();

    llvm::StructType* assoc_slot_ty();
    llvm::FunctionCallee assoc_get_ptr_fn();
    llvm::FunctionCallee assoc_put_ptr_fn();
    llvm::FunctionCallee assoc_exists_fn();
    llvm::FunctionCallee assoc_delete_key_fn();
    llvm::FunctionCallee assoc_delete_all_fn();
    llvm::FunctionCallee assoc_default_ptr_fn();
    llvm::FunctionCallee assoc_reset_fn();
    llvm::FunctionCallee assoc_num_fn();
    llvm::FunctionCallee assoc_end_fn(bool last);
    llvm::FunctionCallee assoc_step_fn(bool prev);
    llvm::FunctionCallee assoc_assign_fn();
    llvm::FunctionCallee assoc_move_fn();

    llvm::FunctionCallee str_deinit_fn();
    llvm::FunctionCallee str_assign_fn();
    llvm::FunctionCallee str_move_fn();
    llvm::FunctionCallee str_assign_bytes_fn();
    llvm::FunctionCallee str_len_fn();
    llvm::FunctionCallee str_data_fn();
    llvm::FunctionCallee str_concat_fn();
    llvm::FunctionCallee str_repl_fn();
    llvm::FunctionCallee str_repl_invalid_fn();
    llvm::FunctionCallee str_cmp_fn();
    llvm::FunctionCallee str_icmp_fn();
    llvm::FunctionCallee str_substr_fn();
    llvm::FunctionCallee str_upper_fn();
    llvm::FunctionCallee enum_name_fn();
    llvm::FunctionCallee str_lower_fn();
    llvm::FunctionCallee str_putc_fn();
    llvm::FunctionCallee str_getc_fn();
    llvm::FunctionCallee str_from_packed_fn();
    llvm::FunctionCallee str_append_packed_fn();
    llvm::FunctionCallee str_to_packed_fn();
    llvm::FunctionCallee str_atoi_fn();
    llvm::FunctionCallee str_atohex_fn();
    llvm::FunctionCallee str_atooct_fn();
    llvm::FunctionCallee str_atobin_fn();
    llvm::FunctionCallee str_atoreal_fn();
    llvm::FunctionCallee str_itoa_fn();
    llvm::FunctionCallee str_hextoa_fn();
    llvm::FunctionCallee str_octtoa_fn();
    llvm::FunctionCallee str_bintoa_fn();
    llvm::FunctionCallee str_realtoa_fn();

    llvm::FunctionCallee alloc_fn();
    llvm::FunctionCallee free_fn();

    llvm::FunctionCallee event_detach_register_fn();
    llvm::FunctionCallee event_detach_fire_fn();
    llvm::FunctionCallee event_detach_ready_fn();
    llvm::FunctionCallee event_new_fn();
    llvm::FunctionCallee event_new_elem_fn();
    llvm::FunctionCallee event_timer_new_fn();
    llvm::FunctionCallee event_timer_take_fn();
    llvm::FunctionCallee event_trig_id_fn();
    llvm::FunctionCallee run_init_fn();

    llvm::FunctionCallee proc_alloc_fn();
    llvm::FunctionCallee proc_complete_fn();
    llvm::FunctionCallee proc_mark_kill_fn();
    llvm::FunctionCallee proc_adopt_fn();
    llvm::FunctionCallee proc_thread_done_fn();
    llvm::FunctionCallee proc_obj_retain_fn();
    llvm::FunctionCallee proc_obj_release_fn();
    llvm::FunctionCallee proc_await_self_fn();
    llvm::FunctionCallee proc_randstate_get_fn();
    llvm::FunctionCallee proc_randstate_set_fn();

    llvm::FunctionCallee wheel_init_fn();
    llvm::FunctionCallee wheel_deinit_fn();
    llvm::FunctionCallee oscillation_abort_fn();
    llvm::FunctionCallee ring_overflow_fn();
    llvm::FunctionCallee dpi_export_task_suspended_fn();
    llvm::FunctionCallee dpi_export_task_no_task_frame_fn();
    llvm::FunctionCallee dpi_export_no_scope_fn();
    llvm::FunctionCallee svdpi_scope_enter_fn();
    llvm::FunctionCallee svdpi_scope_leave_fn();
    llvm::FunctionCallee svdpi_scope_index_fn();
    llvm::FunctionCallee wheel_now_fn();
    llvm::FunctionCallee wheel_schedule_rel_fn();
    llvm::FunctionCallee wheel_advance_fn();

    llvm::FunctionCallee intra_alloc_fn();
    llvm::FunctionCallee intra_alloc_rooted_fn();
    llvm::FunctionCallee intra_cb_fn();
    llvm::FunctionCallee intra_now_fn();
    llvm::FunctionCallee intra_moment_fn();
    llvm::Constant*      intra_total_gv();
    llvm::FunctionCallee intra_ready_base_fn();
    llvm::FunctionCallee intra_ready_count_fn();
    llvm::FunctionCallee intra_any_fn();
    llvm::FunctionCallee intra_release_fn();
    llvm::FunctionCallee intra_release_rooted_fn();
    llvm::FunctionCallee intra_reset_fn();

    llvm::FunctionCallee inertial_buf_fn();
    llvm::FunctionCallee inertial_decide_fn();
    llvm::FunctionCallee inertial_cb_fn();

    llvm::FunctionCallee intra_event_register_fn();
    llvm::FunctionCallee intra_event_register_group_fn();
    llvm::FunctionCallee intra_event_fire_fn();

    llvm::FunctionCallee dpi_pack_logicvec_fn();
    llvm::FunctionCallee dpi_unpack_logicvec_fn();
    llvm::FunctionCallee dpi_str_out_fn();

    llvm::StructType* rt_svopen_ty();

    llvm::StructType* gc_map_ty();
    llvm::StructType* gc_roots_ty();
    llvm::StructType*    gc_container_ty();
    llvm::StructType* gc_frame_ty();
    llvm::StructType* gc_mutator_ty();
    llvm::StructType* gc_config_ty();
    llvm::FunctionCallee gc_init_fn();
    llvm::FunctionCallee gc_shutdown_fn();
    llvm::FunctionCallee gc_mutator_fn();
    llvm::FunctionCallee gc_alloc_fn();
    llvm::FunctionCallee gc_roots_add_fn();
    llvm::FunctionCallee gc_range_add_fn();
    llvm::FunctionCallee gc_identity_fn();
    llvm::FunctionCallee gc_identity_object_fn();
    llvm::FunctionCallee gc_nba_words_add_fn();
    llvm::FunctionCallee gc_nba_container_add_fn();
    llvm::FunctionCallee gc_container_add_fn();
    llvm::FunctionCallee gc_container_remove_fn();
    llvm::FunctionCallee gc_alloc_slow_fn();
    llvm::FunctionCallee gc_safepoint_slow_fn();
    llvm::FunctionCallee gc_remember_fn();
    llvm::FunctionCallee gc_note_ref_store_fn();
    llvm::FunctionCallee gc_frame_ran_fn();

    llvm::StructType* cover_range_ty();
    llvm::StructType* cover_bin_ty();
    llvm::StructType* cover_point_ty();
    llvm::StructType* cover_type_ty();
    llvm::StructType* cover_config_ty();
    llvm::FunctionCallee cover_init_fn();
    llvm::FunctionCallee cover_new_fn();
    llvm::FunctionCallee cover_ctx_fn();
    llvm::FunctionCallee cover_first_fn();
    llvm::FunctionCallee cover_next_fn();
    llvm::FunctionCallee cover_hit_fn();
    llvm::FunctionCallee cover_start_fn();
    llvm::FunctionCallee cover_start_point_fn();
    llvm::FunctionCallee cover_opt_set_fn();
    llvm::FunctionCallee cover_opt_get_fn();
    llvm::FunctionCallee cover_opt_set_str_fn();
    llvm::FunctionCallee cover_opt_get_str_fn();
    llvm::FunctionCallee cover_type_opt_set_fn();
    llvm::FunctionCallee cover_type_opt_get_fn();
    llvm::FunctionCallee cover_type_opt_set_str_fn();
    llvm::FunctionCallee cover_type_opt_get_str_fn();
    llvm::FunctionCallee cover_set_name_fn();
    llvm::FunctionCallee cover_inst_query_fn(const char* name, llvm::Type* ret);
    llvm::FunctionCallee cover_point_query_fn(const char* name, llvm::Type* ret);
    llvm::FunctionCallee cover_type_query_fn(const char* name, llvm::Type* ret);
    llvm::FunctionCallee cover_type_point_query_fn(const char* name, llvm::Type* ret);
    llvm::FunctionCallee cover_design_coverage_fn();

    // -- Coroutine frame registry (docs/design/garbage-collection.md, F2) -----

    bool frame_may_hold_gc_ref(const Function& f);

    bool frame_may_hold_gc_ref(const Process& p);

    bool ir_may_hold_gc_ref(const Ir& ir);

    void emit_gc_frame_link(llvm::Value* frame_bytes);

    void emit_gc_frame_unlink();

    // The resume hook: where this coroutine resumes, put its frame back among those a
    // young collection reads if a collection has retired it (rt_gc_frame::ran). Nothing
    // for a frame that is not registered.
    void emit_gc_frame_resumed();

    // Set or clear rt_gc_frame::open around a park in a task call that can store through
    // a pointer into this frame.
    void emit_gc_frame_open(bool open);

    // Whether a task enable passes a pointer into this coroutine's own frame that the
    // callee can store a class handle through.
    bool task_call_opens_frame(const Function& tf, std::span<const Index> args);

    // -- Allocation (docs/design/garbage-collection.md, F3) ------------------

    bool gc_alloc_is_inline(Ref class_ref);

    llvm::Value* emit_gc_meta_ptr(llvm::Value* obj, const char* nm);

    llvm::Constant* gc_meta_pattern(uint64_t granules, bool fin);

    // `site` is the allocation's rt_alloc_site global for the runtime's located fatal, or
    // null for an allocation that has no statement to name.
    llvm::Value* emit_gc_alloc_fast(Ref class_ref, llvm::Constant* site);

    // -- Safepoints (docs/design/garbage-collection.md, F1) --------------------

    llvm::Value* gc_mutator_cur();

    void emit_gc_safepoint(llvm::Value* wheel);

    void emit_gc_barrier(llvm::Value* owner);

    // What a store through a place may add a handle to: a slot of the place (the default), or
    // a container, whose handle the place is or whose payload it lies in.
    enum class GcWrite : uint8_t { Slot, Container };

    void emit_gc_barrier_for(const Guarded& lv, uint64_t bytes = sizeof(void*), GcWrite what = GcWrite::Slot);

    // The barrier of a mutation that adds a handle to the container `lv` designates.
    void emit_gc_container_barrier(const Guarded& lv);

    // How much design state a store through `lv` writes: the whole signal for a whole-signal
    // place (a whole-aggregate nonblocking store), else one word.
    uint64_t gc_store_bytes(const LValueInfo& lv) const;

    void emit_gc_note_ref_store(llvm::Value* slot, llvm::Value* chain, uint64_t bytes);

    llvm::FunctionCallee gc_note_state_store_fn();

    void emit_gc_state_barrier(const LValue& v, uint64_t bytes, GcWrite what);

    // The field of the state struct that holds the container flag bytes of a signal's region.
    uint32_t gc_flags_field(const SignalSlot& s) const;

    // Append the container flag bytes after the card bytes; returns the field index or
    // Anchor::no_flags when `nflags` is zero.
    uint32_t add_gc_flags(std::vector<llvm::Type*>& fields, uint32_t nflags);

    // The flag bytes a signal's storage needs (0 unless it holds a container of handles), and
    // sets its cflag_base to `first`.
    uint32_t assign_gc_flags(SignalSlot& s, uint32_t first);

    // The field of the state struct that holds the card bytes of a signal's region.
    uint32_t gc_cards_field(const SignalSlot& s) const;

    // Append the card bytes to the fields of a state struct whose signals include one that can
    // reach a class handle; returns the field index or Anchor::no_cards.
    uint32_t add_gc_cards(std::vector<llvm::Type*>& fields, bool any_handle);

    void carry_gc_place(LValueInfo& to, const LValueInfo& from);

    void set_gc_ref_place(LValueInfo& lv, uint32_t index);

    uint32_t intra_idx(Signal sig) const;
    bool              is_intra_target(Signal sig) const;
    llvm::StructType* intra_rec_ty(const SignalSlot& s);
    uint32_t intra_rec_mask(const SignalSlot& s) const;
    uint32_t intra_rec_mm_ptr(const SignalSlot& s) const;
    uint32_t intra_rec_z_ptr(const SignalSlot& s) const;
    uint32_t intra_rec_ctx(const SignalSlot& s) const;
    uint32_t intra_rec_trigs(const SignalSlot& s);
    bool intra_rec_rooted(const SignalSlot& s);
    uint32_t intra_agg_payload(const SignalSlot& s);

    uint32_t arr_idx(Signal sig) const;
    llvm::StructType* arr_rec_ty(const SignalSlot& s);
    uint32_t arr_rec_z_ptr(const SignalSlot&) const;
    uint32_t arr_rec_z_val(const SignalSlot&) const;
    uint32_t arr_rec_mask(const SignalSlot& s) const;
    uint32_t arr_rec_ctx(const SignalSlot& s) const;

    void build_wheel_global();

    static const char* dist_symbol(uint32_t fn);

    void init_state();

    void emit_agg_init(Ref                        type,
                       llvm::Value*               base,
                       std::vector<llvm::Value*>& path,
                       llvm::Type*                root_ty,
                       bool                       object_body = false);

    void emit_agg_deinit(Ref type, llvm::Value* base, std::vector<llvm::Value*>& path,
                         llvm::Type* root_ty);

    void emit_agg_deep_copy(Ref                        type,
                            llvm::Value*               dst,
                            llvm::Value*               src,
                            std::vector<llvm::Value*>& path,
                            llvm::Type*                root_ty);

    llvm::Constant* state_init_fields(llvm::StructType* ty,
                                      const std::vector<const SignalSlot*>& by_field);

    llvm::Constant* root_state_initializer();

    llvm::Constant* scope_state_initializer(const Anchor& a);

    llvm::Constant* const_leaf(llvm::StructType* slot_ty, uint32_t width, bool four_state,
                               bool has_z, std::span<const uint8_t> planes);

    llvm::Constant* const_slot(const SignalSlot& s, std::span<const uint8_t> planes);

    llvm::Constant* const_agg(Ref type, llvm::Type* storage, std::span<const uint8_t>& cursor);

    llvm::Constant* const_data_init(const SignalSlot& s, Ref const_data);

    llvm::Constant* slot_const(const SignalSlot& s);

    void emit_string_slot_op(const SignalSlot& s, llvm::FunctionCallee callee);

    void emit_array_init(const SignalSlot& s);

    llvm::Value* flat_elem_ptr(const LValue& lv);

    llvm::Value* agg_image_ptr(const LValue& lv);

    llvm::StructType* image_elem_slot(const LValueInfo& lv, Ref type);

    llvm::Constant* agg_copy_proto(Ref type, const LValueInfo& slv);

    // The source resolves through its own guard (agg_read_ptr) as the copy forms it.
    void emit_agg_copy(const AggCopyInfo& info, const LValue& dlv, const Guarded& slv);

    // The image of an aggregate place, for a consumer that only reads it: the place
    // where it is valid and the type's power-on image (Table 7-1) where not.
    llvm::Value* agg_read_ptr(const Guarded& g, Ref type);

    // The image of an aggregate place, for a consumer that writes through it for a
    // whole call (a `ref` or `out` formal): the place where it is valid and a private
    // writable image of the type's defaults where not, so the callee's reads see the
    // element default and its writes go nowhere.
    llvm::Value* agg_place_ptr(const Guarded& g, Ref type);

    llvm::GlobalVariable* agg_sink_global(Ref type);

    void emit_agg_ret_copy(llvm::Value* dst, const Guarded& slv, Ref type);

    void emit_array_convert_copy(llvm::Value* d_base, llvm::Value* s_base,
                                 llvm::StructType* d_slot, llvm::StructType* s_slot,
                                 uint32_t leaf_width,
                                 uint32_t count, Signal dsig, bool service);

    void emit_array_zdiff_copy(llvm::Value* d_base, llvm::Value* s_base,
                               llvm::StructType* d_slot, llvm::StructType* s_slot,
                               uint32_t leaf_width, bool four_state, uint32_t count, Signal dsig,
                               bool service);

    llvm::Value* field_ptr_var(llvm::Value* base, llvm::Value* off);

    void lower_region(std::span<const Index> region);

    void branch_to(llvm::BasicBlock* bb);

    // -- Types --

    // The type of the value instruction `i` of the current body produces.
    ValueType type_of(Index i) const {
        return types_[static_cast<uint32_t>(i)];
    }

    Ref queue_elem_type(Index queue_lv);

    // -- Value / lvalue access --

    Plane value_of(Index i) const;
    void set_value(Index i, Plane p);

    const Guarded& lvalue_of(Index i) const;
    void set_lvalue(Index i, Guarded lv);

    llvm::Value* str_of(Index i) const;
    void set_str(Index i, llvm::Value* handle);

    llvm::Value* lv_string_ptr(const Guarded& lv, StringUse use);

    llvm::Value* str_sink_global();

    llvm::Value* str_empty_global();

    bool produces_string_temp(Index i);

    bool forwarded_string_store(Index j);

    FunctionId call_func_id(Index i) const;

    void build_str_temps();

    void build_dynarr_temps();

    void build_agg_elem_temps();

    Ref call_return_type(Index i) const;

    void emit_agg_proto_fill(llvm::Value* dst, const DynElem& e);

    // -- Instruction dispatch --

    void lower_inst(Index i);

    // -- Leaves --

    Plane lower_constant(Ref ref);

    void lower_string_constant(Index i, Ref ref);

    llvm::Value* inst_path_handle(uint32_t scope);
    // The global of root holding the borrowed string handle of the path of the
    // instance anchored at `anchor`, created on first use.
    llvm::GlobalVariable* inst_path_global(uint32_t anchor);

    uint32_t body_scope() const;

    void lower_string_concat(Index i);

    Plane lower_string_relation(Inst::Tag tag, Index l, Index r);

    llvm::APInt apint_from_bytes(std::span<const uint8_t> bytes, uint32_t width);

    llvm::ConstantInt* const_from_bytes(std::span<const uint8_t> bytes, uint32_t width);

    // -- State access --

    LValue signal_lvalue(Signal sig);

    LValue local_lvalue(uint32_t index);

    Plane lower_load(const LValue& lv);

    std::vector<llvm::Value*> wide_dyn_args(const LValue& lv, llvm::Value* mmp, llvm::Value* zp, uint32_t width);

    static uint32_t sel_buf_bits(uint32_t n);

    llvm::AllocaInst* sel_plane_buf(uint32_t n, const char* name);

    Plane wide_dyn_load(const LValue& lv);

    void wide_dyn_store_planes(const LValue& lv, llvm::Value* mmp, llvm::Value* zp, uint32_t width,
                               bool four, Plane rhs);

    void wide_dyn_store(const LValue& lv, Plane rhs);

    // A read of a place that may be invalid: its value where valid, the element
    // default (x for 4-state, 0 for 2-state) where not. Same Plane shape as lower_load.
    Plane load_guarded(const Guarded& g);

    // A blocking store to a place that may be invalid, with its wait-queue servicing:
    // both happen only where the place is valid.
    void store_guarded(const Guarded& g, Plane rhs);

    void lower_dyn_array_new(Index i);

    void lower_dyn_array_new_init(Index i);

    void lower_dyn_array_size(Index i);

    void lower_dyn_array_copy(Index i);

    void lower_dyn_array_copy_queue(Index i);

    void lower_dyn_array_reverse(Index i);

    void lower_dyn_array_sort(Index i, bool reversed);

    void lower_dyn_array_shuffle(Index i);

    llvm::AllocaInst* entry_alloca(llvm::Type* ty, const llvm::Twine& name);

    // The element lvalue at logical slot `slot_index` of a container's heap buffer.
    // It is valid by construction; element_select applies the verdict of the select
    // that produced it.
    LValue dyn_agg_elem_lvalue(const LValueInfo& container,
                               const DynElem&    e,
                               llvm::Value*      data,
                               llvm::Value*      slot_index);

    // The element `el` an element select of a dynamic array or queue designates:
    // valid only where the index is (`inrange`). `named` is the container, for
    // --sanitize=bounds, which this records the index for.
    Guarded element_select(const LValue& el, const LValueInfo& named, Index at, Index idx_expr,
                           llvm::Value* inrange, llvm::Value* unknown, llvm::Value* extent);

    LValue elem_scratch_lvalue(llvm::Value* ptr, const DynElem& e);

    llvm::Constant* elem_default_const(const DynElem& e);

    void lower_queue_size(Index i);

    void lower_queue_push(Index i, bool front);

    void lower_queue_pop(Index i, bool front);

    void lower_queue_insert(Index i);

    void lower_queue_delete_idx(Index i);

    void lower_queue_delete_all(Index i);

    void lower_queue_copy(Index i);

    void lower_queue_copy_dynarr(Index i);

    void lower_queue_append_range(Index i);

    void lower_queue_reverse(Index i);

    void lower_queue_sort(Index i, bool reversed);

    void lower_queue_shuffle(Index i);

    // -- Associative arrays (LRM 7.8/7.9). The value element rides the dynarr
    // element slot machinery; keys are normalized to order-preserving byte spans
    // (docs/design/dynamic-arrays.md) built here from the interned key type. --

    // The key kind facts of an assoc type: wildcard (`[*]`), string, an unpacked
    // aggregate (struct / fixed array, LRM 7.8.5), or a typed integral key of width
    // W with signedness. A packed struct / enum / class handle reduces to the
    // integral case via its layout width (a class handle is a 2-state 64-bit
    // pointer word, so its normalized key is its identity — LRM 7.8.3).
    struct AssocKeyInfo {
        bool     wildcard    = false;
        bool     is_string   = false;
        bool     is_agg      = false;
        // True when `is_agg` and some leaf (through struct / fixed-array nesting)
        // is a string / queue / dynamic array / associative array: the span has
        // no compile-time bound, so it normalizes into the shared rt_keybuf_*
        // scratch (normalize_variable_agg_key) instead of an entry-block alloca.
        // False keeps today's fixed encoding byte for byte, with no runtime call
        // (docs/design/assoc-keys.md P1).
        bool     is_variable = false;
        Ref      key_ty      = Ref::Invalid;
        uint32_t W           = 0;
        bool     is_signed   = false;
    };

    bool key_type_is_variable(Ref type);

    AssocKeyInfo assoc_key_info(Ref assoc_type);

    uint32_t agg_key_bytes(Ref type);

    uint32_t assoc_key_bytes(const AssocKeyInfo& info);

    // A normalized key: the byte span the runtime hashes / compares / sorts, plus
    // an optional i1 "the index is valid" predicate. Null `valid` means statically
    // valid (a 2-state or string key); otherwise it is false exactly when the key
    // holds an x/z bit, which LRM 7.8.4 / 7.8.5 make an invalid index (7.8.6: a
    // read yields the element default and a write is dropped, with no entry
    // created).
    struct AssocKeySpan {
        llvm::Value* ptr   = nullptr;
        llvm::Value* len   = nullptr;
        llvm::Value* valid = nullptr;
    };

    void emit_key_bytes(llvm::Value*     mustval,
                        uint32_t         W,
                        bool             is_signed,
                        llvm::Value*     scratch,
                        llvm::ArrayType* arr_ty,
                        uint32_t         off);

    llvm::Value* key_leaf_word(llvm::Value* mustval, Ref type);
    llvm::Value* key_leaf_value(llvm::Value* word, Ref type);

    std::pair<llvm::Value*, llvm::Value*> normalize_integral_key(llvm::Value* mustval, const AssocKeyInfo& info);

    uint32_t emit_agg_key_bytes(Ref              type,
                                const Guarded&   lv,
                                llvm::Value*     scratch,
                                llvm::ArrayType* arr_ty,
                                uint32_t         off,
                                llvm::Value*&    any_x,
                                bool             is_signed);

    AssocKeySpan normalize_agg_key(const Guarded& key_lv, const AssocKeyInfo& info);

    void emit_variable_agg_key_bytes(Ref type, const Guarded& lv, llvm::Value* any_x_slot, bool is_signed);

    AssocKeySpan normalize_variable_agg_key(const Guarded& key_lv, const AssocKeyInfo& info);

    llvm::Value* integral_key_valid(Plane pl, bool four);

    AssocKeySpan normalize_assoc_key_value(Index key, Ref assoc_type);

    AssocKeySpan normalize_assoc_key_lvalue(const Guarded& key_lv, Ref assoc_type);

    void denormalize_assoc_key(llvm::Value* kptr, llvm::Value* klen, Ref assoc_type,
                               const Guarded& key_lv, Index at);

    llvm::Value* denormalize_key_word(llvm::Value* kptr,
                                      uint32_t     off,
                                      uint32_t     W,
                                      bool         is_signed,
                                      uint32_t     store_width);

    void denormalize_agg_key(Ref type, const Guarded& lv, llvm::Value* kptr, uint32_t& off, bool is_signed);

    void denormalize_variable_agg_key(Ref            type,
                                      const Guarded& lv,
                                      llvm::Value*   kbase,
                                      llvm::Value*&  off,
                                      Index          at,
                                      bool           is_signed);

    Guarded assoc_elem_lvalue(const Guarded& lv, bool for_write);

    // The place a runtime routine writes through: a deferred associative element
    // resolves for write first (the write creates the entry, LRM 7.8).
    Guarded write_dest(Index i);

    void lower_assoc_num(Index i);

    void lower_assoc_exists(Index i);

    void lower_assoc_delete_key(Index i);

    void lower_assoc_delete_all(Index i);

    void lower_assoc_reset(Index i);

    void lower_assoc_copy(Index i);

    void lower_assoc_traverse(Index i, Inst::Tag tag);

    void lower_store(const LValue& lv, Plane rhs);

    void lower_store_nb(const LValue& lv, Plane rhs);

    void stage_dyn_mask(const SignalSlot& s, llvm::Value* bmask);

    void wide_dyn_stage_mask(const LValue& lv, const SignalSlot& s);

    llvm::APInt site_const_mask(const LValueInfo& lv, const SignalSlot& s) const;

    int agg_static_leaf_index(const SignalSlot& s, const std::vector<uint32_t>& fpath) const;

    llvm::APInt leaf_set_mask(const SignalSlot& s, uint32_t leaf) const;

    void register_block_store(const LValueInfo& lv, const SignalSlot& s);

    uint32_t agg_buf_idx(Signal sig) const;

    uint32_t handle_nba_slot(Signal sig) const;

    uint32_t handle_buf_idx(Signal sig) const;

    llvm::StructType* handle_rec_ty(Ref container_type);

    void emit_handle_move(llvm::Value* dst, llvm::Value* src, Ref type);

    void emit_handle_whole_nba(Index i);

    void emit_handle_whole_commit(Signal sig);

    uint32_t str_nba_slot(Signal sig) const;

    uint32_t str_buf_idx(Signal sig) const;

    llvm::StructType* str_rec_ty();

    void emit_string_whole_nba(const LValue& lv, Index rhs);

    void emit_string_whole_commit(Signal sig);

    uint32_t agg_max_leaf_bytes(Ref type);

    llvm::StructType* agg_rec_ty(const SignalSlot& s);

    bool agg_rec_rooted(const SignalSlot& s);

    uint32_t agg_rec_payload(const SignalSlot& s);

    uint32_t agg_rec_ctx(const SignalSlot& s);

    llvm::Value* agg_arg_ptr(const Guarded& lv, Ref type, ArgDir dir);

    llvm::Value* agg_slot_ptr(const LValue& lv);

    void emit_agg_nba(const LValue& lv, Plane rhs);

    void emit_agg_array_commit(Signal sig, llvm::Value* /*state*/);

    void emit_array_nba(const LValue& lv, Plane rhs);

    llvm::Value* intra_pack_mm(const SignalSlot& s, Plane& rhs);

    void fill_intra_payload(const LValue& lv, Plane rhs, llvm::StructType* rt, llvm::Value* rec);

    void fill_intra_agg_payload(const LValue& lv, Plane rhs, llvm::StructType* rt, llvm::Value* rec);

    // `restates`: the arm copies a plain NBA that already created its update (emit_intra_nba_ordered).
    void emit_intra_nba_arm(const LValue& lv, Plane rhs, llvm::Value* ticks, bool restates);

    void emit_intra_nba_ordered(const LValue& lv, Plane rhs);

    void emit_inertial_arm(const LValue& lv, Plane rhs, llvm::Value* ticks);

    void emit_intra_event_arm(const LValue& lv, Plane rhs, llvm::Value* count,
                              llvm::ArrayRef<llvm::Value*> trig_ids, llvm::ArrayRef<TraceTrigger> traced);

    void emit_intra_commit(Signal sig);

    void emit_intra_agg_commit(Signal sig);

    void emit_array_commit(Signal sig, llvm::Value* state);

    void service_any_waiters(Signal sig);

    llvm::Value* merge_bits(llvm::Value* old, llvm::Value* ins, llvm::Value* off, llvm::Value* mask,
                            llvm::Value* nmask);

    // -- Dynamic bit/part-select bounds (LRM 11.5.1) --
    //
    // A dynamic bit-select or indexed part-select can address bits outside the
    // vector: an out-of-range read yields x (0 for a 2-state slot) and an
    // out-of-range write is a no-op; a partially out-of-range select keeps the
    // in-range bits and applies the rule bit-by-bit to the rest. An x/z index
    // makes the whole select out of range. The raw run-time offset can be any
    // i64 (negative, or past the width), so all masking / shifting below is
    // poison-free: shift amounts are always clamped below the shifted type's
    // width. The LValue's `range_mask` (storage-width) marks the in-range bits.

    llvm::Value* low_ones(uint32_t W, llvm::Value* n);

    llvm::Value* range_bits(uint32_t W, llvm::Value* lo, llvm::Value* hi);

    llvm::Value* align_shl(llvm::Value* v, llvm::Value* s, uint32_t W);

    llvm::Value* smin(llvm::Value* a, llvm::Value* b);
    llvm::Value* smax(llvm::Value* a, llvm::Value* b);

    // How much of a bit/part select landed inside its container. Both are i1;
    // `partial` is only ever true for a part-select wide enough to straddle the
    // boundary (LRM 11.5.1 keeps the in-range bits of one).
    struct SelectVerdict {
        llvm::Value* fully   = nullptr;
        llvm::Value* partial = nullptr;
    };

    // A select with a run-time index: sets the mask and the verdicts for it.
    SelectVerdict set_select_bounds(LValueInfo&  lv,
                                    llvm::Value* cbase,
                                    uint32_t     cwidth,
                                    uint32_t     selw,
                                    llvm::Value* idx_unknown);

    // A select with a compile-time index of a place with a compile-time offset: what
    // is in range is known, so it is settled here with no runtime check. Nothing is
    // done, and nullopt returned, for any other select.
    std::optional<SelectVerdict> resolve_constant_select(Guarded&     lv,
                                                         llvm::Value* cbase,
                                                         uint32_t     cwidth,
                                                         llvm::Value* idx_unknown);

    static bool wide_dyn_storage(uint32_t sw);

    // -- Select indexes at their own width and signedness (LRM 7.4.5, 11.5.1) --
    //
    // An index is compared as the VALUE it holds, not as its low 32 bits or
    // zero-extended: a 2-bit signed -1 is -1, and 2**32 + 1 is not 1.

    // A bit / part-select index operand as the i64 added to a bit offset; one wider
    // than 64 bits is checked against a bound no container reaches.
    llvm::Value* select_index(Plane idx, ValueType t);

    // An unpacked-array element: `pos` is its 0-based position (meaningful only
    // when `in_range`), `in_range` the verdict without the x/z term.
    struct ElemPos {
        llvm::Value* pos      = nullptr;
        llvm::Value* in_range = nullptr;
    };

    ElemPos fixed_elem_pos(Plane idx, ValueType t, uint32_t left, uint32_t right);

    // A dynamic-array / queue index `idx < len`; `idx64` addresses the element
    // only when `below`.
    struct ElemBelow {
        llvm::Value* idx64 = nullptr;
        llvm::Value* below = nullptr;
    };

    ElemBelow elem_index_below(Plane idx, ValueType t, llvm::Value* len);

    llvm::Value* store_mask(const LValueInfo& lv, uint32_t sw);

    llvm::Value* place_val(const LValueInfo& lv, llvm::Value* v_iw, uint32_t sw);

    llvm::Value* merge_sel(llvm::Value* old, llvm::Value* ins_iw, const LValueInfo& lv, uint32_t sw,
                           llvm::Value* mask);

    static bool is_zero_const(llvm::Value* v);

    static bool selects_whole(const LValueInfo& lv);

    llvm::Value* window_mask(const LValueInfo& lv, uint32_t sw);

    // A select with a run-time index whose every level may be out of range, on
    // storage shifted inline, branches on `nest_valid`: the plain access where all are
    // in range, the mask path otherwise. `plain_of` is the place as that access sees
    // it, `slow_of` as the mask path does (it must not branch again).
    static bool has_fast_path(const LValueInfo& lv) {
        return lv.dyn_sel && lv.dyn_fast && lv.nest_valid != nullptr && !lv.wide_dyn;
    }

    static LValue plain_of(LValue lv) {
        lv.dyn_sel          = false;
        lv.range_mask_outer = false;
        lv.nest_valid       = nullptr;
        return lv;
    }

    static LValue slow_of(LValue lv) {
        lv.dyn_fast = false;
        return lv;
    }

    template<class Fast, class Slow>
    void select_paths(llvm::Value* cond, Fast&& fast, Slow&& slow) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* yes  = llvm::BasicBlock::Create(ctx_, "sel.plain", fn);
        auto* no   = llvm::BasicBlock::Create(ctx_, "sel.masked", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "sel.cont", fn);
        // The mask path is the rare one (an index out of range or unknown), as in
        // Guarded::when_valid.
        b_.CreateCondBr(cond, yes, no, llvm::MDBuilder(ctx_).createBranchWeights(1u << 20, 1));
        b_.SetInsertPoint(yes);
        fast();
        b_.CreateBr(cont);
        b_.SetInsertPoint(no);
        slow();
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }

    template<class Fast, class Slow>
    Plane select_paths_read(llvm::Value* cond, Fast&& fast, Slow&& slow) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* yes  = llvm::BasicBlock::Create(ctx_, "sel.plain", fn);
        auto* no   = llvm::BasicBlock::Create(ctx_, "sel.masked", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "sel.cont", fn);
        b_.CreateCondBr(cond, yes, no, llvm::MDBuilder(ctx_).createBranchWeights(1u << 20, 1));
        b_.SetInsertPoint(yes);
        const Plane a     = fast();
        auto*       a_end = b_.GetInsertBlock();
        b_.CreateBr(cont);
        b_.SetInsertPoint(no);
        const Plane c     = slow();
        auto*       c_end = b_.GetInsertBlock();
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
        const auto merge = [&](llvm::Value* x, llvm::Value* y) -> llvm::Value* {
            if (x == nullptr) {
                return nullptr;
            }
            auto* phi = b_.CreatePHI(x->getType(), 2);
            phi->addIncoming(x, a_end);
            phi->addIncoming(y, c_end);
            return phi;
        };
        return { merge(a.mm, c.mm), merge(a.z, c.z), merge(a.fp, c.fp) };
    }

    void stage_partial(const LValue& lv, const SignalSlot& s, Plane rhs);

    // -- Constant selects touch only the words they cover --
    //
    // A select at a constant offset of a slot with more than 64 bits in a plane
    // reads and writes the 64-bit words that hold its bits, plane by plane, not the
    // whole slot. `at` is the storage bit of the first selected bit that is in range,
    // `pad` the selected bits below it (out of range: they read x, or 0 for a 2-state
    // slot, and are not written), `len` the in-range bits (LRM 11.5.1).
    struct StaticWindow {
        uint32_t at  = 0;
        uint32_t pad = 0;
        uint32_t len = 0;
    };

    static std::optional<StaticWindow> static_window(const LValueInfo& lv);

    // Bits [lo, lo + n) of a plane of `field_bits` bits at `ptr`, as an i(n); and the
    // same bits overwritten with `v` or set.
    llvm::Value* load_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, uint32_t n);

    void store_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, llvm::Value* v);

    void set_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, uint32_t n);

    Plane load_window(const LValue& lv, const StaticWindow& w);

    // Store `rhs` through a window into the planes at `mm` / `z` (the live slot or an
    // NBA shadow of the same shape); `z` is null for a slot without a z field.
    void store_window(const LValueInfo& lv, const StaticWindow& w, llvm::Value* mm, llvm::Value* z, Plane rhs);

    // -- System tasks --

    void lower_timeformat(Index i);

    void lower_strobe_pend(Index i);

    void lower_reactive_pend(Index i);

    // The waiter queue of one `expect`, by flat monitor: a root global
    // `{ i32 count, parked handles }` (expect_queue_ty).
    llvm::GlobalVariable* expect_queue(uint32_t monitor);

    // The address of the queue the `expect` of `monitor` names: a field of the
    // own instance's record in a unit's code, the global for a monitor of no
    // instance.
    llvm::Value* expect_queue_ptr(uint32_t monitor);

    // What the trace names the `expect` of `monitor` by, in the park of a waiter and in the verdict
    // that wakes it: the own instance's record where the queue is a field of it, so that two
    // instances sharing code are told apart (B43), else the queue.
    llvm::Value* expect_trace_id(uint32_t monitor);

    // The type of an `expect` queue, `{ i32, [cap x ptr] }`, and the slot of the
    // parked handle `idx` of the queue at `queue`.
    llvm::StructType* expect_queue_ty();
    llvm::Value*      expect_handle_slot(llvm::Value* queue, llvm::Value* idx);

    void lower_expect_wait(Index i);

    void lower_expect_wake(Index i);

    llvm::Value* pend_record_slot();

    void emit_finish_exit();

    void emit_finish_check(bool callee_may_finish);

    bool callee_may_finish(FunctionId id) const;

    bool virtual_call_may_finish() const;

    void lower_finish(Index i);

    void lower_case_viol(Index i);

    SourceText loc_text(Index i) const;

    llvm::Value* bounds_index(Index idx_expr);

    // The rt_bounds_what enum (Runtime.h), which picks the report's wording.
    enum class BoundsWhat : int32_t {
        Element   = 0,
        Bit       = 1,
        Part      = 2,
        Char      = 3,
        QueueOp   = 4,
        EmptyPop  = 5,
        AssocKey  = 6,
    };

    llvm::Constant* bounds_site_global(const SourceText& idx, const SourceText& acc,
                                       const std::string& name, BoundsWhat what, int32_t left,
                                       int32_t right, int32_t width = 1);

    std::string bounds_name(const LValueInfo& lv) const;

    // The name a bounded-queue overflow report gives the queue `lv` addresses: its
    // signal's, or empty for a queue with none to give (a frame local), and always empty
    // for an unbounded queue, which never reports.
    std::string queue_site_name(const LValueInfo& lv, uint64_t bound) const;

    void add_elem_bounds_check(LValueInfo& target, Index at, const LValueInfo& named, Index idx_expr,
                               llvm::Value* inrange, llvm::Value* unknown, llvm::Value* extent,
                               int32_t left = 0, int32_t right = 0);

    void add_select_bounds_check(LValueInfo& target, Index at, Index off_expr, const SelectVerdict& v,
                                 BoundsWhat what, uint32_t container_width, uint32_t sel_width);

    void emit_string_bounds_check(Index at, llvm::Value* str, Index idx_expr, const std::string& name,
                                  bool is_write);

    void emit_queue_bounds_check(Index at, llvm::Value* handle, Index idx_expr, const LValueInfo& named,
                                 bool allow_append);

    void emit_empty_pop_bounds_check(Index at, llvm::Value* handle, const LValueInfo& named);

    void emit_assoc_key_bounds_check(llvm::Value* kvalid, const LValueInfo& lv, bool for_write);

    void emit_bounds_report(const BoundsCheck& bc, bool is_write);

    void emit_bounds_reports(const LValueInfo& lv, bool is_write);

    // The rt_null_site record (Runtime.h): { ptr where, ptr line, i32 line_no,
    // i32 column, i32 end_column }. Field order and types mirror the C struct
    // exactly, so the two change together.
    // Which handle kind a null guard is protecting, so the report names it (LRM 8.4
    // for a class, 25.9 for a virtual interface). Mirrors rt_null_kind.
    enum class NullKind : int32_t { Class = 0, Iface = 1 };

    llvm::Constant* null_site_global(const SourceText& at, NullKind kind);

    void emit_null_handle_check(llvm::Value* handle, Index at, NullKind kind = NullKind::Class);


    llvm::Constant* ref_site_global(const SourceText& at, std::string_view formal);

    void emit_ref_name_table();

    void emit_ref_epoch_check(const RefBinding& rb);

    // `--sanitize=divzero`: report, then fall through, when the i1 `divisor_zero` holds
    // for the divide or modulo being lowered. Nothing is emitted when it is off.
    void emit_divzero_check(llvm::Value* divisor_zero);

    void lower_tagged_check(Index i);

    llvm::Constant* tagged_site_global(const SourceText& at, const TaggedCheckInfo& info);

    llvm::Constant* alloc_site_global(const SourceText& at, std::string_view what, std::string_view name = {});

    void lower_severity(Index i);

    void lower_fflush(Index i);

    void lower_fopen_fd(Index i);

    void lower_fopen_mcd(Index i);

    void lower_system(Index i);

    void lower_cover_query(Index i);

    void lower_cover_ctl(Index i);

    void lower_fclose(Index i);

    void lower_file_unary(Index i, const char* fn);

    void lower_ungetc(Index i);

    void lower_fseek(Index i);

    void lower_fgets(Index i);

    std::tuple<llvm::Value*, llvm::Value*, uint32_t, uint32_t> string_dest(const Guarded& g, const char* who);

    // The format string and the rt_fmt_dyn context of a $sformat / $sformatf.
    //
    // A constant format is a private global whose bytes the renderer walks, and a
    // null context: the frontend already validated every specifier, matched every
    // descriptor to its conversion, spliced %m / %l in and expanded %p away, so
    // the runtime has nothing left to decide. Identical code to before.
    //
    // A runtime format (LRM §21.3.3) is the string handle's own character buffer.
    // rt_string keeps it NUL-terminated (rt_string_data, the same guarantee the DPI
    // `string` argument path relies on), so the pointer goes straight through with
    // no copy: the renderer only reads it, within this call, and never retains it.
    // An empty string yields a pointer to a NUL and renders nothing. Text past an
    // embedded NUL is unreachable -- a `const char*` format cannot express one --
    // which is why the context carries the call site: a report about the format's
    // contents points at the statement.
    struct FormatArg {
        llvm::Value* fmt;
        llvm::Value* dyn;
    };
    FormatArg format_arg(Index i, Index fmt_value, ExtraIndex fmt, uint32_t fmt_len, TickScale scale);

    void lower_sformat(Index i);

    void lower_sformatf(Index i);

    void lower_ferror(Index i);

    void lower_scanf(Index i);

    void lower_test_plusargs(Index i);

    void lower_value_plusargs(Index i);

    std::pair<llvm::Value*, uint32_t> spill_ascii(Index v, const char* name);

    // A filename / source ASCII argument as a runtime { ptr, len, forward } triple.
    // A dynamic string is read straight from its rt_string handle in natural byte
    // order (forward = 1); a packed-ASCII vector spills its must-bits little-endian
    // (forward = 0, byte 0 = last char). Same split as $readmem / $dumpfile; the
    // runtime's read_ascii_arg reverses only the packed form.
    struct AsciiArg {
        llvm::Value* ptr;
        llvm::Value* len;
        llvm::Value* fwd;
    };
    AsciiArg spill_ascii_arg(Index v, const char* name);

    std::pair<llvm::Value*, uint32_t> mem_inner_dims(Ref array_type);

    // The array a $readmem or $fread loads, resolved for rt_readmem / rt_fread: the
    // leaf planes of the first word that exists, the leaf slot's facts, the loaded
    // array's dimensions (the declared bounds of its highest, `inner` for the rest),
    // which of the words of the highest dimension have storage and, for a queue, the
    // ring they sit in. An associative array has no planes to point at (its elements are
    // created by the load): rt_readmem_assoc / rt_fread_assoc take its handle, its
    // descriptor and the index's width instead, and the slot facts describe one element.
    struct MemTarget {
        llvm::Value*                      mm_base = nullptr;
        llvm::Value*                      z_base  = nullptr;
        uint32_t                          stride  = 0;
        uint32_t                          width   = 0;
        bool                              four_state = false;
        std::pair<llvm::Value*, uint32_t> inner;
        // i64 values: the declared bounds of the highest dimension. Constants for a
        // fixed-size array, [0 : size - 1] for a dynamic array or queue, whose size is
        // read at run time.
        llvm::Value* left  = nullptr;
        llvm::Value* right = nullptr;
        // i64 values: the words at positions [lo_word, lo_word + word_count), counted
        // from `left`, exist; a count of 0 means the target names none.
        llvm::Value* lo_word    = nullptr;
        llvm::Value* word_count = nullptr;
        // i64 values: the ring of a queue (see rt_readmem); 0 and 0 for any other array.
        llvm::Value* ring_head = nullptr;
        llvm::Value* ring_cap  = nullptr;
        // An associative array: its handle (ptr) and descriptor, the index's width and
        // signedness, the byte offset of the z plane in an element slot, and the i1 that
        // says the target is valid at run time (null: always).
        bool            assoc       = false;
        llvm::Value*    assoc_handle = nullptr;
        llvm::Constant* assoc_ops    = nullptr;
        uint32_t        key_width    = 0;
        bool            key_signed   = false;
        uint32_t        z_off        = 0;
        llvm::Value*    assoc_valid  = nullptr;
        // The place the load writes: whose waiters it wakes and what it marks for the
        // dump. `container` says it is a dynamic array, queue or associative array, which
        // wakes through the container notifier (notify_container_mutation) rather than the
        // waiters of an array signal.
        LValueInfo place;
        bool       container = false;
    };

    MemTarget resolve_mem_target(Index       target,
                                 Ref         type,
                                 Ref         base_type,
                                 uint32_t    slice,
                                 Index       slice_base,
                                 Index       slice_end,
                                 const char* task);

    void finish_mem_load(const MemTarget& t, llvm::Value* changed, const char* prefix);

    void lower_fread_word(Index i);

    void lower_fread_mem(Index i);

    void lower_readmem(Index i);

    // -- Value-change dump (VCD, LRM §21.7; runtime in src/runtime/Vcd.cpp,
    //    design in docs/VCD.md) --

    bool design_has_finish();

    llvm::Constant* finishing_gv();

    llvm::Constant* vcd_active_gv();
    void emit_guarded_vcd_touch(llvm::FunctionCallee                                  fn,
                                llvm::function_ref<llvm::SmallVector<llvm::Value*, 2>()> make_args,
                                llvm::Value* extra = nullptr);

    bool design_uses_vcd() const;

    // Any StrobePend instruction anywhere in the design (a process body, or a
    // task or function it calls)? Scans functions too.

    // Any Observed-region report source in the design? Gates the per-instant
    // Observed-region flush (see emit_active_run). Currently a unique/priority
    // case violation (CaseViol); deferred immediate assertions will extend this.
    // CaseViol can live in a task body a process calls, so scan functions too.

    // Does this process body carry a deferred immediate assertion, i.e. a
    // Severity node with a non-zero `defer` (LRM 16.4)? A deferred assertion in a
    // called function/task is rejected in the frontend, so a process scan covers
    // every case the backend must handle.

    // Any deferred immediate assertion (LRM 16.4) in the design? Gates the
    // Observed / Postponed deferred-report flushes in emit_active_run.

    llvm::Value* defer_gen_ptr();

    llvm::Value* defer_gen_ptr_for(uint32_t g);

    void emit_defer_gen_bump();

    // `delta` is 1 at a resume or activation start, kGenDisableBump at a `disable`.
    void emit_defer_gen_bump_at(llvm::Value* gen, uint64_t delta = 1);

    // The report generation of the running thread (LRM 16.4.2), published for the
    // bodies it calls: a process group publishes its own counter at each activation
    // and resume, a task reads it at entry and republishes it after each resume, a
    // function just reads it. Null where nothing can flush. Created only by a design
    // with a unique/priority report, so any other design emits none of it.
    llvm::Value* gen_global();

    llvm::Value* load_gen();

    void store_gen(llvm::Value* gen);

    // The generation this body republishes after a resume, or null when it has none.
    llvm::Value* body_gen();

    bool fn_needs_gen(FunctionId id) const;

    // Any $monitor / $fmonitor registration in the design? Gates the per-instant
    // Postponed-region monitor run (see emit_active_run).

    void build_vcd_index();

    void vcd_index_scope(const InstanceScope& sc, uint32_t& next);

    void vcd_index_signal(Signal sig, uint32_t& next);

    llvm::Value* vcd_index_value(Signal sig, int32_t base);

    void vcd_touch_lvalue(const LValueInfo& lv);

    void vcd_touch_signal(Signal sig);
    bool vcd_touch_bound(Signal sig);

    void vcd_touch_array(Signal sig);

    void vcd_touch_event_obj(llvm::Value* obj);

    void vcd_touch_event_unused(Signal sig);

    void lower_dump_file(Index i);

    void lower_dump_limit(Index i);

    void lower_dump_vars();

    // The dump registration is a table (Vcd.cpp, VcdRows) that one loop of root walks:
    // a scope, an upscope, a scalar $var or an unpacked array's $vars per row.
    struct VcdRows;

    void vcd_plan_scope(VcdRows& rows, std::string_view name);

    void vcd_plan_scope_tree(VcdRows& rows, const InstanceScope& sc);
    void vcd_plan_alias(VcdRows& rows, const InstanceScope::Alias& a);

    const char* vcd_unrepresentable(Ref type) const;

    void vcd_plan_var(VcdRows& rows, Signal sig, bool hidden = false);

    // The function of root that registers every dumped signal (lower_dump_vars).
    llvm::Function* vcd_register_fn();

    void lower_dump_control(DumpCtl ctl);

    void lower_ret_void();

    void lower_ret(Index value);

    void lower_call_inst(Index i);

    llvm::Value* load_vtable_callee(const VirtualCallInfo& vci, Index at);

    void lower_virtual_call_inst(Index i);

    void lower_call_common(Index i, const Function& f, llvm::FunctionType* fnty,
                           llvm::Value* callee, llvm::Value* record, ExtraSlice arg_slice);

    static uint32_t dpi_nchunks(uint32_t w);

    llvm::Value* dpi_spill_words(llvm::Value* plane, uint32_t nchunks);
    llvm::Value* dpi_load_words(llvm::Value* buf, uint32_t nchunks, uint32_t w);

    llvm::Value* dpi_vec_alloca(DpiCType ct, uint32_t nchunks);

    void dpi_vec_copyin(DpiCType ct, Plane pl, bool four, uint32_t w, llvm::Value* scratch);

    Plane dpi_vec_copyout(DpiCType ct, llvm::Value* scratch, uint32_t w);

    llvm::StructType* rt_svopen_ty_ = nullptr;

    // A marshalled open-array output/inout argument to unpack back after the call
    // (inline IR, emit_dpi_oa_unpack_ir). Only recorded for a marshalled (packed)
    // element in a non-input direction — a named-scalar zero-copy element has the C
    // writing the design storage directly.
    struct OaMarshalBack {
        bool              is_logic;
        llvm::Value*      buf;     // svVecVal scratch the C wrote
        llvm::Value*      storage; // `[N x slot]` design storage
        llvm::StructType* slot;    // element slot type
        uint32_t          ew;
        uint32_t          n;
        uint32_t          nch;
        uint32_t          has_z;
    };

    llvm::Value* dpi_oa_buf_elem(llvm::Value* buf, uint32_t total, bool is_logic, llvm::Value* flat);

    void emit_dpi_oa_pack_ir(llvm::Value* storage, llvm::Value* buf, llvm::StructType* slot,
                             uint32_t n, uint32_t ew, uint32_t nch, bool has_z, bool is_logic);

    void emit_dpi_oa_unpack_ir(llvm::Value* buf, llvm::Value* storage, llvm::StructType* slot,
                               uint32_t n, uint32_t ew, uint32_t nch, bool has_z, bool is_logic);

    Ref open_array_type_ref(Index a);

    llvm::Value* emit_svopen(llvm::Value* data, llvm::Value* left, llvm::Value* right,
                             llvm::Value* nelem, llvm::Value* elem_bytes, llvm::Value* ew,
                             llvm::Value* is_logic);

    llvm::Value* build_dpi_dynarray_desc(const LValue& lv, Ref arr_ref, DpiCType elem_ct);

    llvm::Value* build_dpi_open_array_desc(Index a, DpiCType elem_ct, ArgDir dir,
                                           std::vector<OaMarshalBack>& backs);

    llvm::GlobalVariable* dpi_caller_gv(llvm::GlobalVariable*& slot, llvm::Type* ty, const char* name);
    llvm::GlobalVariable* dpi_in_task_gv();
    llvm::GlobalVariable* dpi_caller_proc_gv();
    llvm::GlobalVariable* dpi_caller_home_gv();
    llvm::GlobalVariable* dpi_caller_rng_gv();

    // The caller identity an import-TASK call site publishes for the duration of
    // the call, and the saved previous values to restore afterwards. Import tasks
    // NEST -- an exported task may call another import task -- so this is a
    // save/restore, not a set/clear: on the way out the enclosing frame's identity
    // has to come back, including the 0 that means "the innermost DPI frame is an
    // imported function".
    struct DpiCallerSave {
        llvm::Value* in_task = nullptr;
        llvm::Value* proc    = nullptr;
        llvm::Value* home    = nullptr;
        llvm::Value* rng     = nullptr;
    };

    DpiCallerSave dpi_publish_caller();

    void dpi_restore_caller(const DpiCallerSave& saved);

    void lower_dpi_call(Index i, const CallInfo& ci, const Function& f);

    bool design_uses_dpi() const;

    // The DPI scopes (LRM 35.5.3) in the order main registers them with the runtime,
    // each scope's index being what a context import makes current and what an export
    // that several scopes share dispatches on. build_dpi_scopes numbers them from the
    // design's tops, exports and context imports; `declaring` is the function that
    // sits in the scope (an export's, an import's) and `text` its dpi_scope.
    void         build_dpi_scopes();
    std::string  dpi_scope_name(const Function& declaring, const std::string& text) const;
    uint32_t     dpi_scope_of(const Function& declaring, const std::string& text) const;
    llvm::Value* dpi_scope_value(FunctionId callee);

    void emit_dpi_exports();

    llvm::Type* dpi_export_c_param_ty(DpiCType ct, ArgDir dir);

    // One `output` / `inout` formal of an export thunk, recorded during the
    // argument marshal and copied back after the callee returns: the cells the
    // exported subroutine wrote (the value cell, and the z cell of a 4-state
    // formal), plus the C pointer to store through.
    struct ExpOut {
        llvm::Value* c_ptr;  // the C output pointer (scalar*) or svVecVal*
        llvm::Value* mm_ptr; // SV out ABI: the iW cell, or i(2W) when 4-state
        llvm::Value* z_ptr;  // SV out ABI: iW cell, null when 2-state
        DpiCType     ct;
        uint32_t     w;
        bool         four; // the formal's domain
    };

    void emit_dpi_export_copyout(const std::vector<ExpOut>&       outs,
                                 const std::vector<llvm::Value*>& str_temps);

    // One C-callable thunk for a c_identifier, over the exports of it (one per scope that
    // exports it, in the order the design declares them).
    void emit_dpi_export(const std::vector<const DpiExport*>& targets);

    llvm::Value* dpi_arg_to_c(DpiCType t, Plane p, bool four);

    Plane dpi_c_to_plane(DpiCType t, llvm::Value* r);

    llvm::Value* record_slot();

    llvm::StructType* fork_record_ty(bool detached);

    llvm::Value* fork_live_slot();

    void emit_fork_record_abandon();

    llvm::Value* fork_record_slot();

    void emit_fork_record_release(llvm::IRBuilder<>& b, llvm::Value* rec);

    void lower_fork_inst(Index i);

    void lower_task_call_inst(Index i);

    llvm::Value* build_rt_args(std::span<const Index> args, std::span<const uint32_t> signs);

    void lower_display(Index i);

    void lower_fdisplay(Index i);

    void emit_display(const DisplayInfo& info, llvm::Value* desc);

    void emit_display_to(const DisplayInfo& info, llvm::Value* desc, llvm::FunctionCallee sink);

    void store_field(llvm::StructType* sty, llvm::Value* elt, unsigned idx, llvm::Value* v);

    // -- Plane helpers --
    //
    // A Plane is a bare pair of LLVM values and does not record its domain. The
    // caller says which it is, from the IR type of the value (`type_of(i).four_state`)
    // or of the storage it was read from: a 2-state plane is one iW, a 4-state one an
    // i(2W) must|may word and an iW z. The overloads taking an Index read the domain
    // from that instruction's IR type.

    static uint32_t bits_of(llvm::Value* v);
    static uint32_t width_of(Plane a, bool four);

    llvm::Value* must_of(Plane a, bool four);
    llvm::Value* must_of(Index i);
    llvm::Value* may_of(Plane a, bool four);

    llvm::Value* z_of(Plane a, bool four);

    Plane two_val(llvm::Value* v);
    Plane known_plane(llvm::Value* v, bool four_state);

    // The 4-state encoding of `a`: `a` itself when `four`, else must == may == a, z = 0.
    Plane to_four(Plane a, bool four);

    Plane packed(llvm::Value* must, llvm::Value* may, llvm::Value* z);

    llvm::Value* any_unknown(Plane a, bool four);
    llvm::Value* any_unknown(Index i);

    Plane bit_plane(llvm::Value* must_i1, llvm::Value* may_i1);

    Plane cast_plane(Plane a, bool four, uint32_t to, bool sign);

    Plane lower_conversion(Inst::Tag tag, Plane a, ValueType from, ValueType to);

    llvm::Value* xz_mask(Plane a, Plane b, uint32_t w);

    Plane lower_net_res(Index i);

    Plane lower_strength_res(Index i);

    Plane lower_net_pull(Plane a, bool four, uint32_t pull);

    // -- Real (floating point) helpers --
    //
    // A real SSA value rides Plane.fp. Its storage / ABI form is the IEEE-754
    // bit pattern in a 2-state iW slot, so state layout, change detection, NBA
    // staging, and the function ABI stay integer. Pack / unpack happens only at
    // these boundaries; instcombine folds the chains between back-to-back float
    // ops.

    llvm::Type* fp_ty(uint32_t width);

    Plane real_plane(llvm::Value* fp);

    llvm::Value* fp_of(Plane a);

    Plane real_to_planes(llvm::Value* fp);

    llvm::Value* planes_to_real(Plane a, uint32_t width);

    Plane lower_real_arith(Inst::Tag tag, Plane a, Plane b);

    Plane lower_real_compare(Inst::Tag tag, Plane a, Plane b);

    Plane lower_ftoi(Inst::Tag tag, Plane v, ValueType to);

    Plane lower_real_mux(Plane cond, bool cond_four, Plane a, Plane b);

    llvm::Value* lower_string_mux(Plane cond, bool cond_four, Index a, Index b);

    llvm::Value* libm_call(const char* name, llvm::Value* x, llvm::Value* y = nullptr);

    llvm::Value* rotl64(llvm::Value* x, unsigned k);

    llvm::Value* emit_xoshiro_next(llvm::Value* rng);

    Plane lower_urandom(llvm::Value* rng = nullptr);

    Plane lower_real_math_unary(Index i);

    Plane lower_real_math_binary(Index i);

    // -- Arithmetic: any X/Z in an operand makes the whole result X. --
    //
    // Lowered as a branch, not a select: the X case is rare, so it is split into a
    // cold block that just materialises the all-X constant (one move-immediate),
    // while the hot block does a single W-bit add/sub/mul of the value and
    // duplicates it across both planes (known bits have must == may).

    Plane lower_arith(Inst::Tag tag, Plane a, Plane b, bool four);

    Plane lower_divmod(Inst::Tag tag, Plane a, Plane b, bool four);

    // A multiply, divide or modulo of two iW values through the runtime routine `routine`
    // (rt_wide_mul, rt_wide_udiv, ...): spill both to word buffers, call, reload.
    llvm::Value* wide_arith(const char* routine, llvm::Value* a, llvm::Value* b);

    // a * b as iW, wrapping: LLVM's `mul` up to `wide_arith_bits`, rt_wide_mul above.
    llvm::Value* lower_mul(llvm::Value* a, llvm::Value* b);

    Plane lower_pow(Plane a, bool a_four, Plane b, bool b_four, bool base_signed, bool exp_signed);

    // -- Bitwise: AND/OR are monotone, so one op on the packed planes does both;
    // the result is never Z, so z is cleared. --

    Plane single_bit_lut(uint32_t lut, Plane a, Plane b);

    Plane lower_bitwise(Inst::Tag tag, Plane a, Plane b, bool four);

    Plane lower_bnot(Plane a, bool four);

    // -- Reductions -> 1-bit (chained AND/OR/XOR over the bits). --

    Plane lower_reduce(Inst::Tag tag, Plane a, bool four);

    Plane lower_bit_index(Inst::Tag tag, Plane a, bool four);

    llvm::Value* count_bits_pop(Plane a, bool four, uint32_t mask);

    Plane lower_count_bits(Plane a, bool four, uint32_t mask);

    Plane lower_onehot(Plane a, bool four, bool allow_zero);

    Plane lower_isunknown(Plane a, bool four);

    Plane lower_clog2(Plane a, bool four);

    // -- Shifts: X/Z in the count makes the whole result X; value planes shift. --

    Plane lower_shift(Inst::Tag tag, Plane a, bool a_four, Plane amt, bool amt_four);

    // -- Comparisons -> 1-bit. X rules differ per operator class (see
    // lower_compare): ==/!= are X only when genuinely ambiguous (LRM 11.4.5),
    // ordered relationals are X whenever either operand has any x/z (11.4.4). --

    // Build a 1-bit 4-state result split on `unknown`: the cold block takes the
    // X-case word from `cold_mm()`, the hot block computes a known i1 from
    // `fast_bit()` and splats it across both planes. `unknown` is the only read of
    // the may plane, so once it is statically false (2-state) the guard folds away
    // and just the hot op survives. Mirrors the arithmetic guard.
    template <class ColdF, class FastF>
    Plane branchy_bit(llvm::Value* unknown, ColdF cold_mm, FastF fast_bit) {
        auto* x_bb   = llvm::BasicBlock::Create(ctx_, "bit.x", fn_);
        auto* val_bb = llvm::BasicBlock::Create(ctx_, "bit.val", fn_);
        auto* end_bb = llvm::BasicBlock::Create(ctx_, "bit.end", fn_);

        llvm::BranchInst* br = b_.CreateCondBr(unknown, x_bb, val_bb);
        br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

        b_.SetInsertPoint(x_bb);
        llvm::Value* x_mm = cold_mm();
        b_.CreateBr(end_bb);

        b_.SetInsertPoint(val_bb);
        llvm::Value* c      = fast_bit();
        llvm::Value* val_mm = bit_plane(c, c).mm;
        b_.CreateBr(end_bb);

        b_.SetInsertPoint(end_bb);
        llvm::PHINode* mm = b_.CreatePHI(int_ty(2), 2);
        mm->addIncoming(x_mm, x_bb);
        mm->addIncoming(val_mm, val_bb);
        return { mm, zero(1) };
    }

    std::pair<llvm::Value*, llvm::Value*> container_len_base(llvm::Value* handle, Ref type);

    llvm::Value* queue_ring_slot(llvm::Value* head, llvm::Value* idx, llvm::Value* cap);

    LValue container_elem_lvalue(llvm::Value* handle, llvm::Value* data, Ref type, const DynElem& e, llvm::Value* idx);

    LValue tmp_elem_lvalue(llvm::Value* data, const DynElem& e, llvm::Value* idx);

    Plane emit_container_eq_loop(const Guarded& lhs, const Guarded& rhs, Ref type, const DynElem& e, AggEqMode mode);

    Plane emit_assoc_eq_loop(const Guarded& lhs, const Guarded& rhs, Ref type, AggEqMode mode);

    bool agg_eq_four(Ref type, AggEqMode mode);

    Plane lower_agg_eq(const Guarded& lhs, const Guarded& rhs, Ref type, AggEqMode mode);

    Plane lower_compare(Inst::Tag tag, Plane a, Plane b, bool four);

    Plane lower_case_compare(Inst::Tag tag, Plane a, Plane b, bool four);

    Plane lower_inside_set(Index i);

    Plane lower_wildeq(Plane a, Plane b, bool four);

    // -- Logical and/or/not -> 1-bit, three-valued. --

    // Per-operand truth (i1): definitely-true (some must bit) / definitely-false
    // (no may bit). Unknown is neither.
    struct Truth {
        llvm::Value* t;
        llvm::Value* f;
    };
    Truth truth_of(Plane a);

    // i1: whether a 2-state value is nonzero, its truth in a logical operator.
    llvm::Value* nonzero(Plane a);

    Plane lower_logical(Inst::Tag tag, Plane a, bool a_four, Plane b, bool b_four);

    Plane lower_lnot(Plane a, bool four);

    Plane lower_limplies(Plane a, bool a_four, Plane b, bool b_four);

    Plane lower_lequiv(Plane a, bool a_four, Plane b, bool b_four);

    // -- Select: known condition selects (one packed select); unknown merges bitwise
    // (X where the arms disagree). --

    Plane lower_select(Plane cond, bool cond_four, Plane a, Plane b, bool four);

    // -- Concat / Repl / stream reversal: first operand occupies the most-significant bits.
    // Replication and block reversal are built from independent terms; a concatenation from
    // runs of a word chained and joined as a tree (Ops.cpp). --

    Plane lower_concat(Index i);

    // The bytes of `v` (a whole number of them) in reverse order.
    llvm::Value* byte_reverse(llvm::Value* v, uint32_t w);

    llvm::Value* reverse_blocks(llvm::Value* v, uint32_t w, uint32_t slice);

    Plane lower_stream_reverse(Plane v, bool four, uint32_t slice);

    // `count` copies of the `part_width`-bit value `v`, side by side, as one iW value.
    llvm::Value* replicate(llvm::Value* v, uint32_t part_width, uint32_t count);

    Plane lower_repl(Plane v, bool four, uint32_t part_width, uint32_t count);

    // -- Control flow: if/else with two regions. X/Z condition takes else. --

    void lower_cond(Index i);

    void lower_switch(Index i);

    void lower_select_lazy(Index i);

    // -- Control flow: for/while/forever. The cond region recomputes the
    // predicate each iteration; X/Z exits the loop (same definite-1 rule as
    // lower_cond). State lives in memory, so the back-edge needs no PHIs. --

    void lower_loop(Index i);

    // -- Control flow: a named block a `disable` targets (LRM 9.6.2). The block
    // needs an end block because a `disable` resumes AFTER it, which is a point
    // in the middle of the enclosing region, not any loop's exit. --

    void lower_named_block(Index i);

    llvm::Value* block_node(uint32_t label);

    llvm::Value* event_wait_node(uint32_t k);

    void lower_disable_remote(Index i);

    void emit_node_force_wake(llvm::Value* node, llvm::Value* hdl, llvm::BasicBlock* after);

    void lower_disable_list(uint32_t target);

    void emit_task_abort_poll();

    void emit_disable_poll();

    // The landing a thread's outermost block is left through when a `disable` marked it
    // (OpenNamedBlock::kill): ABORT on the block, then the block's end.
    llvm::BasicBlock* disable_kill_landing(size_t j);

    // Whether the thread being lowered ends when the named block `blk` does.
    bool thread_ends_with_block(Index blk) const;

    // The task a fork child's body is, when that is one direct task enable, else null.
    const Function* direct_task_callee() const;

    // A fork child that ends because a `disable` marked it reads KILLED (LRM 9.7).
    void emit_proc_disable_kill();

    // The polls after a park (a `disable` or `kill` that landed while parked), as lower_region
    // emits them after an op that suspends (TagInfo::suspends).
    void emit_resume_polls();

    llvm::Value* emit_abort_pending();

    void emit_wait_abort_exit(llvm::BasicBlock* leave);

    llvm::StructType* pcb_ty();

    // The full rt_proc field table (Runtime.h). Fields only the runtime touches are
    // listed too, so the indices stay a complete map of the layout.
    static constexpr uint32_t                  kPcbCtl        = 0;
    [[maybe_unused]] static constexpr uint32_t kPcbRefs       = 1;
    static constexpr uint32_t                  kPcbActs       = 2;
    static constexpr uint32_t                  kPcbWaiters    = 3;
    static constexpr uint32_t                  kPcbRng        = 4;
    [[maybe_unused]] static constexpr uint32_t kPcbJoinRec    = 5;
    static constexpr uint32_t                  kPcbObj        = 6;
    [[maybe_unused]] static constexpr uint32_t kPcbParent     = 7;
    static constexpr uint32_t                  kPcbFirstChild = 8;
    [[maybe_unused]] static constexpr uint32_t kPcbNextSib    = 9;
    [[maybe_unused]] static constexpr uint32_t kPcbPrevSib    = 10;
    static constexpr uint32_t                  kPcbNextMarked = 11;

    // LRM 9.7 `process::state`, the values slang's synthesized enum assigns, plus
    // the flags that share the word (RT_PROC_* in Runtime.h).
    static constexpr uint32_t kProcFinished  = 0;
    static constexpr uint32_t kProcRunning   = 1;
    static constexpr uint32_t kProcWaiting   = 2;
    static constexpr uint32_t kProcSuspended = 3;
    static constexpr uint32_t kProcKilled    = 4;
    static constexpr uint32_t kProcStateMask = 7;
    static constexpr uint32_t kProcStatic    = 1u << 8;
    // `kill` requested: the thread aborts at its next poll point.
    static constexpr uint32_t kProcAbort     = 1u << 9;
    // Woken while SUSPENDED, so `resume` owes it a push rather than a re-park.
    static constexpr uint32_t kProcWakePend  = 1u << 10;
    // Suspended itself: no source can wake it, only `resume`.
    static constexpr uint32_t kProcSelfPark  = 1u << 11;
    // Parked in `wait fork`, woken when the last live descendant completes.
    static constexpr uint32_t kProcWaitFork  = 1u << 12;
    // Announced as WAITING to whatever waits on `status()`: the next park is no news.
    static constexpr uint32_t kProcSeenWait = 1u << 13;
    // The task activation that last returned in this thread was ended by a `disable`.
    static constexpr uint32_t kProcDisabledTask = 1u << 14;

    llvm::Value* proc_arg();

    llvm::Value* pcb_field(llvm::Value* pcb, uint32_t field);

    llvm::GlobalVariable* proc_pcb_table();

    llvm::Value* proc_pcb_slot(uint32_t proc_index);

    llvm::Value* program_root_pcb(llvm::Value* inst);

    void emit_proc_state(uint32_t from, uint32_t to);

    uint32_t proc_status_notify() const;

    void emit_proc_status_notify(llvm::Value* pcb, llvm::Value* skip_flag = nullptr);

    void emit_proc_park_notify();

    llvm::Value* emit_proc_object(llvm::Value* pcb, Ref class_ref);

    llvm::Value* proc_pcb_of(llvm::Value* handle, Index at);

    llvm::StructType* proc_obj_body_ty();

    // Wake every thread parked on the waiter list at `head`. `who` names the thread whose
    // completion does it, for the trace (null: not known).
    void emit_proc_wake_waiters(llvm::Value* head, llvm::Value* who);

    void emit_proc_complete();

    void emit_pcb_acts_link();

    void emit_pcb_acts_unlink();

    llvm::BasicBlock* proc_abort_exit() const;

    void emit_proc_abort_poll();

    void emit_polls_with_suspend();

    void lower_proc_kill(llvm::Value* target, bool with_self, bool branch_on_self = true);

    llvm::Value* proc_wait_node();

    void lower_proc_query(Index i);

    void emit_proc_park_while_suspended();

    void emit_proc_suspend(llvm::Value* pcb);

    void emit_proc_resume(llvm::Value* pcb);

    void lower_wait_fork();

    void emit_proc_publish_rng();

    llvm::Value* proc_rng_of(llvm::Value* pcb);

    void lower_proc_ctl(Index i);

    void lower_proc_wait(Index i);

    void emit_proc_unlink_node(llvm::Value* node);

    llvm::StructType* sync_node_ty();
    static constexpr unsigned kSyncNext   = 0;
    static constexpr unsigned kSyncPrev   = 1;
    // The parked coroutine handle, region tag intact (parked_handle), and the
    // parked thread's scheduled-flag address -- the two words a wait-bucket entry
    // holds, read back by the wake walk.
    static constexpr unsigned kSyncHandle = 2;
    static constexpr unsigned kSyncFlag   = 3;
    // The queue this node is on: the head word's address, then the tail word's.
    // Null `q_head` means "not linked", which is what makes the enqueue idempotent
    // across an unsatisfied retest (FIFO: the node keeps its arrival position).
    static constexpr unsigned kSyncQHead  = 4;
    static constexpr unsigned kSyncQTail  = 5;

    llvm::Value* sync_wait_node(uint32_t site);

    llvm::Value* sync_word_ptr(Index lv);

    llvm::Value* sync_word_load(llvm::Value* word);

    void sync_word_store(llvm::Value* word, llvm::Value* node);

    void emit_sync_enqueue(llvm::Value* node, llvm::Value* qhead, llvm::Value* qtail);

    void emit_sync_unlink(llvm::Value* node);

    void emit_sync_wake(llvm::Value* qhead, bool all);

    void lower_sync_wait(Index i);

    void lower_sync_ctl(Index i);

    llvm::GlobalVariable* disable_table(llvm::GlobalVariable*& gv, const char* name, llvm::Type* elem,
                                        llvm::Constant* init);

    llvm::Value* disable_slot(llvm::IRBuilder<>& b, llvm::GlobalVariable*& gv, const char* name,
                              llvm::Type* elem, llvm::Constant* init, uint32_t target);

    llvm::StructType* disable_node_ty();

    llvm::Value* disable_head_ptr(llvm::IRBuilder<>& b, uint32_t t);

    void emit_disable_link(uint32_t target, llvm::Value* node, llvm::Value* flag = nullptr, bool ends_thread = false);

    void emit_disable_unlink(uint32_t target, llvm::Value* node);

    size_t block_index(uint32_t label) const;

    llvm::BasicBlock* leave_blocks(size_t floor, llvm::BasicBlock* to);

    llvm::BasicBlock* leave_from(size_t top, size_t floor, llvm::BasicBlock* to);

    // -- State --

    const Module&           mod_;
    llvm::LLVMContext&      ctx_;
    // Root compilation unit (the module handed in by build_modules) and the
    // active unit all IR emission goes through — swapped to a definition
    // unit's env around each single-scope group's lowering, root otherwise.
    std::unique_ptr<ModuleEnv> root_env_;
    ModuleEnv*                 env_;
    // Definition-unit envs and their modules, keyed by definition state-struct
    // identity (one unit per elaborated definition content).
    std::vector<std::unique_ptr<ModuleEnv>>                       unit_envs_;
    std::vector<std::unique_ptr<llvm::Module>>                    unit_modules_;
    // The one per-target table the remote `disable` form needs (LRM 9.6.2), lazily
    // created in the root unit and indexed by target id: the head of the list of
    // activations currently inside that block, or running that task.
    llvm::GlobalVariable*   disable_head_gv_  = nullptr;
    // The static per-process control blocks (LRM 9.7): one array element per
    // process, at a constant address, with the starting state carried by the
    // initializer. A fork child's block comes from the runtime pool instead.
    llvm::GlobalVariable*   proc_pcb_gv_      = nullptr;
    llvm::ArrayType*        proc_pcb_arr_ty_  = nullptr;
    std::map<std::pair<uint32_t, llvm::StructType*>, ModuleEnv*> unit_env_of_;
    // Per flat signal and id family: whether the signal has an id there (joined
    // over the signals at one position of a state type, so the layout of a port is
    // the same wherever it is addressed), and its value for the fill.
    std::vector<std::array<bool, kIdFamilies>>     id_has_;
    std::vector<std::array<uint32_t, kIdFamilies>> id_val_;
    // Ports (see PortLayout), built by build_ports: the distinct layouts, and per
    // flat signal the index of its layout (no_port when nothing of it is reached
    // from outside) and the record field that holds its port.
    static constexpr uint32_t no_port = ~0u;
    std::vector<PortLayout>   port_layouts_;
    std::vector<uint32_t>     port_idx_;
    std::vector<uint32_t>     port_field_;
    // Each state type's port field types, in the order of its record's port fields.
    ankerl::unordered_dense::map<llvm::StructType*, std::vector<llvm::Type*>> ty_ports_;
    llvm::IRBuilder<>       b_;
    // Set while a group or a subroutine is lowered for sharing (taint); why it
    // cannot be.
    bool                                                 share_active_ = false;
    const char*                                          taint_why_    = nullptr;
    // The borrowed path handle of each instance (inst_path_global), by anchor.
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> inst_path_gvs_;
    // Thunk groups lowered per instance after all, by what stopped sharing them.
    std::map<std::string, uint64_t>                      unshared_;
    // Subroutines of multi-instance units lowered per instance after all, by what
    // stopped sharing them.
    std::map<std::string, uint64_t>                      unshared_subroutines_;
    // Declarations of the functions that are one instance's own in a unit of
    // several (their family has no other member), which a shared group cannot
    // name.
    ankerl::unordered_dense::set<const llvm::Function*> instance_fns_;

    // Where a function belongs: the instance whose function it is, and its
    // ordinal among its unit's functions. no_anchor for one of no unit.
    struct SubroutineHome {
        uint32_t anchor  = SignalSlot::no_anchor;
        uint32_t ordinal = 0;
    };
    // By FunctionId (plan_subroutines).
    std::vector<SubroutineHome> subroutine_home_;
    // How many instances each Design unit has (by InstanceScope::unit).
    ankerl::unordered_dense::map<uint32_t, uint32_t> unit_instances_;
    // The functions, callees before callers, and the size of the call cycle each
    // is in (1 when none).
    std::vector<uint32_t> subroutine_order_;
    std::vector<uint32_t> subroutine_cycle_;
    // The symbols given to functions so far, with how many of each (a symbol is
    // unique across every module: they all link into one).
    ankerl::unordered_dense::map<std::string, uint32_t> subroutine_symbols_;
    // (instance, instance whose code it runs) for every group and subroutine an
    // instance runs that another lowered: the instance reads the bindings that
    // code reads.
    std::vector<std::pair<uint32_t, uint32_t>> shared_instances_;
    // The root thunk of each vtable entry that belongs to an instance, by FunctionId
    // (vtable_entry).
    ankerl::unordered_dense::map<uint32_t, llvm::Function*> vtable_thunks_;
    // The root `%clotho.state` struct: unscoped signals only (instance scopes
    // own their own state globals, see Anchor::state_gv).
    llvm::StructType*       state_ty_ = nullptr;
    uint32_t                root_cards_field_ = Anchor::no_cards;
    uint32_t                root_flags_field_ = Anchor::no_flags;
    // The NBA shadow struct (valid iff non-null) and its standalone global.
    llvm::StructType*       shadow_ty_     = nullptr;
    llvm::GlobalVariable*   shadow_global_ = nullptr;
    // Global holding &shadow, the opaque base every shadow access goes
    // through (see shadow_ptr for the mis-speculation hazard it defuses).
    llvm::GlobalVariable*   shadow_base_gv_ = nullptr;
    // The root state global (@clotho.state, unscoped signals), created by
    // emit_state_global; also the vestigial `state` argument main threads
    // through the process/drain ABI.
    llvm::GlobalVariable*   state_global_ = nullptr;
    // The timing wheel's storage (clotho.wheel). A global so a function body, which
    // has no wheel parameter, can still read the clock.
    llvm::GlobalVariable*   wheel_gv_     = nullptr;
    // DPI caller identity across a native C frame (LRM 35.8), lazily created by
    // dpi_caller_gv and written with save/restore around every import-TASK call
    // (lower_dpi_call). An export FUNCTION thunk needs none of this -- C drove that
    // call, so there is no calling thread -- but an export TASK runs on behalf of
    // the process that entered the import task, and that process's identity has to
    // cross the C frame somehow. A global is enough because exactly one of
    // {simulation stack, C} runs at a time in T1, and save/restore handles the
    // nesting an exported task calling another import task creates.
    //
    // in_import_task is the one that is ALWAYS emitted once the design has DPI
    // tasks: it answers 35.8's legality question ("is the innermost DPI frame a
    // task?"), which is not conditional on whether the design happens to mention
    // `process`. The other three carry ABI arguments and so are gated on exactly
    // the conditions that put those arguments in the task signature.
    llvm::GlobalVariable* dpi_in_task_gv_     = nullptr; // i8: an import-task frame is live
    llvm::GlobalVariable* dpi_caller_proc_gv_ = nullptr; // ptr: calling thread's PCB
    llvm::GlobalVariable* dpi_caller_home_gv_ = nullptr; // i8: calling thread's home region
    llvm::GlobalVariable* dpi_caller_rng_gv_  = nullptr; // ptr: calling thread's RNG state
    // Slot-type memo, one `{ iW }` / `{ i(2W)[, iW] }` per (width, domain, has_z).
    std::vector<std::tuple<uint32_t, bool, bool, llvm::StructType*>> slot_types_;
    // Per-definition state-struct memo: (definition name, field types, type).
    // Instances of one definition share the type; a same-named definition with
    // different fields (different parameterization) gets its own entry.
    std::vector<std::tuple<std::string, std::vector<llvm::Type*>, llvm::StructType*>> def_types_;
    std::vector<SignalSlot> slots_;
    // Instance-scope anchors, one per scope occurrence (see Anchor); filled by
    // scope_type, symbols created by emit_state_global.
    std::vector<Anchor> anchors_;
    // InstanceScope::id -> anchor index (no_anchor when the id is unknown).
    std::vector<uint32_t> anchor_of_scope_;
    // Twin sets (process indices) recorded by report_dedup_stat under
    // `--stat=dedup-sets`, compared post-lowering by report_dedup_shapes.
    std::vector<std::vector<uint32_t>> shape_sets_;
    // Per fusion group (compute_fusion_groups): the scope anchor of its
    // instance (no_anchor for a group of no instance), the unit it was formed
    // in (an index private to that pass) and its position among that unit's
    // groups. The anchor assigns the group to its unit's module (see unit_env /
    // the lower_group loop in run()); (unit, ordinal) is the unit-code
    // statistic's key, and the same in every instance of the unit.
    std::vector<uint32_t> group_unit_anchor_;
    std::vector<uint32_t> group_unit_;
    std::vector<uint32_t> group_unit_ordinal_;
    // Def-local signal table per anchor (slot.path's last element), kept from
    // build_wait_queues for the ctx layout and block-signal translation.
    std::vector<std::vector<Signal>> anchor_signals_;
    // The ctx-parameterized subroutine currently being lowered, or null (BodyCtx).
    const Function* body_ctx_fn_ = nullptr;
    // Signals a child's port is bound to (Module::port_bound) with a scalar slot,
    // set by build_state_types: the code of every unit that reaches one, its
    // owner's and the bound children's alike, sees one shape and one port layout
    // (the canonical z word, every wake bucket, every id, see build_ports) and
    // tests at run time what the design has there, so no unit's code depends on
    // which signal another unit binds or what waits on it.
    std::vector<uint8_t> uniform_;
    bool                 uniform(Signal sig) const;
    // Per (signal, edge): does some `@(edge vif.sig)` park on this member? Set by
    // collect_vif_waits over the representative each such wait names, then spread
    // to every instance of the definition so the state layout stays def-uniform.
    // vif_head_ord_ is the head's def-local ordinal past Anchor::vif_head_base.
    std::vector<std::array<bool, 3>>     vif_wait_;
    std::vector<std::array<uint32_t, 3>> vif_head_ord_;
    // Members some handle nonblocking-writes (see SignalSlot::vif_rec).
    std::vector<bool> vif_nba_;
    // Instance context to resolve def-relative bases against, while emitting an
    // access through a virtual interface handle (see CtxOverride). Null outside
    // one, when the owning instance is the one whose body is being emitted.
    llvm::Value* ctx_override_        = nullptr;
    uint32_t     ctx_override_anchor_ = SignalSlot::no_anchor;
    // The root function that registers the design's dump variables, built on first use.
    llvm::Function* vcd_register_fn_ = nullptr;

    // VCD dirty set (meaningful iff design_uses_vcd_). vcd_index_[sig] is the
    // runtime dump-var index of a dumped scalar signal, or -1 when the signal is
    // not a touched scalar (an unnamed temporary, a string, or an unpacked array —
    // array elements are always-scanned, not instrumented).
    bool                  design_uses_vcd_ = false;
    // Any StrobePend instruction anywhere in the design? Gates the per-instant
    // Postponed-region drain loop (emit_active_run), so a design with no
    // $strobe pays nothing.
    // Whole-design analysis results (Analysis.h), computed once at the top of
    // run() and read by every stage. Replaces what used to be a dozen private
    // analyses recomputed across several walks of the instruction arrays.
    DesignFacts facts_;
    // The per-instruction claims of each body the x/z audit checks, keyed by the
    // body (Process::ir / Function::ir); filled only with SimulationConfig::xz_audit.
    ankerl::unordered_dense::map<const Ir*, const ValueBits*> audit_bits_;
    // Branch feedback: the map plan_feedback lays out, each owner's counter array
    // (parallel to feedback_.owners), and the owner and body of each lowered Ir.
    struct FeedbackBody {
        uint32_t owner = 0;
        uint32_t body  = 0;
    };
    feedback::Map                                         feedback_;
    census::Map                                           census_;
    std::vector<llvm::GlobalVariable*>                    census_gvs_;
    ankerl::unordered_dense::map<const Ir*, uint32_t>     census_of_;
    struct SpecPart {
        uint32_t    bits = 0;
        bool        fp   = false;
        llvm::APInt value;
    };
    struct SpecBody {
        std::unordered_map<uint32_t, std::vector<SpecPart>> loads;
        std::unordered_set<uint32_t>                        stores;
    };
    std::map<std::string, SpecBody>                         spec_bodies_;
    ankerl::unordered_dense::map<const Ir*, const SpecBody*> spec_of_;
    uint32_t                                                spec_pairs_ = 0;
    std::vector<llvm::GlobalVariable*>                    feedback_gvs_;
    ankerl::unordered_dense::map<const Ir*, FeedbackBody> feedback_of_;
    // Each lowered Ir's body as its sites name it (`!{owner symbol, kind, ordinal}`),
    // with any feedback on, and a saved profile's weights (`config_.feedback_use`).
    ankerl::unordered_dense::map<const Ir*, llvm::MDNode*> site_body_of_;
    feedback::Weights                                      profile_;
    // Each unit entry of a group of one row (emit_sched_entries), sorted.
    std::vector<SwapEntry> swap_entries_;
    stability::Layout      stability_;
    // Each thunk group's activation counter, by group: an owner and a slot, or
    // slot -1 for none.
    struct FeedbackCounter {
        uint32_t owner = 0;
        int64_t  slot  = -1;
    };
    std::vector<FeedbackCounter> group_fb_;
    // The instruction lower_region is lowering and how many GenSites it has added
    // so far; gen_inst_ is kNoGenInst outside one (a commit function, a dispatcher).
    static constexpr uint32_t kNoGenInst = UINT32_MAX;
    uint32_t                  gen_inst_  = kNoGenInst;
    uint32_t                  gen_seq_   = 0;
    // Each owner's GenSites by (body, inst, ordinal) -> index in its Body::gen.
    std::vector<std::map<std::tuple<uint32_t, uint32_t, uint32_t>, uint32_t>> gen_of_;
    bool design_uses_strobe_   = false;
    bool design_uses_monitor_  = false;
    bool design_uses_observed_ = false;
    bool design_uses_defer_    = false;
    // Any remote `disable` (LRM 9.6.2). Gates the per-target occupant tables, the
    // force-wake, the post-suspend poll, and the ring-overflow guard's second
    // reason to exist.
    bool design_uses_disable_  = false;
    // Any `process` class op (LRM 9.7). Gates the control-block machinery: the
    // value the ABI's `proc` argument carries (null otherwise), the pooled block a
    // fork child takes, the status stores at every park, and the completion hook.
    bool design_uses_process_  = false;
    // Any `process::suspend()` (DesignUses::process_suspend): a thread can be SUSPENDED, so
    // the polls after a park take the suspension into account (emit_polls_with_suspend) and
    // `kill` wakes a thread parked in it (lower_proc_kill).
    bool design_uses_suspend_  = false;
    // Any `process::status()` (DesignUses::process_status): a thread's end by a `disable` is
    // published as KILLED (emit_proc_disable_kill, lower_named_block).
    bool design_uses_status_   = false;
    // Any ReactivePend, or any process that runs in Observed. Gates the entire
    // reactive region set: both queues, the drain blocks, and the Observed run.
    // A design with neither emits none of it.
    bool design_uses_reactive_ = false;
    // Any reactive-home CONTINUOUS process: a program's port copy, `assign` or net
    // resolver. Gates the reactive continuous ring, its tag and its drain, so a design
    // with reactive code but none of those (an assertion action block, a program
    // that has only `initial`s) emits exactly the two-ring scheduler it always did.
    bool design_uses_reactive_cont_ = false;
    // Functions reachable as reactive code, indexed by FunctionId
    // (build_reactive_fns). One of build_shared_home_fns' two seeds.
    std::vector<bool> reactive_fns_;
    // Whether any reactive body contains a #delay, i.e. whether the re-inactive
    // batch can ever be pushed. Decides eagerly, so lower_finish always sees the
    // queue it has to empty, whatever order the bodies lower in.
    bool reactive_has_delay_ = false;
    // Functions reachable from program code -- a program block's `initial` or a
    // program's continuous assign / port copy -- indexed by FunctionId
    // (build_program_fns). The other of build_shared_home_fns' two seeds.
    std::vector<bool> program_fns_;
    // The two answers build_shared_home_fns computes, indexed by FunctionId:
    // whether reactive-home code reaches the body at all, and whether ORDINARY code
    // reaches it too -- in which case it has no lexical home and reads the calling
    // thread's instead (LRM 24.3.1).
    std::vector<bool> reactive_home_fns_;
    std::vector<bool> shared_home_fns_;
    // Whether ANY body is shared, i.e. whether some body reads the `home` ramp
    // parameter instead of folding its lexical home. The parameter itself is in
    // every signature (home_param_index); this only says whether a body reads it.
    bool design_uses_home_arg_ = false;
    // Whether the body currently lowering is a program block's `initial`. Drives
    // the LRM 24.3 implicit finish; false for everything else, so no other design
    // pays for it.
    bool in_program_body_ = false;
    // Whether the body currently lowering is a reactive-home CONTINUOUS process
    // (ir::Process::reactive_home): a program's continuous assign or port copy,
    // LRM 24.3.1. Reactive-home like a program `initial` but not one of them, so
    // it is kept apart from in_program_body_, which also drives the implicit
    // finish countdown that only `initial` procedures may count against.
    bool in_reactive_home_body_ = false;
    // Whether the SUBROUTINE body currently lowering has a Reactive lexical home,
    // i.e. is in reactive_home_fns_. Says nothing about a shared body, whose home is
    // body_home_is_runtime_'s business; see reactive_home.
    bool in_reactive_home_fn_ = false;
    // Number of program `initial` processes, i.e. the initial value of the live
    // counter the LRM 24.3 implicit finish counts down. Zero when the design has
    // no program at all, which is what elides the whole mechanism.
    uint32_t program_proc_count_ = 0;
    llvm::GlobalVariable* program_live_gv_ = nullptr;
    // The LRM 24.3 program-INSTANCE partition (build_program_instances): how many
    // `initial` procedures each program instance declares, and which instance each
    // process belongs to (kNoProgramInst for a process that is not a program
    // `initial`). Both empty for a design with no program.
    static constexpr uint32_t kNoProgramInst = ~0u;
    // A subroutine no single program instance owns (build_program_exit_owners): two
    // instances reach it, or a program instance and a design process both do. Only
    // `$exit` cares, and it refuses rather than guess (LRM 24.7 answers by thread).
    static constexpr uint32_t kAmbiguousProgramInst = ~1u;
    // In a subroutine's key (program_exit_relation): the program instance of the
    // subroutine's own instance, which its code reads from the record.
    static constexpr uint32_t kOwnProgramInst = ~2u;
    // Per instance, the process indices of its `initial` procedures, in process
    // order. Its size is the number of program instances, and each entry's size is
    // that instance's live-`initial` count at time zero.
    std::vector<std::vector<uint32_t>> program_inst_procs_;
    std::vector<uint32_t>              program_inst_of_proc_;
    // Per FunctionId: the program instance whose `initial`s reach that subroutine,
    // kNoProgramInst for none, kAmbiguousProgramInst for more than one owner.
    std::vector<uint32_t> program_exit_owner_;
    // The program instance a `$exit` in the body currently lowering names. Set per
    // body: the instance itself for a program `initial`, the owner-closure answer for
    // a subroutine or fork child, kNoProgramInst for design code. Distinct from
    // emit_program_end's own lookup, which asks a different question (which instance
    // is the process that is ENDING part of) and happens to coincide for a process.
    uint32_t cur_program_inst_ = kNoProgramInst;
    // [ninst x i32] live-`initial` counters and [ninst x pcb] termination roots,
    // both created on first use by a program body that can have descendants.
    llvm::GlobalVariable* program_inst_live_gv_     = nullptr;
    llvm::ArrayType*      program_inst_live_arr_ty_ = nullptr;
    llvm::GlobalVariable* program_root_gv_          = nullptr;
    llvm::ArrayType*      program_root_arr_ty_      = nullptr;
    // Where the body currently lowering runs LRM 24.3's end-of-`initial` rules
    // (emit_program_end). Non-null only while a program `initial` body lowers.
    llvm::BasicBlock* program_end_bb_ = nullptr;
    // Current group's deferred-assertion generation-counter group id (-1 = none);
    // set per group in lower_group. Per-group generation globals, created lazily.
    int32_t                            cur_defer_group_ = -1;
    // Per-group generation globals of a group that belongs to no instance, created
    // lazily; an instance's groups keep theirs in its record (Anchor::ctx_defer_base).
    std::vector<llvm::GlobalVariable*> defer_gen_gv_;
    // The ptr global holding the running thread's report generation (gen_global).
    llvm::GlobalVariable* gen_gv_ = nullptr;
    // While lowering a task or function that needs the generation: the frame slot
    // holding the pointer read at entry (a fork child's own cell), else null.
    llvm::Value* gen_slot_ = nullptr;
    // Whether some `ref` actual is a signal with waiters: every ref formal then takes a wake thunk
    // and context after its witness chain, so a write wakes at the write, not at the call's return.
    bool design_ref_wake_ = false;
    std::map<const llvm::Function*, uint32_t> ref_wake_seq_;
    // Per function: a body the runtime ramps on its own, which publishes no generation.
    std::vector<uint8_t> gen_root_;
    // Whether any process of the design holds a deferred assertion (sizes the records).
    bool any_defer_ = false;
    // Who declares each flat `disable` target and covergroup type: the anchor and
    // the ordinal among its unit's own (no_anchor for none).
    std::vector<std::pair<uint32_t, uint32_t>> disable_owner_;
    std::vector<std::pair<uint32_t, uint32_t>> cover_owner_;
    // Who declares each flat `expect` monitor, and its ordinal among its unit's
    // own `expect`s (no_anchor for a monitor no instance declares).
    std::vector<std::pair<uint32_t, uint32_t>> expect_owner_;
    // Who declares each flat context DPI import, and its ordinal among its unit's own
    // (Anchor::dpi_ctx_locals); no_anchor for an import no instance declares.
    std::vector<std::pair<uint32_t, uint32_t>> dpi_ctx_owner_;
    // The names of the DPI scopes in registration order (build_dpi_scopes) and their
    // index by name, behind "i:" for an instance's scope and "g:" for a package's or
    // `$unit`'s so that a package and an instance of one name stay two scopes.
    std::vector<std::string>                            dpi_scope_names_;
    ankerl::unordered_dense::map<std::string, uint32_t> dpi_scope_index_;
    std::vector<int32_t>  vcd_index_;
    // Per signal: 1 when a scope alias names it (InstanceScope::aliases), 2 once
    // build_vcd_index registered it hidden: storage no scope lists (a temporary a
    // parent binds to a child's port), dumped under the alias's name only.
    std::vector<uint8_t> vcd_hidden_;
    // The shared static scans (static_scan_fn) per LLVM module and shape.
    std::map<std::tuple<llvm::Module*, bool, uint32_t>, llvm::Function*> static_scan_fns_;
    // bound_notify_fn per LLVM module, port layout and joined wake bits (need, all).
    std::map<std::tuple<llvm::Module*, llvm::StructType*, uint32_t, uint32_t>, llvm::Function*> bound_notify_fns_;
    // bound_store_fn per LLVM module, port layout, plane count and joined wake bits.
    std::map<std::tuple<llvm::Module*, llvm::StructType*, bool, uint32_t, uint32_t>, llvm::Function*> bound_store_fns_;
    // The dump-var touch of the store being serviced, while service_wait_queue
    // offers it to the Any bucket's scan; `taken` once a scan carries it.
    struct VcdFold {
        Signal  sig;
        int32_t base  = -1;
        bool    taken = false;
    };
    std::optional<VcdFold> vcd_fold_;

    // Function declarations, indexed by FunctionId; filled before any body is
    // lowered so calls (including recursive / forward) resolve.
    // Instruction currently being lowered; the ref dereference guard reports
    // against it. Set by lower_inst, read only by emit_ref_epoch_check.
    Index cur_inst_ = Index{ 0 };
    std::vector<llvm::Function*> fn_decls_;
    // Set while lowering a function or task body (null during a process). `frame_`
    // is the current call's frame; `frame_slots_` / `frame_ty_` its layout.
    // `cur_is_task_` selects the coroutine return path (epilogue) for Ret.
    const Function*         cur_fn_      = nullptr;
    bool                    cur_is_task_ = false;
    // The instance (InstanceScope::id) the process being lowered belongs to, as
    // Process::scope says: what an InstPath inside it names. Set per member by
    // lower_group; a function or task body names its own instead (body_scope).
    uint32_t cur_proc_scope_ = Process::no_scope;
    // LLVM arg index of each of the current function/task's formals (see
    // param_indices) — string formals make the stride non-uniform.
    std::vector<uint32_t> param_llvm_index_;
    // Set while lowering a PreInit process: its stores apply variable declaration
    // initializers and must generate no events, so wait-queue servicing is skipped.
    bool                    silent_stores_ = false;
    // Set while lowering the body of a process that starts once and ends (an
    // `initial`, a program `initial`, a `final`): what it runs outside a loop runs
    // at most once. Subroutines are not it, whoever calls them.
    bool                    runs_once_ = false;
    // Compile/simulation knobs (z elision, ...); see SimConfig.h.
    SimulationConfig        config_;
    // Renders a SourceLoc for a sanitizer report baked into the emitted code.
    // Empty for a caller with no SourceContext (the tests); see loc_text.
    const LocResolver&      resolve_;
#ifdef CLOTHO_EXTRA_ASSERTS
    // The constants the trace emits, once per module: a control by (kind, location), a string by
    // its text.
    std::map<std::tuple<const llvm::Module*, uint32_t, std::string>, llvm::Constant*> trace_controls_;
    std::map<std::pair<const llvm::Module*, std::string>, llvm::Constant*>            trace_strings_;
    // The nonblocking statements' records: by module, location, target name, flags, and the two
    // plane widths.
    std::map<std::tuple<const llvm::Module*, std::string, const llvm::Constant*, uint32_t, uint32_t, uint32_t>, llvm::Constant*>
      trace_nba_sites_;
    // The records of the brackets' writes (by module, location, name and path) and the shape of each
    // signal's storage, per module.
    std::map<std::tuple<const llvm::Module*, std::string, const llvm::Constant*, uint32_t>, llvm::Constant*>
      trace_change_sites_;
    std::map<std::pair<const llvm::Module*, uint32_t>, llvm::Constant*> trace_shapes_;
#endif
    llvm::Value*           frame_ = nullptr;
    std::vector<FrameSlot> frame_slots_;
    // Per-ref-formal fat pointer, indexed by Local index; all-null for a non-ref
    // local. Bound in the callee prologue (bind_ref_formals) from the four passed
    // parameters, then read by local_lvalue to alias the actual live and check its
    // container's relocation epoch.
    std::vector<RefBinding> ref_ptr_;
    // The current function's frame struct (one field per Local, in order).
    llvm::StructType*       frame_ty_    = nullptr;
    // While lowering a task: the shared copy-out + caller-resume epilogue block a
    // Ret branches to. The caller-side record slot { ptr parent } for task calls
    // this coroutine makes (a process or a task can be a task caller).
    llvm::BasicBlock*       task_epilogue_bb_ = nullptr;
    // While lowering a function: its shared epilogue (lower_function). A `return`
    // branches to the copy-out block, which falls into the teardown block; a
    // $finish exit branches to the teardown. `fn_result_` is the stack slot a
    // scalar result waits in, null for a function that is void at the ABI.
    llvm::BasicBlock*       fn_copyout_bb_  = nullptr;
    llvm::BasicBlock*       fn_teardown_bb_ = nullptr;
    llvm::AllocaInst*       fn_result_      = nullptr;
    // While lowering a thunk-elided process body: the block its $finish exits
    // share, built by the first of them (emit_finish_exit). Null between bodies.
    llvm::BasicBlock*       thunk_finish_bb_ = nullptr;
    // Innermost-first stack of the enclosing loops' (step, exit) blocks; a
    // `continue` branches to `.first`, a `break` to `.second`.
    std::vector<std::pair<llvm::BasicBlock*, llvm::BasicBlock*>> loop_targets_;
    // block_targets_.size() when each loop of loop_targets_ was entered: a `break` or
    // `continue` leaves every targeted block opened inside the loop (leave_blocks).
    std::vector<size_t> loop_block_depth_;
    // Innermost-first stack of the enclosing named blocks' end blocks; a `disable`
    // branches to the end block of the id it carries. Empty unless the unit
    // contains a `disable` (only a targeted block is emitted at all). `remote` is
    // the same id when some `disable` names the block from outside, and
    // kNoDisableTarget otherwise: only a remotely-named block is polled after a
    // suspend, so a purely lexical target costs exactly what it did in V1.
    struct OpenNamedBlock {
        uint32_t          label;
        uint32_t          remote;
        llvm::Value*      node;
        llvm::BasicBlock* end;
        // Paths that leave this block, and every remotely-named block opened inside
        // it, to a continuation: built lazily by leave_from and shared by every exit
        // with the same continuation.
        struct Landing {
            llvm::BasicBlock* to;
            size_t            floor;
            llvm::BasicBlock* landing;
        };
        std::vector<Landing> leave = {};
        // A remotely-named block that is the whole body of a thread that ends with it (an
        // `initial`, a fork child): a `disable` that marks it ends the thread, which reads
        // KILLED (LRM 9.7). `kill` is the landing built for that exit, lazily.
        bool              ends_thread = false;
        llvm::BasicBlock* kill        = nullptr;
    };
    std::vector<OpenNamedBlock> block_targets_;
    llvm::AllocaInst*       record_           = nullptr;
    // This activation's node on its task's `disable` list, or null when the task
    // being lowered is not a target. Frame-resident (hoisted after coro.begin).
    llvm::Value*            disable_node_     = nullptr;
    // The nodes a fork child links in its RAMP, one per enclosing targeted block
    // (ir::Function::fork_targets), with the target id each is on. Empty outside a
    // fork child. Until the body starts they publish `spawn_sched_`, a word held at 1,
    // as their scheduled flag, so a `disable` that lands while the child is only
    // queued marks it without pushing it a second time.
    std::vector<std::pair<uint32_t, llvm::Value*>> fork_disable_nodes_;
    llvm::Value*                                   spawn_sched_ = nullptr;
    // Per targeted named block in the body being lowered: its frame-resident list
    // node. Reset per function alongside disable_node_.
    ankerl::unordered_dense::map<uint32_t, llvm::Value*> block_nodes_;
    // Frame-resident event waiter nodes for the body being lowered, by event index
    // within a wait (event_wait_node). Cleared with block_nodes_ per body.
    ankerl::unordered_dense::map<uint32_t, llvm::Value*> event_wait_nodes_;
    // Frame-resident waiter nodes for the body being lowered, by wait SITE
    // (SyncInfo::site), so a `Park` and the `Leave` that discharges it share one
    // node. Cleared with the maps above, per body.
    ankerl::unordered_dense::map<uint32_t, llvm::Value*> sync_nodes_;
    // Per-function `join` record slot { i32 count, ptr parent, ... } (lazy, reused
    // across a coroutine's join sites — `join` serializes them, and its parent
    // outlives every child). Reset per fn. join_any / join_none heap-allocate
    // instead, per fork site (fork_record_ty).
    llvm::AllocaInst*       fork_record_      = nullptr;
    // The record TYPES are module-lived. `join` uses the short { count, parent };
    // join_any / join_none use { count, parent, wake_at, refs }.
    llvm::StructType*       fork_record_ty_          = nullptr;
    llvm::StructType*       fork_record_ty_detached_ = nullptr;

    // Per-process scratch, reset in lower_process.
    const Ir*           ir_         = nullptr;
    llvm::Function*     fn_         = nullptr;
    llvm::Value*        state_      = nullptr;
    llvm::Value*        wheel_      = nullptr;
    llvm::Value*        hdl_        = nullptr;
    llvm::Instruction*  coro_begin_ = nullptr;
    llvm::AllocaInst*   awaiter_    = nullptr;
    // This coroutine's rt_gc_frame registry node: an alloca placed just after
    // coro.begin, so CoroSplit hoists it into the heap frame (see
    // emit_gc_frame_link). Null when frame_may_hold_gc_ref said this frame can hold
    // no reference, so it was never registered -- and reset per ramp.
    llvm::Value*        gc_frame_node_ = nullptr;
    // The hoisted rt_gc_mutator_current() result for the function being emitted: one
    // call feeding every inlined safepoint poll in it (gc_mutator_cur). Not reset per
    // function -- the cache is keyed on the owning llvm::Function instead, so a
    // missed reset cannot leak an SSA value across a function boundary.
    llvm::Value*        gc_mutator_cur_ = nullptr;
    // The RNG the body being lowered draws from (LRM 18.13): a pointer to a
    // [4 x i64] xoshiro256++ state. Never null while a body lowers -- a process
    // that needs one owns a coroutine-frame alloca, a function or task takes the
    // caller's pointer as ABI parameter 1, and everything else (a thunk group, a
    // process the closure proved cannot reach a draw) gets the module-wide
    // fallback state, which no draw can reach.
    llvm::Value*        rng_slot_   = nullptr;
    // The control block of the thread whose body is being lowered (LRM 9.7): a
    // constant slot for a process, the pooled block for a fork child, the caller's
    // for a task. Null in a function (not a thread) and in any design that never
    // names `process`.
    llvm::Value*        pcb_        = nullptr;
    // This activation's node on its thread's activation stack (LRM 9.7), or null in a
    // body that is not part of a thread.
    llvm::Value*        acts_node_  = nullptr;
    // The heap join record this body is parked on (fork_live_slot), or null.
    llvm::Value*        fork_live_  = nullptr;
    // The module-wide fallback xoshiro256++ state, seeded once in main. It backs
    // the two entries that have no calling process at all -- a DPI export thunk
    // called from C, and the $monitor body the Postponed drain ramps -- and is
    // what a process with no draw of its own hands to a callee.
    llvm::GlobalVariable* rng_global_ = nullptr;
    // Per function: this body, or something it can reach, draws from the RNG.
    // Decides which processes materialize a frame state and which bodies own one;
    // the ABI parameter itself is unconditional (see declare_function).
    std::vector<bool>   rng_fns_;
    // Per function: this body owns its RNG rather than sharing its caller's,
    // because it can outlive the ramp site whose pointer it was handed -- a fork
    // child (LRM 9.3.2) and the deferred $strobe / $monitor / action-block bodies.
    // Seeded at the ramp from one draw of the ramping context's state, which is
    // the per-thread seeding LRM 18.14.1 requires of a spawned process.
    std::vector<bool>   rng_own_;
    // Per process (indexed as Module::processes()): reaches a draw.
    std::vector<bool>   rng_procs_;
    // Reused scratch for staging array-NBA value/mask bytes before a push call
    // (one per process, hoisted to coro.begin so a loop of element NBAs does not
    // grow the stack). Layout: [16]mm_val [16]mm_mask [8]z_val [8]z_mask.
    llvm::BasicBlock*   coro_cleanup_bb_ = nullptr;
    llvm::BasicBlock*   coro_final_bb_   = nullptr;
    std::optional<bool> design_has_finish_;
    // Per-subroutine may-finish closure; see compute_may_finish.
    std::vector<uint8_t> may_finish_;
    llvm::BasicBlock*   coro_ret_bb_     = nullptr;
    // The current body's scheduled flag: the wake word of its slot in clotho.wake
    // for a process, or a frame-resident alloca for a task.
    llvm::Value*        sched_ptr_       = nullptr;
    // Whether the body currently lowering is subscribed statically (subscribed_statically).
    // emit_arm_wake_word asserts it is not: its entry would wake the body at the park.
    bool                static_sub_body_ = false;
    // The body's runtime home-region slot (home_ptr), an i8 alloca spilled into
    // the coroutine frame. Null unless body_home_is_runtime_ -- almost every body
    // folds its home at lowering time instead.
    llvm::Value*        home_ptr_        = nullptr;
    // The gated `home` ramp parameter of the SUBROUTINE body currently lowering:
    // the calling thread's home region (LRM 24.3.1). Null in a process body, which
    // is a thread root and has no caller, and in a design with no shared body.
    llvm::Value* home_arg_ = nullptr;
    // Whether the body currently lowering must read its home from the running
    // thread rather than fold it: it is SHARED between reactive-home and ordinary
    // callers (LRM 24.3.1 / 24.5), or it executes an `expect`, whose resume moves
    // the thread into the Reactive region for good (LRM 16.17 + 24.3.1). Such a
    // body goes through home_ptr_ at every park instead of folding a constant.
    bool                body_home_is_runtime_ = false;
    // The instance whose record the function being lowered reads its own
    // instance's storage, shadow, dump-var index, wait-bucket bases and NBA
    // block ids through (def_relative_for): the single-scope group lowering,
    // or the instance of the member of a group spanning instances. no_anchor
    // addresses everything absolutely (functions, tasks, commit code, startup).
    // own_ctx_ is the record itself when the body takes it as a parameter (a
    // member); null reads the instance's record global. own_ordinal_ is the
    // def-local ordinal of the function's (front) process: its flag's index
    // among the record's flags (materialize_group_ctx) and its block-id field
    // in the record (block_register).
    uint32_t     own_anchor_  = SignalSlot::no_anchor;
    llvm::Value* own_ctx_     = nullptr;
    uint32_t     own_ordinal_ = 0;
    // First NBA block id of the function currently lowering (-1 until a block
    // opens); block_register keys its ctx-relative ids off it.
    int64_t group_first_block_ = -1;
    // The ordinal in its unit of the subroutine being lowered, whose first NBA block
    // id is the record field at Anchor::ctx_subblk_base + it.
    uint32_t cur_sub_ordinal_ = 0;
    // (anchor, ctx field, first block id) triples main stores at startup.
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> ctx_blk_fills_;
    // The shared timer callback (pushes a woken handle onto the active queue) and
    // the active/inactive queue globals, all built once per module. The inactive
    // queue holds processes parked on a zero delay (#0): drained into active at
    // the same instant, after active settles but before NBA.
    llvm::Function*                     enqueue_fn_        = nullptr;
    // JIT-local forwarders for the two native wheel-expiry callbacks; see
    // native_cb_trampoline.
    llvm::Function*                     intra_cb_tramp_    = nullptr;
    llvm::Function*                     inertial_cb_tramp_ = nullptr;
    llvm::GlobalVariable*               active_gv_         = nullptr;
    llvm::GlobalVariable*               active_head_gv_    = nullptr;
    llvm::GlobalVariable*               active_tail_gv_    = nullptr;
    llvm::GlobalVariable*               osc_count_gv_      = nullptr;
    // Set by the active drain around a thunk call: only then may a thunk's return
    // pop the active queue (emit_thunk_return); other callers see it clear.
    llvm::GlobalVariable*               active_chain_gv_   = nullptr;
    llvm::Function*                     active_next_fn_    = nullptr;
    llvm::GlobalVariable*               inactive_gv_       = nullptr;
    llvm::GlobalVariable*               inactive_top_gv_   = nullptr;
    // The reactive region set (LRM 4.4.2.6 / 4.4.2.7), duals of the two above:
    // the reactive ring holds action-block handles a ReactivePend queued from the
    // Observed region, the re-inactive batch holds reactive code parked on a #0.
    // Both reuse queue_arr_ty_ and active_mask_. Null unless the design has
    // reactive code (design_uses_reactive_).
    llvm::GlobalVariable*               reactive_gv_       = nullptr;
    llvm::GlobalVariable*               reactive_head_gv_  = nullptr;
    llvm::GlobalVariable*               reactive_tail_gv_  = nullptr;
    llvm::GlobalVariable*               re_inactive_gv_    = nullptr;
    llvm::GlobalVariable*               re_inactive_top_gv_ = nullptr;
    // The reactive CONTINUOUS ring, the same shape as the reactive ring: where the
    // reactive-home continuous processes wait, drained before it. Null unless
    // design_uses_reactive_cont_.
    llvm::GlobalVariable*               reactive_cont_gv_      = nullptr;
    llvm::GlobalVariable*               reactive_cont_head_gv_ = nullptr;
    llvm::GlobalVariable*               reactive_cont_tail_gv_ = nullptr;
    llvm::GlobalVariable*               pend_record_gv_     = nullptr;
    // Per-`expect` waiter queues (LRM 16.17), keyed by flat monitor index and
    // created on demand by expect_queue: `{ i32 count, [cap x ptr] parked handles }`,
    // one root global each. Same shape as the inactive batch -- push at the top,
    // drain the whole thing -- because an expect's cohort is drained in one go and
    // never partially. A unit's code never names one: the instance's record holds
    // the address of each queue of its own (Anchor::ctx_expect_base), the handles
    // start 8 bytes in (expect_handles_offset), and `cap` is no number the code
    // holds.
    //
    // Sized like the rings, and the same bound justifies it exactly: a process can
    // be parked on at most one `expect` at a time, so one slot per process is
    // enough for every waiter one monitor can hold.
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> expect_queue_;
    llvm::ArrayType*                    queue_arr_ty_      = nullptr;
    uint32_t                            active_mask_       = 0;
    llvm::GlobalVariable*               ring_mask_gv_      = nullptr; // active_mask_ as a constant global
    // Memoized design_forks(); only a forking design pays the ring-overflow check.
    std::optional<bool>                 design_forks_;
    // Process indices in static-subscription order (compute_subscription_order).
    std::vector<uint32_t>               sub_order_;
    // Blocking-write wake graph (writer -> statically-subscribed reader) and
    // per-process membership in a nontrivial SCC (a multi-process
    // combinational loop), both retained by compute_subscription_order for
    // the comb-fusion pass in compute_fusion_groups.
    std::vector<std::vector<uint32_t>>  wake_adj_;
    std::vector<uint8_t>                scc_nontrivial_;
    // Sizes of the groups the comb-fusion pass formed (measurement only, for
    // the `--stat=comb-fuse` probe).
    std::vector<uint32_t>               comb_group_sizes_;
    // Gated comb members (trig_bit_) and members left out of their comb group for
    // want of a trigger bit, counted per unit (measurement only, `--stat=comb-fuse`).
    uint32_t comb_gated_   = 0;
    uint32_t comb_evicted_ = 0;
    // Fusion groups (compute_fusion_groups): each is ONE function lowered from a
    // unit's code, never mixing instances. groups_[g] lists the member process
    // indices in the unit's order; group_of_ maps a process to its group;
    // group_events_[g] is the (signal, edge) set the group waits on (canonical
    // deduped for fused groups, the member's raw list for singletons).
    std::vector<std::vector<uint32_t>>  groups_;
    std::vector<uint32_t>               group_of_;
    std::vector<std::vector<WaitEvent>> group_events_;
    // Per-group: lower as a plain per-activation thunk (config_.thunk && the
    // group is suspension-free), not a coroutine. Drives lower_group's emission
    // and the seed/drain dispatch, kept as one table so all three agree.
    std::vector<bool>                   thunk_group_;
    // Per-group: formed by comb fusion (members of different sensitivities
    // ordered for each other). Such a group is always a schedule group of its
    // own, never one of several rows (build_sched_groups).
    std::vector<bool>                   group_comb_;
    // Per process: the wake-word bit (1..kTriggerBits) of a gated comb-group
    // member, 0 for any other process. A member is gated when its body may store
    // one signal more than once in a run, so a run its own trigger did not ask for
    // could make a change that reverts, which is an event (LRM 4.3, 9.4.2); it runs
    // only when one of its signals changed (docs/design/comb-fusion.md, "Gated
    // members").
    std::vector<uint32_t> trig_bit_;
    // Some comb member of the design is gated: only then do static list entries
    // carry trigger bits, so a design without one pays nothing for them.
    bool triggers_ = false;
    // While a comb group with gated members lowers: its trigger word, loaded at the
    // activation's start, and per signal a gated member reads from an earlier member,
    // an i1 slot that a changing store of the signal sets (service_after_write).
    llvm::Value*                               group_trig_ = nullptr;
    std::unordered_map<uint32_t, llvm::Value*> chg_track_;
    // Per signal, 1 when the net is local to its comb group (classify_local_nets),
    // so the group keeps it in an alloca instead of instance state; while a group
    // lowers, that alloca for each local net it writes (storage_ptr).
    std::vector<uint8_t>                       local_net_;
    std::unordered_map<uint32_t, llvm::Value*> local_alloca_;
    // Schedule groups (build_sched_groups): what the seed loop creates one handle
    // for and subscribes once. A coroutine group is its own; the thunk groups
    // that wait on the same events are the rows of one, which runs them in rank
    // order behind one scheduled flag (emit_sched_entries). `front` is the
    // first process of its first row: the one whose flag it owns.
    struct SchedGroup {
        std::vector<uint32_t>  rows;
        std::vector<WaitEvent> events;
        uint32_t               front = 0;
        bool                   thunk = false;
    };
    std::vector<SchedGroup>             sched_;
    std::vector<uint32_t>               sched_of_;
    // Per-signal wait queues, indexed by Signal handle and then by edge
    // (`[signal][static_cast<uint32_t>(edge)]`: 0=pos, 1=neg, 2=any). Splitting by
    // edge hoists the edge check out of the scan into one branch per list.
    //
    // Static: the persistent subscriptions of every (signal, edge) are one list of
    // clotho.wait.static, a constant table of sta_word_ty: `[count, entry...]`, each
    // entry a subscriber's wake slot index and, in the high half of an i64 entry,
    // the trigger bits it sets in the slot's word (trigger_mask), in subscription
    // order. `sta_list_` is the index of the list's header, 0 (the empty list at
    // the table's start) where the signal has no static subscriber of that edge.
    // `sta_table_` is the table being filled.
    //
    // Dynamic (.dyn): one-shot waiters, `{ handle, flag }` entries with a
    // `wait_dyn_len_gv_` live count, null where there are none. Where a writer
    // finds either is the signal's port (PortLayout). Built in build_wait_queues;
    // serviced by service_static_queue / service_dynamic_queue.
    std::vector<std::array<uint32_t, 3>>               sta_list_;
    std::vector<uint64_t>                              sta_table_;
    llvm::GlobalVariable*                              sta_table_gv_ = nullptr;
    // Next free entry per (signal, edge) list, handed out by the seed's
    // subscriptions (plan_static_subscribe).
    std::vector<std::array<uint32_t, 3>>               sta_next_;
    // Whether a writer of the signal scans a static list of that edge: some
    // instance of the signal's definition has one. The code a writer emits must
    // not depend on which twin it runs for, nor a virtual interface's write on
    // which instance its representative is, so a twin with no subscriber scans its
    // empty list (index 0).
    std::vector<std::array<bool, 3>>                   sta_has_;

    std::vector<std::array<llvm::GlobalVariable*, 3>>  wait_dyn_gv_;
    std::vector<std::array<llvm::ArrayType*, 3>>       wait_dyn_ty_;
    std::vector<std::array<llvm::GlobalVariable*, 3>>  wait_dyn_len_gv_;
    // The object a null event handle resolves to (clotho.event_null), so that a
    // wait on or a `.triggered` of a null handle needs no branch. Built in
    // build_wait_queues.
    llvm::GlobalVariable*                              event_null_gv_ = nullptr;
    // Contiguous nodes for persistent (`always @(e)`) event waiters
    // (clotho.event_nodes), one per static subscription, plus the next free index.
    // Null when the design has no persistent event waiter.
    llvm::GlobalVariable*                              event_nodes_gv_ = nullptr;
    llvm::ArrayType*                                   event_nodes_arr_ty_ = nullptr;
    uint32_t                                           event_node_next_ = 0;
    // True when the design contains any `->> e`, so the NBA region emits the
    // pending-chain test and drain. The chain itself is a runtime list threaded
    // through the event objects (clotho.event_pend_head), because a handle-reached
    // event cannot be enumerated at compile time.
    bool                                               design_uses_nb_events_ = false;
    // True when the design contains any `->> @(x) e`, so a signal wake also drains
    // the detached-subscription list for its (signal, edge).
    bool                                               design_uses_detached_events_ = false;
    // True when some `x <= @e v` or `->> @(e) f` names a declared event as its
    // control. An event wakes through its object, not a signal edge, so every event
    // fire then also counts down the records registered on that object's trigger id.
    bool design_uses_event_triggers_ = false;
    // True when some `x <= @e v` names a declared event, so an event fire also starts a
    // release moment (rt_intra_moment) for the records it matures. A design with only
    // `->> @(e) f` emits none.
    bool design_uses_intra_event_objs_ = false;
    // Head of the NBA pending chain (clotho.event_pend_head).
    llvm::GlobalVariable*                              event_pend_head_gv_ = nullptr;
    // The handles of the design-wide change notifiers (clotho.chg_shared), indexed
    // by ir::ChangeNotify::shared; null in a design that has none. Each is the
    // object of a hidden event signal (SignalInfo::shared_notify), copied here once
    // the signal has it, so that the code of any unit can fire it without a way to
    // the signal.
    llvm::GlobalVariable* chg_shared_gv_ = nullptr;
    llvm::ArrayType*      chg_shared_ty_ = nullptr;
    // The design's single detached `->> #d e` on-expiry thunk (clotho.ev_delay).
    // One rather than one-per-event: the timer node carries the handle.
    llvm::Function*                                    event_delay_thunk_ = nullptr;
    // Per-process wake placement (build_sched_flags): owning anchor (~0 = none),
    // dense def-local ordinal within that owner (or among the processes of no
    // instance), and the index of the process's wake slot in clotho.wake.
    std::vector<uint32_t>               proc_sched_anchor_;
    std::vector<uint32_t>               proc_sched_ord_;
    std::vector<uint32_t>               wake_slot_;
    // The wake slots of every process (clotho.wake), indexed by wake slot.
    llvm::GlobalVariable*               wake_gv_      = nullptr;
    uint32_t                            n_wake_       = 0;
    // `clotho.run_once(table, count, wheel)` (run_once_fn), and the table of each
    // activation emit_run_once has built, with its row count: the Preponed table is
    // walked from two sites and built once.
    llvm::Function* run_once_fn_ = nullptr;
    std::map<Activation, std::pair<llvm::GlobalVariable*, uint32_t>> run_tables_;

    // Nonblocking-assignment update state, built in build_nba_state(). A StoreNb
    // stages its RHS into the target's shadow and registers its block; the NBA region
    // commits the shadows into live state and services wait queues through the
    // block's commit function.
    uint32_t                n_nba_  = 0; // distinct NBA-target signals
    // Unpacked-array signals that are nonblocking-assignment targets. Their
    // per-element writes go through the runtime deferred queue (rt_nba_arr_*)
    // rather than the per-signal shadow; after a commit, each is woken if any
    // queued write touched it.
    std::vector<Signal>     array_nba_sigs_;
    // Aggregate signals with a nonblocking write reaching a leaf through a
    // runtime array index. Each such write defers a (dest-slot-pointer, nbytes,
    // payload) record into a per-aggregate runtime buffer (indexed after the
    // array buffers), replayed by memcpy in the NBA region; the signal is then
    // woken (Any-edge) if any record touched it.
    std::vector<Signal>     agg_nba_sigs_;
    // Queue signals that are a whole nonblocking-assignment target (`q <= rhs`).
    // Each `q <= rhs` deep-copies the RHS into a staged rt_queue in a per-queue
    // runtime buffer (indexed after the array + aggregate buffers) in the Active
    // region; the NBA region moves that buffer into the live handle and wakes the
    // signal (Any-edge). See docs/design/queue-nba-and-nonpod.md.
    std::vector<Signal>     handle_nba_sigs_;
    // Container type of each handle_nba_sigs_ entry, parallel to it. Recorded from
    // the op rather than re-derived from the signal; see the registration comment.
    std::vector<Ref>        handle_nba_types_;
    // Signals taking a whole-string nonblocking assignment (`s <= t`). Their records
    // are the fourth range of the shared rt_nba_arr_* index space; a string needs
    // its own because the staged value is an OWNED 32-byte handle, not a plane word
    // and not a container handle (the record's move is rt_string_move).
    std::vector<Signal> string_nba_sigs_;

    // Whole-scalar targets of a nonblocking intra-assignment delay (`x <= #d y`,
    // StoreNbDelay). Each gets a dense id; a per-target record (rt_intra_*) holds
    // the sampled value on the wheel until `now + d`, then the NBA region commits
    // it (emit_intra_commit). See docs/design/intra-assignment-timing.md.
    std::vector<Signal>     intra_nba_sigs_;

    // The subset of intra_nba_sigs_ that are inertial continuous-assignment delay
    // targets (`assign #d x = y`, StoreInertialDelay). Unlike a procedural `<= #d`
    // (a nonblocking assign that commits in the NBA region), a continuous assign
    // updates its net in the active region — visible to same-instant processes — so
    // these commit in a pre-active phase after the wheel tick (emit_active_run),
    // ahead of the active drain. See LRM 10.3.3 (docs/LRM_NOTES.md, note 9).
    std::vector<Signal>     inertial_sigs_;

    // Per (signal, edge): the dense trigger id if that signal+edge fires a
    // nonblocking `<= @e` deferred store (StoreNbEvent), else -1. A trigger
    // signal's edges must be watched (signal_has_waiters) even with no coroutine
    // waiter, so both wake paths (blocking store, NBA commit) fire its records.
    // Indexed [signal][edge]; empty when the design has no `<= @e`.
    std::vector<std::array<int32_t, 3>> trigger_id_;
    uint32_t                            n_triggers_ = 0;
    // Per (signal, edge): some `<= @(...)` control lists it, so a change that satisfies
    // it starts a release moment (emit_release_moment). Unlike trigger_id_, a detached
    // `->> @(x) e` subscription does not set it.
    std::vector<std::array<bool, 3>> intra_trigger_edge_;

    // Block-commit NBA state. A whole-signal scalar NBA stages its shadow as before,
    // then registers its enclosing straight-line segment ("block") once per instant
    // via nba_block_enqueue_fn_ onto the threaded chain of descriptors (root's
    // clotho.nba_blocks, by block id; nba_desc_ty). The NBA region calls the chain head's
    // commit function; each block's commit function, in the writer's unit, copies that
    // block's shadows -> live in the writer's instance (the record its descriptor
    // holds), services their waiters, then musttail-calls the next pending block.
    // Segments are keyed on cur_seg_epoch_ so back-to-back fused members coalesce into
    // one block.
    // One NBA target the block writes, with the commit mask: `dynamic` means the mask
    // is a runtime dirty field (sh_mask_field); otherwise `mask` is the compile-time
    // union of the block's static writes to the signal (all-ones for a whole target).
    // A target a force or procedural `assign` can own (StoreNbGated) names its
    // state signals, and the commit skips it while either is nonzero (LRM 10.6.2).
    struct BlockSig {
        Signal      sig;
        llvm::APInt mask;
        bool        dynamic = false;
        NbaHold     hold;
    };
    struct BlockCommit {
        std::vector<BlockSig> sigs;                           // targets, in first-store order
        llvm::Function*       fn     = nullptr;               // commit, void(descriptor)
        uint32_t              anchor = SignalSlot::no_anchor; // the writer's instance
    };
    std::vector<BlockCommit>                    block_commits_;
    // The hold of the StoreNbGated being staged (lower_store_nb -> block_register);
    // none for a plain StoreNb.
    NbaHold nba_hold_;
    // The hold of each member a virtual interface writes whose writes are gated: its
    // record replay (emit_array_commit) drops a record while the instance the record
    // landed in is forced or assigned. Every writer of one member names the same
    // state (nba_classify_ir checks).
    ankerl::unordered_dense::map<uint32_t, NbaHold> arr_hold_;

    // A group lowered once for sharing (Backend::run): the function the first
    // instance of its unit whose imports are alike lowered for it, and what that
    // lowering registered, which every other instance repeats for its own
    // signals (shared_blocks, and the fills of the record's block fields).
    struct SharedGroup {
        uint32_t        g;                  // the group, of the instance that lowered it
        llvm::Function* fn;
        uint32_t        block_lo, block_hi; // the NBA blocks it registered
        size_t          fill_lo, fill_hi;   // its record fills of their first ids
        std::string     text;               // canonical_text(fn), set by the first check
    };

    // The NBA blocks an instance registers when it runs the code `rep` lowered:
    // the same blocks, of its own signals.
    std::vector<BlockCommit> shared_blocks(const SharedGroup& rep, uint32_t anchor) const;

    // The record fills of the first ids of those blocks, for an instance whose
    // blocks start at id `base`.
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> shared_fills(const SharedGroup& rep, uint32_t anchor,
                                                                       uint32_t base) const;

    // `SimulationConfig::verify_shared_code`: lower group `g` for its own
    // instance, as it would have been without sharing, and check it is the code
    // `rep` shares with it, including the blocks and record fills it registers.
    // Throws a BackendError naming the difference. Leaves the backend as it
    // found it.
    void verify_shared_group(uint32_t g, SharedGroup& rep);

    // The last global and function root's module held when a verifying lowering began
    // (both lists only grow at the end), and the names of what follows them after: the
    // check lowers into scratch modules, so a global or function it makes in root (a
    // queue, a table made on first use) is a side effect only the check has, and root
    // would differ with the check on and off. Empty when there is none.
    struct RootMark {
        const llvm::GlobalVariable* last_global;
        const llvm::Function*       last_function;
    };
    RootMark    root_mark() const;
    std::string root_added_since(const RootMark& mark) const;

    // What lowering group `g` for its own instance gives: the function, in a
    // scratch module, why it could not have been shared, and what it registered
    // (`lower_for_own_instance` takes that back out of the backend).
    struct OwnLowering {
        llvm::Function*                                       fn    = nullptr;
        const char*                                           taint = nullptr;
        std::string                                           root_added;
        std::vector<BlockCommit>                              blocks;
        std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> fills;
    };
    OwnLowering lower_for_own_instance(uint32_t g);

    // How `own`, the lowering of group `g`, differs from what the instance runs
    // when it shares `rep`; empty when it does not.
    std::string shared_code_differs(uint32_t g, SharedGroup& rep, const OwnLowering& own);

    // A subroutine lowered for sharing (lower_subroutines): the first of its
    // family, whose function the rest of the family are.
    struct SharedSubroutine {
        uint32_t        f;     // the function, of the instance that lowered it
        llvm::Function* fn;
        const char*     taint; // why it cannot be shared, or null when it can
        std::string     text;  // CodeText of fn, set by the first check
        // The NBA blocks it registered and the record fills of their first ids (the
        // function of every other instance repeats them for its own signals).
        uint32_t block_lo = 0, block_hi = 0;
        size_t   fill_lo = 0, fill_hi = 0;
    };

    // shared_blocks / shared_fills for the blocks lowered in anchor `rep_anchor`, ids
    // `block_lo`..`block_hi` and fills `fill_lo`..`fill_hi`.
    std::vector<BlockCommit> shared_blocks_of(uint32_t rep_anchor, uint32_t block_lo, uint32_t block_hi,
                                              uint32_t anchor) const;
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> shared_fills_of(uint32_t block_lo, size_t fill_lo,
                                                                          size_t fill_hi, uint32_t anchor,
                                                                          uint32_t base) const;
    // What an instance that runs the function `rep` lowered registers for its own
    // signals: its blocks and the record fills of their first ids.
    void adopt_shared_blocks(const SharedSubroutine& rep, uint32_t anchor);
    // The block/fill range a lowering from `block_lo` / `fill_lo` on registered.
    void note_blocks(SharedSubroutine& s, uint32_t block_lo, size_t fill_lo) const;
    std::map<std::vector<uint64_t>, SharedSubroutine> subroutine_families_;
    // Cycles of subroutines shared as one family: the key of the cycle (its members'
    // keys in the unit's order) to its members, in that order.
    std::map<std::vector<uint64_t>, std::vector<SharedSubroutine>> cycle_families_;

    // `SimulationConfig::verify_shared_code`: lower subroutine `f` for its own
    // instance, as it would have been without sharing, into a scratch module,
    // and check it is the code `rep` shares with it. Throws a BackendError
    // naming the difference. Leaves the backend as it found it.
    void verify_shared_subroutine(uint32_t f, SharedSubroutine& rep);

    // The scratch modules the verification lowers into, kept until run() ends:
    // lowering caches instructions of the functions it builds (event_wait_node,
    // gc_mutator_cur), which a deleted function would leave dangling. While a
    // group is lowered into one, `sym` does not promote what it names to
    // external linkage, so the real modules are untouched.
    std::vector<std::unique_ptr<llvm::Module>> verify_modules_;
    std::vector<std::unique_ptr<ModuleEnv>>    verify_envs_;
    bool                                       verifying_       = false;
    uint64_t                                   verified_groups_ = 0;
    std::chrono::nanoseconds                   verify_time_{};
    uint64_t                                   verified_subroutines_ = 0;
    std::chrono::nanoseconds                   verify_subroutine_time_{};

    // Source-IR straight-line segment counter, bumped at every structured-region
    // boundary (lower_region entry/exit) and in-region suspend (Delay / Wait /
    // TaskCall). NBAs sharing an epoch are unconditionally co-executed with no
    // suspend between, so they commit together safely; a block never spans a
    // conditional body or a suspend. Keyed on the epoch, NOT the LLVM basic block,
    // because 4-state RHS arithmetic splits the LLVM block mid-statement.
    uint32_t                cur_seg_epoch_   = 0;
    int64_t                 cur_block_epoch_ = -1;  // epoch cur_block_id_ was opened at (-1: none)
    uint32_t                cur_block_id_    = 0;
    llvm::Function*         nba_block_enqueue_fn_ = nullptr;    // void(i32 id), body emitted post-lowering
    // Root's table of block descriptors by block id (nba_desc_ty). Threaded-dispatch
    // state: the intrusive chain of pending blocks runs through the descriptors' `next`
    // fields, `null` = chain end, sentinel 1 (block_not_queued) = not enqueued (also the
    // dedup marker). block_head points at the first pending block's descriptor.
    llvm::GlobalVariable*   nba_blocks_gv_        = nullptr;    // [n_block x descriptor]
    llvm::ArrayType*        nba_blocks_ty_        = nullptr;
    llvm::GlobalVariable*   block_head_gv_        = nullptr;    // ptr: first pending block's descriptor

    std::vector<Plane>                 values_;
    std::vector<std::optional<Guarded>> lvals_;
    // The type of every instruction of the current body (ir/Typing.h), computed
    // when the body starts lowering.
    std::vector<ValueType> types_;
    // rt_string handle pointers of string-valued instructions, parallel to
    // values_ (a string never flows as a Plane).
    std::vector<llvm::Value*> str_vals_;
    // The current body's string rvalue temporaries, deinit'd at its exits.
    std::vector<llvm::Value*> str_temp_list_;
    // Open str_chg_snapshot brackets. Consulted only by lv_string_ptr's `Write`
    // check, and only for a property some `@` / `wait` names, so it is the
    // completeness device HandleUse::Mutate is for containers: a string write site
    // that forgets its bracket fails the build instead of parking a waiter forever.
    uint32_t str_chg_open_ = 0;
    // Memoized `%clotho.string` handle slot type.
    llvm::StructType* str_slot_ty_ = nullptr;
    // Memoized class object-body StructType per Kind::Class Ref (see class_body_ty).
    ankerl::unordered_dense::map<uint32_t, llvm::StructType*> class_body_ty_;
    // Memoized unpacked-struct storage mirror per field-type list (see agg_storage_ty).
    std::map<std::vector<llvm::Type*>, llvm::StructType*> agg_struct_tys_;
    // Memoized reaches_class_handle() per type Ref. Design-wide, not per module: the
    // answer depends only on the intern pool.
    ankerl::unordered_dense::map<uint32_t, bool> reaches_class_handle_;
    // Memoized `%clotho.dynarr` handle slot type ({ ptr data, i64 len }).
    llvm::StructType* dynarr_slot_ty_ = nullptr;
    // Result-handle temporaries for dynamic-array / queue-returning calls in the
    // current body: alloca'd empty in the prologue, passed as the callee's trailing
    // out-param, and freed (by handle type) at every body exit.
    std::vector<std::pair<llvm::Value*, Ref>> dynarr_temp_list_;
    // Per-call-instruction result handle (null for non-dynarr-returning calls),
    // parallel to str_vals_ and snapshotted per fused member the same way — the
    // coroutine body lowering resets lvals_ via select_member, so the mapping
    // cannot live there.
    std::vector<llvm::Value*> dynarr_ret_;
    // Owning result buffers for aggregate-element queue pops in the current body,
    // with the element type each holds: released at every body exit
    // (build_agg_elem_temps).
    std::vector<std::pair<llvm::Value*, Ref>> agg_elem_temp_list_;
    // Per-pop-instruction result buffer (null for a non-aggregate element), snapshot
    // per fused member exactly like dynarr_ret_.
    std::vector<llvm::Value*> agg_elem_ret_;
    // Memoized rt_elem_leaf mirror type ({ i64 offset, ptr ops }).
    llvm::StructType* elem_leaf_ty_ = nullptr;
    // Memoized `%clotho.queue` handle slot type ({ ptr base, i64 head, len, cap }).
    llvm::StructType* queue_slot_ty_ = nullptr;
    // Memoized `%clotho.assoc` handle slot type ({ ptr impl }).
    llvm::StructType* assoc_slot_ty_ = nullptr;
    llvm::StructType* elem_ops_ty_ = nullptr;
    // Memoized rt_gc_* ABI mirrors (src/runtime/Gc.h); null until first asked for.
    llvm::StructType* gc_map_ty_     = nullptr;
    llvm::StructType* gc_roots_ty_   = nullptr;
    llvm::StructType* gc_frame_ty_   = nullptr;
    // The coverage model's four record types plus its config (Coverage.h).
    llvm::StructType* cover_range_ty_  = nullptr;
    llvm::StructType* cover_bin_ty_    = nullptr;
    llvm::StructType* cover_point_ty_  = nullptr;
    llvm::StructType* cover_type_ty_   = nullptr;
    llvm::StructType* cover_config_ty_ = nullptr;
    // rt_gc_container (Gc.h), the container-root ABI.
    llvm::StructType* gc_container_ty_ = nullptr;
    llvm::StructType* gc_config_ty_  = nullptr;
    llvm::StructType* gc_mutator_ty_ = nullptr;
};

} // namespace clotho::ir::backend
