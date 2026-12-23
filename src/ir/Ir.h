#pragma once

// Process IR — models a single SystemVerilog process or process-like construct
// (always block, function, task). Frozen and immutable once built.
//
// Control flow is structured: there are no basic blocks. Region-bearing
// instructions (e.g. cond) hold nested instruction sequences as index ranges in
// the extra side-table. The top-level body is the IR's root region. All
// instructions live in one flat columnar store; the region tree gives ordering.
//
// Design:
//   * Index handles, not pointers. Every cross-reference is a 4-byte
//     strongly-typed enum index, so the stores stay relocatable and compact.
//   * Structure-of-arrays instruction store. The instruction is split into
//     parallel tag / payload / source-location columns (held directly by Ir)
//     so a pass that only reads tags never pulls payloads into cache.
//   * Compact untagged payload union (<=8 bytes). The discriminant lives in
//     the separate tag column and selects the active member via payload_kind().
//   * Flat u32 "extra" side-table for variable-length / overflow operands and
//     region bodies. Structs whose every field is a 4-byte handle are overlaid
//     onto the buffer with std::bit_cast.
//
// `Ir` is the immutable, finished product. `Builder` (Builder.h) owns the
// growable build-time state and hands back an `Ir` from finish().

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include "Array.h"
#include "InternPool.h"

namespace clotho::ir {

// SSA-style handle to an instruction's result / the instruction itself.
enum class Index : uint32_t {};
// No instruction: the initial value of a handle assigned only on some paths, so
// a use on a path that never assigned it indexes out of range instead of reading
// instruction 0.
inline constexpr Index kNoIndex = static_cast<Index>(~uint32_t{ 0 });
// Offset into the flat u32 extra side-table.
enum class ExtraIndex : uint32_t {};
// Opaque, frontend-defined per-instruction source location (no reserved values).
// A point, not an extent: the instruction column is one of the hottest arrays in
// the compiler, so it stays 8 bytes per instruction. Constructs a report or an
// editor points AT carry a SourceSpan instead (see below).
enum class SourceLoc : uint64_t {};

// Source extent of one construct: [start, end], both inclusive-of-the-token-start
// in the frontend's encoding. `end == start` means only a point is known — a
// compiler-synthesized construct, or a diagnostic reported at a bare location.
//
// Deliberately NOT stored per instruction. It is attached to the construct-level
// entities that span-based tooling actually addresses (a process, a function, a
// diagnostic), where the count is thousands rather than millions and 16 bytes is
// free. Signals get a bare SourceLoc instead: there can be a million of them and
// "go to declaration" only needs a point.
struct SourceSpan {
    SourceLoc start{ 0 };
    SourceLoc end{ 0 };

    // True when the span carries any location at all. SourceLoc{0} is the
    // frontend's "no location" value (buffer id 0 is slang's invalid buffer).
    [[nodiscard]] bool valid() const {
        return start != SourceLoc{ 0 };
    }

    bool operator==(const SourceSpan&) const = default;
};

// What a resolver can say about a source construct: enough to print a location,
// and enough to draw the snippet-and-underline block under it.
struct SourceText {
    // "<file>:<line>:<col>", or "<unknown>" when the location cannot be
    // resolved.
    std::string where;
    // The source line the construct starts on, verbatim and without its
    // newline. Empty when unavailable, which callers must tolerate.
    std::string line;
    // 1-based line and column of the construct's first character; 0 when
    // unknown.
    uint32_t line_no = 0;
    uint32_t column  = 0;
    // 1-based column one past the construct's last character, so the underline
    // spans [column, end_column). Equals `column` when no extent was recorded
    // or the construct runs onto another line — draw a single caret then.
    uint32_t end_column = 0;
};

// Optional hook turning a source extent into the above. The span's `end` is
// SourceLoc{0} for a construct recorded as a bare point.
//
// The IR core cannot decode a SourceLoc itself: the (buffer, offset) mapping
// lives in the slang-aware frontend, and keeping this library free of slang is
// the point of the clotho_ir_core / clotho split. So a caller that wants
// located output passes a resolver (in practice one built over
// `SourceContext`). Default-constructed means "no locations available", which
// is what tests want -- golden IR text must not depend on file paths.
using LocResolver = std::function<SourceText(SourceSpan)>;

// Opaque handle to a module signal (net / variable / port). Resolved by the
// enclosing module; the process IR never interprets it.
enum class Signal : uint32_t {};
// Handle to a function in the enclosing module's function table; the callee of a
// `call`. Resolved by the module, like Signal.
enum class FunctionId : uint32_t {};

// Which real math system function a `real_math` invokes (LRM §20.8.2, Table
// 20-4). Each takes real operands and returns a real; the LRM requires each to
// match the equivalent C standard math library function. Pow / Atan2 / Hypot
// take two operands, all others one. Kept in lockstep with the backend
// dispatch in BodyEmitter::lower_real_math_unary and lower_real_math_binary.
enum class RealMathOp : uint32_t {
    // $ln(x) -> C log(x).
    Ln,
    Log10,
    Exp,
    Sqrt,
    // $pow(x, y) -> C pow; also the lowering of the real ** operator (LRM
    // 11.4.3 leaves 0**negative and negative**non-integral unspecified — C pow
    // behavior is used).
    Pow,
    Floor,
    Ceil,
    Sin,
    Cos,
    Tan,
    Asin,
    Acos,
    Atan,
    // $atan2(y, x).
    Atan2,
    Hypot,
    Sinh,
    Cosh,
    Tanh,
    Asinh,
    Acosh,
    Atanh,
};

// Which probabilistic distribution function a `dist_call` selects (LRM
// §20.15.2). Kept in lockstep with the rt_dist_* runtime entries and the
// backend dispatch. Uniform doubles as the seeded $random(seed) form
// (§20.15.1), which is rtl_dist_uniform over the full int32 span.
enum class DistOp : uint32_t {
    Uniform,
    Normal,
    Exponential,
    Poisson,
    ChiSquare,
    StudentT,
    Erlang,
};

// A struct may be overlaid on the extra buffer iff it is trivially copyable, a
// whole number of u32 words wide, and padding-free (every field a 4-byte
// handle/enum — flags are u32, never bool). Padding would bit_cast
// indeterminate bytes into the extra buffer, making the IR bytes
// non-deterministic across identical runs (a hazard for hashing and future
// serialization); has_unique_object_representations rejects it at compile time.
template<class T>
concept ExtraPayload =
  std::is_trivially_copyable_v<T> && (sizeof(T) % sizeof(uint32_t) == 0) && std::has_unique_object_representations_v<T>;

// Half-open range [start, end) of u32 words in the extra buffer. Doubles as a
// region: a run of instruction indices in nested-execution order.
struct ExtraSlice {
    // First word covered by the slice.
    ExtraIndex start;
    // One past the last word covered by the slice.
    ExtraIndex end;
};

// Decode a record written to an extra side-table by Builder::add_extra. Shared by
// every reader of the table: a finished `Ir`, a `Builder` still growing one, and
// the `IrView` that value typing reads either through.
template<ExtraPayload T>
T decode_extra(std::span<const uint32_t> extra, ExtraIndex at) {
    constexpr size_t        n    = sizeof(T) / sizeof(uint32_t);
    const auto              base = static_cast<uint32_t>(at);
    std::array<uint32_t, n> words{};
    for (size_t i = 0; i < n; ++i) {
        words[i] = extra[base + i];
    }

    return std::bit_cast<T>(words);
}

// A slice of the extra table reinterpreted as a run of instruction indices.
//
// NOTE: viewing u32 extra words as enum-class handles (here and in
// wait_edges) is formally an aliasing violation — an enum is not
// aliasing-compatible with its underlying type ([basic.lval]). Accepted
// deliberately: the representation is identical, every compiler this
// builds on reads it as intended, and the alternative (per-element
// copies) costs the zero-copy view this layout exists for.
inline std::span<const Index> decode_slice(std::span<const uint32_t> extra, ExtraSlice s) {
    const auto a = static_cast<uint32_t>(s.start);
    const auto b = static_cast<uint32_t>(s.end);

    return { reinterpret_cast<const Index*>(extra.data() + a), b - a };
}

// Extra payload for `strength_res`: the driver slot values and a parallel run
// of packed per-driver (strength0<<8 | strength1) constants (one u32 word per
// driver, low 16 bits used). `values` are the SSA operands; `strengths` are
// compile-time constants read directly by the backend fold.
struct StrengthResInfo {
    // The driver slot values, in driver order (the SSA operands).
    ExtraSlice values;
    // Packed (strength0<<8 | strength1) per driver, parallel to `values`.
    ExtraSlice strengths;
};

// Extra payload for `select`: the two selected values (the condition is the op).
struct Select {
    // Value chosen when the condition is true.
    Index a;
    // Value chosen when the condition is false.
    Index b;
};

// Extra payload for `store_nb_delay`: the sampled RHS value and the delay in
// ticks. The whole-signal lvalue is the enclosing op_extra `op`.
struct StoreNbDelayInfo {
    // Value stored after the delay (sampled in the current instant).
    Index value;
    // Delay in scaled ticks before the store lands.
    Index delay;
};

// One (trigger signal, edge) of a nonblocking intra-assignment event. Two u32
// fields, so a run of them overlays the extra buffer's words exactly -- the same
// packing WaitEdge uses for a `wait` event list.
struct IntraTrigger {
    // Signal whose edge counts down the store.
    Signal signal;
    // Edge to trigger on (ir::Edge value).
    uint32_t edge;
};

// Extra payload for `store_nb_event`: the sampled RHS value, the repeat count
// (constant 1 for a plain `@e`), and the (trigger signal, edge) list the store
// waits on. The whole-signal lvalue is the enclosing op_extra `op`.
struct StoreNbEventInfo {
    // Value stored when the trigger fires (sampled in the current instant).
    Index value;
    // Number of trigger occurrences to wait for (sampled now); 1 for plain `@e`.
    Index count;
    // The triggers, as back-to-back IntraTrigger records. A plain `@e` lists one;
    // `@(a or b)` lists each, and the store matures on whichever brings the
    // countdown to zero FIRST -- it is then removed from the others (LRM 9.4.5's
    // "N occurrences of the event", where the event is the whole list).
    ExtraSlice trigs;
};

// Extra payload for `store_nb_gated`: a nonblocking assignment to a variable a
// procedural continuous assignment can own (LRM 10.6). The lvalue is the
// enclosing op_extra `op`.
struct StoreNbGatedInfo {
    // Value staged now and committed in the NBA region.
    Index value;
    // The target's `force_site` state signal: a Signal lvalue, or for a write
    // through a virtual interface handle IfaceSignal(handle, the representative's
    // state). The NBA region drops the update while it is nonzero.
    Index force_site;
    // The target's `assign_site` state signal, likewise, or kNoIndex when the
    // variable is no `assign` target.
    Index assign_site;
};

// Extra payload for `part_select`: a constant [msb:lsb] slice of the base.
struct PartSelect {
    // Most-significant selected bit.
    uint32_t msb;
    // Least-significant selected bit.
    uint32_t lsb;
};

// Extra payload for `dyn_part_select`: a runtime-offset, constant-width slice of
// the base (a SystemVerilog indexed part-select `base[off +: width]` /
// `base[off -: width]`). `offset` is the value of the low selected bit (the
// frontend already folds the `-:` form to its low bit); `width` is the constant
// number of selected bits.
struct DynPartSelect {
    // Value of the least-significant selected bit position.
    Index offset;
    // Number of selected bits (constant).
    uint32_t width;
};

// Extra payload for `elem_select`: a runtime element index into an unpacked
// array (the base is the op). `index` is the selector value (declared-range
// coordinate, normalized against the bounds of `array_type` in the backend).
struct ElemSelect {
    // Element index value, in the declared-range coordinates of `array_type`.
    Index index;
    // The array type whose [left:right] range `index` counts in. It has the shape of the
    // base's own type but not always its range: an element-wise copy between arrays of
    // different ranges indexes both in the range of one.
    Ref array_type;
};

// Extra payload for `arr_slice`: a constant-bounds slice of a fixed unpacked
// array (LRM 7.4.5, `busB = busA[7:6]`). The op is the base array lvalue; the
// slice is position-0-anchored (a downstream elem_select's index normalizes
// against `slice_type`'s bounds, added to the base pre-advance), so it reads /
// writes as an ordinary array of `slice_type`. `first_pos` is the 0-based flat
// position of the slice's first element within the base array's storage.
struct ArrSlice {
    // The slice's own UnpackedArray type (gives element stride + declared bounds).
    Ref slice_type;
    // 0-based storage position of the slice's first element in the base array.
    uint32_t first_pos;
};

// Extra payload for `agg_copy`: a whole-object blocking copy of one aggregate
// lvalue into another (both of `type`). The op is the destination lvalue; `src`
// the source lvalue. Lowered to a single llvm.memcpy of the aggregate storage —
// valid only when the aggregate has no string (heap-owning) leaf, which the
// frontend checks before emitting it.
struct AggCopyInfo {
    // Source aggregate lvalue.
    Index src;
    // The aggregate type (gives the storage size to copy).
    Ref type;
};

// Extra payload for `inside_set`: the `inside` operator's membership test of
// the op against a set (LRM 11.4.13), OR-reduced across members with LRM
// 11.4.5 X-propagation. The OR is order-insensitive, so members are grouped
// by kind: `values` is a run of singular member values, each tested with
// wildcard equality (only the member's own x/z bits are wildcards); `ranges`
// is a run of back-to-back [lo, hi] operand pairs tested as
// `sel >= lo && sel <= hi`. All operands are pre-resized to the selector type.
struct InsideSetInfo {
    // Singular member values (wildcard-equality tests).
    ExtraSlice values;
    // [lo, hi] range operand pairs, two indices per range.
    ExtraSlice ranges;
    // Nonzero when the ranges compare as signed numbers: the selector's type decides
    // (LRM 11.4.13 tests `sel >= lo && sel <= hi`, LRM 11.8.1). Chosen by the
    // frontend; equality against the singular members does not depend on it.
    uint32_t ranges_signed;
};

// Extra payload for `pow`: the exponent and the signedness of both operands, which
// decide Table 11-4's negative-operand corners. The base is the instruction's op;
// the exponent is self-determined and may differ in width and domain.
struct PowInfo {
    // The exponent value.
    Index exp;
    // Nonzero when the base is signed.
    uint32_t base_signed;
    // Nonzero when the exponent is signed.
    uint32_t exp_signed;
};

// Which equality an `agg_eq` computes (LRM 11.4.5). The two differ only at a leaf
// that can hold x or z.
enum class AggEqMode : uint32_t {
    // `==` / `!=`: an x or z bit makes a leaf compare ambiguous, which folds to x.
    Logical,
    // `===` / `!==`: x and z bits compare as values; the result is always known.
    Case,
};

// Extra payload for `agg_eq`: whole-value equality of two unpacked aggregate or
// container lvalues of `type` (LRM 11.2.2). The op is the left lvalue.
struct AggEqInfo {
    // Right-hand aggregate lvalue.
    Index rhs;
    // The compared type: an unpacked struct, a fixed unpacked array, a queue, a
    // dynamic array or an associative array.
    Ref type;
    AggEqMode mode;
};

// Extra payload for `member_select`: a member of an unpacked struct (the base is
// the op). Unlike a packed struct member (a constant part-select over a flat
// bit-vector), an unpacked struct is an aggregate whose members have their own
// storage, so a member is addressed by its declaration-order field index into
// the struct's backing StructType, not a bit offset. `field_index` is the
// member's position in declaration order; `struct_type` is the interned
// Kind::Struct (is_packed=false) type, giving the member layout.
struct MemberSelect {
    // Declaration-order field index of the selected member.
    uint32_t field_index;
    // The unpacked Kind::Struct type being accessed.
    Ref struct_type;
};

// Extra payload for `iface_ref`: which elaborated interface instance a virtual
// interface handle names, as its InstanceScope id. The backend maps the id to
// that instance's runtime context record and yields its address.
struct IfaceInst {
    uint32_t scope;
};

// Extra payload for `iface_signal`: which member of the interface definition is
// being reached through the handle, named by a REPRESENTATIVE signal -- any real
// instance's copy of that member. Every instance of one definition lays its
// members out identically, so the representative supplies the def-local field
// index while the handle supplies the base. See docs/design/classes.md.
struct IfaceMember {
    Signal signal;
};

// Extra payload for `dyn_array_new` / `dyn_array_copy`: the tag's single
// non-handle operand (element count for New, source handle for Copy) plus the
// interned DynArray type (element stride / slot), independent of the target
// signal — so the op works for a module signal or a frame local. The handle
// lvalue is the instruction's op.
struct DynArrayArg {
    // Element count (new) or source handle lvalue (copy).
    Index arg;
    // The interned DynArray type of the target.
    Ref array_type;
};

// Extra payload for `dyn_array_new_init`: arr = new[size](src) (LRM 7.5.1) —
// reallocate to `size` elements, then copy min(size, src.len) elements from
// the source handle lvalue. The handle lvalue is the op.
struct DynArrayNewInitInfo {
    // Element count operand.
    Index size;
    // Source dynamic-array handle lvalue.
    Index src;
    // The interned DynArray type of the target.
    Ref array_type;
};

// Extra payload for the one-operand queue tags (QueuePushBack / QueuePushFront
// / QueueDeleteIdx / QueueCopy): the tag's single non-handle operand plus the
// interned Queue type of the target (element stride / slot / bound),
// independent of the target signal — so the op works for a module signal or a
// frame local. The handle lvalue is the instruction's op.
struct QueueArg {
    // Element value (push), position (delete-idx), or source handle (copy).
    Index arg;
    // The interned Queue type of the target.
    Ref queue_type;
};

// Extra payload for `queue_insert`: q.insert(idx, e) inserts the element value
// `val` before position `idx` (LRM 7.10.2.4). The handle lvalue is the op.
struct QueueInsertInfo {
    // Position operand.
    Index idx;
    // Element value operand.
    Index val;
    // The interned Queue type of the target.
    Ref queue_type;
};

// Extra payload for `queue_append_range`: append `src`'s live elements at
// logical indices [lo, hi] (inclusive, i64 values; a full-queue append passes
// lo = 0 and hi = a to-end sentinel) onto the dst handle, materializing a queue
// slice `q[a:b]` (LRM 7.10.4) or a queue-typed concatenation operand. Both the
// dst (op) and src are handle lvalues; the dst never aliases src.
struct QueueSliceInfo {
    // Source queue handle lvalue.
    Index src;
    // Low / high logical index operands (i64 values).
    Index lo;
    Index hi;
    // The interned Queue type of the target.
    Ref queue_type;
};

// Extra payload for the one-operand associative-array tags (AssocSelect,
// AssocExists, AssocDeleteKey, AssocCopy, AssocFirst/Last/Next/Prev). `arg` is
// the key value (select/exists/delete-key), the source handle lvalue (copy), or
// the key cell's lvalue (first/last/next/prev). The handle lvalue is the op.
struct AssocArg {
    // Key value / source handle / key cell lvalue, per the tag.
    Index arg;
    // The interned Assoc type of the target (element = value, fields_id = key,
    // right = wildcard flag).
    Ref assoc_type;
};

// Extra payload for `read_mem`: a $readmemh / $readmemb load of a file into an
// unpacked array (LRM 21.4). The filename value is the instruction's `op`: either a
// packed-ASCII vector (the backend spills its must-bits to a byte buffer) or a
// string value (the backend reads the rt_string handle's bytes at the call site).
// `target` is the array lvalue the load names -- a whole memory, an element of a
// multidimensional one (an array of lesser dimension) or a constant-bounds slice
// (arr_slice) -- and `type` its interned UnpackedArray type, whose highest dimension
// the addresses name. An indexed slice `target[base +: width]` / `[base -: width]`
// has a runtime position, so it is not an lvalue: `slice` says which form it is, the
// base value is `slice_base`, `base_type` the type of `target` it selects from, and
// `type` the slice's own. A slice of a queue has runtime bounds as well, its first
// and last indices `slice_base` and `slice_end` (kMemSliceQueue). `start` / `finish`
// are optional address-bound operands (valid per `has_start` / `has_finish`). `hex`
// selects hex vs binary digits.
struct ReadMemInfo {
    // The array lvalue the load names, or the one an indexed slice selects from.
    Index target;
    // Optional first / last address operands, in the loaded array's own bounds.
    Index start;
    Index finish;
    // The base value of an indexed slice, or the first index of a queue slice, widened
    // to its own signedness so that it reads as a signed number; unused unless `slice`
    // is not kMemSliceNone.
    Index slice_base;
    // The last index of a queue slice, widened as `slice_base` is; unused unless `slice`
    // is kMemSliceQueue.
    Index slice_end;
    // The UnpackedArray type of the array the load fills.
    Ref type;
    // The UnpackedArray type of `target` for an indexed slice, else unused.
    Ref base_type;
    // 1 for $readmemh, 0 for $readmemb.
    uint32_t hex;
    // Whether the start / finish operands are present.
    uint32_t has_start;
    uint32_t has_finish;
    // kMemSliceNone, kMemSliceUp (`+:`), kMemSliceDown (`-:`) or kMemSliceQueue.
    uint32_t slice;
};

// How an indexed slice of the array a memory task loads is written (ReadMemInfo,
// FreadMemInfo). kMemSliceQueue is a slice of a queue, `q[a:b]` with its runtime first
// and last indices (LRM 7.10.1).
inline constexpr uint32_t kMemSliceNone  = 0;
inline constexpr uint32_t kMemSliceUp    = 1;
inline constexpr uint32_t kMemSliceDown  = 2;
inline constexpr uint32_t kMemSliceQueue = 3;

// Extra payload for `call`: the callee plus its already-lowered argument values,
// in formal-parameter order (each resized to the parameter type by the frontend).
struct CallInfo {
    // Function being called, resolved against the module's function table.
    FunctionId func;
    // The argument value operands, in order.
    ExtraSlice args;
};

// Extra payload for `task_call`: the callee task plus one operand per formal, in
// declaration order. An input formal's operand is a value (resized to the
// parameter type); an output / inout formal's operand is an lvalue leaf
// (Signal / Local) naming a caller temp the backend passes by pointer and the
// frontend copies to/from the actual around the call. Directions come from the
// callee's Function::arg_dirs.
struct TaskCallInfo {
    // Task being called, resolved against the module's function table.
    FunctionId func;
    // One operand per formal, in order (value for input, lvalue for output/inout).
    ExtraSlice args;
};

// "Not an interface dispatch": VirtualCallInfo::iface_index of an ordinary
// virtual call, which resolves through the receiver's vtable slot instead.
inline constexpr uint32_t kNoIface = UINT32_MAX;

// Extra payload for `CallVirtual` (LRM 8.20): a dynamically-dispatched virtual
// method call. Resolved via the object's vtable at run time rather than a static
// FunctionId.
struct VirtualCallInfo {
    // The statically-resolved method (the one slang bound by the handle's static
    // type). Every override shares its signature and return type (LRM 8.20), so it
    // supplies both the indirect-call FunctionType and this call's result type; it
    // is NOT the function actually called.
    FunctionId func;
    // Vtable slot index of the virtual method (stable across the whole hierarchy).
    uint32_t slot;
    // Design-wide interface-method index when this call dispatches through an
    // interface-class HANDLE (LRM 8.26): `slot` is then meaningless, because slot
    // numbers are per single-inheritance hierarchy and two unrelated implementers
    // of one interface do not agree on one. kNoIface for an ordinary virtual call.
    // See docs/design/classes.md.
    uint32_t iface_index;
    // Static class type of the receiver: gives the object-body layout (the vtable
    // pointer sits at body field 0 of a polymorphic class).
    Ref class_ref;
    // Argument value operands (this handle first, then the formals), like CallInfo.
    ExtraSlice args;
};

// Join discipline of a fork block (LRM 9.3.2). V1 implements Join only.
enum class ForkKind : uint32_t {
    Join,     // parent blocks until all children complete
    JoinAny,  // parent blocks until the first child completes (V2)
    JoinNone, // parent does not block (V2)
};

// Extra payload for `Fork` (LRM 9.3.2). Each child statement of the fork was
// lowered into its own fork-child task (Function::is_fork_child); `children`
// holds their FunctionIds as raw u32s (one per parallel process).
//
// `args` are the GC-box HANDLES of the enclosing body's frame locals that any
// child reads or writes -- a fork inside a task or a function, where a child's
// references to the enclosing formals and automatics cannot resolve to module
// signals. Each is passed to EVERY child as an ArgDir::In formal, in this order,
// so formal k of each child holds the box for args[k]'s variable (lower/Statements.cpp's
// lower_fork / lower/Subroutines.cpp's build_fork_child). They are rvalues, not places: the shared
// variable lives in the box, which the GC keeps alive off each child's own frame,
// so a child may outlive the activation that declared the variable. That holds for
// every join kind, `join` included -- see docs/design/processes.md for why the
// predecessor's ArgDir::Ref pointer into the parent frame was not sound even
// there. The list is shared rather than per-child because a child that never
// touches a capture only carries one unused scalar parameter, and one list keeps
// the children's ABIs identical. Empty for a fork in a process body, which is
// every fork whose parent variables are module signals.
struct ForkInfo {
    // FunctionIds of the child bodies, stored as u32 (FunctionId is a u32 enum).
    ExtraSlice children;
    // Captured box-handle operands, one In formal per entry in every child.
    ExtraSlice args;
    ForkKind   kind;
};

// Which built-in `process` method (LRM 9.7) a ProcQuery / ProcCtl / ProcWait
// instruction performs. Split across three tags rather than one, so value-ness and
// suspension are properties of the TAG (which every analysis keys on) rather than of
// the payload: ProcQuery yields a value, ProcCtl does not, ProcWait parks.
// See docs/design/processes.md.
// u32-wide (not u8) so ProcCtlInfo has no padding: the ExtraPayload concept
// requires a unique object representation.
enum class ProcOp : uint32_t {
    // ProcQuery.
    Self,         // process::self() -> a handle on the calling thread
    Status,       // p.status() -> the `state` enum value
    RandstateGet, // p.get_randstate() -> string
    // A caller-side copy of an OBJECT's four-word generator state (operand: its lvalue, a
    // 4-element unpacked array of `bit [63:0]`) rendered as that same string; the object's own
    // words reach the copy through its class's `$randops`.
    StateFormat,
    // ProcCtl.
    Kill,         // p.kill(): end p and every descendant
    Suspend,      // p.suspend()
    Resume,       // p.resume()
    Srandom,      // p.srandom(seed)
    RandstateSet, // p.set_randstate(s)
    // The inverse for an object: parse the string (args: state lvalue, string) into the copy.
    StateParse,
    DisableFork,  // `disable fork` (LRM 9.6.3): kill every descendant of self
    // ProcWait.
    Await,        // p.await(): park until p completes
    WaitFork,     // `wait fork`: park until every descendant completes
};

// Extra payload for the three `process` tags.
struct ProcCtlInfo {
    // SSA operands, in order: the receiver handle (absent for `self`, `disable fork`
    // and `wait fork`, which name the calling thread), then the value argument of
    // `srandom` / `set_randstate`.
    ExtraSlice args;
    // Result type, for ProcQuery only: the `process` class Ref for Self, the 32-bit
    // enum for Status, the string type for RandstateGet. Invalid elsewhere.
    Ref    type = Ref::Invalid;
    ProcOp op   = ProcOp::Self;
};

// Which functional-coverage primitive a CoverQuery / CoverCtl instruction
// performs (LRM 19). Split across two tags for the reason the `process` family is
// split across three: value-ness is a property of the TAG every analysis keys on,
// not of the payload. See docs/design/functional-coverage.md.
//
// A covergroup instance is runtime-owned storage, not a collected object, and a
// covergroup handle is its 64-bit address; the whole static coverage model (bins,
// ranges, options) is emitted as read-only constants beside the design, so every
// op here is a call into the coverage runtime with no IR-visible state.
// u32-wide (not u8) so CoverInfo has no padding: the ExtraPayload concept
// requires a unique object representation.
enum class CoverOp : uint32_t {
    // CoverQuery.
    New,           // `cg_type ident = new` -> a covergroup handle; operands (ctx[, path])
    Ctx,           // the enclosing object captured at construction (embedded groups)
    First,         // the first live instance of a covergroup type, or null
    Next,          // the next instance after this one, or null
    InstCoverage,  // h.get_inst_coverage() -> real
    InstCovered,   // its covered-bin count (the `ref int` first argument)
    InstTotal,     // its total-bin count (the `ref int` second argument)
    PointCoverage, // h.cp.get_inst_coverage() -> real
    PointCovered,
    PointTotal,
    TypeCoverage, // cg_type::get_coverage() -> real, over every instance
    TypeCovered,
    TypeTotal,
    TypePointCoverage, // cg_type::cp::get_coverage() -> real, that coverpoint over every instance
    TypePointCovered,
    TypePointTotal,
    DesignCoverage, // $get_coverage() (LRM 19.9)
    // An option of an instance read back (LRM 19.7): operands (handle, option id), the
    // coverpoint index in CoverInfo::point or RT_COVER_OPT_GROUP for the covergroup's own.
    OptGet,    // an integer option -> 64-bit signed
    OptGetStr, // a string option (comment, name) -> string
    // CoverCtl.
    Hit,        // one coverpoint's sampled value: match bins and count
    Start,      // h.start() / h.stop()
    StartPoint, // h.cp.start() / h.cp.stop()
    SetName,    // h.set_inst_name(s)
    // An option assigned after construction: operands (handle, option id, value).
    OptSet,    // an integer option
    OptSetStr, // a string option
    // A type option (LRM 19.7.1), named by CoverInfo::type_idx and CoverInfo::point
    // (RT_COVER_OPT_GROUP for the covergroup's own). Read: operand (option id). Assigned:
    // operands (option id, value).
    TypeOptGet,    // an integer option -> 64-bit signed
    TypeOptGetStr, // a string option (comment) -> string
    TypeOptSet,    // an integer option
    TypeOptSetStr, // a string option
};

// Extra payload for the two coverage tags.
struct CoverInfo {
    // SSA operands, in order: the covergroup handle (absent for the type-level and
    // design-level queries, which name a type index or nothing), then the op's
    // value arguments -- for Hit the sampled value and its unknown-bit mask, for
    // Start and StartPoint the 1-bit enable, for SetName the string. New takes no handle: its
    // operands are the enclosing object a class-embedded group captures (0
    // otherwise) and, when the group is built inside an instance, that instance's
    // path (an InstPath value, borrowed), which the report names the new instance
    // by. The path is an operand rather than part of the type, so the instances of
    // one module share their covergroup types.
    ExtraSlice args;
    // Result type, for CoverQuery only: the 64-bit handle type for New / Ctx /
    // First / Next, the real type for a coverage percentage, 32-bit signed for a
    // bin count. Invalid for CoverCtl.
    Ref type = Ref::Invalid;
    // Which covergroup type in Module::cover_types this op addresses. Meaningful
    // for New and the type-level queries; the instance ops read the type off the
    // instance record instead.
    uint32_t type_idx = 0;
    // Which coverpoint of that type, for Hit, StartPoint and the coverpoint-level queries.
    uint32_t point = 0;
    CoverOp  op    = CoverOp::New;
    // New only: the packed bytes of the instance's name prefix after its path -- the
    // generate blocks and the closing dot (".g[0]."), or all of the prefix when there
    // is no path operand (a package's, empty outside every scope). Kept apart from
    // the path and joined by the runtime when it copies the prefix into the new
    // instance's name, so nothing is built here to join them.
    ExtraIndex text = {};
    // Length of that text in bytes.
    uint32_t text_len = 0;
};

// Whether `op` names its covergroup type through CoverInfo::type_idx. The other
// ops reach the type through the instance handle, or need none, and leave the
// index unset -- so only these have a type for Ir::rebased to map.
constexpr bool cover_op_names_type(CoverOp op) {
    switch (op) {
        case CoverOp::New:
        case CoverOp::TypeOptGet:
        case CoverOp::TypeOptGetStr:
        case CoverOp::TypeOptSet:
        case CoverOp::TypeOptSetStr:
        case CoverOp::First:
        case CoverOp::TypeCoverage:
        case CoverOp::TypeCovered:
        case CoverOp::TypeTotal:
        case CoverOp::TypePointCoverage:
        case CoverOp::TypePointCovered:
        case CoverOp::TypePointTotal:
            return true;
        case CoverOp::Ctx:
        case CoverOp::Next:
        case CoverOp::InstCoverage:
        case CoverOp::InstCovered:
        case CoverOp::InstTotal:
        case CoverOp::PointCoverage:
        case CoverOp::PointCovered:
        case CoverOp::PointTotal:
        case CoverOp::DesignCoverage:
        case CoverOp::Hit:
        case CoverOp::Start:
        case CoverOp::StartPoint:
        case CoverOp::SetName:
        case CoverOp::OptGet:
        case CoverOp::OptGetStr:
        case CoverOp::OptSet:
        case CoverOp::OptSetStr:
            return false;
    }
    return false;
}

// Which wait-queue primitive a SyncWait / SyncCtl instruction performs, for the
// built-in `semaphore` (LRM 15.3) and `mailbox #(T)` (LRM 15.4). Split across two
// tags for the reason the `process` family is split across three: suspension is a
// property of the TAG, which every analysis keys on.
// u32-wide (not u8) so SyncInfo has no padding: the ExtraPayload concept requires a
// unique object representation.
enum class SyncOp : uint32_t {
    // SyncWait: link this thread onto the queue (if it is not already on it) and
    // park. A node stays linked across an unsatisfied retest, which is what
    // preserves arrival order (LRM 15.3.3 / 15.4.5: "their arrival order shall be
    // preserved").
    Park,
    // SyncCtl: take this thread's node off the queue, then wake the new head --
    // one `put` of several keys can satisfy several waiters, and only the thread
    // leaving knows the queue changed.
    Leave,
    // SyncCtl: wake the head of the queue, if any. The woken thread re-tests.
    WakeHead,
    // SyncCtl: wake every waiter on the queue. `mailbox::peek` waiters take this,
    // because a peek consumes nothing (LRM 15.4.7's "any process blocked in either
    // a peek() or get() operation shall become unblocked").
    WakeAll,
};

// Extra payload for the two wait-queue tags.
struct SyncInfo {
    // SSA operands, in order: the queue's head-word lvalue, then its tail-word
    // lvalue. Both are ordinary members of the object's synthetic body, so the
    // backend needs no layout knowledge -- the frontend selects the field.
    ExtraSlice args;
    // Wait SITE identity within its body. A `Park` and the `Leave` that
    // discharges it carry the same site, which is how they share one
    // frame-resident node (the backend allocates one per site per body), so a
    // site means nothing outside the body that holds it.
    uint32_t site = 0;
    SyncOp   op   = SyncOp::Park;
};

// Extra payload for `cond`: the then / else regions (the condition is the op).
struct Regions {
    // Instructions executed when the condition is true.
    ExtraSlice then_;
    // Instructions executed when the condition is false.
    ExtraSlice else_;
    // Hint (1/0) that the condition is rarely true; biases backend branch
    // weights toward the else path (e.g. a violation check).
    uint32_t unlikely = 0;
};

// Extra payload for `select_lazy`: a value-producing conditional (the predicate
// is the op). Unlike `cond` (statement-only) each branch designates a result
// value; the backend merges them with a PHI. Used for short-circuit &&/||,
// where the then-branch evaluates the right operand and the else-branch yields
// the dominating constant.
struct SelectLazy {
    // Instructions evaluated when the predicate is a definite 1.
    ExtraSlice then_;
    // Value produced by the then-branch.
    Index then_val;
    // Instructions evaluated when the predicate is 0.
    ExtraSlice else_;
    // Value produced by the else-branch.
    Index else_val;
};

// Extra payload for `loop`. `cond` holds the instructions that recompute the
// predicate each iteration; `pred` is the 1-bit predicate index defined within
// `cond` (a constant 1 when the source condition is omitted). `body` is the
// loop body; `step` is the per-iteration update (empty for while / forever).
struct LoopInfo {
    // Instructions recomputing the predicate at the top of each iteration.
    ExtraSlice cond;
    // The 1-bit predicate value, defined inside `cond`.
    Index pred;
    // Loop body, executed while the predicate is a definite 1.
    ExtraSlice body;
    // Per-iteration update, executed after the body (empty for while / forever).
    ExtraSlice step;
    // do-while (1/0): run the body once before the first predicate test. The
    // backend branches entry -> body instead of entry -> header (LRM 12.7.1).
    uint32_t bottom_test;
};

// Extra payload for `named_block`: the block's statements, plus the label a
// `disable` names it by. Only a named block that some `disable` in the same
// lowering unit targets gets an instruction at all -- an ordinary begin/end is
// flattened into its enclosing region, since its name is otherwise only visible
// to %m -- because `disable` needs a place to branch TO: the end of the block,
// which can sit in the middle of a region (LRM 9.6.2 example 2).
struct BlockInfo {
    // Statements of the block.
    ExtraSlice body;
    // Id the Disable / DisableRemote insts targeting this block carry. Allocated
    // per targeted block symbol, and slang gives every elaborated instance its
    // own StatementBlockSymbol, so one id already names one block IN one instance
    // -- there is no separate instance dimension to resolve.
    uint32_t label;
    // Whether some `disable` names this block from outside it (a sibling block, or
    // another process). Only such a block carries the occupant bookkeeping a
    // remote abort needs; a purely lexical target stays a bare region plus a
    // branch, as in V1.
    uint32_t remote;
};

// A BlockInfo::remote / block-target id naming no target: the block is a purely
// lexical `disable` target, so it carries no occupant bookkeeping.
inline constexpr uint32_t kNoDisableTarget = UINT32_MAX;

// DeferFlush label: the procedure being lowered, flushed by a `disable` of its
// outermost scope. Never mapped like a target id.
inline constexpr uint32_t kDisableOwnTarget = UINT32_MAX - 1;

// What a `disable` flush adds to a generation counter: the counter's high 32 bits
// count disables, the low 32 count resumes and activation starts. A deferred report
// compares the whole word; a unique/priority violation report only the low half.
inline constexpr uint64_t kGenDisableBump = uint64_t{ 1 } << 32;

// Extra payload for one arm of a `switch`: the constant case-value keys that
// select this arm, and the arm's statement body. `keys` is a run of u64 case
// values (2 words each; decode with Ir::region); several keys share one body
// for a grouped case item (`2, 3: stmt`). `body` is the region executed on a
// match.
struct SwitchArm {
    // Constant case-value keys selecting this arm (u64 each).
    ExtraSlice keys;
    // Statement region run on a match.
    ExtraSlice body;
};

// Extra payload for `switch` (payload: op_extra -> SwitchInfo; the op is the
// selector value). A constant, deduped, wildcard-free `case` lowered to a
// multiway branch: the backend packs the selector's planes into an integer key
// ({may^must, must}, must on the low bits) so a clean value keys on its bare
// bits (dense -> jump table) and any x/z selector lands outside the clean key
// range and falls to `default_`. `arms` is a run of SwitchArm records.
struct SwitchInfo {
    // Run of SwitchArm records (each sizeof(SwitchArm)/4 words).
    ExtraSlice arms;
    // Default region, run when no key matches (empty when the case had none).
    ExtraSlice default_;
    // Selector VALUE width, 1..64, or 0 when the frontend cannot state one and
    // coverage must decline.
    //
    // Not the key-encoding width: a 4-state selector's key packs value and unknown
    // bits into 2*width, which is not the space fullness is asking about. Recorded
    // because coverage cannot recover it -- keys are bare u64 and the IR has no
    // type query for an instruction's result.
    uint32_t sel_width;
    // Non-zero when the selector is 4-state. A fully enumerated case is then
    // complete for SYNTHESIS but not for simulation: `case` matches with ===, so an
    // x/z selector matches no arm and the signal holds. Legalization takes the
    // synthesis reading and reports the divergence.
    uint32_t sel_four;
    // Case pragmas the source carried: bit 0 `full_case`, bit 1 `parallel_case`.
    // `unique`/`priority`/`unique0` map onto the same two bits.
    //
    // Recorded rather than acted on at lowering time. yosys's load-bearing
    // full_case handling lives in its FRONTEND, so its legalizer cannot undo a hold
    // the lowering already committed to; this makes the base slot a property of the
    // analysis precisely so that cannot happen here.
    uint32_t pragmas;
};

// One value operand of a format-family op ($display, $sformat, $sformatf, the
// severity tasks, ...): the value, and whether the decimal conversions print it as
// a signed number (LRM 21.2.1.2). Signedness is the language's, not a property of
// the value's bits, so the frontend says it here rather than the backend guessing it
// from a type.
struct FmtArg {
    Index value;
    bool  is_signed = false;
    // The argument is a bare $time / $stime / $realtime call. $monitor does not
    // print when only such an argument changed (LRM 21.2.2), so a monitor_emit
    // leaves it out of its change detection. Set only for a monitor body.
    bool  is_time = false;
};

// Extra payload for `display` / `fdisplay`: a $display / $write / $fdisplay /
// $fwrite system task. The format-string bytes live packed little-endian
// (4 chars per u32 word) at `fmt` for `fmt_len` bytes; `args` is the slice of
// value operands the format specifiers consume, in order; `newline` is 1 for
// the $*display forms (append '\n') and 0 for the $*write forms. The
// destination is the tag's: Display writes the standard-output MCD, FDisplay
// carries the descriptor as its primary operand.
struct DisplayInfo {
    // First extra word of the packed format-string bytes.
    ExtraIndex fmt;
    // Format-string length in bytes.
    uint32_t fmt_len;
    // 1 => append a trailing newline ($display / $fdisplay); 0 => none.
    uint32_t newline;
    // Value operands consumed by the format specifiers.
    ExtraSlice args;
    // One word per operand of `args`: bit 0 is set when it prints as a signed
    // number, bit 1 when it is a FmtArg::is_time operand.
    ExtraSlice signs;
};

// Extra payload for `finish`: a $finish / $stop. `arg` is the diagnostic level
// (0/1/2; LRM Table 20-1: 0 prints nothing, 1 time+location, 2 adds resource
// stats). `banner`/`banner_len` are the packed bytes of the compile-time banner
// prefix "<file>:<line>: <task>" that the runtime completes with the simulation
// time when `arg` >= 1; the task name is baked in so $finish and $stop differ.
struct FinishInfo {
    // First extra word of the packed banner-prefix bytes.
    ExtraIndex banner;
    // Banner-prefix length in bytes.
    uint32_t banner_len;
    // Diagnostic level (0/1/2), defaulting to 1 when the source omits it.
    uint32_t arg;
};

// Extra payload for `case_viol`: a unique/priority violation report (LRM
// 12.4.2 / 12.5.3). `banner` / `banner_len` are the packed bytes of the
// compile-time "<file>:<line>: " prefix; `kind` selects the message (0: no
// item matched, 1: overlapping items).
struct CaseViolInfo {
    // First extra word of the packed banner-prefix bytes.
    ExtraIndex banner;
    // Banner-prefix length in bytes.
    uint32_t banner_len;
    // Violation-message selector: 0 no-match, 1 overlap.
    uint32_t kind;
};

// Extra payload naming a compiler-synthesized zero-formal task that some
// instruction defers into a later region: the print body of `strobe_pend`
// (Postponed) and `monitor_set` (LRM 21.2.2), and the action block of
// `reactive_pend` (Reactive, LRM 4.4.2.5). One FunctionId with one meaning, so
// the three share a payload rather than declare identical structs.
struct StrobePendInfo {
    // The synthesized zero-formal task: a $strobe / $monitor format-args body,
    // or a concurrent assertion's action block.
    FunctionId func;
};

// Extra payload for `expect_wait`: which monitor's attempt the executing process
// is about to block on (LRM 16.17). An index into Module::monitors, which is what
// the backend keys the monitor's waiter queue by.
//
// The verdict is deliberately NOT here. An `expect`'s pass and fail code are
// ordinary Reactive-region action blocks the monitor pends (Tag::ReactivePend),
// exactly as an assert's are, so the process that resumes needs to know only THAT
// its attempt resolved -- never how.
struct ExpectInfo {
    uint32_t monitor = 0;
};

// Extra payload for `randc_next`: the state of one `randc` property's cycle (LRM
// 18.6). The 256-bit "already used this cycle" bitmap is the instruction's `op`
// operand, so this record carries only what does not fit there.
//
// The RNG lvalue lives here rather than in a second payload slot because op_extra
// holds exactly one operand plus one extra handle, and both lvalues are genuine
// operands: Ir::operands() reports this one too, so a def-use walk sees the stream
// the pick advances instead of just the bitmap it marks.
struct RandcInfo {
    // The object's xoshiro256++ state lvalue (4 x `bit [63:0]`, LRM 18.14.2).
    Index rng;
    // Values in one cycle: `1 << width`, with width <= 8 (wider randc is refused).
    uint32_t nvals;
};

// Severity level of a `severity` instruction. Selects the diagnostic label the
// runtime prints (LRM 20.10); Fatal is `$fatal` (the frontend follows the report
// with a Finish carrying the finish number, so the report itself never
// terminates). Cover is no report at all: it files a `cover` site's counts for the
// `--coverage` report and prints nothing (see rt_severity), and rides this
// instruction because a site's name is exactly a report's banner, instance path and scope text,
// and a deferred `cover #0` is counted where its report would mature.
enum class Severity : uint32_t {
    Info,
    Warning,
    Error,
    Fatal,
    Cover,
};

// Extra payload for `severity`: an $info / $warning / $error / $fatal report
// (LRM 20.10) or an immediate-assertion default failure (LRM 16.3). The report's
// banner "<file>:<line>: <scope>" is three pieces: the packed bytes `banner` /
// `banner_len` (all of it for a report outside every instance), then, when `path`
// is not kNoIndex, the instance path that value holds, then the packed bytes
// `tail` / `tail_len` (the scope after the instance: generate blocks, subroutine,
// named blocks). The pieces stay apart and the runtime joins them when it issues
// the report, because most reports never fire and an activation that does not
// issue one pays nothing for the banner. `path` is an InstPath, a borrowed string
// the runtime reads and never keeps. `fmt` / `fmt_len` are the packed
// $display-style format bytes; `args` the value operands its specifiers consume
// (both empty for a bare `$error;` or a default assertion failure). `level` is
// the ir::Severity label. `defer` selects the scheduling region for a deferred
// immediate assertion action (LRM 16.4): 0 = immediate (the report/action runs
// where it is lowered), 1 = observed deferred (`assert #0`, matures + fires in
// the Observed region), 2 = final deferred (`assert final`, Postponed region).
struct SeverityInfo {
    // First extra word of the packed bytes of the banner's leading text.
    ExtraIndex banner;
    // Length of that text in bytes.
    uint32_t banner_len;
    // First extra word of the packed format-string bytes.
    ExtraIndex fmt;
    // Format-string length in bytes.
    uint32_t fmt_len;
    // ir::Severity label.
    uint32_t level;
    // Deferral region: 0 immediate, 1 observed (#0), 2 final. See LRM 16.4.
    uint32_t defer;
    // Value operands consumed by the format specifiers.
    ExtraSlice args;
    // As DisplayInfo::signs.
    ExtraSlice signs;
    // The path of the instance the report is made in (an InstPath value), or
    // kNoIndex when `banner` already holds the whole banner.
    Index path;
    // First extra word of the packed bytes of the banner's text after the path.
    ExtraIndex tail;
    // Length of that text in bytes; zero when `path` is kNoIndex.
    uint32_t tail_len;
};

// Extra payload for `fseek`: $fseek(fd, offset, operation) — the descriptor is
// the instruction's op; these are the remaining two value operands.
struct FseekInfo {
    // Byte-offset operand.
    Index offset;
    // Seek-origin operand (0/1/2 per C fseek whence).
    Index operation;
};

// Extra payload for `real_math_binary`: the second real operand plus the
// ir::RealMathOp selecting the routine (Pow / Atan2 / Hypot); the first
// operand is the instruction's op.
struct RealMathBinaryInfo {
    // Second real operand (exponent / x / second leg).
    Index rhs;
    // ir::RealMathOp value.
    uint32_t fn;
};

// Extra payload for `dist_unary`: a one-parameter distribution function
// ($dist_exponential / $dist_poisson / $dist_chi_square / $dist_t, LRM
// §20.15.2). The seed word is the instruction's op.
struct DistUnaryInfo {
    // The distribution parameter (mean / degrees of freedom).
    Index p1;
    // ir::DistOp value.
    uint32_t fn;
};

// Extra payload for `dist_binary`: a two-parameter distribution function
// ($dist_uniform / $dist_normal / $dist_erlang, LRM §20.15.2) or seeded
// $random (§20.15.1, Uniform over the full int32 span). The seed word is the
// instruction's op.
struct DistBinaryInfo {
    // First distribution parameter.
    Index p1;
    // Second distribution parameter.
    Index p2;
    // ir::DistOp value.
    uint32_t fn;
};

// `SformatInfo::fmt_value` / `SformatfInfo::fmt_value` is absent: the format is
// the constant bytes at `fmt`, validated and %p-expanded at lower time.
inline constexpr Index kNoFormatValue = static_cast<Index>(~uint32_t{ 0 });

// Design ticks per the calling module's time unit -- the multiplier a %t operand
// needs (LRM §20.4.3) -- carried as two words rather than one uint64_t: an extra
// payload must have no padding (see the ExtraPayload concept), and an 8-byte
// member would introduce some in the odd-worded SformatfInfo.
struct TickScale {
    uint32_t lo;
    uint32_t hi;

    uint64_t value() const {
        return (uint64_t{ hi } << 32) | uint64_t{ lo };
    }

    static TickScale of(uint64_t v) {
        return TickScale{ static_cast<uint32_t>(v), static_cast<uint32_t>(v >> 32) };
    }
};

// Extra payload for `sformat`: $sformat / $swrite (LRM §21.3.3) format the value
// args per the packed format-string bytes at `fmt` (`fmt_len` bytes) and store the
// result into the destination string lvalue `dst`. `args` is the value-operand
// slice the specifiers consume.
struct SformatInfo {
    // Destination string lvalue.
    Index dst;
    // First extra word of the packed format-string bytes.
    ExtraIndex fmt;
    // Format-string length in bytes.
    uint32_t fmt_len;
    // Value operands consumed by the format specifiers.
    ExtraSlice args;
    // As DisplayInfo::signs.
    ExtraSlice signs;
    // The format as a runtime STRING VALUE, for the $sformat form LRM §21.3.3
    // exempts from the literal-format rule; kNoFormatValue on the ordinary path,
    // where `fmt` / `fmt_len` carry the text instead. Never both.
    Index fmt_value;
    // Only read with `fmt_value`: with a constant format the frontend has already
    // scaled every %t operand (lower/Assign.cpp scale_to_ticks).
    TickScale tick_scale;
};

// Extra payload for `sformatf`: $sformatf (LRM §21.3.3) formats the value args
// per the packed format-string bytes at `fmt` (`fmt_len` bytes) and yields a
// new string value (the instruction's string temp).
struct SformatfInfo {
    // First extra word of the packed format-string bytes.
    ExtraIndex fmt;
    // Format-string length in bytes.
    uint32_t fmt_len;
    // Value operands consumed by the format specifiers.
    ExtraSlice args;
    // As DisplayInfo::signs.
    ExtraSlice signs;
    // As SformatInfo::fmt_value.
    Index fmt_value;
    // As SformatInfo::tick_scale.
    TickScale tick_scale;
};

// Extra payload for `fscanf` / `sscanf` (LRM §21.3.4): parse `source` per the
// packed format-string bytes at `fmt` (`fmt_len` bytes) into the output lvalues
// `args`, returning the conversion count. The tag says what `source` is: an FD
// value (Fscanf) or a packed-ASCII string value the backend spills (Sscanf).
struct ScanfInfo {
    // First extra word of the packed format-string bytes.
    ExtraIndex fmt;
    // Format-string length in bytes.
    uint32_t fmt_len;
    // Source operand: an FD value (Fscanf) or a packed string value (Sscanf).
    Index source;
    // Output lvalue operands, one per conversion, in order.
    ExtraSlice args;
    // First extra word of the packed conversion characters, one byte per output in
    // `args`: the conversion each is scanned by (`d`, `s`, ...).
    ExtraIndex convs;
};

// Extra payload for `fread_mem`: $fread(mem, fd[, start[, count]]) reads raw bytes
// into the unpacked array `mem` names (LRM 21.3.4.4). The fd value is the
// instruction's `op`; `target`, `type`, `slice_base`, `slice_end`, `base_type` and
// `slice` name the array exactly as ReadMemInfo does, and `start` / `count` are
// optional address / word-count operands (valid per has_*) over its highest dimension.
struct FreadMemInfo {
    // The array lvalue the load names, or the one an indexed slice selects from.
    Index target;
    // Optional first-address and max-word-count operands.
    Index start;
    Index count;
    // The base value of an indexed slice, or the first index of a queue slice; unused
    // unless `slice` is not kMemSliceNone.
    Index slice_base;
    // The last index of a queue slice; unused unless `slice` is kMemSliceQueue.
    Index slice_end;
    // The UnpackedArray type of the array the load fills.
    Ref type;
    // The UnpackedArray type of `target` for an indexed slice, else unused.
    Ref base_type;
    // Whether the start / count operands are present.
    uint32_t has_start;
    uint32_t has_count;
    // kMemSliceNone, kMemSliceUp (`+:`), kMemSliceDown (`-:`) or kMemSliceQueue.
    uint32_t slice;
};

// Extra payload for `test_plusargs`: $test$plusargs(str) (LRM §21.6). `str` is
// the packed query-string bytes (a compile-time-literal argument; a runtime
// string operand is a documented gap, see lower/SystemTasks.cpp).
struct TestPlusArgsInfo {
    // First extra word of the packed query-string bytes.
    ExtraIndex str;
    // Query-string length in bytes.
    uint32_t str_len;
};

// Extra payload for `value_plusargs`: $value$plusargs(user_string, var) (LRM
// §21.6). `prefix` is the plusarg_string portion of user_string (everything
// before the trailing `%conv`); `conv` is the lowercase format character
// (d/o/b/h/s — e/f/g are a documented gap, real conversion needs the same
// ASCII->real scan $fscanf/$sscanf's own %f/%e/%g gap needs). The
// instruction's `op` (in the enclosing op_extra payload) is the output lvalue,
// and may be a `string` object: `s` stores the plusarg remainder verbatim, a
// numeric conversion the converted value cast to string (LRM 6.16).
struct ValuePlusArgsInfo {
    // First extra word of the packed plusarg_string prefix bytes.
    ExtraIndex prefix;
    // Prefix length in bytes.
    uint32_t prefix_len;
    // Lowercase format conversion character ('d'/'o'/'b'/'h'/'s').
    uint32_t conv;
};

// Extra payload for `timeformat`: a $timeformat system task. `units`,
// `precision`, and `min_width` are value operands (general runtime rvalues); the
// suffix string is appended after the formatted number. It is a literal packed
// little-endian (4 chars per u32 word) at `suffix` for `suffix_len` bytes, unless
// `suffix_value` is not kNoFormatValue: then it is that string value operand.
struct TimeFormatInfo {
    // Time-unit exponent operand (10^units seconds).
    Index units;
    // Fractional-digit count operand.
    Index precision;
    // Minimum field width operand (right-justifies the number + suffix).
    Index min_width;
    // First extra word of the packed suffix bytes.
    ExtraIndex suffix;
    // Suffix length in bytes.
    uint32_t suffix_len;
    // A string operand holding the suffix, or kNoFormatValue for the literal.
    Index suffix_value;
};

// Extra payload for `str_putc`: s[i] = c / s.putc(i, c). The string lvalue is
// the op; these are the index and character value operands.
struct StrPutcInfo {
    // Character position operand.
    Index index;
    // Character value operand (low 8 bits used).
    Index ch;
};

// Extra payload for `str_substr`: s.substr(i, j). The source string is the op;
// these are the inclusive start / end position operands.
struct StrSubstrInfo {
    // First selected position operand.
    Index i;
    // Last selected position operand (inclusive).
    Index j;
};

// One row of an enum's name table: a member value (low 64 bits) and its source
// name, packed little-endian at `name_at` for `name_len` bytes.
struct EnumNameEntry {
    // First extra word of the member value's must-plane bytes ((width+7)/8 bytes,
    // little-endian). Stored as bytes rather than a word so a base wider than 64
    // bits round-trips.
    ExtraIndex val_at;
    // Member value length in bytes ((width+7)/8), identical across all entries.
    uint32_t val_len;
    // First extra word of the packed name bytes.
    ExtraIndex name_at;
    // Name length in bytes.
    uint32_t name_len;
};

// Extra payload for `enum_name`: the enum's member table, a run of back-to-back
// EnumNameEntry records the runtime scans for a value match.
struct EnumNameInfo {
    // The member rows, as back-to-back EnumNameEntry records.
    ExtraSlice entries;
    // 1 when a value matching no member renders as a decimal leaf rather than ""
    // — LRM 21.2.1.6's rule for `%p` of an enum, against LRM 6.19.2's "" for
    // `.name()`.
    uint32_t fmt_fallback;
    // Nonzero when the enum's base type is signed, so the decimal fallback prints
    // a negative value with its sign.
    uint32_t is_signed;
};

// One member of a tagged union's name table, in tag order (its slang
// `fieldIndex`), so a report can name the tag a union actually holds.
struct TaggedNameEntry {
    // First extra word of the packed name bytes.
    ExtraIndex name_at;
    // Name length in bytes.
    uint32_t name_len;
};

// Extra payload for `tagged_check`: everything the LRM 11.9 diagnostic needs
// about one guarded tagged-union member access. All of it is compile-time; only
// the tag value itself arrives as the instruction's operand.
struct TaggedCheckInfo {
    // fieldIndex of the accessed member — the one tag value this access is
    // consistent with (LRM 11.9).
    uint32_t expected;
    // 1 for an assignment, 0 for a read. LRM 11.9 makes both an error and the
    // report names which one happened.
    uint32_t is_write;
    // Packed name bytes of the accessed member.
    ExtraIndex name_at;
    uint32_t   name_len;
    // Every member name in tag order, as back-to-back TaggedNameEntry records.
    ExtraSlice names;
};

// One member of a tagged union's `%p` format table, in tag order.
struct TaggedFmtEntry {
    // First extra word of the packed member name bytes.
    ExtraIndex name_at;
    // Name length in bytes.
    uint32_t name_len;
    // The member's own payload width in bits, which is what LRM 21.2.1.6 prints
    // ("the currently valid element") rather than the union's full payload region.
    // Zero for a `void` member, whose tag prints with no `:value` at all.
    uint32_t width;
    // Nonzero when the member's type is signed, so its decimal payload prints with
    // a sign (21.2.1.6 prints a singular element as it would print unformatted).
    uint32_t is_signed;
};

// Extra payload for `tagged_fmt_p`: what the runtime needs to render a tagged
// union as LRM 21.2.1.6's `tag:value`. The active member is only known at run
// time, so unlike a struct this cannot be expanded to literal text at lower time.
struct TaggedFmtInfo {
    // Total width of the flat {tag, gap, payload} value.
    uint32_t width;
    // High discriminant bits; 0 for a single-member tagged union.
    uint32_t tag_bits;
    // One entry per member, in tag order, as back-to-back TaggedFmtEntry records.
    ExtraSlice members;
};

// Which 4-state bit values a CountBits op tallies (LRM 20.9 $countbits control
// bits). Bits are OR-combined into CountBitsInfo::mask; $countones is CountOne
// alone, $isunknown is CountX | CountZ.
enum CountBitsClass : uint32_t {
    CountZero = 1u << 0,
    CountOne  = 1u << 1,
    CountX    = 1u << 2,
    CountZ    = 1u << 3,
};

// Extra payload for `count_bits`: the operand is the op; this selects which
// per-bit 4-state values are counted (a CountBitsClass OR-mask).
struct CountBitsInfo {
    // OR of CountBitsClass bits.
    uint32_t mask;
};

// Extra payload for `wait`: one (signal, edge) event of an intra-body event
// control. A `@(a or posedge b)` wait carries several of these in a row.
struct WaitEdge {
    // Signal whose change can wake the process.
    Signal signal;
    // Edge to wait for (ir::Edge value).
    uint32_t edge;
    // For an EVENT wait only: the SSA value of the event handle to park on, which
    // may name any object (an array element, a class property, a formal), not just
    // the one `signal` declares. kNoWaitHandle when the wait names a signal
    // directly -- including a plain `@(e)` on a declared event, which resolves
    // through `signal` so the common case stays a folded constant address.
    //
    // Index{0} is a real instruction, so the sentinel is the max value, like
    // kNoDisableTarget -- and it is the DEFAULT, so every existing construction
    // site (which uses designated initializers naming only signal and edge) keeps
    // meaning "no handle" instead of silently naming instruction 0.
    Index handle = static_cast<Index>(~uint32_t{ 0 });
    // For a wait on a member reached through a VIRTUAL INTERFACE (LRM 25.9): the
    // SSA value of the handle. `signal` is then a representative of the member and
    // this names the instance whose waiter list the park goes onto. Same sentinel
    // and same defaulting rule as `handle`, with which it is mutually exclusive.
    Index inst = static_cast<Index>(~uint32_t{ 0 });
};

// `WaitEdge::handle` is absent: this wait names its signal directly.
inline constexpr Index kNoWaitHandle = static_cast<Index>(~uint32_t{ 0 });

// Extra payload for `wait`: the list of events the process suspends on. The
// process wakes when ANY listed (signal, edge) fires. `events` is a run of
// packed WaitEdge records (each two words wide) in the extra buffer.
struct WaitInfo {
    // The (signal, edge) events, as back-to-back WaitEdge records.
    ExtraSlice events;
};

// Extra payload for `event_trigger_nb_delayed` (`->> #d e`): the target event
// signal. The delay (in wheel ticks) is the instruction's `op` operand.
// Extra payload for `event_trigger_nb_event` (`->> @(x) e`): the edge to watch and
// the `repeat (n)` countdown. The event handle is the instruction's `op` operand.
struct EventDetachInfo {
    // Signal whose edge matures the subscription.
    Signal signal;
    // Edge to watch (ir::Edge value).
    uint32_t edge;
    // Number of occurrences before the trigger fires (1 for the bare form).
    uint32_t count;
};

static_assert(ExtraPayload<ExtraSlice>);
static_assert(ExtraPayload<CallInfo>);
static_assert(ExtraPayload<TaskCallInfo>);
static_assert(ExtraPayload<VirtualCallInfo>);
static_assert(ExtraPayload<ForkInfo>);
static_assert(ExtraPayload<Select>);
static_assert(ExtraPayload<PartSelect>);
static_assert(ExtraPayload<DynPartSelect>);
static_assert(ExtraPayload<ElemSelect>);
static_assert(ExtraPayload<ArrSlice>);
static_assert(ExtraPayload<MemberSelect>);
static_assert(ExtraPayload<AggCopyInfo>);
static_assert(ExtraPayload<AggEqInfo>);
static_assert(ExtraPayload<InsideSetInfo>);
static_assert(ExtraPayload<DynArrayArg>);
static_assert(ExtraPayload<DynArrayNewInitInfo>);
static_assert(ExtraPayload<QueueArg>);
static_assert(ExtraPayload<QueueInsertInfo>);
static_assert(ExtraPayload<QueueSliceInfo>);
static_assert(ExtraPayload<AssocArg>);
static_assert(ExtraPayload<ReadMemInfo>);
static_assert(ExtraPayload<Regions>);
static_assert(ExtraPayload<LoopInfo>);
static_assert(ExtraPayload<SwitchArm>);
static_assert(ExtraPayload<SwitchInfo>);
static_assert(ExtraPayload<DisplayInfo>);
static_assert(ExtraPayload<FinishInfo>);
static_assert(ExtraPayload<CaseViolInfo>);
static_assert(ExtraPayload<StrobePendInfo>);
static_assert(ExtraPayload<ExpectInfo>);
static_assert(ExtraPayload<RandcInfo>);
static_assert(ExtraPayload<SeverityInfo>);
static_assert(ExtraPayload<FseekInfo>);
static_assert(ExtraPayload<RealMathBinaryInfo>);
static_assert(ExtraPayload<DistUnaryInfo>);
static_assert(ExtraPayload<DistBinaryInfo>);
static_assert(ExtraPayload<SformatInfo>);
static_assert(ExtraPayload<SformatfInfo>);
static_assert(ExtraPayload<ScanfInfo>);
static_assert(ExtraPayload<FreadMemInfo>);
static_assert(ExtraPayload<TimeFormatInfo>);
static_assert(ExtraPayload<WaitEdge>);
static_assert(ExtraPayload<WaitInfo>);
static_assert(ExtraPayload<StrPutcInfo>);
static_assert(ExtraPayload<StrSubstrInfo>);
static_assert(ExtraPayload<EnumNameEntry>);
static_assert(ExtraPayload<EnumNameInfo>);
static_assert(ExtraPayload<TaggedNameEntry>);
static_assert(ExtraPayload<TaggedCheckInfo>);
static_assert(ExtraPayload<TaggedFmtEntry>);
static_assert(ExtraPayload<TaggedFmtInfo>);
static_assert(ExtraPayload<CountBitsInfo>);
static_assert(ExtraPayload<TestPlusArgsInfo>);
static_assert(ExtraPayload<ValuePlusArgsInfo>);

// The VCD control a `dump_control` performs: $dumpoff, $dumpon, $dumpall,
// $dumpflush (payload: imm).
enum class DumpCtl : uint32_t {
    Off,
    On,
    All,
    Flush,
};

struct Inst {
    // The opcodes, one row each in Opcodes.def.
    enum class Tag : uint8_t {
#define OPCODE(tag, ...) tag,
#include "Opcodes.def"
#undef OPCODE
    };

    // Which union member a tag activates. Drives payload_kind() / operands().
    enum class PayloadKind : uint8_t {
        None,
        // The label member: a lexical branch target, not an SSA operand.
        Label,
        // The u64 scale member (sim_time). No SSA operands.
        Scale,
        // The u32 imm member: a tag-defined immediate. No SSA operands.
        Imm,
        Ref,
        Signal,
        Unary,
        Binary,
        OpType,
        Arg,
        Local,
        Repl,
        // The op_imm member: one operand plus a 32-bit immediate.
        OpImm,
        OpExtra,
        Extra,
        Call,
        CallVirtual,
        TaskCall,
        Display,
        // The op_extra member with a DisplayInfo record: op is the descriptor.
        FDisplay,
        TimeFormat,
        Wait,
        Sformat,
        Sformatf,
        Scanf,
        Severity,
    };

    union Payload {
        // Inactive / nullary placeholder.
        uint32_t none;
        // Label of the enclosing NamedBlock a `disable` leaves (disable). Not an
        // operand: the target is a lexical region, resolved by the backend
        // against the stack of blocks it is currently inside.
        uint32_t label;
        // Time-unit multiplier for sim_time: $time returns the wheel tick count
        // rounded down by this to the calling module's time unit. 1 == unitless.
        uint64_t scale;
        // Tag-defined immediate with no operand (dump_control's DumpCtl).
        uint32_t imm;
        // Interned constant value (constant).
        Ref ref;
        // Module signal handle (signal).
        Signal signal;
        // Single operand (load, bnot, lnot, red_*, ret).
        Index unary;
        // Two operands (arithmetic, bitwise, shift, compare, store, bit_select).
        struct {
            // Left operand.
            Index l;
            // Right operand.
            Index r;
        } binary;
        // Operand plus a target type (resize).
        struct {
            // Value being converted.
            Index op;
            // Target type.
            Ref type;
        } op_type;
        // Parameter position plus its type (arg).
        struct {
            // Zero-based argument position.
            uint32_t position;
            // Parameter type.
            Ref type;
        } arg;
        // Function-frame local slot index plus its type (local).
        struct {
            // Index into the function's local table / frame layout.
            uint32_t index;
            // Storage type of the local.
            Ref type;
        } local;
        // Replicated value plus a constant count (repl).
        struct {
            // Value being replicated.
            Index value;
            // Replication count.
            uint32_t count;
        } repl;
        // One operand plus a 32-bit immediate (real_math_unary's RealMathOp,
        // stream_reverse's slice size).
        struct {
            // The operand value.
            Index op;
            // Tag-defined immediate.
            uint32_t imm;
        } op_imm;
        // Primary operand plus a handle to an extra struct (select, part_select, cond).
        struct {
            // Condition / base operand.
            Index op;
            // Handle to the op's extra payload.
            ExtraIndex extra;
        } op_extra;
        // Handle to a variable-length operand slice (concat) or to a tag's
        // extra record with no primary operand (loop, call, display, wait,
        // timeformat, ...). The record type is selected by the tag's
        // PayloadKind.
        ExtraIndex extra;
    };

    // Discriminant selecting the active payload member.
    Tag tag;
    // Per-tag operand data.
    Payload payload;
};

static_assert(sizeof(Inst::Payload) <= 8, "payload must stay compact");
static_assert(std::is_trivially_copyable_v<Inst::Payload>);

// Static, unconditional per-opcode classification. Consolidates classifications
// that were previously separate lists which could -- and did -- drift.
//
// Only UNCONDITIONAL properties belong here. Several real classifications are
// operand- or payload-dependent (a `Severity` disqualifies a thunk only when its
// `defer` flag is set; a `Store` only when its target is in the process's own
// sensitivity list), and those stay as explicit code in the analysis rather than
// being flattened into a lie here. z-absorption is not here either: the value sweep
// (Analysis.cpp) already switches on every tag to say how each op propagates z.
//
// Five independent questions: none is the inverse of another. Where false is the
// refusing answer (`pure`, `synthesizable`) a new opcode should keep it until shown
// otherwise.
struct TagInfo {
    // Pure: no effect beyond producing a value, and deterministic. This is the
    // comb-fusion purity WHITELIST: a spurious re-execution of a pure body is
    // unobservable, which is what makes combinational fusion legal
    // (docs/design/comb-logic.md). False is the safe answer.
    bool pure = false;

    // Unconditionally disqualifies a process from coroutine elision (thunk
    // lowering). This is a BLACKLIST and is NOT the inverse of `pure`: false leaves
    // the opcode eligible. Keeping the two polarities apart is deliberate -- `pure`
    // fails closed because mis-fusing is a correctness bug, while thunk elision is a
    // shape restriction whose violations are enumerable. Do not merge them.
    bool blocks_thunk = false;

    // The park stores 0 into the process's wake word before it suspends, so that the word
    // reads "not queued" and a waker of the park's own queue pushes the process
    // (BodyEmitter::emit_arm_wake_word). Implies `blocks_thunk`.
    //
    // A process whose body holds one cannot be subscribed statically
    // (docs/design/scheduler-rules.md S1, B51): its static entry tests the same word, finds
    // it armed at this park and resumes the process there, for an event the park does not
    // name. Such a process waits for its leading list at its head instead, like any
    // `forever begin @(list) ... end` (DesignEmitter::waits_at_head). A park that leaves the word
    // set -- a `#delay`, a join, a task call -- does not arm it.
    //
    // What fails closed is the assert in BodyEmitter::emit_arm_wake_word, which fires when a
    // statically subscribed body reaches an arming park that the table does not name.
    bool arms_wake = false;

    // Can park the process mid-body: execution may stop here and resume later, or never
    // (the run ends, a `kill` or a remote `disable` lands while parked). Implies
    // `blocks_thunk`. The backend polls for an abort after one (BodyEmitter::emit_resume_polls),
    // and branch feedback counts the activations that continue past one
    // (docs/design/feedback.md).
    bool suspends = false;

    // Maps to hardware. This is the process-legalization WHITELIST: false makes the
    // process unsynthesizable rather than silently legalizing into the wrong thing,
    // the same fail-safe polarity as `pure`.
    //
    // A float op is `pure` and not synthesizable; `Store` is neither pure nor
    // thunk-blocking and IS synthesizable.
    //
    // "Synthesizable" here is per-opcode and structural only. Shape restrictions
    // that depend on operands rather than the opcode -- a loop whose bound is not
    // static, a call that cannot be inlined -- are the legalizer's job, not this
    // table's.
    bool synthesizable = false;
};

// The effect combinations the opcodes have.
namespace fx {
inline constexpr TagInfo none{};
// Comb-fusible dataflow with no hardware form.
inline constexpr TagInfo pure{ .pure = true };
// Ordinary hardware dataflow.
inline constexpr TagInfo synth{ .pure = true, .synthesizable = true };
// Synthesizable but not pure: the assignments and the accessors they assign through.
inline constexpr TagInfo hw{ .synthesizable = true };
inline constexpr TagInfo blocks{ .blocks_thunk = true };
// A park that leaves the wake word set.
inline constexpr TagInfo parks{ .blocks_thunk = true, .suspends = true };
// A park that arms the wake word.
inline constexpr TagInfo arms{ .blocks_thunk = true, .arms_wake = true, .suspends = true };
} // namespace fx

// What Opcodes.def states about one opcode.
struct OpcodeInfo {
    // Mnemonic in printed IR.
    const char*       name;
    Inst::PayloadKind payload;
    TagInfo           effects;
};

// Indexed by Inst::Tag.
inline constexpr OpcodeInfo opcode_table[] = {
#define OPCODE(tag, name, payload, effects) { name, Inst::PayloadKind::payload, effects },
#include "Opcodes.def"
#undef OPCODE
};

// A thunk body has no frame to park.
static_assert(std::ranges::all_of(opcode_table, [](const OpcodeInfo& op) {
    return op.effects.blocks_thunk || (!op.effects.suspends && !op.effects.arms_wake);
}));

// Maps an instruction tag to the active payload union member.
constexpr Inst::PayloadKind payload_kind(Inst::Tag tag) {
    return opcode_table[static_cast<size_t>(tag)].payload;
}

// Short mnemonic for an instruction tag (snake_case).
constexpr const char* tag_name(Inst::Tag tag) {
    return opcode_table[static_cast<size_t>(tag)].name;
}

constexpr TagInfo tag_info(Inst::Tag tag) {
    return opcode_table[static_cast<size_t>(tag)].effects;
}

// How Ir::operands() reads the SSA operands of a PayloadKind::Extra tag.
//
// PayloadKind says which union member a tag activates, but every Extra tag
// activates the same one (`extra`) while pointing at a different record, so it
// cannot say how to decode that record. This table supplies the missing half.
// Guessing is unsound: an ExtraSlice is a {start, end} pair, so decoding a
// record that is not one yields a span over unrelated words -- either far out
// of bounds (FinishInfo's {banner, banner_len} with len < banner wraps to a
// huge count) or, worse, quietly in bounds and meaningless (ForkInfo's
// children are FunctionIds, LoopInfo's cond is a region).
enum class ExtraOperandShape : uint8_t {
    // Not an Extra-payload tag; operands come from the payload member instead.
    // Never observed for a real Extra tag -- see the static_assert below.
    NotExtra,
    // The record holds no SSA operands: regions, FunctionIds, packed bytes or
    // constants only.
    None,
    // `extra` is a bare ExtraSlice that is itself the operand run.
    SliceIsOperands,
    // `extra` is a StrengthResInfo whose `values` slice is the operand run.
    StrengthResValues,
    // `extra` is a ForkInfo whose `args` slice is the operand run (the captured
    // frame lvalues each child aliases); `children` are FunctionIds, not operands.
    ForkArgs,
    // `extra` is a ProcCtlInfo whose `args` slice is the operand run (the receiver
    // handle, then any value argument); the op selector and result type are not.
    ProcArgs,
    // `extra` is a SyncInfo whose `args` slice is the operand run (the queue's
    // head-word and tail-word lvalues); the site id and op selector are not.
    SyncArgs,
    // `extra` is a CoverInfo whose `args` slice is the operand run (the covergroup
    // handle, then the op's value arguments); the type index, coverpoint index, op
    // selector and result type are not.
    CoverArgs,
};

// Constexpr for the same reason as payload_kind(): operand walks inline it.
constexpr ExtraOperandShape extra_operand_shape(Inst::Tag tag) {
    using T = Inst::Tag;
    using S = ExtraOperandShape;
    switch (tag) {
        case T::Concat:
        case T::WireRes:
        case T::WandRes:
        case T::WorRes:
            return S::SliceIsOperands;
        case T::StrengthRes:
            return S::StrengthResValues;
        // fork: the children are FunctionIds, but the captured frame lvalues a
        // child aliases through its ref formals ARE operands (ForkInfo::args).
        case T::Fork:
            return S::ForkArgs;
        // process control: the receiver handle and any value argument are operands;
        // the op selector and result type are not.
        case T::ProcQuery:
        case T::ProcCtl:
        case T::ProcWait:
            return S::ProcArgs;
        // wait queue: the two queue-word lvalues are operands; the site and op are
        // not.
        case T::SyncWait:
        case T::SyncCtl:
            return S::SyncArgs;
        // functional coverage: the handle and the op's value arguments are operands;
        // the type / coverpoint indices and the op selector are not.
        case T::CoverQuery:
        case T::CoverCtl:
            return S::CoverArgs;
        // loop: the predicate and regions are not top-level operands (the
        // predicate is defined inside the cond region, walked via region()).
        case T::Loop:
        // named_block: a body region and a label, no operands.
        case T::NamedBlock:
        // strobe_pend / monitor_set / reactive_pend: the target is a FunctionId;
        // the deferred body re-evaluates its own args.
        case T::StrobePend:
        case T::ReactivePend:
        case T::MonitorSet:
        // expect_wait: a monitor index only.
        case T::ExpectWait:
        // iface_ref: a scope id only.
        case T::IfaceRef:
        // finish / case_viol / test_plusargs: banner / query bytes only.
        case T::Finish:
        case T::CaseViol:
        case T::TestPlusArgs:
            return S::None;
        default:
            return S::NotExtra;
    }
}

// A new Extra tag must be classified above. The default arm is deliberately
// safe rather than exhaustive -- listing all 200-odd non-Extra tags would just
// restate payload_kind() -- so this is what turns forgetting one into a build
// break instead of a fabricated operand span.
constexpr bool extra_operand_shapes_total() {
    for (unsigned v = 0; v < std::size(opcode_table); ++v) {
        const auto tag = static_cast<Inst::Tag>(v);
        if (payload_kind(tag) == Inst::PayloadKind::Extra && extra_operand_shape(tag) == ExtraOperandShape::NotExtra) {
            return false;
        }
    }

    return true;
}

static_assert(extra_operand_shapes_total(), "every PayloadKind::Extra tag needs an extra_operand_shape() case");

// Operands a tag carries that `Ir::operands` cannot put in its single span.
//
// operands() returns one `std::span`, so a tag whose variadic run lives in the
// extra buffer cannot also expose a scalar that lives elsewhere -- the two are
// not contiguous and copying the run out is the cost the zero-copy view exists
// to avoid. Seven tags are in that position. This table names what each one keeps
// back, and `Ir::for_each_operand` visits it, so a walk that must see every use
// (def-use, liveness, DCE) has a total interface while the span stays fast.
//
// Two tails are CONDITIONAL -- WaitHandles (an edge may name its signal directly)
// and SformatfFmt (the format is a value only for the runtime-format form) -- so
// a tail-classified tag does not always contribute an operand.
enum class ExtraOperandTail : uint8_t {
    // operands() is already total for this tag.
    None,
    // + payload.op_extra.op: the file descriptor of fdisplay / monitor_emit,
    // whose variadic value args occupy the span.
    Descriptor,
    // + SformatInfo::dst: $sformat's destination lvalue. An lvalue IS an
    // operand by this codebase's convention -- Store's lhs, AggCopy's op/src
    // and every queue handle are all reported. Plus SformatInfo::fmt_value when
    // the format is a runtime string value rather than constant bytes.
    SformatDst,
    // + SformatfInfo::fmt_value, when $sformatf's format is a runtime string
    // value. $sformatf has no destination operand -- its result IS the value --
    // so this is the whole tail.
    SformatfFmt,
    // + ScanfInfo::source: the string or descriptor being scanned. The span
    // holds the output lvalues.
    ScanfSource,
    // + InsideSetInfo::values and ::ranges: `inside`'s member and [lo:hi]
    // range operands, two slices, neither of which is the span (which holds
    // only the selector, payload.op_extra.op).
    InsideSetMembers,
    // + WaitInfo::events[k].handle for each event edge that carries one. The
    // handles are strided three words apart inside the packed WaitEdge run, so
    // they are not a slice and cannot be a span.
    WaitHandles,
    // + SeverityInfo::path, when the report's banner names the instance it is
    // made in: an InstPath value, read at run time.
    SeverityPath,
    // + ReadMemInfo::slice_base / FreadMemInfo::slice_base: the runtime base of an
    // indexed slice of the array a memory task loads, when it has one, and with
    // ::slice_end the last index of a slice of a queue. The span holds the filename or
    // descriptor, the target lvalue and the optional address operands.
    MemSliceBase,
};

// Constexpr for the same reason as extra_operand_shape(): operand walks inline
// it. Same fail-closed shape too -- a short case list plus a default, with the
// static_assert below turning a missed tag into a build break.
constexpr ExtraOperandTail extra_operand_tail(Inst::Tag tag) {
    using T = Inst::Tag;
    using E = ExtraOperandTail;
    switch (tag) {
        case T::FDisplay:
        case T::MonitorEmit:
            return E::Descriptor;
        case T::Sformat:
            return E::SformatDst;
        case T::Fscanf:
        case T::Sscanf:
            return E::ScanfSource;
        case T::Sformatf:
            return E::SformatfFmt;
        case T::InsideSet:
            return E::InsideSetMembers;
        case T::Wait:
            return E::WaitHandles;
        case T::Severity:
            return E::SeverityPath;
        case T::ReadMem:
        case T::FreadMem:
            return E::MemSliceBase;
        default:
            return E::None;
    }
}

// Four of the five tails are implied by the payload kind, so they can be
// checked as a biconditional: a new tag on PayloadKind::FDisplay / Sformat /
// Sformatf / Scanf fails the build until it is classified, and a tag wrongly
// given one of those tails fails too. InsideSetMembers is tag-specific
// (InsideSet shares PayloadKind::OpExtra with ~40 others), so it gets the
// one-way check.
constexpr bool extra_operand_tails_total() {
    for (unsigned v = 0; v < std::size(opcode_table); ++v) {
        const auto tag  = static_cast<Inst::Tag>(v);
        const auto tail = extra_operand_tail(tag);
        const auto kind = payload_kind(tag);

        if ((kind == Inst::PayloadKind::FDisplay) != (tail == ExtraOperandTail::Descriptor)) {
            return false;
        }
        if ((kind == Inst::PayloadKind::Sformat) != (tail == ExtraOperandTail::SformatDst)) {
            return false;
        }
        if ((kind == Inst::PayloadKind::Scanf) != (tail == ExtraOperandTail::ScanfSource)) {
            return false;
        }
        if ((kind == Inst::PayloadKind::Sformatf) != (tail == ExtraOperandTail::SformatfFmt)) {
            return false;
        }
        if ((kind == Inst::PayloadKind::Severity) != (tail == ExtraOperandTail::SeverityPath)) {
            return false;
        }
        if (tail == ExtraOperandTail::InsideSetMembers && tag != Inst::Tag::InsideSet) {
            return false;
        }
        if (tail == ExtraOperandTail::MemSliceBase && tag != Inst::Tag::ReadMem && tag != Inst::Tag::FreadMem) {
            return false;
        }
    }

    return true;
}

static_assert(extra_operand_tails_total(),
              "a tag on PayloadKind::FDisplay / Sformat / Sformatf / Scanf needs its "
              "extra_operand_tail() case");

// Whether `tag` converts an integral value to another width or domain without
// otherwise changing it: the instructions a pass looks through to find the value.
constexpr bool is_conversion(Inst::Tag tag) {
    return tag == Inst::Tag::ZExt || tag == Inst::Tag::SExt || tag == Inst::Tag::Trunc || tag == Inst::Tag::ToFour ||
           tag == Inst::Tag::ToTwo;
}

// A read-only window onto the columns of a body, finished or still growing:
// what value typing (Typing.h) reads, so an `Ir` and a `Builder` are typed by
// the same function. Views do not own; they are valid until the body they
// look at changes.
struct IrView {
    std::span<const Inst::Tag>     tags;
    std::span<const Inst::Payload> payloads;
    std::span<const uint32_t>      extra;

    Inst::Tag tag(Index i) const {
        return tags[static_cast<uint32_t>(i)];
    }

    const Inst::Payload& payload(Index i) const {
        return payloads[static_cast<uint32_t>(i)];
    }

    template<ExtraPayload T>
    T extra_data(ExtraIndex at) const {
        return decode_extra<T>(extra, at);
    }

    std::span<const Index> region(ExtraSlice r) const {
        return decode_slice(extra, r);
    }
};

// A family of cross-table handles an IR body carries (Ir::rebased).
enum class HandleFamily : uint8_t {
    // Signal, wherever a body names one for its storage.
    Signal,
    // Signal that names only a layout: some instance's member, standing for
    // that member of whichever instance a virtual interface handle supplies
    // (IfaceMember::signal, Function::ctx_member; LRM 25.9).
    Layout,
    // FunctionId: callees, fork children, deferred bodies.
    Function,
    // IfaceInst::scope: an interface instance an IfaceRef names.
    IfaceScope,
    // Assertion monitor index (ExpectInfo, ExpectWake).
    Monitor,
    // Covergroup type index (CoverInfo::type_idx).
    CoverType,
    // `disable` target id; kNoDisableTarget is never mapped.
    DisableTarget,
};

// Maps the cross-table handles of a body onto another set of tables. A unit's
// bodies (Design.h) name the unit's own tables: flatten maps them onto the flat
// module's, and partition maps a flat module's onto a unit's, creating extern
// declarations as it goes -- hence non-const.
class HandleMapper {
public:
    virtual ~HandleMapper() = default;

    virtual uint32_t map(HandleFamily family, uint32_t handle) = 0;
};

// What the scheduler trace needs to know about a store that belongs to a force or a
// procedural `assign` (LRM 10.6; docs/design/scheduler-trace.md, rule R14). The state
// of an override lives in hidden signals the frontend lowers (a variable's `<var>$force_site`
// and `<var>$assign_site`, the `active` flag of a net's force site), and the value it gives
// is stored by plain stores, so the backend cannot tell the stores that begin, end and apply
// an override from any other store. The frontend marks them, by instruction index in a
// sparse table of the body (Ir::override_mark), the way a construct's end is recorded.
//
// A mark changes nothing about its store and names only instructions the body has anyway
// (lvalues the lowering emitted for the statement), never a signal handle: no analysis reads
// it, and a design's generated code is what it was without it. Only a backend that plants the
// trace (a build with CLOTHO_EXTRA_ASSERTS, SimulationConfig::trace_check) looks at one, to
// report an event after the store.
enum class OverrideKind : uint8_t {
    // The store writes the state signal that is its lvalue: a variable's `force_site` (a
    // `force` site's id, zero for `release`), its `assign_site` (an `assign` site's id, zero
    // for `deassign`), or the `active` flag of one force site of a net (1, zero for `release`).
    ForceState,
    AssignState,
    SiteState,
    // The store gives its lvalue the value the override holds: the statement that began it,
    // or the process that re-evaluates its right-hand side while it stays in force. A
    // ForceApply and an AssignApply target a variable and name the layer's state signal in
    // `state`; a SiteApply is the force statement's immediate store of its value into the net,
    // names the site's `active` flag in `state` and the signal that holds its forced value in
    // `shadow`.
    ForceApply,
    AssignApply,
    SiteApply,
    // The store is the net resolver's one store of a net that has force sites: the fold of
    // its drivers with every active site laid over it.
    Resolve,
};

struct OverrideMark {
    OverrideKind kind = OverrideKind::ForceState;
    // The lvalue of a state signal, an instruction before the store: ForceApply, AssignApply
    // and SiteApply. kNoIndex for the other kinds.
    Index state = kNoIndex;
    // The lvalue of the signal that holds the forced value, an instruction before the store:
    // SiteApply. kNoIndex for the other kinds.
    Index shadow = kNoIndex;

    bool operator==(const OverrideMark&) const = default;
};

// Immutable, finished process IR: a structure of arrays (parallel tag / payload
// / location columns indexed by Index) plus a flat extra side-table. The body
// is the root region. Constructed by Builder::finish(); default construction
// yields an inert empty body (no pool), so an Ir-holding record (Function,
// Process) can be slotted before its body is built and move-assigned later.
class Ir {
public:
    Ir() = default;

    // The columns value typing reads.
    IrView view() const {
        return { { tags_.data(), tags_.size() }, { payloads_.data(), payloads_.size() }, extra_raw() };
    }

    // Intern pool backing this IR's constant / type handles. Valid only on a
    // built Ir (Builder::finish()), never on a default-constructed one.
    const InternPool& pool() const {
        return *pool_;
    }

    // Total number of instructions across all regions.
    size_t inst_count() const {
        return tags_.size();
    }

    // A copy of this body with every cross-table handle (HandleFamily) mapped
    // through `m`. Instruction indices, constants and types are unchanged, so
    // the copy shares this body's pool. A default-constructed body (a slot never
    // built) copies as one.
    Ir rebased(HandleMapper& m) const;

    // Whether two bodies are the same instruction for instruction, handles,
    // locations and side tables included, over one pool. Payloads compare as
    // bytes, which Builder keeps fully initialized.
    bool operator==(const Ir& other) const;

    // End of the source construct an instruction came from, exclusive, or
    // SourceLoc{0} when unrecorded. Sparse on purpose: a 16-byte SourceSpan per
    // instruction is exactly what the note on SourceSpan rules out, and only a
    // diagnostic that UNDERLINES a construct rather than pointing at it needs
    // more than `loc`. The frontend records one for index expressions, so a
    // bounds report can highlight the whole index the user wrote.
    SourceLoc end(Index i) const {
        const auto it = ends_.find(static_cast<uint32_t>(i));
        return it == ends_.end() ? SourceLoc{ 0 } : it->second;
    }

    // The override fact recorded for the store `i`, or null. Sparse like `end`: only the
    // stores of a force or a procedural `assign` have one, so a design without either has
    // an empty table and the backend never looks.
    const OverrideMark* override_mark(Index i) const {
        const auto it = override_marks_.find(static_cast<uint32_t>(i));
        return it == override_marks_.end() ? nullptr : &it->second;
    }

    bool has_override_marks() const {
        return !override_marks_.empty();
    }

    // Every recorded fact, for the verifier and the printer.
    const ankerl::unordered_dense::map<uint32_t, OverrideMark>& override_marks() const {
        return override_marks_;
    }

    Inst::Tag tag(Index i) const {
        return tags_[static_cast<uint32_t>(i)];
    }

    const Inst::Payload& payload(Index i) const {
        return payloads_[static_cast<uint32_t>(i)];
    }

    // Opaque source location of an instruction.
    SourceLoc loc(Index i) const {
        return locs_[static_cast<uint32_t>(i)];
    }

    // The top-level instruction sequence of the process body.
    std::span<const Index> root() const {
        return index_slice(root_);
    }

    // The whole extra side-table, raw. For content hashing / serialization
    // (regions, operand runs, packed strings, records — byte-stable since the
    // padding-free ExtraPayload guarantee); typed access stays extra_data().
    std::span<const uint32_t> extra_raw() const {
        return { extra_.data(), extra_.size() };
    }

    // The instructions of a region (e.g. a cond's then/else branch), in order.
    std::span<const Index> region(ExtraSlice r) const {
        return index_slice(r);
    }

    // A slice of the extra table holding plain words rather than operands (the
    // per-operand flags of a format-family op).
    std::span<const uint32_t> words(ExtraSlice r) const {
        const auto a = static_cast<uint32_t>(r.start);
        return { extra_.data() + a, static_cast<uint32_t>(r.end) - a };
    }

    // Decode a struct previously written with Builder::add_extra.
    template<ExtraPayload T>
    T extra_data(ExtraIndex at) const {
        return decode_extra<T>(extra_raw(), at);
    }

    // Decode `len` raw bytes previously packed at `at` by Builder (little-endian,
    // 4 chars per word). Used for $display format strings.
    std::string extra_bytes(ExtraIndex at, uint32_t len) const {
        std::string s(len, '\0');
        const auto  base = static_cast<uint32_t>(at);
        for (uint32_t i = 0; i < len; ++i) {
            s[i] = static_cast<char>((extra_[base + i / 4] >> (8 * (i % 4))) & 0xff);
        }

        return s;
    }

    // The (signal, edge) events of a `wait` instruction's WaitInfo, in order,
    // viewed directly over the extra buffer: WaitEdge is two u32-sized fields
    // (ExtraPayload), so the packed records overlay the words exactly. Valid
    // while this Ir lives, like every other extra view.
    // The (signal, edge) triggers of a `store_nb_event` instruction's
    // StoreNbEventInfo, viewed directly over the extra buffer (see wait_edges).
    std::span<const IntraTrigger> intra_trigs(ExtraIndex info) const {
        const StoreNbEventInfo si     = extra_data<StoreNbEventInfo>(info);
        const auto             start  = static_cast<uint32_t>(si.trigs.start);
        constexpr uint32_t     stride = sizeof(IntraTrigger) / sizeof(uint32_t);
        const uint32_t         count  = (static_cast<uint32_t>(si.trigs.end) - start) / stride;

        return { reinterpret_cast<const IntraTrigger*>(extra_.data() + start), count };
    }

    std::span<const WaitEdge> wait_edges(ExtraIndex info) const {
        const WaitInfo     wi     = extra_data<WaitInfo>(info);
        const auto         start  = static_cast<uint32_t>(wi.events.start);
        constexpr uint32_t stride = sizeof(WaitEdge) / sizeof(uint32_t);
        const uint32_t     count  = (static_cast<uint32_t>(wi.events.end) - start) / stride;

        return { reinterpret_cast<const WaitEdge*>(extra_.data() + start), count };
    }

    // Fill `scratch` with the SSA operands of an instruction and return a view
    // of them. Fixed-arity ops use the scratch buffer; variadic ops (concat)
    // return a view straight into the extra buffer. Region bodies are not
    // operands — walk them via region(), and note that a value a region
    // designates as its result (LoopInfo::pred, SelectLazy::then_val /
    // else_val) is defined inside that region, so it is not a top-level
    // operand either.
    //
    // Total over every tag, and sound for every tag: each index returned is a
    // real operand of `inst`, so it is in bounds for this body and was created
    // before `inst`. Extra-payload tags decode via extra_operand_shape(), which
    // a new tag must be added to or the build breaks; the result is never a
    // span reinterpreted from the wrong record.
    //
    // NOT exhaustive for the six tags extra_operand_tail() names: a tag whose
    // args are an extra slice can also carry a scalar operand outside it, and
    // one span cannot express both without copying the run out of the extra
    // buffer — the cost this zero-copy view exists to avoid. That is a
    // deliberate contract, not a gap: this returns the *span-expressible*
    // operands, and `for_each_operand` below is the total walk. A pass that
    // must see every use (def-use, liveness, DCE) MUST use that one.
    std::span<const Index> operands(Index inst, std::array<Index, 4>& scratch) const;

    // Visit every SSA operand of `inst` exactly once, in operand order.
    //
    // Total AND exhaustive, where operands() is only total: it yields the span
    // then whatever extra_operand_tail() says that tag holds back. Callback
    // rather than a span because the two runs are not contiguous, so no single
    // view can cover them and a buffer big enough for a variadic run would have
    // to allocate. This costs nothing extra for the ~205 tags with no tail.
    //
    // Region bodies are still not operands (see operands() above).
    template<typename Fn>
    void for_each_operand(Index inst, Fn&& fn) const {
        std::array<Index, 4> scratch{};
        for (const Index op : operands(inst, scratch)) {
            fn(op);
        }

        const Inst::Payload& p = payload(inst);
        switch (extra_operand_tail(tag(inst))) {
            case ExtraOperandTail::None:
                return;
            case ExtraOperandTail::Descriptor:
                fn(p.op_extra.op);
                return;
            case ExtraOperandTail::SformatDst: {
                const auto info = extra_data<SformatInfo>(p.extra);
                fn(info.dst);
                if (info.fmt_value != kNoFormatValue) {
                    fn(info.fmt_value);
                }
                return;
            }
            case ExtraOperandTail::SformatfFmt: {
                const auto info = extra_data<SformatfInfo>(p.extra);
                if (info.fmt_value != kNoFormatValue) {
                    fn(info.fmt_value);
                }
                return;
            }
            case ExtraOperandTail::ScanfSource:
                fn(extra_data<ScanfInfo>(p.extra).source);
                return;
            case ExtraOperandTail::InsideSetMembers: {
                const auto info = extra_data<InsideSetInfo>(p.op_extra.extra);
                for (const Index op : index_slice(info.values)) {
                    fn(op);
                }
                for (const Index op : index_slice(info.ranges)) {
                    fn(op);
                }
                return;
            }
            case ExtraOperandTail::SeverityPath: {
                const auto info = extra_data<SeverityInfo>(p.extra);
                if (info.path != kNoIndex) {
                    fn(info.path);
                }
                return;
            }
            case ExtraOperandTail::MemSliceBase: {
                // The two records agree on which operands those are; the slice only
                // exists for the form the operands name.
                const auto visit = [&](const auto& info) {
                    if (info.slice != kMemSliceNone) {
                        fn(info.slice_base);
                    }
                    if (info.slice == kMemSliceQueue) {
                        fn(info.slice_end);
                    }
                };
                if (tag(inst) == Inst::Tag::ReadMem) {
                    visit(extra_data<ReadMemInfo>(p.op_extra.extra));
                } else {
                    visit(extra_data<FreadMemInfo>(p.op_extra.extra));
                }
                return;
            }
            case ExtraOperandTail::WaitHandles:
                for (const WaitEdge& e : wait_edges(p.extra)) {
                    if (e.handle != kNoWaitHandle) {
                        fn(e.handle);
                    }
                }
                return;
        }
    }

private:
    friend class Builder;
    friend class BodyEditor;

    // A slice reinterpreted as a run of instruction indices.
    std::span<const Index> index_slice(ExtraSlice s) const {
        return decode_slice(extra_raw(), s);
    }

    // Constructed atomically by Builder::finish().
    Ir(const InternPool&                                       pool,
       std::vector<Inst::Tag>                                  tags,
       std::vector<Inst::Payload>                              payloads,
       std::vector<SourceLoc>                                  locs,
       ankerl::unordered_dense::map<uint32_t, SourceLoc>       ends,
       ankerl::unordered_dense::map<uint32_t, OverrideMark>    override_marks,
       std::vector<uint32_t>                                   extra,
       ExtraSlice                                              root)
      : pool_(&pool)
      , tags_(std::move(tags))
      , payloads_(std::move(payloads))
      , locs_(std::move(locs))
      , ends_(std::move(ends))
      , override_marks_(std::move(override_marks))
      , extra_(std::move(extra))
      , root_(root) {}

    // Intern pool backing this IR's handles; null only when default-constructed.
    const InternPool* pool_ = nullptr;
    // Instruction tags.
    Array<Inst::Tag> tags_;
    // Per-instruction payloads, parallel to tags_.
    Array<Inst::Payload> payloads_;
    // Per-instruction opaque source locations, parallel to tags_.
    Array<SourceLoc> locs_;
    // Construct ends, keyed by instruction index; see `end`. Empty unless the
    // frontend recorded an extent, which it does only for index expressions.
    ankerl::unordered_dense::map<uint32_t, SourceLoc> ends_;
    // The facts of the stores of a force or a procedural `assign`, keyed by instruction
    // index; see `override_mark`.
    ankerl::unordered_dense::map<uint32_t, OverrideMark> override_marks_;
    // Flat u32 side-table for region bodies, operand slices, and extra structs.
    Array<uint32_t> extra_;
    // Top-level region: the process body (empty when default-constructed).
    ExtraSlice root_{};
};

// Result of walking an lvalue's select chain to its root storage leaf.
struct LvalueRoot {
    // The root leaf (a Signal / Local / Arg — whatever the chain bottoms out
    // on; callers switch on its tag).
    Index root;
    // False when any select was traversed: the lvalue names a bit / part /
    // element of the root, not the whole storage.
    bool whole;
};

// The lvalue operand of a select instruction (bit / part / element / member
// select, array slice), the one lvalue_root walks; kNoIndex for any other
// instruction.
Index select_base(const Ir& ir, Index i);

// Walk an lvalue select chain (bit / part / element selects) to its root leaf.
// The single walker every lvalue-classifying pass shares (NBA targeting, task
// copy-out targets, may-z storage resolution), so they cannot drift apart when
// a select form is added.
LvalueRoot lvalue_root(const Ir& ir, Index lv);

// The place that an assignment writes: a blocking store, a nonblocking one, or a copy of a whole
// array or struct. kNoIndex for any other instruction.
Index written_place(const Ir& ir, Index i);

} // namespace clotho::ir
