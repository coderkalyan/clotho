// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The solver of the run (LRM 18), which holds each model that has been solved: a model is
// given to it on first use and serves all objects of its class. It is dropped when a run
// starts. Nothing else calls crv::Solver. Each solve allocates inside libcrv, which
// prepares it afresh; the values of the calls and the results of each object keep their
// capacity across calls, so the runtime's own vectors grow only to a larger size.
//
// A solve takes one or more parts, each one use of a model with its own values: the
// model of the class first, then one for each iteration of a `foreach`. The variables that
// name one random variable, in one part or in several, are one.

#include "RuntimeInternal.h"

#include <crv.hpp>
#include <fmt/format.h>

using namespace rt_internal;

namespace {

// A part of the solve that is being described, and where its values and links end.
struct Part {
    const rt_crv_model* model;
    crv::ModelId        id;
    uint64_t            iteration; // of the run of its foreach
    size_t              values;
    size_t              links;
    size_t              enabled; // the end of its flags in g_enabled, which those of a part before it end at too
    bool                flagged; // whether its flags are in g_enabled, or it has one block in force
};

// What the calls since rt_crv_begin gave: the parts, their values by variable, one part
// after another, and their links. The values and links after the last part's are those
// of the part that is being described.
std::vector<Part>       g_parts;
std::vector<crv::Value> g_values;
std::vector<crv::Link>  g_links;
std::vector<uint8_t>    g_enabled;    // the block flags of the parts, one after another
std::vector<uint64_t>   g_block_bits; // the flags rt_crv_block gave for the part being described
std::vector<crv::Part>  g_solved; // the parts as the solver takes them

// A named random variable, with the part and variable that first named it. `word` is the
// place of that variable among those of all parts and, once solved, its value.
struct Home {
    uint32_t key;
    uint64_t element;
    uint32_t part;
    uint32_t variable;
    uint64_t word;
};

// The random variables of a solve, all of one object, found by the key of the property and
// the element, a scalar being element 0. A table and not a map, since a call asks for each
// element of a constrained array in turn. Keys are small, two to a rand property of the
// class.
class Names {
public:
    void clear() {
        homes_.clear();
    }

    // Null if the random variable is not named.
    const Home* find(uint64_t object, uint32_t key, uint64_t element) const {
        if (key >= at_.size() || element >= at_[key].size()) {
            return nullptr;
        }
        const uint32_t at = at_[key][element];
        if (at >= homes_.size() || homes_[at].key != key || homes_[at].element != element) {
            return nullptr;
        }
        assert(object == object_ && "one object in a solve");
        return &homes_[at];
    }

    // Names a random variable that find did not give.
    void add(uint64_t object, const Home& home) {
        assert((homes_.empty() || object == object_) && "one object in a solve");
        object_ = object;
        if (at_.size() <= home.key) {
            at_.resize(home.key + 1);
        }
        std::vector<uint32_t>& of = at_[home.key];
        if (of.size() <= home.element) {
            of.resize(home.element + 1);
        }
        of[home.element] = static_cast<uint32_t>(homes_.size());
        homes_.push_back(home);
    }

    // Gives each named variable its value, from the `values` of all parts.
    void solve(std::span<const uint64_t> values) {
        for (Home& home : homes_) {
            assert(home.word < values.size() && "a solved variable");
            home.word = values[home.word];
        }
    }

private:
    std::vector<Home> homes_;
    // By key and element, the position in homes_ of the variable if it is named there.
    // An entry that an earlier solve left counts only if the home at it agrees, so that
    // clear need not visit them.
    std::vector<std::vector<uint32_t>> at_;
    uint64_t                           object_ = 0;
};
Names g_names;

// The value of the last rt_crv_result that had its random variable.
uint64_t g_result_value = 0;

// What the last solve of each object of each live randomize() call gave: [session token]
// [object of the session]; token 0 is a call without a session.
std::vector<std::vector<Names>> g_results;

// The run's one solver and the models it has been given.
std::optional<crv::Solver>                                      g_solver;
ankerl::unordered_dense::map<const rt_crv_model*, crv::ModelId> g_models;

Names& results_of(uint64_t session) {
    const uint32_t object = session == 0 ? 0 : rand_object_index(session);
    if (g_results.size() <= session) {
        g_results.resize(session + 1);
    }
    std::vector<Names>& objects = g_results[session];
    if (objects.size() <= object) {
        objects.resize(object + 1);
    }
    return objects[object];
}

void drop_solver() {
    g_solver.reset();
    g_models.clear();
}

// A variable of the part that is being described.
void set_value(uint32_t variable, crv::Value value) {
    const size_t at = (g_parts.empty() ? 0 : g_parts.back().values) + variable;
    if (g_values.size() <= at) {
        g_values.resize(at + 1, crv::error_value);
    }
    g_values[at] = value;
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

// Reports a constraint of part `part` that cannot be evaluated.
void report_invalid(uint32_t part, size_t constraint) {
    const rt_crv_model* const model = g_parts[part].model;
    assert(constraint < model->constraint_count);
    const rt_crv_constraint& c = model->constraints[constraint];
    // A part after the first is one iteration of a `foreach`.
    const std::string where =
      part == 0 ? std::string()
                : fmt::format(" in iteration {} of its foreach, counting from 0", g_parts[part].iteration);
    print_report({ .kind     = ReportKind::Error,
                   .headline = fmt::format(
                     "a constraint of block '{}' of class {} cannot be evaluated{}", c.block, model->class_name, where),
                   .loc   = c.at,
                   .notes = { "a null handle, an invalid index, a division by zero or an x or z value "
                              "(LRM 18.5.12, 18.3); randomize() returns 0" } });
}

} // namespace

extern "C" void rt_crv_begin(void) {
    g_parts.clear();
    g_values.clear();
    g_links.clear();
    g_names.clear();
    g_enabled.clear();
    g_block_bits.clear();
}

extern "C" void rt_crv_put(uint32_t variable, uint64_t value) {
    set_value(variable, crv::known(value));
}

extern "C" void rt_crv_block(uint32_t word, uint64_t bits) {
    if (g_block_bits.size() <= word) {
        g_block_bits.resize(word + 1, ~uint64_t{ 0 });
    }
    g_block_bits[word] = bits;
}

extern "C" void rt_crv_ref(uint32_t variable,
                           uint64_t object,
                           uint32_t key,
                           uint64_t element,
                           uint32_t active,
                           uint64_t value) {
    if (const Home* const home = g_names.find(object, key, element)) {
        g_links.push_back({ .variable = variable, .part = home->part, .other = home->variable });
        return;
    }
    const size_t start = g_parts.empty() ? 0 : g_parts.back().values;
    g_names.add(object, { key, element, static_cast<uint32_t>(g_parts.size()), variable, start + variable });
    set_value(variable, active != 0 ? crv::random_value : crv::known(value));
}

extern "C" void rt_crv_part(const rt_crv_model* model, uint64_t iteration) {
    const crv::ModelId id = model_of(model);
    const Part         before = g_parts.empty() ? Part{} : g_parts.back();
    g_values.resize(before.values + model->variable_count, crv::error_value);
    std::ranges::sort(g_links.begin() + before.links, g_links.end(), {}, &crv::Link::variable);
    // A model of one block with no flags given is that block in force, which needs no storage.
    const bool flagged = model->block_count != 1 || !g_block_bits.empty();
    if (flagged) {
        for (uint32_t k = 0; k < model->block_count; ++k) {
            const size_t word = k / 64;
            const bool   on   = word >= g_block_bits.size() || ((g_block_bits[word] >> (k % 64)) & 1) != 0;
            g_enabled.push_back(on ? 1 : 0);
        }
    }
    g_block_bits.clear();
    g_parts.push_back({ model, id, iteration, g_values.size(), g_links.size(), g_enabled.size(), flagged });
}

extern "C" uint64_t rt_crv_holds(const rt_crv_model* model) {
    const crv::ModelId id    = model_of(model);
    const size_t       start = g_parts.empty() ? 0 : g_parts.back().values;
    g_values.resize(start + model->variable_count, crv::error_value);
    assert(model->block_count == 1 && "a guard has one block, in force");
    static constexpr uint8_t enabled[] = { 1 };
    const crv::Part          part      = crv::part(id, std::span(g_values).subspan(start), enabled);
    // With no random variable the solver draws nothing.
    const crv::SolveResult result = g_solver->solve({ &part, 1 }, [] { return uint64_t{ 0 }; });
    g_values.resize(start);
    switch (result.status) {
        case crv::Status::Solved:
            return 1;
        case crv::Status::NoSolution:
        case crv::Status::InvalidConstraint:
            return 0;
        case crv::Status::LimitReached:
        case crv::Status::InternalError:
            break;
    }
    fatal_report({ .kind     = ReportKind::Internal,
                   .headline = fmt::format("the constraint solver failed on a guard of class {}: {}",
                                           model->class_name,
                                           g_solver->error() != nullptr ? g_solver->error() : "") });
}

extern "C" uint64_t rt_crv_solve(uint64_t session, uint64_t* rng) {
    static constexpr uint8_t in_force[] = { 1 };
    g_solved.clear();
    Part before{};
    for (const Part& p : g_parts) {
        const std::span<const uint8_t> enabled =
          p.flagged ? std::span<const uint8_t>(g_enabled).subspan(before.enabled, p.enabled - before.enabled)
                    : std::span<const uint8_t>(in_force);
        g_solved.push_back(crv::part(p.id,
                                     std::span(g_values).subspan(before.values, p.values - before.values),
                                     enabled,
                                     std::span(g_links).subspan(before.links, p.links - before.links)));
        before = p;
    }
    const rt_crv_model* const model  = g_parts.front().model;
    const crv::SolveResult    result = g_solver->solve(g_solved, [rng] { return xoshiro_next(rng); });
    switch (result.status) {
        case crv::Status::Solved:
            g_names.solve(result.values);
            std::swap(results_of(session), g_names); // cleared by the next rt_crv_begin
            return 1;
        case crv::Status::NoSolution:
            return 0;
        case crv::Status::InvalidConstraint:
            report_invalid(result.part, result.constraint.index);
            return 0;
        case crv::Status::LimitReached:
            fatal_report({ .kind     = ReportKind::Fatal,
                           .headline = fmt::format("randomize() of class {}: the solver reached its limit without "
                                                   "finding or ruling out a solution",
                                                   model->class_name) });
        case crv::Status::InternalError:
            break;
    }
    fatal_report({ .kind     = ReportKind::Internal,
                   .headline = fmt::format("the constraint solver failed in randomize() of class {}: {}",
                                           model->class_name,
                                           g_solver->error() != nullptr ? g_solver->error() : "") });
}

extern "C" uint64_t rt_crv_result(uint64_t session, uint64_t object, uint32_t key, uint64_t element) {
    const Home* const home = results_of(session).find(object, key, element);
    if (home == nullptr) {
        return 0;
    }
    g_result_value = home->word;
    return 1;
}

extern "C" uint64_t rt_crv_value([[maybe_unused]] uint64_t found) {
    assert(found == 1 && "a value the solve had");
    return g_result_value;
}
