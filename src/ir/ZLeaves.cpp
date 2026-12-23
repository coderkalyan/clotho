#include "ir/ZLeaves.h"

#include "ir/TypeModel.h"

namespace clotho::ir {

ZLeaves::ZLeaves(const Module& m)
  : m_(&m) {
    for (const SignalInfo& s : m.signals()) {
        signals_.push_back(add(s.type));
    }
    for (uint32_t k = 0; k < m.function_count(); ++k) {
        const Function& f = m.function(static_cast<FunctionId>(k));
        functions_.push_back(static_cast<uint32_t>(locals_.size()));
        for (const Ref type : f.local_types) {
            locals_.push_back(add(type));
        }
        locals_.push_back(add(f.return_type));
    }
}

uint32_t ZLeaves::add(Ref type) {
    const uint32_t first = size();
    const Type&    t     = std::get<Type>(m_->pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        return add(t.element);
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        for (const Field& f : m_->pool.struct_fields(t.fields_id)) {
            add(f.type);
        }
        return first;
    }
    four_state_.push_back(types::has_four_state_leaf(m_->pool, type) ? 1 : 0);
    return first;
}

uint32_t ZLeaves::count(Ref type) const {
    const Type& t = std::get<Type>(m_->pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        return count(t.element);
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t n = 0;
        for (const Field& f : m_->pool.struct_fields(t.fields_id)) {
            n += count(f.type);
        }
        return n;
    }
    return 1;
}

ZLeaves::Range ZLeaves::place(const Ir& body, std::optional<FunctionId> fn, Index lv) const {
    const auto& p = body.payload(lv);
    switch (body.tag(lv)) {
        case Inst::Tag::Signal:
            return signal(p.signal);
        case Inst::Tag::Local:
            return fn ? local(*fn, p.local.index) : Range{};
        case Inst::Tag::Call:
            return result(body.extra_data<CallInfo>(p.extra).func);
        case Inst::Tag::IfaceSignal: {
            Range r = signal(body.extra_data<IfaceMember>(p.op_extra.extra).signal.rep);
            r.kind  = Range::Kind::Interface;
            return r;
        }
        case Inst::Tag::MemberSelect: {
            Range base = place(body, fn, p.op_extra.op);
            if (base.kind == Range::Kind::Unknown || base.kind == Range::Kind::Container) {
                return base;
            }
            const auto  ms     = body.extra_data<MemberSelect>(p.op_extra.extra);
            const Type& t      = std::get<Type>(m_->pool.get(ms.struct_type));
            const auto  fields = m_->pool.struct_fields(t.fields_id);
            for (uint32_t k = 0; k < ms.field_index; ++k) {
                base.first += count(fields[k].type);
            }
            base.count = count(fields[ms.field_index].type);
            return base;
        }
        case Inst::Tag::ElemSelect: {
            Range      base = place(body, fn, p.op_extra.op);
            const Ref  type = body.extra_data<ElemSelect>(p.op_extra.extra).array_type;
            const auto kind = std::get<Type>(m_->pool.get(type)).kind;
            if (kind != Type::Kind::UnpackedArray && base.kind != Range::Kind::Unknown) {
                base.kind = Range::Kind::Container;
            }
            return base;
        }
        case Inst::Tag::BitSelect:
            return place(body, fn, p.binary.l);
        case Inst::Tag::PartSelect:
        case Inst::Tag::DynPartSelect:
        case Inst::Tag::ArrSlice:
            return place(body, fn, p.op_extra.op);
        default:
            return {};
    }
}

} // namespace clotho::ir
