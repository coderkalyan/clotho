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
                                           uint32_t                               ordinal,
                                           uint32_t                               mode_bit) {
    RandProp p{ .sym = &prop, .ordinal = ordinal, .mode_bit = mode_bit };
    if (field) {
        p.fields = RandProp::Fields{ .value = *field };
    }
    const slang::ast::Type& ty = prop.getType().getCanonicalType();
    rand_ordinal_[&prop] = { .ordinal = ordinal, .mode_bit = mode_bit };
    if (prop.randMode == slang::ast::RandMode::RandC) {
        if (const char* why = randc_unsupported(ty)) {
            unsupported(why);
        }
        const auto* et = ty.as_if<slang::ast::EnumType>();
        p.cyclic       = true;
        p.randc_vals   = et != nullptr ? rand_enum_values(*et).size() : uint64_t{ 1 } << ty.getBitWidth();
    }
    return p;
}

// Why a `randc` variable of this type cannot be cycled, or null when it can. LRM
// 18.4.2 lets an implementation cap randc and requires only 8 bits. An enum cycles
// over its named constants (LRM 18.3), whatever its width.
const char* Lowerer::randc_unsupported(const slang::ast::Type& ty) {
    if (!ty.isIntegral()) {
        return "randc is supported on an integral property only";
    }
    if (ty.getCanonicalType().isEnum()) {
        return nullptr;
    }
    return ty.getBitWidth() > 32 ? "randc wider than 32 bits is not supported" : nullptr;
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

// The values a random variable of enum type may take: its named constants (LRM
// 18.3), less any that holds x or z, since the solver produces 2-state values only
// (18.4.2 says so of a randc permutation, 18.3 of constraints).
std::vector<slang::SVInt> Lowerer::rand_enum_values(const slang::ast::EnumType& et) {
    std::vector<slang::SVInt> values;
    for (const EnumMember& m : enum_members(et)) {
        if (!m.value.hasUnknown()) {
            values.push_back(m.value);
        }
    }
    return values;
}

// The state of a `static rand` property beside its value, which every instance
// shares as it does the value: whether rand_mode has turned it off (LRM 18.8),
// and, with `history`, the cycle history of a `static randc` (LRM 18.4.2). Both
// are 2-state storage, so the property starts active with an unused history.
ir::Signal Lowerer::static_rand_state(const slang::ast::ClassPropertySymbol& prop, bool history) {
    return companion_signal(declare_static_prop(prop),
                            history ? "$rand.randc" : "$rand.off",
                            history ? randc_state_type()
                                    : word_array_type(static_cast<uint32_t>((rand_mode_bits(prop.getType()) + 63) / 64)));
}

uint64_t Lowerer::rand_mode_bits(const slang::ast::Type& ty) {
    const RandShape shape = rand_shape(ty);
    return shape.element_bits() + (shape.plain() ? 0 : 1);
}

// Where bit `bit` is in the `count` mode words.
Lowerer::ModeBit
Lowerer::mode_at(ir::Place words, uint32_t count, ir::Index bit, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref   u64   = make_int_type(64, false);
    const ir::Index word  = b.binary(hir::Inst::Tag::Srl, bit, iconst(u64, 6, b, l), l);
    const ir::Index index = b.convert(word, make_int_type(32, false), false, l);
    return ModeBit{ .word = b.elem_select(words, index, word_array_type(count), l),
                    .type = u64,
                    .bit  = b.binary(hir::Inst::Tag::Band, bit, iconst(u64, 63, b, l), l) };
}

void Lowerer::set_mode_range(ir::Place     words,
                             uint32_t      count,
                             ir::Index     first,
                             ir::Index     n,
                             ir::Index     on,
                             hir::Builder& b,
                             ir::SourceLoc l) {
    using T                = hir::Inst::Tag;
    const ir::Ref  u64     = make_int_type(64, false);
    const auto     word    = [&](uint64_t v) { return iconst(u64, v, b, l); };
    const ir::Index end    = b.binary(T::Add, first, n, l);
    const TempCell at      = make_temp_cell(u64, "rand_mode_word");
    b.assign(at.lv(b, l), b.binary(T::Srl, first, word(6), l), l);
    b.open_region();
    const ir::Index      more = b.binary(T::ULt, b.binary(T::Sll, b.load(at.lv(b, l), l), word(6), l), end, l);
    const ir::ExtraSlice cond = b.close_region();
    b.open_region();
    // The bits of the range in this word: from `lo` up to `hi`.
    const ir::Index base = b.binary(T::Sll, b.load(at.lv(b, l), l), word(6), l);
    const ir::Index next = b.binary(T::Add, base, word(64), l);
    const ir::Index lo   = b.select(b.binary(T::UGt, first, base, l), first, base, l);
    const ir::Index hi   = b.select(b.binary(T::ULt, end, next, l), end, next, l);
    const ir::Index ones = b.binary(T::Srl, word(~uint64_t{ 0 }), b.binary(T::Sub, word(64), b.binary(T::Sub, hi, lo, l), l), l);
    const ir::Index mask = b.binary(T::Sll, ones, b.binary(T::Sub, lo, base, l), l);
    const ModeBit   m    = mode_at(words, count, base, b, l);
    const ir::Index old  = b.load(m.word, l);
    // A set bit is off (get_modes).
    const ir::Index cleared = b.binary(T::Band, old, b.unary(T::Bnot, mask, l), l);
    const ir::Index value =
      b.select(b.binary(T::Ne, on, word(0), l), cleared, b.binary(T::Bor, old, mask, l), l);
    b.assign(mode_at(words, count, base, b, l).word, value, l);
    const ir::ExtraSlice body = b.close_region();
    b.open_region();
    b.assign(at.lv(b, l), b.binary(T::Add, b.load(at.lv(b, l), l), word(1), l), l);
    const ir::ExtraSlice step = b.close_region();
    b.loop(cond, more, body, step, /*bottom_test=*/false, l);
}

// The rand_modes of the variables that share the word of `m`, as 64 bits, set for
// an active one. A stored bit is set for a variable that is OFF, so that zeroed
// storage starts active (LRM 18.8); only this function, set_mode and set_mode_range
// know it.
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
        return RandPlaces{ .value      = b.member_select(body, p.fields->value, class_ref, l),
                           .history    = p.cyclic ? std::optional(b.member_select(body, p.fields->history, class_ref, l))
                                                  : std::nullopt,
                           .modes      = b.member_select(body, rd.mode_field, class_ref, l),
                           .mode_words = rd.mode_words,
                           .mode_bit   = p.mode_bit };
    }
    return RandPlaces{ .value   = b.signal(declare_static_prop(*p.sym), l),
                       .history = p.cyclic ? std::optional(b.signal(static_rand_state(*p.sym, true), l)) : std::nullopt,
                       .modes      = b.signal(static_rand_state(*p.sym, false), l),
                       .mode_words = static_cast<uint32_t>((rand_mode_bits(p.sym->getType()) + 63) / 64),
                       .mode_bit   = 0 };
}

// Why step 1 cannot draw a value for a `rand` property of this type, or null
// when it can. Every named shape is legal SystemVerilog and a TODO, not a
// limitation: `rand real` (LRM 1800-2023 18.3) has no uniform distribution over
// its range to draw from; a rand dynamic array / queue / associative array /
// unpacked struct (LRM 18.4) needs an element walk the fixed-array case does
// statically. Both callers (a class property, `std::randomize`) refuse at
// compile time.
// The element type of a dynamic array or queue, or null.
static const slang::ast::Type* resizable_element(const slang::ast::Type& ct) {
    if (const auto* dynamic = ct.as_if<slang::ast::DynamicArrayType>()) {
        return &dynamic->elementType.getCanonicalType();
    }
    const auto* queue = ct.as_if<slang::ast::QueueType>();
    return queue != nullptr ? &queue->elementType.getCanonicalType() : nullptr;
}

const char* Lowerer::rand_type_unsupported(const slang::ast::Type& ty) {
    const slang::ast::Type& ct = ty.getCanonicalType();
    if (const auto* array = ct.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
        return rand_type_unsupported(array->elementType);
    }
    if (const slang::ast::Type* element = resizable_element(ct)) {
        return rand_type_unsupported(*element);
    }
    if (const auto* st = ct.as_if<slang::ast::UnpackedStructType>()) {
        for (const slang::ast::FieldSymbol& f : st->membersOfType<slang::ast::FieldSymbol>()) {
            if (f.randMode == slang::ast::RandMode::None) {
                continue;
            }
            // TODO(#139): randc elements and members (LRM 18.4.2).
            if (f.randMode == slang::ast::RandMode::RandC) {
                return "randc members of a structure are not supported";
            }
            if (const char* why = rand_type_unsupported(f.getType())) {
                return why;
            }
        }
        return nullptr;
    }
    if (ct.isIntegral() || ct.isClass()) {
        return nullptr;
    }
    if (ct.isFloating()) {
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

// The type of one `randc` element's cycle (rt_internal::RandcState).
ir::Ref Lowerer::randc_state_type() {
    return word_array_type(6);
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
            unsupported("a randsequence rand join operand that is itself a rand join is "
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
    const Restore<std::optional<ThisObject>> no_this(this_object_, std::nullopt);
    const FnScope                          fn_scope(*this, &ctx);
    hir::Builder                           b(module_);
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
                                       .local_types = std::move(ctx.local_types),
                                       .is_task     = rs.is_task,
                                       .ir          = b.finish() });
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
    const Restore<std::optional<ThisObject>> no_this(this_object_, std::nullopt);
    const FnScope                          fn_scope(*this, &ctx);
    hir::Builder                           b(module_);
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
                                       .local_types = std::move(ctx.local_types),
                                       .is_task     = rs.is_task,
                                       .ir          = b.finish() });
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
    const Restore<std::optional<ThisObject>> no_this(this_object_, std::nullopt);
    const FnScope                          fn_scope(*this, &ctx);
    hir::Builder                           b(module_);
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
                                       .local_types = std::move(ctx.local_types),
                                       .is_task     = rs.is_task,
                                       .ir          = b.finish() });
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
        outs.push_back(CopyOutArg{ cell, actual, &fa.getType(), this_object_ });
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
// bodies, recording the class for drain_rand_bodies. The id has to exist now
// (compute_vtable is filling the slot with it) and the body cannot be built now
// (see rand_pending_).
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

// Build every deferred randomization body. Runs from the outermost
// lower_class_type frame, where every class this lowering reached has its vtable
// numbering; a body built here can reach a further class, whose own bodies join
// the list and are drained by the same loop.
void Lowerer::drain_rand_bodies() {
    while (!rand_pending_.empty()) {
        const auto [clt, class_ref] = rand_pending_.back();
        rand_pending_.pop_back();
        build_randomize_body(*clt, class_ref, randomize_fn_.at(clt));
        build_randops_body(*clt, class_ref, randops_fn_.at(clt));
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
bool Lowerer::has_rand_handles(const RandProp& p) {
    return rand_shape(p.sym->getType()).has_handles();
}

bool Lowerer::has_rand_values(const RandProp& p) {
    return rand_shape(p.sym->getType()).has_values();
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

// Register a function of the steps of a randomize() call: `name(session)`.
ir::FunctionId Lowerer::add_rand_glue(std::string name, std::vector<ir::Ref> locals, hir::Builder& b, ir::Ref result) {
    if (result == ir::Ref::Invalid) {
        b.ret_void(ir::SourceLoc{});
        result = module_.pool.void_type;
    }
    const ir::FunctionId id = module_.reserve_function(result);
    module_.set_function(id,
                         ir::Function{ .name        = name,
                                       .return_type = result,
                                       .param_types = std::vector<ir::Ref>{ make_int_type(64, false) },
                                       .arg_dirs    = std::vector<ir::ArgDir>{ ir::ArgDir::In },
                                       .local_types = std::move(locals),
                                       .ir          = b.finish() });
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
    hir::Builder        b(module_);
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
    hir::Builder        b(module_);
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
    const ir::Ref u64 = make_int_type(64, false);
    hir::Builder  b(module_);
    emit_rand_all(any_ref, kRandStepAssign, b);
    if (design_solves()) {
        emit_rand_all(any_ref, kRandStepRefs, b);
    }
    emit_rand_all(any_ref, kRandStepPost, b);
    rand_finish_ = add_rand_glue("$rand.finish", { u64, any_ref, u64 }, b);
    return *rand_finish_;
}

ir::FunctionId Lowerer::rand_assign_all(ir::Ref any_ref) {
    if (!rand_assign_all_) {
        const ir::Ref u64 = make_int_type(64, false);
        hir::Builder  b(module_);
        emit_rand_all(any_ref, kRandStepAssign, b);
        emit_rand_all(any_ref, kRandStepRefs, b);
        rand_assign_all_ = add_rand_glue("$rand.assign", { u64, any_ref, u64 }, b);
    }
    return *rand_assign_all_;
}

ir::FunctionId Lowerer::rand_post_all(ir::Ref any_ref) {
    if (!rand_post_all_) {
        const ir::Ref u64 = make_int_type(64, false);
        hir::Builder  b(module_);
        emit_rand_all(any_ref, kRandStepPost, b);
        rand_post_all_ = add_rand_glue("$rand.post", { u64, any_ref, u64 }, b);
    }
    return *rand_post_all_;
}

void Lowerer::emit_rand_all(ir::Ref any_ref, uint64_t step, hir::Builder& b) {
    const ir::Ref       u64 = make_int_type(64, false);
    const ir::SourceLoc l{};
    const auto          word  = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto          index = [&] { return b.local(2, u64, l); };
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

// `$rand.solve(session) -> int`: between the two, the constraints of every object
// gathered, before any value is stored:
//
//   for (o of the call) o.describe;
//   return solve();
ir::FunctionId Lowerer::rand_solve(ir::Ref any_ref) {
    if (rand_solve_) {
        return *rand_solve_;
    }
    const ir::Ref                    u64 = make_int_type(64, false);
    const ir::Ref                    i32 = make_int_type(32, false);
    const ir::SourceLoc              l{};
    hir::Builder                     b(module_);
    const std::array<ir::Operand, 1> session{ b.load(b.local(0, u64, l), l) };
    b.rand_ctl(ir::RandOp::CrvDescribe, session, l);
    emit_rand_all(any_ref, kRandStepSolve, b);
    b.ret(b.convert(b.rand_query(ir::RandOp::CrvSolveAll, session, u64, l), i32, false, l), l);
    rand_solve_ = add_rand_glue("$rand.solve", { u64, any_ref, u64 }, b, i32);
    return *rand_solve_;
}

// `$rand.drive(session)`: all of a randomize() call over the objects of its session.
ir::FunctionId Lowerer::rand_driver(ir::Ref any_ref) {
    if (rand_driver_) {
        return *rand_driver_;
    }
    const ir::Ref        u64 = make_int_type(64, false);
    const ir::SourceLoc  l{};
    const ir::FunctionId gather = rand_gather(any_ref);
    const ir::FunctionId finish = rand_finish(any_ref);
    hir::Builder         b(module_);
    const auto           half = [&](ir::FunctionId id) {
        const std::array<ir::Operand, 1> session{ b.load(b.local(0, u64, l), l) };
        return b.call(id, session, l);
    };
    half(gather);
    const ir::Ref result = make_int_type(32, false);
    if (design_solves()) {
        // A call whose constraints cannot be satisfied stores nothing (LRM 18.6.3).
        const ir::Index solved = ir::as_value(half(rand_solve(any_ref)));
        const ir::Index none   = b.constant(module_.pool.put_int(result, 0), l);
        b.open_region();
        b.ret(none, l);
        const ir::ExtraSlice failed = b.close_region();
        b.open_region();
        const ir::ExtraSlice go_on = b.close_region();
        b.cond(b.binary(hir::Inst::Tag::Eq, solved, none, l), failed, go_on, l);
    }
    half(finish);
    b.ret(b.constant(module_.pool.put_int(result, 1), l), l);
    rand_driver_ = add_rand_glue("$rand.drive", { u64 }, b, result);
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
// `randomize(x, y)` and `randomize(null)` name "the complete set of random variables"
// (LRM 18.11) of the called object, whatever rand_mode says. They have a session too,
// which holds the names. A static variable they leave out is left out of the whole
// call: its rand_mode is one for all objects (LRM 18.8).
//
// Step 1 solves nothing, so Assign is a draw per active variable and the result is
// always 1. A constraint solver replaces exactly that step.
void Lowerer::build_randomize_body(const slang::ast::ClassType& clt, ir::Ref class_ref, ir::FunctionId id) {
    const DeclScope     decl(*this, clt.getParentScope());
    const ir::SourceLoc l   = to_source_loc(clt.location);
    const ir::Ref       u64 = make_int_type(64, false);
    const ir::Ref       i32 = make_int_type(32, false);
    MethodFrame         frame(*this, class_ref, { u64, u64 });
    hir::Builder        b(module_);
    // A copy: a static property's initializer is lowered where the property is
    // first declared, which can be in this body, and can lay out a class and so
    // grow class_rand_.
    const ClassRand rd     = class_rand_.at(&clt);
    const auto      finish = [&] {
        b.ret(b.constant(module_.pool.put_int(i32, 1), l), l);
        module_.set_function(id,
                             ir::Function{ .name        = std::string(clt.name) + ".randomize",
                                           .return_type = i32,
                                           .param_types = std::move(frame.param_types),
                                           .arg_dirs    = std::vector<ir::ArgDir>(3, ir::ArgDir::In),
                                           .local_types = std::move(frame.ctx.local_types),
                                           .span        = span_of(clt),
                                           .ir          = b.finish() });
    };
    const bool pre_hook  = find_rand_hook(clt, "pre_randomize") != nullptr;
    const bool post_hook = find_rand_hook(clt, "post_randomize") != nullptr;
    // Nothing for any step to do.
    if (rd.props.empty() && rd.blocks.empty() && !pre_hook && !post_hook && !design_inlines()) {
        finish();
        return;
    }
    const bool      has_handles = std::ranges::any_of(rd.props, [&](const RandProp& p) { return has_rand_handles(p); });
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
    // if they apply to the object, and rand_mode says otherwise. A named array is random
    // as a whole (LRM 18.11). The names are asked once for all the variables of a word.
    struct Random {
        ir::Index                             applies;
        std::vector<std::optional<ir::Index>> object; // names, by word of ordinals
        std::vector<std::optional<ir::Index>> shared; // and those of static ones
        std::vector<std::optional<ir::Index>> left_out; // by property, static ones
    };
    const auto random_variables = [&](auto&& wanted) {
        Random r{ .applies = in_session([&] { return ask_about(ir::RandOp::Named, self); }, word(0)) };
        r.left_out.resize(rd.props.size());
        for (size_t k = 0; k < rd.props.size(); ++k) {
            const RandProp& p = rd.props[k];
            if (!wanted(p)) {
                continue;
            }
            const uint32_t w     = p.ordinal / 64;
            auto&          names = p.fields ? r.object : r.shared;
            names.resize(std::max<size_t>(names.size(), w + 1));
            if (!names[w]) {
                names[w] = query_if(is_nonzero(r.applies), [&] { return name_word(!p.fields, w); }, word(0));
            }
            if (!p.fields) {
                r.left_out[k] = in_session(
                  [&] { return ask_about(ir::RandOp::LeftOut, rand_places(p, rd, *block, class_ref, b, l).value); },
                  word(0));
            }
        }
        return r;
    };
    const auto named = [&](const RandProp& p, const Random& r) {
        return bit_of(*(p.fields ? r.object : r.shared)[p.ordinal / 64], p.ordinal);
    };
    // `modes`, the rand_mode bits of a variable, as a call whose arguments do not apply
    // to the object has them.
    const auto in_call_modes = [&](const RandProp& p, const Random& r, ir::Index modes) {
        if (p.state) {
            modes = word(0);
        } else if (!p.fields) {
            modes = b.select(is_nonzero(*r.left_out[static_cast<size_t>(&p - rd.props.data())]), word(0), modes, l);
        }
        return modes;
    };
    // The rand_mode of an element or of a variable as the call has it.
    const auto in_call = [&](const RandProp& p, const Random& r, ir::Index modes) {
        return b.select(is_nonzero(r.applies), named(p, r), in_call_modes(p, r, modes), l);
    };
    // Whether element `k` of `p` is random, as a 64-bit 1 or 0.
    const auto element_random = [&](const RandProp& p, const Random& r, ir::Index k, std::optional<ir::Index> flipped) {
        const RandPlaces places = rand_places(p, rd, *block, class_ref, b, l);
        const ir::Index bit = b.binary(hir::Inst::Tag::Add, word(places.mode_bit), k, l);
        ir::Index       on  = get_mode(mode_at(places.modes, places.mode_words, bit, b, l), b, l);
        if (flipped) {
            on = b.binary(hir::Inst::Tag::Bxor, on, *flipped, l);
        }
        return in_call(p, r, on);
    };
    // Whether any element of `p` is.
    const auto active = [&](const RandProp& p, const Random& r) {
        const RandPlaces places = rand_places(p, rd, *block, class_ref, b, l);
        const RandShape  shape  = rand_shape(p.sym->getType());
        const uint64_t   count  = shape.count;
        // The elements of a dynamic array or queue can have modes of their own, so each
        // is looked at where it is walked to.
        if (shape.dynamic()) {
            return in_call(p, r, word(1));
        }
        if (count == 1) {
            return in_call(p, r, get_mode(mode_at(places.modes, places.mode_words, word(places.mode_bit), b, l), b, l));
        }
        // An array starts a word of its own, and the bit of the array as a whole is
        // not that of an element.
        const TempCell any = make_temp_cell(u64, "rand_any");
        const TempCell at  = make_temp_cell(u64, "rand_any_word");
        b.assign(any.lv(b, l), word(0), l);
        b.assign(at.lv(b, l), word(0), l);
        b.open_region();
        const ir::Index more =
          b.binary(hir::Inst::Tag::ULt, b.load(at.lv(b, l), l), word((count + 63) / 64), l);
        const ir::ExtraSlice cond = b.close_region();
        b.open_region();
        const ir::Index k    = b.load(at.lv(b, l), l);
        const ir::Index bit  = b.binary(hir::Inst::Tag::Add,
                                       word(places.mode_bit),
                                       b.binary(hir::Inst::Tag::Sll, k, word(6), l),
                                       l);
        ir::Index       bits = get_modes(mode_at(places.modes, places.mode_words, bit, b, l), b, l);
        if (count % 64 != 0) {
            const ir::Index last = b.binary(hir::Inst::Tag::Eq, k, word(count / 64), l);
            bits = b.binary(hir::Inst::Tag::Band,
                            bits,
                            b.select(last, word((uint64_t{ 1 } << (count % 64)) - 1), word(~uint64_t{ 0 }), l),
                            l);
        }
        const ir::Place into = any.lv(b, l);
        b.assign(into, b.binary(hir::Inst::Tag::Bor, b.load(any.lv(b, l), l), bits, l), l);
        const ir::ExtraSlice body = b.close_region();
        b.open_region();
        const ir::Place next = at.lv(b, l);
        b.assign(next, b.binary(hir::Inst::Tag::Add, b.load(at.lv(b, l), l), word(1), l), l);
        const ir::ExtraSlice step = b.close_region();
        b.loop(cond, more, body, step, /*bottom_test=*/false, l);
        ir::Index some = b.convert(is_nonzero(b.load(any.lv(b, l), l)), u64, false, l);
        return in_call(p, r, some);
    };

    // Record the static variables that the arguments of a call do not name.
    const auto leave_out_statics = [&] {
        for (const RandProp& p : rd.props) {
            if (p.fields) {
                continue;
            }
            const ir::Index named = bit_of(name_word(true, p.ordinal / 64), p.ordinal);
            when(b.binary(hir::Inst::Tag::Eq, named, word(0), l), [&] {
                const std::array<ir::Operand, 2> what{ session(),
                                                       rand_places(p, rd, *block, class_ref, b, l).value };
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
    const auto end = [&] {
        const std::array<ir::Operand, 1> args{ session() };
        b.rand_ctl(ir::RandOp::End, args, l);
    };
    // Call `act` with the place and type of the handle variable `p` if the call
    // follows it: the one rule of which handles lead to objects, for the walk and
    // for the check of a path.
    const auto if_followed = [&](const RandProp& p, const Random& r, auto&& act) {
        when(is_nonzero(active(p, r)),
             [&] { act(rand_places(p, rd, *block, class_ref, b, l).value, p.sym->getType().getCanonicalType()); });
    };
    const auto is_handle = [&](const RandProp& p) { return has_rand_handles(p); };
    const auto is_value  = [&](const RandProp& p) { return has_rand_values(p); };

    // Bind: the call site has begun the session of a call with inline constraints and
    // made this object its first (lower_inline_randomize).
    if (design_inlines()) {
        when(step_is(hir::Inst::Tag::UGe, kRandStepBind), [&] {
            if (rd.present) {
                const std::array<ir::Operand, 2> args{ session(), rng() };
                b.rand_ctl(ir::RandOp::Bind, args, l);
            }
            when(step_is(hir::Inst::Tag::Eq, kRandStepBindNamed), leave_out_statics);
            one_result();
        });
    }

    // Start: begin the session, or run the first object's hook.
    when(step_is(hir::Inst::Tag::ULe, kRandStepStartNamed), [&] {
        if (has_handles) {
            begin();
            const std::array<ir::Operand, 1> drive{ session() };
            const ir::Index result = ir::as_value(b.call(rand_driver(class_ref), drive, l));
            end();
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

    // Visit: the hook of an object of a set, then the handles to follow.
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
                if (!has_rand_handles(p)) {
                    continue;
                }
                if_followed(p, random, [&](ir::Place value, const slang::ast::Type& ty) {
                    const RandShape shape = rand_shape(ty);
                    std::vector<ir::Index> path;
                    for_each_rand_element(
                      value,
                      shape,
                      RandLeaves::Handles,
                      [&](ir::Place                elem,
                          ir::Index                element,
                          ir::Index                bit,
                          std::optional<ir::Index> flipped,
                          const slang::ast::Type&) {
                          ir::Index handle = b.load(elem, l);
                          if (!shape.plain()) {
                              handle =
                                b.select(is_nonzero(element_random(p, random, bit, flipped)), handle, word(0), l);
                          }
                          when(is_nonzero(handle), [&] {
                              if (shape.dynamic()) {
                                  for (const ir::Index entry : path) {
                                      const std::array<ir::Operand, 2> step{ session(), entry };
                                      b.rand_ctl(ir::RandOp::Step, step, l);
                                  }
                              }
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
                      l,
                      &path,
                      /*modes=*/true);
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
                if (!has_rand_handles(p)) {
                    continue;
                }
                when(b.binary(hir::Inst::Tag::Eq, asked, key(p), l), [&] {
                    if_followed(p, random, [&](ir::Place value, const slang::ast::Type& ty) {
                        const RandShape shape = rand_shape(ty);
                        const auto answer = [&](ir::Place elem) {
                            const std::array<ir::Operand, 2> args{ session(), b.load(elem, l) };
                            b.rand_ctl(ir::RandOp::Answer, args, l);
                        };
                        if (shape.plain()) {
                            answer(value);
                            return;
                        }
                        const ir::Index element = ask(ir::RandOp::Index);
                        for_rand_element_at(
                          value,
                          shape,
                          element,
                          [&](uint32_t k) { return ask_about(ir::RandOp::Path, word(k)); },
                          RandLeaves::Handles,
                          [&](ir::Place                elem,
                              ir::Index,
                              ir::Index                bit,
                              std::optional<ir::Index> flipped,
                              const slang::ast::Type&) {
                              when(is_nonzero(element_random(p, random, bit, flipped)), [&] { answer(elem); });
                          },
                          b,
                          l);
                    });
                    one_result();
                });
            }
            one_result();
        });
    }

    // Solve, in a design with constraints: in this object's turn of a session, or here if
    // the call has no session of its own to drive. A call that cannot satisfy the
    // constraints ends, with nothing stored and no post_randomize (LRM 18.6.3).
    std::vector<std::vector<std::optional<uint32_t>>> solved(rd.props.size());
    std::vector<RefStore>                             refs;
    if (!rd.blocks.empty() && !design_solves()) {
        internal_error("internal: a class with constraint blocks in a design found to have none");
    }
    if (design_solves()) {
        // Inline constraints leave a variable that only they read to be chosen or not as
        // this object says.
        const bool actives = std::ranges::any_of(rd.props, [&](const RandProp& p) { return has_rand_values(p); });
        if (!rd.blocks.empty() || actives) {
            const ir::Index in_turn = step_is(hir::Inst::Tag::Eq, kRandStepSolve);
            const ir::Index here =
              has_handles || rd.blocks.empty()
                ? in_turn
                : b.binary(hir::Inst::Tag::Bor, in_turn, step_is(hir::Inst::Tag::ULe, kRandStepStartNamed), l);
            when(here, [&] {
                const Random random = random_variables(is_value);
                if (actives) {
                    for (const RandProp& p : rd.props) {
                        if (!has_rand_values(p)) {
                            continue;
                        }
                        const RandShape shape  = rand_shape(p.sym->getType());
                        const auto      report = [&](ir::Index first, ir::Index bits) {
                            const std::array<ir::Operand, 5> args{
                                session(),
                                b.constant(module_.pool.put_int(i32, rand_key(p.ordinal, !p.fields)), l),
                                first,
                                bits,
                                self
                            };
                            b.rand_ctl(ir::RandOp::CrvActive, args, l);
                        };
                        if (shape.count == 1) {
                            report(word(0), element_random(p, random, word(0), std::nullopt));
                            continue;
                        }
                        for (uint64_t w = 0; w < (shape.count + 63) / 64; ++w) {
                            const RandPlaces places = rand_places(p, rd, *block, class_ref, b, l);
                            const ir::Index  modes  = get_modes(
                              mode_at(places.modes, places.mode_words, word(places.mode_bit + w * 64), b, l), b, l);
                            const ir::Index bits = b.select(
                              is_nonzero(random.applies),
                              b.select(is_nonzero(named(p, random)), word(~uint64_t{ 0 }), word(0), l),
                              in_call_modes(p, random, modes),
                              l);
                            report(word(w), bits);
                        }
                    }
                }
                if (rd.blocks.empty()) {
                    return;
                }
                ConstraintSolve solve = emit_constraint_solve(
                  clt,
                  rd,
                  *block,
                  class_ref,
                  session(),
                  [&](const RandProp& p, std::optional<uint32_t> e) {
                      return e ? element_random(p, random, word(*e), std::nullopt) : active(p, random);
                  },
                  b);
                solved = std::move(solve.variables);
                refs   = std::move(solve.refs);
                when(b.binary(hir::Inst::Tag::Eq, solve.ok, word(0), l),
                     [&] { b.ret(b.constant(module_.pool.put_int(i32, 0), l), l); });
            });
        }
        when(step_is(hir::Inst::Tag::Eq, kRandStepSolve), one_result);
    }

    // Assign: the values of the active variables, from the solve or drawn.
    const auto assign_step = [&] {
        // In a session the draws come from the generator of the called object.
        const auto swap_rng = [&] {
            when(is_nonzero(session()), [&] {
                const std::array<ir::Operand, 2> args{ session(), rng() };
                b.rand_ctl(ir::RandOp::SwapRng, args, l);
            });
        };
        const Random                                       random = random_variables(is_value);
        std::vector<std::pair<const RandProp*, ir::Index>> chosen;
        chosen.reserve(rd.props.size());
        for (const RandProp& p : rd.props) {
            if (has_rand_values(p)) {
                chosen.emplace_back(&p, active(p, random));
            }
        }
        swap_rng();
        for (const auto& [p, on] : chosen) {
            const std::vector<std::optional<uint32_t>>& variables = solved[static_cast<size_t>(p - rd.props.data())];
            const auto                                  assign    = [&, p = p] {
                // Elements that no constraint reads are drawn.
                if (variables.empty() || rand_shape(p->sym->getType()).dynamic() ||
                    std::ranges::any_of(variables, [](const auto& v) { return !v; })) {
                    const auto only = [&](ir::Index bit, std::optional<ir::Index> flipped) {
                        return element_random(*p, random, bit, flipped);
                    };
                    const bool array = !rand_shape(p->sym->getType()).plain();
                    emit_rand_assign(*p,
                                     rd,
                                     *block,
                                     class_ref,
                                     array ? std::optional<RandElementFilter>(only) : std::nullopt,
                                     b,
                                     l);
                }
                if (variables.empty()) {
                    return;
                }
                const RandShape shape = rand_shape(p->sym->getType());
                const ir::Place place = rand_places(*p, rd, *block, class_ref, b, l).value;
                for (uint32_t e = 0; e < variables.size(); ++e) {
                    if (!variables[e]) {
                        continue;
                    }
                    const std::array<ir::Operand, 2> args{ session(), word(*variables[e]) };
                    const ir::Index                  value = b.rand_query(ir::RandOp::CrvResult, args, u64, l);
                    b.assign(rand_element(place, shape, uint64_t{ e }, b, l),
                             b.convert(value, lower_type(*shape.group_of(e).leaf), false, l),
                             l);
                }
            };
            when(is_nonzero(on), [&] {
                // A static variable of the solve is claimed for it, so that an object
                // whose constraints read it is the one that stores it.
                if (p->fields || !variables.empty()) {
                    assign();
                    return;
                }
                // One variable however many objects of the call share it (LRM 18.4.2).
                const ir::Index first = in_session(
                  [&] { return ask_about(ir::RandOp::Take, rand_places(*p, rd, *block, class_ref, b, l).value); },
                  word(1));
                when(is_nonzero(first), assign);
            });
        }
        swap_rng();
    };
    when(step_is(hir::Inst::Tag::Ne, kRandStepPost), [&] {
        when(step_is(hir::Inst::Tag::Ne, kRandStepRefs), [&] {
            if (std::ranges::any_of(rd.props, [&](const RandProp& p) { return has_rand_values(p); })) {
                assign_step();
            }
        });
    });
    // What only this object's part declared, after every object has its draws: its
    // own turn of a session, or here if the call has none.
    if (!refs.empty()) {
        const ir::Index in_turn = step_is(hir::Inst::Tag::Eq, kRandStepRefs);
        const ir::Index here =
          has_handles ? in_turn
                      : b.binary(hir::Inst::Tag::Bor, in_turn, step_is(hir::Inst::Tag::ULe, kRandStepStartNamed), l);
        when(here, [&] { emit_ref_stores(refs, session(), ir::RandOp::CrvTarget, ir::RandOp::CrvResult, b, l); });
    }
    when(step_is(hir::Inst::Tag::Eq, kRandStepRefs), one_result);

    // Post.
    when(step_is(hir::Inst::Tag::Ne, kRandStepAssign), [&] { emit_rand_hook(clt, "post_randomize", self, b, l); });
    // The session of a named call of a class without handles.
    if (!has_handles && !rd.props.empty()) {
        when(step_is(hir::Inst::Tag::Eq, kRandStepStartNamed), end);
    }
    finish();
}

// One active rand property's assignment (LRM 18.4, unconstrained).
void Lowerer::emit_rand_assign(const RandProp&                  p,
                               const ClassRand&                 rd,
                               ir::Place                        body,
                               ir::Ref                          class_ref,
                               std::optional<RandElementFilter> only,
                               hir::Builder&                    b,
                               ir::SourceLoc                    l) {
    const RandPlaces        places = rand_places(p, rd, body, class_ref, b, l);
    const ir::Place         lv     = places.value;
    const slang::ast::Type& ty     = p.sym->getType().getCanonicalType();
    if (p.cyclic) {
        // randc (LRM 18.4.2): the next value of a random permutation of the
        // variable's range, its state one per object or, for a static variable, one
        // for all of them. An enum's cycle is over its values in ascending unsigned
        // order.
        if (p.randc_vals == 0) {
            return; // An enum with no 2-state constant has nothing to assign.
        }
        const ir::Place seen = *places.history;
        const ir::Place rng  = b.member_select(body, rd.rng_field, class_ref, l);
        const ir::Index v    = b.randc_next(seen, rng, static_cast<uint32_t>(p.randc_vals - 1), l);
        const ir::Ref   to   = lower_type(p.sym->getType());
        if (const auto* et = ty.as_if<slang::ast::EnumType>()) {
            const ir::Index index = b.convert(v, make_int_type(64, false), false, l);
            std::vector<slang::SVInt> values = rand_enum_values(*et);
            for (slang::SVInt& value : values) {
                value.setSigned(false);
            }
            std::ranges::sort(values, [](const slang::SVInt& a, const slang::SVInt& c) {
                return static_cast<bool>(a < c);
            });
            b.assign(lv, emit_enum_pick(values, to, index, b, l), l);
            return;
        }
        b.assign(lv, b.convert(v, to, p.sym->getType().isSigned(), l), l);
        return;
    }
    const RandDraw draw = [&] { return b.obj_random(b.member_select(body, rd.rng_field, class_ref, l), l); };
    emit_rand_value(lv, ty, draw, only, b, l);
}

bool Lowerer::RandShape::has_handles() const {
    return std::ranges::any_of(groups, [](const Group& g) { return g.leaf->isClass(); });
}

bool Lowerer::RandShape::has_values() const {
    return std::ranges::any_of(groups, [](const Group& g) { return !g.leaf->isClass(); });
}

bool Lowerer::RandShape::dynamic() const {
    return std::ranges::any_of(groups, [](const Group& g) { return g.dynamic; });
}

uint64_t Lowerer::RandShape::element_bits() const {
    return count + static_cast<uint64_t>(std::ranges::count_if(groups, [](const Group& g) { return g.dynamic; }));
}

const Lowerer::RandShape::Group& Lowerer::RandShape::group_of(uint64_t k) const {
    for (const Group& g : groups) {
        if (k - g.base < g.count) {
            return g;
        }
    }
    assert(!"an element number of the shape");
    return groups.back();
}

void Lowerer::RandShape::add(const slang::ast::Type& ty, std::vector<Step>& path) {
    const slang::ast::Type& ct = ty.getCanonicalType();
    if (const slang::ast::Type* element = resizable_element(ct)) {
        path.push_back({ .type = &ct, .dynamic = true });
        add(*element, path);
        path.pop_back();
        return;
    }
    if (const auto* array = ct.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
        path.push_back({ .type = &ct, .lower = array->range.lower(), .width = array->range.width() });
        add(array->elementType, path);
        path.pop_back();
        return;
    }
    if (const auto* st = ct.as_if<slang::ast::UnpackedStructType>()) {
        for (const slang::ast::FieldSymbol& f : st->membersOfType<slang::ast::FieldSymbol>()) {
            if (f.randMode != slang::ast::RandMode::None) {
                path.push_back({ .type = &ct, .member = &f });
                add(f.getType(), path);
                path.pop_back();
            }
        }
        return;
    }
    Group group{ .leaf = &ct, .base = count, .bit = count, .path = path };
    group.dynamic = std::ranges::any_of(path, [](const Step& step) { return step.dynamic; });
    if (group.dynamic) {
        group.count = 0;
        // The dimensions within an element of the innermost dynamic array or queue.
        for (size_t d = path.size(); d-- > 0;) {
            Step& step = group.path[d];
            if (step.dynamic) {
                group.inner = d;
                break;
            }
            if (step.member == nullptr) {
                step.stride = group.leaves;
                group.leaves *= step.width;
            }
        }
        groups.push_back(std::move(group));
        return;
    }
    for (Step& step : std::views::reverse(group.path)) {
        if (step.member == nullptr) {
            step.stride = group.count;
            group.count *= step.width;
        }
    }
    count += group.count;
    groups.push_back(std::move(group));
}

// The shape of a random variable of type `ty`.
Lowerer::RandShape Lowerer::rand_shape(const slang::ast::Type& ty) {
    RandShape                    shape;
    std::vector<RandShape::Step> path;
    shape.add(ty, path);
    // The mode bits of the dynamic groups follow those of the elements. Groups with the
    // same way to their innermost container share its entries.
    const auto same_container = [](const RandShape::Group& a, const RandShape::Group& b) {
        return a.inner == b.inner && std::ranges::equal(std::span(a.path).first(a.inner + 1),
                                                        std::span(b.path).first(b.inner + 1),
                                                        [](const RandShape::Step& x, const RandShape::Step& y) {
                                                            return x.type == y.type && x.member == y.member &&
                                                                   x.dynamic == y.dynamic;
                                                        });
    };
    uint64_t bit = shape.count;
    for (RandShape::Group& group : shape.groups) {
        if (!group.dynamic) {
            continue;
        }
        group.bit    = bit++;
        group.stride = 0;
        for (const RandShape::Group& other : shape.groups) {
            if (other.dynamic && same_container(group, other)) {
                if (&other == &group) {
                    group.slot = group.stride;
                }
                group.stride += other.leaves;
            }
        }
    }
    return shape;
}

// Element `j` of a group of `lv`.
ir::Place Lowerer::rand_element(ir::Place               lv,
                                const RandShape::Group& group,
                                uint64_t                j,
                                hir::Builder&           b,
                                ir::SourceLoc           l) {
    for (const RandShape::Step& s : group.path) {
        if (s.member != nullptr) {
            lv = b.member_select(lv, s.member->fieldIndex, lower_type(*s.type), l);
            continue;
        }
        const int64_t at = s.lower + static_cast<int64_t>(j / s.stride);
        j %= s.stride;
        lv = b.elem_select(lv,
                           b.constant(module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(at)), l),
                           lower_type(*s.type),
                           l);
    }
    return lv;
}

ir::Place Lowerer::rand_element(ir::Place lv, const RandShape& shape, uint64_t k, hir::Builder& b, ir::SourceLoc l) {
    const RandShape::Group& group = shape.group_of(k);
    return rand_element(lv, group, k - group.base, b, l);
}

// The same for a `j` computed at run time.
ir::Place Lowerer::rand_element(ir::Place               lv,
                                const RandShape::Group& group,
                                ir::Index               j,
                                hir::Builder&           b,
                                ir::SourceLoc           l) {
    const ir::Ref u64  = make_int_type(64, false);
    const auto    word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    for (const RandShape::Step& s : group.path) {
        if (s.member != nullptr) {
            lv = b.member_select(lv, s.member->fieldIndex, lower_type(*s.type), l);
            continue;
        }
        if (s.dynamic) {
            lv = b.elem_select(lv, b.convert(j, make_int_type(32, false), false, l), lower_type(*s.type), l);
            continue;
        }
        const ir::Index at = b.binary(hir::Inst::Tag::Add,
                                      b.binary(hir::Inst::Tag::UDiv, j, word(s.stride), l),
                                      word(static_cast<uint64_t>(static_cast<int64_t>(s.lower))),
                                      l);
        j                  = b.binary(hir::Inst::Tag::UMod, j, word(s.stride), l);
        lv = b.elem_select(lv, b.convert(at, make_int_type(32, false), false, l), lower_type(*s.type), l);
    }
    return lv;
}

// Call `act` for each element of `lv` that `which` names, group by group in the order
// of their declarations, and within a group from each dimension's lowest index, the
// last dimension fastest: the draw order, which is reproducible (LRM 18.14). `act` is
// lowered once for each group, in loops, so that compile time does not grow with the
// number of elements.
void Lowerer::for_each_rand_element(ir::Place               lv,
                                    const RandShape&        shape,
                                    RandLeaves              which,
                                    RandElementAction       act,
                                    hir::Builder&           b,
                                    ir::SourceLoc           l,
                                    std::vector<ir::Index>* path,
                                    bool                    modes) {
    const ir::Ref u64  = make_int_type(64, false);
    const auto    word = [&](uint64_t v) { return iconst(u64, v, b, l); };
    const auto    add  = [&](ir::Index a, ir::Index c) { return b.binary(hir::Inst::Tag::Add, a, c, l); };
    // Run `body` with 0 up to but not `bound`.
    const auto loop = [&](ir::Index bound, auto&& body) {
        const TempCell at = make_temp_cell(u64, "rand_element");
        const TempCell to = make_temp_cell(u64, "rand_size");
        b.assign(at.lv(b, l), word(0), l);
        b.assign(to.lv(b, l), bound, l);
        b.open_region();
        const ir::Index more =
          b.binary(hir::Inst::Tag::ULt, b.load(at.lv(b, l), l), b.load(to.lv(b, l), l), l);
        const ir::ExtraSlice cond = b.close_region();
        b.open_region();
        body(b.load(at.lv(b, l), l));
        const ir::ExtraSlice inside = b.close_region();
        b.open_region();
        const ir::Place next = at.lv(b, l);
        b.assign(next, add(b.load(at.lv(b, l), l), word(1)), l);
        const ir::ExtraSlice step = b.close_region();
        b.loop(cond, more, inside, step, /*bottom_test=*/false, l);
    };
    const bool numbered = !shape.dynamic();
    for (size_t g = 0; g < shape.groups.size(); ++g) {
        const RandShape::Group& group = shape.groups[g];
        if (group.leaf->isClass() != (which == RandLeaves::Handles)) {
            continue;
        }
        if (path != nullptr) {
            path->clear();
            path->push_back(word(g));
        }
        if (!group.dynamic) {
            const auto element = [&](ir::Place at, ir::Index j) {
                const ir::Index k = group.base == 0 ? j : add(j, word(group.base));
                if (path != nullptr) {
                    path->resize(1);
                    path->push_back(j);
                }
                act(at, numbered ? k : word(0), numbered ? k : add(j, word(group.bit)), std::nullopt, *group.leaf);
            };
            if (std::ranges::all_of(group.path, [](const RandShape::Step& s) { return s.member != nullptr; })) {
                element(rand_element(lv, group, uint64_t{ 0 }, b, l), word(0));
                continue;
            }
            loop(word(group.count), [&](ir::Index j) { element(rand_element(lv, group, j, b, l), j); });
            continue;
        }
        // A group with a dynamic step: a loop for each dimension.
        // `owner` is the innermost container, once reached, and `entry` that of the
        // element's mode in it.
        struct Owner {
            ir::Place               at;
            const slang::ast::Type* type;
            std::optional<TempCell> any;
        };
        std::optional<Owner> owner;
        const auto           descend = [&](const auto& self, size_t d, ir::Place at, ir::Index entry) -> void {
            if (d == group.path.size()) {
                std::optional<ir::Index> flipped;
                if (owner && owner->any) {
                    const ir::Index some = b.binary(hir::Inst::Tag::Ne, b.load(owner->any->lv(b, l), l), word(0), l);
                    b.open_region();
                    const ir::Index      own         = rand_flipped(owner->at, *owner->type, entry, b, l);
                    const ir::ExtraSlice then_region = b.close_region();
                    b.open_region();
                    const ir::ExtraSlice else_region = b.close_region();
                    flipped = b.select_lazy(some, then_region, own, else_region, word(0), l);
                }
                act(at, word(0), word(group.bit), flipped, *group.leaf);
                return;
            }
            const RandShape::Step& step = group.path[d];
            if (step.member != nullptr) {
                self(self, d + 1, b.member_select(at, step.member->fieldIndex, lower_type(*step.type), l), entry);
                return;
            }
            const ir::Index size = step.dynamic ? b.convert(b.container_size(at, l), u64, false, l) : word(step.width);
            // Whether any element of the container has a mode of its own is asked once.
            const bool innermost = modes && d == group.inner;
            if (innermost) {
                owner = Owner{ .at = at, .type = step.type, .any = make_temp_cell(u64, "rand_modes") };
                b.assign(owner->any->lv(b, l), rand_flipped(at, *step.type, word(~uint64_t{ 0 }), b, l), l);
            }
            loop(size, [&](ir::Index i) {
                ir::Index within = entry;
                if (d == group.inner) {
                    within = add(b.binary(hir::Inst::Tag::Mul, i, word(group.stride), l), word(group.slot));
                } else if (d > group.inner) {
                    within = add(entry, b.binary(hir::Inst::Tag::Mul, i, word(step.stride), l));
                }
                const ir::Index index =
                  step.dynamic ? i : add(i, word(static_cast<uint64_t>(static_cast<int64_t>(step.lower))));
                if (path != nullptr) {
                    path->push_back(i);
                }
                self(self,
                     d + 1,
                     b.elem_select(
                       at, b.convert(index, make_int_type(32, false), false, l), lower_type(*step.type), l),
                     within);
                if (path != nullptr) {
                    path->pop_back();
                }
            });
            if (innermost) {
                owner.reset();
            }
        };
        descend(descend, 0, lv, word(0));
    }
}

void Lowerer::for_rand_element_at(ir::Place                                lv,
                                  const RandShape&                         shape,
                                  ir::Index                                k,
                                  slang::function_ref<ir::Index(uint32_t)> path_at,
                                  RandLeaves                               which,
                                  RandElementAction                        act,
                                  hir::Builder&                            b,
                                  ir::SourceLoc                            l) {
    const ir::Ref u64  = make_int_type(64, false);
    const auto    word = [&](uint64_t v) { return iconst(u64, v, b, l); };
    const auto    when = [&](ir::Index cond, auto&& emit) {
        b.open_region();
        emit();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(cond, then_region, else_region, l);
    };
    const auto below    = [&](ir::Index at, ir::Index bound) { return b.binary(hir::Inst::Tag::ULt, at, bound, l); };
    const bool numbered = !shape.dynamic();
    for (size_t g = 0; g < shape.groups.size(); ++g) {
        const RandShape::Group& group = shape.groups[g];
        if (group.leaf->isClass() != (which == RandLeaves::Handles)) {
            continue;
        }
        if (numbered) {
            const ir::Index j = b.binary(hir::Inst::Tag::Sub, k, word(group.base), l);
            when(below(j, word(group.count)),
                 [&] { act(rand_element(lv, group, j, b, l), k, k, std::nullopt, *group.leaf); });
            continue;
        }
        std::optional<std::pair<ir::Place, const slang::ast::Type*>> owner;
        const auto descend = [&](const auto& self, size_t d, uint32_t entry, ir::Place at, ir::Index within) -> void {
            if (d == group.path.size()) {
                std::optional<ir::Index> flipped;
                if (owner) {
                    flipped = rand_flipped(owner->first, *owner->second, within, b, l);
                }
                act(at, word(0), word(group.bit), flipped, *group.leaf);
                return;
            }
            const RandShape::Step& step = group.path[d];
            if (step.member != nullptr) {
                self(
                  self, d + 1, entry, b.member_select(at, step.member->fieldIndex, lower_type(*step.type), l), within);
                return;
            }
            const ir::Index i     = path_at(entry);
            const ir::Index bound = step.dynamic ? b.convert(b.container_size(at, l), u64, false, l) : word(step.width);
            when(below(i, bound), [&] {
                const ir::Index index =
                  step.dynamic
                    ? i
                    : b.binary(hir::Inst::Tag::Add, i, word(static_cast<uint64_t>(static_cast<int64_t>(step.lower))), l);
                ir::Index next = within;
                if (d == group.inner) {
                    owner = std::pair(at, step.type);
                    next  = b.binary(hir::Inst::Tag::Add,
                                    b.binary(hir::Inst::Tag::Mul, i, word(group.stride), l),
                                    word(group.slot),
                                    l);
                } else if (d > group.inner) {
                    next = b.binary(
                      hir::Inst::Tag::Add, within, b.binary(hir::Inst::Tag::Mul, i, word(step.stride), l), l);
                }
                self(self,
                     d + 1,
                     entry + 1,
                     b.elem_select(
                       at, b.convert(index, make_int_type(32, false), false, l), lower_type(*step.type), l),
                     next);
            });
        };
        when(b.binary(hir::Inst::Tag::Eq, path_at(0), word(g), l), [&] {
            if (group.dynamic) {
                descend(descend, 0, 1, lv, word(0));
                return;
            }
            const ir::Index j = path_at(1);
            when(below(j, word(group.count)),
                 [&] {
                     const ir::Index bit = b.binary(hir::Inst::Tag::Add, j, word(group.bit), l);
                     act(rand_element(lv, group, j, b, l), word(0), bit, std::nullopt, *group.leaf);
                 });
        });
    }
}

ir::Index Lowerer::rand_flipped(
  ir::Place at, const slang::ast::Type& type, ir::Index i, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref                    u64 = make_int_type(64, false);
    const std::array<ir::Operand, 3> args{ at, iconst(u64, type.isQueue() ? 1 : 0, b, l), i };
    return b.rand_query(ir::RandOp::Flipped, args, u64, l);
}

void Lowerer::unflip_rand_elements(ir::Place               property,
                                   const RandShape::Group& group,
                                   hir::Builder&           b,
                                   ir::SourceLoc           l) {
    const ir::Ref u64     = make_int_type(64, false);
    const auto    descend = [&](const auto& self, size_t d, ir::Place at) -> void {
        const RandShape::Step& step = group.path[d];
        if (d == group.inner) {
            const std::array<ir::Operand, 2> args{ at, iconst(u64, step.type->isQueue() ? 1 : 0, b, l) };
            b.rand_ctl(ir::RandOp::Unflip, args, l);
            return;
        }
        if (step.member != nullptr) {
            self(self, d + 1, b.member_select(at, step.member->fieldIndex, lower_type(*step.type), l));
            return;
        }
        const TempCell i     = make_temp_cell(u64, "rand_unflip");
        const TempCell bound = make_temp_cell(u64, "rand_unflip_size");
        b.assign(i.lv(b, l), iconst(u64, 0, b, l), l);
        b.assign(bound.lv(b, l),
                 step.dynamic ? b.convert(b.container_size(at, l), u64, false, l) : iconst(u64, step.width, b, l),
                 l);
        b.open_region();
        const ir::Index more =
          b.binary(hir::Inst::Tag::ULt, b.load(i.lv(b, l), l), b.load(bound.lv(b, l), l), l);
        const ir::ExtraSlice cond = b.close_region();
        b.open_region();
        ir::Index index = b.load(i.lv(b, l), l);
        if (!step.dynamic) {
            index = b.binary(
              hir::Inst::Tag::Add, index, iconst(u64, static_cast<uint64_t>(int64_t{ step.lower }), b, l), l);
        }
        self(self,
             d + 1,
             b.elem_select(at, b.convert(index, make_int_type(32, false), false, l), lower_type(*step.type), l));
        const ir::ExtraSlice body = b.close_region();
        b.open_region();
        const ir::Place next = i.lv(b, l);
        b.assign(next, b.binary(hir::Inst::Tag::Add, b.load(i.lv(b, l), l), iconst(u64, 1, b, l), l), l);
        const ir::ExtraSlice step_region = b.close_region();
        b.loop(cond, more, body, step_region, /*bottom_test=*/false, l);
    };
    descend(descend, 0, property);
}

// Draw into the lvalue `lv` of type `ty`, element by element. `ty` holds no class
// handle: those are followed, not assigned (LRM 18.4).
void Lowerer::emit_rand_value(ir::Place                        lv,
                              const slang::ast::Type&          ty,
                              const RandDraw&                  draw,
                              std::optional<RandElementFilter> only,
                              hir::Builder&                    b,
                              ir::SourceLoc                    l) {
    const RandShape shape      = rand_shape(ty);
    const auto      assign_one = [&](ir::Place elem, const slang::ast::Type& leaf) {
        if (const std::optional<ir::Index> value = draw_rand_value(leaf, draw, b, l)) {
            b.assign(elem, *value, l);
        }
    };
    // An element that is left out takes no draw.
    const auto draw_element = [&](ir::Place                elem,
                                  ir::Index,
                                  ir::Index                bit,
                                  std::optional<ir::Index> flipped,
                                  const slang::ast::Type&  leaf) {
        if (!only) {
            assign_one(elem, leaf);
            return;
        }
        const ir::Index chosen = b.binary(hir::Inst::Tag::Ne, (*only)(bit, flipped), iconst(make_int_type(64, false), 0, b, l), l);
        b.open_region();
        assign_one(elem, leaf);
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(chosen, then_region, else_region, l);
    };
    for_each_rand_element(lv, shape, RandLeaves::Values, draw_element, b, l, nullptr, only.has_value());
}

// A random value of the singular type `ty`, or none for an enum with no value to take.
std::optional<ir::Index> Lowerer::draw_rand_value(const slang::ast::Type& ty,
                                                  const RandDraw&         draw,
                                                  hir::Builder&           b,
                                                  ir::SourceLoc           l) {
    if (const auto* et = ty.as_if<slang::ast::EnumType>()) {
        const std::vector<slang::SVInt> values = rand_enum_values(*et);
        if (values.empty()) {
            return std::nullopt;
        }
        return emit_rand_enum(values, lower_type(ty), draw(), b, l);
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
    hir::Builder        b(module_);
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
            const auto      all = [&](ir::Place words, uint32_t count) {
                set_mode_range(words, count, zero, iconst(u64, uint64_t{ count } * 64, b, l), on, b, l);
            };
            all(b.member_select(body, rd.mode_field, class_ref, l), rd.mode_words);
            for (const RandProp& p : rd.props) {
                const RandShape shape = rand_shape(p.sym->getType());
                for (const RandShape::Group& group : shape.groups) {
                    if (group.dynamic) {
                        unflip_rand_elements(rand_places(p, rd, body, class_ref, b, l).value, group, b, l);
                    }
                }
                if (!p.fields) {
                    const RandPlaces places = rand_places(p, rd, body, class_ref, b, l);
                    all(places.modes, places.mode_words);
                }
            }
        });
        arm(kRandOpModeRange, [&] {
            const ir::Index low   = b.binary(hir::Inst::Tag::Band, arg, iconst(u64, 0xffffffffU, b, l), l);
            const ir::Index first = b.binary(hir::Inst::Tag::Srl, low, one, l);
            const ir::Index n     = b.binary(hir::Inst::Tag::Srl, arg, iconst(u64, 32, b, l), l);
            const ir::Index on    = b.binary(hir::Inst::Tag::Band, arg, one, l);
            set_mode_range(b.member_select(body, rd.mode_field, class_ref, l), rd.mode_words, first, n, on, b, l);
        });
        arm(kRandOpModeQuery, [&] {
            const ir::Place words = b.member_select(body, rd.mode_field, class_ref, l);
            b.ret(get_mode(mode_at(words, rd.mode_words, arg, b, l), b, l), l);
        });
        if (!rd.blocks.empty()) {
            const auto block_mode = [&](size_t k) { return constraint_mode_bit(rd, k, body, class_ref, b, l); };
            arm(kRandOpConAll, [&] {
                const ir::Index on = b.convert(b.binary(hir::Inst::Tag::Ne, arg, zero, l), u64, false, l);
                for (size_t k = 0; k < rd.blocks.size(); ++k) {
                    set_mode(block_mode(k), on, b, l);
                }
            });
            const auto at_block = [&](ir::Index position, size_t k, auto&& emit) {
                b.open_region();
                emit();
                const ir::ExtraSlice then_region = b.close_region();
                b.open_region();
                const ir::ExtraSlice else_region = b.close_region();
                b.cond(b.binary(hir::Inst::Tag::Eq, position, b.constant(module_.pool.put_int(u64, k), l), l),
                       then_region,
                       else_region,
                       l);
            };
            arm(kRandOpConOne, [&] {
                const ir::Index position = b.binary(hir::Inst::Tag::Srl, arg, one, l);
                const ir::Index on       = b.binary(hir::Inst::Tag::Band, arg, one, l);
                for (size_t k = 0; k < rd.blocks.size(); ++k) {
                    at_block(position, k, [&] { set_mode(block_mode(k), on, b, l); });
                }
            });
            arm(kRandOpConQuery, [&] {
                for (size_t k = 0; k < rd.blocks.size(); ++k) {
                    at_block(arg, k, [&] { b.ret(get_mode(block_mode(k), b, l), l); });
                }
            });
            arm(kRandOpConDecl, [&] {
                for (size_t k = 0; k < rd.blocks.size(); ++k) {
                    at_block(arg, k, [&] {
                        b.ret(b.constant(module_.pool.put_int(u64, constraint_decl_id(*rd.blocks[k])), l), l);
                    });
                }
            });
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
                                       .local_types = std::move(frame.ctx.local_types),
                                       .span        = span_of(clt),
                                       .ir          = b.finish() });
}

// slang rewrites both randomize() and std::randomize() into a system call named
// "randomize" (CallExpression::fromLookup); they differ in which system
// subroutine it calls, the free one or the class method.
bool is_scope_randomize(const slang::ast::CallExpression& call) {
    const auto& sci = std::get<1>(call.subroutine);
    return sci.subroutine == sci.scope->getCompilation().getSystemSubroutine("randomize");
}

// `obj.randomize()`, a bare `randomize()` in a class method, and
// `std::randomize(...)` (LRM 18.4 / 18.12).
ir::Index Lowerer::lower_randomize_call(const CallExpression& call, hir::Builder& b, ir::SourceLoc l) {
    const auto& sci    = std::get<1>(call.subroutine);
    const auto* info   = std::get_if<slang::ast::CallExpression::RandomizeCallInfo>(&sci.extraInfo);
    const bool  inlined = info != nullptr && info->inlineConstraints != nullptr;
    const auto  args   = call.arguments();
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
                        unsupported(why);
                    }
                    internal_error("internal: a static rand property without a rand ordinal");
                }
                unsupported("a randomize() argument of this type is not supported");
            }
            std::vector<uint64_t>& words = names[shared ? 1 : 0];
            const uint32_t ordinal = it->second.ordinal;
            words.resize(std::max<size_t>(words.size(), ordinal / 64 + 1));
            words[ordinal / 64] |= uint64_t{ 1 } << (ordinal % 64);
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
        return lower_inline_randomize(call, *info, *clt, self, named ? std::optional(table) : std::nullopt, b, l);
    }
    return emit_randomize_dispatch(*clt, self, table, named ? kRandStepStartNamed : kRandStepStart, b, l);
}

// `obj.randomize(...) with {...}` (LRM 18.7), a session whose parts the call site runs:
// the inline block's inputs are evaluated here, in the caller's scope, after every
// pre_randomize, and the block is solved with the constraints of the object called
// (runtime/Constraints.cpp). `names` is the table of the names of the arguments, if the
// call has any.
ir::Index Lowerer::lower_inline_randomize(const CallExpression&                                call,
                                          const slang::ast::CallExpression::RandomizeCallInfo& info,
                                          const slang::ast::ClassType&                         clt,
                                          ir::Index                                            self,
                                          std::optional<ir::Index>                             names,
                                          hir::Builder&                                        b,
                                          ir::SourceLoc                                        l) {
    const ir::Ref  u64       = make_int_type(64, false);
    const ir::Ref  i32       = make_int_type(32, false);
    const ir::Ref  class_ref = lower_class_type(clt);
    const TempCell object    = make_temp_cell(class_ref, "rand_object");
    b.assign(object.lv(b, l), self, l);
    const auto word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    const auto when = [&](ir::Index value, auto&& emit) {
        const ir::Index none = b.constant(module_.pool.put_int(b.type_of(value).width == 64 ? u64 : i32, 0), l);
        const ir::Index cond = b.binary(hir::Inst::Tag::Ne, value, none, l);
        b.open_region();
        emit();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(cond, then_region, else_region, l);
    };

    const std::array<ir::Operand, 1> seed{ word(0) };
    const ir::Index                  session = b.rand_query(ir::RandOp::BeginScope, seed, u64, l);
    const std::array<ir::Operand, 2> root{ session, b.load(object.lv(b, l), l) };
    b.rand_ctl(ir::RandOp::Root, root, l);
    if (names) {
        const std::array<ir::Operand, 2> table{ session, *names };
        b.rand_ctl(ir::RandOp::UseNames, table, l);
    }
    (void)emit_randomize_dispatch(
      clt, b.load(object.lv(b, l), l), session, names ? kRandStepBindNamed : kRandStepBind, b, l);
    const std::array<ir::Operand, 1> token{ session };
    b.call(rand_gather(class_ref), token, l);
    const ConstraintSolve block = emit_inline_constraints(info, clt, object, session, b);

    const TempCell result = make_temp_cell(i32, "rand_result");
    b.assign(result.lv(b, l), b.constant(module_.pool.put_int(i32, 0), l), l);
    const ir::Index solved = ir::as_value(b.call(rand_solve(class_ref), token, l));
    when(solved, [&] {
        when(b.rand_query(ir::RandOp::CrvRest, token, u64, l), [&] {
            b.call(rand_assign_all(class_ref), token, l);
            // The variables that only the inline block constrains: the object's own
            // solve has stored the others.
            for (size_t k = 0; k < block.variables.size(); ++k) {
                for (uint32_t e = 0; e < block.variables[k].size(); ++e) {
                    if (!block.variables[k][e]) {
                        continue;
                    }
                    const ClassRand rd = class_rand_.at(&clt); // a copy, as in build_randomize_body
                    const RandProp& p  = rd.props[k];
                    const std::array<ir::Operand, 2> what{ session, word(*block.variables[k][e]) };
                    when(b.rand_query(ir::RandOp::CrvHas, what, u64, l), [&] {
                        const RandShape shape = rand_shape(p.sym->getType());
                        const ir::Place body =
                          b.handle_deref(b.load(object.lv(b, l), l), class_ref, l);
                        const ir::Place place = rand_places(p, rd, body, class_ref, b, l).value;
                        const ir::Index value = b.rand_query(ir::RandOp::CrvInline, what, u64, l);
                        b.assign(rand_element(place, shape, uint64_t{ e }, b, l),
                                 b.convert(value, lower_type(*shape.group_of(e).leaf), false, l),
                                 l);
                    });
                }
            }
            emit_ref_stores(block.refs, session, ir::RandOp::CrvHas, ir::RandOp::CrvInline, b, l);
            b.call(rand_post_all(class_ref), token, l);
            b.assign(result.lv(b, l), b.constant(module_.pool.put_int(i32, 1), l), l);
        });
    });
    b.rand_ctl(ir::RandOp::End, token, l);
    return b.convert(b.load(result.lv(b, l), l), lower_type(*call.type), call.type->isSigned(), l);
}

// `std::randomize(a, b, ...)` (LRM 18.12). With no argument it changes nothing and
// only checks its constraints, of which there are none. It "behaves exactly the same
// as a class randomize method", on variables of the scope: no object is called, and
// the variables are drawn from the CALLING THREAD's RNG — which needs no new
// machinery, as `$urandom`'s analysis already gives the process its own stream.
//
// The objects that class handle arguments refer to are randomized as the rand members
// of an object are (LRM 18.5.8), in a session: its pre_randomize hooks run before any
// variable is assigned, and its post_randomize hooks after (LRM 18.6.2).
ir::Index Lowerer::lower_scope_randomize(const CallExpression&         call,
                                         const slang::ast::Constraint* constraints,
                                         hir::Builder&                 b,
                                         ir::SourceLoc                 l) {
    const auto                       draw   = [&] { return b.urandom(l); };
    const std::function<ir::Index()> drawer = draw;
    const auto assign = [&](const Expression& target, const AssignTarget& bound) {
        const slang::ast::Type& ty = target.type->getCanonicalType();
        if (ty.isUnpackedArray() || ty.isUnpackedStruct()) {
            emit_rand_value(std::get<ir::Place>(bound.storage), ty, drawer, std::nullopt, b, loc(target));
        } else if (const std::optional<ir::Index> value = draw_rand_value(ty, drawer, b, loc(target))) {
            write_target(bound, *value, b, loc(target));
        }
    };
    const ir::Index result = b.constant(module_.pool.put_int(lower_type(*call.type), 1), l);

    const ir::Ref u64 = make_int_type(64, false);
    // Every argument is evaluated here, at the call, which can call randomize(): the
    // handles to their objects, and a variable to its place, whose indices and objects
    // are those of the call. Its address is looked up when it is assigned, which can be
    // after hooks have moved it.
    struct Roots {
        std::variant<ir::Index, ir::Place> handle; // a single one, or an array of them
        RandShape                          shape;
    };
    std::vector<Roots> roots;
    ScopeArguments     values;
    ir::Ref            any_ref = ir::Ref::Invalid;
    for (const Expression* arg : call.arguments()) {
        const Expression& target =
          arg->kind == ExpressionKind::Assignment ? arg->as<slang::ast::AssignmentExpression>().left() : *arg;
        const slang::ast::Type& ty = target.type->getCanonicalType();
        if (const char* why = rand_type_unsupported(ty); why != nullptr) {
            unsupported(why);
        }
        RandShape shape = rand_shape(ty);
        if (shape.plain() && !shape.groups.front().leaf->isClass()) {
            values.emplace_back(&target, bind_place(target, b));
            continue;
        }
        if (shape.plain()) {
            any_ref = lower_type(*shape.groups.front().leaf);
            roots.push_back({ .handle = lower_expr(target, b), .shape = std::move(shape) });
            continue;
        }
        const AssignTarget bound = bind_place(target, b);
        if (shape.has_values() || shape.groups.empty()) {
            values.emplace_back(&target, bound);
        }
        if (shape.has_handles()) {
            const auto first = std::ranges::find_if(shape.groups, [](const auto& g) { return g.leaf->isClass(); });
            any_ref          = lower_type(*first->leaf);
            roots.push_back({ .handle = std::get<ir::Place>(bound.storage), .shape = std::move(shape) });
        }
    }
    // Inline constraints are solved in a session too, which has the generator.
    if (roots.empty() && constraints == nullptr) {
        for (const auto& [target, bound] : values) {
            assign(*target, bound);
        }
        return result;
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
          given.shape,
          RandLeaves::Handles,
          [&](ir::Place elem, ir::Index, ir::Index, std::optional<ir::Index>, const slang::ast::Type&) {
              add(b.load(elem, l));
          },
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
    const std::array<ir::Operand, 1> token{ session };
    const bool                       objects = !roots.empty();
    if (objects) {
        b.call(rand_gather(any_ref), token, l);
    }
    // Every pre_randomize has run: the constraints of the objects are solved, then the
    // inline constraints, and then the variables of the scope are assigned here and
    // those of the objects in the other half.
    const auto assign_all = [&] {
        for (const auto& [target, bound] : values) {
            assign(*target, bound);
        }
        if (objects) {
            b.call(rand_finish(any_ref), token, l);
        }
    };
    if (!design_solves()) {
        assign_all();
        b.rand_ctl(ir::RandOp::End, token, l);
        return result;
    }
    // A call whose constraints cannot be satisfied stores nothing (LRM 18.6.3).
    const ir::Ref i32    = make_int_type(32, false);
    const auto    number = [&](uint64_t v) { return b.constant(module_.pool.put_int(i32, v), l); };
    const auto    when   = [&](ir::Index value, ir::Ref type, auto&& emit) {
        const ir::Index zero = b.constant(module_.pool.put_int(type, 0), l);
        const ir::Index cond = b.binary(hir::Inst::Tag::Ne, value, zero, l);
        b.open_region();
        emit();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(cond, then_region, else_region, l);
    };
    const TempCell done = make_temp_cell(i32, "rand_result");
    b.assign(done.lv(b, l), number(0), l);
    // The inline block is stashed ahead of the objects' solves, one of which takes it if it
    // reads that object's variables.
    std::optional<ScopeSolve> scope;
    if (constraints != nullptr) {
        scope = emit_scope_constraints(*constraints, values, session, b);
    }
    const ir::Index solved = objects ? ir::as_value(b.call(rand_solve(any_ref), token, l)) : number(1);
    when(solved, i32, [&] {
        if (!scope) {
            assign_all();
            b.assign(done.lv(b, l), number(1), l);
            return;
        }
        when(b.rand_query(ir::RandOp::CrvRest, token, u64, l), u64, [&] {
            const auto about = [&](ir::RandOp op, uint32_t variable) {
                const std::array<ir::Operand, 2> what{ session, b.constant(module_.pool.put_int(u64, variable), l) };
                return b.rand_query(op, what, u64, l);
            };
            for (size_t k = 0; k < values.size(); ++k) {
                const auto& [target, bound]                         = values[k];
                const std::vector<std::optional<uint32_t>>& numbers = scope->args[k];
                // The variables that the constraints do not read are drawn.
                if (numbers.empty() || !std::ranges::all_of(numbers, [](const auto& n) { return n.has_value(); })) {
                    assign(*target, bound);
                }
                const RandShape shape = rand_shape(target->type->getCanonicalType());
                for (uint32_t e = 0; e < numbers.size(); ++e) {
                    if (!numbers[e]) {
                        continue;
                    }
                    const ir::Index value = b.convert(
                      about(ir::RandOp::CrvInline, *numbers[e]), lower_type(*shape.group_of(e).leaf), false, l);
                    if (shape.plain()) {
                        write_target(bound, value, b, loc(*target));
                    } else {
                        const ir::Place array = std::get<ir::Place>(bound.storage);
                        b.assign(rand_element(array, shape, uint64_t{ e }, b, l), value, l);
                    }
                }
            }
            if (objects) {
                b.call(rand_assign_all(any_ref), token, l);
                emit_ref_stores(scope->refs, session, ir::RandOp::CrvHas, ir::RandOp::CrvInline, b, l);
                b.call(rand_post_all(any_ref), token, l);
            }
            b.assign(done.lv(b, l), number(1), l);
        });
    });
    b.rand_ctl(ir::RandOp::End, token, l);
    return b.convert(b.load(done.lv(b, l), l), lower_type(*call.type), call.type->isSigned(), l);
}

// The `on_off` argument of rand_mode as a 64-bit 1 or 0. The formal is a `bit`
// (LRM 18.8), so the actual is truncated to it first.
ir::Index Lowerer::rand_mode_on(const Expression& on_off, hir::Builder& b, ir::SourceLoc l) {
    const ir::Index on = b.convert(lower_expr(on_off, b), make_int_type(1, false), false, l);
    return b.convert(on, make_int_type(64, false), false, l);
}

// `x.rand_mode()` / `x.rand_mode(on)` on one rand property (LRM 18.8). slang
// models this as a system method whose receiver is arguments()[0]; the property's
// ordinal is static, only the address of the mask it lives in is not, so the work
// is done by the object's own `$randops`.
ir::Index Lowerer::lower_rand_mode_call(const CallExpression& call, hir::Builder& b, ir::SourceLoc l) {
    using T         = hir::Inst::Tag;
    const auto args = call.arguments();
    if (args.empty()) {
        internal_error("internal: a rand_mode call without its random variable");
    }
    const Expression* target = args[0];
    // LRM 18.8: "This form of rand_mode() only accepts singular variables".
    if (args.size() == 1 && !target->type->isSingular()) {
        cur_range_ = call.sourceRange;
        illegal("rand_mode() query only accepts singular variables (LRM 18.8)");
    }
    // The selects of elements and of structure members, innermost last, down to the
    // variable.
    std::vector<const Expression*> selects;
    while (true) {
        if (const auto* element = target->as_if<slang::ast::ElementSelectExpression>()) {
            selects.push_back(target);
            target = &element->value();
        } else if (const auto* member = target->as_if<slang::ast::MemberAccessExpression>();
                   member != nullptr && member->value().type->getCanonicalType().isUnpackedStruct()) {
            selects.push_back(target);
            target = &member->value();
        } else {
            break;
        }
    }
    std::ranges::reverse(selects);
    const slang::ast::Symbol* sym    = target->getSymbolReference();
    const auto*               prop   = sym != nullptr ? sym->as_if<slang::ast::ClassPropertySymbol>() : nullptr;
    const bool                shared = prop != nullptr && prop->lifetime == slang::ast::VariableLifetime::Static;
    const RandShape           shape  = prop != nullptr ? rand_shape(prop->getType()) : RandShape{};
    // The groups that the selects are into, all of which begin with them.
    std::vector<const RandShape::Group*> selected;
    for (const RandShape::Group& group : shape.groups) {
        const auto into = [&](size_t d) {
            const RandShape::Step& step = group.path[d];
            const auto*            member = selects[d]->as_if<slang::ast::MemberAccessExpression>();
            return member != nullptr ? step.member == &member->member : step.member == nullptr;
        };
        bool matches = group.path.size() >= selects.size();
        for (size_t d = 0; matches && d < selects.size(); ++d) {
            matches = into(d);
        }
        if (matches) {
            selected.push_back(&group);
        }
    }
    // Elements of dynamic arrays and queues have no modes of their own, and an element
    // on the way to one none either.
    const bool resizable = std::ranges::any_of(selected, [](const RandShape::Group* g) { return g->dynamic; });
    // Elements that a container keeps modes for: the selects reach into the innermost
    // container of each group they name.
    const bool of_container =
      resizable && std::ranges::any_of(selects, [](const Expression* e) { return e->kind == ExpressionKind::ElementSelect; });
    if (of_container && std::ranges::any_of(selected, [&](const RandShape::Group* g) {
            return !g->dynamic || selects.size() <= g->inner;
        })) {
        unsupported("rand_mode on a whole dynamic array or queue inside another is not supported yet");
    }
    if ((selected.empty() && !selects.empty()) || target->kind == ExpressionKind::RangeSelect) {
        unsupported("rand_mode is supported on a rand variable, its elements and its rand members only");
    }
    // A static property's rand_mode is one for all instances (LRM 18.8), so it is read
    // and written where it lives, whatever object names it, and needs no class layout: a
    // static method may be lowered before its class is.
    const bool fixed = whole_static_rand(*target) != nullptr;
    uint32_t   first = 0;
    ir::Index  self{};
    const slang::ast::ClassType* clt = nullptr;
    if (fixed) {
        if (const char* why = static_rand_unsupported(*prop)) {
            unsupported(why);
        }
        if (target->kind == ExpressionKind::MemberAccess) {
            (void)lower_expr(target->as<slang::ast::MemberAccessExpression>().value(), b);
        }
    } else {
        const auto it = sym != nullptr ? rand_ordinal_.find(sym) : rand_ordinal_.end();
        if (it == rand_ordinal_.end() || shared) {
            unsupported("rand_mode is supported on a rand variable, its elements and its rand members only");
        }
        first = it->second.mode_bit;
        if (target->kind == ExpressionKind::MemberAccess) {
            const Expression& recv = target->as<slang::ast::MemberAccessExpression>().value();
            if (!recv.type->isClass()) {
                internal_error("internal: a rand property selected from a value that is not a class handle");
            }
            self = lower_expr(recv, b);
            clt  = &recv.type->getCanonicalType().as<slang::ast::ClassType>();
        } else {
            std::tie(self, clt) = implicit_this(b, l);
        }
    }
    const ir::Ref u64  = make_int_type(64, false);
    const auto    word = [&](uint64_t v) { return iconst(u64, v, b, l); };

    // The indices, each as the offset from the lowest one of its dimension. `inside` is
    // whether every index is one of the array's; an index that is not, or has an x or z
    // bit, reaches no element.
    std::vector<ir::Index> offsets(selects.size());
    ir::Index              inside = b.constant(module_.pool.put_int(make_int_type(1, false), 1), l);
    for (size_t d = 0; d < selects.size(); ++d) {
        const auto* element = selects[d]->as_if<slang::ast::ElementSelectExpression>();
        if (element == nullptr) {
            continue;
        }
        const RandShape::Step& step  = selected.front()->path[d];
        const Expression&      index = element->selector();
        const ir::Index        value = lower_expr(index, b);
        const ir::Index        at    = b.convert(value, make_int_type(64, true), index.type->isSigned(), l);
        offsets[d] =
          b.binary(T::Sub, b.convert(at, u64, false, l), word(static_cast<uint64_t>(int64_t{ step.lower })), l);
        // Those of a container are those it has now, checked where it is reached.
        if (!step.dynamic) {
            inside = b.binary(T::Band, inside, b.binary(T::ULt, offsets[d], word(step.width), l), l);
        }
        if (index.type->isFourState()) {
            inside = b.binary(T::Band, inside, b.unary(T::Bnot, b.unary(T::IsUnknown, value, l), l), l);
        }
    }

    const auto when = [&](ir::Index cond, auto&& emit) {
        b.open_region();
        emit();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(cond, then_region, else_region, l);
    };
    // The variable, where containers that keep modes of their elements are reached.
    const auto variable = [&]() {
        if (fixed) {
            return b.signal(declare_static_prop(*prop), l);
        }
        const ir::Ref   class_ref = lower_class_type(*clt);
        const ClassRand rd        = class_rand_.at(clt); // a copy, as in build_randomize_body
        const auto      p = std::ranges::find_if(rd.props, [&](const RandProp& r) { return r.sym == prop; });
        assert(p != rd.props.end() && "a rand property of the class");
        return rand_places(*p, rd, b.handle_deref(self, class_ref, l), class_ref, b, l).value;
    };
    if (of_container) {
        const bool      query = args.size() == 1;
        const ir::Index on    = query ? ir::Index{} : rand_mode_on(*args[1], b, l);
        const TempCell  mode  = make_temp_cell(u64, "rand_mode");
        for (const RandShape::Group* group : selected) {
            // The array's mode, which its elements have unless they say otherwise.
            const ir::Index  bit   = word(first + group->bit);
            const uint32_t   words = static_cast<uint32_t>((shape.element_bits() + (shape.plain() ? 0 : 1) + 63) / 64);
            const ir::Index  array =
              fixed ? get_mode(mode_at(b.signal(static_rand_state(*prop, false), l), words, bit, b, l), b, l)
                    : emit_randops_dispatch(*clt, self, word(kRandOpModeQuery), bit, b, l);
            if (query) {
                b.assign(mode.lv(b, l), array, l);
            }
            // The elements the selects name within an element of the innermost
            // container, from the first of them.
            ir::Index offset = word(group->slot);
            uint64_t  count  = group->leaves;
            for (size_t d = group->inner + 1; d < selects.size(); ++d) {
                const RandShape::Step& step = group->path[d];
                if (step.member == nullptr) {
                    offset = b.binary(T::Add, offset, b.binary(T::Mul, offsets[d], word(step.stride), l), l);
                    count  = step.stride;
                }
            }
            // An element that is not there is left alone, and reads as the array does.
            const auto descend = [&](const auto& walk, size_t d, ir::Place at) -> void {
                const RandShape::Step& step = group->path[d];
                if (step.member != nullptr) {
                    walk(walk, d + 1, b.member_select(at, step.member->fieldIndex, lower_type(*step.type), l));
                    return;
                }
                const auto element = [&](ir::Index index) {
                    return b.elem_select(
                      at, b.convert(index, make_int_type(32, false), false, l), lower_type(*step.type), l);
                };
                if (!step.dynamic) {
                    walk(walk,
                         d + 1,
                         element(b.binary(
                           T::Add, offsets[d], word(static_cast<uint64_t>(int64_t{ step.lower })), l)));
                    return;
                }
                const ir::Index size = b.convert(b.container_size(at, l), u64, false, l);
                when(b.binary(T::ULt, offsets[d], size, l), [&] {
                    if (d != group->inner) {
                        walk(walk, d + 1, element(offsets[d]));
                        return;
                    }
                    const ir::Index first_entry =
                      b.binary(T::Add, b.binary(T::Mul, offsets[d], word(group->stride), l), offset, l);
                    if (query) {
                        const ir::Index flipped = rand_flipped(at, *step.type, first_entry, b, l);
                        b.assign(mode.lv(b, l), b.binary(T::Bxor, array, flipped, l), l);
                        return;
                    }
                    for (uint64_t k = 0; k < count; ++k) {
                        const std::array<ir::Operand, 5> flip{ at,
                                                               word(step.type->isQueue() ? 1 : 0),
                                                               b.binary(T::Add, first_entry, word(k), l),
                                                               b.binary(T::Bxor, on, array, l),
                                                               word(group->stride) };
                        b.rand_ctl(ir::RandOp::Flip, flip, l);
                    }
                });
            };
            when(inside, [&] { descend(descend, 0, variable()); });
        }
        return b.convert(query ? b.load(mode.lv(b, l), l) : word(0),
                         lower_type(*call.type),
                         call.type->isSigned(),
                         l);
    }

    // The bit ranges named: all of the variable's, or in each selected group the
    // elements that the selects lead to.
    const uint64_t bits = shape.element_bits() + (shape.plain() ? 0 : 1);
    struct Range {
        ir::Index first;
        uint64_t  n;
    };
    std::vector<Range> ranges;
    if (selects.empty()) {
        ranges.push_back({ word(first), bits });
    }
    for (const RandShape::Group* group : selects.empty() ? std::vector<const RandShape::Group*>{} : selected) {
        ir::Index bit = word(first + group->bit);
        uint64_t  n   = group->dynamic ? 1 : group->count;
        for (size_t d = 0; d < selects.size(); ++d) {
            const RandShape::Step& step = group->path[d];
            if (step.member == nullptr) {
                bit = b.binary(T::Add, bit, b.binary(T::Mul, offsets[d], word(step.stride), l), l);
                n   = step.stride;
            }
        }
        ranges.push_back({ bit, n });
    }
    const bool      query  = args.size() == 1;
    ir::Index       result = word(0);
    const ir::Index on     = query ? ir::Index{} : rand_mode_on(*args[1], b, l);
    if (query && !selects.empty()) {
        // A missing element reads as the array does (its bit follows those of the
        // elements).
        ranges.front().first = b.select(inside, ranges.front().first, word(first + bits - 1), l);
    }
    const auto apply = [&](const Range& range) {
        const uint32_t words = fixed ? static_cast<uint32_t>((bits + 63) / 64) : 0;
        if (fixed) {
            const ir::Place modes = b.signal(static_rand_state(*prop, false), l);
            if (query) {
                result = get_mode(mode_at(modes, words, range.first, b, l), b, l);
            } else {
                set_mode_range(modes, words, range.first, word(range.n), on, b, l);
            }
            return;
        }
        ir::Index op  = word(kRandOpModeQuery);
        ir::Index arg = range.first;
        if (!query) {
            op  = word(kRandOpModeRange);
            arg = b.binary(
              T::Bor, word(range.n << 32), b.binary(T::Bor, b.binary(T::Sll, range.first, word(1), l), on, l), l);
        }
        result = emit_randops_dispatch(*clt, self, op, arg, b, l);
    };
    const auto apply_all = [&] {
        for (const Range& range : ranges) {
            apply(range);
        }
    };
    // Setting the modes of a whole array gives all its elements that mode again.
    if (!query) {
        for (const RandShape::Group& group : shape.groups) {
            if (group.dynamic && (selects.empty() || std::ranges::find(selected, &group) != selected.end())) {
                unflip_rand_elements(variable(), group, b, l);
            }
        }
    }
    if (query || selects.empty()) {
        apply_all();
    } else {
        // Setting the mode of a missing element does nothing.
        b.open_region();
        apply_all();
        const ir::ExtraSlice then_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_region = b.close_region();
        b.cond(inside, then_region, else_region, l);
        result = word(0);
    }
    return b.convert(result, lower_type(*call.type), call.type->isSigned(), l);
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
        unsupported("randomization of a class that is still being laid out is not supported");
    }
    return it->second.at(slot);
}

ir::FunctionId Lowerer::rand_slot_sig(
  const slang::ast::ClassType&                                                      clt,
  const ankerl::unordered_dense::map<const slang::ast::ClassType*, ir::FunctionId>& map) {
    const auto it = map.find(&clt);
    if (it == map.end()) {
        unsupported("randomization of a class that is still being laid out is not supported");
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
    hir::Builder            b(module_);
    b.ret(b.constant(module_.pool.put_int(ret, 0), ir::SourceLoc{}), ir::SourceLoc{});
    const ir::FunctionId id = module_.reserve_function(ret);
    module_.set_function(id,
                         ir::Function{ .name        = ops ? "$iface.randops" : "$iface.randomize",
                                       .return_type = ret,
                                       .param_types = std::move(params),
                                       .arg_dirs    = std::move(dirs),
                                       .local_types = std::move(locals),
                                       .ir          = b.finish() });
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
