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
static_assert(std::size(opcode_table) == kSharedOpcodes + 2, "an opcode only HIR has needs a conversion");

// One value says that a record names no instruction, whatever the member.
static_assert(ir::kNoWaitHandle == ir::kNoIndex && ir::kNoFormatValue == ir::kNoIndex);

// The members of a payload record that name no instruction. A record may hold no other
// type the conversion does not handle: one it skipped would keep its HIR index.
template<class T>
concept NamesNoInstruction = (std::is_enum_v<T> && !std::is_same_v<T, ir::Index>) || std::is_integral_v<T> ||
                             std::is_same_v<T, ir::LayoutSignal> || std::is_same_v<T, ir::TickScale>;

// Converts the instruction indices an HIR body holds to those of its MIR body, whose extra
// table starts as a copy of the HIR one. It reads the HIR table and writes the MIR one, so
// a word two records view is converted once however often it is visited.
class Conversion {
public:
    Conversion(std::span<const uint32_t> from, std::vector<uint32_t>& to, size_t insts)
      : from_(from)
      , to_(to) {
        mir_.reserve(insts);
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
    return handle == ir::kNoIndex ? mir.signal(s, l) : mir.iface_signal(handle, s, l);
}

// What a nonblocking store of a variable with `state` is handed: its update happens in the NBA
// region, so it is tested there (LRM 10.6.2).
ir::StoreNbHold hold_of(ir::Builder& mir, const ir::ForceState& state, ir::Index handle, ir::SourceLoc l) {
    const auto      place = [&](ir::Signal s) { return ir::place_as_value(state_place(mir, s, handle, l)); };
    ir::StoreNbHold hold{ .force_site = place(state.force_site) };
    if (state.assign_site) {
        hold.assign_site = place(*state.assign_site);
    }
    return hold;
}

// `assign` in MIR, returning its store. A variable with `force` state (`state`, read through
// `handle` when the write is through a virtual interface) keeps its value while a `force` or a
// procedural `assign` owns it (LRM 10.6.2). A blocking update happens here, so it is tested here.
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
    if (nonblocking) {
        return mir.store_nb_gated(place, value, hold_of(mir, *state, handle, l), l);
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
    const ir::Index      store  = mir.store(place, value, l);
    const ir::ExtraSlice then_r = mir.close_region();
    mir.open_region();
    const ir::ExtraSlice else_r = mir.close_region();
    mir.cond(pred, then_r, else_r, l);

    return store;
}

} // namespace

ir::Index Builder::assign(ir::Place place, ir::Index value, ir::SourceLoc loc, When when) {
    const Tag tag = when == When::Now ? Tag::Assign : Tag::AssignNb;

    return emit({ tag, ir::InstPayload{ .binary = { ir::place_as_value(place), value } } }, loc);
}

const ir::ForceState* Builder::gate_of(size_t k, ir::Index& handle) const {
    handle = ir::kNoIndex;
    if (mod_.force_states.empty()) {
        return nullptr;
    }
    ir::Index place;
    switch (tags_[k]) {
        case Tag::Assign:
        case Tag::AssignNb:
            place = payloads_[k].binary.l;
            break;
        case Tag::StoreNbDelay:
        case Tag::StoreNbEvent:
            place = payloads_[k].op_extra.op;
            break;
        default:
            return nullptr;
    }
    // A write a `force`, a procedural `assign` or a net resolver marks as its own passes.
    if (override_marks_.contains(static_cast<uint32_t>(k))) {
        return nullptr;
    }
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

ir::Index Builder::redirected_write(size_t k) const {
    ir::Index place;
    switch (tags_[k]) {
        case Tag::Assign:
            place = payloads_[k].binary.l;
            break;
        case Tag::AggCopy:
        case Tag::StoreInertialDelay:
            place = payloads_[k].op_extra.op;
            break;
        default:
            return ir::kNoIndex;
    }
    // A write a `force` or a net resolver marks as its own reaches the net itself.
    if (override_marks_.contains(static_cast<uint32_t>(k))) {
        return ir::kNoIndex;
    }
    const ir::Index at = root(place_at(place));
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
    for (size_t k = 0; k < insts; ++k) {
        const Tag             tag  = tags_[k];
        const ir::PayloadKind kind = ir::payload_kind(tag);
        ir::InstPayload       p    = payloads_[k];
        ir::Index             handle;
        const ir::ForceState* state = gate_of(k, handle);
        const size_t          first = mir.scratch_.size();
        // An instruction that stands for several is listed as all of them.
        const auto added = [&](ir::Index store) {
            if (state == nullptr) {
                convert.add(store);
            } else {
                convert.add(store, std::span(mir.scratch_).subspan(first));
            }
        };
        if (tag == Tag::Assign || tag == Tag::AssignNb) {
            const auto            store = emit_assign(mir,
                                                      pool_,
                                                      place_at(convert(p.binary.l)),
                                                      convert(p.binary.r),
                                                      tag == Tag::AssignNb ? When::Nonblocking : When::Now,
                                                      state,
                                                      convert(handle),
                                                      locs_[k]);
            added(store);
            continue;
        }
        ir::for_each_payload_operand(
          kind,
          p,
          [&](ir::Index& op) { op = convert(op); },
          [&] {
              with_record(tag, [&]<class R>(std::type_identity<R>) { convert.record<R>(ir::record_at(kind, p)); });
          });
        if (state != nullptr) {
            const ir::StoreNbHold hold = hold_of(mir, *state, convert(handle), locs_[k]);
            with_record(tag, [&]<class R>(std::type_identity<R>) {
                if constexpr (std::is_base_of_v<ir::StoreNbHold, R>) {
                    const ir::ExtraIndex at             = ir::record_at(kind, p);
                    R                    info           = ir::decode_extra<R>(mir.extra_, at);
                    static_cast<ir::StoreNbHold&>(info) = hold;
                    ir::encode_extra(std::span<uint32_t>(mir.extra_), at, info);
                }
            });
        }
        added(mir.emit({ static_cast<ir::Inst::Tag>(tag), p }, locs_[k]));
    }

    // emit() put every instruction in the open region; the root holds what this one's does.
    mir.scratch_.clear();
    for (const ir::Index i : scratch_) {
        convert.append(i, mir.scratch_);
    }
    mir.ends_.reserve(ends_.size());
    for (const auto& [i, end] : ends_) {
        mir.set_end(convert(static_cast<ir::Index>(i)), end);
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
