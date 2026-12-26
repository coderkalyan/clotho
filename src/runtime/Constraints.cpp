// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The solver of the run (LRM 18), which holds the model of each class that has been
// solved: a model is given to it on first use and serves all objects of the class. It is
// dropped when a run starts. Nothing else calls crv::Solver, and no
// other file of the runtime refers to this one, so that only a design with constraints
// links libcrv. A call allocates nothing once its model and its buffers exist.

#include "RuntimeInternal.h"

#include <crv.hpp>
#include <fmt/format.h>

using namespace rt_internal;

namespace {

// What the calls since rt_crv_begin said.
struct Pending {
    std::vector<crv::Value> values;  // by variable
    std::vector<uint8_t>    enabled; // by block
};
Pending g_pending;

// The values of the last solve of each object of each live randomize() call: [session token]
// [object of the session]; token 0 is a call without a session.
std::vector<std::vector<std::vector<uint64_t>>> g_results;

// A variable of an inline block's model that is a random variable of an object.
struct InlineVar {
    uint32_t variable;
    uint32_t key;
    uint64_t element;
};

// The inline block of a live call (rt_crv_stash), by session token.
struct Inline {
    const rt_crv_model*                    model = nullptr;
    std::vector<crv::Value>                values;
    std::vector<InlineVar>                 vars;
    uint64_t                               object = 0; // whose variables `vars` are
    ankerl::unordered_dense::set<uint32_t> active; // keys that are random in the call
    std::vector<uint8_t>                   alone;  // by variable: the caller stores it
    std::vector<uint64_t>                  results;
    bool                                   solved = false;
};
std::vector<Inline> g_inline;
// The causes of approximate values that have been warned of, by model.
ankerl::unordered_dense::map<const rt_crv_model*, uint32_t> g_warned;
std::vector<crv::Link> g_links;

// What one object or call says about itself to a solve: a model and, for this call, the
// values of its variables and which of its blocks are in force.
struct Description {
    const rt_crv_model*         model = nullptr;
    std::span<const crv::Value> values;
    std::span<const uint8_t>    enabled;
};

// The objects of the session that is being described, in the order of its walk.
struct Described {
    const rt_crv_model*     model  = nullptr;
    uint64_t                object = 0; // the handle
    uint32_t                index  = 0; // of the object in the call
    std::vector<crv::Value> values;
    std::vector<uint8_t>    enabled;
};
std::vector<Described> g_described;     // the first g_described_count, kept for their memory
size_t                 g_described_count = 0;
uint64_t               g_describing      = 0; // the session, between rt_crv_describe and rt_crv_solve_all

// The run's one solver and the models it has been given.
std::optional<crv::Solver>                                        g_solver;
ankerl::unordered_dense::map<const rt_crv_model*, crv::ModelId> g_models;

// The values kept for object `object` of the session.
std::vector<uint64_t>& results_of(uint64_t session, uint32_t object) {
    if (g_results.size() <= session) {
        g_results.resize(session + 1);
    }
    std::vector<std::vector<uint64_t>>& objects = g_results[session];
    if (objects.size() <= object) {
        objects.resize(object + 1);
    }
    return objects[object];
}

void drop_solver() {
    g_solver.reset();
    g_models.clear();
    g_warned.clear();
}

void set_value(uint32_t variable, crv::Value value) {
    if (g_pending.values.size() <= variable) {
        g_pending.values.resize(variable + 1, crv::error_value);
    }
    g_pending.values[variable] = value;
}

crv::ModelId model_of(const rt_crv_model* model) {
    const auto it = g_models.find(model);
    if (it != g_models.end()) {
        return it->second;
    }
    if (!g_solver) {
        g_crv_reset = drop_solver;
        g_solver.emplace();
    }
    const std::optional<crv::ModelId> id = g_solver->add({ model->bytes, static_cast<size_t>(model->length) });
    if (!id) {
        fatal_report({ .kind     = ReportKind::Internal,
                       .headline = fmt::format("the constraints of class {} cannot be read: {}",
                                               model->class_name,
                                               g_solver->error() != nullptr ? g_solver->error() : "") });
    }
    g_models.emplace(model, *id);
    return *id;
}

} // namespace

extern "C" void rt_crv_begin(void) {
    g_pending.values.clear();
    g_pending.enabled.clear();
}

extern "C" void rt_crv_enable(uint32_t block, uint32_t on) {
    if (g_pending.enabled.size() <= block) {
        g_pending.enabled.resize(block + 1, 0);
    }
    g_pending.enabled[block] = on != 0;
}

extern "C" void rt_crv_random(uint32_t variable) {
    set_value(variable, crv::random_value);
}

extern "C" void rt_crv_put(uint32_t variable, uint64_t value) {
    set_value(variable, crv::known(value));
}

namespace {

Inline& inline_of(uint64_t session) {
    assert(session != 0 && rand_has_inline(session) && "a stashed inline block");
    return g_inline[session];
}

// What a report about `model` names.
std::string call_of(const rt_crv_model& model) {
    return *model.class_name == '\0' ? std::string("std::randomize()")
                                     : fmt::format("randomize() of class {}", model.class_name);
}

// Say once for each model and cause that a call's values may not be as likely as the
// constraints ask (they are legal in any case).
void warn_approximate(const rt_crv_model& model) {
    const uint32_t causes = g_solver->approximate_cause();
    uint32_t&      warned = g_warned[&model];
    static constexpr std::string_view why[] = {
        "the solver gave up drawing and took a solution that it searched for, so orderings and uniformity do "
        "not hold for it",
        "a dist may not have its weights",
        "a soft constraint was dropped without a proof that it cannot be kept",
    };
    for (uint32_t k = 0; k < std::size(why); ++k) {
        const uint32_t cause = 1U << k;
        if ((causes & cause & ~warned) != 0) {
            print_report({ .kind     = ReportKind::Warning,
                           .headline = fmt::format("{}: {}", call_of(model), why[k]),
                           .notes    = { "reported once for these constraints" } });
        }
    }
    warned |= causes;
}

// Where the constraints of `models` are, each place once.
std::vector<std::string> constraints_of(std::span<const rt_crv_model* const> models) {
    std::vector<std::string>             notes;
    ankerl::unordered_dense::set<const char*> seen;
    for (const rt_crv_model* model : models) {
        for (uint32_t k = 0; k < model->constraint_count; ++k) {
            const rt_crv_constraint& c = model->constraints[k];
            if (seen.insert(c.at->where).second) {
                notes.push_back(fmt::format("a constraint of block '{}' at {}", c.block, c.at->where));
            }
        }
    }
    return notes;
}

// Report what a solve of `models`, one per part, came to; true if it has values.
bool solved(const crv::SolveResult& result, std::span<const rt_crv_model* const> models) {
    const rt_crv_model* const model = models.front();
    switch (result.status) {
        case crv::Status::Solved:
            if (result.approximate) {
                warn_approximate(*model);
            }
            return true;
        case crv::Status::NoSolution:
            return false;
        case crv::Status::CircularOrder: {
            const rt_crv_model& at = *models[result.part];
            assert(result.block.index < at.block_count);
            print_report({ .kind     = ReportKind::Error,
                           .headline = fmt::format("the 'solve ... before' orderings of {} are circular, through "
                                                   "block '{}'",
                                                   call_of(at),
                                                   at.blocks[result.block.index]),
                           .notes    = { "randomize() returns 0 (LRM 18.5.9)" } });
            return false;
        }
        case crv::Status::InvalidDisable: {
            const rt_crv_model& at = *models[result.part];
            assert(result.block.index < at.block_count);
            print_report({ .kind     = ReportKind::Error,
                           .headline = fmt::format("the condition of a 'disable soft' in block '{}' of {} cannot be "
                                                   "evaluated",
                                                   at.blocks[result.block.index],
                                                   call_of(at)),
                           .notes    = { "randomize() returns 0 (LRM 18.5.12)" } });
            return false;
        }
        case crv::Status::InvalidConstraint: {
            const rt_crv_model& at = *models[result.part];
            assert(result.constraint.index < at.constraint_count);
            const rt_crv_constraint& c = at.constraints[result.constraint.index];
            print_report({ .kind     = ReportKind::Error,
                           .headline = fmt::format("a constraint of block '{}' {} cannot be evaluated",
                                                   c.block,
                                                   *at.class_name == '\0' ? std::string("of std::randomize()")
                                                                          : fmt::format("of class {}", at.class_name)),
                           .loc      = c.at,
                           .notes    = { "a null handle, an invalid index, a division by zero or an x or z value "
                                         "(LRM 18.5.12, 18.3); randomize() returns 0" } });
            return false;
        }
        case crv::Status::LimitReached:
            fatal_report({ .kind     = ReportKind::Fatal,
                           .headline = fmt::format("{}: the solver reached its limit without finding or "
                                                   "ruling out a solution",
                                                   call_of(*model)),
                           .notes    = constraints_of(models) });
        case crv::Status::InternalError:
            break;
    }
    fatal_report({ .kind     = ReportKind::Internal,
                   .headline = fmt::format("the constraint solver failed in {}: {}",
                                           call_of(*model),
                                           g_solver->error() != nullptr ? g_solver->error() : "") });
}

const rt_crv_slot* slot_of(const rt_crv_model& model, const InlineVar& var) {
    for (uint32_t k = 0; k < model.slot_count; ++k) {
        if (model.slots[k].key == var.key && model.slots[k].element == var.element) {
            return &model.slots[k];
        }
    }
    return nullptr;
}

// Solve the inline block, after the constraints of the called object if `object` is its
// class's model, whose values are pending.
// Solve one object's constraints by themselves.
bool solve_object(const Description& own, uint64_t session, uint32_t index, uint64_t* rng) {
    const crv::Part        part   = crv::part(model_of(own.model), own.values, own.enabled);
    const crv::SolveResult result = g_solver->solve({ &part, 1 }, [rng] { return xoshiro_next(rng); });
    if (!solved(result, { &own.model, 1 })) {
        return false;
    }
    results_of(session, index).assign(result.values.begin(), result.values.end());
    return true;
}

// Solve the inline block, together with the constraints of the object `own`, at `index`
// of the call, if it is given.
bool solve_inline(Inline& block, const Description* own_object, uint64_t session, uint32_t index, uint64_t* rng) {
    const rt_crv_model* const object = own_object != nullptr ? own_object->model : nullptr;
    // The block's variables that the class's constraints read are the class's; the
    // others are random or keep the values the caller gave.
    g_links.clear();
    block.alone.assign(block.model->variable_count, 0);
    block.values.resize(block.model->variable_count, crv::error_value);
    for (const InlineVar& var : block.vars) {
        if (const rt_crv_slot* slot = object != nullptr ? slot_of(*object, var) : nullptr) {
            g_links.push_back({ .variable = var.variable, .part = 0, .other = slot->variable });
        } else if (block.active.contains(var.key)) {
            // One variable read through two handles is two here, with no constraint of the
            // class to make them one.
            for (const InlineVar& other : block.vars) {
                if (other.variable != var.variable && other.key == var.key && other.element == var.element) {
                    fatal_report({ .kind     = ReportKind::Fatal,
                                   .headline = "inline constraints that read one random variable through two handles "
                                               "are not supported yet" });
                }
            }
            block.values[var.variable] = crv::random_value;
            block.alone[var.variable]  = 1;
        }
    }
    std::ranges::sort(g_links, {}, &crv::Link::variable);
    static constexpr uint8_t on[] = { 1 };
    // The models are given to the solver before a part refers to their ids.
    const crv::ModelId       id   = object != nullptr ? model_of(object) : crv::ModelId{};
    const crv::Part          own  = crv::part(model_of(block.model), block.values, on, g_links);
    block.solved                  = true;
    const auto draw               = [rng] { return xoshiro_next(rng); };
    if (object == nullptr) {
        const crv::SolveResult result = g_solver->solve({ &own, 1 }, draw);
        if (!solved(result, { &block.model, 1 })) {
            return false;
        }
        block.results.assign(result.values.begin(), result.values.end());
        return true;
    }
    const crv::Part        parts[]  = { crv::part(id, own_object->values, own_object->enabled), own };
    const rt_crv_model*    models[] = { object, block.model };
    const crv::SolveResult result   = g_solver->solve(parts, draw);
    if (!solved(result, models)) {
        return false;
    }
    const auto first = result.values.begin() + object->variable_count;
    results_of(session, index).assign(result.values.begin(), first);
    block.results.assign(first, result.values.end());
    return true;
}

} // namespace

extern "C" uint64_t rt_crv_solve(const rt_crv_model* model, uint64_t session, uint64_t* rng) {
    g_pending.values.resize(model->variable_count, crv::error_value);
    g_pending.enabled.resize(model->block_count, 0);
    const uint32_t index = session == 0 ? 0 : rand_object_index(session);
    // The object of a session that is being described is solved later, with the others.
    if (session != 0 && session == g_describing) {
        if (g_described_count == g_described.size()) {
            g_described.emplace_back();
        }
        Described& d = g_described[g_described_count++];
        d.model      = model;
        d.object     = rand_current(session);
        d.index      = index;
        std::swap(d.values, g_pending.values);
        std::swap(d.enabled, g_pending.enabled);
        return 1;
    }
    // Every value of a call comes from one generator (LRM 18.14.3).
    if (session != 0) {
        rng = rand_rng(session);
    }
    const Description own{ .model = model, .values = g_pending.values, .enabled = g_pending.enabled };
    return solve_object(own, session, index, rng) ? 1 : 0;
}

extern "C" void rt_crv_describe(uint64_t session) {
    g_describing      = session;
    g_described_count = 0;
}

// The objects described, in their order, so that the error reported and the values drawn
// depend on nothing else. Nothing links them, so each is solved by itself, apart from
// the one that the inline block reads.
extern "C" uint64_t rt_crv_solve_all(uint64_t session) {
    g_describing       = 0;
    uint64_t* const rng = rand_rng(session);
    for (size_t k = 0; k < g_described_count; ++k) {
        const Described&  d = g_described[k];
        const Description own{ .model = d.model, .values = d.values, .enabled = d.enabled };
        const bool        inlined =
          rand_has_inline(session) && !g_inline[session].solved && g_inline[session].object == d.object;
        if (!(inlined ? solve_inline(g_inline[session], &own, session, d.index, rng)
                      : solve_object(own, session, d.index, rng))) {
            return 0;
        }
    }
    return 1;
}

extern "C" void rt_crv_stash(uint64_t session, const rt_crv_model* model) {
    if (g_inline.size() <= session) {
        g_inline.resize(session + 1);
    }
    Inline& block = g_inline[session];
    block.model   = model;
    block.values.assign(g_pending.values.begin(), g_pending.values.end());
    block.vars.clear();
    block.active.clear();
    block.object             = 0;
    block.solved             = false;
    rand_has_inline(session) = true;
}

extern "C" void
rt_crv_var(uint64_t session, uint32_t variable, uint32_t key, uint64_t element, uint64_t object) {
    // A handle that refers to no object of the call reads state, not this variable.
    if (object == 0 || !rand_in_call(session, object)) {
        return;
    }
    Inline& block = inline_of(session);
    if (block.object != 0 && block.object != object) {
        // TODO: constraints across the objects of a call (LRM 18.5.8).
        fatal_report({ .kind     = ReportKind::Fatal,
                       .headline = "inline constraints over the random variables of two objects are not supported yet" });
    }
    block.object = object;
    block.vars.push_back({ variable, key, element });
}

// Of the object whose turn it is, if the block has its variables.
extern "C" void rt_crv_active(uint64_t session, uint32_t key, uint64_t on) {
    if (on != 0 && session != 0 && rand_has_inline(session) && g_inline[session].object == rand_current(session)) {
        g_inline[session].active.insert(key);
    }
}

extern "C" uint64_t rt_crv_rest(uint64_t session) {
    Inline& block = inline_of(session);
    if (block.solved) {
        return 1; // with the called object's constraints
    }
    return solve_inline(block, nullptr, session, 0, rand_rng(session)) ? 1 : 0;
}

extern "C" uint64_t rt_crv_has(uint64_t session, uint32_t variable) {
    return inline_of(session).alone[variable];
}

extern "C" uint64_t rt_crv_inline(uint64_t session, uint32_t variable) {
    return inline_of(session).results[variable];
}

extern "C" void
rt_crv_other(uint64_t session, uint64_t handle, uint64_t self, const char* name, const rt_loc* at) {
    if (session != 0 && handle != 0 && handle != self && rand_in_call(session, handle)) {
        // TODO: constraints across the objects of a call (LRM 18.5.8).
        fatal_report({ .kind     = ReportKind::Fatal,
                       .headline = fmt::format("a constraint that reads the random variable '{}' of another object "
                                               "of the randomize() call is not supported yet",
                                               name),
                       .loc      = at });
    }
}

extern "C" void rt_crv_claim(uint64_t session, const void* variable, const char* name) {
    if (session != 0 && !rand_claim(session, variable)) {
        // TODO: constraints across the objects of a call (LRM 18.5.8).
        fatal_report({ .kind     = ReportKind::Fatal,
                       .headline = fmt::format("a constraint on the static variable '{}' in more than one object "
                                               "of a randomize() call is not supported yet",
                                               name) });
    }
}

extern "C" uint64_t rt_crv_result(uint64_t session, uint32_t variable) {
    const std::vector<uint64_t>& values = results_of(session, session == 0 ? 0 : rand_object_index(session));
    assert(variable < values.size() && "a solved variable");
    return values[variable];
}
