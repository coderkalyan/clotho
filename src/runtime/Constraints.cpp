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
//
// Where constraints use the size of a rand dynamic array or queue, an object takes several
// solves (LRM 18.4, 18.5.7.1). A solve chooses the sizes of the arrays whose constraints read
// no element of an array without a size, leaving out every constraint that does; the next
// describes the parts again, with those sizes. Only the sizes are kept from one to the next.
// The last solves all constraints.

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

// The size of a rand dynamic array or queue of the object, of the key of the property: the
// part and variable that first named it. `word` is the place of that variable among those
// of all parts.
struct SizeHome {
    uint32_t key;
    uint32_t part;
    uint32_t variable;
    size_t   word;
    bool     active;
    uint32_t current; // the elements the array holds
};

// What a block of a part does with the array of `key`.
struct Use {
    uint32_t part;
    uint32_t block;
    uint32_t key;
};

using Sizes = std::vector<std::pair<uint32_t, uint32_t>>; // key and size

// What the calls since rt_crv_begin said about sizes (rt_crv_size_ref, rt_crv_use).
std::vector<SizeHome>                      g_size_homes;
std::vector<Use>                           g_needs;
std::vector<Use>                           g_sets;
std::vector<std::pair<uint32_t, uint32_t>> g_pending; // keys
std::vector<std::pair<uint32_t, uint32_t>> g_dropped; // part and block
// The sizes chosen so far for the object, kept from one of its solves to the next.
Sizes                g_chosen;
std::vector<uint8_t> g_block_flags; // of all parts, in a solve with sizes

// The value of the last rt_crv_result that had its random variable.
uint64_t g_result_value = 0;

// What the last solve of each object of each live randomize() call gave: [session token]
// [object of the session]; token 0 is a call without a session.
struct Results {
    Names names;
    Sizes sizes;
};
std::vector<std::vector<Results>> g_results;

// The greatest size the solver may give an array: a larger one is taken for a missing
// constraint.
constexpr uint32_t kSizeLimit = 1u << 24;

// The run's one solver and the models it has been given.
std::optional<crv::Solver>                                      g_solver;
ankerl::unordered_dense::map<const rt_crv_model*, crv::ModelId> g_models;

Results& results_of(uint64_t session) {
    const uint32_t object = session == 0 ? 0 : rand_object_index(session);
    if (g_results.size() <= session) {
        g_results.resize(session + 1);
    }
    std::vector<Results>& objects = g_results[session];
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

const uint32_t* chosen(uint32_t key) {
    for (const auto& [other, size] : g_chosen) {
        if (other == key) {
            return &size;
        }
    }
    return nullptr;
}

// The name of the array of `set`, one of g_sets.
std::string_view array_name(const Use& set) {
    size_t before = 0;
    for (const Use& other : g_sets) {
        if (&other == &set) {
            break;
        }
        before += other.part == set.part && other.block == set.block ? 1 : 0;
    }
    std::string_view names = g_parts[set.part].model->constraints[set.block].arrays;
    for (; before != 0; --before) {
        names.remove_prefix(names.find(',') + 1);
    }
    return names.substr(0, names.find(','));
}

// The sizes a solve was given, for the report of its failure.
std::string chosen_note() {
    std::string note = "with the sizes chosen first:";
    for (const auto& [key, size] : g_chosen) {
        const auto set = std::ranges::find(g_sets, key, &Use::key);
        assert(set != g_sets.end() && "a chosen size is used by a constraint");
        note += fmt::format(" {} = {}", array_name(*set), size);
    }
    return note + " (LRM 18.5.7.1)";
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
    std::vector<std::string> notes{ "a null handle, an invalid index, a division by zero or an x or z value "
                                    "(LRM 18.5.12, 18.3); randomize() returns 0" };
    if (!g_chosen.empty()) {
        notes.push_back(chosen_note());
    }
    print_report({ .kind     = ReportKind::Error,
                   .headline = fmt::format(
                     "a constraint of block '{}' of class {} cannot be evaluated{}", c.block, model->class_name, where),
                   .loc   = c.at,
                   .notes = std::move(notes) });
}

// Solves the parts with the block flags `flags`, one for each block of each part in turn, or
// with those of rt_crv_part where that is empty.
crv::SolveResult solve_parts(std::span<const uint8_t> flags, uint64_t* rng) {
    static constexpr uint8_t in_force[] = { 1 };
    g_solved.clear();
    Part   before{};
    size_t at = 0;
    for (const Part& p : g_parts) {
        std::span<const uint8_t> enabled =
          p.flagged ? std::span<const uint8_t>(g_enabled).subspan(before.enabled, p.enabled - before.enabled)
                    : std::span<const uint8_t>(in_force);
        if (!flags.empty()) {
            enabled = flags.subspan(at, p.model->block_count);
            at += p.model->block_count;
        }
        g_solved.push_back(crv::part(p.id,
                                     std::span(g_values).subspan(before.values, p.values - before.values),
                                     enabled,
                                     std::span(g_links).subspan(before.links, p.links - before.links)));
        before = p;
    }
    return g_solver->solve(g_solved, [rng] { return xoshiro_next(rng); });
}

// Returns for a solve that did not succeed: 0, after its report, or a fatal one.
uint64_t failed(const crv::SolveResult& result) {
    const rt_crv_model* const model = g_parts.front().model;
    switch (result.status) {
        case crv::Status::NoSolution:
            // The choice of sizes can leave the constraints without one (LRM 18.5.7.1).
            if (!g_chosen.empty()) {
                print_report({ .kind     = ReportKind::Warning,
                               .headline = fmt::format("randomize() of class {} found no solution and returns 0",
                                                       model->class_name),
                               .notes    = { chosen_note() } });
            }
            return 0;
        case crv::Status::InvalidConstraint:
            report_invalid(result.part, result.constraint.index);
            return 0;
        case crv::Status::LimitReached:
            fatal_report({ .kind     = ReportKind::Fatal,
                           .headline = fmt::format("randomize() of class {}: the solver reached its limit without "
                                                   "a solution",
                                                   model->class_name) });
        case crv::Status::Solved:
        case crv::Status::InternalError:
            break;
    }
    fatal_report({ .kind     = ReportKind::Internal,
                   .headline = fmt::format("randomize() of class {}: the constraint solver failed: {}",
                                           model->class_name,
                                           g_solver->error() != nullptr ? g_solver->error() : "") });
}

// One solve of an object whose constraints use sizes: 1 if it solved all constraints, 2 if it
// chose sizes, so that the parts are to be described again, 0 if it failed.
uint64_t solve_sized(uint64_t session, uint64_t* rng) {
    // The flags of all blocks of all parts, and where each part's begin.
    g_block_flags.clear();
    std::vector<size_t> starts;
    size_t              before = 0;
    for (const Part& p : g_parts) {
        starts.push_back(g_block_flags.size());
        if (p.flagged) {
            g_block_flags.insert(g_block_flags.end(), g_enabled.begin() + before, g_enabled.begin() + p.enabled);
        } else {
            g_block_flags.push_back(1);
        }
        before = p.enabled;
    }
    const auto flag = [&](const Use& use) -> uint8_t& { return g_block_flags[starts[use.part] + use.block]; };
    // Whether a constraint in force uses the size: a block that is off, or whose state guard is
    // false, does not (LRM 18.5.12, 18.9).
    const auto in_force = [&](const Use& set) {
        return (flag(set) & 1) != 0 && std::ranges::find(g_dropped, std::pair(set.part, set.block)) == g_dropped.end();
    };
    const auto home_of = [](uint32_t key) {
        const auto home = std::ranges::find(g_size_homes, key, &SizeHome::key);
        return home == g_size_homes.end() ? nullptr : &*home;
    };
    const auto has = [](const std::vector<uint32_t>& keys, uint32_t key) {
        return std::ranges::find(keys, key) != keys.end();
    };
    // The arrays that get a size from a solve and have none yet.
    std::vector<uint32_t> unfixed;
    for (const Use& set : g_sets) {
        const SizeHome* const home = home_of(set.key);
        assert(home != nullptr && "a used size is named");
        if (home->active && chosen(set.key) == nullptr && !has(unfixed, set.key) && in_force(set)) {
            unfixed.push_back(set.key);
        }
    }
    // The others keep their size (LRM 18.4).
    for (const SizeHome& home : g_size_homes) {
        if (chosen(home.key) == nullptr && !has(unfixed, home.key)) {
            g_values[home.word] = crv::known(home.current);
        }
    }
    if (unfixed.empty()) {
        const crv::SolveResult result = solve_parts(g_block_flags, rng);
        if (result.status != crv::Status::Solved) {
            return failed(result);
        }
        g_names.solve(result.values);
        Results& results = results_of(session);
        std::swap(results.names, g_names); // cleared by the next rt_crv_begin
        results.sizes = g_chosen;
        return 1;
    }
    // A foreach over an array without a size can use the size of another, which waits too.
    std::vector<uint32_t> blocked = unfixed;
    std::vector<uint32_t> waits;
    for (size_t k = 0; k < blocked.size(); ++k) {
        for (const auto& [over, of] : g_pending) {
            if (over == blocked[k] && chosen(of) == nullptr) {
                waits.push_back(of);
                if (!has(blocked, of)) {
                    blocked.push_back(of);
                }
            }
        }
    }
    for (const Use& need : g_needs) {
        if (has(blocked, need.key)) {
            flag(need) |= 2; // left out of this solve
        }
    }
    // A size is chosen when every constraint in force that uses it takes part.
    std::vector<uint32_t> ready;
    for (const uint32_t key : unfixed) {
        const bool all = std::ranges::all_of(
          g_sets, [&](const Use& set) { return set.key != key || !in_force(set) || (flag(set) & 2) == 0; });
        if (all && !has(waits, key)) {
            ready.push_back(key);
        }
    }
    for (uint8_t& f : g_block_flags) {
        f = f == 1 ? 1 : 0;
    }
    const rt_crv_model* const model = g_parts.front().model;
    if (ready.empty()) {
        fatal_report(
          { .kind     = ReportKind::Internal,
            .headline = fmt::format("randomize() of class {}: no array size can be chosen first", model->class_name) });
    }
    const crv::SolveResult result = solve_parts(g_block_flags, rng);
    if (result.status != crv::Status::Solved) {
        return failed(result);
    }
    for (const uint32_t key : ready) {
        const uint64_t size = result.values[home_of(key)->word];
        if (size > kSizeLimit) {
            const Use& set = *std::ranges::find(g_sets, key, &Use::key);
            fatal_report({ .kind     = ReportKind::Fatal,
                           .headline = fmt::format("randomize() of class {}: the size {} chosen for the rand array "
                                                   "'{}' is above the limit of {} elements",
                                                   model->class_name,
                                                   size,
                                                   array_name(set),
                                                   kSizeLimit),
                           .loc      = g_parts[set.part].model->constraints[set.block].at,
                           .notes    = { "a size may be any value its constraints allow (LRM 18.4); give it a "
                                         "smaller upper bound" } });
        }
        g_chosen.emplace_back(key, static_cast<uint32_t>(size));
    }
    return 2;
}

} // namespace

extern "C" void rt_crv_begin(uint32_t first) {
    if (first != 0) {
        g_chosen.clear();
    }
    g_size_homes.clear();
    g_needs.clear();
    g_sets.clear();
    g_pending.clear();
    g_dropped.clear();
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

extern "C" void rt_crv_size_ref(uint32_t variable, uint64_t, uint32_t key, uint32_t active, uint64_t current) {
    const auto home = std::ranges::find(g_size_homes, key, &SizeHome::key);
    if (home != g_size_homes.end()) {
        g_links.push_back({ .variable = variable, .part = home->part, .other = home->variable });
        return;
    }
    const size_t start = g_parts.empty() ? 0 : g_parts.back().values;
    g_size_homes.push_back({ .key      = key,
                             .part     = static_cast<uint32_t>(g_parts.size()),
                             .variable = variable,
                             .word     = start + variable,
                             .active   = active != 0,
                             .current  = static_cast<uint32_t>(current) });
    const uint32_t* const size = chosen(key);
    set_value(variable, size != nullptr ? crv::known(*size) : active != 0 ? crv::random_value : crv::known(current));
}

extern "C" void rt_crv_use(uint32_t kind, uint32_t a, uint32_t b) {
    if (kind == RT_CRV_PENDING) {
        g_pending.emplace_back(a, b);
        return;
    }
    assert(!g_parts.empty() && "a use of the part described last");
    const auto part = static_cast<uint32_t>(g_parts.size() - 1);
    switch (kind) {
        case RT_CRV_NEEDS:
            g_needs.push_back({ part, a, b });
            return;
        case RT_CRV_SETS:
            g_sets.push_back({ part, a, b });
            return;
        case RT_CRV_DROP:
            g_dropped.emplace_back(part, a);
            return;
    }
}

extern "C" uint64_t rt_crv_size(uint32_t key, uint64_t current) {
    const uint32_t* const size = chosen(key);
    return size != nullptr ? *size : current;
}

extern "C" uint64_t rt_crv_solve(uint64_t session, uint64_t* rng) {
    if (!g_size_homes.empty()) {
        return solve_sized(session, rng);
    }
    const crv::SolveResult result = solve_parts({}, rng);
    if (result.status != crv::Status::Solved) {
        return failed(result);
    }
    g_names.solve(result.values);
    Results& results = results_of(session);
    std::swap(results.names, g_names); // cleared by the next rt_crv_begin
    results.sizes.clear();
    return 1;
}

extern "C" uint64_t rt_crv_result(uint64_t session, uint64_t object, uint32_t key, uint64_t element) {
    const Results& results = results_of(session);
    if (element == RT_CRV_SIZE) {
        for (const auto& [other, size] : results.sizes) {
            if (other == key) {
                g_result_value = size;
                return 1;
            }
        }
        return 0;
    }
    const Home* const home = results.names.find(object, key, element);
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
