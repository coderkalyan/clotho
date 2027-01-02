#pragma once

// Process IR construction. A Builder owns the growable build-time storage
// (instruction columns + extra side-table) of one body. BasicBuilder is what the builders
// of MIR (ir::Builder, below) and HIR (hir/Builder.h) share. Either produces an immutable
// `Ir` via finish(), and is spent after it.
//
// Structured control flow: instructions accumulate into the current region.
// open_region()/close_region() bracket a nested body (e.g. a cond branch);
// close_region() returns the region's slice, to be handed to cond(). The
// outermost (root) region is sealed by finish().
//
// One emit method per instruction shape. Variants sharing a payload
// (arithmetic, bitwise, ...) go through the generic unary()/binary().

#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "InternPool.h"
#include "Ir.h"
#include "Module.h"
#include "TypeModel.h"
#include "Typing.h"

namespace clotho::hir {
class Builder;
} // namespace clotho::hir

namespace clotho::ir {

class Place;

// Either of the two, where which one is only known case by case, by the type of what is
// read or computed (types::is_by_address), or by the direction of a call's formal:
// the value an `input` takes, or the place an `output`, `inout` or `ref` reads and
// writes through (LRM 13.5).
using Operand = std::variant<Index, Place>;

// An instruction naming somewhere to read or write: a signal, a local, an element,
// a member, a slice or bit of one, the body of a class object, an interface member, an
// associative entry. Distinct from `Index`, the result of an instruction that computes
// a value, in both directions and without a conversion: a place is read with
// Builder::load and written with Builder::write, never combined arithmetically, and
// only the Builder can name one, because only an instruction that makes one does.
// Costs nothing at run time.
class Place {
public:
    Place() = delete;

    friend constexpr bool operator==(Place, Place) = default;

private:
    template<class>
    friend class BasicBuilder;
    friend constexpr Index place_as_value(const Operand& operand);

    explicit constexpr Place(Index i)
      : i_(i) {}

    Index i_;
};

// The instruction behind an operand, whichever it is: what an operand slot records.
//
// A struct, an array or a container has no value form: the IR carries it as the place
// it lives at. An instruction that takes either takes an Operand. Calling this anywhere
// but in the Builder puts such a place where an Index is expected, which marks a spot
// the place-and-value split of the new IR has to give a representation of its own. It
// is not a way to read a place: that is Builder::load.
[[nodiscard]] constexpr Index place_as_value(const Operand& operand) {
    const Place* p = std::get_if<Place>(&operand);
    return p != nullptr ? p->i_ : *std::get_if<Index>(&operand);
}

// The value of an operand the caller knows is not a place.
[[nodiscard]] constexpr Index as_value(const Operand& operand) {
    const Index* v = std::get_if<Index>(&operand);
    assert(v != nullptr && "an operand used as a value is a place");
    return *v;
}

// What a write gives its place: a value, or what another place holds.
struct WriteFrom {
    WriteFrom(Index v)
      : value(v) {}

    // A copy of what the struct, array or container at `src` holds. The type of the place
    // written says which of them it is (Builder::write).
    static WriteFrom copy(Place src) {
        return { place_as_value(src), Take::Copy };
    }

    // What the container at `src` holds, a temporary with no further use: its elements may move
    // instead, which leaves it empty.
    static WriteFrom move(Place src) {
        return { place_as_value(src), Take::Move };
    }

    // What is taken from `value`: the value itself, or from the place it is, a copy or the
    // contents.
    enum class Take { Value, Copy, Move };

    Index value;
    Take  take = Take::Value;

private:
    WriteFrom(Index v, Take t)
      : value(v)
      , take(t) {}
};

// A write that a `force`, a procedural `assign` or a net resolver makes of its own, with the
// places its mark names (OverrideMark).
struct OverrideWrite {
    OverrideKind         kind;
    std::optional<Place> state  = std::nullopt;
    std::optional<Place> shadow = std::nullopt;
};

// When the update of a write happens (WriteWhen), with what that needs.
struct WriteTime {
    WriteTime(WriteWhen w = WriteWhen::Now)
      : when(w) {
        assert((w == WriteWhen::Now || w == WriteWhen::Nba) && "a deferred update says how long it waits");
    }

    // `<= #delay` (LRM 9.4.5): `delay` in scaled ticks.
    static WriteTime after(Index delay) {
        return { WriteWhen::NbaAfter, delay, {} };
    }

    // `<= repeat (count) @(triggers)` (LRM 9.4.5); `count` is a constant 1 for a plain `@e`.
    static WriteTime on(Index count, ExtraRun<IntraTrigger> triggers) {
        return { WriteWhen::NbaOn, count, triggers };
    }

    // `assign #delay` (LRM 10.3.3): a change supersedes a still-pending update.
    static WriteTime inertial(Index delay) {
        return { WriteWhen::Inertial, delay, {} };
    }

    // As Write::nonblocking() and Write::timed().
    [[nodiscard]] bool nonblocking() const {
        return is_nonblocking(when);
    }

    [[nodiscard]] bool timed() const {
        return is_timed(when);
    }

    WriteWhen              when;
    Index                  timing = kNoIndex;
    ExtraRun<IntraTrigger> triggers{};

private:
    WriteTime(WriteWhen w, Index t, ExtraRun<IntraTrigger> r)
      : when(w)
      , timing(t)
      , triggers(r) {}
};

// A body of either IR while it grows (`I` is its Inst), with the emit functions of the
// opcodes both have.
template<class I>
class BasicBuilder {
public:
    using Tag = typename I::Tag;

    // The type of the value instruction `i` produces (Typing.h), so the frontend
    // can see what it is about to combine rather than assume it. Derived from the
    // instructions emitted so far and memoized; it is what the backend and the
    // verifier will compute for `i` once the body is finished. A call to a
    // function reserved but not yet built is typed by its declared return type.
    ValueType type_of(Index i);
    // The type of the storage `p` names.
    ValueType type_of(Place p) {
        return type_of(p.i_);
    }

    // Whether a select on the way to `p` is from a packed value, as also a member of an
    // unpacked union is.
    [[nodiscard]] bool selects_packed(Place p) const {
        for (Index i = place_as_value(p);;) {
            switch (tag(i)) {
                case Tag::BitSelect:
                case Tag::PartSelect:
                case Tag::DynPartSelect:
                    return true;
                case Tag::ElemSelect:
                case Tag::ArrSlice:
                case Tag::MemberSelect:
                case Tag::AssocSelect:
                    i = payload(i).op_extra.op;
                    break;
                case Tag::AssocDefault:
                    i = payload(i).op_type.op;
                    break;
                default:
                    return false;
            }
        }
    }
    // What `p` selects from, and the index or key it selects with, none for a member: nothing
    // where `p` is no element, entry or member of an unpacked value.
    struct Selected {
        Place                base;
        std::optional<Index> index;
    };
    [[nodiscard]] std::optional<Selected> selected(Place p) const {
        const Index i = place_as_value(p);
        if (tag(i) != Tag::ElemSelect && tag(i) != Tag::AssocSelect && tag(i) != Tag::MemberSelect) {
            return std::nullopt;
        }
        const auto [base, extra] = payload(i).op_extra;
        std::optional<Index> index;
        if (tag(i) == Tag::ElemSelect) {
            index = extra_data<ElemSelect>(extra).index;
        } else if (tag(i) == Tag::AssocSelect) {
            index = extra_data<AssocArg>(extra).arg;
        }
        return Selected{ Place(base), index };
    }
    // The tag, the payload and a record of the extra table of what has been emitted.
    [[nodiscard]] Tag tag(Index i) const {
        return tags_[static_cast<uint32_t>(i)];
    }
    [[nodiscard]] const InstPayload& payload(Index i) const {
        return payloads_[static_cast<uint32_t>(i)];
    }
    template<class T>
    [[nodiscard]] T extra_data(ExtraIndex at) const {
        return decode_extra<T>(extra_, at);
    }

    // -- Leaves --
    Index constant(Ref value, SourceLoc loc);
    Place signal(Signal sig, SourceLoc loc);
    // A function-frame local slot; `index` selects the slot, `type` gives its storage
    // width / domain.
    Place local(uint32_t index, Ref type, SourceLoc loc);
    // The hierarchical path of the instance the body belongs to, as a string value
    // (Inst::Tag::InstPath).
    Index inst_path(SourceLoc loc);

    // -- Named events (LRM 15.5) --
    // `-> e`: blocking trigger of the event whose synthetic signal is `sig`.
    Index event_new(SourceLoc loc);
    Index event_trigger(Index handle, SourceLoc loc);
    // `e.triggered`: 1-bit "triggered this time step" property of event `sig`.
    Index event_triggered(Index handle, SourceLoc loc);
    // The identity number of the object a class or event handle refers to.
    Index handle_identity(Index handle, SourceLoc loc);
    // `->> e`: nonblocking trigger of event `sig` (deferred to the NBA region).
    Index event_trigger_nb(Index handle, SourceLoc loc);
    // `->> #d e`: delayed nonblocking trigger; `delay` is the tick count.
    Index event_trigger_nb_delayed(Index handle, Index delay, SourceLoc loc);
    Index event_trigger_nb_event(Index handle, Signal sig, uint32_t edge, uint32_t count,
                                 SourceLoc loc);

    // -- Generic ops sharing a payload shape --
    // tag must be a unary-payload op that takes a value (bnot, lnot, red_*).
    Index unary(Tag tag, Index op, SourceLoc loc);
    // tag must be a binary-payload op that takes values (arithmetic, bitwise, shift,
    // compare, logical and/or).
    Index binary(Tag tag, Index l, Index r, SourceLoc loc);

    // Read the value at `place`. A string is not copied: the value is the variable's own
    // storage, so a later write to the variable changes what it reads.
    Index load(Place place, SourceLoc loc);
    // A string method or stream target that writes the string at `dst` from `value`
    // (StrItoa, StrHextoa, StrOctoa, StrBintoa, StrRealtoa, StrAppendByte).
    Index str_write(Tag tag, Place dst, Index value, SourceLoc loc);

    // Write `from` to `dst` (WriteInfo): `=`, `<=`, with intra-assignment timing or as the update
    // of a delayed continuous assignment. In MIR nothing tests the variable's `force` or
    // `assign` state but what `hold` names; lowering writes with hir::Builder::write.
    Index write(Place dst, WriteFrom from, SourceLoc loc, WriteTime time = {}, WriteHold hold = {});

    // Record that the write `store` (as write() returns it) is one
    // of the writes of a force, of a procedural `assign` or of a net's resolver, with the
    // places the mark names (OverrideMark). It adds no instruction, and the places it names
    // are ones the statement emitted anyway. A write so marked is not tested against
    // the variable's `force` or `assign` state; the mark also reaches the scheduler trace.
    void mark_override(Index                store,
                       OverrideKind         kind,
                       std::optional<Place> state  = std::nullopt,
                       std::optional<Place> shadow = std::nullopt) {
        override_marks_.emplace(static_cast<uint32_t>(store),
                                OverrideMark{ .kind   = kind,
                                              .state  = state ? state->i_ : kNoIndex,
                                              .shadow = shadow ? shadow->i_ : kNoIndex });
    }

    // Pack a run of (signal, edge) triggers into the extra buffer for
    // a write that waits on events. Packed ONCE per statement and shared by every leaf a
    // decomposing target expands to, so an N-leaf `{a,b} <= @(x or y) v` interns
    // one trigger list, not N.
    ExtraRun<IntraTrigger> intra_trigger_run(std::span<const IntraTrigger> trigs) {
        const auto start = static_cast<uint32_t>(extra_.size());
        for (const IntraTrigger& t : trigs) {
            constexpr size_t n     = sizeof(IntraTrigger) / sizeof(uint32_t);
            const auto       words = std::bit_cast<std::array<uint32_t, n>>(t);
            extra_.insert(extra_.end(), words.begin(), words.end());
        }
        const auto end = static_cast<uint32_t>(extra_.size());

        return { { static_cast<ExtraIndex>(start), static_cast<ExtraIndex>(end) } };
    }

    // -- Conversions --
    // Widen / narrow / change the domain of an integral value to `type` (see
    // Inst::Tag::ZExt). Each is one instruction and the caller says which; most code
    // wants convert().
    Index zext(Index op, Ref type, SourceLoc loc);
    Index sext(Index op, Ref type, SourceLoc loc);
    Index trunc(Index op, Ref type, SourceLoc loc);
    Index to_four(Index op, Ref type, SourceLoc loc);
    Index to_two(Index op, Ref type, SourceLoc loc);
    // Convert the integral value `op` to `type`: x/z bits first become 0 if the
    // target is 2-state (LRM 6.3.1), then the width changes (a widening copies the
    // top bit when `sign_extend`, else fills with zeros), then a 4-state target gains
    // its x/z plane. Emits nothing for a value already of that width and domain.
    // Whether to sign-extend is the language's call, not a property of the value:
    // LRM 11.8.3 takes the SOURCE's signedness for an assignment or a cast,
    // LRM 11.8.2 the propagated TARGET's for an operand.
    Index convert(Index op, Ref type, bool sign_extend, SourceLoc loc);

    // -- Irregular shapes --

    // Emit a float conversion (ItoF / FtoI / FtoITrunc / FBitcast / FResize)
    // of `op` to `type`.
    Index float_cvt(Tag tag, Index op, Ref type, SourceLoc loc);

    // Emit a real math system function call (LRM §20.8.2).
    Index real_math(RealMathOp op, std::span<const Index> args, SourceLoc loc);
    Index repl(Index value, uint32_t count, SourceLoc loc);
    // {<<slice{...}} block reversal of the built stream value `op` (LRM
    // 11.4.14.2). The result keeps op's width.
    Index stream_reverse(Index op, uint32_t slice, SourceLoc loc);
    // The stream buffer operations; see Opcodes.def.
    Index stream_begin(SourceLoc loc);
    Index stream_end(SourceLoc loc);
    Index stream_join(SourceLoc loc);
    Index stream_put(Index value, SourceLoc loc);
    Index stream_put_place(Place array, SourceLoc loc);
    // The run of `count` elements from index `first`; see Opcodes.def.
    Index stream_put_run(Place array, Index first, Index count, SourceLoc loc);
    // `two_state`: no x or z bit can be in the stream.
    Index stream_fill(Place array, Index pos, bool two_state, SourceLoc loc);
    Index stream_fill_run(Place array, Index pos, Index first, Index count, bool two_state, SourceLoc loc);
    Index stream_fill_string(Place string, Index pos, Index count, SourceLoc loc);
    Index stream_reorder(uint32_t slice, SourceLoc loc);
    Index stream_undo(Index length, uint32_t slice, SourceLoc loc);
    Index stream_length(SourceLoc loc);
    Index stream_get(Index pos, Ref type, SourceLoc loc);
    // Resistive pull of a resolved tri0/tri1 net value: a still-Z bit becomes
    // `pull` (0 or 1), everything else is unchanged (LRM 6.6.4). Keeps op's width.
    Index net_pull(Index op, uint32_t pull, SourceLoc loc);
    // Strengthless multi-driver resolution (LRM 6.6) of every driver value of a
    // net at once; `tag` is WireRes, WandRes or WorRes. See Inst::Tag::WireRes.
    Index net_res(Tag tag, std::span<const Index> drivers, SourceLoc loc);
    // Drive-strength multi-driver resolution: fold `slots` (driver values) by
    // per-driver strength (`strengths`, packed strength0<<8 | strength1, parallel
    // to slots) into one 4-state net value. See Inst::Tag::StrengthRes.
    Index strength_res(std::span<const Index> slots, std::span<const uint16_t> strengths, SourceLoc loc);
    Index select(Index cond, Index a, Index b, SourceLoc loc);
    Index concat(std::span<const Index> parts, SourceLoc loc);
    // Where `p` is in the place `in`, or with `elements` which element of the array `in` has it: a position, or all
    // ones if it is not there. See Inst::Tag::FindPlace.
    Index find_place(Place p, Place in, bool elements, SourceLoc loc);
    // The place that the last select of `p`, an entry of an associative array included, selects from.
    // Nothing if `p` is a variable.
    [[nodiscard]] std::optional<Place> selected_from(Place p) const;
    // What the last select of `p` selects from `base`, a place of the type it was applied to. The
    // index is not evaluated again.
    Place select_again(Place p, Place base, SourceLoc loc);
    // The selects below name part of a place.
    //
    // The bit at runtime position `bit` of a packed vector.
    Place bit_select(Place base, Index bit, SourceLoc loc);
    Place part_select(Place base, uint32_t msb, uint32_t lsb, SourceLoc loc);
    // Runtime-offset, constant-width part-select base[offset +: width]. `offset` is
    // the already-lowered value of the low selected bit.
    Place dyn_part_select(Place base, Index offset, uint32_t width, SourceLoc loc);
    // Unpacked-array element select base[index]. `array_type` is the interned
    // UnpackedArray type being indexed (gives element stride + declared bounds).
    Place elem_select(Place base, Index index, Ref array_type, SourceLoc loc);
    // Constant-bounds slice of a fixed unpacked array. `slice_type` is the
    // slice's own UnpackedArray type; `first_pos` the 0-based storage position
    // of its first element in the base array. Yields a position-0-anchored
    // sub-array place (see Inst::Tag::ArrSlice).
    Place arr_slice(Place base, Ref slice_type, uint32_t first_pos, SourceLoc loc);
    // Unpacked-struct member select base.field. `field_index` is the member's
    // declaration-order position; `struct_type` is the interned unpacked
    // Kind::Struct type being accessed (gives per-member layout).
    Place member_select(Place base, uint32_t field_index, Ref struct_type, SourceLoc loc);
    // Class `new` (LRM 8.7): allocate + power-on the object body of `class_type`
    // (a Kind::Class), yielding the object handle (a 2-state 64-bit value). The
    // constructor call is emitted separately.
    Index class_new(Ref class_type, SourceLoc loc);
    // As class_new, leaving all but the events zero for the class_reset of each class.
    Index class_new_bare(Ref class_type, SourceLoc loc);
    // Gives members [first, first + count) of the object body `body` their
    // uninitialized values (LRM 8.7).
    void class_reset(Place body, uint32_t first, uint32_t count, SourceLoc loc);
    // Dereference a class object handle value to the aggregate place rooted at the
    // object body. `handle` is the loaded handle value; `class_type` the Kind::Class
    // giving the body layout. A following member_select addresses a property.
    Place handle_deref(Index handle, Ref class_type, SourceLoc loc);
    // Virtual interface handle naming the elaborated interface instance whose
    // InstanceScope id is `scope` (LRM 25.9).
    Index iface_ref(uint32_t scope, SourceLoc loc);
    // Member of the interface instance `handle` names, as an lvalue. `rep` is any
    // real instance's copy of that member: it supplies the def-local field index,
    // the handle supplies the instance base.
    Place iface_signal(Index handle, Signal rep, uint32_t slot, SourceLoc loc);
    // `$cast` dynamic type test (LRM 8.16): 1 when the object `handle` refers to
    // is of `class_type` or of a class derived from it, else 0. A null handle
    // answers 1; the frontend emits this only for a cast-compatible pair.
    Index class_is_a(Index handle, Ref class_type, SourceLoc loc);
    // Does the object `handle` refers to belong to a class that implements the
    // interface class `iface_type` (LRM 8.26.5)? -> 1-bit 2-state; a null handle
    // answers 1, like class_is_a.
    Index class_implements(Index handle, Ref iface_type, SourceLoc loc);
    // 1-bit equality of two whole unpacked aggregates or containers of `type`, `==` or
    // `===` by `mode`.
    Index agg_eq(Place lhs, Place rhs, Ref type, AggEqMode mode, SourceLoc loc);
    // Operations on the handle place of a container. `array_type`, `queue_type` and
    // `assoc_type` are its interned type.
    // arr = new[size] [ (init) ]: reallocate, copying from the source handle place
    // `init` when there is one.
    Index dyn_array_new(Place arr, Index size, std::optional<Place> init, Ref array_type, SourceLoc loc);
    // q.push_back(e) / q.push_front(e): append the element `elem`.
    Index queue_push(Place q, Operand elem, bool front, Ref queue_type, SourceLoc loc);
    // q.pop_back() / q.pop_front(): remove and return the tail / head element. An
    // aggregate or container element is the place of the removed element's storage.
    Operand queue_pop(Place q, bool front, Ref queue_type, SourceLoc loc);
    // q.insert(idx, e): insert `elem` before position `idx`.
    Index queue_insert(Place q, Index idx, Operand elem, Ref queue_type, SourceLoc loc);
    // q.delete(idx): remove the element at `idx`.
    Index queue_delete(Place q, Index idx, Ref queue_type, SourceLoc loc);
    // Append src[lo:hi] (inclusive, i64 values; full-queue append passes lo = 0,
    // hi = INT64_MAX) onto the dst handle — a queue slice / concatenation operand.
    Index queue_append_range(Place dst, Place src, Index lo, Index hi, Ref queue_type, SourceLoc loc);
    // The operations that every kind of container has. The type of the place says which it is.
    // The number of elements (32-bit int).
    Index container_size(Place box, SourceLoc loc);
    // The method `delete()`: remove every element.
    Index container_delete(Place box, SourceLoc loc);
    // Empty `box` as the target of an assignment, which unlike `delete` allocates it where it
    // is a missing entry of an associative array, and drops its own pattern default.
    Index container_reset(Place box, SourceLoc loc);
    // Reverse the elements of a queue or dynamic array (LRM 7.12.2).
    Index container_reverse(Place box, SourceLoc loc);
    // Shuffle them with the thread's RNG.
    Index container_shuffle(Place box, SourceLoc loc);
    // Sort a queue or dynamic array (LRM 7.12.2) by the dynamic array `keys`, or by its
    // elements if there is none.
    Index container_sort(Place handle, std::optional<Place> keys, bool descending, SourceLoc loc);
    // Associative-array operations on the handle place `a` (LRM 7.8/7.9).
    // `assoc_type` is the interned Assoc type (value element + key type). See
    // docs/design/containers.md.
    // The place `a[key]`. The operation that uses it decides whether an absent entry is
    // allocated.
    Place assoc_select(Place a, Operand key, Ref assoc_type, SourceLoc loc);
    // a.exists(key): 32-bit int 0/1.
    Index assoc_exists(Place a, Operand key, Ref assoc_type, SourceLoc loc);
    // a.delete(key): remove one key if present.
    Index assoc_delete(Place a, Operand key, Ref assoc_type, SourceLoc loc);
    // The `'{default: v}` slot as a place (LRM 7.9.11): a write into it sets the
    // value a read of an absent key yields.
    Place assoc_default(Place a, Ref assoc_type, SourceLoc loc);
    // a.first(k)/last(k)/next(k)/prev(k) (LRM 7.9.3): ordered traversal. `key`
    // is the key-variable place; returns 32-bit int 1 if a key was written,
    // 0 at the end. `which` selects first/last/next/prev.
    enum class AssocStep { First, Last, Next, Prev };
    Index assoc_traverse(Place a, Place key, AssocStep which, Ref assoc_type, SourceLoc loc);
    // `unlikely` hints that the condition is rarely true (e.g. a violation
    // check), so the backend biases branch weights toward the else path.
    Index cond(Index condition, ExtraSlice then_region, ExtraSlice else_region, SourceLoc loc, bool unlikely = false);
    // One arm of a `switch`: the constant case-value keys that select it and the
    // arm's already-closed body region. Several keys share one body for a grouped
    // case item. See Builder::switch_.
    struct SwitchArmBuild {
        std::span<const uint64_t> keys;
        ExtraSlice                body;
    };
    // Multiway branch for a constant, deduped, wildcard-free `case`. `selector`
    // is the value the backend packs into the match key; `arms` map key sets to
    // bodies; `default_region` runs on no match (pass an empty region when the
    // case had no default). See ir::SwitchInfo.
    Index switch_(Index                           selector,
                  std::span<const SwitchArmBuild> arms,
                  ExtraSlice                      default_region,
                  uint32_t                        sel_width,
                  uint32_t                        sel_four,
                  uint32_t                        pragmas,
                  SourceLoc                       loc);
    // Value-producing short-circuit conditional (&&/||). `pred` is a definite
    // 2-state bit; the then-branch (pred 1) yields `then_val`, the else-branch
    // yields `else_val`. The two values must share a width; the backend merges
    // them with a PHI. See ir::SelectLazy.
    Index select_lazy(Index      pred,
                      ExtraSlice then_region,
                      Index      then_val,
                      ExtraSlice else_region,
                      Index      else_val,
                      SourceLoc  loc);
    // for / while / forever / do-while. `cond_region` recomputes `pred` each
    // iteration; `step_region` is the per-iteration update (empty for
    // while / forever). `bottom_test` runs the body before the first test
    // (do-while).
    Index loop(ExtraSlice cond_region,
               Index      pred,
               ExtraSlice body_region,
               ExtraSlice step_region,
               bool       bottom_test,
               SourceLoc  loc);
    // break / continue: jump out of / to the next iteration of the innermost loop.
    Index break_(SourceLoc loc);
    Index continue_(SourceLoc loc);
    // A named sequential block some `disable` targets, and the two `disable`
    // forms (LRM 9.6.2). `disable` leaves the enclosing block carrying `label`,
    // resuming after it; `disable_remote` marks and force-wakes whatever
    // activation is inside the target region and carries on. `remote` on the
    // block means some `disable` names it from outside, so it needs the occupant
    // bookkeeping -- see ir::BlockInfo. `defer_flush` drops this process's
    // pending deferred reports (LRM 16.4.4).
    // The FaultKind of the first check that fails in the body, or None. See Opcodes.def.
    Index attempt(ExtraSlice body_region, SourceLoc loc);
    Index named_block(ExtraSlice body_region, uint32_t label, bool remote, SourceLoc loc);
    Index disable(uint32_t label, SourceLoc loc);
    Index disable_remote(uint32_t target, SourceLoc loc);
    Index defer_flush(uint32_t target, SourceLoc loc);
    Index disable_abort(SourceLoc loc);
    // Return `value` from a function: the value, or the place of an aggregate or
    // container result, which the backend copies out.
    Index ret(Operand value, SourceLoc loc);
    // Return from a void function / task / fork-child body (no operand).
    Index ret_void(SourceLoc loc);

    // -- String ops (unary/binary-shaped ones go through unary()/binary()) --
    // s[i] = c / s.putc(i, c): mutate the string at `str` in place.
    Index str_putc(Place str, Index index, Index ch, SourceLoc loc);
    // s.substr(i, j): a new string value from the source string `str`.
    Index str_substr(Index str, Index i, Index j, SourceLoc loc);
    // Guard a tagged-union member access against the union's current tag (LRM
    // 11.9). `tag` is the extracted tag value, `expected` the accessed member's
    // fieldIndex, `is_write` true for an assignment, `member` the accessed
    // member's name, and `names` every member name in tag order (so the report
    // can name the tag actually held). Yields no value: the access either falls
    // through or the run ends.
    Index tagged_check(Index                             tag,
                       uint32_t                          expected,
                       bool                              is_write,
                       std::string_view                  member,
                       std::span<const std::string_view> names,
                       SourceLoc                         loc);
    // `value`, of type `type`, as a new string value: `%p` or, by `mode`, another form.
    // `desc` is the PrintKind byte string of its source type.
    Index format_p(const Operand& value, Ref type, std::string_view desc, FormatPMode mode, SourceLoc loc);
    // Packed cast of a string to target packed type `type`.
    Index str_to_packed(Index str, Ref type, SourceLoc loc);

    // $countbits / $countones / $onehot* / $isunknown building block: tally the
    // bits of `op` whose 4-state value is selected by `mask` (a CountBitsClass
    // OR-mask). Yields a definite 2-state 32-bit int.
    Index count_bits(Index op, uint32_t mask, SourceLoc loc);

    // `sel inside { ... }` (LRM 11.4.13): `values` are the singular members
    // (wildcard-equality tests), `ranges` back-to-back [lo, hi] operand pairs, which
    // compare as signed numbers when `ranges_signed`. All must already be converted
    // to the selector type. Yields a 1-bit value, 4-state when the selector is.
    Index inside_set(Index                  sel,
                     std::span<const Index> values,
                     std::span<const Index> ranges,
                     bool                   ranges_signed,
                     SourceLoc              loc);

    // `base ** exp` of integral operands (LRM 11.4.3). The base and the
    // self-determined exponent are signed or unsigned as stated; Table 11-4's
    // negative-operand corners depend on both.
    Index pow(Index base, Index exp, bool base_signed, bool exp_signed, SourceLoc loc);

    // -- Timing --
    // Event wait `@(a or posedge b ...)`: suspend until ANY listed (signal, edge)
    // fires. Each WaitEdge carries an ir::Edge value as u32, keeping the builder
    // free of the Module-level enum. The list must be non-empty.
    Index wait(std::span<const WaitEdge> events, SourceLoc loc);

    // -- Calls --
    // Call function `func` with `args` (in formal-parameter order, each already
    // resized to its parameter type). The result is this instruction's value, or, of a
    // function returning an aggregate or container, the place of the caller's storage the
    // callee wrote it to.
    Operand call(FunctionId func, std::span<const Operand> args, SourceLoc loc);

    // Dynamically-dispatched virtual method call (LRM 8.20). `func` is the
    // statically-resolved method (supplies the signature + result type); `slot` is
    // its vtable slot; `class_ref` the receiver's static class type; `args` is the
    // receiver handle followed by the formals (each resized to its parameter type).
    // The result is as for call().
    Operand call_virtual(FunctionId               func,
                         uint32_t                 slot,
                         Ref                      class_ref,
                         std::span<const Operand> args,
                         SourceLoc                loc,
                         uint32_t                 iface_index = kNoIface);

    // Dynamically-dispatched virtual TASK call (LRM 8.20) — the task (coroutine)
    // ABI counterpart of call_virtual. Same operand shape.
    Index task_call_virtual(FunctionId               func,
                            uint32_t                 slot,
                            Ref                      class_ref,
                            std::span<const Operand> args,
                            SourceLoc                loc,
                            uint32_t                 iface_index = kNoIface);

    // Enable task `func`. `args` has one operand per formal in order: a value for
    // an input formal, the place of a caller temp for an output / inout formal,
    // and an aggregate place for an unpacked struct / whole-array formal in any
    // direction (the callee copies it in / out through that one pointer).
    // A statement, never a value; the caller blocks until the task completes.
    Index task_call(FunctionId func, std::span<const Operand> args, SourceLoc loc);

    // Fork `fork … join` (LRM 9.3.2): spawn each child body as a concurrent
    // coroutine, then join per `kind`. `children` are the fork-child task
    // FunctionIds. `captures` are the handles of the boxes holding the enclosing
    // frame variables every child shares, in formal order (empty for a fork in a
    // process, whose parent variables are module signals). A statement, never a
    // value.
    Index fork(std::span<const FunctionId> children,
               std::span<const Index>     captures,
               ForkKind                   kind,
               SourceLoc                  loc);

    // -- Process control (the `process` class, LRM 9.7) --
    // `args` is the operand run ProcCtlInfo carries: the receiver handle first
    // (absent for `self`, `disable fork` and `wait fork`, which name the calling
    // thread), then the value argument of `srandom` / `set_randstate`.
    //
    // A value-producing query (`self`, `status`, `get_randstate`); `type` is its
    // result type.
    Index proc_query(ProcOp op, std::span<const Index> args, Ref type, SourceLoc loc);
    // A zero-time control statement (`kill`, `suspend`, `resume`, `srandom`,
    // `set_randstate`, `disable fork`).
    Index proc_ctl(ProcOp op, std::span<const Index> args, SourceLoc loc);
    // A parking statement (`await`, `wait fork`).
    Index proc_wait(ProcOp op, std::span<const Index> args, SourceLoc loc);

    // -- Functional coverage (LRM 19, docs/design/functional-coverage.md) --
    // `args` is the operand run CoverInfo carries: the covergroup handle first
    // (absent for the type-level and design-level queries, and for `new`, whose
    // operands are the enclosing object and, inside an instance, the instance's
    // path), then the op's value arguments. `type_idx` selects the covergroup type
    // in Module::cover_types (an op that names no type, cover_op_names_type,
    // records none) and `point` its coverpoint (0 for an op that addresses none).
    //
    // A value-producing query (`new`, the registry walk, a coverage number);
    // `type` is its result type. `text` is `new`'s name-prefix text after the
    // instance's path (CoverInfo::text), and empty for every other op.
    Index cover_query(CoverOp                op,
                      std::span<const Index> args,
                      Ref                    type,
                      uint32_t               type_idx,
                      uint32_t               point,
                      SourceLoc              loc,
                      std::string_view       text = {});
    // A zero-time statement (a coverpoint sample, `start`/`stop`,
    // `set_inst_name`).
    Index cover_ctl(CoverOp                op,
                    std::span<const Index> args,
                    uint32_t               type_idx,
                    uint32_t               point,
                    SourceLoc              loc);

    // -- Wait queue of a built-in synchronization object (LRM 15.3, 15.4) --
    // `args` is the operand run SyncInfo carries: the queue's head-word place,
    // then its tail-word place. `site` identifies the wait, and a `Leave` MUST
    // carry the same site as the `Park` it discharges -- that is how the two share
    // one frame-resident waiter node.
    //
    // Park on the queue -> 1 when this thread resumed as the queue's head.
    Index sync_wait(uint32_t site, std::span<const Place> args, SourceLoc loc);
    // Leave the queue (handing off to the new head), or wake it.
    Index sync_ctl(SyncOp op, uint32_t site, std::span<const Place> args, SourceLoc loc);

    // -- System tasks --
    // $display / $write: a literal format string, a newline flag (true for
    // $display), and the already-lowered value args its specifiers consume. The
    // backend writes to standard output.
    Index display(std::string_view fmt, bool newline, std::span<const FmtArg> args, SourceLoc loc);
    // $fdisplay / $fwrite: like display, but `fd` selects the destination
    // descriptor (an MCD or FD value).
    Index fdisplay(Index fd, std::string_view fmt, bool newline, std::span<const FmtArg> args, SourceLoc loc);
    // $strobe / $strobeb / $strobeo / $strobeh (LRM 21.2.2): register the
    // zero-formal deferred-print task `func` to run once in the Postponed
    // region of the current time step. A statement, never a value.
    Index strobe_pend(FunctionId func, SourceLoc loc);
    // Schedule `func`, a zero-formal action-block task, into the Reactive region
    // of the current time slot (LRM 4.4.2.5). Emitted from an Observed-region
    // body, which evaluates the property but may not run its pass/fail code
    // itself. A statement, never a value.
    Index reactive_pend(FunctionId func, SourceLoc loc);
    // `expect` (LRM 16.17): park the executing process in `monitor`'s waiter queue
    // until the attempt it just requested resolves, then resume it in the Reactive
    // region. The request itself is a write the caller emits first. A statement.
    Index expect_wait(uint32_t monitor, SourceLoc loc);
    // Whether a thread is still parked in `monitor`'s queue. A 1-bit value.
    Index expect_waiting(uint32_t monitor, SourceLoc loc);
    // The wake half: `resolved` high means `monitor`'s in-flight attempt reached a
    // verdict this cycle, so every waiter it holds goes onto the reactive ring.
    // Emitted into the monitor's own Observed process. A statement.
    Index expect_wake(Index resolved, uint32_t monitor, SourceLoc loc);
    // $monitor / $fmonitor (LRM 21.2.2): register `func` as the single active
    // monitor body (replacing any prior one), enabled, running each subsequent
    // time step in the Postponed region. A statement.
    Index monitor_set(FunctionId func, SourceLoc loc);
    // The change-detecting print inside a monitor body: render `fmt`+`args` and
    // emit to `fd` only if an argument value other than a time one changed since the last emit.
    Index monitor_emit(Index fd, std::string_view fmt, std::span<const FmtArg> args, SourceLoc loc);
    // $monitoron (on=true) / $monitoroff (on=false): enable / disable the monitor.
    Index monitor_enable(bool on, SourceLoc loc);
    // Two-argument $fopen: open `name` with the C stdio mode string `mode`,
    // yielding a 32-bit FD.
    Index fopen_fd(Index name, Index mode, SourceLoc loc);
    // One-argument $fopen: open a fresh MCD on `name` for writing.
    Index fopen_mcd(Index name, SourceLoc loc);
    // $fclose: close the descriptor `handle`. No value.
    Index fclose(Index handle, SourceLoc loc);
    // $system: run `cmd` as a shell command. `has_arg` is 1 for $system(cmd),
    // 0 for the no-arg $system() (which execs the C system(NULL) probe); `cmd`
    // is ignored when 0. Yields the raw i32 system() return.
    Index system(Index cmd, uint32_t has_arg, SourceLoc loc);
    // $fseek(fd, offset, operation): seek the descriptor. Yields a 32-bit
    // integer (0 / -1). $fgetc / $feof / $ftell / $rewind ride the generic
    // unary() and $ungetc the generic binary() with their dedicated tags.
    Index fseek(Index fd, Index offset, Index operation, SourceLoc loc);
    // $fgets: read a line from descriptor `fd` into the packed vector at `dst`.
    // Yields the character count.
    // `limit` bounds a read into a string; 0 reads the whole line.
    Index fgets(Place dst, Index fd, uint32_t limit, SourceLoc loc);
    // $sformat / $swrite into a vector: format `args` per `fmt` and store the result into the
    // vector at `dst`. No value.
    Index sformat(Place dst, std::string_view fmt, std::span<const FmtArg> args, SourceLoc loc);
    // $sformatf: format `args` per `fmt`. Yields a new string value.
    Index sformatf(std::string_view fmt, std::span<const FmtArg> args, SourceLoc loc);
    // The two above with a format that only exists at run time: `fmt_value` is a
    // string value the runtime renderer parses, not text known here (LRM §21.3.3
    // exempts $sformat / $sformatf from the literal-format rule). `tick_scale` is
    // the calling module's ticks-per-time-unit, which a %t operand needs and the
    // frontend can no longer pre-apply because it does not know which argument
    // will meet a %t.
    Index sformat_dyn(Place dst, Index fmt_value, std::span<const FmtArg> args, uint64_t tick_scale, SourceLoc loc);
    Index sformatf_dyn(Index fmt_value, std::span<const FmtArg> args, uint64_t tick_scale, SourceLoc loc);
    // $ferror: write descriptor `fd`'s error message into the string at `dst`.
    // Yields the error code.
    Index ferror(Place dst, Index fd, SourceLoc loc);
    // $fscanf / $sscanf: parse `source` (an FD value, or a packed string value when
    // `is_string`) per `fmt` into the output places `args`. Yields the conversion
    // count. `is_string` selects the Sscanf tag.
    Index scanf(Index source, bool is_string, std::string_view fmt, std::span<const Place> args, SourceLoc loc);
    // $fread(reg, fd): read raw bytes from `fd` into the packed vector at `dst`.
    // Yields the byte count.
    Index fread_word(Place dst, Index fd, SourceLoc loc);
    // $fread(mem, fd[, start[, count]]): read raw bytes from `fd` into the array
    // at `target`, which `info` describes (FreadMemInfo; its `target` is set
    // here). Yields the byte count.
    Index fread_mem(Index fd, Place target, FreadMemInfo info, SourceLoc loc);
    // $finish / $stop: end the simulation and exit. `banner` is the compile-time
    // prefix "<file>:<line>: <task>"; `arg` is the diagnostic level (0/1/2, LRM
    // Table 20-1). No SSA operands.
    Index finish(std::string_view banner, uint32_t arg, SourceLoc loc, bool stop = false);
    // $exit (LRM 24.7): terminate every `initial` procedure of the program instance
    // the calling thread originates in, and all of their descendant threads. No SSA
    // operands and no payload -- the owning instance is resolved in the backend, off
    // the body this lands in (see Inst::Tag::ProgramExit).
    Index program_exit(SourceLoc loc);
    // Unique/priority case violation report (LRM 12.5.3). `banner` is the
    // compile-time prefix "<file>:<line>: "; `kind` selects the message (0 = no
    // item matched, 1 = overlapping items). Non-fatal, warns and returns. No SSA
    // operands.
    Index case_violation(std::string_view banner, uint32_t kind, SourceLoc loc);
    // Severity report ($info / $warning / $error / $fatal, LRM 20.10, or an
    // immediate-assertion default failure, LRM 16.3). `level` is the ir::Severity
    // label; `banner` the compile-time prefix "<file>:<line>: <scope>"; `fmt` +
    // `args` the $display-style message (both empty for a bare `$error;`).
    // Non-fatal, renders and returns; $fatal's termination is a following
    // finish(). A report inside an instance passes `path` (an inst_path value) and
    // the scope text after it as `tail`, with `banner` holding only the text before
    // the path: the runtime joins the three when it reports, so an activation that
    // does not report pays nothing for the banner (SeverityInfo).
    Index severity(uint32_t                level,
                   std::string_view        banner,
                   std::string_view        fmt,
                   std::span<const FmtArg> args,
                   SourceLoc               loc,
                   uint32_t                defer = 0,
                   Index                   path  = kNoIndex,
                   std::string_view        tail  = {},
                   FaultKind               fault = FaultKind::None);
    // $fflush: flush the descriptor `handle`'s output buffers when `has_arg` is
    // 1, or every open stream when `has_arg` is 0 (LRM 21.3.6).
    Index fflush(Index handle, uint32_t has_arg, SourceLoc loc);
    // Report an event of `kind` at `loc` when the 1-bit `predicate` is true.
    Index report_if(Index predicate, ReportKind kind, SourceLoc loc);
    // $readmemh / $readmemb: load the file `filename` names into the array at
    // `target`, which `info` describes (ReadMemInfo; its `target` is set here).
    Index read_mem(Index filename, Place target, ReadMemInfo info, SourceLoc loc);
    // $writememh / $writememb: write that array to the file.
    Index write_mem(Index filename, Place target, ReadMemInfo info, SourceLoc loc);
    // $timeformat: set the %t format. `units`, `precision`, and `min_width` are
    // already-lowered value operands; `suffix` is a literal string appended after
    // the formatted number.
    Index timeformat(Index units, Index precision, std::string_view suffix, Index min_width, SourceLoc loc);
    // The same with a string value operand for the suffix.
    Index timeformat(Index units, Index precision, Index suffix_value, Index min_width, SourceLoc loc);

    // -- Value-change dump (VCD; see docs/design/waveforms.md) --
    // $dumpfile: set the output path to `filename` and record the call text for
    // the $version section (LRM 21.7.2.3).
    Index dump_file(Index filename, Index call_text, SourceLoc loc);
    // $dumpvars (whole-design form): begin dumping every dumpable signal. The
    // backend supplies the signal set; this node carries no operands.
    Index dump_vars(SourceLoc loc);
    // $dumplimit: stop dumping once the file reaches `bytes` bytes.
    Index dump_limit(Index bytes, SourceLoc loc);
    // $dumpoff / $dumpon / $dumpall / $dumpflush, as `ctl` selects.
    Index dump_control(DumpCtl ctl, SourceLoc loc);

    // -- System functions --
    // $time / $stime: read the simulation clock. Yields a 64-bit unsigned value
    // rounded down by `scale` to the calling module's time unit (1 == unitless).
    Index sim_time(uint64_t scale, SourceLoc loc);
    // $random: a 32-bit signed PRNG draw. No operands.
    Index random(SourceLoc loc);
    // A distribution function (LRM §20.15.2) or seeded $random (§20.15.1): the
    // DistOp plus its value operands (the seed word, then the 1-2 parameters —
    // the count selects the DistUnary / DistBinary tag). Yields an i64 with the
    // updated seed packed in [32,64) and the signed draw in [0,32).
    Index dist_call(DistOp op, std::span<const Index> args, SourceLoc loc);
    // $urandom (LRM §18.13.1): a 32-bit unsigned per-thread xoshiro256++ draw.
    // No operands; reads/advances the calling thread's RNG, which the backend
    // supplies (a process's frame state, or a subroutine's caller's).
    Index urandom(SourceLoc loc);
    // $urandom(seed) (LRM §18.13.1): reseed that RNG from `seed`, then draw.
    Index urandom_seeded(Index seed, SourceLoc loc);
    // $urandom_range(maxval, minval) (LRM §18.13.2): one draw mapped into
    // [min, max] (the backend swaps when min > max).
    Index urandom_range(Index maxval, Index minval, SourceLoc loc);
    // The object RNG of LRM §18.14.2. Its state is four 64-bit words held IN the
    // object rather than in the calling thread's frame, so `rng_lv` is the place of
    // a 4-element unpacked array of `bit [63:0]`: the caller selects the field and
    // neither of the next two ops needs to know the class layout.
    //
    // One xoshiro256++ step of that state, yielding its high 32 bits as a 32-bit
    // unsigned value -- $urandom's draw, on the object's own stream.
    Index obj_random(Place rng_lv, SourceLoc loc);
    // Reseed that state from the 64-bit value `seed`, splitmix64-expanded exactly as
    // a process's own reseed is. Yields no value; `obj.srandom(seed)` and the seeding
    // of a freshly constructed object both lower to this.
    Index obj_rand_seed(Place rng_lv, Index seed, SourceLoc loc);
    // One cyclic-randomization pick for a `randc` property (LRM §18.6): draw
    // uniformly among the values of [0, nvals) whose bit is still clear in `seen_lv`
    // -- the place of a 4-element unpacked array of `bit [63:0]`, that property's
    // 256-bit used-this-cycle bitmap -- set that bit, and yield the value. An
    // exhausted bitmap is cleared first, starting the next cycle, so every cycle is a
    // permutation. `nvals` is `1 << width` with width <= 8.
    Index randc_next(Place seen_lv, Place rng_lv, uint32_t nvals, SourceLoc loc);
    // A step of a randomize() session (RandOp); `type` is a query's result type.
    Index rand_query(RandOp op, std::span<const Operand> args, Ref type, SourceLoc loc);
    Index rand_ctl(RandOp op, std::span<const Operand> args, SourceLoc loc);
    // A rand_query, or for no `type` a rand_ctl, with the model of constraints (CrvModelInfo).
    Index rand_model(RandOp op, std::span<const Operand> args, const CrvModel& model, Ref type, SourceLoc loc);
    // $test$plusargs(str): nonzero iff a command-line plusarg's prefix matches
    // `str`. No SSA operands.
    Index test_plusargs(std::string_view str, SourceLoc loc);
    // $value$plusargs(user_string, var): on a matching plusarg, convert its
    // remainder per `conv`, a lowercase format character, into the output place
    // `dst` and yield 1; otherwise leave `dst` untouched and yield 0. `prefix`
    // is the plusarg_string portion of user_string.
    Index value_plusargs(Place dst, std::string_view prefix, char conv, SourceLoc loc);

    // -- Regions --
    // Begin a nested region; subsequent emits accumulate into it until closed.
    void open_region();
    // End the current region and return its instruction slice.
    ExtraSlice close_region();

    // Record the exclusive end of the source construct `i` came from, so a
    // diagnostic can underline it rather than point at its first character.
    // Sparse — see Ir::end. Recording one for an instruction that is shared
    // (a folded constant) only widens an underline, never misdirects it.
    void set_end(Index i, SourceLoc end) {
        ends_.emplace(static_cast<uint32_t>(i), end);
    }
    void set_end(Place p, SourceLoc end) {
        set_end(p.i_, end);
    }

protected:
    // The place instruction `i` names, for hir::Builder::finish(), which holds a converted
    // one as an index.
    static Place place_at(Index i) {
        return Place(i);
    }

    // The length of every growable column. hir::Builder offers these two, which are
    // here so that they stay beside the columns they truncate.
    struct Mark {
        uint32_t insts;
        uint32_t extra;
        uint32_t scratch;
        uint32_t regions;
    };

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

    // While one lives, instructions go to the end of the root region instead of the innermost
    // open one, so they run whichever way the branches being built go, and once if those are
    // loops. They must not use a value made in an open region. Without `keep` (the emission
    // threw), they are discarded.
    class AtRoot {
    public:
        explicit AtRoot(BasicBuilder& b);
        ~AtRoot();
        AtRoot(const AtRoot&)            = delete;
        AtRoot& operator=(const AtRoot&) = delete;
        void    keep() {
            kept_ = true;
        }

    private:
        BasicBuilder& b_;
        // The open regions and what they hold, set aside.
        std::vector<Index>  open_;
        std::vector<size_t> starts_;
        Mark                mark_{};
        bool                kept_ = false;
    };

    // A body of module `m`: its constants and types are interned in `m.pool`, and
    // the signals and functions it names are `m`'s.
    explicit BasicBuilder(Module& m)
      : mod_(m)
      , pool_(m.pool) {}

    // Shared body of display / fdisplay: pack the format bytes, the value-arg
    // slice, and the DisplayInfo record into the extra buffer.
    ExtraIndex display_info(std::string_view fmt, bool newline, std::span<const FmtArg> args);

    // The operand slice of a format-family op, with one flag word per operand in
    // `signs`.
    ExtraRun<Index> add_fmt_args(std::span<const FmtArg> args, ExtraRun<uint32_t>& signs);

    // The result `i` of an instruction that yields a `type`.
    Operand result(Index i, Ref type) const {
        if (types::is_by_address(pool_, type)) {
            return Place(i);
        }
        return i;
    }

    Index emit(const I& inst, SourceLoc loc) {
        const auto index = static_cast<uint32_t>(tags_.size());
        tags_.push_back(inst.tag);
        payloads_.push_back(inst.payload);
        locs_.push_back(loc);
        scratch_.push_back(static_cast<Index>(index));

        return static_cast<Index>(index);
    }

    // Append a struct to the extra buffer; returns its offset handle.
    template<ExtraPayload T>
    ExtraIndex add_extra(const T& value) {
        constexpr size_t n     = sizeof(T) / sizeof(uint32_t);
        const auto       words = std::bit_cast<std::array<uint32_t, n>>(value);
        const auto       start = static_cast<uint32_t>(extra_.size());
        extra_.insert(extra_.end(), words.begin(), words.end());

        return static_cast<ExtraIndex>(start);
    }

    // Append raw bytes to the extra buffer, packed little-endian 4 chars per
    // word; returns the offset of the first word. Decode with Ir::extra_bytes.
    ExtraIndex add_bytes(std::string_view s) {
        const auto start = static_cast<uint32_t>(extra_.size());
        for (size_t i = 0; i < s.size(); i += 4) {
            uint32_t word = 0;
            for (size_t k = 0; k < 4 && i + k < s.size(); ++k) {
                word |= static_cast<uint32_t>(static_cast<uint8_t>(s[i + k])) << (8 * k);
            }
            extra_.push_back(word);
        }

        return static_cast<ExtraIndex>(start);
    }

    // Append a run of operands (Index, Place or Operand) to the extra buffer; returns
    // the slice.
    template<class T>
    ExtraRun<Index> add_slice(std::span<const T> operands) {
        const auto start = static_cast<uint32_t>(extra_.size());
        for (const T& operand : operands) {
            Index i = kNoIndex;
            if constexpr (std::is_same_v<T, Index>) {
                i = operand;
            } else {
                i = place_as_value(operand);
            }
            extra_.push_back(static_cast<uint32_t>(i));
        }
        const auto end = static_cast<uint32_t>(extra_.size());

        return { { static_cast<ExtraIndex>(start), static_cast<ExtraIndex>(end) } };
    }

    // Append a run of raw u32 words (e.g. packed strength constants) to the extra
    // buffer; returns the slice. Unlike add_slice these are not SSA operands.
    ExtraRun<uint32_t> add_u32_slice(std::span<const uint32_t> words) {
        const auto start = static_cast<uint32_t>(extra_.size());
        for (uint32_t w : words) {
            extra_.push_back(w);
        }
        const auto end = static_cast<uint32_t>(extra_.size());

        return { { static_cast<ExtraIndex>(start), static_cast<ExtraIndex>(end) } };
    }

    // The module this body belongs to.
    Module& mod_;
    // Intern pool backing constant / type references.
    InternPool& pool_;
    // Growable SoA instruction columns under construction.
    std::vector<Tag>         tags_;
    std::vector<InstPayload> payloads_;
    std::vector<SourceLoc>   locs_;
    // Sparse construct ends, keyed by instruction index; see set_end.
    ankerl::unordered_dense::map<uint32_t, SourceLoc> ends_;
    // The marks of the stores of a force or a procedural `assign`, keyed by instruction
    // index; see mark_override.
    ankerl::unordered_dense::map<uint32_t, OverrideMark> override_marks_;
    // Flat u32 side-table under construction.
    std::vector<uint32_t> extra_;
    // Instruction indices of all open regions, innermost segment last.
    std::vector<Index> scratch_;
    // Start offset into scratch_ of each open nested region.
    std::vector<size_t> region_starts_;
    // type_of's memo: the type of instruction k for k < types_.size().
    std::vector<ValueType> types_;
};

extern template class BasicBuilder<Inst>;

// Builds a MIR body.
class Builder : public BasicBuilder<Inst> {
public:
    explicit Builder(Module& m)
      : BasicBuilder(m) {}

    // The value of a formal. Only MIR has it: lowering reads the formal's Local.
    Index arg(uint32_t position, Ref type, SourceLoc loc);

    using BasicBuilder::finish; // $finish
    // Freeze the built state into an Ir, sealing the root region. The builder is
    // spent afterwards.
    Ir finish();

private:
    // Converts an HIR body into one of these.
    friend class clotho::hir::Builder;
};

} // namespace clotho::ir
