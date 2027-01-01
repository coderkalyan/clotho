#pragma once

// The definitions of BasicBuilder's members (Builder.h), included only where they are
// instantiated: once per IR.

#include <algorithm>
#include <cassert>

#include "ir/Builder.h"
#include "ir/TypingImpl.h"

namespace clotho::ir {

namespace builder_detail {

// Zero the whole union before setting one narrow (4-byte) member: designated
// initialization alone leaves the tail bytes indeterminate, making the payload
// column non-byte-stable for hashing / future serialization. The 8-byte
// members (scale and the two-field structs) fill the union exactly, so their
// designated initialization stays as is.
template<class M>
InstPayload pay(M InstPayload::* member, M value) {
    InstPayload p{ .scale = 0 };
    p.*member = value;

    return p;
}

// The payload of an instruction with no operand: all 8 bytes zero. `Payload{}`
// initializes only the first member (4 bytes) and leaves the rest of the union
// whatever the stack held.
inline InstPayload no_payload() {
    return InstPayload{ .scale = 0 };
}

} // namespace builder_detail

template<class I>
ValueType BasicBuilder<I>::type_of(Index i) {
    const auto k = static_cast<uint32_t>(i);
    assert(k < tags_.size());
    // Type the instructions in order, up to and including `i`: an operand always
    // precedes its user, so each sees its operands' types already memoized.
    const BasicIrView<I> view{ tags_, payloads_, extra_ };
    while (types_.size() <= k) {
        types_.push_back(compute_type(mod_, view, static_cast<Index>(types_.size()), types_));
    }

    assert(result_rule(tags_[k]) != ty::none && "a statement has no type");
    return types_[k];
}

template<class I>
void BasicBuilder<I>::open_region() {
    region_starts_.push_back(scratch_.size());
}

template<class I>
ExtraSlice BasicBuilder<I>::close_region() {
    const size_t start = region_starts_.back();
    region_starts_.pop_back();
    const std::span<const Index> body{ scratch_.data() + start, scratch_.size() - start };
    const ExtraSlice             slice = add_slice(body);
    scratch_.resize(start);

    return slice;
}

template<class I>
void BasicBuilder<I>::rollback(Mark m) {
    // Regions nest within one member's emission, so an abandoned run can only
    // have left regions OPEN, never closed one that was open at the mark. If that
    // is violated the mark is not a prefix of the current state and truncating
    // would splice unrelated instructions into a live region.
    assert(region_starts_.size() >= m.regions);
    assert(tags_.size() >= m.insts);
    assert(extra_.size() >= m.extra);
    assert(scratch_.size() >= m.scratch);
    // The instruction columns are parallel, so a mark taken from one is a mark
    // for all three.
    assert(payloads_.size() == tags_.size());
    assert(locs_.size() == tags_.size());

    region_starts_.resize(m.regions);
    tags_.resize(m.insts);
    payloads_.resize(m.insts);
    locs_.resize(m.insts);
    // The abandoned run's extents would otherwise point at instructions the
    // next emission reuses those indices for.
    std::erase_if(ends_, [&](const auto& kv) { return kv.first >= m.insts; });
    // Nor may a mark of the abandoned run name an instruction of the next one.
    std::erase_if(override_marks_, [&](const auto& kv) { return kv.first >= m.insts; });
    extra_.resize(m.extra);
    // AtRoot can have put some of the abandoned instructions ahead of the regions that were
    // open at the mark, so they are picked out by index, and the regions move down.
    size_t kept   = 0;
    size_t region = 0;
    for (size_t k = 0; k < scratch_.size(); ++k) {
        for (; region < region_starts_.size() && region_starts_[region] == k; ++region) {
            region_starts_[region] = kept;
        }
        if (static_cast<uint32_t>(scratch_[k]) < m.insts) {
            scratch_[kept++] = scratch_[k];
        }
    }
    for (; region < region_starts_.size(); ++region) {
        region_starts_[region] = kept;
    }
    assert(kept == m.scratch);
    scratch_.resize(kept);
    // The memo covers instructions that no longer exist past the mark.
    types_.resize(std::min<size_t>(types_.size(), m.insts));
}

template<class I>
BasicBuilder<I>::AtRoot::AtRoot(BasicBuilder& b)
  : b_(b)
  , starts_(std::move(b.region_starts_)) {
    b_.region_starts_.clear();
    if (!starts_.empty()) {
        const auto open = b_.scratch_.begin() + static_cast<std::ptrdiff_t>(starts_.front());
        open_.assign(open, b_.scratch_.end());
        b_.scratch_.erase(open, b_.scratch_.end());
    }
    mark_ = b_.mark();
}

template<class I>
BasicBuilder<I>::AtRoot::~AtRoot() {
    if (!kept_) {
        b_.rollback(mark_);
    }
    assert(b_.region_starts_.empty());
    for (size_t& start : starts_) {
        start += b_.scratch_.size() - mark_.scratch;
    }
    b_.scratch_.insert(b_.scratch_.end(), open_.begin(), open_.end());
    b_.region_starts_ = std::move(starts_);
}

template<class I>
Index BasicBuilder<I>::constant(Ref value, SourceLoc loc) {
    return emit({ Tag::Constant, builder_detail::pay(&InstPayload::ref, value) }, loc);
}

template<class I>
Place BasicBuilder<I>::signal(Signal sig, SourceLoc loc) {
    return Place(emit({ Tag::Signal, builder_detail::pay(&InstPayload::signal, sig) }, loc));
}

template<class I>
Place BasicBuilder<I>::local(uint32_t index, Ref type, SourceLoc loc) {
    return Place(emit({ Tag::Local, InstPayload{ .local = { index, type } } }, loc));
}

template<class I>
Index BasicBuilder<I>::inst_path(SourceLoc loc) {
    return emit({ Tag::InstPath, builder_detail::no_payload() }, loc);
}

template<class I>
Index BasicBuilder<I>::event_new(SourceLoc loc) {
    return emit({ Tag::EventNew, builder_detail::no_payload() }, loc);
}

template<class I>
Index BasicBuilder<I>::event_trigger(Index handle, SourceLoc loc) {
    return emit({ Tag::EventTrigger, builder_detail::pay(&InstPayload::unary, handle) }, loc);
}

template<class I>
Index BasicBuilder<I>::event_triggered(Index handle, SourceLoc loc) {
    return emit({ Tag::EventTriggered, builder_detail::pay(&InstPayload::unary, handle) }, loc);
}

template<class I>
Index BasicBuilder<I>::handle_identity(Index handle, SourceLoc loc) {
    return emit({ Tag::HandleIdentity, builder_detail::pay(&InstPayload::unary, handle) }, loc);
}

template<class I>
Index BasicBuilder<I>::event_trigger_nb(Index handle, SourceLoc loc) {
    return emit({ Tag::EventTriggerNb, builder_detail::pay(&InstPayload::unary, handle) }, loc);
}

template<class I>
Index BasicBuilder<I>::event_trigger_nb_event(Index handle, Signal sig, uint32_t edge, uint32_t count, SourceLoc loc) {
    const ExtraIndex extra = add_extra(EventDetachInfo{ sig, edge, count });
    return emit({ Tag::EventTriggerNbEvent, InstPayload{ .op_extra = { handle, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::event_trigger_nb_delayed(Index handle, Index delay, SourceLoc loc) {
    return emit({ Tag::EventTriggerNbDelayed, InstPayload{ .binary = { delay, handle } } }, loc);
}

template<class I>
Index BasicBuilder<I>::unary(Tag tag, Index op, SourceLoc loc) {
    assert(tag != Tag::Load && "a load reads a Place");
    return emit({ tag, builder_detail::pay(&InstPayload::unary, op) }, loc);
}

template<class I>
Index BasicBuilder<I>::binary(Tag tag, Index l, Index r, SourceLoc loc) {
    return emit({ tag, InstPayload{ .binary = { l, r } } }, loc);
}

template<class I>
Index BasicBuilder<I>::load(Place place, SourceLoc loc) {
    return emit({ Tag::Load, builder_detail::pay(&InstPayload::unary, place.i_) }, loc);
}

template<class I>
Index BasicBuilder<I>::str_write(Tag tag, Place dst, Index value, SourceLoc loc) {
    assert((tag == Tag::StrItoa || tag == Tag::StrHextoa || tag == Tag::StrOctoa || tag == Tag::StrBintoa ||
            tag == Tag::StrRealtoa || tag == Tag::StrAppendByte) &&
           "not a string-writing tag");
    return emit({ tag, InstPayload{ .binary = { dst.i_, value } } }, loc);
}

template<class I>
Index BasicBuilder<I>::store_nb_delay(Place lvalue, Index value, Index delay, SourceLoc loc, bool last_use) {
    const ExtraIndex extra = add_extra(StoreNbDelayInfo{ {}, value, delay, last_use });

    return emit({ Tag::StoreNbDelay, InstPayload{ .op_extra = { lvalue.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::store_inertial_delay(Place lvalue, Index value, Index delay, SourceLoc loc) {
    const ExtraIndex extra = add_extra(StoreNbDelayInfo{ {}, value, delay });

    return emit({ Tag::StoreInertialDelay, InstPayload{ .op_extra = { lvalue.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::store_nb_event(Place                  lvalue,
                                      Index                  value,
                                      Index                  count,
                                      ExtraRun<IntraTrigger> trigs,
                                      SourceLoc              loc,
                                      bool                   last_use) {
    const ExtraIndex extra = add_extra(StoreNbEventInfo{ {}, value, count, trigs, last_use });

    return emit({ Tag::StoreNbEvent, InstPayload{ .op_extra = { lvalue.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::zext(Index op, Ref type, SourceLoc loc) {
    return emit({ Tag::ZExt, InstPayload{ .op_type = { op, type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::sext(Index op, Ref type, SourceLoc loc) {
    return emit({ Tag::SExt, InstPayload{ .op_type = { op, type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::trunc(Index op, Ref type, SourceLoc loc) {
    return emit({ Tag::Trunc, InstPayload{ .op_type = { op, type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::to_four(Index op, Ref type, SourceLoc loc) {
    return emit({ Tag::ToFour, InstPayload{ .op_type = { op, type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::to_two(Index op, Ref type, SourceLoc loc) {
    return emit({ Tag::ToTwo, InstPayload{ .op_type = { op, type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::convert(Index op, Ref type, bool sign_extend, SourceLoc loc) {
    const ValueType from = type_of(op);
    const ValueType to   = value_type_of(pool_, type);
    assert(!from.is_string && !from.is_real && !to.is_string && !to.is_real);
    Index    v     = op;
    uint32_t width = from.width;
    // x/z become 0 first, at the narrower of the two widths' cost: the value is the
    // must plane either way.
    if (from.four_state && !to.four_state) {
        const Ref two = pool_.int_type(width, false);
        v             = to_two(v, two, loc);
    }
    if (to.width > width) {
        const Ref wide = pool_.int_type(to.width, from.four_state && to.four_state);
        v              = sign_extend ? sext(v, wide, loc) : zext(v, wide, loc);
    } else if (to.width < width) {
        const Ref narrow = pool_.int_type(to.width, from.four_state && to.four_state);
        v                = trunc(v, narrow, loc);
    }
    if (!from.four_state && to.four_state) {
        v = to_four(v, type, loc);
    }

    return v;
}

template<class I>
Index BasicBuilder<I>::float_cvt(Tag tag, Index op, Ref type, SourceLoc loc) {
    return emit({ tag, InstPayload{ .op_type = { op, type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::real_math(RealMathOp op, std::span<const Index> args, SourceLoc loc) {
    if (args.size() == 2) {
        const ExtraIndex extra = add_extra(RealMathBinaryInfo{ args[1], static_cast<uint32_t>(op) });

        return emit({ Tag::RealMathBinary, InstPayload{ .op_extra = { args[0], extra } } }, loc);
    }
    return emit({ Tag::RealMathUnary, InstPayload{ .op_imm = { args[0], static_cast<uint32_t>(op) } } }, loc);
}

template<class I>
Index BasicBuilder<I>::repl(Index value, uint32_t count, SourceLoc loc) {
    return emit({ Tag::Repl, InstPayload{ .repl = { value, count } } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_reverse(Index op, uint32_t slice, SourceLoc loc) {
    return emit({ Tag::StreamReverse, InstPayload{ .op_imm = { op, slice } } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_begin(SourceLoc loc) {
    return emit({ Tag::StreamOp, InstPayload{ .imm = stream_step::begin } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_end(SourceLoc loc) {
    return emit({ Tag::StreamOp, InstPayload{ .imm = stream_step::end } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_join(SourceLoc loc) {
    return emit({ Tag::StreamOp, InstPayload{ .imm = stream_step::join } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_put(Index value, SourceLoc loc) {
    const ExtraIndex extra = add_extra(StreamInfo{ StreamInfo::Kind::Value, kNoIndex, kNoIndex, kNoIndex, 0 });
    return emit({ Tag::StreamPut, InstPayload{ .op_extra = { value, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_put_place(Place array, SourceLoc loc) {
    // The backend appends the whole variable, whatever the place selects of a packed one.
    [[maybe_unused]] const Tag tag = tags_[static_cast<uint32_t>(array.i_)];
    assert(tag != Tag::PartSelect && tag != Tag::BitSelect && tag != Tag::DynPartSelect);
    const ExtraIndex extra = add_extra(StreamInfo{ StreamInfo::Kind::Whole, kNoIndex, kNoIndex, kNoIndex, 0 });
    return emit({ Tag::StreamPut, InstPayload{ .op_extra = { array.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_put_run(Place array, Index first, Index count, SourceLoc loc) {
    const ExtraIndex extra = add_extra(StreamInfo{ StreamInfo::Kind::Run, kNoIndex, first, count, 0 });
    return emit({ Tag::StreamPut, InstPayload{ .op_extra = { array.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_fill(Place array, Index pos, bool two_state, SourceLoc loc) {
    const ExtraIndex extra = add_extra(StreamInfo{ StreamInfo::Kind::Whole, pos, kNoIndex, kNoIndex, two_state });
    return emit({ Tag::StreamFill, InstPayload{ .op_extra = { array.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_fill_run(Place     array,
                                       Index     pos,
                                       Index     first,
                                       Index     count,
                                       bool      two_state,
                                       SourceLoc loc) {
    const ExtraIndex extra = add_extra(StreamInfo{ StreamInfo::Kind::Run, pos, first, count, two_state });
    return emit({ Tag::StreamFill, InstPayload{ .op_extra = { array.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_fill_string(Place string, Index pos, Index count, SourceLoc loc) {
    const ExtraIndex extra = add_extra(StreamInfo{ StreamInfo::Kind::String, pos, kNoIndex, count, 1 });
    return emit({ Tag::StreamFill, InstPayload{ .op_extra = { string.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_reorder(uint32_t slice, SourceLoc loc) {
    assert(slice > 0);
    return emit({ Tag::StreamOp,
                  InstPayload{ .imm = stream_step::reorder |
                                      (std::min(slice, stream_step::max_value) << stream_step::kind_bits) } },
                loc);
}

template<class I>
Index BasicBuilder<I>::stream_undo(Index length, uint32_t slice, SourceLoc loc) {
    return emit({ Tag::StreamUndo, InstPayload{ .op_imm = { length, slice } } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_length(SourceLoc loc) {
    return emit({ Tag::StreamLength, InstPayload{ .none = 0 } }, loc);
}

template<class I>
Index BasicBuilder<I>::stream_get(Index pos, Ref type, SourceLoc loc) {
    return emit({ Tag::StreamGet, InstPayload{ .op_type = { pos, type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::net_pull(Index op, uint32_t pull, SourceLoc loc) {
    return emit({ Tag::NetPull, InstPayload{ .op_imm = { op, pull } } }, loc);
}

template<class I>
Index BasicBuilder<I>::net_res(Tag tag, std::span<const Index> drivers, SourceLoc loc) {
    assert((tag == Tag::WireRes || tag == Tag::WandRes || tag == Tag::WorRes) &&
           "net_res takes a strengthless resolution tag");
    assert(!drivers.empty() && "a resolution has at least one driver");
    const auto       slice = add_slice(drivers);
    const ExtraIndex extra = add_extra(slice);

    return emit({ tag, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::strength_res(std::span<const Index> slots, std::span<const uint16_t> strengths, SourceLoc loc) {
    std::vector<uint32_t> packed(strengths.begin(), strengths.end());
    const StrengthResInfo info{ .values = add_slice(slots), .strengths = add_u32_slice(packed) };
    const ExtraIndex      extra = add_extra(info);

    return emit({ Tag::StrengthRes, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::select(Index cond, Index a, Index b, SourceLoc loc) {
    const ExtraIndex extra = add_extra(Select{ a, b });

    return emit({ Tag::Select, InstPayload{ .op_extra = { cond, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::concat(std::span<const Index> parts, SourceLoc loc) {
    const auto       slice = add_slice(parts);
    const ExtraIndex extra = add_extra(slice);

    return emit({ Tag::Concat, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::find_place(Place p, Place in, bool elements, SourceLoc loc) {
    const ExtraIndex extra = add_extra(FindPlaceInfo{ .in = in.i_, .elements = elements ? 1U : 0U });
    return emit({ Tag::FindPlace, InstPayload{ .op_extra = { .op = p.i_, .extra = extra } } }, loc);
}

template<class I>
std::optional<Place> BasicBuilder<I>::selected_from(Place p) const {
    const Index base = tag(p.i_) == Tag::AssocSelect ? payload(p.i_).op_extra.op : select_base(*this, p.i_);
    return base == kNoIndex ? std::nullopt : std::optional(Place(base));
}

template<class I>
Place BasicBuilder<I>::select_again(Place p, Place base, SourceLoc loc) {
    assert(selected_from(p) && "a variable selects nothing");
    InstPayload select = payload(p.i_);
    const Tag   which  = tag(p.i_);
    if (which == Tag::BitSelect) {
        select.binary.l = base.i_;
    } else {
        select.op_extra.op = base.i_;
    }
    return Place(emit({ which, select }, loc));
}

template<class I>
Place BasicBuilder<I>::part_select(Place base, uint32_t msb, uint32_t lsb, SourceLoc loc) {
    const ExtraIndex extra = add_extra(PartSelect{ msb, lsb });

    return Place(emit({ Tag::PartSelect, InstPayload{ .op_extra = { base.i_, extra } } }, loc));
}

template<class I>
Place BasicBuilder<I>::dyn_part_select(Place base, Index offset, uint32_t width, SourceLoc loc) {
    const ExtraIndex extra = add_extra(DynPartSelect{ offset, width });

    return Place(emit({ Tag::DynPartSelect, InstPayload{ .op_extra = { base.i_, extra } } }, loc));
}

template<class I>
Place BasicBuilder<I>::elem_select(Place base, Index index, Ref array_type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(ElemSelect{ index, array_type });

    return Place(emit({ Tag::ElemSelect, InstPayload{ .op_extra = { base.i_, extra } } }, loc));
}

template<class I>
Place BasicBuilder<I>::bit_select(Place base, Index bit, SourceLoc loc) {
    return Place(binary(Tag::BitSelect, base.i_, bit, loc));
}

template<class I>
Place BasicBuilder<I>::arr_slice(Place base, Ref slice_type, uint32_t first_pos, SourceLoc loc) {
    const ExtraIndex extra = add_extra(ArrSlice{ slice_type, first_pos });

    return Place(emit({ Tag::ArrSlice, InstPayload{ .op_extra = { base.i_, extra } } }, loc));
}

template<class I>
Place BasicBuilder<I>::member_select(Place base, uint32_t field_index, Ref struct_type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(MemberSelect{ field_index, struct_type });

    return Place(emit({ Tag::MemberSelect, InstPayload{ .op_extra = { base.i_, extra } } }, loc));
}

template<class I>
Index BasicBuilder<I>::iface_ref(uint32_t scope, SourceLoc loc) {
    const ExtraIndex extra = add_extra(IfaceInst{ IfaceScopeId{ scope } });

    return emit({ Tag::IfaceRef, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Place BasicBuilder<I>::iface_signal(Index handle, Signal rep, uint32_t slot, SourceLoc loc) {
    const ExtraIndex extra = add_extra(IfaceMember{ { rep }, slot });

    return Place(emit({ Tag::IfaceSignal, InstPayload{ .op_extra = { handle, extra } } }, loc));
}

template<class I>
Index BasicBuilder<I>::class_new(Ref class_type, SourceLoc loc) {
    return emit({ Tag::ClassNew, builder_detail::pay(&InstPayload::ref, class_type) }, loc);
}

template<class I>
Index BasicBuilder<I>::class_new_bare(Ref class_type, SourceLoc loc) {
    return emit({ Tag::ClassNewBare, builder_detail::pay(&InstPayload::ref, class_type) }, loc);
}

template<class I>
void BasicBuilder<I>::class_reset(Place body, uint32_t first, uint32_t count, SourceLoc loc) {
    const ExtraIndex extra = add_extra(ClassResetInfo{ first, count });
    emit({ Tag::ClassReset, InstPayload{ .op_extra = { body.i_, extra } } }, loc);
}

template<class I>
Place BasicBuilder<I>::handle_deref(Index handle, Ref class_type, SourceLoc loc) {
    return Place(emit({ Tag::HandleDeref, InstPayload{ .op_type = { handle, class_type } } }, loc));
}

template<class I>
Index BasicBuilder<I>::class_is_a(Index handle, Ref class_type, SourceLoc loc) {
    return emit({ Tag::ClassIsA, InstPayload{ .op_type = { handle, class_type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::class_implements(Index handle, Ref iface_type, SourceLoc loc) {
    return emit({ Tag::ClassImplements, InstPayload{ .op_type = { handle, iface_type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::agg_copy(Place dst, Place src, Ref type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(AggCopyInfo{ src.i_, type });

    return emit({ Tag::AggCopy, InstPayload{ .op_extra = { dst.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::agg_eq(Place lhs, Place rhs, Ref type, AggEqMode mode, SourceLoc loc) {
    const ExtraIndex extra = add_extra(AggEqInfo{ rhs.i_, type, mode });

    return emit({ Tag::AggEq, InstPayload{ .op_extra = { lhs.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::dyn_array_new(Place arr, Index size, std::optional<Place> init, Ref array_type, SourceLoc loc) {
    if (init) {
        const ExtraIndex extra = add_extra(DynArrayNewInitInfo{ size, init->i_, array_type });

        return emit({ Tag::DynArrayNewInit, InstPayload{ .op_extra = { arr.i_, extra } } }, loc);
    }
    const ExtraIndex extra = add_extra(DynArrayNewInfo{ size, array_type });

    return emit({ Tag::DynArrayNew, InstPayload{ .op_extra = { arr.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::queue_push(Place q, Operand elem, bool front, Ref queue_type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(QueueArg{ place_as_value(elem), queue_type });

    return emit({ front ? Tag::QueuePushFront : Tag::QueuePushBack, InstPayload{ .op_extra = { q.i_, extra } } }, loc);
}

template<class I>
Operand BasicBuilder<I>::queue_pop(Place q, bool front, Ref queue_type, SourceLoc loc) {
    const Index i =
      emit({ front ? Tag::QueuePopFront : Tag::QueuePopBack, InstPayload{ .op_type = { q.i_, queue_type } } }, loc);

    return result(i, types::type_of(pool_, queue_type).element);
}

template<class I>
Index BasicBuilder<I>::queue_insert(Place q, Index idx, Operand elem, Ref queue_type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(QueueInsertInfo{ idx, place_as_value(elem), queue_type });

    return emit({ Tag::QueueInsert, InstPayload{ .op_extra = { q.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::queue_delete(Place q, Index idx, Ref queue_type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(QueueArg{ idx, queue_type });

    return emit({ Tag::QueueDeleteIdx, InstPayload{ .op_extra = { q.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::handle_copy_nb(Place dst, Place src, SourceLoc loc, bool last_use) {
    const ExtraIndex extra = add_extra(HandleCopyNbInfo{ src.i_, last_use });

    return emit({ Tag::HandleCopyNb, InstPayload{ .op_extra = { dst.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::queue_append_range(Place dst, Place src, Index lo, Index hi, Ref queue_type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(QueueSliceInfo{ src.i_, lo, hi, queue_type });

    return emit({ Tag::QueueAppendRange, InstPayload{ .op_extra = { dst.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::container_size(Place box, SourceLoc loc) {
    return emit({ Tag::ContainerSize, builder_detail::pay(&InstPayload::unary, box.i_) }, loc);
}

template<class I>
Index BasicBuilder<I>::container_delete(Place box, SourceLoc loc) {
    return emit({ Tag::ContainerDelete, builder_detail::pay(&InstPayload::unary, box.i_) }, loc);
}

template<class I>
Index BasicBuilder<I>::container_copy(Place dst, Place src, SourceLoc loc) {
    return emit({ Tag::ContainerCopy, InstPayload{ .binary = { dst.i_, src.i_ } } }, loc);
}

template<class I>
Index BasicBuilder<I>::container_move(Place dst, Place src, SourceLoc loc) {
    return emit({ Tag::ContainerMove, InstPayload{ .binary = { dst.i_, src.i_ } } }, loc);
}

template<class I>
Index BasicBuilder<I>::container_reverse(Place box, SourceLoc loc) {
    return emit({ Tag::ContainerReverse, builder_detail::pay(&InstPayload::unary, box.i_) }, loc);
}

template<class I>
Index BasicBuilder<I>::container_shuffle(Place box, SourceLoc loc) {
    return emit({ Tag::ContainerShuffle, builder_detail::pay(&InstPayload::unary, box.i_) }, loc);
}

template<class I>
Index BasicBuilder<I>::container_sort(Place handle, std::optional<Place> keys, bool descending, SourceLoc loc) {
    const ExtraIndex extra = add_extra(SortInfo{ keys ? keys->i_ : kNoIndex, descending ? 1u : 0u });
    return emit({ Tag::ContainerSort, InstPayload{ .op_extra = { handle.i_, extra } } }, loc);
}

template<class I>
Place BasicBuilder<I>::assoc_select(Place a, Operand key, Ref assoc_type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(AssocArg{ place_as_value(key), assoc_type });

    return Place(emit({ Tag::AssocSelect, InstPayload{ .op_extra = { a.i_, extra } } }, loc));
}

template<class I>
Index BasicBuilder<I>::assoc_exists(Place a, Operand key, Ref assoc_type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(AssocArg{ place_as_value(key), assoc_type });

    return emit({ Tag::AssocExists, InstPayload{ .op_extra = { a.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::assoc_delete(Place a, Operand key, Ref assoc_type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(AssocArg{ place_as_value(key), assoc_type });

    return emit({ Tag::AssocDeleteKey, InstPayload{ .op_extra = { a.i_, extra } } }, loc);
}

template<class I>
Place BasicBuilder<I>::assoc_default(Place a, Ref assoc_type, SourceLoc loc) {
    return Place(emit({ Tag::AssocDefault, InstPayload{ .op_type = { a.i_, assoc_type } } }, loc));
}

template<class I>
Index BasicBuilder<I>::container_reset(Place box, SourceLoc loc) {
    return emit({ Tag::ContainerReset, builder_detail::pay(&InstPayload::unary, box.i_) }, loc);
}

template<class I>
Index BasicBuilder<I>::assoc_traverse(Place a, Place key, AssocStep which, Ref assoc_type, SourceLoc loc) {
    Tag tag = Tag::AssocFirst;
    switch (which) {
        case AssocStep::First:
            tag = Tag::AssocFirst;
            break;
        case AssocStep::Last:
            tag = Tag::AssocLast;
            break;
        case AssocStep::Next:
            tag = Tag::AssocNext;
            break;
        case AssocStep::Prev:
            tag = Tag::AssocPrev;
            break;
    }
    const ExtraIndex extra = add_extra(AssocArg{ key.i_, assoc_type });

    return emit({ tag, InstPayload{ .op_extra = { a.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::cond(Index      condition,
                            ExtraSlice then_region,
                            ExtraSlice else_region,
                            SourceLoc  loc,
                            bool       unlikely) {
    const ExtraIndex extra = add_extra(Regions{ then_region, else_region, unlikely ? 1u : 0u });

    return emit({ Tag::Cond, InstPayload{ .op_extra = { condition, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::switch_(Index                           selector,
                               std::span<const SwitchArmBuild> arms,
                               ExtraSlice                      default_region,
                               uint32_t                        sel_width,
                               uint32_t                        sel_four,
                               uint32_t                        pragmas,
                               SourceLoc                       loc) {
    // Lay the arm records after their keys so every ExtraSlice is an absolute
    // offset: each arm's keys (u64 -> two words) first, then the SwitchArm
    // records contiguously, then the SwitchInfo referencing the record run.
    std::vector<SwitchArm> records;
    records.reserve(arms.size());
    for (const SwitchArmBuild& arm : arms) {
        const auto keys_start = static_cast<ExtraIndex>(extra_.size());
        for (uint64_t k : arm.keys) {
            extra_.push_back(static_cast<uint32_t>(k));
            extra_.push_back(static_cast<uint32_t>(k >> 32));
        }
        const auto keys_end = static_cast<ExtraIndex>(extra_.size());
        records.push_back(SwitchArm{ { { keys_start, keys_end } }, arm.body });
    }

    const auto arms_start = static_cast<ExtraIndex>(extra_.size());
    for (const SwitchArm& rec : records) {
        add_extra(rec);
    }
    const auto arms_end = static_cast<ExtraIndex>(extra_.size());

    const ExtraIndex extra =
      add_extra(SwitchInfo{ { { arms_start, arms_end } }, default_region, sel_width, sel_four, pragmas });

    return emit({ Tag::Switch, InstPayload{ .op_extra = { selector, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::select_lazy(Index      pred,
                                   ExtraSlice then_region,
                                   Index      then_val,
                                   ExtraSlice else_region,
                                   Index      else_val,
                                   SourceLoc  loc) {
    const ExtraIndex extra = add_extra(SelectLazy{ then_region, { then_val }, else_region, { else_val } });

    return emit({ Tag::SelectLazy, InstPayload{ .op_extra = { pred, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::loop(ExtraSlice cond_region,
                            Index      pred,
                            ExtraSlice body_region,
                            ExtraSlice step_region,
                            bool       bottom_test,
                            SourceLoc  loc) {
    const ExtraIndex extra =
      add_extra(LoopInfo{ cond_region, { pred }, body_region, step_region, bottom_test ? 1u : 0u });

    return emit({ Tag::Loop, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::break_(SourceLoc loc) {
    return emit({ Tag::Break, builder_detail::pay(&InstPayload::none, 0u) }, loc);
}

template<class I>
Index BasicBuilder<I>::ret_void(SourceLoc loc) {
    return emit({ Tag::RetVoid, builder_detail::pay(&InstPayload::none, 0u) }, loc);
}

template<class I>
Index BasicBuilder<I>::continue_(SourceLoc loc) {
    return emit({ Tag::Continue, builder_detail::pay(&InstPayload::none, 0u) }, loc);
}

template<class I>
Index BasicBuilder<I>::attempt(ExtraSlice body_region, SourceLoc loc) {
    const ExtraIndex extra = add_extra(AttemptInfo{ body_region });

    return emit({ Tag::Attempt, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::named_block(ExtraSlice body_region, uint32_t label, bool remote, SourceLoc loc) {
    const ExtraIndex extra = add_extra(BlockInfo{ body_region, DisableTarget{ label }, remote ? 1u : 0u });

    return emit({ Tag::NamedBlock, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::disable(uint32_t label, SourceLoc loc) {
    return emit({ Tag::Disable, builder_detail::pay(&InstPayload::label, DisableTarget{ label }) }, loc);
}

template<class I>
Index BasicBuilder<I>::disable_remote(uint32_t target, SourceLoc loc) {
    return emit({ Tag::DisableRemote, builder_detail::pay(&InstPayload::label, DisableTarget{ target }) }, loc);
}

template<class I>
Index BasicBuilder<I>::defer_flush(uint32_t target, SourceLoc loc) {
    return emit({ Tag::DeferFlush, builder_detail::pay(&InstPayload::label, DisableTarget{ target }) }, loc);
}

template<class I>
Index BasicBuilder<I>::disable_abort(SourceLoc loc) {
    return emit({ Tag::DisableAbort, builder_detail::pay(&InstPayload::none, 0u) }, loc);
}

template<class I>
Index BasicBuilder<I>::program_exit(SourceLoc loc) {
    return emit({ Tag::ProgramExit, builder_detail::pay(&InstPayload::none, 0u) }, loc);
}

template<class I>
Index BasicBuilder<I>::str_putc(Place str, Index index, Index ch, SourceLoc loc) {
    const ExtraIndex extra = add_extra(StrPutcInfo{ index, ch });

    return emit({ Tag::StrPutc, InstPayload{ .op_extra = { str.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::str_substr(Index str, Index i, Index j, SourceLoc loc) {
    const ExtraIndex extra = add_extra(StrSubstrInfo{ i, j });

    return emit({ Tag::StrSubstr, InstPayload{ .op_extra = { str, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::str_to_packed(Index str, Ref type, SourceLoc loc) {
    return emit({ Tag::StrToPacked, InstPayload{ .op_type = { str, type } } }, loc);
}

template<class I>
Index BasicBuilder<I>::tagged_check(Index                             tag,
                                    uint32_t                          expected,
                                    bool                              is_write,
                                    std::string_view                  member,
                                    std::span<const std::string_view> names,
                                    SourceLoc                         loc) {
    // Pack every name's bytes first, then the
    // fixed-size records, so the records form one contiguous ExtraSlice.
    const ExtraIndex member_at = add_bytes(member);

    std::vector<std::pair<ExtraIndex, uint32_t>> packed;
    packed.reserve(names.size());
    for (const std::string_view n : names) {
        packed.emplace_back(add_bytes(n), static_cast<uint32_t>(n.size()));
    }

    const auto start = static_cast<ExtraIndex>(extra_.size());
    for (const auto& [at, len] : packed) {
        add_extra(TaggedNameEntry{ at, len });
    }
    const auto end = static_cast<ExtraIndex>(extra_.size());

    const ExtraIndex extra = add_extra(TaggedCheckInfo{
      expected, is_write ? 1u : 0u, member_at, static_cast<uint32_t>(member.size()), { { start, end } } });

    return emit({ Tag::TaggedCheck, InstPayload{ .op_extra = { tag, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::format_p(const Operand&   value,
                                Ref              type,
                                std::string_view desc,
                                FormatPMode      mode,
                                SourceLoc        loc) {
    const ExtraIndex at    = add_bytes(desc);
    const ExtraIndex extra = add_extra(FormatPInfo{ type, at, static_cast<uint32_t>(desc.size()), mode });
    return emit({ Tag::FormatP, InstPayload{ .op_extra = { place_as_value(value), extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::count_bits(Index op, uint32_t mask, SourceLoc loc) {
    const ExtraIndex extra = add_extra(CountBitsInfo{ mask });

    return emit({ Tag::CountBits, InstPayload{ .op_extra = { op, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::inside_set(Index                  sel,
                                  std::span<const Index> values,
                                  std::span<const Index> ranges,
                                  bool                   ranges_signed,
                                  SourceLoc              loc) {
    const auto       vals  = add_slice(values);
    const auto       rngs  = add_slice(ranges);
    const ExtraIndex extra = add_extra(InsideSetInfo{ vals, rngs, ranges_signed ? 1u : 0u });

    return emit({ Tag::InsideSet, InstPayload{ .op_extra = { sel, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::pow(Index base, Index exp, bool base_signed, bool exp_signed, SourceLoc loc) {
    const ExtraIndex extra = add_extra(PowInfo{ exp, base_signed ? 1u : 0u, exp_signed ? 1u : 0u });

    return emit({ Tag::Pow, InstPayload{ .op_extra = { base, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::wait(std::span<const WaitEdge> events, SourceLoc loc) {
    // Pack the WaitEdge records back-to-back, then a WaitInfo pointing at the run.
    const auto start = static_cast<uint32_t>(extra_.size());
    for (const WaitEdge& e : events) {
        constexpr size_t n     = sizeof(WaitEdge) / sizeof(uint32_t);
        const auto       words = std::bit_cast<std::array<uint32_t, n>>(e);
        extra_.insert(extra_.end(), words.begin(), words.end());
    }
    const auto       end  = static_cast<uint32_t>(extra_.size());
    const ExtraIndex info = add_extra(WaitInfo{ { { static_cast<ExtraIndex>(start), static_cast<ExtraIndex>(end) } } });

    return emit({ Tag::Wait, builder_detail::pay(&InstPayload::extra, info) }, loc);
}

template<class I>
Index BasicBuilder<I>::ret(Operand value, SourceLoc loc) {
    return emit({ Tag::Ret, builder_detail::pay(&InstPayload::unary, place_as_value(value)) }, loc);
}

template<class I>
Operand BasicBuilder<I>::call(FunctionId func, std::span<const Operand> args, SourceLoc loc) {
    const auto       slice = add_slice(args);
    const ExtraIndex extra = add_extra(CallInfo{ func, slice });
    const Index      i     = emit({ Tag::Call, builder_detail::pay(&InstPayload::extra, extra) }, loc);

    return result(i, mod_.function(func).return_type);
}

template<class I>
Operand BasicBuilder<I>::call_virtual(FunctionId               func,
                                      uint32_t                 slot,
                                      Ref                      class_ref,
                                      std::span<const Operand> args,
                                      SourceLoc                loc,
                                      uint32_t                 iface_index) {
    const auto       slice = add_slice(args);
    const ExtraIndex extra = add_extra(VirtualCallInfo{ func, slot, iface_index, class_ref, slice });
    const Index      i     = emit({ Tag::CallVirtual, builder_detail::pay(&InstPayload::extra, extra) }, loc);

    return result(i, mod_.function(func).return_type);
}

template<class I>
Index BasicBuilder<I>::task_call(FunctionId func, std::span<const Operand> args, SourceLoc loc) {
    const auto       slice = add_slice(args);
    const ExtraIndex extra = add_extra(TaskCallInfo{ func, slice });

    return emit({ Tag::TaskCall, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::task_call_virtual(FunctionId               func,
                                         uint32_t                 slot,
                                         Ref                      class_ref,
                                         std::span<const Operand> args,
                                         SourceLoc                loc,
                                         uint32_t                 iface_index) {
    const auto       slice = add_slice(args);
    const ExtraIndex extra = add_extra(VirtualCallInfo{ func, slot, iface_index, class_ref, slice });

    return emit({ Tag::TaskCallVirtual, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::fork(std::span<const FunctionId> children,
                            std::span<const Index>      captures,
                            ForkKind                    kind,
                            SourceLoc                   loc) {
    // FunctionId is a u32 enum; store the child ids in the extra arena as raw u32s
    // (the same encoding add_slice uses for Index operands).
    const auto start = static_cast<ExtraIndex>(extra_.size());
    for (const FunctionId c : children) {
        extra_.push_back(static_cast<uint32_t>(c));
    }
    const ExtraRun<FunctionId> slice{ { start, static_cast<ExtraIndex>(extra_.size()) } };
    // Appended after the children, so the two runs never overlap.
    const auto       args  = add_slice(captures);
    const ExtraIndex extra = add_extra(ForkInfo{ slice, args, kind });

    return emit({ Tag::Fork, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::proc_query(ProcOp op, std::span<const Index> args, Ref type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(ProcCtlInfo{ add_slice(args), type, op });
    return emit({ Tag::ProcQuery, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::proc_ctl(ProcOp op, std::span<const Index> args, SourceLoc loc) {
    const ExtraIndex extra = add_extra(ProcCtlInfo{ add_slice(args), Ref::Invalid, op });
    return emit({ Tag::ProcCtl, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::proc_wait(ProcOp op, std::span<const Index> args, SourceLoc loc) {
    const ExtraIndex extra = add_extra(ProcCtlInfo{ add_slice(args), Ref::Invalid, op });
    return emit({ Tag::ProcWait, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

// An op that reaches its covergroup type through the instance handle names no type
// index, so none is recorded: a design-wide index in the body would make the body
// differ from the same body in the next instance of its module.
template<class I>
Index BasicBuilder<I>::cover_query(CoverOp                op,
                                   std::span<const Index> args,
                                   Ref                    type,
                                   uint32_t               type_idx,
                                   uint32_t               point,
                                   SourceLoc              loc,
                                   std::string_view       text) {
    const ExtraIndex text_at = text.empty() ? ExtraIndex{} : add_bytes(text);
    const ExtraIndex extra   = add_extra(CoverInfo{ add_slice(args),
                                                    type,
                                                    cover_op_names_type(op) ? CoverTypeId{ type_idx } : kNoCoverType,
                                                    point,
                                                    op,
                                                    text_at,
                                                    static_cast<uint32_t>(text.size()) });
    return emit({ Tag::CoverQuery, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::cover_ctl(CoverOp                op,
                                 std::span<const Index> args,
                                 uint32_t               type_idx,
                                 uint32_t               point,
                                 SourceLoc              loc) {
    const ExtraIndex extra = add_extra(CoverInfo{
      add_slice(args), Ref::Invalid, cover_op_names_type(op) ? CoverTypeId{ type_idx } : kNoCoverType, point, op });
    return emit({ Tag::CoverCtl, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::sync_wait(uint32_t site, std::span<const Place> args, SourceLoc loc) {
    const ExtraIndex extra = add_extra(SyncInfo{ add_slice(args), site, SyncOp::Park });
    return emit({ Tag::SyncWait, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::sync_ctl(SyncOp op, uint32_t site, std::span<const Place> args, SourceLoc loc) {
    const ExtraIndex extra = add_extra(SyncInfo{ add_slice(args), site, op });
    return emit({ Tag::SyncCtl, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::display(std::string_view fmt, bool newline, std::span<const FmtArg> args, SourceLoc loc) {
    // $display / $write: no descriptor operand; the backend targets standard output.
    return emit({ Tag::Display, builder_detail::pay(&InstPayload::extra, display_info(fmt, newline, args)) }, loc);
}

template<class I>
Index BasicBuilder<I>::fdisplay(Index                   fd,
                                std::string_view        fmt,
                                bool                    newline,
                                std::span<const FmtArg> args,
                                SourceLoc               loc) {
    // $fdisplay / $fwrite: `fd` selects the destination descriptor.
    return emit({ Tag::FDisplay, InstPayload{ .op_extra = { fd, display_info(fmt, newline, args) } } }, loc);
}

template<class I>
Index BasicBuilder<I>::strobe_pend(FunctionId func, SourceLoc loc) {
    return emit({ Tag::StrobePend, builder_detail::pay(&InstPayload::extra, add_extra(StrobePendInfo{ func })) }, loc);
}

template<class I>
Index BasicBuilder<I>::reactive_pend(FunctionId func, SourceLoc loc) {
    return emit({ Tag::ReactivePend, builder_detail::pay(&InstPayload::extra, add_extra(StrobePendInfo{ func })) },
                loc);
}

template<class I>
Index BasicBuilder<I>::expect_wait(uint32_t monitor, SourceLoc loc) {
    return emit(
      { Tag::ExpectWait, builder_detail::pay(&InstPayload::extra, add_extra(ExpectInfo{ MonitorId{ monitor } })) },
      loc);
}

template<class I>
Index BasicBuilder<I>::expect_waiting(uint32_t monitor, SourceLoc loc) {
    return emit(
      { Tag::ExpectWaiting, builder_detail::pay(&InstPayload::extra, add_extra(ExpectInfo{ MonitorId{ monitor } })) },
      loc);
}

template<class I>
Index BasicBuilder<I>::expect_wake(Index resolved, uint32_t monitor, SourceLoc loc) {
    return emit({ Tag::ExpectWake, InstPayload{ .op_monitor = { resolved, MonitorId{ monitor } } } }, loc);
}

template<class I>
Index BasicBuilder<I>::monitor_set(FunctionId func, SourceLoc loc) {
    return emit({ Tag::MonitorSet, builder_detail::pay(&InstPayload::extra, add_extra(StrobePendInfo{ func })) }, loc);
}

template<class I>
Index BasicBuilder<I>::monitor_emit(Index fd, std::string_view fmt, std::span<const FmtArg> args, SourceLoc loc) {
    return emit({ Tag::MonitorEmit, InstPayload{ .op_extra = { fd, display_info(fmt, /*newline=*/true, args) } } },
                loc);
}

template<class I>
Index BasicBuilder<I>::monitor_enable(bool on, SourceLoc loc) {
    return emit({ on ? Tag::MonitorOn : Tag::MonitorOff, builder_detail::no_payload() }, loc);
}

template<class I>
ExtraRun<Index> BasicBuilder<I>::add_fmt_args(std::span<const FmtArg> args, ExtraRun<uint32_t>& signs) {
    std::vector<Index>    values;
    std::vector<uint32_t> flags;
    values.reserve(args.size());
    flags.reserve(args.size());
    for (const FmtArg& a : args) {
        values.push_back(a.value);
        flags.push_back((a.is_signed ? 1u : 0u) | (a.unwatched ? 2u : 0u));
    }
    signs = add_u32_slice(flags);

    return add_slice(std::span<const Index>(values));
}

template<class I>
ExtraIndex BasicBuilder<I>::display_info(std::string_view fmt, bool newline, std::span<const FmtArg> args) {
    // Order in the extra buffer: format bytes, then the arg-index slice and its
    // flags, then the DisplayInfo record pointing at all three.
    const ExtraIndex   fmt_at = add_bytes(fmt);
    ExtraRun<uint32_t> signs;
    const auto         slice = add_fmt_args(args, signs);

    return add_extra(DisplayInfo{ fmt_at, static_cast<uint32_t>(fmt.size()), newline ? 1u : 0u, slice, signs });
}

template<class I>
Index BasicBuilder<I>::fopen_fd(Index name, Index mode, SourceLoc loc) {
    return emit({ Tag::FopenFd, InstPayload{ .binary = { name, mode } } }, loc);
}

template<class I>
Index BasicBuilder<I>::fopen_mcd(Index name, SourceLoc loc) {
    return emit({ Tag::FopenMcd, builder_detail::pay(&InstPayload::unary, name) }, loc);
}

template<class I>
Index BasicBuilder<I>::fclose(Index handle, SourceLoc loc) {
    return emit({ Tag::Fclose, builder_detail::pay(&InstPayload::unary, handle) }, loc);
}

template<class I>
Index BasicBuilder<I>::fseek(Index fd, Index offset, Index operation, SourceLoc loc) {
    const ExtraIndex extra = add_extra(FseekInfo{ offset, operation });

    return emit({ Tag::Fseek, InstPayload{ .op_extra = { fd, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::fgets(Place dst, Index fd, uint32_t limit, SourceLoc loc) {
    const ExtraIndex extra = add_extra(FgetsInfo{ fd, limit });
    return emit({ Tag::Fgets, InstPayload{ .op_extra = { dst.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::sformat(Place dst, std::string_view fmt, std::span<const FmtArg> args, SourceLoc loc) {
    // Order in the extra buffer: format bytes, then the arg-index slice and its
    // flags, then the SformatInfo record pointing at all three.
    const ExtraIndex   fmt_at = add_bytes(fmt);
    ExtraRun<uint32_t> signs;
    const auto         slice = add_fmt_args(args, signs);
    const ExtraIndex   extra = add_extra(
      SformatInfo{ dst.i_, fmt_at, static_cast<uint32_t>(fmt.size()), slice, signs, kNoFormatValue, TickScale::of(1) });

    return emit({ Tag::Sformat, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::sformatf(std::string_view fmt, std::span<const FmtArg> args, SourceLoc loc) {
    const ExtraIndex   fmt_at = add_bytes(fmt);
    ExtraRun<uint32_t> signs;
    const auto         slice = add_fmt_args(args, signs);
    const ExtraIndex   extra = add_extra(
      SformatfInfo{ fmt_at, static_cast<uint32_t>(fmt.size()), slice, signs, kNoFormatValue, TickScale::of(1) });

    return emit({ Tag::Sformatf, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::sformat_dyn(Place                   dst,
                                   Index                   fmt_value,
                                   std::span<const FmtArg> args,
                                   uint64_t                tick_scale,
                                   SourceLoc               loc) {
    // No format bytes to add: `fmt` / `fmt_len` name an empty run, and fmt_value
    // carries the format instead.
    ExtraRun<uint32_t> signs;
    const auto         slice = add_fmt_args(args, signs);
    const ExtraIndex   extra =
      add_extra(SformatInfo{ dst.i_, ExtraIndex{ 0 }, 0, slice, signs, fmt_value, TickScale::of(tick_scale) });

    return emit({ Tag::Sformat, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::sformatf_dyn(Index fmt_value, std::span<const FmtArg> args, uint64_t tick_scale, SourceLoc loc) {
    ExtraRun<uint32_t> signs;
    const auto         slice = add_fmt_args(args, signs);
    const ExtraIndex   extra =
      add_extra(SformatfInfo{ ExtraIndex{ 0 }, 0, slice, signs, fmt_value, TickScale::of(tick_scale) });

    return emit({ Tag::Sformatf, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::ferror(Place dst, Index fd, SourceLoc loc) {
    return emit({ Tag::Ferror, InstPayload{ .binary = { dst.i_, fd } } }, loc);
}

template<class I>
Index BasicBuilder<I>::system(Index cmd, uint32_t has_arg, SourceLoc loc) {
    return emit({ Tag::System, InstPayload{ .op_imm = { cmd, has_arg } } }, loc);
}

template<class I>
Index BasicBuilder<I>::fread_word(Place dst, Index fd, SourceLoc loc) {
    return emit({ Tag::FreadWord, InstPayload{ .binary = { dst.i_, fd } } }, loc);
}

template<class I>
Index BasicBuilder<I>::fread_mem(Index fd, Place target, FreadMemInfo info, SourceLoc loc) {
    info.target            = target.i_;
    const ExtraIndex extra = add_extra(info);

    return emit({ Tag::FreadMem, InstPayload{ .op_extra = { fd, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::scanf(Index                  source,
                             bool                   is_string,
                             std::string_view       fmt,
                             std::span<const Place> args,
                             SourceLoc              loc) {
    // Order in the extra buffer: format bytes, then the output-lvalue slice, then the
    // ScanfInfo record pointing at both.
    const ExtraIndex fmt_at = add_bytes(fmt);
    const auto       slice  = add_slice(args);
    const ExtraIndex extra  = add_extra(ScanfInfo{ fmt_at, static_cast<uint32_t>(fmt.size()), source, slice });

    return emit({ is_string ? Tag::Sscanf : Tag::Fscanf, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::finish(std::string_view banner, uint32_t arg, SourceLoc loc, bool stop) {
    const ExtraIndex banner_at = add_bytes(banner);
    const ExtraIndex extra     = add_extra(FinishInfo{ banner_at, static_cast<uint32_t>(banner.size()), arg, stop });
    return emit({ Tag::Finish, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::case_violation(std::string_view banner, uint32_t kind, SourceLoc loc) {
    const ExtraIndex banner_at = add_bytes(banner);
    const ExtraIndex extra     = add_extra(CaseViolInfo{ banner_at, static_cast<uint32_t>(banner.size()), kind });
    return emit({ Tag::CaseViol, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::severity(uint32_t                level,
                                std::string_view        banner,
                                std::string_view        fmt,
                                std::span<const FmtArg> args,
                                SourceLoc               loc,
                                uint32_t                defer,
                                Index                   path,
                                std::string_view        tail,
                                FaultKind               fault) {
    assert((path != kNoIndex || tail.empty()) && "text after the path needs a path");
    // Order in the extra buffer: banner bytes, tail bytes, format bytes, then the
    // arg-index slice and its flags, then the SeverityInfo record pointing at all
    // of them.
    const ExtraIndex   banner_at = add_bytes(banner);
    const ExtraIndex   tail_at   = add_bytes(tail);
    const ExtraIndex   fmt_at    = add_bytes(fmt);
    ExtraRun<uint32_t> signs;
    const auto         slice = add_fmt_args(args, signs);
    const ExtraIndex   extra = add_extra(SeverityInfo{ banner_at,
                                                       static_cast<uint32_t>(banner.size()),
                                                       fmt_at,
                                                       static_cast<uint32_t>(fmt.size()),
                                                       level,
                                                       defer,
                                                       slice,
                                                       signs,
                                                       path,
                                                       tail_at,
                                                       static_cast<uint32_t>(tail.size()),
                                                       fault });
    return emit({ Tag::Severity, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::report_if(Index predicate, ReportKind kind, SourceLoc loc) {
    return emit({ Tag::ReportIf, InstPayload{ .op_imm = { predicate, static_cast<uint32_t>(kind) } } }, loc);
}

template<class I>
Index BasicBuilder<I>::fflush(Index handle, uint32_t has_arg, SourceLoc loc) {
    return emit({ Tag::Fflush, InstPayload{ .op_imm = { handle, has_arg } } }, loc);
}

template<class I>
Index BasicBuilder<I>::read_mem(Index filename, Place target, ReadMemInfo info, SourceLoc loc) {
    info.target            = target.i_;
    const ExtraIndex extra = add_extra(info);

    return emit({ Tag::ReadMem, InstPayload{ .op_extra = { filename, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::write_mem(Index filename, Place target, ReadMemInfo info, SourceLoc loc) {
    info.target            = target.i_;
    const ExtraIndex extra = add_extra(info);

    return emit({ Tag::WriteMem, InstPayload{ .op_extra = { filename, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::timeformat(Index            units,
                                  Index            precision,
                                  std::string_view suffix,
                                  Index            min_width,
                                  SourceLoc        loc) {
    // Order in the extra buffer: suffix bytes, then the TimeFormatInfo record
    // pointing at them. The three operands are plain SSA indices in the record.
    const ExtraIndex suffix_at = add_bytes(suffix);
    const ExtraIndex extra     = add_extra(
      TimeFormatInfo{ units, precision, min_width, suffix_at, static_cast<uint32_t>(suffix.size()), kNoFormatValue });

    return emit({ Tag::TimeFormat, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::timeformat(Index units, Index precision, Index suffix_value, Index min_width, SourceLoc loc) {
    const ExtraIndex extra =
      add_extra(TimeFormatInfo{ units, precision, min_width, add_bytes(std::string_view()), 0, suffix_value });

    return emit({ Tag::TimeFormat, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::dump_file(Index filename, Index call_text, SourceLoc loc) {
    return emit({ Tag::DumpFile, InstPayload{ .binary = { filename, call_text } } }, loc);
}

template<class I>
Index BasicBuilder<I>::dump_vars(SourceLoc loc) {
    return emit({ Tag::DumpVars, builder_detail::pay(&InstPayload::none, 0u) }, loc);
}

template<class I>
Index BasicBuilder<I>::dump_limit(Index bytes, SourceLoc loc) {
    return emit({ Tag::DumpLimit, builder_detail::pay(&InstPayload::unary, bytes) }, loc);
}

template<class I>
Index BasicBuilder<I>::dump_control(DumpCtl ctl, SourceLoc loc) {
    return emit({ Tag::DumpControl, builder_detail::pay(&InstPayload::imm, static_cast<uint32_t>(ctl)) }, loc);
}

template<class I>
Index BasicBuilder<I>::sim_time(uint64_t scale, SourceLoc loc) {
    return emit({ Tag::SimTime, InstPayload{ .scale = scale } }, loc);
}

template<class I>
Index BasicBuilder<I>::random(SourceLoc loc) {
    return emit({ Tag::Random, builder_detail::pay(&InstPayload::none, 0u) }, loc);
}

template<class I>
Index BasicBuilder<I>::dist_call(DistOp op, std::span<const Index> args, SourceLoc loc) {
    if (args.size() == 3) {
        const ExtraIndex extra = add_extra(DistBinaryInfo{ args[1], args[2], static_cast<uint32_t>(op) });
        return emit({ Tag::DistBinary, InstPayload{ .op_extra = { args[0], extra } } }, loc);
    }
    const ExtraIndex extra = add_extra(DistUnaryInfo{ args[1], static_cast<uint32_t>(op) });
    return emit({ Tag::DistUnary, InstPayload{ .op_extra = { args[0], extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::urandom(SourceLoc loc) {
    return emit({ Tag::Urandom, builder_detail::pay(&InstPayload::none, 0u) }, loc);
}

template<class I>
Index BasicBuilder<I>::urandom_seeded(Index seed, SourceLoc loc) {
    return emit({ Tag::UrandomSeeded, builder_detail::pay(&InstPayload::unary, seed) }, loc);
}

template<class I>
Index BasicBuilder<I>::urandom_range(Index maxval, Index minval, SourceLoc loc) {
    return emit({ Tag::UrandomRange, InstPayload{ .binary = { maxval, minval } } }, loc);
}

template<class I>
Index BasicBuilder<I>::obj_random(Place rng_lv, SourceLoc loc) {
    return emit({ Tag::ObjRandom, builder_detail::pay(&InstPayload::unary, rng_lv.i_) }, loc);
}

template<class I>
Index BasicBuilder<I>::obj_rand_seed(Place rng_lv, Index seed, SourceLoc loc) {
    return emit({ Tag::ObjRandSeed, InstPayload{ .binary = { rng_lv.i_, seed } } }, loc);
}

template<class I>
Index BasicBuilder<I>::rand_query(RandOp op, std::span<const Operand> args, Ref type, SourceLoc loc) {
    const ExtraIndex extra = add_extra(RandInfo{ add_slice(args), type, op });
    return emit({ Tag::RandQuery, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::rand_ctl(RandOp op, std::span<const Operand> args, SourceLoc loc) {
    const ExtraIndex extra = add_extra(RandInfo{ add_slice(args), Ref::Invalid, op });
    return emit({ Tag::RandCtl, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::rand_model(RandOp                   op,
                                  std::span<const Operand> args,
                                  const CrvModel&          model,
                                  Ref                      type,
                                  SourceLoc                loc) {
    const ExtraRun<Index> run = add_slice(args);
    // The constraints are one run of records. Each block name is added to the buffer first.
    constexpr size_t      kWords = sizeof(CrvConstraintInfo) / sizeof(uint32_t);
    std::vector<uint32_t> words;
    for (const auto& [span, block] : model.constraints) {
        const auto              start = static_cast<uint64_t>(span.start);
        const auto              end   = static_cast<uint64_t>(span.end);
        const CrvConstraintInfo c{ add_bytes(block),
                                   static_cast<uint32_t>(block.size()),
                                   static_cast<uint32_t>(start),
                                   static_cast<uint32_t>(start >> 32),
                                   static_cast<uint32_t>(end),
                                   static_cast<uint32_t>(end >> 32) };
        const auto              w = std::bit_cast<std::array<uint32_t, kWords>>(c);
        words.insert(words.end(), w.begin(), w.end());
    }
    const ExtraSlice   constraints = add_u32_slice(words);
    std::string        names;
    for (const std::string_view name : model.names) {
        names.append(name).push_back('\0');
    }
    const CrvModelInfo info{ .model         = add_bytes(model.model),
                             .model_size    = static_cast<uint32_t>(model.model.size()),
                             .class_name    = add_bytes(model.class_name),
                             .class_size    = static_cast<uint32_t>(model.class_name.size()),
                             .variables     = model.variables,
                             .blocks        = model.blocks,
                             .constraints   = ExtraRun<CrvConstraintInfo>{ constraints },
                             .names         = add_bytes(names),
                             .names_size    = static_cast<uint32_t>(names.size()),
                             .chooses_sizes = model.chooses_sizes ? 1u : 0u,
                             .rank          = model.rank,
                             .soft          = model.soft };
    const ExtraIndex   extra = add_extra(RandInfo{ run, type, op, add_extra(info) });
    const Tag          tag   = type == Ref::Invalid ? Tag::RandCtl : Tag::RandQuery;

    return emit({ tag, InstPayload{ .extra = extra } }, loc);
}

template<class I>
Index BasicBuilder<I>::randc_next(Place seen_lv, Place rng_lv, uint32_t nvals, SourceLoc loc) {
    const ExtraIndex extra = add_extra(RandcInfo{ rng_lv.i_, nvals });
    return emit({ Tag::RandcNext, InstPayload{ .op_extra = { seen_lv.i_, extra } } }, loc);
}

template<class I>
Index BasicBuilder<I>::test_plusargs(std::string_view str, SourceLoc loc) {
    const ExtraIndex str_at = add_bytes(str);
    const ExtraIndex extra  = add_extra(TestPlusArgsInfo{ str_at, static_cast<uint32_t>(str.size()) });
    return emit({ Tag::TestPlusArgs, builder_detail::pay(&InstPayload::extra, extra) }, loc);
}

template<class I>
Index BasicBuilder<I>::value_plusargs(Place dst, std::string_view prefix, char conv, SourceLoc loc) {
    const ExtraIndex prefix_at = add_bytes(prefix);
    const ExtraIndex extra =
      add_extra(ValuePlusArgsInfo{ prefix_at, static_cast<uint32_t>(prefix.size()), static_cast<uint32_t>(conv) });
    return emit({ Tag::ValuePlusArgs, InstPayload{ .op_extra = { dst.i_, extra } } }, loc);
}

} // namespace clotho::ir
