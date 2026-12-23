#include "ir/ZLeaves.h"

#include <cassert>
#include <map>
#include <utility>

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
    number_classes();
}

void ZLeaves::number_classes() {
    ankerl::unordered_dense::map<uint32_t, uint32_t> decl_of_class;
    for (const ClassDesc& c : m_->class_descs()) {
        decl_of_class.emplace(static_cast<uint32_t>(c.class_ref), c.decl_id);
    }
    std::map<std::vector<uint32_t>, std::vector<uint32_t>> known;
    std::vector<Ref>                                       chain;
    for (const ClassDesc& c : m_->class_descs()) {
        // The class and its bases, up to one that is done, which every base has to be before it.
        for (Ref k = c.class_ref; k != Ref::Invalid && !properties_.contains(static_cast<uint32_t>(k));
             k     = types::type_of(m_->pool, k).element) {
            chain.push_back(k);
        }
        for (; !chain.empty(); chain.pop_back()) {
            const auto key  = static_cast<uint32_t>(chain.back());
            const auto decl = decl_of_class.find(key);
            assert(decl != decl_of_class.end() && "every class has a descriptor");
            properties_.emplace(key, number_properties(chain.back(), decl->second, known));
        }
    }
}

// The first leaf of each property of the class `class_ref`, whose base is done. `known` has the
// properties numbered so far that a class adds to its base, by declaration and shape.
std::vector<uint32_t> ZLeaves::number_properties(Ref                                                     class_ref,
                                                 uint32_t                                                decl,
                                                 std::map<std::vector<uint32_t>, std::vector<uint32_t>>& known) {
    const Type&           t      = types::type_of(m_->pool, class_ref);
    const auto            fields = m_->pool.struct_fields(t.fields_id);
    std::vector<uint32_t> firsts;
    if (t.element != Ref::Invalid) {
        const std::vector<uint32_t>& base        = properties_.at(static_cast<uint32_t>(t.element));
        const uint32_t               base_id     = types::type_of(m_->pool, t.element).fields_id;
        const auto                   base_fields = m_->pool.struct_fields(base_id);
        const uint32_t               inherited   = m_->pool.inherited_fields(base_id);
        assert(inherited <= fields.size() && "an object starts with the properties of its base (LRM 8.13)");
        for (size_t k = 0; k < inherited; ++k) {
            assert(m_->pool.field_name(fields[k]) == m_->pool.field_name(base_fields[k]) &&
                   count(fields[k].type) == count(base_fields[k].type) && "an inherited property keeps its place");
            firsts.push_back(base[k]);
        }
    }
    const uint32_t        start = size();
    std::vector<uint32_t> own;
    std::vector<uint32_t> shape{ decl };
    for (size_t k = firsts.size(); k < fields.size(); ++k) {
        own.push_back(add(fields[k].type));
        shape.push_back(size() - own.back());
    }
    shape.insert(shape.end(), four_state_.begin() + start, four_state_.end());
    const auto [same, fresh] = known.try_emplace(std::move(shape), std::move(own));
    if (!fresh) {
        four_state_.resize(start);
    }
    firsts.insert(firsts.end(), same->second.begin(), same->second.end());
    return firsts;
}

std::vector<Ref> ZLeaves::classes() const {
    std::vector<Ref> out;
    for (const auto& [ref, firsts] : properties_) {
        out.push_back(static_cast<Ref>(ref));
    }
    return out;
}

ZLeaves::Range ZLeaves::property(Ref class_ref, size_t field) const {
    const auto it = properties_.find(static_cast<uint32_t>(class_ref));
    if (it == properties_.end()) {
        return {};
    }
    const Type& t = types::type_of(m_->pool, class_ref);
    return variable(it->second[field], m_->pool.struct_fields(t.fields_id)[field].type);
}

uint32_t ZLeaves::add(Ref type) {
    const uint32_t first = size();
    const Type&    t     = std::get<Type>(m_->pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray || types::is_container(m_->pool, type)) {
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
    if (t.kind == Type::Kind::UnpackedArray || types::is_container(m_->pool, type)) {
        return count(t.element);
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        return member_leaves(type).back();
    }
    return 1;
}

const std::vector<uint32_t>& ZLeaves::member_leaves(Ref type) const {
    const auto key = static_cast<uint32_t>(type);
    if (const auto it = members_.find(key); it != members_.end()) {
        return it->second;
    }
    std::vector<uint32_t> starts{ 0 };
    for (const Field& f : m_->pool.struct_fields(std::get<Type>(m_->pool.get(type)).fields_id)) {
        starts.push_back(starts.back() + count(f.type));
    }
    return members_.emplace(key, std::move(starts)).first->second;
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
            if (body.tag(p.op_extra.op) == Inst::Tag::HandleDeref) {
                return property(body.payload(p.op_extra.op).op_type.type,
                                body.extra_data<MemberSelect>(p.op_extra.extra).field_index);
            }
            Range base = place(body, fn, p.op_extra.op);
            if (base.kind == Range::Kind::Unknown) {
                return base;
            }
            const auto                   ms     = body.extra_data<MemberSelect>(p.op_extra.extra);
            const std::vector<uint32_t>& starts = member_leaves(ms.struct_type);
            base.first += starts[ms.field_index];
            base.count = starts[ms.field_index + 1] - starts[ms.field_index];
            return base;
        }
        case Inst::Tag::BitSelect:
            return place(body, fn, p.binary.l);
        case Inst::Tag::AssocDefault:
        case Inst::Tag::QueuePopBack:
        case Inst::Tag::QueuePopFront:
            return place(body, fn, p.op_type.op);
        case Inst::Tag::ElemSelect:
        case Inst::Tag::AssocSelect:
        case Inst::Tag::PartSelect:
        case Inst::Tag::DynPartSelect:
        case Inst::Tag::ArrSlice:
            return place(body, fn, p.op_extra.op);
        default:
            return {};
    }
}

} // namespace clotho::ir
