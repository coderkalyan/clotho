#pragma once

// The definition of compute_type (Typing.h), included only where it is instantiated: once
// per IR.

#include <cassert>
#include <variant>

#include "ir/TypeModel.h"
#include "ir/Typing.h"

namespace clotho::ir {

namespace typing_detail {

// A signal's value type as the backend's slot layout reports it: the leaf
// element's width and domain, the declared type's own signedness, and string /
// real only for a scalar (an array of them is an aggregate, never a value).
inline ValueType signal_type(const Module& m, Signal sig) {
    const Ref   type  = m.signal(sig).type;
    const Type& t     = std::get<Type>(m.pool.get(type));
    const bool  array = t.kind == Type::Kind::UnpackedArray;
    const Ref   leaf  = types::leaf_type(m.pool, type);
    if (types::is_string(m.pool, leaf)) {
        return { 1, false, !array, false };
    }
    const Layout lay = m.pool.layout(type);
    return { lay.width == 0 ? 1 : lay.width, lay.domain == Domain::Four, false, m.pool.is_float(leaf) && !array };
}

} // namespace typing_detail

template<class I>
ValueType compute_type(const Module& m, const BasicIrView<I>& ir, Index i, std::span<const ValueType> done) {
    using K                = PayloadKind;
    using Tag              = typename I::Tag;
    const InternPool& pool = m.pool;
    const auto        of   = [&](Index x) {
        const auto k = static_cast<uint32_t>(x);
        return k < done.size() ? done[k] : ValueType{};
    };
    const InstPayload& p   = ir.payload(i);
    const Tag          tag = ir.tag(i);
    switch (result_rule(tag)) {
        case ty::none:
            return {};
        case ty::bit:
            return { 1, false };
        case ty::i32:
            return { 32, false };
        case ty::integer:
            return { 32, true };
        case ty::word:
            return { 64, false };
        case ty::str:
            return { 0, false, true };
        case ty::real:
            return { 64, false, false, true };
        case ty::first:
            switch (payload_kind(tag)) {
                case K::Unary:
                    return of(p.unary);
                case K::Binary:
                    return of(p.binary.l);
                case K::OpExtra:
                    return of(p.op_extra.op);
                default:
                    return of(p.op_imm.op);
            }
        case ty::declared:
            switch (payload_kind(tag)) {
                case K::Ref:
                    return value_type_of(pool, std::get<Value>(pool.get(p.ref)).type);
                case K::Arg:
                    return value_type_of(pool, p.arg.type);
                case K::Local:
                    return value_type_of(pool, p.local.type);
                default:
                    return value_type_of(pool, p.op_type.type);
            }
        case ty::either4:
            if (payload_kind(tag) == K::Unary) {
                return { 1, of(p.unary).four_state };
            }
            return { 1, of(p.binary.l).four_state || of(p.binary.r).four_state };
        case ty::custom:
            break;
    }

    // The ty::custom opcodes.
    switch (tag) {
        case Tag::Signal:
            return typing_detail::signal_type(m, p.signal);
        case Tag::IfaceSignal:
            // The representative signal's shape, which every instance of the
            // definition shares.
            return typing_detail::signal_type(m, ir.template extra_data<IfaceMember>(p.op_extra.extra).signal);
        case Tag::Call:
            return value_type_of(pool, m.function(ir.template extra_data<CallInfo>(p.extra).func).return_type);
        case Tag::CallVirtual:
            // All overrides share the statically-resolved method's return type.
            return value_type_of(pool, m.function(ir.template extra_data<VirtualCallInfo>(p.extra).func).return_type);
        case Tag::ClassNew:
        case Tag::ClassNewBare:
            return value_type_of(pool, p.ref);
        case Tag::BitSelect:
            return { 1, of(p.binary.l).four_state };
        case Tag::PartSelect: {
            const auto ps = ir.template extra_data<PartSelect>(p.op_extra.extra);
            return { ps.msb - ps.lsb + 1, of(p.op_extra.op).four_state };
        }
        case Tag::DynPartSelect:
            return { ir.template extra_data<DynPartSelect>(p.op_extra.extra).width, of(p.op_extra.op).four_state };
        case Tag::ElemSelect: {
            const auto es = ir.template extra_data<ElemSelect>(p.op_extra.extra);
            return value_type_of(pool, std::get<Type>(pool.get(es.array_type)).element);
        }
        case Tag::ArrSlice: {
            // An array place, typed as its element.
            const auto as = ir.template extra_data<ArrSlice>(p.op_extra.extra);
            return value_type_of(pool, std::get<Type>(pool.get(as.slice_type)).element);
        }
        case Tag::MemberSelect: {
            const auto  ms = ir.template extra_data<MemberSelect>(p.op_extra.extra);
            const Type& st = std::get<Type>(pool.get(ms.struct_type));
            return value_type_of(pool, pool.struct_fields(st.fields_id)[ms.field_index].type);
        }
        case Tag::QueuePopBack:
        case Tag::QueuePopFront:
        case Tag::AssocDefault:
            // One element of the container type on the payload.
            return value_type_of(pool, std::get<Type>(pool.get(p.op_type.type)).element);
        case Tag::AssocSelect: {
            const auto a = ir.template extra_data<AssocArg>(p.op_extra.extra);
            return value_type_of(pool, std::get<Type>(pool.get(a.assoc_type)).element);
        }
        case Tag::ProcQuery:
            // `self` is a class handle, `status` the 32-bit state enum,
            // `get_randstate` a string -- the frontend recorded which on the op.
            return value_type_of(pool, ir.template extra_data<ProcCtlInfo>(p.extra).type);
        case Tag::RandQuery:
            return value_type_of(pool, ir.template extra_data<RandInfo>(p.extra).type);
        case Tag::CoverQuery:
            // A covergroup handle, a coverage percentage, or a bin count -- the
            // frontend recorded which on the op.
            return value_type_of(pool, ir.template extra_data<CoverInfo>(p.extra).type);
        case Tag::WireRes:
        case Tag::WandRes:
        case Tag::WorRes:
            // The width of the net, which is every driver's.
            return { of(ir.region(ir.template extra_data<ExtraSlice>(p.extra))[0]).width, true };
        case Tag::StrengthRes:
            return { of(ir.region(ir.template extra_data<StrengthResInfo>(p.extra).values)[0]).width, true };
        case Tag::NetPull:
            return { of(p.op_imm.op).width, true };
        case Tag::Select:
            return of(ir.template extra_data<Select>(p.op_extra.extra).a);
        case Tag::SelectLazy:
            return of(ir.template extra_data<SelectLazy>(p.op_extra.extra).then_val);
        case Tag::AggEq: {
            // A logical aggregate compare ANDs the leaf compares, so it can be x only
            // when a leaf can carry x or z; a case compare is always a known bit.
            const auto info = ir.template extra_data<AggEqInfo>(p.op_extra.extra);
            return { 1, info.mode == AggEqMode::Logical && types::has_four_state_leaf(pool, info.type), false };
        }
        case Tag::InsideSet:
            // The selector decides: slang converts every member to its type, so a
            // member is x-free exactly when the selector is.
            return { 1, of(p.op_extra.op).four_state };
        case Tag::Concat: {
            uint32_t width = 0;
            bool     four  = false;
            for (const Index part : ir.region(ir.template extra_data<ExtraSlice>(p.extra))) {
                const ValueType t = of(part);
                if (t.is_string) { // string concat (all parts are strings)
                    return { 0, false, true };
                }
                width += t.width;
                four = four || t.four_state;
            }
            return { width, four };
        }
        case Tag::Repl: {
            // Packed only: a string replication is StrRepl (runtime count).
            const ValueType v = of(p.repl.value);
            return { v.width * p.repl.count, v.four_state };
        }
        case Tag::StrGetc:
            // getc / s[i] return `byte`, which is signed (LRM 6.16.3 and
            // Table 6-8), so 0xff displays as -1 under %d.
            return { 8, false };
        default:
            assert(false && "a ty::custom opcode needs a case in compute_type");
            return {};
    }
}

} // namespace clotho::ir
