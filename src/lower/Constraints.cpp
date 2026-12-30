// Constraint blocks (LRM 18.5): the model of a class, and the code of one solve.
//
// This file alone calls crv::Builder. A class with constraint blocks has one model, of the
// blocks of its whole chain: its variables are the scalar `rand` variables and the elements
// of `rand` arrays that a constraint reads, and its inputs stand for the largest
// subexpressions without random variables or connectives, which the generated code
// evaluates in each call, each in an `attempt` region of its own. A fault in one, an x or z
// bit in its value or in a state operand it reads, or a zero divisor in it, leaves the input
// without a value (LRM 18.5.12, 18.3).
//
// Each constraint block of the class is a block of its model, so that a call can leave it out
// (constraint_mode, LRM 18.9): a part enables the blocks that are on, and the solver drops the
// constraints of the others. Where a block is off, none of its inputs is evaluated and none of its
// loops runs.
//
// The number of constraints of a `foreach` (18.5.7.1) is known only in the call, so its body
// has a model of its own. The generated code runs the loop as it runs a `foreach` statement
// and describes one part of that model in each iteration. A guard around the foreach that
// reads a random variable is around each constraint of that model. One that reads none is
// evaluated once, by a model of its own, and the loop runs only where it holds (18.5.12).
// In the model around it, a foreach holds wherever its array can be reached, under the same
// guards: an error in a guard is an error also where the loop has no elements.
//
// A call identifies a random variable by its object, its property and its element, so which
// ones are constrained is known only as it runs. Each variable of a model that stands for one
// says which, those of an array element with the index that the call computes; variables that
// say the same are one. An index that is out of range, unknown or not computed leaves the
// variable unsaid, and so without a value (LRM 18.5.12).
//
// An expression is translated through ordinary lowering: it is lowered into a scratch
// builder in which the random variables are stand-ins, and the HIR that gives is turned
// into nodes of the model. Widths, signs and conversions are therefore decided where those
// of any other expression are. Casts (LRM 6.24.1) and `$countones`, `$onehot` and `$onehot0`
// (LRM 20.9) are translated, also over random variables. A bit-vector or size system function, and
// the size method of an array, that reads no random variable is an input. Every other call, a user
// function included, is refused.

#include "lower/Lowerer.h"
#include "lower/RandNames.h"
#include "runtime/PowerRules.h"

#include <crv.hpp>

#include <slang/ast/Bitstream.h>
#include <slang/ast/Constraints.h>

#include <map>

namespace clotho::lower {

namespace {

// Local slots from here on are the stand-ins of the scratch builder. Nothing emits them.
constexpr uint32_t kStandIn = 1u << 30;

uint64_t mask(uint32_t width) {
    return width >= 64 ? ~uint64_t{ 0 } : (uint64_t{ 1 } << width) - 1;
}

} // namespace

// The constraints of one constraint block of a class, or of the inline block of a call.
struct ConstraintSource {
    std::string_view                         name;
    const slang::ast::Constraint*            body;
    RandScope                                names; // whose a name in them is
    const slang::ast::ConstraintBlockSymbol* block; // null for an inline block
};

// The blocks of the chain of `clt`, the base's first: one for each name, the declaration of
// the most derived class that has the name (LRM 18.5.2). A name keeps the position that its
// first declaration gave it, so the positions of a base hold in every class derived from it.
std::vector<const slang::ast::ConstraintBlockSymbol*> Lowerer::constraint_blocks(const slang::ast::ClassType& clt) {
    std::vector<const slang::ast::ClassType*> chain;
    for (const slang::ast::ClassType* k = &clt; k != nullptr; k = base_class_of(*k)) {
        chain.push_back(k);
    }
    std::vector<const slang::ast::ConstraintBlockSymbol*>  blocks;
    ankerl::unordered_dense::map<std::string_view, size_t> at;
    for (auto k = chain.rbegin(); k != chain.rend(); ++k) {
        // A class's own members only: an inherited one is wrapped, and not unwrapped here.
        for (const auto& block : (*k)->membersOfType<slang::ast::ConstraintBlockSymbol>()) {
            const auto [it, fresh] = at.try_emplace(block.name, blocks.size());
            if (fresh) {
                blocks.push_back(&block);
            } else {
                blocks[it->second] = &block;
            }
        }
    }
    return blocks;
}

// Translates the constraints of one class into a model, emitting into `out` the code that
// gives the inputs their values.
class ConstraintBuilder final : public ConstraintScope {
public:
    // Naming::dep's `variable` for every block of the part (RT_CRV_PART).
    static constexpr uint32_t kEveryBlock = UINT32_MAX;

    // A node of the model: its width, and its value where that is the same in every call.
    struct Term {
        crv::Expr               expr{};
        uint32_t                width = 0;
        std::optional<uint64_t> known{};
    };

    // The predicate of an `->` or an `if` around a constraint, or of the `else` of an `if`.
    struct Guard {
        const Expression* predicate;
        bool              negated;
        bool              operator==(const Guard&) const = default;
    };

    // What the constraints of a class do with its rand dynamic arrays and queues (LRM 18.4,
    // 18.5.7.1), found before any is translated (analyze).
    struct Sizes {
        // The parts of a constraint that wait for the same sizes, translated together: a part
        // is a constraint that no `->` or `if` divides. The arrays whose elements or number
        // of elements the parts and their guards read, `needs`, can make them wait.
        struct Kind {
            std::vector<uint32_t>                      needs; // sorted
            std::vector<const slang::ast::Constraint*> parts;
        };
        // A constraint reads elements of `needs` and uses the size of `sets`, so that `sets`
        // is chosen after the size of `needs`.
        struct Edge {
            uint32_t                needs;
            uint32_t                sets;
            const ConstraintSource* from;
            slang::SourceRange      range;
        };
        // Each constraint of a block or of a `foreach` body, by the kinds of its parts.
        ankerl::unordered_dense::map<const slang::ast::Constraint*, std::vector<Kind>> items;
        // The kind of each part, once grouped (group).
        ankerl::unordered_dense::map<const slang::ast::Constraint*, const Kind*> kind_of;
        // The sizes the body of each `foreach` uses, which may wait for its array, and, while
        // the constraints are analyzed, those of the body being analyzed.
        ankerl::unordered_dense::map<const slang::ast::Constraint*, std::vector<uint32_t>> bodies;
        std::vector<uint32_t>                                                              body;
        std::vector<Edge>                                                                  edges;
        std::vector<bool> set; // by property: some constraint uses its size

        // Puts together the kinds that differ only in arrays whose size no constraint
        // chooses, which there is nothing to wait for. Called once, after the analysis.
        void group() {
            const auto waits = [&](const Kind& kind) {
                std::vector<uint32_t> of;
                std::ranges::copy_if(kind.needs, std::back_inserter(of), [&](uint32_t k) { return set[k]; });
                return of;
            };
            for (auto& [constraint, kinds] : items) {
                std::vector<Kind> grouped;
                for (Kind& kind : kinds) {
                    const auto at = std::ranges::find(grouped, waits(kind), waits);
                    if (at == grouped.end()) {
                        grouped.push_back(std::move(kind));
                        continue;
                    }
                    std::vector<uint32_t> needs;
                    std::ranges::set_union(at->needs, kind.needs, std::back_inserter(needs));
                    at->needs = std::move(needs);
                    at->parts.insert(at->parts.end(), kind.parts.begin(), kind.parts.end());
                }
                kinds = std::move(grouped);
                for (const Kind& kind : kinds) {
                    for (const slang::ast::Constraint* part : kind.parts) {
                        kind_of.emplace(part, &kind);
                    }
                }
            }
        }
    };

    // A guard of this model, around a foreach of it, that reads no random variable.
    struct Condition {
        const ConstraintSource*                  from;
        Guard                                    guard;
        std::optional<size_t>                    outer;  // the condition around it
        size_t                                   source; // the block of the model it is in
        const Sizes::Kind*                       kind;   // that of the parts it guards, or null
    };

    // A `foreach` of this model, whose body is another (LRM 18.5.7.1).
    struct Loop {
        const slang::ast::ForeachConstraint*     node;
        const ConstraintSource*                  from;
        std::vector<Guard>                       guards;    // around the body, that read a random variable
        std::optional<size_t>                    condition; // the innermost around it
        // The fault of the attempt that reaches the array: the loop runs only without one.
        ir::Index fault{};
        // The block of the model the loop is in.
        size_t source = 0;
        // The array of the loop, if a solve may resize it.
        std::optional<uint32_t> resized;
        // The kind of the `foreach` itself, or null, and the arrays of this loop and those
        // around it that a solve may resize.
        const Sizes::Kind*    kind = nullptr;
        std::vector<uint32_t> over;
        // The variable of this model that is the value of each of guards, where the guard holds
        // a list: described once here, and each iteration refers to it.
        std::vector<std::optional<uint32_t>> shared;
    };

    // The index of one dimension of an element: that of a select, or the one that a walk of
    // an array holds.
    struct Index {
        const slang::ast::ElementSelectExpression* select = nullptr;
        Lowerer::TempCell                          at{};
    };
    // A random variable of the object: a scalar property, or what `selects` select of an array,
    // the outermost dimension's first, which can be an element or a sub-array of it.
    struct RandomRef {
        uint32_t                prop;
        std::vector<Index>      selects{};
        const slang::ast::Type* type = nullptr;
    };
    // The indexes that a slice of a random array names: `count` of them from `first`, up or down.
    struct Window {
        Lowerer::TempCell first;
        Lowerer::TempCell count;
        int               step = 1;
    };
    // An array, or an element of one: random variables of the object, or state at `place`,
    // which is emitted anew wherever it is read.
    struct Element {
        std::optional<RandomRef>                random;
        std::function<ir::Place(hir::Builder&)> place;
        const slang::ast::Type*                 type = nullptr;
        std::optional<Window>                   window;
    };
    // What stands for an element of the array that a member of a list walks: the select with a
    // random index, or the iterator of a reduction over a random array.
    using Bound = std::vector<std::pair<const void*, Element>>;

    // Makes the part of `sheet` a member of list `list` of the part `owner` of the solve, and
    // describes the members of its own lists.
    using Member = std::function<void(ConstraintBuilder& sheet, ir::Index owner, uint32_t list)>;
    // Emits the loops that describe the members of one list, its model's part being `owner`.
    using Members = std::function<void(ir::Index owner, const Member& member)>;

    // What the code that says which random variable a variable of a model stands for needs.
    struct Naming {
        // The place of the property `prop` of the object.
        std::function<ir::Place(uint32_t prop)> place;
        // Emits that code: `variable` stands for element `element` of `prop`, which holds `held`,
        // or for the size of the dynamic array or queue `prop` if `size`. A scalar is element 0.
        std::function<void(uint32_t prop, uint32_t variable, ir::Index element, bool size, ir::Index held)> name;
        // The number of elements that `prop` holds, and the number it has in this solve: for
        // a `loop` over it, 0 while the solve has yet to choose it.
        std::function<ir::Index(uint32_t prop)>            current;
        std::function<ir::Index(uint32_t prop, bool loop)> extent;
        // Emits the code that says that `variable`, or for RT_CRV_PART every block of the
        // part, has to do with the size of `prop` what `kind` says.
        std::function<void(uint32_t variable, uint32_t prop, ir::CrvDepKind kind)> dep;
        // Emit the code that says that `variable` is one that the solver chooses and nothing
        // else refers to, and that `variable` is variable `other` of the part `part`.
        std::function<void(uint32_t variable)>                                 random;
        std::function<void(uint32_t variable, ir::Index part, uint32_t other)> link;
    };

    ConstraintBuilder(Lowerer&                                     lowerer,
                      std::span<const Lowerer::ConstraintVariable> vars,
                      hir::Builder&                                out,
                      const Naming&                                naming,
                      const Sizes*                                 sizes = nullptr,
                      const Lowerer::InlineCall*                   call  = nullptr)
      : l_(lowerer)
      , call_(call)
      , vars_(vars)
      , out_(out)
      , naming_(naming)
      , sizes_(sizes)
      , scratch_builder_(lowerer.module_) {
        scratch = &scratch_builder_;
        for (uint32_t k = 0; k < vars.size(); ++k) {
            if (vars[k].value) {
                prop_index_.emplace(vars[k].symbol, k);
            }
        }
    }

    // The `foreach` constraints of the model, in source order, and their conditions, each
    // after those around it.
    std::vector<Loop>      loops;
    // The members of the model's lists, described after its part.
    std::vector<Members>   lists;
    std::vector<Condition> conditions;
    // The source constraint block of each block of the model. In a class that uses a size each
    // constraint has a block of its own, so that a solve can leave it out; else each source
    // block has one.
    std::vector<size_t> units;

    // The constraints of `from`, for the model of the class or of an inline block.
    void block(const ConstraintSource& from) {
        enter(from);
        // A block without a body, a `pure` one or an unfinished prototype, is empty
        // (LRM 18.5.1).
        if (!from.body->bad()) {
            top(*from.body);
        }
    }

    // The constraints of the body of `loop`, for a model of its own, whose part comes after
    // `owner`, the part with the loop.
    void body(const Loop& loop, ir::Index owner) {
        enter(*loop.from);
        guards_ = loop.guards;
        source_ = loop.source;
        kind_   = loop.kind;
        over_   = loop.over;
        // An iteration reads how many its array has, and waits for that.
        for (const uint32_t prop : over_) {
            naming_.dep(kEveryBlock, prop, ir::CrvDepKind::Read);
        }
        for (size_t k = 0; k < guards_.size(); ++k) {
            if (!loop.shared[k]) {
                outer_.push_back(node(guards_[k]));
                shared_.push_back(std::nullopt);
                continue;
            }
            // The guard's value is a variable of the part with the loop.
            const Term     t      = new_variable(1);
            const uint32_t number = variables_ - 1;
            naming_.link(number, owner, *loop.shared[k]);
            // What reads its value waits for what it reads, as if it held the guard.
            if (kind_ != nullptr) {
                for (const uint32_t prop : kind_->needs) {
                    if (sizes_->set[prop]) {
                        naming_.dep(number, prop, ir::CrvDepKind::Read);
                    }
                }
            }
            outer_.push_back(t.expr);
            shared_.push_back(number);
        }
        top(loop.node->body);
    }

    // A model that is solved where `condition` holds. A condition reads no random variable, so
    // a size in it is that of the solve.
    void only(const Condition& condition) {
        enter(*condition.from);
        kind_         = condition.kind;
        (void)model_.constraint(blocks_[unit()], node(condition.guard));
        constraints_.push_back({ to_source_span(condition.guard.predicate->sourceRange), symbol_->name });
    }

    // The constraints translated next are those of source block `k`. `on` is its flag when the
    // model has flags (constraint_mode): its inputs and loops then run only where it is set.
    // Without `on` the block is always in force.
    void select_block(size_t k, std::optional<ir::Index> on) {
        source_ = k;
        on_     = on;
    }

    // The sizes that a solve of `sources` chooses, and the order it chooses them in, or none
    // where it chooses none (LRM 18.4, 18.5.11). `scanned`, where not null, holds the
    // variables that an inline block of the design uses the size() of, solved with these.
    // A class that chooses a size takes several solves: each constraint is a block of its
    // own, and the parts are described in a loop.
    static std::optional<Sizes> find_sizes(Lowerer&                                                       l,
                                           std::span<const Lowerer::ConstraintVariable>                   variables,
                                           std::span<const ConstraintSource>                              sources,
                                           hir::Builder&                                                  out,
                                           const Naming&                                                  naming,
                                           const Lowerer::InlineCall*                                     call,
                                           const ankerl::unordered_dense::set<const slang::ast::Symbol*>* scanned) {
        if (std::ranges::none_of(variables, [](const auto& v) { return Lowerer::rand_shape(*v.type).dynamic(); })) {
            return std::nullopt;
        }
        std::optional<Sizes> sizes(std::in_place);
        sizes->set.resize(variables.size());
        ConstraintBuilder found(l, variables, out, naming, nullptr, call);
        for (const ConstraintSource& from : sources) {
            found.analyze(from, *sizes);
        }
        if (scanned != nullptr) {
            for (size_t k = 0; k < variables.size(); ++k) {
                const bool some = scanned->contains(variables[k].symbol);
                // A static array is no block's to resize: the constraint on it is refused.
                if (sizes->set[k] && !some && !variables[k].shared) {
                    l.internal_error("internal: a size() that the scan of the design did not find");
                }
                sizes->set[k] = sizes->set[k] || (some && Lowerer::rand_shape(*variables[k].type).dynamic());
            }
        }
        if (std::ranges::find(sizes->set, true) == sizes->set.end()) {
            return std::nullopt;
        }
        check_size_order(l, variables, out, *sizes);
        sizes->group();
        return sizes;
    }

    // A size cannot be chosen after the elements of an array whose own size waits for it (LRM
    // 18.5.11): constraints that would order them so are not supported.
    static void check_size_order(Lowerer&                                     l,
                                 std::span<const Lowerer::ConstraintVariable> variables,
                                 hir::Builder&                                out,
                                 const Sizes&                                 found) {
        // Depth first over "the size of `sets` waits for that of `needs`".
        std::vector<uint8_t>                state(variables.size()); // 1 on the path, 2 done
        const std::function<void(uint32_t)> visit = [&](uint32_t needs) {
            state[needs] = 1;
            for (const Sizes::Edge& e : found.edges) {
                if (e.needs != needs || state[e.sets] == 2) {
                    continue;
                }
                if (state[e.sets] != 1) {
                    visit(e.sets);
                    continue;
                }
                l.in_constraint_block(e.from->block, out, [&] {
                    l.cur_range_ = e.range;
                    l.unsupported(E(419),
                                  fmt::format("array sizes that wait for each other are not supported: a constraint on "
                                              "elements of '{}' sets the size of '{}', which they depend on in turn",
                                              variables[e.needs].name,
                                              variables[e.sets].name));
                });
            }
            state[needs] = 2;
        };
        for (uint32_t k = 0; k < variables.size(); ++k) {
            if (found.set[k] && state[k] == 0) {
                visit(k);
            }
        }
    }

    // Records in `found` what the constraints of `from` do with sizes.
    void analyze(const ConstraintSource& from, Sizes& found) {
        enter(from);
        if (!from.body->bad()) {
            analyze_items(*from.body, {}, found);
        }
    }

    // Whether `e` reads a random variable of the object. A query of a type or a declaration
    // reads no value (LRM 20.6.2, 20.7), so its operand is not a read; neither is the size of a
    // dynamic array or queue, save where a solve chooses it (size_use). Where only state can
    // stand, in an index and in a function call that takes state, the size of an array whose
    // elements the constraint reads is state: that array is sized first (18.5.7.1).
    bool reads_random(const Expression& e) {
        bool found = false;
        const auto maybe = [&](const Expression& n) { return random_of(n).has_value(); };
        auto       scan =
          slang::ast::makeVisitor([&](auto&, const slang::ast::NamedValueExpression& n) { found |= maybe(n); },
                                  [&](auto& v, const slang::ast::MemberAccessExpression& n) {
                                      found |= maybe(n);
                                      v.visitDefault(n);
                                  },
                                  [&](auto& v, const slang::ast::CallExpression& n) {
                                      if (is_iterator_index(n)) {
                                          return; // the walk's, not the element's
                                      }
                                      if (const std::optional<uint32_t> prop = size_use(n)) {
                                          found |= !in_state_ || !std::ranges::binary_search(kind_->needs, *prop);
                                      } else if (!is_query_call(n) && !counted_array(n)) {
                                          const bool takes_state = constraint_call(n) == ConstraintCall::State;
                                          const Lowerer::Restore<bool> state(in_state_, in_state_ || takes_state);
                                          v.visitDefault(n);
                                      }
                                  },
                                  [&](auto& v, const slang::ast::ElementSelectExpression& n) {
                                      // What a member binds stands for the whole select, its index included.
                                      if (bound(n) != nullptr) {
                                          found |= maybe(n);
                                          return;
                                      }
                                      found |= maybe(n);
                                      n.value().visit(v);
                                      const Lowerer::Restore<bool> state(in_state_, true);
                                      n.selector().visit(v);
                                  });
        e.visit(scan);
        return found;
    }

    // The same for an index, where only state can stand.
    bool index_reads_random(const Expression& e) {
        const Lowerer::Restore<bool> state(in_state_, true);
        return reads_random(e);
    }

    // Whether `e` reads the number of elements of an array that a solve may resize.
    bool reads_count(const Expression& e) {
        bool found = false;
        auto scan  = slang::ast::makeVisitor([&](auto& v, const slang::ast::CallExpression& n) {
            const std::optional<uint32_t> prop = sizes_ != nullptr ? counted_array(n) : std::nullopt;
            found |= prop && sizes_->set[*prop];
            v.visitDefault(n);
        });
        e.visit(scan);
        return found;
    }

    // What the CrvPart instruction holds.
    ir::CrvModel finish(std::string_view class_name) {
        if (units.empty()) {
            (void)unit(); // a model has a block
        }
        crv::Finished finished = model_.finish();
        if (!finished.model) {
            l_.internal_error("internal: the model of a class's constraints: " + finished.error);
        }
        table_.model       = std::string(reinterpret_cast<const char*>(finished.model->data()), finished.model->size());
        table_.class_name  = std::string(class_name);
        table_.variables   = variables_;
        table_.blocks      = static_cast<uint32_t>(units.size());
        table_.constraints = std::move(constraints_);
        return std::move(table_);
    }

    // For the model of the class, in a class that uses a size: the names of the dynamic arrays
    // and queues, by the key of each, for reports, and the loops over one array that use the size of another,
    // which then waits also while the array has no element to iterate.
    void describe_class() {
        for (const Lowerer::ConstraintVariable& v : vars_) {
            if (!Lowerer::rand_shape(*v.type).dynamic()) {
                continue;
            }
            table_.names.resize(std::max<size_t>(table_.names.size(), v.key + 1));
            table_.names[v.key] = v.name;
        }
        table_.chooses_sizes = true;
    }

    // The size of an array of this solve, where state is read: by the size method here, and by
    // the queries through element_count.
    std::optional<ir::Index> input(const Expression& e, hir::Builder& b) override {
        // The receiver of an inline block, written out, is the object of the call.
        if (is_block_object(e, names_)) {
            return b.load(call_->self->lv(b, l_.loc(e)), l_.loc(e));
        }
        if (const Element* const element = bound(e); element != nullptr && !element->random) {
            const ir::Index value = b.load(element->place(b), l_.loc(e));
            read(e, value, b);
            return value;
        }
        if (&b != scratch) {
            const auto* call = e.as_if<slang::ast::CallExpression>();
            const auto  read = call != nullptr ? Lowerer::element_count_of(*call) : std::nullopt;
            if (!read || !read->method) {
                return std::nullopt;
            }
            const std::optional<ir::Index> size = element_count(*read->array, b);
            return size ? std::optional(b.convert(*size, l_.lower_type(*e.type), true, l_.loc(e))) : std::nullopt;
        }
        if (!e.type->isIntegral()) {
            return std::nullopt;
        }
        if (const std::optional<Term> list = list_term(e)) {
            return stand_in(*list, l_.make_int_type(list->width, e.type->isFourState()), l_.loc(e));
        }
        if (const std::optional<uint32_t> prop = size_use(e)) {
            return stand_in(size_of(*prop), l_.make_int_type(32, e.type->isFourState()), l_.loc(e));
        }
        if (const std::optional<RandomRef> ref = resolve(e)) {
            return scratch->load(array_stand_in(*ref, *e.type, l_.loc(e)), l_.loc(e));
        }
        // An input is a largest state expression without a connective: the connectives
        // are nodes of the model wherever they stand, since they decide which
        // evaluation errors a constraint hides (LRM 18.5.12).
        if (is_input(e)) {
            const uint32_t width = e.type->getBitWidth();
            if (const slang::ConstantValue value = constant_of(e); value.isInteger()) {
                if (value.integer().hasUnknown()) {
                    check_width(width, e);
                    return stand_in(error(width), l_.make_int_type(width, e.type->isFourState()), l_.loc(e));
                }
                return std::nullopt;
            }
            return stand_in(new_input(e, width), l_.make_int_type(width, e.type->isFourState()), l_.loc(e));
        }
        if (is_connective(e)) {
            const Term t = term(e);
            return stand_in(t, l_.make_int_type(t.width, e.type->isFourState()), l_.loc(e));
        }
        return std::nullopt;
    }

    // The analysis lists the arrays each constraint reads, and the translation finds them
    // again. Were they to differ, constraints would be split wrongly by what they wait for:
    // an element of a resizable array that is named here and not listed for the constraint
    // being translated stops the compiler.
    void listed(uint32_t prop) const {
        if (sizes_ != nullptr && sizes_->set[prop] && !std::ranges::binary_search(kind_->needs, prop)) {
            l_.internal_error(fmt::format("internal: a constraint uses the elements of '{}', which its analysis did "
                                          "not find",
                                          vars_[prop].name));
        }
    }

    std::optional<ir::Index> element_count(const Expression& array, hir::Builder& b) override {
        // Only in a class that uses a size can an array have another than it holds.
        if (&b != &out_ || sizes_ == nullptr) {
            return std::nullopt;
        }
        const std::optional<uint32_t> prop = property_of(array);
        if (!prop || !resizable(*prop)) {
            return std::nullopt;
        }
        counted_.push_back(*prop);
        return naming_.extent(*prop, false);
    }

    // Says that `variables` depend on the counts read since counted_ was cleared, those of the
    // arrays a solve may resize.
    void depends_on_counted(std::initializer_list<uint32_t> variables) {
        for (const uint32_t prop : counted_) {
            if (sizes_->set[prop]) {
                for (const uint32_t variable : variables) {
                    naming_.dep(variable, prop, ir::CrvDepKind::Read);
                }
            }
        }
        counted_.clear();
    }

    std::optional<ir::Place> variable_place(const slang::ast::ValueSymbol& vs, hir::Builder& b) override {
        if (call_ != nullptr && &vs == call_->names.object) {
            return call_->self->lv(b, to_source_loc(vs.location));
        }
        const auto it = prop_index_.find(&vs);
        if (&b != scratch || it == prop_index_.end() ||
            property_name(vs.as<slang::ast::ClassPropertySymbol>(), names_).reach != NameReach::Own) {
            return std::nullopt;
        }
        return array_stand_in(
          RandomRef{ .prop = it->second, .type = &vs.getType() }, vs.getType(), to_source_loc(vs.location));
    }

    std::optional<ir::Place> lvalue(const Expression& e, hir::Builder& b) override {
        if (const Element* const element = bound(e); element != nullptr && !element->random) {
            return element->place(b);
        }
        if (&b != scratch) {
            return std::nullopt;
        }
        if (const std::optional<RandomRef> ref = resolve(e)) {
            return array_stand_in(*ref, *e.type, l_.loc(e));
        }
        return std::nullopt;
    }

private:
    // The selects of an element of an array, through each of its unpacked dimensions.
    using Selects = std::vector<const slang::ast::ElementSelectExpression*>;
    // What a local of the scratch builder stands for.
    using StandIn = std::variant<Term, RandomRef>;
    // One step of a select from a stand-in to what is read.
    struct Step {
        ir::Index      instruction;
        hir::Inst::Tag tag;
    };

    // ---- Lists: a constraint over all elements of an array ----------------------------
    //
    // A reduction, `unique` or `inside` over an array, and a select with a random index
    // have as many terms as the array has elements in the call. The model holds a list
    // for each, and after its part a loop gives one member part per element, each of a
    // small model of its own whose output is what the element gives (crv's lists). One
    // path serves random and state arrays.

    // The call of a reduction method on an unpacked array that `e` is (LRM 7.12.3).
    static const slang::ast::CallExpression* reduction_of(const Expression& e) {
        const auto* call = e.as_if<slang::ast::CallExpression>();
        const bool  is   = call != nullptr && call->isSystemCall() && !call->arguments().empty() &&
                           Lowerer::is_reduction_method(call->getSubroutineName()) &&
                           call->arguments()[0]->type->isUnpackedArray();
        return is ? call : nullptr;
    }

    // Whether `n` is `item.index` of a `with` clause (LRM 7.12.4).
    static bool is_iterator_index(const slang::ast::CallExpression& n) {
        if (!n.isSystemCall() || n.getSubroutineName() != "index" || n.arguments().empty()) {
            return false;
        }
        const auto* named = n.arguments()[0]->as_if<slang::ast::NamedValueExpression>();
        return named != nullptr && named->symbol.kind == slang::ast::SymbolKind::Iterator;
    }

    // Whether `e` holds an operation over a whole array. It is translated, never computed
    // by the code of a call, whose statements differ (`||` in a `with` clause, and an
    // empty reduction, which is 0 there).
    static bool holds_list(const Expression& e) {
        bool found = false;
        auto scan  = slang::ast::makeVisitor(
          [&](auto& v, const slang::ast::CallExpression& n) {
              found |= reduction_of(n) != nullptr;
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::InsideExpression& n) {
              for (const Expression* member : n.rangeList()) {
                  found |= member->type->isUnpackedArray();
              }
              v.visitDefault(n);
          });
        e.visit(scan);
        return found;
    }

    // The select with a random index along `path` that is closest to its base. A
    // reduction is along the path of its array.
    const slang::ast::ElementSelectExpression* random_select(const Expression& path) {
        const slang::ast::ElementSelectExpression* found = nullptr;
        for (const Expression* at = &path; at != nullptr && bound(*at) == nullptr;) {
            if (const auto* select = at->as_if<slang::ast::ElementSelectExpression>()) {
                const slang::ast::Type& of = select->value().type->getCanonicalType();
                if (of.isUnpackedArray() && of.kind != slang::ast::SymbolKind::AssociativeArrayType &&
                    !is_index_input(select->selector())) {
                    found = select;
                }
                at = &select->value();
            } else if (const auto* member = at->as_if<slang::ast::MemberAccessExpression>()) {
                at = &member->value();
            } else if (const auto* range = at->as_if<slang::ast::RangeSelectExpression>()) {
                at = &range->value();
            } else if (const auto* cast = at->as_if<slang::ast::ConversionExpression>()) {
                at = &cast->operand();
            } else if (const auto* call = reduction_of(*at)) {
                at = call->arguments()[0];
            } else {
                at = nullptr;
            }
        }
        return found;
    }

    // `e` as a list of the model, if it is a reduction or selects with a random index.
    std::optional<Term> list_term(const Expression& e) {
        const slang::ast::CallExpression* call = reduction_of(e);
        if (call == nullptr && e.kind != ExpressionKind::ElementSelect && e.kind != ExpressionKind::RangeSelect &&
            e.kind != ExpressionKind::MemberAccess) {
            return std::nullopt;
        }
        const slang::ast::ElementSelectExpression* select = random_select(e);
        if (select == nullptr && call == nullptr) {
            return std::nullopt;
        }
        // Reached once for each kind of part (Sizes::Kind): one list serves.
        const auto at = lists_of_.find({ &e, source_ });
        if (at != lists_of_.end()) {
            return at->second;
        }
        const uint32_t width = e.type->getBitWidth();
        check_width(width, e);
        const Term t = select != nullptr
                         ? over_index(*select, width, [&e](ConstraintBuilder& member) { return member.term(e); })
                         : reduction(*call);
        lists_of_.emplace(std::pair{ &e, source_ }, t);
        return t;
    }

    // What a list reads of `array`: its random variables, or else it is state.
    struct Source {
        const Expression*        array;
        std::optional<RandomRef> random;
        std::optional<Window>    window;

        // The array the elements are selected from: that of a slice, else `array` itself.
        const Expression& base() const {
            const auto* range = window ? &array->as<slang::ast::RangeSelectExpression>() : nullptr;
            return range != nullptr ? range->value() : *array;
        }
    };

    Source source(const Expression& array) {
        Source     found{ .array = &array };
        const auto range = array.as_if<slang::ast::RangeSelectExpression>();
        found.random     = random_of(range != nullptr ? range->value() : array);
        if (range != nullptr) {
            const ir::Ref i64 = l_.make_int_type(64, false);
            found.window      = Window{ .first = l_.make_temp_cell(i64, "crv_slice_first"),
                                        .count = l_.make_temp_cell(i64, "crv_slice_count") };
            if (array.type->getCanonicalType().kind != slang::ast::SymbolKind::QueueType) {
                const auto* of =
                  range->value().type->getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>();
                if (of != nullptr && of->range.left > of->range.right) {
                    found.window->step = -1;
                }
            }
        }
        return found;
    }

    // Emits the indexes that the slice of a random array names, into its window.
    void slice_window(const Source& of) {
        const auto&         range = of.array->as<slang::ast::RangeSelectExpression>();
        const ir::SourceLoc l     = l_.loc(range);
        const ir::Ref       i64   = l_.make_int_type(64, false);
        // An x or z bit in a bound is an error in a constraint (18.3). The bound keeps its
        // width: one too wide to be an index must not be cut to one that is.
        const auto known = [&](ir::Index v) {
            const ir::ValueType t = out_.type_of(v);
            if (t.four_state) {
                require(out_, out_.unary(hir::Inst::Tag::IsUnknown, v, l), *of.array);
                v = out_.to_two(v, l_.make_int_type(t.width, false), l);
            }
            return v;
        };
        ir::Index first{};
        ir::Index count{};
        if (of.array->type->getCanonicalType().kind == slang::ast::SymbolKind::QueueType) {
            const ir::Place place =
              of.random ? naming_.place(of.random->prop) : l_.lower_array_operand(of.base(), out_).value;
            const ir::Index size = of.random ? held_count(of.random->prop) : out_.container_size(place, l);
            const Lowerer::QueueDollarCtx queue{ place, l_.lower_type(*of.base().type), [size](hir::Builder&) {
                                                    return size;
                                                } };
            const auto [left, right] = l_.lower_queue_bounds(range, queue, out_);
            // Each bound has its own width.
            ir::Index     lo    = known(left);
            ir::Index     hi    = known(right);
            const ir::Ref wide  = l_.make_int_type(std::max(out_.type_of(lo).width, out_.type_of(hi).width), false);
            lo                  = out_.convert(lo, wide, true, l);
            hi                  = out_.convert(hi, wide, true, l);
            const ir::Index one = out_.constant(l_.module_.pool.put_int(wide, 1), l);
            const ir::Index n   = out_.binary(hir::Inst::Tag::Add, out_.binary(hir::Inst::Tag::Sub, hi, lo, l), one, l);
            const ir::Index none     = out_.constant(l_.module_.pool.put_int(l_.make_int_type(1, false), 0), l);
            const auto [start, held] = l_.cut_to_queue(lo, n, none, size, out_, l);
            first                    = out_.convert(start, i64, false, l);
            count                    = held;
        } else {
            const ir::Index left  = l_.lower_select_bound(range.left(), std::nullopt, out_, l);
            const ir::Index right = l_.lower_select_bound(range.right(), std::nullopt, out_, l);
            const auto [a, z]     = l_.select_ends(range, left, right, out_);
            // As written for `[a:b]`, the lowest and highest index for the indexed forms.
            const bool simple   = range.getSelectionKind() == slang::ast::RangeSelectionKind::Simple;
            const auto of_array = of.array->type->getCanonicalType().getFixedRange();
            count               = word(of_array.width(), l);
            // A first index far outside the array is brought to one that is still outside it
            // and that the walk can hold.
            const slang::ConstantRange base  = of.base().type->getCanonicalType().getFixedRange();
            const ir::Index            value = known(simple || of.window->step > 0 ? a : z);
            const ir::Ref              wide  = l_.make_int_type(out_.type_of(value).width, false);
            const auto                 bound = [&](int64_t v) {
                return out_.convert(
                  out_.constant(l_.module_.pool.put_int(i64, static_cast<uint64_t>(v)), l), wide, true, l);
            };
            const int64_t   span = of_array.width();
            const ir::Index low  = bound(int64_t{ base.lower() } - span);
            const ir::Index high = bound(int64_t{ base.upper() } + span);
            ir::Index       kept = out_.select(out_.binary(hir::Inst::Tag::SLt, value, low, l), low, value, l);
            kept                 = out_.select(out_.binary(hir::Inst::Tag::SLt, high, kept, l), high, kept, l);
            first                = out_.convert(kept, i64, true, l);
        }
        out_.assign(of.window->first.lv(out_, l), first, l);
        out_.assign(of.window->count.lv(out_, l), count, l);
    }

    // The number of elements that `prop` has in this solve.
    ir::Index held_count(uint32_t prop) {
        return sizes_ != nullptr ? naming_.extent(prop, false) : naming_.current(prop);
    }

    // The Boolean of a list that says that its array is there, and the fault of reaching it,
    // without which no member is described.
    struct Present {
        crv::Expr                expr{};
        std::optional<ir::Index> fault{};
    };

    Present present(const Source& of, const Expression* with) {
        const std::optional<uint32_t> prop  = of.random ? std::optional(of.random->prop) : std::nullopt;
        const bool                    sized = prop && resizable(*prop) && sizes_ != nullptr && sizes_->set[*prop];
        // A random array of the object is always there. One whose size a solve may choose
        // is a variable all the same: the walk of the sizes takes it as random until then.
        if (of.random && !of.window && !sized) {
            return { .expr = model_.constant(1, 1) };
        }
        const ir::SourceLoc l      = l_.loc(*of.array);
        const Term          t      = new_variable(1);
        const uint32_t      number = variables_ - 1;
        if (sized) {
            listed(*prop);
            naming_.dep(number, *prop, ir::CrvDepKind::Read);
            // The sizes that the members use wait for this one, also while there are none.
            if (with != nullptr) {
                auto scan = slang::ast::makeVisitor([&](auto& v, const slang::ast::CallExpression& n) {
                    if (const std::optional<uint32_t> used = size_use(n)) {
                        naming_.dep(number, *used, ir::CrvDepKind::May);
                    }
                    v.visitDefault(n);
                });
                with->visit(scan);
            }
        }
        const ir::Index fault = reached(l, "crv_list_fault", [&] {
            if (!of.random) {
                read_place(l_.lower_array_operand(of.base(), out_).value, *of.base().type, l);
            }
            if (of.window) {
                slice_window(of);
            }
            const ir::Index one = out_.constant(l_.module_.pool.put_int(l_.make_int_type(1, false), 1), l);
            l_.give_value(out_, word(number, l), one, l);
        });
        return { .expr = t.expr, .fault = fault };
    }

    // Emits the loops of the members of a list where its array is there, `body` for each
    // of the array's elements, in the order of positions from its left bound.
    void emit_members(const Source& of, const Present& there, const std::function<void(const Element& array)>& body) {
        const ir::SourceLoc l    = l_.loc(*of.array);
        const auto          emit = [&] {
            const Lowerer::Restore<ConstraintScope*> scope(l_.constraint_scope_, this);
            Element array{ .random = of.random, .type = of.base().type.get(), .window = of.window };
            if (array.random) {
                array.random->type = array.type;
            } else {
                const ir::Place place = l_.lower_array_operand(of.base(), out_).value;
                array.place           = [place](hir::Builder&) { return place; };
            }
            body(array);
        };
        // A list of a block that is off takes no members (18.9).
        if (!there.fault) {
            when_on(l, emit);
            return;
        }
        out_.open_region();
        emit();
        const ir::ExtraSlice then = out_.close_region();
        out_.open_region();
        const ir::ExtraSlice other = out_.close_region();
        out_.cond(out_.binary(hir::Inst::Tag::Eq, *there.fault, none_fault(l), l), then, other, l);
    }

    // Emits a loop over the positions of the array `of`, from 0, with `body` for the element
    // at each and the cell of the position.
    void walk(const Element&                                                                 of,
              ir::SourceLoc                                                                  l,
              const std::function<void(const Element& element, const Lowerer::TempCell& k)>& body) {
        using T                         = hir::Inst::Tag;
        const ir::Ref               i32 = l_.make_int_type(32, false);
        const Lowerer::DeclIndexMap map = Lowerer::decl_index_map(*of.type);
        const auto              integer = [&](uint64_t v) { return out_.constant(l_.module_.pool.put_int(i32, v), l); };
        const Lowerer::TempCell k       = l_.make_temp_cell(i32, "crv_position");
        const Lowerer::TempCell bound   = l_.make_temp_cell(i32, "crv_positions");
        const Lowerer::TempCell at      = l_.make_temp_cell(i32, "crv_index");
        ir::Index               count{};
        if (of.window) {
            count = out_.convert(out_.load(of.window->count.lv(out_, l), l), i32, false, l);
        } else if (map.fixed) {
            count = integer(map.fixed_count);
        } else if (of.random) {
            // Never the length of a loop, which asks for the walk of the sizes: that walk has
            // to see every member of the root parts' lists. A list over an array whose size is
            // yet to be chosen is in a constraint that the solve leaves out.
            count = out_.convert(held_count(of.random->prop), i32, false, l);
        } else {
            count = out_.convert(out_.container_size(of.place(out_), l), i32, false, l);
        }
        out_.assign(bound.lv(out_, l), count, l);
        out_.assign(k.lv(out_, l), integer(0), l);

        out_.open_region();
        const ir::Index more = out_.binary(T::SLt, out_.load(k.lv(out_, l), l), out_.load(bound.lv(out_, l), l), l);
        const ir::ExtraSlice cond = out_.close_region();

        out_.open_region();
        const ir::Index position = out_.load(k.lv(out_, l), l);
        ir::Index       index{};
        if (of.window) {
            const ir::Index first = out_.convert(out_.load(of.window->first.lv(out_, l), l), i32, true, l);
            index                 = out_.binary(of.window->step > 0 ? T::Add : T::Sub, first, position, l);
        } else {
            index = l_.decl_index_at(map, position, i32, out_, l);
        }
        out_.assign(at.lv(out_, l), index, l);
        const slang::ast::Type& type = *of.type->getArrayElementType();
        Element                 element{ .type = &type };
        if (of.random) {
            element.random = of.random;
            element.random->selects.push_back({ .at = at });
            element.random->type = &type;
        } else {
            const ir::Ref array = l_.lower_type(*of.type);
            element.place       = [this, place = of.place, at, array, l](hir::Builder& b) {
                return b.elem_select(place(b), b.load(at.lv(b, l), l), array, l);
            };
        }
        body(element, k);
        const ir::ExtraSlice each = out_.close_region();

        out_.open_region();
        out_.assign(k.lv(out_, l), out_.binary(T::Add, out_.load(k.lv(out_, l), l), integer(1), l), l);
        const ir::ExtraSlice step = out_.close_region();
        out_.loop(cond, more, each, step, /*bottom_test*/ false, l);
    }

    // The same, over the singular elements, descending into the elements that are arrays
    // (LRM 11.4.13, 18.5.4).
    void walk_leaves(const Element& of, ir::SourceLoc l, const std::function<void(const Element& leaf)>& body) {
        walk(of, l, [&](const Element& element, const Lowerer::TempCell&) {
            if (element.type->isUnpackedArray()) {
                walk_leaves(element, l, body);
            } else {
                body(element);
            }
        });
    }

    // Where in the source a list stands, which the sheets of its members take over. A list
    // keeps it: the loops of the members are emitted after the whole model is translated.
    struct Context {
        const ConstraintSource*  from   = nullptr;
        size_t                   source = 0;
        const Sizes::Kind*       kind   = nullptr;
        std::vector<uint32_t>    over;
        Bound                    bound;
        std::optional<ir::Index> on;
    };

    Context context() const {
        return { symbol_, source_, kind_, over_, bound_, on_ };
    }

    // Emits the model of one member of list `list`, whose part follows that of `owner`.
    void one_member(const Context&                                 at,
                    ir::Index                                      owner,
                    const Member&                                  member,
                    uint32_t                                       list,
                    const std::function<void(ConstraintBuilder&)>& translate) {
        ConstraintBuilder                        sheet(l_, vars_, out_, naming_, sizes_, call_);
        const Lowerer::Restore<ConstraintScope*> scope(l_.constraint_scope_, &sheet);
        sheet.enter(*at.from);
        sheet.source_ = at.source;
        sheet.kind_   = at.kind;
        sheet.over_   = at.over;
        sheet.bound_  = at.bound;
        sheet.on_     = at.on;
        translate(sheet);
        member(sheet, owner, list);
    }

    // The value of the singular element `of` of `array`.
    Term element_term(const Element& of, const Expression& array) {
        if (of.random) {
            return variable(*of.random, array);
        }
        if (!of.type->isIntegral()) {
            refuse(E(413), array, "a constraint over a value that is not integral is not supported");
        }
        const uint32_t width = of.type->getBitWidth();
        check_width(width, array);
        const Term          t      = new_variable(width);
        const uint32_t      number = variables_ - 1;
        const ir::SourceLoc l      = l_.loc(array);
        give(l, { number }, [&] { l_.give_value(out_, word(number, l), out_.load(of.place(out_), l), l); });
        return t;
    }

    // A reduction (LRM 7.12.3, 18.5.7.2): the operator over the value of the `with` clause,
    // or the element, for each element.
    Term reduction(const slang::ast::CallExpression& call) {
        const Expression& array = *call.arguments()[0];
        const auto [with, iterator] =
          std::get<slang::ast::CallExpression::SystemCallInfo>(call.subroutine).getIteratorInfo();
        const std::string_view name      = call.getSubroutineName();
        const auto             operation = name == "sum"       ? CRV_LIST_OPERATION_SUM
                                           : name == "product" ? CRV_LIST_OPERATION_PRODUCT
                                           : name == "and"     ? CRV_LIST_OPERATION_AND
                                           : name == "or"      ? CRV_LIST_OPERATION_OR
                                                               : CRV_LIST_OPERATION_XOR;
        if (!call.type->isIntegral()) {
            refuse(E(413), call, "a constraint over a value that is not integral is not supported");
        }
        const uint32_t width = call.type->getBitWidth();
        check_width(width, call);
        const bool      is_signed = call.type->isSigned();
        const Source    of        = source(array);
        const Present   there     = present(of, with);
        const crv::List list      = model_.list(operation, width, there.expr, {});
        lists.emplace_back(
          [this, from = context(), of, there, width, is_signed, with, iterator, &array, number = list.index](
            ir::Index owner, const Member& member) {
              const ir::SourceLoc l = l_.loc(array);
              if (iterator != nullptr) {
                  l_.declare_storage(iterator->as<slang::ast::VariableSymbol>(), /*force_frame*/ true);
              }
              emit_members(of, there, [&](const Element& walked) {
                  walk(walked, l, [&](const Element& element, const Lowerer::TempCell& k) {
                      if (iterator != nullptr && !element.random) {
                          const ir::Place item = l_.value_lvalue(*iterator, out_, l);
                          l_.emit_agg_copy(item, element.place(out_), l_.lower_type(*element.type), out_, l);
                      }
                      l_.iter_stack_.push_back({ .var = iterator, .index = k, .map = Lowerer::decl_index_map(array) });
                      one_member(from, owner, member, number, [&](ConstraintBuilder& sheet) {
                          if (iterator != nullptr && element.random) {
                              sheet.bound_.emplace_back(iterator, element);
                          }
                          const Term v = with != nullptr ? sheet.term(*with) : sheet.element_term(element, array);
                          sheet.model_.output(sheet.resize(v, width, is_signed).expr);
                      });
                      l_.iter_stack_.pop_back();
                  });
              });
          });
        return { list.expr, width };
    }

    // Whether `value` is an element of the array `member` of a set (LRM 11.4.13), `compared`
    // being their comparison, which gives the types of both.
    Term contains(const slang::ast::BinaryExpression& compared, const Expression& member) {
        if (const slang::ast::ElementSelectExpression* select = random_select(member)) {
            return over_index(*select, 1, [&](ConstraintBuilder& sheet) { return sheet.contains(compared, member); });
        }
        const slang::ast::Type& type      = *compared.right().type;
        const uint32_t          width     = type.getBitWidth();
        const bool              is_signed = type.isSigned();
        check_width(width, member);
        const Term      value     = term(compared.left());
        const Source    of        = source(member);
        const Present   there     = present(of, nullptr);
        const crv::Expr operand[] = { value.expr };
        const crv::List list      = model_.list(CRV_LIST_OPERATION_CONTAINS, 1, there.expr, operand);
        lists.emplace_back([this, from = context(), of, there, width, is_signed, &member, number = list.index](
                             ir::Index owner, const Member& part) {
            const ir::SourceLoc l = l_.loc(member);
            emit_members(of, there, [&](const Element& walked) {
                walk_leaves(walked, l, [&](const Element& leaf) {
                    one_member(from, owner, part, number, [&](ConstraintBuilder& sheet) {
                        const Term v = sheet.element_term(leaf, member);
                        sheet.model_.output(sheet.resize(v, width, is_signed).expr);
                    });
                });
            });
        });
        return { list.expr, 1 };
    }

    // `unique` over its group (LRM 18.5.4): the variables listed and the leaf elements of the
    // arrays and slices.
    crv::Expr unique_group(const slang::ast::UniquenessConstraint& c) {
        for (const Expression* item : c.items) {
            if (selects_by_random_index(*item)) {
                refuse(E(412), *item, "a random index in a unique constraint is not supported");
            }
        }
        std::vector<crv::Expr>         scalars;
        std::vector<crv::Expr>         covered; // evaluated, but in the group through their array
        std::vector<Source>            arrays;
        std::vector<Present>           there;
        std::vector<const Expression*> states;
        for (const Expression* item : c.items) {
            if (!reads_random(*item)) {
                // A state operand written the same way twice counts once (docs/lrm/990.md).
                if (std::ranges::any_of(states, [&](const Expression* s) { return s->isEquivalentTo(*item); })) {
                    continue;
                }
                states.push_back(item);
                // An element of a state array that the list has as a whole is one member with
                // it (docs/lrm/990.md). It is still read, for the errors of its index.
                if (!item->type->isUnpackedArray() && element_of_item(*item, c)) {
                    const Term t = term(*item);
                    covered.push_back(model_.equal(t.expr, t.expr));
                    continue;
                }
            }
            if (item->type->isUnpackedArray()) {
                check_array(*item);
                arrays.push_back(source(*item));
                there.push_back(present(arrays.back(), nullptr));
            } else {
                check(*item);
                scalars.push_back(term(*item).expr);
            }
        }
        // Which of the members are one variable is the solver's to say, and a group of fewer
        // than two has no effect (docs/lrm/990.md, 991.md).
        crv::Expr all{};
        if (arrays.empty()) {
            all = model_.unique(scalars);
        } else {
            all = there.front().expr;
            for (size_t k = 1; k < there.size(); ++k) {
                all = model_.and_(all, there[k].expr);
            }
        }
        const std::optional<crv::List> list =
          arrays.empty() ? std::nullopt : std::optional(model_.list(CRV_LIST_OPERATION_UNIQUE, 1, all, scalars));
        for (size_t k = 0; k < arrays.size(); ++k) {
            lists.emplace_back([this, from = context(), of = arrays[k], at = there[k], number = list->index](
                                 ir::Index owner, const Member& member) {
                const ir::SourceLoc l = l_.loc(*of.array);
                emit_members(of, at, [&](const Element& walked) {
                    walk_leaves(walked, l, [&](const Element& leaf) {
                        one_member(from, owner, member, number, [&](ConstraintBuilder& sheet) {
                            sheet.model_.output(sheet.element_term(leaf, *of.array).expr);
                        });
                    });
                });
            });
        }
        crv::Expr holds = list ? list->expr : all;
        for (const crv::Expr& read : covered) {
            holds = model_.and_(holds, read);
        }
        return holds;
    }

    // Whether `e` selects an element of an array by a random index.
    bool selects_by_random_index(const Expression& e) {
        bool found = false;
        auto scan  = slang::ast::makeVisitor([&](auto& v, const slang::ast::ElementSelectExpression& n) {
            found |= n.value().type->isUnpackedArray() && index_reads_random(n.selector());
            v.visitDefault(n);
        });
        e.visit(scan);
        return found;
    }

    // Whether `e` selects an element of an array that is itself an item of `c`.
    static bool element_of_item(const Expression& e, const slang::ast::UniquenessConstraint& c) {
        for (const Expression* at = &e; const auto* select = at->as_if<slang::ast::ElementSelectExpression>();) {
            at = &select->value();
            if (std::ranges::any_of(c.items, [&](const Expression* item) { return item->isEquivalentTo(*at); })) {
                return true;
            }
        }
        return false;
    }

    // The position in the array of `select`, from 0 at its left bound, that its index names,
    // as a walk of the array counts them. A position past the elements is none.
    Term position_of(const slang::ast::ElementSelectExpression& select) {
        const Expression&   array = select.value();
        const Expression&   index = select.selector();
        const ir::SourceLoc l     = l_.loc(select);
        // In the index of a queue, `$` is its last element (LRM 7.10.4).
        const Lowerer::Restore<std::optional<Lowerer::QueueDollarCtx>> dollar(l_.queue_dollar_);
        if (array.type->getCanonicalType().kind == slang::ast::SymbolKind::QueueType) {
            const std::optional<RandomRef> random = random_of(array);
            const ir::Place place = random ? naming_.place(random->prop) : l_.lower_lvalue(array, out_, Access::Read);
            // Emitted where the `$` is lowered, which may be the code of an input.
            l_.queue_dollar_ =
              Lowerer::QueueDollarCtx{ place,
                                       l_.lower_type(*array.type),
                                       [this, &array, place, random, l](hir::Builder& b) {
                                           if (const auto size = element_count(array, b)) {
                                               return *size;
                                           }
                                           return random ? naming_.current(random->prop) : b.container_size(place, l);
                                       } };
        }
        const Term                  at        = term(index);
        const bool                  is_signed = index.type->isSigned();
        const Lowerer::DeclIndexMap map       = Lowerer::decl_index_map(*array.type);
        if (!is_signed && map.first == 0 && map.step == 1) {
            return at;
        }
        // As wide as any index, so that one below the range reads as one far above it.
        const Term wide  = resize(at, 64, is_signed);
        const Term first = constant(64, static_cast<uint64_t>(static_cast<int64_t>(map.first)));
        return { map.step == 1 ? model_.subtract(wide.expr, first.expr) : model_.subtract(first.expr, wide.expr), 64 };
    }

    // What has the random index of `select`: the solver chooses among what `body` gives for
    // each element of the array in its place (18.5.7.1).
    Term over_index(const slang::ast::ElementSelectExpression&     select,
                    uint32_t                                       width,
                    const std::function<Term(ConstraintBuilder&)>& body) {
        const Expression& array     = select.value();
        const Term        at        = position_of(select);
        const Source      of        = source(array);
        const Present     there     = present(of, nullptr);
        const crv::Expr   operand[] = { at.expr };
        const crv::List   list      = model_.list(CRV_LIST_OPERATION_ELEMENT, width, there.expr, operand);
        lists.emplace_back([this, from = context(), of, there, width, body, &select, number = list.index](
                             ir::Index owner, const Member& member) {
            const ir::SourceLoc l = l_.loc(select);
            emit_members(of, there, [&](const Element& walked) {
                walk(walked, l, [&](const Element& element, const Lowerer::TempCell&) {
                    one_member(from, owner, member, number, [&](ConstraintBuilder& sheet) {
                        sheet.bound_.emplace_back(static_cast<const Expression*>(&select), element);
                        // Where the element has no value, the member has an error, and the solver
                        // selects no such member (docs/lrm/1005.md).
                        const Term v = body(sheet);
                        sheet.model_.output(sheet.resize(v, width, false).expr);
                    });
                });
            });
        });
        return { list.expr, width };
    }

    // The array or slice `e` of a reduction, `inside` or `unique`.
    void check_array(const Expression& e) {
        if (e.type->getCanonicalType().kind == slang::ast::SymbolKind::AssociativeArrayType) {
            refuse(E(412), e, "a constraint over an associative array is not supported");
        }
        if (bound(e) != nullptr) {
            return;
        }
        if (const auto* range = e.as_if<slang::ast::RangeSelectExpression>()) {
            // The bounds are computed by the code of the call.
            if (!is_index_input(range->left()) || !is_index_input(range->right())) {
                refuse(E(412),
                       *range,
                       "a random bound of a slice in a constraint, or one with `?:`, a logical operator or a "
                       "reduction, is not supported");
            }
            check(range->left());
            check(range->right());
            check_array(range->value());
            return;
        }
        if (const auto* select = e.as_if<slang::ast::ElementSelectExpression>()) {
            check(select->selector());
            check_array(select->value());
            return;
        }
        if (const std::optional<uint32_t> prop = property_of(e)) {
            check_random_property(*prop, e);
            return;
        }
        check(e);
    }

    // The variable of this model that is the value of guard `k` of guards_, where the guards
    // before it hold, described by a constraint of its own.
    uint32_t shared_guard(size_t k) {
        if (k < shared_.size() && shared_[k]) {
            return *shared_[k];
        }
        const Term     t      = new_variable(1);
        const uint32_t number = variables_ - 1;
        naming_.random(number);
        crv::Expr value = node(guards_[k]);
        for (size_t j = k; j-- > 0;) {
            value = model_.select(node(guards_[j]), value, model_.constant(1, 0));
        }
        (void)model_.constraint(blocks_[unit()], model_.equal(t.expr, value));
        constraints_.push_back({ to_source_span(guards_[k].predicate->sourceRange), symbol_->name });
        return number;
    }

    [[noreturn]] void refuse(Code code, const Expression& e, std::string why) {
        l_.cur_range_ = e.sourceRange;
        l_.unsupported(code, std::move(why));
    }
    [[noreturn]] void refuse_range(Code code, slang::SourceRange range, std::string why) {
        l_.cur_range_ = range;
        l_.unsupported(code, std::move(why));
    }
    [[noreturn]] void illegal(Code code, const Expression& e, std::string why) {
        l_.cur_range_ = e.sourceRange;
        l_.illegal(code, std::move(why));
    }
    void check_width(uint32_t width, const Expression& e) {
        if (width > 64) {
            refuse(E(416), e, "a constraint over a vector wider than 64 bits is not supported");
        }
    }

    Term constant(uint32_t width, uint64_t value) {
        return { model_.constant(width, value & mask(width)), width, value & mask(width) };
    }

    // `t` cut or extended to `width` bits.
    Term resize(const Term& t, uint32_t width, bool is_signed) {
        if (width == t.width) {
            return t;
        }
        if (t.known) {
            const bool negative = is_signed && ((*t.known >> (t.width - 1)) & 1) != 0;
            return constant(width, negative ? *t.known | ~mask(t.width) : *t.known);
        }
        if (width < t.width) {
            return { model_.truncate(t.expr, width), width };
        }
        return { is_signed ? model_.sign_extend(t.expr, width) : model_.zero_extend(t.expr, width), width };
    }

    // A variable of the model that the calls give a value, or leave without one.
    Term new_variable(uint32_t width) {
        ++variables_;
        return { model_.variable(width).expr, width };
    }

    // A node that no call gives a value: an evaluation error.
    Term error(uint32_t width) {
        return new_variable(width);
    }

    // Emits `code` as an attempt, in which reads are tested (see read): a fault in it ends it,
    // and leaves a variable that it has not yet given a value without one. Returns the fault.
    template<typename Code>
    ir::Index attempt(ir::SourceLoc l, Code&& code) {
        out_.open_region();
        {
            const Lowerer::Restore<bool> on(in_input_, true);
            code();
        }
        return out_.attempt(out_.close_region(), l);
    }

    // Emits the code of a call that gives `variables` their values, each with give_value: where
    // the block is in force, in an attempt, with the counts it reads recorded.
    template<typename Code>
    void give(ir::SourceLoc l, std::initializer_list<uint32_t> variables, Code&& code) {
        counted_.clear();
        when_on(l, [&] { attempt(l, code); });
        depends_on_counted(variables);
    }

    Term new_input(const Expression& e, uint32_t width) {
        check_width(width, e);
        // A part translated once for each kind reads the guards around it each time: one
        // input serves.
        const auto [at, first] = inputs_.try_emplace({ &e, source_ });
        if (!first) {
            return at->second;
        }
        const Term          t = at->second = new_variable(width);
        const uint32_t      number = variables_ - 1;
        const ir::SourceLoc l      = l_.loc(e);
        give(l, { number }, [&] { l_.give_value(out_, word(number, l), l_.lower_expr(e, out_), l); });
        return t;
    }

    // Emits `emit` where the block being translated is in force (see select_block): an input of an
    // off block is not evaluated (LRM 18.9).
    template<typename Emit>
    void when_on(ir::SourceLoc l, Emit&& emit) {
        if (!on_) {
            emit();
            return;
        }
        out_.open_region();
        emit();
        const ir::ExtraSlice then_region = out_.close_region();
        out_.open_region();
        const ir::ExtraSlice else_region = out_.close_region();
        out_.cond(out_.binary(hir::Inst::Tag::Ne, *on_, word(0, l), l), then_region, else_region, l);
    }

    bool resizable(uint32_t prop) const {
        return Lowerer::rand_shape(*vars_[prop].type).dynamic();
    }

    // The rand dynamic array or queue of the object, of elements that are not class handles,
    // whose number of elements `call` reads.
    std::optional<uint32_t> counted_array(const slang::ast::CallExpression& call) {
        const auto read = Lowerer::element_count_of(call);
        const auto prop = read ? property_of(*read->array) : std::nullopt;
        return prop && resizable(*prop) ? prop : std::nullopt;
    }

    // The array whose size `e` uses as a random variable: by the size method (LRM 18.4), where
    // the constraint reads no element of it (18.5.7.1). A query reads the size (18.5.11).
    std::optional<uint32_t> size_use(const Expression& e) {
        const auto* call = e.as_if<slang::ast::CallExpression>();
        if (sizes_ == nullptr || call == nullptr || call->getSubroutineName() != "size") {
            return std::nullopt;
        }
        const std::optional<uint32_t> prop = counted_array(*call);
        return prop && sizes_->set[*prop] ? prop : std::nullopt;
    }

    // The variable of the model that is the size of `prop`: 0 to the bound of a queue, else to
    // the greatest `int` (LRM 7.10.1).
    Term size_of(uint32_t prop) {
        for (const auto& [other, size] : size_vars_) {
            if (other == prop) {
                return size;
            }
        }
        uint64_t                bound = INT32_MAX;
        const slang::ast::Type& type  = vars_[prop].type->getCanonicalType();
        if (const auto* queue = type.as_if<slang::ast::QueueType>(); queue != nullptr && queue->maxBound != 0) {
            bound = queue->maxBound + uint64_t{ 1 };
        }
        const crv::Range range[] = { { 0, bound } };
        ++variables_;
        const crv::Variable var = model_.variable_in(32, range);
        name_size(prop, var.index, to_source_loc(vars_[prop].location));
        return size_vars_.emplace_back(prop, Term{ var.expr, 32 }).second;
    }

    // The block of the model for the next constraint: a new one in a class that uses a size,
    // else that of the source block.
    uint32_t unit() {
        if (sizes_ == nullptr) {
            const auto at = std::ranges::find(units, source_);
            if (at != units.end()) {
                return static_cast<uint32_t>(at - units.begin());
            }
        }
        units.push_back(source_);
        blocks_.push_back(model_.block());
        return static_cast<uint32_t>(units.size() - 1);
    }

    // What the foreach loops and the guards around a constraint read and use.
    struct Around {
        std::vector<uint32_t> needs;
        std::vector<uint32_t> sets;        // the sizes the guards use
        size_t                outside = 0; // of them, those of guards around the innermost loop
    };

    // Adds what `e` reads to `around`: the arrays whose elements or number of elements it
    // reads to `needs`, and the sizes it uses as random variables to `sets`.
    void read(const Expression& e, Around& around, Sizes& found) {
        auto scan = slang::ast::makeVisitor(
          [&](auto& v, const slang::ast::ElementSelectExpression& n) {
              Selects selects;
              if (const std::optional<uint32_t> prop = element_of(n, selects); prop && resizable(*prop)) {
                  around.needs.push_back(*prop);
              }
              v.visitDefault(n);
          },
          [&](auto&, const slang::ast::NamedValueExpression& n) { whole_array(n, around); },
          [&](auto& v, const slang::ast::MemberAccessExpression& n) {
              whole_array(n, around);
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::CallExpression& n) {
              if (const std::optional<uint32_t> prop = counted_array(n)) {
                  if (n.getSubroutineName() == "size") {
                      around.sets.push_back(*prop);
                      found.set[*prop] = true;
                  } else if (!vars_[*prop].shared) {
                      around.needs.push_back(*prop);
                  }
              } else if (!is_query_call(n)) {
                  v.visitDefault(n);
              }
          });
        e.visit(scan);
    }

    // A constraint that reads an array as a whole reads each of its elements.
    void whole_array(const Expression& e, Around& around) {
        if (const std::optional<uint32_t> prop = property_of(e); prop && resizable(*prop) && !vars_[*prop].shared) {
            around.needs.push_back(*prop);
        }
    }

    void analyze_items(const slang::ast::Constraint& c, const Around& around, Sizes& found) {
        if (c.kind == slang::ast::ConstraintKind::List) {
            for (const slang::ast::Constraint* item : c.as<slang::ast::ConstraintList>().list) {
                analyze_items(*item, around, found);
            }
            return;
        }
        std::vector<Sizes::Kind> kinds;
        analyze_parts(c, around, kinds, found);
        if (kinds.empty()) {
            std::vector<uint32_t> needs = around.needs;
            std::ranges::sort(needs);
            kinds.push_back({ std::move(needs), {} }); // as an empty set under a guard
        }
        found.items.emplace(&c, std::move(kinds));
    }

    // Sorts the parts of `c` into `kinds`, by the arrays whose elements they read.
    void analyze_parts(const slang::ast::Constraint& c,
                       const Around&                 around,
                       std::vector<Sizes::Kind>&     kinds,
                       Sizes&                        found) {
        using slang::ast::ConstraintKind;
        const auto guarded = [&](const Expression& predicate, const slang::ast::Constraint& body) {
            Around inner = around;
            read(predicate, inner, found);
            analyze_parts(body, inner, kinds, found);
        };
        const auto part = [&](Around of) {
            std::ranges::sort(of.needs);
            of.needs.erase(std::ranges::unique(of.needs).begin(), of.needs.end());
            auto kind = std::ranges::find(kinds, of.needs, &Sizes::Kind::needs);
            if (kind == kinds.end()) {
                kind = kinds.insert(kinds.end(), { of.needs, {} });
            }
            kind->parts.push_back(&c);
            for (size_t k = 0; k < of.sets.size(); ++k) {
                const uint32_t set = of.sets[k];
                // A constraint that reads elements of an array waits for its size, which is
                // state in it (LRM 18.5.7.1).
                if (std::ranges::binary_search(of.needs, set)) {
                    continue;
                }
                for (const uint32_t need : of.needs) {
                    found.edges.push_back({ need, set, symbol_, range_of(c) });
                }
                // The marker of a loop walks the guards around it.
                if (k >= of.outside) {
                    found.body.push_back(set);
                }
            }
        };
        switch (c.kind) {
            case ConstraintKind::List:
                for (const slang::ast::Constraint* item : c.as<slang::ast::ConstraintList>().list) {
                    analyze_parts(*item, around, kinds, found);
                }
                return;
            case ConstraintKind::Implication: {
                const auto& item = c.as<slang::ast::ImplicationConstraint>();
                guarded(item.predicate, item.body);
                return;
            }
            case ConstraintKind::Conditional: {
                const auto& item = c.as<slang::ast::ConditionalConstraint>();
                guarded(item.predicate, item.ifBody);
                if (item.elseBody != nullptr) {
                    guarded(item.predicate, *item.elseBody);
                }
                return;
            }
            case ConstraintKind::Expression: {
                Around inner = around;
                read(c.as<slang::ast::ExpressionConstraint>().expr, inner, found);
                part(std::move(inner));
                return;
            }
            case ConstraintKind::Foreach: {
                const auto& item  = c.as<slang::ast::ForeachConstraint>();
                Around      inner = around;
                if (const std::optional<uint32_t> prop = property_of(item.arrayRef); prop && resizable(*prop)) {
                    inner.needs.push_back(*prop);
                }
                part(inner);
                inner.outside                = inner.sets.size();
                std::vector<uint32_t> around = std::exchange(found.body, {});
                analyze_items(item.body, inner, found);
                std::ranges::sort(found.body);
                found.body.erase(std::ranges::unique(found.body).begin(), found.body.end());
                found.bodies.emplace(&c, found.body);
                // What a loop around this one uses includes it.
                found.body.insert(found.body.end(), around.begin(), around.end());
                return;
            }
            case ConstraintKind::Uniqueness: {
                Around inner = around;
                for (const Expression* item : c.as<slang::ast::UniquenessConstraint>().items) {
                    read(*item, inner, found);
                }
                part(std::move(inner));
                return;
            }
            default:
                part(around);
                return;
        }
    }

    // Reads as much of `array` as shows that it is there: the size of a container, or else one
    // element, since a fixed array has its size from its type.
    void read_place(ir::Place place, const slang::ast::Type& array, ir::SourceLoc l) {
        const slang::ast::Type* type  = &array.getCanonicalType();
        ir::Ref                 ref   = l_.lower_type(*type);
        while (type->kind == slang::ast::SymbolKind::FixedSizeUnpackedArrayType) {
            const auto index = static_cast<uint32_t>(type->getFixedRange().left);
            place            = out_.elem_select(
              place, out_.constant(l_.module_.pool.put_int(l_.make_int_type(32, false), index), l), ref, l);
            type = &type->getArrayElementType()->getCanonicalType();
            ref  = l_.lower_type(*type);
        }
        if (type->isUnpackedArray()) {
            (void)out_.container_size(place, l);
        } else {
            out_.assign(l_.make_temp_cell(ref, "foreach_read").lv(out_, l), out_.load(place, l), l);
        }
    }

    // Whether the array of `loop` is reached: an evaluation error where it is not, as for a null
    // handle, a tag that does not select the member or an invalid index on the way to it
    // (LRM 18.5.12). The backend's checks of the read decide what fails.
    crv::Expr reach(Loop& loop) {
        const Expression&   array  = loop.node->arrayRef;
        const ir::SourceLoc l      = l_.loc(array);
        const Term          t      = new_variable(1);
        const uint32_t      number = variables_ - 1;
        if (sizes_ != nullptr) {
            // The marker holds 1, and is still undecided to the walk of the runtime: its
            // guards decide whether the loop is reached. The dependency's key is not read.
            naming_.dep(number, 0, ir::CrvDepKind::Loop);
            if (loop.resized && sizes_->set[*loop.resized]) {
                naming_.dep(number, *loop.resized, ir::CrvDepKind::Read);
            }
            for (const uint32_t prop : sizes_->bodies.at(loop.node)) {
                naming_.dep(number, prop, ir::CrvDepKind::May);
            }
        }
        loop.fault = reached(l, "foreach_fault", [&] {
            read_place(l_.lower_lvalue(array, out_, Access::Read), *array.type, l);
            const ir::Index one = out_.constant(l_.module_.pool.put_int(l_.make_int_type(1, false), 1), l);
            l_.give_value(out_, word(number, l), one, l);
        });
        return t.expr;
    }

    // Emits `code`, which reaches an array, as an attempt where the block is in force, and
    // returns its fault, which is none where the block is off.
    template<typename Code>
    ir::Index reached(ir::SourceLoc l, const char* cell, Code&& code) {
        if (!on_) {
            return attempt(l, code);
        }
        // Where the block is off, the array is not read and the fault is none.
        const ir::Ref           i32   = l_.make_int_type(32, false);
        const Lowerer::TempCell fault = l_.make_temp_cell(i32, cell);
        out_.assign(fault.lv(out_, l), none_fault(l), l);
        when_on(l, [&] { out_.assign(fault.lv(out_, l), attempt(l, code), l); });
        return out_.load(fault.lv(out_, l), l);
    }

    // The fault value of an attempt that did not fail.
    ir::Index none_fault(ir::SourceLoc l) {
        const auto none = static_cast<uint32_t>(ir::FaultKind::None);
        return out_.constant(l_.module_.pool.put_int(l_.make_int_type(32, false), none), l);
    }

    void enter(const ConstraintSource& from) {
        symbol_ = &from;
        names_  = from.names;
        guards_.clear();
        condition_.reset();
    }

    // Whether `guard` holds: its predicate, or the negation of it.
    crv::Expr node(const Guard& guard) {
        const crv::Expr when = predicate(*guard.predicate);
        return guard.negated ? model_.logical_not(when) : when;
    }

    ir::Index word(uint64_t v, ir::SourceLoc l) {
        return out_.constant(l_.module_.pool.put_int(l_.make_int_type(64, false), v), l);
    }

    bool in_input() const override {
        return in_input_;
    }

    // A state read of a 4-state value in an input has no x or z bit (LRM 18.5.12). The test is made
    // where the read is lowered, so only the reads that the input makes are tested: an arm that
    // is not chosen is lowered as a branch (lower_lazy_conditional), since its reads are not
    // speculation-safe.
    void read(const Expression& e, ir::Index v, hir::Builder& b) override {
        if (!in_input_) {
            return;
        }
        // A node with a constant error fails the input where it is lowered, so an arm that is not chosen
        // does not fail it. A call is folded as a whole when its arguments are constant (`$countones`), so
        // a call that holds an error in its arguments fails here, not at the node of the error.
        if (constant_error(e, true) || (e.kind == slang::ast::ExpressionKind::Call && holds_constant_error(e))) {
            require(b, b.constant(l_.module_.pool.put_int(l_.make_int_type(1, false), 1), l_.loc(e)), e);
            return;
        }
        if (!e.type->isIntegral() || !e.type->isFourState() || !b.type_of(v).four_state) {
            return;
        }
        switch (e.kind) {
            case slang::ast::ExpressionKind::NamedValue:
            case slang::ast::ExpressionKind::HierarchicalValue:
            case slang::ast::ExpressionKind::MemberAccess:
            case slang::ast::ExpressionKind::ElementSelect:
            case slang::ast::ExpressionKind::RangeSelect:
                break;
            default:
                return;
        }
        if (constant_of(e).isInteger()) {
            return;
        }
        const ir::SourceLoc l = l_.loc(e);
        require(b, b.unary(hir::Inst::Tag::IsUnknown, v, l), e);
    }

    // The divisor of a `/` or `%` in an input is not zero (LRM 11.4.3). `d` is the divisor as lowered.
    void divisor(const Expression& right, ir::Index d, hir::Builder& b) override {
        if (!in_input_ || !right.type->isIntegral()) {
            return;
        }
        const slang::ConstantValue c = constant_of(right);
        if (c.isInteger() && !c.integer().hasUnknown() && c.integer().as<uint64_t>().value_or(0) != 0) {
            return;
        }
        const ir::SourceLoc l   = l_.loc(right);
        const ir::ValueType t   = b.type_of(d);
        const ir::Index     two = t.four_state ? b.to_two(d, l_.make_int_type(t.width, false), l) : d;
        require(b, b.unary(hir::Inst::Tag::Lnot, b.unary(hir::Inst::Tag::RedOr, two, l), l), right);
    }

    // Where `bad` holds, makes the report of a ConstraintInput fault. In an input's attempt the report
    // ends the attempt, so the input is given no value. The text is not printed from there.
    void require(hir::Builder& b, ir::Index bad, const Expression& at) {
        const ir::SourceLoc l = l_.loc(at);
        b.open_region();
        l_.emit_report(b,
                       static_cast<uint32_t>(ir::Severity::Error),
                       l_.banner_at(at.sourceRange.start()),
                       "a constraint reads an x or z bit, divides by zero, or indexes out of range",
                       {},
                       l,
                       /*defer=*/0,
                       ir::FaultKind::ConstraintInput);
        const ir::ExtraSlice failed = b.close_region();
        b.open_region();
        const ir::ExtraSlice passed = b.close_region();
        b.cond(bad, failed, passed, l);
    }

    ir::Index stand_in(Term term, ir::Ref type, ir::SourceLoc l) {
        const auto local = kStandIn + static_cast<uint32_t>(standins_.size());
        standins_.emplace_back(term);
        return scratch->load(scratch->local(local, type, l), l);
    }

    ir::Place array_stand_in(StandIn what, const slang::ast::Type& ty, ir::SourceLoc l) {
        const auto local = kStandIn + static_cast<uint32_t>(standins_.size());
        standins_.push_back(what);
        return scratch->local(local, l_.lower_type(ty), l);
    }

    // The property of the object of the block that `e` names as a whole, if it names one:
    // property_name decides whose a name is.
    std::optional<const slang::ast::ClassPropertySymbol*> named_property(const Expression& e) const {
        const std::optional<PropertyName> name = property_name(e, names_);
        if (!name || name->reach != NameReach::Own) {
            return std::nullopt;
        }
        return name->prop;
    }

    // What stands for `key`, an expression or an iterator of a reduction, if a list's member
    // binds it.
    const Element* bound_to(const void* key) const {
        for (const auto& [other, element] : bound_) {
            if (other == key) {
                return &element;
            }
        }
        return nullptr;
    }

    const Element* bound(const Expression& e) const {
        if (const auto* named = e.as_if<slang::ast::NamedValueExpression>()) {
            if (const Element* const element = bound_to(&named->symbol)) {
                return element;
            }
        }
        return bound_to(&e);
    }

    // The random variables of the object that `e` names, if it names them: a property, or an
    // element or sub-array of one.
    std::optional<RandomRef> random_of(const Expression& e) {
        if (const Element* const element = bound(e)) {
            return element->random;
        }
        if (const std::optional<const slang::ast::ClassPropertySymbol*> named = named_property(e)) {
            const auto it = prop_index_.find(*named);
            if (it == prop_index_.end()) {
                return std::nullopt;
            }
            return RandomRef{ .prop = it->second, .type = &(*named)->getType() };
        }
        const auto* select = e.as_if<slang::ast::ElementSelectExpression>();
        if (select == nullptr || !select->value().type->isUnpackedArray()) {
            return std::nullopt;
        }
        std::optional<RandomRef> ref = random_of(select->value());
        if (ref) {
            ref->selects.push_back({ .select = select });
            ref->type = e.type;
        }
        return ref;
    }

    // The random variable of the object, or element of one, that `e` reaches, if it reaches
    // one. A part of an array that is an array itself is no variable.
    std::optional<RandomRef> resolve(const Expression& e) {
        std::optional<RandomRef> ref = random_of(e);
        if (ref && !ref->selects.empty() && e.type->isUnpackedArray()) {
            return std::nullopt;
        }
        return ref;
    }

    // The random variable of the object that `e` names as a whole.
    std::optional<uint32_t> property_of(const Expression& e) {
        const std::optional<RandomRef> ref = resolve(e);
        return ref && ref->selects.empty() ? std::optional(ref->prop) : std::nullopt;
    }

    // The random array of the object that `e` selects an element of, through every unpacked
    // dimension, by a name of its own. `selects` is given the selects.
    std::optional<uint32_t> element_of(const Expression& e, Selects& selects) {
        const std::optional<RandomRef> ref = resolve(e);
        if (!ref || ref->selects.empty()) {
            return std::nullopt;
        }
        for (const Index& index : ref->selects) {
            // An element that a walk holds is selected by no expression.
            if (index.select == nullptr) {
                return std::nullopt;
            }
            selects.push_back(index.select);
        }
        return ref->prop;
    }

    static const slang::ast::Type& leaf_of(const slang::ast::ClassPropertySymbol& prop) {
        return *Lowerer::rand_shape(prop.getType()).leaf;
    }

    // Whether `n` is a query of its operand's type or declaration (LRM 20.6.2, 20.7).
    static bool is_query_call(const slang::ast::CallExpression& n) {
        return n.isSystemCall() && Lowerer::is_query_sysfn(n.getSubroutineName());
    }

    // The value of `e` if it is the same in every call and can be computed here. An element
    // that an index does not reach is folded to the default of its type, so a select of an
    // unpacked array is left to the call, where it is an evaluation error.
    slang::ConstantValue constant_of(const Expression& e) {
        bool selects = false;
        auto scan    = slang::ast::makeVisitor(
          [&](auto& v, const slang::ast::ElementSelectExpression& n) {
              selects |= n.value().type->isUnpackedArray();
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::RangeSelectExpression& n) {
              selects |= n.value().type->isUnpackedArray();
              v.visitDefault(n);
          });
        e.visit(scan);
        // Folding an expression with a constant error would hide the error: such an expression is left to
        // the call, where each node that has the error fails the input. So is an `inside`, which slang folds
        // with the type of its whole set (see holds_inside).
        return selects || holds_constant_error(e) || holds_inside(e) || holds_list(e) ? slang::ConstantValue()
                                                                                      : fold(e);
    }

    // Whether `e` holds an `inside`. slang gives the set one type for all its operands, so its fold is not the
    // comparisons of the members (LRM 11.4.13), and an `inside` is translated, never folded or made an input.
    static bool holds_inside(const Expression& e) {
        bool found = false;
        auto scan  = slang::ast::makeVisitor([&](auto& v, const slang::ast::InsideExpression& n) {
            found = true;
            v.visitDefault(n);
        });
        e.visit(scan);
        return found;
    }

    // Whether `e` holds an evaluation error that is constant (LRM 18.3, 18.5.12): a node that folds to an
    // x or z value, a division or remainder by a zero (or unknown) divisor, or a constant index outside
    // the fixed range that it selects from. The base of a select or a member is not read as a whole, so
    // it is not tested as a value. A query call reads no value.
    bool holds_constant_error(const Expression& e) {
        std::vector<const Expression*> bases;
        auto collect = slang::ast::makeVisitor(
          [&](auto& v, const slang::ast::CallExpression& n) {
              if (!is_query_call(n)) {
                  v.visitDefault(n);
              }
          },
          [&](auto& v, const slang::ast::MemberAccessExpression& n) {
              bases.push_back(&n.value());
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::ElementSelectExpression& n) {
              bases.push_back(&n.value());
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::RangeSelectExpression& n) {
              bases.push_back(&n.value());
              v.visitDefault(n);
          });
        e.visit(collect);
        const auto is_base = [&](const Expression& n) { return std::ranges::find(bases, &n) != bases.end(); };
        bool found = false;
        auto scan  = slang::ast::makeVisitor(
          [&](auto& v, const slang::ast::CallExpression& n) {
              if (!is_query_call(n)) {
                  v.visitDefault(n);
              }
          },
          [&](auto& v, const slang::ast::NamedValueExpression& n) {
              found |= constant_error(n, !is_base(n));
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::HierarchicalValueExpression& n) {
              found |= constant_error(n, !is_base(n));
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::MemberAccessExpression& n) {
              found |= constant_error(n, !is_base(n));
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::ElementSelectExpression& n) {
              found |= constant_error(n, !is_base(n));
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::RangeSelectExpression& n) {
              found |= constant_error(n, !is_base(n));
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::BinaryExpression& n) {
              found |= constant_error(n, false);
              v.visitDefault(n);
          });
        e.visit(scan);
        return found;
    }

    // Whether the node `n` alone holds a constant error (see holds_constant_error). `named` says whether
    // the node is read as a value, rather than as the base of a select or a member.
    bool constant_error(const Expression& n, bool named) {
        if (named && unknown_value(n)) {
            return true;
        }
        if (const auto* es = n.as_if<slang::ast::ElementSelectExpression>()) {
            return index_error(es->value().type->getCanonicalType(), es->selector());
        }
        if (const auto* rs = n.as_if<slang::ast::RangeSelectExpression>()) {
            const slang::ast::Type& vt = rs->value().type->getCanonicalType();
            if (!vt.hasFixedRange()) {
                return false;
            }
            const slang::ConstantRange range = vt.getFixedRange();
            if (rs->getSelectionKind() == slang::ast::RangeSelectionKind::Simple) {
                return index_error(range, rs->left()) || index_error(range, rs->right());
            }
            // `+:` and `-:` select the bits from the base up or down, `width` of them.
            const slang::ConstantValue base  = fold(rs->left());
            const slang::ConstantValue width = fold(rs->right());
            if (!base.isInteger() || !width.isInteger()) {
                return false;
            }
            if (base.integer().hasUnknown() || width.integer().hasUnknown()) {
                return true;
            }
            const auto start = base.integer().as<int64_t>();
            const auto count = width.integer().as<int64_t>();
            if (!start || !count) {
                return true;
            }
            const bool up = rs->getSelectionKind() == slang::ast::RangeSelectionKind::IndexedUp;
            const int64_t lo = up ? *start : *start - *count + 1;
            const int64_t hi = up ? *start + *count - 1 : *start;
            return !in_range(lo, range) || !in_range(hi, range);
        }
        if (const auto* bin = n.as_if<slang::ast::BinaryExpression>()) {
            const bool divides =
              bin->op == slang::ast::BinaryOperator::Divide || bin->op == slang::ast::BinaryOperator::Mod;
            if (!divides || !bin->right().type->isIntegral()) {
                return false;
            }
            const slang::ConstantValue divisor = fold(bin->right());
            return divisor.isInteger() && (divisor.integer().hasUnknown() || divisor.integer().as<uint64_t>() == 0);
        }
        return false;
    }

    // The value of `n` is a constant with an x or z bit.
    bool unknown_value(const Expression& n) {
        const slang::ConstantValue value = fold(n);
        return value.isInteger() && value.integer().hasUnknown();
    }

    // An index of a select of a value of type `vt` is constant and out of range, or unknown. A type with no
    // fixed range (a dynamic array, a queue, an associative array or a string) is indexed at run time.
    bool index_error(const slang::ast::Type& vt, const Expression& index) {
        if (!vt.hasFixedRange()) {
            return false;
        }
        return index_error(vt.getFixedRange(), index);
    }

    bool index_error(const slang::ConstantRange& range, const Expression& index) {
        const slang::ConstantValue value = fold(index);
        if (!value.isInteger()) {
            return false;
        }
        if (value.integer().hasUnknown()) {
            return true;
        }
        const auto i = value.integer().as<int64_t>();
        return !i || !in_range(*i, range);
    }

    static bool in_range(int64_t i, const slang::ConstantRange& range) {
        return i >= range.lower() && i <= range.upper();
    }

    slang::ConstantValue fold(const Expression& e) {
        const slang::ast::ASTContext context(*l_.scope_, slang::ast::LookupLocation::max);
        return l_.fold_const(e, Lowerer::Fold::Runtime, context);
    }

    // Whether `symbol`, which is not a random variable of vars_, is one of some object.
    bool is_rand_value(const slang::ast::Symbol& symbol) {
        const auto* prop = symbol.as_if<slang::ast::ClassPropertySymbol>();
        return prop != nullptr && l_.is_rand_value(*prop);
    }

    // A rand variable of the object that `e` names as a whole: it is a variable of the model
    // only if it is scalar. An array is one element by element (check_random_property).
    void check_own_variable(const Expression& e, const slang::ast::Symbol& symbol) {
        const auto it = prop_index_.find(&symbol);
        if (it == prop_index_.end()) {
            // Not a random variable of the object: state, or one of another, as a static one of
            // another class.
            if (is_rand_value(symbol)) {
                refuse(E(409), e, "a rand variable of another object in a constraint is not supported");
            }
            return;
        }
        check_random_property(it->second, e);
        if (vars_[it->second].type->getCanonicalType().isUnpackedArray()) {
            refuse(E(412), e, "a whole random array in a constraint is not supported");
        }
    }

    // The random variables of `prop`, which `e` names, may be in a model: not randc and not
    // static.
    void check_random_property(uint32_t prop, const Expression& e) {
        if (vars_[prop].cyclic) {
            refuse(E(410), e, "a randc variable in a constraint is not supported");
        }
        if (vars_[prop].shared) {
            refuse(E(411), e, "a static rand variable in a constraint is not supported");
        }
    }

    // The rand dynamic array or queue of the object, of whatever elements, that `e` names.
    const slang::ast::ClassPropertySymbol* resizable_of(const Expression& e) {
        const std::optional<const slang::ast::ClassPropertySymbol*> named = named_property(e);
        return named && (*named)->randMode != slang::ast::RandMode::None &&
                   Lowerer::rand_shape((*named)->getType()).dynamic()
                 ? *named
                 : nullptr;
    }

    // Whether a call may choose the number of elements `symbol` has: a rand property whose
    // elements are not class handles, since nothing chooses how many handles an array has.
    bool has_chosen_count(const slang::ast::Symbol& symbol) {
        const auto* prop = symbol.as_if<slang::ast::ClassPropertySymbol>();
        return prop != nullptr && prop->randMode != slang::ast::RandMode::None && !leaf_of(*prop).isClass();
    }

    // Whether `e` names such an array of an object through a handle, or an element of one.
    bool is_other_objects_rand(const Expression& e) {
        const Expression* at = &e;
        while (const auto* select = at->as_if<slang::ast::ElementSelectExpression>()) {
            at = &select->value();
        }
        const std::optional<PropertyName> name = property_name(*at, names_);
        return name && name->reach == NameReach::Handle && has_chosen_count(*name->prop);
    }

    // Whether `e` names as a whole a dynamic array or queue of this or another object whose
    // number of elements a call may choose.
    bool holds_resizable(const Expression& e) {
        bool       found = false;
        const auto names = [&](const Expression& n) {
            const std::optional<PropertyName> name = property_name(n, names_);
            if (!name || name->reach == NameReach::Other) {
                return false;
            }
            const auto* prop = name->prop;
            return has_chosen_count(*prop) && prop->lifetime != slang::ast::VariableLifetime::Static &&
                   Lowerer::rand_shape(prop->getType()).dynamic();
        };
        auto scan =
          slang::ast::makeVisitor([&](auto&, const slang::ast::NamedValueExpression& n) { found |= names(n); },
                                  [&](auto& v, const slang::ast::MemberAccessExpression& n) {
                                      found |= names(n);
                                      v.visitDefault(n);
                                  },
                                  [&](auto& v, const slang::ast::ElementSelectExpression& n) {
                                      // An element is not the array.
                                      if (const auto* member = n.value().as_if<slang::ast::MemberAccessExpression>()) {
                                          member->value().visit(v);
                                      } else if (n.value().kind != ExpressionKind::NamedValue) {
                                          n.value().visit(v);
                                      }
                                      n.selector().visit(v);
                                  });
        e.visit(scan);
        return found;
    }

    // Whether the query `call` reads how many elements an array has that is only part of its
    // operand, as of a slice or of a pattern. Only the array itself is read as it will be.
    bool queries_part_of_array(const slang::ast::CallExpression& call) {
        const std::string_view name = call.getSubroutineName();
        if ((name != "$size" && name != "$high" && name != "$right" && name != "$bits") || call.arguments().empty()) {
            return false;
        }
        const Expression& operand = Lowerer::unwrap_conversion(*call.arguments()[0]);
        const bool whole = operand.kind == ExpressionKind::NamedValue || operand.kind == ExpressionKind::MemberAccess;
        return !whole && !operand.type->isFixedSize() && holds_resizable(operand);
    }

    // Whether `t` is, or holds, a 4-state value: an integral type, or an array (fixed, dynamic, queue or
    // associative) or a struct that has one.
    static bool holds_four_state(const slang::ast::Type& t) {
        const slang::ast::Type& ct = t.getCanonicalType();
        if (ct.isIntegral()) {
            return ct.isFourState();
        }
        if (ct.isArray()) {
            return holds_four_state(*ct.getArrayElementType());
        }
        if (const auto* st = ct.as_if<slang::ast::UnpackedStructType>()) {
            for (const auto& f : st->membersOfType<slang::ast::FieldSymbol>()) {
                if (holds_four_state(f.getType())) {
                    return true;
                }
            }
        }
        return false;
    }

    // Refuse what a constraint may not or cannot yet hold. slang rejects assignments and `++`.
    void check(const Expression& e) {
        refuse_objects(e);
        auto scan = slang::ast::makeVisitor(
          [&](auto&, const slang::ast::IntegerLiteral& n) {
              if (n.getValue().hasUnknown()) {
                  illegal(E(418), n, "a constraint may not hold x or z values (LRM 18.3)");
              }
          },
          [&](auto&, const slang::ast::UnbasedUnsizedIntegerLiteral& n) {
              if (n.getValue().hasUnknown()) {
                  illegal(E(418), n, "a constraint may not hold x or z values (LRM 18.3)");
              }
          },
          [&](auto& v, const slang::ast::ConditionalExpression& n) {
              if (n.conditions.size() != 1 || n.conditions[0].pattern != nullptr) {
                  refuse(E(408), n, "a pattern in a constraint is not supported");
              }
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::BinaryExpression& n) {
              using slang::ast::BinaryOperator;
              if (n.op == BinaryOperator::CaseEquality || n.op == BinaryOperator::CaseInequality ||
                  n.op == BinaryOperator::WildcardEquality || n.op == BinaryOperator::WildcardInequality) {
                  illegal(E(418),
                          n,
                          "4-state operators are illegal in a constraint (LRM 18.3); write the mask form, such "
                          "as (x & 4'b1010) == 4'b1000");
              }
              // A compare of whole aggregates reads each element, and only scalar reads are tested for x.
              if ((n.op == BinaryOperator::Equality || n.op == BinaryOperator::Inequality) &&
                  !n.left().type->isIntegral() &&
                  (holds_four_state(*n.left().type) || holds_four_state(*n.right().type))) {
                  refuse(
                    E(417),
                    n,
                    "a comparison of whole arrays or structs with 4-state members is not supported in a constraint");
              }
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::InsideExpression& n) {
              // Each member is compared with the value on its own (members). One that does not compare as numbers
              // is an array, a queue or a string, which a constraint does not support (LRM 11.4.13).
              if (n.members().size() != n.rangeList().size()) {
                  refuse(E(405), n, "inside without the comparisons of its members is not supported in a constraint");
                  return;
              }
              for (const slang::ast::SetMember& member : n.members()) {
                  if (member.kind == slang::ast::SetMember::Kind::NotNumeric) {
                      refuse(E(405), n, "inside over an array of strings or a string is not supported in a constraint");
                  }
              }
              n.left().visit(v);
              for (const Expression* member : n.rangeList()) {
                  if (member->type->isUnpackedArray()) {
                      check_array(*member);
                  } else {
                      member->visit(v);
                  }
              }
          },
          [&](auto&, const slang::ast::DistExpression& n) { refuse(E(405), n, "dist constraints are not supported"); },
          [&](auto& v, const slang::ast::ElementSelectExpression& n) {
              // An element of a random array reads its indexes, not the array as a whole.
              Selects                       selects;
              const std::optional<uint32_t> prop = element_of(n, selects);
              if (!prop) {
                  selects = { &n };
              }
              for (const slang::ast::ElementSelectExpression* select : selects) {
                  // A random index of an array chooses among its elements (over_index).
                  const slang::ast::Type& of = select->value().type->getCanonicalType();
                  if (of.kind == slang::ast::SymbolKind::AssociativeArrayType
                        ? index_reads_random(select->selector())
                        : !of.isUnpackedArray() && index_reads_random(select->selector())) {
                      refuse(E(412),
                             *select,
                             "a random index of a packed value or an associative array in a "
                             "constraint is not supported");
                  }
                  // The index of a random element is lowered as that of a statement (see name), where
                  // an `inside` has one type for its whole set (holds_inside): it would name another
                  // element than the constraint does.
                  if (prop && holds_inside(select->selector())) {
                      refuse(E(415), select->selector(), "this expression is not supported in a constraint");
                  }
              }
              if (!prop) {
                  v.visitDefault(n);
                  return;
              }
              check_random_property(*prop, n);
              for (const slang::ast::ElementSelectExpression* select : selects) {
                  select->selector().visit(v);
              }
          },
          [&](auto& v, const slang::ast::RangeSelectExpression& n) {
              if (index_reads_random(n.left()) || index_reads_random(n.right())) {
                  refuse(E(412), n, "a random index in a constraint is not supported");
              }
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::NamedValueExpression& n) {
              const std::optional<PropertyName> name = property_name(n, names_);
              if (!name || name->reach != NameReach::Other) {
                  check_own_variable(n, n.symbol);
              }
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::MemberAccessExpression& n) {
              const std::optional<PropertyName> name = property_name(n, names_);
              if (name && name->reach == NameReach::Own) {
                  check_own_variable(n, n.member);
              } else if ((!name || name->reach == NameReach::Handle) && is_rand_value(n.member)) {
                  refuse(E(409), n, "a constraint that reads a rand variable through a handle is not supported");
              }
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::CallExpression& n) {
              if (reduction_of(n) != nullptr) {
                  check_array(*n.arguments()[0]);
                  const auto info = std::get<slang::ast::CallExpression::SystemCallInfo>(n.subroutine);
                  if (const Expression* with = info.getIteratorInfo().first) {
                      with->visit(v);
                  }
                  return;
              }
              if (is_iterator_index(n)) {
                  return;
              }
              // The number of elements of a rand array of another object may be chosen in
              // the same call, which every handle may reach (LRM 18.5.8): by the size method or
              // a query.
              if (is_query_call(n) && queries_part_of_array(n)) {
                  refuse(E(412),
                         n,
                         "a query of part of a rand dynamic array or queue, or of a value that holds one, is not "
                         "supported in a constraint");
              }
              if (Lowerer::element_count_of(n) && is_other_objects_rand(*n.arguments()[0])) {
                  refuse(E(409), n, "a constraint that reads a rand variable through a handle is not supported");
              }
              // A query does not read its operand, so the operand is not visited. A cast (LRM 6.24.1),
              // a count of ones or a one-hot test is translated, also over random variables, and a
              // bit-vector function, $clog2 or the size method of an array (LRM 7.5.2, 7.10.2) that reads no
              // random variable is an input. Any other function call is not supported.
              if (is_query_call(n)) {
                  return;
              }
              const ConstraintCall kind  = constraint_call(n);
              const bool           cast  = kind == ConstraintCall::Cast;
              const bool           count = kind == ConstraintCall::Count;
              const bool           size  = kind == ConstraintCall::Size;
              if (const std::optional<uint32_t> prop = counted_array(n); prop && size) {
                  check_random_property(*prop, n);
                  return;
              }
              const bool state = (kind == ConstraintCall::State || size) && !reads_random(n);
              // The size of a random array of handles is random (LRM 18.4), and nothing solves for it.
              if (size && resizable_of(*n.arguments()[0]) != nullptr) {
                  refuse(E(412),
                         n,
                         "the size of a rand dynamic array or queue of class handles in a constraint is not supported");
              }
              if (!cast && !count && !state) {
                  refuse(E(407), n, "a function call in a constraint is not supported");
              }
              v.visitDefault(n);
          });
        e.visit(scan);
    }

    // The values that a solve gives the variables of an object are not in the object yet when the constraint reads its
    // bits as state. By a stream or a count of bits they are those of its own class, which can have more random
    // variables than that of the handle.
    void refuse_objects(const Expression& e) {
        const auto check = [&](const Expression& n) {
            each_object_operand(n, [&](const Expression& operand) {
                const auto*                       call = n.as_if<slang::ast::CallExpression>();
                const bool                        size = call != nullptr && call->getSubroutineName() == "$bits";
                std::set<const slang::ast::Type*> seen;
                if ((n.kind != ExpressionKind::Conversion && !size) || holds_random(*operand.type, seen)) {
                    refuse(E(409),
                           operand,
                           "the bits of an object that can have a random variable are not supported in a constraint");
                }
            });
        };
        auto scan = slang::ast::makeVisitor(
          [&](auto& v, const slang::ast::StreamingConcatenationExpression& n) {
              check(n);
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::ConversionExpression& n) {
              check(n);
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::CallExpression& n) {
              check(n);
              v.visitDefault(n);
          });
        e.visit(scan);
    }

    // Whether an object that a value of the type refers to has a random variable, by the class of the handle.
    static bool holds_random(const slang::ast::Type& type, std::set<const slang::ast::Type*>& seen) {
        const slang::ast::Type& t = type.getCanonicalType();
        if (t.isUnpackedArray()) {
            return holds_random(*t.getArrayElementType(), seen);
        }
        if (t.isUnpackedStruct()) {
            return std::ranges::any_of(t.as<slang::ast::UnpackedStructType>().fields,
                                       [&](const auto* f) { return holds_random(f->getType(), seen); });
        }
        return t.isClass() && seen.insert(&t).second &&
               std::ranges::any_of(
                 slang::ast::Bitstream::objectProperties(t.as<slang::ast::ClassType>()), [&](const auto* p) {
                     return p->randMode != slang::ast::RandMode::None || holds_random(p->getType(), seen);
                 });
    }

    // Whether `e` is a connective of a constraint, a node of the model (LRM 18.5.12). An `inside` is one: its
    // members are alternatives, each the comparisons of the value (LRM 11.4.13).
    static bool is_connective(const Expression& e) {
        using slang::ast::BinaryOperator;
        if (e.kind == ExpressionKind::Inside) {
            return true;
        }
        // A `?:` that selects a handle is no predicate and no node.
        if (e.kind == ExpressionKind::ConditionalOp) {
            return e.type->isIntegral();
        }
        if (const auto* u = e.as_if<slang::ast::UnaryExpression>()) {
            return u->op == slang::ast::UnaryOperator::LogicalNot;
        }
        const auto* bin = e.as_if<slang::ast::BinaryExpression>();
        return bin != nullptr &&
               (bin->op == BinaryOperator::LogicalAnd || bin->op == BinaryOperator::LogicalOr ||
                bin->op == BinaryOperator::LogicalImplication || bin->op == BinaryOperator::LogicalEquivalence);
    }

    static bool holds_connective(const Expression& e) {
        bool found = false;
        auto scan  = slang::ast::makeVisitor(
          [&](auto& v, const slang::ast::ConditionalExpression& n) {
              found |= is_connective(n);
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::BinaryExpression& n) {
              found |= is_connective(n);
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::UnaryExpression& n) {
              found |= is_connective(n);
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::InsideExpression& n) {
              found |= is_connective(n);
              v.visitDefault(n);
          });
        e.visit(scan);
        return found;
    }

    // Whether the code of a call may compute `e` as statements do: it reads no random
    // variable, and holds neither a connective, which decides which errors are hidden
    // (LRM 18.5.12), nor an operation over a whole array, which statements do otherwise.
    bool is_input(const Expression& e) {
        return !reads_random(e) && !holds_connective(e) && !holds_list(e);
    }

    // The same for the index of a select.
    bool is_index_input(const Expression& e) {
        return !index_reads_random(e) && !holds_connective(e) && !holds_list(e);
    }

    Term truth(Term t) {
        if (t.width == 1) {
            return t;
        }
        return { model_.not_equal(t.expr, model_.constant(t.width, 0)), 1 };
    }

    // The node of an expression of a constraint. The connectives are nodes also where no
    // random variable is below them, since they decide which errors a constraint hides
    // (LRM 18.5.12).
    Term term(const Expression& e) {
        using slang::ast::BinaryOperator;
        if (const auto* set = e.as_if<slang::ast::InsideExpression>()) {
            return inside_set(*set, e);
        }
        if (const auto* bin = e.as_if<slang::ast::BinaryExpression>(); bin != nullptr && is_connective(e)) {
            const Term x = truth(term(bin->left()));
            const Term y = truth(term(bin->right()));
            switch (bin->op) {
                case BinaryOperator::LogicalAnd:
                    return { model_.logical_and(x.expr, y.expr), 1 };
                case BinaryOperator::LogicalOr:
                    return { model_.logical_or(x.expr, y.expr), 1 };
                case BinaryOperator::LogicalImplication:
                    return { model_.implies(x.expr, y.expr), 1 };
                default:
                    return { model_.equivalent(x.expr, y.expr), 1 };
            }
        }
        if (const auto* u = e.as_if<slang::ast::UnaryExpression>();
            u != nullptr && u->op == slang::ast::UnaryOperator::LogicalNot) {
            return { model_.logical_not(truth(term(u->operand())).expr), 1 };
        }
        if (e.type == nullptr || !e.type->isIntegral()) {
            refuse(E(413), e, "a constraint over a value that is not integral is not supported");
        }
        const uint32_t width = e.type->getBitWidth();
        check_width(width, e);
        if (const slang::ConstantValue value = constant_of(e); value.isInteger()) {
            return value.integer().hasUnknown() ? error(width) : constant(width, *value.integer().getRawPtr());
        }
        if (const auto* c = e.as_if<slang::ast::ConditionalExpression>()) {
            const Term select = truth(term(*c->conditions[0].expr));
            const Term a      = term(c->left());
            const Term b      = term(c->right());
            return { model_.select(select.expr, a.expr, b.expr), width };
        }
        if (is_input(e)) {
            return new_input(e, width);
        }
        return translate(l_.lower_expr(e, *scratch), e);
    }

    // The operands of the chain of additions of `width` that `i` is. An addition of that width is
    // flattened into its operands; any other value, such as a width change or a subtraction, is one.
    void add_operands(ir::Index i, uint32_t width, std::vector<ir::Index>& out) {
        using T = hir::Inst::Tag;
        if (scratch->tag(i) != T::Add || scratch->type_of(i).width != width) {
            out.push_back(i);
            return;
        }
        const ir::InstPayload payload = scratch->payload(i);
        add_operands(payload.binary.l, width, out);
        add_operands(payload.binary.r, width, out);
    }

    // The node of one instruction of the scratch builder.
    Term translate(ir::Index i, const Expression& at) {
        using T                       = hir::Inst::Tag;
        const T               tag     = scratch->tag(i);
        const ir::InstPayload payload = scratch->payload(i);
        if (tag == T::Load) {
            return load(payload.unary, at);
        }
        const uint32_t width = scratch->type_of(i).width;
        check_width(width, at);
        const auto sub  = [&](ir::Index operand) { return translate(operand, at); };
        const auto lhs  = [&] { return sub(payload.binary.l).expr; };
        const auto rhs  = [&] { return sub(payload.binary.r).expr; };
        const auto node = [&](crv::Expr expr) { return Term{ expr, width }; };
        const auto both = [&](auto&& make) {
            const crv::Expr x = lhs();
            const crv::Expr y = rhs();
            return make(x, y);
        };
        switch (tag) {
            case T::Pow:
                return power(payload.op_extra.op, scratch->extra_data<ir::PowInfo>(payload.op_extra.extra), at);
            case T::Constant: {
                const std::span<const uint8_t> bytes = l_.module_.pool.bytes(payload.ref);
                uint64_t                       value = 0;
                for (uint32_t k = 0; k < (width + 7) / 8; ++k) {
                    value |= static_cast<uint64_t>(bytes[k]) << (8 * k);
                }
                return constant(width, value);
            }
            case T::Add: {
                // A chain of additions is one sum, which the solver draws operand by operand; a sum
                // that is an operand of another sum is not drawn that way.
                std::vector<ir::Index> operands;
                add_operands(i, width, operands);
                std::vector<crv::Expr> exprs;
                uint64_t               known = 0;
                for (const ir::Index operand : operands) {
                    const Term t = sub(operand);
                    if (t.known) {
                        known = (known + *t.known) & mask(width);
                    } else {
                        exprs.push_back(t.expr);
                    }
                }
                if (exprs.empty()) {
                    return constant(width, known);
                }
                if (known != 0) {
                    exprs.push_back(model_.constant(width, known));
                }
                return node(exprs.size() == 1 ? exprs[0] : model_.sum(width, exprs));
            }
            case T::Sub: {
                const Term x = sub(payload.binary.l);
                const Term y = sub(payload.binary.r);
                if (x.known && y.known) {
                    return constant(width, *x.known - *y.known);
                }
                return node(model_.subtract(x.expr, y.expr));
            }
            case T::Mul:
                return node(both([&](auto x, auto y) { return model_.multiply(x, y); }));
            case T::UDiv:
                return node(both([&](auto x, auto y) { return model_.divide_unsigned(x, y); }));
            case T::SDiv:
                return node(both([&](auto x, auto y) { return model_.divide_signed(x, y); }));
            case T::UMod:
                return node(both([&](auto x, auto y) { return model_.remainder_unsigned(x, y); }));
            case T::SMod:
                return node(both([&](auto x, auto y) { return model_.remainder_signed(x, y); }));
            case T::Band:
                return node(both([&](auto x, auto y) { return model_.and_(x, y); }));
            case T::Bor:
                return node(both([&](auto x, auto y) { return model_.or_(x, y); }));
            case T::Bxor:
                return node(both([&](auto x, auto y) { return model_.xor_(x, y); }));
            case T::Bxnor:
                return node(both([&](auto x, auto y) { return model_.not_(model_.xor_(x, y)); }));
            case T::Bnot:
                return node(model_.not_(sub(payload.unary).expr));
            case T::Sll:
                return node(both([&](auto x, auto y) { return model_.shift_left(x, y); }));
            case T::Srl:
                return node(both([&](auto x, auto y) { return model_.shift_right(x, y); }));
            case T::Sra:
                return node(both([&](auto x, auto y) { return model_.shift_right_signed(x, y); }));
            case T::Eq:
                return node(both([&](auto x, auto y) { return model_.equal(x, y); }));
            case T::Ne:
                return node(both([&](auto x, auto y) { return model_.not_equal(x, y); }));
            case T::ULt:
                return node(both([&](auto x, auto y) { return model_.less(x, y); }));
            case T::ULe:
                return node(both([&](auto x, auto y) { return model_.less_equal(x, y); }));
            case T::UGt:
                return node(both([&](auto x, auto y) { return model_.less(y, x); }));
            case T::UGe:
                return node(both([&](auto x, auto y) { return model_.less_equal(y, x); }));
            case T::SLt:
                return node(both([&](auto x, auto y) { return model_.less_signed(x, y); }));
            case T::SLe:
                return node(both([&](auto x, auto y) { return model_.less_equal_signed(x, y); }));
            case T::SGt:
                return node(both([&](auto x, auto y) { return model_.less_signed(y, x); }));
            case T::SGe:
                return node(both([&](auto x, auto y) { return model_.less_equal_signed(y, x); }));
            case T::Land:
            case T::Lor:
            case T::Limplies:
            case T::Lequiv: {
                const Term x = truth(sub(payload.binary.l));
                const Term y = truth(sub(payload.binary.r));
                return node(tag == T::Land       ? model_.logical_and(x.expr, y.expr)
                            : tag == T::Lor      ? model_.logical_or(x.expr, y.expr)
                            : tag == T::Limplies ? model_.implies(x.expr, y.expr)
                                                 : model_.equivalent(x.expr, y.expr));
            }
            case T::Lnot:
                return node(model_.logical_not(truth(sub(payload.unary)).expr));
            case T::Select: {
                const auto info      = scratch->extra_data<ir::Select>(payload.op_extra.extra);
                const Term condition = truth(sub(payload.op_extra.op));
                const Term a         = sub(info.a);
                const Term b         = sub(info.b);
                return node(model_.select(condition.expr, a.expr, b.expr));
            }
            case T::RedAnd: {
                const Term x = sub(payload.unary);
                return node(model_.equal(x.expr, model_.constant(x.width, mask(x.width))));
            }
            case T::RedOr:
                return truth(sub(payload.unary));
            case T::RedXor: {
                const Term x = sub(payload.unary);
                return node(model_.count_ones(x.expr, 1));
            }
            case T::CountBits: {
                const auto info = scratch->extra_data<ir::CountBitsInfo>(payload.op_extra.extra);
                if (info.mask != ir::CountOne) {
                    break;
                }
                return node(model_.count_ones(sub(payload.op_extra.op).expr, width));
            }
            case T::OneHot:
            case T::OneHot0: {
                const crv::Expr ones = model_.count_ones(sub(payload.unary).expr, 7);
                const crv::Expr one  = model_.constant(7, 1);
                return node(tag == T::OneHot ? model_.equal(ones, one) : model_.less_equal(ones, one));
            }
            case T::Concat: {
                const auto run = scratch->extra_data<ir::ExtraRun<ir::Index>>(payload.extra);
                Term       whole{};
                for (const ir::Index part : scratch->run(run)) {
                    const Term x = sub(part);
                    whole = whole.width == 0 ? x : Term{ model_.concat(whole.expr, x.expr), whole.width + x.width };
                }
                return whole;
            }
            case T::Repl: {
                const Term x     = sub(payload.repl.value);
                Term       whole = x;
                for (uint32_t k = 1; k < payload.repl.count; ++k) {
                    whole = { model_.concat(whole.expr, x.expr), whole.width + x.width };
                }
                return whole;
            }
            case T::StreamReverse: {
                // The blocks from the right, the last one short, are the result from the left.
                const Term     x     = sub(payload.op_imm.op);
                const uint32_t slice = payload.op_imm.imm;
                Term           whole{};
                for (uint32_t low = 0; low < x.width; low += slice) {
                    const uint32_t  bits = std::min(slice, x.width - low);
                    const crv::Expr moved =
                      low == 0 ? x.expr : model_.shift_right(x.expr, model_.constant(x.width, low));
                    const crv::Expr block = bits == x.width ? moved : model_.truncate(moved, bits);
                    whole =
                      low == 0 ? Term{ block, bits } : Term{ model_.concat(whole.expr, block), whole.width + bits };
                }
                return whole;
            }
            case T::ZExt:
            case T::SExt:
            case T::Trunc:
            case T::ToTwo:
            case T::ToFour:
                return resize(sub(payload.op_type.op), width, tag == T::SExt);
            default:
                break;
        }
        refuse(E(415), at, "this expression is not supported in a constraint");
    }

    // `base ** exp` in the width of the base (LRM 11.4.3, Table 11-4): the product of the squares of the
    // base that the bits of the exponent name. A negative exponent gives 1 for a base of 1, 1 or -1 by
    // the exponent's parity for -1, no value for 0 and 0 for any other base.
    Term power(ir::Index base_at, const ir::PowInfo& info, const Expression& at) {
        const Term      base  = translate(base_at, at);
        const Term      exp   = translate(info.exp, at);
        const uint32_t  width = base.width;
        const crv::Expr one   = model_.constant(width, 1);
        const crv::Expr zero  = model_.constant(width, 0);
        // Which bits of the exponent are set; all in one test where the exponent is a constant.
        crv::Expr                result = one;
        std::optional<crv::Expr> square = base.expr;
        for (uint32_t k = 0; k < exp.width; ++k) {
            if (!exp.known) {
                const crv::Expr bit = model_.truncate(model_.shift_right(exp.expr, model_.constant(exp.width, k)), 1);
                result              = model_.select(bit, model_.multiply(result, *square), result);
            } else if (((*exp.known >> k) & 1) != 0) {
                result = model_.multiply(result, *square);
            }
            if (k + 1 < exp.width && (!exp.known || (*exp.known >> (k + 1)) != 0)) {
                square = model_.multiply(*square, *square);
            }
        }
        if (info.exp_signed == 0 || (exp.known && ((*exp.known >> (exp.width - 1)) & 1) == 0)) {
            return { result, width };
        }
        const auto      is    = [&](uint64_t value) { return model_.equal(base.expr, model_.constant(width, value)); };
        const crv::Expr never = model_.constant(1, 0);
        const crv::Expr below =
          negative_power(is(1),
                         info.base_signed != 0 ? is(mask(width)) : never,
                         model_.truncate(exp.expr, 1),
                         one,
                         model_.constant(width, mask(width)),
                         zero,
                         [&](crv::Expr c, crv::Expr x, crv::Expr y) { return model_.select(c, x, y); });
        const crv::Expr negative =
          model_.truncate(model_.shift_right(exp.expr, model_.constant(exp.width, exp.width - 1)), 1);
        // 0 ** negative is x. That depends on both operands, so that a base that is a state 0
        // leaves the other exponents as solutions.
        const crv::Expr defined = model_.or_(model_.not_(negative), model_.not_equal(base.expr, zero));
        const crv::Expr value   = model_.select(negative, below, result);
        const crv::Expr conditions[] = { defined };
        return { model_.defined_where(conditions, value), width };
    }

    // What `place` of the scratch builder holds: the stand-in it starts from and the
    // selects that follow.
    Term load(ir::Index place, const Expression& at) {
        using T = hir::Inst::Tag;
        std::vector<Step> steps;
        while (scratch->tag(place) != T::Local) {
            const T tag = scratch->tag(place);
            if (tag != T::PartSelect && tag != T::DynPartSelect && tag != T::BitSelect) {
                refuse(E(415), at, "this expression is not supported in a constraint");
            }
            steps.push_back({ place, tag });
            place = tag == T::BitSelect ? scratch->payload(place).binary.l : scratch->payload(place).op_extra.op;
        }
        std::ranges::reverse(steps);
        const uint32_t local = scratch->payload(place).local.index;
        if (local < kStandIn) {
            refuse(E(415), at, "this expression is not supported in a constraint");
        }
        // A copy: translating an index makes further stand-ins.
        const StandIn what = standins_[local - kStandIn];
        Term          value =
          std::holds_alternative<Term>(what) ? std::get<Term>(what) : variable(std::get<RandomRef>(what), at);
        for (const Step& step : steps) {
            value = packed_select(value, step, at);
        }
        return value;
    }

    // A variable of the model for a random variable of type `ty`, which `at` reads.
    crv::Variable new_random(const slang::ast::Type& ty, const Expression& at) {
        if (!ty.isIntegral()) {
            refuse(E(413), at, "a constraint on a random variable of this type is not supported");
        }
        const uint32_t width = ty.getBitWidth();
        check_width(width, at);
        ++variables_;
        const Lowerer::RandDomain domain = l_.rand_domain(ty);
        if (domain.kind != Lowerer::RandDomain::Kind::List) {
            return model_.variable(width);
        }
        std::vector<crv::Range> values;
        for (const slang::SVInt& v : domain.values) {
            const uint64_t bits = *v.getRawPtr() & mask(width);
            values.push_back({ bits, bits });
        }
        return model_.variable_in(width, values);
    }

    // Whether `a` and `b` are one random variable in every call: indexes that are equivalent
    // expressions select one element.
    static bool same(const RandomRef& a, const RandomRef& b) {
        return a.prop == b.prop && std::ranges::equal(a.selects, b.selects, [](const Index& x, const Index& y) {
                   if (x.select != nullptr && y.select != nullptr) {
                       return x.select->selector().isEquivalentTo(y.select->selector());
                   }
                   return x.select == y.select && x.at.local == y.at.local && x.at.is_local == y.at.is_local &&
                          x.at.sig == y.at.sig;
               });
    }

    // The variable of the model that stands for `ref`, which `at` reads. The first read makes
    // it and says which random variable it is.
    Term variable(const RandomRef& ref, const Expression& at) {
        if (!ref.selects.empty() && resizable(ref.prop)) {
            listed(ref.prop);
        }
        const slang::ast::Type& ty = ref.type->getCanonicalType();
        for (const auto& [other, var] : random_) {
            if (same(other, ref)) {
                return { var.expr, static_cast<uint32_t>(ty.getBitWidth()) };
            }
        }
        const crv::Variable var = new_random(ty, at);
        random_.emplace_back(ref, var);
        name(ref, var.index, at);
        return { var.expr, static_cast<uint32_t>(ty.getBitWidth()) };
    }

    // Says that `variable` is the size of the dynamic array or queue `prop`.
    void name_size(uint32_t prop, uint32_t variable, ir::SourceLoc l) {
        naming_.name(prop, variable, word(0, l), true, naming_.current(prop));
    }

    // Says which random variable `variable` stands for, with the indexes of this call. An
    // index that is unknown or out of range ends the attempt (LRM 18.5.12).
    void name(const RandomRef& ref, uint32_t variable, const Expression& at) {
        const ir::SourceLoc l = l_.loc(at);
        // Said whether or not the element can be named: a size the array has yet to get can
        // put the index out of range.
        if (sizes_ != nullptr && !ref.selects.empty() && resizable(ref.prop) && sizes_->set[ref.prop]) {
            naming_.dep(variable, ref.prop, ir::CrvDepKind::Read);
        }
        counted_.clear();
        attempt(l, [&] {
            const Lowerer::RandShape shape = Lowerer::rand_shape(*vars_[ref.prop].type);
            const ir::Place          place = naming_.place(ref.prop);
            // In the index of a queue, `$` is its last element (LRM 7.10.4), of the size it has
            // in this solve.
            const Lowerer::Restore<std::optional<Lowerer::QueueDollarCtx>> dollar(l_.queue_dollar_);
            std::optional<ir::Index>                                       count;
            if (!ref.selects.empty() && shape.dynamic()) {
                count = held_count(ref.prop);
                if (shape.dims.front().array->kind == slang::ast::SymbolKind::QueueType) {
                    l_.queue_dollar_ = Lowerer::QueueDollarCtx{ place,
                                                                l_.lower_type(*shape.dims.front().array),
                                                                [held = *count](hir::Builder&) { return held; } };
                }
            }
            std::vector<ir::Index> indexes;
            indexes.reserve(ref.selects.size());
            for (const Index& index : ref.selects) {
                indexes.push_back(index.select != nullptr ? l_.lower_index(index.select->selector(), out_)
                                                          : out_.load(index.at.lv(out_, l), l));
            }
            const Lowerer::RandElement element = l_.rand_element_at(place, shape, indexes, count, out_, l);
            if (!ref.selects.empty()) {
                const ir::Index invalid = out_.unary(hir::Inst::Tag::Lnot, element.valid, l);
                if (ref.selects.front().select != nullptr) {
                    require(out_, invalid, ref.selects.front().select->selector());
                } else {
                    require(out_, invalid, at);
                }
            }
            naming_.name(ref.prop, variable, element.number, false, element.held);
        });
        if (sizes_ != nullptr) {
            depends_on_counted({ variable });
        }
    }

    // The index of a select of `width` bits from a value of `value_width` bits. An extension that
    // changes no offset in range is stripped: a zero extension, and a sign extension from 64 bits, whose
    // negative values read as 2^64 minus their magnitude, beyond any offset. A sign extension from fewer
    // bits is stripped only when the least unsigned value of its negatives, 2^(W-1), is beyond the
    // greatest offset, so a negative index is still out of range (LRM 11.5.1, 18.5.12).
    Term select_index(ir::Index i, uint32_t value_width, uint32_t width, const Expression& at) {
        using T                = hir::Inst::Tag;
        const uint64_t last    = value_width >= width ? value_width - width : 0;
        while (scratch->tag(i) == T::ZExt || scratch->tag(i) == T::SExt) {
            const ir::Index operand = scratch->payload(i).op_type.op;
            const uint32_t  w       = scratch->type_of(operand).width;
            if (w > 64 || (scratch->tag(i) == T::SExt && w < 64 && last >= (uint64_t{1} << (w - 1)))) {
                break;
            }
            i = operand;
        }
        return translate(i, at);
    }

    // A select of bits of a packed value. An offset that no bit has is an evaluation error
    // (LRM 18.5.12).
    Term packed_select(const Term& value, const Step& step, const Expression& at) {
        using T                       = hir::Inst::Tag;
        const ir::InstPayload payload = scratch->payload(step.instruction);
        uint32_t              width   = 1;
        Term                  offset{};
        if (step.tag == T::PartSelect) {
            const auto info = scratch->extra_data<ir::PartSelect>(payload.op_extra.extra);
            width           = info.msb - info.lsb + 1;
            offset          = constant(32, info.lsb);
        } else if (step.tag == T::DynPartSelect) {
            const auto info = scratch->extra_data<ir::DynPartSelect>(payload.op_extra.extra);
            width           = info.width;
            offset          = select_index(info.offset, value.width, width, at);
        } else {
            offset = select_index(payload.binary.r, value.width, width, at);
        }
        if (width > value.width) {
            refuse(E(414), at, "a select wider than its value is not supported in a constraint");
        }
        const uint64_t last = value.width - width;
        if (offset.known && *offset.known > last) {
            return new_variable(width);
        }
        // The offset, at the width of the value or its own if that is wider.
        const uint32_t  w      = std::max(value.width, offset.width);
        const crv::Expr amount = offset.width == w ? offset.expr : model_.zero_extend(offset.expr, w);
        const crv::Expr whole  = value.width == w ? value.expr : model_.zero_extend(value.expr, w);
        const crv::Expr moved  = model_.shift_right(whole, amount);
        const crv::Expr bits   = width == w ? moved : model_.truncate(moved, width);
        if (offset.known || mask(offset.width) <= last) {
            return { bits, width };
        }
        const crv::Expr in = model_.less_equal(amount, model_.constant(w, last));
        const crv::Expr conditions[] = { in };
        return { model_.defined_where(conditions, bits), width };
    }

    // `value inside {...}` (LRM 11.4.13). A member is alternative to the others, and it holds when its comparisons
    // with the value all hold. The set is the solver's `any_of` of the members, which is strict, so that an error in
    // any of them is an error of the set (LRM 11.3.5, 18.5.12). A member whose comparisons are constant bounds on
    // one value, in one type, is a range of the solver's `inside` instead, which draws from it.
    Term inside_set(const slang::ast::InsideExpression& n, const Expression& at) {
        using Kind = slang::ast::SetMember::Kind;
        std::vector<Join>      joins;
        std::vector<crv::Expr> members;
        for (size_t k = 0; k < n.members().size(); ++k) {
            const slang::ast::SetMember& each = n.members()[k];
            if (n.rangeList()[k]->type->isUnpackedArray() && each.equality) {
                members.push_back(
                  contains((*each.equality)->as<slang::ast::BinaryExpression>(), *n.rangeList()[k]).expr);
                continue;
            }
            if (each.kind == Kind::NotNumeric) {
                refuse(E(405), at, "inside over an array, queue or string is not supported in a constraint");
            }
            if (each.kind == Kind::Tolerance) {
                members.push_back(within_tolerance((*each.equality)->as<slang::ast::BinaryExpression>(),
                                                   n.rangeList()[k]->as<slang::ast::ValueRangeExpression>()));
                continue;
            }
            if (join_member(each, joins)) {
                continue;
            }
            members.push_back(member(each));
        }
        for (const Join& j : joins) {
            members.push_back(j.is_signed ? model_.inside_signed(j.value, j.signed_ranges)
                                          : model_.inside(j.value, j.ranges));
        }
        return { members.empty() ? model_.constant(1, 0) : model_.any_of(members), 1 };
    }

    // Whether a value or a range of a set holds. A range around a random value whose bounds have its type is two
    // comparisons, a lower and an upper bound, and is the solver's `in_range`. Every other member is the `and` of
    // its comparisons, also a range with a bound of another type, to which slang adds `low <= high`. Where the value
    // reads no random variable each comparison is one term, so that constants fold and state is computed in the
    // call, at any width.
    crv::Expr member(const slang::ast::SetMember& of) {
        using slang::ast::BinaryExpression;
        const auto comparison = [](const std::optional<const Expression*>& c) {
            return c ? (*c)->as_if<BinaryExpression>() : nullptr;
        };
        const BinaryExpression* low  = comparison(of.low.comparison);
        const BinaryExpression* high = comparison(of.high.comparison);
        if (low != nullptr && high != nullptr && !of.nonEmpty && low->left().type->isIntegral() &&
            high->left().type->isIntegral() && low->left().type->isSigned() == high->left().type->isSigned() &&
            reads_random(low->left())) {
            const Term value = term(low->left());
            const Term from  = term(low->right());
            const Term again = term(high->left());
            const Term to    = term(high->right());
            if (value.expr.number == again.expr.number && value.width == again.width) {
                return model_.in_range(value.expr, from.expr, to.expr, low->left().type->isSigned());
            }
        }
        std::optional<crv::Expr> all;
        for (const auto& c : { of.equality, of.low.comparison, of.high.comparison, of.nonEmpty }) {
            if (c) {
                const crv::Expr t = truth(term(**c)).expr;
                all               = all ? model_.and_(*all, t) : t;
            }
        }
        return *all;
    }

    // Whether the value is in the tolerance range `range` (LRM 11.4.13). `compared` is the
    // comparison of the value with A, which says in what type the two compare, as for the other
    // members. The bounds are those of any other `inside` (inside_range_bounds). Where A and B
    // are state they are inputs, computed in the call as any state expression; else the
    // arithmetic is translated, which has no real numbers.
    crv::Expr within_tolerance(const slang::ast::BinaryExpression&       compared,
                               const slang::ast::ValueRangeExpression& range) {
        const Expression&       a    = compared.right();
        const Expression&       b    = range.right();
        const slang::ast::Type& type = *a.type;
        if (!type.isIntegral()) {
            refuse(E(413), range, "a constraint over a value that is not integral is not supported");
        }
        const uint32_t width = type.getBitWidth();
        check_width(width, range);
        const Term    x  = term(compared.left());
        const ir::Ref ty = l_.lower_type(type);
        Term          lo{};
        Term          hi{};
        if (is_input(a) && is_input(b)) {
            lo                  = new_variable(width);
            const uint32_t at   = variables_ - 1;
            hi                  = new_variable(width);
            const ir::SourceLoc l = l_.loc(range);
            give(l, { at, at + 1 }, [&] {
                const Lowerer::InsideBounds bounds = l_.inside_range_bounds(range, a, ty, type.isSigned(), out_);
                l_.give_value(out_, word(at, l), bounds.lo, l);
                l_.give_value(out_, word(at + 1, l), bounds.hi, l);
            });
        } else {
            const bool relative = range.rangeKind == slang::ast::ValueRangeKind::RelativeTolerance;
            if (b.type->isFloating() || (relative && !Lowerer::divides_in_integers(*range.leftType, *b.type))) {
                const bool random = reads_random(a) || reads_random(b);
                refuse(E(405),
                       range,
                       random ? "a tolerance range with a random operand needs an integral tolerance, and a relative "
                                "one operands of at most 53 bits"
                              : "a tolerance range with `?:`, a logical operator or a reduction in A or B needs an "
                                "integral tolerance, and a relative one operands of at most 53 bits");
            }
            const Lowerer::InsideBounds bounds = l_.inside_range_bounds(range, a, ty, type.isSigned(), *scratch);
            lo                                 = translate(bounds.lo, range);
            hi                                 = translate(bounds.hi, range);
        }
        return model_.in_range(x.expr, lo.expr, hi.expr, type.isSigned());
    }

    // A range of the solver's `inside`: the values of one value expression in one type, given as bounds in that
    // type's order (unsigned or signed numbers).
    struct Join {
        crv::Expr                     value;
        uint32_t                      width;
        bool                          is_signed;
        std::vector<crv::Range>       ranges;
        std::vector<crv::SignedRange> signed_ranges;
    };

    // Whether a comparison that folded to `folded` holds, which leaves nothing to draw.
    static bool holds_always(const slang::ConstantValue& folded) {
        return folded.isInteger() && !folded.integer().hasUnknown() && folded.isTrue();
    }

    // Adds one member to `joins` when its comparisons are constant bounds on one value in one type: `value == c`,
    // or `value >= lo` and `value <= hi`, or either alone. A comparison with no value (both sides constant) is not
    // of that form. Returns false when the member is not of that form, and nothing is added.
    bool join_member(const slang::ast::SetMember& member, std::vector<Join>& joins) {
        std::optional<crv::Expr> value;
        uint32_t                 width     = 0;
        bool                     is_signed = false;
        std::optional<uint64_t>  low, high, point;
        // Takes `comparison`, if there is one, of the value with the constant that `limit` gets.
        const auto take = [&](const std::optional<const Expression*>& comparison, std::optional<uint64_t>& limit) {
            if (!comparison) {
                return true;
            }
            const auto* bin = (*comparison)->as_if<slang::ast::BinaryExpression>();
            if (bin == nullptr || !bin->left().type->isIntegral() || !bin->right().type->isIntegral()) {
                return false;
            }
            // A comparison of constants holds or does not; one that holds leaves nothing to draw. One that
            // does not, or has an unknown bit, is left to the comparisons of the member.
            if (const slang::ConstantValue folded = constant_of(*bin); folded.isInteger()) {
                return holds_always(folded);
            }
            const Term bound   = term(bin->right());
            const Term subject = term(bin->left());
            if (!bound.known || subject.known) {
                return false;
            }
            if (!value) {
                value     = subject.expr;
                width     = subject.width;
                is_signed = bin->left().type->isSigned();
            } else if (subject.expr.number != value->number || subject.width != width ||
                       bin->left().type->isSigned() != is_signed) {
                return false;
            }
            limit = bound.known;
            return true;
        };
        if (!take(member.equality, point) || !take(member.low.comparison, low) || !take(member.high.comparison, high) ||
            (member.nonEmpty && !holds_always(constant_of(**member.nonEmpty)))) {
            return false;
        }
        if (!value || (point && (low || high))) {
            return false;
        }
        // The solver's range of this member, in the order of the comparisons: unsigned or signed numbers.
        const auto number = [&](uint64_t bits) {
            const bool negative = ((bits >> (width - 1)) & 1) != 0;
            return static_cast<int64_t>(negative ? bits | ~mask(width) : bits);
        };
        // Constant bounds out of order in this type hold for no value (LRM 11.4.13). The member is left to its
        // comparisons, which keep an evaluation error in the value (LRM 18.5.12).
        if (low && high && (is_signed ? number(*low) > number(*high) : *low > *high)) {
            return false;
        }
        const uint64_t top_u = mask(width);
        const int64_t  top_s = width == 64 ? INT64_MAX : (int64_t{ 1 } << (width - 1)) - 1;
        Join*          join  = nullptr;
        for (Join& j : joins) {
            if (j.value.number == value->number && j.width == width && j.is_signed == is_signed) {
                join = &j;
            }
        }
        if (join == nullptr) {
            joins.push_back({ *value, width, is_signed, {}, {} });
            join = &joins.back();
        }
        if (is_signed) {
            const int64_t lo = point ? number(*point) : low ? number(*low) : -top_s - 1;
            const int64_t hi = point ? number(*point) : high ? number(*high) : top_s;
            join->signed_ranges.push_back({ lo, hi });
        } else {
            const uint64_t lo = point ? *point : low ? *low : 0;
            const uint64_t hi = point ? *point : high ? *high : top_u;
            join->ranges.push_back({ lo, hi });
        }
        return true;
    }

    // The items of a block or of a foreach body, each a constraint of the model. Where the
    // class uses a size, one whose parts read elements of different arrays is a constraint for
    // each kind of part, with the parts of the others left true: each then waits only for its
    // own sizes (LRM 18.5.6). One whose parts are alike stays whole, which the solver handles
    // far better than a constraint for each arm of a long `if`-`else` chain.
    void top(const slang::ast::Constraint& c) {
        if (c.kind == slang::ast::ConstraintKind::List) {
            for (const slang::ast::Constraint* item : c.as<slang::ast::ConstraintList>().list) {
                top(*item);
            }
            return;
        }
        if (sizes_ == nullptr) {
            constrain(c);
            return;
        }
        for (const Sizes::Kind& kind : sizes_->items.at(&c)) {
            kind_ = &kind;
            constrain(c);
        }
    }

    // Whether `c` has parts, and none of them is of the kind being translated: nothing of it
    // is translated then, its guards neither.
    bool other_kind(const slang::ast::Constraint& c) const {
        bool       parts = false;
        bool       ours  = false;
        const auto walk  = [&](const auto& self, const slang::ast::Constraint& at) -> void {
            using slang::ast::ConstraintKind;
            if (ours) {
                return;
            }
            if (at.kind == ConstraintKind::List) {
                for (const slang::ast::Constraint* item : at.as<slang::ast::ConstraintList>().list) {
                    self(self, *item);
                }
            } else if (at.kind == ConstraintKind::Implication) {
                self(self, at.as<slang::ast::ImplicationConstraint>().body);
            } else if (at.kind == ConstraintKind::Conditional) {
                const auto& item = at.as<slang::ast::ConditionalConstraint>();
                self(self, item.ifBody);
                if (item.elseBody != nullptr) {
                    self(self, *item.elseBody);
                }
            } else {
                parts = true;
                ours  = sizes_->kind_of.at(&at) == kind_;
            }
        };
        walk(walk, c);
        return parts && !ours;
    }

    // `c`, or the parts of it of the kind being translated, as a constraint of the model.
    void constrain(const slang::ast::Constraint& c) {
        crv::Expr whole = holds(c);
        for (const crv::Expr when : std::views::reverse(outer_)) {
            whole = model_.implies(when, whole);
        }
        (void)model_.constraint(blocks_[unit()], whole);
        constraints_.push_back({ to_source_span(range_of(c)), symbol_->name });
    }

    // Enters `guard`: it reads a random variable (returned) or is a condition.
    bool enter_guard(const Guard& guard) {
        // One that reads a size that a solve may choose is evaluated with it.
        const bool random = reads_random(*guard.predicate) || reads_count(*guard.predicate);
        if (random) {
            guards_.push_back(guard);
        } else {
            conditions.push_back({ symbol_, guard, condition_, source_, kind_ });
            condition_ = conditions.size() - 1;
        }
        return random;
    }

    void leave_guard(bool random, std::optional<size_t> around) {
        if (random) {
            guards_.pop_back();
        }
        condition_ = around;
    }

    // Whether `c` holds, inside the guard `predicate` of an `->` or `if`.
    crv::Expr under(const Expression& predicate, bool negated, const slang::ast::Constraint& c) {
        const std::optional<size_t> around = condition_;
        const bool                  random = enter_guard({ &predicate, negated });
        const crv::Expr             h      = holds(c);
        leave_guard(random, around);
        return h;
    }

    // Whether the constraint `c` holds (LRM 18.5). An implication and an if-else are guards: a false guard
    // leaves its body out, so the body restricts nothing (LRM 18.5.5, 18.5.6). The guard is a node of the
    // model, so an evaluation error in it is an error of the whole constraint (LRM 18.5.12). A guarded body is
    // one constraint, and an if/else is one select.
    crv::Expr holds(const slang::ast::Constraint& c) {
        using slang::ast::ConstraintKind;
        if (kind_ != nullptr && c.kind != ConstraintKind::List && other_kind(c)) {
            return model_.constant(1, 1);
        }
        switch (c.kind) {
            case ConstraintKind::List: {
                // The items of a set are constraints each, not a conjunction: an error in one is an error of the
                // set even when another item is false (LRM 18.5.5, 18.5.12), so they join with the strict and_.
                std::optional<crv::Expr> all;
                for (const slang::ast::Constraint* item : c.as<slang::ast::ConstraintList>().list) {
                    // One of another kind is true here, and adds nothing.
                    if (kind_ != nullptr && other_kind(*item)) {
                        continue;
                    }
                    const crv::Expr h = holds(*item);
                    all               = all ? model_.and_(*all, h) : h;
                }
                return all ? *all : model_.constant(1, 1);
            }
            case ConstraintKind::Expression: {
                const auto& item = c.as<slang::ast::ExpressionConstraint>();
                if (item.isSoft) {
                    refuse_range(E(405), range_of(c), "soft constraints are not supported");
                }
                return predicate(item.expr);
            }
            case ConstraintKind::Implication: {
                const auto&     item = c.as<slang::ast::ImplicationConstraint>();
                const crv::Expr when = predicate(item.predicate);
                return model_.implies(when, under(item.predicate, false, item.body));
            }
            case ConstraintKind::Conditional: {
                const auto&     item = c.as<slang::ast::ConditionalConstraint>();
                const crv::Expr when = predicate(item.predicate);
                const crv::Expr then = under(item.predicate, false, item.ifBody);
                return item.elseBody != nullptr ? model_.select(when, then, under(item.predicate, true, *item.elseBody))
                                                : model_.implies(when, then);
            }
            case ConstraintKind::Uniqueness:
                return unique_group(c.as<slang::ast::UniquenessConstraint>());
            case ConstraintKind::Foreach: {
                const auto& item = c.as<slang::ast::ForeachConstraint>();
                // The loop reads no element of a whole random array: its body does.
                const std::optional<uint32_t> prop = property_of(item.arrayRef);
                if (prop) {
                    check_random_property(*prop, item.arrayRef);
                } else {
                    check(item.arrayRef);
                }
                Loop& loop  = loops.emplace_back(&item, symbol_, guards_, condition_);
                loop.source = source_;
                loop.kind   = kind_;
                loop.over   = over_;
                loop.shared.resize(guards_.size());
                for (size_t k = 0; k < guards_.size(); ++k) {
                    if (holds_list(*guards_[k].predicate)) {
                        loop.shared[k] = shared_guard(k);
                    }
                }
                if (sizes_ != nullptr && prop && resizable(*prop)) {
                    loop.resized = prop;
                    if (sizes_->set[*prop]) {
                        loop.over.push_back(*prop);
                    }
                }
                return reach(loop);
            }
            case ConstraintKind::SolveBefore:
                refuse_range(E(405), range_of(c), "solve ... before is not supported");
            case ConstraintKind::DisableSoft:
                refuse_range(E(405), range_of(c), "disable soft is not supported");
            case ConstraintKind::Invalid:
                break;
        }
        refuse_range(E(405), range_of(c), "this form of constraint is not supported");
    }

    static slang::SourceRange range_of(const slang::ast::Constraint& c) {
        return c.syntax != nullptr ? c.syntax->sourceRange() : slang::SourceRange{};
    }

    // Whether a constraint holds.
    crv::Expr predicate(const Expression& e) {
        check(e);
        return truth(term(e)).expr;
    }

    Lowerer&                                                          l_;
    // The call whose inline block is translated, or null for the constraints of a class.
    const Lowerer::InlineCall*                                        call_;
    std::span<const Lowerer::ConstraintVariable>                      vars_;
    hir::Builder&                                                     out_;
    const Naming&                                                     naming_;
    const Sizes*                                                      sizes_;
    // The variables of the model that are sizes, by property.
    std::vector<std::pair<uint32_t, Term>> size_vars_;
    // In a class that uses a size, the kind of what is being translated: the parts of a
    // constraint that are translated, and what is state in them (Sizes::Kind).
    const Sizes::Kind* kind_ = nullptr;
    // The arrays of the loops around the constraints, that a solve may resize.
    std::vector<uint32_t> over_;
    // The arrays whose counts the code of the input being lowered reads (element_count), and
    // whether reads_random is looking at what only state can stand in.
    std::vector<uint32_t> counted_;
    bool                  in_state_ = false;
    // What the CrvPart instruction holds, as far as it is known.
    ir::CrvModel                                                      table_;
    hir::Builder                                                      scratch_builder_;
    crv::Builder                                                      model_;
    ankerl::unordered_dense::map<const slang::ast::Symbol*, uint32_t> prop_index_;
    // Whether new_input is lowering an input: its reads and divisors are tested (see read).
    bool                                                              in_input_ = false;
    std::vector<StandIn>                                              standins_;
    // The variables of the model that stand for random variables.
    std::vector<std::pair<RandomRef, crv::Variable>> random_;
    // The source extent, block name and sized arrays of each constraint, in the order they were made.
    std::vector<ir::CrvConstraint> constraints_;
    // The blocks of the model (see units), and the source block of the constraints being
    // translated with that block's flag (select_block).
    std::vector<crv::BlockId> blocks_;
    size_t                    source_ = 0;
    std::optional<ir::Index>  on_{};
    // The constraints being translated.
    const ConstraintSource* symbol_ = nullptr;
    // Around the constraint being translated: the guards that read a random variable, and the
    // innermost condition. Those guards around the whole body of a foreach are also nodes,
    // which wrap each of its constraints.
    std::vector<Guard>     guards_;
    std::optional<size_t>  condition_;
    std::vector<crv::Expr> outer_;
    // What tells whose a name in the block being translated is.
    RandScope                                                names_;
    // What stands for elements that the walks around this sheet hold.
    Bound bound_;
    // By number, the variable of each shared guard in outer_.
    std::vector<std::optional<uint32_t>> shared_;
    // The list of each expression of each source block that is one.
    std::map<std::pair<const Expression*, size_t>, Term>     lists_of_;
    uint32_t                                                 variables_ = 0;
    // The input of each state expression of each source block.
    ankerl::unordered_dense::map<std::pair<const Expression*, size_t>, Term> inputs_;
};

// What the parts of a solve are described from.
struct Lowerer::ConstraintParts {
    std::string_view                    name; // of the model
    ir::SourceLoc                       loc;
    std::span<const ConstraintVariable> variables;
    std::span<const ConstraintSource>   sources;
    const ConstraintBuilder::Naming&    naming;
    const ConstraintBuilder::Sizes*     sizes = nullptr;
    const std::vector<ir::Index>*       flags = nullptr; // of each source, or all are in force
    const InlineCall*                   call  = nullptr;
};

// The variables of one solve and the constraints over them: the random variables of an
// object, or what another call lists.
struct Lowerer::SolveInput {
    std::string_view                    name; // of the model
    ir::SourceLoc                       loc;
    std::span<const ConstraintVariable> variables;
    std::span<const ConstraintSource>   sources;
    ir::Index                           object; // the runtime keeps their values under it
    std::function<ir::Place(uint32_t)>  place;
    // 1 where variable `k` is random in the call, else 0, as 64 bits.
    std::function<ir::Index(uint32_t)> active;
    const std::vector<ir::Index>*      flags = nullptr; // of each source, or all are in force
    const InlineCall*                  call  = nullptr;
    // Variables whose size() is used by constraints that are not among the sources.
    const ankerl::unordered_dense::set<const slang::ast::Symbol*>* also_sized = nullptr;
    // Whether parts described elsewhere can make a solve choose sizes, to be repeated.
    bool                     sized_elsewhere = false;
    std::optional<ir::Index> describing      = std::nullopt; // as in solve_until_done
};

void Lowerer::in_constraint_block(const slang::ast::ConstraintBlockSymbol* block,
                                  hir::Builder&                            b,
                                  slang::function_ref<void()>              emit) {
    // A refused block is one error at its declaration, whichever class inherits the block and
    // whichever top lowers it (recover). The other blocks still lower, so each refusal of the
    // class is reported; the body is poisoned all the same.
    if (block == nullptr) {
        emit();
        return;
    }
    const hir::Builder::Mark at = b.mark();
    recover([&] {
        try {
            emit();
        } catch (LowerError& e) {
            e.decl = block;
            b.rollback(at);
            throw;
        }
    });
}

ir::Index Lowerer::solve_until_done(bool                             may_repeat,
                                    std::optional<ir::Index>         describing,
                                    slang::function_ref<void()>      describe,
                                    slang::function_ref<ir::Index()> solve,
                                    hir::Builder&                    b,
                                    ir::SourceLoc                    l) {
    const ir::Ref u64   = make_int_type(64, false);
    const auto    word  = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto    begin = [&](ir::Index first) {
        const auto crv_begin = [&] {
            const std::array<ir::Operand, 1> args{ first };
            b.rand_ctl(ir::RandOp::CrvBegin, args, l);
        };
        if (!describing) {
            crv_begin();
        } else {
            const ir::Index solving = b.unary(hir::Inst::Tag::Lnot, *describing, l);
            b.open_region();
            crv_begin();
            const ir::ExtraSlice then = b.close_region();
            b.open_region();
            const ir::ExtraSlice other = b.close_region();
            b.cond(solving, then, other, l);
        }
        describe();
    };
    // Where the parts are only described, the call site solves them, and no more follows.
    const auto run = [&] {
        if (!describing) {
            return solve();
        }
        b.open_region();
        const ir::Index      solved = solve();
        const ir::ExtraSlice then   = b.close_region();
        b.open_region();
        const ir::ExtraSlice other = b.close_region();
        return b.select_lazy(b.unary(hir::Inst::Tag::Lnot, *describing, l), then, solved, other, word(1), l);
    };
    if (!may_repeat) {
        begin(word(1));
        return run();
    }
    // Describe and solve until a solve takes every constraint (rt_crv_solve returns 2 while it
    // has only chosen sizes).
    const TempCell first  = make_temp_cell(u64, "crv_first");
    const TempCell status = make_temp_cell(u64, "crv_status");
    b.assign(first.lv(b, l), word(1), l);
    b.open_region();
    const ir::Index      again = b.binary(hir::Inst::Tag::Eq, b.load(status.lv(b, l), l), word(2), l);
    const ir::ExtraSlice cond  = b.close_region();
    b.open_region();
    begin(b.load(first.lv(b, l), l));
    const ir::Index ok = run();
    b.assign(first.lv(b, l), word(0), l);
    b.assign(status.lv(b, l), ok, l);
    const ir::ExtraSlice each = b.close_region();
    b.open_region();
    const ir::ExtraSlice step = b.close_region();
    b.loop(cond, again, each, step, /*bottom_test*/ true, l);
    return b.load(status.lv(b, l), l);
}

bool Lowerer::is_rand_value(const slang::ast::ClassPropertySymbol& prop) {
    if (prop.randMode == slang::ast::RandMode::None) {
        return false;
    }
    const slang::ast::Type& leaf = *rand_shape(prop.getType()).leaf;
    return !leaf.isClass() && rand_domain(leaf).kind != RandDomain::Kind::None;
}

// The constraints of the object `self` of class `clt` in one solve. `active` says whether a
// random variable is random in this call (LRM 18.8, 18.11). The constraints are those of the
// class's blocks, or, at a call with inline constraints (`call`), those of its inline block:
// the object's $randomize then describes the class's parts between the two halves of the
// block's. `describing` and `solve_step` are those of solve_until_done.
Lowerer::ConstraintSolve Lowerer::emit_constraint_solve(const slang::ast::ClassType&                     clt,
                                                        const ClassRand&                                 rd,
                                                        ir::Index                                        self,
                                                        ir::Ref                                          class_ref,
                                                        const std::function<ir::Index(const RandProp&)>& active,
                                                        hir::Builder&                                    b,
                                                        const InlineCall*                                call,
                                                        std::optional<ir::Index>                         describing,
                                                        slang::function_ref<ir::Index()>                 solve_step) {
    const ir::SourceLoc           l    = to_source_loc(clt.location);
    const ir::Ref                 u64  = make_int_type(64, false);
    const auto                    word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    std::vector<ConstraintSource> sources;
    if (call != nullptr) {
        sources.push_back({ "with", call->constraints, call->names, nullptr });
    } else {
        for (const Lowerer::RandBlock& rb : rd.blocks) {
            const slang::ast::ConstraintBlockSymbol& block = *rb.symbol;
            sources.push_back({ block.name, &block.getConstraints(), RandScope{ .object = block.thisVar }, &block });
            if (block.thisVar != nullptr) {
                fn_ctx_->localmap.emplace(block.thisVar, 0);
            }
        }
    }
    std::vector<ConstraintVariable> variables;
    variables.reserve(rd.props.size());
    for (const RandProp& p : rd.props) {
        variables.push_back({ .symbol   = p.sym,
                              .type     = &p.sym->getType(),
                              .name     = p.sym->name,
                              .location = p.sym->location,
                              .key      = rand_key(p.ordinal, !p.fields),
                              .cyclic   = p.cyclic,
                              .shared   = !p.fields,
                              .value    = is_rand_value(*p.sym) });
    }
    // The flag of each constraint block (LRM 18.9), when the design has constraint_mode calls: the
    // part of the class's model enables the blocks that are on. Otherwise the model has one block,
    // which is always in force, and no flags.
    std::vector<ir::Index> flags;
    if (call == nullptr && rd.block_modes.count != 0) {
        const ir::Place body = b.handle_deref(self, class_ref, l);
        for (size_t k = 0; k < rd.blocks.size(); ++k) {
            flags.push_back(get_mode(constraint_mode_bit(rd, k, body, class_ref, b, l), b, l));
        }
    }
    // With inline constraints the class's parts are solved too, and a size() on either side,
    // also one only the object's own class has, can make the solve choose sizes and repeat.
    // Where no constraint of the design uses a size, there is none to choose.
    return solve_variables(
      { .name      = clt.name,
        .loc       = l,
        .variables = variables,
        .sources   = sources,
        .object    = self,
        .place =
          [&](uint32_t k) {
              return rand_places(rd.props[k], rd, b.handle_deref(self, class_ref, l), class_ref, b, l).value;
          },
        .active          = [&](uint32_t k) { return active(rd.props[k]); },
        .flags           = flags.empty() ? nullptr : &flags,
        .call            = call,
        .also_sized      = receives_inline(clt) ? &rng_classes_->sized : nullptr,
        .sized_elsewhere = call != nullptr && !rng_classes_->sized.empty(),
        .describing      = describing },
      solve_step,
      b);
}

Lowerer::ConstraintSolve Lowerer::solve_variables(const SolveInput&                in,
                                                  slang::function_ref<ir::Index()> solve_step,
                                                  hir::Builder&                    b) {
    const ir::SourceLoc l    = in.loc;
    const ir::Ref       u64  = make_int_type(64, false);
    const auto          word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    ConstraintSolve     solve;
    solve.variables.resize(in.variables.size());
    ConstraintBuilder::Naming naming;
    naming.place = in.place;
    naming.name  = [&](uint32_t prop, uint32_t variable, ir::Index element, bool size, ir::Index held) {
        emit_crv_ref(b,
                     { .variable = word(variable),
                       .object   = in.object,
                       .key      = word(in.variables[prop].key),
                       .element  = element,
                       .size     = word(size),
                       .active   = in.active(prop) },
                     held,
                     l);
    };
    naming.current = [&](uint32_t prop) { return b.convert(b.container_size(naming.place(prop), l), u64, false, l); };
    naming.dep     = [&](uint32_t variable, uint32_t prop, ir::CrvDepKind kind) {
        const std::array<ir::Operand, 3> args{ word(variable),
                                               word(in.variables[prop].key),
                                               word(static_cast<uint32_t>(kind)) };
        b.rand_ctl(ir::RandOp::CrvDep, args, l);
    };
    naming.random = [&](uint32_t variable) {
        const std::array<ir::Operand, 1> args{ word(variable) };
        b.rand_ctl(ir::RandOp::CrvRandom, args, l);
    };
    naming.link = [&](uint32_t variable, ir::Index part, uint32_t other) {
        const std::array<ir::Operand, 3> args{ word(variable), part, word(other) };
        b.rand_ctl(ir::RandOp::CrvLink, args, l);
    };
    naming.extent = [&](uint32_t prop, bool loop) {
        const std::array<ir::Operand, 3> args{ word(in.variables[prop].key), naming.current(prop), word(loop) };
        return b.rand_query(ir::RandOp::CrvSize, args, u64, l);
    };
    std::optional<ConstraintBuilder::Sizes> sizes =
      ConstraintBuilder::find_sizes(*this, in.variables, in.sources, b, naming, in.call, in.also_sized);
    const ConstraintParts parts{ .name      = in.name,
                                 .loc       = l,
                                 .variables = in.variables,
                                 .sources   = in.sources,
                                 .naming    = naming,
                                 .sizes     = sizes ? &*sizes : nullptr,
                                 .flags     = in.flags,
                                 .call      = in.call };
    solve.ok = solve_until_done(
      sizes || in.sized_elsewhere,
      in.describing,
      [&] {
          const NamedVariables named = describe_parts(parts, b);
          for (size_t k = 0; k < named.anywhere.size(); ++k) {
              solve.variables[k].elements = !named.anywhere[k] ? Solved::Never
                                            : named.certain[k] ? Solved::Certain
                                                               : Solved::Maybe;
          }
      },
      solve_step,
      b,
      l);
    if (sizes) {
        for (size_t k = 0; k < sizes->set.size(); ++k) {
            solve.variables[k].size = sizes->set[k] ? Solved::Maybe : Solved::Never;
        }
    }
    return solve;
}

// Describes to the runtime the parts of one solve: those of the sources and of their
// `foreach` loops, and between them the class's parts of a call with inline constraints.
Lowerer::NamedVariables Lowerer::describe_parts(const ConstraintParts& of, hir::Builder& b) {
    const auto& [name, l, variables, sources, emit_names, size_uses, flag_of, call] = of;
    // Every variable that a part names goes through `naming`.
    NamedVariables named;
    named.anywhere.resize(variables.size());
    ConstraintBuilder::Naming naming = emit_names;
    naming.name = [&](uint32_t prop, uint32_t variable, ir::Index element, bool size, ir::Index held) {
        named.anywhere[prop] = named.anywhere[prop] || !size;
        emit_names.name(prop, variable, element, size, held);
    };
    const ir::Ref u64                                                           = make_int_type(64, false);
    const auto    word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    // Where the names in `from` are declared: its block, or, inline, where the call is.
    const auto scope_of = [&](const ConstraintSource& from) {
        return from.block != nullptr ? static_cast<const slang::ast::Scope*>(from.block) : scope_;
    };
    const auto where = [&](ir::Index cond, auto&& emit) {
        b.open_region();
        emit();
        const ir::ExtraSlice then = b.close_region();
        b.open_region();
        const ir::ExtraSlice other = b.close_region();
        b.cond(cond, then, other, l);
    };
    // Closes the part of `sheet`, whose inputs have their values, that of iteration
    // `iteration` of its foreach. The class's part gives the flags of its source blocks.
    const auto part = [&](ConstraintBuilder&            sheet,
                          ir::Index                     iteration,
                          ir::Index                     parent,
                          const std::vector<ir::Index>* source_flags) {
        if (source_flags != nullptr) {
            for (size_t first = 0; first < sheet.units.size(); first += 64) {
                ir::Index bits = word(0);
                for (size_t k = first; k < std::min(first + 64, sheet.units.size()); ++k) {
                    bits = b.binary(hir::Inst::Tag::Bor,
                                    bits,
                                    b.binary(hir::Inst::Tag::Sll, (*source_flags)[sheet.units[k]], word(k % 64), l),
                                    l);
                }
                const std::array<ir::Operand, 2> args{ word(first / 64), bits };
                b.rand_ctl(ir::RandOp::CrvBlock, args, l);
            }
        }
        const std::array<ir::Operand, 2> args{ iteration, parent };
        return b.rand_model(ir::RandOp::CrvPart, args, sheet.finish(name), u64, l);
    };
    // Describes the members of the lists of `sheet`, whose model is that of part `own`.
    const std::function<void(ConstraintBuilder&, ir::Index)> members = [&](ConstraintBuilder& sheet, ir::Index own) {
        const ConstraintBuilder::Member member = [&](ConstraintBuilder& each, ir::Index owner, uint32_t list) {
            const std::array<ir::Operand, 2> args{ owner, word(list) };
            b.rand_ctl(ir::RandOp::CrvMember, args, l);
            members(each, part(each, word(0), owner, nullptr));
        };
        for (const ConstraintBuilder::Members& describe : sheet.lists) {
            describe(own, member);
        }
    };
    // Whether the condition of `cell` and those around it hold.
    const auto holding = [&](const TempCell& cell) {
        return b.binary(hir::Inst::Tag::Ne, b.load(cell.lv(b, l), l), word(0), l);
    };
    // Evaluates each condition of `sheet` that a loop is under, where those around it hold.
    // The cell of a condition is 1 where it holds and those around it do.
    // `flags` are the block flags of the class's model, or null for a body, whose one block is always in force.
    const auto evaluate = [&](const ConstraintBuilder& sheet, const std::vector<ir::Index>* flags) {
        std::vector<bool> under_loop(sheet.conditions.size());
        for (const ConstraintBuilder::Loop& loop : sheet.loops) {
            for (std::optional<size_t> c = loop.condition; c && !under_loop[*c]; c = sheet.conditions[*c].outer) {
                under_loop[*c] = true;
            }
        }
        std::vector<std::optional<TempCell>> cells(sheet.conditions.size());
        for (size_t k = 0; k < sheet.conditions.size(); ++k) {
            if (!under_loop[k]) {
                continue;
            }
            const ConstraintBuilder::Condition& condition = sheet.conditions[k];
            const TempCell                      cell      = make_temp_cell(u64, "foreach_condition");
            b.assign(cell.lv(b, l), word(0), l);
            const auto ask = [&] {
                const DeclScope                 decl(*this, scope_of(*condition.from));
                ConstraintBuilder               guard(*this, variables, b, naming, nullptr, call);
                const Restore<ConstraintScope*> scope(constraint_scope_, &guard);
                guard.only(condition);
                // The guard and the members of its lists are parts, which this solves and drops.
                const ir::Index own = part(guard, word(0), word(0), nullptr);
                members(guard, own);
                const std::array<ir::Operand, 1> first{ own };
                b.assign(cell.lv(b, l), b.rand_query(ir::RandOp::CrvHeld, first, u64, l), l);
            };
            if (condition.outer) {
                where(holding(*cells[*condition.outer]), ask);
            } else if (flags != nullptr) {
                where(b.binary(hir::Inst::Tag::Ne, (*flags)[condition.source], word(0), l), ask);
            } else {
                ask();
            }
            cells[k] = cell;
        }
        return cells;
    };
    // Runs `loop`, one of the part `parent`, where `cells`, its conditions, say so, with a part
    // of the model of its body in each iteration.
    using Cells = std::vector<std::optional<TempCell>>;
    using Run =
      std::function<void(const ConstraintBuilder::Loop&, const Cells&, ir::Index, const std::vector<ir::Index>*)>;
    const Run run =
      [&](const ConstraintBuilder::Loop& loop,
          const Cells&                   cells,
          ir::Index                      parent,
          const std::vector<ir::Index>*  block_flags) {
          const DeclScope decl(*this, scope_of(*loop.from));
          // The iterations of this run of the loop.
          const TempCell count = make_temp_cell(u64, "foreach_iteration");
          Foreach        over{ .array = loop.node->arrayRef,
                               .dims  = loop.node->loopDims,
                               .range = loop.node->arrayRef.sourceRange,
                               .loc   = this->loc(loop.node->arrayRef),
                               .body  = [&](hir::Builder&) {
                            ConstraintBuilder               sheet(*this, variables, b, naming, size_uses, call);
                            const Restore<ConstraintScope*> scope(constraint_scope_, &sheet);
                            sheet.body(loop, parent);
                            const ir::Index at  = b.load(count.lv(b, l), l);
                            const ir::Index own = part(sheet, at, parent, nullptr);
                            b.assign(count.lv(b, l), b.binary(hir::Inst::Tag::Add, at, word(1), l), l);
                            members(sheet, own);
                            const Cells inner = evaluate(sheet, nullptr);
                            for (const ConstraintBuilder::Loop& nested : sheet.loops) {
                                run(nested, inner, own, nullptr);
                            }
                        } };
          const ir::Index none =
            b.constant(module_.pool.put_int(make_int_type(32, false), static_cast<uint32_t>(ir::FaultKind::None)), l);
          ir::Index runs = b.binary(hir::Inst::Tag::Eq, loop.fault, none, l);
          if (loop.condition) {
              runs = b.binary(hir::Inst::Tag::Band, runs, holding(*cells[*loop.condition]), l);
          }
          if (block_flags != nullptr) {
              const ir::Index on = b.binary(hir::Inst::Tag::Ne, (*block_flags)[loop.source], word(0), l);
              runs               = b.binary(hir::Inst::Tag::Band, runs, on, l);
          }
          where(runs, [&] {
              b.assign(count.lv(b, l), word(0), l);
              // An array that may be resized is iterated to the size it has in this solve.
              if (loop.resized) {
                  over.length = naming.extent(*loop.resized, true);
              }
              // With no loop variable no dimension is iterated, and the body holds once (LRM
              // 18.5.7.1, LRM_NOTES 274).
              if (std::ranges::none_of(over.dims, [](const auto& d) { return d.loopVar != nullptr; })) {
                  over.body(b);
              } else {
                  lower_foreach(over, b);
              }
          });
      };
    ConstraintBuilder model(*this, variables, b, naming, size_uses, call);
    {
        const Restore<ConstraintScope*> scope(constraint_scope_, &model);
        for (size_t k = 0; k < sources.size(); ++k) {
            const DeclScope decl(*this, scope_of(sources[k]));
            const size_t    loops      = model.loops.size();
            bool            translated = false;
            model.select_block(flag_of != nullptr ? k : 0,
                               flag_of != nullptr ? std::optional((*flag_of)[k]) : std::nullopt);
            in_constraint_block(sources[k].block, b, [&] {
                model.block(sources[k]);
                translated = true;
            });
            // The loops of a refused block do not run: their fault values are rolled back.
            if (!translated) {
                model.loops.erase(model.loops.begin() + static_cast<ptrdiff_t>(loops), model.loops.end());
            }
        }
    }
    // Snapshot before the loops, whose bodies may not run.
    named.certain = named.anywhere;
    for (size_t k = 0; k < variables.size(); ++k) {
        if (!Lowerer::rand_shape(*variables[k].type).dims.empty()) {
            named.certain[k] = false;
        }
    }
    if (size_uses != nullptr) {
        model.describe_class();
    }
    const ir::Index own = part(model, word(ir::kCrvRootPart), word(ir::kCrvRootPart), flag_of);
    // The members of an inline block's lists come before the class's part, so that the walk
    // of the sizes, which a loop of the class asks for, has them.
    members(model, own);
    const Cells cells = evaluate(model, flag_of);
    if (call != nullptr) {
        call->describe();
    }
    {
        // A loop reads how many elements its array has, and names it as its block does.
        const Restore<ConstraintScope*> scope(constraint_scope_, call != nullptr ? &model : constraint_scope_);
        for (const ConstraintBuilder::Loop& loop : model.loops) {
            in_constraint_block(loop.from->block, b, [&] { run(loop, cells, own, flag_of); });
        }
    }
    return named;
}

void Lowerer::if_known(hir::Builder&                         b,
                       ir::Index                             v,
                       std::optional<ir::Index>              also,
                       ir::SourceLoc                         l,
                       const std::function<void(ir::Index)>& emit) {
    const ir::ValueType t = b.type_of(v);
    if (!t.four_state) {
        emit(v);
        return;
    }
    ir::Index known = b.unary(hir::Inst::Tag::Lnot, b.unary(hir::Inst::Tag::IsUnknown, v, l), l);
    if (also) {
        const ir::Index zero = b.constant(module_.pool.put_int(make_int_type(64, false), 0), l);
        known                = b.binary(hir::Inst::Tag::Bor, known, b.binary(hir::Inst::Tag::Ne, *also, zero, l), l);
    }
    b.open_region();
    emit(b.to_two(v, make_int_type(t.width, false), l));
    const ir::ExtraSlice with = b.close_region();
    b.open_region();
    const ir::ExtraSlice without = b.close_region();
    b.cond(known, with, without, l);
}

void Lowerer::emit_crv_ref(hir::Builder& b, const CrvRefOperands& of, ir::Index held, ir::SourceLoc l) {
    // An inactive variable with an x or z bit has no value, so it is not named.
    if_known(b, held, of.active, l, [&](ir::Index value) {
        const std::array<ir::Operand, 7> args{ of.variable,
                                               of.object,
                                               of.key,
                                               of.element,
                                               of.size,
                                               of.active,
                                               b.convert(value, make_int_type(64, false), false, l) };
        b.rand_ctl(ir::RandOp::CrvRef, args, l);
    });
}

void Lowerer::give_value(hir::Builder& b, ir::Index variable, ir::Index v, ir::SourceLoc l) {
    if_known(b, v, std::nullopt, l, [&](ir::Index value) {
        const std::array<ir::Operand, 2> args{ variable, b.convert(value, make_int_type(64, false), false, l) };
        b.rand_ctl(ir::RandOp::CrvPut, args, l);
    });
}

} // namespace clotho::lower
