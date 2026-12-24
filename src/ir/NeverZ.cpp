#include "ir/NeverZ.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "ir/TypeModel.h"
#include "ir/ZLeaves.h"

namespace clotho::ir {

namespace {

// A signal that code compiled for more than one signal reaches by address. That code has one
// layout for all of them, the one of a signal that can hold z.
bool reached_by_shared_code(const Module& m, const DesignFacts& facts, uint32_t i) {
    const SignalInfo& s = m.signals()[i];
    if (s.force_agg) {
        return true;
    }
    // A member some virtual interface names (LRM 25.9).
    if (facts.vif_reachable[i]) {
        return true;
    }
    // The storage a child's port is bound to: the child's code is the same whatever binds it.
    const bool array = std::get<Type>(m.pool.get(s.type)).kind == Type::Kind::UnpackedArray;
    return i < m.port_bound.size() && m.port_bound[i] != 0 && !s.is_event && !array;
}

// The leaves (ZLeaves) in groups that must have one layout, so that each group gets one answer.
class Storage {
public:
    using Range = ZLeaves::Range;

    explicit Storage(const Module& m)
      : leaves(m)
      , other_(leaves.size())
      , parent_(leaves.size() + 1)
      , may_z_(leaves.size() + 1, 0) {
        std::iota(parent_.begin(), parent_.end(), 0u);
        may_z_[other_] = 1;
    }

    const ZLeaves leaves;

    // Two variables, or parts of variables, have one layout. What is not a variable is storage
    // this pass does not decide for, which has room for z.
    void join(Range a, Range b) {
        if (a.kind != Range::Kind::Variable || b.kind != Range::Kind::Variable) {
            open(a);
            open(b);
            return;
        }
        assert(a.count == b.count && "one layout is one type but for z");
        for (uint32_t k = 0; k < a.count; ++k) {
            join(a.first + k, b.first + k);
        }
    }

    // `a` has the layout with room for z.
    void open(Range a) {
        for (uint32_t k = 0; a.kind == Range::Kind::Variable && k < a.count; ++k) {
            join(a.first + k, other_);
        }
    }

    void set_may_z(uint32_t leaf) {
        may_z_[find(leaf)] = 1;
    }

    // The answer for each leaf.
    std::vector<uint8_t> answers() {
        std::vector<uint8_t> out(other_);
        for (uint32_t k = 0; k < other_; ++k) {
            out[k] = may_z_[find(k)];
        }
        return out;
    }

private:
    void join(uint32_t a, uint32_t b) {
        const uint32_t ra = find(a);
        const uint32_t rb = find(b);
        parent_[ra]       = rb;
        may_z_[rb] |= may_z_[ra];
    }

    uint32_t find(uint32_t i) {
        while (parent_[i] != i) {
            parent_[i] = parent_[parent_[i]];
            i          = parent_[i];
        }
        return i;
    }

    // One more member, which stands for all storage this pass does not decide for.
    uint32_t              other_;
    std::vector<uint32_t> parent_;
    std::vector<uint8_t>  may_z_;
};

// Joins what one body needs to have one layout.
class BodyJoiner {
public:
    BodyJoiner(const Module& m, Storage& storage, const Ir& body, std::optional<FunctionId> fn)
      : m_(m)
      , storage_(storage)
      , body_(body)
      , fn_(fn) {}

    void run() {
        for (uint32_t k = 0; k < body_.inst_count(); ++k) {
            visit(static_cast<Index>(k));
        }
    }

private:
    void visit(Index i) {
        const auto& p = body_.payload(i);
        switch (body_.tag(i)) {
            case Inst::Tag::AggCopy:
                storage_.join(of(p.op_extra.op), of(body_.extra_data<AggCopyInfo>(p.op_extra.extra).src));
                break;
            case Inst::Tag::Ret:
                // Copied into the caller's temporary; a scalar is returned by value.
                if (types::is_by_address(m_.pool, m_.function(*fn_).return_type)) {
                    storage_.join(of(p.unary), storage_.leaves.result(*fn_));
                }
                break;
            case Inst::Tag::Call: {
                const auto info = body_.extra_data<CallInfo>(p.extra);
                call(info.func, info.args, /*known=*/!m_.function(info.func).is_dpi);
                break;
            }
            case Inst::Tag::TaskCall: {
                const auto info = body_.extra_data<TaskCallInfo>(p.extra);
                call(info.func, info.args, /*known=*/!m_.function(info.func).is_dpi);
                break;
            }
            case Inst::Tag::CallVirtual:
            case Inst::Tag::TaskCallVirtual: {
                const auto info = body_.extra_data<VirtualCallInfo>(p.extra);
                call(info.func, info.args, /*known=*/false);
                break;
            }
            // A copy between containers copies the bytes of the elements.
            case Inst::Tag::DynArrayNewInit:
                storage_.join(of(p.op_extra.op), of(body_.extra_data<DynArrayNewInitInfo>(p.op_extra.extra).src));
                break;
            case Inst::Tag::DynArrayCopy:
            case Inst::Tag::DynArrayCopyQueue:
                storage_.join(of(p.op_extra.op), of(body_.extra_data<DynArrayArg>(p.op_extra.extra).arg));
                break;
            case Inst::Tag::HandleCopyNb: {
                // The nonblocking writes of one signal are committed with one element layout, so
                // containers in different members of a struct cannot differ in z.
                const Index root = lvalue_root(body_, p.op_extra.op).root;
                if (types::contains_struct(m_.pool, type_of(root))) {
                    storage_.open(of(p.op_extra.op));
                }
                storage_.join(of(p.op_extra.op), of(body_.extra_data<QueueArg>(p.op_extra.extra).arg));
                break;
            }
            case Inst::Tag::QueueCopy:
            case Inst::Tag::QueueCopyDyn:
            case Inst::Tag::ContainerMove:
                storage_.join(of(p.op_extra.op), of(body_.extra_data<QueueArg>(p.op_extra.extra).arg));
                break;
            case Inst::Tag::QueueAppendRange:
                storage_.join(of(p.op_extra.op), of(body_.extra_data<QueueSliceInfo>(p.op_extra.extra).src));
                break;
            case Inst::Tag::AssocCopy:
                storage_.join(of(p.op_extra.op), of(body_.extra_data<AssocArg>(p.op_extra.extra).arg));
                break;
            case Inst::Tag::QueuePushBack:
            case Inst::Tag::QueuePushFront:
                add_element(p.op_extra.op, body_.extra_data<QueueArg>(p.op_extra.extra).arg);
                break;
            case Inst::Tag::QueueInsert:
                add_element(p.op_extra.op, body_.extra_data<QueueInsertInfo>(p.op_extra.extra).val);
                break;
            // The runtime reads and writes a key in the layout of the declared key type.
            case Inst::Tag::AssocSelect:
            case Inst::Tag::AssocExists:
            case Inst::Tag::AssocDeleteKey:
            case Inst::Tag::AssocFirst:
            case Inst::Tag::AssocLast:
            case Inst::Tag::AssocNext:
            case Inst::Tag::AssocPrev:
                open(body_.extra_data<AssocArg>(p.op_extra.extra).arg);
                break;
            // These read and write their operands through the layout of the operands' types.
            case Inst::Tag::AssocDefault:
            case Inst::Tag::AssocDeleteAll:
            case Inst::Tag::AssocNum:
            case Inst::Tag::ContainerFmtP:
            case Inst::Tag::ContainerReset:
            case Inst::Tag::DynArrayDelete:
            case Inst::Tag::DynArrayNew:
            case Inst::Tag::DynArrayReverse:
            case Inst::Tag::DynArrayRsort:
            case Inst::Tag::DynArrayShuffle:
            case Inst::Tag::DynArraySize:
            case Inst::Tag::DynArraySort:
            case Inst::Tag::QueueDeleteAll:
            case Inst::Tag::QueueDeleteIdx:
            case Inst::Tag::QueuePopBack:
            case Inst::Tag::QueuePopFront:
            case Inst::Tag::QueueReverse:
            case Inst::Tag::QueueRsort:
            case Inst::Tag::QueueShuffle:
            case Inst::Tag::QueueSize:
            case Inst::Tag::QueueSort:
            case Inst::Tag::Load:
            case Inst::Tag::Store:
            case Inst::Tag::AggEq:
            case Inst::Tag::BitSelect:
            case Inst::Tag::PartSelect:
            case Inst::Tag::DynPartSelect:
            case Inst::Tag::ElemSelect:
            case Inst::Tag::ArrSlice:
            case Inst::Tag::MemberSelect:
            case Inst::Tag::Wait:
                break;
            default:
                // The rest hand the address of whole storage to the runtime, in the layout with z.
                body_.for_each_operand(i, [&](Index op) { open(op); });
                break;
        }
    }

    // `value` becomes an element of the container `box`. A scalar is stored by value.
    void add_element(Index box, Index value) {
        const Ref element = types::type_of(m_.pool, type_of(box)).element;
        if (types::is_by_address(m_.pool, element)) {
            storage_.join(of(box), of(value));
        }
    }

    // `known`: the callee is the body the call runs, and that body is ours.
    void call(FunctionId callee, ExtraSlice actuals, bool known) {
        const Function&              f    = m_.function(callee);
        const std::span<const Index> args = body_.region(actuals);
        for (size_t k = 0; k < args.size(); ++k) {
            const ArgDir dir = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[k];
            // A scalar input is passed by value.
            if (dir != ArgDir::In || types::is_by_address(m_.pool, f.param_types[k])) {
                storage_.join(of(args[k]), known ? storage_.leaves.local(callee, k) : Storage::Range{});
            }
        }
    }

    // The operand `lv` has the layout with room for z if it names a whole aggregate or container.
    // A signal that is a plain array does not count: the frontend copies it into a temporary
    // (SignalInfo::force_agg) for whoever takes its address.
    void open(Index lv) {
        const Index root = lvalue_root(body_, lv).root;
        if (body_.tag(root) == Inst::Tag::Signal) {
            const Ref type = m_.signal(body_.payload(root).signal).type;
            if (types::is_aggregate(m_.pool, type) && !types::needs_agg_storage(m_.pool, type)) {
                return;
            }
        }
        const Ref type = type_of(lv);
        if (type != Ref::Invalid && types::is_by_address(m_.pool, type)) {
            storage_.open(of(lv));
        }
    }

    Ref type_of(Index lv) const {
        return place_type(m_, fn_ ? &m_.function(*fn_) : nullptr, body_, lv);
    }

    Storage::Range of(Index lv) const {
        return storage_.leaves.place(body_, fn_, lv);
    }

    const Module&             m_;
    Storage&                  storage_;
    const Ir&                 body_;
    std::optional<FunctionId> fn_;
};

// The formals and the result of `f` can hold z: some of its callers, or what it is called as,
// cannot be seen.
void open_interface(const Module& m, Storage& storage, FunctionId f) {
    for (size_t k = 0; k < m.function(f).param_types.size(); ++k) {
        storage.open(storage.leaves.local(f, k));
    }
    storage.open(storage.leaves.result(f));
}

void join_functions(const Module& m, Storage& storage, FunctionId a, FunctionId b) {
    const size_t n = std::min(m.function(a).local_types.size(), m.function(b).local_types.size());
    for (size_t k = 0; k < n; ++k) {
        storage.join(storage.leaves.local(a, k), storage.leaves.local(b, k));
    }
    storage.join(storage.leaves.result(a), storage.leaves.result(b));
}

// The instances of a unit share its code: its signals, its subroutines and the subroutines it
// imports have one layout in all of them.
void join_instances(const Module& m, const DesignFacts& facts, Storage& storage) {
    for (const std::vector<Signal>& set : facts.unit_twins) {
        for (const Signal s : set) {
            storage.join(storage.leaves.signal(s), storage.leaves.signal(set.front()));
        }
    }
    std::vector<const InstanceScope*> first_of_unit;
    std::vector<const InstanceScope*> work;
    for (const InstanceScope& top : m.tops()) {
        work.push_back(&top);
    }
    while (!work.empty()) {
        const InstanceScope* s = work.back();
        work.pop_back();
        for (const InstanceScope& c : s->children) {
            work.push_back(&c);
        }
        if (s->unit == InstanceScope::no_unit) {
            continue;
        }
        if (s->unit >= first_of_unit.size()) {
            first_of_unit.resize(s->unit + 1, nullptr);
        }
        const InstanceScope*& first = first_of_unit[s->unit];
        if (first == nullptr) {
            first = s;
            continue;
        }
        assert(s->fn_locals.size() == first->fn_locals.size() && s->fn_externs.size() == first->fn_externs.size() &&
               "instances of one unit hold the same functions");
        for (size_t k = 0; k < s->fn_locals.size(); ++k) {
            join_functions(m, storage, s->fn_locals[k], first->fn_locals[k]);
        }
        for (size_t k = 0; k < s->fn_externs.size(); ++k) {
            join_functions(m, storage, s->fn_externs[k], first->fn_externs[k]);
        }
    }
}

// The functions entered from somewhere other than the calls that name them.
void open_unseen_calls(const Module& m, Storage& storage) {
    for (const DpiExport& e : m.dpi_exports) {
        open_interface(m, storage, e.func);
    }
    for (const ClassDesc& cd : m.class_descs()) {
        for (const FunctionId f : cd.slots) {
            open_interface(m, storage, f);
        }
        for (const FunctionId f : cd.iface_slots) {
            open_interface(m, storage, f);
        }
    }
}

// What a virtual call or a fork runs is one of several functions, which must have one signature.
void open_indirect_calls(const Module& m, Storage& storage, const Ir& body) {
    for (uint32_t k = 0; k < body.inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        switch (body.tag(i)) {
            case Inst::Tag::CallVirtual:
            case Inst::Tag::TaskCallVirtual:
                open_interface(m, storage, body.extra_data<VirtualCallInfo>(body.payload(i).extra).func);
                break;
            case Inst::Tag::Fork:
                for (const Index child : body.region(body.extra_data<ForkInfo>(body.payload(i).extra).children)) {
                    open_interface(m, storage, static_cast<FunctionId>(static_cast<uint32_t>(child)));
                }
                break;
            default:
                break;
        }
    }
}

void decide(const Module& m, const DesignFacts& facts, Storage& storage) {
    for (const Process& p : m.processes()) {
        BodyJoiner(m, storage, p.ir, std::nullopt).run();
        open_indirect_calls(m, storage, p.ir);
    }
    for (uint32_t k = 0; k < m.function_count(); ++k) {
        const auto f = static_cast<FunctionId>(k);
        BodyJoiner(m, storage, m.function(f).ir, f).run();
        open_indirect_calls(m, storage, m.function(f).ir);
    }
    for (uint32_t leaf = 0; leaf < storage.leaves.size(); ++leaf) {
        if (facts.leaf_z[leaf]) {
            storage.set_may_z(leaf);
        }
    }
    for (uint32_t i = 0; i < m.signals().size(); ++i) {
        if (reached_by_shared_code(m, facts, i)) {
            storage.open(storage.leaves.signal(static_cast<Signal>(i)));
        }
    }
    join_instances(m, facts, storage);
    open_unseen_calls(m, storage);
}

} // namespace

void mark_never_z(Module& m, const DesignFacts& facts, bool elide) {
    Storage storage(m);
    assert(facts.leaf_z.size() == storage.leaves.size() && "the facts are of this module");
    std::vector<uint8_t> may_z(storage.leaves.size(), 1);
    if (elide) {
        decide(m, facts, storage);
        may_z = storage.answers();
    }
    const auto typed = [&](Ref type, ZLeaves::Range r) {
        return m.pool.with_z(type, std::span(may_z).subspan(r.first, r.count));
    };
    for (uint32_t i = 0; i < m.signals().size(); ++i) {
        const auto s = static_cast<Signal>(i);
        m.set_signal_type(s, typed(m.signal(s).type, storage.leaves.signal(s)));
    }
    for (uint32_t k = 0; k < m.function_count(); ++k) {
        const auto       f      = static_cast<FunctionId>(k);
        std::vector<Ref> locals = m.function(f).local_types;
        std::vector<Ref> params = m.function(f).param_types;
        for (size_t l = 0; l < locals.size(); ++l) {
            locals[l] = typed(locals[l], storage.leaves.local(f, l));
        }
        for (size_t l = 0; l < params.size(); ++l) {
            params[l] = typed(params[l], storage.leaves.local(f, l));
        }
        const Ref result = typed(m.function(f).return_type, storage.leaves.result(f));
        m.set_function_types(f, result, std::move(params), std::move(locals));
    }
    for (const Ref c : storage.leaves.classes()) {
        const uint32_t   fields_id = types::type_of(m.pool, c).fields_id;
        std::vector<Ref> properties;
        for (const Field& f : m.pool.struct_fields(fields_id)) {
            properties.push_back(f.type);
        }
        for (size_t k = 0; k < properties.size(); ++k) {
            properties[k] = typed(properties[k], storage.leaves.property(c, k));
        }
        m.pool.set_field_types(fields_id, properties);
    }
}

} // namespace clotho::ir
