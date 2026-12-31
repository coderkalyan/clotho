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
// root ones first, that of an inline block of the call and that of the class, then one for
// each iteration of a `foreach`. The variables that
// name one random variable, in one part or in several, are one. A constraint over a whole
// array has a list in its part's model: each element is a part that is a member of the list,
// and follows the part with it, or the list takes the members of an earlier part's list.
//
// Where constraints use the size of a rand dynamic array or queue, an object takes several
// solves (LRM 18.4, 18.5.7.1). A solve chooses the sizes of the arrays whose constraints read
// no element of an array without a size, leaving out every constraint that does; the next
// describes the parts again, with those sizes, which are what the runtime keeps from one to
// the next; libcrv keeps the rest that a later solve needs, in a crv::Call. The last solves all
// constraints.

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
    size_t              deps;
    bool                flagged; // whether its flags are in g_enabled, or it has one block in force
    uint64_t            parent;  // the part whose foreach it is an iteration of, unused for a root part
    size_t              borrows; // the end of its entries in g_borrows
    // The list that the part is a member of, if it is one (rt_crv_member).
    std::optional<std::pair<uint32_t, uint32_t>> member; // {part, list}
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

// The lists of the parts that take the members of an earlier list, one part's after another,
// and by the arguments of rt_crv_share the list whose members they are.
std::vector<crv::Borrowed>                                                                 g_borrows;
ankerl::unordered_dense::map<std::tuple<uint64_t, uint64_t, uint64_t>, std::pair<uint32_t, uint32_t>>
  g_shared; // {part, list}, by place, node and the number of the values
// The sequences of values that rt_crv_share_value has given, each numbered from 1: by the number
// of the sequence before its last value, and that value. 0 is the empty one.
ankerl::unordered_dense::map<std::pair<uint64_t, uint64_t>, uint64_t> g_share_sequences;
uint64_t g_share_sequence = 0; // of the values since the last rt_crv_share
// What rt_crv_member said of the part that is being described.
std::optional<std::pair<uint32_t, uint32_t>> g_member;

// Storage of a solve of a SizedCall: the key of each of g_parts, and the variables whose values
// it keeps.
std::vector<uint64_t> g_part_keys;
// The members of each list, by the part with it and the list, that key_parts has met.
ankerl::unordered_dense::map<uint64_t, uint32_t> g_member_counts;
// What the priorities of the soft constraints of each part begin with, one after another, and
// where each part's end (rank_parts).
std::vector<uint32_t> g_ranks;
std::vector<size_t>   g_rank_ends;
std::vector<uint32_t> g_size_variables;

// A named random variable: an element of a rand property of the object, a scalar being element
// 0, or the size of a rand dynamic array or queue of it. With the part and variable that first
// named it: `word` is the place of that variable among those of all parts and, once solved,
// its value.
struct Home {
    uint32_t key;
    uint64_t element;
    bool     size;
    uint32_t part;
    uint32_t variable;
    uint64_t word;
    bool     active;  // else it keeps its value
    uint64_t current; // that value, for a size the elements the array holds
};

// The random variables of a solve, all of one object, found by the key of the property and
// the element or the size. A table and not a map, since a call asks for each element of a
// constrained array in turn. Keys are small, two to a rand property of the class.
class Names {
public:
    void clear() {
        homes_.clear();
    }

    // Null if the random variable is not named.
    const Home* find(uint64_t object, uint32_t key, uint64_t element, bool size) const {
        const Home* const home = at(key, size ? 0 : element + 1);
        assert((home == nullptr || object == object_) && "one object in a solve");
        return home;
    }

    // The size of the array of `key`, or null if it is not named.
    const Home* find_size(uint32_t key) const {
        return at(key, 0);
    }

    // Names a random variable that find did not give.
    void add(uint64_t object, const Home& home) {
        assert((homes_.empty() || object == object_) && "one object in a solve");
        object_ = object;
        add(home);
    }

    // The same for one of the object of the variables named last.
    void add(const Home& home) {
        const uint64_t slot = home.size ? 0 : home.element + 1;
        if (at_.size() <= home.key) {
            at_.resize(home.key + 1);
        }
        std::vector<uint32_t>& of = at_[home.key];
        if (of.size() <= slot) {
            of.resize(slot + 1);
        }
        of[slot] = static_cast<uint32_t>(homes_.size());
        homes_.push_back(home);
    }

    std::span<const Home> homes() const {
        return homes_;
    }

    // Gives each named variable its value, from the `values` of all parts.
    void solve(std::span<const uint64_t> values) {
        for (Home& home : homes_) {
            assert(home.word < values.size() && "a solved variable");
            home.word = values[home.word];
        }
    }

private:
    const Home* at(uint32_t key, uint64_t slot) const {
        if (key >= at_.size() || slot >= at_[key].size()) {
            return nullptr;
        }
        const uint32_t k = at_[key][slot];
        if (k >= homes_.size() || homes_[k].key != key || (homes_[k].size ? 0 : homes_[k].element + 1) != slot) {
            return nullptr;
        }
        return &homes_[k];
    }

    std::vector<Home> homes_;
    // By key, and 0 for the size or one more than the element, the position in homes_ of the
    // variable if it is named there. An entry that an earlier solve left counts only if the
    // home at it agrees, so that clear need not visit them.
    std::vector<std::vector<uint32_t>> at_;
    uint64_t                           object_ = 0;
};
Names g_names;

// What a constraint in force does with the array of `key`: block `block` of part `part`.
struct Use {
    uint32_t part;
    uint32_t block;
    uint32_t key;
};

// What the solves of one object share in this call, where its class chooses sizes: the sizes
// chosen so far, by key; the solver's record of the solves; and the keys that stand for the
// parts in it (crv_part). A part is the same in every solve of the call if it is the same
// iteration of the same model, in the same iterations of the loops around it; a root part, the
// same position. One solve can have parts that another lacks, those of loops over an array
// before and after its size is chosen, so a position alone would not tell.
using PartPath = std::tuple<uint64_t, const rt_crv_model*, uint64_t>; // key around, model, iteration
struct SizedCall {
    std::vector<std::pair<uint32_t, uint32_t>>       chosen; // {key, size}
    crv::Call                                        solves;
    ankerl::unordered_dense::map<PartPath, uint64_t> keys;
};
std::optional<SizedCall> g_sized; // made by the first solve_sized of the object

// What a variable of a part stands for, or depends on, of the array of `key` (rt_crv_dep).
struct Dep {
    uint32_t variable; // of its part, or RT_CRV_PART: every block of the part
    uint32_t key;
    uint32_t kind;
};
std::vector<Dep> g_deps; // of the parts, one after another, each part's sorted by variable

// In a class whose solves choose sizes, what the constraints in force do with them, as the
// last walk found: the arrays whose elements or sizes each block reads, the sizes it uses as
// random variables, and the keys of the sizes that wait for others, as {that of the array
// waited for, its own}. g_walked says the walk was of the class's part, and not undone.
struct Wait {
    uint32_t needs; // the key of the array whose elements the constraint reads
    uint32_t sets;  // that of the array whose size it uses, or may
    uint32_t part;
    uint32_t block;
};
std::vector<Use>  g_needs;
std::vector<Use>  g_sets;
std::vector<Wait> g_waits;
bool              g_walked = false;

// Storage of a walk, kept from one to the next.
std::vector<crv::Value> g_walk_values; // of the variables of one part
std::vector<uint8_t>    g_walk_flags;
std::vector<std::pair<size_t, size_t>> g_walk_ranges; // of each part walked: its values, and flags
std::vector<crv::Part>                 g_walk_parts;
struct Found {
    uint32_t part;
    uint32_t block;
    uint32_t key;
    uint32_t kind;
    bool     operator==(const Found&) const = default;
};
std::vector<Found>      g_walk_found; // what the blocks of the parts reached
std::vector<uint32_t>   g_open;       // the keys of the arrays taken to get a size

// The value of the last rt_crv_result that had its random variable.
uint64_t g_result_value = 0;

// What the last solve of each object of each live randomize() call gave: [session token]
// [object of the session].
std::vector<std::vector<Names>> g_results;

// The greatest size the solver may give an array: a larger one is taken for a missing
// constraint.
constexpr uint32_t kSizeLimit = 1u << 24;

// The run's one solver and the models it has been given.
std::optional<crv::Solver>                                      g_solver;
ankerl::unordered_dense::map<const rt_crv_model*, crv::ModelId> g_models;

Names& results_of(uint64_t session) {
    const uint32_t object = rand_object_index(session);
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
    g_sized.reset();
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

// What a report calls the owner of a model's constraints, and the call that solves them. A
// std::randomize() call has no class.
std::string owner_of(const char* class_name) {
    return *class_name != '\0' ? fmt::format("class {}", class_name) : "std::randomize()";
}
std::string call_of(const char* class_name) {
    return *class_name != '\0' ? fmt::format("randomize() of class {}", class_name) : "std::randomize()";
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
                       .headline = fmt::format("the constraints of {} cannot be read: {}",
                                               owner_of(model->class_name),
                                               g_solver->error() != nullptr ? g_solver->error() : "") });
    }
    g_models.emplace(model, *id);
    return *id;
}

const uint32_t* chosen(uint32_t key) {
    if (g_sized) {
        for (const auto& [other, size] : g_sized->chosen) {
            if (other == key) {
                return &size;
            }
        }
    }
    return nullptr;
}

bool chose_any() {
    return g_sized && !g_sized->chosen.empty();
}

// The number of parts that come first: the root parts and the members of their lists. The
// members of the lists of an inline block are between its part and that of the class.
size_t root_end() {
    size_t k = 0;
    while (k < g_parts.size() && (g_parts[k].iteration == RT_CRV_ROOT || g_parts[k].member)) {
        ++k;
    }
    return k;
}

// The last root part: that of the class of the object, where the call has one.
const rt_crv_model* class_model() {
    size_t k = root_end() - 1;
    while (g_parts[k].iteration != RT_CRV_ROOT) {
        --k;
    }
    return g_parts[k].model;
}

bool chooses_sizes() {
    return std::ranges::any_of(g_parts, [](const Part& p) { return p.model->chooses_sizes != 0; });
}

// The name of the property of `key`, in a solve that chooses sizes.
const char* array_name(uint32_t key) {
    for (size_t k = root_end(); k-- > 0;) {
        const rt_crv_model* const model = g_parts[k].model;
        if (key < model->name_count && *model->names[key] != '\0') {
            return model->names[key];
        }
    }
    assert(false && "a named property");
    return "?";
}

// The sizes a solve was given, for the report of its failure.
std::string chosen_note() {
    std::string note = "with the sizes chosen first:";
    for (const auto& [key, size] : g_sized->chosen) {
        note += fmt::format(" {} = {}", array_name(key), size);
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
      g_parts[part].iteration == RT_CRV_ROOT
        ? std::string()
        : fmt::format(" in iteration {} of its foreach, counting from 0", g_parts[part].iteration);
    std::vector<std::string> notes{ "a null handle, an invalid index, a division by zero or an x or z value "
                                    "(LRM 18.5.12, 18.3); randomize() returns 0" };
    if (chose_any()) {
        notes.push_back(chosen_note());
    }
    // An array that has yet to get a size holds what it did before the call, which may be why.
    std::vector<std::pair<uint32_t, uint32_t>> said;
    for (const Wait& wait : g_waits) {
        const bool reads =
          std::ranges::any_of(std::span(g_deps).subspan(part == 0 ? 0 : g_parts[part - 1].deps,
                                                        g_parts[part].deps - (part == 0 ? 0 : g_parts[part - 1].deps)),
                              [&](const Dep& dep) { return dep.key == wait.sets && dep.kind == RT_CRV_READ; });
        const std::pair pair{ wait.sets, wait.needs };
        if (reads && chosen(wait.sets) == nullptr && std::ranges::find(said, pair) == said.end()) {
            said.push_back(pair);
            notes.push_back(fmt::format(
              "the size of '{}' waits for that of '{}' (LRM 18.5.7.1)", array_name(wait.sets), array_name(wait.needs)));
        }
    }
    print_report(
      { .kind     = ReportKind::Error,
        .headline = fmt::format(
          "a constraint of block '{}' of {} cannot be evaluated{}", c.block, owner_of(model->class_name), where),
        .loc   = c.at,
        .notes = std::move(notes) });
}

// `lead` and the constraints of a list of the solver's, each once however many parts have
// it: the first five, with their blocks and places, and for one of a foreach the iteration
// where the list first has it.
std::string constraints_note(std::string_view lead, std::span<const crv::PartConstraint> constraints) {
    std::vector<const rt_crv_constraint*> found;
    std::string                           note(lead);
    for (const crv::PartConstraint& each : constraints) {
        const rt_crv_constraint* const c = &g_parts[each.part].model->constraints[each.constraint];
        if (std::ranges::find(found, c) != found.end()) {
            continue;
        }
        found.push_back(c);
        if (found.size() <= 5) {
            note += fmt::format("{}block '{}' at {}", found.size() == 1 ? "" : ", ", c->block, c->at->where);
            // A part that is not one of the root ones is an iteration of a `foreach`.
            if (g_parts[each.part].iteration != RT_CRV_ROOT) {
                note += fmt::format(" in iteration {} of its foreach", g_parts[each.part].iteration);
            }
        }
    }
    if (found.size() > 5) {
        note += fmt::format(", {} more", found.size() - 5);
    }
    return note;
}

// The soft constraints of a solve that had `outcome`.
std::vector<crv::PartConstraint> softs_with(const crv::SolveResult& result, crv_soft_outcome outcome) {
    std::vector<crv::PartConstraint> found;
    for (const crv::Soft& soft : result.soft) {
        if (soft.outcome == outcome) {
            found.push_back({ soft.part, soft.constraint });
        }
    }
    return found;
}

enum class WarningKind : uint64_t { Approximate, Missing };

// The key under which the warning of `kind` of the call of `session` is said once: a key of its
// own for each kind, class and call. An address takes 48 bits, and the classes of a design are
// numbered in the order in which the solver was given them.
uint64_t warning_key(uint64_t session, WarningKind kind) {
    const rt_crv_model* const model   = g_parts.front().model;
    const auto                number  = static_cast<uint64_t>(g_models.find(model) - g_models.begin());
    const uint64_t            address = reinterpret_cast<uint64_t>(rand_call(session).at);
    assert(number < (1u << 14) && (address >> 48) == 0);
    return (uint64_t{ 1 } << 63) | (static_cast<uint64_t>(kind) << 62) | (number << 48) | address;
}

// Holds in `session` the warning that the values of a solve are not uniformly distributed,
// as they are to be (LRM 18.5.9), to be said once for each randomize() call and class.
void warn_approximate(uint64_t session, const crv::SolveResult& result) {
    if (!result.approximate) {
        return;
    }
    const rt_crv_model* const model = g_parts.front().model;
    // One for the class is enough, however many of its objects the call solves.
    rand_warn(session, warning_key(session, WarningKind::Approximate), [&] {
        // Soft constraints given up on without a proof that they cannot hold (docs/lrm/1000.md).
        const std::vector<crv::PartConstraint> undecided = softs_with(result, CRV_SOFT_OUTCOME_UNDECIDED);
        // Where no constraint names a reason for the odds, only the weights are off.
        const bool        weights_alone = result.constraints.empty() && !result.weights.empty();
        const std::string headline =
          !undecided.empty()
            ? "a soft constraint is discarded, as no way to meet it was found within the limit of the solver's work"
          : weights_alone ? "the values meet the constraints but `dist` weights are followed only roughly"
                          : "the values meet the constraints but are not equally likely";
        Report report{ .kind     = ReportKind::Warning,
                       .headline = fmt::format("{}: {}", call_of(model->class_name), headline) };
        if (!undecided.empty()) {
            report.notes.push_back(constraints_note("discarded: ", undecided));
        }
        if (!result.constraints.empty()) {
            // The constraints that miss most come first.
            report.notes.push_back(constraints_note("hardest to meet: ", result.constraints));
        }
        if (!result.weights.empty()) {
            report.notes.push_back(constraints_note("`dist` weights followed only roughly: ", result.weights));
        }
        if (chose_any()) {
            report.notes.push_back(chosen_note());
        }
        return report;
    });
}

// Holds in `session` the warning for soft constraints that a solve discarded because they read
// an element or object that does not exist, to be said once for each randomize() call and
// class.
void warn_missing(uint64_t session, const crv::SolveResult& result) {
    const std::vector<crv::PartConstraint> missing = softs_with(result, CRV_SOFT_OUTCOME_MISSING);
    if (missing.empty()) {
        return;
    }
    const rt_crv_model* const model = g_parts.front().model;
    rand_warn(session, warning_key(session, WarningKind::Missing), [&] {
        Report report{ .kind     = ReportKind::Warning,
                       .headline = fmt::format("{}: a soft constraint is discarded, as it reads an array element or "
                                               "object that does not exist",
                                               call_of(model->class_name)) };
        report.notes.push_back(constraints_note("discarded: ", missing));
        return report;
    });
}

// Gives each part its key, for a solve of `sized`. A member of a list is told apart by the part
// with the list, the list and its position among that list's members. A root part is told apart
// by its position among the root parts, since the number of members before it can differ from one
// solve to the next.
void key_parts(SizedCall& sized) {
    g_part_keys.clear();
    g_member_counts.clear();
    uint64_t roots = 0;
    for (size_t k = 0; k < g_parts.size(); ++k) {
        const Part& p      = g_parts[k];
        uint64_t    around = RT_CRV_ROOT;
        uint64_t    at     = 0;
        if (p.member) {
            const auto [owner, list] = *p.member;
            around                   = g_part_keys[owner];
            // Above any iteration of a loop, which a member is not.
            at = (uint64_t{ list } + 1) << 32 | g_member_counts[uint64_t{ owner } << 32 | list]++;
        } else if (p.iteration == RT_CRV_ROOT) {
            at = roots++;
        } else {
            assert(p.parent < k && "a part follows the one it is in");
            around = g_part_keys[p.parent];
            at     = p.iteration;
        }
        const PartPath path{ around, p.model, at };
        g_part_keys.push_back(sized.keys.try_emplace(path, sized.keys.size()).first->second);
    }
}

// Part `k` as the solver takes it, among the parts from `first` on, with these values, flags
// and links: a member of its list where that is among them, and taking the members that it
// borrows.
crv::Part solver_part(size_t                      k,
                      size_t                      first,
                      std::span<const crv::Value> values,
                      std::span<const uint8_t>    enabled,
                      std::span<const crv::Link>  links,
                      std::span<const uint32_t>   priority = {}) {
    const Part& p    = g_parts[k];
    crv::Part   made = crv::part(p.id, values, enabled, links, priority);
    if (p.member && k != first) {
        made = crv::member(made, static_cast<uint32_t>(p.member->first - first), p.member->second);
    }
    const size_t from = k == 0 ? 0 : g_parts[k - 1].borrows;
    if (p.borrows != from) {
        assert(first == 0 && "a borrowed list counts its parts from the first");
        made = crv::borrowing(made, std::span(g_borrows).subspan(from, p.borrows - from));
    }
    return made;
}

// Whether part `p` has a soft constraint or a `disable soft`.
bool has_soft(const Part& p) {
    return p.model->soft != 0;
}

// Gives each part what the priorities of its soft constraints begin with (rt_crv_model), where
// some part has one.
void rank_parts() {
    g_ranks.clear();
    g_rank_ends.clear();
    if (std::ranges::none_of(g_parts, has_soft)) {
        g_rank_ends.resize(g_parts.size());
        return;
    }
    for (const Part& p : g_parts) {
        if (p.iteration != RT_CRV_ROOT) {
            const size_t from = p.parent == 0 ? 0 : g_rank_ends[p.parent - 1];
            for (size_t k = from; k < g_rank_ends[p.parent]; ++k) {
                const uint32_t around = g_ranks[k]; // a copy: the vector grows
                g_ranks.push_back(around);
            }
        }
        g_ranks.push_back(p.model->rank);
        if (p.iteration != RT_CRV_ROOT) {
            g_ranks.push_back(static_cast<uint32_t>(p.iteration));
        }
        g_rank_ends.push_back(g_ranks.size());
    }
}

// Solves the parts with the block flags `flags`, one for each block of each part in turn, or
// with those of rt_crv_part where that is empty. With `sized`, the solve is one of its solves,
// and keeps the values of `sizes`, as {part, variable} in the order of the parts.
crv::SolveResult solve_parts(uint64_t                                       session,
                             std::span<const uint8_t>                       flags,
                             uint64_t*                                      rng,
                             SizedCall*                                     sized = nullptr,
                             std::span<const std::pair<uint32_t, uint32_t>> sizes = {}) {
    static constexpr uint8_t in_force[] = { 1 };
    g_solved.clear();
    Part   before{};
    size_t at = 0;
    if (sized != nullptr) {
        key_parts(*sized);
        g_size_variables.clear();
        for (const auto& [part, variable] : sizes) {
            g_size_variables.push_back(variable);
        }
    }
    rank_parts();
    size_t taken = 0; // of `sizes`, by the parts before
    for (size_t k = 0; k < g_parts.size(); ++k) {
        const size_t             ranked   = k == 0 ? 0 : g_rank_ends[k - 1];
        const auto               priority = std::span<const uint32_t>(g_ranks).subspan(ranked, g_rank_ends[k] - ranked);
        const Part&              p        = g_parts[k];
        std::span<const uint8_t> enabled =
          p.flagged ? std::span<const uint8_t>(g_enabled).subspan(before.enabled, p.enabled - before.enabled)
                    : std::span<const uint8_t>(in_force);
        if (!flags.empty()) {
            enabled = flags.subspan(at, p.model->block_count);
            at += p.model->block_count;
        }
        const auto values = std::span(g_values).subspan(before.values, p.values - before.values);
        const auto links  = std::span(g_links).subspan(before.links, p.links - before.links);
        crv::Part  made   = solver_part(k, 0, values, enabled, links, priority);
        if (sized != nullptr) {
            size_t end = taken;
            while (end < sizes.size() && sizes[end].first == k) {
                ++end;
            }
            const auto of_part = std::span<const uint32_t>(g_size_variables).subspan(taken, end - taken);
            taken              = end;
            made.key           = g_part_keys[k];
            made.sizes         = of_part.data();
            made.size_count    = of_part.size();
        }
        g_solved.push_back(made);
        before = p;
    }
    g_solving_call.store(rand_call(session).at, std::memory_order_relaxed);
    g_solving_class.store(g_parts.front().model->class_name, std::memory_order_relaxed);
    const auto             random = [rng] { return xoshiro_next(rng); };
    const crv::SolveResult result =
      sized != nullptr ? sized->solves.solve(*g_solver, g_solved, random) : g_solver->solve(g_solved, random);
    g_solving_class.store(nullptr, std::memory_order_relaxed);
    g_solving_call.store(nullptr, std::memory_order_relaxed);
    return result;
}

// What went wrong in a solve whose status is neither an answer nor, here, a possible one.
const char* solver_failure(crv::Status status) {
    // The models of the runtime have no `solve before` orderings.
    if (status == crv::Status::CircularOrder) {
        return "unexpected status CircularOrder";
    }
    return g_solver->error() != nullptr ? g_solver->error() : "";
}

// Returns for a solve that did not succeed: 0, after its report, or a fatal one.
uint64_t failed(const crv::SolveResult& result) {
    const rt_crv_model* const model = class_model();
    switch (result.status) {
        case crv::Status::NoSolution:
            // The choice of sizes can leave the constraints without one (LRM 18.5.7.1).
            if (chose_any()) {
                print_report(
                  { .kind     = ReportKind::Warning,
                    .headline = fmt::format("{} found no solution and returns 0", call_of(model->class_name)),
                    .notes    = { chosen_note() } });
            }
            return 0;
        case crv::Status::InvalidConstraint:
            report_invalid(result.part, result.constraint.index);
            return 0;
        case crv::Status::Solved:
        case crv::Status::CircularOrder:
        case crv::Status::InternalError:
            break;
    }
    fatal_report({ .kind     = ReportKind::Internal,
                   .headline = fmt::format("{}: the constraint solver failed: {}",
                                           call_of(model->class_name),
                                           solver_failure(result.status)) });
}

bool has(const std::vector<uint32_t>& keys, uint32_t key) {
    return std::ranges::find(keys, key) != keys.end();
}

// Walks the constraints in force of the parts from `first` to before `last` through what the
// call leaves random (LRM 18.5.12), into the members of their lists, and adds what they read
// and use of arrays to g_needs, g_sets and g_waits. The sizes of the arrays of `open` are
// random to the walk, and what depends on them.
void walk_parts(size_t first, size_t last, const std::vector<uint32_t>& open) {
    std::vector<crv::Value>&                values  = g_walk_values;
    std::vector<uint8_t>&                   flags   = g_walk_flags;
    std::vector<std::pair<size_t, size_t>>& ranges  = g_walk_ranges;
    std::vector<Found>&                     found   = g_walk_found;
    const auto                              before  = [](size_t k) { return k == 0 ? Part{} : g_parts[k - 1]; };
    const auto                              deps_of = [&](size_t k) {
        const size_t from = before(k).deps;
        return std::span<const Dep>(g_deps).subspan(from, g_parts[k].deps - from);
    };
    // The values of the parts, one after another: a linked variable has that of the one it
    // is, since the walk keeps each part's variables apart.
    values.clear();
    flags.clear();
    ranges.clear();
    for (size_t k = first; k < last; ++k) {
        const Part   p  = g_parts[k];
        const Part   b  = before(k);
        const size_t at = values.size();
        values.insert(values.end(), g_values.begin() + b.values, g_values.begin() + p.values);
        for (size_t l = b.links; l < p.links; ++l) {
            const crv::Link& link      = g_links[l];
            const size_t     start     = link.part == 0 ? 0 : g_parts[link.part - 1].values;
            values[at + link.variable] = g_values[start + link.other];
        }
        for (const Dep& dep : deps_of(k)) {
            if (dep.variable == RT_CRV_PART) {
                continue;
            }
            if (dep.kind == RT_CRV_LOOP || has(open, dep.key)) {
                values[at + dep.variable] = crv::random_value;
            } else if (dep.kind == RT_CRV_USE) {
                // A size that no solve chooses is the one the array holds.
                const uint32_t* const size = chosen(dep.key);
                values[at + dep.variable]  = crv::known(size != nullptr ? *size : g_names.find_size(dep.key)->current);
            }
        }
        ranges.emplace_back(at, flags.size());
        if (p.flagged) {
            flags.insert(flags.end(), g_enabled.begin() + b.enabled, g_enabled.begin() + p.enabled);
        } else {
            flags.push_back(1);
        }
    }
    ranges.emplace_back(values.size(), flags.size());
    std::vector<crv::Part>& parts = g_walk_parts;
    parts.clear();
    for (size_t k = first; k < last; ++k) {
        const auto [at, flag]          = ranges[k - first];
        const auto [to_value, to_flag] = ranges[k - first + 1];
        parts.push_back(solver_part(
          k, first, std::span(values).subspan(at, to_value - at), std::span(flags).subspan(flag, to_flag - flag), {}));
    }
    // What the blocks read is what a solve would evaluate, errors and all. The sizes they use
    // are those that can change what a constraint is, so a constraint that is true whatever
    // the random values are uses none.
    found.clear();
    for (const bool absorb : { false, true }) {
        const auto wanted = [&](const Dep& dep) {
            return dep.variable != RT_CRV_PART && dep.kind != RT_CRV_LOOP && (dep.kind == RT_CRV_READ) != absorb;
        };
        bool any = false;
        for (size_t k = first; k < last && !any; ++k) {
            any = std::ranges::any_of(deps_of(k), wanted);
        }
        if (!any) {
            continue;
        }
        // A list's constraint reaches the variables of its members, which are other parts.
        const auto visit = [&](uint32_t part, uint32_t block, uint32_t of, uint32_t variable) {
            for (const Dep& dep : std::ranges::equal_range(deps_of(first + of), variable, {}, &Dep::variable)) {
                if (wanted(dep)) {
                    // The members of a list give the same record one after another.
                    const Found each{ static_cast<uint32_t>(first + part), block, dep.key, dep.kind };
                    if (found.empty() || found.back() != each) {
                        found.push_back(each);
                    }
                }
            }
        };
        if (!g_solver->reach(parts, absorb, visit)) {
            fatal_report({ .kind     = ReportKind::Internal,
                           .headline = fmt::format("the constraint solver failed on {}: {}",
                                                   owner_of(g_parts[first].model->class_name),
                                                   g_solver->error() != nullptr ? g_solver->error() : "") });
        }
    }
    for (size_t k = first; k < last; ++k) {
        const auto [at, flag] = ranges[k - first];
        for (const Dep& dep : std::ranges::equal_range(deps_of(k), RT_CRV_PART, {}, &Dep::variable)) {
            for (size_t block = flag; block < ranges[k - first + 1].second; ++block) {
                if (flags[block] != 0) {
                    found.push_back(
                      { static_cast<uint32_t>(k), static_cast<uint32_t>(block - flag), dep.key, dep.kind });
                }
            }
        }
    }
    // By part and block, and in one the reads first.
    const auto order = [](const Found& d) { return std::tuple(d.part, d.block, d.kind, d.key); };
    std::ranges::sort(found, {}, order);
    found.erase(std::ranges::unique(found, {}, order).begin(), found.end());
    for (size_t from = 0, to = 0; from < found.size(); from = to) {
        const uint32_t part  = found[from].part;
        const uint32_t block = found[from].block;
        const size_t   needs = g_needs.size();
        for (; to < found.size() && found[to].part == part && found[to].block == block; ++to) {
            const Found& dep  = found[to];
            const Use    at   = { part, block, dep.key };
            const auto   read = [&](uint32_t key) {
                return std::ranges::find(g_needs.begin() + needs, g_needs.end(), key, &Use::key) != g_needs.end();
            };
            if (dep.kind == RT_CRV_READ) {
                g_needs.push_back(at);
                continue;
            }
            // The size of an array whose elements the block reads is state in it, and else the
            // arrays it reads are waited for (18.5.7.1).
            if (read(dep.key)) {
                continue;
            }
            if (dep.kind == RT_CRV_USE) {
                g_sets.push_back(at);
            }
            for (size_t k = needs; k < g_needs.size(); ++k) {
                g_waits.push_back({ g_needs[k].key, dep.key, at.part, block });
            }
        }
    }
}

// Walks the first `parts` parts. An array gets a size from this solve or a later one where a
// walk finds its size used; one that a walk takes for that and finds no use of holds the size
// it has, and the walk is repeated with that known.
void walk(size_t parts) {
    std::vector<uint32_t>& open = g_open;
    open.clear();
    for (const Home& home : g_names.homes()) {
        if (home.size && home.active && chosen(home.key) == nullptr) {
            open.push_back(home.key);
        }
    }
    // Parts with lists are walked together, which a list's members and its borrowers need.
    const bool lists = std::ranges::any_of(std::span(g_parts).first(parts), [](const Part& p) { return !!p.member; }) ||
                       !g_borrows.empty();
    do {
        g_needs.clear();
        g_sets.clear();
        g_waits.clear();
        if (lists) {
            walk_parts(0, parts, open);
        } else {
            for (size_t part = 0; part < parts; ++part) {
                walk_parts(part, part + 1, open);
            }
        }
    } while (
      std::erase_if(open, [](uint32_t key) { return std::ranges::find(g_sets, key, &Use::key) == g_sets.end(); }) != 0);
}

// Reports sizes that no solve can choose first (E0419): those of `blocked` wait, each for
// another of them, so a walk back through the waits comes round.
void report_cycle(const std::vector<uint32_t>& blocked) {
    std::vector<const Wait*> path;
    for (uint32_t key = blocked.front();;) {
        const auto again = std::ranges::find_if(path, [&](const Wait* wait) { return wait->sets == key; });
        if (again != path.end()) {
            path.erase(path.begin(), again);
            break;
        }
        const auto wait = std::ranges::find_if(
          g_waits, [&](const Wait& w) { return w.sets == key && chosen(w.sets) == nullptr && has(blocked, w.needs); });
        assert(wait != g_waits.end() && "a size that cannot be chosen waits for another");
        path.push_back(&*wait);
        key = wait->needs;
    }
    const auto               at = [](const Wait& wait) { return g_parts[wait.part].model->constraints[wait.block].at; };
    std::vector<std::string> notes;
    for (size_t k = 1; k < path.size(); ++k) {
        notes.push_back(fmt::format("{}: a constraint on elements of '{}' sets the size of '{}'",
                                    at(*path[k])->where,
                                    array_name(path[k]->needs),
                                    array_name(path[k]->sets)));
    }
    notes.emplace_back("randomize() returns 0");
    print_report({ .kind     = ReportKind::Error,
                   .headline = fmt::format("{}: array sizes that wait for each other are not "
                                           "supported: a constraint on elements of '{}' sets the size of '{}', which "
                                           "they depend on in turn",
                                           call_of(class_model()->class_name),
                                           array_name(path.front()->needs),
                                           array_name(path.front()->sets)),
                   .loc      = at(*path.front()),
                   .notes    = std::move(notes) });
}

// One solve of an object whose constraints use sizes: 1 if it solved all constraints, 2 if it
// chose sizes, so that the parts are to be described again, 0 if it failed.
uint64_t solve_sized(uint64_t session, uint64_t* rng) {
    if (!g_sized) {
        g_sized.emplace();
    }
    SizedCall& sized = *g_sized;
    walk(g_parts.size());
    std::vector<uint8_t> flags; // of all blocks of all parts
    std::vector<size_t>  starts;
    size_t               before = 0;
    for (const Part& p : g_parts) {
        starts.push_back(flags.size());
        if (p.flagged) {
            flags.insert(flags.end(), g_enabled.begin() + before, g_enabled.begin() + p.enabled);
        } else {
            flags.push_back(1);
        }
        before = p.enabled;
    }
    const auto flag = [&](const Use& use) -> uint8_t& { return flags[starts[use.part] + use.block]; };
    // The arrays that get a size from a solve and have none yet.
    std::vector<uint32_t> unfixed;
    for (const Use& set : g_sets) {
        const Home* const home = g_names.find_size(set.key);
        assert(home != nullptr && "a used size is named");
        if (home->active && chosen(set.key) == nullptr && !has(unfixed, set.key)) {
            unfixed.push_back(set.key);
        }
    }
    // The others keep their size (LRM 18.4).
    for (const Home& home : g_names.homes()) {
        if (home.size && chosen(home.key) == nullptr && !has(unfixed, home.key)) {
            g_values[home.word] = crv::known(home.current);
        }
    }
    if (unfixed.empty()) {
        const crv::SolveResult result = solve_parts(session, flags, rng, &sized);
        if (result.status != crv::Status::Solved) {
            return failed(result);
        }
        warn_approximate(session, result);
        warn_missing(session, result);
        g_names.solve(result.values);
        // A size chosen earlier that this solve did not name.
        for (const auto& [key, size] : sized.chosen) {
            if (g_names.find_size(key) == nullptr) {
                g_names.add({ .key = key, .element = 0, .size = true, .part = 0, .variable = 0, .word = size });
            }
        }
        std::swap(results_of(session), g_names); // cleared by the next rt_crv_begin
        return 1;
    }
    // What waits for a size that is not chosen waits too, though no iteration of a loop over
    // that array, which is what uses it, was given.
    const rt_crv_model* const model   = class_model();
    std::vector<uint32_t>     blocked = unfixed;
    std::vector<uint32_t>     waiting;
    for (size_t k = 0; k < blocked.size(); ++k) {
        for (const Wait& wait : g_waits) {
            if (wait.needs == blocked[k] && chosen(wait.sets) == nullptr && !has(waiting, wait.sets)) {
                waiting.push_back(wait.sets);
                if (!has(blocked, wait.sets)) {
                    blocked.push_back(wait.sets);
                }
            }
        }
    }
    // A size that shares a constraint with one that waits is chosen with it: chosen now, the
    // value of the other, which is discarded, would take part in deciding it. One that another
    // size waits for is chosen first all the same, so that some size always is.
    const auto waited_for = [&](uint32_t key) {
        return std::ranges::any_of(g_waits, [&](const Wait& w) { return w.needs == key && chosen(w.sets) == nullptr; });
    };
    for (bool grew = true; grew;) {
        grew = false;
        // The uses of one constraint of one part follow each other.
        for (size_t from = 0, to = 0; from < g_sets.size(); from = to) {
            bool shares = false;
            for (; to < g_sets.size() && g_sets[to].part == g_sets[from].part && g_sets[to].block == g_sets[from].block;
                 ++to) {
                shares = shares || has(waiting, g_sets[to].key);
            }
            for (size_t k = from; shares && k < to; ++k) {
                const uint32_t key = g_sets[k].key;
                if (chosen(key) == nullptr && !has(waiting, key) && !waited_for(key)) {
                    waiting.push_back(key);
                    grew = true;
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
        const bool all =
          std::ranges::all_of(g_sets, [&](const Use& set) { return set.key != key || (flag(set) & 2) == 0; });
        if (all && !has(waiting, key)) {
            ready.push_back(key);
        }
    }
    for (uint8_t& f : flags) {
        f = f == 1 ? 1 : 0;
    }
    if (ready.empty()) {
        report_cycle(blocked);
        return 0;
    }
    std::vector<std::pair<uint32_t, uint32_t>> sizes; // {part, variable} of those chosen
    for (const uint32_t key : ready) {
        const Home* const home = g_names.find_size(key);
        sizes.emplace_back(home->part, home->variable);
    }
    std::ranges::sort(sizes);
    // The solver does not ask which soft constraints can hold at some size. The compiler
    // refuses one in a class that chooses sizes; a class derived from the one a call names can
    // do so unseen.
    if (const auto soft = std::ranges::find_if(g_parts, has_soft); soft != g_parts.end()) {
        const Use& set = *std::ranges::find(g_sets, ready.front(), &Use::key);
        print_report(
          { .kind     = ReportKind::Error,
            .headline = fmt::format("{}: soft constraints are not supported where randomize() chooses the size "
                                    "of a rand array; randomize() returns 0",
                                    call_of(model->class_name)),
            .loc      = soft->model->constraints[soft->model->soft - 1].at,
            .notes    = { fmt::format("the constraint at {} chooses that of '{}' (clotho#1501)",
                                      g_parts[set.part].model->constraints[set.block].at->where,
                                      array_name(ready.front())) } });
        return 0;
    }
    const crv::SolveResult result = solve_parts(session, flags, rng, &sized, sizes);
    if (result.status != crv::Status::Solved) {
        return failed(result);
    }
    for (const uint32_t key : ready) {
        const uint64_t size = result.values[g_names.find_size(key)->word];
        if (size > kSizeLimit) {
            const Use& set = *std::ranges::find(g_sets, key, &Use::key);
            fatal_report({ .kind     = ReportKind::Fatal,
                           .headline = fmt::format("{}: the size {} chosen for the rand array "
                                                   "'{}' is above the limit of {} elements",
                                                   call_of(model->class_name),
                                                   size,
                                                   array_name(key),
                                                   kSizeLimit),
                           .loc      = g_parts[set.part].model->constraints[set.block].at,
                           .notes    = { "a size may be any value its constraints allow (LRM 18.4); give it a "
                                         "smaller upper bound" } });
        }
        sized.chosen.emplace_back(key, static_cast<uint32_t>(size));
    }
    warn_approximate(session, result);
    warn_missing(session, result);
    return 2;
}

} // namespace

extern "C" void rt_crv_begin(uint32_t first) {
    if (first != 0) {
        g_sized.reset();
    }
    g_parts.clear();
    g_member.reset();
    g_borrows.clear();
    g_shared.clear();
    g_share_sequences.clear();
    g_share_sequence = 0;
    g_needs.clear();
    g_sets.clear();
    g_waits.clear();
    g_deps.clear();
    g_walked = false;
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
                           uint32_t size,
                           uint32_t active,
                           uint64_t value) {
    if (size != 0) {
        g_deps.push_back({ variable, key, RT_CRV_USE });
    }
    if (const Home* const home = g_names.find(object, key, element, size != 0)) {
        g_links.push_back({ .variable = variable, .part = home->part, .other = home->variable });
        return;
    }
    const size_t start = g_parts.empty() ? 0 : g_parts.back().values;
    g_names.add(object,
                { .key      = key,
                  .element  = element,
                  .size     = size != 0,
                  .part     = static_cast<uint32_t>(g_parts.size()),
                  .variable = variable,
                  .word     = start + variable,
                  .active   = active != 0,
                  .current  = value });
    const uint32_t* const fixed = size != 0 ? chosen(key) : nullptr;
    set_value(variable, fixed != nullptr ? crv::known(*fixed) : active != 0 ? crv::random_value : crv::known(value));
}

extern "C" uint64_t rt_crv_part(const rt_crv_model* model, uint64_t iteration, uint64_t parent) {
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
    std::ranges::sort(g_deps.begin() + before.deps, g_deps.end(), {}, &Dep::variable);
    g_parts.push_back({ model,
                        id,
                        iteration,
                        g_values.size(),
                        g_links.size(),
                        g_enabled.size(),
                        g_deps.size(),
                        flagged,
                        parent,
                        g_borrows.size(),
                        g_member });
    g_member.reset();
    return g_parts.size() - 1;
}

extern "C" void rt_crv_member(uint64_t part, uint32_t list) {
    g_member = std::pair{ static_cast<uint32_t>(part), list };
}

extern "C" void rt_crv_share_value(uint64_t value) {
    const auto [at, _] = g_share_sequences.try_emplace({ g_share_sequence, value }, g_share_sequences.size() + 1);
    g_share_sequence   = at->second;
}

extern "C" uint64_t rt_crv_share(uint64_t place, uint64_t node, uint32_t list) {
    const auto next        = static_cast<uint32_t>(g_parts.size());
    const auto [at, first] = g_shared.try_emplace({ place, node, std::exchange(g_share_sequence, 0) }, next, list);
    // A part does not borrow from itself.
    if (first || at->second.first == next) {
        return 0;
    }
    g_borrows.push_back({ .list = list, .part = at->second.first, .other = at->second.second });
    return 1;
}

extern "C" void rt_crv_dep(uint32_t variable, uint32_t key, uint32_t kind) {
    g_deps.push_back({ variable, key, kind });
}

extern "C" uint64_t rt_crv_held(uint64_t part) {
    const Part before = part == 0 ? Part{} : g_parts[part - 1];
    // Numbered from that part, which its members and links refer to.
    std::vector<crv::Part> parts;
    std::vector<crv::Link> links(g_links.begin() + before.links, g_links.end());
    for (crv::Link& link : links) {
        link.part -= static_cast<uint32_t>(part);
    }
    static constexpr uint8_t in_force[] = { 1 };
    Part                     last       = before;
    for (size_t k = part; k < g_parts.size(); ++k) {
        const Part& p = g_parts[k];
        assert(p.model->block_count == 1 && "a condition and its members have one block, in force");
        parts.push_back(solver_part(k,
                                    part,
                                    std::span(g_values).subspan(last.values, p.values - last.values),
                                    in_force,
                                    std::span(links).subspan(last.links - before.links, p.links - last.links)));
        last = p;
    }
    // With no random variable the solver draws nothing.
    const crv::SolveResult result = g_solver->solve(parts, [] { return uint64_t{ 0 }; });
    const rt_crv_model*    model  = g_parts[part].model;
    g_parts.resize(part);
    g_values.resize(before.values);
    g_links.resize(before.links);
    g_enabled.resize(before.enabled);
    g_deps.resize(before.deps);
    switch (result.status) {
        case crv::Status::Solved:
            return 1;
        case crv::Status::NoSolution:
        case crv::Status::InvalidConstraint:
            return 0;
        case crv::Status::CircularOrder:
        case crv::Status::InternalError:
            break;
    }
    fatal_report({ .kind     = ReportKind::Internal,
                   .headline = fmt::format("the constraint solver failed on a guard of {}: {}",
                                           owner_of(model->class_name),
                                           solver_failure(result.status)) });
}

extern "C" uint64_t rt_crv_size(uint32_t key, uint64_t current, uint32_t loop) {
    if (const uint32_t* const size = chosen(key)) {
        return *size;
    }
    // A size that this solve has yet to choose, as far as the root parts say: what a loop
    // over the array reads waits for it, and so does every size it uses, so its iterations
    // would add nothing.
    if (loop != 0) {
        if (!g_walked) {
            walk(root_end());
            g_walked = true;
        }
        const Home* const home = g_names.find_size(key);
        if (home != nullptr && home->active && std::ranges::find(g_sets, key, &Use::key) != g_sets.end()) {
            return 0;
        }
    }
    return current;
}

extern "C" void rt_crv_missing(uint32_t variable) {
    const size_t at = (g_parts.empty() ? 0 : g_parts.back().values) + variable;
    if (g_values.size() <= at || g_values[at].kind == CRV_VALUE_KIND_ERROR) {
        set_value(variable, crv::missing_value);
    }
}

extern "C" void rt_crv_forget(uint64_t session) {
    results_of(session).clear();
}

extern "C" uint64_t rt_crv_solve(uint64_t session, uint64_t* rng) {
    if (chooses_sizes()) {
        return solve_sized(session, rng);
    }
    const crv::SolveResult result = solve_parts(session, {}, rng);
    if (result.status != crv::Status::Solved) {
        return failed(result);
    }
    warn_approximate(session, result);
    warn_missing(session, result);
    g_names.solve(result.values);
    std::swap(results_of(session), g_names); // cleared by the next rt_crv_begin
    return 1;
}

extern "C" uint64_t rt_crv_result(uint64_t session, uint64_t object, uint32_t key, uint64_t element, uint32_t size) {
    const Home* const home = results_of(session).find(object, key, element, size != 0);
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
