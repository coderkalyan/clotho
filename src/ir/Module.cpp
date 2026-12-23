#include "Module.h"

#include <cassert>

#include "TypeModel.h"

namespace clotho::ir {

Ref place_type(const Module& m, const Function* fn, const Ir& body, Index lv) {
    const auto& p       = body.payload(lv);
    const auto  element = [&](Index container) {
        return types::type_of(m.pool, place_type(m, fn, body, container)).element;
    };
    switch (body.tag(lv)) {
        case Inst::Tag::Signal:
            return m.signal(p.signal).type;
        case Inst::Tag::Local:
            assert(fn != nullptr && "only a function has locals");
            return fn->local_types[p.local.index];
        case Inst::Tag::IfaceSignal:
            return m.signal(body.extra_data<IfaceMember>(p.op_extra.extra).signal).type;
        case Inst::Tag::Call:
            return m.function(body.extra_data<CallInfo>(p.extra).func).return_type;
        case Inst::Tag::CallVirtual:
            return m.function(body.extra_data<VirtualCallInfo>(p.extra).func).return_type;
        case Inst::Tag::HandleDeref:
            return p.op_type.type;
        case Inst::Tag::MemberSelect: {
            const Type& t = types::type_of(m.pool, place_type(m, fn, body, p.op_extra.op));
            return m.pool.struct_fields(t.fields_id)[body.extra_data<MemberSelect>(p.op_extra.extra).field_index].type;
        }
        case Inst::Tag::ElemSelect:
        case Inst::Tag::AssocSelect:
            return element(p.op_extra.op);
        case Inst::Tag::AssocDefault:
        case Inst::Tag::QueuePopBack:
        case Inst::Tag::QueuePopFront:
            return element(p.op_type.op);
        case Inst::Tag::ArrSlice:
            return place_type(m, fn, body, p.op_extra.op);
        case Inst::Tag::BitSelect:
            return place_type(m, fn, body, p.binary.l);
        case Inst::Tag::PartSelect:
        case Inst::Tag::DynPartSelect:
            return place_type(m, fn, body, p.op_extra.op);
        default:
            return Ref::Invalid;
    }
}

} // namespace clotho::ir
