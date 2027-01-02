#include "hir/Builder.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <span>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/BuilderImpl.h"
#include "ir/TypeModel.h"

template class clotho::ir::BasicBuilder<clotho::hir::Inst>;

namespace clotho::hir {

namespace {

inline constexpr size_t kSharedOpcodes = 0
#define OPCODE(...) +1
#include "ir/Opcodes.def"
#undef OPCODE
  ;

// finish() gives every shared instruction the MIR opcode of the same number, and expresses
// `make` and `fill`, the opcodes only HIR has, and the writes of what they make, in MIR's.
static_assert(std::size(opcode_table) == kSharedOpcodes + 2, "an opcode only HIR has needs a conversion");

// The most leaf elements an array has for a write of each to be an instruction of its own,
// which the analyses of MIR see; a larger one is written by a loop. A store costs a fraction
// of an instruction at run time and the loop about ten per element, but the compile time of
// stores grows faster than the array: measured with a fill in a process, by a blocking and by
// a nonblocking assignment, the stores of 64 elements add about a quarter to the compile time
// of a ten-line design and those of 256 more than double it.
inline constexpr uint32_t kMaxElementStores = 64;

// One value says that a record names no instruction, whatever the member.
static_assert(ir::kNoWaitHandle == ir::kNoIndex && ir::kNoFormatValue == ir::kNoIndex);

// The members of a payload record that name no instruction. A record may hold no other
// type the conversion does not handle: one it skipped would keep its HIR index.
template<class T>
concept NamesNoInstruction = (std::is_enum_v<T> && !std::is_same_v<T, ir::Index>) || std::is_integral_v<T> ||
                             std::is_same_v<T, ir::LayoutSignal> || std::is_same_v<T, ir::TickScale>;

// Whether executing `tag` can change storage that a value was loaded from. A pure instruction
// cannot, and neither can a load or one that only names a place.
bool may_write(Inst::Tag tag) {
    switch (tag) {
        case Inst::Tag::Load:
        case Inst::Tag::MemberSelect:
        case Inst::Tag::IfaceSignal:
        case Inst::Tag::HandleDeref:
        case Inst::Tag::AssocSelect:
        case Inst::Tag::AssocDefault:
            return false;
        default:
            return !ir::tag_info(tag).pure;
    }
}

// Converts the instruction indices an HIR body holds to those of its MIR body, whose extra
// table starts as a copy of the HIR one. It reads the HIR table and writes the MIR one, so
// a word two records view is converted once however often it is visited.
class Conversion {
public:
    // `count` is the number of HIR instructions.
    Conversion(std::span<const uint32_t> from, std::vector<uint32_t>& to, size_t count)
      : from_(from)
      , to_(to) {
        mir_.reserve(count);
    }

    // Record that the next HIR instruction computes what the MIR instruction `mir` does.
    void add(ir::Index mir) {
        mir_.push_back(mir);
    }

    // As above, for one that a region lists as `members` instead of as `mir` alone. `mir` is
    // kNoIndex for a value that only write, make and fill take, which has no instruction.
    void add(ir::Index mir, std::span<const ir::Index> members) {
        expanded_.try_emplace(static_cast<uint32_t>(mir_.size()), members.begin(), members.end());
        add(mir);
    }

    // Append to `out` what stands in a region list for the HIR instruction `i`.
    template<class T>
    void append(ir::Index i, std::vector<T>& out) const {
        const auto it = expanded_.find(static_cast<uint32_t>(i));
        if (it == expanded_.end()) {
            out.push_back(static_cast<T>((*this)(i)));
            return;
        }
        for (const ir::Index m : it->second) {
            out.push_back(static_cast<T>(m));
        }
    }

    // The MIR index of the HIR index `i`; kNoIndex names no instruction and stays.
    ir::Index operator()(ir::Index i) const {
        if (i == ir::kNoIndex) {
            return i;
        }
        const ir::Index mir = find(i);
        assert(mir != ir::kNoIndex && "only write, make and fill take a struct, array or container value");
        return mir;
    }

    // As above, and kNoIndex for a value that has no MIR instruction.
    ir::Index find(ir::Index i) const {
        assert(static_cast<uint32_t>(i) < mir_.size() && "an instruction names one that does not precede it");
        return mir_[static_cast<uint32_t>(i)];
    }

    // A run of operands.
    void operands(ir::ExtraSlice s) {
        for (auto w = static_cast<uint32_t>(s.start); w < static_cast<uint32_t>(s.end); ++w) {
            to_[w] = static_cast<uint32_t>((*this)(static_cast<ir::Index>(from_[w])));
        }
    }

    // A region: the MIR list of what its members were converted to. It stays where the HIR
    // list was unless a member stands for more than itself, which moves it to the end.
    ir::ExtraSlice region(ir::ExtraSlice r) {
        const auto members =
          from_.subspan(static_cast<uint32_t>(r.start), static_cast<uint32_t>(r.end) - static_cast<uint32_t>(r.start));
        if (expanded_.empty() || std::ranges::none_of(members, [&](uint32_t i) { return expanded_.contains(i); })) {
            operands(r);
            return r;
        }
        const auto start = static_cast<ir::ExtraIndex>(to_.size());
        for (const uint32_t i : members) {
            append(static_cast<ir::Index>(i), to_);
        }
        return { start, static_cast<ir::ExtraIndex>(to_.size()) };
    }

    // The record of type R at `at`, and those of its runs.
    template<class R>
    void record(ir::ExtraIndex at) {
        R    value   = ir::decode_extra<R>(from_, at);
        bool rewrite = false;
        ir::for_each_field(value, [&]<class T>(T& field) {
            if constexpr (std::is_same_v<T, ir::Index>) {
                field   = (*this)(field);
                rewrite = true;
            } else if constexpr (std::is_same_v<T, ir::RegionValue> || std::is_same_v<T, ir::VifValue>) {
                field.value = (*this)(field.value);
                rewrite     = true;
            } else if constexpr (std::is_same_v<T, ir::ExtraSlice>) {
                field   = region(field);
                rewrite = true;
            } else if constexpr (std::is_same_v<T, ir::ExtraRun<ir::Index>>) {
                operands(field);
            } else if constexpr (requires { T::element::fields; }) {
                constexpr uint32_t words = sizeof(typename T::element) / sizeof(uint32_t);
                for (auto w = static_cast<uint32_t>(field.start); w < static_cast<uint32_t>(field.end); w += words) {
                    record<typename T::element>(static_cast<ir::ExtraIndex>(w));
                }
            } else if constexpr (requires { typename T::element; }) {
                static_assert(NamesNoInstruction<typename T::element>, "a run the conversion does not map");
            } else {
                static_assert(NamesNoInstruction<T>, "a record member the conversion does not map");
            }
        });
        if (rewrite) {
            ir::encode_extra(to_, at, value);
        }
    }

private:
    std::span<const uint32_t> from_;
    // The vector itself: a MIR emit function may grow it.
    std::vector<uint32_t>& to_;
    // MIR index of each HIR instruction converted so far.
    std::vector<ir::Index> mir_;
    // What a region lists for an HIR instruction that stands for more than its own MIR one.
    ankerl::unordered_dense::map<uint32_t, std::vector<ir::Index>> expanded_;
};

// The place of the state signal `s`, reached through `handle` when the write is through a virtual
// interface.
ir::Place state_place(ir::Builder& mir, ir::Signal s, ir::Index handle, ir::SourceLoc l) {
    return handle == ir::kNoIndex ? mir.signal(s, l) : mir.iface_signal(handle, s, ir::kNoVifSlot, l);
}

// What a deferred write of a variable with `state` is handed: its update happens later, in the NBA
// region, so it is tested there (LRM 10.6.2).
ir::WriteHold hold_of(ir::Builder& mir, const ir::ForceState& state, ir::Index handle, ir::SourceLoc l) {
    const auto    place = [&](ir::Signal s) { return ir::place_as_value(state_place(mir, s, handle, l)); };
    ir::WriteHold hold{ .force_site = place(state.force_site) };
    if (state.assign_site) {
        hold.assign_site = place(*state.assign_site);
    }
    return hold;
}

// `place = value` or `place <= value` in MIR, returning its write. A variable with `force` state
// (`state`, read through `handle` when the write is through a virtual interface) keeps its value
// while a `force` or a procedural `assign` owns it (LRM 10.6.2). A blocking update happens here, so
// it is tested here.
ir::Index emit_write(ir::Builder&          mir,
                     ir::InternPool&       pool,
                     ir::Place             place,
                     ir::Index             value,
                     ir::WriteTime         time,
                     const ir::ForceState* state,
                     ir::Index             handle,
                     ir::SourceLoc         l) {
    if (state == nullptr) {
        return mir.write(place, value, l, time);
    }
    if (time.nonblocking()) {
        return mir.write(place, value, l, time, hold_of(mir, *state, handle, l));
    }
    const auto is_free = [&](ir::Signal s) {
        const ir::Index cur  = mir.load(state_place(mir, s, handle, l), l);
        const ir::Index none = mir.constant(pool.put_int(pool.int_type(32, false), 0), l);
        return mir.binary(ir::Inst::Tag::CaseEq, cur, none, l);
    };
    ir::Index pred = is_free(state->force_site);
    if (state->assign_site) {
        pred = mir.binary(ir::Inst::Tag::Land, pred, is_free(*state->assign_site), l);
    }
    mir.open_region();
    const ir::Index      store  = mir.write(place, value, l);
    const ir::ExtraSlice then_r = mir.close_region();
    mir.open_region();
    const ir::ExtraSlice else_r = mir.close_region();
    mir.cond(pred, then_r, else_r, l);

    return store;
}

// Whether `w` is `=` or `<=` of a value: what HIR gives a struct or fixed-size array as.
bool assigns_value(const ir::Write& w) {
    return w.blocking_value() || w.nonblocking_value();
}

} // namespace

ir::Ref Builder::whole_type(ir::Index place) const {
    const ir::Ref type = ir::place_type(mod_, nullptr, *this, place);
    return type != ir::Ref::Invalid && ir::types::is_by_address(pool_, type) ? type : ir::Ref::Invalid;
}

std::optional<ir::Place> Builder::result_of(ir::Index value) const {
    const auto k = static_cast<uint32_t>(value);
    if (tags_[k] != Tag::Load) {
        return std::nullopt;
    }
    const ir::Place place = place_at(payloads_[k].unary);
    switch (tags_[static_cast<uint32_t>(root(place))]) {
        case Tag::Call:
        case Tag::CallVirtual:
        case Tag::QueuePopBack:
        case Tag::QueuePopFront:
            return place;
        default:
            return std::nullopt;
    }
}

// The MIR of the values that are not one MIR value: the structs, arrays and containers, and the
// strings that are copied. A `load` of a whole value is a place, and a `make` or `fill` is
// nothing until a `write` takes it, which expands into writes of its parts.
class Builder::Values {
public:
    Values(Builder& hir, ir::Builder& mir, const Conversion& convert)
      : hir_(hir)
      , mir_(mir)
      , convert_(convert) {}

    // Decide which values are copied where they are computed. A struct, array, container or
    // string that is read from a variable is copied into a temporary where it is read, unless
    // one `=` or `<=` takes the load, nothing in between may write, and, for a
    // blocking assignment of a struct or array, neither place goes through a slice. A string
    // that any other instruction but `make` or `fill` takes is read as it is. A function's
    // result or a queue pop is storage of its own, which is not copied.
    //
    // A write into a queue element can append it first (LRM 7.10.1), which can move the queue's
    // ring. A string is a pointer into the storage it was read from, so an instruction with a
    // place inside a queue element has its strings copied. A struct or array is a place, which
    // is walked after the target's.
    //
    // That is enough. Every operand of a `make` or `fill` is then a finished value, or lies in
    // storage that nothing writes again, so the writes of either go straight into the target.
    // A value copied straight from its variable is still what was read, and overlaps the
    // target only as the same storage: two places of one type are otherwise disjoint, since no
    // type contains itself (a union is a packed value, with no place inside it) and only a
    // slice is part of an array of its own shape. Copying storage onto itself changes nothing,
    // and a nonblocking assignment writes nothing before all of its value is read.
    //
    // TODO: #1201. In a subroutine each copy has its own place in the frame, so the copies of large
    // arrays can overflow the stack.
    void find_copies() {
        // One past the last instruction that may write.
        size_t written = 0;
        for (size_t k = 0; k < hir_.tags_.size(); ++k) {
            const Tag              tag = hir_.tags_[k];
            const ir::InstPayload& p   = hir_.payloads_[k];
            keep_from_append(k);
            if (const std::optional<ir::Write> w = ir::write_of(hir_, static_cast<ir::Index>(k));
                w && assigns_value(*w)) {
                const auto v = static_cast<uint32_t>(w->value);
                if (written > v ||
                    (w->when == ir::WriteWhen::Now &&
                     (in_slice(w->place) || (hir_.tags_[v] == Tag::Load && in_slice(hir_.payloads_[v].unary))))) {
                    keep(w->value);
                }
            }
            switch (tag) {
                case Tag::Make:
                    for (const ir::Index e : made(p.extra)) {
                        keep(e);
                    }
                    break;
                case Tag::Fill:
                    keep(p.op_type.op);
                    break;
                default:
                    break;
            }
            if (may_write(tag)) {
                written = k + 1;
            }
        }
    }

    [[nodiscard]] bool copied(size_t k) const {
        return !copied_.empty() && copied_.contains(static_cast<uint32_t>(k));
    }

    // The whole `load` at `k`.
    void load(uint32_t k, ir::Ref type) {
        begin(hir_.locs_[k]);
        ir::Place place = place_of(convert_(hir_.payloads_[k].unary));
        if (copied(k)) {
            const ir::Place temp = temporary(type);
            copy(temp, place, type);
            place = temp;
        }
        places_.emplace(k, place);
    }

    // A copy of the string `value`, the MIR value of an instruction that is copied.
    ir::Index keep_string(ir::Index value, ir::SourceLoc loc) {
        begin(loc);
        const ir::Place temp = temporary(hir_.pool_.string_type);
        mir_.write(temp, value, loc);
        return mir_.load(temp, loc);
    }

    // The writes of the `=` or `<=` of a whole value at `k`, described by `w`.
    void assign(uint32_t k, const ir::Write& w, const ir::ForceState* state, ir::Index handle) {
        const ir::Place dst = place_of(convert_(w.place));
        begin(hir_.locs_[k], ir::WriteTime(w.when), state, handle);
        put(dst, w.value, hir_.whole_type(w.place));
    }

private:
    // Copy `v` where it is computed, if it reads a variable's own storage.
    void keep(ir::Index v) {
        const auto k = static_cast<uint32_t>(v);
        switch (hir_.tags_[k]) {
            case Tag::Load:
                if ((hir_.whole_type(hir_.payloads_[k].unary) != ir::Ref::Invalid || hir_.type_of(v).is_string) &&
                    !hir_.result_of(v)) {
                    copied_.insert(k);
                }
                return;
            case Tag::Select:
            case Tag::SelectLazy:
                // A string is either arm's storage.
                if (hir_.type_of(v).is_string) {
                    copied_.insert(k);
                }
                return;
            default:
                return;
        }
    }

    // Copy the strings that the instruction at `k` takes, where a write through one of its
    // places can move them.
    void keep_from_append(size_t k) {
        const Tag       tag              = hir_.tags_[k];
        const auto      kind             = ir::payload_kind(tag);
        ir::InstPayload p                = hir_.payloads_[k];
        const auto      for_each_operand = [&](auto&& fn) {
            ir::for_each_payload_operand(kind, p, fn, [&] {
                with_record(tag, [&]<class R>(std::type_identity<R>) {
                    ir::for_each_record_operand(
                      ir::decode_extra<R>(hir_.extra_, ir::record_at(kind, p)), hir_.extra_, fn);
                });
            });
        };
        bool appends = false;
        for_each_operand([&](const ir::Index& op) { appends = appends || in_queue_element(op); });
        if (!appends) {
            return;
        }
        for_each_operand([&](const ir::Index& op) {
            if (op == ir::kNoIndex) {
                return;
            }
            // Only a load, or a choice between two, is storage's own pointer. A load of a whole
            // value has no type here, and `keep` asks a string's alone.
            const auto at     = static_cast<uint32_t>(op);
            const Tag  from   = hir_.tags_[at];
            const bool loaded = from == Tag::Load && hir_.whole_type(hir_.payloads_[at].unary) == ir::Ref::Invalid;
            if ((loaded || from == Tag::Select || from == Tag::SelectLazy) && hir_.type_of(op).is_string) {
                keep(op);
            }
        });
    }

    bool in_queue_element(ir::Index place) const {
        for (; place != ir::kNoIndex; place = ir::select_base(hir_, place)) {
            const auto k = static_cast<uint32_t>(place);
            if (hir_.tags_[k] != Tag::ElemSelect) {
                continue;
            }
            const auto es = ir::decode_extra<ir::ElemSelect>(hir_.extra_, hir_.payloads_[k].op_extra.extra);
            if (ir::types::type_of(hir_.pool_, es.array_type).kind == ir::Type::Kind::Queue) {
                return true;
            }
        }
        return false;
    }

    // Whether the path to `place` goes through a slice.
    bool in_slice(ir::Index place) const {
        for (; place != ir::kNoIndex; place = ir::select_base(hir_, place)) {
            if (hir_.tags_[static_cast<uint32_t>(place)] == Tag::ArrSlice) {
                return true;
            }
        }
        return false;
    }

    // The write being expanded.
    void begin(ir::SourceLoc         loc,
               ir::WriteTime         time   = {},
               const ir::ForceState* state  = nullptr,
               ir::Index             handle = ir::kNoIndex) {
        loc_    = loc;
        time_   = time;
        state_  = state;
        handle_ = handle;
    }

    static ir::Place place_of(ir::Index i) {
        return Builder::place_at(i);
    }

    ir::Place temporary(ir::Ref type) {
        assert(hir_.storage_ != nullptr && "a value is copied in a body that has storage");
        return hir_.storage_->temporary(type, mir_, loc_);
    }

    // The operands of the `make` whose record is at `extra`.
    std::span<const ir::Index> made(ir::ExtraIndex extra) const {
        const auto info = ir::decode_extra<MakeInfo>(hir_.extra_, extra);
        return ir::decode_run(std::span(hir_.extra_), info.values);
    }

    ir::Index constant_i32(int64_t v) {
        const ir::Ref i32 = hir_.pool_.int_type(32, false);
        return mir_.constant(hir_.pool_.put_int(i32, static_cast<uint64_t>(v)), loc_);
    }

    // A position of an array, counted from its left bound: `offset`, past the value of
    // `counter` where a loop runs over the positions.
    struct Position {
        ir::Index counter = ir::kNoIndex;
        uint32_t  offset  = 0;
    };

    // The element of the array at `agg`, of type `type`, at `at`.
    ir::Place element(ir::Place agg, ir::Ref type, Position at) {
        // By value: interning the index can move the pool's types.
        const ir::Type t     = ir::types::type_of(hir_.pool_, type);
        ir::Index      index = constant_i32(ir::types::array_index(t, at.offset));
        if (at.counter != ir::kNoIndex) {
            const auto toward_right = t.left <= t.right ? ir::Inst::Tag::Add : ir::Inst::Tag::Sub;
            index                   = mir_.binary(toward_right, index, at.counter, loc_);
        }
        return mir_.elem_select(agg, index, type, loc_);
    }

    // Run `body` on each position of the array `type`: on one after another, or in a loop for
    // an array of more than kMaxElementStores leaves where the module allows it. The loop counts positions, so it ends
    // where the range ends at a limit of `int`.
    template<class Body>
    void for_each_element(ir::Ref type, const Body& body) {
        const uint32_t n = ir::types::array_dim(ir::types::type_of(hir_.pool_, type));
        if (!hir_.mod_.element_loops || ir::types::array_leaf_count(hir_.pool_, type) <= kMaxElementStores) {
            for (uint32_t i = 0; i < n; ++i) {
                body(Position{ .offset = i });
            }
            return;
        }
        const ir::Place next = temporary(hir_.pool_.int_type(32, false));
        mir_.write(next, constant_i32(0), loc_);

        mir_.open_region();
        const ir::Index      position = mir_.load(next, loc_);
        const ir::Index      more     = mir_.binary(ir::Inst::Tag::ULt, position, constant_i32(n), loc_);
        const ir::ExtraSlice cond     = mir_.close_region();

        mir_.open_region();
        body(Position{ .counter = mir_.load(next, loc_) });
        const ir::ExtraSlice run = mir_.close_region();

        mir_.open_region();
        const ir::Index last = mir_.load(next, loc_);
        mir_.write(next, mir_.binary(ir::Inst::Tag::Add, last, constant_i32(1), loc_), loc_);
        const ir::ExtraSlice step = mir_.close_region();

        mir_.loop(cond, more, run, step, /*bottom_test=*/false, loc_);
    }

    // The type of the member or element of `type` at `i`, and its place in `agg`.
    ir::Ref part_type(ir::Ref type, uint32_t i) const {
        const ir::Type& t = ir::types::type_of(hir_.pool_, type);
        return t.kind == ir::Type::Kind::UnpackedArray ? t.element : hir_.pool_.struct_fields(t.fields_id)[i].type;
    }

    ir::Place part(ir::Place agg, ir::Ref type, uint32_t i) {
        if (ir::types::type_of(hir_.pool_, type).kind == ir::Type::Kind::UnpackedArray) {
            return element(agg, type, { .offset = i });
        }
        return mir_.member_select(agg, i, type, loc_);
    }

    // The type of the operand `v` of a `make` of `type` if it is an array whose elements join
    // the array `type`, as one of as many dimensions is, else Ref::Invalid.
    ir::Ref joined_type(ir::Index v, ir::Ref type) const {
        const auto k    = static_cast<uint32_t>(v);
        ir::Ref    from = ir::Ref::Invalid;
        switch (hir_.tags_[k]) {
            case Tag::Make:
                from = ir::decode_extra<MakeInfo>(hir_.extra_, hir_.payloads_[k].extra).type;
                break;
            case Tag::Fill:
                from = hir_.payloads_[k].op_type.type;
                break;
            case Tag::Load:
                from = hir_.whole_type(hir_.payloads_[k].unary);
                break;
            default:
                break;
        }
        const uint32_t rank = from == ir::Ref::Invalid ? 0 : ir::types::array_rank(hir_.pool_, from);
        return rank != 0 && rank == ir::types::array_rank(hir_.pool_, type) ? from : ir::Ref::Invalid;
    }

    // Whether a slice of the array at `place` has a place (arr_slice): it lies in a module
    // variable stored flat. Aggregate storage, a frame's included, has none.
    bool has_slices(ir::Place place) const {
        const ir::Index root = ir::lvalue_root(mir_, ir::place_as_value(place)).root;
        if (mir_.tag(root) != ir::Inst::Tag::Signal) {
            return false;
        }
        const ir::SignalInfo& s = hir_.mod_.signal(mir_.payload(root).signal);
        return !s.force_agg && ir::types::type_of(hir_.pool_, s.type).kind == ir::Type::Kind::UnpackedArray &&
               !ir::types::needs_agg_storage(hir_.pool_, s.type);
    }

    // Write the elements of the array `v`, of type `from`, which lowering gives as a load, to
    // those of the array `dst` from position `at` on.
    void join(ir::Place dst, ir::Ref type, uint32_t at, ir::Index v, ir::Ref from) {
        const ir::Place src = places_.at(static_cast<uint32_t>(v));
        if (!time_.nonblocking() && has_slices(dst)) {
            copy(mir_.arr_slice(dst, from, at, loc_), src, from);
            return;
        }
        const ir::Ref sub = ir::types::type_of(hir_.pool_, type).element;
        for_each_element(from, [&](Position k) {
            const ir::Place to  = element(dst, type, { k.counter, at + k.offset });
            const ir::Place its = element(src, from, k);
            copy(to, its, sub);
        });
    }

    // Write the value `v`, of `type`, to `dst`.
    void put(ir::Place dst, ir::Index v, ir::Ref type) {
        const auto k = static_cast<uint32_t>(v);
        switch (hir_.tags_[k]) {
            case Tag::Make: {
                uint32_t at = 0;
                for (const ir::Index value : made(hir_.payloads_[k].extra)) {
                    if (const ir::Ref from = joined_type(value, type); from != ir::Ref::Invalid) {
                        join(dst, type, at, value, from);
                        at += ir::types::array_dim(ir::types::type_of(hir_.pool_, from));
                        continue;
                    }
                    const ir::Ref   sub = part_type(type, at);
                    const ir::Place to  = part(dst, type, at);
                    put(to, value, sub);
                    ++at;
                }
                return;
            }
            case Tag::Fill:
                fill(dst, hir_.payloads_[k].op_type.op, type);
                return;
            case Tag::Load:
                if (const auto it = places_.find(k); it != places_.end()) {
                    copy(dst, it->second, type);
                    return;
                }
                break;
            default:
                break;
        }
        leaf(dst, convert_(v));
    }

    // Write `v` to every element of the array `dst`.
    void fill(ir::Place dst, ir::Index v, ir::Ref type) {
        const ir::Ref sub = ir::types::type_of(hir_.pool_, type).element;
        for_each_element(type, [&](Position at) { put(element(dst, type, at), v, sub); });
    }

    // Copy the value at `src` to `dst`, both of `type`. A blocking copy is one instruction; a
    // nonblocking one is a deferred store of each leaf.
    void copy(ir::Place dst, ir::Place src, ir::Ref type) {
        switch (ir::types::storage_class(hir_.pool_, type)) {
            case ir::types::StorageClass::Aggregate: {
                if (!time_.nonblocking()) {
                    mir_.write(dst, ir::WriteFrom::copy(src), loc_);
                    return;
                }
                // By value: interning an index can move the pool's types.
                const ir::Type t = ir::types::type_of(hir_.pool_, type);
                if (t.kind == ir::Type::Kind::UnpackedArray) {
                    for_each_element(type, [&](Position at) {
                        const ir::Place to   = element(dst, type, at);
                        const ir::Place from = element(src, type, at);
                        copy(to, from, t.element);
                    });
                    return;
                }
                const auto n = static_cast<uint32_t>(hir_.pool_.struct_fields(t.fields_id).size());
                for (uint32_t i = 0; i < n; ++i) {
                    const ir::Ref   sub  = part_type(type, i);
                    const ir::Place to   = part(dst, type, i);
                    const ir::Place from = part(src, type, i);
                    copy(to, from, sub);
                }
                return;
            }
            case ir::types::StorageClass::Container:
                // Nothing can hold one (LRM 10.6.2), so neither write tests `state_`.
                mir_.write(dst, ir::WriteFrom::copy(src), loc_, time_);
                return;
            default:
                break;
        }
        leaf(dst, mir_.load(src, loc_));
    }

    void leaf(ir::Place dst, ir::Index value) {
        emit_write(mir_, hir_.pool_, dst, value, time_, state_, handle_, loc_);
    }

    Builder&          hir_;
    ir::Builder&      mir_;
    const Conversion& convert_;
    // The write being expanded.
    ir::WriteTime         time_;
    const ir::ForceState* state_  = nullptr;
    ir::Index             handle_ = ir::kNoIndex;
    ir::SourceLoc         loc_{};
    // The values that are copied, and the MIR place of each whole load.
    ankerl::unordered_dense::set<uint32_t>            copied_;
    ankerl::unordered_dense::map<uint32_t, ir::Place> places_;
};

ir::Index Builder::make(std::span<const ir::Index> values, ir::Ref type, ir::SourceLoc loc) {
    const ir::ExtraRun<ir::Index> run = add_slice(values);
    const ir::ExtraIndex          at  = add_extra(MakeInfo{ run, type });

    return emit({ Tag::Make, ir::builder_detail::pay(&ir::InstPayload::extra, at) }, loc);
}

ir::Index Builder::fill(ir::Index value, ir::Ref type, ir::SourceLoc loc) {
    return emit({ Tag::Fill, ir::InstPayload{ .op_type = { value, type } } }, loc);
}

ir::Index Builder::write(ir::Place                        dst,
                         ir::WriteFrom                    from,
                         ir::SourceLoc                    loc,
                         ir::WriteTime                    time,
                         std::optional<ir::OverrideWrite> by) {
    assert((!time.timed() || from.take != ir::WriteFrom::Take::Value ||
            whole_type(ir::place_as_value(dst)) == ir::Ref::Invalid) &&
           "a timed write of a struct or array is split into its elements by the caller");
    // A copy or move is of a place of the same type, and a struct, array or container value is
    // written part by part.
    if (from.take == ir::WriteFrom::Take::Value && whole_type(ir::place_as_value(dst)) == ir::Ref::Invalid) {
        from.value = in_storage_domain(dst, from.value, loc);
    }
    const ir::Index at = BasicBuilder::write(dst, from, loc, time);
    if (by) {
        mark_override(at, by->kind, by->state, by->shadow);
    }
    return at;
}

// A part of a wider container shares the container's domain (ir/Typing.cpp): a 2-state member of
// a 4-state packed struct is stored in 4-state planes, so its value, which has the member's own
// type (LRM 6.3.1), gains a zero x/z plane here. Only an integral value of the width of the
// place is converted.
ir::Index Builder::in_storage_domain(ir::Place dst, ir::Index value, ir::SourceLoc loc) {
    const ir::ValueType to   = type_of(dst);
    const ir::ValueType have = type_of(value);
    if (to.is_string || to.is_real || have.is_string || have.is_real || to.width != have.width ||
        to.four_state == have.four_state) {
        return value;
    }
    const ir::Ref t = pool_.int_type(have.width, to.four_state);

    return to.four_state ? to_four(value, t, loc) : to_two(value, t, loc);
}

const ir::ForceState* Builder::state_at(ir::Index place, ir::Index& handle) const {
    handle        = ir::kNoIndex;
    const auto at = static_cast<uint32_t>(root(place_at(place)));
    if (tags_[at] == Tag::Signal) {
        return mod_.force_state(payloads_[at].signal);
    }
    if (tags_[at] == Tag::IfaceSignal) {
        const auto [op, member] = payloads_[at].op_extra;
        handle                  = op;
        return mod_.force_state(ir::decode_extra<ir::IfaceMember>(extra_, member).signal);
    }
    return nullptr;
}

const ir::ForceState* Builder::gate_of(size_t k, ir::Index& handle) const {
    handle = ir::kNoIndex;
    if (mod_.force_states.empty()) {
        return nullptr;
    }
    // `=` and `<=` of a value and the writes with intra-assignment timing. A copy of a whole
    // container is none of them: nothing can hold one.
    const std::optional<ir::Write> w = ir::write_of(*this, static_cast<ir::Index>(k));
    if (!w) {
        return nullptr;
    }
    const bool delayed = w->when == ir::WriteWhen::Inertial;
    if (!delayed && !(assigns_value(*w) || (w->timed() && w->nonblocking()))) {
        return nullptr;
    }
    // A write a `force`, a procedural `assign` or a net resolver marks as its own passes.
    if (override_marks_.contains(static_cast<uint32_t>(k))) {
        return nullptr;
    }
    const ir::ForceState* state = state_at(w->place, handle);
    // The delayed store commits from the timing wheel, where nothing tests the state.
    if (delayed && state != nullptr) {
        assert(false && "internal: a delayed store to a variable that a force can hold");
        std::abort();
    }
    return state;
}

std::vector<ir::Signal> Builder::release_events() const {
    std::vector<ir::Signal> events;
    if (mod_.force_states.empty()) {
        return events;
    }
    for (size_t k = 0; k < tags_.size(); ++k) {
        const std::optional<ir::Write> w = ir::write_of(*this, static_cast<ir::Index>(k));
        if (!w || !assigns_value(*w)) {
            continue;
        }
        // A procedural `assign` is reestablished like a continuous driver, though its writes are
        // marked and so pass the gate.
        const auto mark   = override_marks_.find(static_cast<uint32_t>(k));
        const bool assign = mark != override_marks_.end() && mark->second.kind == ir::OverrideKind::AssignApply;
        ir::Index  handle;
        // Through a handle the state is that of whichever instance it names: no one signal.
        if (const ir::ForceState* state = assign ? state_at(w->place, handle) : gate_of(k, handle);
            state != nullptr && handle == ir::kNoIndex && !std::ranges::contains(events, state->releases)) {
            events.push_back(state->releases);
        }
    }
    return events;
}

ir::Index Builder::redirected_write(size_t k) const {
    // A blocking write, or the update of a delayed continuous assignment. A write a `force` or a
    // net resolver marks as its own reaches the net itself.
    const std::optional<ir::Write> w = ir::write_of(*this, static_cast<ir::Index>(k));
    if (!w || !(w->blocking_store() || w->when == ir::WriteWhen::Inertial) ||
        override_marks_.contains(static_cast<uint32_t>(k))) {
        return ir::kNoIndex;
    }
    const ir::Index at = root(place_at(w->place));
    const auto      r  = static_cast<uint32_t>(at);
    if (tags_[r] != Tag::Signal || !mod_.net_driver_storage.contains(static_cast<uint32_t>(payloads_[r].signal))) {
        return ir::kNoIndex;
    }
    return at;
}

std::vector<ir::Signal> Builder::redirected_nets() const {
    std::vector<ir::Signal> nets;
    if (mod_.net_driver_storage.empty()) {
        return nets;
    }
    for (size_t k = 0; k < tags_.size(); ++k) {
        if (const ir::Index at = redirected_write(k); at != ir::kNoIndex) {
            const ir::Signal net = payloads_[static_cast<uint32_t>(at)].signal;
            if (!std::ranges::contains(nets, net)) {
                nets.push_back(net);
            }
        }
    }
    return nets;
}

ir::Ir Builder::finish() {
    ir::Builder  mir(mod_);
    const size_t insts = tags_.size();
    if (!mod_.net_driver_storage.empty()) {
        for (size_t k = 0; k < insts; ++k) {
            if (const ir::Index at = redirected_write(k); at != ir::kNoIndex) {
                ir::Signal& sig = payloads_[static_cast<uint32_t>(at)].signal;
                sig             = mod_.net_driver_storage.at(static_cast<uint32_t>(sig));
            }
        }
    }
    mir.tags_.reserve(insts);
    mir.payloads_.reserve(insts);
    mir.locs_.reserve(insts);
    mir.scratch_.reserve(insts);
    // Names, keys and flags hold no index and stay where the records say they are.
    // mir.finish() appends the root region.
    mir.extra_.reserve(extra_.size() + scratch_.size());
    mir.extra_.assign(extra_.begin(), extra_.end());

    Conversion convert(extra_, mir.extra_, insts);
    Values     values(*this, mir, convert);
    values.find_copies();
    for (uint32_t k = 0; k < insts; ++k) {
        const Tag             tag  = tags_[k];
        const ir::PayloadKind kind = ir::payload_kind(tag);
        ir::InstPayload       p    = payloads_[k];
        // Where the top-level MIR instructions of this HIR one start.
        const size_t first   = mir.scratch_.size();
        const auto   emitted = [&] { return std::span<const ir::Index>(mir.scratch_).subspan(first); };
        if (tag == Tag::Make || tag == Tag::Fill) {
            convert.add(ir::kNoIndex, {});
            continue;
        }
        if (tag == Tag::Load) {
            if (const ir::Ref whole = whole_type(p.unary); whole != ir::Ref::Invalid) {
                values.load(k, whole);
                convert.add(ir::kNoIndex, emitted());
                continue;
            }
        }
        ir::Index             handle;
        const ir::ForceState* state = gate_of(k, handle);
        // An instruction that stands for several is listed as all of them.
        const auto added = [&](ir::Index store) {
            if (state == nullptr) {
                convert.add(store);
            } else {
                convert.add(store, emitted());
            }
        };
        if (const std::optional<ir::Write> w = ir::write_of(*this, static_cast<ir::Index>(k)); w && assigns_value(*w)) {
            // A struct, array or container has no MIR value.
            if (convert.find(w->value) == ir::kNoIndex) {
                values.assign(k, *w, state, convert(handle));
                convert.add(mir.scratch_.back(), emitted());
                continue;
            }
            // A blocking write that a force can drop is more than the one instruction.
            if (state != nullptr && w->when == ir::WriteWhen::Now) {
                added(emit_write(mir,
                                 pool_,
                                 place_at(convert(w->place)),
                                 convert(w->value),
                                 ir::WriteTime(w->when),
                                 state,
                                 convert(handle),
                                 locs_[k]));
                continue;
            }
        }
        ir::for_each_payload_operand(
          kind,
          p,
          [&](ir::Index& op) { op = convert(op); },
          [&] {
              with_record(tag, [&]<class R>(std::type_identity<R>) { convert.record<R>(ir::record_at(kind, p)); });
          });
        // Only a write has force state, and one still here tests it when the update happens.
        if (state != nullptr) {
            const ir::WriteHold  hold         = hold_of(mir, *state, convert(handle), locs_[k]);
            const ir::ExtraIndex at           = p.op_extra.extra;
            auto                 info         = ir::decode_extra<ir::WriteInfo>(mir.extra_, at);
            static_cast<ir::WriteHold&>(info) = hold;
            ir::encode_extra(std::span<uint32_t>(mir.extra_), at, info);
        }
        const ir::Index m = mir.emit({ static_cast<ir::Inst::Tag>(tag), p }, locs_[k]);
        if (values.copied(k)) {
            const ir::Index copy = values.keep_string(m, locs_[k]);
            convert.add(copy, emitted());
        } else {
            added(m);
        }
    }

    // emit() put every instruction in the open region; the root holds what this one's does.
    mir.scratch_.clear();
    for (const ir::Index i : scratch_) {
        convert.append(i, mir.scratch_);
    }
    mir.ends_.reserve(ends_.size());
    for (const auto& [i, end] : ends_) {
        if (const ir::Index m = convert.find(static_cast<ir::Index>(i)); m != ir::kNoIndex) {
            mir.set_end(m, end);
        }
    }
    mir.override_marks_.reserve(override_marks_.size());
    for (const auto& [i, mark] : override_marks_) {
        mir.override_marks_.emplace(
          static_cast<uint32_t>(convert(static_cast<ir::Index>(i))),
          ir::OverrideMark{ .kind = mark.kind, .state = convert(mark.state), .shadow = convert(mark.shadow) });
    }

    return mir.finish();
}

} // namespace clotho::hir
