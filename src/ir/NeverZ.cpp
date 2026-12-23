#include "ir/NeverZ.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <numeric>
#include <utility>
#include <vector>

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

bool is_array(const Module& m, Ref type) {
    return std::get<Type>(m.pool.get(type)).kind == Type::Kind::UnpackedArray;
}

// The storage whose type this pass sets: every signal, and every local and the result of every
// function. A formal is the local of its index. Storage that must have one layout is joined
// into one group, which gets one answer. The last node, `other`, stands for all storage whose
// type this pass does not set, which has room for z.
class Storage {
public:
    explicit Storage(const Module& m)
      : m_(m) {
        auto next = static_cast<uint32_t>(m.signals().size());
        for (uint32_t f = 0; f < m.function_count(); ++f) {
            first_local_.push_back(next);
            next += static_cast<uint32_t>(m.function(static_cast<FunctionId>(f)).local_types.size()) + 1;
        }
        other_ = next;
        parent_.resize(next + 1);
        std::iota(parent_.begin(), parent_.end(), 0u);
        may_z_.assign(next + 1, false);
        may_z_[other_] = true;
    }

    uint32_t other() const {
        return other_;
    }
    static uint32_t signal(Signal s) {
        return static_cast<uint32_t>(s);
    }
    uint32_t local(FunctionId f, size_t k) const {
        return first_local_[static_cast<uint32_t>(f)] + static_cast<uint32_t>(k);
    }
    uint32_t result(FunctionId f) const {
        return local(f, m_.function(f).local_types.size());
    }

    // The storage the lvalue `lv` of `body` names, or names a part of. `fn` is the function
    // `body` belongs to, if any.
    uint32_t of(const Ir& body, const FunctionId* fn, Index lv) const {
        const Index root = lvalue_root(body, lv).root;
        switch (body.tag(root)) {
            case Inst::Tag::Signal: {
                const Signal s = body.payload(root).signal;
                return typed(m_.signal(s).type, signal(s));
            }
            case Inst::Tag::Local: {
                const uint32_t k = body.payload(root).local.index;
                return typed(m_.function(*fn).local_types[k], local(*fn, k));
            }
            case Inst::Tag::Call: {
                const FunctionId callee = body.extra_data<CallInfo>(body.payload(root).extra).func;
                return typed(m_.function(callee).return_type, result(callee));
            }
            default:
                return other_;
        }
    }

    void join(uint32_t a, uint32_t b) {
        const uint32_t ra = find(a);
        const uint32_t rb = find(b);
        parent_[ra]       = rb;
        may_z_[rb]        = may_z_[rb] || may_z_[ra];
    }
    void set_may_z(uint32_t a) {
        may_z_[find(a)] = true;
    }
    bool may_z(uint32_t a) {
        return may_z_[find(a)];
    }

private:
    // An unpacked struct or a container has no domain of its own.
    uint32_t typed(Ref type, uint32_t node) const {
        return m_.pool.layout(type).domain == Domain::Four ? node : other_;
    }

    uint32_t find(uint32_t i) {
        while (parent_[i] != i) {
            parent_[i] = parent_[parent_[i]];
            i          = parent_[i];
        }
        return i;
    }

    const Module&         m_;
    std::vector<uint32_t> first_local_;
    uint32_t              other_ = 0;
    std::vector<uint32_t> parent_;
    std::vector<bool>     may_z_;
};

// Joins what one body needs to have one layout.
class BodyJoiner {
public:
    BodyJoiner(const Module& m, Storage& storage, const Ir& body, const FunctionId* fn)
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
                // An array is copied into the caller's temporary; a scalar is returned by value.
                if (is_array(m_, m_.function(*fn_).return_type)) {
                    storage_.join(of(p.unary), storage_.result(*fn_));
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
            // These read and write their operands through the layout of the operands' types.
            case Inst::Tag::Load:
            case Inst::Tag::Store:
            case Inst::Tag::AggEq:
            case Inst::Tag::BitSelect:
            case Inst::Tag::PartSelect:
            case Inst::Tag::DynPartSelect:
            case Inst::Tag::ElemSelect:
            case Inst::Tag::ArrSlice:
            case Inst::Tag::MemberSelect:
                break;
            default:
                // The rest hand the address of a whole array to the runtime, or copy it into
                // a container, in the layout with z.
                body_.for_each_operand(i, [&](Index op) {
                    if (names_own_array(op)) {
                        storage_.join(of(op), storage_.other());
                    }
                });
                break;
        }
    }

    // `known`: the callee is the body the call runs, and that body is ours.
    void call(FunctionId callee, ExtraSlice actuals, bool known) {
        const Function&              f    = m_.function(callee);
        const std::span<const Index> args = body_.region(actuals);
        for (size_t k = 0; k < args.size(); ++k) {
            const ArgDir dir = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[k];
            // A scalar input is passed by value.
            if (dir != ArgDir::In || is_array(m_, f.param_types[k])) {
                storage_.join(of(args[k]), known ? storage_.local(callee, k) : storage_.other());
            }
        }
    }

    // Whether `lv` names a whole array, or a whole array inside one, that is a local or the
    // result of a call.
    bool names_own_array(Index lv) const {
        const Inst::Tag root = body_.tag(lvalue_root(body_, lv).root);
        if (root != Inst::Tag::Local && root != Inst::Tag::Call) {
            return false;
        }
        const auto& p = body_.payload(lv);
        switch (body_.tag(lv)) {
            case Inst::Tag::Local:
                return is_array(m_, m_.function(*fn_).local_types[p.local.index]);
            case Inst::Tag::Call:
                return is_array(m_, m_.function(body_.extra_data<CallInfo>(p.extra).func).return_type);
            case Inst::Tag::ElemSelect: {
                const Ref array = body_.extra_data<ElemSelect>(p.op_extra.extra).array_type;
                return is_array(m_, std::get<Type>(m_.pool.get(array)).element);
            }
            case Inst::Tag::ArrSlice:
                return true;
            default:
                return false;
        }
    }

    uint32_t of(Index lv) const {
        return storage_.of(body_, fn_, lv);
    }

    const Module&     m_;
    Storage&          storage_;
    const Ir&         body_;
    const FunctionId* fn_;
};

// The formals and the result of `f` can hold z: some of its callers, or what it is called as,
// cannot be seen.
void open_interface(const Module& m, Storage& storage, FunctionId f) {
    for (size_t k = 0; k < m.function(f).param_types.size(); ++k) {
        storage.join(storage.local(f, k), storage.other());
    }
    storage.join(storage.result(f), storage.other());
}

void join_functions(const Module& m, Storage& storage, FunctionId a, FunctionId b) {
    const size_t n = std::min(m.function(a).local_types.size(), m.function(b).local_types.size());
    for (size_t k = 0; k < n; ++k) {
        storage.join(storage.local(a, k), storage.local(b, k));
    }
    storage.join(storage.result(a), storage.result(b));
}

// The instances of a unit share its code: its signals, its subroutines and the subroutines it
// imports have one layout in all of them.
void join_instances(const Module& m, const DesignFacts& facts, Storage& storage) {
    for (const std::vector<Signal>& set : facts.unit_twins) {
        for (const Signal s : set) {
            storage.join(Storage::signal(s), Storage::signal(set.front()));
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
        BodyJoiner(m, storage, p.ir, nullptr).run();
        open_indirect_calls(m, storage, p.ir);
    }
    for (uint32_t k = 0; k < m.function_count(); ++k) {
        const auto                    f = static_cast<FunctionId>(k);
        const DesignFacts::FunctionZ& z = facts.function_z[k];
        BodyJoiner(m, storage, m.function(f).ir, &f).run();
        open_indirect_calls(m, storage, m.function(f).ir);
        for (size_t l = 0; l < z.locals.size(); ++l) {
            if (z.locals[l]) {
                storage.set_may_z(storage.local(f, l));
            }
        }
        if (z.result) {
            storage.set_may_z(storage.result(f));
        }
    }
    for (uint32_t i = 0; i < m.signals().size(); ++i) {
        if (facts.may_z[i] || reached_by_shared_code(m, facts, i)) {
            storage.set_may_z(i);
        }
    }
    join_instances(m, facts, storage);
    open_unseen_calls(m, storage);
}

} // namespace

void mark_never_z(Module& m, const DesignFacts& facts, bool elide) {
    assert(facts.may_z.size() == m.signals().size() && facts.function_z.size() == m.function_count() &&
           "the facts are of this module");
    Storage storage(m);
    if (elide) {
        decide(m, facts, storage);
    }
    const auto typed = [&](Ref type, uint32_t node) { return m.pool.with_z(type, !elide || storage.may_z(node)); };
    for (uint32_t i = 0; i < m.signals().size(); ++i) {
        const auto s = static_cast<Signal>(i);
        m.set_signal_type(s, typed(m.signal(s).type, Storage::signal(s)));
    }
    for (uint32_t k = 0; k < m.function_count(); ++k) {
        const auto       f      = static_cast<FunctionId>(k);
        std::vector<Ref> locals = m.function(f).local_types;
        std::vector<Ref> params = m.function(f).param_types;
        for (size_t l = 0; l < locals.size(); ++l) {
            locals[l] = typed(locals[l], storage.local(f, l));
        }
        for (size_t l = 0; l < params.size(); ++l) {
            params[l] = typed(params[l], storage.local(f, l));
        }
        m.set_function_types(
          f, typed(m.function(f).return_type, storage.result(f)), std::move(params), std::move(locals));
    }
}

} // namespace clotho::ir
