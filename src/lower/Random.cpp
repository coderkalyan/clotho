// Randomization: randomize(), rand_mode, randcase and randsequence.

#include "lower/Lowerer.h"

namespace clotho::lower {

// Admit one `rand` / `randc` property (LRM 18.3) and describe it for the
// generated body. `field` is its body field index, `ordinal` its number among the
// variables of its kind, object or static.
// slang has already rejected the types that are illegal for its mode
// (Type::isValidForRand); what is refused here is the legal-but-unimplemented
// remainder, each loud per PRINCIPLES.md.
Lowerer::RandProp Lowerer::admit_rand_prop(const slang::ast::ClassPropertySymbol& prop,
                                           std::optional<uint32_t>                field,
                                           uint32_t                               ordinal) {
    RandProp p{ .sym = &prop, .ordinal = ordinal };
    if (field) {
        p.fields = RandProp::Fields{ .value = *field };
    }
    const slang::ast::Type& ty = prop.getType().getCanonicalType();
    rand_ordinal_[&prop] = ordinal;
    if (prop.randMode == slang::ast::RandMode::RandC) {
        if (const char* why = randc_unsupported(ty)) {
            unsupported(E(220), why);
        }
        const RandDomain domain = rand_domain(ty);
        p.cyclic                = true;
        p.randc_vals =
          domain.kind == RandDomain::Kind::Full ? 1u << ty.getBitWidth() : static_cast<uint32_t>(domain.values.size());
    }
    return p;
}

// Why a `randc` variable of this type cannot be cycled, or null when it can.
// LRM 18.4.2 lets an implementation cap randc and requires only 8 bits; the cycle
// history is a 256-bit bitmap. An enum cycles over its named constants (LRM 18.3),
// so it is their number that is bounded, not the width of the base type.
const char* Lowerer::randc_unsupported(const slang::ast::Type& ty) {
    if (!ty.isIntegral()) {
        return "randc is supported on an integral property only";
    }
    if (ty.getCanonicalType().isEnum()) {
        return rand_domain(ty).values.size() > 256
                 ? "randc on an enum with more than 256 named constants is not supported"
                 : nullptr;
    }
    return ty.getBitWidth() > 8 ? "randc wider than 8 bits is not supported" : nullptr;
}

// The `static rand` / `randc` property that `target` is the whole of, or null: an
// element or a part of one is not the variable.
const slang::ast::ClassPropertySymbol* Lowerer::whole_static_rand(const Expression& target) {
    if (target.kind != ExpressionKind::MemberAccess && target.kind != ExpressionKind::NamedValue) {
        return nullptr;
    }
    const slang::ast::Symbol* sym  = target.getSymbolReference();
    const auto*               prop = sym != nullptr ? sym->as_if<slang::ast::ClassPropertySymbol>() : nullptr;
    const bool                rand = prop != nullptr && prop->lifetime == slang::ast::VariableLifetime::Static &&
                                     prop->randMode != slang::ast::RandMode::None;
    return rand ? prop : nullptr;
}

// Why a `static rand` / `randc` property is not randomized, or null when it is.
// Such a property stays an ordinary variable of its class, and only a use that
// asks for it to be random reports the reason.
const char* Lowerer::static_rand_unsupported(const slang::ast::ClassPropertySymbol& prop) {
    if (const char* why = rand_type_unsupported(prop.getType())) {
        return why;
    }
    return prop.randMode == slang::ast::RandMode::RandC ? randc_unsupported(prop.getType().getCanonicalType())
                                                        : nullptr;
}

// The values a random variable of type `ty` may take. An enum takes its named constants
// (LRM 18.3) less any that holds x or z, since the solver and a randc permutation give 2-state
// values only (LRM 18.4.2). An enum with none has nothing to assign. Any other integral type
// takes every value.
Lowerer::RandDomain Lowerer::rand_domain(const slang::ast::Type& ty) {
    RandDomain  domain;
    const auto* et = ty.getCanonicalType().as_if<slang::ast::EnumType>();
    if (et == nullptr) {
        return domain;
    }
    domain.kind = RandDomain::Kind::List;
    for (const EnumMember& m : enum_members(*et)) {
        if (!m.value.hasUnknown()) {
            domain.values.push_back(m.value);
        }
    }
    if (domain.values.empty()) {
        domain.kind = RandDomain::Kind::None;
    }
    return domain;
}

// The state of a `static rand` property beside its value, which every instance
// shares as it does the value: whether rand_mode has turned it off (LRM 18.8),
// and, with `history`, the cycle history of a `static randc` (LRM 18.4.2). Both
// are 2-state storage, so the property starts active with an unused history.
ir::Signal Lowerer::static_rand_state(const slang::ast::ClassPropertySymbol& prop, bool history) {
    return companion_signal(declare_static_prop(prop),
                            history ? "$rand.randc" : "$rand.off",
                            history ? rng_state_type() : make_int_type(1, false));
}

// The bit of `ordinal` in the mode words of an object body, 64 ordinals to a word (rand_mode, LRM 18.8;
// constraint_mode, LRM 18.9).
Lowerer::ModeBit Lowerer::object_mode(const ModeWords& words,
                                      ir::Place        body,
                                      ir::Ref          class_ref,
                                      ir::Index        ordinal,
                                      hir::Builder&    b,
                                      ir::SourceLoc    l) {
    const ir::Ref   u64   = make_int_type(64, false);
    const ir::Index word  = b.binary(hir::Inst::Tag::Srl, ordinal, b.constant(module_.pool.put_int(u64, 6), l), l);
    const ir::Index index = b.convert(word, make_int_type(32, false), false, l);
    return ModeBit{ .word = b.elem_select(
                      b.member_select(body, words.field, class_ref, l), index, word_array_type(words.count), l),
                    .type = u64,
                    .bit  = b.binary(hir::Inst::Tag::Band, ordinal, b.constant(module_.pool.put_int(u64, 63), l), l) };
}

// Sets every mode of `words` on (`on` is 1) or off (`on` is 0), a whole word at a time. A clear bit is
// on, so an on word is zero, which is the state a new object starts in.
void Lowerer::fill_mode_words(const ModeWords& words,
                              ir::Place        body,
                              ir::Ref          class_ref,
                              ir::Index        on,
                              hir::Builder&    b,
                              ir::SourceLoc    l) {
    const ir::Ref   u64  = make_int_type(64, false);
    const ir::Index fill = b.binary(hir::Inst::Tag::Sub,
                                    b.constant(module_.pool.put_int(u64, 0), l),
                                    b.binary(hir::Inst::Tag::Bxor, on, b.constant(module_.pool.put_int(u64, 1), l), l),
                                    l);
    for (uint32_t k = 0; k < words.count; ++k) {
        b.assign(b.elem_select(b.member_select(body, words.field, class_ref, l),
                               b.constant(module_.pool.put_int(make_int_type(32, false), k), l),
                               word_array_type(words.count),
                               l),
                 fill,
                 l);
    }
}

// Where rand_mode keeps the bit of a `static` variable: in a flag of its own.
Lowerer::ModeBit Lowerer::static_mode(const slang::ast::ClassPropertySymbol& prop, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref u1 = make_int_type(1, false);
    return ModeBit{ .word = b.signal(static_rand_state(prop, false), l),
                    .type = u1,
                    .bit  = b.constant(module_.pool.put_int(make_int_type(64, false), 0), l) };
}

// Where a static constraint block keeps its mode (LRM 18.5.10): its one signal, for every object.
Lowerer::ModeBit Lowerer::static_mode(const slang::ast::ConstraintBlockSymbol& block,
                                      hir::Builder&                            b,
                                      ir::SourceLoc                            l) {
    return ModeBit{ .word = b.signal(static_constraint_state(block), l),
                    .type = make_int_type(1, false),
                    .bit  = b.constant(module_.pool.put_int(make_int_type(64, false), 0), l) };
}

// The rand_modes of the variables that share the word of `m`, as 64 bits, set for
// an active one. A stored bit is set for a variable that is OFF, so that zeroed
// storage starts active (LRM 18.8); only this function and set_mode know it.
ir::Index Lowerer::get_modes(const ModeBit& m, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref   u64  = make_int_type(64, false);
    const ir::Index word = b.convert(b.load(m.word, l), u64, false, l);
    return b.unary(hir::Inst::Tag::Bnot, word, l);
}

// The rand_mode of one variable, as a 64-bit 1 (active) or 0.
ir::Index Lowerer::get_mode(const ModeBit& m, hir::Builder& b, ir::SourceLoc l) {
    const ir::Index one = b.constant(module_.pool.put_int(make_int_type(64, false), 1), l);
    return b.binary(hir::Inst::Tag::Band, b.binary(hir::Inst::Tag::Srl, get_modes(m, b, l), m.bit, l), one, l);
}

// Set the rand_mode of one variable to `on`, a 64-bit 1 or 0.
void Lowerer::set_mode(const ModeBit& m, ir::Index on, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref   u64  = make_int_type(64, false);
    const ir::Index one  = b.constant(module_.pool.put_int(u64, 1), l);
    const ir::Index off  = b.binary(hir::Inst::Tag::Bxor, on, one, l);
    const ir::Index word = b.convert(b.load(m.word, l), u64, false, l);
    const ir::Index keep = b.binary(
      hir::Inst::Tag::Band, word, b.unary(hir::Inst::Tag::Bnot, b.binary(hir::Inst::Tag::Sll, one, m.bit, l), l), l);
    const ir::Index next = b.binary(hir::Inst::Tag::Bor, keep, b.binary(hir::Inst::Tag::Sll, off, m.bit, l), l);
    b.assign(m.word, b.convert(next, m.type, false, l), l);
}

// The places of one random variable of an object: its value, its randc history
// and its rand_mode, in the object body or, for a `static` one, in signals.
Lowerer::RandPlaces Lowerer::rand_places(const RandProp&  p,
                                         const ClassRand& rd,
                                         ir::Place        body,
                                         ir::Ref          class_ref,
                                         hir::Builder&    b,
                                         ir::SourceLoc    l) {
    if (p.fields) {
        const ir::Index ordinal = b.constant(module_.pool.put_int(make_int_type(64, false), p.ordinal), l);
        return RandPlaces{ .value   = b.member_select(body, p.fields->value, class_ref, l),
                           .history = p.cyclic ? std::optional(b.member_select(body, p.fields->history, class_ref, l))
                                               : std::nullopt,
                           .mode    = object_mode(rd.vars, body, class_ref, ordinal, b, l) };
    }
    return RandPlaces{ .value   = b.signal(declare_static_prop(*p.sym), l),
                       .history = p.cyclic ? std::optional(b.signal(static_rand_state(*p.sym, true), l)) : std::nullopt,
                       .mode    = static_mode(*p.sym, b, l) };
}

// The element type of a dynamic array or queue, or null.
static const slang::ast::Type* resizable_element(const slang::ast::Type& ct) {
    if (const auto* dynamic = ct.as_if<slang::ast::DynamicArrayType>()) {
        return &dynamic->elementType.getCanonicalType();
    }
    const auto* queue = ct.as_if<slang::ast::QueueType>();
    return queue != nullptr ? &queue->elementType.getCanonicalType() : nullptr;
}

// Why step 1 cannot draw a value for a `rand` property of this type, or null
// when it can. Every named shape is legal SystemVerilog and a TODO, not a
// limitation: `rand real` (LRM 1800-2023 18.3) has no uniform distribution over
// its range to draw from; an associative array and an unpacked struct need an element
// walk that is not written, and so does an array nested with a dynamic array or queue
// (LRM 18.4). A dynamic array or queue is drawn element by element, and its size is kept
// (LRM 18.4, no size constraint). Both callers (a class property, `std::randomize`)
// refuse at compile time.
const char* Lowerer::rand_type_unsupported(const slang::ast::Type& ty) {
    const RandShape shape = rand_shape(ty);
    if (shape.dims.size() > 1) {
        if (shape.dynamic()) {
            return "an array inside a dynamic array or queue is not supported";
        }
        if (std::ranges::any_of(shape.dims, [](const RandShape::Dim& d) { return !d.range; })) {
            return "a dynamic array or queue inside another array is not supported";
        }
    }
    const slang::ast::Type* ct = shape.leaf;
    if (ct->isIntegral() || ct->isClass()) {
        return nullptr;
    }
    if (ct->isFloating()) {
        return "rand real properties are not supported";
    }
    return "rand properties of this type are not supported";
}

// `count` 64-bit words, laid out as an unpacked array so the storage is addressable
// as a `uint64_t[count]`.
ir::Ref Lowerer::word_array_type(uint32_t count) {
    ir::Type t;
    t.kind    = ir::Type::Kind::UnpackedArray;
    t.element = make_int_type(64, false);
    t.left    = static_cast<int32_t>(count) - 1;
    t.right   = 0;
    return module_.pool.put(ir::Item{ t });
}

// The type of one 256-bit RNG / cyclic-history slot: four words, the shape
// rt_urandom_seed and the inlined xoshiro256++ step take.
ir::Ref Lowerer::rng_state_type() {
    return word_array_type(4);
}

// randcase (LRM 18.16): take one branch at random, weighted. Every weight is
// evaluated exactly once and the sum is formed with unsigned addition at the
// widest weight's precision -- 18.16 makes each summand unsigned, so a signed
// weight is reinterpreted rather than sign-extended, and a sum that does not
// fit that precision wraps. One emit_weight_draw over [0, sum-1] then picks
// the first branch whose cumulative weight passes it, so a zero-weight branch
// is never taken and an all-zero sum takes no branch at all (18.16 leaves the
// warning for that case optional; Clotho does not emit one).
void Lowerer::lower_randcase(const slang::ast::RandCaseStatement& rc, hir::Builder& b) {
    const ir::SourceLoc l = loc(rc);
    if (rc.items.empty()) {
        return;
    }

    uint32_t width = 1;
    for (const slang::ast::RandCaseStatement::Item& item : rc.items) {
        width = std::max(width, item.expr->type->getBitWidth());
    }

    // The weight domain is 2-state: an x/z weight bit reads as 0, which is how
    // $urandom_range already treats its own operands (18.16 does not define a
    // 4-state weight).
    const ir::Ref          wty = make_int_type(width, false);
    std::vector<ir::Index> weights;
    weights.reserve(rc.items.size());
    for (const slang::ast::RandCaseStatement::Item& item : rc.items) {
        weights.push_back(b.convert(lower_expr(*item.expr, b), wty, false, loc(*item.expr)));
    }

    ir::Index sum = weights[0];
    for (size_t k = 1; k < weights.size(); k++) {
        sum = b.binary(hir::Inst::Tag::Add, sum, weights[k], l);
    }

    // The draw is guarded, not clamped: with a zero sum there is no branch to
    // take, and $urandom_range(-1, 0) would otherwise draw over the full range
    // (and consume a value from the process stream).
    const ir::Index zero = b.constant(module_.pool.put_int(wty, 0), l);
    b.open_region();
    const WeightDraw draw = emit_weight_draw(sum, width, b, l);
    lower_randcase_arm(rc, 0, zero, draw, weights, b);
    const ir::ExtraSlice pick_region = b.close_region();
    b.open_region();
    const ir::ExtraSlice none_region = b.close_region();
    b.cond(b.binary(hir::Inst::Tag::Ne, sum, zero, l), pick_region, none_region, l);
}

// One draw uniform over [0, sum-1], for a randcase or a randsequence rule pick
// (LRM 18.16, whose weight rules 18.17.1 shares); `sum` is nonzero and `width`
// bits wide. A sum of at most 32 bits takes one $urandom_range(sum-1, 0).
// "This can result in multiple calls to $urandom_range() to handle numbers
// greater than 32 bits" (18.16): a wider sum stitches ceil(width/32) full-range
// draws into one number, masks it to the bit length of sum-1 and draws again
// while it is not below the sum. Rejection keeps the wide draw exactly uniform
// at fewer than two attempts on average; scaling one stitched number onto the
// sum, as the 32-bit Lemire step does, would need a multiply wider than the sum.
Lowerer::WeightDraw Lowerer::emit_weight_draw(ir::Index sum, uint32_t width, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref u32 = make_int_type(32, false);
    if (width <= 32) {
        const ir::Index wide = b.convert(sum, u32, false, l);
        const ir::Index one  = b.constant(module_.pool.put_int(u32, 1), l);
        const ir::Index top  = b.binary(hir::Inst::Tag::Sub, wide, one, l);
        const ir::Index low  = b.constant(module_.pool.put_int(u32, 0), l);
        return WeightDraw{ .value = b.urandom_range(top, low, l), .type = u32 };
    }
    const ir::Ref wty  = make_int_type(width, false);
    ir::Index     mask = b.binary(hir::Inst::Tag::Sub, sum, b.constant(module_.pool.put_int(wty, 1), l), l);
    for (uint32_t s = 1; s < width; s <<= 1) {
        const ir::Index shifted = b.binary(hir::Inst::Tag::Srl, mask, b.constant(module_.pool.put_int(u32, s), l), l);
        mask                    = b.binary(hir::Inst::Tag::Bor, mask, shifted, l);
    }
    const TempCell cell = make_temp_cell(wty, "weight_draw");

    b.open_region();
    const ir::ExtraSlice no_step = b.close_region();
    b.open_region();
    std::vector<ir::Index> words;
    words.reserve((width + 31) / 32);
    for (uint32_t k = 0; k < (width + 31) / 32; ++k) {
        words.push_back(b.urandom(l));
    }
    const ir::Index stitched = b.convert(b.concat(words, l), wty, false, l);
    const ir::Index masked   = b.binary(hir::Inst::Tag::Band, stitched, mask, l);
    b.assign(cell.lv(b, l), masked, l);
    const ir::ExtraSlice body = b.close_region();
    b.open_region();
    const ir::Index      again = b.binary(hir::Inst::Tag::UGe, b.load(cell.lv(b, l), l), sum, l);
    const ir::ExtraSlice cond  = b.close_region();
    b.loop(cond, again, body, no_step, /*bottom_test=*/true, l);
    return WeightDraw{ .value = b.load(cell.lv(b, l), l), .type = wty };
}

// One arm of the randcase chain: item k runs when the draw is below its
// cumulative weight and no earlier arm claimed it. The cumulative sums carry
// the same wrapping unsigned precision as the total and are converted to the
// draw's type only to meet it, and the draw is below the total -- so the
// terminal else is unreachable for a nonzero total.
void Lowerer::lower_randcase_arm(const slang::ast::RandCaseStatement& rc,
                                 size_t                               k,
                                 ir::Index                            acc,
                                 const WeightDraw&                    draw,
                                 const std::vector<ir::Index>&        weights,
                                 hir::Builder&                        b) {
    if (k == weights.size()) {
        return;
    }
    const ir::SourceLoc l    = loc(*rc.items[k].stmt);
    const ir::Index     next = b.binary(hir::Inst::Tag::Add, acc, weights[k], l);
    const ir::Index     pred = b.binary(hir::Inst::Tag::ULt, draw.value, b.convert(next, draw.type, false, l), l);

    b.open_region();
    lower_stmt(*rc.items[k].stmt, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    lower_randcase_arm(rc, k + 1, next, draw, weights, b);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(pred, then_region, else_region, l);
}

void Lowerer::lower_randsequence(const RandSequenceStatement& rs, hir::Builder& b) {
    if (rs.firstProduction == nullptr) {
        // An empty randsequence, or a top-production lookup slang already
        // diagnosed. Nothing to generate either way.
        return;
    }
    const RandSeqCtx&   ctx = randseq_block(rs);
    const ir::SourceLoc l   = loc(rs);
    const auto          it  = ctx.ids.find(rs.firstProduction);
    if (it == ctx.ids.end()) {
        internal_error("internal: randsequence top production has no lowered body");
    }
    // The entry call. slang has already required the top production to take no
    // arguments (RandSequenceStatement::fromSyntax), and its result -- if it
    // declares one -- is discarded, so both output slots here are write-only
    // temps. A `break` reaching this point has already ended the block (LRM
    // 18.17.6), so its flag stops here even when the statement is itself in a
    // production code block of another randsequence.
    std::vector<ir::Operand> args;
    if (ctx.this_var != nullptr) {
        args.push_back(this_handle(b, l));
    }
    args.push_back(make_arg_temp(make_int_type(1, false), b, l));
    if (!rs.firstProduction->getReturnType().isVoid()) {
        args.push_back(make_arg_temp(lower_type(rs.firstProduction->getReturnType()), b, l));
    }
    push_capture_args(ctx, args, b, l);
    if (ctx.is_task) {
        b.task_call(it->second, args, l);
    } else {
        b.call(it->second, args, l);
    }
}

// Declare the trailing capture formals of one production entry point, in the
// single order every entry point of the block agrees on.
void Lowerer::declare_capture_formals(const RandSeqCtx&        rs,
                                      FnCtx&                   ctx,
                                      std::vector<ir::Ref>&    param_types,
                                      std::vector<ir::ArgDir>& arg_dirs) {
    for (const RandSeqCtx::Capture& cap : rs.captures) {
        if (cap.boxed) {
            // box_class_for, not box_class_type: the enclosing frame may have
            // minted the NOTIFIED variant for a symbol some `wait` reads, and a
            // store resolving the other (class, field) pair would fire nothing.
            const ir::Ref cls = box_class_for(*cap.sym, lower_type(cap.sym->getType()));
            param_types.push_back(cls);
            arg_dirs.push_back(ir::ArgDir::In);
            const uint32_t k   = fn_local(*cap.sym);
            ctx.local_types[k] = cls;
            ctx.boxed[cap.sym] = { k, cls };
            continue;
        }
        param_types.push_back(lower_type(cap.sym->getType()));
        arg_dirs.push_back(ir::ArgDir::Ref);
        fn_local(*cap.sym);
    }
}

// The declared formals of a `rand join` operand's `plan` and `step`, each a reference
// to the driver's cell for it (bind_rand_join_formal). For a formal a fork child of
// the block captures that cell holds the activation's box handle instead, so every
// unit, and every child any unit forks, shares the one variable (LRM 18.17.7).
void Lowerer::declare_rand_join_formals(const RsProd&            p,
                                        const RandSeqCtx&        rs,
                                        FnCtx&                   ctx,
                                        std::vector<ir::Ref>&    param_types,
                                        std::vector<ir::ArgDir>& arg_dirs) {
    for (const FormalArgumentSymbol* fa : p.arguments) {
        const uint32_t k = fn_local(*fa);
        if (rs.fork_refs.contains(fa)) {
            if (fa->direction == slang::ast::ArgumentDirection::Ref) {
                refuse_ref_capture(*fa);
            }
            const ir::Ref cls  = box_class_for(*fa, lower_type(fa->getType()));
            ctx.local_types[k] = cls;
            ctx.boxed[fa]      = { k, cls };
        }
        param_types.push_back(ctx.local_types[k]);
        arg_dirs.push_back(ir::ArgDir::Ref);
    }
}

// The matching actuals, resolved in whichever body is making the call: the
// enclosing procedural body at the randsequence statement, or a production's own
// frame when one production calls another. value_lvalue and capture_handle both
// route through the callee-side registrations above, so a nested call re-passes
// exactly what it was given.
void Lowerer::push_capture_args(const RandSeqCtx&         rs,
                                std::vector<ir::Operand>& args,
                                hir::Builder&             b,
                                ir::SourceLoc             l) {
    for (const RandSeqCtx::Capture& cap : rs.captures) {
        args.push_back(cap.boxed ? ir::Operand{ capture_handle(*cap.sym, b, l) }
                                 : ir::Operand{ value_lvalue(*cap.sym, b, l) });
    }
}

// Build, once per randsequence statement, the function set it lowers to. Ids
// are reserved for the whole set before any body is built, so a production may
// call itself or one declared later (slang resolves production names with
// LookupFlags::AllowDeclaredAfter).
//
// Keyed on the statement alone: the production functions take everything they
// read as formals, so they do not depend on which enclosing body is lowering
// the block -- only the call-site actuals do.
const Lowerer::RandSeqCtx& Lowerer::randseq_block(const RandSequenceStatement& rs) {
    if (const auto it = randseq_.find(&rs); it != randseq_.end()) {
        return it->second;
    }
    RandSeqCtx ctx;
    // A production body is a coroutine exactly when the randsequence sits in
    // one, because a code block may consume time only there (LRM 13.4 forbids
    // it in a function, and the function body's own timing guards report it).
    ctx.is_task = fn_ctx_ == nullptr || fn_ctx_->is_task;

    if (fn_ctx_ != nullptr) {
        // Everything the block reads out of the ENCLOSING frame has to travel:
        // a production is its own function with its own frame. Same detector,
        // and the same first-reference formal order, as a fork child's captures.
        ForkCaptureDetector d;
        d.locals = &fn_ctx_->localmap;
        ankerl::unordered_dense::set<const ValueSymbol*> boxed_syms;
        for (const auto& [sym, bx] : fn_ctx_->boxed) {
            boxed_syms.insert(sym);
        }
        d.boxed    = &boxed_syms;
        d.this_var = fn_ctx_->this_var;
        visit_randseq(rs, d);
        for (const ValueSymbol* sym : d.captured) {
            if (sym == fn_ctx_->this_var) {
                // A handle carries its own reference semantics, so `this` goes by
                // value as formal 0, exactly as splice_this passes it to a method.
                ctx.this_var   = sym;
                ctx.this_class = fn_ctx_->this_class;
                continue;
            }
            // A variable a DETACHING fork also captured lives in a GC box rather
            // than in the frame (docs/design/processes.md), so there is no
            // frame slot to alias. Its box HANDLE travels by value instead --
            // reference semantics come from the box, and a first-class handle is
            // a GC root, where a `ref` into the box's body would be a bare
            // interior pointer held across a suspend (a production is a task) and
            // would break the moment evacuation is switched on
            // (docs/design/garbage-collection.md).
            ctx.captures.push_back({ sym, fn_ctx_->boxed.contains(sym) });
        }
    }
    // What the fork children in the block's code reference: an automatic a code
    // block declares among them is boxed at its declaration, as in any body.
    BoxCandidateScan forks;
    visit_randseq(rs, forks);
    ctx.fork_refs = std::move(forks.candidates);

    for (const RsProd* p : rs.productions) {
        ctx.ids[p] = module_.reserve_function(module_.pool.void_type);
    }
    // A `rand join` operand needs its own plan / step pair. Collected across
    // the whole block first, because the operand may be declared after the rule
    // that names it.
    for (const RsProd* p : rs.productions) {
        for (const RsProd::Rule& rule : p->getRules()) {
            if (!rule.isRandJoin) {
                continue;
            }
            for (const RsProdBase* prod : rule.prods) {
                // The parser guarantees every rand join operand is a plain
                // production reference (RandJoinProdItem).
                const RsProd* target = prod->kind == RsProdKind::Item ? prod->as<RsProdItem>().target : nullptr;
                if (target == nullptr || ctx.steps.contains(target)) {
                    continue;
                }
                check_rand_join_operand(*target);
                ctx.steps[target] = { module_.reserve_function(module_.pool.void_type),
                                      module_.reserve_function(module_.pool.void_type) };
            }
        }
    }
    const RandSeqCtx& stored = randseq_.emplace(&rs, std::move(ctx)).first->second;

    // Every reserved slot must be filled even when a body fails, or the
    // backend's unconditional declare_function pass reads an unset one
    // (build_fork_child documents the same hazard). Each builder completes its
    // own slot before rethrowing; this loop keeps going so the SIBLINGS' slots
    // are completed too, and reports the first failure.
    std::optional<LowerError> failure;
    const auto                build = [&](auto&& fn) {
        try {
            fn();
        } catch (const LowerError& e) {
            if (!failure) {
                failure = e;
            }
        }
    };
    for (const RsProd* p : rs.productions) {
        build([&] { build_production(*p, stored, stored.ids.at(p)); });
        if (const auto it = stored.steps.find(p); it != stored.steps.end()) {
            build([&] { build_production_plan(*p, stored, it->second.plan); });
            build([&] { build_production_step(*p, stored, it->second.step); });
        }
    }
    if (failure) {
        throw *failure;
    }
    return stored;
}

// The one thing an interleaved production may not be (LRM 18.17.5).
//
// Everything else a production holds across its units -- its declared formals
// and its rules' implicit result variables -- is hoisted into the driver's frame
// and passed back in by reference (bind_rand_join_formal, rand_join_rule_vars),
// because `step` is a function of its own and is entered once per unit. An inner
// `rand join` cannot be hoisted the same way: its state is not a fixed set of
// variables but an interleaving cursor per inner operand, chosen at ITS plan
// time, so the outer `step` would have to be a resumable driver rather than an
// indexed one.
//
// Deliberately deferred rather than unnoticed: 18.17.5 says the generator
// "interleaves nonterminal symbols to depth of 1", which does not describe
// nesting at all; verilator ignores the bias expression entirely and cannot
// compile a recursive production.
void Lowerer::check_rand_join_operand(const RsProd& p) {
    for (const RsProd::Rule& rule : p.getRules()) {
        if (rule.isRandJoin) {
            // TODO: an operand of a `rand join` that is itself a `rand join`.
            unsupported(E(221),
                        "a randsequence rand join operand that is itself a rand join is "
                        "not supported");
        }
    }
}

// How many depth-1 units one rule contributes to an interleaving: its prods,
// plus the weight clause's trailing code block when it has one.
uint32_t Lowerer::rand_join_units(const RsProd::Rule& rule) {
    return static_cast<uint32_t>(rule.prods.size()) + (rule.codeBlock ? 1u : 0u);
}

void Lowerer::build_production(const RsProd& p, const RandSeqCtx& rs, ir::FunctionId id) {
    const ir::SourceLoc l    = to_source_loc(p.location);
    const ir::Ref       bit1 = make_int_type(1, false);
    const Type&         rty  = p.getReturnType();

    FnCtx ctx;
    ctx.name_prefix = "randseq." + std::string(p.name) + ".";
    ctx.invoking_scope = hier_name();
    ctx.is_task     = rs.is_task;
    ctx.in_randseq  = true;
    ctx.fork_refs      = rs.fork_refs;
    // As build_function / build_task: an enclosing construction's or default
    // argument's `this` is another builder's Index and stops at this boundary.
    const Restore<DefaultScope>            no_default(default_scope_, {});
    const FnScope                          fn_scope(*this, &ctx);
    hir::Builder                             b(module_, this);
    std::vector<ir::Ref>                   param_types;
    std::vector<ir::ArgDir>                arg_dirs;

    // Formal order -- and therefore frame Local order, which the backend's
    // prologue relies on: `this`, the abort flag, the result slot, the declared
    // formals, the captures. Every production of one block agrees on it.
    if (rs.this_var != nullptr) {
        param_types.push_back(rs.this_class);
        arg_dirs.push_back(ir::ArgDir::In);
        ctx.this_local = fn_local(*rs.this_var);
        ctx.has_this   = true;
        ctx.this_class = rs.this_class;
        ctx.this_var   = rs.this_var;
    }
    param_types.push_back(bit1);
    arg_dirs.push_back(ir::ArgDir::Out);
    ctx.randseq_abort = anon_local(bit1);
    if (!rty.isVoid()) {
        const ir::Ref rref = lower_type(rty);
        param_types.push_back(rref);
        arg_dirs.push_back(ir::ArgDir::Out);
        ctx.randseq_result     = anon_local(rref);
        ctx.randseq_result_ty  = rref;
        ctx.randseq_has_result = true;
    }
    for (const FormalArgumentSymbol* fa : p.arguments) {
        param_types.push_back(lower_type(fa->getType()));
        arg_dirs.push_back(to_arg_dir(fa->direction));
        fn_local(*fa);
    }
    declare_capture_formals(rs, ctx, param_types, arg_dirs);

    const hir::Builder::Mark  body_mark = b.mark();
    std::optional<LowerError> failure;
    try {
        // An output formal is not seeded from the caller, so the flag starts at
        // the frame's X fill. Clear it before any call can read it back.
        const ir::Place dst  = b.local(ctx.randseq_abort, bit1, l);
        const ir::Index zero = b.constant(module_.pool.put_int(bit1, 0), l);
        b.assign(dst, zero, l);
        // A formal a fork child of the block captures: one variable per activation
        // (LRM 18.17.7, "arguments passed down to a production are available
        // throughout the production"), boxed as a subroutine's formal is.
        for (const FormalArgumentSymbol* fa : p.arguments) {
            if (rs.fork_refs.contains(fa)) {
                box_formal_capture(*fa, b, l);
            }
        }
        gen_production(p, rs, b);
        sync_capture_boxes(b, l, false);
    } catch (const LowerError& e) {
        b.rollback(body_mark);
        failure = e;
    }
    b.ret_void(l);
    module_.set_function(id,
                         ir::Function{ .name        = "randseq." + std::string(p.name),
                                       .return_type = module_.pool.void_type,
                                       .param_types = std::move(param_types),
                                       .arg_dirs    = std::move(arg_dirs),
                                       .is_task     = rs.is_task,
                                       .ir          = b.finish(),
                                       .local_types = std::move(ctx.local_types) });
    if (failure) {
        throw *failure;
    }
}

// The `plan` entry point of a `rand join` operand (LRM 18.17.5): perform the
// production's rule draw and report which rule was chosen and how many depth-1
// units it contributes. Everything the weights may read -- `this`, the declared
// formals, the enclosing frame captures -- is passed exactly as to the
// production itself, so a weight tracks design state here as it does there.
//
//   randseq.<name>.plan( <this>, output int $rule, output int $len,
//                        <declared formals>, <captures...> )
//
// `$rule` is -1 when the weights summed to zero, which generates nothing.
void Lowerer::build_production_plan(const RsProd& p, const RandSeqCtx& rs, ir::FunctionId id) {
    const ir::SourceLoc l   = to_source_loc(p.location);
    const ir::Ref       i32 = make_int_type(32, false);

    FnCtx ctx;
    ctx.name_prefix = "randseq." + std::string(p.name) + ".plan.";
    ctx.invoking_scope = hier_name();
    ctx.is_task     = rs.is_task;
    ctx.in_randseq  = true;
    const Restore<DefaultScope>            no_default(default_scope_, {});
    const FnScope                          fn_scope(*this, &ctx);
    hir::Builder                             b(module_, this);
    std::vector<ir::Ref>                   param_types;
    std::vector<ir::ArgDir>                arg_dirs;

    if (rs.this_var != nullptr) {
        param_types.push_back(rs.this_class);
        arg_dirs.push_back(ir::ArgDir::In);
        ctx.this_local = fn_local(*rs.this_var);
        ctx.has_this   = true;
        ctx.this_class = rs.this_class;
        ctx.this_var   = rs.this_var;
    }
    param_types.push_back(i32);
    arg_dirs.push_back(ir::ArgDir::Out);
    const uint32_t rule_out = anon_local(i32);
    param_types.push_back(i32);
    arg_dirs.push_back(ir::ArgDir::Out);
    const uint32_t len_out = anon_local(i32);
    // A plan body raises no abort of its own -- a weight expression is an
    // ordinary expression -- but in_randseq is set for the shared helpers, so
    // give the flag a slot nothing writes.
    ctx.randseq_abort = anon_local(make_int_type(1, false));
    // As `step`: a reference to the driver's activation cell, so `plan`'s weight
    // expressions read exactly what the units will.
    declare_rand_join_formals(p, rs, ctx, param_types, arg_dirs);
    declare_capture_formals(rs, ctx, param_types, arg_dirs);

    const hir::Builder::Mark  body_mark = b.mark();
    std::optional<LowerError> failure;
    try {
        const auto store_plan = [&](int64_t rule_idx, uint32_t units) {
            const ir::Place rule_lv  = b.local(rule_out, i32, l);
            const ir::Index rule_val = b.constant(module_.pool.put_int(i32, rule_idx), l);
            b.assign(rule_lv, rule_val, l);
            const ir::Place len_lv  = b.local(len_out, i32, l);
            const ir::Index len_val = b.constant(module_.pool.put_int(i32, units), l);
            b.assign(len_lv, len_val, l);
        };
        store_plan(-1, 0);
        const std::span<const RsProd::Rule> rules = p.getRules();
        if (rules.size() == 1) {
            store_plan(0, rand_join_units(rules[0]));
        } else if (rules.size() > 1) {
            gen_weighted_rules(p, rules, b, [&](size_t k, hir::Builder& bb) {
                (void)bb;
                store_plan(static_cast<int64_t>(k), rand_join_units(rules[k]));
            });
        }
    } catch (const LowerError& e) {
        b.rollback(body_mark);
        failure = e;
    }
    b.ret_void(l);
    module_.set_function(id,
                         ir::Function{ .name        = "randseq." + std::string(p.name) + ".plan",
                                       .return_type = module_.pool.void_type,
                                       .param_types = std::move(param_types),
                                       .arg_dirs    = std::move(arg_dirs),
                                       .is_task     = rs.is_task,
                                       .ir          = b.finish(),
                                       .local_types = std::move(ctx.local_types) });
    if (failure) {
        throw *failure;
    }
}

// The `step` entry point of a `rand join` operand: generate unit `$pos` of rule
// `$rule`, one depth-1 item of the sequence the driver is interleaving.
//
//   randseq.<name>.step( <this>, output bit $abort, <output T $result>,
//                        input int $rule, input int $pos, output bit $stop,
//                        <declared formals>, <captures...> )
void Lowerer::build_production_step(const RsProd& p, const RandSeqCtx& rs, ir::FunctionId id) {
    const ir::SourceLoc l    = to_source_loc(p.location);
    const ir::Ref       bit1 = make_int_type(1, false);
    const ir::Ref       i32  = make_int_type(32, false);
    const Type&         rty  = p.getReturnType();

    FnCtx ctx;
    ctx.name_prefix = "randseq." + std::string(p.name) + ".step.";
    ctx.invoking_scope = hier_name();
    ctx.is_task     = rs.is_task;
    ctx.in_randseq  = true;
    ctx.fork_refs      = rs.fork_refs;
    const Restore<DefaultScope>            no_default(default_scope_, {});
    const FnScope                          fn_scope(*this, &ctx);
    hir::Builder                             b(module_, this);
    std::vector<ir::Ref>                   param_types;
    std::vector<ir::ArgDir>                arg_dirs;

    if (rs.this_var != nullptr) {
        param_types.push_back(rs.this_class);
        arg_dirs.push_back(ir::ArgDir::In);
        ctx.this_local = fn_local(*rs.this_var);
        ctx.has_this   = true;
        ctx.this_class = rs.this_class;
        ctx.this_var   = rs.this_var;
    }
    param_types.push_back(bit1);
    arg_dirs.push_back(ir::ArgDir::Out);
    ctx.randseq_abort = anon_local(bit1);
    if (!rty.isVoid()) {
        const ir::Ref rref = lower_type(rty);
        // A container result rides the same output formal as any other: the
        // backend passes the handle pointer and deep-copies the callee's frame
        // handle back out.
        param_types.push_back(rref);
        arg_dirs.push_back(ir::ArgDir::Out);
        ctx.randseq_result     = anon_local(rref);
        ctx.randseq_result_ty  = rref;
        ctx.randseq_has_result = true;
    }
    param_types.push_back(i32);
    arg_dirs.push_back(ir::ArgDir::In);
    const uint32_t rule_in = anon_local(i32);
    param_types.push_back(i32);
    arg_dirs.push_back(ir::ArgDir::In);
    const uint32_t pos_in = anon_local(i32);
    param_types.push_back(bit1);
    arg_dirs.push_back(ir::ArgDir::Out);
    ctx.randseq_stop     = anon_local(bit1);
    ctx.randseq_has_stop = true;
    // Every declared formal is a REFERENCE to the driver's activation cell, not
    // a per-call copy: `step` is entered once per unit, so a copy would lose an
    // `input` the body mutated and would repeat an `output` copy-out at every
    // unit. bind_rand_join_formal set the cells up.
    declare_rand_join_formals(p, rs, ctx, param_types, arg_dirs);
    // Then the rule variables, in rand_join_rule_vars' order. Registering each
    // symbol against its ref formal is all it takes: value_lvalue resolves a
    // reference to one straight to the formal's slot, so gen_rule's ordinary
    // machinery below reads and writes the driver's cell with no special case.
    std::vector<const VariableSymbol*> rule_var_syms;
    rand_join_rule_vars(p, rule_var_syms);
    for (const VariableSymbol* vs : rule_var_syms) {
        param_types.push_back(lower_type(vs->getType()));
        arg_dirs.push_back(ir::ArgDir::Ref);
        fn_local(*vs);
    }
    declare_capture_formals(rs, ctx, param_types, arg_dirs);

    const hir::Builder::Mark  body_mark = b.mark();
    std::optional<LowerError> failure;
    try {
        const ir::Index zero = b.constant(module_.pool.put_int(bit1, 0), l);
        b.assign(b.local(ctx.randseq_abort, bit1, l), zero, l);
        b.assign(b.local(ctx.randseq_stop, bit1, l), zero, l);
        const ir::Index rule_val = b.load(b.local(rule_in, i32, l), l);
        const ir::Place pos_lv   = b.local(pos_in, i32, l);
        gen_step_rules(rs, p.getRules(), 0, rule_val, pos_lv, i32, b);
    } catch (const LowerError& e) {
        b.rollback(body_mark);
        failure = e;
    }
    b.ret_void(l);
    module_.set_function(id,
                         ir::Function{ .name        = "randseq." + std::string(p.name) + ".step",
                                       .return_type = module_.pool.void_type,
                                       .param_types = std::move(param_types),
                                       .arg_dirs    = std::move(arg_dirs),
                                       .is_task     = rs.is_task,
                                       .ir          = b.finish(),
                                       .local_types = std::move(ctx.local_types) });
    if (failure) {
        throw *failure;
    }
}

// `switch ($rule)` as a Cond chain: both indices are small syntactic counts, so
// a chain costs less than a jump table's key packing.
void Lowerer::gen_step_rules(const RandSeqCtx&             rs,
                             std::span<const RsProd::Rule> rules,
                             size_t                        r,
                             ir::Index                     rule_val,
                             ir::Place                     pos_lv,
                             ir::Ref                       i32,
                             hir::Builder&                 b) {
    if (r == rules.size()) {
        return;
    }
    const ir::SourceLoc l = to_source_loc(rules[r].ruleBlock->location);
    const ir::Index     pred =
      b.binary(hir::Inst::Tag::Eq, rule_val, b.constant(module_.pool.put_int(i32, static_cast<int64_t>(r)), l), l);
    b.open_region();
    gen_step_units(rs, rules[r], 0, pos_lv, i32, b);
    const ir::ExtraSlice then_region = b.close_region();
    b.open_region();
    gen_step_rules(rs, rules, r + 1, rule_val, pos_lv, i32, b);
    const ir::ExtraSlice else_region = b.close_region();
    b.cond(pred, then_region, else_region, l);
}

void Lowerer::gen_step_units(const RandSeqCtx&   rs,
                             const RsProd::Rule& rule,
                             uint32_t            u,
                             ir::Place           pos_lv,
                             ir::Ref             i32,
                             hir::Builder&       b) {
    if (u == rand_join_units(rule)) {
        return;
    }
    const ir::SourceLoc l    = to_source_loc(rule.ruleBlock->location);
    const ir::Index     pos  = b.load(pos_lv, l);
    const ir::Index     unit = b.constant(module_.pool.put_int(i32, static_cast<int64_t>(u)), l);
    const ir::Index     pred = b.binary(hir::Inst::Tag::Eq, pos, unit, l);
    b.open_region();
    // The rule's result variables are ref formals over the driver's cells, so
    // they are already declared and already initialized: map the names without
    // giving them storage of their own.
    const RandSeqRuleVars vars = rule_vars(rule, /*declare=*/false, b);
    if (u < rule.prods.size()) {
        gen_prod(*rule.prods[u], rs, vars, b);
    } else {
        gen_code_block(*rule.codeBlock, b);
    }
    const ir::ExtraSlice then_region = b.close_region();
    b.open_region();
    gen_step_units(rs, rule, u + 1, pos_lv, i32, b);
    const ir::ExtraSlice else_region = b.close_region();
    b.cond(pred, then_region, else_region, l);
}

// One activation of a production: pick a rule, then generate it.
void Lowerer::gen_production(const RsProd& p, const RandSeqCtx& rs, hir::Builder& b) {
    const std::span<const RsProd::Rule> rules = p.getRules();
    if (rules.empty()) {
        return;
    }
    if (rules.size() == 1) {
        // No alternative to weigh, so no weight expression is evaluated and no
        // random value is drawn: LRM 18.17.1 makes a weight meaningful only
        // between alternatives, and draw counts are observable (they shift every
        // later value in the process's stream).
        gen_rule(rules[0], rs, b);
        return;
    }
    gen_weighted_rules(p, rules, b, [&](size_t k, hir::Builder& bb) { gen_rule(rules[k], rs, bb); });
}

// Everything one rule generates, in order: its prods left to right, then the
// weight clause's trailing code block. That order is forced by LRM 18.17.7's
// GenQueue example, whose weight-clause block reads the result of a production
// in the same rule's list.
void Lowerer::gen_rule(const RsProd::Rule& rule, const RandSeqCtx& rs, hir::Builder& b) {
    const RandSeqRuleVars vars = rule_vars(rule, /*declare=*/true, b);
    if (rule.isRandJoin) {
        gen_rand_join(rule, rs, vars, b);
    } else {
        for (const RsProdBase* prod : rule.prods) {
            gen_prod(*prod, rs, vars, b);
        }
    }
    if (rule.codeBlock) {
        gen_code_block(*rule.codeBlock, b);
    }
}

// A rule's implicit result variables (LRM 18.17.7) and the occurrence index of
// each production reference within it.
//
// slang synthesizes one const variable per non-void production the rule names
// and puts it in the rule block's scope. They arrive as scope members, never as
// VariableDeclStatements, so nothing else would ever declare them --
// lower_var_decl, not bare declare_storage, because the type default it writes
// is what a slot for a production the rule did NOT generate reads back. 18.17.7
// calls that value "undefined"; Table 6-7's default is a defined choice, and the
// alternative here is the frame's previous contents.
//
// `declare` is false inside a `rand join` operand's `step` body, where the
// variables are ref formals over the driver's cells and were initialized once,
// before the first unit.
Lowerer::RandSeqRuleVars Lowerer::rule_vars(const RsProd::Rule& rule, bool declare, hir::Builder& b) {
    RandSeqRuleVars vars;
    for (const Symbol& m : rule.ruleBlock->members()) {
        const auto* vs = m.as_if<VariableSymbol>();
        if (vs == nullptr) {
            continue;
        }
        if (declare) {
            lower_var_decl(*vs, b, /*force_frame=*/true);
        }
        vars.byname[vs->name] = vs;
    }
    count_rule_items(rule, vars);
    return vars;
}

// `rand join [ (expr) ] S1 S2 ...` (LRM 18.17.5): interleave the operands'
// sequences at random while preserving each one's own order.
//
// Each operand is planned once -- one call that draws its rule and reports that
// rule's depth-1 unit count -- and then advanced one unit at a time by its
// `step` entry point. The parser guarantees every operand is a plain production
// reference and that there are at least two.
//
// The optional expression is "a real number in the range of 0.0 to 1.0" fixing
// "the degree to which the length of the sequences to be interleaved affects
// the probability of selecting a sequence": 0.0 favours the shortest remaining
// sequence, 1.0 the longest, and 0.5 "does not prioritize any sequence length".
// The clause pins those three points and nothing between them, so the weight is
//
//     w_i = (K - X) * (Lmax + 1 - L_i) + X * L_i
//
// with X the expression quantized to K = 1024ths and L_i the operand's
// remaining unit count. At X = 0 that is proportional to Lmax + 1 - L_i
// (shortest first), at X = K to L_i (longest first), and at X = K/2 it collapses
// to the constant K/2 * (Lmax + 1), i.e. uniform over the eligible operands --
// exactly the three anchors, monotone in X between them, and integer-only, so
// the pick reuses the same cumulative ladder every other weighted choice here
// uses. w_i is at least 1 for an eligible operand at every X, so the total can
// only be zero when none is eligible, which the loop condition already tests.
void Lowerer::gen_rand_join(const RsProd::Rule&    rule,
                            const RandSeqCtx&      rs,
                            const RandSeqRuleVars& vars,
                            hir::Builder&          b) {
    const ir::SourceLoc l      = to_source_loc(rule.ruleBlock->location);
    const ir::Ref       i32    = make_int_type(32, false);
    const ir::Ref       u32    = make_int_type(32, false);
    const ir::Ref       bit1   = make_int_type(1, false);
    const auto          kconst = [&](int64_t v) { return b.constant(module_.pool.put_int(i32, v), l); };

    // One operand's live interleaving state. Everything the production holds
    // ACROSS its units lives here, in the driver's frame, because `step` is
    // entered once per unit and its own frame does not survive between them:
    // the declared formals (one activation's copies, LRM 18.17.7's "similar to
    // a task call") and the rule's implicit result variables.
    struct Operand {
        const RsProdItem*       item = nullptr;
        const RsProd*           prod = nullptr;
        TempCell                rule_idx; // the rule `plan` drew
        TempCell                nleft;    // units not yet generated
        TempCell                pos;      // next unit index
        TempCell                stop;     // the production returned; drop the rest
        std::optional<TempCell> result;
        std::vector<ir::Place>   formals;  // one place per declared formal
        std::vector<ir::Place>   rulevars; // one place per (rule, result variable)
        std::vector<CopyOutArg> outs;     // output / inout copy-backs, run once at the end
        std::vector<RandJoinBox> unbox;    // boxed output / inout formals, copied back first
    };
    std::vector<Operand> ops;
    ops.reserve(rule.prods.size());
    for (const RsProdBase* prod : rule.prods) {
        if (prod->kind != RsProdKind::Item) {
            internal_error("internal: a randsequence rand join operand is not a production reference");
        }
        const RsProdItem& item = prod->as<RsProdItem>();
        if (item.target == nullptr) {
            return; // an unresolved operand; slang already diagnosed it
        }
        Operand op;
        op.item     = &item;
        op.prod     = item.target;
        op.rule_idx = make_temp_cell(i32, "rj_rule");
        op.nleft    = make_temp_cell(i32, "rj_left");
        op.pos      = make_temp_cell(i32, "rj_pos");
        op.stop     = make_temp_cell(bit1, "rj_stop");
        if (!op.prod->getReturnType().isVoid()) {
            op.result = make_temp_cell(lower_type(op.prod->getReturnType()), "rj_res");
        }
        ops.push_back(std::move(op));
    }

    // The activation state, set up once, before any unit runs.
    for (Operand& op : ops) {
        if (op.item->args.size() != op.prod->arguments.size()) {
            internal_error("internal: randsequence production argument count mismatch"); // slang binds them.
        }
        for (size_t k = 0; k < op.prod->arguments.size(); k++) {
            const FormalArgumentSymbol& fa = *op.prod->arguments[k];
            op.formals.push_back(
              bind_rand_join_formal(fa, *op.item->args[k], rs.fork_refs.contains(&fa), op.outs, op.unbox, b, l));
        }
        // LRM 18.17.7's implicit result variables. Default-initialized here and
        // not per unit: a slot written by one unit is read by a later one, and a
        // slot for a production the rule did not generate keeps the type default
        // (18.17.7's "undefined value").
        std::vector<const VariableSymbol*> rvs;
        rand_join_rule_vars(*op.prod, rvs);
        for (const VariableSymbol* vs : rvs) {
            const ir::Ref   vty = lower_type(vs->getType());
            const ir::Place cell = is_agg_abi_ref(vty) ? make_canonical_agg_temp(vty, b, l) : make_arg_temp(vty, b, l);
            emit_default_init(cell, vty, b, l);
            op.rulevars.push_back(cell);
        }
    }

    // Plan every operand up front, left to right.
    for (const Operand& op : ops) {
        const RandSeqCtx::Steps& st = rs.steps.at(op.prod);
        std::vector<ir::Operand> args;
        if (rs.this_var != nullptr) {
            args.push_back(this_handle(b, l));
        }
        args.push_back(op.rule_idx.lv(b, l));
        args.push_back(op.nleft.lv(b, l));
        args.insert(args.end(), op.formals.begin(), op.formals.end());
        push_capture_args(rs, args, b, l);
        if (rs.is_task) {
            b.task_call(st.plan, args, l);
        } else {
            b.call(st.plan, args, l);
        }
        const ir::Place pos_lv   = op.pos.lv(b, l);
        const ir::Index pos_init = kconst(0);
        b.assign(pos_lv, pos_init, l);
        const ir::Place stop_lv   = op.stop.lv(b, l);
        const ir::Index stop_init = b.constant(module_.pool.put_int(bit1, 0), l);
        b.assign(stop_lv, stop_init, l);
    }

    const ir::Index bias = rand_join_bias(rule, i32, b, l);

    // while (any operand has units left)
    b.open_region();
    const ir::Index first_left = b.load(ops[0].nleft.lv(b, l), l);
    const ir::Index first_zero = kconst(0);
    ir::Index       any        = b.binary(hir::Inst::Tag::SGt, first_left, first_zero, l);
    for (size_t i = 1; i < ops.size(); i++) {
        const ir::Index left = b.load(ops[i].nleft.lv(b, l), l);
        const ir::Index zero = kconst(0);
        const ir::Index busy = b.binary(hir::Inst::Tag::SGt, left, zero, l);
        any                  = b.binary(hir::Inst::Tag::Bor, any, busy, l);
    }
    const ir::ExtraSlice cond_region = b.close_region();

    b.open_region();
    // Lmax over the remaining lengths, then the per-operand weight above.
    ir::Index lmax = b.load(ops[0].nleft.lv(b, l), l);
    for (size_t i = 1; i < ops.size(); i++) {
        const ir::Index cur = b.load(ops[i].nleft.lv(b, l), l);
        lmax                = b.select(b.binary(hir::Inst::Tag::SGt, cur, lmax, l), cur, lmax, l);
    }
    const ir::Index        span = b.binary(hir::Inst::Tag::Add, lmax, kconst(1), l);
    const ir::Index        kmx  = kconst(kRandJoinScale);
    std::vector<ir::Index> weights;
    weights.reserve(ops.size());
    for (const Operand& op : ops) {
        const ir::Index left     = b.load(op.nleft.lv(b, l), l);
        const ir::Index inv_bias = b.binary(hir::Inst::Tag::Sub, kmx, bias, l);
        const ir::Index gap      = b.binary(hir::Inst::Tag::Sub, span, left, l);
        const ir::Index shortw   = b.binary(hir::Inst::Tag::Mul, inv_bias, gap, l);
        const ir::Index longw    = b.binary(hir::Inst::Tag::Mul, bias, left, l);
        const ir::Index w        = b.binary(hir::Inst::Tag::Add, shortw, longw, l);
        const ir::Index has_left = b.binary(hir::Inst::Tag::SGt, left, kconst(0), l);
        const ir::Index none     = kconst(0);
        const ir::Index weight   = b.select(has_left, w, none, l);
        weights.push_back(b.convert(weight, u32, false, l));
    }
    ir::Index sum = weights[0];
    for (size_t i = 1; i < weights.size(); i++) {
        sum = b.binary(hir::Inst::Tag::Add, sum, weights[i], l);
    }
    const ir::Index top  = b.binary(hir::Inst::Tag::Sub, sum, b.constant(module_.pool.put_int(u32, 1), l), l);
    const ir::Index low  = b.constant(module_.pool.put_int(u32, 0), l);
    const ir::Index draw = b.urandom_range(top, low, l);
    gen_rand_join_arm(ops, 0, b.constant(module_.pool.put_int(u32, 0), l), draw, weights, u32, rs, vars, b, l);
    const ir::ExtraSlice body_region = b.close_region();

    b.open_region();
    const ir::ExtraSlice step_region = b.close_region();
    b.loop(cond_region, any, body_region, step_region, /*bottom_test*/ false, l);

    // One copy-out per output / inout formal, after the last unit: the
    // production's activation spans the whole interleaving, so LRM 18.17.7's
    // "similar to a task call" puts its completion here and not at each unit. A
    // boxed formal's value is in its box, so the cell is brought up to date first.
    for (const Operand& op : ops) {
        for (const RandJoinBox& bx : op.unbox) {
            const ir::Place box = box_field_lvalue(b.load(bx.handle, l), bx.cls, b, l);
            emit_place_copy(bx.cell, box, bx.type, b, l);
        }
        emit_call_copyouts(op.outs, b, l);
    }
}

// One declared formal of an interleaved production, bound to storage that
// outlives a single unit (LRM 18.17.5 with 18.17.7). Returns the lvalue the
// `plan` and `step` calls pass, which is why every declared formal of those two
// entry points is an ArgDir::Ref: the callee reads and writes the one copy the
// whole activation shares, exactly as a plain production's frame slot does.
//
// A `ref` formal aliases the actual itself, materialized once here so an index
// expression inside it is evaluated once (13.5.2 with 18.17.7's once-only rule).
// Everything else takes a driver-frame cell: copied in for `input` / `inout`,
// default-initialized for `output`, and recorded in `outs` for the single
// copy-back the caller runs after the interleaving finishes.
//
// A formal a fork child of the block captures (`boxed`) is passed as a second cell
// holding the activation's box, initialized from the first, so a child forked by
// one unit shares the variable with every later unit. An `output` / `inout` one
// is listed in `unbox` so the box is copied back into the cell before the copy-out.
ir::Place Lowerer::bind_rand_join_formal(const FormalArgumentSymbol& fa,
                                         const Expression&           actual_expr,
                                         bool                        boxed,
                                         std::vector<CopyOutArg>&    outs,
                                         std::vector<RandJoinBox>&   unbox,
                                         hir::Builder&               b,
                                         ir::SourceLoc               l) {
    const auto dir = fa.direction;
    if (dir == slang::ast::ArgumentDirection::Ref) {
        return lower_ref_actual(actual_expr, b);
    }
    const ir::Ref pty = lower_type(fa.getType());
    const bool    agg = is_agg_abi_ref(pty);
    // slang models an output / inout actual as an AssignmentExpression whose
    // left side is the caller lvalue; unwrap it to the bound expression.
    const Expression* actual = &actual_expr;
    if (actual->kind == ExpressionKind::Assignment) {
        actual = &actual->as<AssignmentExpression>().left();
    }
    const ir::Place cell = agg ? make_canonical_agg_temp(pty, b, l) : make_arg_temp(pty, b, l);
    if (dir == slang::ast::ArgumentDirection::Out) {
        // Not seeded from the caller (LRM 13.5.1); the type default is what an
        // ordinary callee's frame slot would hold at entry.
        emit_default_init(cell, pty, b, l);
    } else if (agg) {
        const Expression& src = unwrap_conversion(*actual);
        if (is_struct_lvalue_shape(src)) {
            emit_agg_copy(cell, lower_lvalue(src, b, Access::Read), pty, b, l);
        } else {
            emit_agg_store(cell, pty, src, b, l);
        }
    } else if (is_handle_ref(pty)) {
        emit_container_store(cell, pty, *actual, b, l);
    } else if (is_string_ref(pty)) {
        b.assign(cell, lower_expr(*actual, b), l);
    } else {
        b.assign(cell, coerce(lower_expr(*actual, b), *actual->type, pty, b, l), l);
    }
    if (dir != slang::ast::ArgumentDirection::In) {
        outs.push_back(CopyOutArg{ cell, actual, &fa.getType(), default_scope_ });
    }
    if (!boxed) {
        return cell;
    }
    const ir::Ref   cls    = box_class_for(fa, pty);
    const ir::Place handle = make_arg_temp(cls, b, l);
    b.assign(handle, b.class_new(cls, l), l);
    emit_place_copy(box_field_lvalue(b.load(handle, l), cls, b, l), cell, pty, b, l);
    if (dir != slang::ast::ArgumentDirection::In) {
        unbox.push_back({ cell, handle, cls, pty });
    }
    return handle;
}

// Every implicit result variable of every rule of `p`, in rule order then
// declaration order (LRM 18.17.7). For an interleaved production these cannot be
// frame locals of `step`: one is written by the unit that generates the
// production and read by a later unit of the same rule, with other sequences'
// units in between. The driver owns them and passes each by reference, in this
// order, which build_production_step's formal list mirrors.
void Lowerer::rand_join_rule_vars(const RsProd& p, std::vector<const VariableSymbol*>& out) {
    for (const RsProd::Rule& rule : p.getRules()) {
        for (const Symbol& m : rule.ruleBlock->members()) {
            if (const auto* vs = m.as_if<VariableSymbol>()) {
                out.push_back(vs);
            }
        }
    }
}

ir::Index Lowerer::rand_join_bias(const RsProd::Rule& rule, ir::Ref i32, hir::Builder& b, ir::SourceLoc l) {
    if (rule.randJoinExpr == nullptr) {
        return b.constant(module_.pool.put_int(i32, kRandJoinScale / 2), l);
    }
    const ir::SourceLoc el = loc(*rule.randJoinExpr);
    const ir::Index     rv =
      coerce(lower_expr(*rule.randJoinExpr, b), *rule.randJoinExpr->type, module_.pool.real_type, b, el);
    const ir::Index scaled =
      b.binary(hir::Inst::Tag::FMul,
               rv,
               b.constant(module_.pool.put_real(module_.pool.real_type, static_cast<double>(kRandJoinScale)), el),
               el);
    const ir::Index q  = b.float_cvt(hir::Inst::Tag::FtoITrunc, scaled, i32, el);
    const ir::Index lo = b.constant(module_.pool.put_int(i32, 0), el);
    const ir::Index hi = b.constant(module_.pool.put_int(i32, kRandJoinScale), el);
    // An out-of-range expression is not diagnosed by slang (it only requires a
    // numeric type), and 18.17.5 gives no behaviour for one; clamping keeps the
    // weights non-negative, which the ladder needs.
    const ir::Index c1 = b.select(b.binary(hir::Inst::Tag::SLt, q, lo, el), lo, q, el);
    return b.select(b.binary(hir::Inst::Tag::SGt, c1, hi, el), hi, c1, el);
}

// Replays createRuleVariables' counting walk (slang's MemberSymbols.cpp) to
// number each syntactic production reference within its rule: the k-th
// reference to a non-void production P writes P[k], 1-based, or the scalar P
// when the rule names P once (LRM 18.17.7). slang records no such mapping.
//
// Walks the SYNTAX for a case production, because a `default` item's position
// among the standard ones is not recoverable from CaseProd -- it is held apart,
// in `defaultItem`, while createRuleVariables counts it where it was written.
void Lowerer::count_rule_items(const RsProd::Rule& rule, RandSeqRuleVars& vars) {
    const auto bump = [&](const RsProdItem& it) {
        if (it.target == nullptr || it.target->getReturnType().isVoid()) {
            return;
        }
        vars.occ[&it] = ++vars.total[it.target];
    };
    const slang::syntax::SyntaxNode* syn  = rule.ruleBlock->getSyntax();
    const auto*                      rsyn = syn != nullptr ? syn->as_if<slang::syntax::RsRuleSyntax>() : nullptr;
    size_t                           k    = 0;
    for (const RsProdBase* prod : rule.prods) {
        const slang::syntax::SyntaxNode* psyn =
          (rsyn != nullptr && k < rsyn->prods.size()) ? rsyn->prods[k] : nullptr;
        k++;
        switch (prod->kind) {
            case RsProdKind::Item:
                bump(prod->as<RsProdItem>());
                break;
            case RsProdKind::CodeBlock:
                break;
            case RsProdKind::IfElse: {
                const auto& ie = prod->as<RsProd::IfElseProd>();
                bump(ie.ifItem);
                if (ie.elseItem) {
                    bump(*ie.elseItem);
                }
                break;
            }
            case RsProdKind::Repeat:
                // Counted once however many times it runs: LRM 18.17.7 Example 2
                // declares `int C;` scalar for `repeat(5) C`, so every iteration
                // overwrites one slot and the readable value is the last.
                bump(prod->as<RsProd::RepeatProd>().item);
                break;
            case RsProdKind::Case: {
                const auto& cp = prod->as<RsProd::CaseProd>();
                const auto* cs = psyn != nullptr ? psyn->as_if<slang::syntax::RsCaseSyntax>() : nullptr;
                if (cs == nullptr) {
                    for (const RsProd::CaseItem& ci : cp.items) {
                        bump(ci.item);
                    }
                    if (cp.defaultItem) {
                        bump(*cp.defaultItem);
                    }
                    break;
                }
                size_t si          = 0;
                bool   did_default = false;
                for (const slang::syntax::RsCaseItemSyntax* ci : cs->items) {
                    if (ci->kind == slang::syntax::SyntaxKind::DefaultRsCaseItem) {
                        // slang keeps only the first default; the parser already
                        // reported the rest (MultipleDefaultCases).
                        if (!did_default && cp.defaultItem) {
                            bump(*cp.defaultItem);
                            did_default = true;
                        }
                        continue;
                    }
                    if (si < cp.items.size()) {
                        bump(cp.items[si++].item);
                    }
                }
                break;
            }
        }
    }
}

void Lowerer::gen_prod(const RsProdBase& prod, const RandSeqCtx& rs, const RandSeqRuleVars& vars, hir::Builder& b) {
    switch (prod.kind) {
        case RsProdKind::Item:
            gen_prod_item(prod.as<RsProdItem>(), rs, vars, b);
            return;
        case RsProdKind::CodeBlock:
            gen_code_block(prod.as<RsProd::CodeBlockProd>(), b);
            return;
        case RsProdKind::IfElse: {
            // LRM 18.17.2. The condition is an ordinary boolean, evaluated once.
            const auto&         ie = prod.as<RsProd::IfElseProd>();
            const ir::SourceLoc el = loc(*ie.expr);
            const ir::Index     c  = lower_predicate(*ie.expr, b);
            b.open_region();
            gen_prod_item(ie.ifItem, rs, vars, b);
            const ir::ExtraSlice then_region = b.close_region();
            b.open_region();
            if (ie.elseItem) {
                gen_prod_item(*ie.elseItem, rs, vars, b);
            }
            const ir::ExtraSlice else_region = b.close_region();
            b.cond(c, then_region, else_region, el);
            return;
        }
        case RsProdKind::Repeat: {
            // LRM 18.17.4: the count is evaluated once, then the production is
            // generated that many times. The loop is synthesized here, so
            // the loop depth is deliberately NOT raised -- "the repeat production
            // statement itself cannot be terminated prematurely. A break statement
            // will terminate the entire randsequence block." A negative count runs
            // zero times; 18.17.4 requires a non-negative one.
            const auto&         rp        = prod.as<RsProd::RepeatProd>();
            const ir::SourceLoc el        = loc(*rp.expr);
            const ir::Ref       ty        = lower_type(*rp.expr->type);
            const TempCell      bound     = make_temp_cell(ty, "rs_repeat_bound");
            const TempCell      counter   = make_temp_cell(ty, "rs_repeat_count");
            const ir::Place     bound_lv  = bound.lv(b, el);
            const ir::Index     bound_val = lower_expr(*rp.expr, b);
            b.assign(bound_lv, bound_val, el);
            const ir::Place counter_lv = counter.lv(b, el);
            const ir::Index zero       = b.constant(module_.pool.put_int(ty, 0), el);
            b.assign(counter_lv, zero, el);

            b.open_region();
            const ir::Index      cur = b.load(counter.lv(b, el), el);
            const ir::Index      lim = b.load(bound.lv(b, el), el);
            const ir::Index      pred =
              b.binary(rp.expr->type->isSigned() ? hir::Inst::Tag::SLt : hir::Inst::Tag::ULt, cur, lim, el);
            const ir::ExtraSlice cond = b.close_region();

            b.open_region();
            gen_prod_item(rp.item, rs, vars, b);
            const ir::ExtraSlice body = b.close_region();

            b.open_region();
            const ir::Place slot = counter.lv(b, el);
            const ir::Index sc   = b.load(counter.lv(b, el), el);
            const ir::Index one  = b.constant(module_.pool.put_int(ty, 1), el);
            const ir::Index next = b.binary(hir::Inst::Tag::Add, sc, one, el);
            b.assign(slot, next, el);
            const ir::ExtraSlice step = b.close_region();

            b.loop(cond, pred, body, step, /*bottom_test*/ false, el);
            return;
        }
        case RsProdKind::Case:
            gen_case_prod(prod.as<RsProd::CaseProd>(), rs, vars, b);
            return;
    }
}

// A production code block: LRM 18.17 makes each one "an anonymous automatic
// scope", which is what its statements' ordinary declare_storage path already
// gives them inside the production's frame. slang bound the body during
// createRule, so tryGetStatement is enough.
void Lowerer::gen_code_block(const RsProd::CodeBlockProd& cb, hir::Builder& b) {
    if (const Statement* s = cb.block->tryGetStatement()) {
        lower_stmt(*s, b);
    }
}

// LRM 18.17.3: the selector is evaluated once and compared, in order, against
// each item's labels; the first match generates that item's production, and no
// match generates the default item's, or nothing. The same first-match rule as
// a procedural `case` -- lower_case itself cannot be reused because its arm
// body is a Statement, not a production.
void Lowerer::gen_case_prod(const RsProd::CaseProd& cp,
                            const RandSeqCtx&       rs,
                            const RandSeqRuleVars&  vars,
                            hir::Builder&           b) {
    const ir::SourceLoc l = loc(*cp.expr);
    // One common compare type for the selector and every label, as
    // common_case_type computes for a procedural case (LRM 12.5).
    uint32_t width = cp.expr->type->getBitWidth();
    bool     four  = cp.expr->type->isFourState();
    bool     signd = cp.expr->type->isSigned();
    for (const RsProd::CaseItem& ci : cp.items) {
        for (const Expression* e : ci.expressions) {
            width = std::max(width, e->type->getBitWidth());
            four  = four || e->type->isFourState();
            signd = signd && e->type->isSigned();
        }
    }
    const ir::Ref   ty  = make_int_type(width, four);
    const ir::Index sel = b.convert(lower_expr(*cp.expr, b), ty, signd, l);
    gen_case_arm(cp, 0, sel, ty, signd, rs, vars, b);
}

void Lowerer::gen_case_arm(const RsProd::CaseProd& cp,
                           size_t                  k,
                           ir::Index               sel,
                           ir::Ref                 ty,
                           bool                    signd,
                           const RandSeqCtx&       rs,
                           const RandSeqRuleVars&  vars,
                           hir::Builder&           b) {
    if (k == cp.items.size()) {
        if (cp.defaultItem) {
            gen_prod_item(*cp.defaultItem, rs, vars, b);
        }
        return;
    }
    const RsProd::CaseItem& ci = cp.items[k];
    const ir::SourceLoc     l  = loc(*ci.expressions[0]);
    // 18.17.3 evaluates all the item expressions, unlike a procedural `case`
    // (docs/LRM_NOTES.md, note 165).
    const ir::Index pred = match_any(
      ci.expressions,
      [&](const slang::ast::Expression& e) {
          const ir::SourceLoc el = loc(e);
          return b.binary(hir::Inst::Tag::CaseEq, sel, b.convert(lower_expr(e, b), ty, signd, el), el);
      },
      /*stop_at_match=*/false,
      b);

    b.open_region();
    gen_prod_item(ci.item, rs, vars, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    gen_case_arm(cp, k + 1, sel, ty, signd, rs, vars, b);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(pred, then_region, else_region, l);
}

// Generate one production reference: evaluate its arguments, call it, then test
// the abort flag it may have raised.
void Lowerer::gen_prod_item(const RsProdItem&      item,
                            const RandSeqCtx&      rs,
                            const RandSeqRuleVars& vars,
                            hir::Builder&          b) {
    if (item.target == nullptr) {
        return; // an unresolved production name; slang already diagnosed it
    }
    const RsProd&       target = *item.target;
    const ir::SourceLoc l      = to_source_loc(target.location);
    const auto          idit   = rs.ids.find(&target);
    if (idit == rs.ids.end()) {
        internal_error("internal: randsequence production '" + std::string(target.name) + "' has no lowered body");
    }
    if (item.args.size() != target.arguments.size()) {
        internal_error("internal: randsequence production argument count mismatch"); // slang binds them.
    }

    std::vector<ir::Operand> args;
    if (rs.this_var != nullptr) {
        args.push_back(this_handle(b, l));
    }
    args.push_back(abort_lvalue(b, l));
    // The result rides a caller temp, not the rule variable's place directly:
    // an `output` actual is a raw slot the callee writes through, and the rule
    // variable may be an element of a `[1:N]` array, which is a composed lvalue
    // rather than a slot. Same temp-then-copy-back shape build_call_args uses
    // for every ordinary output argument.
    std::optional<ir::Place> res_temp;
    ir::Ref                  res_ty = ir::Ref::Invalid;
    if (!target.getReturnType().isVoid()) {
        res_ty   = lower_type(target.getReturnType());
        res_temp = make_arg_temp(res_ty, b, l);
        args.push_back(*res_temp);
    }
    std::vector<CopyOutArg>      outs;
    const std::vector<ir::Operand> declared = build_call_args(target.arguments, item.args, outs, b, l);
    args.insert(args.end(), declared.begin(), declared.end());
    push_capture_args(rs, args, b, l);

    if (rs.is_task) {
        b.task_call(idit->second, args, l);
    } else {
        b.call(idit->second, args, l);
    }
    emit_call_copyouts(outs, b, l);
    if (res_temp) {
        // The value is the production's own return type on both sides, so
        // nothing is coerced -- a string write deep-copies the handle.
        const ir::Place place = result_slot(item, target, vars, b, l);
        emit_result_copy(place, *res_temp, res_ty, b, l);
    }
    emit_abort_check(b, l);
}

// Move a production's returned value out of the caller temp the output formal
// wrote and into the rule variable that names it (LRM 18.17.7). Place-to-place,
// so there is no expression to dispatch on: an aggregate copies whole, a
// container deep-copies its handle, everything else is a load and a store.
void Lowerer::emit_result_copy(ir::Place place, ir::Place temp, ir::Ref ty, hir::Builder& b, ir::SourceLoc l) {
    if (is_agg_abi_ref(ty)) {
        emit_agg_copy(place, temp, ty, b, l);
        return;
    }
    switch (std::get<ir::Type>(module_.pool.get(ty)).kind) {
        case ir::Type::Kind::DynArray:
        case ir::Type::Kind::Queue:
        case ir::Type::Kind::Assoc:
            b.container_copy(place, temp, l);
            return;
        default:
            b.assign(place, b.load(temp, l), l);
    }
}

// The lvalue a production passes as the `$abort` output of a production it
// calls: its own flag, which its own caller receives at return.
ir::Place Lowerer::abort_lvalue(hir::Builder& b, ir::SourceLoc l) {
    return b.local(fn_ctx_->randseq_abort, make_int_type(1, false), l);
}

// After every production call: a `break` executed anywhere below raised the
// flag, and LRM 18.17.6 ends the whole randsequence, so unwind one frame. At
// the randsequence statement itself there is nothing left to unwind and
// execution simply continues after the block.
void Lowerer::emit_abort_check(hir::Builder& b, ir::SourceLoc l) {
    if (fn_ctx_ == nullptr || !fn_ctx_->in_randseq) {
        return;
    }
    const ir::Ref bit1 = make_int_type(1, false);
    b.open_region();
    sync_capture_boxes(b, l, false);
    b.ret_void(l);
    const ir::ExtraSlice abort_region = b.close_region();
    b.open_region();
    const ir::ExtraSlice cont_region = b.close_region();
    b.cond(b.load(b.local(fn_ctx_->randseq_abort, bit1, l), l),
           abort_region,
           cont_region,
           l,
           /*unlikely=*/true);
}

// Where a non-void production's returned value lands: the rule variable slang
// synthesized for it, indexed from 1 in syntactic order of appearance when the
// rule names the production more than once (LRM 18.17.7).
ir::Place Lowerer::result_slot(const RsProdItem&      item,
                               const RsProd&          target,
                               const RandSeqRuleVars& vars,
                               hir::Builder&          b,
                               ir::SourceLoc          l) {
    const auto vit = vars.byname.find(target.name);
    const auto oit = vars.occ.find(&item);
    const auto tit = vars.total.find(&target);
    if (vit == vars.byname.end() || oit == vars.occ.end() || tit == vars.total.end()) {
        // createRuleVariables makes one variable for every non-void production a
        // rule names, so a miss is a lowering bug, not an unimplemented construct.
        internal_error("internal: randsequence production '" + std::string(target.name) +
                       "' has no result variable in its rule");
    }
    const ir::Place base = value_lvalue(*vit->second, b, l);
    if (tit->second == 1) {
        return base;
    }
    // The array is `[1:N]`, and ElemSelect indexes in declared-range coordinates.
    const ir::Ref idx_ty = make_int_type(32, false);
    return b.elem_select(
      base, b.constant(module_.pool.put_int(idx_ty, oit->second), l), lower_type(vit->second->getType()), l);
}

// Reserve the FunctionId of one of class `clt`'s two synthesized randomization
// bodies, recording the class for drain_pending_bodies. The id has to exist now
// (compute_vtable is filling the slot with it) and the body cannot be built now:
// it is built once the design's interface instances are known (see rand_pending_).
ir::FunctionId Lowerer::rand_body_id(const slang::ast::ClassType& clt,
                                     ir::Ref                      class_ref,
                                     ir::Ref                      return_type,
                                     ankerl::unordered_dense::map<const slang::ast::ClassType*, ir::FunctionId>& map) {
    const auto it = map.find(&clt);
    if (it != map.end()) {
        return it->second;
    }
    const ir::FunctionId id = module_.reserve_function(return_type);
    map[&clt]               = id;
    own_function(id, clt, &map == &randomize_fn_ ? ".randomize" : ".randops");
    if (randomize_fn_.contains(&clt) && randops_fn_.contains(&clt)) {
        rand_pending_.emplace_back(&clt, class_ref);
    }
    return id;
}

// Build the randomization and copy bodies that a call of randomize() may reach, once the
// code that makes the call is lowered outside class layout (defer_bodies_ is false). An
// ordinary method body is built when a call reaches it in the same way, so a body that
// reads a virtual interface finds the design's instances (LRM 25.9). The body is built
// here, not at the phase boundary, because the statics it reads are declared, with their
// initializers, when the body is built.
void Lowerer::ensure_class_bodies() {
    if (!defer_bodies_) {
        drain_class_bodies();
    }
}

// Build the copy thunks and randomization bodies that compute_vtable deferred. Runs from
// drain_pending_bodies, at the phase boundary, where every class has its fields and vtable
// numbering and the design's instances are recorded; a body built here can reach a further
// class, whose own bodies join the lists and are drained by the same loop. ensure_class_bodies
// also runs it, from inside another body's lowering. That body's guard (build_function,
// build_task) would turn a refusal here into a run-time stub of the other body and leave
// this body without code. So a refusal is recorded at its construct and the design is
// poisoned, as for a member of the design (recover): the design is not ok, and no backend
// sees the body. The caller's named blocks are set aside, because recover clears them.
void Lowerer::drain_class_bodies() {
    const Restore<std::vector<OpenBlock>> blocks(named_blocks_, {});
    while (!copy_pending_.empty() || !rand_pending_.empty()) {
        if (!copy_pending_.empty()) {
            const auto [clt, class_ref] = copy_pending_.back();
            copy_pending_.pop_back();
            recover([&] { build_copy_thunk(*clt, class_ref, copy_thunk_.at(clt)); });
            continue;
        }
        const auto [clt, class_ref] = rand_pending_.back();
        rand_pending_.pop_back();
        recover([&] { build_randomize_body(*clt, class_ref, randomize_fn_.at(clt)); });
        recover([&] { build_randops_body(*clt, class_ref, randops_fn_.at(clt)); });
    }
}

// The most-derived USER declaration of `pre_randomize` / `post_randomize` in
// `clt`'s chain, or null when no class in it declares one (LRM 18.6.2). slang
// synthesizes an empty built-in on every class, which is what BuiltIn filters
// out; a hook declared `extern` is a prototype member. Only this one is called:
// an override is responsible for reaching its base's with an explicit
// `super.pre_randomize()`, and where a class declares no override the walk finds
// the nearest base's declaration, which is exactly what the LRM's default
// (chaining) implementation would have run.
const SubroutineSymbol* find_rand_hook(const slang::ast::ClassType& clt, std::string_view name) {
    for (const slang::ast::ClassType* k = &clt; k != nullptr;) {
        if (const slang::ast::Symbol* m = k->find(name); m != nullptr) {
            const auto* sub = m->as_if<SubroutineSymbol>();
            if (const auto* proto = m->as_if<slang::ast::MethodPrototypeSymbol>()) {
                sub = proto->getSubroutine();
            }
            if (sub != nullptr && !sub->flags.has(slang::ast::MethodFlags::BuiltIn)) {
                return sub;
            }
        }
        const slang::ast::Type* base = k->getBaseClass();
        k = base != nullptr ? &base->getCanonicalType().as<slang::ast::ClassType>() : nullptr;
    }
    return nullptr;
}

const SubroutineSymbol& called_subroutine(const slang::ast::CallExpression& call) {
    const SubroutineSymbol&  sub = *std::get<0>(call.subroutine);
    const slang::ast::Scope* own = sub.getParentScope();
    if (sub.flags.has(slang::ast::MethodFlags::BuiltIn) && own != nullptr &&
        own->asSymbol().kind == SymbolKind::ClassType &&
        (sub.name == "pre_randomize" || sub.name == "post_randomize")) {
        if (const SubroutineSymbol* hook = find_rand_hook(own->asSymbol().as<slang::ast::ClassType>(), sub.name)) {
            return *hook;
        }
    }
    return sub;
}

void Lowerer::emit_rand_hook(const slang::ast::ClassType& clt,
                             std::string_view             name,
                             ir::Index                    self,
                             hir::Builder&                b,
                             ir::SourceLoc                l) {
    if (const SubroutineSymbol* hook = find_rand_hook(clt, name)) {
        b.call(function_id(*hook), std::array<ir::Operand, 1>{ self }, l);
    }
}

// Whether the variable is a class handle, or an array of them: what randomize()
// follows to further objects instead of assigning (LRM 18.4).
bool Lowerer::is_rand_handle(const RandProp& p) {
    return rand_shape(p.sym->getType()).leaf->isClass();
}

// The key of a random variable among those of one object, object and static variables
// being numbered apart.
uint32_t Lowerer::rand_key(uint32_t ordinal, bool shared) {
    return ordinal * 2 + (shared ? 1 : 0);
}

// Give a function of the whole design, called from any unit, its name.
void Lowerer::record_glue_function(ir::FunctionId id, std::string name) {
    if (const uint32_t seen = owners_->names["glue:" + name]++; seen != 0) {
        name += "#" + std::to_string(seen + 1);
    }
    record_function(id, ir::Owner{ .kind = ir::Owner::Kind::Glue }, std::move(name));
}

// Register a function of the steps of a randomize() call: `name(session)`, whose first
// `params` locals are its parameters, all 64 bits wide.
ir::FunctionId Lowerer::add_rand_glue(std::string          name,
                                      std::vector<ir::Ref> locals,
                                      hir::Builder&        b,
                                      ir::Ref              result,
                                      size_t               params) {
    if (result == ir::Ref::Invalid) {
        b.ret_void(ir::SourceLoc{});
        result = module_.pool.void_type;
    }
    const ir::FunctionId id = module_.reserve_function(result);
    module_.set_function(id,
                         ir::Function{ .name        = name,
                                       .return_type = result,
                                       .param_types = std::vector<ir::Ref>(params, make_int_type(64, false)),
                                       .arg_dirs    = std::vector<ir::ArgDir>(params, ir::ArgDir::In),
                                       .ir          = b.finish(),
                                       .local_types = std::move(locals) });
    record_glue_function(id, std::move(name));
    return id;
}

// `while (o = next_object()) o.$randomize(session, step); advance;` in the body of a
// function above, whose Local 0 is the session and Local 1 the object. The object
// can be of any class; `any_ref` only types its handle.
void Lowerer::emit_rand_each(ir::Ref                          any_ref,
                             uint64_t                         step,
                             slang::function_ref<ir::Index()> next_object,
                             slang::function_ref<void()>      advance,
                             hir::Builder&                    b) {
    const ir::Ref        u64 = make_int_type(64, false);
    const ir::SourceLoc  l{};
    const ir::FunctionId sig    = iface_rand_sig(any_ref, /*ops=*/false);
    const auto           object = [&] { return b.local(1, any_ref, l); };
    b.open_region();
    b.assign(object(), next_object(), l);
    const ir::Index more =
      b.binary(hir::Inst::Tag::Ne, b.load(object(), l), b.constant(module_.pool.put_int(any_ref, 0), l), l);
    const ir::ExtraSlice cond = b.close_region();
    b.open_region();
    const std::array<ir::Operand, 3> args{ b.load(object(), l),
                                           b.load(b.local(0, u64, l), l),
                                           b.constant(module_.pool.put_int(u64, step), l) };
    (void)b.call_virtual(sig, ir::kRandomizeVslot, any_ref, args, l, ir::kAnyClass);
    const ir::ExtraSlice body = b.close_region();
    b.open_region();
    advance();
    const ir::ExtraSlice next = b.close_region();
    b.loop(cond, more, body, next, /*bottom_test=*/false, l);
}

// `$rand.check(session)`: before an object's pre_randomize, ask each object on the
// path to it what the handle leading on holds now (LRM 18.6.2: a hook can change it).
ir::FunctionId Lowerer::rand_check(ir::Ref any_ref) {
    if (rand_check_) {
        return *rand_check_;
    }
    const ir::Ref       u64 = make_int_type(64, false);
    const ir::SourceLoc l{};
    hir::Builder        b(module_, this);
    emit_rand_each(
      any_ref,
      kRandStepHolds,
      [&] {
          const std::array<ir::Operand, 1> session{ b.load(b.local(0, u64, l), l) };
          return b.rand_query(ir::RandOp::Ask, session, any_ref, l);
      },
      [] {},
      b);
    rand_check_ = add_rand_glue("$rand.check", { u64, any_ref }, b);
    return *rand_check_;
}

// `$rand.gather(session)`: the first half of a randomize() call, which finds its
// objects and runs their pre_randomize (LRM 18.6.2), in loops, so that no depth of
// handles recurses:
//
//   do { while (o = next) o.visit; } while (another walk);
ir::FunctionId Lowerer::rand_gather(ir::Ref any_ref) {
    if (rand_gather_) {
        return *rand_gather_;
    }
    const ir::Ref       u64 = make_int_type(64, false);
    const ir::SourceLoc l{};
    hir::Builder        b(module_, this);
    const auto          query = [&](ir::RandOp op, ir::Ref type) {
        const std::array<ir::Operand, 1> session{ b.load(b.local(0, u64, l), l) };
        return b.rand_query(op, session, type, l);
    };
    b.open_region();
    const ir::Index again =
      b.binary(hir::Inst::Tag::Ne, query(ir::RandOp::Rewalk, u64), b.constant(module_.pool.put_int(u64, 0), l), l);
    const ir::ExtraSlice cond = b.close_region();
    b.open_region();
    emit_rand_each(any_ref, kRandStepVisit, [&] { return query(ir::RandOp::Next, any_ref); }, [] {}, b);
    const ir::ExtraSlice walk = b.close_region();
    b.open_region();
    const ir::ExtraSlice step = b.close_region();
    b.loop(cond, again, walk, step, /*bottom_test=*/true, l);
    rand_gather_ = add_rand_glue("$rand.gather", { u64, any_ref }, b);
    return *rand_gather_;
}

// `$rand.finish(session)`: the second half, over the objects gathered:
//
//   for (o of the call) o.assign;
//   for (o of the call) o.post;
ir::FunctionId Lowerer::rand_finish(ir::Ref any_ref) {
    if (rand_finish_) {
        return *rand_finish_;
    }
    const ir::Ref       u64 = make_int_type(64, false);
    const ir::SourceLoc l{};
    hir::Builder        b(module_, this);
    const auto          word  = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto          index = [&] { return b.local(2, u64, l); };
    for (const uint64_t step : { kRandStepAssign, kRandStepPost }) {
        b.assign(index(), word(0), l);
        emit_rand_each(
          any_ref,
          step,
          [&] {
              const std::array<ir::Operand, 2> args{ b.load(b.local(0, u64, l), l), b.load(index(), l) };
              return b.rand_query(ir::RandOp::At, args, any_ref, l);
          },
          [&] { b.assign(index(), b.binary(hir::Inst::Tag::Add, b.load(index(), l), word(1), l), l); },
          b);
    }
    rand_finish_ = add_rand_glue("$rand.finish", { u64, any_ref, u64 }, b);
    return *rand_finish_;
}

// `$rand.solve(session, first) -> int`: between the two, the constraints of every object
// gathered from the `first` on, before any value is stored:
//
//   for (o of the call) if (!o.solve) return 0;
//   return 1;
ir::FunctionId Lowerer::rand_solve(ir::Ref any_ref) {
    if (rand_solve_) {
        return *rand_solve_;
    }
    const ir::Ref        u64 = make_int_type(64, false);
    const ir::Ref        i32 = make_int_type(32, false);
    const ir::SourceLoc  l{};
    const ir::FunctionId sig = iface_rand_sig(any_ref, /*ops=*/false);
    hir::Builder         b(module_, this);
    const auto           word    = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto           result  = [&](uint64_t v) { return b.constant(module_.pool.put_int(i32, v), l); };
    const auto           session = [&] { return b.load(b.local(0, u64, l), l); };
    const auto           index   = [&] { return b.local(1, u64, l); }; // from the parameter `first`
    const auto           object  = [&] { return b.local(2, any_ref, l); };
    b.open_region();
    const std::array<ir::Operand, 2> at{ session(), b.load(index(), l) };
    b.assign(object(), b.rand_query(ir::RandOp::At, at, any_ref, l), l);
    const ir::Index more =
      b.binary(hir::Inst::Tag::Ne, b.load(object(), l), b.constant(module_.pool.put_int(any_ref, 0), l), l);
    const ir::ExtraSlice cond = b.close_region();
    b.open_region();
    const std::array<ir::Operand, 3> args{ b.load(object(), l), session(), word(kRandStepSolve) };
    const ir::Index ok = ir::as_value(b.call_virtual(sig, /*slot=*/0, any_ref, args, l, ir::kAnyClass));
    b.open_region();
    b.ret(result(0), l);
    const ir::ExtraSlice failed = b.close_region();
    b.open_region();
    const ir::ExtraSlice solved = b.close_region();
    b.cond(b.binary(hir::Inst::Tag::Eq, ok, result(0), l), failed, solved, l);
    const ir::ExtraSlice body = b.close_region();
    b.open_region();
    b.assign(index(), b.binary(hir::Inst::Tag::Add, b.load(index(), l), word(1), l), l);
    const ir::ExtraSlice step = b.close_region();
    b.loop(cond, more, body, step, /*bottom_test=*/false, l);
    b.ret(result(1), l);
    rand_solve_ = add_rand_glue("$rand.solve", { u64, u64, any_ref }, b, i32, /*params=*/2);
    return *rand_solve_;
}

// The order of a randomize() call over the objects of `session` (LRM 18.6.2, 18.6.3): every
// pre_randomize, the solve, then, only where that succeeded, the assignments and every
// post_randomize.
ir::Index Lowerer::emit_rand_call(ir::Ref                                         any_ref,
                                  ir::Index                                       session,
                                  slang::function_ref<std::optional<ir::Index>()> solve,
                                  slang::function_ref<void()>                     assign,
                                  hir::Builder&                                   b,
                                  ir::SourceLoc                                   l) {
    const std::array<ir::Operand, 1> token{ session };
    b.call(rand_gather(any_ref), token, l);
    const std::optional<ir::Index> solved = solve();
    const ir::Ref                  i32    = make_int_type(32, false);
    const auto                     store  = [&] {
        assign();
        b.call(rand_finish(any_ref), token, l);
    };
    if (solved) {
        const ir::Index none = b.constant(module_.pool.put_int(i32, 0), l);
        b.open_region();
        store();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(b.binary(hir::Inst::Tag::Ne, *solved, none, l), then_region, else_region, l);
    } else {
        store();
    }
    return solved ? *solved : b.constant(module_.pool.put_int(i32, 1), l);
}

void Lowerer::emit_alias_rows(ir::Place                                       at,
                              const RandShape&                                shape,
                              slang::function_ref<void(ir::Place, ir::Index)> offer,
                              hir::Builder&                                   b,
                              ir::SourceLoc                                   l) {
    const ir::Ref u64  = make_int_type(64, false);
    const auto    word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    if (shape.dims.size() < 2) {
        offer(at, word(0));
        return;
    }
    // Of several dimensions, each innermost row, in the order that numbers the elements.
    const TempCell first = make_temp_cell(u64, "rand_row");
    b.assign(first.lv(b, l), word(0), l);
    const std::function<void(ir::Place, size_t)> rows = [&](ir::Place outer, size_t dim) {
        if (dim + 1 == shape.dims.size()) {
            const ir::Index from = b.load(first.lv(b, l), l);
            offer(outer, from);
            const ir::Index width = word(shape.dims[dim].range->width());
            b.assign(first.lv(b, l), b.binary(hir::Inst::Tag::Add, from, width, l), l);
            return;
        }
        emit_elem_loop(
          outer,
          lower_type(*shape.dims[dim].array),
          b,
          l,
          [&](ir::Place row, ir::Index) { rows(row, dim + 1); },
          ElemWalk::Lowest);
    };
    rows(at, 0);
}

ir::FunctionId Lowerer::rand_alias(ir::Ref any_ref) {
    if (rand_alias_) {
        return *rand_alias_;
    }
    const ir::Ref       u64 = make_int_type(64, false);
    const ir::SourceLoc l{};
    hir::Builder        b(module_, this);
    const auto          word  = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto          index = [&] { return b.local(2, u64, l); };
    b.assign(index(), word(0), l);
    emit_rand_each(
      any_ref,
      kRandStepAlias,
      [&] {
          const std::array<ir::Operand, 2> args{ b.load(b.local(0, u64, l), l), b.load(index(), l) };
          return b.rand_query(ir::RandOp::At, args, any_ref, l);
      },
      [&] { b.assign(index(), b.binary(hir::Inst::Tag::Add, b.load(index(), l), word(1), l), l); },
      b);
    rand_alias_ = add_rand_glue("$rand.alias", { u64, any_ref, u64 }, b);
    return *rand_alias_;
}

// `$rand.drive(session) -> int`: all of a randomize() call over the objects of its session.
// It returns 0 if the constraints of the objects cannot be satisfied, else 1 (LRM 18.6.3).
ir::FunctionId Lowerer::rand_driver(ir::Ref any_ref) {
    if (rand_driver_) {
        return *rand_driver_;
    }
    const ir::Ref        u64 = make_int_type(64, false);
    const ir::Ref        i32 = make_int_type(32, false);
    const ir::SourceLoc  l{};
    hir::Builder         b(module_, this);
    const ir::Index      session = b.load(b.local(0, u64, l), l);
    const auto           solve   = [&]() -> std::optional<ir::Index> {
        if (!design_solves()) {
            return std::nullopt;
        }
        const std::array<ir::Operand, 2> all{ session, b.constant(module_.pool.put_int(u64, 0), l) };
        return ir::as_value(b.call(rand_solve(any_ref), all, l));
    };
    b.ret(emit_rand_call(any_ref, session, solve, [] {}, b, l), l);
    rand_driver_ = add_rand_glue("$rand.drive", { u64 }, b, i32);
    return *rand_driver_;
}

// Build `clt`'s `$randomize(this, session, step) -> int` (LRM 18.4). A call works on
// every object its rand handles reach (LRM 18.5.8), in a session the runtime keeps
// (runtime/Randomize.cpp), and each step of it runs here for one object:
//
//  - Start / StartNamed, from the call site: an object of a class without rand
//    handles is all there is to the call, which is done here. Otherwise a session
//    is begun and `$rand.drive` runs the other steps over its objects. With
//    StartNamed, `session` is the address of the table of the names.
//  - Visit: pre_randomize (LRM 18.6.2), then the handles to follow.
//  - Holds: what one handle holds now, to check a path after hooks.
//  - Assign: the object's variables, drawn from the generator of the called object.
//  - Post: post_randomize.
//
// A call with inline constraints (LRM 18.7) is run by its call site, which also asks for
// Bind (give the session this object's generator), Active (whether a variable is random in
// the call), Describe (the class's parts of the solve) and SolveDescribed.
//
// `randomize(x, y)` and `randomize(null)` name "the complete set of random variables"
// (LRM 18.11) of the called object, whatever rand_mode says. They have a session too,
// which holds the names. A static variable they leave out is left out of the whole
// call: its rand_mode is one for all objects (LRM 18.8).
//
// Assign stores the active variables: the values of a solve for those that a constraint
// reads, and a draw for the rest.
void Lowerer::build_randomize_body(const slang::ast::ClassType& clt, ir::Ref class_ref, ir::FunctionId id) {
    const DeclScope     decl(*this, clt.getParentScope());
    const ir::SourceLoc l   = to_source_loc(clt.location);
    const ir::Ref       u64 = make_int_type(64, false);
    const ir::Ref       i32 = make_int_type(32, false);
    MethodFrame         frame(*this, class_ref, { u64, u64 });
    hir::Builder        b(module_, this);
    // A copy: a static property's initializer is lowered where the property is
    // first declared, which can be in this body, and can lay out a class and so
    // grow class_rand_.
    const ClassRand rd     = class_rand_.at(&clt);
    if (!rd.blocks.empty() && !design_solves()) {
        internal_error("internal: a class with constraint blocks in a design found to have none");
    }
    const auto      finish = [&] {
        b.ret(b.constant(module_.pool.put_int(i32, 1), l), l);
        module_.set_function(id,
                             ir::Function{ .name        = std::string(clt.name) + ".randomize",
                                           .return_type = i32,
                                           .param_types = std::move(frame.param_types),
                                           .arg_dirs    = std::vector<ir::ArgDir>(3, ir::ArgDir::In),
                                           .span        = span_of(clt),
                                           .ir          = b.finish(),
                                           .local_types = std::move(frame.ctx.local_types) });
    };
    const bool pre_hook  = find_rand_hook(clt, "pre_randomize") != nullptr;
    const bool post_hook = find_rand_hook(clt, "post_randomize") != nullptr;
    const bool inlines   = receives_inline(clt);
    // Nothing for any step to do.
    const bool nothing = rd.props.empty() && rd.blocks.empty() && !pre_hook && !post_hook;
    if (nothing && !inlines) {
        finish();
        return;
    }
    const bool      has_handles = std::ranges::any_of(rd.props, [&](const RandProp& p) { return is_rand_handle(p); });
    const ir::Index self        = b.load(b.local(0, class_ref, l), l);
    const auto      word        = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto      one_result  = [&] { b.ret(b.constant(module_.pool.put_int(i32, 1), l), l); };
    const auto      session     = [&] { return b.load(b.local(1, u64, l), l); };
    const auto      step_is     = [&](hir::Inst::Tag cmp, uint64_t step) {
        return b.binary(cmp, b.load(b.local(2, u64, l), l), word(step), l);
    };
    const auto when = [&](ir::Index cond, auto&& emit) {
        b.open_region();
        emit();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(cond, then_region, else_region, l);
    };
    const auto is_nonzero = [&](ir::Index v) { return b.binary(hir::Inst::Tag::Ne, v, word(0), l); };
    // `query()` if `cond`, `otherwise` if not.
    const auto query_if = [&](ir::Index cond, auto&& query, ir::Index otherwise) {
        b.open_region();
        const ir::Index      answer      = query();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        return b.select_lazy(cond, then_region, answer, else_region, otherwise, l);
    };
    const auto in_session = [&](auto&& query, ir::Index otherwise) {
        return query_if(is_nonzero(session()), query, otherwise);
    };
    // Only a class with a rand block has random variables or a generator.
    const std::optional<ir::Place> block =
      rd.present ? std::optional(b.handle_deref(self, class_ref, l)) : std::nullopt;
    const auto rng = [&] { return b.member_select(*block, rd.rng_field, class_ref, l); };
    const auto key = [&](const RandProp& p) { return word(rand_key(p.ordinal, !p.fields)); };
    // A query of the session that takes the token alone or with one more operand.
    const auto ask = [&](ir::RandOp op) {
        const std::array<ir::Operand, 1> args{ session() };
        return b.rand_query(op, args, u64, l);
    };
    const auto ask_about = [&](ir::RandOp op, ir::Operand what) {
        const std::array<ir::Operand, 2> args{ session(), what };
        return b.rand_query(op, args, u64, l);
    };
    const auto name_word = [&](bool shared, uint32_t index) {
        const std::array<ir::Operand, 3> args{ session(),
                                               b.constant(module_.pool.put_int(i32, shared ? 1 : 0), l),
                                               b.constant(module_.pool.put_int(i32, index), l) };
        return b.rand_query(ir::RandOp::NameWord, args, u64, l);
    };
    const auto bit_of = [&](ir::Index bits, uint32_t ordinal) {
        return b.binary(hir::Inst::Tag::Band, b.binary(hir::Inst::Tag::Srl, bits, word(ordinal % 64), l), word(1), l);
    };

    // Which variables of this object are random in the call: what its arguments name
    // if they apply to the object, and rand_mode says otherwise. Asked once for all
    // the variables of a word.
    struct Random {
        ir::Index                             applies;
        std::vector<std::optional<ir::Index>> object; // by word, a bit for each variable
        std::vector<std::optional<ir::Index>> shared; // the names of static ones
    };
    const auto random_variables = [&](auto&& wanted) {
        Random r{ .applies = in_session([&] { return ask_about(ir::RandOp::Named, self); }, word(0)) };
        r.object.resize(rd.vars.count);
        for (const RandProp& p : rd.props) {
            if (!wanted(p)) {
                continue;
            }
            const uint32_t w = p.ordinal / 64;
            if (p.fields) {
                if (!r.object[w]) {
                    const ModeBit   m    = object_mode(rd.vars, *block, class_ref, word(p.ordinal), b, l);
                    const ir::Index mode = get_modes(m, b, l);
                    r.object[w]          = query_if(is_nonzero(r.applies), [&] { return name_word(false, w); }, mode);
                }
                continue;
            }
            r.shared.resize(std::max<size_t>(r.shared.size(), w + 1));
            if (!r.shared[w]) {
                r.shared[w] = query_if(is_nonzero(r.applies), [&] { return name_word(true, w); }, word(0));
            }
        }
        return r;
    };
    // Whether one of them is, as a 64-bit 1 or 0.
    const auto active = [&](const RandProp& p, const Random& r) {
        if (p.fields) {
            return bit_of(*r.object[p.ordinal / 64], p.ordinal);
        }
        const ir::Index mode     = get_mode(static_mode(*p.sym, b, l), b, l);
        const ir::Index left_out = in_session(
          [&] { return ask_about(ir::RandOp::LeftOut, rand_places(p, rd, *block, class_ref, b, l).value); }, word(0));
        return b.select(is_nonzero(r.applies),
                        bit_of(*r.shared[p.ordinal / 64], p.ordinal),
                        b.select(is_nonzero(left_out), word(0), mode, l),
                        l);
    };

    // Record the static variables that the arguments of the call do not name.
    const auto leave_out_statics = [&] {
        for (const RandProp& p : rd.props) {
            if (p.fields) {
                continue;
            }
            const ir::Index named = bit_of(name_word(true, p.ordinal / 64), p.ordinal);
            when(b.binary(hir::Inst::Tag::Eq, named, word(0), l), [&] {
                const std::array<ir::Operand, 2> what{ session(), rand_places(p, rd, *block, class_ref, b, l).value };
                b.rand_ctl(ir::RandOp::LeaveOut, what, l);
            });
        }
    };
    // Begin the call's session, and record the static variables that its arguments,
    // if it has any, do not name.
    const auto begin = [&] {
        const std::array<ir::Operand, 3> args{ session(), self, rng() };
        b.assign(b.local(1, u64, l), b.rand_query(ir::RandOp::Begin, args, u64, l), l);
        when(step_is(hir::Inst::Tag::Eq, kRandStepStartNamed), leave_out_statics);
    };
    // Call `act` with the place and type of the handle variable `p` if the call
    // follows it: the one rule of which handles lead to objects, for the walk and
    // for the check of a path.
    const auto if_followed = [&](const RandProp& p, const Random& r, auto&& act) {
        when(is_nonzero(active(p, r)),
             [&] { act(rand_places(p, rd, *block, class_ref, b, l).value, p.sym->getType().getCanonicalType()); });
    };
    const auto is_handle = [&](const RandProp& p) { return is_rand_handle(p); };
    const auto is_value  = [&](const RandProp& p) { return !is_rand_handle(p); };

    when(step_is(hir::Inst::Tag::ULe, kRandStepStartNamed), [&] {
        if (has_handles) {
            begin();
            const std::array<ir::Operand, 1> drive{ session() };
            const ir::Index                  result = ir::as_value(b.call(rand_driver(class_ref), drive, l));
            const std::array<ir::Operand, 1> over{ session() };
            b.rand_ctl(ir::RandOp::End, over, l);
            b.ret(result, l);
            return;
        }
        when(step_is(hir::Inst::Tag::Eq, kRandStepStartNamed), [&] {
            if (rd.props.empty()) {
                b.assign(b.local(1, u64, l), word(0), l); // no variable for a name to apply to
            } else {
                begin();
            }
        });
        emit_rand_hook(clt, "pre_randomize", self, b, l);
    });

    when(step_is(hir::Inst::Tag::Eq, kRandStepVisit), [&] {
        if (pre_hook) {
            const std::array<ir::Operand, 1> check{ session() };
            b.call(rand_check(class_ref), check, l);
            const ir::Index turn = ask(ir::RandOp::Hook);
            when(b.binary(hir::Inst::Tag::Eq, turn, word(2), l), one_result);
            when(b.binary(hir::Inst::Tag::Eq, turn, word(1), l),
                 [&] { emit_rand_hook(clt, "pre_randomize", self, b, l); });
        }
        if (has_handles) {
            const Random random = random_variables(is_handle);
            for (const RandProp& p : rd.props) {
                if (!is_rand_handle(p)) {
                    continue;
                }
                if_followed(p, random, [&](ir::Place value, const slang::ast::Type& ty) {
                    for_each_rand_element(
                      value,
                      ty,
                      [&](ir::Place elem, ir::Index element, const slang::ast::Type&) {
                          const ir::Index handle = b.load(elem, l);
                          when(is_nonzero(handle), [&] {
                              const std::array<ir::Operand, 4> args{
                                  session(),
                                  handle,
                                  b.constant(module_.pool.put_int(i32, rand_key(p.ordinal, !p.fields)), l),
                                  element
                              };
                              b.rand_ctl(ir::RandOp::Link, args, l);
                          });
                      },
                      b,
                      l);
                });
            }
        }
        one_result();
    });

    // What the handle asked about leads to now; nothing is answered when the call no
    // longer follows it.
    if (has_handles) {
        when(step_is(hir::Inst::Tag::Eq, kRandStepHolds), [&] {
            const Random    random = random_variables(is_handle);
            const ir::Index asked  = ask(ir::RandOp::Key);
            for (const RandProp& p : rd.props) {
                if (!is_rand_handle(p)) {
                    continue;
                }
                when(b.binary(hir::Inst::Tag::Eq, asked, key(p), l), [&] {
                    if_followed(p, random, [&](ir::Place value, const slang::ast::Type& ty) {
                        const auto answer = [&](ir::Place elem) {
                            const std::array<ir::Operand, 2> args{ session(), b.load(elem, l) };
                            b.rand_ctl(ir::RandOp::Answer, args, l);
                        };
                        // Nothing is answered for an element that a hook has removed: the path breaks.
                        emit_rand_element_if(value, rand_shape(ty), ask(ir::RandOp::Index), answer, b, l);
                    });
                    one_result();
                });
            }
            one_result();
        });
    }

    // Every value of a call comes from the generator of the object it was called on (LRM
    // 18.14.3). The generator of the object is swapped with the call's while a step draws,
    // and swapped back after it: applying the swap again undoes it. Nothing is swapped
    // outside a session.
    const auto swap_call_rng = [&] {
        when(is_nonzero(session()), [&] {
            const std::array<ir::Operand, 2> args{ session(), rng() };
            b.rand_ctl(ir::RandOp::SwapRng, args, l);
        });
    };

    // The steps of a call with inline constraints (LRM 18.7) that are not those of any call.
    // Each is asked of the object called alone.
    const auto solve_described = [&] {
        when(step_is(hir::Inst::Tag::Eq, kRandStepSolveDescribed), [&] {
            // The session draws from this object's generator, so nothing is swapped. A class
            // without a rand block has no random variable, and nothing is drawn for it.
            const ir::Place generator = rd.present ? rng() : make_temp_cell(rng_state_type(), "rand_no_rng").lv(b, l);
            const std::array<ir::Operand, 2> args{ session(), generator };
            b.ret(b.convert(b.rand_query(ir::RandOp::CrvSolve, args, u64, l), i32, false, l), l);
        });
    };
    if (inlines && nothing) {
        // Such an object has no variable: the other steps have nothing to do.
        solve_described();
        finish();
        return;
    }
    // Whether a `ref` of an inline block can refer to the property: only a variable of a type
    // that such a name has (13.5.2).
    const bool asks    = asks_for_aliases();
    const auto aliased = [&](const RandProp& p) {
        if (!asks || is_rand_handle(p)) {
            return false;
        }
        const slang::ast::Type& leaf = *rand_shape(p.sym->getType()).leaf;
        return std::ranges::any_of(rng_classes_->block_ref_types,
                                   [&](const auto* ref) { return rand_shape(*ref).leaf->isEquivalent(leaf); });
    };

    // Each variable of the object, with where it is and whether it is random in the call and a
    // constraint can take it, for a name that may refer to it.
    if (asks) {
        when(step_is(hir::Inst::Tag::Eq, kRandStepAlias), [&] {
            if (std::ranges::any_of(rd.props, aliased)) {
                const Random random = random_variables(is_value);
                for (const RandProp& p : rd.props) {
                    if (!aliased(p)) {
                        continue;
                    }
                    const ir::Index on    = is_nonzero(active(p, random));
                    const RandShape shape = rand_shape(p.sym->getType());
                    const ir::Place at    = rand_places(p, rd, *block, class_ref, b, l).value;
                    const uint64_t  how   = p.cyclic ? 2 : shape.dynamic() || !p.fields ? 3 : 1;
                    const auto      offer = [&](ir::Place place, ir::Index first) {
                        const ir::Index                  state = b.select(on, word(how), word(0), l);
                        const std::array<ir::Operand, 6> args{ session(), place, self, key(p), first, state };
                        b.rand_ctl(ir::RandOp::AliasOffer, args, l);
                    };
                    emit_alias_rows(at, shape, offer, b, l);
                }
            }
            one_result();
        });
    }

    if (inlines) {
        solve_described();
        when(step_is(hir::Inst::Tag::Eq, kRandStepBind), [&] {
            if (rd.present) {
                const std::array<ir::Operand, 2> args{ session(), rng() };
                b.rand_ctl(ir::RandOp::UseRng, args, l);
            }
            when(is_nonzero(ask_about(ir::RandOp::Named, self)), leave_out_statics);
            one_result();
        });
        // Which variables of this object are random in the call, 32 to a step, by ordinal.
        std::vector<uint32_t> halves;
        for (const RandProp& p : rd.props) {
            if (p.fields) {
                halves.push_back(p.ordinal / 32);
            }
        }
        std::ranges::sort(halves);
        halves.erase(std::ranges::unique(halves).begin(), halves.end());
        for (const uint32_t half : halves) {
            when(step_is(hir::Inst::Tag::Eq, kRandStepActive + half), [&] {
                const Random random =
                  random_variables([&](const RandProp& p) { return p.fields && p.ordinal / 32 == half; });
                const ir::Index bits =
                  b.binary(hir::Inst::Tag::Srl, *random.object[half / 2], word(32 * (half % 2)), l);
                b.ret(b.convert(bits, i32, false, l), l);
            });
        }
        // Ordinals that no variable of the class has: those of a property of the caller's, of
        // a class that the object's is not, so no value of the object's depends on the answer.
        when(step_is(hir::Inst::Tag::UGe, kRandStepActive),
             [&] { b.ret(b.constant(module_.pool.put_int(i32, 0), l), l); });
    }

    // Solve, in a design with constraints: in this object's turn of a session, or here if
    // the call has no session of its own to drive. A call that cannot satisfy the
    // constraints ends, with nothing stored and no post_randomize (LRM 18.6.3).
    // Whether a constraint names each variable, so that its value may come from a solve.
    std::vector<bool> named(rd.props.size());
    std::vector<bool> sized(rd.props.size()); // whether a solve may choose the size of each
    std::vector<bool> certain(rd.props.size()); // and those the solve always gives a value
    // Of those, the ones that only an inline block names or sizes: a call without a session has
    // no block, so it has no value of theirs to ask for.
    std::vector<bool> block_named(rd.props.size());
    std::vector<bool> block_sized(rd.props.size());
    if (design_solves()) {
        const ir::Index describing = inlines ? step_is(hir::Inst::Tag::Eq, kRandStepDescribe) : ir::Index{};
        // Inline constraints can name a variable that the class's do not, or size one, and can
        // reach one through a `ref`.
        const auto inline_named = [&](const RandProp& p) {
            return inlines && p.fields && !p.cyclic && !is_rand_handle(p) &&
                   (rng_classes_->inline_named.contains(p.sym) || aliased(p));
        };
        const ir::Index in_turn = step_is(hir::Inst::Tag::Eq, kRandStepSolve);
        ir::Index       here =
          has_handles ? in_turn
                      : b.binary(hir::Inst::Tag::Bor, in_turn, step_is(hir::Inst::Tag::ULe, kRandStepStartNamed), l);
        if (!rd.blocks.empty()) {
            const ir::Index at = inlines ? b.binary(hir::Inst::Tag::Bor, here, describing, l) : here;
            when(at, [&] {
                const Random random = random_variables(is_value);
                swap_call_rng();
                const ir::Index token = session();
                // In a design with inline constraints the step that only describes the class's
                // parts, for a solve that the call site runs, neither begins a solve nor solves.
                const auto crv_solve = [&] {
                    const std::array<ir::Operand, 2> args{
                        token, b.member_select(b.handle_deref(self, class_ref, l), rd.rng_field, class_ref, l)
                    };
                    return b.rand_query(ir::RandOp::CrvSolve, args, u64, l);
                };
                const auto solve_here = [&] {
                    if (!inlines) {
                        return crv_solve();
                    }
                    b.open_region();
                    const ir::Index      solved = crv_solve();
                    const ir::ExtraSlice then   = b.close_region();
                    b.open_region();
                    const ir::ExtraSlice other = b.close_region();
                    return b.select_lazy(b.unary(hir::Inst::Tag::Lnot, describing, l), then, solved, other, word(1), l);
                };
                ConstraintSolve solve = emit_constraint_solve(
                  clt,
                  rd,
                  self,
                  class_ref,
                  [&](const RandProp& p) { return active(p, random); },
                  b,
                  /*call=*/nullptr,
                  inlines ? std::optional(describing) : std::nullopt,
                  solve_here);
                swap_call_rng();
                named   = std::move(solve.named);
                sized   = std::move(solve.sized);
                certain = std::move(solve.certain);
                when(b.binary(hir::Inst::Tag::Eq, solve.ok, word(0), l),
                     [&] { b.ret(b.constant(module_.pool.put_int(i32, 0), l), l); });
            });
        } else if (std::ranges::any_of(rd.props, inline_named)) {
            // No solve of this object's runs, so the results an earlier one left are dropped.
            when(here, [&] {
                when(is_nonzero(session()), [&] {
                    const std::array<ir::Operand, 1> args{ session() };
                    b.rand_ctl(ir::RandOp::CrvForget, args, l);
                });
            });
        }
        for (size_t k = 0; k < rd.props.size(); ++k) {
            const RandProp& p = rd.props[k];
            if (inline_named(p)) {
                block_named[k] = !named[k];
                block_sized[k] =
                  !sized[k] && rng_classes_->sized.contains(p.sym) && rand_shape(p.sym->getType()).dynamic();
                named[k] = true;
                sized[k] = sized[k] || block_sized[k];
            }
        }
        when(step_is(hir::Inst::Tag::Eq, kRandStepSolve), one_result);
        if (inlines) {
            when(describing, one_result);
        }
    }

    // What the solve of this object's turn had of a random variable, 0 if nothing. With
    // `only_blocks` no call without a session has it.
    const auto solved = [&](const std::array<ir::Operand, 5>& args, bool only_blocks) {
        const auto ask = [&] { return b.rand_query(ir::RandOp::CrvResult, args, u64, l); };
        return only_blocks ? in_session(ask, word(0)) : ask();
    };

    // A variable that a constraint names takes, element by element, the value of the solve
    // where that had the element, and else is drawn like any other (LRM 18.4). A scalar that
    // is certain to have one has no draw.
    const auto assign_named = [&](const RandProp& p) {
        const RandDraw draw = [&] { return b.obj_random(rng(), l); };
        const auto     one  = [&](ir::Place element, ir::Index number, const slang::ast::Type& type) {
            const std::array<ir::Operand, 5> args{ session(), self, key(p), number, word(0) };
            const ir::Index found = solved(args, block_named[static_cast<size_t>(&p - rd.props.data())]);
            const auto      take  = [&] {
                const std::array<ir::Operand, 1> had{ found };
                const ir::Index                  value = b.rand_query(ir::RandOp::CrvValue, had, u64, l);
                b.assign(element, b.convert(value, lower_type(type), false, l), l);
            };
            if (certain[static_cast<size_t>(&p - rd.props.data())]) {
                take();
                return;
            }
            b.open_region();
            take();
            const ir::ExtraSlice solved = b.close_region();
            b.open_region();
            emit_rand_value(element, type, draw, b, l);
            const ir::ExtraSlice drawn = b.close_region();
            b.cond(is_nonzero(found), solved, drawn, l);
        };
        for_each_rand_element(rand_places(p, rd, *block, class_ref, b, l).value, p.sym->getType(), one, b, l);
    };

    // A dynamic array or queue whose size the solve chose takes it before its elements take
    // their values (LRM 18.4).
    const auto resize_to_solved = [&](const RandProp& p) {
        const std::array<ir::Operand, 5> args{ session(), self, key(p), word(0), word(1) };
        const ir::Index                  found = solved(args, block_sized[static_cast<size_t>(&p - rd.props.data())]);
        when(is_nonzero(found), [&] {
            const std::array<ir::Operand, 1> had{ found };
            const ir::Index                  size = b.rand_query(ir::RandOp::CrvValue, had, u64, l);
            emit_rand_resize(
              rand_places(p, rd, *block, class_ref, b, l).value, p.sym->getType(), size, b, l);
        });
    };

    // Assign: the values of the active variables, from the solve or drawn.
    const auto assign_step = [&] {
        const Random                                       random = random_variables(is_value);
        std::vector<std::pair<const RandProp*, ir::Index>> chosen;
        chosen.reserve(rd.props.size());
        for (const RandProp& p : rd.props) {
            if (!is_rand_handle(p)) {
                chosen.emplace_back(&p, active(p, random));
            }
        }
        swap_call_rng();
        for (const auto& [p, on] : chosen) {
            const bool solvable = named[static_cast<size_t>(p - rd.props.data())];
            when(is_nonzero(on), [&, p = p] {
                if (sized[static_cast<size_t>(p - rd.props.data())]) {
                    resize_to_solved(*p);
                }
                if (solvable) {
                    assign_named(*p);
                    return;
                }
                if (p->fields) {
                    emit_rand_assign(*p, rd, *block, class_ref, b, l);
                    return;
                }
                // One variable however many objects of the call share it (LRM 18.4.2).
                const ir::Index first = in_session(
                  [&] { return ask_about(ir::RandOp::Take, rand_places(*p, rd, *block, class_ref, b, l).value); },
                  word(1));
                when(is_nonzero(first), [&] { emit_rand_assign(*p, rd, *block, class_ref, b, l); });
            });
        }
        swap_call_rng();
    };
    when(step_is(hir::Inst::Tag::Ne, kRandStepPost), [&] {
        if (!std::ranges::all_of(rd.props, [&](const RandProp& p) { return is_rand_handle(p); })) {
            assign_step();
        }
    });

    when(step_is(hir::Inst::Tag::Ne, kRandStepAssign), [&] { emit_rand_hook(clt, "post_randomize", self, b, l); });
    // The session of a named call of a class without handles.
    if (!has_handles && !rd.props.empty()) {
        when(step_is(hir::Inst::Tag::Eq, kRandStepStartNamed), [&] {
            const std::array<ir::Operand, 1> args{ session() };
            b.rand_ctl(ir::RandOp::End, args, l);
        });
    }
    finish();
}

// One active rand property's assignment (LRM 18.4, unconstrained).
void Lowerer::emit_rand_assign(const RandProp&  p,
                               const ClassRand& rd,
                               ir::Place        body,
                               ir::Ref          class_ref,
                               hir::Builder&    b,
                               ir::SourceLoc    l) {
    const RandPlaces        places = rand_places(p, rd, body, class_ref, b, l);
    const ir::Place         lv     = places.value;
    const slang::ast::Type& ty     = p.sym->getType().getCanonicalType();
    if (p.cyclic) {
        // randc (LRM 18.4.2): the next value of a random permutation of the
        // variable's range, tracked by a 256-bit history, one per object or, for a
        // static variable, one for all of them. An enum's permutation is of the
        // indices of its values.
        if (p.randc_vals == 0) {
            return; // An enum with no 2-state constant has nothing to assign.
        }
        const ir::Place seen = *places.history;
        const ir::Place rng  = b.member_select(body, rd.rng_field, class_ref, l);
        const ir::Index v    = b.randc_next(seen, rng, p.randc_vals, l);
        const ir::Ref   to   = lower_type(p.sym->getType());
        if (ty.isEnum()) {
            const ir::Index index = b.convert(v, make_int_type(64, false), false, l);
            b.assign(lv, emit_enum_pick(rand_domain(ty).values, to, index, b, l), l);
            return;
        }
        b.assign(lv, b.convert(v, to, p.sym->getType().isSigned(), l), l);
        return;
    }
    const RandDraw draw = [&] { return b.obj_random(b.member_select(body, rd.rng_field, class_ref, l), l); };
    emit_rand_value(lv, ty, draw, b, l);
}

// Makes the dynamic array or queue `lv`, of type `ty`, hold `size` elements. Those in front are
// kept, and a new one has a value of its type that the call then overwrites (LRM 18.4, 7.5.1).
void Lowerer::emit_rand_resize(ir::Place               lv,
                               const slang::ast::Type& ty,
                               ir::Index               size,
                               hir::Builder&           b,
                               ir::SourceLoc           l) {
    const ir::Ref type = lower_type(ty);
    const ir::Ref u64  = make_int_type(64, false);
    const auto    held = [&] { return b.convert(b.container_size(lv, l), u64, false, l); };
    if (ty.getCanonicalType().kind != slang::ast::SymbolKind::QueueType) {
        b.open_region();
        b.dyn_array_new(lv, b.convert(size, make_int_type(32, true), false, l), lv, type, l);
        const ir::ExtraSlice other = b.close_region();
        const ir::Index      same  = b.binary(hir::Inst::Tag::Eq, held(), size, l);
        b.open_region();
        const ir::ExtraSlice none = b.close_region();
        b.cond(same, none, other, l);
        return;
    }
    const auto each = [&](hir::Inst::Tag more, auto&& step) {
        b.open_region();
        const ir::Index      pred = b.binary(more, held(), size, l);
        const ir::ExtraSlice cond = b.close_region();
        b.open_region();
        step();
        const ir::ExtraSlice body = b.close_region();
        b.open_region();
        const ir::ExtraSlice after = b.close_region();
        b.loop(cond, pred, body, after, /*bottom_test*/ false, l);
    };
    each(hir::Inst::Tag::UGt, [&] { (void)b.queue_pop(lv, /*front=*/false, type, l); });
    const ir::Ref element = std::get<ir::Type>(module_.pool.get(type)).element;
    each(hir::Inst::Tag::ULt,
         [&] { (void)b.queue_push(lv, b.constant(module_.pool.put_int(element, 0), l), /*front=*/false, type, l); });
}

// The shape of a random variable of type `ty`: its dimensions, outermost first, and
// the type of its elements.
Lowerer::RandShape Lowerer::rand_shape(const slang::ast::Type& ty) {
    RandShape shape{ .leaf = &ty.getCanonicalType() };
    for (;;) {
        if (const auto* arr = shape.leaf->as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
            shape.dims.push_back({ .array = shape.leaf, .range = arr->range });
            shape.leaf = &arr->elementType.getCanonicalType();
        } else if (const slang::ast::Type* element = resizable_element(*shape.leaf)) {
            shape.dims.push_back({ .array = shape.leaf });
            shape.leaf = element;
        } else {
            return shape;
        }
    }
}

bool Lowerer::is_rand_element(const Expression& e) {
    const Expression* at = &e;
    while (const auto* select = at->as_if<slang::ast::ElementSelectExpression>()) {
        at = &select->value();
    }
    const slang::ast::Symbol* symbol = at == &e ? nullptr : at->getSymbolReference();
    const auto*               prop   = symbol != nullptr ? symbol->as_if<slang::ast::ClassPropertySymbol>() : nullptr;
    return prop != nullptr && prop->randMode != slang::ast::RandMode::None;
}

// Element `k` of `lv`, counted from each dimension's lowest index to its highest, the last dimension
// fastest, as the draw walk counts them (emit_rand_walk). A dynamic array or queue is the only dimension,
// and its element `k` is the one at index `k`. `k` must be below the number of elements.
ir::Place Lowerer::rand_element(ir::Place lv, const RandShape& shape, ir::Index k, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref u64  = make_int_type(64, false);
    const auto    word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    if (shape.dynamic()) {
        return b.elem_select(
          lv, b.convert(k, make_int_type(32, false), false, l), lower_type(*shape.dims.front().array), l);
    }
    uint64_t stride = shape.fixed_count();
    for (const RandShape::Dim& d : shape.dims) {
        stride /= d.range->width();
        const ir::Index at = b.binary(hir::Inst::Tag::Add,
                                      b.binary(hir::Inst::Tag::UDiv, k, word(stride), l),
                                      word(static_cast<uint64_t>(static_cast<int64_t>(d.range->lower()))),
                                      l);
        k                  = b.binary(hir::Inst::Tag::UMod, k, word(stride), l);
        lv = b.elem_select(lv, b.convert(at, make_int_type(32, false), false, l), lower_type(*d.array), l);
    }
    return lv;
}

Lowerer::RandElement Lowerer::rand_element_at(ir::Place                  lv,
                                              const RandShape&           shape,
                                              std::span<const ir::Index> indexes,
                                              std::optional<ir::Index>   count,
                                              hir::Builder&              b,
                                              ir::SourceLoc              l,
                                              bool                       read) {
    assert(indexes.size() == shape.dims.size() && "an index for each dimension");
    assert(count.has_value() == shape.dynamic() && "the elements of a dynamic array or queue");
    const ir::Ref u64    = make_int_type(64, false);
    const ir::Ref i1     = make_int_type(1, false);
    const auto    word   = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    ir::Index     number = word(0);
    ir::Index     valid  = b.constant(module_.pool.put_int(i1, 1), l);
    for (size_t k = 0; k < indexes.size(); ++k) {
        // A dynamic array or queue is the only dimension, and counts from index 0.
        const std::optional<slang::ConstantRange>& range = shape.dims[k].range;
        const int64_t                              lower = range ? range->lower() : 0;
        ir::Index                                  index = indexes[k];
        const ir::ValueType                        t     = b.type_of(index);
        if (t.four_state) {
            const ir::Index known = b.unary(hir::Inst::Tag::Lnot, b.unary(hir::Inst::Tag::IsUnknown, index, l), l);
            valid                 = b.binary(hir::Inst::Tag::Band, valid, known, l);
            index                 = b.to_two(index, make_int_type(t.width, false), l);
        }
        // Compared as wide as the index is (it is a signed number), so that no bit of it is
        // lost, and an index below the range reads as one far above it.
        const ir::Ref   wide   = make_int_type(std::max(64u, t.width), false);
        const ir::Index offset = b.binary(hir::Inst::Tag::Sub,
                                          b.convert(index, wide, true, l),
                                          b.convert(word(static_cast<uint64_t>(lower)), wide, true, l),
                                          l);
        const ir::Index size   = range ? word(range->width()) : *count;
        valid                  = b.binary(
          hir::Inst::Tag::Band, valid, b.binary(hir::Inst::Tag::ULt, offset, b.convert(size, wide, false, l), l), l);
        number = b.binary(hir::Inst::Tag::Add,
                          b.binary(hir::Inst::Tag::Mul, number, word(range ? range->width() : 0), l),
                          b.convert(offset, u64, false, l),
                          l);
    }
    if (!read) {
        return { number, valid, word(0) };
    }
    const ir::Ref  type = lower_type(*shape.leaf);
    const TempCell held = make_temp_cell(type, "rand_held");
    b.assign(held.lv(b, l), b.constant(module_.pool.put_int(type, 0), l), l);
    ir::Index has = valid;
    if (count) {
        has = b.binary(hir::Inst::Tag::Band,
                       has,
                       b.binary(hir::Inst::Tag::ULt, number, b.convert(b.container_size(lv, l), u64, false, l), l),
                       l);
    }
    b.open_region();
    for (size_t k = 0; k < indexes.size(); ++k) {
        lv = b.elem_select(lv, indexes[k], lower_type(*shape.dims[k].array), l);
    }
    b.assign(held.lv(b, l), b.load(lv, l), l);
    const ir::ExtraSlice then = b.close_region();
    b.open_region();
    const ir::ExtraSlice other = b.close_region();
    b.cond(has, then, other, l);
    return { number, valid, b.load(held.lv(b, l), l) };
}

void Lowerer::emit_rand_element_if(ir::Place        lv,
                                   const RandShape& shape,
                                   ir::Index        k,
                                   RandLeafAction   act,
                                   hir::Builder&    b,
                                   ir::SourceLoc    l) {
    const ir::Ref   u64   = make_int_type(64, false);
    const ir::Index bound = shape.dynamic() ? b.convert(b.container_size(lv, l), u64, false, l)
                                            : b.constant(module_.pool.put_int(u64, shape.fixed_count()), l);
    const ir::Index cond  = b.binary(hir::Inst::Tag::ULt, k, bound, l);
    b.open_region();
    act(rand_element(lv, shape, k, b, l));
    const ir::ExtraSlice then_region = b.close_region();
    b.open_region();
    const ir::ExtraSlice else_region = b.close_region();
    b.cond(cond, then_region, else_region, l);
}

// Each leaf of the array `at` of type `ty`, in the order of the draw: every dimension from its
// lowest index, the last dimension fastest (LRM 18.4), by emit_elem_loop, one level per dimension.
// `leaf` runs on each element that is not an array, in its own loop body. A dynamic array or queue
// has the elements it holds when its loop begins.
void Lowerer::emit_rand_walk(ir::Place at, ir::Ref ty, RandLeafAction leaf, hir::Builder& b, ir::SourceLoc l) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
    if (t.kind != ir::Type::Kind::UnpackedArray && t.kind != ir::Type::Kind::Queue &&
        t.kind != ir::Type::Kind::DynArray) {
        leaf(at);
        return;
    }
    emit_elem_loop(
      at, ty, b, l, [&](ir::Place elem, ir::Index) { emit_rand_walk(elem, t.element, leaf, b, l); }, ElemWalk::Lowest);
}

// Call `act` with the place of each element of `lv`, of type `ty`, its number and its type, in the
// order of the draw (emit_rand_walk): the elements of an array, the last dimension fastest, and `lv`
// itself, number 0, when `ty` is no array. The number counts the elements in that order and is what
// a handle is linked by, so a walk and a lookup of an element agree on it (rand_element). The order
// is reproducible (LRM 18.14).
void Lowerer::for_each_rand_element(ir::Place               lv,
                                    const slang::ast::Type& ty,
                                    RandElementAction       act,
                                    hir::Builder&           b,
                                    ir::SourceLoc           l) {
    const RandShape shape = rand_shape(ty);
    const ir::Ref   u64   = make_int_type(64, false);
    if (shape.dims.empty()) {
        act(lv, b.constant(module_.pool.put_int(u64, 0), l), *shape.leaf);
        return;
    }
    const TempCell number = make_temp_cell(u64, "rand_element");
    b.assign(number.lv(b, l), iconst(u64, 0, b, l), l);
    emit_rand_walk(
      lv,
      lower_type(ty),
      [&](ir::Place elem) {
          act(elem, b.load(number.lv(b, l), l), *shape.leaf);
          b.assign(
            number.lv(b, l), b.binary(hir::Inst::Tag::Add, b.load(number.lv(b, l), l), iconst(u64, 1, b, l), l), l);
      },
      b,
      l);
}

// Draw into the lvalue `lv` of type `ty`, element by element. `ty` holds no class
// handle: those are followed, not assigned (LRM 18.4).
void Lowerer::emit_rand_value(ir::Place               lv,
                              const slang::ast::Type& ty,
                              const RandDraw&         draw,
                              hir::Builder&           b,
                              ir::SourceLoc           l) {
    const auto draw_element = [&](ir::Place elem, ir::Index, const slang::ast::Type& et) {
        if (const std::optional<ir::Index> value = draw_rand_value(et, draw, b, l)) {
            b.assign(elem, *value, l);
        }
    };
    for_each_rand_element(lv, ty, draw_element, b, l);
}

// A random value of the singular type `ty`, or none for an enum with no value to take.
std::optional<ir::Index> Lowerer::draw_rand_value(const slang::ast::Type& ty,
                                                  const RandDraw&         draw,
                                                  hir::Builder&           b,
                                                  ir::SourceLoc           l) {
    const RandDomain domain = rand_domain(ty);
    if (domain.kind == RandDomain::Kind::None) {
        return std::nullopt;
    }
    if (domain.kind == RandDomain::Kind::List) {
        return emit_rand_enum(domain.values, lower_type(ty), draw(), b, l);
    }
    return emit_rand_scalar(ty, lower_type(ty), draw, b, l);
}

// One scalar draw of type `ty` from the object's own RNG (LRM 18.14.2). An
// integral value is uniform over its full range and always 2-state — LRM 18.4
// gives an unconstrained rand variable a value, never x or z.
ir::Index Lowerer::emit_rand_scalar(const slang::ast::Type& ty,
                                    ir::Ref                 target,
                                    const RandDraw&         draw,
                                    hir::Builder&           b,
                                    ir::SourceLoc           l) {
    const uint32_t width = ty.getBitWidth();
    if (width <= 32) {
        return b.convert(draw(), target, ty.isSigned(), l);
    }
    // Wider than one draw: one 32-bit draw per chunk, filling from the LSB up.
    // The chunk order is part of the reproducible stream, so it is fixed here
    // rather than left to concat's operand order (which is MSB-first).
    const ir::Ref          u32   = make_int_type(32, false);
    const uint32_t         n     = (width + 31) / 32;
    std::vector<ir::Index> parts(n);
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t chunk_w = (k + 1 == n) ? width - 32 * (n - 1) : 32;
        parts[n - 1 - k]       = chunk_w == 32 ? draw() : b.convert(draw(), make_int_type(chunk_w, false), false, l);
    }
    (void)u32;
    return b.convert(b.concat(parts, l), target, ty.isSigned(), l);
}

// Uniform over the enum's values: one draw, mapped onto [0, n) by the same
// multiply-shift $urandom_range uses.
ir::Index Lowerer::emit_rand_enum(std::span<const slang::SVInt> values,
                                  ir::Ref                       target,
                                  ir::Index                     draw,
                                  hir::Builder&                 b,
                                  ir::SourceLoc                 l) {
    const ir::Ref   u64   = make_int_type(64, false);
    const ir::Index wide  = b.convert(draw, u64, false, l);
    const ir::Index count = b.constant(module_.pool.put_int(u64, values.size()), l);
    const ir::Index prod  = b.binary(hir::Inst::Tag::Mul, wide, count, l);
    const ir::Index shift = b.constant(module_.pool.put_int(u64, 32), l);
    return emit_enum_pick(values, target, b.binary(hir::Inst::Tag::Srl, prod, shift, l), b, l);
}

// `values[idx]` for a 64-bit `idx` in range, as a select chain. A chain rather
// than a constant table because an enum's member count is small and a table
// would be a second mechanism to keep alive.
ir::Index Lowerer::emit_enum_pick(std::span<const slang::SVInt> values,
                                  ir::Ref                       target,
                                  ir::Index                     idx,
                                  hir::Builder&                 b,
                                  ir::SourceLoc                 l) {
    const ir::Ref u64 = make_int_type(64, false);
    ir::Index     acc = b.constant(svint_to_ref(values.back(), target), l);
    for (size_t k = values.size() - 1; k-- > 0;) {
        const ir::Index eq = b.binary(hir::Inst::Tag::Eq, idx, b.constant(module_.pool.put_int(u64, k), l), l);
        acc = b.select(eq, b.constant(svint_to_ref(values[k], target), l), acc, l);
    }
    return acc;
}

// Build `clt`'s `$randops(this, op, arg) -> longint`: the per-object built-ins
// whose target layout is only known to the object's own class — `srandom`
// (LRM 18.13.3), both `rand_mode` forms (LRM 18.8) and the randstate pair (LRM
// 18.13.4, 18.13.5), whose words it hands over one at a time. One slot with an
// opcode rather than four slots: these are rare calls, and the vtable is per class.
void Lowerer::build_randops_body(const slang::ast::ClassType& clt, ir::Ref class_ref, ir::FunctionId id) {
    const DeclScope     decl(*this, clt.getParentScope());
    const ir::SourceLoc l   = to_source_loc(clt.location);
    const ir::Ref       u64 = make_int_type(64, false);
    MethodFrame         frame(*this, class_ref, { u64, u64 });
    hir::Builder        b(module_, this);
    const ClassRand     rd = class_rand_.at(&clt); // a copy, as in build_randomize_body
    if (rd.present) {
        const ir::Index self    = b.load(b.local(0, class_ref, l), l);
        const ir::Place body    = b.handle_deref(self, class_ref, l);
        const ir::Index op      = b.load(b.local(1, u64, l), l);
        const ir::Index arg     = b.load(b.local(2, u64, l), l);
        const ir::Index zero = b.constant(module_.pool.put_int(u64, 0), l);
        const ir::Index one     = b.constant(module_.pool.put_int(u64, 1), l);
        const auto      is_op   = [&](uint64_t which) {
            return b.binary(hir::Inst::Tag::Eq, op, b.constant(module_.pool.put_int(u64, which), l), l);
        };
        const auto arm = [&](uint64_t which, auto&& emit) {
            b.open_region();
            emit();
            const ir::ExtraSlice then_region = b.close_region();
            b.open_region();
            const ir::ExtraSlice else_region = b.close_region();
            b.cond(is_op(which), then_region, else_region, l);
        };
        arm(kRandOpSrandom, [&] { b.obj_rand_seed(b.member_select(body, rd.rng_field, class_ref, l), arg, l); });
        arm(kRandOpModeAll, [&] {
            const ir::Index on = b.convert(b.binary(hir::Inst::Tag::Ne, arg, zero, l), u64, false, l);
            for (const RandProp& p : rd.props) {
                set_mode(rand_places(p, rd, body, class_ref, b, l).mode, on, b, l);
            }
        });
        arm(kRandOpModeOne, [&] {
            const ir::Index ord = b.binary(hir::Inst::Tag::Srl, arg, one, l);
            const ir::Index on  = b.binary(hir::Inst::Tag::Band, arg, one, l);
            set_mode(object_mode(rd.vars, body, class_ref, ord, b, l), on, b, l);
        });
        arm(kRandOpModeQuery, [&] { b.ret(get_mode(object_mode(rd.vars, body, class_ref, arg, b, l), b, l), l); });
        if (rd.block_modes.count != 0) {
            // constraint_mode (LRM 18.9). ConAll sets every block of the object, and every static
            // one, which has a single mode for all objects (LRM 18.5.10). ConOne's `arg` is the
            // position of the block times 2, plus its on bit; ConQuery's is the position.
            const auto con_all = [&] {
                // A clear bit is on, so an off object word is all ones and an on one is 0.
                fill_mode_words(rd.block_modes, body, class_ref, arg, b, l);
                for (const RandBlock& rb : rd.blocks) {
                    if (!rb.ordinal) {
                        set_mode(static_mode(*rb.symbol, b, l), arg, b, l);
                    }
                }
            };
            // Emits `at` with the mode of the block at chain position `position`: a static block's mode
            // is its signal, and every other block's is its bit in the object's words.
            const auto at_position = [&](ir::Index position, auto&& at) {
                std::vector<uint64_t> keys;
                for (size_t k = 0; k < rd.blocks.size(); ++k) {
                    if (!rd.blocks[k].ordinal) {
                        keys.push_back(k);
                    }
                }
                std::vector<hir::Builder::SwitchArmBuild> arms;
                arms.reserve(keys.size());
                for (size_t i = 0; i < keys.size(); ++i) {
                    b.open_region();
                    at(constraint_mode_bit(rd, keys[i], body, class_ref, b, l));
                    const ir::ExtraSlice body_region = b.close_region();
                    arms.push_back({ std::span<const uint64_t>(&keys[i], 1), body_region });
                }
                b.open_region();
                at(constraint_mode_at(rd, body, class_ref, position, b, l));
                const ir::ExtraSlice default_region = b.close_region();
                b.switch_(position, arms, default_region, /*sel_width=*/0, /*sel_four=*/0, /*pragmas=*/0, l);
            };
            arm(kRandOpConAll, con_all);
            arm(kRandOpConOne, [&] {
                const ir::Index position = b.binary(hir::Inst::Tag::Srl, arg, one, l);
                const ir::Index on       = b.binary(hir::Inst::Tag::Band, arg, one, l);
                at_position(position, [&](const ModeBit& m) { set_mode(m, on, b, l); });
            });
            arm(kRandOpConQuery, [&] { at_position(arg, [&](const ModeBit& m) { b.ret(get_mode(m, b, l), l); }); });
        }
        for (uint32_t k = 0; k < 4; ++k) {
            // Declared-range index k of the state array, the coordinate the call
            // site's copy uses too, so a state read here and restored there lands in
            // the same word.
            const auto word_lv = [&] {
                return b.elem_select(b.member_select(body, rd.rng_field, class_ref, l),
                                     b.constant(module_.pool.put_int(make_int_type(32, false), k), l),
                                     rng_state_type(),
                                     l);
            };
            arm(kRandOpStateGet + k, [&] { b.ret(b.load(word_lv(), l), l); });
            arm(kRandOpStateSet + k, [&] { b.assign(word_lv(), arg, l); });
        }
    }
    b.ret(b.constant(module_.pool.put_int(u64, 0), l), l);
    module_.set_function(id,
                         ir::Function{ .name        = std::string(clt.name) + ".randops",
                                       .return_type = u64,
                                       .param_types = std::move(frame.param_types),
                                       .arg_dirs    = std::vector<ir::ArgDir>(3, ir::ArgDir::In),
                                       .span        = span_of(clt),
                                       .ir          = b.finish(),
                                       .local_types = std::move(frame.ctx.local_types) });
}

// slang rewrites both randomize() and std::randomize() into a system call named
// "randomize" (CallExpression::fromLookup); they differ in which system
// subroutine it calls, the free one or the class method.
bool is_scope_randomize(const slang::ast::CallExpression& call) {
    const auto& sci = std::get<1>(call.subroutine);
    return sci.subroutine == sci.scope->getCompilation().getSystemSubroutine("randomize");
}

// Whether a call uses the object of the enclosing method (`this`, LRM 8.8): the one test every scan
// that decides whether a body needs `this` goes through. A receiver is the call's thisClass(), or for
// constraint_mode and a class randomize() its first argument, so a bare call has none. A bare
// built-in randomization method acts on `this` (LRM 18.9, 18.13).
bool uses_implicit_object(const slang::ast::CallExpression& call) {
    if (call.thisClass() != nullptr) {
        return false;
    }
    const auto args = call.arguments();
    if (call.subroutine.index() == 0) {
        const SubroutineSymbol& sub = called_subroutine(call);
        if (!sub.flags.has(slang::ast::MethodFlags::BuiltIn)) {
            return sub.thisVar != nullptr || sub.isVirtual();
        }
    }
    // slang binds the built-in randomization methods of a class as system calls, so the name is the
    // method's. A receiver is the first argument: a member access for constraint_mode (its block),
    // an object for randomize. A bare block name reads the object when there is one (LRM 18.5.2).
    const std::string_view name = call.getSubroutineName();
    if (name == "randomize") {
        return !is_scope_randomize(call) && (args.empty() || !args[0]->type->isClass());
    }
    if (name == "constraint_mode") {
        return args.empty() || args[0]->kind != ExpressionKind::MemberAccess;
    }
    return name == "rand_mode" || name == "srandom" || name == "get_randstate" || name == "set_randstate";
}

// `obj.randomize()`, a bare `randomize()` in a class method, and
// `std::randomize(...)` (LRM 18.4 / 18.12).
ir::Index Lowerer::lower_randomize_call(const CallExpression& call, hir::Builder& b, ir::SourceLoc l) {
    const auto& sci = std::get<1>(call.subroutine);
    const auto* info    = std::get_if<slang::ast::CallExpression::RandomizeCallInfo>(&sci.extraInfo);
    const bool  inlined = info != nullptr && info->inlineConstraints != nullptr;
    const auto  args    = call.arguments();
    if (is_scope_randomize(call)) {
        return lower_scope_randomize(call, inlined ? info->inlineConstraints : nullptr, b, l);
    }
    ir::Index                    self{};
    const slang::ast::ClassType* clt = nullptr;
    size_t                       k   = 0;
    if (!args.empty() && args[0]->type->isClass()) {
        self = lower_expr(*args[0], b);
        clt  = &args[0]->type->getCanonicalType().as<slang::ast::ClassType>();
        k    = 1;
    } else {
        std::tie(self, clt) = implicit_this(b, l);
    }
    // The arguments, `null` naming nothing, are the random variables of this call
    // (LRM 18.11); the callee's session takes the names.
    const bool named = k < args.size();
    // By ordinal, a bit for each named variable: of the object's, then of the static
    // ones (rt_rand_begin).
    std::vector<uint64_t> names[2];
    if (named) {
        for (; k < args.size(); ++k) {
            if (args[k]->type->isNull()) {
                continue;
            }
            const slang::ast::Symbol* sym  = args[k]->getSymbolReference();
            const auto                it   = sym != nullptr ? rand_ordinal_.find(sym) : rand_ordinal_.end();
            const auto*               prop = sym != nullptr ? sym->as_if<slang::ast::ClassPropertySymbol>() : nullptr;
            const bool shared              = prop != nullptr && prop->lifetime == slang::ast::VariableLifetime::Static;
            if (it == rand_ordinal_.end()) {
                if (shared && prop->randMode != slang::ast::RandMode::None) {
                    const char* why = static_rand_unsupported(*prop);
                    if (why != nullptr) {
                        unsupported(E(220), why);
                    }
                    internal_error("internal: a static rand property without a rand ordinal");
                }
                // TODO: LRM 18.11 lets randomize(x) name a non-rand property,
                // making it random for that call only; it has no ordinal to name it by.
                unsupported(E(223), "randomize() argument naming a non-rand property is not supported");
            }
            std::vector<uint64_t>& words = names[shared ? 1 : 0];
            words.resize(std::max<size_t>(words.size(), it->second / 64 + 1));
            words[it->second / 64] |= uint64_t{ 1 } << (it->second % 64);
        }
    }
    const ir::Ref u64   = make_int_type(64, false);
    const auto    word  = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    ir::Index     table = word(0);
    if (named) {
        std::vector<ir::Operand> words{ word(names[0].size()), word(names[1].size()) };
        for (const std::vector<uint64_t>& kind : names) {
            for (const uint64_t bits : kind) {
                words.emplace_back(word(bits));
            }
        }
        table = b.rand_query(ir::RandOp::Names, words, u64, l);
    }
    if (inlined) {
        return lower_inline_randomize(call, *info, *clt, self, table, named, b, l);
    }
    return emit_randomize_dispatch(*clt, self, table, named ? kRandStepStartNamed : kRandStepStart, b, l);
}

// `obj.randomize(...) with {...}` (LRM 18.7): a session whose solve of the object called is
// run here, so that the inline block reads the caller's state where the call is, after every
// pre_randomize, and each time a solve describes the parts again. The object's $randomize
// does the rest, by the steps of any call.
ir::Index Lowerer::lower_inline_randomize(const CallExpression&                                call,
                                          const slang::ast::CallExpression::RandomizeCallInfo& info,
                                          const slang::ast::ClassType&                         clt,
                                          ir::Index                                            self,
                                          ir::Index                                            names,
                                          bool                                                 named,
                                          hir::Builder&                                        b,
                                          ir::SourceLoc                                        l) {
    ankerl::unordered_dense::set<const slang::ast::Symbol*> block_named;
    ankerl::unordered_dense::set<const slang::ast::Symbol*> block_sized;
    if (!info.inlineConstraints->bad()) {
        collect_constraint_props(*info.inlineConstraints, block_named, block_sized);
    }
    // The bodies of $randomize were compiled against what the scan of the design found.
    if (!receives_inline(clt)) {
        internal_error("internal: an inline constraint block that the scan of the design did not find");
    }
    for (const auto& [mine, scanned] :
         { std::pair{ &block_named, &rng_classes_->inline_named }, std::pair{ &block_sized, &rng_classes_->sized } }) {
        if (std::ranges::any_of(*mine, [&](const slang::ast::Symbol* p) { return !scanned->contains(p); })) {
            internal_error("internal: an inline constraint block that the scan of the design did not find");
        }
    }
    const ir::Ref u64       = make_int_type(64, false);
    const ir::Ref i32       = make_int_type(32, false);
    const ir::Ref class_ref = lower_class_type(clt);
    const auto    word      = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto    when      = [&](ir::Index cond, auto&& emit) {
        b.open_region();
        emit();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(cond, then_region, else_region, l);
    };
    // The receiver is evaluated once, into a cell.
    const TempCell object = make_temp_cell(class_ref, "rand_object");
    b.assign(object.lv(b, l), self, l);
    const std::array<ir::Operand, 1> seed{ word(0) }; // no value is drawn from this session's generator
    const ir::Index                  session = b.rand_query(ir::RandOp::BeginScope, seed, u64, l);
    const auto                       step    = [&](uint64_t what) {
        return b.convert(emit_randomize_dispatch(clt, b.load(object.lv(b, l), l), session, what, b, l), u64, false, l);
    };
    const std::array<ir::Operand, 2> root{ session, b.load(object.lv(b, l), l) };
    b.rand_ctl(ir::RandOp::Root, root, l);
    if (named) {
        const std::array<ir::Operand, 2> table{ session, names };
        b.rand_ctl(ir::RandOp::UseNames, table, l);
    }
    // Dispatch on a null handle fails here, before anything of the block is evaluated.
    (void)step(kRandStepBind);
    // The object called is solved here with the block, and the other objects of the call
    // then in their turns (LRM 18.5.8).
    const auto solve_all = [&]() -> std::optional<ir::Index> {
        // Whether each variable the block names is random in the call, asked of the object once
        // the hooks have run, 32 to a question.
        const auto bit_of_call = [&](ir::Index bits, const slang::ast::ClassPropertySymbol& prop) {
            const ir::Index at = b.binary(hir::Inst::Tag::Srl, bits, word(rand_ordinal_.at(&prop) % 32), l);
            return b.binary(hir::Inst::Tag::Band, at, word(1), l);
        };
        const auto half_of = [&](const slang::ast::ClassPropertySymbol& prop) {
            return kRandStepActive + rand_ordinal_.at(&prop) / 32;
        };
        std::vector<uint64_t> asked;
        for (const slang::ast::Symbol* symbol : block_named) {
            const auto& prop = symbol->as<slang::ast::ClassPropertySymbol>();
            // Of an array of handles only the size can be random (LRM 18.4).
            const RandShape shape = rand_shape(prop.getType());
            if (prop.lifetime != slang::ast::VariableLifetime::Static && (!shape.leaf->isClass() || shape.dynamic())) {
                // Laying out its class gives the property its ordinal.
                (void)lower_class_type(prop.getParentScope()->asSymbol().as<slang::ast::ClassType>());
                if (rand_ordinal_.contains(&prop)) {
                    asked.push_back(half_of(prop));
                }
            }
        }
        // In order, so that the code does not depend on the table's.
        std::ranges::sort(asked);
        asked.erase(std::ranges::unique(asked).begin(), asked.end());
        ankerl::unordered_dense::map<uint64_t, TempCell> actives;
        for (const uint64_t what : asked) {
            const TempCell cell = make_temp_cell(u64, "rand_active");
            b.assign(cell.lv(b, l), step(what), l);
            actives.emplace(what, cell);
        }

        const InlineCall inline_call{
            .constraints = info.inlineConstraints,
            .object      = info.objectVar,
            .self        = &object,
            .active =
              [&](const slang::ast::ClassPropertySymbol& prop) {
                  const auto found = actives.find(half_of(prop));
                  if (found == actives.end()) {
                      internal_error("internal: a variable of an inline constraint block was not asked about");
                  }
                  return bit_of_call(b.load(found->second.lv(b, l), l), prop);
              },
            .active_of =
              [&](ir::Index held, const slang::ast::ClassType& cls, const slang::ast::ClassPropertySymbol& prop) {
                  const ir::Index bits = emit_randomize_dispatch(cls, held, session, half_of(prop), b, l);
                  return bit_of_call(b.convert(bits, u64, false, l), prop);
              },
            .describe = [&] { (void)step(kRandStepDescribe); },
            .solve = [&] { return step(kRandStepSolveDescribed); },
            .session = session,
            .find =
              [&](ir::Place place, const slang::ast::Type&) {
                  const std::array<ir::Operand, 2> ask{ session, place };
                  const ir::Index                  wanted = b.rand_query(ir::RandOp::AliasAsk, ask, u64, l);
                  // The objects offer their variables once for all the reads that follow.
                  when(b.binary(hir::Inst::Tag::Ne, wanted, word(0), l), [&] {
                      const std::array<ir::Operand, 1> over{ session };
                      b.call(rand_alias(class_ref), over, l);
                  });
              },
        };
        // The block sees the variables of the handle's class; an interface class has none.
        const auto            found = class_rand_.find(&clt);
        const ClassRand       rd    = found != class_rand_.end() ? found->second : ClassRand{}; // a copy
        const ConstraintSolve solve = emit_constraint_solve(
          clt,
          rd,
          b.load(object.lv(b, l), l),
          class_ref,
          [&](const RandProp& p) { return inline_call.active(*p.sym); },
          b,
          &inline_call,
          std::nullopt,
          inline_call.solve);

        const TempCell result = make_temp_cell(i32, "rand_solved");
        b.assign(result.lv(b, l), b.constant(module_.pool.put_int(i32, 0), l), l);
        when(b.binary(hir::Inst::Tag::Ne, solve.ok, word(0), l), [&] {
            const std::array<ir::Operand, 2> rest{ session, word(1) };
            b.assign(result.lv(b, l), ir::as_value(b.call(rand_solve(class_ref), rest, l)), l);
        });
        return b.load(result.lv(b, l), l);
    };
    const ir::Index                  ok = emit_rand_call(class_ref, session, solve_all, [] {}, b, l);
    const std::array<ir::Operand, 1> token{ session };
    b.rand_ctl(ir::RandOp::End, token, l);
    return b.convert(ok, lower_type(*call.type), call.type->isSigned(), l);
}

ir::Index Lowerer::emit_writable(ir::Place place, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref u64   = make_int_type(64, false);
    const auto    word  = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    ir::Index     valid = b.constant(module_.pool.put_int(make_int_type(1, false), 1), l);
    for (ir::Place at = place;;) {
        const ir::Index      i   = ir::place_as_value(at);
        const hir::Inst::Tag tag = b.tag(i);
        if (tag != hir::Inst::Tag::ElemSelect && tag != hir::Inst::Tag::MemberSelect &&
            tag != hir::Inst::Tag::AssocSelect) {
            return valid;
        }
        if (tag == hir::Inst::Tag::ElemSelect) {
            const auto          select = b.extra_data<ir::ElemSelect>(b.payload(i).op_extra.extra);
            const ir::Type      array  = std::get<ir::Type>(module_.pool.get(select.array_type));
            ir::Index           index  = select.index;
            const ir::ValueType t      = b.type_of(index);
            if (t.four_state) {
                valid = b.binary(hir::Inst::Tag::Band,
                                 valid,
                                 b.unary(hir::Inst::Tag::Lnot, b.unary(hir::Inst::Tag::IsUnknown, index, l), l),
                                 l);
                index = b.to_two(index, make_int_type(t.width, false), l);
            }
            // As rand_element_at: an index below the range reads as one far above it.
            const ir::Ref wide  = make_int_type(std::max(64u, t.width), false);
            const bool    fixed = array.kind == ir::Type::Kind::UnpackedArray;
            const int64_t lower = fixed ? std::min(array.left, array.right) : 0;
            ir::Index     bound = fixed ? word(static_cast<uint64_t>(std::abs(int64_t{ array.left } - array.right)) + 1)
                                        : b.convert(b.container_size(b.base_of(at), l), u64, false, l);
            if (array.kind == ir::Type::Kind::Queue) {
                bound = b.binary(hir::Inst::Tag::Add, bound, word(1), l); // q[$+1] appends
                if (array.left != 0) {                                    // up to N+1 elements of [$:N]
                    const ir::Index most = word(static_cast<uint64_t>(array.left) + 1);
                    bound                = b.select(b.binary(hir::Inst::Tag::ULt, bound, most, l), bound, most, l);
                }
            }
            const ir::Index offset = b.binary(hir::Inst::Tag::Sub,
                                              b.convert(index, wide, true, l),
                                              b.convert(word(static_cast<uint64_t>(lower)), wide, true, l),
                                              l);
            valid = b.binary(hir::Inst::Tag::Band,
                             valid,
                             b.binary(hir::Inst::Tag::ULt, offset, b.convert(bound, wide, false, l), l),
                             l);
        }
        at = b.base_of(at);
    }
}

ir::Index Lowerer::emit_scope_block(std::span<const std::pair<const Expression*, AssignTarget>>       values,
                                    const slang::ast::Constraint&                                     block,
                                    slang::function_ref<void(const Expression&, const AssignTarget&)> draw_whole,
                                    hir::Builder&                                                     b,
                                    ir::SourceLoc                                                     l) {
    const ir::Ref u64   = make_int_type(64, false);
    const auto    word  = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto    where = [&](ir::Index cond, slang::function_ref<void()> then, slang::function_ref<void()> other) {
        b.open_region();
        then();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        other();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(cond, then_region, else_region, l);
    };
    const auto linkable = [](const slang::ast::Type& type) {
        const slang::ast::Type& leaf = *rand_shape(type).leaf;
        return leaf.isIntegral() && leaf.getBitWidth() <= 64;
    };
    ScopeCall scope;
    for (const auto& [target, bound] : values) {
        scope.arguments.push_back({ target, std::get<ir::Place>(bound.storage) });
        scope.types.push_back(rand_shape(*target->type).leaf);
    }
    for (size_t k = 1; k < scope.arguments.size() && !scope.by_address; ++k) {
        for (size_t j = 0; j < k && !scope.by_address; ++j) {
            scope.by_address = may_be_one_variable(*scope.arguments[j].expr, *scope.arguments[k].expr);
        }
    }
    const std::array<ir::Operand, 1> seed{ b.convert(b.urandom(l), u64, false, l) };
    const ir::Index                  session = b.rand_query(ir::RandOp::BeginScope, seed, u64, l);
    // Offers the arguments to the lookups of the call, as their state and, above it, their
    // type: 1 a constraint can take, 3 is wider than it takes. An element of an associative
    // array has no address yet, and only its own name reaches it.
    for (uint32_t k = 0; k < scope.arguments.size(); ++k) {
        const Expression&       target = *scope.arguments[k].expr;
        const slang::ast::Type& type   = target.type->getCanonicalType();
        if (is_associative_element(target) || !rand_shape(type).leaf->isIntegral()) {
            continue;
        }
        const uint64_t how   = (linkable(type) ? 1 : 3) | scope.type_code(*scope.types[k]) << 8;
        const auto     offer = [&](ir::Place row, ir::Index first) {
            const std::array<ir::Operand, 6> args{ session, row, word(0), word(k), first, word(how) };
            b.rand_ctl(ir::RandOp::AliasOffer, args, l);
        };
        emit_alias_rows(scope.arguments[k].place, rand_shape(type), offer, b, l);
    }
    const auto find = [&](ir::Place place, const slang::ast::Type& type) {
        const std::array<ir::Operand, 3> ask{ session, place, word(scope.type_code(type)) };
        (void)b.rand_query(ir::RandOp::AliasAsk, ask, u64, l);
    };

    // An argument whose index is invalid is no variable to set: the call assigns nothing and
    // returns 0 (LRM 18.12; LRM_NOTES 162).
    ir::Index valid = b.constant(module_.pool.put_int(make_int_type(1, false), 1), l);
    for (const ScopeArgument& argument : scope.arguments) {
        valid = b.binary(hir::Inst::Tag::Band, valid, emit_writable(argument.place, b, l), l);
    }
    const TempCell ok = make_temp_cell(u64, "rand_ok");
    b.assign(ok.lv(b, l), word(0), l);
    const TempCell self = make_temp_cell(u64, "rand_self");
    b.assign(self.lv(b, l), word(0), l);
    const InlineCall inline_call{
        .constraints = &block, .self = &self, .describe = [] {}, .session = session, .find = find, .scope = &scope
    };

    // An argument, or element of one, that the solve holds takes its value from there, any
    // other is drawn. Where names are looked up by address, so is the variable.
    const auto                       draw   = [&] { return b.urandom(l); };
    const std::function<ir::Index()> drawer = draw;
    const auto                       take   = [&](uint32_t                             k,
                                                  ir::Place                            elem,
                                                  ir::Index                            number,
                                                  const slang::ast::Type&              type,
                                                  slang::function_ref<void(ir::Index)> write) {
        ir::Index object = word(0), key = word(k), element = number;
        if (scope.by_address) {
            find(elem, type);
            const auto answer = [&](uint64_t which) {
                const std::array<ir::Operand, 2> args{ session, word(which) };
                return b.rand_query(ir::RandOp::Alias, args, u64, l);
            };
            // Only an exact match has a value of the solve.
            object  = answer(1);
            key     = b.select(b.binary(hir::Inst::Tag::Eq, answer(0), word(1), l), answer(2), word(~uint64_t{ 0 }), l);
            element = answer(3);
        }
        const std::array<ir::Operand, 5> args{ session, object, key, element, word(0) };
        const ir::Index                  held = b.rand_query(ir::RandOp::CrvResult, args, u64, l);
        where(
          b.binary(hir::Inst::Tag::Ne, held, word(0), l),
          [&] {
              const std::array<ir::Operand, 1> found{ held };
              write(b.convert(b.rand_query(ir::RandOp::CrvValue, found, u64, l), lower_type(type), type.isSigned(), l));
          },
          [&] {
              if (const std::optional<ir::Index> value = draw_rand_value(type, drawer, b, l)) {
                  write(*value);
              }
          });
    };
    const auto assign = [&](ir::Index solved) {
        where(
          b.binary(hir::Inst::Tag::Ne, solved, word(0), l),
          [&] {
              for (uint32_t k = 0; k < values.size(); ++k) {
                  const auto& [target, bound] = values[k];
                  const slang::ast::Type& ty  = target->type->getCanonicalType();
                  if (!linkable(ty)) {
                      draw_whole(*target, bound);
                  } else if (rand_shape(ty).dims.empty()) {
                      take(k, scope.arguments[k].place, word(0), ty, [&](ir::Index value) {
                          write_target(bound, value, b, loc(*target));
                      });
                  } else {
                      for_each_rand_element(
                        scope.arguments[k].place,
                        ty,
                        [&](ir::Place elem, ir::Index number, const slang::ast::Type& type) {
                            take(k, elem, number, type, [&](ir::Index value) { b.assign(elem, value, l); });
                        },
                        b,
                        l);
                  }
              }
          },
          [] {});
    };
    where(
      valid,
      [&] {
          const ConstraintSolve solve = emit_scope_solve(inline_call, b, l);
          b.assign(ok.lv(b, l), solve.ok, l);
          assign(solve.ok);
      },
      [&] {
          if (scope.arguments.empty()) {
              return; // no index to be invalid
          }
          const slang::SourceRange at = scope.arguments.front().expr->sourceRange;
          emit_report(b,
                      static_cast<uint32_t>(ir::Severity::Warning),
                      banner_at(at.start()),
                      "std::randomize() returns 0: the index of an argument is invalid",
                      {},
                      l);
      });
    const std::array<ir::Operand, 1> token{ session };
    b.rand_ctl(ir::RandOp::End, token, l);
    return b.load(ok.lv(b, l), l);
}

// `std::randomize(a, b, ...)` (LRM 18.12). A `with` block constrains the arguments
// (18.12.1); with no argument the call changes nothing and only checks it. It "behaves exactly the same
// as a class randomize method", on variables of the scope: no object is called, and
// the variables are drawn from the CALLING THREAD's RNG — which needs no new
// machinery, as `$urandom`'s analysis already gives the process its own stream.
//
// The objects that class handle arguments refer to are randomized as the rand members
// of an object are (LRM 18.5.8), in a session: its pre_randomize hooks run before any
// variable is assigned, and its post_randomize hooks after (LRM 18.6.2).
ir::Index Lowerer::lower_scope_randomize(const CallExpression&         call,
                                         const slang::ast::Constraint* block,
                                         hir::Builder&                 b,
                                         ir::SourceLoc                 l) {
    const auto                       draw   = [&] { return b.urandom(l); };
    const std::function<ir::Index()> drawer = draw;
    const auto                       assign = [&](const Expression& target, const AssignTarget& bound) {
        const slang::ast::Type& ty = target.type->getCanonicalType();
        if (!rand_shape(ty).dims.empty()) {
            emit_rand_value(std::get<ir::Place>(bound.storage), ty, drawer, b, loc(target));
        } else if (const std::optional<ir::Index> value = draw_rand_value(ty, drawer, b, loc(target))) {
            write_target(bound, *value, b, loc(target));
        }
    };
    const ir::Ref u64 = make_int_type(64, false);
    // Every argument is evaluated here, at the call, which can call randomize(): the
    // handles to their objects, and a variable to its place, whose indices and objects
    // are those of the call. Its address is looked up when it is assigned, which can be
    // after hooks have moved it.
    struct Roots {
        std::variant<ir::Index, ir::Place> handle; // a single one, or an array of them
        const slang::ast::Type*            type;   // of the array, for its elements
    };
    std::vector<Roots>                                      roots;
    std::vector<std::pair<const Expression*, AssignTarget>> values;
    ir::Ref                                                 any_ref = ir::Ref::Invalid;
    for (const Expression* arg : call.arguments()) {
        const Expression& target =
          arg->kind == ExpressionKind::Assignment ? arg->as<slang::ast::AssignmentExpression>().left() : *arg;
        const slang::ast::Type& ty = target.type->getCanonicalType();
        if (const char* why = rand_type_unsupported(ty); why != nullptr) {
            unsupported(E(220), why);
        }
        const RandShape shape = rand_shape(ty);
        if (!shape.leaf->isClass()) {
            values.emplace_back(&target, bind_place(target, b));
            continue;
        }
        any_ref = lower_type(*shape.leaf);
        if (shape.dims.empty()) {
            roots.push_back({ .handle = lower_expr(target, b), .type = &ty });
        } else {
            roots.push_back({ .handle = std::get<ir::Place>(bind_place(target, b).storage), .type = &ty });
        }
    }
    if (block != nullptr) {
        if (!roots.empty()) {
            // TODO: inline constraints of std::randomize (LRM 18.12.1): the variables of the
            // block and of the handles' objects are solved together.
            unsupported(E(222),
                        "inline constraints on std::randomize() with a class handle argument are not supported");
        }
        // A name of the block finds a variable, an element or a member of it, which a part
        // of a packed value is not (LRM_NOTES 162).
        const auto packed_part = [](const Expression* at) {
            while (true) {
                if (const auto* member = at->as_if<slang::ast::MemberAccessExpression>()) {
                    if (member->value().type->isIntegral()) {
                        return true;
                    }
                    at = &member->value();
                } else if (const auto* select = at->as_if<slang::ast::ElementSelectExpression>()) {
                    if (select->value().type->isIntegral()) {
                        return true;
                    }
                    at = &select->value();
                } else {
                    return false; // slang takes no range select as an argument
                }
            }
        };
        if (std::ranges::any_of(values, [&](const auto& value) { return packed_part(value.first); })) {
            unsupported(
              E(222),
              "inline constraints on std::randomize() with a part of a packed value as argument are not supported");
        }
        // TODO: inline constraints of std::randomize (LRM 18.12.1): a key computed in the
        // call names no one element of an associative array, nor anything below one.
        const auto computed_key = [&](const auto& value) {
            for (const Expression* at = value.first;;) {
                if (const auto* member = at->template as_if<slang::ast::MemberAccessExpression>()) {
                    at = &member->value();
                } else if (const auto* select = at->template as_if<slang::ast::ElementSelectExpression>()) {
                    if (select->value().type->isAssociativeArray() && !try_const_int(select->selector())) {
                        return true;
                    }
                    at = &select->value();
                } else {
                    return false;
                }
            }
        };
        if (std::ranges::any_of(values, computed_key)) {
            unsupported(E(222),
                        "inline constraints on std::randomize() with an associative array element argument whose key "
                        "is not an integer constant are not supported");
        }
        return b.convert(
          emit_scope_block(values, *block, assign, b, l), lower_type(*call.type), call.type->isSigned(), l);
    }
    if (roots.empty()) {
        for (const auto& [target, bound] : values) {
            assign(*target, bound);
        }
        return b.constant(module_.pool.put_int(lower_type(*call.type), 1), l);
    }
    const std::array<ir::Operand, 1> seed{ b.convert(draw(), u64, false, l) };
    const ir::Index                  session = b.rand_query(ir::RandOp::BeginScope, seed, u64, l);
    for (const Roots& given : roots) {
        const auto add = [&](ir::Index object) {
            const std::array<ir::Operand, 2> args{ session, object };
            b.rand_ctl(ir::RandOp::Root, args, l);
        };
        if (const ir::Index* object = std::get_if<ir::Index>(&given.handle)) {
            add(*object);
            continue;
        }
        for_each_rand_element(
          std::get<ir::Place>(given.handle),
          *given.type,
          [&](ir::Place elem, ir::Index, const slang::ast::Type&) { add(b.load(elem, l)); },
          b,
          l);
    }
    // A static variable that is an argument is assigned by this call, not again as a
    // variable of one of its objects. An element of a static array is assigned as the
    // argument and again with its array, if an object of the call has it.
    for (const auto& [target, bound] : values) {
        const auto* prop = whole_static_rand(*target);
        if (prop != nullptr && static_rand_unsupported(*prop) == nullptr) {
            const std::array<ir::Operand, 2> args{ session, b.signal(declare_static_prop(*prop), l) };
            (void)b.rand_query(ir::RandOp::Take, args, u64, l);
        }
    }
    // Every pre_randomize has run: the constraints of the objects are solved, then the
    // variables of the scope are assigned here and those of the objects in the other half.
    const auto solve = [&]() -> std::optional<ir::Index> {
        if (!design_solves()) {
            return std::nullopt;
        }
        const std::array<ir::Operand, 2> all{ session, b.constant(module_.pool.put_int(u64, 0), l) };
        return ir::as_value(b.call(rand_solve(any_ref), all, l));
    };
    const auto assign_all = [&] {
        for (const auto& [target, bound] : values) {
            assign(*target, bound);
        }
    };
    const ir::Index                  ok = emit_rand_call(any_ref, session, solve, assign_all, b, l);
    const std::array<ir::Operand, 1> token{ session };
    b.rand_ctl(ir::RandOp::End, token, l);
    return b.convert(ok, lower_type(*call.type), call.type->isSigned(), l);
}

// The `on_off` argument of rand_mode as a 64-bit 1 or 0. The formal is a `bit`
// (LRM 18.8), so the actual is truncated to it first.
ir::Index Lowerer::rand_mode_on(const Expression& on_off, hir::Builder& b, ir::SourceLoc l) {
    // The argument is assigned to the bit formal (LRM 18.8, 18.9), so a real value converts as any
    // assignment of one does.
    const ir::Index on = coerce(lower_expr(on_off, b), *on_off.type, make_int_type(1, false), b, l, false);
    return b.convert(on, make_int_type(64, false), false, l);
}

// `x.rand_mode()` / `x.rand_mode(on)` on one rand property (LRM 18.8). slang
// models this as a system method whose receiver is arguments()[0]; the property's
// ordinal is static, only the address of the mask it lives in is not, so the work
// is done by the object's own `$randops`.
ir::Index Lowerer::lower_rand_mode_call(const CallExpression& call, hir::Builder& b, ir::SourceLoc l) {
    const auto args = call.arguments();
    if (args.empty()) {
        internal_error("internal: a rand_mode call without its random variable");
    }
    const Expression&         target = *args[0];
    // LRM 18.8: "This form of rand_mode() only accepts singular variables".
    if (args.size() == 1 && !target.type->isSingular()) {
        cur_range_ = call.sourceRange;
        illegal(E(224), "rand_mode() query only accepts singular variables (LRM 18.8)");
    }
    // The mode of a whole property only: an element or a select of one would switch the whole
    // property, since rand_mode is one bit per property. Refused here, whatever the target's
    // object and whatever the array (LRM 18.8 allows the element).
    if (target.kind != ExpressionKind::NamedValue && target.kind != ExpressionKind::MemberAccess) {
        cur_range_ = call.sourceRange;
        unsupported(E(225), "rand_mode is supported on a whole rand property only");
    }
    const slang::ast::Symbol* sym    = target.getSymbolReference();
    const auto*               prop   = sym != nullptr ? sym->as_if<slang::ast::ClassPropertySymbol>() : nullptr;
    const bool                shared = prop != nullptr && prop->lifetime == slang::ast::VariableLifetime::Static;
    // A static property's rand_mode is one flag for all instances (LRM 18.8), so
    // it is read and written where it lives, whatever object names it, and needs
    // no class layout: a static method may be lowered before its class is.
    if (whole_static_rand(target) != nullptr) {
        if (const char* why = static_rand_unsupported(*prop)) {
            unsupported(E(220), why);
        }
        if (target.kind == ExpressionKind::MemberAccess) {
            (void)lower_expr(target.as<slang::ast::MemberAccessExpression>().value(), b);
        }
        const ir::Ref u64 = make_int_type(64, false);
        ir::Index     result{};
        if (args.size() > 1) {
            const ir::Index on = rand_mode_on(*args[1], b, l);
            set_mode(static_mode(*prop, b, l), on, b, l);
            result = b.constant(module_.pool.put_int(u64, 0), l);
        } else {
            result = get_mode(static_mode(*prop, b, l), b, l);
        }
        return b.convert(result, lower_type(*call.type), call.type->isSigned(), l);
    }
    const auto it = sym != nullptr ? rand_ordinal_.find(sym) : rand_ordinal_.end();
    if (it == rand_ordinal_.end() || shared) {
        // TODO: rand_mode on a SUBELEMENT of a rand property (LRM 18.8) — it
        // needs a per-element enable, not one bit per property.
        unsupported(E(225), "rand_mode is supported on a whole rand property only");
    }
    const uint32_t               ordinal = it->second;
    ir::Index                    self{};
    const slang::ast::ClassType* clt = nullptr;
    if (target.kind == ExpressionKind::MemberAccess) {
        const Expression& recv = target.as<slang::ast::MemberAccessExpression>().value();
        if (!recv.type->isClass()) {
            internal_error("internal: a rand property selected from a value that is not a class handle");
        }
        self = lower_expr(recv, b);
        clt  = &recv.type->getCanonicalType().as<slang::ast::ClassType>();
    } else {
        std::tie(self, clt) = implicit_this(b, l);
    }
    const ir::Ref u64 = make_int_type(64, false);
    ir::Index     op  = b.constant(module_.pool.put_int(u64, kRandOpModeQuery), l);
    ir::Index     arg = b.constant(module_.pool.put_int(u64, ordinal), l);
    if (args.size() > 1) {
        // The task form: `ordinal << 1 | on`.
        const ir::Index on  = rand_mode_on(*args[1], b, l);
        op                  = b.constant(module_.pool.put_int(u64, kRandOpModeOne), l);
        const ir::Index tag = b.constant(module_.pool.put_int(u64, uint64_t{ ordinal } << 1), l);
        arg                 = b.binary(hir::Inst::Tag::Bor, tag, on, l);
    }
    return b.convert(
      emit_randops_dispatch(*clt, self, op, arg, b, l), lower_type(*call.type), call.type->isSigned(), l);
}

// The state of a `static` constraint block's mode, one for all objects of its class (LRM 18.5.10).
// A set bit is off, so zeroed storage starts on.
ir::Signal Lowerer::static_constraint_state(const slang::ast::ConstraintBlockSymbol& block) {
    if (const auto it = constraint_off_.find(&block); it != constraint_off_.end()) {
        return it->second;
    }
    const slang::ast::Scope* scope = block.getParentScope();
    if (globals_ != nullptr && this != globals_ && is_global_scope(scope)) {
        // A block of a package or `$unit` class is one for the design (see declare_static_prop).
        const Restore<const slang::ast::Scope*> restore(globals_->scope_, scope);
        const ir::Signal                        sig = globals_->static_constraint_state(block);
        constraint_off_.emplace(&block, sig);
        return sig;
    }
    const ir::Signal sig = register_static_member(scope,
                                                  std::string(block.name) + "$off",
                                                  make_int_type(1, false),
                                                  to_source_loc(block.location),
                                                  nullptr);
    constraint_off_.emplace(&block, sig);
    return sig;
}

// Where the mode of block `block` of the class's chain is kept: a bit of the object's words, or
// for a static block, its signal.
Lowerer::ModeBit Lowerer::constraint_mode_bit(const ClassRand& rd,
                                              size_t           block,
                                              ir::Place        body,
                                              ir::Ref          class_ref,
                                              hir::Builder&    b,
                                              ir::SourceLoc    l) {
    const RandBlock& rb = rd.blocks[block];
    if (!rb.ordinal) {
        return static_mode(*rb.symbol, b, l);
    }
    return object_mode(rd.block_modes,
                       body,
                       class_ref,
                       b.constant(module_.pool.put_int(make_int_type(64, false), *rb.ordinal), l),
                       b,
                       l);
}

// The object's bit of the block at `position`, known only when the call runs. A static block has no
// bit in the object's words; the caller tells those apart.
Lowerer::ModeBit Lowerer::constraint_mode_at(const ClassRand& rd,
                                             ir::Place        body,
                                             ir::Ref          class_ref,
                                             ir::Index        position,
                                             hir::Builder&    b,
                                             ir::SourceLoc    l) {
    return object_mode(rd.block_modes, body, class_ref, position, b, l);
}

// Whether the receiver of a call is written through `super` or a class scope (`super.s.f()`, `A::s.f()`),
// which names the declaration of the class (LRM 8.15, 8.23). slang does not keep the syntax of a bare
// symbol that a class scope names, so it is read from the call's own syntax.
bool receiver_by_declaration(const CallExpression& call) {
    const auto* member   = callee_scoped_name(call);
    const auto* receiver = member != nullptr ? member->left->as_if<slang::syntax::NameSyntax>() : nullptr;
    return receiver != nullptr && slang::ast::namesClassVersion(*receiver);
}

// Whether the receiver of a call is written through `super` or a class scope (`super.c`, `A::c`; LRM 8.15,
// 8.23). `local::` is a scope of a `randomize() with`, not a class.
bool receiver_is_class_scope(const CallExpression& call) {
    const auto* member   = callee_scoped_name(call);
    const auto* receiver = member != nullptr ? member->left->as_if<slang::syntax::ScopedNameSyntax>() : nullptr;
    if (receiver == nullptr) {
        return false;
    }
    if (receiver->separator.kind == slang::parsing::TokenKind::DoubleColon) {
        return receiver->left->kind != slang::syntax::SyntaxKind::LocalScope;
    }
    if (receiver->separator.kind != slang::parsing::TokenKind::Dot) {
        return false;
    }
    const slang::syntax::SyntaxNode* qualifier = receiver->left;
    if (qualifier != nullptr && qualifier->kind == slang::syntax::SyntaxKind::ScopedName) {
        qualifier = qualifier->as<slang::syntax::ScopedNameSyntax>().right;
    }
    return qualifier != nullptr && qualifier->kind == slang::syntax::SyntaxKind::SuperHandle;
}

// The base class of `k`, or null.
const slang::ast::ClassType* base_class_or_null(const slang::ast::ClassType& k) {
    const slang::ast::Type* base = k.getBaseClass();
    return base != nullptr ? &base->getCanonicalType().as<slang::ast::ClassType>() : nullptr;
}

// The nearest class from `from` up its base chain that declares a block named `name`, or null. Scope::find
// also returns the members a class inherits (as transparent members), so the block must be the class's own.
const slang::ast::ClassType* declaring_class(const slang::ast::ClassType& from, std::string_view name) {
    for (const slang::ast::ClassType* k = &from; k != nullptr; k = base_class_or_null(*k)) {
        const slang::ast::Symbol* own = k->find(name);
        if (own != nullptr && own->as_if<ConstraintBlockSymbol>() != nullptr && own->getParentScope() == k) {
            return k;
        }
    }
    return nullptr;
}

// Whether `sub` is `base` or a class derived from it.
bool derives_from(const slang::ast::ClassType& sub, const slang::ast::ClassType& base) {
    for (const slang::ast::ClassType* k = &sub; k != nullptr; k = base_class_or_null(*k)) {
        if (k == &base) {
            return true;
        }
    }
    return false;
}

// A constraint block declared in a class, by name (ScopeBlockScan).
struct BlockDecl {
    std::string_view             name;
    const slang::ast::ClassType* owner;
};

// Every `super` and class-scope constraint_mode call of the design, used or not: a method that nothing calls is
// lowered nowhere, and the call is illegal all the same. A non-static call is illegal (E0420) when the block it
// names is pure, or when the nearest declaration of the name from the method's class is not the block's own class
// (LRM 8.15, 8.23, 18.5.2). A legal call is a use: the classes below its method's class that declare the name
// replace it for their objects (RngClasses::replaced_below).
struct ScopeBlockScan : slang::ast::ASTVisitor<ScopeBlockScan, VisitFlags::AllGood> {
    struct Use {
        const CallExpression*        call;
        const slang::ast::ClassType* method;
        std::string_view             name;
    };

    const slang::ast::ClassType* method_class = nullptr;
    std::optional<LowerError>    error;
    std::vector<Use>             uses;
    std::vector<BlockDecl>       decls;

    // The class whose body is visited is the lexical class of every call in it: a method, a property initializer,
    // a constraint, a default argument or a nested class (which names its own base, LRM 8.15).
    void handle(const slang::ast::ClassType& cls) {
        const slang::ast::ClassType* outer = method_class;
        method_class                       = &cls;
        visitDefault(cls);
        method_class = outer;
    }

    // A method defined outside its class body is still in its class.
    void handle(const SubroutineSymbol& sub) {
        const slang::ast::ClassType* outer  = method_class;
        const slang::ast::Scope*     parent = sub.getParentScope();
        if (parent != nullptr && parent->asSymbol().kind == slang::ast::SymbolKind::ClassType) {
            method_class = &parent->asSymbol().as<slang::ast::ClassType>();
        }
        visitDefault(sub);
        method_class = outer;
    }

    void handle(const ConstraintBlockSymbol& cb) {
        const slang::ast::Scope* parent = cb.getParentScope();
        if (parent != nullptr && parent->asSymbol().kind == slang::ast::SymbolKind::ClassType) {
            decls.push_back({ cb.name, &parent->asSymbol().as<slang::ast::ClassType>() });
        }
        visitDefault(cb);
    }

    void handle(const CallExpression& call) {
        if (!error && call.getSubroutineName() == "constraint_mode") {
            classify(call);
        }
        visitDefault(call);
    }

    void classify(const CallExpression& call) {
        const ConstraintBlockSymbol* block = named_block(call);
        if (block == nullptr || !receiver_is_class_scope(call)) {
            return;
        }
        const auto& owner = block->getParentScope()->asSymbol().as<slang::ast::ClassType>();
        // A pure block has no block of its own, static or not, so the name is illegal wherever it stands, also
        // outside a class (LRM 18.9, 18.5.10). A static block has one mode for every object, so it needs no method.
        const bool pure = block->flags.has(ConstraintBlockFlags::Pure);
        if (!pure && (block->flags.has(ConstraintBlockFlags::Static) || method_class == nullptr)) {
            return;
        }
        const slang::ast::ClassType* nearest =
          method_class != nullptr ? declaring_class(*method_class, block->name) : nullptr;
        if (pure || (nearest != nullptr && nearest != &owner)) {
            const std::string name(block->name);
            const std::string base(owner.name);
            const std::string reason =
              pure ? "which is pure in " + base : "which class " + std::string(nearest->name) + " replaces";
            error = LowerError(ErrorReason::Illegal,
                               E(420),
                               "constraint_mode() through super or a class scope names the constraint " + name +
                                 " of class " + base + ", " + reason +
                                 ", so the object does not have that block (LRM 8.15, 8.23, 18.5.2); write this." +
                                 name + ".constraint_mode() to act on the object's " + name,
                               to_source_span(call.sourceRange));
            return;
        }
        uses.push_back({ &call, method_class, block->name });
    }
};

std::optional<LowerError> check_super_block_calls(const slang::ast::RootSymbol&                    root,
                                                  const slang::ast::Compilation&                   comp,
                                                  const std::vector<const slang::ast::ClassType*>& classes,
                                                  RngClasses&                                      out) {
    ScopeBlockScan scan;
    // Calls outside every class (a module's or a package's statements) are checked for the pure case; the classes
    // are visited with their own lexical class, specializations included.
    root.visit(scan);
    for (const slang::ast::PackageSymbol* pkg : comp.getPackages()) {
        pkg->visit(scan);
    }
    for (const slang::ast::ClassType* cls : classes) {
        cls->visit(scan);
    }
    if (scan.error) {
        return std::move(scan.error);
    }
    for (const ScopeBlockScan::Use& use : scan.uses) {
        std::vector<const slang::ast::ClassType*> replacers;
        for (const BlockDecl& decl : scan.decls) {
            if (decl.name == use.name && decl.owner != use.method && derives_from(*decl.owner, *use.method) &&
                std::ranges::find(replacers, decl.owner) == replacers.end()) {
                replacers.push_back(decl.owner);
            }
        }
        if (!replacers.empty()) {
            out.replaced_below.emplace(use.call, std::move(replacers));
        }
    }
    return std::nullopt;
}

void Lowerer::emit_replaced_fatal(ir::Index                                        object,
                                  const std::vector<const slang::ast::ClassType*>& replacers,
                                  const CallExpression&                            call,
                                  hir::Builder&                                    b,
                                  ir::SourceLoc                                    l) {
    ir::Index hit = b.class_is_a(object, lower_class_type(*replacers.front()), l);
    for (const slang::ast::ClassType* replacer : std::span(replacers).subspan(1)) {
        hit = b.binary(hir::Inst::Tag::Bor, hit, b.class_is_a(object, lower_class_type(*replacer), l), l);
    }
    b.open_region();
    const std::string banner = banner_at(call.sourceRange.start());
    emit_report(b,
                static_cast<uint32_t>(ir::Severity::Fatal),
                banner,
                "constraint_mode() through super or a class scope names a constraint that the object's class replaces "
                "(LRM 8.15, 8.23, 18.5.2)",
                {},
                l);
    b.finish(banner + "constraint_mode", 1, l);
    const ir::ExtraSlice then_region = b.close_region();
    b.open_region();
    const ir::ExtraSlice else_region = b.close_region();
    b.cond(hit, then_region, else_region, l, /*unlikely=*/true);
}

// `obj.c.constraint_mode(on)` and `obj.c.constraint_mode()` (LRM 18.9), with `c` as arguments()[0].
// A name written through `super` or a class scope (`super.s`, `A::s`) is the declaration of its class
// (LRM 8.15, 8.23): a static block is then its one signal, read or written where it lives. Any other
// name is the block the object has under it (LRM 18.5.2, as for a virtual method), so the object's
// `$randops` acts on it by its position in the class's chain. A static block has no object only where
// it is named without one, in a static context.
ir::Index Lowerer::lower_constraint_mode_call(const CallExpression& call, hir::Builder& b, ir::SourceLoc l) {
    const auto args = call.arguments();
    if (args.empty()) {
        internal_error("internal: a constraint_mode call without its constraint block");
    }
    const Expression& target = *args[0];
    const auto*       block  = named_block(call);
    if (block == nullptr) {
        internal_error("internal: a constraint_mode call that does not name a constraint block");
    }
    const ir::Ref u64    = make_int_type(64, false);
    const auto    number = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto    result = [&](ir::Index v) { return b.convert(v, lower_type(*call.type), call.type->isSigned(), l); };
    const bool    is_static         = block->flags.has(slang::ast::ConstraintBlockFlags::Static);
    const bool    explicit_receiver = target.kind == ExpressionKind::MemberAccess;
    // The one mode of a static block, read or written where it lives.
    const auto shared = [&]() -> ir::Index {
        const ModeBit mode = static_mode(*block, b, l);
        if (args.size() > 1) {
            set_mode(mode, rand_mode_on(*args[1], b, l), b, l);
            return result(number(0));
        }
        return result(get_mode(mode, b, l));
    };
    if (is_static && receiver_by_declaration(call)) {
        return shared();
    }
    ir::Index                    self{};
    const slang::ast::ClassType* clt = nullptr;
    if (explicit_receiver) {
        const Expression& recv = target.as<slang::ast::MemberAccessExpression>().value();
        self                   = lower_expr(recv, b);
        clt                    = &recv.type->getCanonicalType().as<slang::ast::ClassType>();
    } else {
        if (!current_object(b, l)) {
            if (!is_static) {
                internal_error("internal: a constraint_mode call on a non-static constraint without an object");
            }
            return shared();
        }
        std::tie(self, clt) = implicit_this(b, l);
    }
    // A class below the method's class replaces the name this call reaches through super or a class scope
    // (LRM 8.15, 18.5.2): the object has no such block, so the call stops the run. Only a recorded call is checked.
    if (rng_classes_ != nullptr) {
        if (const auto replaced = rng_classes_->replaced_below.find(&call);
            replaced != rng_classes_->replaced_below.end()) {
            emit_replaced_fatal(self, replaced->second, call, b, l);
        }
    }
    // The object's class has the name in its chain (constraint_blocks); its position is the same in
    // every class derived from it (LRM 18.5.2). A static block of an enclosing class, named bare, is not
    // in the chain of the object's class: it is that declaration.
    lower_class_type(*clt);
    const std::vector<RandBlock>& chain = class_rand_.at(clt).blocks;
    const auto at = std::ranges::find(chain, block->name, [](const RandBlock& rb) { return rb.symbol->name; });
    if (at == chain.end()) {
        if (is_static) {
            return shared();
        }
        internal_error("internal: a constraint block missing from its class's chain");
    }
    const auto position = static_cast<uint64_t>(at - chain.begin());
    if (args.size() > 1) {
        const ir::Index on  = rand_mode_on(*args[1], b, l);
        const ir::Index arg = b.binary(hir::Inst::Tag::Bor, number(position << 1), on, l);
        emit_randops_dispatch(*clt, self, number(kRandOpConOne), arg, b, l);
        return result(number(0));
    }
    return result(emit_randops_dispatch(*clt, self, number(kRandOpConQuery), number(position), b, l));
}

// The vtable slot of one of `clt`'s randomization entry points, and the
// FunctionId that supplies the slot's signature. Both are set by compute_vtable,
// which a class still laying itself out has not reached — reachable only through
// a property-type cycle whose method body randomizes the very class it is a
// property of.
//
// TODO: randomize() of a class whose layout is still in progress. It needs the
// call itself deferred, the way the generated bodies already are.
uint32_t Lowerer::rand_slot_of(const slang::ast::ClassType& clt, std::string_view slot) {
    const auto it = class_vslot_.find(&clt);
    if (it == class_vslot_.end()) {
        unsupported(E(226), "randomization of a class that is still being laid out is not supported");
    }
    return it->second.at(slot);
}

ir::FunctionId Lowerer::rand_slot_sig(
  const slang::ast::ClassType&                                                      clt,
  const ankerl::unordered_dense::map<const slang::ast::ClassType*, ir::FunctionId>& map) {
    const auto it = map.find(&clt);
    if (it == map.end()) {
        unsupported(E(226), "randomization of a class that is still being laid out is not supported");
    }
    return it->second;
}

// Signature source for a randomization dispatch through an INTERFACE-class
// handle (LRM 8.26.9 makes `randomize()` legal there). Every class's synthesized
// body has the same shape -- `(this, session, step) -> int` for randomize,
// `(this, op, arg) -> u64` for randops -- but no concrete class is named at such
// a site, so a never-executed stub over the interface Ref supplies the
// FunctionType, exactly as build_pure_stub does for a pure virtual.
ir::FunctionId Lowerer::iface_rand_sig(ir::Ref iface_ref, bool ops) {
    auto& cache = ops ? iface_randops_sig_ : iface_randomize_sig_;
    if (const auto it = cache.find(iface_ref); it != cache.end()) {
        return it->second;
    }
    const ir::Ref        u64 = make_int_type(64, false);
    const ir::Ref        i32 = make_int_type(32, false);
    const ir::Ref        ret = ops ? u64 : i32;
    std::vector<ir::Ref>    params{ iface_ref, u64, u64 };
    std::vector<ir::ArgDir> dirs(params.size(), ir::ArgDir::In);
    std::vector<ir::Ref>    locals = params;
    hir::Builder            b(module_, this);
    b.ret(b.constant(module_.pool.put_int(ret, 0), ir::SourceLoc{}), ir::SourceLoc{});
    const ir::FunctionId id = module_.reserve_function(ret);
    module_.set_function(id,
                         ir::Function{ .name        = ops ? "$iface.randops" : "$iface.randomize",
                                       .return_type = ret,
                                       .param_types = std::move(params),
                                       .arg_dirs    = std::move(dirs),
                                       .ir          = b.finish(),
                                       .local_types = std::move(locals) });
    // The stub belongs to no class, so it belongs to no unit: every unit that
    // dispatches through the interface imports it from the glue unit, under a
    // name unique per interface type (and per Lowerer that built one).
    record_glue_function(id,
                         std::string(ops ? "$iface.randops." : "$iface.randomize.") +
                           std::to_string(static_cast<uint32_t>(iface_ref)));
    cache.emplace(iface_ref, id);
    return id;
}

ir::Index Lowerer::emit_randops_dispatch(const slang::ast::ClassType& clt,
                                         ir::Index                    self,
                                         ir::Index                    op,
                                         ir::Index                    arg,
                                         hir::Builder&                b,
                                         ir::SourceLoc                l) {
    const ir::Ref                  ref = lower_class_type(clt);
    ensure_class_bodies();
    const std::array<ir::Operand, 3> args{ self, op, arg };
    if (clt.isInterface) {
        // Through an interface handle the reserved slot is unreachable by index
        // (it is numbered per hierarchy), so the design-wide interface index of
        // the same reserved NAME carries the dispatch.
        return ir::as_value(
          b.call_virtual(iface_rand_sig(ref, /*ops=*/true), 0, ref, args, l, iface_slot(kRandOpsSlot)));
    }
    return ir::as_value(b.call_virtual(rand_slot_sig(clt, randops_fn_), rand_slot_of(clt, kRandOpsSlot), ref, args, l));
}

// Call `self.$randomize` for one step of a call, outside any session. `names` is 0,
// or the address of the table of what a named call's arguments name.
ir::Index Lowerer::emit_randomize_dispatch(const slang::ast::ClassType& clt,
                                           ir::Index                    self,
                                           ir::Index                    names,
                                           uint64_t                     step,
                                           hir::Builder&                b,
                                           ir::SourceLoc                l) {
    const ir::Ref                    ref = lower_class_type(clt);
    ensure_class_bodies();
    const ir::Ref                    u64 = make_int_type(64, false);
    const std::array<ir::Operand, 3> args{ self, names, b.constant(module_.pool.put_int(u64, step), l) };
    if (clt.isInterface) {
        return ir::as_value(
          b.call_virtual(iface_rand_sig(ref, /*ops=*/false), 0, ref, args, l, iface_slot(kRandomizeSlot)));
    }
    return ir::as_value(
      b.call_virtual(rand_slot_sig(clt, randomize_fn_), rand_slot_of(clt, kRandomizeSlot), ref, args, l));
}

} // namespace clotho::lower
