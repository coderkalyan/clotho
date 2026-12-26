// Constraint blocks (LRM 18.5): the model of a class, and the code of one solve.
//
// This file alone calls crv::Builder. A class with constraint blocks has one model, of the
// blocks of its whole chain: its variables are the `rand` variables that a constraint reads,
// and its inputs stand for the largest subexpressions without random variables, which the
// generated code evaluates in each call, each in an `attempt` region of its own. A fault in
// one, or an x or z bit in its value, leaves the input without a value (LRM 18.5.12, 18.3).
//
// An expression is translated through ordinary lowering: it is lowered into a scratch
// builder in which the random variables are stand-ins, and the HIR that gives is turned
// into nodes of the model. Widths, signs and conversions are therefore decided where those
// of any other expression are.

#include "lower/Lowerer.h"

#include <crv.hpp>

#include <slang/ast/Constraints.h>
#include <slang/text/SourceManager.h>

#include <map>

namespace clotho::lower {

namespace {

// Local slots from here on are the stand-ins of the scratch builder. Nothing emits them.
constexpr uint32_t kStandIn = 1u << 30;

uint64_t mask(uint32_t width) {
    return width >= 64 ? ~uint64_t{ 0 } : (uint64_t{ 1 } << width) - 1;
}

const slang::ast::FixedSizeUnpackedArrayType* fixed_array(const slang::ast::Type& ty) {
    return ty.getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>();
}

} // namespace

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

void Lowerer::stop_at_refused_constraint(const slang::ast::ClassType& clt, const LowerError& e, hir::Builder& b) {
    Diagnostic warning = e.diagnostic(Severity::Warning);
    warning.message += "; randomize() of class " + std::string(clt.name) + " stops the run";
    // Each class that inherits the constraint says the same of its own.
    if (std::ranges::none_of(diags_, [&](const Diagnostic& d) {
            return d.message == warning.message && d.span.start == warning.span.start;
        })) {
        diags_.push_back(std::move(warning));
    }
    const ir::SourceLoc l      = to_source_loc(cur_range_.start());
    const std::string   banner = banner_at(cur_range_.start());
    // The report's text is a format string, and a message may name a specifier.
    std::string text = e.message + " [" + std::string(error_tag(e.reason)) + "]";
    for (size_t at = text.find('%'); at != std::string::npos; at = text.find('%', at + 2)) {
        text.insert(at, 1, '%');
    }
    emit_report(b, static_cast<uint32_t>(ir::Severity::Fatal), banner, text, {}, l);
    b.finish(banner + "$fatal", 1, l);
}

// The positions in `blocks`, those of the chain of `clt`, from the lowest priority of
// their soft constraints to the highest: a base class's before a derived one's, and those
// of one class in the order it declares them, an external block at its prototype
// (LRM 18.5.13.1). A block that replaces one has the position of the one it replaces.
std::vector<uint32_t> Lowerer::constraint_priority(const slang::ast::ClassType& clt,
                                                   std::span<const slang::ast::ConstraintBlockSymbol* const> blocks) {
    std::vector<const slang::ast::ClassType*> chain;
    for (const slang::ast::ClassType* k = &clt; k != nullptr; k = base_class_of(*k)) {
        chain.push_back(k);
    }
    std::vector<uint32_t> order;
    order.reserve(blocks.size());
    for (auto k = chain.rbegin(); k != chain.rend(); ++k) {
        for (const auto& member : (*k)->membersOfType<slang::ast::ConstraintBlockSymbol>()) {
            if (const auto at = std::ranges::find(blocks, &member); at != blocks.end()) {
                order.push_back(static_cast<uint32_t>(at - blocks.begin()));
            }
        }
    }
    return order;
}

// Translates the constraints of one class into a model, emitting into `out` the code that
// gives the inputs their values.
class ConstraintBuilder final : public ConstraintScope {
public:
    // A node of the model: its width, and its value where that is the same in every call.
    struct Term {
        crv::Expr               expr{};
        uint32_t                width = 0;
        std::optional<uint64_t> known{};
    };

    // The class blocks of an object, or, with `object`, the inline block of a call: then
    // the names of the object are members of `object`, a variable that `self` reads, and
    // every other name is the caller's. `session` is the call's, or 0.
    ConstraintBuilder(Lowerer&                               lowerer,
                      const std::vector<Lowerer::RandProp>& props,
                      hir::Builder&                          out,
                      ir::Index                              session,
                      const slang::ast::Symbol*              object = nullptr,
                      const Lowerer::TempCell*               self   = nullptr,
                      const Lowerer::ScopeArguments*         args   = nullptr)
      : l_(lowerer)
      , props_(props)
      , out_(out)
      , session_(session)
      , object_(object)
      , this_(object)
      , self_(self)
      , args_(args)
      , scratch_builder_(lowerer.module_) {
        scratch = &scratch_builder_;
        own_ = args != nullptr ? args->size() : props.size();
        vars.resize(own_);
        for (size_t k = 0; args != nullptr && k < args->size(); ++k) {
            paths_.push_back(path_of(*(*args)[k].first));
        }
        // A rand handle is not assigned (LRM 18.4), so reading it is reading state. A
        // structure with handles has values too.
        for (uint32_t k = 0; k < props.size(); ++k) {
            if (Lowerer::has_rand_values(props[k])) {
                prop_index_.emplace(props[k].sym, k);
            }
        }
    }

    // Whether arguments `j` and `k` of std::randomize are one variable.
    bool same_argument(size_t j, size_t k) {
        return paths_[j].steps.size() == paths_[k].steps.size() && lies(paths_[j], paths_[k]) == Lies::Within;
    }

    // Gives the model's variables that stand for random variables of objects named
    // through handles: for each element, the object the handle refers to when the call
    // runs, and the value the element has, which it keeps if the object is not one of the
    // call. Returns what has to be stored if only this model declares such a variable.
    std::vector<Lowerer::RefStore> emit_references() {
        std::vector<Lowerer::RefStore> stores;
        for (size_t m = 0; m < refs_.size(); ++m) {
            const Reference ref = refs_[m];
            for (uint32_t e = 0; e < vars[own_ + m].size(); ++e) {
                if (!vars[own_ + m][e]) {
                    continue;
                }
                const uint32_t               number = vars[own_ + m][e]->index;
                const bool                   shared = ref.prop->lifetime == slang::ast::VariableLifetime::Static;
                const slang::ast::ClassType& cls    = *ref.cls;
                const ir::Ref                type   = l_.lower_class_type(cls);
                const Lowerer::ClassRand     rd     = l_.class_rand_.at(&cls); // a copy, as in build_randomize_body
                const auto prop = std::ranges::find_if(rd.props, [&](const auto& p) { return p.sym == ref.prop; });
                assert(prop != rd.props.end() && "a rand property of the handle's class");
                const ir::SourceLoc l = l_.loc(*ref.read);
                out_.open_region();
                loops_ = ref.at;
                // A null handle ends the region here: no value, an evaluation error.
                const ir::Index held = ref.handle != nullptr ? l_.lower_expr(*ref.handle, out_)
                                                             : l_.implicit_this(out_, l).first;
                const ir::Place body  = out_.handle_deref(held, type, l);
                const Lowerer::RandPlaces places = l_.rand_places(*prop, rd, body, type, out_, l);
                const ir::Place           value  = places.value;
                const ir::Index now =
                  out_.load(l_.rand_element(value, Lowerer::rand_shape(prop->sym->getType()), uint64_t{ e }, out_, l), l);
                if (shared) {
                    const std::array<ir::Operand, 5> args{
                        word(number, l), value, word(e, l), held, word(Lowerer::rand_key(prop->ordinal, true), l)
                    };
                    out_.rand_ctl(ir::RandOp::CrvStatic, args, l);
                } else {
                    const std::array<ir::Operand, 4> args{ word(number, l),
                                                           held,
                                                           word(Lowerer::rand_key(prop->ordinal, false), l),
                                                           word(e, l) };
                    out_.rand_ctl(ir::RandOp::CrvRef, args, l);
                }
                if (prop->cyclic) {
                    const std::array<ir::Operand, 2> cycle{ word(number, l), *places.history };
                    out_.rand_ctl(ir::RandOp::CrvCycle, cycle, l);
                }
                give(number, now, l);
                out_.attempt(out_.close_region(), l);
                loops_.clear();
                stores.push_back({ .variable = number, .cls = &cls, .prop = ref.prop, .element = e });
            }
        }
        return stores;
    }

    // For each random variable that some constraint reads, the variable of the model of
    // each of its elements that one does.
    std::vector<std::vector<std::optional<crv::Variable>>> vars;

    // A new block of the model, without constraints yet. The number of a block is what a
    // call enables it by; the order in which blocks are filled gives their soft constraints
    // their priorities.
    // Whether the call is solved in rounds, which a call with a random argument needs
    // (LRM 18.5.11). Each item of a constraint block then has a block of the model, so
    // that the runtime can say in which round it is on.
    void stage() { staged_ = true; }
    void set_source_block(uint32_t k) { source_ = k; }
    // The source block of model block `block`, which its constraint_mode is of.
    uint32_t source_of(uint32_t block) const { return source_of_[block]; }
    size_t   model_blocks() const { return source_of_.size(); }

    // Whether the block being filled is in force: its functions are called only then.
    void set_gate(ir::Index on) {
        gate_ = out_.binary(hir::Inst::Tag::Ne, on, word(0, ir::SourceLoc{}), ir::SourceLoc{});
    }

    crv::BlockId add_block(std::string_view name) {
        block_names_.push_back(name);
        source_of_.push_back(source_);
        return model_.block();
    }

    void fill(crv::BlockId              block,
              std::string_view          name,
              const slang::ast::Symbol* self,
              const slang::ast::Constraint& body) {
        this_       = self;
        block_      = block;
        block_name_ = name;
        // A block without a body, a `pure` one or an unfinished prototype, is empty
        // (LRM 18.5.1).
        if (!body.bad()) {
            top(body, std::nullopt);
        }
    }

    // A model of one block, an inline one.
    void block(std::string_view name, const slang::ast::Constraint& body) { fill(add_block(name), name, object_, body); }

    // if (v has no x or z bit) put(number, v)
    void give(uint32_t number, ir::Index v, ir::SourceLoc l) {
        const ir::ValueType t    = out_.type_of(v);
        const auto          put_ = [&](ir::Index value) {
            const std::array<ir::Operand, 2> args{ word(number, l),
                                                   out_.convert(value, l_.make_int_type(64, false), false, l) };
            out_.rand_ctl(ir::RandOp::CrvPut, args, l);
        };
        if (!t.four_state) {
            put_(v);
            return;
        }
        const ir::Index unknown = out_.unary(hir::Inst::Tag::IsUnknown, v, l);
        out_.open_region();
        put_(out_.to_two(v, l_.make_int_type(t.width, false), l));
        const ir::ExtraSlice known = out_.close_region();
        out_.open_region();
        const ir::ExtraSlice none = out_.close_region();
        out_.cond(out_.unary(hir::Inst::Tag::Lnot, unknown, l), known, none, l);
    }

    // What the CrvSolve instruction holds.
    ir::CrvModel finish(std::string_view class_name) {
        crv::Finished finished = model_.finish();
        if (!finished.model) {
            l_.internal_error("internal: the model of a class's constraints: " + finished.error);
        }
        ir::CrvModel out{ .model       = std::string(reinterpret_cast<const char*>(finished.model->data()),
                                                     finished.model->size()),
                          .class_name  = std::string(class_name),
                          .variables   = variables_,
                          .blocks      = block_names_,
                          .constraints = constraints_,
                          .slots       = {} };
        // For a class, which of its variables are random variables, for an inline block
        // to link to.
        for (size_t k = 0; object_ == nullptr && args_ == nullptr && k < own_; ++k) {
            const Lowerer::RandProp& p = props_[k];
            for (uint32_t e = 0; e < vars[k].size(); ++e) {
                if (vars[k][e]) {
                    out.slots.push_back({ Lowerer::rand_key(p.ordinal, !p.fields), e, vars[k][e]->index });
                }
            }
        }
        return out;
    }

    std::optional<ir::Index> input(const Expression& e, hir::Builder& b) override {
        if (object_ != nullptr) {
            const auto* named = e.as_if<slang::ast::NamedValueExpression>();
            if (named != nullptr && &named->symbol == object_) {
                return b.load(self_->lv(b, l_.loc(e)), l_.loc(e));
            }
        }
        // A loop variable of an unrolled foreach is a constant, in either builder.
        if (!loops_.empty() && e.type->isIntegral()) {
            if (const slang::ConstantValue value = constant_of(e);
                value.isInteger() && !value.integer().hasUnknown()) {
                return b.constant(l_.svint_to_ref(value.integer(), l_.lower_type(*e.type)), l_.loc(e));
            }
        }
        // A random variable in the arguments of a call has the value an earlier round
        // chose.
        if (substituting_ && &b == &out_) {
            if (const std::optional<Selected> s = selected(e)) {
                return s->count == 1 && fixed_array(*e.type) == nullptr ? chosen(*s, 0, *e.type, e)
                                                                       : out_.load(chosen_place(*s, e), l_.loc(e));
            }
        }
        if (&b != scratch || !e.type->isIntegral()) {
            return std::nullopt;
        }
        if (const auto* call = e.as_if<slang::ast::CallExpression>(); call != nullptr && !call->isSystemCall()) {
            const uint32_t width = e.type->getBitWidth();
            return stand_in(call_input(*call, width), l_.make_int_type(width, e.type->isFourState()), l_.loc(e));
        }
        if (const std::optional<StandIn> what = random_variable(e)) {
            return scratch->load(array_stand_in(*what, *e.type, l_.loc(e)), l_.loc(e));
        }
        // An input is a largest state expression without a connective: the connectives
        // are nodes of the model wherever they stand, since they decide which
        // evaluation errors a constraint hides (LRM 18.5.12).
        if (!reads_random(e) && !holds_connective(e)) {
            const uint32_t width = e.type->getBitWidth();
            if (const slang::ConstantValue value = constant_of(e)) {
                if (value.isInteger() && value.integer().hasUnknown()) {
                    check_width(width, e);
                    return stand_in(error(width), l_.make_int_type(width, e.type->isFourState()), l_.loc(e));
                }
                return std::nullopt;
            }
            return stand_in(new_input(e, width), l_.make_int_type(width, e.type->isFourState()), l_.loc(e));
        }
        if (is_connective(e)) {
            if (const slang::ConstantValue value = constant_of(e); value.isInteger() && !value.integer().hasUnknown()) {
                return std::nullopt;
            }
            const Term t = term(e);
            return stand_in(t, l_.make_int_type(t.width, e.type->isFourState()), l_.loc(e));
        }
        return std::nullopt;
    }

    std::optional<ir::Place> variable_place(const slang::ast::ValueSymbol& vs, hir::Builder& b) override {
        if (&vs == object_) {
            return self_->lv(b, to_source_loc(vs.location));
        }
        const auto it = prop_index_.find(&vs);
        if (&b != scratch || it == prop_index_.end() || (object_ != nullptr && props_[it->second].fields)) {
            return std::nullopt;
        }
        return array_stand_in(StandIn{ .prop = it->second }, vs.getType(), to_source_loc(vs.location));
    }

    std::optional<ir::Place> lvalue(const Expression& e, hir::Builder& b) override {
        // A select of a random variable in an argument selects from its chosen value.
        if (substituting_ && &b == &out_) {
            if (const std::optional<Selected> s = selected(e)) {
                return chosen_place(*s, e);
            }
        }
        if (&b != scratch) {
            return std::nullopt;
        }
        if (const std::optional<StandIn> what = random_variable(e)) {
            return array_stand_in(*what, *e.type, l_.loc(e));
        }
        if (fixed_array(*e.type) != nullptr && !reads_random(e) && !holds_connective(e)) {
            return array_stand_in(StandIn{ .state = &e }, *e.type, l_.loc(e));
        }
        return std::nullopt;
    }

private:
    // The number of elements of a value of type `ty`, an array counting its elements.
    static uint32_t elements(const slang::ast::Type& ty) {
        return static_cast<uint32_t>(Lowerer::rand_shape(ty).count);
    }

    // What a local of the scratch builder stands for: a node, a random variable of the
    // class, or an array that is no random variable.
    struct StandIn {
        std::optional<Term>     term{};
        std::optional<uint32_t> prop{};
        const Expression*       state = nullptr;
        // A random variable named through a handle, which `state` reads: it is the
        // variable only if `same`, that the handle refers to the object, holds.
        std::optional<Term> same{};
    };
    // One step of a select from a stand-in to what is read.
    struct Step {
        ir::Index      instruction;
        hir::Inst::Tag tag;
    };

    template<class Node>
    void refuse_at(const Node& node) {
        if constexpr (std::is_base_of_v<slang::ast::Symbol, Node>) {
            l_.cur_range_ = slang::SourceRange{ node.location, node.location + node.name.size() };
        } else {
            l_.cur_range_ = node.sourceRange;
        }
    }
    template<class Node>
    [[noreturn]] void refuse(const Node& node, std::string why) {
        refuse_at(node);
        l_.unsupported(std::move(why));
    }
    [[noreturn]] void illegal(const Expression& e, std::string why) {
        refuse_at(e);
        l_.illegal(std::move(why));
    }
    template<class Node>
    void check_width(uint32_t width, const Node& node) {
        if (width > 64) {
            refuse(node, "a constraint over a vector wider than 64 bits is not supported");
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

    // The elements of a random variable that `e` names: the variable, or an element or
    // subarray of it at constant indices.
    struct Selected {
        StandIn  what;
        uint32_t first = 0;
        uint32_t count = 1;
    };
    std::optional<Selected> selected(const Expression& e) {
        if (std::optional<StandIn> what = random_variable(e)) {
            return Selected{ .what = std::move(*what), .count = elements(*e.type) };
        }
        const auto* select = e.as_if<slang::ast::ElementSelectExpression>();
        if (select == nullptr || !select->value().type->isUnpackedArray()) {
            return std::nullopt;
        }
        std::optional<Selected> whole = selected(select->value());
        const auto*             array = fixed_array(*select->value().type);
        if (!whole || array == nullptr) {
            return std::nullopt;
        }
        const slang::ConstantValue value = constant_of(select->selector());
        if (!value.isInteger() || value.integer().hasUnknown()) {
            return std::nullopt;
        }
        const int32_t i = value.integer().as<int32_t>().value_or(INT32_MIN);
        if (i < array->range.lower() || i > array->range.upper()) {
            return std::nullopt;
        }
        const Lowerer::RandShape shape = Lowerer::rand_shape(*select->value().type);
        whole->first += static_cast<uint32_t>(shape.groups.front().path.front().elements_before(i));
        whole->count = elements(*e.type);
        return whole;
    }

    // What an earlier round chose for element `element` of `s`, of type `type`.
    ir::Index chosen(const Selected& s, uint32_t element, const slang::ast::Type& type, const Expression& e) {
        const ir::SourceLoc l = l_.loc(e);
        if (!s.what.prop || s.what.same || *s.what.prop >= vars.size() ||
            s.first + element >= vars[*s.what.prop].size() || !vars[*s.what.prop][s.first + element]) {
            refuse(e, "this argument of a function in a constraint is not supported");
        }
        const uint32_t                   number = vars[*s.what.prop][s.first + element]->index;
        const std::array<ir::Operand, 2> args{ session_, word(number, l) };
        const ir::Index value = out_.rand_query(ir::RandOp::CrvValue, args, l_.make_int_type(64, false), l);
        return out_.convert(value, l_.lower_type(type), false, l);
    }

    // A temporary that holds what earlier rounds chose for `s`, which `e` names.
    ir::Place chosen_place(const Selected& s, const Expression& e) {
        const ir::SourceLoc      l     = l_.loc(e);
        const Lowerer::TempCell  cell  = l_.make_temp_cell(l_.lower_type(*e.type), "constraint_argument");
        const Lowerer::RandShape shape = Lowerer::rand_shape(*e.type);
        for (uint32_t k = 0; k < s.count; ++k) {
            const slang::ast::Type& leaf = *shape.group_of(k).leaf;
            out_.assign(l_.rand_element(cell.lv(out_, l), shape, uint64_t{ k }, out_, l), chosen(s, k, leaf, e), l);
        }
        return cell.lv(out_, l);
    }

    // The input that holds what a function of the design returns: its arguments are
    // chosen in rounds before those of the constraint (LRM 18.5.11), and the call is
    // made in the first round that has them, once.
    Term call_input(const slang::ast::CallExpression& call, uint32_t width) {
        const auto [it, fresh] = inputs_.try_emplace(key_of(call, 0));
        if (!fresh) {
            return it->second;
        }
        check(call);
        check_width(width, call);
        const Term          t      = it->second = new_variable(width);
        const uint32_t      number = variables_ - 1;
        const ir::SourceLoc l      = l_.loc(call);
        // TODO: inline constraints and std::randomize, which are not solved in rounds.
        if (!staged_ && std::ranges::any_of(call.arguments(), [&](const Expression* a) { return reads_random(*a); })) {
            refuse(call, "a random variable as a function argument is not supported in these constraints");
        }
        // The variables of the arguments, which the model then has.
        std::vector<uint32_t> arguments;
        if (staged_) {
            const Lowerer::Restore<bool> collecting(collecting_args_, true);
            const size_t                 before = call_args_.size();
            const auto mark = [&](auto& v, const auto& n) {
                if (const std::optional<Selected> s = selected(n)) {
                    for (uint32_t k = 0; k < s->count; ++k) {
                        (void)variable(*s->what.prop, s->first + k, n);
                    }
                } else {
                    v.visitDefault(n);
                }
            };
            auto scan = slang::ast::makeVisitor(
              [&](auto& v, const slang::ast::NamedValueExpression& n) { mark(v, n); },
              [&](auto& v, const slang::ast::MemberAccessExpression& n) { mark(v, n); },
              [&](auto& v, const slang::ast::ElementSelectExpression& n) { mark(v, n); });
            for (const Expression* argument : call.arguments()) {
                argument->visit(scan);
            }
            arguments.assign(call_args_.begin() + static_cast<ptrdiff_t>(before), call_args_.end());
        }
        const auto evaluate = [&] {
            out_.open_region();
            const Lowerer::Restore<bool> substituting(substituting_, !arguments.empty());
            give(number, l_.lower_expr(call, out_), l);
            out_.attempt(out_.close_region(), l);
        };
        gated([&] {
            if (!staged_) {
                evaluate();
                return;
            }
            const ir::Ref                    u64 = l_.make_int_type(64, false);
            ir::Index                        all = out_.constant(l_.module_.pool.put_int(l_.make_int_type(1, false), 1), l);
            for (const uint32_t argument : arguments) {
                const std::array<ir::Operand, 2> args{ session_, word(argument, l) };
                const ir::Index solved = out_.rand_query(ir::RandOp::CrvSolved, args, u64, l);
                all = out_.binary(hir::Inst::Tag::Band, all, out_.binary(hir::Inst::Tag::Ne, solved, word(0, l), l), l);
            }
            when(all, [&] {
                const std::array<ir::Operand, 2> args{ session_, word(number, l) };
                const ir::Index                  make = out_.rand_query(ir::RandOp::CrvCall, args, u64, l);
                when(out_.binary(hir::Inst::Tag::Ne, make, word(0, l), l), evaluate);
            });
        });
        return t;
    }

    // `emit` only if `cond`.
    void when(ir::Index cond, slang::function_ref<void()> emit) {
        const ir::SourceLoc l{};
        out_.open_region();
        emit();
        const ir::ExtraSlice then_region = out_.close_region();
        out_.open_region();
        const ir::ExtraSlice else_region = out_.close_region();
        out_.cond(cond, then_region, else_region, l);
    }

    Term new_input(const Expression& e, uint32_t width) {
        const auto [it, fresh] = inputs_.try_emplace(key_of(e, 0));
        if (!fresh) {
            return it->second;
        }
        check_width(width, e);
        const Term          t      = it->second = new_variable(width);
        const uint32_t      number = variables_ - 1;
        const ir::SourceLoc l      = l_.loc(e);
        const auto evaluate = [&] {
            out_.open_region();
            give(number, l_.lower_expr(e, out_), l);
            out_.attempt(out_.close_region(), l);
        };
        // A function is called only for a constraint that can apply.
        evaluate();
        return t;
    }

    ir::Index word(uint64_t v, ir::SourceLoc l) {
        return out_.constant(l_.module_.pool.put_int(l_.make_int_type(64, false), v), l);
    }

    ir::Index stand_in(Term term, ir::Ref type, ir::SourceLoc l) {
        const auto local = kStandIn + static_cast<uint32_t>(standins_.size());
        standins_.push_back(StandIn{ .term = term });
        return scratch->load(scratch->local(local, type, l), l);
    }

    ir::Place array_stand_in(StandIn what, const slang::ast::Type& ty, ir::SourceLoc l) {
        const auto local = kStandIn + static_cast<uint32_t>(standins_.size());
        standins_.push_back(what);
        return scratch->local(local, l_.lower_type(ty), l);
    }

    // Whether `e` is the object itself.
    bool is_self(const Expression& e) const {
        const auto* named = e.as_if<slang::ast::NamedValueExpression>();
        return named != nullptr && &named->symbol == this_;
    }

    // The random variable that `e` names, if it names a whole one of this object. In an
    // inline block a bare name of the caller's is the object's only if it is static.
    std::optional<uint32_t> property_of(const Expression& e) const {
        if (args_ != nullptr) {
            return std::nullopt;
        }
        if (const auto* named = e.as_if<slang::ast::NamedValueExpression>()) {
            const auto it = prop_index_.find(&named->symbol);
            if (it == prop_index_.end() || (object_ != nullptr && props_[it->second].fields)) {
                return std::nullopt;
            }
            return it->second;
        }
        const auto* member = e.as_if<slang::ast::MemberAccessExpression>();
        if (member == nullptr) {
            return std::nullopt;
        }
        const auto it = prop_index_.find(&member->member);
        // A static variable is one variable through whichever handle it is read.
        if (it == prop_index_.end() ||
            (!is_self(member->value()) && member->member.as<slang::ast::ClassPropertySymbol>().lifetime !=
                                            slang::ast::VariableLifetime::Static)) {
            return std::nullopt;
        }
        return it->second;
    }

    // A read through a handle of a `rand` property, or in an inline block a bare name of
    // the caller's for a property of the class: a random variable if the object is one of
    // the call, which the runtime then links to the object's own.
    struct Reference {
        const Expression*                      read   = nullptr;
        const Expression*                      handle = nullptr; // null: the caller's `this`
        const slang::ast::ClassType*           cls    = nullptr;
        const slang::ast::ClassPropertySymbol* prop   = nullptr;
        std::vector<int32_t>                   loops; // those of `read` (InputKey)
        std::map<const slang::ast::ValueSymbol*, int32_t> at; // all, in the iteration that made it
    };

    // What `e` names, if it is such a read.
    std::optional<Reference> reference_of(const Expression& e) const {
        if (const auto* named = e.as_if<slang::ast::NamedValueExpression>()) {
            const auto it = object_ != nullptr ? prop_index_.find(&named->symbol) : prop_index_.end();
            if (it == prop_index_.end() || !props_[it->second].fields) {
                return std::nullopt;
            }
            const auto& prop = named->symbol.as<slang::ast::ClassPropertySymbol>();
            return Reference{ .read  = &e,
                              .cls   = &prop.getParentScope()->asSymbol().as<slang::ast::ClassType>(),
                              .prop  = &prop,
                              .loops = {} };
        }
        const auto* member = e.as_if<slang::ast::MemberAccessExpression>();
        if (member == nullptr || !member->value().type->isClass() || is_self(member->value())) {
            return std::nullopt;
        }
        const auto* prop = member->member.as_if<slang::ast::ClassPropertySymbol>();
        // A handle is not assigned (LRM 18.4), so reading it is reading state.
        // A property that some call names is random for it (LRM 18.11).
        if (prop == nullptr ||
            (prop->randMode == slang::ast::RandMode::None &&
             (l_.rng_classes_ == nullptr || !l_.rng_classes_->named.contains(prop))) ||
            !Lowerer::rand_shape(prop->getType()).has_values()) {
            return std::nullopt;
        }
        return Reference{ .read   = &e,
                          .handle = &member->value(),
                          .cls    = &member->value().type->getCanonicalType().as<slang::ast::ClassType>(),
                          .prop   = prop,
                          .loops  = {} };
    }

    // The variable for a reference, one for all the reads that are alike.
    std::optional<StandIn> reference(const Expression& e) {
        std::optional<Reference> found = reference_of(e);
        if (!found) {
            return std::nullopt;
        }
        if (found->handle != nullptr && reads_random(*found->handle)) {
            refuse(e, "a handle that a random variable selects is not supported in a constraint");
        }
        found->loops = key_of(e, 0).loops;
        found->at    = loops_;
        size_t m     = 0;
        while (m < refs_.size() && !(refs_[m].read == &e && refs_[m].loops == found->loops)) {
            ++m;
        }
        if (m == refs_.size()) {
            refs_.push_back(std::move(*found));
            vars.emplace_back();
        }
        return StandIn{ .prop = static_cast<uint32_t>(own_ + m) };
    }

    // A variable as a chain of selects names it: the variable, then members and elements.
    struct Path {
        struct Step {
            const slang::ast::Symbol* member = nullptr;
            const Expression*         index  = nullptr;
        };
        const slang::ast::Symbol* root = nullptr; // null if `e` is no such chain
        std::vector<Step>         steps;
    };

    Path path_of(const Expression& e) const {
        if (const auto* named = e.as_if<slang::ast::ValueExpressionBase>()) {
            return { .root = &named->symbol };
        }
        if (const auto* element = e.as_if<slang::ast::ElementSelectExpression>()) {
            Path path = path_of(element->value());
            if (path.root != nullptr) {
                path.steps.push_back({ .index = &element->selector() });
            }
            return path;
        }
        const auto* member = e.as_if<slang::ast::MemberAccessExpression>();
        if (member == nullptr) {
            return {};
        }
        // A static property is one variable however it is named, and `this.x` is `x`.
        const auto* prop = member->member.as_if<slang::ast::ClassPropertySymbol>();
        if (prop != nullptr && (prop->lifetime == slang::ast::VariableLifetime::Static || is_self(member->value()))) {
            return { .root = prop };
        }
        Path path = path_of(member->value());
        if (path.root != nullptr) {
            path.steps.push_back({ .member = &member->member });
        }
        return path;
    }

    // How what `read` names lies to the argument at `arg` of std::randomize.
    enum class Lies : uint8_t {
        Apart,
        Around,   // it holds the argument and more
        Within,   // it is the argument or a part of it
        MayWithin // the same if the indices have the values that the argument's had
    };
    Lies lies(const Path& read, const Path& arg) {
        if (read.root == nullptr || read.root != arg.root) {
            return Lies::Apart;
        }
        bool sure = true;
        for (size_t k = 0; k < std::min(read.steps.size(), arg.steps.size()); ++k) {
            const Path::Step& a = read.steps[k];
            const Path::Step& b = arg.steps[k];
            if (a.member != b.member) {
                return Lies::Apart;
            }
            if (a.index == nullptr) {
                continue;
            }
            const slang::ConstantValue x = fold(*a.index);
            const slang::ConstantValue y = fold(*b.index);
            if (x.isInteger() && y.isInteger()) {
                if (x.integer().as<int64_t>() != y.integer().as<int64_t>()) {
                    return Lies::Apart;
                }
                continue;
            }
            sure = false;
        }
        if (read.steps.size() < arg.steps.size()) {
            return Lies::Around;
        }
        return sure ? Lies::Within : Lies::MayWithin;
    }

    // The argument of std::randomize that `e` is, if it is one.
    std::optional<StandIn> argument(const Expression& e) {
        const Path path = path_of(e);
        if (path.root == nullptr) {
            return std::nullopt;
        }
        std::optional<uint32_t> maybe;
        for (uint32_t k = 0; k < paths_.size(); ++k) {
            if (path.steps.size() != paths_[k].steps.size()) {
                continue;
            }
            switch (lies(path, paths_[k])) {
                case Lies::Within:
                    return StandIn{ .prop = k };
                case Lies::MayWithin:
                    if (maybe && !same_argument(*maybe, k)) {
                        refuse(e, "an index that can reach more than one argument is not supported in a constraint");
                    }
                    maybe = k;
                    break;
                default:
                    break;
            }
        }
        if (!maybe) {
            return std::nullopt;
        }
        return StandIn{ .prop = *maybe, .state = &e, .same = same_address(e, *maybe) };
    }

    // The input that says whether `e` names the place of argument `k`.
    Term same_address(const Expression& e, uint32_t k) {
        for (const Path::Step& step : path_of(e).steps) {
            if (step.index != nullptr && reads_random(*step.index)) {
                refuse(e, "a random index into an array with an argument for an element is not supported");
            }
        }
        const Term          t      = new_variable(1);
        const uint32_t      number = variables_ - 1;
        const ir::SourceLoc l      = l_.loc(e);
        out_.open_region();
        const std::array<ir::Operand, 2> places{ l_.lower_lvalue(e, out_, Access::Read),
                                                 std::get<ir::Place>((*args_)[k].second.storage) };
        const ir::Index same = out_.rand_query(ir::RandOp::SameAddress, places, l_.make_int_type(64, false), l);
        give(number, out_.binary(hir::Inst::Tag::Ne, same, word(0, l), l), l);
        out_.attempt(out_.close_region(), l);
        return t;
    }

    // Whether `e`, a chain of selects, reads an argument of std::randomize.
    bool reads_argument(const Expression& e, const Path& path) {
        bool found = false;
        for (const Path& arg : paths_) {
            const Lies how = lies(path, arg);
            if (how == Lies::Around) {
                refuse(e, "a constraint that reads more than the argument, which is a part of it, is not supported");
            }
            found |= how != Lies::Apart;
        }
        for (const Path::Step& step : path.steps) {
            found |= step.index != nullptr && reads_random(*step.index);
        }
        return found;
    }

    const slang::ast::Type& type_of_variable(uint32_t prop) const {
        if (prop >= own_) {
            return refs_[prop - own_].prop->getType();
        }
        return args_ != nullptr ? *(*args_)[prop].first->type : props_[prop].sym->getType();
    }
    bool is_cyclic(uint32_t prop) const {
        if (prop >= own_) {
            return refs_[prop - own_].prop->randMode == slang::ast::RandMode::RandC;
        }
        return args_ == nullptr && props_[prop].cyclic;
    }

    // The random variable that `e` names, if it names a whole one.
    std::optional<StandIn> random_variable(const Expression& e) {
        if (args_ != nullptr) {
            if (std::optional<StandIn> found = argument(e)) {
                return found;
            }
            return reference(e);
        }
        if (const std::optional<uint32_t> prop = property_of(e)) {
            return StandIn{ .prop = *prop };
        }
        return reference(e);
    }

    // Whether `e` reads a random variable of the object.
    bool reads_random(const Expression& e) {
        bool found = false;
        if (args_ != nullptr) {
            const auto chain = [&](auto& v, const auto& n) {
                // A reference can be below the selects of the chain.
                for (const Expression* at = &n; at != nullptr;) {
                    found |= !through_state_member(*at) && reference_of(*at).has_value();
                    const auto* element = at->template as_if<slang::ast::ElementSelectExpression>();
                    const auto* member  = at->template as_if<slang::ast::MemberAccessExpression>();
                    at = element != nullptr ? &element->value() : member != nullptr ? &member->value() : nullptr;
                }
                if (const Path path = path_of(n); path.root != nullptr) {
                    found |= reads_argument(n, path);
                    return;
                }
                v.visitDefault(n);
            };
            auto scan = slang::ast::makeVisitor(
              [&](auto& v, const slang::ast::NamedValueExpression& n) { chain(v, n); },
              [&](auto& v, const slang::ast::HierarchicalValueExpression& n) { chain(v, n); },
              [&](auto& v, const slang::ast::ElementSelectExpression& n) { chain(v, n); },
              [&](auto& v, const slang::ast::MemberAccessExpression& n) { chain(v, n); });
            e.visit(scan);
            return found;
        }
        auto scan = slang::ast::makeVisitor(
          [&](auto&, const slang::ast::NamedValueExpression& n) {
              found |= property_of(n).has_value() || reference_of(n).has_value();
          },
          [&](auto& v, const slang::ast::MemberAccessExpression& m) {
              if (through_state_member(m)) {
                  // Only the indices on the way can read a random variable.
                  for (const Expression* at = &m; at != nullptr;) {
                      if (const auto* element = at->template as_if<slang::ast::ElementSelectExpression>()) {
                          element->selector().visit(v);
                          at = &element->value();
                      } else if (const auto* member = at->template as_if<slang::ast::MemberAccessExpression>()) {
                          at = &member->value();
                      } else {
                          at = nullptr;
                      }
                  }
                  return;
              }
              found |= property_of(m).has_value() || reference_of(m).has_value();
              v.visitDefault(m);
          });
        e.visit(scan);
        return found;
    }

    // Whether the chain of selects `e` passes a member of a structure that is not rand,
    // which makes what it names state (LRM 18.4).
    static bool through_state_member(const Expression& e) {
        if (const auto* element = e.as_if<slang::ast::ElementSelectExpression>()) {
            return through_state_member(element->value());
        }
        const auto* member = e.as_if<slang::ast::MemberAccessExpression>();
        if (member == nullptr) {
            return false;
        }
        const auto* field = member->member.as_if<slang::ast::FieldSymbol>();
        return (field != nullptr && field->randMode == slang::ast::RandMode::None &&
                member->value().type->getCanonicalType().isUnpackedStruct()) ||
               through_state_member(member->value());
    }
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
        return selects ? slang::ConstantValue() : fold(e);
    }
    // A node that no call gives a value: an evaluation error.
    Term error(uint32_t width) { return new_variable(width); }

    slang::ConstantValue fold(const Expression& e) {
        const slang::ast::ASTContext context(*l_.scope_, slang::ast::LookupLocation::max);
        if (loops_.empty()) {
            return l_.fold_const(e, Lowerer::Fold::Runtime, context);
        }
        slang::ast::EvalContext eval(context);
        eval.pushEmptyFrame();
        for (const auto& [symbol, value] : loops_) {
            eval.createLocal(symbol, slang::SVInt(32, static_cast<uint64_t>(static_cast<uint32_t>(value)), true));
        }
        return e.eval(eval);
    }

    // Refuse what a constraint may not or cannot yet hold.
    void check(const Expression& e) {
        const auto wildcard = [&](const Expression& member) {
            const slang::ConstantValue value = fold(member);
            if (value.isInteger() && value.integer().hasUnknown()) {
                illegal(member,
                        "a constraint may not hold x or z bits, so not as wildcards either (LRM 18.3); write the "
                        "mask form, such as (x & 4'b1010) == 4'b1000");
            }
        };
        auto scan = slang::ast::makeVisitor(
          [&](auto&, const slang::ast::IntegerLiteral& n) {
              if (n.getValue().hasUnknown()) {
                  illegal(n, "a constraint may not hold x or z values (LRM 18.3)");
              }
          },
          [&](auto&, const slang::ast::UnbasedUnsizedIntegerLiteral& n) {
              if (n.getValue().hasUnknown()) {
                  illegal(n, "a constraint may not hold x or z values (LRM 18.3)");
              }
          },
          [&](auto& v, const slang::ast::BinaryExpression& n) {
              using slang::ast::BinaryOperator;
              if (n.op == BinaryOperator::CaseEquality || n.op == BinaryOperator::CaseInequality ||
                  n.op == BinaryOperator::WildcardEquality || n.op == BinaryOperator::WildcardInequality) {
                  illegal(n,
                          "4-state operators are illegal in a constraint (LRM 18.3); write the mask form, such "
                          "as (x & 4'b1010) == 4'b1000");
              }
              v.visitDefault(n);
          },
          [&](auto& v, const slang::ast::UnaryExpression& n) {
              using slang::ast::UnaryOperator;
              if (n.op == UnaryOperator::Preincrement || n.op == UnaryOperator::Postincrement ||
                  n.op == UnaryOperator::Predecrement || n.op == UnaryOperator::Postdecrement) {
                  illegal(n, "an operator with a side effect is illegal in a constraint (LRM 18.5)");
              }
              v.visitDefault(n);
          },
          [&](auto&, const slang::ast::AssignmentExpression& n) {
              illegal(n, "an assignment is illegal in a constraint (LRM 18.5)");
          },
          [&](auto& v, const slang::ast::InsideExpression& n) {
              for (const Expression* member : n.rangeList()) {
                  wildcard(*member);
                  if (member->type->getCanonicalType().isUnpackedArray() && !fixed_array(*member->type) &&
                      reads_random(n.left())) {
                      refuse(*member,
                             "a queue, dynamic array or associative array in an inside set is not supported "
                             "in a constraint");
                  }
              }
              v.visitDefault(n);
          },
          [&](auto&, const slang::ast::DistExpression& n) {
              illegal(n, "dist is not part of another expression (LRM 18.5)");
          },
          [&](auto& v, const slang::ast::CallExpression& n) {
              const std::string_view name = n.getSubroutineName();
              const bool bits  = (Lowerer::is_pure_bitvec_sysfn(name) && name != "$isunknown") || name == "$signed" ||
                                name == "$unsigned";
              const bool query = name == "$isunknown" || name == "$clog2" || name == "$bits" || name == "$size" ||
                                 name == "$left" || name == "$right" || name == "$low" || name == "$high" ||
                                 name == "$dimensions" || name == "size" || name == "num" || name == "exists" ||
                                 name == "len";
              if (n.isSystemCall() && (bits || (query && !reads_random(n)))) {
                  v.visitDefault(n);
                  return;
              }
              if (n.isSystemCall() &&
                  (name == "sum" || name == "product" || name == "and" || name == "or" || name == "xor")) {
                  refuse(n, "an array reduction in a constraint is not supported");
              }
              if (query) {
                  refuse(n, std::string(name) + " of a random variable in a constraint is not supported");
              }
              if (n.isSystemCall()) {
                  refuse(n, "a function call in a constraint is not supported");
              }
              // The result is an input of the model (LRM 18.5.11).
              l_.check_constraint_function(n);
              v.visitDefault(n);
          });
        e.visit(scan);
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
          });
        e.visit(scan);
        return found;
    }

    static bool is_connective(const Expression& e) {
        using slang::ast::BinaryOperator;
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
            refuse(e, "a constraint over a value that is not integral is not supported");
        }
        const uint32_t width = e.type->getBitWidth();
        check_width(width, e);
        if (const slang::ConstantValue value = constant_of(e); value.isInteger()) {
            return value.integer().hasUnknown() ? error(width) : constant(width, *value.integer().getRawPtr());
        }
        if (const auto* c = e.as_if<slang::ast::ConditionalExpression>()) {
            if (c->conditions.size() != 1 || c->conditions[0].pattern != nullptr) {
                refuse(e, "a pattern in a constraint is not supported");
            }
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

    // The node of one instruction of the scratch builder.
    Term translate(ir::Index i, const Expression& at) {
        current_                      = &at;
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
            case T::Add:
            case T::Sub: {
                const Term x = sub(payload.binary.l);
                const Term y = sub(payload.binary.r);
                if (x.known && y.known) {
                    return constant(width, tag == T::Add ? *x.known + *y.known : *x.known - *y.known);
                }
                return node(tag == T::Add ? model_.add(x.expr, y.expr) : model_.subtract(x.expr, y.expr));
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
            case T::Pow: {
                const auto info = scratch->extra_data<ir::PowInfo>(payload.op_extra.extra);
                const Term base = sub(payload.op_extra.op);
                const Term exp  = sub(info.exp);
                return power(base, exp, info.base_signed != 0, info.exp_signed != 0);
            }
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
            // A member of an `inside` set has no x or z bits here, so ==? is ==.
            case T::Eq:
            case T::WildEq:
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
            case T::InsideSet: {
                const auto info  = scratch->extra_data<ir::InsideSetInfo>(payload.op_extra.extra);
                const Term value = sub(payload.op_extra.op);
                return node(inside(value, info));
            }
            case T::FtoITrunc:
                return tolerance(payload.op_type.op, width, at);
            case T::ZExt:
            case T::SExt:
            case T::Trunc:
            case T::ToTwo:
            case T::ToFour: {
                return resize(sub(payload.op_type.op), width, tag == T::SExt);
            }
            default:
                break;
        }
        refuse(at, "this expression is not supported in a constraint");
    }

    // `value inside {...}`. The members that are constants make one `inside` of the
    // model, which the solver can draw from.
    crv::Expr inside(const Term& value, const ir::InsideSetInfo& info) {
        const bool signed_order = info.ranges_signed != 0;
        const auto number       = [&](uint64_t bits) {
            const bool negative = value.width < 64 && ((bits >> (value.width - 1)) & 1) != 0;
            return static_cast<int64_t>(negative ? bits | ~mask(value.width) : bits);
        };
        std::vector<crv::Range>       ranges;
        std::vector<crv::SignedRange> signed_ranges;
        std::optional<crv::Expr>      others;
        const auto                    constant_member = [&](uint64_t low, uint64_t high) {
            if (signed_order) {
                signed_ranges.push_back({ number(low), number(high) });
            } else {
                ranges.push_back({ low, high });
            }
        };
        const auto other      = [&](crv::Expr test) { others = others ? model_.logical_or(*others, test) : test; };
        const auto less_equal = [&](crv::Expr a, crv::Expr b) {
            return signed_order ? model_.less_equal_signed(a, b) : model_.less_equal(a, b);
        };
        const auto read = [&](ir::Index i) { return translate(i, *current_); };
        for (const ir::Index member : scratch->run(info.values)) {
            const Term x = read(member);
            if (x.known) {
                constant_member(*x.known, *x.known);
            } else {
                other(model_.equal(value.expr, x.expr));
            }
        }
        const std::span<const ir::Index> bounds = scratch->run(info.ranges);
        for (size_t k = 0; k + 1 < bounds.size(); k += 2) {
            const Term low  = read(bounds[k]);
            const Term high = read(bounds[k + 1]);
            if (low.known && high.known) {
                constant_member(*low.known, *high.known);
            } else {
                other(model_.logical_and(less_equal(low.expr, value.expr), less_equal(value.expr, high.expr)));
            }
        }
        if (!ranges.empty()) {
            other(model_.inside(value.expr, ranges));
        }
        if (!signed_ranges.empty()) {
            other(model_.inside_signed(value.expr, signed_ranges));
        }
        return others ? *others : model_.constant(1, 0);
    }

    // The one real computation of an integral constraint: the tolerance of `[a +%- b]`,
    // the product a * b divided by 100.0 and truncated (LRM 11.4.13), which is a
    // division of integers.
    Term tolerance(ir::Index quotient, uint32_t width, const Expression& at) {
        using T = hir::Inst::Tag;
        if (scratch->tag(quotient) == T::FDiv) {
            const ir::Index product = scratch->payload(quotient).binary.l;
            const T         how     = scratch->tag(product);
            if (how == T::SItoF || how == T::UItoF) {
                const Term      x       = translate(scratch->payload(product).op_type.op, at);
                const crv::Expr hundred = model_.constant(x.width, 100);
                Term            q{ how == T::SItoF ? model_.divide_signed(x.expr, hundred)
                                                   : model_.divide_unsigned(x.expr, hundred),
                                   x.width };
                if (x.known) {
                    const bool    negative = how == T::SItoF && ((*x.known >> (x.width - 1)) & 1) != 0;
                    const int64_t n        = static_cast<int64_t>(negative ? *x.known | ~mask(x.width) : *x.known);
                    q = constant(x.width, how == T::SItoF ? static_cast<uint64_t>(n / 100) : *x.known / 100);
                }
                return resize(q, width, how == T::SItoF);
            }
        }
        refuse(at, "a real value in a constraint is not supported");
    }

    // `base ** exponent` (Table 11-4), by squaring over the bits of the exponent.
    Term power(const Term& base, const Term& exp, bool base_signed, bool exp_signed) {
        const uint32_t w      = base.width;
        crv::Expr      result = model_.constant(w, 1);
        crv::Expr      square = base.expr;
        // A constant exponent that is not negative has only its set bits to multiply.
        if (exp.known && !(exp_signed && ((*exp.known >> (exp.width - 1)) & 1) != 0)) {
            for (uint64_t rest = *exp.known; rest != 0; rest >>= 1) {
                if ((rest & 1) != 0) {
                    result = model_.multiply(result, square);
                }
                if (rest > 1) {
                    square = model_.multiply(square, square);
                }
            }
            return { result, w };
        }
        const auto     bit    = [&](uint32_t k) {
            const crv::Expr shifted = model_.shift_right(exp.expr, model_.constant(exp.width, k));
            return exp.width == 1 ? shifted : model_.truncate(shifted, 1);
        };
        for (uint32_t k = 0; k < exp.width; ++k) {
            result = model_.select(bit(k), model_.multiply(result, square), result);
            square = model_.multiply(square, square);
        }
        if (exp_signed) {
            const crv::Expr one     = model_.constant(w, 1);
            const crv::Expr zero    = model_.constant(w, 0);
            const crv::Expr minus   = model_.constant(w, mask(w));
            const crv::Expr is_zero = model_.equal(base.expr, zero);
            crv::Expr       of_one =
              base_signed ? model_.select(model_.equal(base.expr, minus), model_.select(bit(0), minus, one), zero)
                          : zero;
            of_one = model_.select(model_.equal(base.expr, one), one, of_one);
            // A negative power of 0 is x (LRM 11.4.3), an evaluation error.
            const crv::Expr negative = model_.select(is_zero, undefined(model_.logical_not(is_zero), w), of_one);
            result                   = model_.select(bit(exp.width - 1), negative, result);
        }
        return { result, w };
    }

    // A value of `width` bits that is defined only where `defined` is 1.
    crv::Expr undefined(crv::Expr defined, uint32_t width) {
        static constexpr uint64_t zero[] = { 0 };
        return model_.table(model_.logical_not(defined), width, zero);
    }

    // What `place` of the scratch builder holds: the stand-in it starts from and the
    // selects that follow.
    Term load(ir::Index place, const Expression& at) {
        using T = hir::Inst::Tag;
        std::vector<Step> steps;
        while (scratch->tag(place) != T::Local) {
            const T tag = scratch->tag(place);
            if (tag != T::ElemSelect && tag != T::MemberSelect && tag != T::PartSelect && tag != T::DynPartSelect &&
                tag != T::BitSelect) {
                refuse(at, "this expression is not supported in a constraint");
            }
            steps.push_back({ place, tag });
            place = tag == T::BitSelect ? scratch->payload(place).binary.l : scratch->payload(place).op_extra.op;
        }
        std::ranges::reverse(steps);
        const uint32_t local = scratch->payload(place).local.index;
        if (local < kStandIn) {
            refuse(at, "this expression is not supported in a constraint");
        }
        // A copy: translating an index makes further stand-ins.
        const StandIn what = standins_[local - kStandIn];
        size_t        next = 0;
        Term          value{};
        if (what.term) {
            value = *what.term;
        } else {
            const slang::ast::Type& ty = what.prop ? type_of_variable(*what.prop) : *what.state->type;
            std::vector<Chosen> path;
            value = element(what, ty, path, steps, next, at);
        }
        for (; next < steps.size(); ++next) {
            value = packed_select(value, steps[next], at);
        }
        return value;
    }

    // A step into an array or a structure that a read takes.
    struct Chosen {
        const slang::ast::Type*        type   = nullptr; // of the array or structure
        const slang::ast::FieldSymbol* member = nullptr; // or an element:
        int32_t                        index  = 0;
    };

    // The element of an array or structure that the selects from `steps[next]` on reach,
    // `path` leading to the part of it that has type `ty`. An index that no element has
    // is an evaluation error (LRM 18.5.12).
    Term element(const StandIn&           what,
                 const slang::ast::Type&  ty,
                 std::vector<Chosen>&     path,
                 const std::vector<Step>& steps,
                 size_t&                  next,
                 const Expression&        at) {
        const slang::ast::Type& ct = ty.getCanonicalType();
        if (const auto* st = ct.as_if<slang::ast::UnpackedStructType>()) {
            if (next >= steps.size() || steps[next].tag != hir::Inst::Tag::MemberSelect) {
                refuse(at, "a structure as a value in a constraint is not supported");
            }
            const auto info =
              scratch->extra_data<ir::MemberSelect>(scratch->payload(steps[next].instruction).op_extra.extra);
            const slang::ast::FieldSymbol* field = nullptr;
            for (const slang::ast::FieldSymbol& f : st->membersOfType<slang::ast::FieldSymbol>()) {
                if (f.fieldIndex == info.field_index) {
                    field = &f;
                }
            }
            assert(field != nullptr && "a member of the structure");
            ++next;
            path.push_back({ .type = &ct, .member = field });
            const Term value = element(what, field->getType(), path, steps, next, at);
            path.pop_back();
            return value;
        }
        const auto* array = fixed_array(ct);
        if (array == nullptr) {
            return leaf(what, ct, path, at);
        }
        if (next >= steps.size() || steps[next].tag != hir::Inst::Tag::ElemSelect) {
            refuse(at, "an array as a value in a constraint is not supported");
        }
        const auto info = scratch->extra_data<ir::ElemSelect>(scratch->payload(steps[next].instruction).op_extra.extra);
        const Term index        = translate(info.index, at);
        const size_t rest       = ++next;
        const auto   at_coord   = [&](int32_t coord) {
            next = rest;
            path.push_back({ .type = &ct, .index = coord });
            const Term value = element(what, array->elementType, path, steps, next, at);
            path.pop_back();
            return value;
        };
        if (index.known) {
            const int64_t coord = static_cast<int64_t>(index.width >= 32 ? static_cast<int32_t>(*index.known)
                                                                         : static_cast<int64_t>(*index.known));
            if (coord >= array->range.lower() && coord <= array->range.upper()) {
                return at_coord(static_cast<int32_t>(coord));
            }
            // A variable that no call gives a value: an error whatever the random
            // variables are.
            const Term absent = at_coord(array->range.lower());
            return new_variable(absent.width);
        }
        crv::Expr           in = model_.constant(1, 0);
        std::optional<Term> chain;
        for (int32_t coord = array->range.lower(); coord <= array->range.upper(); ++coord) {
            const uint64_t bits = static_cast<uint64_t>(static_cast<int64_t>(coord));
            if (index.width < 32 && bits > mask(index.width)) {
                continue;
            }
            const Term      one    = at_coord(coord);
            const crv::Expr is_it  = model_.equal(index.expr, model_.constant(index.width, bits & mask(index.width)));
            in                     = model_.logical_or(in, is_it);
            const crv::Expr before = chain ? chain->expr : one.expr;
            chain                  = Term{ model_.select(is_it, one.expr, before), one.width };
        }
        if (!chain) {
            refuse(at, "an index that reaches no element is not supported in a constraint");
        }
        return { model_.select(in, chain->expr, undefined(in, chain->width)), chain->width };
    }

    // The number of the element of a variable of type `ty` that `path` leads to.
    uint32_t ordinal_of(const slang::ast::Type& ty, const std::vector<Chosen>& path, const Expression& at) {
        const Lowerer::RandShape shape = Lowerer::rand_shape(ty);
        for (const Lowerer::RandShape::Group& group : shape.groups) {
            if (group.path.size() != path.size()) {
                continue;
            }
            uint64_t number = group.base;
            bool     same   = true;
            for (size_t d = 0; same && d < path.size(); ++d) {
                const Lowerer::RandShape::Step& step = group.path[d];
                same = step.member == path[d].member;
                if (same && step.member == nullptr) {
                    number += step.elements_before(path[d].index);
                }
            }
            if (same) {
                return static_cast<uint32_t>(number);
            }
        }
        refuse(at, "a random index into a structure with members that are not rand is not supported");
    }

    Term leaf(const StandIn& what, const slang::ast::Type& ty, const std::vector<Chosen>& path, const Expression& at) {
        if (!ty.isIntegral()) {
            refuse(at, "a constraint over a value that is not integral is not supported");
        }
        const uint32_t width = ty.getBitWidth();
        check_width(width, at);
        if (!what.prop) {
            return state_element(what, path, width);
        }
        const Term own = variable(*what.prop, ordinal_of(type_of_variable(*what.prop), path, at), at);
        if (!what.same) {
            return own;
        }
        const Term other = state_element(what, path, width);
        return { model_.select(what.same->expr, own.expr, other.expr), width };
    }

    // What an input is the value of: an expression, as far as the loop variables in it
    // tell the iterations of a `foreach` apart.
    struct InputKey {
        const Expression*    expr    = nullptr;
        uint32_t             element = 0;
        std::vector<int32_t> loops;

        auto operator<=>(const InputKey&) const = default;
    };
    InputKey key_of(const Expression& e, uint32_t element) const {
        InputKey key{ .expr = &e, .element = element, .loops = {} };
        if (!loops_.empty()) {
            auto scan = slang::ast::makeVisitor([&](auto&, const slang::ast::NamedValueExpression& n) {
                if (const auto it = loops_.find(&n.symbol); it != loops_.end()) {
                    key.loops.push_back(it->second);
                }
            });
            e.visit(scan);
        }
        return key;
    }

    // The input that holds the element `path` leads to of the value that `what.state`
    // reads.
    Term state_element(const StandIn& what, const std::vector<Chosen>& path, uint32_t width) {
        std::vector<int64_t> members;
        members.reserve(path.size());
        for (const Chosen& step : path) {
            members.push_back(step.member != nullptr ? int64_t{ step.member->fieldIndex } : int64_t{ step.index });
        }
        const auto [it, fresh] = state_elements_.try_emplace({ key_of(*what.state, 0), std::move(members) });
        if (fresh) {
            const ir::SourceLoc l = l_.loc(*what.state);
            it->second            = new_variable(width);
            const uint32_t number = variables_ - 1;
            out_.open_region();
            ir::Place at = l_.lower_lvalue(*what.state, out_, Access::Read);
            for (const Chosen& c : path) {
                at = c.member != nullptr
                       ? out_.member_select(at, c.member->fieldIndex, l_.lower_type(*c.type), l)
                       : out_.elem_select(
                           at,
                           out_.constant(l_.module_.pool.put_int(l_.make_int_type(32, false),
                                                                 static_cast<uint64_t>(int64_t{ c.index })),
                                         l),
                           l_.lower_type(*c.type),
                           l);
            }
            give(number, out_.load(at, l), l);
            out_.attempt(out_.close_region(), l);
        }
        return it->second;
    }

    // The variable of the model of element `ordinal` of the random variable `prop`.
    Term variable(uint32_t prop, uint32_t ordinal, const Expression& at) {
        const slang::ast::Type* ty = Lowerer::rand_shape(type_of_variable(prop)).group_of(ordinal).leaf;
        if (!ty->isIntegral()) {
            refuse(at, "a constraint on a random variable of this type is not supported");
        }
        const uint32_t width = ty->getBitWidth();
        check_width(width, at);
        if (vars[prop].empty()) {
            vars[prop].resize(elements(type_of_variable(prop)));
        }
        std::optional<crv::Variable>& var = vars[prop][ordinal];
        if (!var) {
            if (const auto* et = ty->as_if<slang::ast::EnumType>()) {
                std::vector<crv::Range> values;
                for (const slang::SVInt& v : l_.rand_enum_values(*et)) {
                    const uint64_t bits = *v.getRawPtr() & mask(width);
                    values.push_back({ bits, bits });
                }
                var = model_.variable_in(width, values);
            } else {
                var = model_.variable(width);
            }
            ++variables_;
        }
        (collecting_args_ ? call_args_ : reads_).push_back(var->index);
        return { var->expr, width };
    }

    // A select of bits of a packed value.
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
            offset          = translate(info.offset, at);
        } else if (step.tag == T::BitSelect) {
            offset = translate(payload.binary.r, at);
        } else {
            refuse(at, "this expression is not supported in a constraint");
        }
        if (width > value.width) {
            refuse(at, "a select wider than its value is not supported in a constraint");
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

    // The condition under which a constraint of a block is there, if any: what the `->`,
    // `if` and `else` around it ask.
    using Guard = std::optional<crv::Expr>;

    // `guard` and `when` as one condition. An evaluation error in `when` does not count
    // where `guard` is false (LRM 18.5.12).
    Guard under(const Guard& guard, crv::Expr when) {
        return guard ? model_.select(*guard, when, model_.constant(1, 0)) : when;
    }

    // Whether `e` calls a function of the design.
    static bool calls_function(const Expression& e) {
        bool found = false;
        auto scan  = slang::ast::makeVisitor([&](auto& v, const slang::ast::CallExpression& n) {
            found |= !n.isSystemCall();
            v.visitDefault(n);
        });
        e.visit(scan);
        return found;
    }

    // Whether the functions that `predicate` guards are called, which they are unless a
    // predicate without random variables says that the constraints under it do not
    // apply (LRM 18.5.11): the gate narrowed to when `predicate` is `holds`.
    std::optional<ir::Index> narrowed(const Expression& predicate, bool holds, std::optional<ir::Index>& value) {
        if (reads_random(predicate)) {
            return gate_;
        }
        const ir::SourceLoc l = l_.loc(predicate);
        if (!value) {
            // 1 if it holds, 2 if not, 0 if it has no value.
            const ir::Ref           u64  = l_.make_int_type(64, false);
            const Lowerer::TempCell cell = l_.make_temp_cell(u64, "constraint_guard");
            out_.assign(cell.lv(out_, l), word(0, l), l);
            const auto evaluate = [&] {
                ir::Index           v     = l_.lower_expr(predicate, out_);
                const ir::ValueType type  = out_.type_of(v);
                const ir::Ref       plain = l_.make_int_type(type.width, false);
                if (type.four_state) {
                    v = out_.to_two(v, plain, l); // an x or z bit is an error either way
                }
                const ir::Index set =
                  out_.binary(hir::Inst::Tag::Ne, v, out_.constant(l_.module_.pool.put_int(plain, 0), l), l);
                out_.assign(cell.lv(out_, l), out_.select(set, word(1, l), word(2, l), l), l);
            };
            gated([&] {
                out_.open_region();
                evaluate();
                out_.attempt(out_.close_region(), l);
            });
            value = out_.load(cell.lv(out_, l), l);
        }
        return out_.binary(hir::Inst::Tag::Eq, *value, word(holds ? 1 : 2, l), l);
    }

    // `emit` only when the gate is open.
    void gated(slang::function_ref<void()> emit) {
        if (!gate_) {
            emit();
            return;
        }
        const ir::SourceLoc l{};
        out_.open_region();
        emit();
        const ir::ExtraSlice then_region = out_.close_region();
        out_.open_region();
        const ir::ExtraSlice else_region = out_.close_region();
        out_.cond(*gate_, then_region, else_region, l);
    }

    // Whether `e` names a `randc` variable, whichever object's and active or not.
    static bool names_cyclic(const Expression& e) {
        bool       found  = false;
        const auto cyclic = [&](const slang::ast::Symbol& s) {
            const auto* prop = s.as_if<slang::ast::ClassPropertySymbol>();
            found |= prop != nullptr && prop->randMode == slang::ast::RandMode::RandC;
        };
        auto scan = slang::ast::makeVisitor(
          [&](auto&, const slang::ast::NamedValueExpression& n) { cyclic(n.symbol); },
          [&](auto& v, const slang::ast::MemberAccessExpression& m) {
              cyclic(m.member);
              v.visitDefault(m);
          });
        e.visit(scan);
        return found;
    }

    static bool holds_calls(const slang::ast::Constraint& c) {
        bool found = false;
        auto scan  = slang::ast::makeVisitor([&](auto& v, const slang::ast::CallExpression& n) {
            found |= !n.isSystemCall();
            v.visitDefault(n);
        });
        c.visit(scan);
        return found;
    }

    // Whether `c` holds a constraint that is one of the model's by itself, under its
    // condition, so that it cannot be part of an expression. One that names a `randc`
    // variable is, because which variables a constraint reads says when it is solved
    // (LRM 18.4.2).
    static bool splits(const slang::ast::Constraint& c) {
        using slang::ast::ConstraintKind;
        switch (c.kind) {
            case ConstraintKind::List:
                return std::ranges::any_of(c.as<slang::ast::ConstraintList>().list,
                                           [](const slang::ast::Constraint* item) { return splits(*item); });
            case ConstraintKind::Expression: {
                const auto& item = c.as<slang::ast::ExpressionConstraint>();
                return item.isSoft || item.expr.kind == ExpressionKind::Dist || names_cyclic(item.expr) ||
                       calls_function(item.expr);
            }
            case ConstraintKind::Implication:
                return splits(c.as<slang::ast::ImplicationConstraint>().body);
            case ConstraintKind::Conditional: {
                const auto& item = c.as<slang::ast::ConditionalConstraint>();
                return splits(item.ifBody) || (item.elseBody != nullptr && splits(*item.elseBody));
            }
            case ConstraintKind::Foreach:
                return splits(c.as<slang::ast::ForeachConstraint>().body);
            case ConstraintKind::DisableSoft:
            case ConstraintKind::SolveBefore:
                return true;
            default:
                return false;
        }
    }

    void begin_item() {
        reads_.clear();
        call_args_.clear();
        if (staged_) {
            block_ = add_block(block_name_);
        }
    }

    // Say which variables the constraint of the item reads and which of them have to be
    // chosen before which, if the constraint can apply.
    void end_item(const slang::ast::Constraint& c) {
        if (!staged_) {
            return;
        }
        const ir::SourceLoc l       = to_source_loc(range_of(c).start());
        const uint32_t      block   = static_cast<uint32_t>(block_names_.size() - 1);
        const auto          reads   = [&](uint32_t variable, bool argument) {
            const std::array<ir::Operand, 3> args{ word(block, l), word(variable, l), word(argument ? 1 : 0, l) };
            out_.rand_ctl(ir::RandOp::CrvReads, args, l);
        };
        const auto order = [&](uint32_t before, uint32_t after) {
            const std::array<ir::Operand, 3> args{ word(before, l), word(after, l), word(1, l) };
            out_.rand_ctl(ir::RandOp::CrvOrder, args, l);
        };
        std::vector<uint32_t> others = guard_reads_;
        others.insert(others.end(), reads_.begin(), reads_.end());
        gated([&] {
            for (const uint32_t v : others) {
                reads(v, false);
            }
            for (const uint32_t a : call_args_) {
                reads(a, true);
                order(a, UINT32_MAX);
                for (const uint32_t v : others) {
                    if (std::ranges::find(call_args_, v) == call_args_.end()) {
                        order(a, v);
                    }
                }
            }
        });
    }

    // A block of the model whose constraints are on in every round.
    void always_on(const slang::ast::Constraint& c) {
        if (!staged_) {
            return;
        }
        const ir::SourceLoc              l = to_source_loc(range_of(c).start());
        const std::array<ir::Operand, 3> args{ word(block_names_.size() - 1, l), word(UINT32_MAX, l), word(0, l) };
        out_.rand_ctl(ir::RandOp::CrvReads, args, l);
    }

    void add(crv::ConstraintId, const slang::ast::Constraint& c) {
        constraints_.emplace_back(to_source_span(range_of(c)), block_name_);
    }

    // The constraints of an item of a block, under `guard`, in the order of their
    // priorities (LRM 18.5.13.1).
    void top(const slang::ast::Constraint& c, const Guard& guard) {
        using slang::ast::ConstraintKind;
        const auto predicate = [&](const Expression& e) {
            check(e);
            return truth(term(e)).expr;
        };
        switch (c.kind) {
            case ConstraintKind::List:
                for (const slang::ast::Constraint* item : c.as<slang::ast::ConstraintList>().list) {
                    top(*item, guard);
                }
                return;
            case ConstraintKind::Foreach: {
                const auto& f = c.as<slang::ast::ForeachConstraint>();
                unroll(f, 0, [&] { top(f.body, guard); });
                return;
            }
            case ConstraintKind::DisableSoft:
                begin_item();
                disable_soft(c.as<slang::ast::DisableSoftConstraint>(), guard);
                always_on(c);
                return;
            case ConstraintKind::SolveBefore:
                if (guard) {
                    l_.cur_range_ = range_of(c);
                    l_.illegal("solve ... before cannot be under a condition (LRM 18.5.9)");
                }
                begin_item();
                order(c.as<slang::ast::SolveBeforeConstraint>());
                always_on(c);
                return;
            case ConstraintKind::Expression: {
                const auto& item = c.as<slang::ast::ExpressionConstraint>();
                if (const auto* weights = item.expr.as_if<slang::ast::DistExpression>()) {
                    begin_item();
                    add(dist(*weights, item.isSoft, guard), c);
                    end_item(c);
                    return;
                }
                if (item.isSoft) {
                    begin_item();
                    add(model_.soft(block_, predicate(item.expr), guard), c);
                    end_item(c);
                    return;
                }
                break;
            }
            case ConstraintKind::Implication:
                if (splits(c)) {
                    const auto&                    item = c.as<slang::ast::ImplicationConstraint>();
                    reads_.clear();
                    const crv::Expr                when = predicate(item.predicate);
                    std::optional<ir::Index>       value;
                    const std::optional<ir::Index> inner =
                      holds_calls(item.body) ? narrowed(item.predicate, true, value) : gate_;
                    const Lowerer::Restore<std::optional<ir::Index>> gate(gate_, inner);
                    const GuardReads                                 reads(*this);
                    top(item.body, under(guard, when));
                    return;
                }
                break;
            case ConstraintKind::Conditional:
                if (splits(c)) {
                    const auto&     item = c.as<slang::ast::ConditionalConstraint>();
                    reads_.clear();
                    const crv::Expr          when = predicate(item.predicate);
                    std::optional<ir::Index> value;
                    const GuardReads         reads(*this);
                    {
                        const std::optional<ir::Index> inner =
                          holds_calls(item.ifBody) ? narrowed(item.predicate, true, value) : gate_;
                        const Lowerer::Restore<std::optional<ir::Index>> gate(gate_, inner);
                        top(item.ifBody, under(guard, when));
                    }
                    if (item.elseBody != nullptr) {
                        const std::optional<ir::Index> inner =
                          holds_calls(*item.elseBody) ? narrowed(item.predicate, false, value) : gate_;
                        const Lowerer::Restore<std::optional<ir::Index>> gate(gate_, inner);
                        top(*item.elseBody, under(guard, model_.logical_not(when)));
                    }
                    return;
                }
                break;
            default:
                break;
        }
        begin_item();
        const crv::Expr condition = holds(c);
        add(model_.constraint(block_, guard ? model_.implies(*guard, condition) : condition), c);
        end_item(c);
    }

    // While alive, what the predicate just translated read is read by the constraints
    // under it.
    struct GuardReads {
        ConstraintBuilder& builder;
        size_t             size;
        explicit GuardReads(ConstraintBuilder& b)
          : builder(b)
          , size(b.guard_reads_.size()) {
            b.guard_reads_.insert(b.guard_reads_.end(), b.reads_.begin(), b.reads_.end());
        }
        ~GuardReads() { builder.guard_reads_.resize(size); }
        GuardReads(const GuardReads&)            = delete;
        GuardReads& operator=(const GuardReads&) = delete;
    };

    // A node of `width` bits with the value of `t`, extended as its signedness says.
    Term widen(const Term& t, uint32_t width, bool is_signed) {
        if (t.width == width) {
            return t;
        }
        if (t.known) {
            const bool negative = is_signed && ((*t.known >> (t.width - 1)) & 1) != 0;
            return constant(width, negative ? *t.known | ~mask(t.width) : *t.known);
        }
        return { is_signed ? model_.sign_extend(t.expr, width) : model_.zero_extend(t.expr, width), width };
    }

    // `expr dist { items }` (LRM 18.5.3), under `guard`. The expression and the values of
    // the items are compared as `inside` compares them, at the type slang gave them all.
    crv::ConstraintId dist(const slang::ast::DistExpression& d, bool soft, const Guard& guard) {
        const Expression& left = d.left();
        check(left);
        if (!reads_random(left)) {
            illegal(left, "a dist constraint needs a random variable in its expression (LRM 18.5.3)");
        }
        const slang::ast::Type& ty = *left.type;
        if (!ty.isIntegral()) {
            refuse(left, "a real value in a constraint is not supported");
        }
        const uint32_t width     = ty.getBitWidth();
        const bool     is_signed = ty.isSigned();
        check_width(width, left);
        const Term value = term(left);

        // `$` is the extreme of the expression's own type, which is what the size of the
        // range, and so its weight, goes by (LRM 11.4.13).
        const Expression* own = &left;
        while (const auto* conversion = own->as_if<slang::ast::ConversionExpression>()) {
            if (!conversion->isImplicit()) {
                break;
            }
            own = &conversion->operand();
        }
        const auto extreme = [&](bool high) {
            const uint32_t bits  = own->type->getBitWidth();
            const bool     signs = own->type->isSigned();
            const uint64_t most  = signs ? mask(bits) >> 1 : mask(bits);
            return widen(constant(bits, high ? most : (signs ? ~most : 0)), width, signs);
        };
        const auto at_width = [&](const Expression& e) {
            check(e);
            if (!e.type->isIntegral()) {
                refuse(e, "a real value in a constraint is not supported");
            }
            return widen(term(e), width, e.type->isSigned() && is_signed);
        };
        const auto weight = [&](const slang::ast::DistExpression::DistWeight* w) {
            if (w == nullptr) {
                return constant(32, 1);
            }
            check(*w->expr);
            check_width(w->expr->type->getBitWidth(), *w->expr);
            return term(*w->expr);
        };

        std::vector<crv::DistItem> items;
        for (const slang::ast::DistExpression::DistItem& item : d.items()) {
            const slang::ast::DistExpression::DistWeight* w = item.weight ? &*item.weight : nullptr;
            const bool per_range = w != nullptr && w->kind == slang::ast::DistExpression::DistWeight::PerRange;
            std::optional<Term> low;
            std::optional<Term> high;
            if (const auto* range = item.value.as_if<slang::ast::ValueRangeExpression>()) {
                if (range->rangeKind == slang::ast::ValueRangeKind::Simple) {
                    low  = Lowerer::is_unbounded_bound(range->left()) ? extreme(false) : at_width(range->left());
                    high = Lowerer::is_unbounded_bound(range->right()) ? extreme(true) : at_width(range->right());
                } else {
                    check(range->left());
                    check(range->right());
                    current_ = &item.value;
                    const auto bounds = l_.inside_range_bounds(*range, l_.lower_type(ty), is_signed, *scratch);
                    low               = translate(bounds.lo, item.value);
                    high              = translate(bounds.hi, item.value);
                }
            } else {
                low  = at_width(item.value);
                high = low;
            }
            const crv::Expr weighs = weight(w).expr;
            items.push_back(per_range ? crv::per_range(low->expr, high->expr, weighs)
                                      : crv::per_value(low->expr, high->expr, weighs));
        }
        if (const slang::ast::DistExpression::DistWeight* w = d.defaultWeight()) {
            if (w->kind != slang::ast::DistExpression::DistWeight::PerRange) {
                illegal(*w->expr, "a default dist item takes `:/`, not `:=` (LRM 18.5.3)");
            }
            items.push_back(crv::default_item(weight(w).expr));
        }
        if (soft) {
            return is_signed ? model_.soft_dist_signed(block_, value.expr, items, guard)
                             : model_.soft_dist(block_, value.expr, items, guard);
        }
        return is_signed ? model_.dist_signed(block_, value.expr, items, guard)
                         : model_.dist(block_, value.expr, items, guard);
    }

    // The variables of the model that the operand of `solve ... before` or `disable soft`
    // names: a whole variable or an element of an unpacked array, and for `disable soft`
    // also a whole array. None if it names no random variable.
    std::optional<std::vector<crv::Variable>> named_variables(const Expression& target, bool ordering) {
        const char* const                                       what_for = ordering ? "solve ... before" : "disable soft";
        const char* const                                       clause   = ordering ? "18.5.9" : "18.5.13.2";
        std::vector<const slang::ast::ElementSelectExpression*> selects;
        const Expression*                                       base = &target;
        const auto part = [&](std::string_view kind) {
            illegal(*base, std::string(what_for) + " takes no " + std::string(kind) + " (LRM " + clause + ")");
        };
        while (!random_variable(*base)) {
            if (const auto* element = base->as_if<slang::ast::ElementSelectExpression>()) {
                if (fixed_array(*element->value().type) == nullptr && reads_random(element->value())) {
                    part("part of a packed value");
                }
                selects.push_back(element);
                base = &element->value();
                continue;
            }
            if (base->kind == ExpressionKind::RangeSelect) {
                part("part-select or slice");
            }
            if (const auto* member = base->as_if<slang::ast::MemberAccessExpression>();
                member != nullptr && !member->value().type->isClass() && reads_random(member->value())) {
                part("member of a packed structure");
            }
            return std::nullopt;
        }
        const StandIn what = *random_variable(*base);
        if (what.same) {
            refuse(target, std::string(what_for) + " of a variable named through a handle is not supported");
        }
        const slang::ast::Type* ty      = &type_of_variable(*what.prop);
        uint32_t                ordinal = 0;
        for (auto select = selects.rbegin(); select != selects.rend(); ++select) {
            const auto*                array = fixed_array(*ty);
            const slang::ConstantValue index = fold((*select)->selector());
            if (!index.isInteger()) {
                refuse((*select)->selector(),
                       std::string(what_for) + " of an element with a variable index is not supported");
            }
            const int32_t i = index.integer().as<int32_t>().value_or(INT32_MIN);
            if (i < array->range.lower() || i > array->range.upper()) {
                refuse(**select, std::string(what_for) + " of an element outside its array is not supported");
            }
            ordinal += static_cast<uint32_t>(i - array->range.lower()) * elements(array->elementType);
            ty = &array->elementType;
        }
        if (ordering && fixed_array(*ty) != nullptr) {
            illegal(target, "solve ... before takes integral variables, not a whole array (LRM 18.5.9)");
        }
        if (ordering && is_cyclic(*what.prop)) {
            illegal(target, "a randc variable may not be ordered (LRM 18.5.9)");
        }
        std::vector<crv::Variable> named;
        for (uint32_t e = 0; e < elements(*ty); ++e) {
            (void)variable(*what.prop, ordinal + e, target);
            named.push_back(*vars[*what.prop][ordinal + e]);
        }
        return named;
    }

    // `disable soft` (LRM 18.5.13.2). Of a variable that is not random there is no soft
    // constraint to discard.
    void disable_soft(const slang::ast::DisableSoftConstraint& c, const Guard& guard) {
        if (const auto named = named_variables(c.target, /*ordering=*/false)) {
            model_.disable_soft(block_, *named, guard);
        }
    }

    // `solve ... before` (LRM 18.5.9).
    void order(const slang::ast::SolveBeforeConstraint& c) {
        const auto side = [&](std::span<const Expression* const> list) {
            std::vector<crv::Variable> all;
            for (const Expression* e : list) {
                const auto named = named_variables(*e, /*ordering=*/true);
                if (!named) {
                    illegal(*e, "solve ... before orders random variables only (LRM 18.5.9)");
                }
                all.insert(all.end(), named->begin(), named->end());
            }
            return all;
        };
        model_.solve_before(block_, side(c.solve), side(c.after));
    }

    static slang::SourceRange range_of(const slang::ast::Constraint& c) {
        return c.syntax != nullptr ? c.syntax->sourceRange() : slang::SourceRange{};
    }

    // Whether a constraint holds.
    crv::Expr holds(const slang::ast::Constraint& c) {
        using slang::ast::ConstraintKind;
        const auto predicate = [&](const Expression& e) {
            check(e);
            return truth(term(e)).expr;
        };
        switch (c.kind) {
            case ConstraintKind::List: {
                crv::Expr all = model_.constant(1, 1);
                for (const slang::ast::Constraint* item : c.as<slang::ast::ConstraintList>().list) {
                    all = model_.logical_and(all, holds(*item));
                }
                return all;
            }
            case ConstraintKind::Expression: {
                const auto& item = c.as<slang::ast::ExpressionConstraint>();
                return predicate(item.expr);
            }
            case ConstraintKind::Implication: {
                const auto&     item = c.as<slang::ast::ImplicationConstraint>();
                const crv::Expr when = predicate(item.predicate);
                return model_.implies(when, holds(item.body));
            }
            case ConstraintKind::Conditional: {
                const auto&     item = c.as<slang::ast::ConditionalConstraint>();
                const crv::Expr when = predicate(item.predicate);
                const crv::Expr then = holds(item.ifBody);
                return item.elseBody == nullptr ? model_.implies(when, then)
                                                : model_.select(when, then, holds(*item.elseBody));
            }
            case ConstraintKind::Uniqueness:
                return unique(c.as<slang::ast::UniquenessConstraint>(), c);
            case ConstraintKind::Foreach: {
                const auto& f   = c.as<slang::ast::ForeachConstraint>();
                crv::Expr   all = model_.constant(1, 1);
                unroll(f, 0, [&] { all = model_.logical_and(all, holds(f.body)); });
                return all;
            }
            case ConstraintKind::SolveBefore:
            case ConstraintKind::DisableSoft: // `splits` keeps them out of expressions
            case ConstraintKind::Invalid:
                break;
        }
        l_.cur_range_ = range_of(c);
        l_.unsupported("this form of constraint is not supported");
    }

    // `body` for each iteration of a foreach (LRM 18.5.7.1), from dimension `dim` on.
    void unroll(const slang::ast::ForeachConstraint& f, size_t dim, const std::function<void()>& body) {
        if (dim == f.loopDims.size()) {
            body();
            return;
        }
        const auto& loop = f.loopDims[dim];
        if (loop.loopVar == nullptr) {
            unroll(f, dim + 1, body);
            return;
        }
        if (!loop.range) {
            refuse(f.arrayRef, "foreach over an array of variable size in a constraint is not supported");
        }
        const slang::ConstantRange range = *loop.range;
        const int32_t              step  = range.left <= range.right ? 1 : -1;
        for (int32_t i = range.left;; i += step) {
            loops_[loop.loopVar] = i;
            unroll(f, dim + 1, body);
            if (i == range.right) {
                break;
            }
        }
        loops_.erase(loop.loopVar);
    }

    // `unique` (LRM 18.5.4): the leaf elements of its members differ.
    crv::Expr unique(const slang::ast::UniquenessConstraint& u, const slang::ast::Constraint& c) {
        std::vector<Term> leaves;
        for (const Expression* item : u.items) {
            check(*item);
            const Expression* base = item;
            while (base->kind == ExpressionKind::ElementSelect || base->kind == ExpressionKind::RangeSelect) {
                base = base->kind == ExpressionKind::ElementSelect
                         ? &base->as<slang::ast::ElementSelectExpression>().value()
                         : &base->as<slang::ast::RangeSelectExpression>().value();
            }
            if (base->kind != ExpressionKind::NamedValue && base->kind != ExpressionKind::MemberAccess) {
                illegal(*item, "a member of unique is a variable (LRM 18.5.4)");
            }
            if (const std::optional<uint32_t> prop = property_of(*base); prop && is_cyclic(*prop)) {
                illegal(*item, "a randc variable may not be a member of unique (LRM 18.5.4)");
            }
            members(*item, leaves);
        }
        if (leaves.size() < 2) {
            return model_.constant(1, 1);
        }
        std::vector<crv::Expr> operands;
        operands.reserve(leaves.size());
        for (const Term& leaf : leaves) {
            if (leaf.width != leaves.front().width) {
                l_.cur_range_ = range_of(c);
                l_.illegal("the members of unique have equivalent types (LRM 18.5.4)");
            }
            operands.push_back(leaf.expr);
        }
        return model_.unique(operands);
    }

    // The leaf elements of a member of unique.
    void members(const Expression& e, std::vector<Term>& out) {
        if (fixed_array(*e.type) == nullptr) {
            out.push_back(term(e));
            return;
        }
        // The array, the elements before the part named, and that part's type.
        const Expression*              whole = &e;
        uint32_t                       first = 0;
        std::vector<const Expression*> selects;
        while (whole->kind == ExpressionKind::ElementSelect || whole->kind == ExpressionKind::RangeSelect) {
            selects.push_back(whole);
            whole = whole->kind == ExpressionKind::ElementSelect
                      ? &whole->as<slang::ast::ElementSelectExpression>().value()
                      : &whole->as<slang::ast::RangeSelectExpression>().value();
        }
        const Lowerer::RandShape shape = Lowerer::rand_shape(*whole->type);
        if (shape.groups.size() != 1 ||
            std::ranges::any_of(shape.groups.front().path, [](const auto& step) { return step.member != nullptr; })) {
            refuse(e, "this member of unique is not supported");
        }
        const Lowerer::RandShape::Group& group = shape.groups.front();
        uint32_t                         count = static_cast<uint32_t>(shape.count);
        std::ranges::reverse(selects);
        const auto coordinate = [&](const Expression& index) {
            const slang::ConstantValue value = fold(index);
            if (!value.isInteger()) {
                refuse(index, "a member of unique with a variable bound is not supported");
            }
            return value.integer().as<int32_t>().value_or(INT32_MIN);
        };
        // Each select is of the next dimension of the array.
        for (size_t d = 0; d < selects.size(); ++d) {
            const Expression*              select = selects[d];
            const Lowerer::RandShape::Step& dim    = group.path[d];
            const auto*                     array  = fixed_array(*dim.type);
            if (select->kind == ExpressionKind::ElementSelect) {
                const int32_t i = coordinate(select->as<slang::ast::ElementSelectExpression>().selector());
                if (i < array->range.lower() || i > array->range.upper()) {
                    refuse(*select, "a member of unique outside its array is not supported");
                }
                first += static_cast<uint32_t>(dim.elements_before(i));
                count = static_cast<uint32_t>(dim.stride);
                continue;
            }
            const auto& range = select->as<slang::ast::RangeSelectExpression>();
            if (range.getSelectionKind() != slang::ast::RangeSelectionKind::Simple || select != selects.back()) {
                refuse(*select, "this slice is not supported as a member of unique");
            }
            const int32_t a  = coordinate(range.left());
            const int32_t z  = coordinate(range.right());
            const int32_t lo = std::min(a, z);
            const int32_t hi = std::max(a, z);
            if (lo < array->range.lower() || hi > array->range.upper()) {
                refuse(*select, "a member of unique outside its array is not supported");
            }
            first += static_cast<uint32_t>(dim.elements_before(lo));
            count = static_cast<uint32_t>(static_cast<uint64_t>(hi - lo + 1) * dim.stride);
        }
        const std::optional<StandIn> random = random_variable(*whole);
        if (!random && reads_random(*whole)) {
            refuse(e, "this member of unique is not supported");
        }
        const StandIn what = random ? *random : StandIn{ .state = whole };
        for (uint32_t k = 0; k < count; ++k) {
            std::vector<Chosen> path;
            uint64_t            j = first + k;
            for (const Lowerer::RandShape::Step& step : group.path) {
                path.push_back({ .type  = step.type,
                                 .index = static_cast<int32_t>(step.lower + static_cast<int64_t>(j / step.stride)) });
                j %= step.stride;
            }
            out.push_back(leaf(what, *group.leaf, path, e));
        }
    }

    Lowerer&                                                          l_;
    const std::vector<Lowerer::RandProp>&                             props_;
    hir::Builder&                                                     out_;
    ir::Index                                                         session_;
    const slang::ast::Symbol*                                         object_;
    // What `this` is in the block being translated: `object_`, or the class block's own.
    const slang::ast::Symbol*                                         this_;
    // In `out_`, whether the constraints being translated can apply.
    std::optional<ir::Index> gate_;
    // Solving in rounds: the variables that the item being translated reads, those of
    // the arguments of its calls, and those of the guards around it.
    bool                  staged_          = false;
    bool                  collecting_args_ = false;
    bool                  substituting_    = false;
    uint32_t              source_          = 0;
    std::vector<uint32_t> source_of_;
    std::vector<uint32_t> reads_;
    std::vector<uint32_t> call_args_;
    std::vector<uint32_t> guard_reads_;
    const Lowerer::TempCell*                                          self_;
    // For std::randomize, its arguments that are no class handles, and their chains.
    const Lowerer::ScopeArguments*                                    args_;
    std::vector<Path>                                                 paths_;
    // The variables of `vars` past the `own_` of the object or the arguments.
    size_t                 own_ = 0;
    std::vector<Reference> refs_;
    hir::Builder                                                      scratch_builder_;
    crv::Builder                                                      model_;
    ankerl::unordered_dense::map<const slang::ast::Symbol*, uint32_t> prop_index_;
    std::vector<StandIn>                                              standins_;
    // The inputs that stand for elements of arrays that are not random.
    std::map<std::pair<InputKey, std::vector<int64_t>>, Term> state_elements_;
    std::map<InputKey, Term> inputs_;
    // The loop variables of the foreach constraints being unrolled.
    std::map<const slang::ast::ValueSymbol*, int32_t> loops_;
    // The source extent and block name of each constraint, in the order they were made.
    std::vector<std::pair<ir::SourceSpan, std::string_view>> constraints_;
    // The expression being translated, for a refusal inside `inside`.
    const Expression*                                        current_ = nullptr;
    crv::BlockId                                             block_{};
    std::string_view                                         block_name_;
    uint32_t                                                 variables_ = 0;
    std::vector<std::string_view>                            block_names_;
};

void Lowerer::check_constraint_function(const slang::ast::CallExpression& call) {
    const auto* const* named = std::get_if<const slang::ast::SubroutineSymbol*>(&call.subroutine);
    assert(named != nullptr && "a call of a function of the design");
    cur_range_ = call.sourceRange;
    for (const slang::ast::FormalArgumentSymbol* arg : (*named)->getArguments()) {
        using slang::ast::ArgumentDirection;
        if (arg->direction == ArgumentDirection::Out || arg->direction == ArgumentDirection::InOut ||
            (arg->direction == ArgumentDirection::Ref && !arg->flags.has(slang::ast::VariableFlags::Const))) {
            illegal("a function in a constraint takes no output, inout or ref argument (LRM 18.5.11)");
        }
    }
    // What the function does, and those it calls.
    std::vector<const slang::ast::SubroutineSymbol*>                pending{ *named };
    ankerl::unordered_dense::set<const slang::ast::SubroutineSymbol*> seen{ *named };
    const slang::ast::SubroutineSymbol*                             at     = *named;
    bool                                                            effect = false;
    // Whether writing `target` changes what a call leaves behind.
    const auto outlives = [&](const Expression& target) {
        const Expression* root = &target;
        while (true) {
            if (const auto* element = root->as_if<slang::ast::ElementSelectExpression>()) {
                root = &element->value();
            } else if (const auto* range = root->as_if<slang::ast::RangeSelectExpression>()) {
                root = &range->value();
            } else if (const auto* member = root->as_if<slang::ast::MemberAccessExpression>();
                       member != nullptr && !member->value().type->isClass()) {
                root = &member->value();
            } else {
                break;
            }
        }
        const auto* value = root->as_if<slang::ast::NamedValueExpression>();
        if (value == nullptr) {
            return true;
        }
        if (const auto* variable = value->symbol.as_if<slang::ast::VariableSymbol>();
            variable != nullptr && variable->lifetime == slang::ast::VariableLifetime::Static) {
            return true;
        }
        for (const slang::ast::Scope* scope = value->symbol.getParentScope(); scope != nullptr;
             scope = scope->asSymbol().getParentScope()) {
            if (&scope->asSymbol() == at) {
                return false;
            }
        }
        return true;
    };
    auto scan = slang::ast::makeVisitor(
      [&](auto& v, const slang::ast::AssignmentExpression& n) {
          effect |= outlives(n.left());
          v.visitDefault(n);
      },
      [&](auto& v, const slang::ast::UnaryExpression& n) {
          using slang::ast::UnaryOperator;
          if (n.op == UnaryOperator::Preincrement || n.op == UnaryOperator::Postincrement ||
              n.op == UnaryOperator::Predecrement || n.op == UnaryOperator::Postdecrement) {
              effect |= outlives(n.operand());
          }
          v.visitDefault(n);
      },
      [&](auto& v, const slang::ast::NewClassExpression& n) {
          effect = true;
          v.visitDefault(n);
      },
      [&](auto& v, const slang::ast::CallExpression& n) {
          const std::string_view name = n.getSubroutineName();
          if (name == "rand_mode" || name == "constraint_mode") {
              // Its query form changes nothing.
              if (!n.arguments().empty()) {
                  illegal("a function in a constraint cannot change the constraints (LRM 18.5.11)");
              }
          } else if (!n.isSystemCall()) {
              const auto* const* callee = std::get_if<const slang::ast::SubroutineSymbol*>(&n.subroutine);
              if (callee != nullptr && seen.insert(*callee).second) {
                  pending.push_back(*callee);
              }
          } else {
              effect |= n.getSubroutineKind() == slang::ast::SubroutineKind::Task || name.starts_with("$urandom") ||
                        name == "$random" || name == "randomize" || name == "shuffle" || name == "srandom";
          }
          v.visitDefault(n);
      });
    while (!pending.empty()) {
        at = pending.back();
        pending.pop_back();
        at->getBody().visit(scan);
    }
    // LRM 18.5.11 wants no side effects and no state kept between calls, without saying
    // what a tool does about one. The call is made, and warned of.
    if (effect) {
        report_once(Severity::Warning,
                    "constraint-function-side-effect",
                    "the function '" + std::string((*named)->name) +
                      "' has a side effect, which a function in a constraint should not have (LRM 18.5.11); "
                      "how often it is called is unspecified",
                    to_source_span(call.sourceRange));
    }
}

// One solve of the constraints of `clt` for the object in `body`: give the values of this
// call to the runtime and solve. `active` says whether a random variable is random in this
// call (LRM 18.8, 18.11).
Lowerer::ConstraintSolve Lowerer::emit_constraint_solve(const slang::ast::ClassType&   clt,
                                                        const ClassRand&               rd,
                                                        ir::Place                      body,
                                                        ir::Ref                        class_ref,
                                                        ir::Index                      session,
                                                        const RandActive&              active,
                                                        hir::Builder&                  b) {
    const ir::SourceLoc l   = to_source_loc(clt.location);
    const ir::Ref       u64 = make_int_type(64, false);
    const auto          word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    for (const slang::ast::ConstraintBlockSymbol* block : rd.blocks) {
        if (block->thisVar != nullptr) {
            fn_ctx_->localmap.emplace(block->thisVar, 0);
        }
    }
    const hir::Builder::Mark body_mark = b.mark();
    const std::array<ir::Operand, 1> object{ b.load(b.local(0, class_ref, l), l) };
    b.rand_ctl(ir::RandOp::CrvBegin, object, l);
    ConstraintBuilder      model(*this, rd.props, b, session);
    std::vector<ir::Index> on; // by block
    try {
        const Restore<ConstraintScope*> scope(constraint_scope_, &model);
        std::vector<crv::BlockId> ids;
        for (const slang::ast::ConstraintBlockSymbol* block : rd.blocks) {
            model.set_source_block(static_cast<uint32_t>(ids.size()));
            ids.push_back(model.add_block(block->name));
        }
        if (design_staged()) {
            model.stage();
        }
        for (size_t k = 0; k < rd.blocks.size(); ++k) {
            on.push_back(get_mode(constraint_mode_bit(rd, k, body, class_ref, b, l), b, l));
        }
        for (const uint32_t k : constraint_priority(clt, rd.blocks)) {
            const slang::ast::ConstraintBlockSymbol& block = *rd.blocks[k];
            model.set_gate(on[k]);
            model.set_source_block(k);
            const DeclScope                          decl(*this, static_cast<const slang::ast::Scope*>(&block));
            model.fill(ids[k], block.name, block.thisVar, block.getConstraints());
        }
    } catch (const LowerError& e) {
        // Only a call can tell whether these constraints are needed (LRM 18.5): a class
        // with a construct that cannot be solved compiles, and randomize() on one of its
        // objects stops the run.
        if (e.reason != ErrorReason::Unsupported) {
            throw;
        }
        b.rollback(body_mark);
        stop_at_refused_constraint(clt, e, b);
        return { .ok = word(0), .variables = std::vector<std::vector<std::optional<uint32_t>>>(rd.props.size()) };
    }
    ConstraintSolve solve;
    solve.variables.resize(rd.props.size());
    for (size_t k = 0; k < rd.props.size(); ++k) {
        if (model.vars[k].empty()) {
            continue;
        }
        const RandProp&  p      = rd.props[k];
        const RandPlaces places = rand_places(p, rd, body, class_ref, b, l);
        const ir::Index  on     = active(p, std::nullopt);
        solve.variables[k].resize(model.vars[k].size());
        for (uint32_t e = 0; e < model.vars[k].size(); ++e) {
            if (!model.vars[k][e]) {
                continue;
            }
            const uint32_t number = model.vars[k][e]->index;
            solve.variables[k][e] = number;
            // A static variable is one for all objects, which the solve makes one.
            if (!p.fields) {
                const std::array<ir::Operand, 5> one{ word(number), places.value, word(e), word(0), word(0) };
                b.rand_ctl(ir::RandOp::CrvStatic, one, l);
            }
            if (p.cyclic) {
                const std::array<ir::Operand, 2> cycle{ word(number), *places.history };
                b.rand_ctl(ir::RandOp::CrvCycle, cycle, l);
            }
            const ir::Index chosen_element = active(p, e);
            b.open_region();
            const std::array<ir::Operand, 1> random{ word(number) };
            b.rand_ctl(ir::RandOp::CrvRandom, random, l);
            const ir::ExtraSlice chosen = b.close_region();
            b.open_region();
            model.give(number, b.load(rand_element(places.value, rand_shape(p.sym->getType()), uint64_t{ e }, b, l), l), l);
            const ir::ExtraSlice given = b.close_region();
            b.cond(b.binary(hir::Inst::Tag::Ne, chosen_element, word(0), l), chosen, given, l);
        }
    }
    {
        const Restore<ConstraintScope*> scope(constraint_scope_, &model);
        solve.refs = model.emit_references();
    }
    for (size_t k = 0; k < model.model_blocks(); ++k) {
        const std::array<ir::Operand, 2> args{ word(k), on[model.source_of(static_cast<uint32_t>(k))] };
        b.rand_ctl(ir::RandOp::CrvEnable, args, l);
    }
    const std::array<ir::Operand, 2> args{ session, b.member_select(body, rd.rng_field, class_ref, l) };
    solve.ok = b.rand_model(ir::RandOp::CrvSolve, args, model.finish(clt.name), u64, l);
    return solve;
}

Lowerer::ConstraintSolve
Lowerer::emit_inline_constraints(const slang::ast::CallExpression::RandomizeCallInfo& info,
                                 const slang::ast::ClassType&                         clt,
                                 const TempCell&                                      self,
                                 ir::Index                                            session,
                                 hir::Builder&                                        b) {
    const ir::Ref       class_ref = lower_class_type(clt);
    const auto          found     = class_rand_.find(&clt); // none for an interface class
    const ClassRand     rd        = found != class_rand_.end() ? found->second : ClassRand{}; // a copy
    const ir::SourceLoc l         = to_source_loc(clt.location);
    const ir::Ref       u64       = make_int_type(64, false);
    const ir::Ref       i32       = make_int_type(32, false);
    const auto          word      = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const std::array<ir::Operand, 1> object{ b.load(self.lv(b, l), l) };
    b.rand_ctl(ir::RandOp::CrvBegin, object, l);
    ConstraintBuilder model(*this, rd.props, b, session, info.objectVar, &self);
    {
        const Restore<ConstraintScope*> scope(constraint_scope_, &model);
        model.block("with", *info.inlineConstraints);
    }
    ConstraintSolve solve;
    solve.variables.resize(rd.props.size());
    for (size_t k = 0; k < rd.props.size(); ++k) {
        if (model.vars[k].empty()) {
            continue;
        }
        const RandProp&  p      = rd.props[k];
        const ir::Place  body   = b.handle_deref(b.load(self.lv(b, l), l), class_ref, l);
        const RandPlaces places = rand_places(p, rd, body, class_ref, b, l);
        solve.variables[k].resize(model.vars[k].size());
        for (uint32_t e = 0; e < model.vars[k].size(); ++e) {
            if (!model.vars[k][e]) {
                continue;
            }
            const uint32_t number = model.vars[k][e]->index;
            solve.variables[k][e] = number;
            // A variable of the object, which the solve links to the object's own.
            const ir::Index held = b.load(self.lv(b, l), l);
            if (p.fields) {
                const std::array<ir::Operand, 4> ref{ word(number), held, word(rand_key(p.ordinal, false)), word(e) };
                b.rand_ctl(ir::RandOp::CrvRef, ref, l);
            } else {
                const std::array<ir::Operand, 5> one{
                    word(number), places.value, word(e), held, word(rand_key(p.ordinal, true))
                };
                b.rand_ctl(ir::RandOp::CrvStatic, one, l);
            }
            if (p.cyclic) {
                const std::array<ir::Operand, 2> cycle{ word(number), *places.history };
                b.rand_ctl(ir::RandOp::CrvCycle, cycle, l);
            }
            // Its value if it turns out not to be random in the call.
            model.give(number, b.load(rand_element(places.value, rand_shape(p.sym->getType()), uint64_t{ e }, b, l), l), l);
        }
    }
    {
        const Restore<ConstraintScope*> scope(constraint_scope_, &model);
        solve.refs = model.emit_references();
    }
    const std::array<ir::Operand, 1> stash{ session };
    b.rand_model(ir::RandOp::CrvStash, stash, model.finish(clt.name), ir::Ref::Invalid, l);
    return solve;
}

Lowerer::ScopeSolve Lowerer::emit_scope_constraints(const slang::ast::Constraint& constraints,
                                                    const ScopeArguments&         args,
                                                    ir::Index                     session,
                                                    hir::Builder&                 b) {
    const ir::SourceLoc l    = to_source_loc(constraints.syntax != nullptr ? constraints.syntax->sourceRange().start()
                                                                           : slang::SourceLocation::NoLocation);
    const ir::Ref       u64  = make_int_type(64, false);
    const ir::Ref       i32  = make_int_type(32, false);
    const auto          word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const std::array<ir::Operand, 1> object{ b.constant(module_.pool.put_int(u64, 0), l) };
    b.rand_ctl(ir::RandOp::CrvBegin, object, l);
    const std::vector<RandProp> none;
    ConstraintBuilder           model(*this, none, b, session, nullptr, nullptr, &args);
    for (const auto& [target, bound] : args) {
        const slang::ast::Type* ty = &target->type->getCanonicalType();
        while (const auto* array = fixed_array(*ty)) {
            ty = &array->elementType.getCanonicalType();
        }
        if (ty->isUnpackedStruct()) {
            cur_range_ = target->sourceRange;
            unsupported("constraints of std::randomize over a structure argument are not supported yet");
        }
    }
    {
        const Restore<ConstraintScope*> scope(constraint_scope_, &model);
        model.block("with", constraints);
    }
    ScopeSolve solve;
    solve.args.resize(args.size());
    for (size_t k = 0; k < args.size(); ++k) {
        solve.args[k].resize(model.vars[k].size());
        for (uint32_t e = 0; e < model.vars[k].size(); ++e) {
            if (model.vars[k][e]) {
                const uint32_t number = model.vars[k][e]->index;
                solve.args[k][e]      = number;
                const std::array<ir::Operand, 1> random{ word(number) };
                b.rand_ctl(ir::RandOp::CrvRandom, random, l);
            }
        }
    }
    // A variable that is an argument twice has its solved value however it is assigned.
    for (size_t k = 1; k < args.size(); ++k) {
        for (size_t j = 0; j < k && solve.args[k].empty(); ++j) {
            if (model.same_argument(j, k)) {
                solve.args[k] = solve.args[j];
            }
        }
    }
    {
        const Restore<ConstraintScope*> scope(constraint_scope_, &model);
        solve.refs = model.emit_references();
    }
    const std::array<ir::Operand, 1> stash{ session };
    b.rand_model(ir::RandOp::CrvStash, stash, model.finish(""), ir::Ref::Invalid, l);
    return solve;
}

// Store what only a part declared of the variables it names through handles: `has` asks
// for the object whose element the solve's variable is, null if another stores it, and
// `value` for what it came to.
void Lowerer::emit_ref_stores(std::span<const RefStore> stores,
                              ir::Index                 session,
                              ir::RandOp                has,
                              ir::RandOp                value,
                              hir::Builder&             b,
                              ir::SourceLoc             l) {
    const ir::Ref u64 = make_int_type(64, false);
    for (const RefStore& store : stores) {
        const ir::Ref                    ref = lower_class_type(*store.cls);
        const std::array<ir::Operand, 2> what{ session, b.constant(module_.pool.put_int(u64, store.variable), l) };
        const ir::Index                  held = b.rand_query(has, what, ref, l);
        const ir::Index none = b.constant(module_.pool.put_int(ref, 0), l);
        const ir::Index cond = b.binary(hir::Inst::Tag::Ne, held, none, l);
        b.open_region();
        const ClassRand rd   = class_rand_.at(store.cls); // a copy, as in build_randomize_body
        const auto      prop = std::ranges::find_if(rd.props, [&](const RandProp& p) { return p.sym == store.prop; });
        const RandShape shape = rand_shape(prop->sym->getType());
        const ir::Place body  = b.handle_deref(held, ref, l);
        const ir::Place place = rand_places(*prop, rd, body, ref, b, l).value;
        const ir::Index solved = b.rand_query(value, what, u64, l);
        b.assign(rand_element(place, shape, uint64_t{ store.element }, b, l),
                 b.convert(solved, lower_type(*shape.group_of(store.element).leaf), false, l),
                 l);
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(cond, then_region, else_region, l);
    }
}

// The mode of a static constraint block, one for all objects that have the declaration
// (LRM 18.5.10): a set bit is off, so that zeroed storage starts on.
ir::Signal Lowerer::static_constraint_state(const slang::ast::ConstraintBlockSymbol& block) {
    if (const auto it = constraint_off_.find(&block); it != constraint_off_.end()) {
        return it->second;
    }
    const slang::ast::Scope* scope = block.getParentScope();
    if (globals_ != nullptr && this != globals_ && is_global_scope(scope)) {
        const Restore<const slang::ast::Scope*> restore(globals_->scope_, scope);
        const ir::Signal                        sig = globals_->static_constraint_state(block);
        constraint_off_.emplace(&block, sig);
        return sig;
    }
    const slang::ast::Symbol& owner = scope->asSymbol();
    const std::optional<Home> home  = home_of(scope);
    ir::SignalInfo            info;
    info.name               = (home ? home->instance_prefix : prefix_) + unit_path(owner, unit_frame(scope)) +
                              "::" + std::string(block.name) + "$off";
    info.loc                = to_source_loc(block.location);
    info.type               = make_int_type(1, false);
    info.dir                = ir::SignalInfo::Direction::Internal;
    const ir::Signal sig    = register_declared_signal(home, std::move(info));
    constraint_off_[&block] = sig;
    return sig;
}

// Where constraint_mode keeps the bit of the block at position `block` of an object's class.
Lowerer::ModeBit Lowerer::constraint_mode_bit(const ClassRand& rd,
                                              size_t           block,
                                              ir::Place        body,
                                              ir::Ref          class_ref,
                                              hir::Builder&    b,
                                              ir::SourceLoc    l) {
    const ir::Ref u64 = make_int_type(64, false);
    if (rd.blocks[block]->flags.has(slang::ast::ConstraintBlockFlags::Static)) {
        return ModeBit{ .word = b.signal(static_constraint_state(*rd.blocks[block]), l),
                        .type = make_int_type(1, false),
                        .bit  = b.constant(module_.pool.put_int(u64, 0), l) };
    }
    const ir::Index word = b.constant(module_.pool.put_int(make_int_type(32, false), block / 64), l);
    return ModeBit{ .word = b.elem_select(b.member_select(body, rd.con_mode_field, class_ref, l),
                                          word,
                                          word_array_type(rd.con_mode_words),
                                          l),
                    .type = u64,
                    .bit  = b.constant(module_.pool.put_int(u64, block % 64), l) };
}

uint64_t Lowerer::constraint_decl_id(const slang::ast::ConstraintBlockSymbol& block) {
    const auto [it, fresh] = constraint_decl_ids_.try_emplace(&block, constraint_decl_ids_.size() + 1);
    return it->second;
}

// `constraint_mode()` on one named block (LRM 18.9), arguments()[0]; with a second
// argument, the call that sets it. The object's class decides which declaration has the
// name, so the work is done by its `$randops`, by the position of the name. A static
// block named through a class scope is one mode, read and written where it lives.
ir::Index Lowerer::lower_constraint_mode_call(const CallExpression& call, hir::Builder& b, ir::SourceLoc l) {
    const auto args = call.arguments();
    if (args.empty()) {
        internal_error("internal: a constraint_mode call without its constraint block");
    }
    const Expression&         target = *args[0];
    const slang::ast::Symbol* symbol = target.getSymbolReference();
    if (const auto* any = target.as_if<slang::ast::ArbitrarySymbolExpression>()) {
        symbol = any->symbol;
    }
    const auto* block = symbol != nullptr ? symbol->as_if<slang::ast::ConstraintBlockSymbol>() : nullptr;
    if (block == nullptr) {
        internal_error("internal: a constraint_mode call that does not name a constraint block");
    }
    const bool shared = block->flags.has(slang::ast::ConstraintBlockFlags::Static);
    // `A::c` and `super.c` are a class's block; `h.c` and a bare `c` are the one that
    // the object has under that name.
    const bool scoped = call.namesClassReceiver;
    const ir::Ref u64    = make_int_type(64, false);
    const auto    number = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto    result = [&](ir::Index v) { return b.convert(v, lower_type(*call.type), call.type->isSigned(), l); };
    if (shared && (scoped || (target.kind != ExpressionKind::MemberAccess && !current_object(b, l)))) {
        const ModeBit mode{ .word = b.signal(static_constraint_state(*block), l),
                            .type = make_int_type(1, false),
                            .bit  = number(0) };
        if (args.size() > 1) {
            set_mode(mode, rand_mode_on(*args[1], b, l), b, l);
            return result(number(0));
        }
        return result(get_mode(mode, b, l));
    }
    ir::Index                    self{};
    const slang::ast::ClassType* clt = nullptr;
    if (const auto* member = scoped ? nullptr : target.as_if<slang::ast::MemberAccessExpression>()) {
        self = lower_expr(member->value(), b);
        clt  = &member->value().type->getCanonicalType().as<slang::ast::ClassType>();
    } else {
        if (!current_object(b, l)) {
            cur_range_ = call.sourceRange;
            illegal("constraint_mode() of a constraint that is not static needs an object (LRM 18.9)");
        }
        std::tie(self, clt) = implicit_this(b, l);
    }
    const auto blocks   = constraint_blocks(*clt);
    const auto at       = std::ranges::find(blocks, block->name, &slang::ast::ConstraintBlockSymbol::name);
    const auto position = static_cast<uint64_t>(at - blocks.begin());
    if (at == blocks.end()) {
        internal_error("internal: a constraint block missing from its class's chain");
    }
    // `A::c` is the block that A has, and an object in which it was replaced does not
    // have it (LRM 18.5.2).
    if (scoped && !shared) {
        const ir::Index has = emit_randops_dispatch(*clt, self, number(kRandOpConDecl), number(position), b, l);
        b.open_region();
        b.severity(static_cast<uint32_t>(ir::Severity::Fatal),
                   "",
                   "constraint_mode() through a class scope names a constraint that the object has replaced",
                   {},
                   l);
        b.finish("", 1, l);
        const ir::ExtraSlice replaced = b.close_region();
        b.open_region();
        const ir::ExtraSlice same = b.close_region();
        b.cond(b.binary(hir::Inst::Tag::Ne, has, number(constraint_decl_id(*block)), l), replaced, same, l);
    }
    if (args.size() > 1) {
        const ir::Index on  = rand_mode_on(*args[1], b, l);
        const ir::Index arg = b.binary(hir::Inst::Tag::Bor, number(position << 1), on, l);
        emit_randops_dispatch(*clt, self, number(kRandOpConOne), arg, b, l);
        return result(number(0));
    }
    return result(emit_randops_dispatch(*clt, self, number(kRandOpConQuery), number(position), b, l));
}

} // namespace clotho::lower
