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

// The run's one solver and the models it has been given.
std::optional<crv::Solver>                                        g_solver;
ankerl::unordered_dense::map<const rt_crv_model*, crv::ModelId> g_models;

std::vector<uint64_t>& results_of(uint64_t session) {
    const uint32_t object = session == 0 ? 0 : rand_object_index(session);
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

extern "C" uint64_t rt_crv_solve(const rt_crv_model* model, uint64_t session, uint64_t* rng) {
    const crv::ModelId id = model_of(model);
    g_pending.values.resize(model->variable_count, crv::error_value);
    g_pending.enabled.resize(model->block_count, 0);
    const crv::Part        part   = crv::part(id, g_pending.values, g_pending.enabled);
    const crv::SolveResult result = g_solver->solve({ &part, 1 }, [rng] { return xoshiro_next(rng); });
    switch (result.status) {
        case crv::Status::Solved:
            results_of(session).assign(result.values.begin(), result.values.end());
            return 1;
        case crv::Status::NoSolution:
            return 0;
        case crv::Status::InvalidConstraint: {
            assert(result.constraint.index < model->constraint_count);
            const rt_crv_constraint& c = model->constraints[result.constraint.index];
            print_report({ .kind     = ReportKind::Error,
                           .headline = fmt::format("a constraint of block '{}' of class {} cannot be evaluated",
                                                   c.block,
                                                   model->class_name),
                           .loc      = c.at,
                           .notes    = { "a null handle, an invalid index, a division by zero or an x or z value "
                                         "(LRM 18.5.12, 18.3); randomize() returns 0" } });
            return 0;
        }
        case crv::Status::LimitReached:
            fatal_report({ .kind     = ReportKind::Fatal,
                           .headline = fmt::format("randomize() of class {}: the solver reached its limit without "
                                                   "finding or ruling out a solution",
                                                   model->class_name) });
        // No model has a `solve before`, which lowering refuses.
        case crv::Status::CircularOrder:
        case crv::Status::InternalError:
            break;
    }
    fatal_report({ .kind     = ReportKind::Internal,
                   .headline = fmt::format("the constraint solver failed in randomize() of class {}: {}",
                                           model->class_name,
                                           g_solver->error() != nullptr ? g_solver->error() : "") });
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
    const std::vector<uint64_t>& values = results_of(session);
    assert(variable < values.size() && "a solved variable");
    return values[variable];
}
