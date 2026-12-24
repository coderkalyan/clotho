#include "ir/plan/Signature.h"

#include <algorithm>

#include "ir/TypeModel.h"

namespace clotho::ir {

namespace {

Passing passing_of(const InternPool& pool, Ref type, ArgDir dir) {
    if (dir == ArgDir::Ref) {
        return Passing::Ref;
    }
    if (types::is_agg_abi(pool, type)) {
        return Passing::Storage;
    }
    if (types::is_container(pool, type)) {
        return Passing::Container;
    }
    if (types::is_string(pool, type)) {
        return Passing::String;
    }
    return dir == ArgDir::In ? Passing::Value : Passing::Planes;
}

} // namespace

Signature calling_convention(const Module& mod, const Function& f, bool ref_wake) {
    const InternPool& pool = mod.pool;
    Signature         sig;
    const auto        add = [&](uint32_t bits) {
        sig.params.push_back(bits);
        return static_cast<uint32_t>(sig.params.size() - 1);
    };
    sig.params.reserve(6 + 2 * f.param_types.size()); // more only for ref formals
    sig.record = add(Signature::address);
    sig.rng    = add(Signature::address);
    if (f.is_task) {
        sig.wheel = add(Signature::address);
    }
    sig.process = add(Signature::address);
    sig.home    = add(8);

    sig.formals.reserve(f.param_types.size());
    for (size_t k = 0; k < f.param_types.size(); ++k) {
        Formal& formal = sig.formals.emplace_back();
        formal.type    = f.param_types[k];
        formal.dir     = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[k];
        formal.how     = passing_of(pool, formal.type, formal.dir);
        switch (formal.how) {
            case Passing::Value:
            case Passing::Planes: {
                const Layout   lay   = pool.layout(formal.type);
                const uint32_t width = std::max(lay.width, 1u);
                const bool     value = formal.how == Passing::Value;
                // `must` and `may` go in one word (plane_layout).
                formal.first = add(!value ? Signature::address : lay.domain == Domain::Four ? 2 * width : width);
                if (lay.may_z) {
                    formal.z = add(value ? width : Signature::address);
                }
                break;
            }
            case Passing::Storage:
            case Passing::String:
            case Passing::Container:
                formal.first = add(Signature::address);
                break;
            case Passing::Ref:
                formal.first = add(Signature::address);
                formal.chain = add(Signature::address);
                if (types::is_queue(pool, formal.type)) {
                    formal.bound = add(64);
                }
                if (ref_wake) {
                    formal.wake = add(Signature::address);
                    add(Signature::address);
                }
                break;
        }
    }

    sig.return_type = f.return_type;
    if (f.is_task) {
        sig.caller = add(Signature::address);
    } else if (f.return_type != pool.void_type) {
        sig.returns = passing_of(pool, f.return_type, ArgDir::In);
        if (sig.returns != Passing::Value) {
            sig.result = add(Signature::address);
        }
    }
    return sig;
}

Signature plain_task_convention(const Module& mod) {
    Function f;
    f.is_task     = true;
    f.return_type = mod.pool.void_type;
    return calling_convention(mod, f, false);
}

} // namespace clotho::ir
