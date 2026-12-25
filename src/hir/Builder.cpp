#include "hir/Builder.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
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
// `assign` and `assign_nb`, the opcodes only HIR has, in MIR's.
static_assert(std::size(opcode_table) == kSharedOpcodes + 4, "an opcode only HIR has needs a conversion");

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
    Conversion(std::span<const uint32_t>      from,
               std::vector<uint32_t>&         to,
               std::span<const ir::SourceLoc> locs,
               Storage*                       storage)
      : from_(from)
      , to_(to)
      , locs_(locs)
      , storage_(storage) {
        mir_.reserve(locs.size());
    }

    // Record that the next HIR instruction computes a value only assign, make and fill take,
    // for which a region lists `members`.
    void add_value(std::span<const ir::Index> members = {}) {
        add(ir::kNoIndex, members);
    }

    // Record that the next HIR instruction computes what the MIR instruction `mir` does.
    void add(ir::Index mir) {
        mir_.push_back(mir);
    }

    // As above, for one that a region lists as `members` instead of as `mir` alone.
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
        if (mir == ir::kNoIndex) {
            assert(storage_ != nullptr && "a body with a value of a whole type has storage");
            storage_->misused_value(locs_[static_cast<uint32_t>(i)]);
        }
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
    std::vector<uint32_t>&         to_;
    std::span<const ir::SourceLoc> locs_;
    Storage*                       storage_;
    // MIR index of each HIR instruction converted so far.
    std::vector<ir::Index> mir_;
    // What a region lists for an HIR instruction that stands for more than its own MIR one.
    ankerl::unordered_dense::map<uint32_t, std::vector<ir::Index>> expanded_;
};

// `assign` in MIR, returning its store. A variable with `force` state (`state`, read through
// `handle` when the write is through a virtual interface) keeps its value while a `force` or a
// procedural `assign` owns it (LRM 10.6.2). A blocking update happens here, so it is tested
// here; a nonblocking one happens in the NBA region, so its commit is handed the state.
ir::Index emit_assign(ir::Builder&          mir,
                      ir::InternPool&       pool,
                      ir::Place             place,
                      ir::Index             value,
                      When                  when,
                      const ir::ForceState* state,
                      ir::Index             handle,
                      ir::SourceLoc         l) {
    const bool nonblocking = when == When::Nonblocking;
    if (state == nullptr) {
        return nonblocking ? mir.store_nb(place, value, l) : mir.store(place, value, l);
    }
    const auto site = [&](ir::Signal s) {
        return handle == ir::kNoIndex ? mir.signal(s, l) : mir.iface_signal(handle, s, l);
    };
    if (nonblocking) {
        std::optional<ir::Place> assign_site;
        if (state->assign_site) {
            assign_site = site(*state->assign_site);
        }
        return mir.store_nb_gated(place, value, site(state->force_site), assign_site, l);
    }
    const auto is_free = [&](ir::Signal s) {
        const ir::Index cur  = mir.load(site(s), l);
        const ir::Index none = mir.constant(pool.put_int(pool.int_type(32, false), 0), l);
        return mir.binary(ir::Inst::Tag::CaseEq, cur, none, l);
    };
    ir::Index pred = is_free(state->force_site);
    if (state->assign_site) {
        pred = mir.binary(ir::Inst::Tag::Land, pred, is_free(*state->assign_site), l);
    }
    mir.open_region();
    const ir::Index      store  = mir.store(place, value, l);
    const ir::ExtraSlice then_r = mir.close_region();
    mir.open_region();
    const ir::ExtraSlice else_r = mir.close_region();
    mir.cond(pred, then_r, else_r, l);

    return store;
}

} // namespace

struct Builder::Root {
    // Private storage is written once, before anything reads it. An Unknown variable may be any
    // other but a private one: a class object, an element of a container, a virtual interface's
    // member or a `ref` formal.
    enum class Kind : uint8_t { Private, Variable, Unknown };

    Kind kind = Kind::Unknown;
    // The path to the place goes through a slice, so another place of its type may be part
    // of the same storage.
    bool sliced = false;
    // A Variable: a frame Local or a signal, by number.
    bool     local  = false;
    uint32_t number = 0;

    // Whether a write here may change what `from` reads.
    [[nodiscard]] bool may_change(const Root& from) const {
        if (kind == Kind::Private || from.kind == Kind::Private) {
            return false;
        }
        return kind == Kind::Unknown || from.kind == Kind::Unknown || (local == from.local && number == from.number);
    }
};

Builder::Root Builder::root_of(ir::Index place) const {
    bool container = false;
    bool sliced    = false;
    for (ir::Index base = ir::select_base(*this, place); base != ir::kNoIndex; base = ir::select_base(*this, place)) {
        // A container's elements are storage of their own, which another name may reach.
        container |=
          tag(place) == Tag::ElemSelect &&
          ir::types::type_of(pool_, extra_data<ir::ElemSelect>(payload(place).op_extra.extra).array_type).kind !=
            ir::Type::Kind::UnpackedArray;
        sliced |= tag(place) == Tag::ArrSlice;
        place = base;
    }
    const ir::InstPayload& p       = payload(place);
    const Root             unknown = { .sliced = sliced };
    if (container) {
        return unknown;
    }
    switch (tag(place)) {
        case Tag::Signal:
            return { Root::Kind::Variable, sliced, false, static_cast<uint32_t>(p.signal) };
        case Tag::Local:
            if (storage_ != nullptr && storage_->is_ref(p.local.index)) {
                return unknown;
            }
            return { Root::Kind::Variable, sliced, true, p.local.index };
        case Tag::Call:
        case Tag::CallVirtual:
        case Tag::QueuePopBack:
        case Tag::QueuePopFront:
            return { Root::Kind::Private, sliced };
        default:
            return unknown;
    }
}

ir::Ref Builder::whole_type(ir::Index place) const {
    const ir::Ref type = ir::place_type(mod_, nullptr, *this, place);
    return type != ir::Ref::Invalid && ir::types::is_by_address(pool_, type) ? type : ir::Ref::Invalid;
}

bool Builder::is_whole(ir::Index value) const {
    const auto k = static_cast<uint32_t>(value);
    switch (tags_[k]) {
        case Tag::Make:
        case Tag::Fill:
            return true;
        case Tag::Load:
            return whole_type(payloads_[k].unary) != ir::Ref::Invalid;
        default:
            return false;
    }
}

std::optional<ir::Place> Builder::result_of(ir::Index value) const {
    const auto k = static_cast<uint32_t>(value);
    if (tags_[k] != Tag::Load || root_of(payloads_[k].unary).kind != Root::Kind::Private) {
        return std::nullopt;
    }
    return place_at(payloads_[k].unary);
}

// The MIR of the values that are not one MIR value: the structs, arrays and containers, and the
// strings that are a variable's own storage. A `load` of a whole value is the place it names,
// and a `make` or `fill` is nothing until an `assign` takes it, which expands into writes.
class Builder::Values {
public:
    Values(Builder& hir, ir::Builder& mir, const Conversion& convert)
      : hir_(hir)
      , mir_(mir)
      , convert_(convert) {}

    // Find the values that a later instruction may change before the one that takes them: each
    // is copied where it is computed.
    void find_stale() {
        // One past the last instruction that may write.
        size_t written = 0;
        for (size_t k = 0; k < hir_.tags_.size(); ++k) {
            const Tag tag = hir_.tags_[k];
            if (tag == Tag::Assign || tag == Tag::AssignNb) {
                taken(hir_.payloads_[k].binary.r, written);
            }
            if (may_write(tag)) {
                written = k + 1;
            }
        }
    }

    [[nodiscard]] bool stale(size_t k) const {
        return !stale_.empty() && stale_.contains(static_cast<uint32_t>(k));
    }

    // The whole `load` at `k`.
    void load(uint32_t k, ir::Ref type) {
        begin(When::Now, nullptr, ir::kNoIndex, hir_.locs_[k]);
        ir::Place place = place_of(convert_(hir_.payloads_[k].unary));
        if (stale(k)) {
            const ir::Place temp = temporary(type);
            copy(temp, place, type);
            place = temp;
        }
        places_.emplace(k, place);
    }

    // A copy of the string `value`, the MIR value of a stale instruction.
    ir::Index keep_string(ir::Index value, ir::SourceLoc loc) {
        begin(When::Now, nullptr, ir::kNoIndex, loc);
        const ir::Place temp = temporary(hir_.pool_.string_type);
        mir_.store(temp, value, loc);
        return mir_.load(temp, loc);
    }

    // The writes of the `assign` or `assign_nb` of a whole value at `k`: all of the value is
    // read before anything of the target changes, through a copy of its own where the value
    // may read the target. A nonblocking write changes nothing until every value is read.
    void assign(uint32_t k, const ir::ForceState* state, ir::Index handle) {
        const ir::InstPayload& p    = hir_.payloads_[k];
        const ir::Ref          type = hir_.whole_type(p.binary.l);
        ir::Place              dst  = place_of(convert_(p.binary.l));
        const When             when = hir_.tags_[k] == Tag::Assign ? When::Now : When::Nonblocking;
        const ir::Index        v    = p.binary.r;
        const Root             to   = hir_.root_of(p.binary.l);
        if (when == When::Now && !one_copy(to, v) && reads(to, v)) {
            begin(When::Now, nullptr, ir::kNoIndex, hir_.locs_[k]);
            const ir::Place temp = temporary(type);
            put(temp, v, type);
            begin(when, state, handle, hir_.locs_[k]);
            copy(dst, temp, type);
            return;
        }
        begin(when, state, handle, hir_.locs_[k]);
        put(dst, v, type);
    }

private:
    // `v` is taken here, and `written` is one past the last instruction before it that may write.
    void taken(ir::Index v, size_t written) {
        const auto k = static_cast<uint32_t>(v);
        switch (hir_.tags_[k]) {
            case Tag::Make:
                for (const ir::Index e : made(v)) {
                    taken(e, written);
                }
                return;
            case Tag::Fill:
                taken(hir_.payloads_[k].op_type.op, written);
                return;
            case Tag::Load:
            case Tag::Select:
            case Tag::SelectLazy:
                if (written > k && (hir_.is_whole(v) || hir_.type_of(v).is_string)) {
                    stale_.insert(k);
                }
                return;
            default:
                return;
        }
    }

    void begin(When when, const ir::ForceState* state, ir::Index handle, ir::SourceLoc loc) {
        when_   = when;
        state_  = state;
        handle_ = handle;
        loc_    = loc;
    }

    static ir::Place place_of(ir::Index i) {
        return Builder::place_at(i);
    }

    ir::Place temporary(ir::Ref type) {
        assert(hir_.storage_ != nullptr && "a value is copied in a body that has storage");
        return hir_.storage_->temporary(type, mir_, loc_);
    }

    // The operands of the `make` at `v`.
    std::span<const ir::Index> made(ir::Index v) const {
        const auto info = ir::decode_extra<MakeInfo>(hir_.extra_, hir_.payloads_[static_cast<uint32_t>(v)].extra);
        return ir::decode_run(std::span(hir_.extra_), info.values);
    }

    // Whether `v` is one load that a write to `to` may copy from as it stands, though it may
    // read what is written. Without a slice, two places of one type are the same storage or
    // disjoint, since no type contains itself (every union is a packed value, with no place
    // inside it), and a copy of storage onto itself changes nothing.
    bool one_copy(const Root& to, ir::Index v) const {
        const auto k = static_cast<uint32_t>(v);
        return hir_.tags_[k] == Tag::Load && !to.sliced && !hir_.root_of(hir_.payloads_[k].unary).sliced;
    }

    // Whether the value `v` reads storage that a write to `to` may change.
    bool reads(const Root& to, ir::Index v) {
        const auto k = static_cast<uint32_t>(v);
        if (stale(k)) {
            return false;
        }
        switch (hir_.tags_[k]) {
            case Tag::Make:
                return std::ranges::any_of(made(v), [&](ir::Index e) { return reads(to, e); });
            case Tag::Fill:
                return reads(to, hir_.payloads_[k].op_type.op);
            case Tag::Load:
                return (hir_.is_whole(v) || hir_.type_of(v).is_string) &&
                       to.may_change(hir_.root_of(hir_.payloads_[k].unary));
            case Tag::Select:
            case Tag::SelectLazy:
                // Either arm's storage.
                return hir_.type_of(v).is_string && to.may_change(Root{});
            default:
                return false;
        }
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
    // an array of more than kMaxElementStores leaves. The loop counts positions, so it ends
    // where the range ends at a limit of `int`.
    template<class Body>
    void for_each_element(ir::Ref type, const Body& body) {
        const uint32_t n = ir::types::array_dim(ir::types::type_of(hir_.pool_, type));
        if (ir::types::array_leaf_count(hir_.pool_, type) <= kMaxElementStores) {
            for (uint32_t i = 0; i < n; ++i) {
                body(Position{ .offset = i });
            }
            return;
        }
        const ir::Place next = temporary(hir_.pool_.int_type(32, false));
        mir_.store(next, constant_i32(0), loc_);

        mir_.open_region();
        const ir::Index      position = mir_.load(next, loc_);
        const ir::Index      more     = mir_.binary(ir::Inst::Tag::ULt, position, constant_i32(n), loc_);
        const ir::ExtraSlice cond     = mir_.close_region();

        mir_.open_region();
        body(Position{ .counter = mir_.load(next, loc_) });
        const ir::ExtraSlice run = mir_.close_region();

        mir_.open_region();
        const ir::Index last = mir_.load(next, loc_);
        mir_.store(next, mir_.binary(ir::Inst::Tag::Add, last, constant_i32(1), loc_), loc_);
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
        if (when_ == When::Now && has_slices(dst)) {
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
                for (const ir::Index value : made(v)) {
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
    // nonblocking one is a deferred store of each leaf, which lowering asks for only where no
    // leaf is a container.
    void copy(ir::Place dst, ir::Place src, ir::Ref type) {
        switch (ir::types::storage_class(hir_.pool_, type)) {
            case ir::types::StorageClass::Aggregate: {
                if (when_ == When::Now) {
                    mir_.agg_copy(dst, src, type, loc_);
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
            case ir::types::StorageClass::Managed:
                if (ir::types::is_container(hir_.pool_, type)) {
                    assert(when_ == When::Now && "lowering refuses a nonblocking copy of a container");
                    mir_.container_copy(dst, src, loc_);
                    return;
                }
                break;
            default:
                break;
        }
        leaf(dst, mir_.load(src, loc_));
    }

    void leaf(ir::Place dst, ir::Index value) {
        emit_assign(mir_, hir_.pool_, dst, value, when_, state_, handle_, loc_);
    }

    Builder&          hir_;
    ir::Builder&      mir_;
    const Conversion& convert_;
    // The write being expanded.
    When                  when_   = When::Now;
    const ir::ForceState* state_  = nullptr;
    ir::Index             handle_ = ir::kNoIndex;
    ir::SourceLoc         loc_{};
    // The stale values, and the MIR place of each whole load.
    ankerl::unordered_dense::set<uint32_t>            stale_;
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

ir::Index Builder::assign(ir::Place place, ir::Index value, ir::SourceLoc loc, When when) {
    const Tag tag = when == When::Now ? Tag::Assign : Tag::AssignNb;

    return emit({ tag, ir::InstPayload{ .binary = { ir::place_as_value(place), value } } }, loc);
}

const ir::ForceState* Builder::gate_of(size_t k, ir::Index& handle) const {
    handle = ir::kNoIndex;
    // A write a `force`, a procedural `assign` or a net resolver marks as its own passes.
    if (mod_.force_states.empty() || override_marks_.contains(static_cast<uint32_t>(k))) {
        return nullptr;
    }
    const auto at = static_cast<uint32_t>(root(place_at(payloads_[k].binary.l)));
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

std::vector<ir::Signal> Builder::force_sites() const {
    std::vector<ir::Signal> sites;
    if (mod_.force_states.empty()) {
        return sites;
    }
    for (size_t k = 0; k < tags_.size(); ++k) {
        if (tags_[k] != Tag::Assign && tags_[k] != Tag::AssignNb) {
            continue;
        }
        ir::Index handle;
        // Through a handle the state is that of whichever instance it names: no one signal.
        if (const ir::ForceState* state = gate_of(k, handle);
            state != nullptr && handle == ir::kNoIndex && !std::ranges::contains(sites, state->force_site)) {
            sites.push_back(state->force_site);
        }
    }
    return sites;
}

ir::Ir Builder::finish() {
    assert((storage_ == nullptr || storage_->site() == site_) && "a body is finished where it was lowered");
    ir::Builder  mir(mod_);
    const size_t insts = tags_.size();
    mir.tags_.reserve(insts);
    mir.payloads_.reserve(insts);
    mir.locs_.reserve(insts);
    mir.scratch_.reserve(insts);
    // Names, keys and flags hold no index and stay where the records say they are.
    // mir.finish() appends the root region.
    mir.extra_.reserve(extra_.size() + scratch_.size());
    mir.extra_.assign(extra_.begin(), extra_.end());

    Conversion convert(extra_, mir.extra_, locs_, storage_);
    Values     values(*this, mir, convert);
    values.find_stale();
    for (uint32_t k = 0; k < insts; ++k) {
        const Tag             tag  = tags_[k];
        const ir::PayloadKind kind = ir::payload_kind(tag);
        ir::InstPayload       p    = payloads_[k];
        // Where the top-level MIR instructions of this HIR one start.
        const size_t first   = mir.scratch_.size();
        const auto   emitted = [&] { return std::span<const ir::Index>(mir.scratch_).subspan(first); };
        if (tag == Tag::Make || tag == Tag::Fill) {
            convert.add_value();
            continue;
        }
        if (tag == Tag::Load) {
            if (const ir::Ref whole = whole_type(p.unary); whole != ir::Ref::Invalid) {
                values.load(k, whole);
                convert.add_value(emitted());
                continue;
            }
        }
        if (tag == Tag::Assign || tag == Tag::AssignNb) {
            ir::Index             handle;
            const ir::ForceState* state = gate_of(k, handle);
            if (is_whole(p.binary.r)) {
                values.assign(k, state, convert(handle));
                convert.add(mir.scratch_.back(), emitted());
                continue;
            }
            const auto store = emit_assign(mir,
                                           pool_,
                                           place_at(convert(p.binary.l)),
                                           convert(p.binary.r),
                                           tag == Tag::AssignNb ? When::Nonblocking : When::Now,
                                           state,
                                           convert(handle),
                                           locs_[k]);
            if (state == nullptr) {
                convert.add(store);
            } else {
                convert.add(store, emitted());
            }
            continue;
        }
        ir::for_each_payload_operand(
          kind,
          p,
          [&](ir::Index& op) { op = convert(op); },
          [&] {
              with_record(tag, [&]<class R>(std::type_identity<R>) { convert.record<R>(ir::record_at(kind, p)); });
          });
        const ir::Index m = mir.emit({ static_cast<ir::Inst::Tag>(tag), p }, locs_[k]);
        if (values.stale(k)) {
            const ir::Index copy = values.keep_string(m, locs_[k]);
            convert.add(copy, emitted());
        } else {
            convert.add(m);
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
