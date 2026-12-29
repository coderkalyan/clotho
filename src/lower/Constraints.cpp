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

#include <crv.hpp>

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
    const slang::ast::Symbol*                object; // what `this` names in them
    const slang::ast::ConstraintBlockSymbol* block;  // null for an inline block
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
    };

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

    // The constraints of the body of `loop`, for a model of its own.
    void body(const Loop& loop) {
        enter(*loop.from);
        guards_ = loop.guards;
        source_ = loop.source;
        kind_   = loop.kind;
        over_   = loop.over;
        // An iteration reads how many its array has, and waits for that.
        for (const uint32_t prop : over_) {
            naming_.dep(kEveryBlock, prop, ir::CrvDepKind::Read);
        }
        for (const Guard& guard : guards_) {
            outer_.push_back(node(guard));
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
                if (sizes->set[k] && !some) {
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
        // A rand value of the caller's may be one of the object's, save where only state
        // can stand or where it cannot be a variable: there the call checks that it is not
        // (check_caller_state).
        // A whole array that a `ref` refers to is read as state, and the call checks that it
        // is that.
        const auto maybe = [&](const Expression& n) {
            const std::optional<RandRef> ref = resolve(n);
            return ref &&
                   (ref->own() || (!in_state_ && linkable(*ref) && (!ref->formal() || !n.type->isUnpackedArray())));
        };
        auto scan = slang::ast::makeVisitor(
          [&](auto&, const slang::ast::NamedValueExpression& n) { found |= maybe(n); },
          [&](auto&, const slang::ast::HierarchicalValueExpression& n) { found |= maybe(n); },
          [&](auto& v, const slang::ast::MemberAccessExpression& n) {
              found |= maybe(n);
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::CallExpression& n) {
              if (caller_count(n)) {
                  const Lowerer::Restore<bool> state(in_state_, true);
                  v.visitDefault(n);
              } else if (const std::optional<uint32_t> prop = size_use(n)) {
                  found |= !in_state_ || !std::ranges::binary_search(kind_->needs, *prop);
              } else if (!is_query_call(n) && !counted_array(n)) {
                  const std::string_view name        = n.getSubroutineName();
                  const bool             takes_state = n.isSystemCall() && name != "$countones" && name != "$onehot" &&
                                                       name != "$onehot0" &&
                                                       (name == "$clog2" || Lowerer::is_pure_bitvec_sysfn(name));
                  const Lowerer::Restore<bool> state(in_state_, in_state_ || takes_state);
                  v.visitDefault(n);
              }
          },
          [&](auto& v, const slang::ast::ElementSelectExpression& n) {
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
        if (const std::optional<uint32_t> prop = size_use(e)) {
            return stand_in(size_of(*prop), l_.make_int_type(32, e.type->isFourState()), l_.loc(e));
        }
        if (const std::optional<RandRef> ref = resolve(e); ref && (ref->own() || linkable(*ref))) {
            return scratch->load(array_stand_in(*ref, *e.type, l_.loc(e)), l_.loc(e));
        }
        // An input is a largest state expression without a connective: the connectives
        // are nodes of the model wherever they stand, since they decide which
        // evaluation errors a constraint hides (LRM 18.5.12).
        if (!reads_random(e) && !holds_connective(e)) {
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

    // Says that `variable` depends on the counts read since counted_ was cleared, those of the
    // arrays a solve may resize.
    void depends_on_counted(uint32_t variable) {
        for (const uint32_t prop : counted_) {
            if (sizes_->set[prop]) {
                naming_.dep(variable, prop, ir::CrvDepKind::Read);
            }
        }
        counted_.clear();
    }

    std::optional<ir::Place> variable_place(const slang::ast::ValueSymbol& vs, hir::Builder& b) override {
        if (call_ != nullptr && &vs == call_->object) {
            return call_->self->lv(b, to_source_loc(vs.location));
        }
        const auto it = prop_index_.find(&vs);
        // In an inline block a bare name of a property is the caller's, save a static one,
        // which is one variable for all.
        if (&b != scratch || it == prop_index_.end() || (call_ != nullptr && !vars_[it->second].shared)) {
            return std::nullopt;
        }
        const RandRef::Own own{ it->second };
        return array_stand_in(RandRef{ .holder = own }, vs.getType(), to_source_loc(vs.location));
    }

    std::optional<ir::Place> lvalue(const Expression& e, hir::Builder& b) override {
        if (&b != scratch) {
            return std::nullopt;
        }
        if (const std::optional<RandRef> ref = resolve(e); ref && (ref->own() || linkable(*ref))) {
            return array_stand_in(*ref, *e.type, l_.loc(e));
        }
        return std::nullopt;
    }

private:
    // The selects of an element of an array, through each of its unpacked dimensions.
    using Selects = std::vector<const slang::ast::ElementSelectExpression*>;
    // A rand property as an expression reaches it, whichever way it is written: the property,
    // or the element of an array property that `selects` selects, the outermost dimension's
    // first. A name of the object's own says which object holds it, the one the constraint is
    // of. A name of the caller's, in an inline block, does not: which object of the call holds
    // it, if one does, is known only in the call, and with it whether the value is random
    // there (LRM 18.5.8, 18.7.1).
    struct RandRef {
        // A random variable of vars_, by a name of its own.
        struct Own {
            uint32_t index;
        };
        // A property named as one of the object that is no random variable of vars_: state
        // here, or a static one of another class.
        struct Unlisted {
            const slang::ast::ClassPropertySymbol* prop;
        };
        // A property that a name of the caller's reaches: through `handle`, or where it has
        // none as a property of the caller's own.
        struct Caller {
            const slang::ast::ClassPropertySymbol* prop;
            const Expression*                      handle = nullptr;
        };
        // A name whose variable is found by its address in the call, and is a rand value
        // only where that is one there: a `ref` formal of the caller's (LRM 13.5.2), and in
        // a block of std::randomize a name that can reach an argument's variable.
        struct Formal {
            const slang::ast::ValueSymbol* symbol;
        };
        std::variant<Own, Unlisted, Caller, Formal> holder;
        const Expression*                           whole = nullptr; // reads it, for a caller's
        Selects                                     selects{};

        const Own* own() const {
            return std::get_if<Own>(&holder);
        }
        const Unlisted* unlisted() const {
            return std::get_if<Unlisted>(&holder);
        }
        const Caller* caller() const {
            return std::get_if<Caller>(&holder);
        }
        const Formal* formal() const {
            return std::get_if<Formal>(&holder);
        }
        // The property or formal that a name of the caller's is of.
        const slang::ast::ValueSymbol& symbol() const {
            if (const Formal* by = formal()) {
                return *by->symbol;
            }
            return *caller()->prop;
        }
    };
    // What a local of the scratch builder stands for.
    using StandIn = std::variant<Term, RandRef>;
    // One step of a select from a stand-in to what is read.
    struct Step {
        ir::Index      instruction;
        hir::Inst::Tag tag;
    };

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
        counted_.clear();
        when_on(l, [&] {
            attempt(l, [&] {
                const ir::Index v = lower_state(e, [&](const Expression& state) { return l_.lower_expr(state, out_); });
                l_.give_value(out_, word(number, l), v, l);
            });
        });
        depends_on_counted(number);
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
        name_size(prop, var.index, to_source_loc(vars_[prop].symbol->location));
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
            default:
                part(around);
                return;
        }
    }

    // Reads as much of `array` as shows that it is there: the size of a container, or else one
    // element, since a fixed array has its size from its type.
    void read_array(const Expression& array, ir::SourceLoc l) {
        ir::Place               place = l_.lower_lvalue(array, out_, Access::Read);
        const slang::ast::Type* type  = &array.type->getCanonicalType();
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
        const auto read = [&] {
            return attempt(l, [&] {
                if (scope() != nullptr && array.type->isIntegral()) {
                    // The number of its bits is fixed: only the indexes on the way to it are read.
                    for (const slang::ast::ElementSelectExpression* select : chain_selects(array)) {
                        check_caller_state(select->selector());
                    }
                    read_array(array, l);
                } else {
                    lower_state(array, [&](const Expression& state) { read_array(state, l); });
                }
                const ir::Index one = out_.constant(l_.module_.pool.put_int(l_.make_int_type(1, false), 1), l);
                l_.give_value(out_, word(number, l), one, l);
            });
        };
        if (!on_) {
            loop.fault = read();
            return t.expr;
        }
        // Where the block is off, the array is not read and the fault is none.
        const ir::Ref           i32   = l_.make_int_type(32, false);
        const Lowerer::TempCell fault = l_.make_temp_cell(i32, "foreach_fault");
        out_.assign(fault.lv(out_, l), none_fault(l), l);
        when_on(l, [&] { out_.assign(fault.lv(out_, l), read(), l); });
        loop.fault = out_.load(fault.lv(out_, l), l);
        return t.expr;
    }

    // The fault value of an attempt that did not fail.
    ir::Index none_fault(ir::SourceLoc l) {
        const auto none = static_cast<uint32_t>(ir::FaultKind::None);
        return out_.constant(l_.module_.pool.put_int(l_.make_int_type(32, false), none), l);
    }

    void enter(const ConstraintSource& from) {
        symbol_ = &from;
        this_   = from.object;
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

    // Whether `e` is the object of the block, as its `this` names it.
    bool is_own_object(const Expression& e) const {
        const auto* named = e.as_if<slang::ast::NamedValueExpression>();
        return named != nullptr && this_ != nullptr && &named->symbol == this_;
    }

    // Whether `e` is the object of an inline block, or is reached through it.
    bool from_object(const Expression& e) const {
        if (const auto* member = e.as_if<slang::ast::MemberAccessExpression>()) {
            return from_object(member->value());
        }
        if (const auto* select = e.as_if<slang::ast::ElementSelectExpression>()) {
            return from_object(select->value());
        }
        return is_own_object(e);
    }

    // The property that `e` names as a whole and by which kind of name, if it names one.
    // In an inline block a bare name is the caller's, save that of a static property, which
    // is one variable for all.
    std::optional<RandRef> named_property(const Expression& e) {
        const slang::ast::Symbol* symbol  = nullptr;
        bool                      callers = false;
        const Expression*         handle  = nullptr;
        if (const auto* named = e.as_if<slang::ast::NamedValueExpression>()) {
            symbol  = &named->symbol;
            callers = call_ != nullptr;
        } else if (const auto* member = e.as_if<slang::ast::MemberAccessExpression>()) {
            symbol = &member->member;
            if (!is_own_object(member->value())) {
                // A handle of the object's own is followed only by the object's class (E0409).
                if (call_ == nullptr || from_object(member->value())) {
                    return std::nullopt;
                }
                callers = true;
                handle  = &member->value();
            }
        }
        const auto* prop = symbol != nullptr ? symbol->as_if<slang::ast::ClassPropertySymbol>() : nullptr;
        if (prop == nullptr) {
            return std::nullopt;
        }
        if (callers && (handle != nullptr || prop->lifetime != slang::ast::VariableLifetime::Static)) {
            return RandRef{ .holder = RandRef::Caller{ prop, handle } };
        }
        const auto it = prop_index_.find(prop);
        if (it == prop_index_.end()) {
            return RandRef{ .holder = RandRef::Unlisted{ prop } };
        }
        return RandRef{ .holder = RandRef::Own{ it->second } };
    }

    // The `ref` formal that `e` names in an inline block, if a rand variable can be its
    // actual.
    std::optional<RandRef> named_ref(const Expression& e) {
        const auto* named  = call_ != nullptr ? e.as_if<slang::ast::NamedValueExpression>() : nullptr;
        const auto* formal = named != nullptr ? named->symbol.as_if<slang::ast::FormalArgumentSymbol>() : nullptr;
        if (formal == nullptr || formal->direction != slang::ast::ArgumentDirection::Ref ||
            !l_.may_alias_rand(formal->getType())) {
            return std::nullopt;
        }
        return RandRef{ .holder = RandRef::Formal{ formal } };
    }

    // The rand variable or rand value that `e` reaches, if it reaches one: the one rule for
    // every kind of name. Whether a name of the caller's reaches a random variable of the
    // call is asked in the call.
    std::optional<RandRef> resolve(const Expression& e) {
        if (scope() != nullptr) {
            return resolve_scope(e);
        }
        Selects           selects;
        const Expression* at = &e;
        while (const auto* select = at->as_if<slang::ast::ElementSelectExpression>()) {
            if (!select->value().type->isUnpackedArray()) {
                break;
            }
            selects.push_back(select);
            at = &select->value();
        }
        std::ranges::reverse(selects);
        std::optional<RandRef> ref = named_property(*at);
        if (!ref) {
            ref = named_ref(*at);
        }
        if (!ref) {
            return std::nullopt;
        }
        ref->whole   = &e;
        ref->selects = std::move(selects);
        if (ref->formal()) {
            return ref;
        }
        if (const RandRef::Caller* by = ref->caller()) {
            const bool shared = by->prop->lifetime == slang::ast::VariableLifetime::Static;
            return shared || !is_rand_value(*by->prop) ? std::nullopt : ref;
        }
        // A part of an array that is an array itself is no variable: the array is refused.
        if (ref->unlisted() != nullptr || (!ref->selects.empty() && e.type->isUnpackedArray())) {
            return std::nullopt;
        }
        return ref;
    }

    const Lowerer::ScopeCall* scope() const {
        return call_ != nullptr ? call_->scope : nullptr;
    }

    // The variable or member that `e` reads as storage: none where `e` is a value, a
    // constant or a part of a packed value, which reads what it is a part of.
    static const slang::ast::ValueSymbol* storage_read(const Expression& e) {
        if (const auto* select = e.as_if<slang::ast::ElementSelectExpression>()) {
            return select->value().type->isUnpackedArray() ? storage_read(select->value()) : nullptr;
        }
        if (const auto* member = e.as_if<slang::ast::MemberAccessExpression>()) {
            return member->value().type->isIntegral() ? nullptr : member->member.as_if<slang::ast::ValueSymbol>();
        }
        if (!slang::ast::ValueExpressionBase::isKind(e.kind)) {
            return nullptr;
        }
        const slang::ast::ValueSymbol& symbol = e.as<slang::ast::ValueExpressionBase>().symbol;
        return Lowerer::is_elaboration_constant(symbol) || symbol.kind == slang::ast::SymbolKind::Iterator ? nullptr
                                                                                                           : &symbol;
    }

    // The element selects along the chain of `e`, the outermost dimension's first.
    static Selects chain_selects(const Expression& e) {
        Selects selects;
        for (const Expression* at = &e;;) {
            if (const auto* select = at->as_if<slang::ast::ElementSelectExpression>();
                select != nullptr && select->value().type->isUnpackedArray()) {
                selects.push_back(select);
                at = &select->value();
            } else if (const auto* member = at->as_if<slang::ast::MemberAccessExpression>()) {
                at = &member->value();
            } else {
                break;
            }
        }
        std::ranges::reverse(selects);
        return selects;
    }

    // Whether the storage `e` reads can be that of some argument that `of` accepts.
    template<typename Of>
    bool shares_argument(const Expression& e, Of&& of) {
        return storage_read(e) != nullptr &&
               std::ranges::any_of(scope()->arguments, [&](const Lowerer::ScopeArgument& argument) {
                   return of(argument) && l_.may_be_one_variable(e, *argument.expr);
               });
    }

    // resolve in a block of std::randomize (LRM 18.12.1), for every read of storage. One that
    // is certainly an argument, or an element of one, is that argument. One that can reach no
    // argument's storage is state. Any other is looked up by its address in the call.
    std::optional<RandRef> resolve_scope(const Expression& e) {
        const slang::ast::ValueSymbol* symbol  = storage_read(e);
        Selects                        selects = chain_selects(e);
        // A part of an array that is an array itself is no variable.
        if (symbol == nullptr || (!selects.empty() && e.type->isUnpackedArray())) {
            return std::nullopt;
        }
        const Lowerer::ScopeCall& call = *scope();
        if (const auto path = l_.variable_path(e); path && !call.by_address) {
            for (uint32_t k = 0; k < call.arguments.size(); ++k) {
                if (const std::optional<size_t> below = l_.element_below(*call.arguments[k].expr, *path)) {
                    return RandRef{ .holder  = RandRef::Own{ k },
                                    .whole   = &e,
                                    .selects = Selects(selects.end() - static_cast<ptrdiff_t>(*below), selects.end()) };
                }
            }
        }
        if (!shares_argument(e, [](const Lowerer::ScopeArgument&) { return true; })) {
            return std::nullopt;
        }
        return RandRef{ .holder = RandRef::Formal{ symbol }, .whole = &e, .selects = std::move(selects) };
    }

    // The random variable of the object that `e` names as a whole, by a name of its own.
    std::optional<uint32_t> property_of(const Expression& e) {
        const std::optional<RandRef> ref = resolve(e);
        return ref && ref->own() && ref->selects.empty() ? std::optional(ref->own()->index) : std::nullopt;
    }

    // The random array of the object that `e` selects an element of, through every unpacked
    // dimension, by a name of its own. `selects` is given the selects.
    std::optional<uint32_t> element_of(const Expression& e, Selects& selects) {
        std::optional<RandRef> ref = resolve(e);
        if (!ref || !ref->own() || ref->selects.empty()) {
            return std::nullopt;
        }
        selects = std::move(ref->selects);
        return ref->own()->index;
    }

    // The rand value that `e` reaches by a name of the caller's, if it does.
    std::optional<RandRef> caller_ref(const Expression& e) {
        std::optional<RandRef> ref = resolve(e);
        return ref && !ref->own() ? ref : std::nullopt;
    }

    // The rand array of a name of the caller's whose number of elements `call` reads. The size
    // of one of class handles is random too, though nothing chooses it (LRM 18.4).
    std::optional<RandRef> caller_count(const slang::ast::CallExpression& call) {
        const auto read = Lowerer::element_count_of(call);
        if (!read) {
            return std::nullopt;
        }
        if (std::optional<RandRef> ref = caller_ref(*read->array)) {
            return ref;
        }
        if (scope() != nullptr) {
            return std::nullopt;
        }
        std::optional<RandRef> ref = named_property(*read->array);
        const RandRef::Caller* by  = ref ? ref->caller() : nullptr;
        if (by == nullptr || by->prop->randMode == slang::ast::RandMode::None ||
            by->prop->lifetime == slang::ast::VariableLifetime::Static) {
            return std::nullopt;
        }
        const Lowerer::RandShape shape = Lowerer::rand_shape(by->prop->getType());
        if (!shape.dynamic() || !shape.leaf->isClass()) {
            return std::nullopt;
        }
        ref->whole = read->array;
        return ref;
    }

    // Whether a rand value of the caller's can be made a variable of the model: else it is
    // read as state, and the call checks that it is that.
    static bool linkable(const RandRef& ref) {
        const slang::ast::Type& leaf = *Lowerer::rand_shape(ref.symbol().getType()).leaf;
        return leaf.isIntegral() && leaf.getBitWidth() <= 64;
    }

    // Emits `emit` where `cond` holds.
    template<typename Emit>
    void when(ir::Index cond, ir::SourceLoc l, Emit&& emit) {
        out_.open_region();
        emit();
        const ir::ExtraSlice then_region = out_.close_region();
        out_.open_region();
        const ir::ExtraSlice else_region = out_.close_region();
        out_.cond(cond, then_region, else_region, l);
    }

    // The object that a name of the caller's reads, and its class.
    struct Holder {
        ir::Index                    held{};
        const slang::ast::ClassType* cls = nullptr;
    };
    Holder holder_of(const RandRef& ref, ir::SourceLoc l) {
        const Expression* handle = ref.caller()->handle;
        if (handle == nullptr) {
            const auto [held, cls] = l_.implicit_this(out_, l);
            return { held, cls };
        }
        return { lower_state(*handle, [&](const Expression& e) { return l_.lower_expr(e, out_); }),
                 &handle->type->getCanonicalType().as<slang::ast::ClassType>() };
    }

    // Which object of the call `held` is: 0 none, 1 the object randomized, 2 another one.
    ir::Index member_of_call(ir::Index held, ir::SourceLoc l) {
        const std::array<ir::Operand, 2> args{ call_->session, held };
        return out_.rand_query(ir::RandOp::Member, args, l_.make_int_type(64, false), l);
    }

    // 1 where `ref`, held by `of`, which is object `kind` of the call, is random in the call,
    // else 0: whichever object holds it is asked (LRM 18.8, 18.11).
    ir::Index active_in_call(const RandRef& ref, const Holder& of, ir::Index kind, ir::SourceLoc l) {
        const Lowerer::TempCell on = l_.make_temp_cell(l_.make_int_type(64, false), "rand_on");
        out_.assign(on.lv(out_, l), word(0, l), l);
        when(out_.binary(hir::Inst::Tag::Eq, kind, word(1, l), l), l, [&] {
            out_.assign(on.lv(out_, l), call_->active(*ref.caller()->prop), l);
        });
        when(out_.binary(hir::Inst::Tag::Eq, kind, word(2, l), l), l, [&] {
            out_.assign(on.lv(out_, l), call_->active_of(of.held, *of.cls, *ref.caller()->prop), l);
        });
        return out_.load(on.lv(out_, l), l);
    }

    // Stops the run where `bad` holds: the call cannot take the value `ref` reads.
    void stop_if(ir::Index bad, const RandRef& ref, std::string_view why) {
        const ir::SourceLoc l      = l_.loc(*ref.whole);
        const std::string   banner = l_.banner_at(ref.whole->sourceRange.start());
        when_unlikely(bad, l, [&] {
            l_.emit_report(out_,
                           static_cast<uint32_t>(ir::Severity::Fatal),
                           banner,
                           fmt::format("randomize() with: '{}' {}", ref.symbol().name, why),
                           {},
                           l);
            out_.finish(banner + "randomize", 1, l);
        });
    }
    template<typename Emit>
    void when_unlikely(ir::Index cond, ir::SourceLoc l, Emit&& emit) {
        out_.open_region();
        emit();
        const ir::ExtraSlice then_region = out_.close_region();
        out_.open_region();
        const ir::ExtraSlice else_region = out_.close_region();
        out_.cond(cond, then_region, else_region, l, /*unlikely=*/true);
    }

    static constexpr std::string_view kOtherObject =
      "is a rand variable of another object that this call randomizes, which is not supported";

    // Lowers by `lower` what a constraint reads of `e` as state. Every read of state goes
    // through here, so that each rand value that a name of the caller's reaches in `e` is
    // first checked to be state.
    template<typename Lower>
    std::invoke_result_t<Lower&, const Expression&> lower_state(const Expression& e, Lower&& lower) {
        check_caller_state(e);
        return lower(e);
    }

    // Emits, for each rand value of the caller's that `e` reads, the check that it is state:
    // its object is not one the call randomizes, or the variable is not random in the call.
    void check_caller_state(const Expression& e) {
        if (call_ == nullptr) {
            return;
        }
        // `values`: whether the array that `ref` reads whole is read for what its elements
        // hold, which any of them that is random makes wrong.
        const auto require_state = [&](const RandRef& ref, bool values = false) {
            // A fixed-size array has its number of elements in every call.
            if (ref.selects.empty() && ref.whole->type->isUnpackedArray() &&
                !Lowerer::rand_shape(ref.symbol().getType()).dynamic() && !(values && ref.formal())) {
                return;
            }
            const ir::SourceLoc l     = l_.loc(*ref.whole);
            const InCall        found = find_in_call(ref, l);
            const auto          is    = [&](uint64_t which) {
                return out_.binary(
                  hir::Inst::Tag::Band, found.on, out_.binary(hir::Inst::Tag::Eq, found.kind, word(which, l), l), l);
            };
            stop_if(is(2), ref, kOtherObject);
            stop_if(is(1),
                    ref,
                    scope() != nullptr
                      ? kScopeStop
                      : "is a rand variable of the object randomized, and a name of the caller's reads it "
                        "where only a state value or its size would be read, which is not supported; name it "
                        "as a member of the object");
        };
        bool declared = false; // within a query, which reads no value (LRM 20.6.2, 20.7)
        // A whole array that is all of `e` is a foreach asking that it is there.
        const auto value_read = [&](const Expression& n) {
            if (const std::optional<RandRef> ref = caller_ref(n)) {
                require_state(*ref, !declared && &n != &e);
            }
        };
        auto scan =
          slang::ast::makeVisitor([&](auto&, const slang::ast::NamedValueExpression& n) { value_read(n); },
                                  [&](auto&, const slang::ast::HierarchicalValueExpression& n) { value_read(n); },
                                  [&](auto& v, const slang::ast::MemberAccessExpression& n) {
                                      if (const std::optional<RandRef> ref = caller_ref(n)) {
                                          require_state(*ref);
                                          // In a block of std::randomize the member is the whole read: what it is a
                                          // member of is read only as far as that.
                                          if (scope() != nullptr) {
                                              for (const slang::ast::ElementSelectExpression* select : ref->selects) {
                                                  select->selector().visit(v);
                                              }
                                              return;
                                          }
                                      }
                                      v.visitDefault(n);
                                  },
                                  [&](auto& v, const slang::ast::ElementSelectExpression& n) {
                                      const std::optional<RandRef> ref = caller_ref(n);
                                      if (!ref) {
                                          v.visitDefault(n);
                                          return;
                                      }
                                      require_state(*ref);
                                      for (const slang::ast::ElementSelectExpression* select : ref->selects) {
                                          select->selector().visit(v);
                                      }
                                  },
                                  [&](auto& v, const slang::ast::CallExpression& n) {
                                      if (const std::optional<RandRef> ref = caller_count(n)) {
                                          require_state(*ref);
                                          return;
                                      }
                                      const Lowerer::Restore<bool> query(declared, declared || is_query_call(n));
                                      v.visitDefault(n);
                                  });
        // In a block of std::randomize an array is read as a whole only by a foreach over it
        // (check refuses other reads), which reads its size: the call keeps that.
        if (scope() != nullptr && e.type->isUnpackedArray()) {
            for (const slang::ast::ElementSelectExpression* select : chain_selects(e)) {
                check_caller_state(select->selector());
            }
            return;
        }
        e.visit(scan);
    }

    // A variable of the model for a rand value of the caller's: in this call it is the
    // random variable of the object randomized that it reaches, or else state.
    Term caller_variable(const RandRef& ref, const Expression& at) {
        const slang::ast::Type& ty  = *ref.whole->type;
        const crv::Variable     var = new_random(ty, at);
        const ir::SourceLoc     l   = l_.loc(*ref.whole);
        attempt(l, [&] {
            const InCall found = find_in_call(ref, l);
            stop_if(out_.binary(
                      hir::Inst::Tag::Band, found.on, out_.binary(hir::Inst::Tag::Eq, found.kind, word(2, l), l), l),
                    ref,
                    kOtherObject);
            out_.open_region();
            if (ref.caller() != nullptr) {
                name_own(ref, var.index, l);
            } else {
                link(ref, found, var.index, l);
            }
            const ir::ExtraSlice own = out_.close_region();
            out_.open_region();
            l_.give_value(out_,
                          word(var.index, l),
                          lower_state(*ref.whole, [&](const Expression& e) { return l_.lower_expr(e, out_); }),
                          l);
            const ir::ExtraSlice state = out_.close_region();
            out_.cond(found.on, own, state, l);
        });
        return { var.expr, static_cast<uint32_t>(ty.getBitWidth()) };
    }

    static constexpr std::string_view kScopeStop =
      "reaches an argument of std::randomize() that the block cannot constrain here: as an index or a size, a part "
      "or another type of it, or a value wider than 64 bits, which is not supported (E0222)";

    static constexpr std::string_view kCyclic =
      "is a randc variable of the object randomized, which a constraint cannot use (E0410)";

    // Where a name of the caller's leads in this call.
    struct InCall {
        ir::Index on{};   // 1 bit: what it reaches is random in the call
        ir::Index kind{}; // which object holds that, as member_of_call
        // For a `ref`, the variable it refers to (rt_rand_alias).
        ir::Index how{};
        ir::Index key{};
        ir::Index element{};
        // Where the `ref` leads.
        std::optional<ir::Place> at{};
    };

    InCall find_in_call(const RandRef& ref, ir::SourceLoc l) {
        if (ref.caller() != nullptr) {
            const Holder    of   = holder_of(ref, l);
            const ir::Index kind = member_of_call(of.held, l);
            return { out_.binary(hir::Inst::Tag::Ne, active_in_call(ref, of, kind, l), word(0, l), l), kind };
        }
        // Ask the objects of the call which of their variables is where the `ref` leads.
        for (const slang::ast::ElementSelectExpression* s : ref.selects) {
            check_caller_state(s->selector());
        }
        const ir::Place place = l_.lower_lvalue(*ref.whole, out_, Access::Read);
        call_->find(place, *ref.whole->type);
        const auto answer = [&](uint64_t which) {
            const std::array<ir::Operand, 2> args{ call_->session, word(which, l) };
            return out_.rand_query(ir::RandOp::Alias, args, l_.make_int_type(64, false), l);
        };
        const ir::Index how  = answer(0);
        const ir::Index self = out_.load(call_->self->lv(out_, l), l);
        const ir::Index own  = out_.binary(hir::Inst::Tag::Eq, answer(1), self, l);
        return { out_.binary(hir::Inst::Tag::Ne, how, word(0, l), l),
                 out_.select(own, word(1, l), word(2, l), l),
                 how,
                 answer(2),
                 answer(3),
                 place };
    }

    // As name_own, for the variable of the object randomized that a `ref` refers to.
    void link(const RandRef& ref, const InCall& found, uint32_t variable, ir::SourceLoc l) {
        const auto is = [&](uint64_t how) { return out_.binary(hir::Inst::Tag::Eq, found.how, word(how, l), l); };
        // Of an argument of std::randomize: 3 is wider than a constraint takes, 4 reaches a
        // part of it (rt_rand_alias).
        if (scope() != nullptr) {
            stop_if(out_.binary(hir::Inst::Tag::UGe, found.how, word(3, l), l), ref, kScopeStop);
        }
        stop_if(is(2), ref, kCyclic);
        stop_if(is(3),
                ref,
                "refers to an element of a rand dynamic array or to a static rand variable of the object "
                "randomized, which a name of the caller's cannot reach; name it as a member of the object");
        l_.emit_crv_ref(out_,
                        { .variable = word(variable, l),
                          .object   = out_.load(call_->self->lv(out_, l), l),
                          .key      = found.key,
                          .element  = found.element,
                          .size     = word(0, l),
                          .active   = word(1, l) },
                        scope() != nullptr ? word(0, l) : out_.load(*found.at, l),
                        l);
    }

    // Says that `variable` stands for the random variable of the object randomized that
    // `ref` reaches: a scalar, or an element of a fixed-size array. The sizes and elements of
    // a dynamic array or queue are reached by the object's own names only. The call assigns
    // the variable, so its old value is not read: x or z in it is no error (18.3).
    void name_own(const RandRef& ref, uint32_t variable, ir::SourceLoc l) {
        const ir::Index          yes   = out_.constant(l_.module_.pool.put_int(l_.make_int_type(1, false), 1), l);
        const slang::ast::ClassPropertySymbol& prop  = *ref.caller()->prop;
        const Lowerer::RandShape               shape = Lowerer::rand_shape(prop.getType());
        if (prop.randMode == slang::ast::RandMode::RandC) {
            stop_if(yes, ref, kCyclic);
        }
        if (!ref.selects.empty() && shape.dynamic()) {
            stop_if(yes,
                    ref,
                    "is a rand array of the object randomized, whose elements a name of the caller's cannot reach; "
                    "name it as a member of the object");
            return;
        }
        const Expression&      base  = ref.selects.empty() ? *ref.whole : ref.selects.front()->value();
        const ir::Place        place = l_.lower_lvalue(base, out_, Access::Read);
        std::vector<ir::Index> indexes;
        indexes.reserve(ref.selects.size());
        for (const slang::ast::ElementSelectExpression* s : ref.selects) {
            indexes.push_back(lower_state(s->selector(), [&](const Expression& e) { return l_.lower_index(e, out_); }));
        }
        const Lowerer::RandElement at = l_.rand_element_at(place, shape, indexes, std::nullopt, out_, l);
        if (!ref.selects.empty()) {
            require(out_, out_.unary(hir::Inst::Tag::Lnot, at.valid, l), ref.selects.front()->selector());
        }
        const uint32_t key = Lowerer::rand_key(l_.rand_ordinal_.at(&prop), false);
        l_.emit_crv_ref(out_,
                        { .variable = word(variable, l),
                          .object   = out_.load(call_->self->lv(out_, l), l),
                          .key      = word(key, l),
                          .element  = at.number,
                          .size     = word(0, l),
                          .active   = word(1, l) },
                        at.held,
                        l);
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
        return selects || holds_constant_error(e) || holds_inside(e) ? slang::ConstantValue() : fold(e);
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
        const std::optional<RandRef> ref    = named_property(e);
        const slang::ast::Symbol*    symbol = nullptr;
        if (ref && ref->own() != nullptr) {
            symbol = vars_[ref->own()->index].symbol;
        } else if (ref && ref->unlisted() != nullptr) {
            symbol = ref->unlisted()->prop;
        }
        const auto* prop = symbol != nullptr ? symbol->as_if<slang::ast::ClassPropertySymbol>() : nullptr;
        return prop != nullptr && prop->randMode != slang::ast::RandMode::None &&
                   Lowerer::rand_shape(prop->getType()).dynamic()
                 ? prop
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
        const auto* member = at->as_if<slang::ast::MemberAccessExpression>();
        return member != nullptr && !is_own_object(member->value()) && has_chosen_count(member->member);
    }

    // Whether `e` names as a whole a dynamic array or queue of this or another object whose
    // number of elements a call may choose.
    bool holds_resizable(const Expression& e) {
        bool       found = false;
        const auto names = [&](const slang::ast::Symbol& symbol) {
            const auto* prop = symbol.as_if<slang::ast::ClassPropertySymbol>();
            return has_chosen_count(symbol) && prop->lifetime != slang::ast::VariableLifetime::Static &&
                   Lowerer::rand_shape(prop->getType()).dynamic();
        };
        auto scan =
          slang::ast::makeVisitor([&](auto&, const slang::ast::NamedValueExpression& n) { found |= names(n.symbol); },
                                  [&](auto& v, const slang::ast::MemberAccessExpression& n) {
                                      found |= names(n.member);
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
              if (n.op == BinaryOperator::Power) {
                  refuse(E(406), n, "** in a constraint is not supported");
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
              // Each member is compared with the value on its own (memberComparisons). A member with no comparison
              // is an array, a queue, a string or a tolerance range, which a constraint does not support (LRM 11.4.13).
              const auto comparisons = n.memberComparisons();
              if (comparisons.size() != n.rangeList().size()) {
                  refuse(E(405), n, "inside without the comparisons of its members is not supported in a constraint");
                  return;
              }
              for (size_t k = 0; k < n.rangeList().size(); ++k) {
                  if (!comparisons[k].empty()) {
                      continue;
                  }
                  const Expression* m = n.rangeList()[k];
                  if (m->kind == ExpressionKind::ValueRange &&
                      m->as<slang::ast::ValueRangeExpression>().rangeKind != slang::ast::ValueRangeKind::Simple) {
                      refuse(E(405), n, "a tolerance range in a constraint is not supported");
                  }
                  refuse(E(405), n, "inside over an array, queue or string is not supported in a constraint");
              }
              v.visitDefault(n);
          },
          [&](auto&, const slang::ast::DistExpression& n) { refuse(E(405), n, "dist constraints are not supported"); },
          [&](auto& v, const slang::ast::ElementSelectExpression& n) {
              if (scope() != nullptr && check_scope_read(v, n)) {
                  return;
              }
              if (const std::optional<RandRef> ref = caller_ref(n)) {
                  for (const slang::ast::ElementSelectExpression* select : ref->selects) {
                      if (index_reads_random(select->selector())) {
                          refuse(E(412), *select, "a random index in a constraint is not supported");
                      }
                      if (holds_inside(select->selector())) {
                          refuse(E(415), select->selector(), "this expression is not supported in a constraint");
                      }
                      select->selector().visit(v);
                  }
                  if (const RandRef::Caller* by = ref->caller(); by != nullptr && by->handle != nullptr) {
                      by->handle->visit(v);
                  }
                  return;
              }
              // An element of a random array reads its indexes, not the array as a whole.
              Selects                       selects;
              const std::optional<uint32_t> prop = element_of(n, selects);
              if (!prop) {
                  selects = { &n };
              }
              for (const slang::ast::ElementSelectExpression* select : selects) {
                  if (index_reads_random(select->selector())) {
                      refuse(E(412), *select, "a random index in a constraint is not supported");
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
              if (scope() != nullptr) {
                  check_scope_read(v, n);
                  return;
              }
              if (const std::optional<RandRef> ref = caller_ref(n); ref && ref->caller()) {
                  check_caller_whole(n);
              } else {
                  check_own_variable(n, n.symbol);
              }
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::HierarchicalValueExpression& n) {
              if (scope() != nullptr) {
                  check_scope_read(v, n);
              }
          },
          [&](auto& v, const slang::ast::MemberAccessExpression& n) {
              if (scope() != nullptr) {
                  if (check_scope_read(v, n)) {
                      return;
                  }
              } else if (caller_ref(n)) {
                  check_caller_whole(n);
              } else if (is_own_object(n.value())) {
                  check_own_variable(n, n.member);
              } else if (is_rand_value(n.member)) {
                  refuse(E(409), n, "a constraint that reads a rand variable through a handle is not supported");
              }
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::CallExpression& n) {
              if (scope() != nullptr && sizes_argument(n)) {
                  refuse(E(222), n, "size() of an array argument in a block of std::randomize() is not supported");
              }
              // The number of elements of an array of the caller's is state (see
              // check_caller_state), and reads the array for that alone.
              if (const std::optional<RandRef> ref = caller_count(n)) {
                  if (const RandRef::Caller* by = ref->caller(); by != nullptr && by->handle != nullptr) {
                      by->handle->visit(v);
                  }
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
              if (scope() == nullptr && Lowerer::element_count_of(n) && is_other_objects_rand(*n.arguments()[0])) {
                  refuse(E(409), n, "a constraint that reads a rand variable through a handle is not supported");
              }
              // A query does not read its operand, so the operand is not visited. A cast (LRM 6.24.1),
              // a count of ones or a one-hot test is translated, also over random variables, and a
              // bit-vector function, $clog2 or the size method of an array (LRM 7.5.2, 7.10.2) that reads no
              // random variable is an input. Any other function call is not supported.
              if (is_query_call(n)) {
                  return;
              }
              const std::string_view name  = n.getSubroutineName();
              const bool             cast  = n.isSystemCall() && (name == "$signed" || name == "$unsigned");
              const bool count = n.isSystemCall() && (name == "$countones" || name == "$onehot" || name == "$onehot0");
              const bool             size  = n.isSystemCall() && name == "size";
              if (const std::optional<uint32_t> prop = counted_array(n); prop && size) {
                  check_random_property(*prop, n);
                  return;
              }
              const bool state = n.isSystemCall() && !reads_random(n) &&
                                 (Lowerer::is_pure_bitvec_sysfn(name) || name == "$clog2" || size);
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
        if (scope() != nullptr) {
            refuse_unknown_nodes(e);
        }
        e.visit(scan);
    }

    // A read of storage in a block of std::randomize: what the call cannot decide is refused.
    // False where `e` can reach no argument, for the walk to go on into it.
    template<typename Visitor>
    bool check_scope_read(Visitor& v, const Expression& e) {
        const std::optional<RandRef> ref = resolve(e);
        if (ref && ref->own() && ref->selects.empty()) {
            check_caller_whole(e);
            return true;
        }
        const slang::ast::Type& type = e.type->getCanonicalType();
        if ((type.isUnpackedArray() || type.isUnpackedStruct() || type.isUnpackedUnion()) &&
            shares_argument(e, [](const Lowerer::ScopeArgument&) { return true; })) {
            refuse(E(222),
                   e,
                   "a block of std::randomize() that reads a whole array or struct that may hold an argument is not "
                   "supported");
        }
        if (!ref) {
            return false;
        }
        // An element of an associative array has no address before it is written, so only its
        // own name reaches it.
        if (ref->own() == nullptr && shares_argument(e, [](const Lowerer::ScopeArgument& argument) {
                return Lowerer::is_associative_element(*argument.expr);
            })) {
            // Where two arguments may be parts of one variable, every name is looked up by
            // address, its own too.
            refuse(E(222),
                   e,
                   scope()->by_address
                     ? "a block of std::randomize() that reads the associative array of an element argument is not "
                       "supported where two arguments may be parts of one variable"
                     : "a block of std::randomize() that reads the array of an associative array element argument "
                       "other than as that element, by its own name, is not supported");
        }
        check_indexes(v, ref->selects);
        return true;
    }

    template<typename Visitor>
    void check_indexes(Visitor& v, const Selects& selects) {
        for (const slang::ast::ElementSelectExpression* select : selects) {
            if (index_reads_random(select->selector())) {
                refuse(E(412), *select, "a random index in a constraint is not supported");
            }
            if (holds_inside(select->selector())) {
                refuse(E(415), select->selector(), "this expression is not supported in a constraint");
            }
            select->selector().visit(v);
        }
    }

    // In a block of std::randomize every read of storage goes through resolve_scope, so a
    // node whose reads are not known here is refused.
    void refuse_unknown_nodes(const Expression& e) {
        auto walk = slang::ast::makeVisitor([&](auto& v, const auto& n) {
            if constexpr (std::is_base_of_v<Expression, std::remove_cvref_t<decltype(n)>>) {
                using K = ExpressionKind;
                static constexpr std::array known{ K::IntegerLiteral,
                                                   K::UnbasedUnsizedIntegerLiteral,
                                                   K::RealLiteral,
                                                   K::TimeLiteral,
                                                   K::StringLiteral,
                                                   K::NullLiteral,
                                                   K::UnboundedLiteral,
                                                   K::NamedValue,
                                                   K::HierarchicalValue,
                                                   K::ElementSelect,
                                                   K::RangeSelect,
                                                   K::MemberAccess,
                                                   K::UnaryOp,
                                                   K::BinaryOp,
                                                   K::ConditionalOp,
                                                   K::Inside,
                                                   K::ValueRange,
                                                   K::Dist,
                                                   K::Concatenation,
                                                   K::Replication,
                                                   K::Conversion,
                                                   K::Call,
                                                   K::DataType,
                                                   K::MinTypMax,
                                                   K::EmptyArgument,
                                                   K::SimpleAssignmentPattern,
                                                   K::StructuredAssignmentPattern,
                                                   K::ReplicatedAssignmentPattern,
                                                   K::TaggedUnion };
                if (std::ranges::find(known, n.kind) == known.end()) {
                    refuse(E(222), n, "this expression in a block of std::randomize() is not supported");
                }
            }
            v.visitDefault(n);
        });
        e.visit(walk);
    }

    // Whether `call` reads how many elements a dynamic array or queue argument has, by the
    // size method or a query: its size is random where a constraint uses it (LRM 18.4).
    bool sizes_argument(const slang::ast::CallExpression& call) {
        const auto read = Lowerer::element_count_of(call);
        if (!read) {
            return false;
        }
        const auto path = l_.variable_path(*read->array);
        return path && std::ranges::any_of(scope()->arguments, [&](const Lowerer::ScopeArgument& argument) {
                   return Lowerer::rand_shape(*argument.expr->type).dynamic() &&
                          (read->array->isEquivalentTo(*argument.expr) ||
                           l_.element_below(*argument.expr, *path) == 0U);
               });
    }

    // A rand array of the caller's is read by element or for its size, not as a whole.
    void check_caller_whole(const Expression& e) {
        if (e.type->isUnpackedArray()) {
            refuse(E(412), e, "a whole random array in a constraint is not supported");
        }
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
        if (!reads_random(e) && !holds_connective(e)) {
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
        Term          value = std::holds_alternative<Term>(what) ? std::get<Term>(what)
                              : std::get<RandRef>(what).own()    ? variable(std::get<RandRef>(what), at)
                                                                 : caller_variable(std::get<RandRef>(what), at);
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
    static bool same(const RandRef& a, const RandRef& b) {
        return a.own()->index == b.own()->index &&
               std::ranges::equal(a.selects, b.selects, [](const auto* x, const auto* y) {
                   return x->selector().isEquivalentTo(y->selector());
               });
    }

    // The variable of the model that stands for `ref`, which `at` reads. The first read makes
    // it and says which random variable it is.
    Term variable(const RandRef& ref, const Expression& at) {
        const uint32_t own = ref.own()->index;
        if (!ref.selects.empty() && resizable(own)) {
            listed(own);
        }
        const slang::ast::Type& ty =
          (ref.selects.empty() ? *vars_[own].type : *ref.selects.back()->type).getCanonicalType();
        for (const auto& [other, var] : random_) {
            if (same(other, ref)) {
                return { var.expr, static_cast<uint32_t>(ty.getBitWidth()) };
            }
        }
        const crv::Variable var = new_random(ty, at);
        random_.emplace_back(ref, var);
        name(ref, var.index, l_.loc(at));
        return { var.expr, static_cast<uint32_t>(ty.getBitWidth()) };
    }

    // Says that `variable` is the size of the dynamic array or queue `prop`.
    void name_size(uint32_t prop, uint32_t variable, ir::SourceLoc l) {
        naming_.name(prop, variable, word(0, l), true, naming_.current(prop));
    }

    // Says which random variable `variable` stands for, with the indexes of this call. An
    // index that is unknown or out of range ends the attempt (LRM 18.5.12).
    void name(const RandRef& ref, uint32_t variable, ir::SourceLoc l) {
        const uint32_t own = ref.own()->index;
        // Said whether or not the element can be named: a size the array has yet to get can
        // put the index out of range.
        if (sizes_ != nullptr && !ref.selects.empty() && resizable(own) && sizes_->set[own]) {
            naming_.dep(variable, own, ir::CrvDepKind::Read);
        }
        counted_.clear();
        attempt(l, [&] {
            const Lowerer::RandShape shape = Lowerer::rand_shape(*vars_[own].type);
            const ir::Place          place = naming_.place(own);
            // In the index of a queue, `$` is its last element (LRM 7.10.4), of the size it has
            // in this solve.
            const Lowerer::Restore<std::optional<Lowerer::QueueDollarCtx>> dollar(l_.queue_dollar_);
            std::optional<ir::Index>                                       count;
            if (!ref.selects.empty() && shape.dynamic()) {
                count = sizes_ != nullptr ? naming_.extent(own, false) : naming_.current(own);
                if (shape.dims.front().array->kind == slang::ast::SymbolKind::QueueType) {
                    l_.queue_dollar_ =
                      Lowerer::QueueDollarCtx{ place, l_.lower_type(*shape.dims.front().array), count };
                }
            }
            std::vector<ir::Index> indexes;
            indexes.reserve(ref.selects.size());
            for (const slang::ast::ElementSelectExpression* s : ref.selects) {
                indexes.push_back(
                  lower_state(s->selector(), [&](const Expression& e) { return l_.lower_index(e, out_); }));
            }
            const Lowerer::RandElement element =
              l_.rand_element_at(place, shape, indexes, count, out_, l, /*read=*/scope() == nullptr);
            if (!ref.selects.empty()) {
                require(out_, out_.unary(hir::Inst::Tag::Lnot, element.valid, l), ref.selects.front()->selector());
            }
            naming_.name(own, variable, element.number, false, element.held);
        });
        if (sizes_ != nullptr) {
            depends_on_counted(variable);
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
        return { model_.select(in, bits, undefined(in, width)), width };
    }

    // A value of `width` bits that is defined only where `defined` is 1.
    crv::Expr undefined(crv::Expr defined, uint32_t width) {
        static constexpr uint64_t zero[] = { 0 };
        return model_.table(model_.logical_not(defined), width, zero);
    }

    // `value inside {...}` (LRM 11.4.13). A member is alternative to the others, and it holds when its comparisons
    // with the value all hold, so the set is the strict or of the members, each the strict and of its comparisons:
    // an error in any of them is an error of the set (LRM 11.3.5, 18.5.12). A member whose comparisons are constant
    // bounds on one value, in one type, is a range of the solver's `inside` instead, which draws from it.
    Term inside_set(const slang::ast::InsideExpression& n, const Expression& at) {
        std::vector<Join>        joins;
        std::optional<crv::Expr> any;
        for (const auto& group : n.memberComparisons()) {
            if (!join_member(group, joins)) {
                std::optional<crv::Expr> all;
                for (const Expression* c : group) {
                    const crv::Expr t = truth(term(*c)).expr;
                    all               = all ? model_.and_(*all, t) : t;
                }
                if (!all) {
                    refuse(E(405), at, "inside over an array, queue or string is not supported in a constraint");
                }
                any = any ? model_.or_(*any, *all) : *all;
            }
        }
        for (const Join& j : joins) {
            const crv::Expr in =
              j.is_signed ? model_.inside_signed(j.value, j.signed_ranges) : model_.inside(j.value, j.ranges);
            any = any ? model_.or_(*any, in) : in;
        }
        return { any ? *any : model_.constant(1, 0), 1 };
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

    // Adds the comparisons of one member to `joins` when they are constant bounds on one value in one type: `value
    // == c`, or `value >= lo` and `value <= hi`, or either alone. A comparison with no value (both sides constant)
    // is not of that form. Returns false when the member is not of that form, and nothing is added.
    bool join_member(std::span<const Expression* const> group, std::vector<Join>& joins) {
        using slang::ast::BinaryOperator;
        std::optional<crv::Expr> value;
        uint32_t                 width     = 0;
        bool                     is_signed = false;
        std::optional<uint64_t>  low, high, point;
        for (const Expression* c : group) {
            const auto* bin = c->as_if<slang::ast::BinaryExpression>();
            if (bin == nullptr) {
                return false;
            }
            if (bin->op != BinaryOperator::Equality && bin->op != BinaryOperator::GreaterThanEqual &&
                bin->op != BinaryOperator::LessThanEqual) {
                return false;
            }
            if (!bin->left().type->isIntegral() || !bin->right().type->isIntegral()) {
                return false;
            }
            // A comparison of constants holds or does not; one that holds leaves nothing to draw. One that
            // does not, or has an unknown bit, is left to the comparisons of the member.
            if (const slang::ConstantValue folded = constant_of(*c); folded.isInteger()) {
                if (folded.integer().hasUnknown() || !folded.isTrue()) {
                    return false;
                }
                continue;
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
            if (bin->op == BinaryOperator::Equality) {
                point = bound.known;
            } else if (bin->op == BinaryOperator::GreaterThanEqual) {
                low = bound.known;
            } else {
                high = bound.known;
            }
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
                refuse_range(E(405), range_of(c), "unique constraints are not supported");
            case ConstraintKind::Foreach: {
                const auto& item = c.as<slang::ast::ForeachConstraint>();
                // The loop reads no element of a whole random array: its body does.
                const std::optional<uint32_t> prop = property_of(item.arrayRef);
                if (prop) {
                    check_random_property(*prop, item.arrayRef);
                } else if (const std::optional<RandRef> ref = caller_ref(item.arrayRef); ref && ref->caller()) {
                    if (ref->caller()->handle != nullptr) {
                        check(*ref->caller()->handle);
                    }
                } else if (scope() != nullptr) {
                    // The loop reads the size, which std::randomize keeps, and what selects
                    // the array.
                    for (const slang::ast::ElementSelectExpression* select : chain_selects(item.arrayRef)) {
                        check(select->selector());
                    }
                } else {
                    check(item.arrayRef);
                }
                Loop& loop  = loops.emplace_back(&item, symbol_, guards_, condition_);
                loop.source = source_;
                loop.kind   = kind_;
                loop.over   = over_;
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
    std::vector<std::pair<RandRef, crv::Variable>> random_;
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
    // The object of the block being translated: `this` names it, and its variables.
    const slang::ast::Symbol* this_ = nullptr;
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
    if (!may_repeat) {
        begin(word(1));
        return solve();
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
    const ir::Index ok = solve();
    b.assign(first.lv(b, l), word(0), l);
    b.assign(status.lv(b, l), ok, l);
    const ir::ExtraSlice each = b.close_region();
    b.open_region();
    const ir::ExtraSlice step = b.close_region();
    b.loop(cond, again, each, step, /*bottom_test*/ true, l);
    return b.load(status.lv(b, l), l);
}

bool Lowerer::is_associative_element(const Expression& e) {
    if (const auto* select = e.as_if<slang::ast::ElementSelectExpression>()) {
        return select->value().type->isAssociativeArray() || is_associative_element(select->value());
    }
    const auto* member = e.as_if<slang::ast::MemberAccessExpression>();
    return member != nullptr && is_associative_element(member->value());
}

std::optional<Lowerer::VariablePath> Lowerer::variable_path(const Expression& e) {
    if (const auto* select = e.as_if<slang::ast::ElementSelectExpression>()) {
        std::optional<VariablePath> path =
          select->value().type->isUnpackedArray() ? variable_path(select->value()) : std::nullopt;
        if (path) {
            path->steps.push_back({ .index = try_const_int(select->selector()) });
        }
        return path;
    }
    if (const auto* member = e.as_if<slang::ast::MemberAccessExpression>()) {
        const slang::ast::Type& of = member->value().type->getCanonicalType();
        if (of.isClass() || of.isVirtualInterface()) {
            // `this.x` is the property x itself; through any other handle it may be any object's.
            const auto* named = member->value().as_if<slang::ast::NamedValueExpression>();
            if (!slang::ast::VariableSymbol::isKind(member->member.kind)) {
                return std::nullopt;
            }
            return VariablePath{ .root     = &member->member,
                                 .indirect = named == nullptr || named->symbol.name != "this" };
        }
        // A part of a packed value is no variable of its own.
        std::optional<VariablePath> path =
          member->value().type->isIntegral() ? std::nullopt : variable_path(member->value());
        if (path) {
            path->steps.push_back({ .member = &member->member });
        }
        return path;
    }
    if (!slang::ast::ValueExpressionBase::isKind(e.kind)) {
        return std::nullopt;
    }
    const slang::ast::ValueSymbol& symbol = e.as<slang::ast::ValueExpressionBase>().symbol;
    if (!slang::ast::VariableSymbol::isKind(symbol.kind) || symbol.kind == slang::ast::SymbolKind::Iterator) {
        return std::nullopt;
    }
    const auto* formal = symbol.as_if<slang::ast::FormalArgumentSymbol>();
    return VariablePath{ .root     = &symbol,
                         .indirect = e.kind == ExpressionKind::HierarchicalValue ||
                                     (formal != nullptr && formal->direction == slang::ast::ArgumentDirection::Ref) };
}

std::optional<size_t> Lowerer::element_below(const Expression& whole, const VariablePath& path) {
    const std::optional<VariablePath> of = variable_path(whole);
    if (!of || of->indirect || path.indirect || of->root != path.root || path.steps.size() < of->steps.size()) {
        return std::nullopt;
    }
    const auto same = [](const VariablePath::Step& a, const VariablePath::Step& b) {
        return a.member == b.member && a.index == b.index && (a.member != nullptr || a.index.has_value());
    };
    if (!std::equal(of->steps.begin(), of->steps.end(), path.steps.begin(), same) ||
        std::ranges::any_of(std::span(path.steps).subspan(of->steps.size()),
                            [](const VariablePath::Step& s) { return s.member != nullptr; })) {
        return std::nullopt;
    }
    return path.steps.size() - of->steps.size();
}

Lowerer::ConstraintSolve Lowerer::emit_scope_solve(const InlineCall& call, hir::Builder& b, ir::SourceLoc l) {
    const ScopeCall&                scope = *call.scope;
    const ir::Ref                   u64   = make_int_type(64, false);
    const auto                      word  = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    std::vector<ConstraintVariable> variables;
    variables.reserve(scope.arguments.size());
    for (uint32_t k = 0; k < scope.arguments.size(); ++k) {
        const Expression& e = *scope.arguments[k].expr;
        const slang::ast::Symbol* named = e.getSymbolReference();
        variables.push_back({ .type = e.type, .name = named != nullptr ? named->name : "argument", .key = k });
    }
    const std::vector<ConstraintSource> sources{ { "with", call.constraints, nullptr, nullptr } };
    ConstraintSolve                     solve;
    ConstraintBuilder::Naming           naming;
    naming.place = [&](uint32_t k) { return scope.arguments[k].place; };
    naming.name  = [&](uint32_t k, uint32_t variable, ir::Index element, bool size, ir::Index held) {
        emit_crv_ref(b,
                     { .variable = word(variable),
                       .object   = word(0),
                       .key      = word(k),
                       .element  = element,
                       .size     = word(size),
                       .active   = word(1) },
                     held,
                     l);
    };
    naming.current = [&](uint32_t k) { return b.convert(b.container_size(naming.place(k), l), u64, false, l); };
    const ConstraintParts parts{ .name      = "std::randomize",
                                 .loc       = l,
                                 .variables = variables,
                                 .sources   = sources,
                                 .naming    = naming,
                                 .sizes     = nullptr,
                                 .flags     = nullptr,
                                 .call      = &call };
    solve.ok = solve_until_done(
      false,
      std::nullopt,
      [&] { solve.named = describe_parts(parts, b).anywhere; },
      [&] {
          const std::array<ir::Operand, 1> args{ call.session };
          return b.rand_query(ir::RandOp::CrvSolve, args, u64, l);
      },
      b,
      l);
    return solve;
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
        sources.push_back({ "with", call->constraints, call->object, nullptr });
    } else {
        for (const Lowerer::RandBlock& rb : rd.blocks) {
            const slang::ast::ConstraintBlockSymbol& block = *rb.symbol;
            sources.push_back({ block.name, &block.getConstraints(), block.thisVar, &block });
            if (block.thisVar != nullptr) {
                fn_ctx_->localmap.emplace(block.thisVar, 0);
            }
        }
    }
    std::vector<ConstraintVariable> variables;
    variables.reserve(rd.props.size());
    for (const RandProp& p : rd.props) {
        variables.push_back({ .symbol = p.sym,
                              .type   = &p.sym->getType(),
                              .name   = p.sym->name,
                              .key    = rand_key(p.ordinal, !p.fields),
                              .cyclic = p.cyclic,
                              .shared = !p.fields,
                              .value  = is_rand_value(*p.sym) });
    }
    ConstraintSolve solve;
    solve.sized.resize(rd.props.size());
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
    const std::vector<ir::Index>* const flag_of = flags.empty() ? nullptr : &flags;
    ConstraintBuilder::Naming naming;
    naming.place = [&](uint32_t prop) {
        return rand_places(rd.props[prop], rd, b.handle_deref(self, class_ref, l), class_ref, b, l).value;
    };
    naming.name = [&](uint32_t prop, uint32_t variable, ir::Index element, bool size, ir::Index held) {
        const RandProp& p = rd.props[prop];
        emit_crv_ref(b,
                     { .variable = word(variable),
                       .object   = self,
                       .key      = word(variables[prop].key),
                       .element  = element,
                       .size     = word(size),
                       .active   = active(p) },
                     held,
                     l);
    };
    naming.current = [&](uint32_t prop) { return b.convert(b.container_size(naming.place(prop), l), u64, false, l); };
    naming.dep     = [&](uint32_t variable, uint32_t prop, ir::CrvDepKind kind) {
        const std::array<ir::Operand, 3> args{ word(variable),
                                               word(variables[prop].key),
                                               word(static_cast<uint32_t>(kind)) };
        b.rand_ctl(ir::RandOp::CrvDep, args, l);
    };
    naming.extent = [&](uint32_t prop, bool loop) {
        const std::array<ir::Operand, 3> args{ word(variables[prop].key), naming.current(prop), word(loop) };
        return b.rand_query(ir::RandOp::CrvSize, args, u64, l);
    };
    // A call with inline constraints solves them with those of the class of the object,
    // which either side's size() can make choose a size.
    std::optional<ConstraintBuilder::Sizes> sizes = ConstraintBuilder::find_sizes(
      *this, variables, sources, b, naming, call, receives_inline(clt) ? &rng_classes_->sized : nullptr);
    const ConstraintParts parts{ .name      = clt.name,
                                 .loc       = l,
                                 .variables = variables,
                                 .sources   = sources,
                                 .naming    = naming,
                                 .sizes     = sizes ? &*sizes : nullptr,
                                 .flags     = flag_of,
                                 .call      = call };
    // A call with inline constraints may choose sizes that only the class of the object has.
    solve.ok = solve_until_done(
      sizes || call != nullptr,
      describing,
      [&] {
          NamedVariables named = describe_parts(parts, b);
          solve.named          = std::move(named.anywhere);
          solve.certain        = std::move(named.certain);
      },
      solve_step,
      b,
      l);
    if (sizes) {
        solve.sized = std::move(sizes->set);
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
    const auto part = [&](ConstraintBuilder& sheet, ir::Index iteration, const std::vector<ir::Index>* source_flags) {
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
        const std::array<ir::Operand, 1> args{ iteration };
        b.rand_model(ir::RandOp::CrvPart, args, sheet.finish(name), ir::Ref::Invalid, l);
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
                b.assign(cell.lv(b, l), b.rand_model(ir::RandOp::CrvHolds, {}, guard.finish(name), u64, l), l);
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
    // Runs `loop` where `cells`, its conditions, say so, with a part of the model of its body
    // in each iteration.
    using Cells = std::vector<std::optional<TempCell>>;
    const std::function<void(const ConstraintBuilder::Loop&, const Cells&, const std::vector<ir::Index>*)> run =
      [&](const ConstraintBuilder::Loop& loop, const Cells& cells, const std::vector<ir::Index>* block_flags) {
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
                            sheet.body(loop);
                            const ir::Index at = b.load(count.lv(b, l), l);
                            part(sheet, at, nullptr);
                            b.assign(count.lv(b, l), b.binary(hir::Inst::Tag::Add, at, word(1), l), l);
                            const Cells inner = evaluate(sheet, nullptr);
                            for (const ConstraintBuilder::Loop& nested : sheet.loops) {
                                run(nested, inner, nullptr);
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
              // 18.5.7.1, LRM_NOTES 270).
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
    part(model, word(ir::kCrvRootPart), flag_of);
    const Cells cells = evaluate(model, flag_of);
    if (call != nullptr) {
        call->describe();
    }
    {
        // A loop reads how many elements its array has, and names it as its block does.
        const Restore<ConstraintScope*> scope(constraint_scope_, call != nullptr ? &model : constraint_scope_);
        for (const ConstraintBuilder::Loop& loop : model.loops) {
            in_constraint_block(loop.from->block, b, [&] { run(loop, cells, flag_of); });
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
