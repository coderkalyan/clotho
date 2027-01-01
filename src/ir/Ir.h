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
//   * Each such record lists its members in `fields`, and a member's type says
//     what it holds: the operand walk (Ir::for_each_operand) and the renumbering
//     of handles (Ir::rebased) follow from the types.
//
// `Ir` is the immutable, finished product. `Builder` (Builder.h) owns the
// growable build-time state and hands back an `Ir` from finish().

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "Array.h"
#include "InternPool.h"
#include "SourceLoc.h"

namespace clotho::ir {

// SSA-style handle to an instruction's result / the instruction itself.
enum class Index : uint32_t {};
// No instruction: the initial value of a handle assigned only on some paths, so
// a use on a path that never assigned it indexes out of range instead of reading
// instruction 0.
inline constexpr Index kNoIndex = static_cast<Index>(~uint32_t{ 0 });
// Offset into the flat u32 extra side-table.
enum class ExtraIndex : uint32_t {};
// Opaque handle to a module signal (net / variable / port). Resolved by the
// enclosing module; the process IR never interprets it.
enum class Signal : uint32_t {};
// No signal, where a signal is optional.
inline constexpr Signal kNoSignal{ UINT32_MAX };

// The state of a variable that a `force` or a procedural `assign` can hold (LRM 10.6): hidden
// 2-state i32 signals, each 0 while the variable is free of that kind of statement and otherwise
// the id of the one that holds it. SignalInfo::force records it on the variable's signal, which is
// what says that a write of it can be dropped (hold_of): a blocking or nonblocking assignment
// updates the variable only while both states are 0.
struct ForceState {
    Signal force_site = kNoSignal;
    // Counts the `release`s that ended a force: what a continuous or procedural `assign` of the
    // variable waits on, to reestablish it. No write tests it, so the extern declaration of a
    // signal in a unit (SignalInfo::force) leaves it out.
    Signal releases = kNoSignal;
    // Only for a target of a procedural `assign` (LRM 10.6.1).
    Signal assign_site = kNoSignal;
    // The states are not those of this storage's own variable: copy aliasing gave a held
    // variable this storage, a port's (alias_copies). They hold the writes that name the
    // storage, and none through a virtual interface handle, which names the member of
    // whichever instance it holds.
    bool by_name_only = false;

    [[nodiscard]] bool holdable() const {
        return force_site != kNoSignal;
    }

    bool operator==(const ForceState&) const = default;
};
// Handle to a function in the enclosing module's function table; the callee of a
// `call`. Resolved by the module, like Signal.
enum class FunctionId : uint32_t {};
// A signal that names only a layout (HandleFamily::Layout): some instance's
// member, standing for that member of whichever instance a virtual interface
// handle supplies.
struct LayoutSignal {
    Signal rep;

    operator Signal() const {
        return rep;
    }
};
// The other module-table ids a body holds. Unscoped, so a reader indexes with
// one directly; the types tell Ir::rebased which table each names.
// Index into Module::monitors.
enum MonitorId : uint32_t {};
// An elaborated interface instance, by its InstanceScope id.
enum IfaceScopeId : uint32_t {};
// Index into Module::cover_types.
enum CoverTypeId : uint32_t {};
// The id of a `disable` target, or kNoDisableTarget / kDisableOwnTarget.
enum DisableTarget : uint32_t {};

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

// Half-open range [start, end) of u32 words in the extra buffer. As a member of
// a record it is a region: a run of instruction indices in nested-execution
// order.
struct ExtraSlice {
    // First word covered by the slice.
    ExtraIndex start;
    // One past the last word covered by the slice.
    ExtraIndex end;
};

// A slice holding back-to-back T: Index for a run of SSA operands, FunctionId,
// a record, or uint32_t for plain words.
template<class T>
struct ExtraRun : ExtraSlice {
    using element = T;
};

// A value a region yields (a loop's predicate, a select_lazy branch's result).
// It is defined inside that region, so it is no operand of the instruction that
// holds the region.
struct RegionValue {
    Index value;

    operator Index() const {
        return value;
    }
};

// The SSA value of a virtual interface handle a `wait` edge parks through (LRM
// 25.9). Ir::for_each_operand does not report it; a pass that needs it reads the
// edges.
struct VifValue {
    Index value;

    operator Index() const {
        return value;
    }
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

// Overwrite the record at `at` of an extra side-table that already holds one there.
template<ExtraPayload T>
void encode_extra(std::span<uint32_t> extra, ExtraIndex at, const T& value) {
    constexpr size_t n     = sizeof(T) / sizeof(uint32_t);
    const auto       words = std::bit_cast<std::array<uint32_t, n>>(value);
    std::copy(words.begin(), words.end(), extra.begin() + static_cast<uint32_t>(at));
}

// A slice of the extra table reinterpreted as a run of instruction indices.
//
// NOTE: viewing u32 extra words as enum-class handles (here and in
// decode_run) is formally an aliasing violation — an enum is not
// aliasing-compatible with its underlying type ([basic.lval]). Accepted
// deliberately: the representation is identical, every compiler this
// builds on reads it as intended, and the alternative (per-element
// copies) costs the zero-copy view this layout exists for.
inline std::span<const Index> decode_slice(std::span<const uint32_t> extra, ExtraSlice s) {
    const auto a = static_cast<uint32_t>(s.start);
    const auto b = static_cast<uint32_t>(s.end);

    return { reinterpret_cast<const Index*>(extra.data() + a), b - a };
}

// A run viewed as its elements, like decode_slice.
template<class T>
std::span<const T> decode_run(std::span<const uint32_t> extra, ExtraRun<T> run) {
    const auto a = static_cast<uint32_t>(run.start);
    const auto b = static_cast<uint32_t>(run.end);

    return { reinterpret_cast<const T*>(extra.data() + a), (b - a) / (sizeof(T) / sizeof(uint32_t)) };
}

// Extra payload for `strength_res`: the driver slot values and a parallel run
// of packed per-driver (strength0<<8 | strength1) constants (one u32 word per
// driver, low 16 bits used). `values` are the SSA operands; `strengths` are
// compile-time constants read directly by the backend fold.
struct StrengthResInfo {
    // The driver slot values, in driver order (the SSA operands).
    ExtraRun<Index> values;
    // Packed (strength0<<8 | strength1) per driver, parallel to `values`.
    ExtraRun<uint32_t> strengths;

    static constexpr auto fields = std::tuple{ &StrengthResInfo::values, &StrengthResInfo::strengths };
};

// Extra payload for `select`: the two selected values (the condition is the op).
struct Select {
    // Value chosen when the condition is true.
    Index a;
    // Value chosen when the condition is false.
    Index b;

    static constexpr auto fields = std::tuple{ &Select::a, &Select::b };
};

// What a write gives its place: a value, or what another place holds: a copy of a struct or
// fixed-size array, or of a container, or the contents of a container, which leaves it empty.
enum class WriteSource : uint32_t { Value, CopyAggregate, CopyContainer, MoveContainer };

// When the update happens: now (LRM 10.4.1), in the NBA region (10.4.2), in the NBA region of the
// time an intra-assignment delay or event gives (9.4.5), or after the delay of a continuous
// assignment, which a later change cancels (10.3.3).
enum class WriteWhen : uint32_t { Now, Nba, NbaAfter, NbaOn, Inertial };

// Whether the update of a write at `when` is in the NBA region.
constexpr bool is_nonblocking(WriteWhen when) {
    return when == WriteWhen::Nba || when == WriteWhen::NbaAfter || when == WriteWhen::NbaOn;
}

// Whether a write at `when` waits, for a delay or for events, before it updates.
constexpr bool is_timed(WriteWhen when) {
    return when == WriteWhen::NbaAfter || when == WriteWhen::NbaOn || when == WriteWhen::Inertial;
}

// One (trigger signal, edge) of a nonblocking intra-assignment event. Two u32
// fields, so a run of them overlays the extra buffer's words exactly -- the same
// packing WaitEdge uses for a `wait` event list.
struct IntraTrigger {
    // Signal whose edge counts down the write.
    Signal signal;
    // Edge to trigger on (ir::Edge value).
    uint32_t edge;

    static constexpr auto fields = std::tuple{ &IntraTrigger::signal, &IntraTrigger::edge };
};

// Who makes a write.
enum class WriteBy : uint32_t {
    // A statement, or the driver of a continuous assignment or port connection.
    Statement,
    // A `force`, `release`, procedural `assign`, `deassign` or net resolver, writing its own
    // state or target. Nothing holds it (LRM 10.6).
    Override,
};

// Extra payload for `write`; the place written is the enclosing op_extra `op`.
struct WriteInfo {
    // The value, sampled when the write executes, or the place it is copied or moved from.
    Index       value;
    WriteSource source = WriteSource::Value;
    WriteWhen   when   = WriteWhen::Now;
    // The delay in scaled ticks of NbaAfter and Inertial, the number of occurrences to wait for
    // of NbaOn (1 for a plain `@e`), else kNoIndex.
    Index timing = kNoIndex;
    // The triggers of NbaOn, as back-to-back IntraTrigger records. `@(a or b)` lists each, and
    // the write matures on whichever brings the countdown to zero first; it is then removed from
    // the others (LRM 9.4.5's "N occurrences of the event", the event being the whole list).
    ExtraRun<IntraTrigger> triggers{};
    // The type of the place of a CopyAggregate, else Ref::Invalid. The place of a slice has the
    // type of the slice.
    Ref     type = Ref::Invalid;
    WriteBy by   = WriteBy::Statement;

    static constexpr auto fields =
      std::tuple{ &WriteInfo::value,    &WriteInfo::source, &WriteInfo::when, &WriteInfo::timing,
                  &WriteInfo::triggers, &WriteInfo::type,   &WriteInfo::by };
};

// Extra payload for `part_select`: a constant [msb:lsb] slice of the base.
struct PartSelect {
    // Most-significant selected bit.
    uint32_t msb;
    // Least-significant selected bit.
    uint32_t lsb;

    static constexpr auto fields = std::tuple{ &PartSelect::msb, &PartSelect::lsb };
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

    static constexpr auto fields = std::tuple{ &DynPartSelect::offset, &DynPartSelect::width };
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

    static constexpr auto fields = std::tuple{ &ElemSelect::index, &ElemSelect::array_type };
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

    static constexpr auto fields = std::tuple{ &ArrSlice::slice_type, &ArrSlice::first_pos };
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
    ExtraRun<Index> values;
    // [lo, hi] range operand pairs, two indices per range.
    ExtraRun<Index> ranges;
    // Nonzero when the ranges compare as signed numbers: the selector's type decides
    // (LRM 11.4.13 tests `sel >= lo && sel <= hi`, LRM 11.8.1). Chosen by the
    // frontend; equality against the singular members does not depend on it.
    uint32_t ranges_signed;

    static constexpr auto fields =
      std::tuple{ &InsideSetInfo::values, &InsideSetInfo::ranges, &InsideSetInfo::ranges_signed };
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

    static constexpr auto fields = std::tuple{ &PowInfo::exp, &PowInfo::base_signed, &PowInfo::exp_signed };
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

    static constexpr auto fields = std::tuple{ &AggEqInfo::rhs, &AggEqInfo::type, &AggEqInfo::mode };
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

    static constexpr auto fields = std::tuple{ &MemberSelect::field_index, &MemberSelect::struct_type };
};

// Extra payload for `iface_ref`: which elaborated interface instance a virtual
// interface handle names, as its InstanceScope id. The backend maps the id to
// that instance's runtime context record and yields its address.
struct IfaceInst {
    IfaceScopeId scope;

    static constexpr auto fields = std::tuple{ &IfaceInst::scope };
};

// An IfaceMember or a wait that is no access to a member of Module::vif_slots.
inline constexpr uint32_t kNoVifSlot = UINT32_MAX;

// Extra payload for `iface_signal`: which member of the interface definition is
// being reached through the handle.
struct IfaceMember {
    // A REPRESENTATIVE of the member, some instance's signal for it: it supplies the
    // type and the def-local field index while the handle supplies the base. See
    // docs/design/classes.md.
    LayoutSignal signal;
    // The member in Module::vif_slots. Two members can have one representative, such
    // as two ports connected to one signal. kNoVifSlot for the state of a force or a
    // procedural assign, which is no member.
    uint32_t slot = kNoVifSlot;

    static constexpr auto fields = std::tuple{ &IfaceMember::signal, &IfaceMember::slot };
};

// Extra payload for `dyn_array_new`: arr = new[size] (LRM 7.5.1). The handle lvalue is
// the op.
struct DynArrayNewInfo {
    // Element count operand.
    Index size;
    // The interned DynArray type of the target.
    Ref array_type;

    static constexpr auto fields = std::tuple{ &DynArrayNewInfo::size, &DynArrayNewInfo::array_type };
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

    static constexpr auto fields =
      std::tuple{ &DynArrayNewInitInfo::size, &DynArrayNewInitInfo::src, &DynArrayNewInitInfo::array_type };
};

// Extra payload for `stream_put` and `stream_fill`. The value or array is the instruction's op.
struct StreamInfo {
    // What the op is: a packed or string value of a put; a place used whole, which is every
    // element of an array or a packed value where it is stored; a run of an array's elements; or
    // the string that a fill appends to.
    enum class Kind : uint32_t { Value, Whole, Run, String };
    Kind kind;
    // Where in the stream a fill reads from; kNoIndex for a put.
    Index pos;
    // The index of the first element of a run and the number of elements, a 64-bit value. A
    // string's fill has `count` alone, of bytes.
    Index first;
    Index count;
    // A fill of a stream that no x or z bit can be in. A u32 because the record has no padding.
    uint32_t two_state;

    static constexpr auto fields =
      std::tuple{ &StreamInfo::kind, &StreamInfo::pos, &StreamInfo::first, &StreamInfo::count, &StreamInfo::two_state };
};

// Extra payload for the one-operand queue tags (QueuePushBack / QueuePushFront
// / QueueDeleteIdx): the tag's single non-handle operand plus the
// interned Queue type of the target (element stride / slot / bound),
// independent of the target signal — so the op works for a module signal or a
// frame local. The handle lvalue is the instruction's op.
struct QueueArg {
    // Element value (push) or position (delete-idx).
    Index arg;
    // The interned Queue type of the target.
    Ref queue_type;

    static constexpr auto fields = std::tuple{ &QueueArg::arg, &QueueArg::queue_type };
};

// Extra payload for `container_sort` (LRM 7.12.2). The handle place is the op.
struct SortInfo {
    // Place of the dynamic array with the key of each element, which its type tells how to
    // compare; kNoIndex when the elements are the keys.
    Index keys;
    // rsort. A u32 because the record has no padding.
    uint32_t descending;

    static constexpr auto fields = std::tuple{ &SortInfo::keys, &SortInfo::descending };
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

    static constexpr auto fields =
      std::tuple{ &QueueInsertInfo::idx, &QueueInsertInfo::val, &QueueInsertInfo::queue_type };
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

    static constexpr auto fields =
      std::tuple{ &QueueSliceInfo::src, &QueueSliceInfo::lo, &QueueSliceInfo::hi, &QueueSliceInfo::queue_type };
};

// Extra payload for the one-operand associative-array tags (AssocSelect,
// AssocExists, AssocDeleteKey, AssocFirst/Last/Next/Prev). `arg` is the key value
// (select/exists/delete-key) or the key cell's lvalue (first/last/next/prev). The handle lvalue is the op.
struct FindPlaceInfo {
    Index in;
    // Whether `in` is a fixed-size array, queue or dynamic array to look for the element of.
    uint32_t elements;

    static constexpr auto fields = std::tuple{ &FindPlaceInfo::in, &FindPlaceInfo::elements };
};

struct AssocArg {
    // Key value / key cell lvalue, per the tag.
    Index arg;
    // The interned Assoc type of the target (element = value, fields_id = key,
    // right = wildcard flag).
    Ref assoc_type;

    static constexpr auto fields = std::tuple{ &AssocArg::arg, &AssocArg::assoc_type };
};

// Extra payload for `read_mem`, a $readmemh / $readmemb load of a file into an
// unpacked array (LRM 21.4), and `write_mem`, a $writememh / $writememb of an array to
// a file (LRM 21.5), which takes the same arguments and only reads the array; "load"
// below means either. The filename value is the instruction's `op`: either a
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
// are optional address-bound operands. An operand the form lacks is kNoIndex. `hex`
// selects hex vs binary digits.
struct ReadMemInfo {
    // The array lvalue the load names, or the one an indexed slice selects from.
    Index target = kNoIndex;
    // Optional first / last address operands, in the loaded array's own bounds.
    Index start;
    Index finish;
    // The base value of an indexed slice, or the first index of a queue slice, widened
    // to its own signedness so that it reads as a signed number; kNoIndex when `slice`
    // is kMemSliceNone.
    Index slice_base;
    // The last index of a queue slice, widened as `slice_base` is; kNoIndex unless
    // `slice` is kMemSliceQueue.
    Index slice_end;
    // The UnpackedArray type of the array the load fills.
    Ref type;
    // The UnpackedArray type of `target` for an indexed slice, else unused.
    Ref base_type;
    // 1 for hex digits ($readmemh / $writememh), 0 for binary ones.
    uint32_t hex;
    // kMemSliceNone, kMemSliceUp (`+:`), kMemSliceDown (`-:`) or kMemSliceQueue.
    uint32_t slice;

    static constexpr auto fields = std::tuple{ &ReadMemInfo::target,     &ReadMemInfo::start,     &ReadMemInfo::finish,
                                               &ReadMemInfo::slice_base, &ReadMemInfo::slice_end, &ReadMemInfo::type,
                                               &ReadMemInfo::base_type,  &ReadMemInfo::hex,       &ReadMemInfo::slice };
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
    ExtraRun<Index> args;

    static constexpr auto fields = std::tuple{ &CallInfo::func, &CallInfo::args };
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
    ExtraRun<Index> args;

    static constexpr auto fields = std::tuple{ &TaskCallInfo::func, &TaskCallInfo::args };
};

// "Not an interface dispatch": VirtualCallInfo::iface_index of an ordinary
// virtual call, which resolves through the receiver's vtable slot instead.
inline constexpr uint32_t kNoIface = UINT32_MAX;

// The vtable slot of `$randomize`, the same in every class.
inline constexpr uint32_t kRandomizeVslot = 0;

// VirtualCallInfo::iface_index of a call whose receiver can be an object of any class: the
// vtable slot is one that every class numbers alike, as `$randomize` is.
inline constexpr uint32_t kAnyClass = UINT32_MAX - 2;

// VirtualCallInfo::iface_index of a call of an interface's subroutine through a virtual
// interface handle (LRM 25.9).
inline constexpr uint32_t kViaHandle = UINT32_MAX - 1;

// Extra payload for `CallVirtual` and `TaskCallVirtual`: a call whose body is chosen at
// run time. A class method is found in the object's vtable (LRM 8.20). A call through a
// virtual interface handle runs the body of the instance the handle names (LRM 25.9):
// `slot` indexes Module::vif_methods, `func` only gives the signature and never runs, and
// the handle is args[0] but no formal.
struct VirtualCallInfo {
    // The statically-resolved method (the one slang bound by the handle's static
    // type). Every override shares its signature and return type (LRM 8.20), so it
    // supplies both the indirect-call FunctionType and this call's result type; it
    // is NOT the function actually called.
    FunctionId func;
    // Vtable slot index of the virtual method (stable across the whole hierarchy).
    uint32_t slot;
    // The position of the method in the interface class `class_ref` when this call dispatches
    // through an interface-class HANDLE (LRM 8.26, IfaceTable::methods): `slot` is then
    // meaningless, because slot numbers are per single-inheritance hierarchy and two unrelated
    // implementers of one interface do not agree on one. kNoIface for an ordinary virtual call.
    // See docs/design/classes.md.
    uint32_t iface_index;
    // Static class type of the receiver: gives the object-body layout (the vtable
    // pointer sits at body field 0 of a polymorphic class).
    Ref class_ref;
    // Argument value operands (this handle first, then the formals), like CallInfo.
    ExtraRun<Index> args;

    static constexpr auto fields = std::tuple{ &VirtualCallInfo::func,
                                               &VirtualCallInfo::slot,
                                               &VirtualCallInfo::iface_index,
                                               &VirtualCallInfo::class_ref,
                                               &VirtualCallInfo::args };

    bool via_handle() const {
        return iface_index == kViaHandle;
    }

    // Whether `iface_index` is the index of an interface-class method.
    bool via_iface() const {
        return iface_index < kAnyClass;
    }

    // The operands of the formals of `func`, in formal order.
    ExtraRun<Index> actuals() const {
        ExtraRun<Index> formals = args;
        if (via_handle()) {
            formals.start = static_cast<ExtraIndex>(static_cast<uint32_t>(formals.start) + 1);
        }
        return formals;
    }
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
    // FunctionIds of the child bodies.
    ExtraRun<FunctionId> children;
    // Captured box-handle operands, one In formal per entry in every child.
    ExtraRun<Index> args;
    ForkKind        kind;

    static constexpr auto fields = std::tuple{ &ForkInfo::children, &ForkInfo::args, &ForkInfo::kind };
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
    WaitFork,     // `wait fork`: park until every immediate child completes
};

// Extra payload for the three `process` tags.
struct ProcCtlInfo {
    // SSA operands, in order: the receiver handle (absent for `self`, `disable fork`
    // and `wait fork`, which name the calling thread), then the value argument of
    // `srandom` / `set_randstate`.
    ExtraRun<Index> args;
    // Result type, for ProcQuery only: the `process` class Ref for Self, the 32-bit
    // enum for Status, the string type for RandstateGet. Invalid elsewhere.
    Ref    type = Ref::Invalid;
    ProcOp op   = ProcOp::Self;

    static constexpr auto fields = std::tuple{ &ProcCtlInfo::args, &ProcCtlInfo::type, &ProcCtlInfo::op };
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
    Check,      // a method or option access through a handle: null is a located fatal (LRM 8.4)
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

// CoverInfo::type_idx of an op that names no covergroup type.
inline constexpr CoverTypeId kNoCoverType = static_cast<CoverTypeId>(UINT32_MAX);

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
    ExtraRun<Index> args;
    // Result type, for CoverQuery only: the 64-bit handle type for New / Ctx /
    // First / Next, the real type for a coverage percentage, 32-bit signed for a
    // bin count. Invalid for CoverCtl.
    Ref type = Ref::Invalid;
    // Which covergroup type in Module::cover_types this op addresses, or
    // kNoCoverType when the op names none (cover_op_names_type): the instance ops
    // read the type off the instance record instead.
    CoverTypeId type_idx = kNoCoverType;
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

    static constexpr auto fields =
      std::tuple{ &CoverInfo::args, &CoverInfo::type, &CoverInfo::type_idx, &CoverInfo::point,
                  &CoverInfo::op,   &CoverInfo::text, &CoverInfo::text_len };
};

// Whether `op` names its covergroup type through CoverInfo::type_idx. The other
// ops reach the type through the instance handle, or need none.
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
        case CoverOp::Check:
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
    ExtraRun<Index> args;
    // Wait SITE identity within its body. A `Park` and the `Leave` that
    // discharges it carry the same site, which is how they share one
    // frame-resident node (the backend allocates one per site per body), so a
    // site means nothing outside the body that holds it.
    uint32_t site = 0;
    SyncOp   op   = SyncOp::Park;

    static constexpr auto fields = std::tuple{ &SyncInfo::args, &SyncInfo::site, &SyncInfo::op };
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

    static constexpr auto fields = std::tuple{ &Regions::then_, &Regions::else_, &Regions::unlikely };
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
    RegionValue then_val;
    // Instructions evaluated when the predicate is 0.
    ExtraSlice else_;
    // Value produced by the else-branch.
    RegionValue else_val;

    static constexpr auto fields =
      std::tuple{ &SelectLazy::then_, &SelectLazy::then_val, &SelectLazy::else_, &SelectLazy::else_val };
};

// Extra payload for `loop`. `cond` holds the instructions that recompute the
// predicate each iteration; `pred` is the 1-bit predicate index defined within
// `cond` (a constant 1 when the source condition is omitted). `body` is the
// loop body; `step` is the per-iteration update (empty for while / forever).
struct LoopInfo {
    // Instructions recomputing the predicate at the top of each iteration.
    ExtraSlice cond;
    // The 1-bit predicate value, defined inside `cond`.
    RegionValue pred;
    // Loop body, executed while the predicate is a definite 1.
    ExtraSlice body;
    // Per-iteration update, executed after the body (empty for while / forever).
    ExtraSlice step;
    // do-while (1/0): run the body once before the first predicate test. The
    // backend branches entry -> body instead of entry -> header (LRM 12.7.1).
    uint32_t bottom_test;

    static constexpr auto fields =
      std::tuple{ &LoopInfo::cond, &LoopInfo::pred, &LoopInfo::body, &LoopInfo::step, &LoopInfo::bottom_test };
};

// What an `attempt` gives (an i32): why its body ended early, or None if it ran to its end.
enum class FaultKind : uint32_t {
    None,
    // From here to kLastMissingFault, what is read does not exist.
    // A null class, virtual interface, covergroup or process handle (LRM 8.4, 25.9).
    NullHandle,
    // An index out of range, or an associative array entry that is not there and has no
    // user-specified default (LRM 7.8.6, 7.9.11).
    NoElement,
    // From here on, what is read cannot be used.
    // An index of an array, or a key of an associative array, with an x or z bit.
    UnknownIndex,
    // A select of bits that is unknown or out of range in whole or in part (LRM 11.5.1).
    Select,
    // A tagged union member the tag does not select (LRM 11.9).
    TagMismatch,
    // A replication multiplier that is negative or unknown (LRM 11.4.12.1), or a streaming
    // concatenation too wide for its target (LRM 11.4.14).
    BadSize,
    // A `ref` to an element whose container has since been restructured (LRM 13.5.2).
    StaleRef,
    // A constraint input that reads an x or z bit, or divides by zero (LRM 18.5.12, 11.4.3). The
    // input is given no value, so the randomize call that makes it fails.
    ConstraintInput,
};

// The kinds that say that what is read does not exist are those from the one after None to
// this one.
inline constexpr FaultKind kLastMissingFault = FaultKind::NoElement;
static_assert(static_cast<uint32_t>(FaultKind::NullHandle) == static_cast<uint32_t>(FaultKind::None) + 1 &&
              kLastMissingFault < FaultKind::UnknownIndex);

// Extra payload for `attempt`: the body.
struct AttemptInfo {
    ExtraSlice body;

    static constexpr auto fields = std::tuple{ &AttemptInfo::body };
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
    DisableTarget label;
    // Whether some `disable` names this block from outside it (a sibling block, or
    // another process). Only such a block carries the occupant bookkeeping a
    // remote abort needs; a purely lexical target stays a bare region plus a
    // branch, as in V1.
    uint32_t remote;

    static constexpr auto fields = std::tuple{ &BlockInfo::body, &BlockInfo::label, &BlockInfo::remote };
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
    ExtraRun<uint32_t> keys;
    // Statement region run on a match.
    ExtraSlice body;

    static constexpr auto fields = std::tuple{ &SwitchArm::keys, &SwitchArm::body };
};

// Extra payload for `switch` (payload: op_extra -> SwitchInfo; the op is the
// selector value). A constant, deduped, wildcard-free `case` lowered to a
// multiway branch: the backend packs the selector's planes into an integer key
// ({may^must, must}, must on the low bits) so a clean value keys on its bare
// bits (dense -> jump table) and any x/z selector lands outside the clean key
// range and falls to `default_`. `arms` is a run of SwitchArm records.
struct SwitchInfo {
    // Run of SwitchArm records (each sizeof(SwitchArm)/4 words).
    ExtraRun<SwitchArm> arms;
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

    static constexpr auto fields = std::tuple{ &SwitchInfo::arms,
                                               &SwitchInfo::default_,
                                               &SwitchInfo::sel_width,
                                               &SwitchInfo::sel_four,
                                               &SwitchInfo::pragmas };
};

// One value operand of a format-family op ($display, $sformat, $sformatf, the
// severity tasks, ...): the value, and whether the decimal conversions print it as
// a signed number (LRM 21.2.1.2). Signedness is the language's, not a property of
// the value's bits, so the frontend says it here rather than the backend guessing it
// from a type.
struct FmtArg {
    Index value;
    bool  is_signed = false;
    // A monitor_emit leaves the argument out of its change detection: a bare $time /
    // $stime / $realtime call (LRM 21.2.2), and the text of a %p, whose value is
    // compared in another argument. Set only for a monitor body.
    bool unwatched = false;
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
    ExtraRun<Index> args;
    // One word per operand of `args`: bit 0 is set when it prints as a signed
    // number, bit 1 when it is a FmtArg::unwatched operand.
    ExtraRun<uint32_t> signs;

    static constexpr auto fields = std::tuple{ &DisplayInfo::fmt,
                                               &DisplayInfo::fmt_len,
                                               &DisplayInfo::newline,
                                               &DisplayInfo::args,
                                               &DisplayInfo::signs };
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
    // Nonzero for $stop, which a final procedure takes without ending the other
    // final procedures.
    uint32_t stop;

    static constexpr auto fields =
      std::tuple{ &FinishInfo::banner, &FinishInfo::banner_len, &FinishInfo::arg, &FinishInfo::stop };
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

    static constexpr auto fields = std::tuple{ &CaseViolInfo::banner, &CaseViolInfo::banner_len, &CaseViolInfo::kind };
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

    static constexpr auto fields = std::tuple{ &StrobePendInfo::func };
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
    MonitorId monitor{};

    static constexpr auto fields = std::tuple{ &ExpectInfo::monitor };
};

// Extra payload for `class_reset`: members [first, first + count) of the class body.
struct ClassResetInfo {
    uint32_t first;
    uint32_t count;

    static constexpr auto fields = std::tuple{ &ClassResetInfo::first, &ClassResetInfo::count };
};

// Which step of a randomize() session a rand_query / rand_ctl performs (LRM 18.5.8,
// runtime/Randomize.cpp). A session token is the 64-bit result of Begin or BeginScope;
// every other op but Call, Writable and QueueBound takes it first. A body ends its sessions
// in the reverse order of their Begin, and the backend ends them too on every other way out
// of it. u32-wide so RandInfo has no padding.
enum class RandOp : uint32_t {
    // RandQuery.
    Call,       // (located?, constant words of the names or none) -> the address of an rt_rand_call
    Begin,      // (call, called object, its generator's lvalue) -> session
    BeginScope, // (call, seed) -> a session whose objects Root gives
    Next,       // (session) -> the next object of the walk, null when it is complete
    Ask,        // (session) -> the next object to ask about a handle, null when done
    Key,        // (session) -> the variable of the handle asked about
    Index,      // (session) -> its element
    Hook,       // (session) -> whether to run the pre_randomize of the current object
    Rewalk,     // (session) -> whether another walk is needed, which this one then starts
    At,         // (session, k) -> the k-th object of the call, null past the last
    Named,      // (session, object) -> whether the call's arguments apply to the object
    NameWord,   // (session, static?, k) -> word k of what they name
    LeftOut,    // (session, static variable's lvalue) -> whether no argument names it
    Take,       // (session, static variable's lvalue) -> 1 the first time in the session
    Writable,   // (lvalue of no select from a packed value) -> 1 where a store to it takes effect
    QueueBound, // (queue's lvalue) -> N of its bound [$:N], 0 without one; a `ref`'s is its actual's
    // RandCtl.
    Root,     // (session, object): an object the call starts from
    Link,     // (session, object, key, element): a handle of the current object
    Answer,   // (session, object): what the handle asked about leads to
    LeaveOut, // (session, static variable's lvalue): no argument names it
    SwapRng,  // (session, generator's lvalue): exchange with the call's
    End,      // (session, succeeded): end the session the body began last
    // The constraint solve of one object (runtime/Constraints.cpp). The calls from
    // CrvBegin to CrvSolve describe it, one part after another; a variable that none
    // of those of its part names has no value (LRM 18.5.12). RandCtl.
    CrvBegin,  // (first): a solve; the first of a call forgets the sizes chosen before
    CrvRef,    // (variable, object, key, element, size, active, value): a random variable
    CrvPut,    // (variable, value): it has this value in the call
    CrvMember, // (part, list): the part described next is a member of that list of part `part`
    // RandQuery.
    CrvPart,   // (iteration, parent) -> the number of the part that the values since the last one
               // are, of the model at RandInfo::model
    CrvShare,  // (place, node, list, values...) -> 1 if list `list` of the part described next takes the
               // members of the first such list of this solve with the same place, node and values,
               // else 0, and it is that first one
    CrvHeld,   // (part) -> 1 if that part and those after it, all without a random variable, are
               // satisfied; it drops them
    CrvSolve,  // (session, generator's lvalue) -> 1 if the parts are solved
    CrvResult, // (session, object, key, element, size) -> 1 if the solve had the random variable
    CrvValue,  // (found) -> the value of the CrvResult that returned found, which is 1
    CrvBlock,  // (word, bits): the enable flags of 64 blocks of the part being described
    CrvSize,   // (key, current, loop) -> the size the array has in this solve
    CrvDep,    // (variable, key, CrvDepKind): what the variable has to do with the array's size
    CrvMissing, // (variable): where it has no value, it is that of something that does not exist
    // A call with inline constraints (LRM 18.7). RandCtl.
    UseRng,    // (session, generator's lvalue): the called object's, which the call draws from
    CrvForget, // (session): the object in turn has no solve, so no results
    // () with the class_name of a CrvModelInfo: the `$randomize` that the call reached was not
    // compiled for it, an internal error. Stops the run.
    NotCompiled,
};

// The `iteration` of a CrvPart that is not one of a foreach.
inline constexpr uint64_t kCrvRootPart = ~uint64_t{ 0 };

// What a variable of a part has to do with the number of elements of an array, as
// rt_crv_dep_kind (runtime/Runtime.h).
enum class CrvDepKind : uint32_t { Read, Use, May, Loop };

// Where a constraint of a model is: the words of its SourceSpan and its block's name.
struct CrvConstraintInfo {
    ExtraIndex block      = {};
    uint32_t   block_size = 0;
    uint32_t   start_low  = 0;
    uint32_t   start_high = 0;
    uint32_t   end_low    = 0;
    uint32_t   end_high   = 0;

    static constexpr auto fields =
      std::tuple{ &CrvConstraintInfo::block,      &CrvConstraintInfo::block_size, &CrvConstraintInfo::start_low,
                  &CrvConstraintInfo::start_high, &CrvConstraintInfo::end_low,    &CrvConstraintInfo::end_high };
};

// A model of constraints, that a CrvPart gives to the runtime.
struct CrvModelInfo {
    ExtraIndex                  model      = {}; // libcrv's serialized model
    uint32_t                    model_size = 0;
    ExtraIndex                  class_name = {};
    uint32_t                    class_size = 0;
    uint32_t                    variables  = 0;
    uint32_t                    blocks     = 1;
    ExtraRun<CrvConstraintInfo> constraints;
    ExtraIndex                  names      = {}; // by key, each ended by a NUL
    uint32_t                    names_size    = 0;
    uint32_t                    chooses_sizes = 0;
    // What the priorities of the soft constraints of a part of the model begin with, and 1 more
    // than the index of its first soft constraint or `disable soft`, or 0.
    uint32_t rank = 1;
    uint32_t soft = 0;

    static constexpr auto fields =
      std::tuple{ &CrvModelInfo::model,         &CrvModelInfo::model_size, &CrvModelInfo::class_name,
                  &CrvModelInfo::class_size,    &CrvModelInfo::variables,  &CrvModelInfo::blocks,
                  &CrvModelInfo::constraints,   &CrvModelInfo::names,      &CrvModelInfo::names_size,
                  &CrvModelInfo::chooses_sizes, &CrvModelInfo::rank,       &CrvModelInfo::soft };
};

// A constraint of a CrvModel.
struct CrvConstraint {
    SourceSpan       span;
    std::string_view block;
};

// What lowering gives Builder::rand_model to make a CrvModelInfo of.
struct CrvModel {
    std::string                                          model;
    std::string                                          class_name;
    uint32_t                                             variables = 0;
    // Each constraint is in one of these blocks; a part enables them with RandOp::CrvBlock.
    uint32_t                                             blocks = 1;
    std::vector<CrvConstraint>                           constraints;
    // The names of the properties by key, in the model of a class that uses sizes.
    std::vector<std::string_view> names{};
    // The model of a class whose solves choose sizes.
    bool chooses_sizes = false;
    // As in CrvModelInfo.
    uint32_t rank = 1;
    uint32_t soft = 0;
};

// Extra payload for the two randomization session tags.
struct RandInfo {
    ExtraRun<Index> args;
    // Result type, for RandQuery only.
    Ref    type = Ref::Invalid;
    RandOp op   = RandOp::Begin;
    // CrvPart only: the CrvModelInfo of the model.
    ExtraIndex model = {};

    static constexpr auto fields = std::tuple{ &RandInfo::args, &RandInfo::type, &RandInfo::op, &RandInfo::model };
};

// Extra payload for `randc_next`: the state of one `randc` property's cycle (LRM
// 18.6). The 256-bit "already used this cycle" bitmap is the instruction's `op`
// operand, so this record carries only what does not fit there.
//
// The RNG lvalue lives here rather than in a second payload slot because op_extra
// holds exactly one operand plus one extra handle, and both lvalues are genuine
// operands: Ir::for_each_operand reports this one too, so a def-use walk sees the
// stream the pick advances instead of just the bitmap it marks.
struct RandcInfo {
    // The object's xoshiro256++ state lvalue (4 x `bit [63:0]`, LRM 18.14.2).
    Index rng;
    // Values in one cycle: `1 << width`, with width <= 8 (wider randc is refused).
    uint32_t nvals;

    static constexpr auto fields = std::tuple{ &RandcInfo::rng, &RandcInfo::nvals };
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
    ExtraRun<Index> args;
    // As DisplayInfo::signs.
    ExtraRun<uint32_t> signs;
    // The path of the instance the report is made in (an InstPath value), or
    // kNoIndex when `banner` already holds the whole banner.
    Index path;
    // First extra word of the packed bytes of the banner's text after the path.
    ExtraIndex tail;
    // Length of that text in bytes; zero when `path` is kNoIndex.
    uint32_t tail_len;
    // Set on the report of a check the frontend writes out as instructions: in an `attempt`
    // body it leaves the body with this kind and reports nothing.
    FaultKind fault;

    static constexpr auto fields =
      std::tuple{ &SeverityInfo::banner, &SeverityInfo::banner_len, &SeverityInfo::fmt,      &SeverityInfo::fmt_len,
                  &SeverityInfo::level,  &SeverityInfo::defer,      &SeverityInfo::args,     &SeverityInfo::signs,
                  &SeverityInfo::path,   &SeverityInfo::tail,       &SeverityInfo::tail_len, &SeverityInfo::fault };
};

// Extra payload for `fseek`: $fseek(fd, offset, operation) — the descriptor is
// the instruction's op; these are the remaining two value operands.
struct FseekInfo {
    // Byte-offset operand.
    Index offset;
    // Seek-origin operand (0/1/2 per C fseek whence).
    Index operation;

    static constexpr auto fields = std::tuple{ &FseekInfo::offset, &FseekInfo::operation };
};

// Extra payload for `fgets`; the variable it writes is the instruction's op.
struct FgetsInfo {
    // The file descriptor operand.
    Index fd;
    // The most characters read into a string, 0 for no limit. A vector limits the read itself.
    uint32_t limit;

    static constexpr auto fields = std::tuple{ &FgetsInfo::fd, &FgetsInfo::limit };
};

// Extra payload for `real_math_binary`: the second real operand plus the
// ir::RealMathOp selecting the routine (Pow / Atan2 / Hypot); the first
// operand is the instruction's op.
struct RealMathBinaryInfo {
    // Second real operand (exponent / x / second leg).
    Index rhs;
    // ir::RealMathOp value.
    uint32_t fn;

    static constexpr auto fields = std::tuple{ &RealMathBinaryInfo::rhs, &RealMathBinaryInfo::fn };
};

// Extra payload for `dist_unary`: a one-parameter distribution function
// ($dist_exponential / $dist_poisson / $dist_chi_square / $dist_t, LRM
// §20.15.2). The seed word is the instruction's op.
struct DistUnaryInfo {
    // The distribution parameter (mean / degrees of freedom).
    Index p1;
    // ir::DistOp value.
    uint32_t fn;

    static constexpr auto fields = std::tuple{ &DistUnaryInfo::p1, &DistUnaryInfo::fn };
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

    static constexpr auto fields = std::tuple{ &DistBinaryInfo::p1, &DistBinaryInfo::p2, &DistBinaryInfo::fn };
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
    ExtraRun<Index> args;
    // As DisplayInfo::signs.
    ExtraRun<uint32_t> signs;
    // The format as a runtime STRING VALUE, for the $sformat form LRM §21.3.3
    // exempts from the literal-format rule; kNoFormatValue on the ordinary path,
    // where `fmt` / `fmt_len` carry the text instead. Never both.
    Index fmt_value;
    // Only read with `fmt_value`: with a constant format the frontend has already
    // scaled every %t operand (lower/Assign.cpp scale_to_ticks).
    TickScale tick_scale;

    // The value arguments are walked before the destination and the format value.
    static constexpr auto fields =
      std::tuple{ &SformatInfo::args,    &SformatInfo::dst,   &SformatInfo::fmt_value, &SformatInfo::fmt,
                  &SformatInfo::fmt_len, &SformatInfo::signs, &SformatInfo::tick_scale };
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
    ExtraRun<Index> args;
    // As DisplayInfo::signs.
    ExtraRun<uint32_t> signs;
    // As SformatInfo::fmt_value.
    Index fmt_value;
    // As SformatInfo::tick_scale.
    TickScale tick_scale;

    static constexpr auto fields =
      std::tuple{ &SformatfInfo::fmt,   &SformatfInfo::fmt_len,   &SformatfInfo::args,
                  &SformatfInfo::signs, &SformatfInfo::fmt_value, &SformatfInfo::tick_scale };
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
    ExtraRun<Index> args;

    // The outputs are walked before the source.
    static constexpr auto fields =
      std::tuple{ &ScanfInfo::fmt, &ScanfInfo::fmt_len, &ScanfInfo::args, &ScanfInfo::source };
};

// Extra payload for `fread_mem`: $fread(mem, fd[, start[, count]]) reads raw bytes
// into the unpacked array `mem` names (LRM 21.3.4.4). The fd value is the
// instruction's `op`; `target`, `type`, `slice_base`, `slice_end`, `base_type` and
// `slice` name the array exactly as ReadMemInfo does, and `start` / `count` are
// optional address / word-count operands over its highest dimension.
struct FreadMemInfo {
    // The array lvalue the load names, or the one an indexed slice selects from.
    Index target = kNoIndex;
    // Optional first-address and max-word-count operands.
    Index start;
    Index count;
    // The base value of an indexed slice, or the first index of a queue slice; kNoIndex
    // when `slice` is kMemSliceNone.
    Index slice_base;
    // The last index of a queue slice; kNoIndex unless `slice` is kMemSliceQueue.
    Index slice_end;
    // The UnpackedArray type of the array the load fills.
    Ref type;
    // The UnpackedArray type of `target` for an indexed slice, else unused.
    Ref base_type;
    // kMemSliceNone, kMemSliceUp (`+:`), kMemSliceDown (`-:`) or kMemSliceQueue.
    uint32_t slice;

    static constexpr auto fields =
      std::tuple{ &FreadMemInfo::target,    &FreadMemInfo::start, &FreadMemInfo::count,     &FreadMemInfo::slice_base,
                  &FreadMemInfo::slice_end, &FreadMemInfo::type,  &FreadMemInfo::base_type, &FreadMemInfo::slice };
};

// Extra payload for `test_plusargs`: $test$plusargs(str) (LRM §21.6). `str` is
// the packed query-string bytes (a compile-time-literal argument; a runtime
// string operand is a documented gap, see lower/SystemTasks.cpp).
struct TestPlusArgsInfo {
    // First extra word of the packed query-string bytes.
    ExtraIndex str;
    // Query-string length in bytes.
    uint32_t str_len;

    static constexpr auto fields = std::tuple{ &TestPlusArgsInfo::str, &TestPlusArgsInfo::str_len };
};

// Extra payload for `value_plusargs`: $value$plusargs(user_string, var) (LRM
// §21.6). `prefix` is the plusarg_string portion of user_string (everything
// before the trailing `%conv`); `conv` is the lowercase format character. The
// instruction's `op` (in the enclosing op_extra payload) is the output lvalue: a
// packed value, a `string` or a real.
struct ValuePlusArgsInfo {
    // First extra word of the packed plusarg_string prefix bytes.
    ExtraIndex prefix;
    // Prefix length in bytes.
    uint32_t prefix_len;
    // Lowercase format conversion character.
    uint32_t conv;

    static constexpr auto fields =
      std::tuple{ &ValuePlusArgsInfo::prefix, &ValuePlusArgsInfo::prefix_len, &ValuePlusArgsInfo::conv };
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

    static constexpr auto fields =
      std::tuple{ &TimeFormatInfo::units,  &TimeFormatInfo::precision,  &TimeFormatInfo::min_width,
                  &TimeFormatInfo::suffix, &TimeFormatInfo::suffix_len, &TimeFormatInfo::suffix_value };
};

// Extra payload for `str_putc`: s[i] = c / s.putc(i, c). The string lvalue is
// the op; these are the index and character value operands.
struct StrPutcInfo {
    // Character position operand.
    Index index;
    // Character value operand (low 8 bits used).
    Index ch;

    static constexpr auto fields = std::tuple{ &StrPutcInfo::index, &StrPutcInfo::ch };
};

// Extra payload for `str_substr`: s.substr(i, j). The source string is the op;
// these are the inclusive start / end position operands.
struct StrSubstrInfo {
    // First selected position operand.
    Index i;
    // Last selected position operand (inclusive).
    Index j;

    static constexpr auto fields = std::tuple{ &StrSubstrInfo::i, &StrSubstrInfo::j };
};

// One member of a tagged union's name table, in tag order (its slang
// `fieldIndex`), so a report can name the tag a union actually holds.
struct TaggedNameEntry {
    // First extra word of the packed name bytes.
    ExtraIndex name_at;
    // Name length in bytes.
    uint32_t name_len;

    static constexpr auto fields = std::tuple{ &TaggedNameEntry::name_at, &TaggedNameEntry::name_len };
};

// What a `report_if` reports. The kind selects the runtime report and the sanitizer that
// gates it, so a new report-only check adds a kind here and no instruction.
enum class ReportKind : uint32_t {
    // An array query function's run-time dimension number selects a dimension LRM 20.7
    // forbids (an associative one without an integral index type). The query answers 'x;
    // `--sanitize=bounds` reports it.
    QueryDimForbidden,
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
    ExtraRun<TaggedNameEntry> names;

    static constexpr auto fields = std::tuple{ &TaggedCheckInfo::expected,
                                               &TaggedCheckInfo::is_write,
                                               &TaggedCheckInfo::name_at,
                                               &TaggedCheckInfo::name_len,
                                               &TaggedCheckInfo::names };
};

// What `format_p` knows of the source type of its operand, beyond the IR type: a byte
// string holding one node per type, each a kind and then what the kind needs, its parts
// last and in order. A name is a u32 length and the characters; every number is a
// little-endian u32 unless it says otherwise.
enum class PrintKind : uint8_t {
    Integral,     // u8 signed
    Real,         //
    String,       //
    Handle,       // name of what a handle that is not null refers to
    Enum,         // u8 signed, count, then per enumerator its value and name
    PackedStruct, // count, then per member: name, low bit, width, node
    Tagged,       // tag bits, count, then per member: name, width (0: void), node
    Struct,       // count, then per member: name, node
    List,         // a fixed array, dynamic array or queue: the element's node
    Assoc,        // the key's node, the value's node
};

// What `format_p` yields.
enum class FormatPMode : uint32_t {
    Text,  // the `%p` text
    Exact, // bytes that differ wherever the value does, which $monitor compares
    Name,  // of an enum, e.name() (LRM 6.19.5.6): the enumerator's name, or "" for no member
};

// Extra payload for `format_p`.
struct FormatPInfo {
    // Of the operand. An array slice has the slice's own type here.
    Ref type;
    // The PrintKind byte string, packed at `desc` for `desc_len` bytes.
    ExtraIndex desc;
    uint32_t   desc_len;
    FormatPMode mode;

    static constexpr auto fields =
      std::tuple{ &FormatPInfo::type, &FormatPInfo::desc, &FormatPInfo::desc_len, &FormatPInfo::mode };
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

    static constexpr auto fields = std::tuple{ &CountBitsInfo::mask };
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
    VifValue inst = { static_cast<Index>(~uint32_t{ 0 }) };
    // Nonzero: when `inst` is null the edge parks on nothing. Zero: the park links through
    // `inst` without testing it.
    uint32_t inst_nullable = 0;
    // With `inst`: the member in Module::vif_slots.
    uint32_t slot = kNoVifSlot;

    static constexpr auto fields = std::tuple{ &WaitEdge::signal, &WaitEdge::edge,          &WaitEdge::handle,
                                               &WaitEdge::inst,   &WaitEdge::inst_nullable, &WaitEdge::slot };
};

// `WaitEdge::handle` is absent: this wait names its signal directly.
inline constexpr Index kNoWaitHandle = static_cast<Index>(~uint32_t{ 0 });

// Extra payload for `wait`: the list of events the process suspends on. The
// process wakes when ANY listed (signal, edge) fires. `events` is a run of
// packed WaitEdge records (each six words wide) in the extra buffer.
struct WaitInfo {
    // The (signal, edge) events, as back-to-back WaitEdge records.
    ExtraRun<WaitEdge> events;

    static constexpr auto fields = std::tuple{ &WaitInfo::events };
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

    static constexpr auto fields =
      std::tuple{ &EventDetachInfo::signal, &EventDetachInfo::edge, &EventDetachInfo::count };
};

// The VCD control a `dump_control` performs: $dumpoff, $dumpon, $dumpall,
// $dumpflush (payload: imm).
enum class DumpCtl : uint32_t {
    Off,
    On,
    All,
    Flush,
};

// Which union member a tag activates. Drives payload_kind() / for_each_operand().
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
    // The op_monitor member: one operand plus a monitor.
    OpMonitor,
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

union InstPayload {
    // Inactive / nullary placeholder.
    uint32_t none;
    // Label of the enclosing NamedBlock a `disable` leaves (disable). Not an
    // operand: the target is a lexical region, resolved by the backend
    // against the stack of blocks it is currently inside.
    DisableTarget label;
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
    // One operand plus the monitor it serves (expect_wake).
    struct {
        // The operand value.
        Index op;
        // Index into Module::monitors.
        MonitorId monitor;
    } op_monitor;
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

static_assert(sizeof(InstPayload) <= 8, "payload must stay compact");
static_assert(std::is_trivially_copyable_v<InstPayload>);

// Static, unconditional per-opcode classification. Consolidates classifications
// that were previously separate lists which could -- and did -- drift.
//
// Only UNCONDITIONAL properties belong here; for a write, whose `blocks_thunk` and
// `synthesizable` depend on its form, the row of the opcode gives the refusing answers and
// effects_of those of one instruction. Several real classifications are
// operand- or payload-dependent (a `Severity` disqualifies a thunk only when its
// `defer` flag is set; a write only when its target is in the process's own
// sensitivity list), and those stay as explicit code in the analysis rather than
// being flattened into a lie here. z-absorption is not here either: the value sweep
// (Analysis.cpp) already switches on every tag to say how each op propagates z.
//
// Independent questions: none is the inverse of another. Where false is the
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
    // A process whose body holds one cannot be subscribed statically: its static entry tests
    // the same word, finds it armed at this park and resumes the process there, for an event
    // the park does not name. Such a process waits for its leading list at its head instead, like any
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
    // A float op is `pure` and not synthesizable; `Load` is neither pure nor
    // thunk-blocking and IS synthesizable.
    //
    // "Synthesizable" here is per-opcode and structural only. Shape restrictions
    // that depend on operands rather than the opcode -- a loop whose bound is not
    // static, a call that cannot be inlined -- are the legalizer's job, not this
    // table's.
    bool synthesizable = false;

    // Runs other bodies and goes on when they return (a `fork` does not).
    bool calls = false;

    // Can leave the body, or end the run, so that what follows may not execute. A
    // `break` or `continue` leaves only a loop.
    bool leaves_body = false;
};

// What a stream_op does to the buffers. The immediate is `kind | value << 3`, the value being
// the slice size of a reorder.
namespace stream_step {
inline constexpr uint32_t begin     = 0;
inline constexpr uint32_t end       = 1;
inline constexpr uint32_t join      = 2;
inline constexpr uint32_t reorder   = 3; // reverse blocks cut from the last bit (LRM 11.4.14.2)
inline constexpr uint32_t kind_bits = 3;
inline constexpr uint32_t max_value = (1u << (32 - kind_bits)) - 1;
} // namespace stream_step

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
// A function call.
inline constexpr TagInfo call{ .calls = true };
// A task enable.
inline constexpr TagInfo enable{ .blocks_thunk = true, .suspends = true, .calls = true };
// Leaves the body: a return, a disable, $finish or $exit.
inline constexpr TagInfo leaves{ .leaves_body = true };
// A return, which is also hardware.
inline constexpr TagInfo returns{ .synthesizable = true, .leaves_body = true };
} // namespace fx

// How the type of the value an opcode produces follows from its operands and payload; compute_type
// (Typing.h) applies it. The fixed types are 2-state unless stated.
namespace ty {
enum Rule : uint8_t {
    // No value: a statement, or a place producer. Nothing asks for its type.
    none,
    // One bit.
    bit,
    // A 32-bit `int`.
    i32,
    // A 32-bit 4-state `integer`.
    integer,
    // A 64-bit word: a handle, a tick count or a packed pair.
    word,
    str,
    real,
    // The first operand's type.
    first,
    // The type the payload names: a constant's, an arg's, a local's, or an op_type's.
    declared,
    // One bit, 4-state when an operand is.
    either4,
    // A case of its own in compute_type.
    custom,
};
} // namespace ty

// What an opcode list states about one opcode.
struct OpcodeInfo {
    // Mnemonic in printed IR.
    const char* name;
    PayloadKind payload;
    TagInfo     effects;
    ty::Rule    result;
};

// The opcode type of one of the IRs: the Tag of an Inst that ir/OpcodeSet.inc defines,
// which puts the type's `opcode_info` beside it.
template<class Tag>
concept Opcode = requires(Tag tag) { opcode_info(tag); };

// Maps an instruction tag to the active payload union member.
template<Opcode Tag>
constexpr PayloadKind payload_kind(Tag tag) {
    return opcode_info(tag).payload;
}

// Short mnemonic for an instruction tag (snake_case).
template<Opcode Tag>
constexpr const char* tag_name(Tag tag) {
    return opcode_info(tag).name;
}

template<Opcode Tag>
constexpr TagInfo tag_info(Tag tag) {
    return opcode_info(tag).effects;
}

template<Opcode Tag>
constexpr ty::Rule result_rule(Tag tag) {
    return opcode_info(tag).result;
}

// Whether a payload of this kind points at a record in the extra buffer.
constexpr bool has_record(PayloadKind kind) {
    using K = PayloadKind;
    switch (kind) {
        case K::OpExtra:
        case K::Extra:
        case K::Call:
        case K::CallVirtual:
        case K::TaskCall:
        case K::Display:
        case K::FDisplay:
        case K::TimeFormat:
        case K::Wait:
        case K::Sformat:
        case K::Sformatf:
        case K::Scanf:
        case K::Severity:
            return true;
        case K::None:
        case K::Label:
        case K::Scale:
        case K::Imm:
        case K::Ref:
        case K::Signal:
        case K::Unary:
        case K::Binary:
        case K::OpType:
        case K::Arg:
        case K::Local:
        case K::Repl:
        case K::OpImm:
        case K::OpMonitor:
            return false;
    }
    return false;
}

// Where that record is.
constexpr ExtraIndex record_at(PayloadKind kind, const InstPayload& p) {
    return kind == PayloadKind::OpExtra || kind == PayloadKind::FDisplay ? p.op_extra.extra : p.extra;
}

// Whether no member of `T` is left out. A record decodes from the extra buffer and its
// `fields` names every member -- it has no padding, so a missing one leaves the sizes
// short -- and so do the records its runs hold.
template<class T>
constexpr bool fields_complete() {
    if constexpr (requires { T::fields; }) {
        return ExtraPayload<T> &&
               std::apply(
                 []<class... M, class... C>(M C::*...) {
                     static_assert((std::is_base_of_v<C, T> && ...), "a member of the record or of a base of it");
                     return (sizeof(M) + ...) == sizeof(T) && (fields_complete<M>() && ...);
                 },
                 T::fields);
    } else if constexpr (requires { typename T::element; }) {
        using E = typename T::element;
        if constexpr (std::is_class_v<E>) {
            return requires { E::fields; } && fields_complete<E>();
        } else {
            return true;
        }
    } else {
        return true;
    }
}

// What a row of an opcode list can name: a record, or a bare run.
template<class R>
concept ExtraRecord = (requires { R::fields; } || requires { typename R::element; }) && fields_complete<R>();

// MIR's Inst: the shared opcodes and those only MIR has.
#define CLOTHO_OWN_OPCODES "ir/MirOpcodes.def"
#include "OpcodeSet.inc"
#undef CLOTHO_OWN_OPCODES

// fn(member) for each member of `record`, in the order its `fields` lists them. A bare
// run that is itself the record (concat's parts) is its one member.
template<class R, class Fn>
constexpr void for_each_field(R& record, Fn&& fn) {
    if constexpr (requires { record.fields; }) {
        std::apply([&](auto... member) { (fn(record.*member), ...); }, record.fields);
    } else {
        fn(record);
    }
}

// fn(slot) for each Index the payload holds itself, and record() where the operands of the
// record it points at come, so that the two together are in operand order. `P` is
// InstPayload, const for a walk that reads and not for one that renumbers.
template<class P, class Fn, class Record>
constexpr void for_each_payload_operand(PayloadKind kind, P& p, Fn&& fn, Record&& record) {
    using K = PayloadKind;
    switch (kind) {
        case K::Unary:
            fn(p.unary);
            return;
        case K::Binary:
            fn(p.binary.l);
            fn(p.binary.r);
            return;
        case K::OpType:
            fn(p.op_type.op);
            return;
        case K::Repl:
            fn(p.repl.value);
            return;
        case K::OpImm:
            fn(p.op_imm.op);
            return;
        case K::OpMonitor:
            fn(p.op_monitor.op);
            return;
        case K::OpExtra:
            fn(p.op_extra.op);
            record();
            return;
        // The descriptor follows the value arguments.
        case K::FDisplay:
            record();
            fn(p.op_extra.op);
            return;
        case K::Extra:
        case K::Call:
        case K::CallVirtual:
        case K::TaskCall:
        case K::Display:
        case K::TimeFormat:
        case K::Wait:
        case K::Sformat:
        case K::Sformatf:
        case K::Scanf:
        case K::Severity:
            record();
            return;
        case K::None:
        case K::Label:
        case K::Scale:
        case K::Imm:
        case K::Ref:
        case K::Signal:
        case K::Arg:
        case K::Local:
            return;
    }
}

// fn(Index) for each operand a record holds: an Index member other than kNoIndex, a run
// of them, and those of the records in its runs.
template<class R, class Fn>
void for_each_record_operand(const R& record, std::span<const uint32_t> extra, Fn& fn) {
    for_each_field(record, [&]<class T>(const T& field) {
        if constexpr (std::is_same_v<T, Index>) {
            if (field != kNoIndex) {
                fn(field);
            }
        } else if constexpr (std::is_same_v<T, ExtraRun<Index>>) {
            for (const Index op : decode_slice(extra, field)) {
                fn(op);
            }
        } else if constexpr (requires { T::element::fields; }) {
            for (const auto& element : decode_run(extra, field)) {
                for_each_record_operand(element, extra, fn);
            }
        }
    });
}

// Whether `tag` converts an integral value to another width or domain without
// otherwise changing it: the instructions a pass looks through to find the value.
constexpr bool is_conversion(Inst::Tag tag) {
    return tag == Inst::Tag::ZExt || tag == Inst::Tag::SExt || tag == Inst::Tag::Trunc || tag == Inst::Tag::ToFour ||
           tag == Inst::Tag::ToTwo;
}

// A read-only window onto the columns of a body of either IR (`I` is its Inst), finished
// or still growing: what value typing (Typing.h) reads, so an `Ir` and a Builder are typed
// by the same function. Views do not own; they are valid until the body they look at
// changes.
template<class I>
struct BasicIrView {
    std::span<const typename I::Tag> tags;
    std::span<const InstPayload>     payloads;
    std::span<const uint32_t>        extra;

    typename I::Tag tag(Index i) const {
        return tags[static_cast<uint32_t>(i)];
    }

    const InstPayload& payload(Index i) const {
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

using IrView = BasicIrView<Inst>;

// A family of cross-table handles an IR body carries (Ir::rebased).
enum class HandleFamily : uint8_t {
    // Signal, wherever a body names one for its storage.
    Signal,
    // Signal that names only a layout: some instance's member, standing for
    // that member of whichever instance a virtual interface handle supplies
    // (IfaceMember::signal; LRM 25.9).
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
// procedural `assign` (LRM 10.6; rule R14 of runtime/TraceCheck.cpp). The state
// of an override lives in hidden signals the frontend lowers (a variable's `<var>$force_site`
// and `<var>$assign_site`, the mask of a net's forced bits), and the value it gives
// is stored by plain stores, so the backend cannot tell the stores that begin, end and apply
// an override from any other store. The frontend marks them, by instruction index in a
// sparse table of the body (Ir::override_mark), the way a construct's end is recorded.
//
// A mark describes its store to the trace and changes nothing else; what keeps the store from
// being held is WriteInfo::by. A mark names only instructions the body has anyway (lvalues the
// lowering emitted for the statement), never a signal handle, and is read only by a backend that
// plants the trace (a build with CLOTHO_EXTRA_ASSERTS, SimulationConfig::trace_check), to report
// an event after the store.
enum class OverrideKind : uint8_t {
    // The store writes the state signal that is its lvalue: a variable's `force_site` (a
    // `force` site's id, zero for `release`), its `assign_site` (an `assign` site's id, zero
    // for `deassign`), or the mask of the forced bits of a net, from a force or a release.
    ForceState,
    AssignState,
    SiteState,
    // The store gives its lvalue the value the override holds: the statement that began it,
    // or the process that re-evaluates its right-hand side while it stays in force. A
    // ForceApply and an AssignApply target a variable and name the layer's state signal in
    // `state`.
    ForceApply,
    AssignApply,
    // The store is the net resolver's one store of a net that has force sites: the value
    // of its drivers with the forced bits laid over it. A store, which names the mask of
    // those bits in `state` and the signal that holds their value in `shadow`, or the
    // copy of a whole unpacked net, which names neither.
    Resolve,
};

struct OverrideMark {
    OverrideKind kind = OverrideKind::ForceState;
    // The lvalue of a state signal, an instruction before the store: ForceApply and
    // AssignApply, and Resolve's mask. kNoIndex for the other kinds.
    Index state = kNoIndex;
    // The lvalue of the signal that holds the forced value, an instruction before the store:
    // Resolve. kNoIndex for the other kinds.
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

    // The (signal, edge) triggers of a write that waits on events, viewed directly over the extra
    // buffer (see wait_edges).
    std::span<const IntraTrigger> intra_trigs(ExtraRun<IntraTrigger> run) const {
        return decode_run(extra_raw(), run);
    }

    // The (signal, edge) events of a `wait` instruction's WaitInfo, in order,
    // viewed directly over the extra buffer: WaitEdge is padding-free
    // (ExtraPayload), so the packed records overlay the words exactly. Valid
    // while this Ir lives, like every other extra view.
    std::span<const WaitEdge> wait_edges(ExtraIndex info) const {
        return decode_run(extra_raw(), extra_data<WaitInfo>(info).events);
    }

    // Visit every SSA operand of `inst` exactly once, in operand order: the
    // payload's own, and those of its record in the order the record lists its
    // members. Region bodies are not operands (walk them via region()), nor is a
    // value a region yields (RegionValue), nor a wait edge's VifValue. Every
    // index visited is a real instruction created before `inst`. Runs are read
    // in place: the walk allocates nothing.
    template<typename Fn>
    void for_each_operand(Index inst, Fn&& fn) const {
        const Inst::Tag         t    = tag(inst);
        const Inst::PayloadKind kind = payload_kind(t);
        const Inst::Payload&    p    = payload(inst);
        for_each_payload_operand(kind, p, fn, [&] {
            with_record(t, [&]<class R>(std::type_identity<R>) {
                for_each_record_operand(decode_extra<R>(extra_raw(), record_at(kind, p)), extra_raw(), fn);
            });
        });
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
// instruction. `Body` is an Ir, or the Builder of one.
template<class Body>
Index select_base(const Body& ir, Index i) {
    using Tag = std::remove_cvref_t<decltype(ir.tag(i))>;
    switch (ir.tag(i)) {
        case Tag::BitSelect:
            return ir.payload(i).binary.l;
        case Tag::PartSelect:
        case Tag::DynPartSelect:
        case Tag::ElemSelect:
        case Tag::ArrSlice:
        case Tag::MemberSelect:
            return ir.payload(i).op_extra.op;
        default:
            return kNoIndex;
    }
}

// Walk an lvalue select chain (bit / part / element selects) to its root leaf.
// The single walker every lvalue-classifying pass shares (NBA targeting, task
// copy-out targets, may-z storage resolution), so they cannot drift apart when
// a select form is added.
template<class Body>
LvalueRoot lvalue_root(const Body& ir, Index lv) {
    bool whole = true;
    for (Index base = select_base(ir, lv); base != kNoIndex; base = select_base(ir, lv)) {
        lv    = base;
        whole = false;
    }
    return { lv, whole };
}

// What the place `lv` is part of, through selects and the entries of associative arrays: a
// Signal, Local, HandleDeref or another root. A write of `lv` is a write of it (LRM 13.5.2).
template<class Body>
Index variable_root(const Body& ir, Index lv) {
    using Tag = std::remove_cvref_t<decltype(ir.tag(lv))>;
    for (;;) {
        lv = lvalue_root(ir, lv).root;
        switch (ir.tag(lv)) {
            case Tag::AssocSelect:
                lv = ir.payload(lv).op_extra.op;
                break;
            case Tag::AssocDefault:
                lv = ir.payload(lv).op_type.op;
                break;
            default:
                return lv;
        }
    }
}

// An instruction that writes a whole value to a place, as write_form_of describes it. A write of a
// part of a value in place (a container method, a string character) is not one.
struct Write {
    // The place written.
    Index place = kNoIndex;
    // The value, or the place it is copied or moved from.
    Index       value  = kNoIndex;
    WriteSource source = WriteSource::Value;
    WriteWhen   when   = WriteWhen::Now;
    // The delay of NbaAfter and Inertial, the count of NbaOn, else kNoIndex.
    Index timing = kNoIndex;
    // The triggers of NbaOn.
    ExtraRun<IntraTrigger> triggers{};
    // As in WriteInfo.
    Ref     type = Ref::Invalid;
    WriteBy by   = WriteBy::Statement;

    [[nodiscard]] bool nonblocking() const {
        return is_nonblocking(when);
    }

    [[nodiscard]] bool timed() const {
        return is_timed(when);
    }

    // `place = value`, of one value.
    [[nodiscard]] bool blocking_value() const {
        return when == WriteWhen::Now && source == WriteSource::Value;
    }

    // `place <= value`, of one value, with no intra-assignment timing.
    [[nodiscard]] bool nonblocking_value() const {
        return when == WriteWhen::Nba && source == WriteSource::Value;
    }

    // A blocking write of a value or of a whole struct or array: every blocking write but that of
    // a whole container.
    [[nodiscard]] bool blocking_store() const {
        return when == WriteWhen::Now && (source == WriteSource::Value || source == WriteSource::CopyAggregate);
    }
};

// The write that instruction `i` of `ir`, an Ir or the Builder of one, performs, or nullopt if it
// writes no whole value. What a pass asks in order to find the writes of a body.
template<class Body>
std::optional<Write> write_form_of(const Body& ir, Index i) {
    using Tag = std::remove_cvref_t<decltype(ir.tag(i))>;
    if (ir.tag(i) != Tag::Write) {
        return std::nullopt;
    }
    const InstPayload& p    = ir.payload(i);
    const auto         info = ir.template extra_data<WriteInfo>(p.op_extra.extra);
    // A form no pass knows must not be taken for one that they do.
    assert(info.source <= WriteSource::MoveContainer && info.when <= WriteWhen::Inertial &&
           "a write of an unknown form");
    return Write{ .place    = p.op_extra.op,
                  .value    = info.value,
                  .source   = info.source,
                  .when     = info.when,
                  .timing   = info.timing,
                  .triggers = info.triggers,
                  .type     = info.type,
                  .by       = info.by };
}

// What can drop a write: its variable is held while any state of `state` is nonzero.
struct Hold {
    ForceState state;
    // The Signal or IfaceSignal instruction at the root of the place written. Through a virtual
    // interface handle, `state` is the representative's, and the states read are those of the
    // instance the handle names.
    Index root = kNoIndex;

    // The state signals a dropped write depends on.
    template<class Fn>
    void for_each_state(Fn&& fn) const {
        fn(state.force_site);
        if (state.assign_site != kNoSignal) {
            fn(state.assign_site);
        }
    }
};

// The variable that the write `w` of `ir` updates, if it can be held: its states and the root
// of the place, whoever makes the write. `state_of` as for hold_of.
template<class Body, class StateOf>
std::optional<Hold> hold_of_target(const Body& ir, const Write& w, StateOf&& state_of) {
    using Tag             = std::remove_cvref_t<decltype(ir.tag(w.place))>;
    const Index root      = variable_root(ir, w.place);
    bool        by_handle = false;
    Signal      signal{};
    switch (ir.tag(root)) {
        case Tag::Signal:
            signal = ir.payload(root).signal;
            break;
        case Tag::IfaceSignal:
            signal    = ir.template extra_data<IfaceMember>(ir.payload(root).op_extra.extra).signal.rep;
            by_handle = true;
            break;
        // Storage that has no signal.
        case Tag::Local:
        case Tag::HandleDeref:
            return std::nullopt;
        default:
            // A formal's value, which only MIR has.
            if constexpr (requires { Tag::Arg; }) {
                if (ir.tag(root) == Tag::Arg) {
                    return std::nullopt;
                }
            }
            // A place of an unknown kind could name a signal that is held.
            assert(false && "a write to a place of an unknown kind");
            std::abort();
    }
    const ForceState state = state_of(signal);
    if (!state.holdable() || (by_handle && state.by_name_only)) {
        return std::nullopt;
    }
    return Hold{ .state = state, .root = root };
}

// The hold that the write at `i` is subject to (LRM 10.6.2), or nullopt if `i` is no write or
// nothing can drop it. `state_of(signal)` is the ForceState of a signal of the table `ir` refers
// to. This is the one answer to whether a write can be held: code generation tests what it
// returns, and a pass asks it whether a write is certain to happen and what it reads.
//
// A write by an override (WriteBy) is never held. A write through a `ref` formal is not tested.
template<class Body, class StateOf>
std::optional<Hold> hold_of(const Body& ir, Index i, StateOf&& state_of) {
    const std::optional<Write> w = write_form_of(ir, i);
    if (!w || w->by == WriteBy::Override) {
        return std::nullopt;
    }
    return hold_of_target(ir, *w, state_of);
}

// A write with what can drop it.
struct ResolvedWrite : Write {
    std::optional<Hold> hold;

    // A nonblocking_value() that nothing can drop.
    [[nodiscard]] bool plain_nonblocking() const {
        return nonblocking_value() && !hold;
    }

    // Whether hardware has the write: `=` of a value or of a whole struct or array, or `<=` of a
    // value, that nothing can drop (LRM 10.6.2). It has no intra-assignment timing and no
    // assignment of a whole container.
    [[nodiscard]] bool has_hardware_form() const {
        return !hold && (blocking_store() || nonblocking_value());
    }
};

// What a pass asks of a body whose signal handles are those of `Table`, a Module or a Unit, which
// says by force_of(Signal) what can hold each. A write that can be held may not happen, and reads
// the signals that say so, which no instruction of the body names: a pass takes both from these.
template<class Table>
class SignalQueries {
public:
    // ir::hold_of for the instruction `i` of `body`.
    template<class Body>
    [[nodiscard]] std::optional<Hold> hold_of(const Body& body, Index i) const {
        return ir::hold_of(body, i, [this](Signal s) { return table().force_of(s); });
    }

    // ir::write_form_of, with the write's hold.
    template<class Body>
    [[nodiscard]] std::optional<ResolvedWrite> write_of(const Body& body, Index i) const {
        const std::optional<Write> w = ir::write_form_of(body, i);
        if (!w) {
            return std::nullopt;
        }
        return ResolvedWrite{ *w, hold_of(body, i) };
    }

    // What TagInfo states about the instruction `i`, which for a write depends on its form and on
    // whether something can drop it.
    template<class Body>
    [[nodiscard]] TagInfo effects_of(const Body& body, Index i) const {
        const std::optional<ResolvedWrite> w = write_of(body, i);
        if (!w) {
            return tag_info(body.tag(i));
        }
        switch (w->when) {
            // The record of a deferred update is anchored on the coroutine.
            case WriteWhen::NbaAfter:
            case WriteWhen::NbaOn:
            case WriteWhen::Inertial:
                return fx::blocks;
            case WriteWhen::Now:
            case WriteWhen::Nba:
                break;
        }
        return w->has_hardware_form() ? fx::hw : fx::none;
    }

    // fn(state, i) for each state signal that the write at `i` of `body` tests: what the body
    // reads without an instruction that says so.
    template<class Fn>
    void for_each_state_read(const Ir& body, Fn&& fn) const {
        for (uint32_t k = 0; k < body.inst_count(); ++k) {
            const auto i = static_cast<Index>(k);
            if (const std::optional<Hold> hold = hold_of(body, i)) {
                hold->for_each_state([&](Signal s) { fn(s, i); });
            }
        }
    }

    // Give `m` every handle by which `body` names something: those of its instructions and
    // records (Ir::rebased) and the states its held writes test. `m` changes none.
    void visit_handles(const Ir& body, HandleMapper& m) const {
        (void)body.rebased(m);
        for_each_state_read(body,
                            [&](Signal s, Index) { (void)m.map(HandleFamily::Signal, static_cast<uint32_t>(s)); });
    }

private:
    const Table& table() const {
        return static_cast<const Table&>(*this);
    }
};

} // namespace clotho::ir
