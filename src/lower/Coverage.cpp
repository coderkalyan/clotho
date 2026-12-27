// Covergroups: coverage model construction and sampling.

#include "lower/Lowerer.h"

#include <unordered_set>

namespace clotho::lower {

namespace {

// Whether an expression names a variable that a covergroup_expression may not (LRM 19.5):
// anything but a constant, a global or instance constant, or a non-ref covergroup argument.
struct CoverVariableScan : ASTVisitor<CoverVariableScan, VisitFlags::AllGood> {
    bool names_variable = false;

    void note(const Symbol& s) {
        if (s.kind == SymbolKind::Iterator) {
            return; // the `item` of a `with` expression (19.5.1.1)
        }
        if (const auto* arg = s.as_if<slang::ast::FormalArgumentSymbol>()) {
            names_variable = names_variable || arg->direction == slang::ast::ArgumentDirection::Ref;
        } else if (slang::ast::VariableSymbol::isKind(s.kind)) {
            names_variable =
              names_variable || !s.as<slang::ast::VariableSymbol>().flags.has(slang::ast::VariableFlags::Const);
        } else if (s.kind == SymbolKind::Net) {
            names_variable = true;
        }
    }
    void handle(const slang::ast::CallExpression& e) {
        // An array query or $bits does not evaluate its operand, so naming a variable
        // there leaves the call constant (LRM 20.6.2, 20.7).
        constexpr std::string_view kQueries[] = { "$bits",      "$size",       "$left",
                                                  "$right",     "$low",        "$high",
                                                  "$increment", "$dimensions", "$unpacked_dimensions",
                                                  "$typename" };
        if (e.isSystemCall() && std::ranges::contains(kQueries, e.getSubroutineName())) {
            return;
        }
        visitDefault(e);
    }
    void handle(const slang::ast::NamedValueExpression& e) {
        note(e.symbol);
    }
    void handle(const slang::ast::HierarchicalValueExpression& e) {
        note(e.symbol);
    }
    void handle(const slang::ast::MemberAccessExpression& e) {
        if (e.member.kind == SymbolKind::ClassProperty) {
            note(e.member);
        }
        visitDefault(e);
    }
};

// Peel implicit integral/floating conversions only, so an explicit cast keeps its own type (LRM 19.5.7).
const Expression& peel_implicit(const Expression& e) {
    const Expression* cur = &e;
    while (const auto* conv = cur->as_if<slang::ast::ConversionExpression>()) {
        const slang::ast::Type& from = conv->operand().type->getCanonicalType();
        if (!conv->isImplicit() || (!from.isIntegral() && !from.isFloating())) {
            break;
        }
        cur = &conv->operand();
    }
    return *cur;
}

// Return `r` when valid, otherwise keep `fallback` so a synthetic AST node
// never blanks out the enclosing definition item's diagnostic location.
slang::SourceRange valid_range(slang::SourceRange r, slang::SourceRange fallback) {
    return r.start() ? r : fallback;
}

slang::SourceRange loc_range(slang::SourceLocation loc, slang::SourceRange fallback) {
    return loc ? slang::SourceRange{ loc, loc } : fallback;
}

} // namespace

// Fold one covergroup expression to an integer, in the covergroup's own scope.
// LRM 19.5 lets a bin bound name a covergroup formal or an instance constant,
// which makes the bin SET a per-instance run-time quantity; those are refused
// (below), so everything legal that reaches here must fold, and one that does not
// is named rather than approximated. A bin bound, value or count is a
// covergroup_expression, which may not name a variable; the value of a coverage option
// is a plain expression, so a variable there is legal and merely unsupported.
int64_t Lowerer::cover_const(const Expression& e, const char* what, CoverExpr kind) {
    const Restore<slang::SourceRange> at(cur_range_, valid_range(e.sourceRange, cur_range_));
    const slang::ConstantValue cv = fold_const(e, Fold::Required);
    if (!cv.isInteger()) {
        if (kind == CoverExpr::Covergroup) {
            require_covergroup_expression(e, what);
        }
        // TODO: a non-constant bin bound or coverage option (LRM 19.5.1's
        // `bins good = {[low:high]}` over covergroup formals). It needs the bin
        // table built per instance at construction time -- see
        // docs/design/functional-coverage.md -- rather than folded into the static model.
        unsupported(E(113), std::string("a non-constant ") + what + " is not supported");
    }
    const std::optional<int64_t> n = cv.integer().as<int64_t>();
    if (!n.has_value()) {
        unsupported(E(114), std::string("a ") + what + " wider than 64 bits is not supported");
    }
    return *n;
}

void Lowerer::require_covergroup_expression(const Expression& e, const char* what) {
    const Restore<slang::SourceRange> at(cur_range_, valid_range(e.sourceRange, cur_range_));
    CoverVariableScan scan;
    e.visit(scan);
    if (scan.names_variable) {
        // LRM 19.5: "Only constant expressions (see 11.2.1), global and instance
        // constants (for an embedded covergroup, see 19.4 and 8.19), or non-ref
        // arguments to the covergroup are allowed to be used as variables in a
        // covergroup_expression."
        illegal(E(115),
                std::string("a ") + what +
                  " names a variable; a covergroup expression may use only constant expressions, global and "
                  "instance constants, or non-ref covergroup arguments (LRM 19.5)");
    }
}

// Fold one covergroup option expression to a string, in the covergroup's own scope.
// LRM 19.7 evaluates an instance option "at the time that the covergroup is
// instantiated", so a string the design computes at run time would have to be
// evaluated by the covergroup's constructor, which is the mechanism covergroup formals
// would use too (refused below). Everything that reaches here must fold.
std::string Lowerer::cover_const_string(const Expression& e, const char* what) {
    const Restore<slang::SourceRange> at(cur_range_, valid_range(e.sourceRange, cur_range_));
    const slang::ConstantValue cv = fold_const(e, Fold::Required);
    if (!cv.isString()) {
        unsupported(E(113), std::string("a non-constant ") + what + " is not supported");
    }
    return cv.str();
}

// The value space of a coverpoint type.
Lowerer::CoverSpace Lowerer::cover_space_of(const slang::ast::Type& t) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isError()) {
        unresolved_reference();
    }
    if (ct.isFloating()) {
        // TODO: coverpoints of real expressions (LRM 19.5, 2023). Real bins
        // partition a range into type_option.real_interval-wide intervals with
        // their own inclusive/exclusive naming -- a second bin algebra over
        // floats, not a widening of this one.
        unsupported(E(116), "a coverpoint of a real expression is not supported");
    }
    if (!ct.isIntegral()) {
        // slang refuses a coverpoint of any other type (LRM 19.5: "The data type shall be an
        // integral or real type").
        internal_error("internal: a coverpoint of a non-integral, non-real type reached lowering");
    }
    CoverSpace s;
    s.width     = ct.getBitWidth();
    s.is_signed = ct.isSigned();
    s.four      = ct.isFourState();
    if (s.width == 0 || s.width > 64) {
        // TODO: a coverpoint wider than 64 bits. The sampled value crosses the
        // runtime ABI as one word, and a bin range is a pair of them.
        unsupported(E(117), "a coverpoint wider than 64 bits is not supported");
    }
    const uint64_t ones = ~uint64_t{ 0 } >> (64 - s.width);
    s.max               = s.is_signed ? ones >> 1 : ones;
    s.min               = s.is_signed ? ~s.max : 0;
    s.cardinality       = CoverWide{ 1 } << s.width;
    return s;
}

// The low bits of `v` as the coverpoint's type holds them, extended to a word the way a
// sampled value is: with the sign for a signed coverpoint.
uint64_t Lowerer::cover_cast(uint64_t v, const CoverSpace& s) {
    if (s.width >= 64) {
        return v;
    }
    const uint64_t mask = (uint64_t{ 1 } << s.width) - 1;
    const bool     sign = s.is_signed && ((v >> (s.width - 1)) & 1) != 0;
    return sign ? v | ~mask : v & mask;
}

Lowerer::CoverBound Lowerer::cover_bound(const Expression& e, const char* what, const CoverSpace& s) {
    const Restore<slang::SourceRange> at(cur_range_, valid_range(e.sourceRange, cur_range_));
    // Beyond every coverpoint type on either side.
    constexpr CoverWide kFar = CoverWide{ 1 } << 66;
    // slang binds a range-list value as one assigned to the coverpoint's type, and 19.5.7
    // judges the value as written.
    const Expression*          written = &peel_implicit(e);
    const slang::ConstantValue cv = fold_const(*written, Fold::Required);
    if (cv.isInteger()) {
        const slang::SVInt& b   = cv.integer();
        CoverBound          out{ .is_signed = b.isSigned() };
        if (b.hasUnknown()) {
            out.unknown = true;
        } else if (b.isSigned() && b.isNegative()) {
            out.floor = b.getMinRepresentedBits() <= 64 ? static_cast<CoverWide>(*b.as<int64_t>()) : -kFar;
            out.ceil  = out.floor;
        } else {
            slang::SVInt magnitude = b;
            magnitude.setSigned(false);
            out.floor = b.getActiveBits() <= 64 ? static_cast<CoverWide>(*magnitude.as<uint64_t>()) : kFar;
            out.ceil  = out.floor;
        }
        return out;
    }
    if (cv.isReal() || cv.isShortReal()) {
        const double d   = cv.convertToReal().real();
        CoverBound   out{ .integer = false };
        if (std::isnan(d)) {
            out.unknown = true;
        } else {
            out.floor = static_cast<CoverWide>(std::clamp(std::floor(d), -0x1p66, 0x1p66));
            out.ceil  = static_cast<CoverWide>(std::clamp(std::ceil(d), -0x1p66, 0x1p66));
        }
        return out;
    }
    require_covergroup_expression(e, what);
    // TODO: a non-constant bin bound (LRM 19.5.1's `bins good = {[low:high]}` over
    // covergroup formals), which needs the bin table built per instance.
    unsupported(E(113), std::string("a non-constant ") + what + " is not supported");
}

// The warning 19.5.7 asks for where b does not take part as written. slang's own
// conversion warning covers the other such values, but not x or z bits, nor a negative
// value whose bits an unsigned coverpoint keeps.
void Lowerer::warn_bin_value(const Expression& e, const CoverBound& b, const CoverSpace& s) {
    const char* what = nullptr;
    if (b.unknown) {
        what = "a coverage bin value with x or z bits, and a range it bounds, takes no part in the bin";
    } else if (!s.is_signed && b.floor < 0 && -b.floor <= static_cast<CoverWide>(s.max / 2) + 1) {
        what = "a negative coverage bin value is not a value of an unsigned coverpoint and takes no part in the bin";
    } else {
        return;
    }
    report_once(Severity::Warning, W(2), std::string(what) + " (LRM 19.5.7)", to_source_span(e.sourceRange));
}

// The values of the coverpoint's type in the written range [lo, hi], a single value being
// the range from itself to itself (LRM 19.5.7). "b shall be statically cast to the
// effective type of e", and b takes part unchanged unless it is negative under an unsigned
// type, has x or z bits, or differs from the cast value "under normal comparison rules for
// ==", which with an unsigned side compares bit patterns: 8'hFF is -1 to a signed byte.
//
// An integer range with an unsigned end is one of bit patterns, as 11.8.1 makes a
// comparison with one unsigned operand. On a signed coverpoint an end the type holds
// stands for its pattern, whose upper half are the negative values, one above the largest
// pattern cuts the range there, and a negative one the type cannot hold leaves nothing
// (docs/LRM_NOTES.md 186). `$` is the type's own extreme in the type's order, so a range
// with it, like one between two signed ends or with a real end, is of values.
void Lowerer::cover_values_in_type(const CoverBound&            lo,
                                   const CoverBound&            hi,
                                   const CoverSpace&            s,
                                   std::vector<ir::CoverRange>& out) {
    if (lo.unknown || hi.unknown) {
        return;
    }
    const CoverWide top    = s.is_signed ? static_cast<CoverWide>(static_cast<int64_t>(s.max)) : s.max;
    const CoverWide bottom = s.is_signed ? static_cast<CoverWide>(static_cast<int64_t>(s.min)) : 0;
    const auto      push   = [&](CoverWide a, CoverWide b) {
        if (a <= b) {
            out.push_back({ static_cast<uint64_t>(a), static_cast<uint64_t>(b) });
        }
    };
    if (s.is_signed && lo.integer && hi.integer && !(lo.is_signed && hi.is_signed)) {
        const auto      pattern = [&](CoverWide v) { return v < 0 && v >= bottom ? v + s.cardinality : v; };
        const CoverWide a       = pattern(lo.ceil);
        const CoverWide b       = std::min(pattern(hi.floor), s.cardinality - 1);
        if (a < 0 || b < 0) {
            return;
        }
        push(a, std::min(b, top));
        push(std::max(a, top + 1) - s.cardinality, b - s.cardinality);
        return;
    }
    const auto value = [&](CoverWide v, bool b_signed) {
        return s.is_signed && !b_signed && v > top && v < s.cardinality ? v - s.cardinality : v;
    };
    push(std::max(value(lo.ceil, lo.is_signed), bottom), std::min(value(hi.floor, hi.is_signed), top));
}

// Ordering on the coverpoint's own value space: a signed coverpoint compares
// its bounds as two's-complement, an unsigned one as magnitudes. The runtime
// applies the same rule from rt_cover_point::is_signed.
bool Lowerer::cover_le(uint64_t a, uint64_t b, const CoverSpace& s) {
    return s.is_signed ? static_cast<int64_t>(a) <= static_cast<int64_t>(b) : a <= b;
}

// Render a value for a bin name, per LRM 19.5.1 ("bin names are
// binname[value]"). Signed coverpoints print signed, which is what a user
// reading the report expects of `bit signed [2:0]`.
std::string Lowerer::cover_val_str(uint64_t v, const CoverSpace& s) {
    return s.is_signed ? std::to_string(static_cast<int64_t>(v)) : std::to_string(v);
}

// One bin range list, expanded from a bins construct's covergroup_range_list.
// Every element is either a single value or an inclusive range; `$` resolves to
// the coverpoint type's extreme (LRM 19.5.1's "$ represents the maximum value").
// Only values of the coverpoint's type come out: LRM 19.5.7 drops a single value the
// type cannot hold, and intersects a range with what it can.
std::vector<ir::CoverRange> Lowerer::cover_ranges_of(const slang::ast::CoverageBinSymbol& bin,
                                                     const CoverSpace&                    space) {
    std::vector<ir::CoverRange> out;
    for (const Expression* e : bin.getValues()) {
        if (e == nullptr) {
            continue;
        }
        const Restore<slang::SourceRange> elem_at(cur_range_, valid_range(e->sourceRange, cur_range_));
        if (e->kind == ExpressionKind::ValueRange) {
            const auto& vr = e->as<slang::ast::ValueRangeExpression>();
            if (vr.rangeKind != slang::ast::ValueRangeKind::Simple) {
                // TODO: the `+/-` and `+%-` tolerance forms (LRM 11.4.13). They
                // exist for real bins, where a tolerance range is the point; on
                // an integral coverpoint they are legal but vanishingly rare.
                unsupported(E(118), "a tolerance range in a coverage bin is not supported");
            }
            // `$` on either end stays an unbounded literal in slang's AST
            // (it is not rewritten to the type's extreme), so resolve it here: the
            // type's own extreme, of the type's signedness.
            const auto end = [&](const Expression& bound, uint64_t extreme) {
                if (bound.type->isUnbounded()) {
                    const CoverWide v = space.is_signed ? static_cast<CoverWide>(static_cast<int64_t>(extreme))
                                                        : static_cast<CoverWide>(extreme);
                    return CoverBound{ .integer = false, .is_signed = space.is_signed, .floor = v, .ceil = v };
                }
                const CoverBound b = cover_bound(bound, "bin bound", space);
                warn_bin_value(bound, b, space);
                return b;
            };
            const CoverBound lo = end(vr.left(), space.min);
            cover_values_in_type(lo, end(vr.right(), space.max), space, out);
            continue;
        }
        if (e->type->isUnbounded()) {
            // LRM A.8.4, footnote 47: "The $ primary shall be legal only in a select for a queue
            // variable." Clause 19.5.1 adds it as a bound of a covergroup_value_range, which a
            // bare value is not.
            illegal(E(119),
                    "a bare '$' is not a coverage bin value: the $ primary is legal only as a bound of a "
                    "covergroup value range or in a select for a queue variable (LRM 19.5.1, A.8.4)");
        }
        const CoverBound b = cover_bound(*e, "bin value", space);
        if (b.unknown && space.four) {
            // TODO: LRM 19.5.4 matches such a value with `===`, which a range cannot do;
            // 19.5.7 would drop it.
            unsupported(E(120), "a coverage bin value with x or z bits is not supported");
        }
        warn_bin_value(*e, b, space);
        cover_values_in_type(b, b, space, out);
    }
    return out;
}

// The ranges in the type's order, with those that overlap or touch joined.
void Lowerer::cover_merge_ranges(std::vector<ir::CoverRange>& rs, const CoverSpace& s) {
    if (rs.size() < 2) {
        return;
    }
    std::ranges::sort(rs, [&](const ir::CoverRange& a, const ir::CoverRange& b) { return !cover_le(b.lo, a.lo, s); });
    size_t last = 0;
    for (size_t i = 1; i < rs.size(); ++i) {
        ir::CoverRange& cur = rs[last];
        if (cover_le(rs[i].lo, cur.hi, s) || (cur.hi != s.max && rs[i].lo == cur.hi + 1)) {
            if (cover_le(cur.hi, rs[i].hi, s)) {
                cur.hi = rs[i].hi;
            }
        } else {
            rs[++last] = rs[i];
        }
    }
    rs.resize(last + 1);
}

// LRM 19.5.5, 19.5.6: each ignored or illegal value "is removed from the set of values
// associated with any coverage bin", after the values were distributed to the bins. The
// runtime keeps such a value out of the counts at sample time, so what the model has to
// say is which bins it leaves with no value, to count in neither term of the coverage
// (19.11.1): a range those values cover entirely is dropped.
void Lowerer::cover_remove_excluded(ir::CoverPoint& cp, const CoverSpace& s) {
    std::vector<ir::CoverRange> gone;
    for (const ir::CoverBin& bin : cp.bins) {
        if (bin.kind == ir::CoverBinKind::Ignore || bin.kind == ir::CoverBinKind::Illegal) {
            gone.insert(gone.end(), bin.ranges.begin(), bin.ranges.end());
        }
    }
    if (gone.empty()) {
        return;
    }
    cover_merge_ranges(gone, s);
    for (ir::CoverBin& bin : cp.bins) {
        if (bin.kind != ir::CoverBinKind::Normal) {
            continue;
        }
        // Merged, so a range is covered entirely only if one range of `gone` holds it.
        std::erase_if(bin.ranges, [&](const ir::CoverRange& r) {
            const auto it =
              std::ranges::partition_point(gone, [&](const ir::CoverRange& g) { return !cover_le(r.lo, g.hi, s); });
            return it != gone.end() && cover_le(it->lo, r.lo, s) && cover_le(r.hi, it->hi, s);
        });
    }
}

// How many values a range list holds, saturating: the `[]` and `[N]` forms
// enumerate them, so a range list spanning the whole 64-bit space has to be
// refused rather than expanded.
uint64_t Lowerer::cover_range_count(const std::vector<ir::CoverRange>& rs, const CoverSpace& s) {
    uint64_t n = 0;
    for (const ir::CoverRange& r : rs) {
        const uint64_t span = s.is_signed
                                ? static_cast<uint64_t>(static_cast<int64_t>(r.hi) - static_cast<int64_t>(r.lo))
                                : r.hi - r.lo;
        if (span >= kCoverMaxBins || n > kCoverMaxBins) {
            return ~uint64_t{ 0 };
        }
        n += span + 1;
    }
    return n;
}

// Enumerate a range list into individual values, in specification order, which
// is the order LRM 19.5.1's `[N]` distribution rule walks ("the first B
// specified values are assigned to the first bin").
std::vector<uint64_t> Lowerer::cover_values_of(const std::vector<ir::CoverRange>& rs, const CoverSpace& s) {
    std::vector<uint64_t> vals;
    for (const ir::CoverRange& r : rs) {
        uint64_t v = r.lo;
        while (true) {
            vals.push_back(v);
            if (v == r.hi) {
                break;
            }
            v = s.is_signed ? static_cast<uint64_t>(static_cast<int64_t>(v) + 1) : v + 1;
        }
    }
    return vals;
}

// Expand one `bins` / `ignore_bins` / `illegal_bins` construct into model bins.
void Lowerer::cover_expand_bin(const slang::ast::CoverageBinSymbol& bin,
                               const CoverSpace&                    space,
                               const CoverOpts&                     opts,
                               ir::CoverPoint&                      cp) {
    const Restore<slang::SourceRange> bin_at(cur_range_, loc_range(bin.location, cur_range_));
    const std::string name = std::string(bin.name);
    if (bin.isWildcard) {
        // TODO: `wildcard bins` (LRM 19.5.4). The bin becomes a (mask, pattern)
        // pair rather than a range, which the runtime match loop does not carry.
        unsupported(E(121), "a wildcard coverage bin is not supported");
    }
    if (!bin.getTransList().empty() || bin.isDefaultSequence) {
        // TODO: transition bins (LRM 19.5.2). A per-bin automaton over the
        // sampled-value stream with state that survives across samples, plus
        // `default sequence`; see docs/design/functional-coverage.md.
        unsupported(E(122), "a transition coverage bin is not supported");
    }
    if (const Expression* set = bin.getSetCoverageExpr()) {
        const Restore<slang::SourceRange> at(cur_range_, valid_range(set->sourceRange, cur_range_));
        require_covergroup_expression(*set, "bin set expression");
        // TODO: set-expression bins (LRM 19.5.1.2): `bins b = <array expr>`.
        unsupported(E(123), "a set-expression coverage bin is not supported");
    }
    if (const Expression* with = bin.getWithExpr()) {
        const Restore<slang::SourceRange> at(cur_range_, valid_range(with->sourceRange, cur_range_));
        require_covergroup_expression(*with, "bin 'with' expression");
        // TODO: `bins b[] = cp with (item ...)` (LRM 19.5.1.1). Filtering needs
        // the candidate value enumerated against a predicate at construction.
        unsupported(E(124), "a 'with' filter on a coverage bin is not supported");
    }
    if (bin.getCrossSelectExpr() != nullptr) {
        unsupported(E(125), "a cross coverage bin is not supported");
    }
    if (const Expression* iff = bin.getIffExpr()) {
        const Restore<slang::SourceRange> at(cur_range_, valid_range(iff->sourceRange, cur_range_));
        // TODO: a per-bin `iff` guard (LRM 19.5.1). It is a run-time predicate
        // per bin, so it belongs in the generated sample body once the bin
        // identity crosses back from the runtime.
        unsupported(E(126), "an 'iff' guard on a coverage bin is not supported");
    }
    const ir::CoverBinKind kind =
      bin.binsKind == slang::ast::CoverageBinSymbol::IgnoreBins    ? ir::CoverBinKind::Ignore
      : bin.binsKind == slang::ast::CoverageBinSymbol::IllegalBins ? ir::CoverBinKind::Illegal
                                                                   : ir::CoverBinKind::Normal;
    if (bin.isDefault) {
        if (bin.isArray) {
            // TODO: `bins others[] = default` (LRM 19.5.1), one bin per
            // uncovered value. The value set is only known at sample time.
            unsupported(E(127), "an array of default coverage bins is not supported");
        }
        if (kind != ir::CoverBinKind::Normal) {
            // slang refuses `ignore_bins ... = default` (LRM 19.5: "A default bin cannot be
            // explicitly ignored"); the LRM says nothing of `illegal_bins ... = default`.
            unsupported(E(128), "an illegal_bins default coverage bin is not supported");
        }
        cp.bins.push_back({ name, ir::CoverBinKind::Default, {} });
        return;
    }
    std::vector<ir::CoverRange> ranges = cover_ranges_of(bin, space);
    if (!bin.isArray) {
        cp.bins.push_back({ name, kind, std::move(ranges) });
        return;
    }
    const uint64_t nvals = cover_range_count(ranges, space);
    if (nvals > kCoverMaxBins) {
        // The LRM sets no limit, so this is clotho's: `bins b[] = {[0:$]}` on a
        // 32-bit coverpoint asks for four billion named bins.
        unsupported(E(129),
                    "a coverage bin array of more than " + std::to_string(kCoverMaxBins) + " bins is not supported");
    }
    const std::vector<uint64_t> vals  = cover_values_of(ranges, space);
    const Expression*           nexpr = bin.getNumberOfBinsExpr();
    if (nexpr == nullptr) {
        // `bins b[]`: one bin per distinct value, named `b[value]` (LRM 19.5.1).
        std::unordered_set<uint64_t> seen;
        for (const uint64_t v : vals) {
            if (!seen.insert(v).second) {
                continue;
            }
            cp.bins.push_back({ name + "[" + cover_val_str(v, space) + "]", kind, { { v, v } } });
        }
        return;
    }
    // `bins b[N]`: N bins named b[0]..b[N-1], with the values distributed
    // B = max(1, floor(nvals / N)) at a time and the remainder in the last
    // occupied bin (LRM 19.5.1's worked example).
    const Restore<slang::SourceRange> n_at(cur_range_, valid_range(nexpr->sourceRange, cur_range_));
    const int64_t n = cover_const(*nexpr, "coverage bin count", CoverExpr::Covergroup);
    if (n <= 0) {
        unsupported(E(130), "a coverage bin array count must be positive");
    }
    const uint64_t nbins = static_cast<uint64_t>(n);
    if (nbins > kCoverMaxBins) {
        unsupported(E(129),
                    "a coverage bin array of more than " + std::to_string(kCoverMaxBins) + " bins is not supported");
    }
    const uint64_t per = std::max<uint64_t>(1, vals.size() / nbins);
    size_t         at  = 0;
    for (uint64_t bi = 0; bi < nbins; ++bi) {
        std::vector<ir::CoverRange> rs;
        // The last bin takes everything left, which is what makes an
        // unevenly-divisible list land its remainder there.
        const size_t take = bi + 1 == nbins ? vals.size() - std::min(vals.size(), at)
                                            : std::min<size_t>(per, vals.size() - std::min(vals.size(), at));
        for (size_t k = 0; k < take; ++k) {
            rs.push_back({ vals[at + k], vals[at + k] });
        }
        at += take;
        // A sample matches a bin once, so runs of values need one range each.
        cover_merge_ranges(rs, space);
        // An empty bin is kept: 19.5.1's "some of the bins will be empty" is
        // observable, and 19.11.1 excludes it from the ratio by having no value.
        cp.bins.push_back({ name + "[" + std::to_string(bi) + "]", kind, std::move(rs) });
    }
    (void)opts;
}

// Automatic bins (LRM 19.5.3), created only when the coverpoint declares no
// bins except ignore / illegal ones. N is the enumeration's cardinality for an
// enum coverpoint, else MIN(2^M, auto_bin_max); the 2^M values are distributed
// uniformly with the remainder in the last bin, and names are `auto[value]` or
// `auto[low:high]`.
void Lowerer::cover_auto_bins(const slang::ast::Type& type,
                              const CoverSpace&       space,
                              const CoverOpts&        opts,
                              ir::CoverPoint&         cp) {
    const slang::ast::Type& ct = type.getCanonicalType();
    if (ct.isEnum()) {
        const auto& et = ct.as<slang::ast::EnumType>();
        for (const auto& ev : et.values()) {
            const slang::ConstantValue& cv = ev.getValue();
            if (!cv.isInteger()) {
                continue;
            }
            const std::optional<int64_t> v = cv.integer().as<int64_t>();
            if (!v.has_value()) {
                unsupported(E(131), "an enum coverpoint value wider than 64 bits is not supported");
            }
            const uint64_t u = cover_cast(static_cast<uint64_t>(*v), space);
            // For an enum, 19.5.3 names the bin after the named constant.
            cp.bins.push_back({ "auto[" + std::string(ev.name) + "]", ir::CoverBinKind::Normal, { { u, u } } });
        }
        return;
    }
    // LRM 19.5.3 and 19.7 give a negative auto_bin_max no meaning and do not forbid it. It
    // is an error only here, where the number of bins depends on it.
    if (opts.auto_bin_max < 0) {
        illegal(E(132),
                "coverage option 'auto_bin_max' is " + std::to_string(opts.auto_bin_max) + ", and coverpoint '" +
                  cp.name + "' needs automatic bins, which take a value of zero or more (LRM 19.5.3, 19.7)");
    }
    const uint64_t nbins =
      static_cast<uint64_t>(std::min(static_cast<CoverWide>(opts.auto_bin_max), space.cardinality));
    if (nbins == 0) {
        return; // auto_bin_max of 0: no automatic bins.
    }
    if (nbins > kCoverMaxBins) {
        unsupported(E(133), "option.auto_bin_max above " + std::to_string(kCoverMaxBins) + " is not supported");
    }
    const CoverWide per = space.cardinality / nbins; // >= 1, since nbins <= cardinality
    uint64_t        lo  = space.min;
    for (uint64_t bi = 0; bi < nbins; ++bi) {
        // Walk the value space in the coverpoint's own order, so a signed
        // coverpoint's first automatic bin starts at its most negative value.
        const CoverWide   span = bi + 1 == nbins ? space.cardinality - per * bi : per;
        const uint64_t    hi   = lo + static_cast<uint64_t>(span - 1);
        const std::string nm = span == 1
                                 ? "auto[" + cover_val_str(lo, space) + "]"
                                 : "auto[" + cover_val_str(lo, space) + ":" + cover_val_str(hi, space) + "]";
        cp.bins.push_back({ nm, ir::CoverBinKind::Normal, { { lo, hi } } });
        lo = hi + 1;
    }
}

// Resolve one `option.x = expr` / `type_option.x = expr` setter onto `opts`.
// slang validated the name and rejected a duplicate, so anything here is a
// real member of 19.10's structs; the value is folded, since 19.7 evaluates an
// option assignment when the covergroup is instantiated and a per-instance
// value would have to live in the instance record.
void Lowerer::cover_apply_option(const slang::ast::CoverageOptionSetter& set, CoverOpts& opts) {
    const std::string_view            name  = set.getName();
    const Expression&                 whole = set.getExpression();
    const Restore<slang::SourceRange> at(cur_range_, valid_range(whole.sourceRange, cur_range_));
    if (whole.bad()) {
        unresolved_reference();
    }
    if (whole.kind != ExpressionKind::Assignment) {
        // slang's parser refuses an option setter that is not `option.x = e` or `type_option.x = e`.
        internal_error("internal: a coverage option setter that is not an assignment");
    }
    const Expression& rhs    = whole.as<slang::ast::AssignmentExpression>().right();
    const auto        as_u32 = [&](const char* what) {
        const int64_t v = cover_const(rhs, what, CoverExpr::Option);
        if (v < 0) {
            if (name == "weight") {
                // LRM Tables 19-1 and 19-3: "The specified weight shall be a non-negative
                // integral value."
                illegal(E(134),
                        std::string("a negative ") + what +
                          " is not legal: the specified weight shall be a "
                          "non-negative integral value (LRM 19.7)");
            }
            unsupported(E(135), std::string("a negative ") + what + " is not supported");
        }
        return static_cast<uint32_t>(v);
    };
    if (set.isTypeOption()) {
        // LRM 19.7.1, 19.11.3. With merge_instances false (true is refused below),
        // type coverage is the average of the instances weighted by each one's
        // option.weight, so a type option never changes an instance's coverage
        // or a type's. A covergroup's type_option.weight weights the group in the
        // design-wide $get_coverage; a coverpoint's weights it only in the merged
        // form. `goal` is report metadata Clotho does not report, so it changes
        // nothing either; `comment` is carried to the report.
        if (name == "weight") {
            opts.type_weight = as_u32("coverage option 'type_option.weight'");
            return;
        }
        if (name == "goal") {
            opts.type_goal = as_u32("coverage option 'type_option.goal'");
            return;
        }
        if (name == "comment") {
            opts.type_comment = cover_const_string(rhs, "coverage option 'type_option.comment'");
            return;
        }
        // TODO: the remaining type options of LRM Table 19-3. `strobe`,
        // `merge_instances`, `distribute_first` and `real_interval` each change a
        // semantic this phase does not implement.
        unsupported(E(136), "coverage option 'type_option." + std::string(name) + "' is not supported");
    }
    if (name == "weight") {
        opts.weight = as_u32("coverage option 'weight'");
        return;
    }
    if (name == "goal") {
        opts.goal = as_u32("coverage option 'goal'");
        return;
    }
    if (name == "at_least") {
        opts.at_least = as_u32("coverage option 'at_least'");
        return;
    }
    if (name == "auto_bin_max") {
        // Whether a negative value is usable depends on the coverpoint (cover_auto_bins).
        opts.auto_bin_max = static_cast<int32_t>(cover_const(rhs, "coverage option 'auto_bin_max'", CoverExpr::Option));
        return;
    }
    if (name == "per_instance") {
        opts.per_instance = as_u32("coverage option 'per_instance'") != 0;
        return;
    }
    if (name == "name") {
        // Table 19-1: the instance's name, as set_inst_name would give it. Only the
        // covergroup level has it (Table 19-2); slang rejects it on a coverpoint.
        opts.name = cover_const_string(rhs, "coverage option 'name'");
        return;
    }
    if (name == "comment") {
        opts.comment = cover_const_string(rhs, "coverage option 'comment'");
        return;
    }
    if (name == "detect_overlap") {
        opts.detect_overlap = as_u32("coverage option 'detect_overlap'") != 0;
        return;
    }
    if (name == "get_inst_coverage") {
        // Table 19-1: "Only applies when the merge_instances type option is set". It
        // then enables per-instance tracking, and when false get_inst_coverage "shall
        // equal the value returned by get_coverage". merge_instances is refused below,
        // so type coverage is always the weighted average of the instances, every
        // instance's own counters are always kept, and get_inst_coverage always
        // answers for its instance: the option changes no number here. It is kept so
        // that `h.option.get_inst_coverage` reads back what the definition set, and
        // is the consumer merge_instances will need.
        opts.get_inst_coverage = as_u32("coverage option 'get_inst_coverage'") != 0;
        return;
    }
    // TODO: the remaining options of LRM Table 19-1 / 19-3. `cross_*` belong with
    // cross coverage; `strobe`, `merge_instances`, `distribute_first` and
    // `real_interval` each change a semantic this phase does not implement.
    unsupported(E(136), "coverage option '" + std::string(name) + "' is not supported");
}

// Build the static model of one covergroup type, or return the index already
// built for it.
uint32_t Lowerer::cover_type_of(const slang::ast::CovergroupType& cgt) {
    if (const auto it = cover_decls_.find(&cgt); it != cover_decls_.end()) {
        return it->second.type_idx;
    }
    if (const auto it = cover_failed_.find(&cgt); it != cover_failed_.end()) {
        throw it->second;
    }
    const Restore<slang::SourceRange> cg_at(cur_range_, loc_range(cgt.location, cur_range_));
    try {
        return build_cover_type(cgt);
    } catch (LowerError e) {
        cover_decls_.erase(&cgt);
        e.decl = &cgt;
        cover_failed_.emplace(&cgt, e);
        throw e;
    }
}

uint32_t Lowerer::build_cover_type(const slang::ast::CovergroupType& cgt) {
    if (cgt.getBaseGroup() != nullptr) {
        // TODO: `covergroup extends` (LRM 19.4.1). Inherited members arrive as
        // TransparentMemberSymbol wrappers, coverpoints override by name, and a
        // derived group is a separate type for get_coverage().
        unsupported(E(137), "a derived covergroup (LRM 19.4.1) is not supported");
    }
    if (!cgt.getArguments().empty()) {
        // TODO: covergroup formals (LRM 19.3). An `input` formal is a value
        // captured at construction; a `ref` formal tracks the actual, which
        // needs the instance record to carry the storage a coverpoint re-reads.
        unsupported(E(138), "covergroup arguments are not supported");
    }
    const slang::ast::CovergroupBodySymbol& body = cgt.getBody();
    const slang::ast::SubroutineSymbol*     samp = nullptr;
    if (const Symbol* s = body.find("sample"); s != nullptr && s->kind == SymbolKind::Subroutine) {
        samp = &s->as<slang::ast::SubroutineSymbol>();
    }
    if (samp != nullptr && !samp->getArguments().empty()) {
        // TODO: `with function sample(args)` (LRM 19.8.1). The formals become
        // the sample body's own, and a coverpoint may name one -- which is the
        // shape a UVM monitor uses to sample values it holds locally.
        unsupported(E(139), "a covergroup with a custom sample method (LRM 19.8.1) is not supported");
    }

    ir::CoverType ct;
    ct.name   = cover_group_name(cgt);
    ct.banner = banner_at(cgt.location);
    CoverOpts gopts;
    for (const slang::ast::CoverageOptionSetter& set : body.options) {
        cover_apply_option(set, gopts);
    }
    ct.weight       = gopts.weight;
    ct.type_weight  = gopts.type_weight;
    ct.type_goal    = gopts.type_goal;
    ct.goal         = gopts.goal;
    ct.per_instance = gopts.per_instance;
    ct.inst_name    = gopts.name;
    ct.inst_comment = gopts.comment;
    ct.type_comment = gopts.type_comment;
    ct.at_least     = gopts.at_least;

    std::vector<const slang::ast::CoverpointSymbol*> points;
    for (const Symbol& m : body.members()) {
        const Restore<slang::SourceRange> mem_at(cur_range_, loc_range(m.location, cur_range_));
        switch (m.kind) {
            case SymbolKind::Coverpoint:
                points.push_back(&m.as<slang::ast::CoverpointSymbol>());
                break;
            case SymbolKind::CoverCross:
                // TODO: `cross` (LRM 19.6). The cartesian product of target bins
                // plus the binsof / intersect / with select algebra; see
                // docs/design/functional-coverage.md.
                unsupported(E(140), "cross coverage (LRM 19.6) is not supported");
            case SymbolKind::TransparentMember:
                // Only a derived covergroup has these, and that is refused above.
                unsupported(E(141), "an inherited covergroup member is not supported");
            default:
                // slang pre-populates the body with `option` / `type_option`
                // properties and the six built-in methods; nothing else is
                // behavioral.
                break;
        }
    }
    if (points.empty()) {
        // LRM 19.11: a covergroup with no coverpoints or crosses has a zero
        // denominator, which is legal and scores 0.0 (or 100.0 at weight 0).
        // Nothing to refuse -- the runtime implements that table.
    }
    std::vector<CoverOpts> point_opts;
    for (const slang::ast::CoverpointSymbol* cp : points) {
        CoverOpts resolved;
        ct.points.push_back(cover_point_model(*cp, gopts, resolved));
        point_opts.push_back(std::move(resolved));
    }

    const uint32_t idx = static_cast<uint32_t>(module_.cover_types.size());
    module_.cover_types.push_back(std::move(ct));
    own_cover_type(idx, cgt);
    // Insert BEFORE building the sample body: a coverpoint expression cannot
    // reach this covergroup, but the body build reads cover_decls_ for the
    // index, and an exception from it must not leave a half-built entry that a
    // later `new` of the same type would reuse.
    cover_decls_.emplace(&cgt,
                         CoverDecl{ .type_idx   = idx,
                                    .sample     = ir::FunctionId{},
                                    .points     = points,
                                    .group      = gopts,
                                    .point_opts = std::move(point_opts) });
    const ir::FunctionId sid  = build_cover_sample(cgt, idx, points);
    cover_decls_[&cgt].sample = sid;
    cover_event_process(cgt, idx, sid);
    return idx;
}

// One coverpoint's model. The coverage expression's own type decides the value
// space (LRM 19.5: the inferred type is the self-determined type of the
// expression, or the declared coverpoint type when one is given).
ir::CoverPoint Lowerer::cover_point_model(const slang::ast::CoverpointSymbol& cp, const CoverOpts& gopts,
                                          CoverOpts& resolved) {
    const Restore<slang::SourceRange> cp_at(cur_range_, loc_range(cp.location, cur_range_));
    ir::CoverPoint out;
    out.name   = cp.name.empty() ? "cp" : std::string(cp.name);
    out.banner = banner_at(cp.location);
    if (const Expression* iff = cp.getIffExpr()) {
        const Restore<slang::SourceRange> iff_at(cur_range_, valid_range(iff->sourceRange, cur_range_));
        // TODO: a coverpoint `iff` guard (LRM 19.5). It is one predicate around
        // the sample of this coverpoint, evaluated live at the sample point --
        // the design document records that decision; what is missing is only
        // the guarded region in the generated body.
        unsupported(E(142), "an 'iff' guard on a coverpoint is not supported");
    }
    const CoverSpace space = cover_space_of(cp.getType());
    out.is_signed          = space.is_signed;
    // A coverpoint's options default to the covergroup's for at_least, auto_bin_max
    // and detect_overlap (LRM Table 19-2's "default for coverpoints"), but NOT for
    // weight, goal and comment, which Table 19-2 says do not act as defaults.
    CoverOpts opts;
    opts.at_least       = gopts.at_least;
    opts.auto_bin_max   = gopts.auto_bin_max;
    opts.detect_overlap = gopts.detect_overlap;
    for (const slang::ast::CoverageOptionSetter& set : cp.options) {
        cover_apply_option(set, opts);
    }
    out.weight       = opts.weight;
    out.goal         = opts.goal;
    out.at_least     = opts.at_least;
    out.inst_comment = opts.comment;
    out.type_comment = opts.type_comment;
    out.type_weight  = opts.type_weight;
    out.type_goal    = opts.type_goal;
    resolved         = opts;

    // LRM 19.5.3: automatic bins happen when the coverpoint defines no bins
    // EXCEPT ignore / illegal ones, so those are expanded either way.
    bool any_real_bin = false;
    // The declaration each expanded bin came from, parallel to out.bins, for the
    // overlap warning's location.
    std::vector<const slang::ast::CoverageBinSymbol*> bin_src;
    for (const Symbol& m : cp.members()) {
        if (m.kind != SymbolKind::CoverageBin) {
            continue;
        }
        const auto& bin = m.as<slang::ast::CoverageBinSymbol>();
        cover_expand_bin(bin, space, opts, out);
        bin_src.resize(out.bins.size(), &bin);
        if (bin.binsKind == slang::ast::CoverageBinSymbol::Bins) {
            any_real_bin = true;
        }
    }
    if (opts.detect_overlap) {
        cover_report_overlaps(bin_src, space, out);
    }
    if (!any_real_bin) {
        cover_auto_bins(cover_point_effective_type(cp), space, opts, out);
    }
    if (out.bins.size() > kCoverMaxBins) {
        unsupported(E(143), "a coverpoint of more than " + std::to_string(kCoverMaxBins) + " bins is not supported");
    }
    cover_remove_excluded(out, space);
    return out;
}

// LRM 19.7, Table 19-1: with option.detect_overlap "a warning is issued if there is
// an overlap between the range list (or transition list) of two bins of a
// coverpoint". The ranges here are the range lists (cast, clamped and `$` resolved,
// 19.5.7; ignored values not yet removed), so the check is static: every pair of
// bins whose range lists share a value is reported once, naming both bins and the
// first run of values they share, at the later bin's declaration. Transition lists
// arrive with transition bins, which are refused, so only range lists are checked.
//
// Only bins declared with `bins` take part. The clause says "two bins" and does not
// say whether ignore_bins and illegal_bins are among them. 19.5.5 and 19.5.6 give
// them their own rule for the values they share with other bins (the value is
// removed from those, or flagged illegal), so sharing one is what they are written
// to do and a warning for it would fire on every design that uses them.
//
// One bin's own ranges may overlap each other (`bins a = {[0:5], [3:8]}`): that is
// one bin's value set, not two bins sharing a value, so each bin's ranges are merged
// first. The sweep then walks the merged ranges in value order, at O(n log n + pairs)
// where a pass over every pair of bins would be quadratic in a `bins b[]` array.
void Lowerer::cover_report_overlaps(const std::vector<const slang::ast::CoverageBinSymbol*>& sources,
                                    const CoverSpace&                                      space,
                                    const ir::CoverPoint&                                  model) {
    struct Span {
        uint64_t lo;
        uint64_t hi;
        uint32_t bin;
    };
    // Ordering in the coverpoint's own value space, as the runtime's range compare reads it.
    const auto before = [&](uint64_t a, uint64_t b) { return !cover_le(b, a, space); };

    std::vector<Span> spans;
    for (uint32_t k = 0; k < model.bins.size(); ++k) {
        const ir::CoverBin& bin = model.bins[k];
        if (bin.kind != ir::CoverBinKind::Normal || bin.ranges.empty()) {
            continue;
        }
        std::vector<ir::CoverRange> own = bin.ranges;
        cover_merge_ranges(own, space);
        for (const ir::CoverRange& r : own) {
            spans.push_back({ r.lo, r.hi, k });
        }
    }
    std::ranges::sort(spans, [&](const Span& x, const Span& y) {
        if (before(x.lo, y.lo)) {
            return true;
        }
        return !before(y.lo, x.lo) && x.bin < y.bin;
    });

    // A coverpoint whose bins all overlap would name every pair of them. The limit is
    // slang's own default for how many diagnostics of one kind it prints before it
    // stops, and a final note says the listing was cut.
    constexpr size_t kMaxListed = 20;
    const std::string cp_name   = model.name;

    std::vector<Span>                      active;
    ankerl::unordered_dense::set<uint64_t> seen;
    size_t                                 listed = 0;
    for (const Span& s : spans) {
        std::erase_if(active, [&](const Span& a) { return before(a.hi, s.lo); });
        for (const Span& a : active) {
            // `a` starts no later than `s`, so the shared run starts at s.lo.
            const uint32_t early = std::min(a.bin, s.bin);
            const uint32_t late  = std::max(a.bin, s.bin);
            if (!seen.insert((uint64_t{ early } << 32) | late).second) {
                continue;
            }
            const uint64_t hi = before(a.hi, s.hi) ? a.hi : s.hi;
            const std::string values = s.lo == hi ? "value " + cover_val_str(s.lo, space)
                                                  : "values " + cover_val_str(s.lo, space) + ":" + cover_val_str(hi, space);
            if (listed == kMaxListed) {
                report_once(Severity::Warning,
                            W(3),
                            "more bins of coverpoint '" + cp_name + "' overlap; the first " +
                              std::to_string(kMaxListed) + " are listed",
                            span_of(*sources[late]));
                return;
            }
            ++listed;
            report_once(Severity::Warning,
                        W(3),
                        "bins '" + model.bins[early].name + "' and '" + model.bins[late].name + "' of coverpoint '" +
                          cp_name + "' overlap at " + values + " (option.detect_overlap, LRM 19.7)",
                        span_of(*sources[late]));
        }
        active.push_back(s);
    }
}

// The type a coverpoint's automatic bins come from (LRM 19.5, 19.5.3, 19.5.7 a).
// When a coverpoint declares a data type (or signing/dimensions on an implicit
// type), cp.getType() decides. When none is declared, slang's bindImplicitParam
// strips enum identity from cp.getType() and wraps the self-determined expression
// in an implicit conversion, so peel only implicit conversions to recover an
// enum expression's type; explicit casts such as 2'(e) keep their own type.
const slang::ast::Type& Lowerer::cover_point_effective_type(const slang::ast::CoverpointSymbol& cp) {
    const slang::ast::Type& declared = cp.getType();
    if (const slang::syntax::DataTypeSyntax* ts = cp.declaredType.getTypeSyntax(); ts != nullptr) {
        if (ts->kind != slang::syntax::SyntaxKind::ImplicitType) {
            return declared;
        }
        const auto& it = ts->as<slang::syntax::ImplicitTypeSyntax>();
        if (it.signing || !it.dimensions.empty()) {
            return declared;
        }
    }
    const Expression& self = peel_implicit(cp.getCoverageExpr());
    if (self.type != nullptr && self.type->getCanonicalType().isEnum()) {
        return *self.type;
    }
    return declared;
}

// The covergroup type's reported name. A class-embedded covergroup type is
// ANONYMOUS in slang (CoverSymbols.cpp: the name goes on the implicitly
// declared class property instead), so the property that names it is what the
// user, and the report, calls it.
std::string Lowerer::cover_group_name(const slang::ast::CovergroupType& cgt) {
    if (!cgt.name.empty()) {
        return std::string(cgt.name);
    }
    const slang::ast::Scope* owner = cgt.getParentScope();
    if (owner != nullptr) {
        for (const Symbol& m : owner->members()) {
            if (m.kind != SymbolKind::ClassProperty && m.kind != SymbolKind::Variable) {
                continue;
            }
            const slang::ast::Type& t = m.as<slang::ast::ValueSymbol>().getType();
            if (&t.getCanonicalType() == &cgt) {
                return std::string(m.name);
            }
        }
    }
    return "covergroup";
}

// The generated sample body: `void(u64 handle)`. It evaluates every coverpoint
// expression in the covergroup's declaring context and hands each value to the
// coverage runtime, which owns bin matching. One body per covergroup type, so
// an explicit `cg.sample()` and the coverage-event process share it.
ir::FunctionId Lowerer::build_cover_sample(const slang::ast::CovergroupType&                       cgt,
                                           uint32_t                                                type_idx,
                                           const std::vector<const slang::ast::CoverpointSymbol*>& points) {
    // The declaring scope, not whichever one this Lowerer reached the type from: a
    // package's covergroup body names no instance, a module's names its own.
    const Restore<const Scope*> decl_scope(scope_, cgt.getParentScope());
    const ir::FunctionId id   = module_.reserve_function(module_.pool.void_type);
    own_function(id, cgt, ".sample");
    const ir::Ref        word = make_int_type(64, false);
    const ir::SourceLoc  l    = to_source_loc(cgt.location);

    FnCtx ctx;
    ctx.name_prefix = "cover.sample.";
    ctx.is_task     = false;
    // Local 0 is the covergroup handle formal. An embedded covergroup also
    // needs the enclosing object, which the instance captured at construction:
    // Local 1 holds it, and `this` inside the body resolves through it, so a
    // coverpoint over a class property reads the object that built the group
    // rather than whatever object happens to be calling sample().
    ctx.local_types.push_back(word);
    const bool embedded = is_embedded(cgt);
    if (embedded) {
        const auto& owner = cgt.getParentScope()->asSymbol().as<slang::ast::ClassType>();
        ctx.this_class    = lower_class_type(owner);
        ctx.this_local    = static_cast<uint32_t>(ctx.local_types.size());
        ctx.local_types.push_back(ctx.this_class);
        ctx.has_this = true;
    }
    const FnScope fn_scope(*this, &ctx);

    hir::Builder              b(module_, this);
    std::optional<LowerError> failure;
    try {
        const ir::Place handle = b.local(0, word, l);
        if (embedded) {
            const ir::Place dst   = b.local(fn_ctx_->this_local, fn_ctx_->this_class, l);
            const ir::Index owner = b.cover_query(ir::CoverOp::Ctx, { { b.load(handle, l) } }, word, type_idx, 0, l);
            b.assign(dst, owner, l);
        }
        for (uint32_t k = 0; k < points.size(); ++k) {
            const slang::ast::CoverpointSymbol& cp = *points[k];
            const Expression&                   ce = cp.getCoverageExpr();
            const Restore<slang::SourceRange>   cp_at(cur_range_, valid_range(ce.sourceRange, cur_range_));
            const CoverSpace                    sp = cover_space_of(cp.getType());
            const ir::Index                     v  = lower_expr(ce, b);
            // The value crosses the ABI as one unsigned word; a signed
            // coverpoint is sign-extended first so the runtime's signed compare
            // sees the same number the design does.
            const ir::Index val = b.convert(v, make_int_type(64, false), sp.is_signed, l);
            // LRM 19.5.3 / 19.5.4: a sampled value carrying x or z matches no
            // bin. One bit is enough to say so -- which bits are unknown does
            // not matter while wildcard bins are refused -- so $isunknown is
            // the whole mask.
            const ir::Index xmask =
              sp.four ? b.convert(b.unary(hir::Inst::Tag::IsUnknown, v, l), word, false, l) : int_const(0, 64, b, l);
            b.cover_ctl(
              ir::CoverOp::Hit, { { b.load(handle, l), b.convert(val, word, false, l), xmask } }, type_idx, k, l);
        }
    } catch (const LowerError& e) {
        // The id is already reserved with no rollback, so complete it with a
        // dead body before propagating -- build_action_body's discipline.
        failure = e;
    }
    b.ret_void(l);
    module_.set_function(id,
                         ir::Function{ .name        = "cover.sample." + cover_group_name(cgt),
                                       .return_type = module_.pool.void_type,
                                       .param_types = { word },
                                       .arg_dirs    = { ir::ArgDir::In },
                                       .is_task     = false,
                                       .ir          = b.finish(),
                                       .local_types = std::move(ctx.local_types) });
    if (failure) {
        throw *failure;
    }
    return id;
}

// The coverage event (LRM 19.3): `covergroup cg @(posedge clk)`. One
// Activation::Observed process per covergroup TYPE walks that type's instance
// registry and samples each one, rather than one process per instance: an
// Observed body is resumed unconditionally at every settled point, so the cost
// has to be per type (see docs/design/functional-coverage.md).
void Lowerer::cover_event_process(const slang::ast::CovergroupType& cgt, uint32_t type_idx, ir::FunctionId sample) {
    const slang::ast::TimingControl* ev = cgt.getCoverageEvent();
    if (ev == nullptr) {
        // No coverage event: sampling is procedural, through sample().
        return;
    }
    const Restore<slang::SourceRange> ev_at(cur_range_, valid_range(ev->sourceRange, cur_range_));
    if (is_embedded(cgt)) {
        // TODO: a coverage event on a class-embedded covergroup (LRM 19.4's
        // `covergroup cov1 @m_z;`). The event is a property of an object that
        // does not exist at elaboration, so it cannot become a static
        // sensitivity; it needs a per-object subscription.
        unsupported(E(144), "a coverage event on a covergroup embedded in a class is not supported");
    }
    if (ev->kind == slang::ast::TimingControlKind::BlockEventList) {
        // TODO: `@@(begin blk)` / `@@(end blk)` (LRM 19.3). Nothing in clotho
        // notifies on block entry or exit, so every named block, task, function
        // and method would need a hook.
        unsupported(E(145), "a block-event coverage event (@@) is not supported");
    }
    if (ev->kind != slang::ast::TimingControlKind::SignalEvent) {
        // TODO: an event LIST as the coverage event.
        unsupported(E(146), "this covergroup coverage event form is not supported");
    }
    const auto& sev = ev->as<slang::ast::SignalEventControl>();
    if (sev.iffCondition != nullptr) {
        // TODO: `iff` on the coverage event. The guard is one predicate around
        // the walk below; refused with the coverpoint-level guard so the whole
        // `iff` surface lands at once.
        unsupported(E(147), "an 'iff' guard on a covergroup coverage event is not supported");
    }
    const ir::Signal    clock = event_signal(sev.expr);
    const ir::Edge      edge  = to_edge(sev.edge);
    const ir::SourceLoc l     = to_source_loc(cgt.location);
    const ir::Ref       word  = make_int_type(64, false);

    // Per-instance edge state, exactly the SVA monitor's shape: the clock's
    // value at the previous Observed pass. Read LIVE, not from a Preponed
    // shadow, which is what makes two clocking events in one time step sample
    // twice as LRM 19.3 requires.
    const ir::Signal prev = declare_temp(mask_type(1), "cover_clk");
    const TempCell   cur  = make_temp_cell(word, "cover_inst");

    hir::Builder    b(module_, this);
    const ir::Index clk_now = b.convert(load_signal(clock, b, l), module_.pool.bit_type, false, l);
    const ir::Index clk_was = load_signal(prev, b, l);
    ir::Index       fired   = ir::Index{};
    switch (edge) {
        case ir::Edge::Positive:
            fired = b.binary(hir::Inst::Tag::Band, clk_now, bit_not(clk_was, b, l), l);
            break;
        case ir::Edge::Negative:
            fired = b.binary(hir::Inst::Tag::Band, clk_was, bit_not(clk_now, b, l), l);
            break;
        case ir::Edge::Any:
            fired = b.binary(hir::Inst::Tag::Ne, clk_now, clk_was, l);
            break;
    }
    b.assign(b.signal(prev, l), clk_now, l);

    b.open_region();
    // Walk this type's instances. A registry walk rather than a captured
    // handle: the design may build any number of instances of one covergroup
    // type, and the runtime owns them all.
    const ir::Place cur_lv = cur.lv(b, l);
    const ir::Index first  = b.cover_query(ir::CoverOp::First, {}, word, type_idx, 0, l);
    b.assign(cur_lv, first, l);
    b.open_region();
    const ir::Index      h    = b.load(cur.lv(b, l), l);
    const ir::Index      pred = b.binary(hir::Inst::Tag::Ne, h, int_const(0, 64, b, l), l);
    const ir::ExtraSlice cond = b.close_region();
    b.open_region();
    const ir::Index bh = b.load(cur.lv(b, l), l);
    b.call(sample, { { bh } }, l);
    const ir::Place next_lv = cur.lv(b, l);
    const ir::Index next    = b.cover_query(ir::CoverOp::Next, { { bh } }, word, type_idx, 0, l);
    b.assign(next_lv, next, l);
    const ir::ExtraSlice body = b.close_region();
    b.open_region();
    const ir::ExtraSlice no_step = b.close_region();
    b.loop(cond, pred, body, no_step, /*bottom_test=*/false, l);
    const ir::ExtraSlice then_region = b.close_region();
    b.open_region();
    const ir::ExtraSlice no_else = b.close_region();
    b.cond(fired, then_region, no_else, l);

    add_process(ir::Process{ .activation  = ir::Activation::Observed,
                             .caller_kind = ir::CallerKind::Observed,
                             // Not a subscription -- an Observed process is resumed once per settled
                             // point, never woken by a net event. Kept as the record of which event
                             // delimits this covergroup's sampling.
                             .wait_events = { ir::WaitEvent{ .signal = clock, .edge = edge } },
                             .self_start  = false,
                             .span        = { l, l },
                             .ir          = b.finish(),
                             .scope       = cur_scope_id() });
}

// `covergroup_type ident = new;` (LRM 19.3). The new instance is named after the
// module instance that constructs it ("top.u1.cg"), so the report tells the
// instances of one module apart. The prefix is an operand, read when the group is
// built, rather than a field of the covergroup type: the type is then the same in
// every instance of the module, and so is this body. Outside every instance (a
// package or `$unit` constructs it) the prefix is empty, and what the type's own
// name makes of it is the whole name.
ir::Index Lowerer::lower_new_covergroup(const slang::ast::NewCovergroupExpression& nc, hir::Builder& b) {
    const slang::ast::Type& t = nc.type->getCanonicalType();
    if (!t.isCovergroup()) {
        internal_error("internal: a covergroup constructor of a type that is not a covergroup");
    }
    const auto&         cgt = t.as<slang::ast::CovergroupType>();
    const ir::SourceLoc l   = loc(nc);
    if (!nc.arguments.empty()) {
        unsupported(E(138), "covergroup arguments are not supported");
    }
    const uint32_t idx  = cover_type_of(cgt);
    const ir::Ref  word = make_int_type(64, false);
    // An embedded covergroup captures the object that constructs it, so its
    // coverpoints keep reading that object's properties however sample() is
    // later reached (LRM 19.4 requires the `new` to sit in the enclosing
    // class's constructor, which is what makes `this` available here).
    const bool embedded = is_embedded(cgt);
    ir::Index ctx = int_const(0, 64, b, l);
    if (embedded) {
        if (fn_ctx_ == nullptr || !fn_ctx_->has_this) {
            // LRM 19.4: "The covergroup variable shall not be assigned outside the new() method of
            // the parent class."
            illegal(E(148),
                    "an embedded covergroup must be constructed from a method of its class: its variable "
                    "shall not be assigned outside the new() method of the parent class (LRM 19.4)");
        }
        ctx = this_handle(b, l);
    }
    // The name prefix the report names the instance by: the constructing instance's
    // path, read from the instance, then the text after it (generate blocks and the
    // closing dot). Inside an instance they travel apart, the path as an operand and
    // the text on the op, and the runtime joins them as it copies them into the
    // instance's name; a package's prefix is all text. Joining them here would make
    // string temporaries of a body that only constructs the group.
    const ScopeName        scope = instance_scope();
    std::vector<ir::Index> args{ ctx };
    std::string            text;
    if (scope.in_instance) {
        args.push_back(b.inst_path(l));
        text = scope.text + ".";
    } else if (!scope.text.empty()) {
        text = scope.text + ".";
    }
    return b.cover_query(ir::CoverOp::New, args, word, idx, 0, l, text);
}

// Whether `sub` is one of a covergroup's, coverpoint's or cross's built-in
// methods (LRM 19.8). Discriminated on the OWNER's kind, not on a name and
// package the way the `std` classes are: a covergroup type lives in user scope.
bool Lowerer::is_cover_method(const slang::ast::SubroutineSymbol& sub) {
    if (!sub.flags.has(slang::ast::MethodFlags::BuiltIn)) {
        return false;
    }
    const slang::ast::Scope* owner = sub.getParentScope();
    if (owner == nullptr) {
        return false;
    }
    const SymbolKind k = owner->asSymbol().kind;
    return k == SymbolKind::CovergroupBody || k == SymbolKind::Coverpoint || k == SymbolKind::CoverCross;
}

// A covergroup / coverpoint built-in method call (LRM 19.8). The covergroup is
// named by where the built-in is declared, so the forms that have no receiver
// (`cg::get_coverage()`, `cg::cp::get_coverage()`) lower like the ones that do; a
// coverpoint-level call through a handle arrives with the coverpoint named as the
// member of the receiver (`h.cp`), which the handle is read off.
ir::Index Lowerer::lower_cover_method(const slang::ast::CallExpression&   call,
                                      const slang::ast::SubroutineSymbol& sub,
                                      hir::Builder&                       b) {
    const ir::SourceLoc      l     = loc(call);
    const slang::ast::Scope* owner = sub.getParentScope();
    if (owner->asSymbol().kind == SymbolKind::CoverCross) {
        unsupported(E(140), "cross coverage (LRM 19.6) is not supported");
    }
    const bool                        on_point = owner->asSymbol().kind == SymbolKind::Coverpoint;
    const slang::ast::CovergroupType& cgt      = cover_type_owning(*owner);
    const uint32_t                    idx      = cover_type_of(cgt);
    uint32_t                          point    = 0;
    if (on_point) {
        const auto* sym    = &owner->asSymbol().as<slang::ast::CoverpointSymbol>();
        const auto& points = cover_decls_.at(&cgt).points;
        const auto  it     = std::ranges::find(points, sym);
        if (it == points.end()) {
            internal_error("internal: coverpoint '" + std::string(sym->name) + "' is not in its covergroup's model");
        }
        point = static_cast<uint32_t>(it - points.begin());
    }

    const Expression* recv   = cover_receiver(call);
    const Expression* handle = recv;
    if (on_point && recv != nullptr) {
        if (recv->kind != ExpressionKind::MemberAccess) {
            internal_error("internal: a coverpoint-level coverage method has no covergroup handle");
        }
        handle = &recv->as<slang::ast::MemberAccessExpression>().value();
    }
    const bool type_level = sub.name == "get_coverage";
    if (handle == nullptr && !type_level) {
        // Only get_coverage is static. slang accepts the others through a type too.
        if (sub.name == "get_inst_coverage") {
            // LRM 19.8: get_inst_coverage "can only be invoked via the . operator".
            illegal(E(149),
                    "get_inst_coverage can only be invoked on a covergroup instance, with the . operator (LRM 19.8)");
        }
        unsupported(E(150), "a covergroup method needs a covergroup handle receiver");
    }
    const ir::Ref   real = module_.pool.real_type;
    const ir::Index h    = handle != nullptr ? lower_expr(*handle, b) : ir::Index{};
    const auto      args = call.arguments();
    if (handle != nullptr && !type_level) {
        b.cover_ctl(ir::CoverOp::Check, { { h } }, idx, 0, l);
    }
    if (sub.name == "sample") {
        if (!args.empty()) {
            // cover_type_of refused a custom sample method, and slang checks the argument count.
            internal_error("internal: a built-in sample() call with arguments");
        }
        b.call(cover_decls_.at(&cgt).sample, { { h } }, l);
        return ir::Index{};
    }
    if (sub.name == "start" || sub.name == "stop") {
        // Table 19-5 gives start() and stop() to a coverpoint as well as to a covergroup, and
        // says no more than "Starts / Stops collecting coverage information". Read as two
        // independent switches: a coverpoint counts only while its own and its covergroup's
        // are both on, so neither undoes the other.
        const ir::Index on = int_const(sub.name == "start" ? 1 : 0, 32, b, l);
        if (on_point) {
            b.cover_ctl(ir::CoverOp::StartPoint, { { h, on } }, idx, point, l);
        } else {
            b.cover_ctl(ir::CoverOp::Start, { { h, on } }, idx, 0, l);
        }
        return ir::Index{};
    }
    if (sub.name == "set_inst_name") {
        if (args.size() != 1) {
            internal_error("internal: set_inst_name without exactly one argument"); // slang checks the call.
        }
        b.cover_ctl(ir::CoverOp::SetName, { { h, lower_expr(*args[0], b) } }, idx, 0, l);
        return ir::Index{};
    }
    if (sub.name != "get_inst_coverage" && !type_level) {
        internal_error("internal: unknown built-in coverage method '" + std::string(sub.name) + "'");
    }
    // The coverage number and its two bin counts: this instance's for get_inst_coverage,
    // every instance's for get_coverage, of the whole covergroup or of one coverpoint.
    const ir::CoverOp coverage_op = on_point ? (type_level ? ir::CoverOp::TypePointCoverage : ir::CoverOp::PointCoverage)
                                             : (type_level ? ir::CoverOp::TypeCoverage : ir::CoverOp::InstCoverage);
    const ir::CoverOp covered_op  = on_point ? (type_level ? ir::CoverOp::TypePointCovered : ir::CoverOp::PointCovered)
                                             : (type_level ? ir::CoverOp::TypeCovered : ir::CoverOp::InstCovered);
    const ir::CoverOp total_op    = on_point ? (type_level ? ir::CoverOp::TypePointTotal : ir::CoverOp::PointTotal)
                                             : (type_level ? ir::CoverOp::TypeTotal : ir::CoverOp::InstTotal);
    std::vector<ir::Index> qargs;
    if (!type_level) {
        qargs.push_back(h);
    }
    // The optional (ref int covered, ref int total) pair (LRM 19.8): stored
    // through the ordinary assignment path from two more queries, rather than
    // handing pointers to the runtime.
    //
    // slang declares both formals WITH defaults (SVInt(32, 0, true)), so a
    // no-argument call still arrives carrying two argument expressions -- the
    // defaults, which are literals and not assignable. What distinguishes the
    // two forms is therefore whether the actual names storage, not the argument
    // count.
    const bool has_outs =
      args.size() == 2 && args[0]->getSymbolReference() != nullptr && args[1]->getSymbolReference() != nullptr;
    if (has_outs) {
        const AssignTarget covered_out = bind_place(unwrap_lvalue_elem(*args[0]), b);
        const AssignTarget total_out   = bind_place(unwrap_lvalue_elem(*args[1]), b);
        const ir::Index    covered     = b.cover_query(covered_op, qargs, make_int_type(32, false), idx, point, l);
        write_target(covered_out, covered, b, l);
        const ir::Index    total     = b.cover_query(total_op, qargs, make_int_type(32, false), idx, point, l);
        write_target(total_out, total, b, l);
    }
    return b.cover_query(coverage_op, qargs, real, idx, point, l);
}

// The covergroup handle a built-in coverage method was called on: the covergroup
// itself, or for a coverpoint method the access `h.cp` that names the coverpoint.
// Null for the static forms called through a type name.
const Expression* Lowerer::cover_receiver(const slang::ast::CallExpression& call) {
    if (const Expression* t = call.thisClass(); t != nullptr) {
        return t;
    }
    return nullptr;
}

// The covergroup type a built-in coverage method belongs to, read off the scope it
// is declared in: the covergroup's body, or a coverpoint or cross of it. slang adds
// the body to the type's own scope as a member.
const slang::ast::CovergroupType& Lowerer::cover_type_owning(const slang::ast::Scope& owner) {
    const slang::ast::Scope* body = &owner;
    if (owner.asSymbol().kind == SymbolKind::Coverpoint || owner.asSymbol().kind == SymbolKind::CoverCross) {
        body = owner.asSymbol().getParentScope();
    }
    const slang::ast::Scope* type =
      body != nullptr && body->asSymbol().kind == SymbolKind::CovergroupBody ? body->asSymbol().getParentScope() : nullptr;
    if (type == nullptr || type->asSymbol().kind != SymbolKind::CovergroupType) {
        internal_error("internal: a coverage method is declared outside a covergroup");
    }
    return type->asSymbol().as<slang::ast::CovergroupType>();
}

// `h.option`, `h.cp.option`, `h.type_option`, `cg::type_option` and the cross
// forms (LRM 19.7, 19.7.1, 19.10): the implicit option / type_option structs.
std::optional<Lowerer::CoverOptRef> Lowerer::cover_option_struct(const Expression& e) {
    // `x.option` / `x.type_option` arrive through a member access, `cg::type_option`
    // and `cg::cp::type_option` through the static property itself.
    const slang::ast::Symbol* member = nullptr;
    const Expression*         x      = nullptr;
    if (e.kind == ExpressionKind::MemberAccess) {
        member = &e.as<slang::ast::MemberAccessExpression>().member;
        x      = &e.as<slang::ast::MemberAccessExpression>().value();
    } else if (e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue) {
        member = &e.as<slang::ast::ValueExpressionBase>().symbol;
    } else {
        return std::nullopt;
    }
    const auto* prop = member->as_if<slang::ast::ClassPropertySymbol>();
    if (prop == nullptr || (prop->name != "option" && prop->name != "type_option")) {
        return std::nullopt;
    }
    if (x == nullptr && prop->name != "type_option") {
        return std::nullopt;
    }
    const slang::ast::Scope* owner = prop->getParentScope();
    if (owner == nullptr) {
        return std::nullopt;
    }
    const SymbolKind where = owner->asSymbol().kind;
    if (where != SymbolKind::CovergroupBody && where != SymbolKind::Coverpoint && where != SymbolKind::CoverCross) {
        return std::nullopt;
    }
    CoverOptRef r;
    r.is_type  = prop->name == "type_option";
    r.on_cross = where == SymbolKind::CoverCross;
    r.cgt      = &cover_type_owning(*owner);
    if (x == nullptr) {
        r.handle = nullptr;
    } else if (where == SymbolKind::CovergroupBody) {
        r.handle = x->type->getCanonicalType().isCovergroup() ? x : nullptr;
    } else if (x->kind == ExpressionKind::MemberAccess) {
        r.handle = &x->as<slang::ast::MemberAccessExpression>().value();
    }
    if (where == SymbolKind::Coverpoint) {
        cover_type_of(*r.cgt);
        const auto& points = cover_decls_.at(r.cgt).points;
        const auto  it     = std::ranges::find(points, &owner->asSymbol().as<slang::ast::CoverpointSymbol>());
        if (it == points.end()) {
            internal_error("internal: coverpoint '" + std::string(owner->asSymbol().name) +
                           "' is not in its covergroup's model");
        }
        r.point = static_cast<uint32_t>(it - points.begin());
    }
    return r;
}

// `h.option.f`, `h.cp.option.f` and the `type_option` forms (LRM 19.7, 19.7.1, 19.10).
std::optional<Lowerer::CoverOptRef> Lowerer::cover_option_ref(const Expression& e) {
    if (e.kind != ExpressionKind::MemberAccess) {
        return std::nullopt;
    }
    const auto& outer = e.as<slang::ast::MemberAccessExpression>();
    if (outer.member.kind != SymbolKind::Field) {
        return std::nullopt;
    }
    std::optional<CoverOptRef> r = cover_option_struct(outer.value());
    if (!r) {
        return std::nullopt;
    }
    r->field = outer.member.name;
    return r;
}

// Read one field of an option / type_option struct. Used by both member reads
// and whole-struct materialization so the two always return the same values.
ir::Index Lowerer::lower_cover_option_field(const CoverOptRef&      r,
                                            uint32_t                idx,
                                            ir::Index               h,
                                            std::string_view        field,
                                            const slang::ast::Type& field_type,
                                            hir::Builder&           b,
                                            ir::SourceLoc           l) {
    const ir::Ref ty    = lower_type(field_type);
    const auto    konst = [&](uint64_t v) { return b.constant(module_.pool.put_int(ty, v), l); };
    const auto    which = [&](uint32_t id) { return int_const(id, 32, b, l); };
    if (r.is_type) {
        // LRM 19.7.1, 19.11.3. With merge_instances false (true is refused below),
        // type coverage is the weighted average of the instances.
        if (field == "comment") {
            return b.cover_query(ir::CoverOp::TypeOptGetStr,
                                 { { which(RT_COVER_OPT_COMMENT) } },
                                 module_.pool.string_type,
                                 idx,
                                 r.point,
                                 l);
        }
        if (field == "weight" || field == "goal") {
            const ir::Index tv =
              b.cover_query(ir::CoverOp::TypeOptGet,
                            { { which(field == "weight" ? RT_COVER_OPT_WEIGHT : RT_COVER_OPT_GOAL) } },
                            make_int_type(64, true),
                            idx,
                            r.point,
                            l);
            return b.convert(tv, ty, true, l);
        }
        // These type options cannot be set away from their Table 19-3 defaults yet.
        if (field == "strobe" || field == "merge_instances" || field == "distribute_first") {
            return konst(0);
        }
        if (field == "real_interval") {
            return b.constant(module_.pool.put_real(ty, 1.0), l);
        }
        unsupported(E(151), "coverage option 'type_option." + std::string(field) + "' cannot be read here");
    }
    const CoverDecl& decl  = cover_decls_.at(r.cgt);
    const bool       group = r.point == RT_COVER_OPT_GROUP;
    const CoverOpts& o     = group ? decl.group : decl.point_opts[r.point];
    const ir::Ref    i64   = make_int_type(64, true);

    if (field == "auto_bin_max") {
        return konst(o.auto_bin_max);
    }
    if (field == "detect_overlap") {
        return konst(o.detect_overlap ? 1 : 0);
    }
    if (group && field == "per_instance") {
        return konst(o.per_instance ? 1 : 0);
    }
    if (group && field == "get_inst_coverage") {
        return konst(o.get_inst_coverage ? 1 : 0);
    }
    if (group && field == "cross_retain_auto_bins") {
        return konst(1);
    }
    uint32_t id = 0;
    if (field == "weight") {
        id = RT_COVER_OPT_WEIGHT;
    } else if (field == "goal") {
        id = RT_COVER_OPT_GOAL;
    } else if (field == "at_least") {
        id = RT_COVER_OPT_AT_LEAST;
    } else if (group && field == "cross_num_print_missing") {
        id = RT_COVER_OPT_CROSS_NUM_PRINT_MISSING;
    } else if (field == "comment" || (group && field == "name")) {
        return b.cover_query(ir::CoverOp::OptGetStr,
                             { { h, which(field == "name" ? RT_COVER_OPT_NAME : RT_COVER_OPT_COMMENT) } },
                             module_.pool.string_type,
                             idx,
                             r.point,
                             l);
    } else {
        unsupported(E(151), "coverage option '" + std::string(field) + "' cannot be read here");
    }
    const ir::Index v = b.cover_query(ir::CoverOp::OptGet, { { h, which(id) } }, i64, idx, r.point, l);
    return b.convert(v, ty, true, l);
}

// Lower a whole option / type_option struct as an lvalue when `e` names one.
// Whole writes are refused cleanly instead of falling through to class property lowering.
std::optional<ir::Place> Lowerer::try_lower_cover_option_lvalue(const Expression& e,
                                                                hir::Builder&     b,
                                                                Access            access,
                                                                ir::SourceLoc     l) {
    const std::optional<CoverOptRef> opt = cover_option_struct(e);
    if (!opt) {
        return std::nullopt;
    }
    if (access != Access::Read) {
        const Restore<slang::SourceRange> at(cur_range_, valid_range(e.sourceRange, cur_range_));
        unsupported(E(152), "writing a coverage option this way is not supported");
    }
    return materialize_cover_option(*opt, *e.type, b, l);
}

// Materialize a whole option / type_option struct into a temporary by reading
// each member through lower_cover_option_field (LRM 19.10).
ir::Place Lowerer::materialize_cover_option(const CoverOptRef&      r,
                                            const slang::ast::Type& sty,
                                            hir::Builder&           b,
                                            ir::SourceLoc           l) {
    if (r.on_cross) {
        unsupported(E(140), "cross coverage (LRM 19.6) is not supported");
    }
    const uint32_t idx = cover_type_of(*r.cgt);
    ir::Index      h{};
    if (!r.is_type) {
        if (r.handle == nullptr) {
            internal_error("internal: an instance option with no covergroup handle");
        }
        h = lower_expr(*r.handle, b);
        b.cover_ctl(ir::CoverOp::Check, { { h } }, idx, 0, l);
    }
    const ir::Ref   ty    = lower_type(sty);
    const ir::Place tmp   = make_canonical_agg_temp(ty, b, l);
    const auto&     st    = sty.getCanonicalType().as<slang::ast::UnpackedStructType>();
    uint32_t        index = 0;
    for (const auto& f : static_cast<const Scope&>(st).membersOfType<slang::ast::FieldSymbol>()) {
        const ir::Index val  = lower_cover_option_field(r, idx, h, f.name, f.getType(), b, l);
        const ir::Place slot = b.member_select(tmp, index++, ty, l);
        assign_place(slot, val, b, l);
    }
    return tmp;
}

// A read of an instance or type option member.
ir::Index Lowerer::lower_cover_option_read(const slang::ast::MemberAccessExpression& ma,
                                           const CoverOptRef&                        r,
                                           hir::Builder&                             b) {
    const ir::SourceLoc l = loc(ma);
    if (r.on_cross) {
        unsupported(E(140), "cross coverage (LRM 19.6) is not supported");
    }
    const uint32_t idx = cover_type_of(*r.cgt);
    ir::Index      h{};
    if (!r.is_type) {
        if (r.handle == nullptr) {
            internal_error("internal: an instance option with no covergroup handle");
        }
        h = lower_expr(*r.handle, b);
        b.cover_ctl(ir::CoverOp::Check, { { h } }, idx, 0, l);
    }
    return lower_cover_option_field(r, idx, h, r.field, *ma.type, b, l);
}

// `h.option.f = e` and `h.cp.option.f = e` (LRM 19.7: "Other instance-specific options can
// be assigned procedurally after a covergroup has been instantiated"). Only a blocking
// assignment: a coverage option is runtime state of the instance, not a signal, so there is
// nothing to stage in the NBA region, and a compound update has no lvalue to read back.
ir::Index Lowerer::lower_cover_option_write(const AssignmentExpression& a, const CoverOptRef& r, hir::Builder& b) {
    const ir::SourceLoc l = loc(a);
    if (r.on_cross) {
        unsupported(E(140), "cross coverage (LRM 19.6) is not supported");
    }
    if (r.is_type) {
        if (a.isNonBlocking() || a.op.has_value()) {
            unsupported(E(152), "only a plain blocking assignment to a coverage option is supported");
        }
        const std::string_view tf   = r.field;
        const auto             which = [&](uint32_t id) { return int_const(id, 32, b, l); };
        uint32_t               id    = 0;
        bool                   text  = false;
        if (tf == "weight") {
            id = RT_COVER_OPT_WEIGHT;
        } else if (tf == "goal") {
            id = RT_COVER_OPT_GOAL;
        } else if (tf == "comment") {
            id   = RT_COVER_OPT_COMMENT;
            text = true;
        } else if (tf == "strobe" || tf == "real_interval") {
            // LRM 19.7.1: "The strobe and real_interval type options can only be set in the
            // covergroup definition." slang refuses the assignment, so the definition's own
            // setter (cover_apply_option) is the only one that reaches here.
            internal_error("internal: procedural assignment to type option '" + std::string(tf) + "'");
        } else {
            // TODO: assigning the remaining type options (merge_instances, distribute_first)
            // procedurally; their definition-level forms are refused too (docs/TODO.md).
            unsupported(E(136), "coverage option 'type_option." + std::string(tf) + "' is not supported");
        }
        const uint32_t  tidx = cover_type_of(*r.cgt);
        const ir::Index tv   = lower_expr(a.right(), b);
        b.cover_ctl(text ? ir::CoverOp::TypeOptSetStr : ir::CoverOp::TypeOptSet, { { which(id), tv } }, tidx, r.point,
                    l);
        return tv;
    }
    if (r.handle == nullptr) {
        internal_error("internal: an instance option with no covergroup handle");
    }
    if (a.isNonBlocking() || a.op.has_value()) {
        unsupported(E(152), "only a plain blocking assignment to a coverage option is supported");
    }
    const uint32_t         idx   = cover_type_of(*r.cgt);
    const bool             group = r.point == RT_COVER_OPT_GROUP;
    const std::string_view f     = r.field;
    const auto             which = [&](uint32_t id) { return int_const(id, 32, b, l); };
    uint32_t               id    = 0;
    bool                   text  = false;
    if (f == "weight") {
        id = RT_COVER_OPT_WEIGHT;
    } else if (f == "goal") {
        id = RT_COVER_OPT_GOAL;
    } else if (f == "at_least") {
        id = RT_COVER_OPT_AT_LEAST;
    } else if (group && f == "cross_num_print_missing") {
        id = RT_COVER_OPT_CROSS_NUM_PRINT_MISSING;
    } else if (f == "comment") {
        id   = RT_COVER_OPT_COMMENT;
        text = true;
    } else if (group && f == "name") {
        id   = RT_COVER_OPT_NAME;
        text = true;
    } else {
        // What is left (per_instance, get_inst_coverage, auto_bin_max, detect_overlap,
        // cross_retain_auto_bins) "can only be set in the covergroup definition" (LRM 19.7), and
        // slang refuses a procedural assignment to each.
        internal_error("internal: procedural assignment to coverage option '" + std::string(f) + "'");
    }
    const ir::Index h = lower_expr(*r.handle, b);
    const ir::Index v = lower_expr(a.right(), b);
    b.cover_ctl(ir::CoverOp::Check, { { h } }, idx, 0, l);
    b.cover_ctl(text ? ir::CoverOp::OptSetStr : ir::CoverOp::OptSet, { { h, which(id), v } }, idx, r.point, l);
    return v;
}

} // namespace clotho::lower
