// Nets: multi-driver resolution, continuous assignment, force/release, PCA and gate primitives.

#include "lower/ForEachTarget.h"
#include "lower/Lowerer.h"

#include <bit>
#include <cassert>

namespace clotho::lower {

namespace {

// Strength levels the MOS check tracks, as one bit each, low to high: the
// charge-like small and medium exist only as results of the reduction in LRM
// Table 28-8, the others are the drive strengths of 28.11. A strength level here
// is the strength a switch's data input arrives with.
constexpr uint8_t kSmall    = 1 << 0;
constexpr uint8_t kMedium   = 1 << 1;
constexpr uint8_t kWeak     = 1 << 2;
constexpr uint8_t kPull     = 1 << 3;
constexpr uint8_t kStrong   = 1 << 4;
constexpr uint8_t kSupply   = 1 << 5;
constexpr uint8_t kAnyLevel = kSmall | kMedium | kWeak | kPull | kStrong | kSupply;

// What nmos, pmos and cmos do to a strength (LRM 28.13): pass it on, except that
// supply becomes strong.
uint8_t mos_pass_levels(uint8_t in) {
    return static_cast<uint8_t>((in & ~kSupply) | ((in & kSupply) != 0 ? kStrong : 0));
}

// What the resistive switches do (LRM 28.14, Table 28-8): supply and strong become
// pull, pull weak, weak medium, medium and small small.
uint8_t mos_reduce_levels(uint8_t in) {
    uint8_t out = 0;
    out |= (in & (kSupply | kStrong)) != 0 ? kPull : 0;
    out |= (in & kPull) != 0 ? kWeak : 0;
    out |= (in & kWeak) != 0 ? kMedium : 0;
    out |= (in & (kMedium | kSmall)) != 0 ? kSmall : 0;

    return out;
}

// Whether a packed drive strength pair can drive a value weaker than strong: a side
// that drives (not highz) at weak or pull. Supply is reduced to strong by a MOS
// switch (LRM 28.13), so it is not weak here.
bool strength_may_be_weak(uint16_t packed) {
    const auto weak = [](uint32_t level) { return level == 1 || level == 2; };

    return weak(packed & 0xFF) || weak(packed >> 8);
}

} // namespace

// The multi-driver reducer for a net kind: wire/tri/uwire resolve to X on a
// 0-vs-1 conflict; wand/triand fold wired-AND, wor/trior wired-OR (LRM 6.6).
// Other kinds never reach here (collect_scope_signals rejects them).
hir::Inst::Tag Lowerer::net_resolve_tag(NetType::NetKind kind) {
    switch (kind) {
        case NetType::WAnd:
        case NetType::TriAnd:
            return hir::Inst::Tag::WandRes;
        case NetType::WOr:
        case NetType::TriOr:
            return hir::Inst::Tag::WorRes;
        default:
            // wire / tri / uwire, and tri0 / tri1 (whose drivers resolve as
            // wire before the pull fills undriven bits, net_pull_value).
            return hir::Inst::Tag::WireRes;
    }
}

// The resistive-pull value of a tri0 / tri1 net (LRM 6.6.4), or nullopt for a
// net kind with no pull.
std::optional<int> Lowerer::net_pull_value(NetType::NetKind kind) {
    switch (kind) {
        case NetType::Tri0:
        case NetType::Supply0:
            return 0;
        case NetType::Tri1:
        case NetType::Supply1:
            return 1;
        default:
            return std::nullopt;
    }
}

// Strength level of a net kind's built-in pull: Supply (4) for supply0/1,
// Pull (2) for tri0/1. Only meaningful when net_pull_value has a value.
uint8_t Lowerer::net_pull_strength(NetType::NetKind kind) {
    return (kind == NetType::Supply0 || kind == NetType::Supply1) ? 4 : 2;
}

// Whether Clotho models `kind`, so a net can have it. An allowlist with no
// default: a kind slang gains has to be classified here (-Werror=switch).
bool Lowerer::is_modeled_net_kind(NetType::NetKind kind) {
    switch (kind) {
        case NetType::Wire:
        case NetType::Tri:
        case NetType::UWire:
        case NetType::WAnd:
        case NetType::TriAnd:
        case NetType::WOr:
        case NetType::TriOr:
        case NetType::Tri0:
        case NetType::Tri1:
        case NetType::Supply0:
        case NetType::Supply1:
            return true;
        // TODO: trireg stores charge (LRM 6.6.4), interconnect is a net with no
        // type of its own (6.6.8, 23.3.3.7.1) and a user-defined nettype
        // resolves through its own function (6.6.7); Clotho models none of them.
        case NetType::TriReg:
        case NetType::Interconnect:
        case NetType::UserDefined:
        case NetType::Unknown:
            return false;
    }

    return false;
}

// The net type `net` has: its simulated net's when an inout port collapsed a
// net onto it (sim_nets_), else `declared`'s -- the symbol that declared it.
NetType::NetKind Lowerer::simulated_kind(const NetSymbol& declared, ir::Signal net) const {
    const auto it = sim_nets_.find(static_cast<uint32_t>(net));

    return it != sim_nets_.end() ? it->second.type->netKind : declared.netType.netKind;
}

// LRM 23.3.3.7 and Table 23-1: the net type of the net an inout port collapses.
//
// An inout port is "a non-strength-reducing transistor connection" (23.3.3), and
// 23.3.3.7 lets the nets on both sides of a port "take on the same type": the
// two merge into one simulated net of the type the table gives for the
// (internal, external) pair, "the delay specified for the dominating net"
// included. build_inout_aliases makes the merge (both symbols share one
// signal); this decides what the merged net is. That is a fact of the net's
// OWNER, the symbol that declared the signal: the resolution function
// (net_resolve_tag), the pull of a tri0/tri1/supply net and the net delay all
// follow the simulated net, settled once Collect has met every port
// (finalize_sim_nets). A child's IR never reads it -- its drivers store into
// contributions the owner binds (contribute) -- so instances of one
// specialization stay one unit whichever net they are connected to.
//
// What the clause leaves open, and how it is read here:
//  - Several levels. A net reaches a leaf through a chain of inout ports: a net
//    of the top, the port net of a middle module, the port net of a leaf. Each
//    port is one pairwise collapse, and its external net, "the net specified in
//    the module instantiation", is the net the ports above it have made, so the
//    table is applied outside-in with the type the net has taken on so far as
//    the external type. Collect meets the ports in that order (an instance's
//    before any of its children's, siblings in declaration order), so the fold
//    is a walk in Collect order.
//  - Order. A pair where neither type dominates the other (wand against wor,
//    tri0 against tri1, ...) goes to "external" and is a `warn` cell, so a result
//    that depends on the fold order is always reported: over every (net, port,
//    port) triple of the table, all 32 that fold differently when the two ports
//    swap warn in both orders, and the 4 three-level chains whose inside-out
//    fold differs from the outside-in one (a trireg over a wand or wor over a
//    tri0 or tri1) warn in both.
//  - Warnings. slang reports `net-inconsistent` at each port connection whose
//    DECLARED types make a `warn` cell. The external type this fold uses can
//    differ from the declared one below the first level; a pair that is a
//    `warn` cell only for the former has not been reported, so it is here.
//  - Dominating net. A pair the table gives to "external" keeps the dominating
//    net the external one, so the net delay stays the external net's.
//  - Interconnect (23.3.3.7.1). The merged net takes the other net's type, and
//    NetType::getSimulatedNetType does that, so a port or a middle net declared
//    `interconnect` is transparent. Clotho models no interconnect net, so an
//    owner declared `interconnect` fails at its declaration
//    (collect_scope_signals) and a simulated net is never one.
//  - uwire. Never an inout port's net: slang rejects it on either side
//    (InOutUWirePort, InOutUWireConn).
//
// NetType::getSimulatedNetType is the table: its type and warn flag agree with
// all 81 cells of Table 23-1 as printed in the LRM.
void Lowerer::collapse_port_net(const PortConnection& pc,
                                const NetSymbol&      internal,
                                const NetSymbol&      external,
                                ir::Signal            target) {
    SimNet& sim = sim_nets_.try_emplace(static_cast<uint32_t>(target), SimNet{ &external.netType, &external, &external })
                    .first->second;

    bool           pair_warns = false;
    const NetType& result     = NetType::getSimulatedNetType(internal.netType, *sim.type, pair_warns);
    bool           declared_warns = false;
    NetType::getSimulatedNetType(internal.netType, external.netType, declared_warns);
    if (pair_warns && !declared_warns) {
        report_once(Severity::Warning,
                    W(4),
                    "net type '" + std::string(internal.netType.name) + "' of port '" + std::string(pc.port.name) +
                      "' is inconsistent with net type '" + std::string(sim.type->name) +
                      "', which the net it is connected to has taken on through the ports above it (LRM 23.3.3.7, "
                      "Table 23-1); the simulated net is '" +
                      std::string(result.name) + "'",
                    to_source_span(pc.getExpression()->sourceRange));
    }
    if (&result == &internal.netType && sim.type != &internal.netType) {
        sim.type       = &internal.netType;
        sim.dominating = &internal;
    }
}

// The simulated nets once Collect has met every inout port: what each
// signal's net type decides, taken from the net that dominates it.
void Lowerer::finalize_sim_nets() {
    for (const auto& [net_u, sim] : sim_nets_) {
        const NetSymbol&       dominating = *sim.dominating;
        const NetType::NetKind kind       = sim.type->netKind;
        cur_range_                        = slang::SourceRange{ dominating.location, dominating.location };
        if (!is_modeled_net_kind(kind)) {
            unsupported(E(193),
                        std::string(kUnmodeledNetType) + ": the simulated net of '" + std::string(dominating.name) +
                          "' (LRM 23.3.3.7) is " + std::string(sim.type->name));
        }

        // The pull collect_scope_signals recorded is the owner's own.
        net_pull_.erase(net_u);
        if (const std::optional<int> pull = net_pull_value(kind)) {
            const auto scope = signal_scope_.find(net_u);
            if (scope == signal_scope_.end()) {
                internal_error("internal: a simulated net's signal is in no instance scope");
            }
            net_pull_[net_u] = PullInfo{
                *pull, scope->second, module_.signal(static_cast<ir::Signal>(net_u)).loc, net_pull_strength(kind)
            };
        }
        // A net Collect already marked resolved (a force, a net delay) got the
        // reducer of its declared kind.
        if (resolved_nets_.contains(net_u)) {
            net_resolve_op_[net_u] = net_resolve_tag(kind);
        }
        // "The simulated net shall take the delay specified for the dominating
        // net": the owner's delay goes when another net dominates it, and the
        // dominating net's own takes its place, in the time unit of the module
        // that declares it (net_delay_of), which is not the owner's.
        if (sim.dominating != sim.owner) {
            net_delay_.erase(net_u);
            if (dominating.getDelay() != nullptr && dominating.getInitializer() == nullptr) {
                net_delay_.emplace(net_u, net_delay_of(dominating));
                if (resolved_nets_.insert(net_u).second) {
                    net_resolve_op_[net_u] = net_resolve_tag(kind);
                }
            }
        }
    }
}

// The delay of a net declared with one (LRM 28.16) and the multipliers of its time
// unit. The unit is the declaring module's (LRM 3.14.1), read from the net itself:
// the delay is lowered once the whole top is walked, and a net that dominates an
// inout port's net (LRM 23.3.3.7) is declared in an instance other than the owner's.
Lowerer::NetDelay Lowerer::net_delay_of(const NetSymbol& net) {
    const Expression* expr = single_delay_expr(*net.getDelay());
    if (expr == nullptr) {
        unsupported(E(194), std::string(kNetDelayTriple));
    }
    NetDelay d{ expr, 1, 1 };
    if (tick_fs_ != 0) {
        if (const auto ts = effective_time_scale(*net.getParentScope(), true)) {
            d.time_mul       = tsv_to_fs(ts->base) / tick_fs_;
            d.prec_over_tick = tsv_to_fs(ts->precision) / tick_fs_;
        }
    }
    return d;
}

ir::Index Lowerer::scaled_net_delay(const NetDelay& d, hir::Builder& b) {
    const Restore<uint64_t> mul(time_mul_, d.time_mul);
    const Restore<uint64_t> prec(prec_over_tick_, d.prec_over_tick);
    return scaled_delay(*d.expr, b);
}

// Input and output ports against LRM 23.3.3.7.
//
// 23.3.3 makes an input or output port "a continuous assignment from source to
// sink", and wire_ports lowers exactly that: the sink net keeps its own type and
// resolves its drivers, the port copy among them, as that type says. 23.3.3.7
// only lets the nets on both sides of a port "take on the same type" and calls
// merging them "permissible", so an implementation that keeps them apart
// conforms, and where the LRM allows both behaviors Clotho takes the fastest
// and simplest (docs/PRINCIPLES.md): no merge, no second net type to track per
// port, nothing for a design whose ports connect similar nets. What the LRM
// attaches to not merging is warnings. Table 23-1's `warn` cells are slang's
// (`net-inconsistent`, for a port of any direction); 23.3.3.6 is this one: "If
// the net on either side of a port has the net type uwire, a warning shall be
// issued if the nets are not merged into a single net, as described in
// 23.3.3.7." (inout ports do merge, collapse_port_net, and slang rejects a uwire
// on them.)
void Lowerer::check_value_port_nets(const PortSymbol& p, const Expression& expr) {
    slang::SmallVector<PortSymbol::NetTypeRange, 4> internal;
    p.getNetTypes(internal);
    slang::SmallVector<PortSymbol::NetTypeRange, 4> external;
    PortSymbol::getNetRanges(expr, external);
    const auto is_uwire = [](const PortSymbol::NetTypeRange& r) { return r.netType->netKind == NetType::UWire; };
    if (std::ranges::none_of(internal, is_uwire) && std::ranges::none_of(external, is_uwire)) {
        return;
    }
    report_once(Severity::Warning,
                W(5),
                "the nets of port '" + std::string(p.name) +
                  "' are not merged, so the single-driver restriction of the uwire net on this connection (LRM 6.6.2) "
                  "is not enforced across it (LRM 23.3.3.6)",
                to_source_span(expr.sourceRange));
}

// Record that bits `reg` of a net gained a continuous driver; a driver that
// overlaps a previously recorded one makes the net resolved. Non-net symbols are
// ignored (slang already rejects multiple continuous drivers on variables).
void Lowerer::record_net_driver_region(const ValueSymbol& raw, const NetBits& reg) {
    // Canonicalize first: a net driven through an interface modport output
    // (`assign p.sig = …`) arrives as a ModportPort proxy (kind != Net) that
    // would otherwise bypass driver tracking — the underlying interface net
    // still needs multi-driver detection.
    const ValueSymbol& sym = canonical_value_symbol(raw);
    if (sym.kind != SymbolKind::Net) {
        return;
    }
    const ir::Signal sig  = signal_of(sym);
    const auto       net  = static_cast<uint32_t>(sig);
    // The net type is the signal's, not this driver's: a driver reached through
    // an inout port names the child's net, whose type the simulated net (LRM
    // 23.3.3.7) may have replaced, and which driver is met first is no basis
    // for a resolution function.
    const NetType::NetKind kind = simulated_kind(sym.as<NetSymbol>(), sig);
    // A tri0/tri1 net needs a resolver from its very first driver: a single
    // tri-state driver still pulls to 0/1 whenever it is off. Other kinds
    // resolve only once a second driver overlaps an existing one.
    const bool has_pull = net_pull_value(kind).has_value();
    auto&      regions  = net_driven_[net];
    bool       resolve  = has_pull;
    for (const NetBits& p : regions) {
        if (reg.overlaps(p)) {
            // Emit routes every driver of a resolved net to its own slot and
            // folds them through the net-kind's reducer (wire -> X on
            // conflict, wand/wor -> wired-AND/OR), then applies any pull.
            resolve = true;
            break;
        }
    }
    if (resolve && resolved_nets_.insert(net).second) {
        net_resolve_op_[net] = net_resolve_tag(kind);
    }
    regions.push_back(reg);
}

// A whole-net driver (whole named net, dynamic select, port copy, net-decl
// init): covers every element and every bit, so it conflicts with any other
// driver of the same net.
void Lowerer::record_net_driver_whole(const ValueSymbol& sym) {
    record_net_driver_region(sym, whole_net());
}

// Force a net to resolve through a resolver process even with a single driver
// (a pullup/pulldown is a lone permanent driver whose value must still fold by
// strength against any other driver). Mirrors the tri0/tri1 has_pull path.
void Lowerer::force_net_resolved(ir::Signal net) {
    const auto net_u = static_cast<uint32_t>(net);
    if (resolved_nets_.insert(net_u).second) {
        net_resolve_op_[net_u] = hir::Inst::Tag::WireRes;
    }
}

// The root value symbol of an lvalue select chain, or null for shapes with
// no single named root.
const ValueSymbol* Lowerer::lvalue_root(const Expression& e) {
    switch (e.kind) {
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue:
            return &e.as<ValueExpressionBase>().symbol;
        case ExpressionKind::ElementSelect:
            return lvalue_root(e.as<ElementSelectExpression>().value());
        case ExpressionKind::RangeSelect:
            return lvalue_root(e.as<RangeSelectExpression>().value());
        case ExpressionKind::MemberAccess: {
            const auto& access = e.as<MemberAccessExpression>();
            // A static property is a variable itself, whichever handle names it (LRM 8.9).
            if (const auto* prop = access.member.as_if<slang::ast::ClassPropertySymbol>();
                prop != nullptr && prop->lifetime == slang::ast::VariableLifetime::Static) {
                return prop;
            }
            return lvalue_root(access.value());
        }
        case ExpressionKind::Conversion:
            return lvalue_root(e.as<ConversionExpression>().operand());
        default:
            return nullptr;
    }
}

// An elaboration-time constant (parameter/localparam, enum member, genvar,
// specparam) has a value but no signal storage. A whole reference folds at
// the NamedValue case; a bit/part/element-select of one does not root at a
// signal, so it must be folded rather than routed through signal_of.
bool Lowerer::is_elaboration_constant(const ValueSymbol& s) {
    switch (s.kind) {
        case SymbolKind::Parameter:
        case SymbolKind::EnumValue:
        case SymbolKind::Genvar:
        case SymbolKind::Specparam:
            return true;
        default:
            return false;
    }
}

// Fold a select whose base is an elaboration constant (e.g. `P[W-1:0]`,
// LRM 11.2.1) into a constant. Returns nullopt when the base is signal-
// backed (normal path) or when the select itself is not constant — e.g. a
// runtime index into a constant array, which stays an unsupported gap
// rather than a hard eval failure here.
std::optional<ir::Index> Lowerer::try_lower_constant_select(const Expression& expr, hir::Builder& b, ir::SourceLoc l) {
    const ValueSymbol* root = lvalue_root(expr);
    if (root == nullptr || !is_elaboration_constant(*root)) {
        return std::nullopt;
    }
    const slang::ConstantValue cv = fold_const(expr, Fold::Runtime);
    if (cv.bad()) {
        return std::nullopt;
    }

    return b.constant(lower_constant(cv, *expr.type), l);
}

// Provide a select's base as an lvalue. A signal-backed base lowers the
// usual way; a packed elaboration-constant base (a parameter with no
// storage, indexed by a runtime value — e.g. `PMP_HARDWIRED[i]` with a
// procedural loop variable in hazard3_pmp.v) is spilled into a fresh temp
// cell so the runtime bit/part-select has something to read. A constant
// select of such a base is already folded upstream by
// try_lower_constant_select, so this path is the runtime-index case only.
ir::Place Lowerer::select_base_lvalue(const Expression& base, hir::Builder& b, ir::SourceLoc l) {
    const ValueSymbol* root = lvalue_root(base);
    if (root != nullptr && is_elaboration_constant(*root) && base.type->getCanonicalType().isIntegral()) {
        const slang::ConstantValue cv = fold_const(base, Fold::Runtime);
        if (!cv.bad()) {
            const ir::Place tmp = make_arg_temp(lower_type(*base.type), b, l);
            b.write(tmp, b.constant(lower_constant(cv, *base.type), l), l);
            return tmp;
        }
    }

    // A packed concatenation / replication has no lvalue root to address, so
    // a bit/part-select of it (`{a,b}[7:0]`, `{2{a}}[i]`) is spilled into a
    // fresh temp cell for the runtime select to read — same shape as the
    // elaboration-constant spill above. A fully-constant select folds
    // upstream (try_lower_constant_select), so this is the runtime case only.
    if ((base.kind == ExpressionKind::Concatenation || base.kind == ExpressionKind::Replication) &&
        base.type->getCanonicalType().isIntegral()) {
        const ir::Place tmp = make_arg_temp(lower_type(*base.type), b, l);
        b.write(tmp, lower_expr(base, b), l);
        return tmp;
    }

    return lower_lvalue(base, b, Access::Read);
}

// Record the net-driver coverage of one continuous-assignment lvalue. Each operand
// of a concatenation or assignment pattern is driven, at the bits net_bits gives.
void Lowerer::record_net_driver(const Expression& lhs) {
    const auto drive = [&](const Expression& place) {
        const ValueSymbol* root = lvalue_root(place);
        if (root == nullptr || root->kind != SymbolKind::Net) {
            // Non-net or shapes rejected by lower_lvalue: nothing to track.
            return;
        }
        // A contribution through an aliasing port is full width (contribute), so
        // it overlaps every other driver of the net, and a net with one is resolved
        // the moment it has a second driver, disjoint or not.
        record_net_driver_region(*root, contribution_port(place) != nullptr ? whole_net() : net_bits(place, *root));
    };
    for_each_target(lhs, drive, [](const Expression&) {});
}

namespace {
// The number of bits of a value of `type`, numbered as Lowerer::NetBits does, or 0
// when the type, or a part of it, has no fixed number of bits.
uint64_t flat_width(const slang::ast::Type& type) {
    const slang::ast::Type& t = type.getCanonicalType();
    if (const auto* arr = t.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
        return arr->range.fullWidth() * flat_width(arr->elementType);
    }
    if (t.isUnpackedStruct() || t.isUnpackedUnion()) {
        uint64_t total = 0;
        for (const FieldSymbol& f : t.as<Scope>().membersOfType<FieldSymbol>()) {
            const uint64_t w = flat_width(f.getType());
            if (w == 0) {
                return 0;
            }
            total = t.isUnpackedStruct() ? total + w : std::max(total, w);
        }
        return total;
    }
    return t.isIntegral() || t.isFloating() ? t.getBitWidth() : 0;
}

// Where the bits of the member `field` of the struct or union `type` begin.
uint64_t member_offset(const slang::ast::Type& type, const FieldSymbol& field) {
    const slang::ast::Type& t = type.getCanonicalType();
    if (t.isUnpackedUnion()) {
        return 0;
    }
    if (!t.isUnpackedStruct()) {
        return field.bitOffset; // LRM 7.2.1
    }
    uint64_t at = 0;
    for (const FieldSymbol& f : t.as<Scope>().membersOfType<FieldSymbol>()) {
        if (&f == &field) {
            break;
        }
        at += flat_width(f.getType());
    }
    return at;
}
} // namespace

// Every select of the chain is a window on what the one before selected, and only
// the bits that are there count (LRM 11.5.1). So the chain is followed from the
// root outward, each window intersected with the bits its base has: a window that
// reaches past an element does not spill into the one beside it.
Lowerer::NetBits Lowerer::net_bits(const Expression& lhs, const ValueSymbol& root, Fold mode) {
    // Collect select steps leaf-first; they are applied root-first.
    slang::SmallVector<const Expression*, 4> steps;
    for (const Expression* cur = &lhs;;) {
        if (cur->kind == ExpressionKind::ElementSelect) {
            steps.push_back(cur);
            cur = &cur->as<ElementSelectExpression>().value();
        } else if (cur->kind == ExpressionKind::RangeSelect) {
            steps.push_back(cur);
            cur = &cur->as<RangeSelectExpression>().value();
        } else if (cur->kind == ExpressionKind::MemberAccess) {
            steps.push_back(cur);
            cur = &cur->as<MemberAccessExpression>().value();
        } else if (cur->kind == ExpressionKind::Conversion) {
            cur = &cur->as<ConversionExpression>().operand();
        } else {
            break;
        }
    }

    std::ranges::reverse(steps);
    return flat_bits(root.getType(), steps, mode);
}

// The bits that `selects` name of a variable of type `type`, the first of them applied to the variable.
Lowerer::NetBits Lowerer::flat_bits(const slang::ast::Type&            type,
                                    std::span<const Expression* const> selects,
                                    Fold                               mode) {
    const uint64_t total = flat_width(type);
    if (total == 0) {
        return whole_net();
    }
    int64_t       start = 0; // where the selected value begins, which may be outside the bits that exist
    int64_t       lo = 0, hi = static_cast<int64_t>(total);
    const NetBits none{ .kind = NetBits::Kind::None, .lo = 0, .width = 0 };
    bool          through_union = false;
    for (const Expression* step : selects) {
        const NetBits run_time{ .kind  = NetBits::Kind::RunTime,
                                .lo    = static_cast<uint64_t>(lo),
                                .width = static_cast<uint64_t>(hi - lo) };

        int64_t offset = 0; // of the window from the start of its base
        int64_t width  = 0;
        if (const auto* ma = step->as_if<MemberAccessExpression>()) {
            const auto* field = ma->member.as_if<FieldSymbol>();
            if (field == nullptr) {
                return run_time;
            }
            through_union |= ma->value().type->getCanonicalType().isUnpackedUnion();
            offset = static_cast<int64_t>(member_offset(*ma->value().type, *field));
            width  = static_cast<int64_t>(flat_width(*ma->type));
        } else {
            const auto*       es    = step->as_if<ElementSelectExpression>();
            const auto*       rs    = step->as_if<RangeSelectExpression>();
            const Expression& value = es != nullptr ? es->value() : rs->value();

            const slang::ast::Type& vt  = value.type->getCanonicalType();
            const auto*             arr = vt.as_if<slang::ast::FixedSizeUnpackedArrayType>();
            if (arr == nullptr && !vt.isIntegral()) {
                return run_time;
            }
            // The width of one element: of an unpacked array, of a packed array (a
            // whole sub-vector of a multi-dimensional one), or 1 bit.
            const auto*                pa    = vt.as_if<slang::ast::PackedArrayType>();
            const int64_t              w     = arr != nullptr  ? static_cast<int64_t>(flat_width(arr->elementType))
                                               : pa != nullptr ? static_cast<int64_t>(pa->elementType.getBitWidth())
                                                               : 1;
            const slang::ConstantRange range = arr != nullptr ? arr->range : vt.getFixedRange();

            // An index as a distance in elements from the right bound of the range,
            // or nullopt when it has x or z, or does not fit, and so names nothing.
            // `run` is set when it is not a constant.
            bool       run = false;
            const auto at  = [&](const Expression& index) -> std::optional<int64_t> {
                const slang::ConstantValue cv = fold_const(index, mode);
                if (!cv.isInteger()) {
                    run = true;
                    return std::nullopt;
                }
                const std::optional<int32_t> v = cv.integer().as<int32_t>();
                if (!v) {
                    return std::nullopt;
                }
                return range.isDescending() ? int64_t{ *v } - range.right : range.right - int64_t{ *v };
            };

            int64_t                first = 0, count = 1;
            std::optional<int64_t> a, z;
            if (es != nullptr) {
                a = z = at(es->selector());
            } else if (rs->getSelectionKind() == RangeSelectionKind::Simple) {
                a = at(rs->left());
                z = at(rs->right());
            } else {
                // An indexed part-select (`+:` / `-:`) with a constant base: `count`
                // elements, from the base element away from or towards the right bound.
                count = static_cast<int64_t>(const_uint(rs->right(), "an indexed part-select width (LRM 11.5.1)"));
                a     = at(rs->left());
                if (a) {
                    const bool down = rs->getSelectionKind() == RangeSelectionKind::IndexedDown;
                    if (down == range.isDescending()) {
                        *a -= count - 1;
                    }
                    z = *a + count - 1;
                }
            }
            if (run) {
                return run_time;
            }
            if (!a || !z) {
                return none;
            }
            first  = std::min(*a, *z);
            count  = std::max(*a, *z) - first + 1;
            offset = first * w;
            width  = count * w;
        }
        start += offset;
        lo = std::max(lo, start);
        hi = std::min(hi, start + width);
        if (lo >= hi) {
            return none;
        }
    }

    return NetBits{ .kind          = NetBits::Kind::Fixed,
                    .lo            = static_cast<uint64_t>(lo),
                    .width         = static_cast<uint64_t>(hi - lo),
                    .skip          = static_cast<uint32_t>(lo - start),
                    .through_union = through_union };
}

// The place of bits [lo, lo + width) of `whole`, a value of `type`, numbered as
// NetBits does. They lie within one packed leaf. The members of an unpacked union
// share their storage in no bit order, so a union is not looked into.
ir::Place Lowerer::bits_place(ir::Place               whole,
                              const slang::ast::Type& type,
                              uint64_t                lo,
                              uint64_t                width,
                              hir::Builder&           b,
                              ir::SourceLoc           l) {
    const slang::ast::Type& t = type.getCanonicalType();
    if (const auto* arr = t.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
        const uint64_t  w     = flat_width(arr->elementType);
        const auto      k     = static_cast<int64_t>(lo / w);
        const int64_t   index = arr->range.isDescending() ? arr->range.right + k : arr->range.right - k;
        const ir::Place element =
          b.elem_select(whole, iconst(make_int_type(32, false), static_cast<uint32_t>(index), b, l), lower_type(t), l);
        return bits_place(element, arr->elementType, lo % w, width, b, l);
    }
    if (t.isUnpackedStruct()) {
        uint64_t at = 0;
        for (const FieldSymbol& f : t.as<Scope>().membersOfType<FieldSymbol>()) {
            const uint64_t w = flat_width(f.getType());
            if (lo < at + w) {
                const ir::Place member = b.member_select(whole, f.fieldIndex, lower_type(t), l);
                return bits_place(member, f.getType(), lo - at, width, b, l);
            }
            at += w;
        }
        internal_error("internal: a bit past the members of a struct");
    }
    if (lo == 0 && width == flat_width(t)) {
        return whole;
    }
    return b.part_select(whole, static_cast<uint32_t>(lo + width - 1), static_cast<uint32_t>(lo), l);
}

// Whether an lvalue is a whole-net reference (the entire net, no element /
// range / member select). A whole-net driver writes every bit of its slot,
// so V1 resolution needs no per-bit undriven handling. A select of any kind
// is a partial driver (deferred).
bool Lowerer::is_whole_net_lvalue(const Expression& e) {
    switch (e.kind) {
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue:
            return true;
        case ExpressionKind::Conversion:
            return is_whole_net_lvalue(e.as<ConversionExpression>().operand());
        default:
            return false;
    }
}

// The resolved net an lvalue roots at, or nullopt when the net has a single
// driver (the common case) or the lvalue does not root at a net.
std::optional<ir::Signal> Lowerer::resolved_net_of(const Expression& lhs) {
    const ValueSymbol* root = lvalue_root(lhs);
    if (root == nullptr) {
        return std::nullopt;
    }
    const ValueSymbol& sym = canonical_value_symbol(*root);
    if (sym.kind != SymbolKind::Net) {
        return std::nullopt;
    }
    const auto net = signal_of(sym);
    if (!resolved_nets_.contains(static_cast<uint32_t>(net))) {
        return std::nullopt;
    }
    return net;
}

// Allocate a fresh full-width driver slot for one driver of resolved `net`
// and register it (in the net's own scope) for the resolver to fold. Slots
// power up like any signal; a tri-state driver writes its own Z, and a
// driver that always writes the whole net leaves no undriven bits.
// Allocate a fresh full-width slot for one driver of `net` (slot type == net
// type, so a partial driver's slot still spans the whole net with z in its
// undriven bits). Registered in the net's scope; cross-scope drivers fail.
// Drive-strength level (LRM 28.11), ordered HighZ < Weak < Pull < Strong <
// Supply; a default (unspecified) driver is Strong. Only these definite drive
// strengths are modeled (charge strengths large/medium/small are trireg, not
// supported). A strength is a compile-time constant threaded to the resolver.
uint8_t Lowerer::strength_level(const std::optional<slang::ast::DriveStrength>& s) {
    if (!s.has_value()) {
        return 3; // default Strong
    }
    switch (*s) {
        case slang::ast::DriveStrength::Supply:
            return 4;
        case slang::ast::DriveStrength::Strong:
            return 3;
        case slang::ast::DriveStrength::Pull:
            return 2;
        case slang::ast::DriveStrength::Weak:
            return 1;
        case slang::ast::DriveStrength::HighZ:
            return 0;
    }
    return 3;
}

// Pack a driver's (strength0, strength1) pair into one u16 for storage parallel
// to its slot; high byte = strength0 (0-value drive), low byte = strength1.
uint16_t Lowerer::pack_strength(
  const std::pair<std::optional<slang::ast::DriveStrength>, std::optional<slang::ast::DriveStrength>>& ds) {
    return static_cast<uint16_t>((strength_level(ds.first) << 8) | strength_level(ds.second));
}

// `program_driver` is for the caller that knows the answer without
// `in_program_`: a program's PORT copy is emitted by wire_ports while the
// PARENT instance's members lower, so the flag there is the parent's answer
// -- false, since a program can only be instantiated in a design scope. The
// same split, for the same reason, as add_continuous_process.
ir::Signal Lowerer::alloc_driver_slot(ir::Signal net, ir::SourceLoc l, uint16_t strength, bool program_driver) {
    return alloc_slot_in(cur_scope_id(), net, l, strength, program_driver);
}

ir::Signal Lowerer::alloc_slot_in(uint32_t scope, ir::Signal net, ir::SourceLoc l, uint16_t strength, bool program_driver) {
    const auto net_u        = static_cast<uint32_t>(net);
    const auto existing     = resolved_scope_.find(net_u);
    const bool first_driver = existing == resolved_scope_.end();
    // Every driver of a resolved net passes through here, so this is the one
    // place that can see "some driver of this net is program-side" without
    // each caller remembering to say so (LRM 24.3.2; emit_wire_resolvers
    // turns it into a reactive-home resolver).
    if (program_driver || in_program_) {
        program_driven_nets_.insert(net_u);
    }
    // The drivers of this net can live in different instance scopes (e.g. a
    // shared interface net whose header port is bound from the parent AND
    // separately driven by a bind-inserted module reaching it through an
    // upward hierarchical reference). Every driver SLOT is a design-wide
    // ir::Signal regardless of which scope discovers it (the scope it is
    // registered under is only where its unit stores it; every load/store of
    // it addresses it by its flat signal id) -- so the fold in
    // emit_wire_resolvers needs nothing new to reach a cross-scope slot. What
    // genuinely has no single right answer is which ONE scope the RESOLVER
    // process (the thing that reads every slot and writes the net) should be
    // attributed to, once its slots belong to more than one scope: no_scope
    // is the existing, already-supported answer for exactly this shape (a
    // process belonging to no single instance, like a package's initializers)
    // rather than an arbitrary pick of one driver's scope. A net whose slots
    // all belong to one instance -- every contribution through an aliasing
    // port is in its owner's -- resolves in that instance.
    const bool cross_scope = !first_driver && existing->second != ir::Process::no_scope && existing->second != scope;
    auto&      slots       = resolved_slots_[net_u];
    ir::SignalInfo info;
    // Named as the owning instance sees the net, and numbered per instance, so
    // every instance of one definition names its slots alike.
    const std::string& net_name = module_.signal(net).name;
    const auto         pre      = scope_prefix_.find(scope);
    const std::string& prefix   = pre != scope_prefix_.end() ? pre->second : std::string();
    const std::string  seen_as  = net_name.starts_with(prefix) ? net_name : prefix + net_name;
    const uint32_t     ordinal  = scope_slots_[(static_cast<uint64_t>(scope) << 32) | net_u]++;
    info.name                   = seen_as + "$drv" + std::to_string(ordinal);
    info.type                   = module_.signal(net).type;
    info.dir                    = ir::SignalInfo::Direction::Internal;
    ir::InstanceScope* node     = scope == ir::Process::no_scope ? nullptr : scope_node(scope);
    const ir::Signal   slot =
      node != nullptr ? register_hidden_signal_in(*node, std::move(info)) : register_hidden_signal(std::move(info));
    slots.push_back(slot);
    resolved_strengths_[net_u].push_back(strength); // parallel to slots
    if (cross_scope) {
        resolved_scope_[net_u] = ir::Process::no_scope;
    } else if (first_driver) {
        resolved_scope_[net_u] = scope;
    } // else: same scope as before, or already no_scope -- leave it.
    resolved_loc_[net_u] = l;
    return slot;
}

// The node of instance `id` in the scope tree: an ancestor of the instance
// being lowered in the common case, so the path is searched first. Null for an
// instance of another top, whose tree is not this Lowerer's.
ir::InstanceScope* Lowerer::find_node(uint32_t id) {
    for (auto it = scope_stack_.rbegin(); it != scope_stack_.rend(); ++it) {
        if ((*it)->id == id) {
            return *it;
        }
    }
    return find_scope_node(top_scope_, id);
}

ir::InstanceScope* Lowerer::scope_node(uint32_t id) {
    ir::InstanceScope* node = find_node(id);
    if (node == nullptr) {
        internal_error("internal: an instance scope is missing from the scope tree");
    }
    return node;
}

ir::Signal Lowerer::register_signal_in(ir::InstanceScope& node, ir::SignalInfo info) {
    const ir::Signal sig = module_.add_signal(std::move(info));
    node.signals.push_back(sig);
    signal_scope_[static_cast<uint32_t>(sig)] = node.id;
    return sig;
}

const Lowerer::AliasSymbol* Lowerer::contribution_port(const ValueSymbol& net) {
    const ValueSymbol& sym = canonical_value_symbol(net);
    if (sym.kind != SymbolKind::Net) {
        return nullptr;
    }
    const auto it = alias_syms_.find(&sym);
    if (it == alias_syms_.end() || it->second.scope != cur_scope_id() ||
        !sym.getType().getCanonicalType().isIntegral()) {
        return nullptr;
    }
    return &it->second;
}

// The aliasing port a continuous driver of the current instance drives
// through, if `left` is one it can contribute to: a whole integral net, or a
// constant packed range of one, that the instance reaches through an inout
// port (build_inout_aliases). Any other shape keeps its direct store through
// the port, which fails loudly if the net resolves.
const Lowerer::AliasSymbol* Lowerer::contribution_port(const Expression& left) {
    const ValueSymbol* root = lvalue_root(left);
    if (root == nullptr) {
        return nullptr;
    }
    const AliasSymbol* port = contribution_port(*root);
    if (port == nullptr || is_whole_net_lvalue(left)) {
        return port;
    }
    const ValueSymbol& sym = canonical_value_symbol(*root);
    const bool         packed_const =
      sym.getType().getCanonicalType().isIntegral() && net_bits(left, sym).kind == NetBits::Kind::Fixed;
    return packed_const ? port : nullptr;
}

std::optional<ir::Signal> Lowerer::driver_net_of(const Expression& left) {
    if (contribution_port(left) != nullptr) {
        return signal_of(canonical_value_symbol(*lvalue_root(left)));
    }
    return resolved_net_of(left);
}

ir::Signal Lowerer::driver_slot(ir::Signal        net,
                                const Expression& left,
                                ir::SourceLoc     l,
                                uint16_t          strength,
                                bool              program_driver) {
    return driver_slot_via(contribution_port(left), net, l, strength, program_driver);
}

ir::Signal Lowerer::driver_slot_via(
  const AliasSymbol* port, ir::Signal net, ir::SourceLoc l, uint16_t strength, bool program_driver) {
    if (port != nullptr) {
        return contribute(scope_stack_.size() - 1, port->port, net, l, strength, program_driver);
    }
    return alloc_driver_slot(net, l, strength, program_driver);
}

// A driver through an aliasing port stores into a contribution of its own
// instance, a bound port its parent binds (ir::Attribution::Contribution), so
// the body is the same whether the net has this one driver or many. The store
// is full width -- a partial driver carries Z in the bits it does not drive --
// so a contribution bound to the net itself, which only happens when it is the
// net's sole driver (a contribution overlaps every other driver, see
// record_net_driver), leaves the other bits z exactly as undriven bits are.
//
// Where the parent binds it depends on what the parent is. A parent that
// aliases the net through a port of its own re-exports the contribution as one
// of its own, so no ancestor names a descendant's; anything else -- the
// net's owner, or a parent that reaches the net by a hierarchical name -- binds
// it to the net when it does not resolve and to a fresh slot of the net's owner
// when it does, which is where the resolver lives too.
ir::Signal Lowerer::contribute(size_t             depth,
                               const std::string& port,
                               ir::Signal         net,
                               ir::SourceLoc      l,
                               uint16_t           strength,
                               bool               program_driver) {
    ir::InstanceScope& node  = *scope_stack_[depth];
    const uint32_t     scope = node.id;
    const uint32_t ordinal = contribution_ordinals_[std::to_string(scope) + "|" + port]++;
    const std::string name = port + "$drv" + std::to_string(ordinal);
    const auto        pre  = scope_prefix_.find(scope);
    ir::SignalInfo    info;
    info.name = (pre != scope_prefix_.end() ? pre->second : std::string()) + name;
    info.type = module_.signal(net).type;
    info.dir  = ir::SignalInfo::Direction::Internal;
    const ir::Signal signal = register_hidden_signal_in(node, std::move(info));

    const auto net_u  = static_cast<uint32_t>(net);
    ir::Signal target = net;
    const std::string* up = nullptr;
    if (depth > 0) {
        if (const auto ports = alias_ports_.find(scope_stack_[depth - 1]->id); ports != alias_ports_.end()) {
            if (const auto it = ports->second.find(net_u); it != ports->second.end()) {
                up = &it->second;
            }
        }
    }
    if (up != nullptr) {
        target = contribute(depth - 1, *up, net, l, strength, program_driver);
    } else if (resolved_nets_.contains(net_u)) {
        const auto owner = signal_scope_.find(net_u);
        target = alloc_slot_in(owner != signal_scope_.end() ? owner->second : cur_scope_id(), net, l, strength, program_driver);
    }
    owners_->attribution.contributions.push_back(
      ir::Attribution::Contribution{ .scope = scope, .name = name, .signal = signal, .target = target });
    return signal;
}

// A definite (2-state, z-free) all-0 or all-1 constant of `width` bits, in the
// 4-state plane encoding. Used to inject a tri0/tri1 pull as a synthetic
// Pull-strength driver into the strength fold.
ir::Ref Lowerer::def_constant_ref(uint32_t width, bool one) {
    slang::SVInt v(width, 0, /*isSigned=*/false);
    if (one) {
        v.setAllOnes();
    }
    return svint_to_ref(v, make_int_type(width, /*is_four=*/true));
}

// An all-Z constant of `width` bits. Used as the resolution identity in the
// undriven bits of a partial driver's slot value.
ir::Ref Lowerer::z_constant_ref(uint32_t width) {
    return svint_to_ref(slang::SVInt::createFillZ(width, /*isSigned=*/false), make_int_type(width, /*is_four=*/true));
}

// The full-width value one driver stages into its slot: for a whole-net
// driver the driven value itself; for a constant packed partial driver
// (`w[7:4] = ...`), the value placed at its bit range with Z — the
// resolution identity — in every other bit, so the resolver folds each bit
// only across the drivers that actually reach it. `driven` is the already-
// lowered right-hand value. Shapes V2 cannot slot (dynamic index, unpacked
// element) fail loudly.
ir::Index Lowerer::build_driver_slot_value(ir::Signal        net,
                                           const Expression& left,
                                           ir::Index         driven,
                                           hir::Builder&     b,
                                           ir::SourceLoc     l) {
    const ValueSymbol* root = lvalue_root(left);
    if (root != nullptr && !root->getType().getCanonicalType().isIntegral()) {
        // A packed vector or packed struct is integral and folds directly;
        // an unpacked array / unpacked struct net has no single packed plane.
        // TODO: per-element slots + a per-element resolver for unpacked nets.
        unsupported(E(186), "unpacked-array or unpacked-struct multiply-driven net is not supported");
    }
    const ir::Ref  net_ty = module_.signal(net).type;
    const uint32_t net_w  = module_.pool.layout(net_ty).width;
    if (is_whole_net_lvalue(left)) {
        return b.convert(driven, net_ty, root != nullptr && root->getType().isSigned(), l);
    }
    const NetBits reg = root != nullptr ? net_bits(left, *root) : whole_net();
    // Anything but constant bits of the net is not a slot-able partial.
    if (reg.kind == NetBits::Kind::RunTime) {
        // TODO: dynamic-index / unpacked-array-element partial drivers (a
        // runtime-varying region needs a per-activation Z refill or a
        // per-element resolver).
        unsupported(E(195), "dynamic or unpacked-array partial driver of a multiply-driven net is not supported");
    }
    if (module_.pool.layout(net_ty).domain != ir::Domain::Four) {
        // Not a gap: LRM 6.7.1 restricts a built-in net type's data type to a
        // 4-state integral type (or an unpacked aggregate of such), so every
        // net's storage can hold the Z background this builds — slang rejects
        // `wire bit [7:0] w;` outright (InvalidNetType), and a user-defined
        // nettype, the only way to declare a 2-state net (6.6.7 b), is refused
        // in collect_scope_signals. A 2-state MEMBER of a 4-state packed net
        // (`struct packed { bit [3:0] lo; logic [3:0] hi; }`) is a partial
        // driver of a 4-state net and takes the path below.
        internal_error("internal: resolved net storage is not 4-state");
    }
    if (reg.kind == NetBits::Kind::None) {
        return b.constant(z_constant_ref(net_w), l);
    }
    const auto      lo       = static_cast<uint32_t>(reg.lo);
    const auto      region_w = static_cast<uint32_t>(reg.width);
    const ir::Index rhs      = landing_bits(driven, static_cast<uint32_t>(left.type->getBitWidth()), reg, b, l);
    // Concatenation is MSB-first: { Z above the range, the value, Z below }.
    std::vector<ir::Index> parts;
    if (lo + region_w < net_w) {
        parts.push_back(b.constant(z_constant_ref(net_w - lo - region_w), l));
    }
    parts.push_back(rhs);
    if (lo > 0) {
        parts.push_back(b.constant(z_constant_ref(lo), l));
    }
    return parts.size() == 1 ? parts.front() : b.concat(parts, l);
}

// Reject a concatenation (or conversion-wrapped) lvalue any of whose operands
// drives a resolved net. Such an operand cannot route to a per-driver slot in
// V1 (a concat driver spans several nets at once), so storing it directly
// would race the resolver — fail loudly instead.
void Lowerer::reject_concat_resolved_driver(const Expression& lhs) {
    const auto reject = [&](const Expression& place) {
        if (resolved_net_of(place)) {
            // TODO: split a concatenation driver into per-net slot stores.
            unsupported(E(196), "concatenation driver of a multiply-driven net is not supported");
        }
    };
    for_each_target(lhs, reject, [](const Expression&) {});
}

// Stage one driver's full-width value into its slot, honouring a per-driver
// net delay. LRM 10.3.3 (`assign #d`) and LRM 28.16 (gate `#d`) put the delay
// on the DRIVER, ahead of resolution: the driver's own contribution
// transitions inertially and emit_wire_resolvers re-folds when any slot
// changes. Delaying the resolved net instead would smear every driver's
// timing together, so the delay always rides this slot store.
void Lowerer::store_driver_slot(ir::Signal        net,
                                const Expression* left,
                                ir::Signal        slot,
                                ir::Index         val,
                                const Expression* delay_expr,
                                hir::Builder&     b,
                                ir::SourceLoc     l) {
    const ir::Place lv = b.signal(slot, l);
    if (delay_expr == nullptr) {
        b.write(lv, val, l);
        return;
    }
    if (left != nullptr && !is_whole_net_lvalue(*left)) {
        // A partial driver's slot carries a Z background in the bits it does not
        // drive, but a slot powers up all-x and a delayed driver does not write it
        // until `now + d`, so the undriven bits would fold as x for the whole
        // initial window instead of z (iverilog: `assign #5 v[1:0]` beside
        // `assign v[3:2]` shows `v=11xx`). The slot powers up as the driver's own
        // initial output, x, in its bits and z elsewhere, stored by the run-once
        // initializers before any process runs. build_driver_slot_value has already
        // refused every region that is not a constant packed one.
        const ValueSymbol* root = lvalue_root(*left);
        assert(root != nullptr && "a partial driver slot is rooted at a net");
        const NetBits             reg      = net_bits(*left, *root);
        const uint32_t            net_w    = module_.pool.layout(module_.signal(net).type).width;
        const auto                lo       = static_cast<uint32_t>(reg.lo);
        const auto                region_w = static_cast<uint32_t>(reg.width); // 0 for a select outside the net
        std::vector<slang::SVInt> parts;
        if (lo + region_w < net_w) {
            parts.push_back(slang::SVInt::createFillZ(net_w - lo - region_w, false));
        }
        if (region_w != 0) {
            parts.push_back(slang::SVInt::createFillX(region_w, false));
        }
        if (lo > 0) {
            parts.push_back(slang::SVInt::createFillZ(lo, false));
        }
        const slang::SVInt seed = parts.size() == 1 ? parts.front() : slang::SVInt::concat(parts);
        if (!preinit_) {
            preinit_.emplace(module_, this);
        }
        hir::Builder& pb = *preinit_;
        pb.write(pb.signal(slot, l), pb.constant(svint_to_ref(seed, make_int_type(net_w, true)), l), l);
    }
    b.write(lv, val, l, ir::WriteTime::inertial(scaled_delay(*delay_expr, b)));
}

// Emit one continuous-assign driver of a resolved net: stage its value (whole
// net, or a constant packed sub-range with a Z background) into this driver's
// slot, sensitive to the RHS reads. A non-null `delay_expr` (`assign #d`, LRM
// 10.3.3) makes that slot store inertial, so this driver alone is delayed.
void Lowerer::emit_resolved_driver(ir::Signal                  net,
                                   const AssignmentExpression& a,
                                   const Expression&           left,
                                   hir::Builder&               b,
                                   ir::SourceLoc               l,
                                   uint16_t                    strength,
                                   const Expression*           delay_expr) {
    const ir::Index  val  = build_driver_slot_value(net, left, lower_expr(a.right(), b), b, l);
    const ir::Signal slot = driver_slot(net, left, l, strength);
    store_driver_slot(net, &left, slot, val, delay_expr, b, l);
    add_continuous_process(continuous_events(a), l, b);
}

// The value of type `ty` all of whose leaf elements are `val`, the value of one: `val`
// itself for a packed type, else a `fill` per array dimension.
ir::Index Lowerer::every_element(ir::Ref ty, ir::Index val, hir::Builder& b, ir::SourceLoc l) {
    const ir::Type& t = ir::types::type_of(module_.pool, ty);
    if (t.kind != ir::Type::Kind::UnpackedArray) {
        return val;
    }
    return b.fill(every_element(t.element, val, b, l), ty, l);
}

// Resolve every resolved net's driver slots at once (WireRes / WandRes / WorRes /
// StrengthRes) and store the resolved value into the net. One self-starting
// process per net, sensitive to all its slots; the net is written only here, so
// its readers wake on the resolved value. Runs once per top after Emit, when
// every driver has registered its slot.
void Lowerer::emit_wire_resolvers() {
    // Every net that needs a resolver: the ones with >= 2 (or, for tri0/tri1,
    // >= 1) drivers, plus driverless tri0/tri1 nets that still pull to 0/1.
    std::vector<uint32_t> nets;
    nets.reserve(resolved_slots_.size() + net_pull_.size() + forced_nets_.size());
    for (const auto& [net_u, slots] : resolved_slots_) {
        nets.push_back(net_u);
    }
    for (const auto& [net_u, pull] : net_pull_) {
        if (!resolved_slots_.contains(net_u)) {
            nets.push_back(net_u);
        }
    }
    // A forced net needs a resolver to inject its override even when it is
    // otherwise single-driver or undriven (an undriven forced net reverts to z
    // on release).
    for (const auto& [net_u, forced] : forced_nets_) {
        if (!resolved_slots_.contains(net_u) && !net_pull_.contains(net_u)) {
            nets.push_back(net_u);
        }
    }
    std::sort(nets.begin(), nets.end()); // deterministic process order

    for (const uint32_t net_u : nets) {
        const ir::Signal                  net = static_cast<ir::Signal>(net_u);
        const auto                        si  = resolved_slots_.find(net_u);
        const std::span<const ir::Signal> slots =
          si != resolved_slots_.end() ? std::span<const ir::Signal>(si->second) : std::span<const ir::Signal>();
        const auto pi = net_pull_.find(net_u);
        // An unpacked net with a force site: its drivers write `driven` in place of
        // the net, and there is nothing to fold.
        const auto driven = module_.net_driver_storage.find(net_u);
        const bool stored = driven != module_.net_driver_storage.end();

        const ir::SourceLoc l     = !slots.empty()          ? resolved_loc_[net_u]
                                    : pi != net_pull_.end() ? pi->second.loc
                                                            : ir::SourceLoc{ 0 };
        const uint32_t      scope = !slots.empty()          ? resolved_scope_[net_u]
                                    : pi != net_pull_.end() ? pi->second.scope
                                                            : ir::Process::no_scope;
        const hir::Inst::Tag op    = net_resolve_op_.contains(net_u) ? net_resolve_op_[net_u] : hir::Inst::Tag::WireRes;

        // A net resolves through the strength-weighted fold when any driver
        // has a non-default (not Strong/Strong) drive strength; otherwise one
        // strengthless resolution over all its drivers (WireRes / WandRes / WorRes).
        const auto                      st_it     = resolved_strengths_.find(net_u);
        const std::span<const uint16_t> strengths = st_it != resolved_strengths_.end()
                                                      ? std::span<const uint16_t>(st_it->second)
                                                      : std::span<const uint16_t>();
        const bool                      has_strength =
          std::any_of(strengths.begin(), strengths.end(), [](uint16_t s) { return s != 0x0303; });
        // A Supply pull (supply0/supply1) must beat a Strong driver, so it always
        // folds as a strength driver; a Pull pull (tri0/tri1) only when a real
        // driver carries an explicit strength (else the strengthless NetPull is
        // equivalent and cheaper).
        const bool supply_pull  = pi != net_pull_.end() && pi->second.strength >= 4;
        const bool use_strength = has_strength || supply_pull;

        const uint32_t net_w = module_.pool.layout(module_.signal(net).type).width;

        hir::Builder b(module_, this);
        // Fold the driver slots (a driverless tri0/tri1 net seeds all-Z, so
        // the pull sees only Z and fills the whole net with its pull value).
        ir::Index acc           = ir::kNoIndex;
        bool      pull_injected = false;
        if (slots.empty()) {
            if (!stored || pi != net_pull_.end()) {
                acc = b.constant(z_constant_ref(net_w), l);
            }
        } else if (use_strength) {
            if (op != hir::Inst::Tag::WireRes) {
                // Wired-AND / wired-OR nets combine drivers by value, not by
                // strength; mixing the two resolution models is not defined here.
                // TODO: drive strengths on wand/wor nets (LRM 6.6.1-6.6.3).
                unsupported(E(197), "drive strengths on a wand/wor net are not supported");
            }
            std::vector<ir::Index> slot_vals;
            std::vector<uint16_t>  str_vec(strengths.begin(), strengths.end());
            slot_vals.reserve(slots.size() + 1);
            for (const ir::Signal s : slots) {
                slot_vals.push_back(b.load(b.signal(s, l), l));
            }
            if (pi != net_pull_.end()) {
                // A tri0/tri1 (Pull) or supply0/supply1 (Supply) pull is a driver
                // of 0 / 1 at its strength, so it must compete in the strength
                // fold — a weaker driver loses to it — not just fill leftover Z as
                // net_pull does. Inject it as a synthetic driver and skip the
                // post-fold pull.
                const bool    one = pi->second.value != 0;
                const uint8_t str = pi->second.strength;
                slot_vals.push_back(b.constant(def_constant_ref(net_w, one), l));
                str_vec.push_back(one ? static_cast<uint16_t>(str)        // (highz0, strN)
                                      : static_cast<uint16_t>(str << 8)); // (strN, highz1)
                pull_injected = true;
            }
            acc = b.strength_res(slot_vals, str_vec, l);
        } else {
            std::vector<ir::Index> drivers;
            drivers.reserve(slots.size());
            for (const ir::Signal s : slots) {
                drivers.push_back(b.load(b.signal(s, l), l));
            }
            // One driver (a tri0/tri1, forced or delayed net) needs no resolution.
            acc = drivers.size() == 1 ? drivers[0] : b.net_res(op, drivers, l);
        }
        if (pi != net_pull_.end() && !pull_injected) {
            acc = b.net_pull(acc, static_cast<uint32_t>(pi->second.value), l);
        }
        // Store the driven value with the forced bits of each leaf over it (LRM
        // 10.6.2). Unforced bits keep the driven value, and z is preserved (positioned
        // stores, not a bitwise mask), so a re-run after a release reverts the bits it
        // freed. Each leaf's mask and value join the sensitivity so that force and
        // release re-run this process.
        //
        // A forced net takes its value in ONE store. A store wakes the net's waiters
        // from the transition it makes, so storing the fold and then the forced bits
        // over it showed them the fold for an instant: an edge and a change the force
        // forbids, since under a force the drivers change nothing a reader can see.
        // The overlay is built in a frame cell of the resolver function instead.
        const auto                             fs_it = forced_nets_.find(net_u);
        const ForcedNet*                       fn    = fs_it != forced_nets_.end() ? &fs_it->second : nullptr;
        const std::span<const NetForceLeaf>    leaves =
          fn != nullptr ? std::span<const NetForceLeaf>(fn->leaves) : std::span<const NetForceLeaf>();
        const ir::Ref                       net_ty = module_.signal(net).type;
        // The net's value as the overlay builds it, a fresh lvalue per use: a frame
        // cell, or for an unpacked net, which the stack may not hold, a signal.
        const std::optional<ir::Signal> next =
          stored ? std::optional(companion_signal(net, "$next", net_ty, /*is_net=*/true)) : std::nullopt;
        const auto cell = [&] { return next ? b.signal(*next, l) : b.local(0, net_ty, l); };
        // A net delay (LRM 28.16, `wire #5 w;`) delays the resolved fold itself,
        // not any one driver's slot -- "the time it takes from any driver on the
        // net changing value to the time when the net value is updated". A force
        // is not a driver but an override of all of them (LRM 10.6.2), and it is
        // an active update event of its own (LRM 4.9.2), so it takes effect at
        // once and the net delay does not touch it. On a net that is also forced
        // the delayed fold therefore goes into a signal of its own, and the net is
        // that signal with the forced bits laid over it (NetDelayShadow): a driver
        // change that is on its way lands under an active force, and a release
        // shows what the drivers have delivered. Stored into the net itself, the
        // delayed fold landed over the force, and the inertial store compared its
        // fold with the forced value, so a release changed nothing.
        const auto nd_it   = net_delay_.find(net_u);
        const bool delayed = nd_it != net_delay_.end();
        const bool forced  = fn != nullptr;
        assert((delayed && forced) == (forced && fn->delay.has_value()) && "a delayed forced net has its shadow");
        ir::Index value = acc; // what the forced bits are laid over
        if (delayed && forced) {
            const NetDelayShadow& sh    = *fn->delay;
            const ir::Place       dst   = b.signal(sh.delayed, l);
            const ir::Index       ticks = scaled_net_delay(nd_it->second, b);
            b.write(b.signal(sh.fold, l), acc, l);
            b.write(dst, acc, l, ir::WriteTime::inertial(ticks));
            value = b.load(b.signal(sh.delayed, l), l);
        } else if (delayed) {
            const ir::Place dst   = b.signal(net, l);
            const ir::Index ticks = scaled_net_delay(nd_it->second, b);
            b.write(dst, acc, l, ir::WriteTime::inertial(ticks));
        }
        if (forced) {
            if (!stored) {
                b.write(cell(), value, l);
            } else if (pi != net_pull_.end()) {
                b.write(cell(), every_element(net_ty, acc, b, l), l);
            } else {
                b.write(cell(), ir::WriteFrom::copy(b.signal(driven->second, l)), l);
            }
            for (const NetForceLeaf& leaf : leaves) {
                copy_forced_bits(
                  leaf,
                  0,
                  leaf.width,
                  [&] { return bits_place(cell(), *fn->type, leaf.lo, leaf.width, b, l); },
                  [&] { return b.signal(leaf.val, l); },
                  b,
                  l);
            }
            // The trace checker reads a packed net's mask and value.
            std::optional<ir::Place> flag, val;
            if (fn->type->isIntegral()) {
                flag = b.signal(leaves.front().forced, l);
                val  = b.signal(leaves.front().val, l);
            }
            const ir::OverrideWrite resolved{ ir::OverrideKind::Resolve, flag, val };
            if (stored) {
                b.write(b.signal(net, l), ir::WriteFrom::copy(cell()), l, {}, resolved);
            } else {
                b.write(b.signal(net, l), b.load(cell(), l), l, {}, resolved);
            }
        } else if (!delayed) {
            // An unpacked array net reaches here only when nothing drives it (a
            // driver's slot is refused for one), and the pull, or the z, of a
            // driverless net lands in every element alike.
            b.write(b.signal(net, l), every_element(net_ty, acc, b, l), l);
        }

        std::vector<ir::WaitEvent> wait_events;
        wait_events.reserve(slots.size() + leaves.size() * 2 + 2);
        for (const ir::Signal s : slots) {
            wait_events.push_back(ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any });
        }
        if (stored) {
            wait_events.push_back(ir::WaitEvent{ .signal = driven->second, .edge = ir::Edge::Any });
        }
        for (const NetForceLeaf& leaf : leaves) {
            wait_events.push_back(ir::WaitEvent{ .signal = leaf.forced, .edge = ir::Edge::Any });
            wait_events.push_back(ir::WaitEvent{ .signal = leaf.val, .edge = ir::Edge::Any });
        }
        if (delayed && forced) {
            // The delayed fold landing changes the net, which is built from it.
            wait_events.push_back(ir::WaitEvent{ .signal = fn->delay->delayed, .edge = ir::Edge::Any });
        }
        // LRM 24.3.2: "the driving and resolution of nets on the other side of
        // a program port connection also occurs in the reactive region set."
        // One program-side driver therefore makes the WHOLE resolver
        // reactive-home, and that is a real semantic choice, not a local one:
        // a net has exactly one resolution region, so the net's DESIGN-side
        // drivers now resolve in Reactive too. A design cascade that runs
        // through this net consequently sorts after the reactive code of the
        // same slot, and its design readers wake in the next Active iteration
        // -- which is precisely the ordering the clause's own example asks for
        // on the program-driven edge, now applied to every edge of the net.
        // The clause does not distinguish which driver changed; it puts the
        // resolution of such a net in the reactive region set, full stop.
        //
        // The alternative would be per-driver resolution regions -- two
        // resolvers folding one net, an Active one and a Reactive one -- which
        // no sentence of the LRM asks for, and which has no defined answer for
        // how the two partial folds combine into the net's single value.
        const bool reactive_home = program_driven_nets_.contains(net_u);
        ir::Ir     body;
        if (!forced) {
            body = b.finish();
        } else {
            // A forceable net's fold lives in a plain function so that `release`
            // can run it too (release_net), from any procedural context a release
            // may appear in, a function included (LRM 13.4.4: a function may hold
            // any statement that does not block, and the fold never blocks). The
            // process just calls it.
            b.ret_void(l);
            const ir::FunctionId fid = net_resolver_fn(net_u);
            // The function is held by the unit that holds the resolver process, and
            // named as that unit names the net, so every instance of the unit names
            // it alike; a `release` in another unit reaches it through that name.
            const ir::Owner owner = scope == ir::Process::no_scope
                                      ? process_owner_
                                      : ir::Owner{ .kind = ir::Owner::Kind::Scope, .index = scope };
            std::string     name  = module_.signal(net).name;
            if (owner.kind == ir::Owner::Kind::Scope) {
                if (const auto pre = scope_prefix_.find(owner.index);
                    pre != scope_prefix_.end() && name.starts_with(pre->second)) {
                    name.erase(0, pre->second.size());
                }
            }
            name += "$resolve";
            record_function(fid, owner, name);
            module_.set_function(
              fid,
              ir::Function{ .name        = std::move(name),
                            .return_type = module_.pool.void_type,
                            .param_types = {},
                            .arg_dirs    = {},
                            .is_task     = false,
                            .ir          = b.finish(),
                            .local_types = next ? std::vector<ir::Ref>{} : std::vector<ir::Ref>{ net_ty } });
            hir::Builder pb(module_, this);
            pb.call(fid, {}, l);
            body = pb.finish();
        }
        add_process(ir::Process{ .activation    = ir::Activation::Always,
                                 .caller_kind   = ir::CallerKind::Continuous,
                                 .wait_events   = std::move(wait_events),
                                 .self_start    = true,
                                 .reactive_home = reactive_home,
                                 .span          = ir::SourceSpan{ l, l },
                                 .ir            = std::move(body),
                                 .scope         = scope });
    }
}

ir::FunctionId Lowerer::net_resolver_fn(uint32_t net) {
    const auto [it, fresh] = net_resolver_fn_.try_emplace(net);
    if (fresh) {
        it->second = module_.reserve_function(module_.pool.void_type);
    }
    return it->second;
}

std::vector<const Expression*> Lowerer::force_held_targets(const Expression& lhs) {
    std::vector<const Expression*> held;
    for_each_target(
      lhs,
      [&](const Expression& place) {
          const ValueSymbol* root = lvalue_root(place);
          if (root != nullptr && force_state_of(*root).has_value()) {
              held.push_back(&place);
          }
      },
      [](const Expression&) {});
    return held;
}

// Give `targets`, singular variables and selects of them, the initial values of their
// variables, each once a `release` has ended a force of it. Such a variable is driven
// continuously, so its declaration has no initializer (LRM 10.3.2) and the initial value is the
// default of its type (Table 6-7). The members of an unpacked structure can have others, and
// no force holds one.
void Lowerer::write_defaults(std::span<const Expression* const> targets, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref i32 = make_int_type(32, false);
    for (const Expression* target : targets) {
        const ValueSymbol& root = *lvalue_root(*target);
        assert(root.getType().isSingular() && "a held variable is singular");
        const ir::Index releases = b.load(b.signal(force_state_of(root)->releases, l), l);
        emit_when(b.binary(hir::Inst::Tag::Ne, releases, iconst(i32, 0, b, l), l), b, l, [&] {
            emit_default_init(lower_lvalue(*target, b, Access::Write), lower_type(*target->type), b, l);
        });
    }
}

// Write a delayed driver's targets, where `arrived` says whether it has delivered: `copy()`
// writes what it has, and `held` take their initial values after a `release` that comes first.
template<typename Copy>
void Lowerer::copy_delivered(ir::Index                          arrived,
                             std::span<const Expression* const> held,
                             hir::Builder&                      b,
                             ir::SourceLoc                      l,
                             Copy                               copy) {
    emit_when(arrived, b, l, copy);
    if (!held.empty()) {
        emit_when(b.unary(hir::Inst::Tag::Lnot, arrived, l), b, l, [&] { write_defaults(held, b, l); });
    }
}

// Delay packed bits (LRM 10.3.3, 28.16): `value`, which `ib` computes on `events`, goes through
// the delayed store into a hidden signal, and an ordinary process writes what has arrived there
// to the target that `bind` binds. The signal holds the value above a bit that is 1 in every
// value that has arrived. That bit differs from the signal's initial value, so the first
// evaluation is always scheduled.
//
// `held` are the targets that a `force` can hold. The copying process writes like any
// continuous driver, so its write is dropped while one of them is held, and it runs again on a
// `release`, which gives the variable the value that has arrived, or its initial value until
// one has. The release also runs `ib`'s process again, which evaluates anew (LRM 10.6.2, note
// docs/lrm/1017.md).
template<typename Bind>
void Lowerer::add_delayed_bits(const std::string&                 name,
                               hir::Builder&                      ib,
                               ir::Index                          value,
                               std::vector<ir::WaitEvent>         events,
                               const Expression&                  delay,
                               ir::SourceLoc                      l,
                               std::span<const Expression* const> held,
                               Bind                               bind) {
    using T                               = hir::Inst::Tag;
    const ir::ValueType            vt     = ib.type_of(value);
    const ir::Ref                  bit    = make_int_type(1, vt.four_state);
    const std::array<ir::Index, 2> parts  = { iconst(bit, 1, ib, l), value };
    const ir::Index                tagged = ib.concat(parts, l);
    const ir::Signal delayed = delay_signal(name, "", make_int_type(vt.width + 1, vt.four_state), l);
    const ir::Index  ticks   = scaled_delay(delay, ib);
    ib.write(ib.signal(delayed, l), tagged, l, ir::WriteTime::inertial(ticks));

    hir::Builder    ob(module_, this);
    const ir::Index top     = iconst(make_int_type(32, false), vt.width, ob, l);
    const ir::Index arrived = ob.load(ob.bit_select(ob.signal(delayed, l), top, l), l);
    const ir::Index has     = ob.binary(T::CaseEq, arrived, iconst(bit, 1, ob, l), l);
    copy_delivered(has, held, ob, l, [&] {
        const AssignTarget target = bind(ob);
        const ir::Index    bits   = ob.load(ob.part_select(ob.signal(delayed, l), vt.width - 1, 0, l), l);
        write_target(target, bits, ob, l);
    });
    // A target a `force` can hold and `held` does not list would keep the forced value at a
    // `release` that comes before the first arrival.
    if (held.empty() && !ob.release_events().empty()) {
        internal_error("internal: a delayed driver writes a variable that a force can hold");
    }
    add_continuous_process(std::move(events), l, ib, /*reactive_home=*/false, &ob);
    add_continuous_process({ ir::WaitEvent{ .signal = delayed, .edge = ir::Edge::Any } }, l, ob);
}

ir::Signal Lowerer::delay_signal(const std::string& name, std::string_view suffix, ir::Ref type, ir::SourceLoc l) {
    ir::SignalInfo info;
    info.name = name + std::string(suffix);
    info.type = type;
    info.dir  = ir::SignalInfo::Direction::Internal;
    return register_hidden_signal(std::move(info));
}

// A delayed continuous assignment (LRM 10.3.3) of `rhs`, of type `type`, through hidden
// signals to the target that `bind` binds. The delay is inertial and of the whole right-hand
// side: only the value that it still has when the delay is up arrives. `held` is as in
// add_delayed_bits; a target outside it is not written before the first value arrives.
template<typename Bind>
void Lowerer::add_delayed_assign(const Expression&                  rhs,
                                 const slang::ast::Type&            type,
                                 const Expression&                  delay,
                                 ir::SourceLoc                      l,
                                 std::span<const Expression* const> held,
                                 Bind                               bind) {
    using T                  = hir::Inst::Tag;
    const std::string name   = prefix_ + "$delay" + std::to_string(next_temp_id());
    const auto        hidden = [&](const char* suffix, ir::Ref ty) { return delay_signal(name, suffix, ty, l); };
    const auto on = [](ir::Signal s) { return ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any }; };

    // A stream of targets takes a stream as it is, which has no type.
    const bool stream_source = type.isVoid();
    if (stream_source && !stream_shape(rhs.as<StreamingConcatenationExpression>()).fixed()) {
        unsupported(E(198),
                    "continuous assignment delay is not supported from a streaming concatenation of "
                    "dynamically sized operands to a streaming concatenation");
    }
    if (stream_source || type.isIntegral()) {
        hir::Builder ib(module_, this);
        ir::Index    value;
        if (stream_source) {
            const auto& nested = rhs.as<StreamingConcatenationExpression>();
            const auto  bits   = static_cast<uint32_t>(stream_shape(nested).bits);
            value = lower_streaming_concat(nested, make_int_type(bits, is_four_state_stream(nested)), ib, l);
        } else {
            value = lower_expr(rhs, ib);
        }
        add_delayed_bits(name, ib, value, continuous_events(rhs), delay, l, held, bind);
        return;
    }

    // Any other value has no deferred record. What goes through the delay is a number that
    // stands for the value scheduled last, and the value is kept beside it, so that values are
    // compared here (LRM 10.3.3 b to d).
    const ir::Ref    ty        = lower_type(type);
    const ir::Ref    i32       = make_int_type(32, false);
    const ir::Signal next      = hidden("$next", ty);       // the value of the last evaluation
    const ir::Signal evals     = hidden("$evals", i32);     // evaluations that gave a value
    const ir::Signal latest    = hidden("$latest", ty);     // the pending value, or the one arrived
    const ir::Signal driven    = hidden("$driven", ty);     // the value the target was given
    const ir::Signal scheduled = hidden("$scheduled", i32); // updates scheduled so far
    const ir::Signal due       = hidden("$due", i32);       // the number of the update that arrived
    const ir::Signal done      = hidden("$done", i32);      // the number of the update written

    hir::Builder sb(module_, this);
    // A right-hand side that gives no value, a concatenation of the wrong size, schedules
    // nothing (LRM 7.6).
    const Fits fits = emit_checked_store(Dest::Existing, sb.signal(next, l), ty, rhs, sb, l);
    emit_where_fits(fits, sb, l, [&] {
        const ir::Index count = sb.load(sb.signal(evals, l), l);
        const ir::Index more  = sb.binary(T::Add, count, iconst(i32, 1, sb, l), l);
        sb.write(sb.signal(evals, l), more, l);
    });
    hir::Builder ob(module_, this);
    const auto   load = [&](ir::Signal s) { return ob.load(ob.signal(s, l), l); };
    const auto   same = [&](ir::Signal x, ir::Signal y) {
        return ob.agg_eq(ob.signal(x, l), ob.signal(y, l), ty, ir::AggEqMode::Case, l);
    };
    const auto write_delivered = [&](hir::Builder& b, ir::Signal from) {
        const AssignTarget target = bind(b);
        write_target_from(target, b.signal(from, l), type, b, l);
    };
    // What has arrived is written before a later value takes its place in `latest`.
    emit_when(ob.binary(T::Ne, load(due), load(done), l), ob, l, [&] {
        ob.write(ob.signal(done, l), load(due), l);
        if (held.empty()) {
            write_delivered(ob, latest);
        }
        emit_agg_copy(ob.signal(driven, l), ob.signal(latest, l), ty, ob, l);
    });
    const ir::Index zero      = iconst(i32, 0, ob, l);
    const ir::Index evaluated = ob.binary(T::Ne, load(evals), zero, l);
    const ir::Index pending   = ob.binary(T::Land, ob.binary(T::Ne, load(scheduled), zero, l), same(next, latest), l);
    emit_when(ob.binary(T::Land, evaluated, ob.unary(T::Lnot, pending, l), l), ob, l, [&] {
        emit_agg_copy(ob.signal(latest, l), ob.signal(next, l), ty, ob, l);
        ob.write(ob.signal(scheduled, l), ob.binary(T::Add, load(scheduled), iconst(i32, 1, ob, l), l), l);
        // A value the target already has deschedules the pending update and schedules
        // nothing: storing the number that has arrived does that.
        const ir::Index back  = ob.binary(T::Land, ob.binary(T::Ne, load(done), zero, l), same(next, driven), l);
        const ir::Index value = ob.select(back, load(done), load(scheduled), l);
        const ir::Index ticks = scaled_delay(delay, ob);
        ob.write(ob.signal(due, l), value, l, ir::WriteTime::inertial(ticks));
    });

    // For a held target, as in add_delayed_bits, a process of its own, which a `release` also
    // runs, copies what has arrived. `latest` may be pending by then, so it copies `driven`.
    std::optional<hir::Builder> cb;
    if (!held.empty()) {
        cb.emplace(module_, this);
        const ir::Index arrived = cb->binary(T::Ne, cb->load(cb->signal(done, l), l), iconst(i32, 0, *cb, l), l);
        copy_delivered(arrived, held, *cb, l, [&] { write_delivered(*cb, driven); });
    }
    // A target a `force` can hold and `held` does not list would lose the value at `release`.
    if (!cb && !ob.release_events().empty()) {
        internal_error("internal: a delayed driver writes a variable that a force can hold");
    }
    add_continuous_process(continuous_events(rhs), l, sb, /*reactive_home=*/false, cb ? &*cb : &ob);
    add_continuous_process({ on(evals), on(due) }, l, ob);
    if (cb) {
        add_continuous_process({ on(done) }, l, *cb);
    }
}

// A delayed driver (LRM 10.3.3, 28.16) of a target that no net resolver takes. The delayed
// store writes a whole packed signal that no `force` can hold: it commits from the timing
// wheel, where nothing tests the force state. Any other target takes the value from a hidden
// signal that the delayed store can write.
void Lowerer::add_delayed_driver(const DelayedTarget& target,
                                 DelayedSource        source,
                                 const Expression&    delay,
                                 ir::SourceLoc        l) {
    const std::vector<const Expression*> held =
      target.lvalue != nullptr ? force_held_targets(*target.lvalue) : std::vector<const Expression*>{};
    DrivenValue* const driven = std::get_if<DrivenValue>(&source);
    if (target.whole && held.empty()) {
        std::optional<hir::Builder> own;
        hir::Builder&               b     = driven != nullptr ? driven->builder : own.emplace(module_, this);
        const AssignTarget          place = target.bind(b);
        const Expression* const*    rhs   = std::get_if<const Expression*>(&source);
        const ir::Index             value = rhs != nullptr ? lower_expr(**rhs, b) : driven->value;
        const ir::Index             ticks = scaled_delay(delay, b);
        b.write(std::get<ir::Place>(place.storage), value, target.at, ir::WriteTime::inertial(ticks));
        add_continuous_process(rhs != nullptr ? continuous_events(**rhs) : std::move(driven->events), l, b);
        return;
    }
    if (driven != nullptr) {
        const std::string name = prefix_ + "$delay" + std::to_string(next_temp_id());
        add_delayed_bits(name, driven->builder, driven->value, std::move(driven->events), delay, l, held, target.bind);
        return;
    }
    add_delayed_assign(*std::get<const Expression*>(source), *target.type, delay, l, held, target.bind);
}

void Lowerer::lower_continuous_assign(const ContinuousAssignSymbol& sym) {
    const uint16_t    strength = pack_strength(sym.getDriveStrength());
    const Expression& e        = sym.getAssignment();
    if (e.bad()) {
        unresolved_reference();
    }
    if (e.kind != ExpressionKind::Assignment) {
        internal_error("internal: a continuous assignment whose expression is not an assignment");
    }
    const AssignmentExpression& a    = e.as<AssignmentExpression>();
    const Expression&           left = a.left();

    // `assign #d lhs = rhs;` carries an inertial net delay (LRM 10.3.3). One delay
    // value, `#d` or `#(d)`, applies to every transition (LRM 28.16: "When one delay
    // value is given, then this value shall be used for all propagation delays"); two
    // or three select a per-transition delay Clotho has no representation for.
    const TimingControl* delay_tc = sym.getDelay();
    const Expression*    delay    = delay_tc != nullptr ? single_delay_expr(*delay_tc) : nullptr;
    if (delay_tc != nullptr && delay == nullptr) {
        // TODO: continuous-assign rise/fall/turn-off (vector-net transition)
        // delays, LRM 10.3.3 / 28.16.
        unsupported(E(194),
                    "continuous assignment rise/fall/turn-off delays (assign #(a,b,c)) are "
                    "not supported");
    }

    if (cur_pass_ == Pass::Classify) {
        record_net_driver(left);
        if (strength_may_be_weak(strength)) {
            note_weak_driver(left);
        }
        return;
    }

    hir::Builder        b(module_, this);
    const ir::SourceLoc l = to_source_loc(sym.location);
    if (const std::optional<ir::Signal> net = driver_net_of(left)) {
        // Multiply-driven net: this driver stages its value into its own
        // slot; the resolver folds every driver's slot (emit_wire_resolvers).
        // An `assign #d` here is a PER-DRIVER inertial delay (LRM 10.3.3) — it
        // delays this driver's contribution, and the resolver re-runs when the
        // slot lands — so it rides the slot store, never the resolved net.
        // Inside a program the slot store is reactive-home like every other
        // continuous construct (LRM 24.3.1), and alloc_driver_slot records the
        // net through `in_program_` so emit_wire_resolvers folds it from a
        // reactive-home resolver as well (LRM 24.3.2). What that costs the
        // net's design-side drivers is stated at that fold.
        emit_resolved_driver(*net, a, left, b, l, strength, delay);
        return;
    }
    // A concatenation lvalue has no single root, so resolved_net_of misses
    // it; reject it loudly if an operand drives a resolved net rather than
    // silently storing past the resolver.
    reject_concat_resolved_driver(left);

    if (delay != nullptr) {
        const bool whole =
          (left.kind == ExpressionKind::NamedValue || left.kind == ExpressionKind::HierarchicalValue) &&
          left.type->isIntegral() && !left.type->isUnpackedArray() && !is_aggregate(*left.type);
        const bool stream = left.kind == ExpressionKind::Streaming;
        add_delayed_driver({ .lvalue = &left,
                             .type   = stream ? a.right().type.get() : left.type.get(),
                             .whole  = whole,
                             .bind   = [&](hir::Builder& tb) { return bind_target(left, tb); },
                             .at     = l },
                           &a.right(),
                           *delay,
                           l);
        return;
    }

    lower_assign(a, b);

    // A continuous assign is a process sensitive to the source elements of
    // its expression (LRM 4.9.1): every signal the RHS reads, plus any read
    // in an LHS selector (`assign mem[i] = x` is sensitive to i).
    add_continuous_process(continuous_events(e), l, b);
}

// The wait events of a continuous assignment: every signal its expression
// reads, as an any-change wait (LRM 4.9.1). Unlike inferred (@*)
// sensitivity, a written signal is NOT subtracted: a net that is both
// driven and read is real combinational feedback (`assign y = a & y`) and
// must stay sensitive. An empty list (constant RHS) yields a run-once
// process, which is the required time-zero evaluation.
//
// A continuous assign is sensitive only to the operands of its RHS
// expression (10.3.2), so a called function's argument expressions are
// sensitive but signals the function reads internally are not — the
// function-body contribution is an always_comb-only rule (9.2.2.2.2).
// ImplicitEvent mode enforces that. Verified vs iverilog: with
// `assign y = f(x)` where f reads module signal g, changing g alone does
// not re-evaluate y.
std::vector<ir::WaitEvent> Lowerer::continuous_events(const Expression& e) {
    std::vector<ir::WaitEvent> events;
    const auto                 declare_static = [this](const ValueSymbol& v) { return signal_of(v); };
    SensitivityCollector c(sigmap_, SensitivityMode::ImplicitEvent, declare_static);
    e.visit(c);
    if (c.mode_read != nullptr) {
        refuse_mode_read(*c.mode_read);
    }
    for (const ir::Signal s : c.reads) {
        events.push_back(ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any });
    }
    return events;
}

// Create the always-active, self-starting process every continuous
// construct (continuous assign, net declaration assignment, port-connection
// copy) lowers to: it evaluates once at time zero so it settles from
// declaration-initialized values, then re-evaluates whenever a wait event
// fires (LRM 4.9.1, 23.3.3).
//
// Inside a `program` the same construct belongs to the reactive region set
// instead (LRM 24.3.1: "The continuous assignment assign tclk = clk; would
// also be scheduled in the Reactive region"), which is what `in_program_`
// contributes here. The parameter is for the caller that knows the answer
// without that flag: a program's PORT copy is emitted by wire_ports while the
// PARENT instance's members lower, so `in_program_` there is the parent's
// answer -- false, since a program can only be instantiated in a design scope
// -- rather than the program's.
//
// The process also waits for the releases of the variables that the construct stores into
// (LRM 10.6.2), which `stores` does when it is not `b` itself, as for a delayed driver.
void Lowerer::add_continuous_process(std::vector<ir::WaitEvent> wait_events,
                                     ir::SourceLoc              l,
                                     hir::Builder&              b,
                                     bool                       reactive_home,
                                     const hir::Builder*        stores) {
    for (const ir::Signal releases : (stores != nullptr ? *stores : b).release_events()) {
        wait_events.push_back(ir::WaitEvent{ .signal = releases, .edge = ir::Edge::Any });
    }
    // A program's driver of a forced unpacked net makes its resolver run in the
    // Reactive region too (LRM 24.3.2), as alloc_slot_in does for a driver slot.
    if (reactive_home || in_program_) {
        for (const ir::Signal net : b.redirected_nets()) {
            program_driven_nets_.insert(static_cast<uint32_t>(net));
        }
    }
    add_process(ir::Process{ .activation    = ir::Activation::Always,
                             .caller_kind   = ir::CallerKind::Continuous,
                             .wait_events   = std::move(wait_events),
                             .self_start    = true,
                             .reactive_home = reactive_home || in_program_,
                             .span          = ir::SourceSpan{ l, l },
                             .ir            = b.finish(),
                             .scope         = cur_scope_id() });
}

// The whole-scalar force/release target an lvalue names (variable or net), or
// null for a shape Phase 1 does not handle (a select, a concat, an aggregate, a
// string). Integral and real/shortreal scalars are handled — the force
// machinery is type-generic (the value store is a plain lower_expr + write; the
// force_site state is always integral). A real net is illegal (slang rejects),
// so a real target is always a variable. Sets `*is_net` when non-null.
const ValueSymbol* Lowerer::force_target(const Expression& lhs, bool* is_net) {
    if (lhs.kind != ExpressionKind::NamedValue && lhs.kind != ExpressionKind::HierarchicalValue) {
        return nullptr;
    }
    const slang::ast::Type& t = lhs.type->getCanonicalType();
    if (!t.isIntegral() && !t.isFloating()) {
        return nullptr; // string / aggregate / unpacked / event / class
    }
    const ValueSymbol& sym = lhs.as<ValueExpressionBase>().symbol;
    if (is_net != nullptr) {
        *is_net = canonical_value_symbol(sym).kind == SymbolKind::Net;
    }
    return &sym;
}

// The whole-scalar VARIABLE an lvalue names (integral or real), or null for a
// net / any other shape. Used by the `assign` layer (variables only) and the gate.
const ValueSymbol* Lowerer::force_target_var(const Expression& lhs) {
    bool               is_net = false;
    const ValueSymbol* sym    = force_target(lhs, &is_net);
    return (sym != nullptr && !is_net) ? sym : nullptr;
}

std::optional<ir::ForceState> Lowerer::force_state_of(const ValueSymbol& sym) {
    const auto sit = sigmap_.find(&canonical_value_symbol(sym));
    if (sit == sigmap_.end() || !module_.signal(sit->second).force.holdable()) {
        return std::nullopt;
    }
    return module_.signal(sit->second).force;
}

// Classify-pass scan: register a net `force` site for every `force` of a net in a
// procedural block, so the net's resolver overlays it in Emit. Run in Classify,
// once Collect has registered every signal of the top, so a target named by
// hierarchy resolves whatever the order of the instances and the block (see
// lower_members).
void Lowerer::scan_force_targets(const Statement& body) {
    struct Scan : ASTVisitor<Scan, VisitFlags::AllGood> {
        Lowerer* self;
        void     handle(const ProceduralAssignStatement& s) {
            if (s.assignment.kind == ExpressionKind::Assignment) {
                self->register_pca_site(s);
            }
            visitDefault(s);
        }
    };
    Scan v;
    v.self = this;
    body.visit(v);
}

// Find every variable a `force` or procedural `assign` in a procedural block of
// the design targets, before anything lowers: a member of an instance body by its
// position in the body, so join_pca_targets can give every instance of the type
// its state, and a package / `$unit` / class-static variable by symbol, which
// alloc_unscoped_pca_states gives its one state. A net, and a shape the lowering
// refuses, needs none. Only procedural blocks make a target (docs/TODO.md, "`force`
// inside a task or function"), but a subroutine can also `assign` one of theirs.
void Lowerer::scan_pca_targets(const RootSymbol& root, PcaTargets& out) {
    struct Scan : ASTVisitor<Scan, VisitFlags::AllGood> {
        PcaTargets* out            = nullptr;
        bool        in_block       = false;
        bool        subroutines    = false; // look for the `assign`s of subroutines
        bool        uninstantiated = false;
        // Every instance body the first walk reaches, by definition: where a `ref` port can be.
        ankerl::unordered_dense::map<const slang::ast::DefinitionSymbol*,
                                     std::vector<const slang::ast::InstanceBodySymbol*>>
          bodies;

        void handle(const InstanceSymbol& inst) {
            if (!subroutines && !uninstantiated) {
                bodies[&inst.body.getDefinition()].push_back(&inst.body);
                note_ref_ports(inst);
            }
            visitDefault(inst);
        }
        void handle(const slang::ast::GenerateBlockSymbol& block) {
            const Restore<bool> outer(uninstantiated, uninstantiated || block.isUninstantiated);
            visitDefault(block);
        }
        // The variable each `ref` port of `inst` is (LRM 23.3.3.2). A connection that cannot
        // be the port's storage is refused where the port is bound (build_inout_aliases).
        void note_ref_ports(const InstanceSymbol& inst) {
            for (const PortConnection* pc : inst.getPortConnections()) {
                if (pc->port.kind != SymbolKind::Port) {
                    continue;
                }
                const auto&       port  = pc->port.as<PortSymbol>();
                const Expression* expr  = pc->getExpression();
                const auto*       inner = port.direction == slang::ast::ArgumentDirection::Ref && port.internalSymbol
                                            ? port.internalSymbol->as_if<ValueSymbol>()
                                            : nullptr;
                if (inner == nullptr || expr == nullptr) {
                    continue;
                }
                const Expression& conn = unwrap_lvalue_elem(*expr);
                if (port_share(port, conn) == PortShare::Ok) {
                    out->shared_storage.emplace(inner, &canonical_value_symbol(conn.as<ValueExpressionBase>().symbol));
                }
            }
        }
        // A `ref` port that is a target makes the variable it is connected to one, in every
        // instance of its type.
        void follow_ref_ports() {
            if (out->shared_storage.empty()) {
                return; // no `ref` ports: every member is its own storage
            }
            for (size_t k = 0; k < out->members.size(); ++k) {
                const PcaTargets::Member m    = out->members[k];
                const auto               same = bodies.find(&m.body->getDefinition());
                if (same == bodies.end()) {
                    continue; // a body the first walk did not reach
                }
                for (const slang::ast::InstanceBodySymbol* body : same->second) {
                    if (!body->hasSameType(*m.body)) {
                        continue;
                    }
                    const auto* twin = symbol_at_path(*body, m.path);
                    const auto* vs   = twin != nullptr ? twin->as_if<ValueSymbol>() : nullptr;
                    assert(vs != nullptr && "every instance of a type has its members");
                    const ValueSymbol& c       = canonical_value_symbol(*vs);
                    const ValueSymbol& storage = out->storage_of(c);
                    if (&storage != &c && storage.kind != SymbolKind::Net) {
                        note_pca_target(*out, storage, m.assign, /*create=*/true);
                    }
                }
            }
        }
        void handle(const SubroutineSymbol& subroutine) {
            if (subroutines) {
                visitDefault(subroutine);
            }
        }
        void handle(const ProceduralBlockSymbol& blk) {
            in_block = true;
            visitDefault(blk);
            in_block = false;
        }
        void handle(const ProceduralAssignStatement& s) {
            if ((in_block || (subroutines && !s.isForce)) && s.assignment.kind == ExpressionKind::Assignment) {
                for (const OverrideTarget& t : override_targets(s.assignment.as<AssignmentExpression>().left())) {
                    note(*t.expr, !s.isForce);
                }
            }
            visitDefault(s);
        }
        void note(const Expression& lhs, bool assign) {
            if (lhs.kind != ExpressionKind::NamedValue && lhs.kind != ExpressionKind::HierarchicalValue) {
                return;
            }
            const slang::ast::Type& t = lhs.type->getCanonicalType();
            const ValueSymbol&      v = canonical_value_symbol(lhs.as<ValueExpressionBase>().symbol);
            if ((!t.isIntegral() && !t.isFloating()) || v.kind == SymbolKind::Net) {
                return;
            }
            // The target, and the variable whose storage it names (LRM 23.3.3.2), which the
            // state goes with.
            note_pca_target(*out, v, assign, in_block);
            const ValueSymbol& storage = out->storage_of(v);
            if (&storage != &v && storage.kind != SymbolKind::Net) {
                note_pca_target(*out, storage, assign, in_block);
            }
        }
    };
    Scan v;
    v.out = &out;
    root.visit(v);
    if (out.members.empty() && out.unscoped.empty()) {
        return;
    }
    // Followed twice: before, so a subroutine's `assign` of the variable behind a `ref` port
    // finds it listed, and after, so that of a port reaches its variable.
    v.follow_ref_ports();
    v.subroutines = true;
    root.visit(v);
    std::vector<const ClassType*> classes;
    for (const PackageSymbol* package : root.getCompilation().getPackages()) {
        package->visit(v);
        collect_class_types(*package, classes);
    }
    for (const CompilationUnitSymbol* unit : root.compilationUnits) {
        collect_class_types(*unit, classes);
    }
    for (const InstanceSymbol* top : root.topInstances) {
        collect_class_types(top->body, classes);
    }
    for (const ClassType* c : classes) {
        c->visit(v);
    }
    v.follow_ref_ports();
}

namespace {

// Give `state` the signals it lacks, all of them if it has none; `assign` for the target of a
// procedural `assign`. `signal(suffix)` makes each.
template<typename NewSignal>
void fill_force_state(ir::ForceState& state, bool assign, NewSignal signal) {
    if (!state.holdable()) {
        state.force_site = signal("$force_site");
        state.releases   = signal("$releases");
    }
    if (assign && state.assign_site == ir::kNoSignal) {
        state.assign_site = signal("$assign_site");
    }
}

} // namespace

void Lowerer::note_pca_target(PcaTargets& pca, const ValueSymbol& v, bool assign, bool create) {
    const Scope* owner = v.getParentScope();
    while (owner != nullptr && owner->asSymbol().kind != SymbolKind::InstanceBody) {
        owner = owner->asSymbol().getParentScope();
    }
    if (owner == nullptr) {
        for (auto& [sym, a] : pca.unscoped) {
            if (sym == &v) {
                a = a || assign;
                return;
            }
        }
        if (create) {
            pca.unscoped.emplace_back(&v, assign);
        }
        return;
    }
    const auto&                 body = owner->asSymbol().as<slang::ast::InstanceBodySymbol>();
    const std::vector<uint32_t> path = member_ordinal_path(v, body);
    for (PcaTargets::Member& m : pca.members) {
        if (m.path == path && m.body->hasSameType(body)) {
            m.assign = m.assign || assign;
            return;
        }
    }
    if (create) {
        pca.members.push_back({ .body = &body, .path = path, .assign = assign });
    }
}

const ValueSymbol& PcaTargets::storage_of(const ValueSymbol& v) const {
    const ValueSymbol* at = &v;
    // A chain visits each port once.
    for (size_t step = 0; step <= shared_storage.size(); ++step) {
        const auto next = shared_storage.find(at);
        if (next == shared_storage.end()) {
            return *at;
        }
        at = next->second;
    }
    assert(false && "ref ports connected in a cycle");
    std::abort();
}

// The state of each package, `$unit` and class-static target (PcaTargets::
// unscoped), owned by the variable's own unit as the variable is, so every top
// reaches it the way it reaches the variable. Run by the globals Lowerer once the
// package variables are registered and before any of their writers lowers.
void Lowerer::alloc_unscoped_pca_states() {
    for (const auto& [sym, assign] : pca_->unscoped) {
        const ir::Signal v     = signal_of(*sym);
        ir::ForceState   fs    = module_.signal(v).force;
        const auto       state = [&](const char* tag) {
            ir::SignalInfo info;
            info.name = module_.signal(v).name + tag;
            info.type = make_int_type(32, false);
            const ir::Signal s = module_.add_signal(std::move(info));
            own_signal(s, owner_in(sym->getParentScope()));
            return s;
        };
        fill_force_state(fs, assign, state);
        module_.set_force_state(v, fs);
    }
}

// A hidden 2-state i32 state signal (`force_site` / `assign_site`) of a member
// of an instance, in that instance (`node`) and named after the member, so every
// instance of a type names and places its state alike.
ir::Signal Lowerer::new_pca_state(const char* tag, ir::Signal target, ir::InstanceScope* node) {
    ir::SignalInfo info;
    info.name = module_.signal(target).name + tag;
    info.type = make_int_type(32, false);
    return register_hidden_signal_in(*node, std::move(info));
}

// Route each net target of one force statement to the net registration path. A variable target
// was found before anything lowered (scan_pca_targets).
void Lowerer::register_pca_site(const ProceduralAssignStatement& s) {
    if (!s.isForce) {
        return; // `assign` on a net is illegal
    }
    for (const OverrideTarget& t : override_targets(s.assignment.as<AssignmentExpression>().left())) {
        const ValueSymbol* root = lvalue_root(*t.expr);
        if (root != nullptr && canonical_value_symbol(*root).kind == SymbolKind::Net) {
            register_net_force_site(*t.expr, *root); // whole or const select
        }
    }
}

// Register one net target of a `force` statement: the bits its select refers to, and that the
// net resolves through a resolver (emit_wire_resolvers), which lays the forced bits over
// it. A dynamic / non-constant select is left unregistered and guarded at lowering.
void Lowerer::register_net_force_site(const Expression& lhs, const ValueSymbol& root) {
    const auto sit = sigmap_.find(&canonical_value_symbol(root));
    if (sit == sigmap_.end()) {
        return; // a target in another top: lower_proc_assign refuses it (kUnregisteredForce)
    }
    if (!lhs.type->getCanonicalType().isIntegral()) {
        // A whole unpacked array or struct net: its layout width is one element's, so
        // a site over it would force element 0 only. Left unregistered, lower_proc_assign
        // refuses it.
        // TODO: force / release of an unpacked-aggregate net.
        return;
    }
    const auto net_u = static_cast<uint32_t>(sit->second);

    const NetBits bits = net_bits(lhs, root);
    // The members of an unpacked union share their storage in no bit order (bits_place).
    if (bits.kind == NetBits::Kind::RunTime || bits.through_union) {
        return; // guarded loud at lowering
    }
    if (bits.kind == NetBits::Kind::None) {
        target_force_site_[&lhs] = std::nullopt;
        return;
    }
    ForcedNet& forced        = forced_nets_[net_u];
    forced.type              = &root.getType();
    const auto idx           = static_cast<uint32_t>(forced.sites.size());
    target_force_site_[&lhs] = std::pair{ net_u, idx };
    NetForceSite site{ .bits = bits, .leaf = force_leaf(forced, sit->second, bits.lo) };
    site.rhs = companion_signal(sit->second,
                                "$force_rhs" + std::to_string(idx),
                                make_int_type(static_cast<uint32_t>(bits.width), /*four_state=*/true));
    forced.sites.push_back(site);
    if (net_delay_.contains(net_u)) {
        if (!forced.delay) {
            const std::string net_name = module_.signal(sit->second).name;
            const ir::Ref     net_ty   = module_.signal(sit->second).type;
            const auto        hidden   = [&](const char* suffix) {
                ir::SignalInfo info;
                info.name = net_name + suffix;
                info.type = net_ty;
                info.dir  = ir::SignalInfo::Direction::Internal;
                return register_hidden_signal(std::move(info));
            };
            forced.delay = NetDelayShadow{ .delayed = hidden("$delayed"), .fold = hidden("$fold") };
        }
    }
    if (!root.getType().getCanonicalType().isIntegral()) {
        // An unpacked net is not folded from driver slots: its drivers write a
        // signal of their own, which the resolver lays the forces over.
        module_.net_driver_storage.try_emplace(
          net_u, companion_signal(sit->second, "$driven", module_.signal(sit->second).type, /*is_net=*/true));
    } else if (resolved_nets_.insert(net_u).second) {
        // Collect has not met every port yet, so for a net an inout port reaches
        // this is the kind folded so far; finalize_sim_nets sets the final one.
        net_resolve_op_[net_u] = net_resolve_tag(simulated_kind(canonical_value_symbol(root).as<NetSymbol>(), sit->second));
    }
    if (in_program_) {
        // A `force` from program code drives this net as surely as a
        // continuous assignment does -- the resolver overlays the forced bits on
        // the fold (LRM 10.6.2) -- and their mask and value are written by
        // the program's Reactive thread. Without this the resolver would
        // re-fold them in the next Active, a region later than LRM 24.3.2
        // allows, which is the same defect the driver slots would have.
        // A `force` is the only procedural continuous assignment that can
        // reach a net: `assign` on a net is illegal and slang rejects it
        // (register_pca_site), so no other PCA path needs this.
        program_driven_nets_.insert(net_u);
    }
}

// Give every instance of this top whose type has a forced or assigned member
// (PcaTargets::members, found design-wide by scan_pca_targets) that member's
// state, whether this instance is the one forced or not: the instances of a type
// share their code, so each gates alike and reads its own state (an unforced
// instance's stays 0), and a write through a virtual interface handle finds the
// state of whichever instance it names at the representative's def-local position
// (LRM 25.9). Every top does the same for its own instances, so the type's
// instances under every top carry the state.
//
// Runs once Collect has registered every instance of every top and before Classify
// or Emit appends to any. Members are taken in scan order for every instance, so
// every instance of a type appends its state signals in the same order.
void Lowerer::join_pca_targets() {
    for (const PcaTargets::Member& m : pca_->members) {
        for (const auto& [spec, bodies] : spec_bodies_) {
            for (const slang::ast::InstanceBodySymbol* body : bodies) {
                if (!body->hasSameType(*m.body)) {
                    continue;
                }
                const auto* twin = symbol_at_path(*body, m.path);
                const auto* vs   = twin != nullptr ? twin->as_if<ValueSymbol>() : nullptr;
                if (vs == nullptr) {
                    internal_error("internal: an instance of a forced member's type lacks the member");
                }
                // The storage the member names, which a port can alias to its
                // connection (an inout, or an input or output the parent binds,
                // bind_value_port); the state goes with the storage, into the
                // instance that owns it. That of a `ref` port is a member itself
                // (scan_pca_targets).
                const ValueSymbol& c = canonical_value_symbol(*vs);
                if (c.kind == SymbolKind::Net || pca_->shared_storage.contains(&c)) {
                    continue;
                }
                const ir::Signal tsig  = signal_of(c);
                const auto       owner = signal_scope_.find(static_cast<uint32_t>(tsig));
                uint32_t         scope_id = 0;
                if (owner != signal_scope_.end()) {
                    scope_id = owner->second;
                } else {
                    const Scope* home = c.getParentScope();
                    while (home != nullptr && home->asSymbol().kind != SymbolKind::InstanceBody) {
                        home = home->asSymbol().getParentScope();
                    }
                    const auto scope = home != nullptr ? owners_->scopes.find(home) : owners_->scopes.end();
                    if (scope == owners_->scopes.end()) {
                        internal_error("internal: a forced member's instance was not collected");
                    }
                    scope_id = scope->second.index;
                }
                ir::InstanceScope* node = scope_node(scope_id);
                ir::ForceState     fs   = module_.signal(tsig).force;
                fill_force_state(fs, m.assign, [&](const char* tag) { return new_pca_state(tag, tsig, node); });
                module_.set_force_state(tsig, fs);
            }
        }
    }
}

// Constant of the force_site signal's type (2-state i32).
ir::Index Lowerer::site_const(uint32_t id, hir::Builder& b, ir::SourceLoc l) {
    return b.constant(module_.pool.put_int(make_int_type(32, false), id), l);
}

uint32_t Lowerer::force_leaf(ForcedNet& forced, ir::Signal net, uint64_t bit) {
    // Walk to the packed value that holds `bit`, as bits_place does.
    const slang::ast::Type* type = forced.type;
    uint64_t                lo   = 0;
    for (;;) {
        const slang::ast::Type& t = type->getCanonicalType();
        if (const auto* arr = t.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
            const uint64_t w = flat_width(arr->elementType);
            lo += (bit - lo) / w * w;
            type = &arr->elementType;
        } else if (t.isUnpackedStruct()) {
            for (const FieldSymbol& f : t.as<Scope>().membersOfType<FieldSymbol>()) {
                const uint64_t w = flat_width(f.getType());
                type             = &f.getType();
                if (bit < lo + w) {
                    break;
                }
                lo += w;
            }
        } else {
            break;
        }
    }
    for (uint32_t i = 0; i < forced.leaves.size(); ++i) {
        if (forced.leaves[i].lo == lo) {
            return i;
        }
    }

    NetForceLeaf  leaf{ .lo = lo, .width = static_cast<uint32_t>(flat_width(*type)) };
    const ir::Ref i32 = make_int_type(32, false);
    ir::Type      owners;
    owners.kind      = ir::Type::Kind::UnpackedArray;
    owners.element   = i32;
    owners.left      = static_cast<int32_t>(leaf.width - 1);
    owners.right     = 0;
    leaf.owner_type  = module_.pool.put(ir::Item{ owners });
    const auto state = [&](const char* tag, ir::Ref ty) { return companion_signal(net, tag + std::to_string(lo), ty); };
    leaf.val         = state("$force_val", make_int_type(leaf.width, /*four_state=*/true));
    leaf.forced      = state("$force_mask", make_int_type(std::max(leaf.width, 32U), false));
    leaf.owner       = state("$force_owner", leaf.owner_type);
    leaf.bit         = state("$force_bit", i32);
    leaf.found       = state("$force_found", i32);
    forced.leaves.push_back(leaf);
    return static_cast<uint32_t>(forced.leaves.size() - 1);
}

ir::Index Lowerer::value_bits(ir::Index     value,
                              uint32_t      value_width,
                              uint32_t      from,
                              uint32_t      width,
                              hir::Builder& b,
                              ir::SourceLoc l) {
    if (from != 0) {
        value = b.binary(hir::Inst::Tag::Srl, value, iconst(make_int_type(32, false), from, b, l), l);
    }
    return width == value_width ? value : b.convert(value, make_int_type(width, true), false, l);
}

ir::Index Lowerer::landing_bits(ir::Index      value,
                                uint32_t       select_width,
                                const NetBits& bits,
                                hir::Builder&  b,
                                ir::SourceLoc  l) {
    value = b.convert(value, make_int_type(select_width, true), false, l);
    return value_bits(value, select_width, bits.skip, static_cast<uint32_t>(bits.width), b, l);
}

ir::Index Lowerer::forced_mask(const NetForceLeaf& leaf,
                               uint32_t            first,
                               uint32_t            count,
                               bool                inside,
                               hir::Builder&       b,
                               ir::SourceLoc       l) {
    const uint32_t w   = std::max(leaf.width, 32U);
    const auto     run = [](uint32_t n, bool one) {
        slang::SVInt v(n, 0, /*isSigned=*/false);
        if (one) {
            v.setAllOnes();
        }
        return v;
    };
    std::vector<slang::SVInt> parts; // MSB first
    if (first + count < w) {
        parts.push_back(run(w - first - count, !inside));
    }
    parts.push_back(run(count, inside));
    if (first > 0) {
        parts.push_back(run(first, !inside));
    }
    const slang::SVInt v = parts.size() == 1 ? parts.front() : slang::SVInt::concat(parts);
    return b.constant(svint_to_ref(v, make_int_type(w, false)), l);
}

template<typename Body>
void Lowerer::for_each_bit(const NetForceLeaf& leaf,
                           uint32_t            first,
                           uint32_t            count,
                           Body                body,
                           hir::Builder&       b,
                           ir::SourceLoc       l) {
    const ir::Ref i32 = make_int_type(32, false);
    const auto    bit = [&] { return b.signal(leaf.bit, l); };
    b.write(bit(), iconst(i32, first, b, l), l);

    b.open_region();
    const ir::Index      pred   = b.binary(hir::Inst::Tag::ULt, b.load(bit(), l), iconst(i32, first + count, b, l), l);
    const ir::ExtraSlice cond_r = b.close_region();

    b.open_region();
    body(b.load(bit(), l));
    const ir::ExtraSlice body_r = b.close_region();

    b.open_region();
    b.write(bit(), b.binary(hir::Inst::Tag::Add, b.load(bit(), l), iconst(i32, 1, b, l), l), l);
    const ir::ExtraSlice step_r = b.close_region();

    b.loop(cond_r, pred, body_r, step_r, /*bottom_test=*/false, l);
}

// All the bits go in one store when all of them are forced.
template<typename Dst, typename Src>
void Lowerer::copy_forced_bits(const NetForceLeaf& leaf,
                               uint32_t            first,
                               uint32_t            count,
                               Dst                 dst,
                               Src                 src,
                               hir::Builder&       b,
                               ir::SourceLoc       l) {
    const auto part = [&](ir::Place p) {
        return count == leaf.width ? p : b.part_select(p, first + count - 1, first, l);
    };
    const ir::Index mask = b.binary(hir::Inst::Tag::Band,
                                    b.load(b.signal(leaf.forced, l), l),
                                    forced_mask(leaf, first, count, /*inside=*/true, b, l),
                                    l);
    const ir::Index all =
      b.binary(hir::Inst::Tag::CaseEq, mask, forced_mask(leaf, first, count, /*inside=*/true, b, l), l);

    b.open_region();
    b.write(part(dst()), b.load(part(src()), l), l);
    const ir::ExtraSlice whole_r = b.close_region();

    b.open_region();
    if (count > 1) {
        const auto one_bit = [&](ir::Index i) {
            const ir::Index forced = b.load(b.bit_select(b.signal(leaf.forced, l), i, l), l);
            b.open_region();
            b.write(b.bit_select(dst(), i, l), b.load(b.bit_select(src(), i, l), l), l);
            const ir::ExtraSlice copy_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice skip_r = b.close_region();
            b.cond(forced, copy_r, skip_r, l);
        };
        // With no bit forced, after a release for one, the loop is skipped.
        const ir::Index none = forced_mask(leaf, 0, leaf.width, /*inside=*/false, b, l);
        b.open_region();
        for_each_bit(leaf, first, count, one_bit, b, l);
        const ir::ExtraSlice loop_r = b.close_region();
        b.open_region();
        const ir::ExtraSlice skip_r = b.close_region();
        b.cond(b.binary(hir::Inst::Tag::Ne, mask, none, l), loop_r, skip_r, l);
    }
    const ir::ExtraSlice part_r = b.close_region();
    b.cond(all, whole_r, part_r, l);
}

namespace {
// What a force the Classify scan did not register is refused with. The scan sees every
// `force` in an initial / always / final block of the top, whatever the order of the
// instances it names. It cannot meet a target in another top (each top lowers with its own
// signals, docs/TODO.md "Cross-top hierarchical reference"), and it does not read a task or
// function body: a net site is registered per force statement, so a net force inside a
// subroutine is never registered, and a variable is forceable only if some block forces it.
// TODO: a force inside a task or function (LRM 10.6.2) -- needs the scan to read the bodies
// of the subroutines a procedural block can reach, the package and class ones included.
constexpr const char* kUnregisteredForce =
  "force that this top's procedural-block scan did not register is not supported (a cross-top "
  "hierarchical reference; inside a task or function, a force of a net or of a variable that no "
  "procedural block forces)";

// A bit-select or part-select of a packed value, as opposed to an element of an
// unpacked array or a member.
bool selects_packed_bits(const Expression& e) {
    switch (e.kind) {
        case ExpressionKind::ElementSelect:
            return e.as<ElementSelectExpression>().value().type->isIntegral();
        case ExpressionKind::RangeSelect:
            return e.as<RangeSelectExpression>().value().type->isIntegral();
        default:
            return false;
    }
}
} // namespace

// The targets of a force, release, assign or deassign of `lhs`: `lhs` itself, or the operands
// of a concatenation or streaming concatenation of targets, nested ones included, from the
// least significant (LRM 10.6.1, 10.6.2, 11.4.14.3).
std::vector<Lowerer::OverrideTarget> Lowerer::override_targets(const Expression& lhs) {
    std::vector<OverrideTarget> targets;
    for_each_target(
      lhs, [&](const Expression& place) { targets.push_back({ .expr = &place }); }, [](const Expression&) {});
    if (lhs.kind == ExpressionKind::Concatenation || lhs.kind == ExpressionKind::Streaming) {
        std::ranges::reverse(targets);
        uint32_t at = 0;
        for (OverrideTarget& t : targets) {
            t.at = at;
            at += t.expr->type->getBitWidth();
        }
    }
    return targets;
}

// One target of a `force`, or nothing for a select that has no bit of its net (LRM 11.5.1).
std::optional<Lowerer::Override> Lowerer::bind_force(const OverrideTarget& target) {
    const Expression&  lhs    = *target.expr;
    bool               is_net = false;
    const ValueSymbol* sym    = force_target(lhs, &is_net);
    const auto         site   = target_force_site_.find(&lhs);
    if (sym == nullptr && site == target_force_site_.end()) {
        check_force_target_singular(lhs, "force");
        if (selects_packed_bits(lhs)) {
            const ValueSymbol* root = lvalue_root(lhs);
            const bool         net  = root != nullptr && canonical_value_symbol(*root).kind == SymbolKind::Net;
            if (!net || net_bits(lhs, *root).kind == NetBits::Kind::RunTime) {
                illegal(E(203),
                        "force of a bit-select or part-select of a variable, or of a non-constant one of a "
                        "net, is illegal: the left-hand side \"shall not be a bit-select or a part-select "
                        "of a variable\", and a net's select is \"a constant bit-select\" or \"a constant "
                        "part-select\" (LRM 10.6.2)");
            }
        }
        unsupported(E(204),
                    "force is only supported on a whole variable/net, a constant bit/part-select of a net, or a "
                    "concatenation of these (LRM 10.6.2); an aggregate and other types are not yet supported");
    }
    if (is_net || site != target_force_site_.end()) {
        if (site == target_force_site_.end()) {
            // A select with no site was refused above, so this is a whole net.
            unsupported(E(205), kUnregisteredForce);
        }
        if (!site->second) {
            return std::nullopt;
        }
        const auto [net, index] = *site->second;
        return Override{ .target = target, .id = index + 1, .where = Override::Net{ .net = net, .site = index } };
    }
    const std::optional<ir::ForceState> fs = force_state_of(*sym);
    if (!fs) {
        // The Classify scan registers every target of a force statement in this
        // top's procedural blocks. What is left is a target that scan never met.
        unsupported(E(205), kUnregisteredForce);
    }
    if (is_externally_driven_port(*sym)) {
        unsupported(E(202), "force on an input or inout port variable is not supported");
    }
    const ir::Signal v = signal_of(*sym);
    return Override{ .target = target,
                     .id     = ++pca_->ids[static_cast<uint32_t>(v)].force,
                     .where  = Override::Variable{ .signal = v, .state = fs->force_site } };
}

// One target of a procedural continuous `assign` (LRM 10.6.1) -- variables only.
Lowerer::Override Lowerer::bind_procedural_assign(const OverrideTarget& target) {
    const ValueSymbol*    sym = pca_target_var(*target.expr, "procedural continuous assign");
    const std::optional<ir::ForceState> fs  = force_state_of(*sym);
    if (!fs) {
        unsupported(E(206),
                    "procedural continuous assign on a hierarchical or cross-scope target "
                    "is not supported");
    }
    if (fs->assign_site == ir::kNoSignal) {
        internal_error("internal: scan_pca_targets missed a procedural assign");
    }
    const ir::Signal v = signal_of(*sym);
    return Override{ .target = target,
                     .id     = ++pca_->ids[static_cast<uint32_t>(v)].assign,
                     .where  = Override::Variable{ .signal = v, .state = fs->assign_site, .above = fs->force_site } };
}

// The value a force or procedural `assign` gives its targets: the right-hand side, or, for a
// stream of targets, what unpacking it gives each of them (LRM 11.4.14.3), joined as the
// operands of a concatenation are.
ir::Index Lowerer::override_value(const AssignmentExpression&     a,
                                  std::span<const OverrideTarget> targets,
                                  hir::Builder&                   b,
                                  ir::SourceLoc                   l) {
    const auto* stream = a.left().as_if<StreamingConcatenationExpression>();
    if (stream == nullptr) {
        return lower_expr(a.right(), b);
    }
    std::vector<StreamItem> items;
    std::vector<ir::Place>  unpacked;
    // In source order, the most significant first.
    for (const OverrideTarget& t : std::views::reverse(targets)) {
        const slang::ast::Type& type = *t.expr->type;
        const ir::Place         temp = make_arg_temp(lower_type(type), b, l);
        unpacked.push_back(temp);
        items.push_back({ .operand = t.expr,
                          .range   = nullptr,
                          .checked = false,
                          .shape   = stream_shape(type),
                          .target  = AssignTarget{ .expr = t.expr, .storage = temp } });
    }
    unpack_expression(a.right(), items, *stream, b, l, {});
    std::vector<ir::Index> parts;
    parts.reserve(unpacked.size());
    for (const ir::Place p : unpacked) {
        parts.push_back(b.load(p, l));
    }
    return parts.size() == 1 ? parts.front() : b.concat(parts, l);
}

// The part of the statement's value that `target` takes.
ir::Index Lowerer::override_bits(ir::Index value, const OverrideTarget& target, hir::Builder& b, ir::SourceLoc l) {
    return target.at ? operand_bits(value, *target.at, *target.expr->type, b, l) : value;
}

// One process for the whole statement, so that a change on the right-hand side evaluates it
// once, however many targets the statement has. Each target takes its part only while the
// statement still holds it, and once it holds none the right-hand side is not evaluated.
void Lowerer::add_override_reeval(const AssignmentExpression&     a,
                                  std::span<const OverrideTarget> targets,
                                  std::span<const Override>       overrides,
                                  ir::SourceLoc                   l) {
    // The re-eval runs as its own continuous process with no frame locals,
    // so clear fn_ctx_ and expose any mirrored static formals as signals.
    FnCtx* const                    saved_fn = fn_ctx_;
    const Restore<FnCtx*>           no_fn(fn_ctx_, nullptr);
    std::vector<const ValueSymbol*> added_mirrors;
    struct RestoreMirrors {
        ankerl::unordered_dense::map<const ValueSymbol*, ir::Signal>& map;
        std::vector<const ValueSymbol*>&                              added;
        ~RestoreMirrors() {
            for (const ValueSymbol* vs : added) {
                map.erase(vs);
            }
        }
    } restore_mirrors{ sigmap_, added_mirrors };
    if (saved_fn != nullptr) {
        for (const auto& [fa, sig] : saved_fn->formal_mirrors) {
            if (sigmap_.try_emplace(fa, sig).second) {
                added_mirrors.push_back(fa);
            }
        }
    }

    hir::Builder  rb(module_, this);
    const ir::Ref i32 = make_int_type(32, false);
    // The leaf of a net target, and the run of its bits that the statement forces.
    const auto run_of = [&](const Override::Net& target) {
        const ForcedNet&    fn   = forced_nets_.at(target.net);
        const NetForceSite& site = fn.sites[target.site];
        const NetForceLeaf& leaf = fn.leaves[site.leaf];
        return std::tuple<const NetForceSite&, const NetForceLeaf&, uint32_t, uint32_t>{
            site, leaf, static_cast<uint32_t>(site.bits.lo - leaf.lo), static_cast<uint32_t>(site.bits.width)
        };
    };
    const auto owns = [&](const NetForceLeaf& leaf, ir::Index i, uint32_t id) {
        const ir::Index who = rb.load(rb.elem_select(rb.signal(leaf.owner, l), i, leaf.owner_type, l), l);
        return rb.binary(hir::Inst::Tag::CaseEq, who, site_const(id, rb, l), l);
    };
    // Whether a variable target is still held. `state_lv` receives the state its store is
    // guarded by.
    const auto holds_variable = [&](const Override::Variable& v, uint32_t id, std::optional<ir::Place>* state_lv) {
        const ir::Index mine = site_is(v.state, id, rb, l, state_lv);
        return v.above ? rb.binary(hir::Inst::Tag::Land, mine, site_is(*v.above, 0, rb, l), l) : mine;
    };

    // Whether the statement still holds any target.
    std::optional<ir::Signal> found; // for the bits of net targets, which take a loop
    for (const Override& o : overrides) {
        const auto* net = std::get_if<Override::Net>(&o.where);
        if (net == nullptr) {
            continue;
        }
        const auto [site, leaf, first, count] = run_of(*net);
        if (!found) {
            found = leaf.found;
            rb.write(rb.signal(*found, l), iconst(i32, 0, rb, l), l);
        }
        for_each_bit(
          leaf,
          first,
          count,
          [&](ir::Index i) {
              const ir::Index forced = rb.load(rb.bit_select(rb.signal(leaf.forced, l), i, l), l);
              emit_when(rb.binary(hir::Inst::Tag::Land, owns(leaf, i, o.id), forced, l), rb, l, [&] {
                  rb.write(rb.signal(*found, l), iconst(i32, 1, rb, l), l);
              });
          },
          rb,
          l);
    }
    std::optional<ir::Index> held;
    std::optional<ir::Place> state_lv;
    if (found) {
        held = rb.binary(hir::Inst::Tag::CaseEq, rb.load(rb.signal(*found, l), l), iconst(i32, 1, rb, l), l);
    }
    for (const Override& o : overrides) {
        if (const auto* v = std::get_if<Override::Variable>(&o.where)) {
            const ir::Index mine = holds_variable(*v, o.id, &state_lv);
            held                 = held ? rb.binary(hir::Inst::Tag::Lor, *held, mine, l) : mine;
        }
    }

    emit_when(*held, rb, l, [&] {
        const ir::Index value = override_value(a, targets, rb, l);
        for (const Override& o : overrides) {
            const ir::Index bits = override_bits(value, o.target, rb, l);
            if (const auto* net = std::get_if<Override::Net>(&o.where)) {
                const auto [site, leaf, first, count] = run_of(*net);
                const auto select_w                   = static_cast<uint32_t>(o.target.expr->type->getBitWidth());
                rb.write(rb.signal(site.rhs, l), landing_bits(bits, select_w, site.bits, rb, l), l);
                for_each_bit(
                  leaf,
                  first,
                  count,
                  [&](ir::Index i) {
                      emit_when(owns(leaf, i, o.id), rb, l, [&] {
                          const ir::Index from = rb.binary(hir::Inst::Tag::Sub, i, iconst(i32, first, rb, l), l);
                          const ir::Index bit  = rb.load(rb.bit_select(rb.signal(site.rhs, l), from, l), l);
                          rb.write(rb.bit_select(rb.signal(leaf.val, l), i, l), bit, l);
                      });
                  },
                  rb,
                  l);
                continue;
            }
            const auto& v     = std::get<Override::Variable>(o.where);
            const auto  store = [&] {
                rb.write(rb.signal(v.signal, l),
                         bits,
                         l,
                         {},
                         ir::OverrideWrite{ v.above ? ir::OverrideKind::AssignApply : ir::OverrideKind::ForceApply,
                                            state_lv });
            };
            if (overrides.size() == 1) {
                store();
            } else {
                const ir::Index mine = holds_variable(v, o.id, &state_lv);
                emit_when(mine, rb, l, store);
            }
        }
    });

    add_continuous_process(continuous_events(a.right()), l, rb);
}

// `force_site === id` (CaseEq never yields x; the site is 2-state anyway). `state_lv`, when
// given, gets the lvalue of the state signal it reads.
ir::Index Lowerer::site_is(ir::Signal                site,
                           uint32_t                  id,
                           hir::Builder&             b,
                           ir::SourceLoc             l,
                           std::optional<ir::Place>* state_lv) {
    const ir::Place lv = b.signal(site, l);
    if (state_lv != nullptr) {
        *state_lv = lv;
    }
    const ir::Index cur  = b.load(lv, l);
    const ir::Index want = site_const(id, b, l);
    return b.binary(hir::Inst::Tag::CaseEq, cur, want, l);
}

// The member access a `vif.m` lvalue (or a select of one) writes through, or null
// when the lvalue reaches no member through a handle.
const MemberAccessExpression* Lowerer::vif_member_access(const Expression& lhs) {
    const Expression* e = &lhs;
    while (true) {
        switch (e->kind) {
            case ExpressionKind::ElementSelect:
                e = &e->as<ElementSelectExpression>().value();
                break;
            case ExpressionKind::RangeSelect:
                e = &e->as<RangeSelectExpression>().value();
                break;
            case ExpressionKind::Conversion:
                e = &e->as<ConversionExpression>().operand();
                break;
            case ExpressionKind::MemberAccess: {
                const auto& ma = e->as<MemberAccessExpression>();
                if (ma.value().type->getCanonicalType().isVirtualInterface()) {
                    return &ma;
                }
                e = &ma.value();
                break;
            }
            default:
                return nullptr;
        }
    }
}

// Common target resolution for force / assign / release / deassign: the whole
// integral variable, with the shape and port guards. Fails loud on any shape
// Phase 1 does not handle. `verb` names the statement in the diagnostic.
// An input/inout-port variable is driven from outside via a port-copy
// continuous process that is not force_site-aware, so release/deassign could
// not reestablish the external driver (LRM 10.6). Internal vars and output
// ports (driven inside, by a gated assign / procedural write) are handled.
// TODO: force-wake port-copy drivers to lift this.
bool Lowerer::is_externally_driven_port(const ValueSymbol& sym) {
    const ir::SignalInfo::Direction dir = module_.signals()[static_cast<uint32_t>(signal_of(sym))].dir;
    return dir == ir::SignalInfo::Direction::Input || dir == ir::SignalInfo::Direction::Inout;
}

const ValueSymbol* Lowerer::pca_target_var(const Expression& lhs, const char* verb) {
    const ValueSymbol* sym = force_target_var(lhs);
    if (sym == nullptr) {
        if (!lhs.type->isSingular()) {
            illegal(E(200),
                    std::string(verb) + " of an unpacked aggregate is illegal: the left-hand side \"shall be "
                                        "a singular variable reference or a concatenation of variables\" "
                                        "(LRM 10.6.1)");
        }
        unsupported(E(201),
                    std::string(verb) + " is only supported on a whole integral or real variable or a "
                                        "concatenation of them (LRM 10.6.1); other types are not yet supported");
    }
    if (is_externally_driven_port(*sym)) {
        unsupported(E(202), std::string(verb) + " on an input or inout port variable is not supported");
    }
    return sym;
}

// LRM 10.6.2: the left-hand side of a force or release is "a reference to a singular
// variable, a net" or a select of a net, so an unpacked aggregate is a legal target
// only as a net.
void Lowerer::check_force_target_singular(const Expression& lhs, const char* verb) {
    if (lhs.type->isSingular()) {
        return;
    }
    const ValueSymbol* root = lvalue_root(lhs);
    if (root != nullptr && canonical_value_symbol(*root).kind != SymbolKind::Net) {
        illegal(E(200),
                std::string(verb) + " of an unpacked aggregate variable is illegal: the left-hand side shall be "
                                    "\"a reference to a singular variable, a net\" or a select of a net "
                                    "(LRM 10.6.2)");
    }
}

// `force` (LRM 10.6.2) has the highest priority. A procedural continuous `assign` (10.6.1)
// overrides ordinary procedural writes and is itself overridden by `force`. Both apply now and
// then follow their right-hand side (add_override_reeval).
void Lowerer::lower_proc_assign(const ProceduralAssignStatement& s, hir::Builder& b) {
    if (s.assignment.kind != ExpressionKind::Assignment) {
        internal_error("internal: a force/assign statement whose expression is not an assignment");
    }
    const AssignmentExpression& a = s.assignment.as<AssignmentExpression>();
    const ir::SourceLoc         l = loc(s);

    const std::vector<OverrideTarget> targets = override_targets(a.left());
    std::vector<Override> overrides;
    for (const OverrideTarget& t : targets) {
        if (!s.isForce) {
            overrides.push_back(bind_procedural_assign(t));
        } else if (const std::optional<Override> o = bind_force(t)) {
            overrides.push_back(*o);
        }
    }
    // The right-hand side is evaluated once, before any target is written, so that a target it
    // reads has its old value.
    const ir::Index value = override_value(a, targets, b, l);

    std::vector<uint32_t> nets; // forced, each once
    bool                  stored = false;
    for (const Override& o : overrides) {
        const ir::Index bits = override_bits(value, o.target, b, l);
        if (const auto* net = std::get_if<Override::Net>(&o.where)) {
            // Net force, whole or a constant select: the statement writes the value of its
            // bits, marks them forced and itself their owner; the net's resolver lays them
            // over the drivers' value, and reverts them on release (emit_wire_resolvers).
            const ForcedNet&    fn       = forced_nets_.at(net->net);
            const NetForceSite& site     = fn.sites[net->site];
            const NetForceLeaf& leaf     = fn.leaves[site.leaf];
            const auto          first    = static_cast<uint32_t>(site.bits.lo - leaf.lo);
            const auto          count    = static_cast<uint32_t>(site.bits.width);
            const auto          select_w = static_cast<uint32_t>(o.target.expr->type->getBitWidth());
            const ir::Index     rhs      = landing_bits(bits, select_w, site.bits, b, l);
            const ir::Place     val      = b.signal(leaf.val, l);
            b.write(count == leaf.width ? val : b.part_select(val, first + count - 1, first, l), rhs, l);
            // The force executed last has each bit.
            for_each_bit(
              leaf,
              first,
              count,
              [&](ir::Index i) {
                  b.write(b.elem_select(b.signal(leaf.owner, l), i, leaf.owner_type, l), site_const(o.id, b, l), l);
              },
              b,
              l);
            const ir::Place flag = b.signal(leaf.forced, l);
            const ir::Index on   = b.binary(hir::Inst::Tag::Bor,
                                            b.load(b.signal(leaf.forced, l), l),
                                            forced_mask(leaf, first, count, /*inside=*/true, b, l),
                                            l);
            // The trace checker follows packed nets.
            b.write(flag,
                    on,
                    l,
                    {},
                    fn.type->isIntegral() ? std::optional(ir::OverrideWrite{ ir::OverrideKind::SiteState })
                                          : std::nullopt);
            if (std::ranges::find(nets, net->net) == nets.end()) {
                nets.push_back(net->net);
            }
            continue;
        }
        // Apply now (an `assign` only while no force holds), then track the RHS while this
        // statement is the active one of its layer (the last one wins).
        const auto&     v       = std::get<Override::Variable>(o.where);
        const ir::Place site_lv = b.signal(v.state, l);
        const ir::Index id      = site_const(o.id, b, l);
        b.write(site_lv,
                id,
                l,
                {},
                ir::OverrideWrite{ v.above ? ir::OverrideKind::AssignState : ir::OverrideKind::ForceState });
        const auto apply = [&](ir::OverrideKind kind) {
            const ir::Place dst = b.signal(v.signal, l);
            b.write(dst, bits, l, {}, ir::OverrideWrite{ kind, site_lv });
        };
        if (v.above) {
            const ir::Index pred = site_is(*v.above, 0, b, l);
            b.open_region();
            apply(ir::OverrideKind::AssignApply);
            const ir::ExtraSlice then_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice else_r = b.close_region();
            b.cond(pred, then_r, else_r, l);
        } else {
            apply(ir::OverrideKind::ForceApply);
        }
        stored = true;
    }
    // A net takes its value at once, so that a read in the same instant
    // (`force n = v; if (n === v)`) sees it, and only after all of its targets are marked.
    for (const uint32_t net : nets) {
        b.call(net_resolver_fn(net), {}, l);
    }
    if (stored && fn_ctx_ != nullptr && !fn_ctx_->formal_mirrors.empty()) {
        sync_formal_mirrors(b, l);
    }
    if (!overrides.empty()) {
        add_override_reeval(a, targets, overrides, l);
    }
}

void Lowerer::lower_proc_deassign(const ProceduralDeassignStatement& s, hir::Builder& b) {
    const ir::SourceLoc l = loc(s);

    const std::vector<OverrideTarget> targets = override_targets(s.lvalue);
    std::vector<uint32_t> released; // nets to resolve again, each once
    for (const OverrideTarget& t : targets) {
        const Expression&  lv   = *t.expr;
        const ValueSymbol* root = lvalue_root(lv);
        if (root == nullptr || canonical_value_symbol(*root).kind != SymbolKind::Net) {
            release_variable(lv, s.isRelease, b, l);
            continue;
        }
        if (!s.isRelease) {
            illegal(E(207),
                    "deassign of a net is not legal: \"The deassign procedural statement shall end an assign "
                    "procedural continuous assignment to a variable\" (LRM 10.6.1)");
        }
        const std::optional<uint32_t> net = release_net(lv, *root, b, l);
        if (net && std::ranges::find(released, *net) == released.end()) {
            released.push_back(*net);
        }
    }
    // LRM 10.6.2: "when released, the net shall immediately be assigned the
    // value determined by the drivers of the net". Run the resolver's fold
    // now rather than leave it to the process the release only wakes.
    for (const uint32_t net : released) {
        b.call(net_resolver_fn(net), {}, l);
    }
}

// `release` or `deassign` of a variable.
void Lowerer::release_variable(const Expression& lv, bool release, hir::Builder& b, ir::SourceLoc l) {
    const ValueSymbol* sym = force_target_var(lv);
    if (sym == nullptr) {
        if (release) {
            check_force_target_singular(lv, "release");
        } else if (!lv.type->isSingular()) {
            illegal(E(200),
                    "deassign of an unpacked aggregate is illegal: an assign procedural continuous assignment "
                    "takes \"a singular variable reference or a concatenation of variables\" (LRM 10.6.1)");
        }
        unsupported(E(208),
                    std::string(release ? "release" : "deassign") +
                      " is only supported on a whole variable/net, a constant bit/part-select of a net, or a "
                      "concatenation of these (LRM 10.6)");
    }
    const std::optional<ir::ForceState> fs = force_state_of(*sym);
    if (!fs) {
        // release/deassign of a variable never forced/assigned is a legal no-op
        // (LRM 10.6): no site state to clear, and the value already holds.
        return;
    }
    if (release) {
        // A release of a variable that no force holds does nothing. Otherwise it clears the
        // force and counts itself, which wakes the variable's continuous driver or active
        // `assign` to reestablish it; without one the value holds (LRM 10.6.2).
        const ir::Ref   i32  = make_int_type(32, false);
        const ir::Index held = b.load(b.signal(fs->force_site, l), l);
        const ir::Index none = site_const(0, b, l);
        emit_when(b.binary(hir::Inst::Tag::Ne, held, none, l), b, l, [&] {
            b.write(b.signal(fs->force_site, l), none, l, {}, ir::OverrideWrite{ ir::OverrideKind::ForceState });
            const ir::Index count = b.load(b.signal(fs->releases, l), l);
            const ir::Index next  = b.binary(hir::Inst::Tag::Add, count, iconst(i32, 1, b, l), l);
            b.write(b.signal(fs->releases, l), next, l);
        });
    } else if (fs->assign_site != ir::kNoSignal) {
        // deassign (LRM 10.6.1): end the procedural continuous assign; the value
        // holds. A never-assigned variable is a no-op (no assign_site).
        const ir::Place site_lv = b.signal(fs->assign_site, l);
        const ir::Index none    = site_const(0, b, l);
        b.write(site_lv, none, l, {}, ir::OverrideWrite{ ir::OverrideKind::AssignState });
    }
}

// `release net` / `release net[hi:lo]` (LRM 10.6.2): every force site of the net
// gives up the bits the release names; the resolver reverts them to the driver
// value.
std::optional<uint32_t> Lowerer::release_net(const Expression&  lv,
                                             const ValueSymbol& root,
                                             hir::Builder&      b,
                                             ir::SourceLoc      l) {
    const auto sit = sigmap_.find(&canonical_value_symbol(root));
    if (sit == sigmap_.end()) {
        return std::nullopt; // never registered (hierarchical): a release with no force is a no-op
    }
    const auto net_u = static_cast<uint32_t>(sit->second);
    if (!forced_nets_.contains(net_u)) {
        return std::nullopt; // net never forced: no-op
    }
    const NetBits bits = net_bits(lv, root);
    if (bits.kind == NetBits::Kind::RunTime) {
        if (selects_packed_bits(lv)) {
            illegal(E(209),
                    "release of a non-constant net bit-select or part-select is illegal: only \"a constant "
                    "bit-select\" or \"a constant part-select\" of a vector net is allowed (LRM 10.6.2)");
        }
        unsupported(E(208), "release of this net select is not supported (only a constant select, LRM 10.6.2)");
    }
    // A net with a net delay (LRM 28.16): the freed bits take what the drivers say NOW,
    // `$fold`, at once, not what the net delay has delivered so far, `$delayed`. 10.6.2:
    // "When released, the net shall immediately be assigned the value determined by the
    // drivers of the net". 28.16 times "any driver on the net changing value", which a
    // release is not (38.34: a force or release is "with no delay (same as the
    // SystemVerilog procedural force)"). `$delayed` takes the fold for those bits, so a
    // driver change still in flight lands as a no-op when it matches, and a later one goes
    // through the net delay as usual: the inertial store compares with `$delayed`. Only
    // the forced bits move; releasing what is not forced leaves the delay alone. The
    // resolver call of the caller folds the drivers once more and stores the net once.
    const ForcedNet& fn       = forced_nets_.at(net_u);
    bool             released = false;
    for (const NetForceLeaf& leaf : fn.leaves) {
        const uint64_t from = std::max(leaf.lo, bits.lo);
        const uint64_t to   = std::min(leaf.lo + leaf.width, bits.lo + bits.width);
        if (from >= to) {
            continue;
        }
        const auto first = static_cast<uint32_t>(from - leaf.lo);
        const auto count = static_cast<uint32_t>(to - from);
        if (fn.delay) {
            const auto part = [&](ir::Signal sig) {
                return bits_place(b.signal(sig, l), *fn.type, leaf.lo, leaf.width, b, l);
            };
            copy_forced_bits(
              leaf, first, count, [&] { return part(fn.delay->delayed); }, [&] { return part(fn.delay->fold); }, b, l);
        }
        const ir::Place flag = b.signal(leaf.forced, l);
        const ir::Index kept = b.binary(hir::Inst::Tag::Band,
                                        b.load(b.signal(leaf.forced, l), l),
                                        forced_mask(leaf, first, count, /*inside=*/false, b, l),
                                        l);
        b.write(flag,
                kept,
                l,
                {},
                fn.type->isIntegral() ? std::optional(ir::OverrideWrite{ ir::OverrideKind::SiteState }) : std::nullopt);
        released = true;
    }
    return released ? std::optional(net_u) : std::nullopt;
}

// A net declaration assignment (`wire w = expr;`) is a continuous assignment
// (LRM 6.7.1 / 10.3.3), NOT a one-shot initialization like a variable's: slang
// models it as the net's initializer expression rather than a separate
// ContinuousAssignSymbol, so it is lowered here into the same kind of process a
// bare `assign` produces. The initializer is already converted to the net type
// by slang, so the store needs no extra resize.
void Lowerer::lower_net_initializer(const NetSymbol& ns) {
    const Expression* init = ns.getInitializer();
    if (init == nullptr) {
        return;
    }
    if (cur_pass_ == Pass::Classify) {
        record_net_driver_whole(ns);
        if (strength_may_be_weak(pack_strength(ns.getDriveStrength()))) {
            weak_driven_nets_.insert(static_cast<uint32_t>(signal_of(ns)));
        }
        return;
    }
    const bool resolved = resolved_nets_.contains(static_cast<uint32_t>(signal_of(ns)));
    std::optional<std::reference_wrapper<const Expression>> delay;
    if (const TimingControl* control = ns.getDelay()) {
        const Expression* single = single_delay_expr(*control);
        if (single == nullptr) {
            // TODO: net declaration assignment rise/fall/turn-off delays
            // (`wire #(a,b,c) w = ...;`) — same gap as `assign #(a,b,c)`.
            unsupported(E(194),
                        "net declaration assignment rise/fall/turn-off delays (wire #(a,b,c) w = ...) "
                        "are not supported");
        }
        delay = *single;
    }
    const auto net_target = [&] {
        // No lvalue: a `force` of a net is applied by its resolver, so none holds this driver.
        return DelayedTarget{
            .lvalue = nullptr,
            .type   = &ns.getType(),
            .whole  = !is_aggregate(ns.getType()) && !is_unpacked_array_type(ns.getType()),
            .bind   = [&](hir::Builder& tb) { return AssignTarget{ init, value_lvalue(ns, tb, loc(*init)) }; },
            .at = loc(*init)
        };
    };
    // The delayed store writes packed bits, so a delayed unpacked array takes the path of
    // the other unpacked values.
    if (is_aggregate(ns.getType()) || (delay && is_unpacked_array_type(ns.getType()))) {
        if (resolved) {
            // TODO: multi-driver resolution of an unpacked-aggregate net —
            // WireRes folds packed planes only.
            unsupported(E(186), "multiple drivers on an aggregate net are not supported");
        }
        if (delay) {
            add_delayed_driver(net_target(), init, delay->get(), to_source_loc(ns.location));
            return;
        }
        // A whole unpacked-struct / aggregate net initializer is a whole-object
        // continuous copy (one process on the source's sensitivity), the same
        // as a bare `assign n = ...` on a struct.
        hir::Builder        ab(module_, this);
        const ir::SourceLoc al = loc(*init);
        emit_agg_store(Dest::Existing, value_lvalue(ns, ab, al), lower_type(ns.getType()), *init, ab, al);
        add_continuous_process(continuous_events(*init), to_source_loc(ns.location), ab);
        return;
    }
    // `wire #d w = expr;` carries a per-driver continuous-assign delay (LRM
    // 10.3.3's last paragraph: embedded in the declaration, so it belongs to
    // THIS one driver and is not added to any other driver's delay), lowered
    // exactly like a bare `assign #d`. The LHS is always the whole net here —
    // a net_decl_assignment forbids any indexing (LRM 10.3.1) — so unlike
    // lower_continuous_assign there is no "whole scalar" shape to check.
    hir::Builder        b(module_, this);
    const ir::SourceLoc l = loc(*init);
    if (resolved) {
        // A net-declaration assignment is a whole-net driver: stage the
        // initializer into this driver's slot (emit_wire_resolvers folds it).
        const ir::Signal slot = alloc_driver_slot(signal_of(ns), l, pack_strength(ns.getDriveStrength()));
        const ir::Index  val  = b.convert(lower_expr(*init, b), lower_type(ns.getType()), ns.getType().isSigned(), l);
        store_driver_slot(signal_of(ns), nullptr, slot, val, delay ? &delay->get() : nullptr, b, l);
        add_continuous_process(continuous_events(*init), to_source_loc(ns.location), b);
        return;
    }
    if (delay) {
        add_delayed_driver(net_target(), init, delay->get(), to_source_loc(ns.location));
        return;
    }
    const ir::Place dst = value_lvalue(ns, b, l);
    const ir::Index rhs = lower_expr(*init, b);
    b.write(dst, rhs, l);
    add_continuous_process(continuous_events(*init), to_source_loc(ns.location), b);
}

// Map a built-in three-state gate name to its TriGate; nullopt otherwise.
std::optional<Lowerer::TriGate> Lowerer::tristate_gate_of(std::string_view name) {
    if (name == "bufif1") {
        return TriGate{ .active_high = true, .invert = false };
    }
    if (name == "bufif0") {
        return TriGate{ .active_high = false, .invert = false };
    }
    if (name == "notif1") {
        return TriGate{ .active_high = true, .invert = true };
    }
    if (name == "notif0") {
        return TriGate{ .active_high = false, .invert = true };
    }

    return std::nullopt;
}

// Map a built-in MOS switch name (LRM 28.7, Table 28-6) to the TriGate that
// describes it; nullopt otherwise. A MOS switch behaves exactly as the
// matching bufif gate except that a z data input passes through as z rather
// than reading as x: a pass device never manufactures an x from a floating
// input. No MOS form inverts. cmos/rcmos are absent here because LRM 28.9
// defines them as an nmos and a pmos sharing one output, which is two
// drivers, not one (lower_cmos_switch).
std::optional<Lowerer::TriGate> Lowerer::mos_switch_of(std::string_view name) {
    if (name == "nmos" || name == "rnmos") {
        return TriGate{ .active_high = true, .invert = false };
    }
    if (name == "pmos" || name == "rpmos") {
        return TriGate{ .active_high = false, .invert = false };
    }

    return std::nullopt;
}

// Map a built-in gate primitive name to its GateOp; nullopt for primitives
// outside the supported set.
std::optional<Lowerer::GateOp> Lowerer::gate_op_of(std::string_view name) {
    if (name == "and") {
        return GateOp::And;
    }
    if (name == "nand") {
        return GateOp::Nand;
    }
    if (name == "or") {
        return GateOp::Or;
    }
    if (name == "nor") {
        return GateOp::Nor;
    }
    if (name == "xor") {
        return GateOp::Xor;
    }
    if (name == "xnor") {
        return GateOp::Xnor;
    }
    if (name == "buf") {
        return GateOp::Buf;
    }
    if (name == "not") {
        return GateOp::Not;
    }

    return std::nullopt;
}

// Fold IR op for each gate type (XNOR folds with XOR, then inverts).
hir::Inst::Tag Lowerer::gate_fold_tag(GateOp op) {
    switch (op) {
        case GateOp::And:
        case GateOp::Nand:
            return hir::Inst::Tag::Band;
        case GateOp::Or:
        case GateOp::Nor:
        case GateOp::Buf:
        case GateOp::Not:
            return hir::Inst::Tag::Bor;
        case GateOp::Xor:
        case GateOp::Xnor:
            return hir::Inst::Tag::Bxor;
    }
    __builtin_unreachable();
}

bool Lowerer::gate_inverted(GateOp op) {
    return op == GateOp::Nand || op == GateOp::Nor || op == GateOp::Not || op == GateOp::Xnor;
}

// Strip conversion wrappers whose operand is still a packed integral value.
// Gate terminals are bound against 1-bit logic, so a `bit` net or a typedef'd
// scalar arrives wrapped in a no-op (for our purposes) conversion.
const Expression& Lowerer::unwrap_conversions(const Expression& e) {
    const Expression* cur = &e;
    while (cur->kind == ExpressionKind::Conversion) {
        const Expression& op = cur->as<ConversionExpression>().operand();
        if (!op.type->isIntegral()) {
            break;
        }
        cur = &op;
    }

    return *cur;
}

// Resolve a select base to its packed module signal, if it is a (possibly
// conversion-wrapped) plain signal reference. Only a width-preserving wrapper
// keeps bit positions aligned with the underlying signal's storage; gate
// instance arrays slice through such a converted view of the port expression.
std::optional<ir::Signal> Lowerer::gate_select_base(const Expression& value) {
    const Expression& val = unwrap_conversions(value);
    if (val.kind != ExpressionKind::NamedValue ||
        val.type->getCanonicalType().getBitWidth() != value.type->getCanonicalType().getBitWidth()) {
        return std::nullopt;
    }
    const ValueSymbol& sym = val.as<NamedValueExpression>().symbol;
    if (sym.kind == SymbolKind::Parameter || !sigmap_.contains(&sym)) {
        return std::nullopt;
    }

    return signal_of(sym);
}

// The bit of the whole signal `base` that `term`, a 1-bit select of it, refers to.
std::optional<uint32_t> Lowerer::gate_select_bit(const Expression& term, const Expression& base, Fold mode) {
    const NetBits bits = net_bits(term, *lvalue_root(base), mode);
    if (bits.kind != NetBits::Kind::Fixed || bits.width != 1) {
        return std::nullopt;
    }

    return static_cast<uint32_t>(bits.lo);
}

// Resolve a terminal expression to a static (signal, bit) location if it is a
// plain scalar reference, a constant bit-select, or a constant 1-bit
// part-select of a packed signal (gate instance arrays produce the latter).
std::optional<Lowerer::GateTerm> Lowerer::gate_static_term(const Expression& e, Fold mode) {
    const Expression& base = unwrap_conversions(e);
    if (base.kind == ExpressionKind::NamedValue) {
        const ValueSymbol& sym = base.as<NamedValueExpression>().symbol;
        if (sym.kind == SymbolKind::Parameter || !sigmap_.contains(&sym)) {
            return std::nullopt;
        }
        if (base.type->getCanonicalType().getBitWidth() != 1) {
            return std::nullopt;
        }

        return GateTerm{ .sig = signal_of(sym), .bit = 0 };
    }
    if (base.kind == ExpressionKind::ElementSelect) {
        const ElementSelectExpression& es = base.as<ElementSelectExpression>();
        if (is_unpacked_array(es.value())) {
            return std::nullopt;
        }
        const auto sig = gate_select_base(es.value());
        const auto bit = sig ? gate_select_bit(base, es.value(), mode) : std::nullopt;
        if (!bit) {
            return std::nullopt;
        }

        return GateTerm{ .sig = *sig, .bit = *bit };
    }
    if (base.kind == ExpressionKind::RangeSelect) {
        const RangeSelectExpression& rs = base.as<RangeSelectExpression>();
        if (rs.getSelectionKind() != RangeSelectionKind::Simple ||
            base.type->getCanonicalType().getBitWidth() != 1 || is_unpacked_array(rs.value())) {
            return std::nullopt;
        }
        const auto sig = gate_select_base(rs.value());
        const auto bit = sig ? gate_select_bit(base, rs.value(), Fold::Required) : std::nullopt;
        if (!bit) {
            return std::nullopt;
        }

        return GateTerm{ .sig = *sig, .bit = *bit };
    }

    return std::nullopt;
}

// Lower one gate input terminal to a GateInput: a compile-time constant plane
// code, a static 1-bit location, or (the general case, LRM 4.9.6) a synthesized
// temp net continuously assigned from the expression.
Lowerer::GateInput Lowerer::lower_gate_input(const Expression& e, std::string_view inst_name, uint32_t input_index) {
    // Constant fold first: literals, parameters, and constant expressions
    // (tie cells) melt into the gate at compile time. The terminal is bound
    // as 1-bit logic, so bit 0 of the folded value is the input. x and z need
    // distinct codes: every gate but a MOS switch reads z as x (LRM Table
    // 28-3), while a MOS pass switch propagates it as z (LRM Table 28-6), so
    // gate_input_value resolves the code per caller.
    {
        const slang::ConstantValue cv = fold_const(e, Fold::Runtime);
        if (cv.isInteger()) {
            const slang::logic_t bit = cv.integer()[0];
            // logic_t::operator== is a 4-state compare (x == z yields x), so
            // z has to be identified by its exact encoding.
            const uint8_t code = bit.value == slang::logic_t::Z_VALUE ? 0b01
                                 : bit.isUnknown()                    ? 0b10
                                 : bit.value != 0                     ? 0b11
                                                                      : 0b00;

            return GateInput{ .const_code = code, .is_const = true };
        }
    }

    if (const auto term = gate_static_term(e, Fold::Runtime)) {
        return GateInput{ .sig = term->sig, .bit = term->bit };
    }

    // Implicit continuous assign to an implicit net: temp = expr, sensitive
    // to the expression's reads, evaluated at time zero like any continuous
    // assign (mirrors lower_continuous_assign).
    ir::SignalInfo info;
    info.name            = prefix_ + "$gate" + std::to_string(next_temp_id()) + "." + std::string(inst_name) + ".in" +
                           std::to_string(input_index);
    info.type            = module_.pool.logic_type;
    const ir::Signal tmp = module_.add_signal(std::move(info));

    hir::Builder        b(module_, this);
    const ir::SourceLoc l   = loc(e);
    const ir::Place     dst = b.signal(tmp, l);
    const ir::Index     rhs = b.convert(lower_expr(e, b), module_.pool.logic_type, false, l);
    b.write(dst, rhs, l);

    std::vector<ir::WaitEvent> wait_events;
    const auto                 declare_static = [this](const ValueSymbol& v) { return signal_of(v); };
    SensitivityCollector c(sigmap_, SensitivityMode::ImplicitEvent, declare_static);
    e.visit(c);
    if (c.mode_read != nullptr) {
        refuse_mode_read(*c.mode_read);
    }
    for (const ir::Signal s : c.reads) {
        wait_events.push_back(ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any });
    }
    add_process(ir::Process{ .activation  = ir::Activation::Always,
                             .caller_kind = ir::CallerKind::Continuous,
                             .wait_events = std::move(wait_events),
                             .self_start  = true,
                             .span        = ir::SourceSpan{ l, l },
                             .ir          = b.finish(),
                             .scope       = cur_scope_id() });

    return GateInput{ .sig = tmp, .bit = 0 };
}

// Lower one gate output terminal. slang wraps each output connection in an
// AssignmentExpression whose left() is the driven lvalue; only a static 1-bit
// packed location is accepted (gate_static_term), which rules out every
// non-integral target (a real is 32/64 bits wide, a string 0).
//
// The target's domain does not matter here: gate_output_value has already brought
// the value to it.
Lowerer::GateTerm Lowerer::lower_gate_output(const Expression& conn) {
    if (conn.kind != ExpressionKind::Assignment) {
        internal_error("internal: a gate output terminal that is not an assignment");
    }
    const Expression& lhs = conn.as<AssignmentExpression>().left();
    if (const auto term = gate_static_term(lhs, Fold::Required)) {
        return *term;
    }
    if (const auto term = gate_packed_term(lhs)) {
        return *term;
    }
    // TODO: concatenation / part-select / unpacked-element gate output
    // lvalues (rare in netlists).
    unsupported(E(211), "unsupported gate output terminal");
}

// LRM 4.9.6: "Primitive output and inout terminals shall be connected directly to 1-bit
// nets or 1-bit structural net expressions". slang only warns of the width.
void Lowerer::check_gate_output_width(const Expression& left) {
    if (left.type->isIntegral() && left.type->getBitWidth() != 1) {
        cur_range_ = left.sourceRange;
        illegal(E(212),
                "a primitive output terminal shall be connected to a 1-bit net or a 1-bit structural net "
                "expression (LRM 4.9.6)");
    }
}

// A bit of a packed net or variable reached through packed-struct members and
// constant selects (`s.lo[0]`, `s.f[3:3]`): what net_bits gives a multiply driven
// net's partial driver, when it is one bit of an integral root.
std::optional<Lowerer::GateTerm> Lowerer::gate_packed_term(const Expression& lhs) {
    const Expression* base = &lhs;
    for (;;) {
        if (base->kind == ExpressionKind::ElementSelect) {
            base = &base->as<ElementSelectExpression>().value();
        } else if (base->kind == ExpressionKind::RangeSelect) {
            base = &base->as<RangeSelectExpression>().value();
        } else if (base->kind == ExpressionKind::MemberAccess) {
            base = &base->as<MemberAccessExpression>().value();
        } else if (base->kind == ExpressionKind::Conversion) {
            base = &base->as<ConversionExpression>().operand();
        } else {
            break;
        }
    }
    if (base->kind != ExpressionKind::NamedValue) {
        return std::nullopt;
    }
    const ValueSymbol& sym = base->as<NamedValueExpression>().symbol;
    if (sym.kind == SymbolKind::Parameter || !sigmap_.contains(&sym) ||
        !sym.getType().getCanonicalType().isIntegral()) {
        return std::nullopt;
    }
    const NetBits bits = net_bits(lhs, sym);
    if (bits.kind != NetBits::Kind::Fixed || bits.width != 1) {
        return std::nullopt;
    }
    return GateTerm{ .sig = signal_of(sym), .bit = static_cast<uint32_t>(bits.lo) };
}

// A pullup (drives constant 1) / pulldown (drives constant 0) source (LRM
// 28.5): a lone permanent driver at pull strength (or an explicit strength),
// lowered as a strength driver slot on its output net so it folds against any
// real driver — a stronger driver wins, else the net holds the pull value.
void Lowerer::lower_pull_source(const PrimitiveInstanceSymbol& gi, bool up) {
    const auto conns = gi.getPortConnections();
    if (conns.empty() || conns[0] == nullptr) {
        internal_error("internal: a pullup/pulldown source with no terminal");
    }
    // slang wraps the output terminal in an AssignmentExpression (lhs = source);
    // the driven net is its left().
    const Expression& out =
      conns[0]->kind == ExpressionKind::Assignment ? conns[0]->as<AssignmentExpression>().left() : *conns[0];
    // Default pull strength (LRM 28.11) is Pull; an explicit strength overrides
    // the driven side. pullup drives only 1 (highz0), pulldown only 0 (highz1).
    const auto [ds0, ds1] = gi.getDriveStrength();
    const uint8_t driven = up ? (ds1 ? strength_level(ds1) : uint8_t{ 2 }) : (ds0 ? strength_level(ds0) : uint8_t{ 2 });
    lower_pull_terminal(out, up, driven, to_source_loc(gi.location));
}

// The terminal is a net_lvalue (LRM 28.10): a whole net, a bit- or part-select of one,
// which drives its own region like any partial driver, or a concatenation of those,
// whose every element is a net the source places its value on ("place a logic value 1
// on the nets connected in its terminal list"), so each takes the pull.
void Lowerer::lower_pull_terminal(const Expression& term, bool up, uint8_t level, ir::SourceLoc l) {
    const Expression& e = unwrap_conversions(term);
    if (e.kind == ExpressionKind::Concatenation) {
        for (const Expression* op : e.as<ConcatenationExpression>().operands()) {
            lower_pull_terminal(*op, up, level, l);
        }
        return;
    }
    const ValueSymbol* root = lvalue_root(e);
    if (root == nullptr) {
        unsupported(E(213), "pullup/pulldown target must be a net");
    }
    const ValueSymbol& sym = canonical_value_symbol(*root);
    if (sym.kind != SymbolKind::Net) {
        unsupported(E(213), "pullup/pulldown target must be a net");
    }
    emit_pull_driver(sym, is_whole_net_lvalue(e) ? nullptr : &e, up, level, l, /*program_driver=*/false);
}

// A permanent driver of all ones (`up`) or all zeros on a net, or on the bits of it
// `part` selects, at drive strength `level`, lowered as a strength driver slot so it
// folds against any real driver: a stronger driver wins, else the net holds the
// pull value. The source a pullup / pulldown primitive (LRM 28.5) is, and an
// unconnected input port under `unconnected_drive (LRM 22.9) is.
void Lowerer::emit_pull_driver(
  const ValueSymbol& sym, const Expression* part, bool up, uint8_t level, ir::SourceLoc l, bool program_driver) {
    if (cur_pass_ == Pass::Classify) {
        if (part != nullptr) {
            const ValueSymbol* root = lvalue_root(*part);
            record_net_driver_region(*root, contribution_port(*part) != nullptr ? whole_net() : net_bits(*part, *root));
        } else {
            record_net_driver_whole(sym);
        }
        force_net_resolved(signal_of(sym));
        if (level != 4) {
            weak_driven_nets_.insert(static_cast<uint32_t>(signal_of(sym)));
        }
        return;
    }
    if (cur_pass_ != Pass::Emit) {
        return;
    }
    const ir::Signal net = signal_of(sym);
    const uint32_t   w   = module_.pool.layout(module_.signal(net).type).width;
    // (highz0, level1) for a pull up, (level0, highz1) for a pull down.
    const uint16_t   strength = up ? static_cast<uint16_t>(level) : static_cast<uint16_t>(level << 8);
    hir::Builder     b(module_, this);
    ir::Signal       slot;
    ir::Index        val;
    if (part == nullptr) {
        // A pull on a net the instance reaches through an inout port drives it through
        // a contribution, like any other driver of such a net (contribute).
        slot = driver_slot_via(contribution_port(sym), net, l, strength, program_driver);
        val  = b.constant(def_constant_ref(w, up), l);
    } else {
        // The pull fills the bits it selects, as a pull on a whole vector fills all
        // of it. build_driver_slot_value refuses a region it cannot slot.
        const uint32_t fill = part->type->isIntegral() ? static_cast<uint32_t>(part->type->getBitWidth()) : 1;
        val                 = build_driver_slot_value(net, *part, b.constant(def_constant_ref(fill, up), l), b, l);
        slot                = driver_slot(net, *part, l, strength, program_driver);
    }
    b.write(b.signal(slot, l), val, l);
    // A permanent source: self-starting, never re-evaluated (empty sensitivity).
    add_continuous_process({}, l, b, program_driver);
}

// An unconnected input port of a module declared under `unconnected_drive pull0 /
// pull1 (LRM 22.9) is pulled down / up instead of floating: a Pull-strength
// driver of its net, so a driver of the child's own beats it. Only a whole
// packed net port is pulled. LRM 22.9 says nothing of what pulling a variable
// means (23.3.3.2 gives an unconnected input variable its data type's default),
// so a variable, an aggregate and a select port are refused; an event is not
// driven and has nothing to pull.
void Lowerer::lower_unconnected_drive(const PortSymbol& p, bool up, bool program_driver) {
    const ValueSymbol& sym = p.internalSymbol->as<ValueSymbol>();
    if (sym.getType().isEvent()) {
        return;
    }
    if (sym.kind != SymbolKind::Net || p.getInternalExpr() != nullptr || is_aggregate(sym.getType()) ||
        is_unpacked_array_type(sym.getType())) {
        // TODO: `unconnected_drive on an unconnected input variable, aggregate
        // or select port.
        unsupported(E(214),
                    "`unconnected_drive on an unconnected input port that is not a whole packed net is not "
                    "supported");
    }
    emit_pull_driver(sym, nullptr, up, /*level=*/2, to_source_loc(p.location), program_driver);
}

// A cmos / rcmos switch (LRM 28.9). The LRM defines it purely by
// decomposition: `cmos (w, data, ncontrol, pcontrol)` is exactly
// `nmos (w, data, ncontrol); pmos (w, data, pcontrol);` — two drivers sharing
// one output net, which the existing net resolver already folds. Both passes
// must agree on that count: Classify records the output twice so the net
// enters resolved_nets_, and Emit stages each half into its own driver slot.
// Were Classify to record only one, the net would never resolve, both halves
// would take the plain-store path and stomp each other last-write-wins.
void Lowerer::lower_cmos_switch(const PrimitiveInstanceSymbol& gi) {
    const auto conns = gi.getPortConnections();
    if (conns.size() != 4 || conns[0] == nullptr || conns[1] == nullptr || conns[2] == nullptr ||
        conns[3] == nullptr || conns[0]->kind != ExpressionKind::Assignment) {
        // slang has already diagnosed a malformed terminal list.
        internal_error("internal: malformed cmos/rcmos terminal list");
    }
    const Expression& left = conns[0]->as<AssignmentExpression>().left();
    if (cur_pass_ == Pass::Classify) {
        // Twice, deliberately: the two halves overlap on the same region, which
        // is what marks the net resolved.
        record_net_driver(left);
        record_net_driver(left);
        note_mos_switch(gi);
        return;
    }
    if (cur_pass_ != Pass::Emit) {
        return;
    }
    check_mos_switch_strength(gi, left);
    const TimingControl* cmos_delay_tc = gi.getDelay();
    const Expression*    cmos_delay    = cmos_delay_tc != nullptr ? single_delay_expr(*cmos_delay_tc) : nullptr;
    if (cmos_delay_tc != nullptr && cmos_delay == nullptr) {
        // TODO: cmos/rcmos rise/fall/turn-off delay triples #(a,b,c) (LRM 28.16)
        // — needs the per-transition delay selection Clotho has no
        // representation for. A single #d is lowered onto each half below.
        unsupported(E(194), "gate rise/fall/turn-off delays (#(a,b,c)) are not supported");
    }
    const std::optional<ir::Signal> net = driver_net_of(left);
    if (!net) {
        // Classify records two drivers for every cmos rooted at a net, so a
        // net output is resolved by construction. Anything else (a variable
        // output, an interface modport proxy record_net_driver skips) would
        // silently lose one half, so it fails instead.
        // TODO: cmos/rcmos driving something other than a plain net.
        unsupported(E(215), "cmos/rcmos output must be a net");
    }
    const uint16_t      gate_strength = pack_strength(gi.getDriveStrength());
    const ir::SourceLoc l             = to_source_loc(gi.location);
    // Terminals are (output, data, ncontrol, pcontrol).
    const GateInput data  = lower_gate_input(*conns[1], gi.name, 0);
    const GateInput nctrl = lower_gate_input(*conns[2], gi.name, 1);
    const GateInput pctrl = lower_gate_input(*conns[3], gi.name, 2);
    // Each half is an independent driver slot. The n-channel half conducts on
    // ncontrol == 1, the p-channel half on pcontrol == 0; neither inverts, and
    // both pass a z data input through as z. A `cmos #d` delay lands on each
    // half's own slot store: LRM 28.9's decomposition gives the two halves the
    // device's delay, and both fold to the same output timing as one delayed
    // device (confirmed against iverilog 13: `cmos #5` and `nmos #5` + `pmos #5`
    // produce identical waveforms).
    const auto emit_half = [&](TriGate tg, const GateInput& ctrl) {
        hir::Builder               b(module_, this);
        std::vector<ir::WaitEvent> wait_events;
        const ir::Index            folded = gate_tristate_value(tg, data, ctrl, wait_events, b, l, /*pass_z=*/true);
        const ir::Index            val    = gate_output_value(left, folded, b, l);
        emit_gate_resolved_driver(left, *net, val, std::move(wait_events), b, l, gate_strength, cmos_delay);
    };
    emit_half(TriGate{ .active_high = true, .invert = false }, nctrl);
    emit_half(TriGate{ .active_high = false, .invert = false }, pctrl);
}

// Record that `lhs` is driven at a weak strength: every net it writes, as
// record_net_driver finds them.
void Lowerer::note_weak_driver(const Expression& lhs) {
    const auto note = [&](const Expression& place) {
        const ValueSymbol* root = lvalue_root(place);
        if (root != nullptr && canonical_value_symbol(*root).kind == SymbolKind::Net) {
            weak_driven_nets_.insert(static_cast<uint32_t>(signal_of(canonical_value_symbol(*root))));
        }
    };
    for_each_target(lhs, note, [](const Expression&) {});
}

// What a MOS switch instance (nmos, pmos, cmos and their resistive forms) drives
// and reads, or nullopt for any other primitive or a terminal that is not a net.
std::optional<Lowerer::MosSwitch> Lowerer::mos_switch_info(const PrimitiveInstanceSymbol& gi) {
    const std::string_view name = gi.primitiveType.name;
    const bool             cmos = name == "cmos" || name == "rcmos";
    if (!cmos && !mos_switch_of(name)) {
        return std::nullopt;
    }
    const auto conns = gi.getPortConnections();
    if (conns.size() < 2 || conns[0] == nullptr || conns[1] == nullptr ||
        conns[0]->kind != ExpressionKind::Assignment) {
        return std::nullopt; // slang has diagnosed the terminal list
    }
    const ValueSymbol* root = lvalue_root(conns[0]->as<AssignmentExpression>().left());
    if (root == nullptr || canonical_value_symbol(*root).kind != SymbolKind::Net) {
        return std::nullopt;
    }
    MosSwitch sw{ .out         = signal_of(canonical_value_symbol(*root)),
                  .data        = std::nullopt,
                  .data_opaque = false,
                  .resistive   = name.starts_with('r'),
                  .drivers     = cmos ? 2u : 1u };
    // A data input that is a net bit passes that net's strength; a constant, a
    // variable or an expression is a strong driver. A net reached some other way
    // (an element of a net array) is lowered as an expression, so its strength is
    // not known here.
    if (const auto term = gate_static_term(*conns[1], Fold::Runtime)) {
        if (module_.signal(term->sig).is_net) {
            sw.data = term->sig;
        }
    } else if (const ValueSymbol* in = lvalue_root(*conns[1]);
               in != nullptr && canonical_value_symbol(*in).kind == SymbolKind::Net) {
        sw.data_opaque = true;
    }

    return sw;
}

void Lowerer::note_mos_switch(const PrimitiveInstanceSymbol& gi) {
    if (const std::optional<MosSwitch> sw = mos_switch_info(gi)) {
        mos_switches_.push_back(*sw);
        mos_strength_.reset();
    }
}

// The strength levels each recorded switch can drive, by propagation to a fixed
// point over the switches (a switch's output feeds the next one's data input).
//
// A net's levels, as seen by a switch reading it:
//  - any level, when some driver of it can be weak (weak_driven_nets_) or it has a
//    tri0 / tri1 pull: the strength then depends on which driver is active;
//  - otherwise strong, when it has a driver that is not a switch (every such
//    driver is strong or supply, which a switch treats alike), a supply pull or
//    no driver at all, plus what each switch driving it can output.
// A switch outputs the pass or the reduction of its input's levels; its input is
// strong when it is not a net.
const Lowerer::MosStrength& Lowerer::mos_strength() {
    if (mos_strength_) {
        return *mos_strength_;
    }
    MosStrength  r;
    const size_t n = mos_switches_.size();
    r.levels.assign(n, 0);
    ankerl::unordered_dense::map<uint32_t, std::vector<uint32_t>> readers; // data net -> switches
    for (uint32_t i = 0; i < n; ++i) {
        r.by_out[static_cast<uint32_t>(mos_switches_[i].out)].push_back(i);
        if (mos_switches_[i].data) {
            readers[static_cast<uint32_t>(*mos_switches_[i].data)].push_back(i);
        }
    }
    const auto net_levels = [&](uint32_t net) -> uint8_t {
        if (weak_driven_nets_.contains(net)) {
            return kAnyLevel;
        }
        const auto pull = net_pull_.find(net);
        if (pull != net_pull_.end() && pull->second.strength < 4) {
            return kAnyLevel;
        }
        uint8_t  levels      = 0;
        uint32_t switch_drvs = 0;
        if (const auto it = r.by_out.find(net); it != r.by_out.end()) {
            for (const uint32_t i : it->second) {
                levels |= r.levels[i];
                switch_drvs += mos_switches_[i].drivers;
            }
        }
        const auto   driven = net_driven_.find(net);
        const size_t total  = driven != net_driven_.end() ? driven->second.size() : 0;
        if (total > switch_drvs || total == 0 || pull != net_pull_.end()) {
            levels |= kStrong;
        }

        return levels;
    };

    // A worklist: a switch is revisited when a switch driving its data net grew.
    // Each switch's level set only gains bits (at most six), so the number of
    // visits is bounded by the switch count plus six per reader edge.
    std::vector<uint32_t> work;
    std::vector<bool>     queued(n, true);
    size_t                edges = 0;
    for (const auto& [net, rs] : readers) {
        edges += rs.size();
    }
    work.reserve(n);
    for (uint32_t i = n; i-- > 0;) {
        work.push_back(i);
    }
    size_t budget = n + 6 * edges + 1;
    while (!work.empty()) {
        assert(budget > 0 && "MOS strength propagation did not converge");
        --budget;
        const uint32_t i = work.back();
        work.pop_back();
        queued[i]           = false;
        const MosSwitch& sw = mos_switches_[i];
        const uint8_t in = sw.data_opaque ? kAnyLevel : sw.data ? net_levels(static_cast<uint32_t>(*sw.data)) : kStrong;
        const uint8_t out = sw.resistive ? mos_reduce_levels(in) : mos_pass_levels(in);
        if ((r.levels[i] | out) == r.levels[i]) {
            continue;
        }
        r.levels[i] |= out;
        if (const auto it = readers.find(static_cast<uint32_t>(sw.out)); it != readers.end()) {
            for (const uint32_t j : it->second) {
                if (!queued[j]) {
                    queued[j] = true;
                    work.push_back(j);
                }
            }
        }
    }
    mos_strength_ = std::move(r);

    return *mos_strength_;
}

// The Emit-time verdict for one MOS switch whose output is `out_left`. Clotho
// drives every switch strong (see the block comment in Lowerer.h), which is exact
// when nothing the switch's strength could be compared with is there:
//  - the output net is not resolved: the switch alone drives it and no pull does;
//  - the switch is the only driver of its net and the net has no weak pull;
//  - every switch on the net outputs exactly strong: it orders against any other
//    driver or pull as strong does;
//  - every driver is a switch outputting the same single level and no weak pull
//    competes: the whole net shifts by one step and orders as it did.
// Anything else is refused instead of resolved wrongly.
// TODO: carry a strength with a net's value (LRM 28.13, 28.14).
void Lowerer::check_mos_switch_strength(const PrimitiveInstanceSymbol& gi, const Expression& out_left) {
    const std::optional<MosSwitch>  sw  = mos_switch_info(gi);
    const std::optional<ir::Signal> net = resolved_net_of(out_left);
    if (!sw || !net) {
        return;
    }
    const MosStrength& st     = mos_strength();
    const auto         net_u  = static_cast<uint32_t>(*net);
    const auto         on_net = st.by_out.find(net_u);
    if (on_net == st.by_out.end()) {
        return;
    }
    uint32_t switch_drvs = 0;
    bool     all_strong  = true;
    bool     uniform     = true;
    for (const uint32_t i : on_net->second) {
        switch_drvs += mos_switches_[i].drivers;
        all_strong = all_strong && st.levels[i] == kStrong;
        uniform    = uniform && st.levels[i] == st.levels[on_net->second.front()] && std::has_single_bit(st.levels[i]);
    }
    const auto   driven    = net_driven_.find(net_u);
    const size_t total     = driven != net_driven_.end() ? driven->second.size() : 0;
    const auto   pull      = net_pull_.find(net_u);
    const bool   weak_pull = pull != net_pull_.end() && pull->second.strength < 4;
    const bool   others    = total > switch_drvs;
    if (all_strong || (!others && !weak_pull && (on_net->second.size() == 1 || uniform))) {
        return;
    }
    unsupported(
      E(216),
      "MOS switch '" + std::string(gi.primitiveType.name) +
        "' shares its output net with another driver or a pull, and its output strength is not known to order "
        "like strong there (LRM 28.13: it passes its data input's strength; LRM 28.14: a resistive switch "
        "reduces it), which is not supported: Clotho has no strength on a net value");
}

void Lowerer::lower_gate(const PrimitiveInstanceSymbol& gi) {
    const PrimitiveSymbol& prim  = gi.primitiveType;
    const auto             conns = gi.getPortConnections();
    const bool             pull  = prim.name == "pullup" || prim.name == "pulldown";
    const bool             cmos  = prim.name == "cmos" || prim.name == "rcmos";
    const auto             op    = gate_op_of(prim.name);
    const auto             tri   = tristate_gate_of(prim.name);
    const auto             mos   = mos_switch_of(prim.name);
    const bool             supported_kind =
      prim.primitiveKind == PrimitiveSymbol::NInput || prim.primitiveKind == PrimitiveSymbol::NOutput;
    if (!pull && !cmos && !tri && !mos && (!op || !supported_kind)) {
        // TODO: bidirectional pass switches (tran, rtran, tranif0, tranif1,
        // rtranif0, rtranif1 — LRM 28.8) and user-defined primitives.
        // Conditional bidirectional conduction has no representation in the
        // one-pass driver-slot fold. Note that slang classifies only tran,
        // tranif0 and tranif1 as BiDiSwitch — rtran and rtranif0/rtranif1 are
        // Fixed — so this family must be recognized by name, not by kind.
        unsupported(E(217), "gate primitive '" + std::string(prim.name) + "' is not supported");
    }
    // The output terminals: all but the last of a buf/not, else terminal 0.
    const bool n_output    = prim.primitiveKind == PrimitiveSymbol::NOutput;
    const auto output_span = conns.first(n_output && conns.size() > 1 ? conns.size() - 1
                                                                      : std::min<size_t>(1, conns.size()));
    if (cur_pass_ == Pass::Emit) {
        // A pull source is exempt from the 1-bit rule: LRM 28.10 puts its value "on the nets
        // connected in its terminal list", of any width. 4.9.6, which speaks of every
        // primitive output terminal, reads the other way.
        for (const Expression* out : output_span) {
            if (out == nullptr || out->kind != ExpressionKind::Assignment) {
                continue;
            }
            const Expression& left = out->as<AssignmentExpression>().left();
            if (!pull) {
                check_gate_output_width(left);
            }
        }
    }
    if (pull) {
        lower_pull_source(gi, prim.name == "pullup");
        return;
    }
    // LRM 28.9 makes cmos/rcmos two drivers on one net, so it needs its own
    // two-pass path rather than the single-output loop below.
    if (cmos) {
        lower_cmos_switch(gi);
        return;
    }
    const TimingControl* gate_delay_tc = gi.getDelay();
    const Expression*    gate_delay    = gate_delay_tc != nullptr ? single_delay_expr(*gate_delay_tc) : nullptr;
    if (gate_delay_tc != nullptr && gate_delay == nullptr) {
        // TODO: gate rise/fall/turn-off delay triples #(a,b,c) (LRM 28.16) —
        // needs the per-transition delay selection Clotho has no representation
        // for. A single #d or #(d) delay is lowered below.
        unsupported(E(194), "gate rise/fall/turn-off delays (#(a,b,c)) are not supported");
    }
    const uint16_t gate_strength = pack_strength(gi.getDriveStrength());

    if (conns.size() < 2) {
        // slang has already diagnosed a malformed terminal list.
        internal_error("internal: malformed gate terminal list");
    }

    // NInput: terminal 0 is the output, the rest are inputs. NOutput (buf /
    // not): the last terminal is the input, the rest are outputs — one
    // independent process per output terminal. Fixed tri-state (bufif/notif)
    // and MOS switch (nmos/pmos/rnmos/rpmos): terminal 0 is the output,
    // terminals 1..2 are the data and control inputs.
    const auto input_span = n_output ? conns.subspan(conns.size() - 1) : conns.subspan(1);

    if (cur_pass_ == Pass::Classify) {
        // Record each output terminal as a continuous driver so a gate that
        // shares a net with another driver is detected (and rejected in Emit
        // until gate outputs join resolution).
        for (const Expression* out : output_span) {
            if (out->kind == ExpressionKind::Assignment) {
                record_net_driver(out->as<AssignmentExpression>().left());
                if (strength_may_be_weak(gate_strength)) {
                    note_weak_driver(out->as<AssignmentExpression>().left());
                }
            }
        }
        if (mos) {
            note_mos_switch(gi);
        }
        return;
    }
    if (mos) {
        check_mos_switch_strength(gi, output_span[0]->as<AssignmentExpression>().left());
    }
    std::vector<GateInput> inputs;
    inputs.reserve(input_span.size());
    for (size_t i = 0; i < input_span.size(); ++i) {
        inputs.push_back(lower_gate_input(*input_span[i], gi.name, static_cast<uint32_t>(i)));
    }

    const ir::SourceLoc loc = to_source_loc(gi.location);
    for (const Expression* out : output_span) {
        // A gate output is always an AssignmentExpression (lower_gate_output
        // enforces this); its left() is the driven lvalue. When that lvalue is
        // a multiply-driven net, stage into a per-driver slot so the net's
        // resolver folds it against the other drivers, else store directly.
        const Expression& left = out->as<AssignmentExpression>().left();

        // Fold the gate value into this output's own builder / process (a
        // tri-state gate drives Z, so it never forces z to x like the
        // combinational fold does).
        hir::Builder               b(module_, this);
        std::vector<ir::WaitEvent> wait_events;
        const ir::Index            folded =
          mos   ? gate_tristate_value(*mos, inputs[0], inputs[1], wait_events, b, loc, /*pass_z=*/true)
          : tri ? gate_tristate_value(*tri, inputs[0], inputs[1], wait_events, b, loc)
                : gate_folded_value(*op, inputs, wait_events, b, loc);
        const ir::Index val = gate_output_value(left, folded, b, loc);

        if (const std::optional<ir::Signal> net = driver_net_of(left)) {
            // A gate delay on a driver of a resolved net is PER DRIVER (LRM
            // 28.16): this gate's own contribution transitions inertially and
            // the resolver re-runs when the slot lands, so it rides the slot
            // store rather than the resolved net.
            emit_gate_resolved_driver(left, *net, val, std::move(wait_events), b, loc, gate_strength, gate_delay);
        } else {
            const GateTerm output = lower_gate_output(*out);
            emit_gate_as_process(left, output, val, std::move(wait_events), b, loc, gate_delay);
        }
    }
}

// lvalue for bit `bit` of `sig`: direct for a 1-bit signal, BitSelect for a
// bit of a wider packed signal. Shared by gate input loads and output stores.
ir::Place Lowerer::gate_bit_lvalue(ir::Signal sig, uint32_t bit, hir::Builder& b, ir::SourceLoc l) {
    ir::Place s = b.signal(sig, l);
    if (module_.pool.layout(module_.signal(sig).type).width == 1) {
        return s;
    }
    const ir::Ref u32 = make_int_type(32, false);
    return b.bit_select(s, b.constant(module_.pool.put_int(u32, bit), l), l);
}

// Adapt a gate's folded output to the domain of the terminal it drives. Every
// gate folds its output as 1-bit logic (LRM 28.4 Table 28-1 and friends are
// defined over 0/1/x/z). A 2-state variable, which LRM 10.3.2 allows exactly one
// primitive output to drive (`bit q; and (q, a, b);`), converts x and z to 0
// (LRM 6.11.2). A net "is composed entirely of 4-state bits" (LRM 6.7.1), a
// member declared `bit` included, and a primitive terminal connects to it with no
// intervening process (LRM 4.9.6), so what a gate drives there is not converted:
// only reading the member converts.
ir::Index Lowerer::gate_output_value(const Expression& left, ir::Index val, hir::Builder& b, ir::SourceLoc l) {
    const ValueSymbol* root = lvalue_root(left);
    if (left.type->isFourState() || (root != nullptr && canonical_value_symbol(*root).kind == SymbolKind::Net)) {
        return val;
    }
    return b.convert(val, make_int_type(1, /*is_four=*/false), false, l);
}

// Materialize one gate input terminal as its 1-bit logic value: a load of the
// input signal bit, or a folded constant. Pool VPI encoding: val=may,
// xz=may&~must (bytes: val-plane then xz-plane); an X const code is (val=1,
// xz=1). `pass_z` selects the MOS pass-switch reading of a constant z
// terminal, which stays z (LRM Table 28-6); every other gate reads z as x
// (LRM Table 28-3).
ir::Index Lowerer::gate_input_value(const GateInput& in, hir::Builder& b, ir::SourceLoc l, bool pass_z) {
    const ir::Ref logic1 = module_.pool.logic_type;
    if (!in.is_const) {
        // The terminal is 1-bit logic (LRM 28.3.1), so a 2-state signal bit is
        // widened to the 4-state domain the gate's operators work in.
        const ir::Index v = b.load(gate_bit_lvalue(in.sig, in.bit, b, l), l);
        return b.convert(v, logic1, false, l);
    }
    switch (in.const_code & 3) {
        case 0b00:
            return b.constant(module_.pool.put_int(logic1, 0), l);
        case 0b11:
            return b.constant(module_.pool.put_int(logic1, 1), l);
        case 0b01:
            if (pass_z) {
                return b.constant(z_constant_ref(1), l);
            }
            break;
        default:
            break;
    }
    const uint8_t xbytes[2] = { 0x01, 0x01 };

    return b.constant(module_.pool.put_value(logic1, { xbytes, 2 }), l);
}

// Collect the any-change sensitivity over a gate's unique non-const input
// signals into `wait_events`.
void Lowerer::collect_gate_sensitivity(std::span<const GateInput> inputs, std::vector<ir::WaitEvent>& wait_events) {
    ankerl::unordered_dense::set<uint32_t> seen;
    for (const GateInput& in : inputs) {
        if (!in.is_const && seen.insert(static_cast<uint32_t>(in.sig)).second) {
            wait_events.push_back(ir::WaitEvent{ .signal = in.sig, .edge = ir::Edge::Any });
        }
    }
}

// Fold the gate inputs with its binary operation into a 1-bit logic value and
// collect the any-change sensitivity over the non-const input signals (into
// `wait_events`). Shared by the direct-store path (emit_gate_as_process) and
// the resolved-net driver path (emit_gate_resolved_driver).
ir::Index Lowerer::gate_folded_value(GateOp                      op,
                                     std::span<const GateInput>  inputs,
                                     std::vector<ir::WaitEvent>& wait_events,
                                     hir::Builder&               b,
                                     ir::SourceLoc               l) {
    const ir::Ref logic1 = module_.pool.logic_type;

    std::optional<ir::Index> acc;
    const hir::Inst::Tag     fold = gate_fold_tag(op);
    for (const GateInput& in : inputs) {
        const ir::Index val = gate_input_value(in, b, l);
        acc                 = acc ? b.binary(fold, *acc, val, l) : val;
    }
    if (!acc) {
        // 0-input degenerate gate: output X.
        const uint8_t xbytes[2] = { 0x01, 0x01 };
        acc                     = b.constant(module_.pool.put_value(logic1, { xbytes, 2 }), l);
    }
    if (gate_inverted(op)) {
        acc = b.unary(hir::Inst::Tag::Bnot, *acc, l);
    } else if (inputs.size() == 1) {
        // A gate primitive never outputs z: a z input is treated as x (LRM
        // Table 28-3). Multi-input folds (Band/Bor/Bxor) and the inverting
        // Bnot already clear the z plane, but a single-input non-inverting
        // buf/and passes the loaded value through unchanged — so its z plane
        // survives and the resolver would mistake the driver for undriven.
        // AND with 1 forces z to x (a no-op the z-elision pass removes when
        // the input provably carries no z).
        acc = b.binary(hir::Inst::Tag::Band, *acc, b.constant(module_.pool.put_int(logic1, 1), l), l);
    }

    collect_gate_sensitivity(inputs, wait_events);
    return b.convert(*acc, logic1, false, l);
}

// Lower a three-state gate (bufif/notif, LRM 28.6, Table 28-5) or a MOS pass
// switch (nmos/pmos/rnmos/rpmos, LRM 28.7, Table 28-6) to its 1-bit output
// value. When the control is at the active level the data passes (buf) or
// inverts (notif) to the output; at the inactive level the output is high-Z;
// an x/z control yields X. The LRM's weak L/H results for an x/z control
// (0-or-z, 1-or-z) collapse to X here: Clotho has no value-strength model,
// matching iverilog on a plain wire (docs/LRM_NOTES.md, note 37).
//
// `pass_z` is the entire difference between Table 28-5 and Table 28-6. A
// bufif reads a z data bit as x (the Band-with-1 / Bnot clears the z plane),
// but a MOS switch is a pass device and never manufactures an x from a
// floating input, so a definite z data bit reaches the output as z for every
// control value. Keeping the z plane and pre-empting on `data === z` gives
// Table 28-6's DATA=z row exactly and leaves every other cell identical.
ir::Index Lowerer::gate_tristate_value(TriGate                     tg,
                                       const GateInput&            data,
                                       const GateInput&            ctrl,
                                       std::vector<ir::WaitEvent>& wait_events,
                                       hir::Builder&               b,
                                       ir::SourceLoc               l,
                                       bool                        pass_z) {
    const ir::Ref   logic1    = module_.pool.logic_type;
    const ir::Index one       = b.constant(module_.pool.put_int(logic1, 1), l);
    const ir::Index zero      = b.constant(module_.pool.put_int(logic1, 0), l);
    const uint8_t   xbytes[2] = { 0x01, 0x01 };
    const ir::Index x_const   = b.constant(module_.pool.put_value(logic1, { xbytes, 2 }), l);
    const ir::Index z_const   = b.constant(z_constant_ref(1), l);

    const ir::Index data_v = gate_input_value(data, b, l, pass_z);
    const ir::Index ctrl_v = gate_input_value(ctrl, b, l);
    // The Band-with-1 exists only to clear the data's z plane; a pass switch
    // keeps that plane instead.
    const ir::Index passed = tg.invert ? b.unary(hir::Inst::Tag::Bnot, data_v, l)
                             : pass_z  ? data_v
                                       : b.binary(hir::Inst::Tag::Band, data_v, one, l);
    // Definite (===) tests: control exactly at the active / inactive level.
    const ir::Index active_lvl   = tg.active_high ? one : zero;
    const ir::Index inactive_lvl = tg.active_high ? zero : one;
    const ir::Index is_active    = b.binary(hir::Inst::Tag::CaseEq, ctrl_v, active_lvl, l);
    const ir::Index is_inactive  = b.binary(hir::Inst::Tag::CaseEq, ctrl_v, inactive_lvl, l);
    // active -> passed data; else inactive -> Z; else (control x/z) -> X.
    const ir::Index inner  = b.select(is_inactive, z_const, x_const, l);
    ir::Index       result = b.select(is_active, passed, inner, l);
    if (pass_z) {
        // A floating data input leaves the output floating for every control
        // value, which is Table 28-6's all-z DATA=z row.
        const ir::Index data_is_z = b.binary(hir::Inst::Tag::CaseEq, data_v, z_const, l);
        result                    = b.select(data_is_z, z_const, result, l);
    }

    collect_gate_sensitivity(std::array<GateInput, 2>{ data, ctrl }, wait_events);
    return b.convert(result, logic1, false, l);
}

// Lower one gate output as a continuous-assign process: store the pre-folded
// 1-bit value `val` to the output bit, subscribing to `wait_events`. A non-null
// `delay_expr` (`and #d (...)`, LRM 28.16) delays it as a delayed continuous assignment is.
void Lowerer::emit_gate_as_process(const Expression&          left,
                                   GateTerm                   output,
                                   ir::Index                  val,
                                   std::vector<ir::WaitEvent> wait_events,
                                   hir::Builder&              b,
                                   ir::SourceLoc              l,
                                   const Expression*          delay_expr) {
    // A 2-state variable's value arrives 2-state (gate_output_value); bring it to the
    // domain of the storage.
    const bool four = module_.pool.layout(module_.signal(output.sig).type).domain == ir::Domain::Four;
    val             = b.convert(val, make_int_type(1, four), false, l);
    if (delay_expr != nullptr) {
        add_delayed_driver(
          { .lvalue = &left,
            .type   = left.type.get(),
            .whole  = module_.pool.layout(module_.signal(output.sig).type).width == 1,
            .bind =
              [&](hir::Builder& tb) { return AssignTarget{ &left, gate_bit_lvalue(output.sig, output.bit, tb, l) }; },
            .at = l },
          DrivenValue{ b, val, std::move(wait_events) },
          *delay_expr,
          l);
        return;
    }
    b.write(gate_bit_lvalue(output.sig, output.bit, b, l), val, l);
    add_continuous_process(std::move(wait_events), l, b);
}

// Lower one gate output that drives a multiply-driven (resolved) net: stage the
// pre-folded 1-bit value `val` into this driver's own slot (whole net, or a
// constant sub-range with a Z background) so the net's resolver folds it
// against the other drivers — exactly like a resolved continuous assign
// (emit_resolved_driver). `left` is the output lvalue, and the slot is net-typed,
// hence 4-state (LRM 6.7.1), so it can hold the Z
// background a partial driver needs. A non-null `delay_expr` (`buf #d`, LRM
// 28.16) makes that slot store inertial, delaying this gate's own contribution
// ahead of resolution.
void Lowerer::emit_gate_resolved_driver(const Expression&          left,
                                        ir::Signal                 net,
                                        ir::Index                  val,
                                        std::vector<ir::WaitEvent> wait_events,
                                        hir::Builder&              b,
                                        ir::SourceLoc              l,
                                        uint16_t                   strength,
                                        const Expression*          delay_expr) {
    const ir::Index  slot_val = build_driver_slot_value(net, left, val, b, l);
    const ir::Signal slot     = driver_slot(net, left, l, strength);
    store_driver_slot(net, &left, slot, slot_val, delay_expr, b, l);
    add_continuous_process(std::move(wait_events), l, b);
}

} // namespace clotho::lower
