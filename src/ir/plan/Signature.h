// The calling convention: the parameters of a function or task, and how each argument and the
// result go between it and its caller. Declarations, bodies and calls all follow a Signature.

#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "ir/Module.h"

namespace clotho::ir {

enum class Passing : uint8_t {
    Value,     // the planes of a scalar, each a parameter
    Planes,    // the address of each plane of a scalar variable: an output or inout
    Storage,   // the address of a variable of an aggregate type (types::is_agg_abi)
    String,    // the address of a string
    Container, // the address of the handle of a dynamic array, queue or associative array
    Ref,       // LRM 13.5.2: the address of the actual, and what a use of it needs
};

struct Formal {
    static constexpr uint32_t none = ~0u;

    Ref     type = Ref::Invalid;
    ArgDir  dir  = ArgDir::In;
    Passing how  = Passing::Value;
    // Each of these is the position of a parameter, or none.
    uint32_t first = none; // the only one of a kind that passes one address
    uint32_t z     = none; // Value and Planes of a type that can hold z
    uint32_t chain = none; // Ref: the witness chain (RefBinding)
    uint32_t bound = none; // Ref to a queue: its bound
    uint32_t wake  = none; // Ref: the thunk that wakes the actual's waiters; its context follows

    // LRM 13.5: its value goes back to the actual when the subroutine returns.
    bool copied_out() const {
        return dir == ArgDir::Out || dir == ArgDir::Inout;
    }
};

struct Signature {
    static constexpr uint32_t none    = Formal::none;
    static constexpr uint32_t address = 0; // in `params`

    // The parameters every subroutine has, used or not, so that all with the same formals have
    // the same type: overrides of a method, and the bodies the runtime starts.
    uint32_t record  = none; // of the instance it belongs to; the root state for one of none
    uint32_t rng     = none; // the calling thread's random state (LRM 18.13)
    uint32_t wheel   = none; // a task's only
    uint32_t process = none; // the calling thread's control block (LRM 9.7), or null
    uint32_t home    = none; // the calling thread's home region (LRM 24.3.1)

    std::vector<Formal> formals;

    // How a function returns its result; nothing for a void function or a task. Only a Value is
    // returned as such. The others go to the address in parameter `result`.
    std::optional<Passing> returns;
    Ref                    return_type = Ref::Invalid;
    uint32_t               result = none;
    // A task's: the address of the record that names the coroutine to resume when it ends.
    uint32_t caller = none;

    // The width in bits of each parameter, or `address`.
    std::vector<uint32_t> params;
};

// `ref_wake` says whether a store through a ref formal may have waiters to wake.
Signature calling_convention(const Module& mod, const Function& f, bool ref_wake);

// Of a task without formals: what the runtime keeps by address and starts.
Signature plain_task_convention(const Module& mod);

} // namespace clotho::ir
