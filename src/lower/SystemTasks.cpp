// System tasks and functions: formatting, display, file I/O, casts and string and enum methods.

#include "lower/Lowerer.h"

#include "slang/ast/SystemSubroutine.h"

namespace clotho::lower {

// Lower a $system shell-exec call (LRM §20.17.1), returning the i32 result
// (the raw system() return). Shared by the task-statement and function-call
// forms. Gated by allow_system_: Off refuses it at compile time (no exec
// code is emitted); Const requires the command to constant-fold at
// elaboration — which proves it cannot depend on any runtime input, since
// plusargs / file contents / $random are not constant-evaluable; Full allows
// a runtime-computed command. Default-off is a deliberate, security-motivated
// deviation from LRM compliance (docs/LRM_NOTES.md, note 29).
ir::Index Lowerer::lower_system_call(const CallExpression& call, hir::Builder& b) {
    const ir::SourceLoc l    = loc(call);
    const auto          args = call.arguments();
    if (args.size() > 1) {
        internal_error("internal: $system expects at most one argument (a command string)");
    }
    if (allow_system_ == ir::SystemAccess::Off) {
        disabled("$system requires --allow-system=const or --allow-system=full "
                 "(shell command execution is disabled by default)");
    }
    if (args.empty()) {
        // No-arg $system(): exec system(NULL). The command operand is an
        // unused empty-byte constant (has_arg = 0 tells the runtime to pass
        // NULL).
        const ir::Index empty = b.constant(module_.pool.put_int(make_int_type(8, false), 0), l);
        return b.system(empty, /*has_arg=*/0, l);
    }
    const Expression& cmd = *args[0];
    if (allow_system_ == ir::SystemAccess::Const) {
        if (fold_const(cmd, Fold::Runtime).bad()) {
            disabled("$system with --allow-system=const requires a constant command "
                     "string; use --allow-system=full for a runtime-computed command");
        }
    }
    return b.system(lower_string_arg(cmd, b), /*has_arg=*/1, l);
}

// $dumpvars (LRM §21.7.1.2). Only the whole-design form is supported:
// $dumpvars, $dumpvars(0), or $dumpvars(0, <top>...) whose listed scopes are
// exactly the design's top-module instances (so the request equals the whole
// design). A level > 0 limits hierarchy depth and any other scope / variable
// argument selects a subset; both are refused rather than dumping the wrong set.
void Lowerer::lower_dumpvars(const CallExpression& call, hir::Builder& b) {
    const auto args = call.arguments();
    if (!args.empty()) {
        const std::optional<int32_t> level = try_const_int(*args[0]);
        if (!level.has_value() || *level != 0) {
            unsupported("$dumpvars with a nonzero level is not supported (whole-design dump only)");
        }
        if (args.size() > 1) {
            const auto                             tops = scope_->getCompilation().getRoot().topInstances;
            std::vector<const slang::ast::Symbol*> listed;
            for (size_t k = 1; k < args.size(); ++k) {
                const auto* as = args[k]->as_if<slang::ast::ArbitrarySymbolExpression>();
                if (as == nullptr || as->symbol->kind != slang::ast::SymbolKind::Instance) {
                    unsupported("$dumpvars of a scope/variable subset is not supported (whole-design dump only)");
                }
                bool is_top = false;
                for (const slang::ast::InstanceSymbol* t : tops) {
                    if (t == as->symbol.get()) {
                        is_top = true;
                        break;
                    }
                }
                if (!is_top) {
                    unsupported("$dumpvars of a non-top scope is not supported (whole-design dump only)");
                }
                listed.push_back(as->symbol.get());
            }
            // The list must cover every top, else the whole-design dump would be
            // a superset of what was requested.
            for (const slang::ast::InstanceSymbol* top : tops) {
                bool covered = false;
                for (const slang::ast::Symbol* l : listed) {
                    if (l == top) {
                        covered = true;
                        break;
                    }
                }
                if (!covered) {
                    unsupported("$dumpvars must list every top module to dump the whole design");
                }
            }
        }
    }
    dumps_vcd_ = true;
    b.dump_vars(loc(call));
}

// A start / finish address of a memory task or a $fread start / count, as a signed number that
// holds the whole argument, 65 bits or more. The operand widens by its own signedness (LRM
// 11.8.3, as coerce does): an unsigned `reg [7:0]` holding 200 is address 200, not -56. It
// keeps its domain, so the backend can still see an x or z bit, and a value that a 64-bit
// address cannot hold. A real is rounded, and the conversion wraps one that is too large, so a
// `write`, which judges the address, first turns NaN and a magnitude of 2^64 or more into 2^65.
ir::Index Lowerer::lower_address_arg(const Expression& expr, hir::Builder& b, bool write) {
    using T                 = hir::Inst::Tag;
    const ir::SourceLoc l   = loc(expr);
    ir::Index           v   = lower_expr(expr, b);
    const bool          big = write && expr.type->isFloating();
    if (big) {
        const ir::Ref ty   = lower_type(*expr.type);
        const auto    real = [&](double x) { return b.constant(module_.pool.put_real(ty, x), l); };
        const auto    fits =
          b.binary(T::Land, b.binary(T::FLt, v, real(0x1p64), l), b.binary(T::FGt, v, real(-0x1p64), l), l);
        v = b.select(fits, v, real(0x1p65), l);
    }
    const auto    width = big ? 67u : std::max(static_cast<uint32_t>(expr.type->getBitWidth()), 64u) + 1;
    const ir::Ref wide  = make_int_type(width, expr.type->isFourState());
    return coerce(v, *expr.type, wide, b, l);
}

// Whether the memory argument of $readmem / $fread names what the load can fill
// (LRM 21.4): a variable holding an unpacked array of fixed size, a dynamic array, a
// queue or an associative array; an element of one that is itself an array (a partially
// indexed multidimensional memory); or a slice of either, with every dimension above the
// slice indexed. The variable can be a member of an unpacked struct, a property of a class
// object or a member of the interface a virtual interface handle names (LRM 25.9).
bool Lowerer::is_mem_target_shape(const Expression& e) {
    for (const Expression* cur = &e;;) {
        const slang::ast::Type& type = cur->type->getCanonicalType();
        if (type.as_if<slang::ast::FixedSizeUnpackedArrayType>() == nullptr &&
            type.as_if<slang::ast::DynamicArrayType>() == nullptr && type.as_if<slang::ast::QueueType>() == nullptr &&
            type.as_if<slang::ast::AssociativeArrayType>() == nullptr) {
            return false;
        }
        switch (cur->kind) {
            case ExpressionKind::NamedValue:
            case ExpressionKind::HierarchicalValue:
                return true;
            case ExpressionKind::MemberAccess:
                // A member of an unpacked struct, itself possibly an element of an array of them,
                // of a class object, or of the interface a virtual interface handle names.
                {
                    const slang::ast::Type& base = cur->as<MemberAccessExpression>().value().type->getCanonicalType();
                    return base.isUnpackedStruct() || base.isClass() || base.isVirtualInterface();
                }
            case ExpressionKind::ElementSelect:
                cur = &cur->as<ElementSelectExpression>().value();
                break;
            case ExpressionKind::RangeSelect:
                cur = &cur->as<RangeSelectExpression>().value();
                break;
            default:
                return false;
        }
    }
}

// The array a $readmem / $fread loads, which is the array lvalue its argument is, but
// for a slice. `a[l:r]`, `a[i +: n]` and `a[i -: n]` (LRM 7.4.5, 11.5.1) select words
// of `a`, which only the load knows how to place: a slice is the array `a` plus the
// direction and the coordinate of its first word, and the backend finds the words that
// exist, so it is the one form of slice a dynamic array has as well as a fixed array
// (neither has a sub-array a view could name, once `a` is a member of an aggregate or
// a heap buffer). `a[l:r]` starts at its left bound, going the way the slice does. The
// base is widened by its own signedness, with room for the arithmetic, exactly as
// emit_indexed_slice_copy does, so an x or z bit and a negative base keep their
// meaning.
//
// A slice of a queue differs in that its bounds are runtime values and clip to the
// queue (LRM 7.10.1), so it is the queue plus the first and last index it selects, and
// the backend finds the elements that are left (kMemSliceQueue).
Lowerer::MemTarget Lowerer::lower_mem_target(const Expression& e, hir::Builder& b, Access access) {
    MemTarget t;
    t.type = lower_type(*e.type);
    if (e.kind == ExpressionKind::RangeSelect) {
        const RangeSelectExpression& rs = e.as<RangeSelectExpression>();
        if (is_queue(rs.value())) {
            lower_queue_slice_target(rs, t, b, access);
            return t;
        }
        guard_indexed_array_slice(rs);
        const auto    w        = std::max(static_cast<uint32_t>(rs.left().type->getBitWidth()), 32u) + 2;
        const ir::Ref extended = make_int_type(w, rs.left().type->isFourState());
        t.target               = lower_lvalue(rs.value(), b, access);
        t.base_type            = lower_type(*rs.value().type);
        if (rs.getSelectionKind() == RangeSelectionKind::Simple) {
            const ir::Type slice_type = std::get<ir::Type>(module_.pool.get(t.type));
            t.slice = slice_type.left <= slice_type.right ? ir::kMemSliceUp : ir::kMemSliceDown;
        } else {
            t.slice = rs.getSelectionKind() == RangeSelectionKind::IndexedDown ? ir::kMemSliceDown : ir::kMemSliceUp;
        }
        t.slice_base = b.convert(lower_expr(rs.left(), b), extended, rs.left().type->isSigned(), loc(rs.left()));
        return t;
    }
    t.target = lower_lvalue(e, b, access);
    return t;
}

// A slice of a queue as the array a load fills (LRM 21.4, 7.10.1): the queue `q` and the
// first and last index the slice selects, `q[a:b]` as written, `q[i +: n]` as `q[i:i+n-1]`
// and `q[i -: n]` as `q[i-n+1:i]` (11.5.1). The addresses of the load are those indices of
// `q`, as a slice of a fixed array has its own, and the backend clips the range to the
// queue and takes none of it for an empty or unknown one (resolve_mem_target). A bound is
// any integral expression and can spell `$`, the last index of `q`. It widens by its own
// signedness, with room for the arithmetic of an indexed slice, so that an x or z bit and a
// negative bound keep their meaning; `$` is a signed `int`.
void Lowerer::lower_queue_slice_target(const RangeSelectExpression& rs, MemTarget& t, hir::Builder& b, Access access) {
    t.target    = lower_lvalue(rs.value(), b, access);
    t.base_type = lower_type(*rs.value().type);
    t.slice     = ir::kMemSliceQueue;
    const Restore<std::optional<QueueDollarCtx>> dollar_guard(queue_dollar_, QueueDollarCtx{ *t.target, t.base_type });
    std::tie(t.slice_base, t.slice_end) = lower_queue_bounds(rs, b);
}

// The first and last index `q[a:b]`, `q[i +: n]` or `q[i -: n]` of a queue names (LRM 7.10.1,
// 11.5.1), for a slice read and a load alike, with `$` resolved by the caller's queue_dollar_.
// Each is a value wide enough to hold the bound, widened by its own signedness (11.8.3, `$` is a
// signed `int`), so a negative or unsigned-narrow bound keeps its value; an x or z bit stays in
// it, for the backend to make the slice empty. The far end of an indexed slice is computed in a
// type that holds the sum of two operands.
std::pair<ir::Index, ir::Index> Lowerer::lower_queue_bounds(const RangeSelectExpression& rs, hir::Builder& b) {
    const ir::SourceLoc l = loc(rs);
    struct Operand {
        ir::Index     value;
        bool          is_signed;
        ir::ValueType type;
    };
    const auto operand = [&](const Expression& x) {
        const ir::Index v = lower_expr(x, b);
        return Operand{ v, x.type->isUnbounded() || x.type->isSigned(), b.type_of(v) };
    };
    // Two bits wider than `width`, which is no narrower than an `int`.
    const auto widen = [&](const Operand& x, uint32_t width, bool four) {
        return b.convert(x.value, make_int_type(width + 2, four), x.is_signed, l);
    };

    const Operand first = operand(rs.left());
    const Operand last  = operand(rs.right());
    if (rs.getSelectionKind() == RangeSelectionKind::Simple) {
        return { widen(first, std::max(first.type.width, 32u), first.type.four_state),
                 widen(last, std::max(last.type.width, 32u), last.type.four_state) };
    }
    const uint32_t  width = std::max({ first.type.width, last.type.width, 32u });
    const bool      four  = first.type.four_state || last.type.four_state;
    const ir::Ref   wide  = make_int_type(width + 2, four);
    const ir::Index base  = widen(first, width, four);
    const ir::Index count = widen(last, width, four);
    const ir::Index nm1   = b.binary(hir::Inst::Tag::Sub, count, b.constant(module_.pool.put_int(wide, 1), l), l);
    if (rs.getSelectionKind() == RangeSelectionKind::IndexedUp) {
        return { base, b.binary(hir::Inst::Tag::Add, base, nm1, l) };
    }
    return { b.binary(hir::Inst::Tag::Sub, base, nm1, l), base };
}

// $readmemh / $readmemb (LRM §21.4): load a file into an unpacked-array memory, and
// $writememh / $writememb (LRM §21.5, `write`): write one to a file, with the same
// arguments.
// Forms: (file, mem), (file, mem, start), (file, mem, start, finish). The memory is a
// whole unpacked array (a plain name or hierarchical reference) of fixed size or a
// dynamic array or queue, whose size the load does not change (21.4.1), or an
// associative array of integral index, whose elements the load creates (21.4.1), an
// element of a multidimensional one that is itself an array, or a slice of either (21.4:
// "The memory_name can be an unpacked array or a partially indexed multidimensional
// unpacked array", its lowest dimension sliceable); start and finish then address that
// array. The filename is a string literal, string-typed expression, or integral value
// holding packed ASCII (LRM §21.4), and the optional address bounds are general
// runtime values.
void Lowerer::lower_readmem(const CallExpression& call, bool hex, bool write, hir::Builder& b) {
    const std::string task = write ? "$writemem" : "$readmem";
    const auto        args = call.arguments();
    if (args.size() < 2 || args.size() > 4) {
        internal_error("internal: " + task + " requires 2 to 4 arguments");
    }
    // slang (post-8.0) binds the memory of $readmem as a system-task output argument: an
    // AssignmentExpression whose left side is the target lvalue, the same
    // shape a user task's output actual has. Unwrap to the target. That of $writemem is
    // the array itself.
    const Expression* mem_arg = args[1];
    if (mem_arg->kind == ExpressionKind::Assignment) {
        mem_arg = &mem_arg->as<AssignmentExpression>().left();
    }
    const Expression& mem = *mem_arg;
    if (!is_mem_target_shape(mem)) {
        unsupported(task + " target must be an unpacked array variable, an element of one or a slice of one");
    }
    const ir::Index  filename   = lower_expr(*args[0], b);
    const MemTarget  target     = lower_mem_target(mem, b, write ? Access::Read : Access::Write);
    ir::Index        start      = ir::kNoIndex;
    ir::Index        finish     = ir::kNoIndex;
    if (args.size() >= 3) {
        start = lower_address_arg(*args[2], b, write);
    }
    if (args.size() >= 4) {
        finish = lower_address_arg(*args[3], b, write);
    }
    const ir::ReadMemInfo info{ .start      = start,
                                .finish     = finish,
                                .slice_base = target.slice_base,
                                .slice_end  = target.slice_end,
                                .type       = target.type,
                                .base_type  = target.base_type,
                                .hex        = hex ? 1u : 0u,
                                .slice      = target.slice };
    if (write) {
        b.write_mem(filename, *target.target, info, loc(call));
    } else {
        b.read_mem(filename, *target.target, info, loc(call));
    }
}

// $timeformat(units, precision, suffix, min_width): set the %t format for all
// later %t specifiers (LRM §20.4.3). units / precision / min_width and the suffix
// are general runtime rvalues; a literal suffix travels as bytes. With no
// arguments the format returns to the defaults of Table 20-3: the smallest time
// precision of the design (the unit the runtime seeds at startup), precision 0, a
// null suffix and a field width of 20.
void Lowerer::lower_timeformat(const CallExpression& call, hir::Builder& b) {
    const auto          args = call.arguments();
    const ir::SourceLoc l    = loc(call);
    if (args.empty()) {
        const ir::Ref i32 = make_int_type(32, true);
        b.timeformat(iconst(i32, static_cast<uint64_t>(static_cast<int64_t>(module_.timeformat_units)), b, l),
                     iconst(i32, 0, b, l),
                     std::string_view(),
                     iconst(i32, 20, b, l),
                     l);
        return;
    }
    if (args.size() != 4) {
        cur_range_ = call.sourceRange;
        illegal("$timeformat takes four arguments (units, precision, suffix, min_width) or none (LRM 20.4.3)");
    }

    const ir::Index units     = lower_expr(*args[0], b);
    const ir::Index precision = lower_expr(*args[1], b);
    const Expression* suffix = args[2];
    while (suffix->kind == ExpressionKind::Conversion) {
        suffix = &suffix->as<ConversionExpression>().operand();
    }
    if (suffix->kind == ExpressionKind::StringLiteral) {
        const ir::Index min_width = lower_expr(*args[3], b);
        b.timeformat(units, precision, suffix->as<StringLiteral>().getValue(), min_width, l);
        return;
    }
    // The suffix is a string object (slang converts an integral one), whose bytes
    // the runtime copies.
    const ir::Index suffix_value = lower_expr(*args[2], b);
    const ir::Index min_width    = lower_expr(*args[3], b);
    b.timeformat(units, precision, suffix_value, min_width, l);
}

// The time scale of one global precision, 10^exponent seconds, in slang's form: 1, 10
// or 100 of the coarsest unit not above it. The exponent is in -15..2 (the range of a
// timeprecision), so one of the six units always applies.
static slang::TimeScaleValue precision_time_scale(int32_t exponent) {
    constexpr std::pair<int32_t, slang::TimeUnit> kUnits[] = {
        { 0, slang::TimeUnit::Seconds },       { -3, slang::TimeUnit::Milliseconds },
        { -6, slang::TimeUnit::Microseconds }, { -9, slang::TimeUnit::Nanoseconds },
        { -12, slang::TimeUnit::Picoseconds }, { -15, slang::TimeUnit::Femtoseconds },
    };
    // The first unit at or below the exponent leaves 0, 1 or 2 steps of ten.
    constexpr slang::TimeScaleMagnitude kSteps[] = { slang::TimeScaleMagnitude::One,
                                                     slang::TimeScaleMagnitude::Ten,
                                                     slang::TimeScaleMagnitude::Hundred };
    for (const auto& [unit_exp, unit] : kUnits) {
        if (unit_exp <= exponent) {
            return slang::TimeScaleValue(unit, kSteps[exponent - unit_exp]);
        }
    }
    return slang::TimeScaleValue(slang::TimeUnit::Femtoseconds, slang::TimeScaleMagnitude::One);
}

// $printtimescale [hier]: print "Time scale of (<path>) is <unit> / <prec>"
// for a scope (LRM §21.3.1.2). With no argument the scope is the calling
// module, whose path is read at run time like %m's; the timescale is a
// compile-time constant, and so is the path of a scope the argument names.
void Lowerer::lower_printtimescale(const CallExpression& call, hir::Builder& b) {
    ScopeName                       path = instance_scope();
    std::optional<slang::TimeScale> ts   = effective_time_scale(*scope_, tick_fs_ != 0);
    if (!path.in_instance && path.text.empty()) {
        // A subroutine declared directly in `$unit` is in no instance and no
        // named scope; its time scale is `$unit`'s.
        path.text = "$unit";
    }
    if (!call.arguments().empty()) {
        // The argument names another scope. That scope's timescale is one
        // Scope::getTimeScale() call away and no signal is involved, so the
        // cross-hierarchy reference never reaches the IR. slang's
        // PrintTimeScaleTask binds the argument as a symbol reference and
        // rejects any kind other than Instance / CompilationUnit / Root, so
        // those three are all that can arrive here.
        const auto* as = call.arguments()[0]->as_if<slang::ast::ArbitrarySymbolExpression>();
        if (as == nullptr) {
            internal_error("internal: $printtimescale argument must name a module instance, $unit or $root");
        }
        const slang::ast::Symbol& sym = *as->symbol;
        switch (sym.kind) {
            case SymbolKind::Instance:
                ts   = sym.as<InstanceSymbol>().body.getTimeScale();
                path = ScopeName{ .text = sym.getHierarchicalPath() };
                break;
            case SymbolKind::CompilationUnit:
                // getHierarchicalPath() spells this scope "$unit"; the symbol
                // itself is unnamed.
                ts   = effective_time_scale(sym.as<CompilationUnitSymbol>(), tick_fs_ != 0);
                path = ScopeName{ .text = sym.getHierarchicalPath() };
                break;
            case SymbolKind::Root: {
                // $root shows the simulation time unit, which is the global time
                // precision, as both unit and precision (LRM 20.4.2, 3.14.3). Its
                // path text is spelled out because slang's path formatter escapes
                // the leading '$' of the root symbol's name into "\$root ".
                const slang::TimeScaleValue precision = precision_time_scale(module_.timeformat_units);
                ts                                    = slang::TimeScale(precision, precision);
                path                                  = ScopeName{ .text = "$root" };
                break;
            }
            default:
                internal_error("internal: $printtimescale argument must name a module instance, $unit or $root");
        }
    }

    // A scope with no timescale reports the simulator default, which for
    // Clotho is the unitless base: one tick is one second (see the tick fold
    // in lower_compilation). iverilog prints the same "1s / 1s" here.
    const std::string scale = ts ? ts->toString() : "1s / 1s";
    std::string             fmt = "Time scale of (";
    std::vector<ir::FmtArg> args;
    if (path.in_instance) {
        fmt += "%s";
        args.push_back(ir::FmtArg{ b.inst_path(loc(call)) });
    }
    append_escaped(fmt, path.text);
    fmt += ") is ";
    append_escaped(fmt, scale);
    b.display(fmt, /*newline=*/true, args, loc(call));
}

// A real count of ticks as the unsigned 64-bit one the wheel takes, times
// `tick_mul` (1 when the real is already in ticks).
//
// What a count that does not fit a 64-bit time means is not defined by the LRM.
// Converting it as an integer would keep its low 64 bits, and a delay of 2**64
// ticks would become 0 and fire at once, so it saturates instead: a huge delay
// never wraps into an early event. The ceiling is INT64_MAX rather than
// UINT64_MAX for headroom, not for the wheel (which saturates its own
// `now + delay`, rt_wheel_schedule_rel): the bound below is a double, and the
// largest count whose product with `tick_mul` fits UINT64_MAX would have to be
// rounded down to keep that product from wrapping, whereas the 2**63 slack above
// INT64_MAX absorbs the rounding. A delay between the two is 2**63 ticks or more,
// which no run reaches.
//
// The test is on the real, against the largest value whose product with
// `tick_mul` stays within the ceiling, so the multiply cannot wrap either. Both
// signs saturate, and so does an infinity; NaN compares false and keeps the
// conversion's own answer, zero. A negative count inside the ceiling is left
// alone: LRM 9.4.1 reads a negative delay as a two's-complement unsigned
// integer, which is what the conversion's cast already gives.
//
// `is_signed` gives the count as a signed 64-bit one instead, for a %t operand
// (scale_to_ticks). There a negative real is a negative time, not a delay read
// as an unsigned integer, so it converts as signed and each sign saturates at
// the ceiling of its own sign, -INT64_MAX and INT64_MAX.
ir::Index Lowerer::saturating_ticks(ir::Index     scaled,
                                    uint64_t      tick_mul,
                                    hir::Builder& b,
                                    ir::SourceLoc l,
                                    bool          is_signed) {
    using T                    = hir::Inst::Tag;
    const ir::Ref      ty      = make_int_type(64, false);
    constexpr uint64_t ceiling = INT64_MAX;
    const uint64_t     mul     = std::max<uint64_t>(tick_mul, 1);
    const double       bound   = static_cast<double>(ceiling / mul);
    const ir::Ref      real_ty = module_.pool.real_type;

    ir::Index ticks = b.float_cvt(T::FtoI, scaled, ty, l);
    if (mul > 1) {
        ticks = b.binary(T::Mul, ticks, b.constant(module_.pool.put_int(ty, mul), l), l);
    }
    const ir::Index above = b.binary(T::FGe, scaled, b.constant(module_.pool.put_real(real_ty, bound), l), l);
    const ir::Index below = b.binary(T::FLe, scaled, b.constant(module_.pool.put_real(real_ty, -bound), l), l);
    const ir::Index top   = b.constant(module_.pool.put_int(ty, ceiling), l);
    if (!is_signed) {
        return b.select(b.binary(T::Lor, above, below, l), top, ticks, l);
    }
    const ir::Index bottom =
      b.constant(module_.pool.put_int(ty, static_cast<uint64_t>(-static_cast<int64_t>(ceiling))), l);
    return b.select(above, top, b.select(below, bottom, ticks, l), l);
}

// Lower a #delay amount, scaled from the module's time unit to wheel ticks.
// The unit multiplier is a compile-time constant; the amount is widened to 64
// bits first and then multiplied, so a large unit (e.g. seconds against fs
// precision) cannot overflow the amount's declared width. An integer delay times
// the unit is always an exact multiple of the tick (LRM §3.14), so no rounding is
// needed. The result is always a 64-bit unsigned tick count for an integral amount,
// and 0 for one with an unknown bit (LRM 9.4.1, below).
ir::Index Lowerer::scaled_delay(const Expression& amount, hir::Builder& b) {
    const ir::SourceLoc l   = loc(amount);
    const ir::Ref       u64 = make_int_type(64, false);

    // Real (fractional) delay (LRM 3.14 / 22.7): round to this module's time
    // precision, then scale to ticks. The wheel tick is the design-wide GCD of
    // all units and every real-bearing module's precision (design_tick_fs), so
    // unit/precision and precision/tick are both exact integers and the tick
    // grid represents the rounded value exactly. Constant-fold below collapses
    // a literal `#1.5` to a single tick constant; a runtime real delay costs
    // one round (FtoI, half away from zero — LRM 6.12.1) and an integer
    // multiply, and a count beyond what 64-bit time holds saturates
    // (saturating_ticks). time_mul_ == unit/precision * prec_over_tick_, so
    // recover the unit/precision factor by division.
    if (amount.type->isFloating()) {
        // A shortreal widens exactly (LRM 6.12.2). Everything below, the unit
        // multiplier and saturating_ticks' range test, is in `real`: a float
        // operand against those double constants fails the LLVM verifier.
        const ir::Index rv =
          coerce(lower_expr(amount, b), *amount.type, module_.pool.real_type, b, l);
        const uint64_t unit_over_prec = prec_over_tick_ != 0 ? time_mul_ / prec_over_tick_ : 1;
        ir::Index      scaled         = rv;
        if (unit_over_prec > 1) {
            const ir::Index m =
              b.constant(module_.pool.put_real(module_.pool.real_type, static_cast<double>(unit_over_prec)), l);
            scaled = b.binary(hir::Inst::Tag::FMul, rv, m, l);
        }
        return saturating_ticks(scaled, prec_over_tick_, b, l);
    }

    // LRM 9.4.1: a delay that evaluates to a negative value "shall be interpreted
    // as a two's-complement unsigned integer of the same size as a time variable",
    // which is 64 bits. An amount narrower than that therefore extends by its OWN
    // signedness, as in an assignment (coerce, LRM 11.8.3): `int d = -1` is
    // 2**64 - 1, not 2**32 - 1. An unsigned amount zero-extends and a wider one
    // truncates. The backend consumes the count as is, so this is the one place
    // the extension is decided.
    //
    // LRM 9.4.1: "If the delay expression evaluates to an unknown or high-impedance
    // value, it shall be interpreted as zero delay." The clause does not say whether
    // a value with only some bits x or z is unknown. Any such bit makes it so, as in
    // 11.4.4 ("contains an unknown (x) or high-impedance (z) value"), and as iverilog
    // reads it: `#(4'b1x01)` waits 0, not the 9 that the 4-state to 2-state
    // conversion below would keep from its known bits. 9.4.5 and 15.5.1 take their
    // delay from this same delay control. 10.3.3 and 28.16 do not repeat the rule
    // for a continuous-assignment, gate or net delay, but those take the same
    // `delay_value` / `mintypmax_expression` (A.2.2.3, A.6.5), so they follow it
    // (iverilog agrees for the first two and implements no net delay;
    // docs/LRM_NOTES.md, note 39).
    const ir::Index amt   = lower_expr(amount, b);
    ir::Index       ticks = coerce(amt, *amount.type, u64, b, l);
    if (amount.type->isFourState()) {
        ticks =
          b.select(b.unary(hir::Inst::Tag::IsUnknown, amt, l), b.constant(module_.pool.put_int(u64, 0), l), ticks, l);
    }
    if (time_mul_ <= 1) {
        return ticks;
    }
    const ir::Index mul = b.constant(module_.pool.put_int(u64, time_mul_), l);
    // The product saturates at the largest count instead of wrapping, like a real
    // delay's (saturating_ticks): `longint unsigned d = 2**61; #(d)` in a 1ns/1ps
    // module is 2**61 * 1000 ticks, whose low 64 bits are 0, and a negative amount
    // is 2**64 - 1 units. Neither may fire early. A constant amount folds away.
    const ir::Index limit = b.constant(module_.pool.put_int(u64, UINT64_MAX / time_mul_), l);
    const ir::Index huge  = b.binary(hir::Inst::Tag::UGt, ticks, limit, l);
    return b.select(
      huge, b.constant(module_.pool.put_int(u64, UINT64_MAX), l), b.binary(hir::Inst::Tag::Mul, ticks, mul, l), l);
}

// Lower a string-valued system-task argument (a $fopen filename / mode, a
// $sscanf source). slang types these as the dynamic `string` type, wrapping a
// string literal in a string conversion; strip those conversions to recover
// the packed byte vector (byte 0 = last character) whenever the underlying
// value is packed. A genuine dynamic-string value is lowered to its rt_string
// handle — the backend (spill_ascii_arg / $readmem / $dumpfile) reads its
// bytes in natural order via rt_string_data/len, so both forms are accepted.
// A cast the design writes stays: its value is a string, which has no x, z or
// NUL (LRM 6.16).
ir::Index Lowerer::lower_string_arg(const Expression& expr, hir::Builder& b) {
    const Expression* e = &expr;
    while (e->kind == ExpressionKind::Conversion && e->type->getCanonicalType().isString() &&
           e->as<ConversionExpression>().isImplicit()) {
        e = &e->as<ConversionExpression>().operand();
    }
    return lower_expr(*e, b);
}

// Collect the non-suppressed conversion characters of a $fscanf / $sscanf
// format literal, in argument order, rejecting unsupported conversions.
// Mirrors the runtime scanner: a leading '*' suppresses (consumes no arg), an
// optional field width follows, then the conversion char. Blocks %f/%e/%g (no
// reals) and %v/%m/%t/%u/%z. The caller pairs each returned char with its
// output argument to check the destination kind.
std::vector<char> Lowerer::scan_conversion_chars(std::string_view fmt) {
    std::vector<char> convs;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%') {
            continue;
        }
        ++i;
        if (i >= fmt.size()) {
            break;
        }
        if (fmt[i] == '%') {
            continue;
        }
        bool suppress = false;
        if (fmt[i] == '*') {
            suppress = true;
            ++i;
        }
        while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') {
            ++i;
        }
        if (i >= fmt.size()) {
            break;
        }
        switch (fmt[i]) {
            case 'd':
            case 'o':
            case 'b':
            case 'h':
            case 'x':
            case 'c':
            case 's':
                break;
            default:
                // TODO: %f/%e/%g need real support; %v/%m/%t/%u/%z unimplemented.
                unsupported(std::string("$fscanf / $sscanf conversion %") + fmt[i] + " is not supported");
        }
        if (!suppress) {
            convs.push_back(fmt[i]);
        }
    }
    return convs;
}

// Lower $fscanf / $sscanf (LRM §21.3.4): the source is the first argument (an
// FD for $fscanf, a string for $sscanf), the format is the second (a string
// literal), and the rest are output lvalues, one per conversion.
ir::Index Lowerer::lower_scanf(const CallExpression& call, bool is_sscanf, hir::Builder& b, ir::SourceLoc l) {
    const auto args = call.arguments();
    if (args.size() < 2) {
        internal_error("internal: $fscanf / $sscanf requires a source and a format string");
    }
    const Expression* fmt_e = args[1];
    while (fmt_e->kind == ExpressionKind::Conversion) {
        fmt_e = &fmt_e->as<ConversionExpression>().operand();
    }
    if (fmt_e->kind != ExpressionKind::StringLiteral) {
        // TODO: a runtime (non-literal) format string needs dynamic string support.
        unsupported("$fscanf / $sscanf format must be a string literal");
    }
    const std::string_view  fmt      = fmt_e->as<StringLiteral>().getValue();
    const std::vector<char> convs    = scan_conversion_chars(fmt);
    const auto              out_args = args.subspan(2);
    if (out_args.size() != convs.size()) {
        unsupported("$fscanf / $sscanf has " + std::to_string(convs.size()) + " conversion(s) but " +
                    std::to_string(out_args.size()) + " output argument(s)");
    }
    // The source lowers as a value (FD) or a packed string ($sscanf).
    const ir::Index         source = is_sscanf ? lower_string_arg(*args[0], b) : lower_expr(*args[0], b);
    std::vector<AssignTarget> targets;
    std::vector<ir::Place>    temps;
    targets.reserve(out_args.size());
    temps.reserve(out_args.size());
    for (size_t k = 0; k < out_args.size(); ++k) {
        const Expression&       actual = unwrap_lvalue_elem(*out_args[k]);
        const slang::ast::Type& type   = actual.type->getCanonicalType();
        // TODO: a real destination (LRM 21.3.4.3); the scan engine has no real conversion.
        if (type.isFloating()) {
            unsupported("$fscanf / $sscanf into a real variable is not supported");
        }
        // The integer specifiers "shall not be used with any unpacked aggregate data type"
        // (LRM 21.3.4.3).
        // TODO: %s into an unpacked array of byte.
        if (type.isUnpackedArray() || type.isUnpackedStruct() || type.isUnpackedUnion()) {
            if (convs[k] != 's') {
                illegal(std::string("$fscanf / $sscanf conversion %") + convs[k] +
                        " shall not read into an unpacked aggregate destination (LRM 21.3.4.3)");
            }
            unsupported("$fscanf / $sscanf into an unpacked aggregate destination is not supported");
        }
        // What is left has no number or text to hold: a handle, an event, a chandle or a virtual interface.
        if (!type.isIntegral() && !type.isString()) {
            illegal("$fscanf / $sscanf shall not read into a variable of type '" + actual.type->toString() +
                    "' (LRM 21.3.4.3)");
        }
        // TODO: %s into a select: the LRM does not say how the token is justified or cut.
        if (convs[k] == 's' && is_packed_select(actual)) {
            unsupported(
              "$fscanf / $sscanf %s into a bit-select or part-select target is not supported (the LRM does not "
              "define how the token is justified or cut)");
        }
        targets.push_back(bind_target(actual, b));
        temps.push_back(make_arg_temp(value_temp_type(actual), b, loc(actual)));
    }
    const ir::Index matched = b.scanf(source, is_sscanf, fmt, temps, l);
    // The conversions that ran are those of the first `matched` arguments (LRM 21.3.4.3).
    for (size_t k = 0; k < targets.size(); ++k) {
        write_task_result_if_above(matched, static_cast<uint32_t>(k), targets[k], temps[k], b, l);
    }
    return matched;
}

// Whether `e` names fewer bits than the packed value it selects from has.
bool Lowerer::is_packed_select(const Expression& e) {
    const Expression* base = nullptr;
    switch (e.kind) {
        case ExpressionKind::ElementSelect:
            base = &e.as<ElementSelectExpression>().value();
            break;
        case ExpressionKind::RangeSelect:
            base = &e.as<RangeSelectExpression>().value();
            break;
        case ExpressionKind::MemberAccess:
            base = &e.as<MemberAccessExpression>().value();
            break;
        default:
            return false;
    }
    return base->type->isIntegral() && (base->type->getBitWidth() != e.type->getBitWidth() || is_packed_select(*base));
}

// The type of the temporary for a number: the actual's own.
ir::Ref Lowerer::value_temp_type(const Expression& actual) {
    return actual.type->isString() ? module_.pool.string_type
                                   : make_int_type(actual.type->getBitWidth(), actual.type->isFourState());
}

// The type of the temporary for text: a vector of whole bytes for an integral actual, whose
// low bits the actual takes (LRM 5.9), else a string.
ir::Ref Lowerer::text_temp_type(const Expression& actual) {
    if (!actual.type->isIntegral()) {
        if (!actual.type->isString() && !is_unpacked_array(actual)) {
            // TODO: a dynamic array or queue of byte.
            unsupported("a system task that writes text into a dynamic array or queue of byte is not supported");
        }
        return module_.pool.string_type;
    }
    return make_int_type((actual.type->getBitWidth() + 7) / 8 * 8, /*is_four=*/false);
}

// Collect an enum type's members in declaration order (LRM 6.19: the order
// the methods first/last/next/prev/name walk). Every member value is a clean
// compile-time constant of the base type.
std::vector<Lowerer::EnumMember> Lowerer::enum_members(const slang::ast::EnumType& et) {
    std::vector<EnumMember> members;
    for (const slang::ast::EnumValueSymbol& ev : et.values()) {
        members.push_back({ ev.getValue().integer(), ev.name });
    }
    return members;
}

Lowerer::EnumNameTable Lowerer::enum_name_table(const slang::ast::EnumType& et) {
    // Each member value becomes three planes of (width+7)/8 bytes each, little
    // endian: its 1 bits, its x or z bits and its z bits. The runtime
    // byte-compares, so a value matches a member only when every x and z bit
    // does (LRM 6.19.5.6), at any width.
    const std::vector<EnumMember> members = enum_members(et);
    const uint32_t                width   = et.bitWidth;
    const uint32_t                pbytes  = (width + 7) / 8;
    EnumNameTable                 tbl;
    tbl.valbufs.reserve(members.size());
    tbl.rows.reserve(members.size());
    const ir::Ref        four = make_int_type(width, true);
    const uint32_t       pb   = ir::plane_bytes(width);
    std::vector<uint8_t> image;
    for (const EnumMember& m : members) {
        // The constant's image holds two planes of `pb` bytes, `a` and `b`: x is
        // a 1 under b and z is a 0 under b.
        image.clear();
        append_svint_bytes(m.value, four, image);
        std::vector<uint8_t> vb(size_t{ 3 } * pbytes, 0);
        for (uint32_t i = 0; i < pbytes; ++i) {
            const uint8_t a    = image[i];
            const uint8_t x    = image[pb + i];
            vb[i]              = a & ~x;
            vb[pbytes + i]     = x;
            vb[2 * pbytes + i] = x & ~a;
        }
        tbl.valbufs.push_back(std::move(vb));
        tbl.rows.push_back({ std::span<const uint8_t>(tbl.valbufs.back()), m.name });
    }
    return tbl;
}

// Lower an enum method (LRM 6.19.2-6.19.5). The receiver is arguments()[0].
ir::Index Lowerer::lower_enum_method(std::string_view            name,
                                     const slang::ast::EnumType& et,
                                     const CallExpression&       call,
                                     hir::Builder&               b,
                                     ir::SourceLoc               l) {
    const std::vector<EnumMember> members = enum_members(et);
    const ir::Ref                 base_ty = lower_type(et);

    // num(): the member count (LRM 6.19.4), an int, independent of the value.
    if (name == "num") {
        return b.constant(module_.pool.put_int(lower_type(*call.type), members.size()), l);
    }
    // first()/last(): the first/last member value (LRM 6.19.5), constant.
    if (name == "first") {
        return b.constant(svint_to_ref(members.front().value, base_ty), l);
    }
    if (name == "last") {
        return b.constant(svint_to_ref(members.back().value, base_ty), l);
    }

    // name() (LRM 6.19.2): the source name of the matching member, or "" if
    // the value is not a member. Delegated to a runtime scan of a per-type
    // member table (a string result rules out a frontend select).
    if (name == "name") {
        // `.name()` yields "" for a non-member value (LRM 6.19.2), so no
        // format fallback — that is `%p`'s rule, not this method's.
        const EnumNameTable tbl = enum_name_table(et);
        return b.enum_name(lower_expr(*call.arguments()[0], b),
                           tbl.rows,
                           /*fmt_fallback=*/false,
                           call.arguments()[0]->type->isSigned(),
                           l);
    }

    // next(N)/prev(N) (LRM 6.19.5.3, 6.19.5.4): the Nth member after/before the
    // current one in declaration order, wrapping; N defaults to 1. A non-member
    // receiver yields the enum's default initial value (Table 6-7: X of a 4-state
    // base, 0 of a 2-state one). A constant N is lowered as a branchless select
    // chain over the member set -- an integer select, so any base width works --
    // and a run-time N as modular arithmetic on the receiver's position.
    if (name == "next" || name == "prev") {
        const int64_t num  = static_cast<int64_t>(members.size());
        const bool    next = name == "next";
        // Default (no member matched): X of the base type (2-state base cannot
        // hold X, so it degrades to 0 via svint_to_ref's must plane).
        const auto default_value = [&] {
            return b.constant(svint_to_ref(et.isFourState ? slang::SVInt::createFillX(et.bitWidth, et.isSigned)
                                                          : slang::SVInt(et.bitWidth, 0, et.isSigned),
                                           base_ty),
                              l);
        };
        const auto member_value = [&](size_t i) {
            return b.constant(svint_to_ref(members[i].value, base_ty), l);
        };

        std::optional<int64_t> step = 1;
        if (call.arguments().size() >= 2) {
            const slang::ConstantValue cv = fold_const(*call.arguments()[1], Fold::Runtime);
            step = cv.isInteger() ? std::optional<int64_t>(cv.integer().as<int64_t>().value_or(0)) : std::nullopt;
        }

        const ir::Index recv = lower_expr(*call.arguments()[0], b);
        if (step) {
            const int64_t delta = next ? *step : -*step;
            const auto    wrap  = [num](int64_t k) { return ((k % num) + num) % num; };

            ir::Index res = default_value();
            for (size_t i = members.size(); i-- > 0;) {
                const ir::Index memberc = member_value(i);
                const ir::Index targetc = member_value(static_cast<size_t>(wrap(static_cast<int64_t>(i) + delta)));
                const ir::Index eq      = b.binary(hir::Inst::Tag::CaseEq, recv, memberc, l);
                res                     = b.select(eq, targetc, res, l);
            }
            return res;
        }

        // A step known only at run time. N is an `int unsigned`, so it can exceed
        // the member count: reduce it modulo `num` first, which also keeps the
        // position arithmetic below from wrapping. `pos` is the receiver's index
        // in declaration order, or `num` when it matches no member.
        const ir::Ref   u64      = make_int_type(64, false);
        const auto      position = [&](int64_t k) { return b.constant(module_.pool.put_int(u64, static_cast<uint64_t>(k)), l); };
        const ir::Index count    = position(num);
        ir::Index       pos      = count;
        for (size_t i = 0; i < members.size(); ++i) {
            const ir::Index eq = b.binary(hir::Inst::Tag::CaseEq, recv, member_value(i), l);
            pos                = b.select(eq, position(static_cast<int64_t>(i)), pos, l);
        }
        const ir::Index n    = b.convert(lower_expr(*call.arguments()[1], b), u64, /*sign_extend=*/false, l);
        const ir::Index by   = b.binary(hir::Inst::Tag::UMod, n, count, l);
        // The Nth previous is the (num - N mod num)th next.
        const ir::Index move = next ? by : b.binary(hir::Inst::Tag::Sub, count, by, l);
        const ir::Index to   = b.binary(hir::Inst::Tag::UMod, b.binary(hir::Inst::Tag::Add, pos, move, l), count, l);
        ir::Index       res  = default_value();
        for (size_t j = members.size(); j-- > 0;) {
            res =
              b.select(b.binary(hir::Inst::Tag::Eq, to, position(static_cast<int64_t>(j)), l), member_value(j), res, l);
        }
        // `pos == num` is the receiver matching no member, whose answer is the default.
        return b.select(b.binary(hir::Inst::Tag::Ne, pos, count, l), res, default_value(), l);
    }

    // LRM 6.19.2-6.19.5 defines six enum methods -- first, last, next, prev,
    // name, num -- and all six are handled above. slang binds no other name on
    // an enum receiver, so this is an invariant, not a feature gap.
    internal_error("internal: unhandled enum method '" + std::string(name) + "'");
}

// Format a type as its LRM 20.6.1 $typename string.
//
// slang implements $typename in full (`TypenameFunction`, QueryFuncs.cpp) over its
// own `TypePrinter`, so Clotho asks for that string rather than deriving a second
// one. This used to be hand-rolled for the kinds Clotho lowers, with everything
// else failing loudly on the grounds that Clotho could not vouch for a name for a
// type it did not lower; that premise expired once classes, enums, structs, unions
// and the containers landed, and the formatter's output was byte-identical to
// slang's for every kind it did cover (including a resolved typedef and the `$`
// placeholder of an anonymous unpacked dimension).
//
// The options are pinned rather than defaulted because `TypePrinter` is also the
// diagnostics printer: `printAKA` appends "aka" glosses, and `FriendlyName` spells
// an anonymous type structurally where 20.6.1 wants the implementation-generated
// unique name -- and uniqueness is load-bearing here, since $typename strings are
// specified to compare equal only for equivalent types.
std::string Lowerer::format_typename(const slang::ast::Type& type) {
    slang::ast::TypePrinter printer;
    printer.options.printAKA = false;
    printer.options.anonymousTypeStyle = slang::ast::TypePrintingOptions::SystemName;
    printer.options.elideScopeNames = false;
    printer.options.skipScopedTypeNames = false;
    printer.options.typenameStyle       = true;
    printer.append(type);
    return printer.toString();
}

// Classify a $countbits control-bit argument (LRM 20.9): a constant 1-bit
// value naming which 4-state value that control tallies. Null for a control
// that is not constant, whose class is picked at run time by lower_bit_query.
std::optional<uint32_t> Lowerer::count_control_class(const Expression& ctrl) {
    const slang::ConstantValue cv = fold_const(ctrl, Fold::Runtime);
    if (!cv.isInteger()) {
        return std::nullopt;
    }
    const slang::logic_t bit = cv.integer()[0];
    if (bit.value == slang::logic_t::X_VALUE) {
        return ir::CountX;
    }
    if (bit.value == slang::logic_t::Z_VALUE) {
        return ir::CountZ;
    }
    return bit.value != 0 ? ir::CountOne : ir::CountZero;
}

// The array query functions (LRM 20.7). A call slang folds is a constant. Otherwise the
// dimension number is only known at run time, or slang has no value for the operand. An
// answer the operand's type decides is slang's (Type::getArrayQuery); the rest reads the
// state of a variable-sized first dimension.
ir::Index Lowerer::lower_array_query(const CallExpression& call,
                                     hir::Builder&         b,
                                     const ir::SourceLoc   l) {
    // The dimension number is a value, so a call in it runs.
    const Fold fold =
      call.arguments().size() > 1 && has_user_call(*call.arguments()[1]) ? Fold::Runtime : Fold::Required;
    const slang::ConstantValue cv        = fold_const(call, fold);
    const ir::Ref              result_ty = lower_type(*call.type);
    if (cv.isInteger()) {
        return b.constant(svint_to_ref(cv.integer(), result_ty), l);
    }

    const Expression& arr      = *call.arguments()[0];
    const auto        constant = [&](const slang::SVInt& v) {
        const slang::ConstantValue typed =
          slang::ConstantValue(v).convertToInt(call.type->getBitWidth(), call.type->isSigned(), true);
        return b.constant(svint_to_ref(typed.integer(), result_ty), l);
    };
    using Name       = slang::parsing::KnownSystemName;
    const Name query = call.getKnownSystemName();

    // Dimension 1 when its size can change, from its state now: the $right, $high and
    // $size of a string, queue, dynamic array or associative array, and the $low of the
    // last.
    const auto state = [&]() -> ir::Index {
        if (is_assoc(arr) && query != Name::Size) {
            // The lowest or highest allocated index, 'x if there is none.
            const slang::ast::Type& key  = *arr.type->getAssociativeIndexType();
            const ir::Place         a_lv = lower_lvalue(arr, b, Access::Read);
            const TempCell          temp = make_temp_cell(lower_type(key), "arrq_key");
            using Step                   = hir::Builder::AssocStep;
            const ir::Index found =
              b.convert(b.assoc_traverse(
                          a_lv, temp.lv(b, l), query == Name::Low ? Step::First : Step::Last, lower_type(*arr.type), l),
                        make_int_type(1, false),
                        false,
                        l);
            const ir::Index index = b.convert(b.load(temp.lv(b, l), l), result_ty, key.isSigned(), l);
            return b.select(found, index, constant(slang::SVInt::createFillX(32, true)), l);
        }
        // A string is one dynamic dimension of its characters (LRM 6.16, 20.7).
        const ir::Index elements = arr.type->isString() ? b.unary(hir::Inst::Tag::StrLen, lower_expr(arr, b), l)
                                                        : b.container_size(lower_lvalue(arr, b, Access::Read), l);
        const ir::Index size     = b.convert(elements, result_ty, call.type->isSigned(), l);
        // $right and $high of an empty one are -1.
        return query == Name::Size ? size : b.binary(hir::Inst::Tag::Sub, size, constant(slang::SVInt(32, 1, true)), l);
    };

    const std::optional<int32_t> fixed_number =
      call.arguments().size() < 2 ? 1 : try_const_int(*call.arguments()[1], Fold::Runtime);
    if (fixed_number) {
        const std::optional<slang::SVInt> known = slang::ast::getArrayQuery(*arr.type, query, *fixed_number);
        return known ? constant(*known) : state();
    }

    // Compared in at least 32 bits, as a signed number, so that neither the width nor
    // the sign of the expression can turn one dimension number into another. An x or z
    // bit matches none.
    const Expression& dim = *call.arguments()[1];
    const ir::Index   v   = as_signed_number(lower_expr(dim, b), *dim.type, b, l);
    const ir::Ref     nty = make_int_type(std::max(32u, b.type_of(v).width), b.type_of(v).four_state);
    const ir::Index   n   = b.convert(v, nty, true, l);

    ir::Index result = constant(slang::SVInt::createFillX(32, true));
    for (int32_t k = 1; const slang::ast::Type* t = arr.type->getDimension(k); ++k) {
        const ir::Index selected = b.binary(hir::Inst::Tag::CaseEq, n, b.constant(module_.pool.put_int(nty, k), l), l);
        if (const std::optional<slang::SVInt> known = slang::ast::getArrayQuery(*arr.type, query, k)) {
            if (t->hasNonIntegralIndex()) {
                b.report_if(selected, ir::ReportKind::QueryDimForbidden, l);
            }
            result = b.select(selected, constant(*known), result, l);
        } else {
            // The array's state, read only if its dimension is the one selected: a
            // null handle on the way to it is otherwise no error.
            b.open_region();
            const ir::Index      current = state();
            const ir::ExtraSlice read    = b.close_region();
            b.open_region();
            const ir::ExtraSlice keep = b.close_region();
            result                    = b.select_lazy(selected, read, current, keep, result, l);
        }
    }
    return result;
}

// Whether lower_lvalue addresses an operand: a variable, a select, a member, or an aggregate call
// or conditional (which lower_lvalue stages in a temporary).
static bool is_addressable(const Expression& e) {
    switch (e.kind) {
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue:
        case ExpressionKind::ElementSelect:
        case ExpressionKind::RangeSelect:
        case ExpressionKind::MemberAccess:
            return true;
        case ExpressionKind::Call:
        case ExpressionKind::ConditionalOp: {
            const slang::ast::Type& ct = e.type->getCanonicalType();
            return ct.isUnpackedStruct() || ct.as_if<slang::ast::FixedSizeUnpackedArrayType>() != nullptr;
        }
        default:
            return false;
    }
}

// Whether a bit query counts its operand leaf by leaf (add_bit_count): every leaf is integral or a
// string, so the operand's stream (LRM 6.24.3, 20.9) is the concatenation of its leaves. An
// associative array or a class handle keeps the value path, as Clotho does not stream them yet
// (LRM 11.4.14.1).
static bool counts_by_leaves(const slang::ast::Type& t) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isIntegral() || ct.isString()) {
        return true;
    }
    if (ct.isAssociativeArray() || ct.isClass()) {
        return false;
    }
    if (ct.isUnpackedArray()) {
        return counts_by_leaves(*ct.getArrayElementType());
    }
    if (ct.isUnpackedStruct()) {
        return std::ranges::all_of(ct.as<slang::ast::UnpackedStructType>().fields,
                                   [](const slang::ast::FieldSymbol* f) { return counts_by_leaves(f->getType()); });
    }
    return false;
}

void Lowerer::add_string_bit_count(ir::Index           str,
                                   uint32_t            mask,
                                   const TempCell&     acc,
                                   hir::Builder&       b,
                                   const ir::SourceLoc l) {
    emit_stream_byte_loop(str, b, l, [&](ir::Index byte) {
        const ir::Index term = b.count_bits(byte, mask, l);
        b.assign(acc.lv(b, l), b.binary(hir::Inst::Tag::Add, b.load(acc.lv(b, l), l), term, l), l);
    });
}

void Lowerer::add_bit_count(ir::Place           lv,
                            ir::Ref             ty,
                            uint32_t            mask,
                            const TempCell&     acc,
                            hir::Builder&       b,
                            const ir::SourceLoc l) {
    using T = hir::Inst::Tag;
    if (value_cat(ty) == ValueCat::string) {
        add_string_bit_count(b.load(lv, l), mask, acc, b, l);
        return;
    }
    const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
    if (t.kind == ir::Type::Kind::UnpackedArray || t.kind == ir::Type::Kind::Queue ||
        t.kind == ir::Type::Kind::DynArray) {
        emit_elem_loop(lv, ty, b, l, [&](ir::Place elem) { add_bit_count(elem, t.element, mask, acc, b, l); });
        return;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        const auto fields = module_.pool.struct_fields(t.fields_id);
        for (uint32_t i = 0; i < fields.size(); ++i) {
            add_bit_count(b.member_select(lv, i, ty, l), fields[i].type, mask, acc, b, l);
        }
        return;
    }
    const ir::Index term = b.count_bits(b.load(lv, l), mask, l);
    b.assign(acc.lv(b, l), b.binary(T::Add, b.load(acc.lv(b, l), l), term, l), l);
}

// Runtime lowering for the utility bit-query functions (LRM 20.9; $bits of an
// operand whose size is only known at run time, 20.6.2) when the operand is not
// constant. A constant operand folds in slang and never reaches here.
ir::Index Lowerer::lower_bit_query(std::string_view      name,
                                   const CallExpression& call,
                                   hir::Builder&         b,
                                   const ir::SourceLoc   l) {
    const auto    args = call.arguments();
    const ir::Ref i32  = make_int_type(32, false);

    // $bits: a dynamic string's bit count is 8 per current character (LRM 6.16,
    // 20.6.2); every other operand goes through bits_of_expr.
    if (name == "$bits") {
        if (args.size() != 1) {
            internal_error("internal: $bits takes one argument");
        }
        if (!is_string_expr(*args[0])) {
            return b.convert(bits_of_expr(*args[0], b, l), lower_type(*call.type), call.type->isSigned(), l);
        }
        const ir::Index len   = b.unary(hir::Inst::Tag::StrLen, lower_expr(*args[0], b), l);
        const ir::Index eight = b.constant(module_.pool.put_int(i32, 8), l);
        return b.convert(
          b.binary(hir::Inst::Tag::Mul, len, eight, l), lower_type(*call.type), call.type->isSigned(), l);
    }

    // The 20.9 counting family. The first argument is the counted value;
    // $countbits additionally carries control-bit arguments naming which 4-state
    // values to tally.
    //
    // A string is counted as its value. An aggregate that is addressable (is_addressable) is
    // counted leaf by leaf, and any other operand as its value. Every count below reads the
    // operand once, here.
    const Expression& arg       = *args[0];
    const bool        string_op = !arg.type->isIntegral() && is_string_expr(arg);
    const bool by_leaves = string_op || (!arg.type->isIntegral() && is_addressable(arg) && counts_by_leaves(*arg.type));
    const ir::Index                val = by_leaves && !string_op ? ir::Index{} : lower_expr(arg, b);
    const std::optional<ir::Place> agg =
      by_leaves && !string_op ? std::optional(lower_lvalue(unwrap_conversion(arg), b, Access::Read)) : std::nullopt;
    const auto count = [&](uint32_t mask) -> ir::Index {
        if (!by_leaves) {
            return b.count_bits(val, mask, l);
        }
        const TempCell acc = make_temp_cell(i32, "count_bits");
        b.assign(acc.lv(b, l), int_const(0, 32, b, l), l);
        if (string_op) {
            add_string_bit_count(val, mask, acc, b, l);
        } else {
            add_bit_count(*agg, lower_type(*args[0]->type), mask, acc, b, l);
        }
        return b.load(acc.lv(b, l), l);
    };

    // $onehot / $onehot0 / $isunknown carry their qualifier in the tag, or are the count compared
    // with 1, 1 or 0 (LRM 20.9).
    if (name == "$onehot") {
        const ir::Index r = by_leaves ? b.binary(hir::Inst::Tag::Eq, count(ir::CountOne), int_const(1, 32, b, l), l)
                                      : b.unary(hir::Inst::Tag::OneHot, val, l);
        return b.convert(r, lower_type(*call.type), call.type->isSigned(), l);
    }
    if (name == "$onehot0") {
        const ir::Index r = by_leaves ? b.binary(hir::Inst::Tag::ULe, count(ir::CountOne), int_const(1, 32, b, l), l)
                                      : b.unary(hir::Inst::Tag::OneHot0, val, l);
        return b.convert(r, lower_type(*call.type), call.type->isSigned(), l);
    }
    if (name == "$isunknown") {
        const ir::Index r = by_leaves
                              ? b.binary(hir::Inst::Tag::Ne, count(ir::CountX | ir::CountZ), int_const(0, 32, b, l), l)
                              : b.unary(hir::Inst::Tag::IsUnknown, val, l);
        return b.convert(r, lower_type(*call.type), call.type->isSigned(), l);
    }

    uint32_t               mask = ir::CountOne; // $countones counts definite-1 bits
    std::vector<ir::Index> dynamic;             // control bits known only at run time
    const ir::Ref          logic1 = make_int_type(1, true);
    if (name == "$countbits") {
        mask = 0;
        for (size_t k = 1; k < args.size(); ++k) {
            if (const std::optional<uint32_t> cls = count_control_class(*args[k])) {
                mask |= *cls;
            } else {
                // A control wider than one bit contributes its least significant
                // bit only (LRM 20.9); narrowing to a 4-state bit keeps its x / z.
                dynamic.push_back(b.convert(lower_expr(*args[k], b), logic1, false, l));
            }
        }
    }
    // The counted classes are a compile-time mask in the instruction, so a control
    // chosen at run time cannot widen it. Instead each class that no constant
    // control already names is counted on its own and kept when some run-time
    // control selects it. A class repeated across controls is counted once, as
    // LRM 20.9 requires ("treated exactly as if it had appeared once").
    std::optional<ir::Index> total;
    if (mask != 0 || dynamic.empty()) {
        total = count(mask);
    }
    // Used only to drop a class no run-time control selected.
    const ir::Index zero = dynamic.empty() ? ir::Index{} : b.constant(module_.pool.put_int(i32, 0), l);
    const struct {
        uint32_t cls;
        uint64_t bit; // the control value that names the class
        bool     x;
        bool     z;
    } classes[] = { { ir::CountZero, 0, false, false },
                    { ir::CountOne, 1, false, false },
                    { ir::CountX, 0, true, false },
                    { ir::CountZ, 0, false, true } };
    for (const auto& c : classes) {
        if (dynamic.empty() || (mask & c.cls) != 0) {
            continue;
        }
        const slang::SVInt     named = c.x ? slang::SVInt::createFillX(1, false)
                                         : c.z ? slang::SVInt::createFillZ(1, false) : slang::SVInt(1, c.bit, false);
        const ir::Index        want  = b.constant(svint_to_ref(named, logic1), l);
        std::optional<ir::Index> selected;
        for (const ir::Index ctrl : dynamic) {
            const ir::Index is = b.binary(hir::Inst::Tag::CaseEq, ctrl, want, l);
            selected           = selected ? b.binary(hir::Inst::Tag::Lor, *selected, is, l) : is;
        }
        const ir::Index term = b.select(*selected, count(c.cls), zero, l);
        total                = total ? b.binary(hir::Inst::Tag::Add, *total, term, l) : term;
    }
    return b.convert(*total, lower_type(*call.type), call.type->isSigned(), l);
}

// Whether streaming a value of this type reaches a class handle (LRM 11.4.14.1): it is
// one, or an unpacked struct, union or array of any kind with one among its members or
// elements, at any depth.
static bool holds_class_handle(const slang::ast::Type& t) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isClass()) {
        return true;
    }
    if (ct.isUnpackedArray()) {
        return holds_class_handle(*ct.getArrayElementType());
    }
    const auto any_field = [](std::span<const slang::ast::FieldSymbol* const> fields) {
        return std::ranges::any_of(fields,
                                   [](const slang::ast::FieldSymbol* f) { return holds_class_handle(f->getType()); });
    };
    if (ct.isUnpackedStruct()) {
        return any_field(ct.as<slang::ast::UnpackedStructType>().fields);
    }
    if (ct.isUnpackedUnion()) {
        return any_field(ct.as<slang::ast::UnpackedUnionType>().fields);
    }
    return false;
}

// `$bits(expression)` of an operand slang could not fold (LRM 20.6.2): the number
// of bits the expression holds as a bit stream (6.24.3), as an unsigned 64-bit
// value. A fixed-size type has the width of the type, and that is all it takes: the
// LRM has the value "determined without actual evaluation of the expression it
// encloses", which is why a hierarchical reference slang will not fold reads
// nothing here. An operand of dynamic size is read for the size it has right now,
// and a dynamically sized one that is currently empty is 0.
//
// The place to read is the operand's own storage when it names one, and otherwise
// a temporary the expression is built into by the ordinary whole-value store (a
// concatenation, a conditional, a slice).
//
// An operand that is, or holds, a class handle is refused before its type's size is
// taken: the bits are those of the objects the handles refer to (11.4.14.1), which no type
// fixes. slang does not fold such an operand either (patches/slang-bits-class-handle.patch),
// so every one arrives here.
//
// The data-type form `$bits(B)` is no operand: it folds in slang to the size of the class's
// properties and stays (LRM_NOTES 59).
ir::Index Lowerer::bits_of_expr(const Expression& e, hir::Builder& b, ir::SourceLoc l) {
    const slang::ast::Type& t = *e.type;
    if (holds_class_handle(t)) {
        // TODO: measuring the objects handles refer to (11.4.14.1: the members of the
        // object, base classes first, a null handle streaming nothing) needs the walk of
        // an object, which streaming a class handle needs too.
        unsupported("$bits of a class handle, or of a value holding one, is not supported: it counts the bits of the "
                    "objects the handles refer to (LRM 11.4.14.1), which Clotho does not measure");
    }
    if (t.isFixedSize()) {
        return b.constant(module_.pool.put_int(make_int_type(64, false), t.getBitstreamWidth()), l);
    }
    const slang::ast::Type& ct   = t.getCanonicalType();
    const Expression&       bare = unwrap_conversion(e);
    if (is_struct_lvalue_shape(bare)) {
        return bitstream_width(lower_lvalue(bare, b, Access::Read), t, b, l);
    }
    // slang rejects a dynamically sized call that is itself the operand
    // (patches/slang-bits-dynamic-call.patch), so a call found here is under a cast. One
    // that is not a constant is refused. A `string'` cast does not get here
    // (lower_bit_query) and runs its call, against 20.6.2 (#640).
    if (bare.kind == ExpressionKind::Call) {
        if (bare.type->isFixedSize()) {
            unsupported("$bits of a call converted to a dynamically sized type is not supported");
        }
        illegal("$bits of a call that returns a dynamically sized type is an error (LRM 20.6.2)");
    }
    const ir::Ref   ty  = lower_type(t);
    const ir::Place tmp = make_arg_temp(ty, b, l);
    if (ct.isUnpackedArray() && !ct.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
        emit_container_store(tmp, ty, e, b, l);
    } else {
        emit_struct_store(tmp, ty, e, b, l);
    }

    return bitstream_width(tmp, t, b, l);
}

// The bit stream length of the value stored at `lv`, of type `t` (LRM 6.24.3,
// 11.4.14.1), as an unsigned 64-bit value. The pieces of a type that have a fixed
// size are added as constants; what has none is read from the storage, down to
// the elements and members that are themselves dynamic:
//
//   string                    8 per character
//   queue, dynamic array      the element count times the element size, a sum
//                             over the elements when those have no fixed size
//   associative array         the same over the entries, walked by key (7.9.4)
//   unpacked struct           the sum over the members, in declaration order
//   fixed-size array          the same over its elements, when they are dynamic
//
// A class handle is not measured: bits_of_expr refuses it before it gets here.
ir::Index Lowerer::bitstream_width(ir::Place lv, const slang::ast::Type& t, hir::Builder& b, ir::SourceLoc l) {
    using T             = hir::Inst::Tag;
    using Step          = hir::Builder::AssocStep;
    const ir::Ref u64  = make_int_type(64, false);
    const ir::Ref i32  = make_int_type(32, false);
    const ir::Ref bit1 = make_int_type(1, false);
    const auto    count = [&](uint64_t n) { return b.constant(module_.pool.put_int(u64, n), l); };
    const auto    wide  = [&](ir::Index v) { return b.convert(v, u64, /*sign_extend=*/false, l); };
    if (t.isFixedSize()) {
        return count(t.getBitstreamWidth());
    }
    // A running total in a cell, for what loops and branches add into.
    const auto add_into = [&](const TempCell& acc, ir::Index w) {
        const ir::Place slot = acc.lv(b, l);
        const ir::Index cur  = b.load(acc.lv(b, l), l);
        b.assign(slot, b.binary(T::Add, cur, w, l), l);
    };
    const auto zeroed = [&](const TempCell& acc) {
        const ir::Place slot = acc.lv(b, l);
        b.assign(slot, count(0), l);
    };

    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isString()) {
        return b.binary(T::Mul, wide(b.unary(T::StrLen, b.load(lv, l), l)), count(8), l);
    }
    if (ct.isUnpackedStruct()) {
        const ir::Ref            sty = lower_type(t);
        uint64_t                 fixed = 0;
        std::optional<ir::Index> dynamic;
        for (const slang::ast::FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            const slang::ast::Type& ft = f->getType();
            if (ft.isFixedSize()) {
                fixed += ft.getBitstreamWidth();
                continue;
            }
            const ir::Index w = bitstream_width(b.member_select(lv, f->fieldIndex, sty, l), ft, b, l);
            dynamic           = dynamic ? b.binary(T::Add, *dynamic, w, l) : w;
        }
        return dynamic ? b.binary(T::Add, *dynamic, count(fixed), l) : count(fixed);
    }
    if (!ct.isUnpackedArray()) {
        internal_error("internal: $bits of a dynamically sized type that is not a string, struct or array");
    }

    const slang::ast::Type& et  = *ct.getArrayElementType();
    const ir::Ref           aty = lower_type(t);
    const ir::Type          at  = std::get<ir::Type>(module_.pool.get(aty));
    if (at.kind == ir::Type::Kind::Assoc) {
        const ir::Index entries = wide(b.container_size(lv, l));
        if (et.isFixedSize()) {
            return b.binary(T::Mul, entries, count(et.getBitstreamWidth()), l);
        }
        // Entries whose elements are dynamic are summed over a first / next key
        // walk, the shape `foreach` over an associative array lowers to.
        const ir::Ref  kr  = at.right != 0 ? make_int_type(64, false) : static_cast<ir::Ref>(at.fields_id);
        const TempCell acc = make_temp_cell(u64, "bits_acc");
        const TempCell key = make_temp_cell(kr, "bits_key");
        const TempCell ok  = make_temp_cell(bit1, "bits_ok");
        zeroed(acc);
        const ir::Place ok_lv    = ok.lv(b, l);
        const ir::Index ok_first = b.convert(b.assoc_traverse(lv, key.lv(b, l), Step::First, aty, l), bit1, false, l);
        b.assign(ok_lv, ok_first, l);

        b.open_region();
        const ir::Index      pred = b.load(ok.lv(b, l), l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        add_into(acc, bitstream_width(b.assoc_select(lv, read(key.lv(b, l), kr, b, l), aty, l), et, b, l));
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::Place ok_step = ok.lv(b, l);
        const ir::Index ok_next = b.convert(b.assoc_traverse(lv, key.lv(b, l), Step::Next, aty, l), bit1, false, l);
        b.assign(ok_step, ok_next, l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body, step, /*bottom_test=*/false, l);
        return b.load(acc.lv(b, l), l);
    }

    // An index-addressed container: a queue, a dynamic array, or a fixed-size
    // array of elements with no fixed size.
    ir::Index count32;
    if (at.kind == ir::Type::Kind::Queue || at.kind == ir::Type::Kind::DynArray) {
        count32 = b.container_size(lv, l);
    } else {
        const uint32_t n = (at.left >= at.right ? at.left - at.right : at.right - at.left) + 1;
        count32          = b.constant(module_.pool.put_int(i32, n), l);
    }
    if (et.isFixedSize()) {
        return b.binary(T::Mul, wide(count32), count(et.getBitstreamWidth()), l);
    }
    const TempCell acc   = make_temp_cell(u64, "bits_acc");
    const TempCell idx   = make_temp_cell(i32, "bits_idx");
    const TempCell bound = make_temp_cell(i32, "bits_n");
    zeroed(acc);
    const ir::Place bound_lv = bound.lv(b, l);
    b.assign(bound_lv, b.convert(count32, i32, true, l), l);
    const ir::Place idx_lv = idx.lv(b, l);
    b.assign(idx_lv, b.constant(module_.pool.put_int(i32, 0), l), l);

    b.open_region();
    const ir::Index      cur  = b.load(idx.lv(b, l), l);
    const ir::Index      lim  = b.load(bound.lv(b, l), l);
    const ir::Index      pred = b.binary(T::SLt, cur, lim, l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    // A fixed-size array is addressed by its declared index, which runs up or down
    // from its left bound; a queue and a dynamic array are 0-based.
    ir::Index at_index = b.load(idx.lv(b, l), l);
    if (at.kind == ir::Type::Kind::UnpackedArray) {
        const ir::Index left = b.constant(module_.pool.put_int(i32, at.left), l);
        at_index             = b.binary(at.left <= at.right ? T::Add : T::Sub, left, at_index, l);
    }
    add_into(acc, bitstream_width(b.elem_select(lv, at_index, aty, l), et, b, l));
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Place idx_slot = idx.lv(b, l);
    const ir::Index sc       = b.load(idx.lv(b, l), l);
    const ir::Index one      = b.constant(module_.pool.put_int(i32, 1), l);
    b.assign(idx_slot, b.binary(T::Add, sc, one, l), l);
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, pred, body, step, /*bottom_test=*/false, l);
    return b.load(acc.lv(b, l), l);
}

// A failed $cast called as a task is a run-time error (LRM 6.24.2), reported
// and terminated through the same severity + finish pair `$fatal` uses. The
// function form never reports: it answers 0.
void Lowerer::emit_cast_fatal(const CallExpression& call, hir::Builder& b, ir::SourceLoc l) {
    const std::string banner = banner_at(call.sourceRange.start());
    emit_report(b,
                static_cast<uint32_t>(ir::Severity::Fatal),
                banner_at(call.sourceRange.start()),
               "$cast: the source is not assignment compatible with the destination",
               {},
               l);
    b.finish(banner + "$cast", 1, l);
}

// The same report, taken only when the run-time test said the cast failed.
void Lowerer::emit_cast_fatal_unless(ir::Index valid, const CallExpression& call, hir::Builder& b, ir::SourceLoc l) {
    const ir::Index failed = b.unary(hir::Inst::Tag::Lnot, valid, l);
    b.open_region();
    emit_cast_fatal(call, b, l);
    const ir::ExtraSlice then_region = b.close_region();
    b.open_region();
    const ir::ExtraSlice else_region = b.close_region();
    b.cond(failed, then_region, else_region, l, /*unlikely=*/true);
}

// $cast(dest, source) (LRM 6.24.2 / 8.16): a dynamic, run-time-checked cast.
// Assigns and answers 1 on success; on failure the destination keeps its value
// and the function form answers 0 while the task form (`task_form`) reports a
// run-time error.
//
// The destination's type picks the test. A numeric destination always succeeds.
// An enum destination succeeds only for a legal member value. A class
// destination is the dynamic down-cast, whose three success cases LRM 8.16
// spells out; two of them are decided here, at compile time.
ir::Index Lowerer::lower_cast(const CallExpression& call, hir::Builder& b, bool task_form) {
    const ir::SourceLoc l = loc(call);
    if (call.arguments().size() != 2) {
        internal_error("internal: $cast expects exactly two arguments");
    }
    const Expression&       dest_expr = unwrap_lvalue_elem(*call.arguments()[0]);
    const Expression&       src_expr  = *call.arguments()[1];
    const slang::ast::Type& dt        = dest_expr.type->getCanonicalType();
    const slang::ast::Type& st        = src_expr.type->getCanonicalType();
    if (dt.isCHandle()) {
        // TODO: $cast to a chandle (LRM 6.14). A chandle carries no type
        // identity at all -- it is an opaque pointer from foreign code -- so
        // there is nothing to check it against.
        unsupported("$cast of a chandle is not supported");
    }
    const ir::Ref   int_ty  = lower_type(*call.type);
    const ir::Index int1    = b.constant(svint_to_ref(slang::SVInt(32, 1, true), int_ty), l);
    const ir::Index int0    = b.constant(svint_to_ref(slang::SVInt(32, 0, true), int_ty), l);
    const ir::Ref   dest_ty = lower_type(*dest_expr.type);
    // bind_place refuses a slice, whose indices bind_target would leave to its write.
    const AssignTarget dst = is_unpacked_array(dest_expr) ? bind_place(dest_expr, b) : bind_target(dest_expr, b);
    // An invalid cast leaves the destination unchanged (LRM 6.24.2, 8.16): it is not
    // assigned, so an absent entry of an associative array is not allocated.
    const auto store_if = [&](ir::Index valid, ir::Index value) {
        b.open_region();
        write_target(dst, value, b, l);
        const ir::ExtraSlice then_r = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_r = b.close_region();
        b.cond(valid, then_r, else_r, l);
    };
    // True for an interface class type (LRM 8.26). `isClass()` holds for one too,
    // so every place that reasons about class identity has to distinguish them.
    const auto is_iface_class = [](const slang::ast::Type& t) {
        const slang::ast::Type& c = t.getCanonicalType();
        return c.isClass() && c.as<slang::ast::ClassType>().isInterface;
    };
    if (dt.isClass()) {
        // The source is evaluated whatever the verdict: it is an expression and
        // may have side effects.
        const ir::Index src = lower_expr(src_expr, b);
        // Case 1 (the destination is the source's own class or an ancestor of
        // it) and case 3 (the source is the literal `null`) are static: the cast
        // cannot fail, so it is a plain assignment. isAssignmentCompatible
        // answers both -- slang types the null literal as `null`, which is
        // assignment compatible with every class handle.
        if (dt.isAssignmentCompatible(st)) {
            write_target(dst, coerce(src, st, dest_ty, b, l), b, l);
            return int1;
        }
        // Which run-time test applies depends on the DESTINATION: an interface
        // class asks whether the object's class implements it (LRM 8.26.5), any
        // other class asks the ancestor display (LRM 8.16).
        const bool dest_iface = is_iface_class(dt);
        const bool src_iface  = is_iface_class(st);
        // Neither direction relates the two types, so no object can satisfy the
        // cast: it always fails, and slang has already warned (DynamicCastConst).
        // Single inheritance is what makes this conclusive -- with two bases a
        // common descendant could satisfy both.
        //
        // An interface class on either side breaks exactly that: a class the
        // destination descends from can still implement the source interface, and
        // two unrelated interfaces can share an implementer -- which is LRM
        // 8.26.5's own `$cast(get_ref, put_ref)` example. So the fold is
        // restricted to a pair of ordinary classes, and everything else takes the
        // run-time test (docs/design/classes.md).
        if (!st.isClass() || (!dest_iface && !src_iface && !st.isAssignmentCompatible(dt))) {
            if (task_form) {
                emit_cast_fatal(call, b, l);
            }
            return int0;
        }
        // Case 2: only the object's own class decides.
        const ir::Index valid =
          dest_iface ? b.class_implements(src, dest_ty, l) : b.class_is_a(src, dest_ty, l);
        store_if(valid, src);
        if (task_form) {
            emit_cast_fatal_unless(valid, call, b, l);
        }
        return b.select(valid, int1, int0, l);
    }
    // A cast between types that are not cast compatible (LRM 6.22.4), or for
    // aggregates not assignment compatible, is invalid and fails (6.24.2).
    const bool compatible =
      dt.isSingular() && st.isSingular() ? dt.isCastCompatible(st) : dt.isAssignmentCompatible(st);
    if (!compatible) {
        lower_expr(src_expr, b); // evaluated for its side effects
        if (task_form) {
            emit_cast_fatal(call, b, l);
        }
        return int0;
    }
    const ir::Index conv = lower_converted(src_expr, *dest_expr.type, src_expr.type->isSigned(), b, l);
    const ir::Ref   bit1 = make_int_type(1, false);
    // The task form reports a failure; the function form answers 0.
    const auto assign_if_valid = [&](ir::Index valid) {
        store_if(valid, conv);
        if (task_form) {
            emit_cast_fatal_unless(valid, call, b, l);
        }
        return b.select(valid, int1, int0, l);
    };
    if (const auto* et = dt.as_if<slang::ast::EnumType>()) {
        // Enum destination (LRM 6.19.3): succeed only if the value is a legal
        // member. valid = OR over members of (conv === member).
        ir::Index       valid = b.constant(module_.pool.put_int(bit1, 0), l);
        const ir::Index one   = b.constant(module_.pool.put_int(bit1, 1), l);
        for (const EnumMember& m : enum_members(*et)) {
            const ir::Index mc = b.constant(svint_to_ref(m.value, dest_ty), l);
            const ir::Index eq = b.binary(hir::Inst::Tag::CaseEq, conv, mc, l);
            valid              = b.select(eq, one, valid, l);
        }
        return assign_if_valid(valid);
    }
    if (packed_has_tagged_union(dt)) {
        // NOTE: a bit pattern is a packed tagged union only if its tag names a member
        // (docs/LRM_NOTES.md, note 76), so a source that does not is not assignment
        // compatible with the destination (LRM 6.24.2) and the cast fails.
        return assign_if_valid(packed_tags_valid(conv, dt, b, l));
    }
    // Numeric destination: a value cast always succeeds (LRM 6.24.2).
    write_target(dst, conv, b, l);
    return int1;
}

// Whether the packed type `ct` is or contains a packed tagged union (through packed
// struct fields, packed union members and packed array elements).
bool Lowerer::packed_has_tagged_union(const slang::ast::Type& ct) {
    const slang::ast::Type& t = ct.getCanonicalType();
    if (t.isTaggedUnion()) {
        return t.isPackedUnion();
    }
    if (const auto* ps = t.as_if<slang::ast::PackedStructType>()) {
        return std::ranges::any_of(ps->membersOfType<FieldSymbol>(),
                                   [&](const FieldSymbol& f) { return packed_has_tagged_union(f.getType()); });
    }
    if (const auto* pu = t.as_if<slang::ast::PackedUnionType>()) {
        return std::ranges::any_of(pu->membersOfType<FieldSymbol>(),
                                   [&](const FieldSymbol& f) { return packed_has_tagged_union(f.getType()); });
    }
    if (const auto* pa = t.as_if<slang::ast::PackedArrayType>()) {
        return packed_has_tagged_union(pa->elementType);
    }
    return false;
}

// 1-bit predicate: every packed tagged union inside the flat value `v` of type `ct` has a tag
// that names a member, and so does each union nested in the member that tag selects. A
// member the tag does not select holds no value, so what its bits say is not checked. An x
// or z tag bit names no member.
ir::Index Lowerer::packed_tags_valid(ir::Index v, const slang::ast::Type& ct, hir::Builder& b, ir::SourceLoc l) {
    using T                     = hir::Inst::Tag;
    const slang::ast::Type& t  = ct.getCanonicalType();
    const ir::Index         yes = true_const(b, l);
    if (!packed_has_tagged_union(t)) {
        return yes;
    }
    const ir::Ref   vty = lower_type(t);
    const auto      lay = module_.pool.layout(vty);
    const bool      four = lay.domain == ir::Domain::Four;
    // The bits of a sub-value at `lsb`, as a flat value of type `st`.
    const auto sub = [&](uint32_t lsb, const slang::ast::Type& st) {
        const ir::Index sh = b.constant(module_.pool.put_int(make_int_type(32, false), lsb), l);
        return b.convert(b.binary(T::Srl, v, sh, l), lower_type(st), st.isSigned(), l);
    };
    if (t.isTaggedUnion()) {
        const uint32_t tag_bits = union_tag_bits(t);
        const auto&    pu       = t.as<slang::ast::PackedUnionType>();
        ir::Index      tagv{};
        const ir::Ref  tt       = make_int_type(tag_bits == 0 ? 1 : tag_bits, four);
        if (tag_bits != 0) {
            const ir::Index sh = b.constant(module_.pool.put_int(make_int_type(32, false), lay.width - tag_bits), l);
            tagv               = b.convert(b.binary(T::Srl, v, sh, l), tt, false, l);
        }
        ir::Index in_range = b.constant(module_.pool.put_int(make_int_type(1, false), 0), l);
        ir::Index nested   = yes;
        for (const FieldSymbol& f : pu.membersOfType<FieldSymbol>()) {
            ir::Index is_member = yes;
            if (tag_bits != 0) {
                const ir::Index idx = b.constant(module_.pool.put_int(tt, f.fieldIndex), l);
                is_member           = b.binary(T::CaseEq, tagv, idx, l);
            }
            in_range = b.binary(T::Lor, in_range, is_member, l);
            if (packed_has_tagged_union(f.getType())) {
                const ir::Index inner = packed_tags_valid(sub(0, f.getType()), f.getType(), b, l);
                nested = b.binary(T::Land, nested, b.binary(T::Lor, b.unary(T::Lnot, is_member, l), inner, l), l);
            }
        }

        return b.binary(T::Land, in_range, nested, l);
    }
    ir::Index acc = yes;
    if (const auto* ps = t.as_if<slang::ast::PackedStructType>()) {
        for (const FieldSymbol& f : ps->membersOfType<FieldSymbol>()) {
            if (packed_has_tagged_union(f.getType())) {
                acc = b.binary(T::Land, acc, packed_tags_valid(sub(static_cast<uint32_t>(f.bitOffset), f.getType()), f.getType(), b, l), l);
            }
        }
    } else if (const auto* pu = t.as_if<slang::ast::PackedUnionType>()) {
        for (const FieldSymbol& f : pu->membersOfType<FieldSymbol>()) {
            if (packed_has_tagged_union(f.getType())) {
                acc = b.binary(T::Land, acc, packed_tags_valid(sub(0, f.getType()), f.getType(), b, l), l);
            }
        }
    } else {
        const auto&    pa = t.as<slang::ast::PackedArrayType>();
        const uint32_t ew = static_cast<uint32_t>(pa.elementType.getBitWidth());
        const uint32_t n  = static_cast<uint32_t>(pa.range.width());
        for (uint32_t k = 0; k < n; ++k) {
            acc = b.binary(T::Land, acc, packed_tags_valid(sub(k * ew, pa.elementType), pa.elementType, b, l), l);
        }
    }
    return acc;
}

// Lower a system function call used as an rvalue (e.g. `$time`). User function
// calls are not yet supported.
ir::Operand Lowerer::lower_sysfunc(const CallExpression& call, hir::Builder& b) {
    if (!call.isSystemCall()) {
        internal_error("internal: user function calls are not supported");
    }
    const std::string_view name = call.getSubroutineName();
    const ir::SourceLoc    l    = loc(call);

    // Sampled value functions (LRM 16.9.3). Dispatched ahead of everything
    // else because they are the one family that must NOT lower their operand
    // as an ordinary expression: each reads a shadow or a history ring.
    if (is_sampled_value_fn(name)) {
        return lower_sampled_value(name, call, b, l);
    }

    // Randomization (LRM 18). slang rewrites `obj.randomize()`,
    // `std::randomize(...)` and the per-property `rand_mode` / `constraint_mode`
    // into system calls, so all of them arrive here, receiver first.
    if (name == "randomize") {
        return lower_randomize_call(call, b, l);
    }
    if (name == "rand_mode") {
        return lower_rand_mode_call(call, b, l);
    }
    if (name == "constraint_mode") {
        // TODO: constraint_mode (LRM 18.9) — step 2, the solver.
        unsupported("constraint_mode is not supported");
    }

    // String built-in methods (s.len(), s.substr(i,j), ...) arrive as system
    // calls whose receiver is arguments()[0]; their names carry no '$'.
    if (!name.empty() && name[0] != '$' && !call.arguments().empty() && is_string_expr(*call.arguments()[0])) {
        return lower_string_method(name, call, b);
    }

    // `item.index` inside a `with` clause reaches here as a builtin method on
    // the iterator variable, whose type may itself be a container -- so it is
    // resolved ahead of the container dispatch below.
    if (!name.empty() && name[0] != '$' && !call.arguments().empty() && name == "index") {
        if (const std::optional<ir::Index> v = lower_iterator_index(call, b, l)) {
            return *v;
        }
    }

    // Dynamic-array (LRM 7.5), queue (7.10.2) and associative-array (7.9)
    // built-in methods, plus the 7.12 manipulation methods on any of them.
    if (const std::optional<ir::Operand> v = lower_container_method(call, b, l)) {
        return *v;
    }

    // Enum methods (LRM 6.19.2-6.19.5) arrive the same way, with an enum-typed
    // receiver as arguments()[0].
    if (!name.empty() && name[0] != '$' && !call.arguments().empty()) {
        const slang::ast::Type& rct = call.arguments()[0]->type->getCanonicalType();
        if (const auto* et = rct.as_if<slang::ast::EnumType>()) {
            return lower_enum_method(name, *et, call, b, l);
        }
    }

    // `e.triggered` (LRM 15.5.3): 1-bit "triggered this time step" property.
    if (const Expression* ev = triggered_event(call)) {
        return b.event_triggered(event_handle(*ev, b), l);
    }

    // `<sequence>.triggered` (see sequence_method): the same spelling on a
    // sequence instead of an event, and a different feature. Refused here by
    // name, because "unsupported system function 'triggered'" below would send
    // the reader looking for a missing built-in rather than a missing feature.
    // `.matched` cannot reach this point -- slang rejects it outside an
    // assertion expression -- but it is named the same way where it can.
    // TODO: sequence methods (concurrent-assertions.md 9.3).
    if (const std::string_view method = sequence_method(call); !method.empty()) {
        unsupported("`." + std::string(method) + "` on a named sequence is not supported");
    }

    // $time: 64-bit, scaled to the time unit of the scope whose code does the
    // read (LRM §20.3.1, narrowed by §3.14.2.3 for a subroutine body -- see
    // function_id, which sets time_mul_ from the DECLARING scope). $stime: the
    // same value truncated to the low 32 bits (LRM §20.3.2). The backend
    // divides the wheel tick by time_mul_ (1 when unitless) to scale the
    // finest-precision clock down to that unit; $stime resizes the result to
    // its 32-bit return type. Legal in a plain function too: the wheel is a
    // module global (clotho.wheel), not a body parameter, so a function reads
    // the clock exactly as a task does.
    if (name == "$time") {
        return b.sim_time(time_mul_, l);
    }
    if (name == "$stime") {
        return b.convert(b.sim_time(time_mul_, l), lower_type(*call.type), call.type->isSigned(), l);
    }

    // The seed operand of a $dist_* (an output arg, slang §hasOutputArgs) is
    // wrapped as Assignment{left = seed, right = EmptyArgument} — the same
    // placeholder shape slang uses for output ports. $random's seed is a
    // plain value arg. Reach the underlying seed lvalue in both cases.
    const auto seed_lvalue_expr = [](const Expression& a) -> const Expression& {
        const Expression& inner = a.kind == ExpressionKind::Assignment ? a.as<AssignmentExpression>().left() : a;
        return unwrap_conversion(inner);
    };

    // The seed is an inout of 32 bits, read before the call and assigned after it (LRM 13.5).
    const auto seed_in = [&](const Expression& seed) -> ir::Index {
        if (!seed.type->isIntegral()) {
            illegal("the seed of " + std::string(name) +
                    " is not integral: \"The seed argument shall be an integral "
                    "variable\" (LRM 20.14.1)");
        }
        const ir::Index value = lower_expr(seed, b);
        return coerce(value, *seed.type, make_int_type(32, b.type_of(value).four_state), b, l);
    };

    // A $dist_* / seeded-$random result is a packed {seed:32, draw:32} i64.
    // Store the updated seed back to `seed_lv` and yield the signed draw. Shared
    // by $random(seed) and every $dist_* (LRM §20.15).
    const auto seed_writeback = [&](const Expression& seed_lv, ir::Index packed) -> ir::Index {
        const AssignTarget target = bind_target(seed_lv, b);
        const ir::Index    seed   = b.binary(hir::Inst::Tag::Srl, packed, int_const(32, 32, b, l), l);
        const ir::Index    seed32 = b.convert(seed, make_int_type(32, false), true, l);
        write_target(target, b.convert(seed32, lower_type(*seed_lv.type), true, l), b, l);
        return b.convert(packed, make_int_type(32, false), true, l);
    };

    // $random (LRM §20.15.1): a 32-bit signed PRNG draw. The plain form
    // returns the next value of the simulator's global random stream; the
    // seeded form `$random(seed)` is rtl_dist_uniform(seed, INT32_MIN,
    // INT32_MAX), lowered through the shared DistCall path so its inout-seed
    // writeback matches $dist_*.
    if (name == "$random") {
        if (call.arguments().empty()) {
            return b.random(l);
        }
        const Expression&              seed     = seed_lvalue_expr(*call.arguments()[0]);
        const ir::Ref                  i32s     = make_int_type(32, false);
        const ir::Index                lo       = b.constant(module_.pool.put_int(i32s, 0x80000000ull), l);
        const ir::Index                hi       = b.constant(module_.pool.put_int(i32s, 0x7fffffffull), l);
        const std::array<ir::Index, 3> args{ seed_in(seed), lo, hi };
        return seed_writeback(seed, b.dist_call(ir::DistOp::Uniform, args, l));
    }

    // $dist_* (LRM §20.15.2): the IEEE reference distributions, each with an
    // inout `seed` first argument and 1-2 distribution parameters. The
    // rtl_dist_* algorithms are mandated verbatim, so the stream is
    // byte-identical to any conforming tool for a given seed.
    struct DistSpec {
        const char* nm;
        ir::DistOp  op;
        size_t      nparam;
    };
    static constexpr DistSpec kDists[] = {
        { "$dist_uniform", ir::DistOp::Uniform, 2 },         { "$dist_normal", ir::DistOp::Normal, 2 },
        { "$dist_exponential", ir::DistOp::Exponential, 1 }, { "$dist_poisson", ir::DistOp::Poisson, 1 },
        { "$dist_chi_square", ir::DistOp::ChiSquare, 1 },    { "$dist_t", ir::DistOp::StudentT, 1 },
        { "$dist_erlang", ir::DistOp::Erlang, 2 },
    };
    for (const DistSpec& d : kDists) {
        if (name != d.nm) {
            continue;
        }
        const auto argv = call.arguments();
        if (argv.size() != d.nparam + 1) {
            internal_error("internal: " + std::string(d.nm) + " requires a seed and " + std::to_string(d.nparam) +
                           " parameter(s)");
        }
        std::vector<ir::Index> args;
        args.reserve(argv.size());
        // The seed (arg 0) is read as a bare integer lvalue; the distribution
        // parameters keep any value conversion slang inserted.
        const Expression& seed = seed_lvalue_expr(*argv[0]);
        args.push_back(seed_in(seed));
        for (size_t k = 1; k < argv.size(); ++k) {
            args.push_back(lower_expr(*argv[k], b));
        }
        return seed_writeback(seed, b.dist_call(d.op, args, l));
    }

    // $urandom / $urandom_range (LRM §18.13). The RNG is per THREAD, not per
    // body: a function or task runs in its caller's thread, so a draw inside
    // one continues the calling process's stream. The backend threads that
    // state through the call ABI (declare_function's `rng` parameter).
    if (name == "$urandom") {
        if (call.arguments().empty()) {
            return b.urandom(l);
        }
        return b.urandom_seeded(lower_expr(*call.arguments()[0], b), l);
    }
    if (name == "$urandom_range") {
        const auto argv = call.arguments();
        if (argv.empty() || argv.size() > 2) {
            internal_error("internal: $urandom_range requires one or two arguments (maxval [, minval])");
        }
        const ir::Index maxv = lower_expr(*argv[0], b);
        const ir::Index minv =
          argv.size() == 2 ? lower_expr(*argv[1], b) : b.constant(module_.pool.put_int(make_int_type(32, false), 0), l);
        return b.urandom_range(maxv, minv, l);
    }

    // $signed / $unsigned (LRM §20.10): reinterpret the self-determined
    // argument with the opposite signedness, preserving its size and value
    // bits. slang gives `call.type` the argument's width with the new sign;
    // a same-width resize leaves the bits untouched but tags the result type
    // so downstream widening sign- vs zero-extends correctly.
    if (name == "$signed" || name == "$unsigned") {
        if (call.arguments().size() != 1) {
            internal_error("internal: $signed / $unsigned expects exactly one argument");
        }
        return b.convert(lower_expr(*call.arguments()[0], b), lower_type(*call.type), call.type->isSigned(), l);
    }

    // $clog2 (LRM §20.8.1): ceil(log2(arg)) with the argument treated as
    // unsigned and $clog2(0) == 0; the result is a 32-bit integer. slang's
    // constant evaluator implements clog2, so a constant argument (the
    // common `$clog2(PARAM)` / literal usage) folds to a pooled literal here.
    // An argument with an x or z bit folds to all x, as the run-time form below
    // gives (patches/slang-clog2-unknown.patch, docs/LRM_NOTES.md note 53).
    if (name == "$clog2") {
        if (call.arguments().size() != 1) {
            internal_error("internal: $clog2 expects exactly one argument");
        }
        const slang::ConstantValue cv = fold_const(call, Fold::Runtime);
        if (cv.isInteger()) {
            return b.constant(svint_to_ref(cv.integer(), lower_type(*call.type)), l);
        }
        // A non-constant argument lowers to a runtime count-leading-zeros
        // (Clog2). The argument is self-determined and treated as unsigned
        // (LRM §20.8.1); its own width bounds the result.
        return b.unary(hir::Inst::Tag::Clog2, lower_expr(*call.arguments()[0], b), l);
    }

    // Utility query / bit-counting system functions (LRM 20.6, 20.9). Each
    // is a compile-time constant for a fixed-size operand: slang's constant
    // evaluator folds $bits / $countones / $countbits / $onehot / $onehot0 /
    // $isunknown to a literal (e.g. $bits queries the operand's type, never
    // its value), so the common constant-arg usage costs nothing at
    // runtime. Only a non-constant (runtime signal / dynamic string)
    // argument reaches the IR lowering.
    if (name == "$bits" || name == "$countones" || name == "$countbits" || name == "$onehot" ||
        name == "$onehot0" || name == "$isunknown") {
        // $bits is "determined without actual evaluation of the expression it
        // encloses" (LRM 20.6.2), so a call inside it never runs and still folds.
        // The others read the operand's value, and a call in it has to run.
        //
        // NOTE: `$bits(class_type)` folds here too, to slang's size: the bits of the class's
        // properties, base class first (32 for `class B; int a;`, 96 for `class D extends B;
        // int b, c;`). LRM 20.6.2 and 6.24.3 give a class type no size, and keeping slang's
        // value is LRM_NOTES 59. An operand that is, or holds, a class handle never folds
        // (patches/slang-bits-class-handle.patch) and is refused in bits_of_expr.
        const slang::ConstantValue cv = fold_const(call, name == "$bits" ? Fold::Required : Fold::Runtime);
        if (cv.isInteger()) {
            return b.constant(svint_to_ref(cv.integer(), lower_type(*call.type)), l);
        }
        return lower_bit_query(name, call, b, l);
    }

    // Array query functions (LRM 20.7).
    if (name == "$dimensions" || name == "$unpacked_dimensions" || name == "$left" || name == "$right" ||
        name == "$low" || name == "$high" || name == "$increment" || name == "$size") {
        return lower_array_query(call, b, l);
    }

    // $isunbounded (LRM 20.6.3): 1 if the operand is the unbounded literal
    // `$` or a parameter whose value is `$`, else 0. slang leaves the
    // argument unevaluated and answers from its type / the referenced
    // ParameterSymbol's value, so the call always folds to a 1-bit constant.
    if (name == "$isunbounded") {
        const slang::ConstantValue cv = fold_const(call, Fold::Required);
        if (cv.isInteger()) {
            return b.constant(svint_to_ref(cv.integer(), lower_type(*call.type)), l);
        }
        throw LowerError{ ErrorReason::Illegal,
                          "argument to $isunbounded must be a parameter name (LRM 20.6.3)",
                          to_source_span(call.arguments()[0]->sourceRange) };
    }

    // $typename (LRM 20.6.1): the operand's resolved type name as a string
    // constant, from slang's own type printer (format_typename). The argument's
    // self-determined TYPE is named; the argument is resolved during elaboration
    // but never evaluated, so this folds for every type kind -- which is why the
    // same query already worked in a constant context, where slang's own
    // $typename fold answers before this path is reached at all.
    if (name == "$typename") {
        if (call.arguments().size() != 1) {
            internal_error("internal: $typename expects exactly one argument");
        }
        return b.constant(string_value_ref(format_typename(*call.arguments()[0]->type)), l);
    }

    if (name == "$cast") {
        return lower_cast(call, b, /*task_form=*/false);
    }

    // $fopen (LRM §21.3): one argument opens a multichannel descriptor (MCD)
    // for writing; two arguments open a single file descriptor (FD) with the
    // given C stdio mode string. The name / mode lower to packed-ASCII vectors
    // the backend spills to byte buffers, like $readmem's filename.
    if (name == "$fopen") {
        const auto args = call.arguments();
        if (args.empty() || args.size() > 2) {
            internal_error("internal: $fopen expects one or two arguments");
        }
        const ir::Index fname = lower_string_arg(*args[0], b);
        if (args.size() == 2) {
            return b.fopen_fd(fname, lower_string_arg(*args[1], b), l);
        }
        return b.fopen_mcd(fname, l);
    }

    // $system (LRM §20.17.1) in expression position: return its i32 result.
    if (name == "$system") {
        return lower_system_call(call, b);
    }

    // $fgetc / $ungetc / $feof / $ftell / $fseek / $rewind (LRM §21.3): file
    // read / positioning functions, each returning a 32-bit integer. Operands
    // (a descriptor, plus a character or offset) are plain integer rvalues in
    // call order.
    if (name == "$fgetc" || name == "$feof" || name == "$ftell" || name == "$rewind" || name == "$ungetc" ||
        name == "$fseek") {
        hir::Inst::Tag tag;
        size_t        want;
        if (name == "$fgetc") {
            tag  = hir::Inst::Tag::Fgetc;
            want = 1;
        } else if (name == "$feof") {
            tag  = hir::Inst::Tag::Feof;
            want = 1;
        } else if (name == "$ftell") {
            tag  = hir::Inst::Tag::Ftell;
            want = 1;
        } else if (name == "$rewind") {
            tag  = hir::Inst::Tag::Rewind;
            want = 1;
        } else if (name == "$ungetc") {
            tag  = hir::Inst::Tag::Ungetc;
            want = 2;
        } else {
            tag  = hir::Inst::Tag::Fseek;
            want = 3;
        }
        const auto args = call.arguments();
        if (args.size() != want) {
            internal_error("internal: " + std::string(name) + " expects " + std::to_string(want) + " argument(s)");
        }
        std::vector<ir::Index> vals;
        vals.reserve(args.size());
        for (const Expression* a : args) {
            vals.push_back(lower_expr(*a, b));
        }
        if (want == 1) {
            return b.unary(tag, vals[0], l);
        }
        if (want == 2) {
            return b.binary(tag, vals[0], vals[1], l);
        }
        return b.fseek(vals[0], vals[1], vals[2], l);
    }

    // $fgets(str, fd) (LRM §21.3.4): read a line into the packed-vector lvalue
    // `str`, returning the character count. `str` is an output argument.
    if (name == "$fgets") {
        const auto args = call.arguments();
        if (args.size() != 2) {
            internal_error("internal: $fgets expects two arguments (str, fd)");
        }
        // NOTE: the LRM does not say what a read that gets nothing does to the target
        // (21.3.4.2); it leaves it alone.
        const Expression& actual = unwrap_lvalue_elem(*args[0]);
        return lower_fgets(actual, *args[1], b, l);
    }

    // $ferror(fd, str) (LRM §21.3.6): write the descriptor's error message into
    // the string lvalue `str`, returning the error code.
    if (name == "$ferror") {
        const auto args = call.arguments();
        if (args.size() != 2) {
            internal_error("internal: $ferror expects two arguments (fd, str)");
        }
        const ir::Index fd  = lower_expr(*args[0], b);
        const Expression&  actual = unwrap_lvalue_elem(*args[1]);
        const ir::Ref      type   = text_temp_type(actual);
        const AssignTarget target = bind_target(actual, b);
        const ir::Place    text   = make_arg_temp(type, b, loc(actual));
        const ir::Index    code   = b.ferror(text, fd, l);
        write_task_result(target, b.load(text, l), b, l);
        return code;
    }

    // $fscanf(fd, fmt, args) / $sscanf(str, fmt, args) (LRM §21.3.4).
    if (name == "$fscanf" || name == "$sscanf") {
        return lower_scanf(call, name == "$sscanf", b, l);
    }

    // $test$plusargs(str) (LRM §21.6): nonzero iff a command-line plusarg's
    // prefix matches `str`. `str` must be a compile-time string literal for
    // now (a runtime / integral-variable string argument, which the LRM
    // also allows, is a documented gap — matches $fscanf/$sscanf's own
    // literal-format-string requirement above).
    if (name == "$test$plusargs") {
        const auto args = call.arguments();
        if (args.size() != 1) {
            internal_error("internal: $test$plusargs expects one argument");
        }
        const Expression* e = args[0];
        while (e->kind == ExpressionKind::Conversion) {
            e = &e->as<ConversionExpression>().operand();
        }
        if (e->kind != ExpressionKind::StringLiteral) {
            // TODO: a runtime (non-literal) plusarg-string argument.
            unsupported("$test$plusargs argument must be a string literal");
        }
        return b.test_plusargs(e->as<StringLiteral>().getValue(), l);
    }

    // $value$plusargs(user_string, var) (LRM §21.6). `user_string` must be
    // a compile-time string literal of the form "plusarg_string%[0-9]*conv"
    // for now (a runtime user_string, which the LRM's own ieee1364_example
    // exercises via a `pstring` variable, is a documented gap). Supported
    // conversions: d/o/b/h/x/s; %e/%f/%g need real support (the same gap
    // as $fscanf/$sscanf's own %f/%e/%g, see scan_conversion_chars).
    if (name == "$value$plusargs") {
        const auto args = call.arguments();
        if (args.size() != 2) {
            internal_error("internal: $value$plusargs expects two arguments (user_string, var)");
        }
        const Expression* e = args[0];
        while (e->kind == ExpressionKind::Conversion) {
            e = &e->as<ConversionExpression>().operand();
        }
        if (e->kind != ExpressionKind::StringLiteral) {
            // TODO: a runtime (non-literal) user_string argument.
            unsupported("$value$plusargs user_string must be a string literal");
        }
        const std::string_view us  = e->as<StringLiteral>().getValue();
        const size_t           pct = us.rfind('%');
        if (pct == std::string_view::npos) {
            illegal("$value$plusargs user_string must end in a %conversion (LRM 21.6)");
        }
        size_t i = pct + 1;
        while (i < us.size() && us[i] >= '0' && us[i] <= '9') {
            ++i; // "leading 0 forms" (LRM §21.6) — no width semantics here.
        }
        if (i >= us.size() || i + 1 != us.size()) {
            illegal("$value$plusargs user_string must end in a %[0-9]*<conv> (LRM 21.6)");
        }
        const char conv = static_cast<char>(std::tolower(static_cast<unsigned char>(us[i])));
        switch (conv) {
            case 'd':
            case 'o':
            case 'b':
            case 'h':
            case 'x':
            case 's':
                break;
            case 'e':
            case 'f':
            case 'g':
                // TODO: %e/%f/%g need real support.
                unsupported(std::string("$value$plusargs conversion %") + us[i] + " is not supported");
            default:
                illegal(std::string("$value$plusargs conversion %") + us[i] +
                        " is not one of the valid format strings (LRM 21.6)");
        }
        // %e/%f/%g are refused above. The integral conversions have no plane
        // storage to write here -- a real slot holds an IEEE-754 double, so the
        // parsed bit pattern would land in its mantissa and the design would read
        // a silently wrong number (`+V=12` with %d read back as 0.000000). Refused
        // rather than guessed; the LRM gives no meaning to an integral conversion
        // into a real variable.
        if (args[1]->type->isFloating()) {
            unsupported(std::string("$value$plusargs %") + us[i] + " into a real variable is not supported");
        }
        const Expression& actual = unwrap_lvalue_elem(*args[1]);
        // TODO: %s into a select: the LRM does not say which end of the text is kept.
        if (conv == 's' && is_packed_select(actual)) {
            unsupported(
              "$value$plusargs %s into a bit-select or part-select target is not supported (the LRM does not say "
              "which end of the text is kept)");
        }
        // TODO: a number into an array of byte: the LRM does not say how its bytes are laid out.
        if (conv != 's' && actual.type->isUnpackedArray()) {
            unsupported(std::string("$value$plusargs %") + us[i] + " into an unpacked array is not supported");
        }
        const ir::Ref    type  = actual.type->isIntegral() ? value_temp_type(actual) : text_temp_type(actual);
        const AssignTarget target = bind_target(actual, b);
        const ir::Place    value  = make_arg_temp(type, b, loc(actual));
        const ir::Index    found  = b.value_plusargs(value, us.substr(0, pct), conv, l);
        write_task_result_if_above(found, 0, target, value, b, l);
        return found;
    }

    // $sformatf(fmt, args) (LRM §21.3.3): format into a new string value.
    // $psprintf is a nonstandard tool alias for the identical operation --
    // slang itself models both through the same SFormatFunction class
    // (build/_deps/slang-src/source/ast/builtins/MiscSystemFuncs.cpp:453-454),
    // differing only by the nonstandard-extension warning it emits at bind
    // time; the argument validation, return type and eval semantics are
    // shared, so the two names dispatch to the same lowering.
    if (name == "$sformatf" || name == "$psprintf") {
        return lower_sformatf(call, b);
    }

    // $fread(target, fd[, start[, count]]) (LRM §21.3.4): binary read into a
    // single vector, or an unpacked-array memory: a whole one (of fixed size, or a
    // dynamic array or queue, whose size the read does not change), an element of a
    // multidimensional one that is itself an array, or a slice of either. The memory
    // form (like $readmem) takes optional start-address and word-count bounds over
    // the array it names.
    if (name == "$fread") {
        const auto args = call.arguments();
        if (args.size() < 2 || args.size() > 4) {
            internal_error("internal: $fread requires 2 to 4 arguments");
        }
        // slang (post-8.0) binds the target as a system-task output argument;
        // unwrap the AssignmentExpression to the lvalue (see lower_lvalue).
        const Expression* target_arg = args[0];
        if (target_arg->kind == ExpressionKind::Assignment) {
            target_arg = &target_arg->as<AssignmentExpression>().left();
        }
        const Expression& target = *target_arg;
        if (target.type->getCanonicalType().isUnpackedArray()) {
            if (!is_mem_target_shape(target)) {
                unsupported(
                  "$fread memory target must be an unpacked array variable, an element of one or a slice of one");
            }
            // NOTE: 21.4.1 addresses an associative array by an integral index only. slang checks
            // that of a $readmem and not of a $fread, so an index it has no address for stops here.
            if (const auto* aa = target.type->getCanonicalType().as_if<slang::ast::AssociativeArrayType>();
                aa != nullptr && !aa->hasWildcardIndexType() && !aa->indexType->isIntegral()) {
                unsupported("$fread into an associative array needs an integral index type (LRM 21.4.1)");
            }
            const ir::Index  fd        = lower_expr(*args[1], b);
            const MemTarget  mem       = lower_mem_target(target, b, Access::Write);
            ir::Index        start     = ir::kNoIndex;
            ir::Index        cnt       = ir::kNoIndex;
            if (args.size() >= 3) {
                start = lower_address_arg(*args[2], b, /*write=*/false);
            }
            if (args.size() >= 4) {
                cnt = lower_address_arg(*args[3], b, /*write=*/false);
            }
            const ir::FreadMemInfo info{ .start      = start,
                                         .count      = cnt,
                                         .slice_base = mem.slice_base,
                                         .slice_end  = mem.slice_end,
                                         .type       = mem.type,
                                         .base_type  = mem.base_type,
                                         .slice      = mem.slice };
            return b.fread_mem(fd, *mem.target, info, l);
        }
        if (args.size() != 2) {
            unsupported("$fread into a scalar variable takes exactly two arguments");
        }
        // NOTE: as for $fgets, a read that gets nothing leaves the target alone (21.3.4.4).
        // TODO: a select whose width is not a whole number of bytes: the LRM does not say
        // which byte loses its bits (21.3.4.4).
        if (is_packed_select(target) && target.type->getBitWidth() % 8 != 0) {
            unsupported(
              "$fread into a bit-select or part-select whose width is not a whole number of bytes is not supported "
              "(the LRM does not say which byte loses its bits)");
        }
        const AssignTarget bound = bind_target(target, b);
        const ir::Place    word =
          make_arg_temp(make_int_type(target.type->getBitWidth(), /*is_four=*/false), b, loc(target));
        const ir::Index fd    = lower_expr(*args[1], b);
        const ir::Index bytes = b.fread_word(word, fd, l);
        write_task_result_if_above(bytes, 0, bound, word, b, l);
        return bytes;
    }

    // Real conversion functions (LRM §20.5). Constant contexts never reach
    // here — slang folds them.
    if (name == "$rtoi" || name == "$itor" || name == "$realtobits" || name == "$bitstoreal" ||
        name == "$shortrealtobits" || name == "$bitstoshortreal") {
        if (call.arguments().size() != 1) {
            internal_error("internal: " + std::string(name) + " expects exactly one argument");
        }
        // slang has converted the argument to the function's formal type
        // (real / shortreal / 64- or 32-bit vector), so only the result
        // conversion is lowered here.
        const ir::Index v = lower_expr(*call.arguments()[0], b);
        if (name == "$rtoi") {
            // Truncates toward zero — unlike assignment conversion, which
            // rounds (LRM 20.5 vs 6.12.1).
            return b.float_cvt(hir::Inst::Tag::FtoITrunc, v, lower_type(*call.type), l);
        }
        if (name == "$itor") {
            return b.float_cvt(call.arguments()[0]->type->isSigned() ? hir::Inst::Tag::SItoF : hir::Inst::Tag::UItoF,
                               v,
                               lower_type(*call.type),
                               l);
        }
        // The four bit-pattern reinterpretations.
        return b.float_cvt(hir::Inst::Tag::FBitcast, v, lower_type(*call.type), l);
    }

    // Real math functions (LRM §20.8.2, Table 20-4): each matches the
    // equivalent C math library function. slang converts every argument to
    // real. Constant contexts fold in slang and never reach here.
    {
        static constexpr std::pair<std::string_view, ir::RealMathOp> kMath[] = {
            { "$ln", ir::RealMathOp::Ln },       { "$log10", ir::RealMathOp::Log10 },
            { "$exp", ir::RealMathOp::Exp },     { "$sqrt", ir::RealMathOp::Sqrt },
            { "$pow", ir::RealMathOp::Pow },     { "$floor", ir::RealMathOp::Floor },
            { "$ceil", ir::RealMathOp::Ceil },   { "$sin", ir::RealMathOp::Sin },
            { "$cos", ir::RealMathOp::Cos },     { "$tan", ir::RealMathOp::Tan },
            { "$asin", ir::RealMathOp::Asin },   { "$acos", ir::RealMathOp::Acos },
            { "$atan", ir::RealMathOp::Atan },   { "$atan2", ir::RealMathOp::Atan2 },
            { "$hypot", ir::RealMathOp::Hypot }, { "$sinh", ir::RealMathOp::Sinh },
            { "$cosh", ir::RealMathOp::Cosh },   { "$tanh", ir::RealMathOp::Tanh },
            { "$asinh", ir::RealMathOp::Asinh }, { "$acosh", ir::RealMathOp::Acosh },
            { "$atanh", ir::RealMathOp::Atanh },
        };
        for (const auto& [fname, op] : kMath) {
            if (name != fname) {
                continue;
            }
            const bool two =
              op == ir::RealMathOp::Pow || op == ir::RealMathOp::Atan2 || op == ir::RealMathOp::Hypot;
            const auto args = call.arguments();
            if (args.size() != (two ? 2u : 1u)) {
                internal_error("internal: " + std::string(name) + " expects " +
                               (two ? "two arguments" : "one argument"));
            }
            std::vector<ir::Index> vals;
            for (const Expression* a : args) {
                vals.push_back(lower_expr(*a, b));
            }
            return b.real_math(op, vals, l);
        }
    }

    // $realtime (LRM §20.3.3): the raw wheel tick count as a real, divided
    // by the unit multiplier so the fractional part below the module time
    // unit survives ($time's round-to-unit does not apply).
    if (name == "$realtime") {
        // The tick count is an unsigned 64-bit value.
        const ir::Index ticks = b.float_cvt(hir::Inst::Tag::UItoF, b.sim_time(1, l), module_.pool.real_type, l);
        if (time_mul_ <= 1) {
            return ticks;
        }
        const ir::Index mul =
          b.constant(module_.pool.put_real(module_.pool.real_type, static_cast<double>(time_mul_)), l);
        return b.binary(hir::Inst::Tag::FDiv, ticks, mul, l);
    }
    // $get_coverage (LRM 19.9): the overall coverage of every covergroup type,
    // as a real in 0..100. 100.0 for a design with no covergroup instance --
    // 19.11's closing sentence -- which is what the runtime answers on an
    // empty model, so this needs no design-side gate.
    if (name == "$get_coverage") {
        return b.cover_query(ir::CoverOp::DesignCoverage, {}, module_.pool.real_type, 0, 0, l);
    }
    unsupported("unsupported system function '" + std::string(name) + "'");
}

// Lower a built-in string method call (LRM 6.16.x). slang models these as
// system subroutines with the receiver as arguments()[0]. Read-only methods
// take the receiver as an rvalue; putc mutates it in place through its
// lvalue.
ir::Index Lowerer::lower_string_method(std::string_view name, const CallExpression& call, hir::Builder& b) {
    const ir::SourceLoc l    = loc(call);
    const auto          args = call.arguments();
    const auto          recv = [&] { return lower_expr(*args[0], b); };
    using T                  = hir::Inst::Tag;

    if (name == "len") {
        return b.unary(T::StrLen, recv(), l);
    }
    if (name == "getc" && args.size() == 2) {
        const ir::Index s = recv();
        const ir::Index i = lower_index(*args[1], b);
        return b.binary(T::StrGetc, s, i, l);
    }
    if (name == "toupper") {
        return b.unary(T::StrUpper, recv(), l);
    }
    if (name == "tolower") {
        return b.unary(T::StrLower, recv(), l);
    }
    if (name == "compare" && args.size() == 2) {
        const ir::Index s     = recv();
        const ir::Index other = lower_expr(*args[1], b);
        return b.binary(T::StrCmp, s, other, l);
    }
    if (name == "icompare" && args.size() == 2) {
        const ir::Index s     = recv();
        const ir::Index other = lower_expr(*args[1], b);
        return b.binary(T::StrICmp, s, other, l);
    }
    if (name == "substr" && args.size() == 3) {
        const ir::Index s = recv();
        const ir::Index i = lower_expr(*args[1], b);
        const ir::Index j = lower_expr(*args[2], b);
        return b.str_substr(s, i, j, l);
    }
    if (name == "putc" && args.size() == 3) {
        const ir::Place str = lower_lvalue(*args[0], b, Access::Write);
        const ir::Index idx = lower_index(*args[1], b);
        return b.str_putc(str, idx, lower_expr(*args[2], b), l);
    }
    if (name == "atoi") {
        return b.unary(T::StrAtoi, recv(), l);
    }
    if (name == "atohex") {
        return b.unary(T::StrAtohex, recv(), l);
    }
    if (name == "atooct") {
        return b.unary(T::StrAtooct, recv(), l);
    }
    if (name == "atobin") {
        return b.unary(T::StrAtobin, recv(), l);
    }
    if (name == "atoreal") {
        return b.unary(T::StrAtoreal, recv(), l);
    }
    if (name == "itoa" && args.size() == 2) {
        const ir::Place str = lower_lvalue(*args[0], b, Access::Write);
        return b.str_write(T::StrItoa, str, lower_expr(*args[1], b), l);
    }
    if (name == "hextoa" && args.size() == 2) {
        const ir::Place str = lower_lvalue(*args[0], b, Access::Write);
        return b.str_write(T::StrHextoa, str, lower_expr(*args[1], b), l);
    }
    if (name == "octtoa" && args.size() == 2) {
        const ir::Place str = lower_lvalue(*args[0], b, Access::Write);
        return b.str_write(T::StrOctoa, str, lower_expr(*args[1], b), l);
    }
    if (name == "bintoa" && args.size() == 2) {
        const ir::Place str = lower_lvalue(*args[0], b, Access::Write);
        return b.str_write(T::StrBintoa, str, lower_expr(*args[1], b), l);
    }
    if (name == "realtoa" && args.size() == 2) {
        const ir::Place str = lower_lvalue(*args[0], b, Access::Write);
        return b.str_write(T::StrRealtoa, str, lower_expr(*args[1], b), l);
    }
    // LRM 6.16 defines eighteen string methods and all eighteen are handled
    // above. slang binds no other name on a string receiver, so this is an
    // invariant, not a feature gap.
    internal_error("internal: unhandled string method '" + std::string(name) + "'");
}

// Build the combined format string and value-arg list of a $display-family
// task from `format_args` (the arguments after any leading descriptor). A
// string-literal argument contributes its text verbatim (its %-specifiers pull
// from following value args, SV-style); a bare value argument not covered by an
// earlier specifier gets a default `%0d` (or `%s` for a string object).
// Hierarchical path of the instance / generate scope currently being lowered
// ("top.u1.blk"): the flattened prefix, with the elided single-top name
// restored.
std::string Lowerer::instance_path() const {
    std::string path = top_elided_ ? module_.name : std::string();
    if (!prefix_.empty()) {
        if (!path.empty()) {
            path += '.';
        }
        path.append(prefix_, 0, prefix_.size() - 1);
    }
    return path;
}

// Whether the scope being lowered sits inside an instance body rather than in a
// package or `$unit`. The DECLARING scope decides, not whoever happens to be
// lowering it: a package class's method is built by the first top that reaches
// it, and still belongs to no instance.
bool Lowerer::inside_instance() const {
    for (const Scope* s = scope_; s != nullptr; s = s->asSymbol().getParentScope()) {
        switch (s->asSymbol().kind) {
            case SymbolKind::InstanceBody:
                return true;
            case SymbolKind::Package:
            case SymbolKind::CompilationUnit:
                return false;
            default:
                break;
        }
    }
    return false;
}

// The generate blocks between `scope` and the instance body that holds it
// (".gen[0].blk"), spelled as the flattened signal names spell them. A block is
// part of the instance's body, so these are static text after the path.
std::string Lowerer::generate_path(const Scope* scope) {
    std::string path;
    for (const Scope* s = scope; s != nullptr; s = s->asSymbol().getParentScope()) {
        const Symbol& sym = s->asSymbol();
        if (sym.kind == SymbolKind::InstanceBody) {
            break;
        }
        if (sym.kind != SymbolKind::GenerateBlock) {
            continue;
        }
        const auto&  block = sym.as<GenerateBlockSymbol>();
        const Scope* up    = sym.getParentScope();
        const bool   entry = up != nullptr && up->asSymbol().kind == SymbolKind::GenerateBlockArray;
        path.insert(0,
                    "." + (entry ? gen_entry_name(up->asSymbol().as<GenerateBlockArraySymbol>(), block)
                                 : std::string(block.getExternalName())));
    }
    return path;
}

// The scope name up to the end of the instance's own scopes: the path of the
// instance the code belongs to, then its generate blocks. Empty text outside every
// instance. Code in an instance reads the path at run time (a declaration
// initializer included: each instance's initializers are a process of its own),
// except a subroutine reached through a virtual interface, which serves every
// instance and keeps the path as text.
Lowerer::ScopeName Lowerer::instance_scope() const {
    if (!inside_instance()) {
        return {};
    }
    if (in_vif_body_) {
        return ScopeName{ .in_instance = false, .text = instance_path() };
    }
    return ScopeName{ .in_instance = true, .text = generate_path(scope_) };
}

// Hierarchical name of the scope invoking the statement currently being lowered
// (LRM §21.2.1.5 %m): the instance, then the enclosing subroutine and named begin
// blocks. The instance part is what differs between instances of one
// specialization, so it is the part left to run time; the rest is as static as
// the body. A synthetic body that is not a scope of its own (a fork child, a
// deferred print, an assertion action block, a production) names the scope that
// created it (FnCtx::invoking_scope), whose instance part it reads the same way.
Lowerer::ScopeName Lowerer::hier_name() const {
    ScopeName name;
    if (fn_ctx_ != nullptr && fn_ctx_->invoking_scope) {
        name = *fn_ctx_->invoking_scope;
    } else {
        name = instance_scope();
        if (!name.in_instance && name.text.empty() && scope_ != nullptr) {
            // A package / $unit subroutine sits under no instance, so %m still owes the
            // scope chain (LRM 21.2.1.3, Verilator renders `pkg.fn`). UVM's
            // uvm_instance_scope (base/uvm_misc.svh) scans %m backwards for a '.' / ':'
            // separated prefix and reports SCPSTR -- 128 times, then a BUILDERR fatal --
            // when there is none, so the package segment is load-bearing, not cosmetic.
            for (const Scope* s = scope_; s != nullptr; s = s->asSymbol().getParentScope()) {
                const Symbol& sym = s->asSymbol();
                if (sym.kind == SymbolKind::Package) {
                    name.text = std::string(sym.name);
                    break;
                }
                if (sym.kind == SymbolKind::CompilationUnit) {
                    name.text = "$unit";
                    break;
                }
            }
        }
        if (fn_ctx_ != nullptr && !fn_ctx_->name_prefix.empty()) {
            // A method is a scope of its class (LRM 8.3, 21.2.1.5): its classes,
            // outermost first, come between the instance / package and the
            // subroutine (iverilog and Verilator: `t.C.run`). The defining class
            // names it, whatever handle the call went through; a specialization
            // of a parameterized class keeps the declaration's plain name.
            std::string  classes;
            const Scope* from = fn_ctx_->sym != nullptr ? fn_ctx_->sym->getParentScope() : nullptr;
            for (const Scope* s = from; s != nullptr; s = s->asSymbol().getParentScope()) {
                const Symbol& sym = s->asSymbol();
                if (sym.kind == SymbolKind::InstanceBody || sym.kind == SymbolKind::Package ||
                    sym.kind == SymbolKind::CompilationUnit) {
                    break;
                }
                if (sym.kind == SymbolKind::ClassType) {
                    classes.insert(0, std::string(sym.name) + ".");
                }
            }
            name.text += '.';
            name.text += classes;
            name.text.append(fn_ctx_->name_prefix, 0, fn_ctx_->name_prefix.size() - 1);
        }
    }
    for (const OpenBlock& nb : named_blocks_) {
        if (nb.inherited) {
            continue; // already in invoking_scope
        }
        name.text += '.';
        name.text += nb.sym->name;
    }
    return name;
}

// `text` as literal format text: a `%` in it (an escaped identifier may hold one)
// must not read as a conversion.
void Lowerer::append_escaped(std::string& fmt, std::string_view text) {
    for (const char c : text) {
        fmt += c;
        if (c == '%') {
            fmt += '%';
        }
    }
}

// "library.cell" of the instance invoking the statement currently being
// lowered (LRM §21.2.1.3 %l): the library from which the current module
// instance was extracted, and its cell (module definition) name. Clotho
// has no library/config system (LRM Clause 33 is unimplemented -- every
// definition compiles from one source set with no binding choice to make),
// so every instance is unconditionally in "work", the conventional default
// library name when no library map is in play. Static per lowering site,
// same as hier_name (%m): the current instance's InstanceScope is the top
// of scope_stack_ for the whole dynamic extent of lowering that instance's
// processes.
std::string Lowerer::lib_cell_name() const {
    return "work." + scope_stack_.back()->def_name;
}

// Validate one non-%% specifier parsed from a display format literal and
// return its lowercase conversion char. Everything the engine does not
// implement fails loudly here, so the runtime renderer only ever sees legal
// specifiers (LRM §21.2.1.1: an undefined specifier is an error).
char Lowerer::check_specifier(const clotho::FormatSpec& spec) {
    if (!spec.ok) {
        unsupported("incomplete format specifier in display format");
    }
    if (spec.width_overflow) {
        unsupported("format field width is out of range");
    }
    const char conv = static_cast<char>(spec.conv | 0x20);
    switch (conv) {
        case 'd':
        case 'h':
        case 'x':
        case 'o':
        case 'b':
        case 'c':
        case 's':
        case 't':
        case 'm':
        case 'l':
            break;
        case 'u':
        case 'z':
            if (spec.has_width || spec.left_justify) {
                unsupported("%u / %z output is unformatted; width and justification do not apply");
            }
            break;
        case 'e':
        case 'f':
        case 'g':
            // Real conversions take the full C formatting specification
            // (LRM §21.2.1.2 Table 21-2), including a precision.
            return conv;
        case 'v':
            // %v prints a per-bit strength descriptor (e.g. St0 / Pu1 / HiZ,
            // LRM §21.2.1.4). It needs a runtime per-bit strength on the net —
            // the 120-value strength model — which Clotho does not keep: drive
            // strengths are resolved away at the resolver into a plain 4-state
            // value. A Strong/HiZ approximation would be silently wrong (the
            // conformance tests probe exactly the Pull/Weak prefixes), so %v
            // stays loud until the strength model lands (docs/TODO.md).
            unsupported("%v (net signal strength) is not supported");
        case 'p':
            // %p renders an aggregate as an assignment pattern (LRM 21.2.1.6);
            // build_format expands it at lower time into `'{...}` text plus a
            // per-leaf spec.
            //
            // `%0p` is a SEPARATE specifier in the clause, not a width applied to
            // %p: it "shall print aggregate expressions ... in a shorter,
            // implementation specific form". The 0 reads as it does everywhere else
            // (21.2.1.2) -- drop the %d-width padding on the integral leaves -- and
            // Clotho's %p already renders every leaf minimally, scalars included,
            // so the shorter form coincides with the plain one and both accept
            // here. Verilator agrees (byte-identical for the two), so nothing is
            // lost by the coincidence; see docs/TODO.md.
            //
            // A non-zero width, a precision and left-justification are none of them
            // defined for %p by the clause. Unreachable from source: slang checks
            // this first and more precisely (SFormat.cpp, "Pattern args allow the
            // zero-pad specifier" -- `%p` sets widthAllowed = false, and only the
            // bare zero-pad flag is let through for it). Kept as a backstop because
            // this is the only place that knows what Clotho's own expansion accepts.
            if ((spec.has_width && spec.width != 0) || spec.has_prec || spec.left_justify) {
                unsupported("%p takes no field width, precision, or justification other than "
                            "the '%0p' shorter form (LRM 21.2.1.6)");
            }
            break;
        default:
            unsupported(std::string("undefined format specifier '%") + spec.conv + "' (LRM 21.2.1.1)");
    }
    if (spec.has_prec) {
        unsupported("a format precision is only defined for real specifiers (%e / %f / %g)");
    }
    return conv;
}

// Copy one string-literal argument into `fmt`, validating every specifier and
// appending each argument-consuming conversion to `pending`. %m and %l consume no
// argument of the call: %l is static text, spliced in, and so is %m outside an
// instance; %m inside one is a `%s` whose argument, the instance's path, rides in
// `pending` already built, with the rest of the name as text after it. slang
// refuses a width or justification on either (SFormat.cpp), so none is handled.
void Lowerer::append_format_literal(std::string&              fmt,
                                    std::string_view          text,
                                    std::vector<PendingSpec>& pending,
                                    hir::Builder&             b) {
    for (size_t i = 0; i < text.size();) {
        if (text[i] != '%') {
            fmt += text[i++];
            continue;
        }
        const clotho::FormatSpec spec = clotho::parse_format_spec(text.substr(i + 1));
        if (spec.ok && spec.conv == '%') {
            fmt += "%%";
            i += 2;
            continue;
        }
        const char conv = check_specifier(spec);
        if (conv == 'm') {
            const ScopeName name = hier_name();
            if (name.in_instance) {
                fmt += "%s";
                pending.push_back(
                  PendingSpec{ .conv = 's', .bound = b.inst_path(to_source_loc(cur_range_.start())) });
            }
            append_escaped(fmt, name.text);
        } else if (conv == 'l') {
            append_escaped(fmt, lib_cell_name());
        } else {
            fmt.append(text, i, 1 + spec.len);
            pending.push_back(PendingSpec{ .conv = conv });
        }
        i += 1 + spec.len;
    }
}

// Expand a %p operand (LRM §21.2.1.6) into assignment-pattern text plus its
// per-leaf value args. An unpacked array / struct renders `'{e0, e1, ...}`
// recursively; the clause's four named singular cases (tagged union, plain
// union, packed struct, enum) render through expand_p_packed; anything else is
// an integral / real / string leaf. The slang type is threaded alongside the
// lowered one because taggedness, member names, and enum membership live only in
// the AST — `ir::Type` keeps a tagged union indistinguishable from a plain packed
// union by design (docs/design/data-model.md).
void Lowerer::expand_p_arg(const Expression& arg, std::string& frag, std::vector<ir::FmtArg>& args, hir::Builder& b) {
    if (const Expression& src = unwrap_conversion(arg); src.kind == ExpressionKind::StringLiteral) {
        // "A string data type or string literal shall print its value as a string
        // enclosed in quotes." A bare literal is an integral packed value (LRM
        // 5.9), so without this it would print as one decimal number; its text is
        // known here, so splice it, doubling any `%` so it stays literal.
        frag += '"';
        for (const char c : src.as<StringLiteral>().getValue()) {
            frag += c;
            if (c == '%') {
                frag += '%';
            }
        }
        frag += '"';
        return;
    }
    const ir::Ref           ty        = lower_type(*arg.type);
    const ir::Type::Kind    k         = std::get<ir::Type>(module_.pool.get(ty)).kind;
    // Every managed container renders through expand_p_lvalue, which walks it.
    // An Assoc is not is_agg_abi_ref either, so without naming it here a bare
    // `$display("%p", my_assoc)` took the singular path and died as an
    // unrenderable handle.
    const bool              container = k == ir::Type::Kind::Queue || k == ir::Type::Kind::DynArray ||
                                        k == ir::Type::Kind::Assoc;
    const slang::ast::Type& sty       = *arg.type;
    const ir::SourceLoc     l         = loc(arg);
    if (!is_agg_abi_ref(ty) && !container) {
        // A singular operand: take it as an rvalue, so an arbitrary expression
        // (a call, a concat) works and not just an addressable variable. Lowered
        // exactly once — a call operand must not be evaluated twice. The last
        // paragraph of 21.2.1.6 formats it "as an element of an aggregate
        // expression", which is what expand_p_scalar renders.
        expand_p_scalar(lower_expr(arg, b), sty, frag, args, b, l);
        return;
    }
    // An indexed slice of an unpacked array has no storage-anchored sub-array to
    // walk (its first position is a runtime value), so lower_array_operand copies
    // it into a temp first; every other operand is its own lvalue.
    expand_p_lvalue(lower_array_operand(unwrap_conversion(arg), b), ty, &sty, frag, args, b, l);
}

// The Scope side of a union type, whose members carry the names and payload
// widths `%p` and the LRM 11.9 check need. Type itself does not derive Scope, so
// the cast goes through the concrete union type.
const Scope& Lowerer::union_scope(const slang::ast::Type& ct) {
    return ct.isPackedUnion() ? static_cast<const Scope&>(ct.as<slang::ast::PackedUnionType>())
                              : static_cast<const Scope&>(ct.as<slang::ast::UnpackedUnionType>());
}

// Bits [lsb, lsb+width(fty)) of the packed rvalue `v`, as a value of type
// `fty`. Used to walk a packed struct / union member without needing an lvalue,
// so a `%p` operand may be any expression and not just an addressable variable.
ir::Index Lowerer::packed_slice(ir::Index v, uint32_t lsb, ir::Ref fty, hir::Builder& b, ir::SourceLoc l) {
    ir::Index x = v;
    if (lsb != 0) {
        const ir::Index sh = b.constant(module_.pool.put_int(make_int_type(32, false), lsb), l);
        x                  = b.binary(hir::Inst::Tag::Srl, v, sh, l);
    }
    return b.convert(x, fty, false, l);
}

// Render a singular (packed) operand under `%p` from its rvalue, for the four
// cases LRM 21.2.1.6 names explicitly. Returns false for anything else, which
// the caller renders as an ordinary integral / real leaf.
bool Lowerer::expand_p_packed(ir::Index                v,
                              const slang::ast::Type&  sty,
                              std::string&             frag,
                              std::vector<ir::FmtArg>& args,
                              hir::Builder&            b,
                              ir::SourceLoc            l) {
    const slang::ast::Type& ct = sty.getCanonicalType();
    if (ct.isTaggedUnion()) {
        // "In the case of a tagged union, it shall print "tag:value" along with
        // the currently valid element." Which member that is only the run-time
        // tag knows, so this is the one %p shape that renders in the runtime
        // rather than expanding to literal text here. The `'{...}` around it is
        // literal: the clause requires the whole output to be "a legal
        // interpretation of the assignment pattern syntax", which a bare
        // `tag:value` pair is not.
        std::vector<hir::Builder::TaggedFmtRow> rows;
        for (const auto& f : union_scope(ct).membersOfType<FieldSymbol>()) {
            const slang::ast::Type& mt = f.getType();
            rows.push_back({ f.name, mt.isVoid() ? 0u : static_cast<uint32_t>(mt.getBitWidth()), mt.isSigned() });
        }
        frag += "'{%s}";
        args.push_back(
          { b.tagged_fmt_p(v, module_.pool.layout(lower_type(sty)).width, union_tag_bits(ct), rows, l), false });
        return true;
    }
    if (ct.isPackedUnion() || ct.isUnpackedUnion()) {
        // "For unions, only the first declared elements shall be printed." Every
        // member overlays the LSBs, so the first one is the low bits of the flat
        // value. An unpacked union lands here too, because Clotho gives it the
        // same flat representation (docs/LRM_NOTES.md, note 3).
        for (const auto& f : union_scope(ct).membersOfType<FieldSymbol>()) {
            const slang::ast::Type& mt = f.getType();
            frag += "'{";
            frag += f.name;
            frag += ':';
            expand_p_scalar(packed_slice(v, 0, lower_type(mt), b, l), mt, frag, args, b, l);
            frag += "}";
            return true;
        }
        return false; // a member-less union cannot occur, but do not assume it
    }
    if (ct.isStruct()) {
        // "A packed structure data type shall print its value as an assignment
        // pattern with named elements. Each element shall be printed under one of
        // these rules" — so a nested packed struct / union / enum member recurses.
        // (Only the packed form reaches here; an unpacked struct is an aggregate
        // and took the lvalue path.)
        frag += "'{";
        bool first = true;
        for (const auto& f : static_cast<const Scope&>(ct.as<slang::ast::PackedStructType>())
                               .membersOfType<FieldSymbol>()) {
            if (!first) {
                frag += ", ";
            }
            first                      = false;
            const slang::ast::Type& mt = f.getType();
            frag += f.name;
            frag += ':';
            expand_p_scalar(packed_slice(v, static_cast<uint32_t>(f.bitOffset), lower_type(mt), b, l),
                            mt, frag, args, b, l);
        }
        frag += "}";
        return true;
    }
    if (ct.isEnum()) {
        // "An enumerated data type shall print its value as an enumeration name
        // if the value is valid for that type. Otherwise the value shall print
        // according to the base type of the enumeration" — the fallback the
        // runtime applies when no member matches.
        frag += "%s";
        const EnumNameTable tbl = enum_name_table(ct.as<slang::ast::EnumType>());
        args.push_back({ b.enum_name(v, tbl.rows, /*fmt_fallback=*/true, sty.isSigned(), l), false });
        return true;
    }
    return false;
}

// The name `%p` prints for a NON-NULL handle, or nullopt when the type is not a
// handle at all. LRM 21.2.1.6 names five reference types together -- "a chandle,
// class handle, interface class handle, event, or virtual interface" -- and
// leaves their form implementation-dependent, so one rule covers all of them:
// the name of the thing the handle points AT. See expand_p_scalar for why a name
// rather than the pointee's contents.
//
// A class name is the bare `ClassType::name`: unqualified, where Verilator writes
// `pkg::C`, and WITHOUT a specialization's arguments -- slang leaves every
// specialization of a generic class named plainly `C`, since the arguments live in
// genericParameters and only the type printer appends them
// (TypePrinter.cpp:373-379), so `$display("%p", b)` of a `box#(int)` prints `box`.
// Implementation-defined either way (LRM 21.2.1.6). The IR printer's class label
// deliberately differs and takes the arguments, because a label there has to
// identify one class; see bind_class_type.
// An interface class is a ClassType too, so it takes the same arm.
std::optional<std::string_view> Lowerer::handle_p_name(const slang::ast::Type& ct) {
    if (ct.isClass()) {
        return ct.as<slang::ast::ClassType>().name;
    }
    if (ct.isVirtualInterface()) {
        // The interface DEFINITION's name, which is what the handle's TYPE names
        // (`virtual input_if` prints `input_if`). The placeholder body slang
        // caches per (definition, parameters) is the same one a vif member access
        // resolves against (vif_named_body), so this agrees with `vif.sig` about
        // which interface it is.
        return ct.as<slang::ast::VirtualInterfaceType>().iface.body.getDefinition().name;
    }
    if (ct.isCHandle()) {
        // LRM 6.14: an opaque pointer. The type is the only name it has.
        return "chandle";
    }
    if (ct.isEvent()) {
        return "event";
    }
    return std::nullopt;
}

// The `%p` text of a handle value `v`: `null` when the handle word is zero, else
// `name`. A select over two string constants, so nothing dereferences the handle
// and there is no branch to build. Zero is `null` for all five reference types --
// a class handle, an event and a chandle by Table 7-1's default, a virtual
// interface because the handle is the address of an instance's context record.
ir::Index Lowerer::handle_p_render(ir::Index v, std::string_view name, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref   u64       = make_int_type(64, false);
    const ir::Index null      = b.constant(module_.pool.put_int(u64, 0), l);
    const ir::Index is_null   = b.binary(hir::Inst::Tag::Eq, v, null, l);
    const ir::Index null_text = b.constant(string_value_ref("null"), l);
    const ir::Index name_text = b.constant(string_value_ref(name), l);
    return b.select(is_null, null_text, name_text, l);
}

// A `%p` element that is already an rvalue: one of the four named singular
// cases, else the per-element leaf rules that close LRM 21.2.1.6's list. An
// integral leaf prints "as [it] would unformatted", i.e. minimal decimal signed
// with the operand's own signedness (21.2.1.1); a real the same way (%g, note
// 26); a string "as a string enclosed in quotes".
void Lowerer::expand_p_scalar(ir::Index                v,
                              const slang::ast::Type&  sty,
                              std::string&             frag,
                              std::vector<ir::FmtArg>& args,
                              hir::Builder&            b,
                              ir::SourceLoc            l) {
    if (expand_p_packed(v, sty, frag, args, b, l)) {
        return;
    }
    const ir::Ref lty = lower_type(sty);
    if (module_.pool.is_float(lty)) {
        frag += "%g";
    } else if (value_cat(lty) == ValueCat::string) {
        // The clause says a string operand prints "enclosed in quotes", and
        // that is also how a queue's string elements already print.
        frag += "\"%s\"";
    } else if (!sty.isIntegral()) {
        const ir::Ref cl = lower_type(sty);
        if (const std::optional<std::string_view> hn = handle_p_name(sty.getCanonicalType())) {
            // A handle. LRM 21.2.1.6 REQUIRES this to print -- "a chandle, class
            // handle, interface class handle, event, or virtual interface shall
            // print its value in an implementation-dependent format, except that
            // a null handle value shall print the word null" -- but the clause
            // otherwise describes %p over aggregate VALUES, and a handle is not
            // one. So the non-null form is ours to pick, and this is the choice,
            // recorded in docs/TODO.md:
            //
            //   a null handle prints `null`; any other prints the NAME of what it
            //   points at -- a class name, an interface definition name, or the
            //   type's own name for a chandle / event, which have no other.
            //
            // One rule at every depth -- a direct %p operand, a struct member, a
            // queue element -- which is what makes it cycle-safe by construction.
            // Expanding a class object's properties instead is more informative
            // and is what Verilator does for a DIRECT operand, but it needs a
            // depth cap or a visited set the LRM does not define, and UVM's object
            // graphs are cyclic (uvm_component holds m_parent and m_children, so
            // `%p` on one would not terminate). Verilator is itself inconsistent
            // here -- it expands a direct operand but prints the type name for a
            // handle inside a container -- so there is no reference behaviour to
            // match, only a decision to make.
            //
            // A virtual interface could instead print the hierarchical path of the
            // instance the handle names, which is genuinely more informative. It
            // is rejected for two reasons: it is instance IDENTITY where the class
            // arm prints a TYPE, so the five reference types would stop agreeing
            // with each other; and the handle is a context-record address with no
            // runtime address -> path table behind it, so a path would take a
            // compare chain over every elaborated instance of the definition,
            // emitted per %p. A raw pointer value is rejected outright: it is
            // unstable across runs, which makes it useless in a golden file.
            //
            // TODO: expand the properties of a DIRECT class-handle %p operand (the
            // one depth where a cycle cannot be reached in one step), leaving
            // nested handles as names.
            frag += "%s";
            args.push_back({ handle_p_render(v, *hn, b, l), false });
            return;
        }
        if (is_handle_ref(cl) || is_agg_abi_ref(cl)) {
            // TODO: %p of a container or aggregate ELEMENT. 21.2.1.6 recurses
            // into one, but the runtime renderer works from a flat element
            // descriptor (one integral / real / string per element), so a nested
            // container has no image to hand it. Reported here rather than
            // falling into the case below, whose reason is different.
            unsupported("%p of a container or aggregate element is not supported");
        }
        // Not one of the five reference types and not an aggregate, so there is
        // neither a value nor a name to print. Nothing in the language reaches
        // here today -- the `null` literal has no lowered type at all and dies
        // earlier, in lower_type -- so this is the backstop, named by type so a
        // future arrival is identifiable from the diagnostic alone.
        unsupported("%p of a value of type '" + sty.toString() + "' is not supported");
    } else {
        frag += "%0d";
    }
    args.push_back({ v, sty.isSigned() });
}

// `sty`, when non-null, is the slang type matching `ty`; it is threaded down so
// a nested tagged union / packed struct / plain union / enum leaf can be
// rendered per LRM 21.2.1.6 (none of which `ir::Type` can distinguish). Null
// only where the slang type is genuinely unavailable, which falls back to the
// plain integral leaf.
void Lowerer::expand_p_lvalue(ir::Place                lv,
                              ir::Ref                  ty,
                              const slang::ast::Type*  sty,
                              std::string&             frag,
                              std::vector<ir::FmtArg>& args,
                              hir::Builder&            b,
                              ir::SourceLoc            l) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
    if (t.kind == ir::Type::Kind::UnpackedArray) {
        const slang::ast::Type* est =
          sty != nullptr ? &sty->getCanonicalType().as<slang::ast::FixedSizeUnpackedArrayType>().elementType
                         : nullptr;
        frag += "'{";
        const uint32_t n = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
        for (uint32_t k = 0; k < n; ++k) {
            if (k != 0) {
                frag += ", ";
            }
            const int32_t coord =
              t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
            const ir::Index idx = b.constant(
              module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(static_cast<int64_t>(coord))), l);
            expand_p_lvalue(b.elem_select(lv, idx, ty, l), t.element, est, frag, args, b, l);
        }
        frag += "}";
        return;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        // `'{field:val, ...}` — LRM 21.2.1.6 requires the member names for an
        // unpacked struct ("an assignment pattern with named elements"); only the
        // white space between them is implementation-defined (docs/LRM_NOTES.md, note 32).
        frag += "'{";
        const auto fields = module_.pool.struct_fields(t.fields_id);
        // Field order is declaration order on both sides, so the slang members
        // line up with the lowered field table index for index.
        std::vector<const slang::ast::Type*> mts;
        if (sty != nullptr) {
            for (const auto& f : static_cast<const Scope&>(
                   sty->getCanonicalType().as<slang::ast::UnpackedStructType>())
                                   .membersOfType<FieldSymbol>()) {
                mts.push_back(&f.getType());
            }
        }
        for (uint32_t i = 0; i < fields.size(); ++i) {
            if (i != 0) {
                frag += ", ";
            }
            frag += module_.pool.field_name(fields[i]);
            frag += ':';
            expand_p_lvalue(b.member_select(lv, i, ty, l), fields[i].type,
                            i < mts.size() ? mts[i] : nullptr, frag, args, b, l);
        }
        frag += "}";
        return;
    }
    if (t.kind == ir::Type::Kind::Queue || t.kind == ir::Type::Kind::DynArray) {
        // A queue / dynamic-array leaf renders over its live element count (LRM
        // 21.2.1.6), spliced in as a `%s` string argument. The runtime formatter
        // does it from a flat descriptor, which covers exactly a single-word
        // integral, a real and a string element; everything else -- an aggregate
        // or nested container (no flat image), an element wider than one word (the
        // runtime extraction is single-word), and a tagged union (the descriptor
        // carries no member names) -- renders through the loop here, where each
        // element goes through the ordinary aggregate expansion.
        frag += "%s";
        const slang::ast::Type* est = sty != nullptr ? sty->getCanonicalType().getArrayElementType() : nullptr;
        // A handle element -- class, chandle, event or virtual interface -- is a
        // 64-bit word, so the flat runtime formatter would take it and print the
        // pointer. It has a name to print instead (handle_p_render), but only the
        // frontend knows it, so route it through the loop like any other element
        // the descriptor cannot describe. A class handle is decidable from the IR
        // type; a chandle is a plain unsigned 64-bit int there and only the AST
        // tells it apart, so both tests are needed.
        const bool              elem_is_handle =
          std::get<ir::Type>(module_.pool.get(t.element)).kind == ir::Type::Kind::Class ||
          (est != nullptr && handle_p_name(est->getCanonicalType()).has_value());
        const bool              loop_render = value_cat(t.element) != ValueCat::scalar ||
                                              module_.pool.layout(t.element).width > 64 ||
                                              elem_is_handle ||
                                              (est != nullptr && est->isTaggedUnion());
        if (loop_render && value_cat(t.element) != ValueCat::string) {
            args.push_back({ build_container_p_string(lv, ty, t, sty, b, l), false });
            return;
        }
        // What is left is exactly what the flat descriptor describes: a scalar
        // of one word or less, a real, or a string.
        args.push_back({ b.container_fmt_p(lv, ty, l), false });
        return;
    }
    if (t.kind == ir::Type::Kind::Assoc) {
        // An associative-array leaf renders over its live entries in ascending
        // key order, spliced in as a `%s` string argument like a queue's. It
        // cannot use the flat runtime formatter at all: that addresses an element
        // as `base + i*stride`, which a keyed table has no answer for, and the
        // ordered walk exists only as the four-call rt_assoc_first / next ABI.
        // So it takes the same IR-loop render a container with a non-flat element
        // already takes -- see build_assoc_p_string.
        frag += "%s";
        args.push_back({ build_assoc_p_string(lv, ty, t, sty, b, l), false });
        return;
    }
    if (value_cat(ty) != ValueCat::scalar && value_cat(ty) != ValueCat::string) {
        // Every managed container has an arm above, so what reaches here is a
        // handle with no aggregate value to render at all.
        unsupported("%p of a handle aggregate leaf is not supported");
    }
    // A singular leaf. With the slang type in hand this may still be one of LRM
    // 21.2.1.6's named cases (a nested tagged union, packed struct, plain union,
    // or enum); otherwise it is an integral / real / string leaf.
    const ir::Index v = b.load(lv, l);
    if (sty != nullptr) {
        expand_p_scalar(v, *sty, frag, args, b, l);
        return;
    }
    frag += module_.pool.is_float(ty) ? "%g" : value_cat(ty) == ValueCat::string ? "\"%s\"" : "%0d";
    // No slang type: a leaf the walk could not name, which prints as an unsigned number.
    args.push_back({ v, false });
}

// `%p` of a container whose element is an aggregate or a nested container, as a
// string value (LRM 21.2.1.6's `'{e0, e1, ...}` over the live element count).
//
// The runtime formatter renders an element from a flat descriptor (width, domain,
// stride), which an unpacked struct / array or a nested handle simply does not
// have -- and the frontend cannot unroll a runtime length the way it unrolls a
// fixed array. So the render is a loop built here: each element goes through the
// ORDINARY aggregate expansion (so member names, nested arrays, tagged unions and
// string leaves all render exactly as they do outside a container) into one
// $sformatf, and the pieces concatenate into a string cell.
ir::Index Lowerer::build_container_p_string(ir::Place               lv,
                                            ir::Ref                 ty,
                                            const ir::Type&         t,
                                            const slang::ast::Type* sty,
                                            hir::Builder&           b,
                                            ir::SourceLoc           l) {
    using T                           = hir::Inst::Tag;
    const slang::ast::Type* est       = sty != nullptr ? sty->getCanonicalType().getArrayElementType() : nullptr;
    const ir::Ref           i32       = make_int_type(32, false);
    const TempCell          out       = make_temp_cell(module_.pool.string_type, "pstr");
    const TempCell          idx       = make_temp_cell(i32, "pstr_idx");
    const TempCell          bound     = make_temp_cell(i32, "pstr_n");
    const auto              str_const = [&](std::string_view s) { return b.constant(string_value_ref(s), l); };
    const auto              append    = [&](ir::Index piece) {
        const std::array<ir::Index, 2> parts{ b.load(out.lv(b, l), l), piece };
        const ir::Place                dst    = out.lv(b, l);
        const ir::Index                joined = b.concat(parts, l);
        b.assign(dst, joined, l);
    };

    const ir::Place out_lv = out.lv(b, l);
    const ir::Index open   = str_const("'{");
    b.assign(out_lv, open, l);
    const ir::Place bound_lv = bound.lv(b, l);
    const ir::Index count    = b.convert(b.container_size(lv, l), i32, true, l);
    b.assign(bound_lv, count, l);
    const ir::Place idx_lv   = idx.lv(b, l);
    const ir::Index idx_init = b.constant(module_.pool.put_int(i32, 0), l);
    b.assign(idx_lv, idx_init, l);

    b.open_region();
    const ir::Index      cur  = b.load(idx.lv(b, l), l);
    const ir::Index      lim  = b.load(bound.lv(b, l), l);
    const ir::Index      pred = b.binary(T::SLt, cur, lim, l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    const ir::Index k = b.load(idx.lv(b, l), l);
    b.open_region();
    append(str_const(", "));
    const ir::ExtraSlice sep_r = b.close_region();
    b.open_region();
    const ir::ExtraSlice nosep_r = b.close_region();
    b.cond(b.binary(T::Ne, k, b.constant(module_.pool.put_int(i32, 0), l), l), sep_r, nosep_r, l);
    std::string            efrag;
    std::vector<ir::FmtArg> eargs;
    expand_p_lvalue(b.elem_select(lv, k, ty, l), t.element, est, efrag, eargs, b, l);
    append(b.sformatf(efrag, eargs, l));
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Place slot = idx.lv(b, l);
    const ir::Index sc   = b.load(idx.lv(b, l), l);
    const ir::Index one  = b.constant(module_.pool.put_int(i32, 1), l);
    const ir::Index next = b.binary(T::Add, sc, one, l);
    b.assign(slot, next, l);
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
    append(str_const("}"));
    return b.load(out.lv(b, l), l);
}

// `%p` of an associative array, as a string value: `'{k0:v0, k1:v1, ...}` over
// the live entries in ascending key order (LRM 7.9.3's traversal order, which
// 7.8.5 defines for integral and string keys and leaves implementation-defined
// for the rest -- see docs/design/containers.md).
//
// Structurally build_container_p_string with the index space replaced by a key
// walk: assoc_traverse(First) seeds, assoc_traverse(Next) advances, assoc_select
// reads the entry -- exactly the shape lower_foreach_assoc_dim already uses for
// `foreach`. That key walk is also why this cannot be a runtime formatter the way
// a queue of flat elements is: a stored key is an order-preserving byte span and
// has to be DENORMALIZED into a typed cell before it can be printed, which lives
// in the backend's AssocFirst / AssocNext lowering, and a struct value or nested
// container then renders through the ordinary aggregate expansion.
ir::Index Lowerer::build_assoc_p_string(ir::Place               lv,
                                        ir::Ref                 ty,
                                        const ir::Type&         t,
                                        const slang::ast::Type* sty,
                                        hir::Builder&           b,
                                        ir::SourceLoc           l) {
    using Step = hir::Builder::AssocStep;
    const slang::ast::AssociativeArrayType* ast =
      sty != nullptr ? &sty->getCanonicalType().as<slang::ast::AssociativeArrayType>() : nullptr;
    const slang::ast::Type* est = ast != nullptr ? &ast->elementType : nullptr;
    // A wildcard `[*]` index has no slang index type, and its lowered key is a
    // synthetic u64 placeholder, so it renders as a plain integral key.
    const slang::ast::Type* kst = ast != nullptr ? ast->indexType : nullptr;
    const ir::Ref           kr        = t.right != 0 ? make_int_type(64, false) : static_cast<ir::Ref>(t.fields_id);
    const ir::Ref           bit1      = make_int_type(1, false);
    const TempCell out  = make_temp_cell(module_.pool.string_type, "pstr");
    const TempCell key  = make_temp_cell(kr, "pkey");
    const TempCell ok   = make_temp_cell(bit1, "pstr_ok");
    const TempCell more = make_temp_cell(bit1, "pstr_more");
    const auto     str_const = [&](std::string_view s) { return b.constant(string_value_ref(s), l); };
    const auto              append    = [&](ir::Index piece) {
        const std::array<ir::Index, 2> parts{ b.load(out.lv(b, l), l), piece };
        const ir::Place                dst    = out.lv(b, l);
        const ir::Index                joined = b.concat(parts, l);
        b.assign(dst, joined, l);
    };
    const ir::Place out_lv = out.lv(b, l);
    const ir::Index open   = str_const("'{");
    b.assign(out_lv, open, l);
    // `more` is "an entry has already been emitted", i.e. the separator flag. A
    // key walk has no index to compare against zero the way the queue loop does.
    const ir::Place more_lv   = more.lv(b, l);
    const ir::Index more_zero = b.constant(module_.pool.put_int(bit1, 0), l);
    b.assign(more_lv, more_zero, l);
    const ir::Place ok_lv    = ok.lv(b, l);
    const ir::Index ok_first = b.convert(b.assoc_traverse(lv, key.lv(b, l), Step::First, ty, l), bit1, false, l);
    b.assign(ok_lv, ok_first, l);

    b.open_region();
    const ir::Index      pred = b.load(ok.lv(b, l), l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    b.open_region();
    append(str_const(", "));
    const ir::ExtraSlice sep_r = b.close_region();
    b.open_region();
    const ir::ExtraSlice nosep_r = b.close_region();
    b.cond(b.load(more.lv(b, l), l), sep_r, nosep_r, l);
    const ir::Place more_set_lv = more.lv(b, l);
    const ir::Index more_one    = b.constant(module_.pool.put_int(bit1, 1), l);
    b.assign(more_set_lv, more_one, l);
    std::string            efrag;
    std::vector<ir::FmtArg> eargs;
    // The key prints by the same leaf rules as any other %p element, so an enum
    // key prints its name and a string key prints quoted. An unpacked struct /
    // fixed array key has no plane value to Load, so it renders through the
    // ordinary aggregate %p expansion instead: expand_p_scalar assumes a packed
    // value and crashes (a slang assertion, casting an unpacked struct's type as
    // packed) on anything else. A bare queue / dynamic-array / associative-array
    // key (P2/P3) is left on the scalar path, which refuses it the same way a
    // container-typed VALUE element already is -- expand_p_lvalue's container
    // renderer works from a flat element descriptor a nested container has no
    // image for (existing TODO, expand_p_scalar), a limitation orthogonal to
    // which types are legal KEYS.
    if (kst == nullptr) {
        efrag += "%0d";
        // A wildcard index (`[*]`) has no slang type; its keys are unsigned.
        eargs.push_back({ b.load(key.lv(b, l), l), false });
    } else if (is_agg_abi_ref(kr)) {
        expand_p_lvalue(key.lv(b, l), kr, kst, efrag, eargs, b, l);
    } else {
        expand_p_scalar(b.load(key.lv(b, l), l), *kst, efrag, eargs, b, l);
    }
    efrag += ':';
    expand_p_lvalue(b.assoc_select(lv, read(key.lv(b, l), kr, b, l), ty, l), t.element, est, efrag, eargs, b, l);
    append(b.sformatf(efrag, eargs, l));
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Place ok_step_lv = ok.lv(b, l);
    const ir::Index ok_next    = b.convert(b.assoc_traverse(lv, key.lv(b, l), Step::Next, ty, l), bit1, false, l);
    b.assign(ok_step_lv, ok_next, l);
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
    append(str_const("}"));
    return b.load(out.lv(b, l), l);
}

// Offset AND length of the first `%p` / `%0p` in `fmt` that is a real conversion,
// skipping any `%%` escape. `%%p` is a literal percent followed by the letter p, so
// its `%p` substring must not be spliced over — doing so both corrupts the escape
// and leaves the actual specifier behind for the runtime formatter to reject.
// Fragments already spliced for earlier `%p` args never contain a bare `%p`, so
// scanning from the start always lands on the pending one.
//
// The length is returned rather than assumed because the token is 2 characters for
// `%p` and 3 for the `%0p` shorter form; splicing a fixed 2 over the latter would
// leave a stray `p` in the output.
std::pair<size_t, size_t> Lowerer::find_p_spec(std::string_view fmt) {
    for (size_t i = 0; i + 1 < fmt.size(); ++i) {
        if (fmt[i] != '%') {
            continue;
        }
        if (fmt[i + 1] == '%') {
            ++i; // consume the escape, so its second % cannot start a match
            continue;
        }
        const clotho::FormatSpec spec = clotho::parse_format_spec(fmt.substr(i + 1));
        if (spec.ok && spec.conv == 'p') {
            return { i, 1 + spec.len };
        }
    }
    return { std::string::npos, 0 };
}

// `lead_text` is format text that is not one of `format_args`: the constant a
// $sformat / $sformatf format expression folded to (see const_format_text).
// It is consumed exactly as a string-literal argument would be, so a folded
// format gets the same specifier validation, %m / %l splicing and %p
// expansion, and queues its specifiers for the value args that follow.
void Lowerer::build_format(std::span<const Expression* const> format_args,
                           std::string&                       fmt,
                           std::vector<ir::FmtArg>&           args,
                           hir::Builder&                      b,
                           char                               default_conv,
                           std::string_view                   lead_text,
                           bool                               monitor) {
    // Conversions (lowercase) of specifiers seen but not yet matched to a value
    // arg, in order (FIFO). Needed so a `%t` argument can be scaled to ticks and a
    // string object checked against %s. A conversion that brings its own argument
    // (`%m` inside an instance) waits in line like the rest, and `bind` hands that
    // argument over the moment everything ahead of it has been matched.
    std::vector<PendingSpec> pending;
    size_t                   next = 0; // front of `pending`
    const auto               bind = [&] {
        while (next < pending.size() && pending[next].bound != ir::kNoIndex) {
            args.push_back(ir::FmtArg{ pending[next++].bound });
        }
    };

    if (!lead_text.empty()) {
        append_format_literal(fmt, lead_text, pending, b);
    }
    for (const Expression* arg : format_args) {
        bind();
        if (arg->kind == ExpressionKind::EmptyArgument) {
            // An empty argument (adjacent commas) displays one space
            // (LRM §21.2.1).
            fmt += ' ';
            continue;
        }
        // A string-literal argument (SV-style) contributes format text, even
        // when width-converted; unwrap conversions to see the literal. A
        // literal that an earlier specifier is still waiting on is a value
        // argument instead ($display("%s", "hi") prints hi).
        const Expression* lit = arg;
        while (lit->kind == ExpressionKind::Conversion) {
            lit = &lit->as<ConversionExpression>().operand();
        }
        if (lit->kind == ExpressionKind::StringLiteral && next >= pending.size()) {
            append_format_literal(fmt, lit->as<StringLiteral>().getValue(), pending, b);
        } else {
            // A monitor ignores a change of the time functions alone (LRM 21.2.2),
            // and only a bare call is one: `$time + 1` is an ordinary expression.
            bool is_time = false;
            if (monitor && lit->kind == ExpressionKind::Call && lit->as<CallExpression>().isSystemCall()) {
                const std::string_view callee = lit->as<CallExpression>().getSubroutineName();
                is_time                       = callee == "$time" || callee == "$stime" || callee == "$realtime";
            }
            const bool str   = is_string_expr(*arg);
            const bool bytes = arg->type->isByteArray();
            const bool fl    = arg->type->isFloating();
            char       conv  = str || bytes ? 's' : (fl ? 'g' : default_conv);
            if (next < pending.size()) {
                conv = pending[next++].conv; // consumed by an earlier specifier
            } else if (fl) {
                // Bare real: the "default decimal format" (LRM §21.2.1.1)
                // is unpinned for reals; %#g (6 significant digits,
                // trailing zeros kept) matches iverilog byte for byte.
                fmt += "%#g";
            } else {
                // Bare value default: the task's radix, auto-sized; a string or an
                // array of byte formats as a string (LRM §21.2.1.1).
                fmt += '%';
                fmt += conv;
            }
            if (conv == 'p') {
                // Expand the aggregate operand into `'{...}` text plus a per-leaf
                // value spec (LRM §21.2.1.6), splicing it in place of the `%p`
                // token. The leaf args are pushed here, in the same order the
                // spliced specs appear, so positional matching stays correct.
                std::string frag;
                const size_t first = args.size();
                expand_p_arg(*arg, frag, args, b);
                for (size_t k = first; k < args.size(); ++k) {
                    args[k].is_time = is_time;
                }
                const auto [pos, len] = find_p_spec(fmt);
                if (pos != std::string::npos) {
                    fmt.replace(pos, len, frag);
                }
                continue;
            }
            if (str && conv != 's') {
                // TODO: %d/%h/... of a string object (would need the packed
                // reinterpretation of its characters).
                unsupported("a string argument to $display/$write requires %s");
            }
            const ir::SourceLoc al = loc(*arg);
            const bool          real_conv =
              conv == 'e' || conv == 'E' || conv == 'f' || conv == 'F' || conv == 'g' || conv == 'G';
            ir::Index v = bytes && conv == 's' ? byte_array_string(*arg, b) : lower_expr(*arg, b);
            // Whether the decimal conversions print `v` as a signed number: the
            // argument's own signedness, unless it is converted below.
            bool v_signed = arg->type->isSigned();
            // A class or event handle formats as its object's identity number, not
            // as its address, which differs from run to run. (%p prints a handle by
            // name and went the other way above.)
            if (const slang::ast::Type& at = arg->type->getCanonicalType(); at.isClass() || at.isEvent()) {
                v        = b.handle_identity(v, al);
                v_signed = false;
            }
            if (fl && !real_conv) {
                switch (conv) {
                    case 'd':
                    case 'h':
                    case 'x': // check_specifier keeps %x/%X as a hex alias
                    case 'o':
                    case 'b':
                    case 'c':
                        // A real under %d/%h/%x/%o/%b/%c prints its rounded
                        // integer value in the requested base: Table 21-1
                        // gives these specifiers a common integral operand,
                        // and a real argument converts to that operand by the
                        // LRM 6.12.1 real-to-integer rule (round half away
                        // from zero). Only the base differs, so width/zero-padding/sign stay on
                        // the shared integer path below, and %c takes the low
                        // 8 bits as it does of any integer. Signed 64-bit keeps
                        // negatives printing as two's complement (matches
                        // iverilog: -3.7 under %h is fffffffffffffffc, 65.6
                        // under %c is B).
                        v        = b.float_cvt(hir::Inst::Tag::FtoI, v, make_int_type(64, false), al);
                        v_signed = true;
                        break;
                    case 't':
                        break; // scale_to_ticks below has the real path
                    case 'u':
                    case 'z': {
                        // LRM 21.2.1.1: %u / %z transfer the 2-value / 4-value
                        // binary representation of the specified data, which
                        // for a real is its IEEE 754 bit pattern (64 bits, 32
                        // for a shortreal) with no unknown bits.
                        const uint32_t bits = arg->type->getBitWidth();
                        v                   = b.float_cvt(hir::Inst::Tag::FBitcast, v, make_int_type(bits, false), al);
                        v_signed            = false;
                        break;
                    }
                    default:
                        unsupported(std::string("%") + conv + " with a real argument is not supported");
                }
            } else if (!fl && real_conv) {
                // An integral argument under %e/%f/%g converts to real
                // (LRM 6.12.1) so the runtime formats one representation.
                v = b.float_cvt(
                  arg->type->isSigned() ? hir::Inst::Tag::SItoF : hir::Inst::Tag::UItoF, v, module_.pool.real_type, al);
            }
            if (conv == 't') {
                // The scaled tick count is a 64-bit value with the operand's own sign
                // (scale_to_ticks); a real operand's count is signed.
                v        = scale_to_ticks(*arg, v, b);
                v_signed = fl || arg->type->isSigned();
            }
            args.push_back({ v, v_signed, is_time });
        }
    }
    bind();
    if (next < pending.size()) {
        unsupported("display format has more format specifiers than arguments (LRM 21.2.1.1)");
    }
}

// Match a display-family task name against `base` plus an optional radix
// suffix ($displayb / $writeh / ...); returns the bare-argument default
// conversion ('d' for the plain name, the suffix's radix otherwise) or 0
// when the name does not match (LRM §21.2.1.1).
char Lowerer::display_radix(std::string_view name, std::string_view base) {
    if (!name.starts_with(base)) {
        return 0;
    }
    const std::string_view rest = name.substr(base.size());
    if (rest.empty()) {
        return 'd';
    }
    if (rest == "b" || rest == "o" || rest == "h") {
        return rest[0];
    }
    return 0;
}

// Lower $display / $write: format the arguments and write to standard output.
// Build the $display-style message from `msg_args` and emit a severity report
// (LRM 20.10 / 16.3) at `level`. Non-terminating; $fatal adds a finish after.
void Lowerer::emit_severity(ir::Severity                       level,
                            const std::string&                 banner,
                            std::span<const Expression* const> msg_args,
                            const CallExpression&              call,
                            hir::Builder&                      b) {
    std::string            fmt;
    std::vector<ir::FmtArg> args;
    build_format(msg_args, fmt, args, b);
    emit_report(b, static_cast<uint32_t>(level), banner, fmt, args, loc(call));
}

// Lower a severity system task: $info / $warning / $error / $fatal (LRM
// 20.10). Each renders an optional $display-style message tail. $fatal's first
// argument is the $finish verbosity level (a constant 0/1/2), the rest the
// message; it reports, then terminates via $finish(level).
void Lowerer::lower_severity_task(const CallExpression& call, std::string_view name, hir::Builder& b) {
    const std::string banner = banner_at(call.sourceRange.start());
    const auto        args   = call.arguments();
    if (name == "$fatal") {
        uint32_t                           level = 1;
        std::span<const Expression* const> msg   = args;
        if (!args.empty()) {
            const slang::ConstantValue cv = fold_const(*args[0], Fold::Required);
            if (cv.isInteger()) {
                level = cv.integer().as<uint32_t>().value_or(1);
            }
            msg = args.subspan(1);
        }
        emit_severity(ir::Severity::Fatal, banner, msg, call, b);
        b.finish(finish_banner(call, "$fatal"), level, loc(call));
        return;
    }
    const ir::Severity sev = name == "$info"      ? ir::Severity::Info
                             : name == "$warning" ? ir::Severity::Warning
                                                  : ir::Severity::Error;
    emit_severity(sev, banner, args, call, b);
}

void Lowerer::lower_display(const CallExpression& call, bool newline, hir::Builder& b, char default_conv) {
    std::string            fmt;
    std::vector<ir::FmtArg> args;
    build_format(call.arguments(), fmt, args, b, default_conv);
    b.display(fmt, newline, args, loc(call));
}

// Lower $strobe / $strobeb / $strobeo / $strobeh (LRM 21.2.2): unlike
// $display, the argument list is not evaluated here — it is compiled into
// a synthesized task (build_strobe_body) whose body evaluates it, run once
// at the Postponed region of the current time step (LRM: "That time is the
// end of the current simulation time, when all the simulation events have
// occurred for that simulation time, just before simulation time is
// advanced"). The call site just pends that task.
void Lowerer::lower_strobe(const CallExpression& call, hir::Builder& b, char default_conv, bool fd_arg) {
    const ir::FunctionId fid =
      build_deferred_body(call.arguments(), default_conv, loc(call), fd_arg, /*monitor=*/false);
    b.strobe_pend(fid, loc(call));
}

// Lower $monitor / $monitorb/o/h and $fmonitor (LRM 21.2.2): register a single
// persistent monitor. Unlike $strobe (fire-once), the monitor body re-runs at
// the Postponed region of EVERY subsequent time step and prints only when an
// argument value changed, a bare $time / $stime / $realtime argument excepted
// (runtime change-detection, rt_monitor_emit). A new
// $monitor replaces the previous; $monitoron/$monitoroff enable/disable.
void Lowerer::lower_monitor(const CallExpression& call, hir::Builder& b, char default_conv, bool fd_arg) {
    // LRM 21.2.3: a list is set up by a call "with one or more arguments". A call
    // without any (for $fmonitor, without one after the descriptor) leaves the
    // active list as it is.
    if (call.arguments().size() == (fd_arg ? 1u : 0u)) {
        return;
    }
    const ir::FunctionId fid =
      build_deferred_body(call.arguments(), default_conv, loc(call), fd_arg, /*monitor=*/true);
    b.monitor_set(fid, loc(call));
}

// Lower $fdisplay / $fwrite (LRM §21.3.3): the first argument is the
// destination descriptor (an MCD or FD); the rest form the message.
void Lowerer::lower_fdisplay(const CallExpression& call, bool newline, hir::Builder& b, char default_conv) {
    const auto args_in = call.arguments();
    if (args_in.empty()) {
        internal_error("internal: $fdisplay / $fwrite requires a file-descriptor argument");
    }
    const ir::Index        fd = lower_expr(*args_in[0], b);
    std::string            fmt;
    std::vector<ir::FmtArg> args;
    build_format(args_in.subspan(1), fmt, args, b, default_conv);
    b.fdisplay(fd, fmt, newline, args, loc(call));
}

// The constant text of a $sformat / $sformatf format argument, when it has
// one. LRM §21.3.3 makes these two the exception to the literal-format rule
// ("The only exception is $sformat, whose second argument can be an
// expression of string data type"), but most formats that are not literals
// are still CONSTANT: the shape that motivated this is a concatenation of
// string literals (Accellera UVM uvm_phase.svh:1963 builds its jump-failure
// message that way), and a `localparam string` or a stringified macro is the
// same situation. Folding one recovers the whole compile-time path --
// specifier validation, %m / %l splicing, %p expansion, a baked format global
// -- and leaves nothing to parse at run time.
//
// A concatenation of string literals has type bit[N] (LRM 5.9), not string, so
// the folded value arrives as an integral whose bytes are the text.
// convertToStr() is slang's LRM 6.16 conversion: 8-bit chunks most
// significant first, a zero chunk dropped, and a short leading chunk when N is
// not a multiple of 8. That is the same rule rt_string_from_packed applies at
// run time, so a folded format and a computed one that hold the same bits
// agree. It also answers the leading/trailing NUL question outright: a NUL
// byte is not part of the string, so `{"ab", 8'h00, "cd"}` folds to "abcd".
std::optional<std::string> Lowerer::const_format_text(const Expression& e) {
    const slang::ConstantValue cv = fold_const(e, Fold::Runtime).convertToStr();
    if (!cv) {
        return std::nullopt;
    }
    return cv.str();
}

// The noun a refusal names an argument type by. Only the kinds a runtime
// format cannot describe reach here -- rt_arg carries exactly one integral,
// real or string value -- so the list is the complement of that.
std::string_view Lowerer::value_type_noun(const slang::ast::Type& t) {
    if (t.isUnpackedStruct()) {
        return "an unpacked struct";
    }
    if (t.isUnpackedUnion()) {
        return "an unpacked union";
    }
    if (t.isQueue()) {
        return "a queue";
    }
    if (t.isAssociativeArray()) {
        return "an associative array";
    }
    if (t.isDynamicallySizedArray()) {
        return "a dynamic array";
    }
    if (t.isUnpackedArray()) {
        return "a fixed unpacked array";
    }
    if (t.isClass()) {
        return "a class handle";
    }
    if (t.isCHandle()) {
        return "a chandle";
    }
    if (t.isEvent()) {
        return "an event";
    }
    if (t.isVirtualInterface()) {
        return "a virtual interface handle";
    }
    return "neither an integral, a real nor a string";
}

ir::Index Lowerer::byte_array_string(const Expression& e, hir::Builder& b) {
    const ir::SourceLoc l    = loc(e);
    const ir::Ref       ty   = lower_type(*e.type);
    const ir::Place     from = lower_agg_eq_operand(e, b);
    const TempCell      out  = make_temp_cell(module_.pool.string_type, "byte_text");
    const ir::Place     text = out.lv(b, l);
    b.assign(text, b.constant(string_value_ref(""), l), l);
    emit_elem_loop(from, ty, b, l, [&](ir::Place elem) {
        b.str_write(hir::Inst::Tag::StrAppendByte, out.lv(b, l), b.load(elem, l), l);
    });
    return b.load(out.lv(b, l), l);
}

// Lower the format expression and the value arguments of a $sformat /
// $sformatf whose format only exists at run time. Yields the format's string
// value; the value args are appended to `args` raw.
//
// Raw, because which specifier an argument will meet is not knowable here --
// that is the whole difference from build_format, which reads the conversion
// out of the format text and fixes the argument up in the IR (%t scaling, the
// real/integral conversion, %p expansion). All of that moves to the runtime
// renderer, which sees both at once; rt_fmt_dyn carries the one call-site fact
// it cannot derive, the tick multiplier.
//
// `first_pos` is the 1-based call-argument position of value_args[0], so a
// refusal can name the argument the user wrote.
ir::Index Lowerer::lower_dynamic_format(const Expression&                  fmt_expr,
                                        std::span<const Expression* const> value_args,
                                        size_t                             first_pos,
                                        std::vector<ir::FmtArg>&           args,
                                        hir::Builder&                      b,
                                        std::string_view                   who) {
    if (!is_string_expr(fmt_expr) && !fmt_expr.type->isIntegral()) {
        // slang admits any canBeStringLike format operand, which leaves one
        // shape with no conversion to format text here: a byte array (an
        // unpacked array of bytes), whose characters live one per element
        // rather than packed.
        // TODO: a byte-array / byte-queue $sformat format. It would lower as a
        // stream to a string (LRM 11.4.14) before reaching the renderer.
        unsupported(std::string(who) + " format is " + std::string(value_type_noun(fmt_expr.type->getCanonicalType())) +
                    "; a runtime format must be a string or a packed value (LRM 21.3.3)");
    }
    // A format that is not a `string` is still string-like: convert it by the
    // LRM 6.16 rule, exactly the conversion const_format_text applies to a
    // constant one, so the same source shape renders the same text whether or
    // not it folds.
    const ir::Index fv = is_string_expr(fmt_expr)
                           ? lower_expr(fmt_expr, b)
                           : b.unary(hir::Inst::Tag::StrFromPacked, lower_expr(fmt_expr, b), loc(fmt_expr));

    for (size_t k = 0; k < value_args.size(); ++k) {
        const Expression& arg = *value_args[k];
        const std::string at  = std::string(who) + " argument " + std::to_string(first_pos + k);
        if (arg.kind == ExpressionKind::EmptyArgument) {
            // An empty argument (adjacent commas) contributes a space to the
            // FORMAT (LRM 21.2.1), which only exists here when the format text
            // is known. With a runtime format there is nothing to contribute
            // to, and the argument consumes no specifier either.
            // TODO: an empty argument against a runtime format string. It
            // would need a per-argument "renders as a space, consumes no
            // specifier" marker in rt_arg for the renderer to honor.
            unsupported(at + " is empty, which a runtime format string cannot render: an "
                             "empty argument contributes format text, and there is no "
                             "format text here to contribute to");
        }
        const slang::ast::Type& ct = arg.type->getCanonicalType();
        if (!ct.isIntegral() && !ct.isFloating() && !ct.isString()) {
            // TODO: an aggregate or container argument against a runtime format
            // string. Clotho already has runtime container descriptors for %p
            // of a queue / dynamic array (hir::Inst::Tag::ContainerFmtP ->
            // rt_container_fmt_p), so a future version could pass a type
            // descriptor alongside each rt_arg and let the renderer walk the
            // value when it turns out to meet a %p. Refused rather than
            // approximated: rt_arg has no image of an aggregate at all, so the
            // alternative is silently wrong text.
            unsupported(at + " is " + std::string(value_type_noun(ct)) +
                        ", which a runtime format string cannot render: the runtime argument "
                        "descriptor carries one integral, real or string value, and with a "
                        "format that is not known until run time the frontend cannot tell "
                        "which specifier the argument will meet, so it cannot expand %p "
                        "either (LRM 21.2.1.6)");
        }
        args.push_back({ lower_expr(arg, b), arg.type->isSigned() });
    }
    return fv;
}

// Lower $sformat / $swrite (LRM §21.3.3): render the trailing arguments like
// $write and store the result into the destination string lvalue (the first
// argument). $swrite takes $write-style interleaved literals and values.
//
// $sformat's format is its second argument, and LRM §21.3.3 exempts it from
// the literal-format rule the rest of the format tasks obey. Three cases, in
// decreasing order of what is known: a literal, a constant expression (folded
// by const_format_text onto the same path), and a genuinely runtime string.
void Lowerer::lower_sformat(const CallExpression& call, bool is_sformat, hir::Builder& b, char default_conv) {
    const auto args = call.arguments();
    if (args.empty()) {
        internal_error("internal: $sformat / $swrite requires a destination string argument");
    }
    const ir::SourceLoc l      = loc(call);
    const Expression&   actual = unwrap_lvalue_elem(*args[0]);
    const ir::Ref       type   = text_temp_type(actual);
    // A string variable takes a string value, which holds no NUL (LRM 6.16). The text for
    // an integral target or an array of byte is written to a temporary as rendered.
    const AssignTarget       target = bind_target(actual, b);
    std::optional<ir::Place> text_temp;
    if (!actual.type->isString()) {
        text_temp = make_arg_temp(type, b, loc(actual));
    }
    std::string             fmt;
    std::vector<ir::FmtArg> values;
    const auto              format = [&] {
        if (text_temp) {
            b.sformat(*text_temp, fmt, values, l);
            write_task_result(target, b.load(*text_temp, l), b, l);
        } else {
            write_task_result(target, b.sformatf(fmt, values, l), b, l);
        }
    };
    if (!is_sformat) {
        build_format(args.subspan(1), fmt, values, b, default_conv);
        format();
        return;
    }
    if (args.size() < 2) {
        internal_error("internal: $sformat requires a format-string argument");
    }
    const Expression* lit = args[1];
    while (lit->kind == ExpressionKind::Conversion) {
        lit = &lit->as<ConversionExpression>().operand();
    }
    if (lit->kind == ExpressionKind::StringLiteral) {
        build_format(args.subspan(1), fmt, values, b, default_conv);
        format();
        return;
    }
    if (const std::optional<std::string> text = const_format_text(*args[1])) {
        build_format(args.subspan(2), fmt, values, b, default_conv, *text);
        format();
        return;
    }
    const ir::Index fv = lower_dynamic_format(*args[1], args.subspan(2), 3, values, b, "$sformat");
    if (text_temp) {
        b.sformat_dyn(*text_temp, fv, values, time_mul_, l);
        write_task_result(target, b.load(*text_temp, l), b, l);
    } else {
        write_task_result(target, b.sformatf_dyn(fv, values, time_mul_, l), b, l);
    }
}

// $fgets(str, fd) (LRM 21.3.4.2).
ir::Index Lowerer::lower_fgets(const Expression& actual, const Expression& fd_arg, hir::Builder& b, ir::SourceLoc l) {
    // TODO: a width that is not a whole number of bytes: the LRM does not say where the characters go.
    if (actual.type->isIntegral() && actual.type->getBitWidth() % 8 != 0) {
        unsupported(
          "$fgets into a target whose width is not a whole number of bytes is not supported (the LRM does not say "
          "where the characters go)");
    }
    const ir::Ref      type   = text_temp_type(actual);
    const AssignTarget target = bind_target(actual, b);
    const ir::Place    text   = make_arg_temp(type, b, loc(actual));
    // An array of byte bounds the read by its size, as a vector does.
    const uint32_t  limit = is_unpacked_array(actual)
                              ? ir::types::array_dim(std::get<ir::Type>(module_.pool.get(lower_type(*actual.type))))
                              : 0;
    const ir::Index fd    = lower_expr(fd_arg, b);
    const ir::Index read  = b.fgets(text, fd, limit, l);
    write_task_result_if_above(read, 0, target, text, b, l);
    return read;
}

// Lower $sformatf (LRM §21.3.3): render like $sformat but yield a new string
// value. Its format is the first argument and takes the same three cases.
ir::Index Lowerer::lower_sformatf(const CallExpression& call, hir::Builder& b) {
    const auto args = call.arguments();
    if (args.empty()) {
        internal_error("internal: $sformatf requires a format-string argument");
    }
    const Expression* lit = args[0];
    while (lit->kind == ExpressionKind::Conversion) {
        lit = &lit->as<ConversionExpression>().operand();
    }
    std::string            fmt;
    std::vector<ir::FmtArg> values;
    if (lit->kind == ExpressionKind::StringLiteral) {
        build_format(args, fmt, values, b);
        return b.sformatf(fmt, values, loc(call));
    }
    if (const std::optional<std::string> text = const_format_text(*args[0])) {
        build_format(args.subspan(1), fmt, values, b, 'd', *text);
        return b.sformatf(fmt, values, loc(call));
    }
    const ir::Index fv =
      lower_dynamic_format(*args[0], args.subspan(1), 2, values, b, "$sformatf");
    return b.sformatf_dyn(fv, values, time_mul_, loc(call));
}

} // namespace clotho::lower
