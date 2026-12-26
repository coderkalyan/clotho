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

#include "RandcOrder.h"
#include "RuntimeInternal.h"

#include <crv.hpp>
#include <fmt/format.h>

using namespace rt_internal;

namespace {

// A variable of a model that stands for a random variable which another model may have
// too: an element of an object's `rand` property, or a static variable.
struct Ref {
    uint32_t    variable = 0;
    uint32_t    key      = 0; // of the property, as the session's (rand_key)
    uint64_t    element  = 0;
    uint64_t    object   = 0;       // the handle it was read through; 0 for the object's own static
    const void* shared   = nullptr; // a static variable's address
};

// A randc variable of a model, and what it keeps between calls.
struct Randc {
    uint32_t       variable = 0;
    CrvCycleState* state    = nullptr;
};

// What one object, or the inline block of a call, says about itself to a solve.
struct Part {
    const rt_crv_model*     model  = nullptr;
    uint64_t                object = 0; // whose constraints these are; 0 for std::randomize
    uint32_t                index  = 0; // of the object in the call
    std::vector<crv::Value> values;     // by variable
    std::vector<uint8_t>    enabled;    // by block
    std::vector<Ref>        refs;
    std::vector<Randc>      cycles;
    // What the solve came to, by variable: the values, and the handle to store through
    // for a variable that only a part that names it declares, else 0.
    std::vector<uint64_t> results;
    std::vector<uint64_t> targets;
};

// What the calls since rt_crv_begin said.
Part g_pending;

// The results of the last solve of each object of each live randomize() call: [session
// token][object of the session]; token 0 is a call without a session.
struct Kept {
    std::vector<uint64_t> values;
    std::vector<uint64_t> targets;
};
std::vector<std::vector<Kept>> g_results;

// The inline block of a live call (rt_crv_stash), by session token.
struct Inline {
    Part part;
    bool solved = false;
};
std::vector<Inline> g_inline;

// The objects of the session that is being described, in the order of its walk.
std::vector<Part> g_described; // the first g_described_count, kept for their memory
size_t            g_described_count = 0;
uint64_t          g_describing      = 0; // the session, between rt_crv_describe and rt_crv_solve_all

// The elements that are random in the call, as the objects said: 64 to an entry, by
// object, key and word.
using ActiveWord = std::pair<uint64_t, std::pair<uint32_t, uint64_t>>;
ankerl::unordered_dense::map<ActiveWord, uint64_t> g_active;

// The causes of approximate values that have been warned of, by model.
ankerl::unordered_dense::map<const rt_crv_model*, uint32_t> g_warned;

// The run's one solver and the models it has been given.
std::optional<crv::Solver>                                        g_solver;
ankerl::unordered_dense::map<const rt_crv_model*, crv::ModelId> g_models;

Kept& kept(uint64_t session, uint32_t object) {
    if (g_results.size() <= session) {
        g_results.resize(session + 1);
    }
    std::vector<Kept>& objects = g_results[session];
    if (objects.size() <= object) {
        objects.resize(object + 1);
    }
    return objects[object];
}

Inline& inline_of(uint64_t session) {
    assert(session != 0 && rand_has_inline(session) && "a stashed inline block");
    return g_inline[session];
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

// What a report about `model` names.
std::string call_of(const rt_crv_model& model) {
    return *model.class_name == '\0' ? std::string("std::randomize()")
                                     : fmt::format("randomize() of class {}", model.class_name);
}

// Say once for each model and cause that a call's values may not be as likely as the
// constraints ask (they are legal in any case).
void warn_approximate(const rt_crv_model& model, uint32_t causes) {
    uint32_t& warned = g_warned[&model];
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
                warn_approximate(*model, result.approximate);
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

// The key of a static variable, which its address identifies.
constexpr uint32_t shared_key = UINT32_MAX;

// A variable of a part, as the random variable it stands for.
struct Declaration {
    uint32_t variable;
    uint64_t object; // or the address of a static variable
    uint32_t key;
    uint64_t element;
    const Ref* ref; // null for a variable of the object's own model
};
struct Declared {
    uint32_t part;
    uint32_t variable;
};
using Element = std::pair<uint64_t, std::pair<uint32_t, uint64_t>>;

// What the solves of each live randomize() call drew from, by session token and state:
// the value of rt_crv_cycled.
std::vector<ankerl::unordered_dense::map<const void*, uint64_t>> g_cycled;
std::vector<crv::Cycle>                                          g_cycles;

// A randc variable that no constraint of its object may name (rt_crv_free).
struct Free {
    uint64_t* state = nullptr;
    uint32_t  last  = 0;
};
std::vector<Free> g_free; // until the next solve

auto& cycled_in(uint64_t session) {
    if (g_cycled.size() <= session) {
        g_cycled.resize(session + 1);
    }
    return g_cycled[session];
}

// Buffers of solve_parts, kept for their memory.
std::vector<Declaration>                       g_declarations;
ankerl::unordered_dense::map<Element, Declared> g_declared;
std::vector<std::vector<crv::Link>>            g_links; // by part
std::vector<uint32_t>                          g_group; // by part: an earlier one it is solved with
std::vector<crv::Part>                         g_parts;
std::vector<const rt_crv_model*>               g_part_models;
std::vector<crv::Link>                         g_group_links;
std::vector<uint32_t>                          g_members;

uint32_t group_of(uint32_t part) {
    while (g_group[part] != part) {
        part = g_group[part] = g_group[g_group[part]];
    }
    return part;
}

bool random_element(uint64_t object, uint32_t key, uint64_t element) {
    const auto it = g_active.find(ActiveWord{ object, { key, element / 64 } });
    return it != g_active.end() && (it->second >> (element % 64) & 1) != 0;
}

// Link the variables of `parts` that stand for one random variable, to the first that
// does. One that only parts which name it declare is made random if its object says
// so, and left to the first of them to store.
void link_parts(std::span<Part* const> parts, uint64_t session) {
    g_declared.clear();
    g_links.resize(std::max(g_links.size(), parts.size()));
    g_group.resize(parts.size());
    const auto in_call = [&](uint64_t object, const Part& part) {
        return object == part.object || (session != 0 && rand_in_call(session, object));
    };
    for (uint32_t p = 0; p < parts.size(); ++p) {
        Part& part = *parts[p];
        g_group[p] = p;
        g_links[p].clear();
        part.values.resize(part.model->variable_count, crv::error_value);
        part.enabled.resize(part.model->block_count, 0);
        part.targets.assign(part.model->variable_count, 0);
        g_declarations.clear();
        for (uint32_t k = 0; k < part.model->slot_count; ++k) {
            const rt_crv_slot& slot = part.model->slots[k];
            if ((slot.key & 1) == 0) { // a static one is in the references
                g_declarations.push_back({ slot.variable, part.object, slot.key, slot.element, nullptr });
            }
        }
        for (const Ref& ref : part.refs) {
            if (ref.object != 0 && !in_call(ref.object, part)) {
                continue; // state, with the value the part gave
            }
            if (ref.shared != nullptr) {
                // Every object leaves it to the solve, unless an argument of
                // std::randomize has it.
                if (session != 0 && !rand_claim(session, ref.shared)) {
                    fatal_report({ .kind     = ReportKind::Fatal,
                                   .headline = "a constraint on a static variable that is an argument of "
                                               "std::randomize() is not supported yet" });
                }
                g_declarations.push_back({ ref.variable,
                                           reinterpret_cast<uint64_t>(ref.shared),
                                           shared_key,
                                           ref.element,
                                           ref.object != 0 ? &ref : nullptr });
            } else {
                g_declarations.push_back({ ref.variable, ref.object, ref.key, ref.element, &ref });
            }
        }
        std::ranges::sort(g_declarations, {}, &Declaration::variable);
        for (const Declaration& d : g_declarations) {
            const auto [it, fresh] =
              g_declared.try_emplace(Element{ d.object, { d.key, d.element } }, Declared{ p, d.variable });
            if (!fresh) {
                const Declared first = it->second;
                g_links[p].push_back({ .variable = d.variable, .part = first.part, .other = first.variable });
                // The root of a group is its first part.
                const uint32_t a = group_of(p);
                const uint32_t b = group_of(first.part);
                g_group[std::max(a, b)] = std::min(a, b);
                // The object's own assignment stores it.
                if (d.ref == nullptr) {
                    parts[first.part]->targets[first.variable] = 0;
                }
                continue;
            }
            if (d.ref != nullptr && random_element(d.ref->object, d.ref->key, d.ref->element)) {
                part.values[d.variable]  = crv::random_value;
                part.targets[d.variable] = d.ref->object;
            }
        }
    }
}

// Solve `parts`, those that are linked together and each group by itself, in the order
// of their first parts, so that the error reported and the values drawn depend on
// nothing else. False if one has no values.
// Draw the randc variables of `parts`, all of them together and before the rest
// (LRM 18.4.2), and then those that only their object has, which a solve without a
// solution leaves drawn too (LRM note 159).
bool draw_cycles(std::span<Part* const> parts, uint64_t session, uint64_t* rng) {
    const auto linked = [](uint32_t part, uint32_t variable) {
        return std::ranges::binary_search(g_links[part], variable, {}, &crv::Link::variable);
    };
    g_parts.clear();
    g_part_models.clear();
    g_cycles.clear();
    for (uint32_t p = 0; p < parts.size(); ++p) {
        const Part& part = *parts[p];
        g_parts.push_back(crv::part(model_of(part.model), part.values, part.enabled, g_links[p]));
        g_part_models.push_back(part.model);
        // A linked variable is that of an earlier part, which has the cycle.
        for (const Randc& randc : part.cycles) {
            if (!linked(p, randc.variable)) {
                g_cycles.push_back({ .part = p, .variable = randc.variable, .state = randc.state });
            }
        }
    }
    if (!g_cycles.empty()) {
        const crv::SolveResult drawn = g_solver->cycle(g_parts, g_cycles, [rng] { return xoshiro_next(rng); });
        if (!solved(drawn, g_part_models)) {
            return false;
        }
        auto value = drawn.values.begin();
        for (uint32_t p = 0; p < parts.size(); ++p) {
            Part& part = *parts[p];
            for (const Randc& randc : part.cycles) {
                if (!linked(p, randc.variable) && part.values[randc.variable].kind == crv::random_value.kind) {
                    part.values[randc.variable] = crv::known(value[randc.variable]);
                    cycled_in(session)[randc.state] = 1;
                }
            }
            value += part.model->variable_count;
        }
    }
    for (const Free& f : g_free) {
        if (const auto [it, fresh] = cycled_in(session).try_emplace(f.state, 0); fresh) {
            it->second = 2 + uint64_t{ rt_randc_next(f.state, f.last, rng) };
        }
    }
    return true;
}

bool solve_parts(std::span<Part* const> parts, uint64_t session, uint64_t* rng) {
    link_parts(parts, session);
    const bool drawn = draw_cycles(parts, session, rng);
    g_free.clear();
    if (!drawn) {
        return false;
    }
    for (uint32_t p = 0; p < parts.size(); ++p) {
        // The models are given to the solver before a part refers to their ids.
        (void)model_of(parts[p]->model);
        g_group[p] = group_of(p);
    }
    for (uint32_t first = 0; first < parts.size(); ++first) {
        // The first part of a group is its root.
        if (g_group[first] != first) {
            continue;
        }
        g_members.clear();
        for (uint32_t p = first; p < parts.size(); ++p) {
            if (g_group[p] == first) {
                g_members.push_back(p);
            }
        }
        g_parts.clear();
        g_part_models.clear();
        g_group_links.clear();
        for (const uint32_t p : g_members) {
            for (crv::Link link : g_links[p]) {
                link.part = static_cast<uint32_t>(std::ranges::lower_bound(g_members, link.part) - g_members.begin());
                g_group_links.push_back(link);
            }
        }
        size_t at = 0;
        for (const uint32_t p : g_members) {
            const Part& part = *parts[p];
            g_parts.push_back(crv::part(model_of(part.model),
                                        part.values,
                                        part.enabled,
                                        std::span(g_group_links).subspan(at, g_links[p].size())));
            g_part_models.push_back(part.model);
            at += g_links[p].size();
        }
        const crv::SolveResult result = g_solver->solve(g_parts, [rng] { return xoshiro_next(rng); });
        if (!solved(result, g_part_models)) {
            return false;
        }
        auto values = result.values.begin();
        for (const uint32_t p : g_members) {
            const auto end = values + parts[p]->model->variable_count;
            parts[p]->results.assign(values, end);
            values = end;
        }
    }
    return true;
}

// Give what the solve of `part` came to to the object it is of.
void keep(const Part& part, uint64_t session) {
    Kept& k = kept(session, part.index);
    k.values.assign(part.results.begin(), part.results.end());
    k.targets.assign(part.targets.begin(), part.targets.end());
}

std::vector<Part*>    g_solved; // the parts of a solve
std::vector<uint64_t> g_soft_order;
// The described part of each object that has one.
ankerl::unordered_dense::map<uint64_t, Part*> g_part_of;

} // namespace

extern "C" void rt_crv_begin(uint64_t object) {
    g_pending.object = object;
    g_pending.values.clear();
    g_pending.enabled.clear();
    g_pending.refs.clear();
    g_pending.cycles.clear();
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

extern "C" void rt_crv_ref(uint32_t variable, uint64_t object, uint32_t key, uint64_t element) {
    g_pending.refs.push_back({ .variable = variable, .key = key, .element = element, .object = object });
}

extern "C" void
rt_crv_static(uint32_t variable, const void* shared, uint64_t element, uint64_t object, uint32_t key) {
    g_pending.refs.push_back(
      { .variable = variable, .key = key, .element = element, .object = object, .shared = shared });
}

extern "C" void rt_crv_cycle(uint32_t variable, uint64_t* state) {
    static_assert(sizeof(CrvCycleState) == sizeof(RandcState));
    g_pending.cycles.push_back({ variable, reinterpret_cast<CrvCycleState*>(state) });
}

extern "C" uint64_t rt_crv_cycled(uint64_t session, const uint64_t* state) {
    if (session >= g_cycled.size()) {
        return 0;
    }
    const auto it = g_cycled[session].find(state);
    return it == g_cycled[session].end() ? 0 : it->second;
}

extern "C" void rt_crv_free(uint64_t session, uint64_t* state, uint32_t last, uint64_t on) {
    (void)session;
    if (on != 0) {
        g_free.push_back({ state, last });
    }
}

extern "C" void rt_crv_active(uint64_t session, uint32_t key, uint64_t word, uint64_t bits, uint64_t object) {
    (void)session;
    if (bits != 0) {
        g_active[{ object, { key, word } }] = bits;
    }
}

extern "C" uint64_t rt_crv_solve(const rt_crv_model* model, uint64_t session, uint64_t* rng) {
    g_pending.model = model;
    g_pending.index = session == 0 ? 0 : rand_object_index(session);
    // The object of a session that is being described is solved later, with the others.
    if (session != 0 && session == g_describing) {
        if (g_described_count == g_described.size()) {
            g_described.emplace_back();
        }
        std::swap(g_described[g_described_count++], g_pending);
        return 1;
    }
    // Every value of a call comes from one generator (LRM 18.14.3).
    if (session != 0) {
        rng = rand_rng(session);
    }
    Part* const own = &g_pending;
    cycled_in(session).clear();
    const bool  ok  = solve_parts({ &own, 1 }, session, rng);
    if (ok) {
        keep(g_pending, session);
    }
    g_active.clear();
    return ok ? 1 : 0;
}

extern "C" void rt_crv_describe(uint64_t session) {
    g_describing      = session;
    g_described_count = 0;
    cycled_in(session).clear();
    g_active.clear();
}

extern "C" uint64_t rt_crv_solve_all(uint64_t session) {
    g_describing = 0;
    g_solved.clear();
    g_part_of.clear();
    for (size_t k = 0; k < g_described_count; ++k) {
        g_part_of.emplace(g_described[k].object, &g_described[k]);
    }
    // The solver gives the soft constraints of a later part the higher priority.
    rand_soft_order(session, g_soft_order);
    for (const uint64_t object : g_soft_order) {
        if (const auto it = g_part_of.find(object); it != g_part_of.end()) {
            g_solved.push_back(it->second);
        }
    }
    assert(g_solved.size() == g_described_count && "each described object is one of the call");
    Inline* const block = rand_has_inline(session) && !g_inline[session].solved ? &g_inline[session] : nullptr;
    if (block != nullptr) {
        g_solved.push_back(&block->part); // of the highest priority
    }
    if (!solve_parts(g_solved, session, rand_rng(session))) {
        return 0;
    }
    for (size_t k = 0; k < g_described_count; ++k) {
        keep(g_described[k], session);
    }
    if (block != nullptr) {
        block->solved = true;
    }
    return 1;
}

extern "C" void rt_crv_stash(uint64_t session, const rt_crv_model* model) {
    if (g_inline.size() <= session) {
        g_inline.resize(session + 1);
    }
    Inline& block      = g_inline[session];
    block.part         = g_pending;
    block.part.model   = model;
    block.part.enabled = { 1 };
    block.solved       = false;
    cycled_in(session).clear();
    rand_has_inline(session) = true;
}

extern "C" uint64_t rt_crv_rest(uint64_t session) {
    Inline& block = inline_of(session);
    if (block.solved) {
        return 1; // with the objects' constraints
    }
    Part* const own = &block.part;
    return solve_parts({ &own, 1 }, session, rand_rng(session)) ? 1 : 0;
}

extern "C" uint64_t rt_crv_has(uint64_t session, uint32_t variable) {
    return inline_of(session).part.targets[variable];
}

extern "C" uint64_t rt_crv_inline(uint64_t session, uint32_t variable) {
    return inline_of(session).part.results[variable];
}

extern "C" uint64_t rt_crv_target(uint64_t session, uint32_t variable) {
    return kept(session, session == 0 ? 0 : rand_object_index(session)).targets[variable];
}

extern "C" uint64_t rt_crv_result(uint64_t session, uint32_t variable) {
    const std::vector<uint64_t>& values = kept(session, session == 0 ? 0 : rand_object_index(session)).values;
    assert(variable < values.size() && "a solved variable");
    return values[variable];
}
