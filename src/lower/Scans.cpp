// AST pre-scans and helpers that run before or beside the Lowerer.

#include "lower/Lowerer.h"

#include <slang/syntax/SyntaxVisitor.h>
#include <slang/text/CharInfo.h>

namespace clotho::lower {

// Resolve an interface modport-port proxy to the interface instance's own
// storage symbol. A modport (LRM 25.5) exposes each interface signal through a
// distinct ModportPortSymbol whose `internalSymbol` is the underlying interface
// VariableSymbol/NetSymbol; a plain interface-port (`m(bus w); w.sig`) or direct
// hierarchical reference to the same signal already binds to that underlying
// symbol. Keying every reference on the canonical symbol makes interface storage
// shared for free — a modport read, a plain-port read, and a direct hierarchical
// read all map to one ir::Signal, with no cross-boundary copy process. The loop
// handles a modport re-exported through a nested interface's modport.
const ValueSymbol& canonical_value_symbol(const ValueSymbol& sym) {
    const ValueSymbol* cur = &sym;
    while (cur->kind == SymbolKind::ModportPort) {
        const ModportPortSymbol& mp   = cur->as<ModportPortSymbol>();
        const ValueSymbol*       next = nullptr;
        if (mp.internalSymbol != nullptr) {
            next = mp.internalSymbol->as_if<ValueSymbol>();
        } else if (const Expression* conn = mp.getConnectionExpr()) {
            // A modport expression port (`.name(expr)`, LRM 25.5.3): the port
            // maps to an explicit expression, not a direct internal symbol. A
            // plain rename (`.clean(raw)`) wraps a single whole signal that
            // shares storage, so follow it; a structural expression
            // (part-select / concat) maps to a bit sub-range with no single
            // canonical symbol and is rejected loudly in signal_of.
            if (conn->kind == ExpressionKind::NamedValue || conn->kind == ExpressionKind::HierarchicalValue) {
                next = &conn->as<ValueExpressionBase>().symbol;
            }
        }
        if (next == nullptr) {
            break;
        }
        cur = next;
    }
    return *cur;
}

// Femtoseconds in one unit of a time-scale value. Magnitude is 1/10/100 and the
// unit is a power-of-ten fraction of a second, so the result is a power of ten.
uint64_t tsv_to_fs(slang::TimeScaleValue v) {
    uint64_t fs_per_unit = 1;
    switch (v.unit) {
        case slang::TimeUnit::Femtoseconds:
            fs_per_unit = 1ULL;
            break;
        case slang::TimeUnit::Picoseconds:
            fs_per_unit = 1'000ULL;
            break;
        case slang::TimeUnit::Nanoseconds:
            fs_per_unit = 1'000'000ULL;
            break;
        case slang::TimeUnit::Microseconds:
            fs_per_unit = 1'000'000'000ULL;
            break;
        case slang::TimeUnit::Milliseconds:
            fs_per_unit = 1'000'000'000'000ULL;
            break;
        case slang::TimeUnit::Seconds:
            fs_per_unit = 1'000'000'000'000'000ULL;
            break;
    }

    return static_cast<uint64_t>(v.magnitude) * fs_per_unit;
}

const Expression* single_delay_expr(const TimingControl& tc) {
    switch (tc.kind) {
        case TimingControlKind::Delay:
            return &tc.as<DelayControl>().expr;
        case TimingControlKind::Delay3: {
            const auto& d = tc.as<Delay3Control>();
            return d.expr2 == nullptr && d.expr3 == nullptr ? &d.expr1 : nullptr;
        }
        default:
            return nullptr;
    }
}

// True iff `tc` is a real-valued `#delay` (LRM 3.14): a single delay value, `#d` or
// `#(d)`, whose amount expression is floating. A rise/fall/turn-off selection of two or
// three values is rejected at lowering regardless, so a real one there needs no tick
// handling.
bool delay_is_real(const TimingControl* tc) {
    if (tc == nullptr) {
        return false;
    }
    const Expression* amount = single_delay_expr(*tc);
    return amount != nullptr && amount->type->isFloating();
}

void RealDelayFinder::handle(const slang::ast::TimedStatement& s) {
    if (delay_is_real(&s.timing)) {
        found = true;
    }
    visitDefault(s);
}

void RealDelayFinder::handle(const slang::ast::AssignmentExpression& a) {
    if (delay_is_real(a.timingControl)) {
        found = true;
    }
    visitDefault(a);
}

// True iff a subroutine's own body holds a real delay. A bodyless subroutine (a
// DPI import, an extern prototype, slang's built-in `std` methods) has no
// statement to bind, so it is skipped rather than forced.
bool subroutine_has_real_delay(const SubroutineSymbol& sub) {
    if (sub.flags.has(MethodFlags::DPIImport) || sub.flags.has(MethodFlags::Pure) || sub.getSyntax() == nullptr) {
        return false;
    }
    RealDelayFinder f;
    sub.getBody().visit(f);
    return f.found;
}

// The class INSTANCE property an expression names, or null when the expression is
// not a plain reference to one. Shared by the two type-specific resolvers below.
//
// `@p` inside a method (an implicit-`this` reference, so a NamedValue) and
// `@(obj.p)` (a MemberAccess) are the two shapes. Excluded on purpose:
//
//   - a STATIC property, which has persistent module-signal storage of its own
//     (declare_static_prop) and already resolves through event_signal;
//   - an EVENT property is admitted by NEITHER type-specific resolver below (an
//     event type is neither integral nor a container) and needs no notifier: the
//     property IS an object with a waiter list, the very one `-> e` fires. The
//     wait side parks on that object instead -- `@(obj.e)` and a bare `@e` in a
//     method through event_wait_needs_handle, a `wait` condition reading one
//     through ClassPropReadScan::event_props.
const slang::ast::ClassPropertySymbol* instance_class_prop(const Expression& e) {
    const slang::ast::Symbol* member = nullptr;
    if (e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue) {
        member = &e.as<ValueExpressionBase>().symbol;
    } else if (e.kind == ExpressionKind::MemberAccess) {
        const auto& ma = e.as<MemberAccessExpression>();
        // A virtual-interface member is a signal in some instance, not a property;
        // it has its own per-(member, edge) waiter head (LRM 25.9).
        if (ma.value().type->getCanonicalType().isVirtualInterface()) {
            return nullptr;
        }
        member = &ma.member;
    } else {
        return nullptr;
    }
    const auto* prop = member->as_if<slang::ast::ClassPropertySymbol>();
    if (prop == nullptr || prop->lifetime == slang::ast::VariableLifetime::Static) {
        return nullptr;
    }
    return prop;
}

// The three container kinds whose mutation surface a change notifier covers: a
// queue (LRM 7.10), an associative array (7.8) and a dynamic array (7.5). Tested
// in that order because slang answers isDynamicallySizedArray() for an
// associative array too (foreach_dim_ref was bitten by exactly that).
//
// A FIXED unpacked array is deliberately absent: its extent never changes, so it has
// no mutation op, and every write to one is an element store. It is an aggregate
// (is_notified_aggregate).
bool is_notified_container(const slang::ast::Type& ty) {
    return ty.isQueue() || ty.isAssociativeArray() || ty.isDynamicallySizedArray();
}

// The aggregates whose members one any-change notifier covers: an unpacked struct, an
// unpacked union and a FIXED unpacked array. The property is one variable, and LRM
// 9.4.2.2 adds a variable the statement reads, not a member of it, so a change
// anywhere in it wakes. A store to a leaf or an element classifies its own old -> new
// transition, as a scalar property's does, and fires the property's notifier; a copy
// over the whole of it, and a mutation of a container inside it, fire it too. There is no
// edge notifier: an edge is the least significant bit of an expression (LRM 9.4.2),
// which an aggregate has none of, and `@` over a whole aggregate is no legal event
// expression (9.4.2: "Event expressions shall return singular values").
//
// An event member is no value a wait or `@*` reads, so a trigger fires nothing; the
// member's own stores (its non-event siblings') do.
bool is_notified_aggregate(const slang::ast::Type& ty) {
    return ty.isUnpackedStruct() || ty.isUnpackedUnion() || (ty.isUnpackedArray() && !is_notified_container(ty));
}

PropNotify prop_notify_kind(const slang::ast::Type& ty) {
    if (ty.isString()) {
        return PropNotify::String;
    }
    if (ty.isEvent()) {
        // Excluded deliberately: `@(obj.ev)` parks on the event OBJECT the property
        // names (event_wait_needs_handle), which is what `-> obj.ev` fires, so a
        // notifier here would be a field nothing ever reads.
        return PropNotify::None;
    }
    if (ty.isIntegral() || ty.isFloating() || ty.isClass() || ty.isCHandle() ||
        ty.isVirtualInterface() || ty.isCovergroup()) {
        return PropNotify::Word;
    }
    return PropNotify::None;
}

// Whether `@(posedge p)` / `@(negedge p)` mean anything for this property's type.
//
// LRM 9.4.2 with Table 9-2 defines an edge as the LEAST SIGNIFICANT BIT of the
// expression moving through the 0 < x/z < 1 lattice. Only an integral value has
// such a bit: bit 0 of a heap pointer, of an IEEE-754 significand and of a
// string's first character are not logic levels, and the LRM assigns them none.
// So an edge control on any other notified type is refused rather than invented.
bool prop_has_edges(const slang::ast::Type& ty) {
    return ty.isIntegral();
}

// The property an `@` operand names (LRM 9.4.2), whose value one store can
// classify. A container property is excluded here on purpose and refused loudly in
// collect_wait_events_impl -- firing its mutation notifier from `@` would wake a
// process with no value change to observe.
const slang::ast::ClassPropertySymbol* waited_class_prop(const Expression& e) {
    const auto* prop = instance_class_prop(e);
    if (prop == nullptr ||
        prop_notify_kind(prop->getType().getCanonicalType()) == PropNotify::None) {
        return nullptr;
    }
    return prop;
}

// The CONTAINER property an expression names, whose notifier fires on mutation.
// Only a `wait` may park on one: LRM 9.4.3 re-tests the condition and parks
// again, so a fire that leaves it false costs one re-test, while a MISSED
// mutation is a permanent park.
const slang::ast::ClassPropertySymbol* waited_container_prop(const Expression& e) {
    const auto* prop = instance_class_prop(e);
    if (prop == nullptr || !is_notified_container(prop->getType().getCanonicalType())) {
        return nullptr;
    }
    return prop;
}

// The AGGREGATE property an expression names. Like a container's, its notifier is for a
// level-sensitive wait: it fires on a change anywhere in the property, and a wait
// re-tests its condition. See is_notified_aggregate.
const slang::ast::ClassPropertySymbol* waited_aggregate_prop(const Expression& e) {
    const auto* prop = instance_class_prop(e);
    if (prop == nullptr || !is_notified_aggregate(prop->getType().getCanonicalType())) {
        return nullptr;
    }
    return prop;
}

// Any of the three kinds: what a `wait` condition, or an inferred `@*`, can park on.
// The design-wide pre-pass and the wait lowering MUST agree on this set, so both call
// this and nothing else.
const slang::ast::ClassPropertySymbol* level_waited_prop(const Expression& e) {
    if (const auto* p = waited_class_prop(e); p != nullptr) {
        return p;
    }
    if (const auto* p = waited_container_prop(e); p != nullptr) {
        return p;
    }
    return waited_aggregate_prop(e);
}

bool event_term_reads_member(const Expression& e) {
    if (e.type->isEvent()) {
        return false;
    }
    if (reads_vif(e)) {
        return true;
    }
    ClassPropReadScan scan;
    e.visit(scan);
    return scan.any_prop;
}

bool reads_vif(const Expression& e) {
    struct Scan : slang::ast::ASTVisitor<Scan, slang::ast::VisitFlags::AllGood> {
        bool found = false;
        void handle(const MemberAccessExpression& ma) {
            found = found || ma.value().type->getCanonicalType().isVirtualInterface();
            visitDefault(ma);
        }
    };
    Scan scan;
    e.visit(scan);
    return scan.found;
}

bool is_vif_member(const Expression& e) {
    return e.kind == ExpressionKind::MemberAccess &&
           e.as<MemberAccessExpression>().value().type->getCanonicalType().isVirtualInterface();
}

bool lone_member_term(const Expression& e) {
    return !e.type->isEvent() &&
           (waited_class_prop(e) != nullptr || weak_get_call(e) != nullptr || is_vif_member(e));
}

bool event_expr_reads_heap(const Expression& e, const MethodOverrides& overrides) {
    if (e.type->isEvent() || lone_member_term(e)) {
        return false;
    }
    if (reads_vif(e)) {
        return true;
    }
    ClassPropReadScan props;
    e.visit(props);
    if (props.any_prop || !props.weak_gets.empty()) {
        return true;
    }
    if (e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue) {
        return false;
    }
    const CalleeReads called = callee_reads(e, overrides);
    return called.method_call || !called.props.empty() || !called.builtins.empty() || !called.vif.empty();
}

void event_terms(const TimingControl& tc, std::vector<const SignalEventControl*>& out) {
    switch (tc.kind) {
        case TimingControlKind::SignalEvent:
            out.push_back(&tc.as<SignalEventControl>());
            return;
        case TimingControlKind::EventList:
            for (const TimingControl* t : tc.as<EventListControl>().events) {
                event_terms(*t, out);
            }
            return;
        default:
            // An implicit @* names no term of its own, and no other control is a list member.
            return;
    }
}

static bool is_variable(const Expression& e) {
    return e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue;
}

// The same member through the same handle variable is one place whatever the variable
// holds. Any other pair of handle expressions (`vifs[i].a`, `get().a`) counts as two,
// which costs at most a second park; counting `v0.a` and `v1.a` as one parked on one
// instance only.
static bool same_place(const VifRead& a, const VifRead& b) {
    if (a.member != b.member || a.handle.from_this != b.handle.from_this || a.handle.path != b.handle.path) {
        return false;
    }
    const Expression* x = a.handle.base;
    const Expression* y = b.handle.base;
    return x == y || (x != nullptr && y != nullptr && is_variable(*x) && is_variable(*y) &&
                      &x->as<ValueExpressionBase>().symbol == &y->as<ValueExpressionBase>().symbol);
}

// The member a modport port stands for, else `m` itself.
static const slang::ast::Symbol* storage_member(const slang::ast::Symbol& m) {
    const auto* mp = m.as_if<slang::ast::ModportPortSymbol>();
    return mp != nullptr && mp->internalSymbol != nullptr ? mp->internalSymbol : &m;
}

// The members of interfaces that a write to `lhs` in `scope` changes.
static void note_vif_writes(const Expression&                                        lhs,
                            const CalleeScope&                                       scope,
                            ankerl::unordered_dense::set<const slang::ast::Symbol*>& out) {
    switch (lhs.kind) {
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue:
            if (const std::optional<VifRead> place = scope.bare_member(lhs.as<ValueExpressionBase>().symbol)) {
                out.insert(storage_member(*place->member));
            }
            break;
        case ExpressionKind::MemberAccess: {
            const auto& ma = lhs.as<MemberAccessExpression>();
            if (ma.value().type->getCanonicalType().isVirtualInterface()) {
                out.insert(storage_member(ma.member));
            } else {
                note_vif_writes(ma.value(), scope, out);
            }
            break;
        }
        case ExpressionKind::ElementSelect:
            note_vif_writes(lhs.as<ElementSelectExpression>().value(), scope, out);
            break;
        case ExpressionKind::RangeSelect:
            note_vif_writes(lhs.as<RangeSelectExpression>().value(), scope, out);
            break;
        case ExpressionKind::Concatenation:
            for (const Expression* op : lhs.as<ConcatenationExpression>().operands()) {
                note_vif_writes(*op, scope, out);
            }
            break;
        case ExpressionKind::Conversion:
            note_vif_writes(lhs.as<ConversionExpression>().operand(), scope, out);
            break;
        default:
            break;
    }
}

// LRM 9.2.2.2.1 b) leaves out what the block or a function it calls also writes. Which
// instance a read with no handle means is not known, so it goes when any instance's copy
// of the member is written: waiting on every instance would wake on the block's own
// write through another call, without end.
static void drop_written_reads(std::vector<VifRead>&                                          reads,
                               const ankerl::unordered_dense::set<const slang::ast::Symbol*>& written) {
    std::erase_if(reads, [&](const VifRead& r) {
        return !r.handle.known() && written.contains(storage_member(*r.member));
    });
}

static bool is_increment(slang::ast::UnaryOperator op) {
    using slang::ast::UnaryOperator;
    return op == UnaryOperator::Preincrement || op == UnaryOperator::Postincrement ||
           op == UnaryOperator::Predecrement || op == UnaryOperator::Postdecrement;
}

void CalleeReadScan::handle(const AssignmentExpression& a) {
    note_vif_writes(a.left(), scope, written);
    visitDefault(a);
}

void CalleeReadScan::handle(const UnaryExpression& u) {
    if (is_increment(u.op)) {
        note_vif_writes(u.operand(), scope, written);
    }
    visitDefault(u);
}

void add_vif_read(std::vector<VifRead>& reads, const VifRead& read) {
    const auto same = std::ranges::find_if(reads, [&](const VifRead& r) { return same_place(r, read); });
    if (same == reads.end()) {
        reads.push_back(read);
        return;
    }
    same->in_callee = same->in_callee && read.in_callee;
    same->bare      = same->bare && read.bare;
    same->inner     = same->inner && read.inner;
}

bool is_weak_reference_class(const slang::ast::ClassType& clt) {
    if (clt.name != "weak_reference") {
        return false;
    }
    const slang::ast::Scope* pkg = clt.getParentScope();
    return pkg != nullptr && pkg->asSymbol().kind == SymbolKind::Package && pkg->asSymbol().name == "std";
}

bool is_sync_builtin_class(const slang::ast::ClassType& clt) {
    if (clt.name != "semaphore" && clt.name != "mailbox") {
        return false;
    }
    const slang::ast::Scope* pkg = clt.getParentScope();
    return pkg != nullptr && pkg->asSymbol().kind == SymbolKind::Package && pkg->asSymbol().name == "std";
}

bool is_process_class(const slang::ast::ClassType& clt) {
    if (clt.name != "process") {
        return false;
    }
    const slang::ast::Scope* pkg = clt.getParentScope();
    return pkg != nullptr && pkg->asSymbol().kind == SymbolKind::Package && pkg->asSymbol().name == "std";
}

const slang::ast::ClassType* weak_reference_base(const slang::ast::ClassType& clt) {
    // Bounded by the inheritance depth, which slang has already found finite.
    for (const slang::ast::ClassType* k = &clt; k != nullptr;) {
        if (is_weak_reference_class(*k)) {
            return k;
        }
        const slang::ast::Type* base = k->getBaseClass();
        k = base != nullptr ? &base->getCanonicalType().as<slang::ast::ClassType>() : nullptr;
    }
    return nullptr;
}

// Keyed on the owning class and its package, as is_process_method is: a call can
// be lowered before any variable of the type has been declared.
bool is_weak_reference_method(const slang::ast::SubroutineSymbol& sub) {
    if (!sub.flags.has(slang::ast::MethodFlags::BuiltIn)) {
        return false;
    }
    const slang::ast::Scope* owner = sub.getParentScope();
    return owner != nullptr && owner->asSymbol().kind == SymbolKind::ClassType &&
           is_weak_reference_class(owner->asSymbol().as<slang::ast::ClassType>());
}

const CallExpression* weak_get_call(const Expression& e) {
    if (e.kind != ExpressionKind::Call) {
        return nullptr;
    }
    const CallExpression& call = e.as<CallExpression>();
    if (call.subroutine.index() != 0) {
        return nullptr;
    }
    const slang::ast::SubroutineSymbol& sub = *std::get<0>(call.subroutine);
    return sub.name == "get" && is_weak_reference_method(sub) ? &call : nullptr;
}

// The initializer of `v` is evaluated each time its declaration executes when `v` is
// automatic (LRM 6.21), so it is read then; a static variable's is evaluated once, before
// any process starts. slang's visitor does not reach it from a statement.
template<class Visitor>
static void visit_run_initializer(const slang::ast::VariableSymbol& v, Visitor& visitor) {
    if (v.lifetime == slang::ast::VariableLifetime::Automatic) {
        if (const Expression* init = v.getInitializer()) {
            init->visit(visitor);
        }
    }
}

void ClassPropReadScan::handle(const VariableDeclStatement& d) {
    visit_run_initializer(d.symbol, *this);
}

static bool names_automatic_variable(const Expression& e);
static const Expression* inline_call_receiver(const CallExpression& call);

void ClassPropReadScan::take(const Expression& e) {
    if (const auto* p = instance_class_prop(e);
        p != nullptr && p->getType().getCanonicalType().isEvent()) {
        event_props.push_back(&e);
        any_prop = true;
        return;
    }
    if (const auto* p = level_waited_prop(e); p != nullptr) {
        notifiable.push_back(&e);
        any_prop = true;
        if (is_notified_container(p->getType().getCanonicalType())) {
            any_container = true;
        }
        return;
    }
    const slang::ast::Symbol* member = nullptr;
    if (e.kind == ExpressionKind::MemberAccess) {
        member = &e.as<MemberAccessExpression>().member;
    } else {
        member = &e.as<ValueExpressionBase>().symbol;
    }
    if (const auto* p = member->as_if<slang::ast::ClassPropertySymbol>();
        p != nullptr && p->lifetime != slang::ast::VariableLifetime::Static) {
        any_prop = true;
    }
}

void ClassPropReadScan::handle(const CallExpression& call) {
    if (weak_get_call(call) != nullptr) {
        weak_gets.push_back(&call);
    }
    // Descended into: the receiver of `obj.w.get()` reads a property itself, and
    // any call's arguments can.
    visitDefault(call);
}

void ClassPropReadScan::handle(const slang::ast::NamedValueExpression& e) {
    take(e);
    visitDefault(e);
}

void ClassPropReadScan::handle(const slang::ast::HierarchicalValueExpression& e) {
    take(e);
    visitDefault(e);
}

static bool roots_at_class_prop(const Expression& e);

void ClassPropReadScan::take_event_place(const Expression& e) {
    if (e.type->isEvent() && roots_at_class_prop(e) && instance_class_prop(e) == nullptr) {
        event_props.push_back(&e);
        any_prop = true;
    }
}

void ClassPropReadScan::handle(const slang::ast::ElementSelectExpression& es) {
    take_event_place(es);
    visitDefault(es);
}

void ClassPropReadScan::handle(const MemberAccessExpression& ma) {
    take(ma);
    take_event_place(ma);
    // Descended into on purpose: the object expression of `a.b.p` can itself
    // read properties, and a compound condition nests member accesses.
    visitDefault(ma);
}

// Whether a fork-captured automatic of this type can carry a change notifier, i.e.
// whether a `wait` reading one can ever be woken. Exactly the class-property
// partition, because a capture box IS a one-field class object
// (docs/design/processes.md) and its field takes the same notifier machinery:
// one classified word, a string's content, a container's mutation surface, or an
// aggregate's members. A captured event has none and needs none: it is waited on
// through the object it holds (Lowerer::expr_wait_deps).
bool box_can_notify(const slang::ast::Type& ty) {
    const slang::ast::Type& ct = ty.getCanonicalType();
    return prop_notify_kind(ct) != PropNotify::None || is_notified_container(ct) || is_notified_aggregate(ct);
}

bool prop_can_notify(const slang::ast::Type& ty) {
    return box_can_notify(ty);
}

void WaitLocalScan::handle(const slang::ast::NamedValueExpression& e) {
    if (stands_for_argument(e)) {
        return;
    }
    out->insert(&e.symbol);
    visitDefault(e);
}

void WaitLocalScan::handle(const slang::ast::HierarchicalValueExpression& e) {
    out->insert(&e.symbol);
    visitDefault(e);
}

bool WaitedProps::waits_local(const slang::ast::ValueSymbol& vs) const {
    return locals.contains(&vs);
}

bool WaitedProps::waits_weak(const slang::ast::ClassType& weak) const {
    return weak_classes.contains(&weak);
}

void WaitedProps::add(const slang::ast::ClassPropertySymbol& prop, ir::Edge edge) {
    props[&prop].edges |= static_cast<uint8_t>(1u << static_cast<uint32_t>(edge));
}

// A container property is always and only any-change: `@` over one is refused,
// so no edge notifier can ever be asked for.
void WaitedProps::add_container(const slang::ast::ClassPropertySymbol& prop) {
    Waited& w = props[&prop];
    w.edges |= static_cast<uint8_t>(1u << static_cast<uint32_t>(ir::Edge::Any));
    w.container = true;
}

bool WaitedProps::contains(const slang::ast::ClassPropertySymbol& prop) const {
    return props.contains(&prop);
}

bool WaitedProps::has(const slang::ast::ClassPropertySymbol& prop, ir::Edge edge) const {
    const auto it = props.find(&prop);
    return it != props.end() && (it->second.edges & static_cast<uint8_t>(1u << static_cast<uint32_t>(edge))) != 0;
}

bool WaitedProps::is_container(const slang::ast::ClassPropertySymbol& prop) const {
    const auto it = props.find(&prop);
    return it != props.end() && it->second.container;
}

void WaitedProps::add_shared(const slang::ast::Symbol& sym) {
    if (shared.insert(&sym).second) {
        shared_order.push_back(&sym);
    }
}

// The methods a call bound to each virtual or interface-class method can run.
// Every class of the design is looked at, a specialization named by nothing but a
// typedef included (collect_class_types).
void collect_method_overrides(const slang::ast::Compilation& comp,
                              const slang::ast::RootSymbol&  root,
                              MethodOverrides&               out) {
    std::vector<const ClassType*> classes;
    for (const PackageSymbol* pkg : comp.getPackages()) {
        collect_class_types(*pkg, classes);
    }
    for (const CompilationUnitSymbol* unit : root.compilationUnits) {
        collect_class_types(*unit, classes);
    }
    for (const InstanceSymbol* top : root.topInstances) {
        collect_class_types(top->body, classes);
    }
    // A method of `cls` by name, its own or inherited. Bounded by the inheritance
    // depth, which slang has found finite.
    const auto method_named = [](const ClassType& cls, std::string_view name) -> const SubroutineSymbol* {
        for (const ClassType* k = &cls; k != nullptr;) {
            if (const slang::ast::Symbol* m = k->find(name); m != nullptr) {
                if (m->kind == SymbolKind::Subroutine) {
                    return &m->as<SubroutineSymbol>();
                }
                if (m->kind == SymbolKind::MethodPrototype) {
                    return m->as<slang::ast::MethodPrototypeSymbol>().getSubroutine();
                }
            }
            const slang::ast::Type* base = k->getBaseClass();
            k                            = base != nullptr ? base->getCanonicalType().as_if<ClassType>() : nullptr;
        }
        return nullptr;
    };
    const auto add = [&](const SubroutineSymbol& key, const SubroutineSymbol& impl) {
        std::vector<const SubroutineSymbol*>& list = out.of[&key];
        if (&key != &impl && std::ranges::find(list, &impl) == list.end()) {
            list.push_back(&impl);
        }
    };
    const auto method_of = [](const slang::ast::Symbol& m) -> const SubroutineSymbol* {
        if (m.kind == SymbolKind::Subroutine) {
            return &m.as<SubroutineSymbol>();
        }
        if (m.kind == SymbolKind::MethodPrototype) {
            return m.as<slang::ast::MethodPrototypeSymbol>().getSubroutine();
        }
        return nullptr;
    };
    for (const ClassType* cls : classes) {
        for (const slang::ast::Symbol& m : cls->members()) {
            const SubroutineSymbol* sub = method_of(m);
            if (sub == nullptr) {
                continue;
            }
            if (const SubroutineSymbol* base = sub->getOverride(); base != nullptr) {
                add(*base, *sub);
            }
        }
        if (cls->isInterface) {
            continue;
        }
        // A call through an interface class handle runs the implementing class's
        // method of that name (LRM 8.26), which overrides nothing.
        for (const slang::ast::Type* iface : cls->getImplementedInterfaces()) {
            const ClassType* ic = iface->getCanonicalType().as_if<ClassType>();
            if (ic == nullptr) {
                continue;
            }
            for (const slang::ast::Symbol& m : ic->members()) {
                const SubroutineSymbol* proto = method_of(m);
                if (proto == nullptr) {
                    continue;
                }
                if (const SubroutineSymbol* impl = method_named(*cls, proto->name); impl != nullptr) {
                    add(*proto, *impl);
                }
            }
        }
    }
}

void CalleeReadScan::handle(const VariableDeclStatement& d) {
    visit_run_initializer(d.symbol, *this);
}

void CalleeReadScan::take(const slang::ast::Symbol& sym) {
    if (!scope.in_callee || !seen.insert(&sym).second) {
        return;
    }
    if (const auto* prop = sym.as_if<slang::ast::ClassPropertySymbol>();
        prop != nullptr && prop->lifetime != slang::ast::VariableLifetime::Static) {
        out->props.push_back(prop);
        return;
    }
    if (ValueSymbol::isKind(sym.kind) && sym.kind != SymbolKind::Parameter && sym.kind != SymbolKind::Specparam) {
        out->values.push_back(&sym.as<ValueSymbol>());
    }
}

void CalleeReadScan::enter(const SubroutineSymbol& sub, const CalleeScope& called) {
    CalleeScope inner = called;
    if (!enter_body(entered, sub, inner)) {
        return;
    }
    // A DPI import and a pure virtual prototype have no body here. What a DPI import
    // reads is not SystemVerilog state.
    if (sub.subroutineKind == SubroutineKind::Function &&
        !sub.flags.has(slang::ast::MethodFlags::DPIImport | slang::ast::MethodFlags::Pure)) {
        const CalleeScope outer = scope;
        scope                   = inner;
        sub.getBody().visit(*this);
        scope = outer;
    }
    if (overrides == nullptr) {
        return;
    }
    if (const auto it = overrides->of.find(&sub); it != overrides->of.end()) {
        for (const SubroutineSymbol* impl : it->second) {
            enter(*impl, inner);
        }
    }
}

void CalleeReadScan::handle(const CallExpression& call) {
    // The receiver and the arguments belong to the expression the call sits in.
    visitDefault(call);
    if (queried_block(call) != nullptr) {
        out->mode_calls.push_back(&call);
    }
    if (call.isSystemCall() || call.subroutine.index() != 0) {
        return;
    }
    const SubroutineSymbol& sub = called_subroutine(call);
    if (!sub.flags.has(slang::ast::MethodFlags::Static) &&
        (call.thisClass() != nullptr ? call.thisClass()->type->getCanonicalType().isClass() : sub.thisVar != nullptr)) {
        out->method_call = true;
    }
    if (!sub.flags.has(slang::ast::MethodFlags::BuiltIn)) {
        enter(sub, scope.enter(call, sub));
        return;
    }
    const slang::ast::Scope* owner = sub.getParentScope();
    if (owner == nullptr || owner->asSymbol().kind != SymbolKind::ClassType) {
        return;
    }
    const ClassType& cls = owner->asSymbol().as<ClassType>();
    // `put`, `get` and `peek` are tasks and cannot be in an expression; every
    // function of the two classes reads the FIFO or the key count.
    const bool sync = is_sync_builtin_class(cls);
    const bool weak = scope.in_callee && sub.name == "get" && is_weak_reference_class(cls);
    // A thread's state (LRM 9.7), which nothing stores where a notifier could see
    // it: the thread's own parks and its end change it.
    const bool status = sub.name == "status" && is_process_class(cls);
    if ((sync || weak || status) && seen.insert(&cls).second) {
        out->builtins.push_back(&cls);
    }
}

void CalleeReadScan::handle(const slang::ast::NamedValueExpression& e) {
    if (const std::optional<VifRead> read = scope.bare_member(e.symbol)) {
        add_vif_read(out->vif, *read);
        return;
    }
    take(e.symbol);
}

void CalleeReadScan::handle(const slang::ast::HierarchicalValueExpression& e) {
    if (const std::optional<VifRead> read = scope.bare_member(e.symbol)) {
        add_vif_read(out->vif, *read);
        return;
    }
    take(e.symbol);
}

void CalleeReadScan::handle(const MemberAccessExpression& ma) {
    if (const std::optional<VifRead> read = scope.member(ma)) {
        add_vif_read(out->vif, *read);
    } else {
        take(ma.member);
    }
    visitDefault(ma);
}

CalleeReads callee_reads(const Expression& e, const MethodOverrides& overrides) {
    CalleeReads    reads;
    CalleeReadScan scan;
    scan.out       = &reads;
    scan.overrides = &overrides;
    e.visit(scan);
    drop_written_reads(reads.vif, scan.written);
    return reads;
}

const ConstraintBlockSymbol* named_block(const CallExpression& call) {
    if (call.getSubroutineName() != "constraint_mode") {
        return nullptr;
    }
    if (!call.isSystemCall() && !called_subroutine(call).flags.has(slang::ast::MethodFlags::BuiltIn)) {
        return nullptr;
    }
    // The block is arguments()[0] of a named call. The unnamed form names no block: it is only a set,
    // since an unnamed query is illegal (LRM 18.9).
    const auto args = call.arguments();
    if (args.empty()) {
        return nullptr;
    }
    const Expression&         target = *args[0];
    const slang::ast::Symbol* symbol = target.getSymbolReference();
    if (const auto* any = target.as_if<slang::ast::ArbitrarySymbolExpression>()) {
        symbol = any->symbol;
    }
    return symbol != nullptr ? symbol->as_if<ConstraintBlockSymbol>() : nullptr;
}

// The block a query reads (LRM 18.9). The set form, `obj.c.constraint_mode(on)`, reads no mode: its
// argument is the value written.
const ConstraintBlockSymbol* queried_block(const CallExpression& call) {
    return call.arguments().size() == 1 ? named_block(call) : nullptr;
}

// The design-wide notifiers `e` needs: one per instance property and per built-in
// class that a subroutine it calls reads.
//
// An `event` property has two. Its own fires when another event is stored into it.
// What a method reads through it (`e.triggered`, LRM 15.5.3) changes when the event
// it names is triggered, and that may be any event of the design, so the second is
// one notifier every trigger fires, keyed here on the design root.
void WaitPropScan::note_callees(const Expression& e) {
    const CalleeReads reads = callee_reads(e, out->overrides);
    for (const slang::ast::ClassPropertySymbol* prop : reads.props) {
        // A property of a type that has no notifier (a covergroup handle) has no
        // design-wide one either.
        if (prop->getType().getCanonicalType().isEvent()) {
            out->add_shared(*prop);
            out->add_shared(prop->getParentScope()->getCompilation().getRoot());
        } else if (prop_can_notify(prop->getType())) {
            out->add_shared(*prop);
        }
    }
    for (const ClassType* cls : reads.builtins) {
        out->add_shared(*cls);
    }
}

// What a sampling wait over `e` needs laid out (Lowerer::lower_sampled_event_wait): the
// design-wide notifiers of what the subroutines it calls read, and the any-change notifier
// of each property it reads, of each fork-captured automatic and of each weak reference it
// reads get() of.
void WaitPropScan::note_sampled(const Expression& e) {
    note_callees(e);
    ClassPropReadScan scan;
    e.visit(scan);
    for (const Expression* p : scan.notifiable) {
        const slang::ast::ClassPropertySymbol& prop = *level_waited_prop(*p);
        if (is_notified_container(prop.getType().getCanonicalType())) {
            out->add_container(prop);
        } else {
            out->add(prop, ir::Edge::Any);
        }
    }
    for (const CallExpression* get : scan.weak_gets) {
        out->weak_classes.insert(
          &std::get<0>(get->subroutine)->getParentScope()->asSymbol().as<slang::ast::ClassType>());
    }
    WaitLocalScan locals;
    locals.out = &out->locals;
    e.visit(locals);
}

void WaitPropScan::handle(const slang::ast::SignalEventControl& ev) {
    // A sampled event control parks as a wait does. Which controls are sampled is the
    // lowering's to say (Lowerer::classify_event_control), with what this pass has not got;
    // a notifier laid out for one that is not is a field nothing parks on. A property and a
    // weak reference named by themselves have a notifier of their own, laid out below.
    if (waited_class_prop(ev.expr) == nullptr && weak_get_call(ev.expr) == nullptr) {
        note_sampled(ev.expr);
    } else {
        note_callees(ev.expr);
    }
    if (const auto* prop = waited_class_prop(ev.expr); prop != nullptr) {
        // An edge on a property whose type has no LSB lattice mints no notifier.
        // slang rejects such a design outright ("expression type 'T' is not
        // integral", LRM 9.4.2 / Table 9-2), so this is not the diagnostic; it is
        // what keeps the LAYOUT correct-by-construction, since a stray `.pos` row
        // here would shift every later field and break the prefix invariant a
        // base-class method writes through.
        const bool edges = prop_has_edges(prop->getType().getCanonicalType());
        switch (ev.edge) {
            case slang::ast::EdgeKind::PosEdge:
                if (edges) {
                    out->add(*prop, ir::Edge::Positive);
                }
                break;
            case slang::ast::EdgeKind::NegEdge:
                if (edges) {
                    out->add(*prop, ir::Edge::Negative);
                }
                break;
            case slang::ast::EdgeKind::BothEdges:
                // `edge` is posedge-or-negedge (LRM 9.4.2), not any change, so it
                // takes both edge notifiers and NOT the any-change one -- an
                // x <-> z transition must not wake it.
                if (edges) {
                    out->add(*prop, ir::Edge::Positive);
                    out->add(*prop, ir::Edge::Negative);
                }
                break;
            default:
                out->add(*prop, ir::Edge::Any);
                break;
        }
    }
    if (const CallExpression* get = weak_get_call(ev.expr); get != nullptr) {
        // `@(w.get())` (LRM 8.30.3): the referent's any-change notifier. A class
        // handle has no edges, and slang refuses an edge control on one.
        out->weak_classes.insert(
          &std::get<0>(get->subroutine)->getParentScope()->asSymbol().as<slang::ast::ClassType>());
    }
    visitDefault(ev);
}

// Whether an expression names an automatic variable, which a fork can capture in a box.
// The pre-pass cannot tell which are boxed; the lowering does (Lowerer::is_boxed_symbol).
static bool names_automatic_variable(const Expression& e) {
    ankerl::unordered_dense::set<const slang::ast::ValueSymbol*> named;
    WaitLocalScan                                                scan;
    scan.out = &named;
    e.visit(scan);
    return std::ranges::any_of(named, [](const slang::ast::ValueSymbol* vs) {
        // A class property is no local, though slang gives it a lifetime too.
        return (vs->kind == SymbolKind::Variable || vs->kind == SymbolKind::FormalArgument) &&
               vs->as<slang::ast::VariableSymbol>().lifetime == slang::ast::VariableLifetime::Automatic;
    });
}

// An event list some of whose terms are waited on by sampling (Lowerer::classify_event_control)
// parks on the any-change notifier of every property any of its terms reads, a property named
// by itself included: its edge notifier alone would not wake the comparison. Whether the list
// is one of those is the lowering's to say; the terms below still lay out their own notifiers,
// for a list that is not.
void WaitPropScan::handle(const slang::ast::EventListControl& list) {
    std::vector<const SignalEventControl*> terms;
    event_terms(list, terms);
    if (std::ranges::any_of(terms, [&](const SignalEventControl* t) {
            return event_expr_reads_heap(t->expr, out->overrides) || names_automatic_variable(t->expr);
        })) {
        for (const SignalEventControl* t : terms) {
            note_sampled(t->expr);
        }
    }
    visitDefault(list);
}

void WaitPropScan::handle(const slang::ast::WaitStatement& w) {
    note_callees(w.cond);
    // A level wait re-tests its condition on every wake, so any change in any
    // property the condition reads is enough: the any-change notifier only.
    ClassPropReadScan scan;
    w.cond.visit(scan);
    // Every value symbol the condition names, for the capture-box notifiers: a
    // fork-captured automatic in a wait condition is heap storage like a class
    // property, and its box needs a notifier minted before the box class exists.
    WaitLocalScan locals;
    locals.out = &out->locals;
    w.cond.visit(locals);
    for (const Expression* e : scan.notifiable) {
        const slang::ast::ClassPropertySymbol& prop = *level_waited_prop(*e);
        if (is_notified_container(prop.getType().getCanonicalType())) {
            out->add_container(prop);
        } else {
            out->add(prop, ir::Edge::Any);
        }
    }
    for (const CallExpression* get : scan.weak_gets) {
        out->weak_classes.insert(
          &std::get<0>(get->subroutine)->getParentScope()->asSymbol().as<slang::ast::ClassType>());
    }
    visitDefault(w);
}

// An implicit `@*` before a statement reads the class properties that statement reads
// (LRM 9.4.2.2), so their object bodies must carry change notifiers before any class
// is laid out, as for a `wait`.
void WaitPropScan::handle(const slang::ast::TimedStatement& t) {
    if (t.timing.kind == slang::ast::TimingControlKind::ImplicitEvent) {
        ClassPropReadScan scan;
        t.stmt.visit(scan);
        for (const Expression* e : scan.notifiable) {
            const slang::ast::ClassPropertySymbol& prop = *level_waited_prop(*e);
            if (is_notified_container(prop.getType().getCanonicalType())) {
                out->add_container(prop);
            } else {
                out->add(prop, ir::Edge::Any);
            }
        }
    }
    visitDefault(t);
}

// Every class declared under `scope`, appended to `out`. This is what makes static
// property initialization eager (LRM 6.21 / 8.9): the initializers must run once at
// the beginning of simulation whether or not anything ever names the property, so
// the set of classes cannot be "the ones some access site happened to reach".
//
// A generic class is the reason this is a walk of its own rather than a member walk
// or an ASTVisitor. slang monomorphizes each `C#(args)` into its own ClassType which
// is a member of NO scope -- it lives only in the generic definition's
// specialization map -- so `R#(Foo)` named by nothing but a typedef is unreachable
// from `Scope::members()`. That map is a hash map, so specializations are emitted
// sorted by their rendered `C#(args)` name (ClassType::toString, which unlike
// ClassType::name carries the arguments), which is what makes the initialization
// order reproducible rather than hash-dependent.
//
// A package member is deliberately NOT descended into: the caller enumerates
// packages itself (lower_globals), so that a package's classes are initialized once
// on the globals Lowerer rather than once per top that imports it.
void RngReceiverScan::handle(const slang::ast::ConstraintBlockSymbol& block) {
    out->constraints                   = true;
    const slang::ast::Constraint& body = block.getConstraints();
    if (!body.bad()) {
        ankerl::unordered_dense::set<const slang::ast::Symbol*> named; // a class's own need no record
        collect_constraint_props(body, named, out->sized);
    }
}

void collect_constraint_props(const slang::ast::Constraint&                            c,
                              ankerl::unordered_dense::set<const slang::ast::Symbol*>& named,
                              ankerl::unordered_dense::set<const slang::ast::Symbol*>& sized) {
    const auto rand = [](const slang::ast::Symbol& symbol) {
        const auto* prop = symbol.as_if<slang::ast::ClassPropertySymbol>();
        return prop != nullptr && prop->randMode != slang::ast::RandMode::None;
    };
    const auto take = [&](const slang::ast::Symbol& symbol) {
        if (rand(symbol)) {
            named.insert(&symbol);
        }
    };
    auto scan = slang::ast::makeVisitor([&](auto&, const slang::ast::NamedValueExpression& n) { take(n.symbol); },
                                        [&](auto& v, const slang::ast::MemberAccessExpression& n) {
                                            take(n.member);
                                            v.visitDefault(n);
                                        },
                                        [&](auto& v, const slang::ast::CallExpression& n) {
                                            if (const auto read = Lowerer::element_count_of(n); read && read->method) {
                                                const slang::ast::Symbol* array = read->array->getSymbolReference();
                                                if (array != nullptr && rand(*array)) {
                                                    sized.insert(array);
                                                }
                                            }
                                            v.visitDefault(n);
                                        });
    c.visit(scan);
}

// A name of the caller's in an inline block can reach a rand variable of an object that the
// call randomizes, which is then asked whether the variable is random in it (LRM 18.7.1):
// marks the classes of those objects.
static void mark_held_receivers(const slang::ast::CallExpression::RandomizeCallInfo& info,
                                ankerl::unordered_dense::set<const ClassType*>&      receivers) {
    const auto rand = [](const slang::ast::Symbol& symbol) {
        const auto* prop = symbol.as_if<slang::ast::ClassPropertySymbol>();
        return prop != nullptr && prop->randMode != slang::ast::RandMode::None &&
               prop->lifetime != slang::ast::VariableLifetime::Static;
    };
    auto scan = slang::ast::makeVisitor(
      [&](auto&, const slang::ast::NamedValueExpression& n) {
          // A property of the caller's own.
          if (rand(n.symbol)) {
              receivers.insert(&n.symbol.getParentScope()->asSymbol().as<ClassType>());
          }
      },
      [&](auto& v, const slang::ast::MemberAccessExpression& n) {
          const auto* named = n.value().as_if<slang::ast::NamedValueExpression>();
          const bool  own   = named != nullptr && &named->symbol == info.objectVar;
          if (const ClassType* cls = n.value().type->getCanonicalType().as_if<ClassType>();
              cls != nullptr && !own && rand(n.member)) {
              receivers.insert(cls);
          }
          v.visitDefault(n);
      });
    info.inlineConstraints->visit(scan);
}

// The types of the `ref` formals that `block` reads.
static void collect_ref_types(const slang::ast::Constraint& block, std::vector<const slang::ast::Type*>& types) {
    auto scan = slang::ast::makeVisitor([&](auto&, const slang::ast::NamedValueExpression& n) {
        if (const auto* formal = n.symbol.as_if<slang::ast::FormalArgumentSymbol>();
            formal != nullptr && formal->direction == slang::ast::ArgumentDirection::Ref) {
            types.push_back(&formal->getType());
        }
    });
    block.visit(scan);
}

namespace {

// A variable as its declaration: its module's definition and its name, and itself where it
// is in no instance.
std::pair<const void*, std::string_view> ref_key(const ValueSymbol& v) {
    const Scope* owner = v.getParentScope();
    while (owner != nullptr && owner->asSymbol().kind != SymbolKind::InstanceBody) {
        owner = owner->asSymbol().getParentScope();
    }
    if (owner == nullptr) {
        return { &v, v.name };
    }
    return { &owner->asSymbol().as<slang::ast::InstanceBodySymbol>().getDefinition(), v.name };
}

// The variables that a `ref` bound to `actual` reaches: what it is, or is part of, a member
// through a virtual interface included (the shapes of Lowerer::is_whole_ref_actual).
template<class Visit>
void for_ref_targets(const Expression& actual, const Visit& visit) {
    switch (actual.kind) {
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue:
            visit(canonical_value_symbol(actual.as<slang::ast::ValueExpressionBase>().symbol));
            break;
        case ExpressionKind::Assignment:
            for_ref_targets(actual.as<slang::ast::AssignmentExpression>().left(), visit);
            break;
        case ExpressionKind::ElementSelect:
            for_ref_targets(actual.as<slang::ast::ElementSelectExpression>().value(), visit);
            break;
        case ExpressionKind::MemberAccess: {
            const auto& access = actual.as<slang::ast::MemberAccessExpression>();
            if (access.member.kind == SymbolKind::Variable || access.member.kind == SymbolKind::ClassProperty) {
                visit(access.member.as<ValueSymbol>());
            }
            for_ref_targets(access.value(), visit);
            break;
        }
        default:
            break;
    }
}

void add_ref_actual(const Expression& actual, RngClasses& out) {
    for_ref_targets(actual, [&](const ValueSymbol& v) { out.ref_actuals.insert(ref_key(v)); });
}

// Records the actuals in `args` whose formal is `ref` (LRM 13.5.2).
void add_ref_arguments(std::span<const slang::ast::FormalArgumentSymbol* const> formals,
                       std::span<const Expression* const>                       args,
                       RngClasses&                                              out) {
    for (size_t i = 0; i < std::min(formals.size(), args.size()); ++i) {
        if (formals[i]->direction == slang::ast::ArgumentDirection::Ref) {
            add_ref_actual(*args[i], out);
        }
    }
}

struct RefNames : slang::ast::ASTVisitor<RefNames, VisitFlags::AllGood> {
    bool found = false;

    void handle(const slang::ast::ValueExpressionBase& e) {
        found |= is_ref_variable(e.symbol);
    }
};

} // namespace

bool RngClasses::ref_reachable(const ValueSymbol& v) const {
    return scope_refs && (is_ref_variable(v) || ref_actuals.contains(ref_key(v)));
}

void Lowerer::check_ref_recorded(const Expression& actual) {
    if (rng_classes_ != nullptr && rng_classes_->scope_refs) {
        for_ref_targets(actual, [&](const ValueSymbol& v) {
            if (!rng_classes_->ref_reachable(v)) {
                internal_error("a ref is bound to '" + std::string(v.name) + "', not recorded for std::randomize");
            }
        });
    }
}

void RngReceiverScan::handle(const ClassType& cls) {
    for (const auto& prop : cls.membersOfType<slang::ast::ClassPropertySymbol>()) {
        if (prop.randMode != slang::ast::RandMode::None) {
            out->rand_types.push_back(&prop.getType());
        }
    }
    in_class.push_back(&cls);
    visitDefault(cls);
    // The base's constructor is also called where no statement writes it, by `extends B(args)`
    // or by nothing at all, with the defaults of its formals (LRM 8.7, 8.17).
    if (const slang::ast::Type* type = cls.getBaseClass(); type != nullptr && type->getCanonicalType().isClass()) {
        const BaseConstruction base = base_construction(cls, {});
        if (base.ctor != nullptr) {
            add_ref_arguments(base.ctor->getArguments(), base.actuals, *out);
        }
        for (const Expression* actual : base.actuals) {
            actual->visit(*this);
        }
    }
    in_class.pop_back();
}

void RngReceiverScan::handle(const slang::ast::InstanceSymbol& instance) {
    for (const slang::ast::PortConnection* connection : instance.getPortConnections()) {
        const Expression* actual = connection->getExpression();
        if (connection->port.kind == SymbolKind::Port && actual != nullptr &&
            connection->port.as<slang::ast::PortSymbol>().direction == slang::ast::ArgumentDirection::Ref) {
            add_ref_actual(*actual, *out);
        }
    }
    visitDefault(instance);
}

void RngReceiverScan::handle(const slang::ast::RandSeqProductionSymbol& production) {
    using Prod      = slang::ast::RandSeqProductionSymbol;
    const auto item = [&](const Prod::ProdItem& it) { add_ref_arguments(it.target->arguments, it.args, *out); };
    // The visitor reaches no statement of a code block.
    const auto code = [&](const Prod::CodeBlockProd& block) {
        if (const Statement* statement = block.block->tryGetStatement()) {
            statement->visit(*this);
        }
    };
    for (const Prod::Rule& rule : production.getRules()) {
        if (rule.codeBlock) {
            code(*rule.codeBlock);
        }
        for (const Prod::ProdBase* prod : rule.prods) {
            if (prod->kind == Prod::ProdKind::CodeBlock) {
                code(prod->as<Prod::CodeBlockProd>());
            } else if (prod->kind == Prod::ProdKind::Item) {
                item(prod->as<Prod::ProdItem>());
            } else if (prod->kind == Prod::ProdKind::Repeat) {
                item(prod->as<Prod::RepeatProd>().item);
            } else if (prod->kind == Prod::ProdKind::IfElse) {
                const auto& branch = prod->as<Prod::IfElseProd>();
                item(branch.ifItem);
                if (branch.elseItem) {
                    item(*branch.elseItem);
                }
            } else if (prod->kind == Prod::ProdKind::Case) {
                const auto& selected = prod->as<Prod::CaseProd>();
                for (const Prod::CaseItem& of : selected.items) {
                    item(of.item);
                }
                if (selected.defaultItem) {
                    item(*selected.defaultItem);
                }
            }
        }
    }
    visitDefault(production);
}

void RngReceiverScan::handle(const slang::ast::CallExpression& call) {
    bool scope_randomize = false;
    bool inlined         = false;
    if (call.subroutine.index() == 0) {
        add_ref_arguments(std::get<0>(call.subroutine)->getArguments(), call.arguments(), *out);
    }
    if (call.getSubroutineName() == "constraint_mode") {
        out->constraint_modes = true;
        visitDefault(call);
        return;
    }
    if (call.subroutine.index() == 0) {
        const SubroutineSymbol& sub = *std::get<0>(call.subroutine);
        const Scope*            own = sub.getParentScope();
        const bool builtin_class = sub.flags.has(slang::ast::MethodFlags::BuiltIn) && own != nullptr &&
                                   own->asSymbol().kind == SymbolKind::ClassType;
        if (!builtin_class || (sub.name != "srandom" && sub.name != "get_randstate" && sub.name != "set_randstate")) {
            visitDefault(call);
            return;
        }
    } else if (call.getSubroutineName() != "randomize") {
        visitDefault(call);
        return;
    } else {
        scope_randomize = is_scope_randomize(call);
        const auto* info =
          std::get_if<slang::ast::CallExpression::RandomizeCallInfo>(&std::get<1>(call.subroutine).extraInfo);
        if (scope_randomize && info != nullptr && info->inlineConstraints != nullptr) {
            out->constraints = true;
            RefNames names;
            for (const Expression* argument : call.arguments()) {
                argument->visit(names);
            }
            info->inlineConstraints->visit(names);
            out->scope_refs |= names.found;
        } else if (info != nullptr && info->inlineConstraints != nullptr) {
            inlined          = true;
            out->constraints = true;
            out->inline_objects.emplace(info->objectVar, inline_call_receiver(call));
            if (!info->inlineConstraints->bad()) {
                collect_constraint_props(*info->inlineConstraints, out->inline_named, out->sized);
                mark_held_receivers(*info, out->inline_receivers);
                collect_ref_types(*info->inlineConstraints, out->block_ref_types);
            }
        }
    }
    if (!scope_randomize) {
        const ClassType* cls = nullptr;
        if (const Expression* t = call.thisClass()) {
            cls = t->type->getCanonicalType().as_if<ClassType>();
        } else if (call.getSubroutineName() == "randomize" && !call.arguments().empty() &&
                   call.arguments()[0]->type->getCanonicalType().isClass()) {
            cls = call.arguments()[0]->type->getCanonicalType().as_if<ClassType>();
        } else if (!in_class.empty()) {
            cls = in_class.back();
        }
        if (cls != nullptr) {
            out->marked.insert(cls);
            if (inlined) {
                out->inline_receivers.insert(cls);
            }
        }
    }
    visitDefault(call);
}

void collect_class_types(const Scope& scope, std::vector<const ClassType*>& out) {
    for (const Symbol& m : scope.members()) {
        switch (m.kind) {
            case SymbolKind::ClassType: {
                const auto& cls = m.as<ClassType>();
                out.push_back(&cls);
                collect_class_types(cls, out); // a nested class
                break;
            }
            case SymbolKind::GenericClassDef: {
                // By the name slang prints and then by the path: two specializations
                // the first cannot tell apart would otherwise come out in whatever order
                // slang's table holds them, which is the initialization order of their
                // statics.
                struct Spec {
                    std::string      printed;
                    std::string      path;
                    const ClassType* cls;
                };
                std::vector<Spec> specs;
                for (const Type& spec : m.as<GenericClassDefSymbol>().specializations()) {
                    // A specialization whose arguments failed to elaborate is an
                    // ErrorType, and has no members to initialize.
                    if (const auto* cls = spec.as_if<ClassType>()) {
                        specs.push_back(Spec{ cls->toString(), unit_path(*cls, nullptr), cls });
                    }
                }
                std::ranges::stable_sort(specs, [](const Spec& a, const Spec& b) {
                    return a.printed != b.printed ? a.printed < b.printed : a.path < b.path;
                });
                for (const Spec& spec : specs) {
                    out.push_back(spec.cls);
                    collect_class_types(*spec.cls, out);
                }
                break;
            }
            case SymbolKind::Instance:
                // Not opaque, unlike the timescale walk below: a class declared in a
                // child module is still a class this design must initialize.
                collect_class_types(m.as<InstanceSymbol>().body, out);
                break;
            case SymbolKind::InstanceArray:
                // The elements are members of the array scope, one nested array per
                // extra unpacked dimension, so this bottoms out at the instances.
                collect_class_types(m.as<InstanceArraySymbol>(), out);
                break;
            case SymbolKind::GenerateBlock: {
                const auto& gb = m.as<GenerateBlockSymbol>();
                if (!gb.isUninstantiated) {
                    collect_class_types(gb, out);
                }
                break;
            }
            case SymbolKind::GenerateBlockArray:
                for (const GenerateBlockSymbol* e : m.as<GenerateBlockArraySymbol>().entries) {
                    if (!e->isUninstantiated) {
                        collect_class_types(*e, out);
                    }
                }
                break;
            default:
                break;
        }
    }
}

const SubroutineSymbol* static_local_method(const ValueSymbol& vs) {
    if (vs.kind != SymbolKind::Variable || vs.as<VariableSymbol>().lifetime != slang::ast::VariableLifetime::Static) {
        return nullptr;
    }
    for (const Scope* s = vs.getParentScope(); s != nullptr; s = s->asSymbol().getParentScope()) {
        const Symbol& sym = s->asSymbol();
        if (sym.kind == SymbolKind::StatementBlock) {
            continue;
        }
        const Scope* owner = sym.getParentScope();
        if (sym.kind != SymbolKind::Subroutine || owner == nullptr || owner->asSymbol().kind != SymbolKind::ClassType) {
            return nullptr;
        }
        return &sym.as<SubroutineSymbol>();
    }
    return nullptr;
}

// True iff this scope (an instance body or one of its generate blocks — sharing
// the enclosing instance's timescale — or a package / `$unit` compilation unit)
// textually contains a real delay, in a procedural block, a subroutine body, an
// intra-assign, a continuous assign, a net declaration, or a gate primitive.
// Nested instances are opaque: they carry their own timescale and fold their own
// precision, so this stops at the instance boundary. A subroutine counts here
// because its delays are scaled by the scope that DECLARES it (LRM 3.14.2.3), so
// the rounding they need is this scope's precision, not any caller's.
bool scope_has_own_real_delay(const Scope& scope) {
    for (const Symbol& m : scope.members()) {
        switch (m.kind) {
            case SymbolKind::ProceduralBlock: {
                RealDelayFinder f;
                m.as<ProceduralBlockSymbol>().getBody().visit(f);
                if (f.found) {
                    return true;
                }
                break;
            }
            case SymbolKind::ContinuousAssign:
                if (delay_is_real(m.as<ContinuousAssignSymbol>().getDelay())) {
                    return true;
                }
                break;
            case SymbolKind::Net:
                if (delay_is_real(m.as<NetSymbol>().getDelay())) {
                    return true;
                }
                break;
            case SymbolKind::PrimitiveInstance:
                if (delay_is_real(m.as<PrimitiveInstanceSymbol>().getDelay())) {
                    return true;
                }
                break;
            case SymbolKind::Subroutine:
                if (subroutine_has_real_delay(m.as<SubroutineSymbol>())) {
                    return true;
                }
                break;
            case SymbolKind::ClassType:
                // A class method is a subroutine of the class scope, which
                // inherits this scope's timescale.
                if (scope_has_own_real_delay(m.as<slang::ast::ClassType>())) {
                    return true;
                }
                break;
            case SymbolKind::GenerateBlock: {
                const auto& gb = m.as<GenerateBlockSymbol>();
                if (!gb.isUninstantiated && scope_has_own_real_delay(gb)) {
                    return true;
                }
                break;
            }
            case SymbolKind::GenerateBlockArray:
                for (const GenerateBlockSymbol* e : m.as<GenerateBlockArraySymbol>().entries) {
                    if (!e->isUninstantiated && scope_has_own_real_delay(*e)) {
                        return true;
                    }
                }
                break;
            default:
                break;
        }
    }
    return false;
}

// Smallest child time unit (fs) reachable from a scope, descending into nested
// instances and through generate blocks/arrays (whose instances share the
// enclosing instance's timescale but may instantiate further modules).
// Uninstantiated generate branches contribute nothing.
uint64_t scope_min_tick_fs(const Scope& scope, bool& any_explicit) {
    uint64_t   min_fs   = 0;
    const auto consider = [&](uint64_t child) {
        if (child != 0 && (min_fs == 0 || child < min_fs)) {
            min_fs = child;
        }
    };
    for (const Symbol& m : scope.members()) {
        switch (m.kind) {
            case SymbolKind::Instance:
                consider(design_tick_fs(m.as<InstanceSymbol>(), any_explicit));
                break;
            case SymbolKind::GenerateBlock: {
                const auto& gb = m.as<GenerateBlockSymbol>();
                if (!gb.isUninstantiated) {
                    consider(scope_min_tick_fs(gb, any_explicit));
                }
                break;
            }
            case SymbolKind::GenerateBlockArray:
                for (const GenerateBlockSymbol* e : m.as<GenerateBlockArraySymbol>().entries) {
                    if (!e->isUninstantiated) {
                        consider(scope_min_tick_fs(*e, any_explicit));
                    }
                }
                break;
            default:
                break;
        }
    }

    return min_fs;
}

uint64_t design_tick_fs(const InstanceSymbol& inst, bool& any_explicit) {
    uint64_t   min_fs   = 0;
    const auto consider = [&](uint64_t f) {
        if (f != 0 && (min_fs == 0 || f < min_fs)) {
            min_fs = f;
        }
    };
    if (inst.getDefinition().timeScale.has_value()) {
        any_explicit = true;
    }
    if (const auto ts = inst.body.getTimeScale()) {
        consider(tsv_to_fs(ts->base));
        // A real delay in this module rounds to its precision, so the tick must
        // divide that precision. Only fold it when a real delay is actually
        // present, so integer-only designs keep the coarser minimum-unit tick.
        if (scope_has_own_real_delay(inst.body)) {
            consider(tsv_to_fs(ts->precision));
        }
    }
    consider(scope_min_tick_fs(inst.body, any_explicit));

    return min_fs;
}

// Smallest time *precision* (fs) across the design's effective timescales. This
// is the default %t time unit (LRM Table 20-3), distinct from the wheel tick,
// which tracks the smallest *unit*. Returns 0 if no scope has a timescale.
uint64_t design_min_precision_fs(const InstanceSymbol& inst) {
    uint64_t min_fs = 0;
    if (const auto ts = inst.body.getTimeScale()) {
        min_fs = tsv_to_fs(ts->precision);
    }
    for (const Symbol& m : inst.body.members()) {
        if (m.kind == SymbolKind::Instance) {
            const uint64_t child = design_min_precision_fs(m.as<InstanceSymbol>());
            if (child != 0 && (min_fs == 0 || child < min_fs)) {
                min_fs = child;
            }
        }
    }

    return min_fs;
}

// Smallest time precision (fs) of every `timescale directive and every timeprecision, or timeunit
// with a precision, declaration in the source, whether or not a design element follows it. LRM 3.14.3
// makes the global precision the minimum of all of them. Returns 0 if there is none.
uint64_t source_min_precision_fs(const Compilation& comp) {
    struct PrecisionVisitor : public slang::syntax::SyntaxVisitor<PrecisionVisitor> {
        uint64_t min_fs = 0;

        void note(const slang::parsing::Token& token) {
            if (token.isMissing() || token.kind != slang::parsing::TokenKind::TimeLiteral) {
                return;
            }
            const auto value = slang::TimeScaleValue::fromLiteral(token.realValue(), token.numericFlags().unit());
            if (!value) {
                return;
            }
            const uint64_t fs = tsv_to_fs(*value);
            if (min_fs == 0 || fs < min_fs) {
                min_fs = fs;
            }
        }

        void handle(const slang::syntax::TimeUnitsDeclarationSyntax& syntax) {
            if (syntax.keyword.kind == slang::parsing::TokenKind::TimePrecisionKeyword) {
                note(syntax.time);
            } else if (syntax.divider) {
                note(syntax.divider->value);
            }
            visitDefault(syntax);
        }

        // A `timescale directive is trivia of the token after it, the end-of-file token
        // included, so a directive that no element follows is visited here too.
        void visitToken(slang::parsing::Token token) {
            for (const auto& t : token.trivia()) {
                if (t.kind == slang::parsing::TriviaKind::Directive &&
                    t.syntax()->kind == slang::syntax::SyntaxKind::TimeScaleDirective) {
                    note(t.syntax()->as<slang::syntax::TimeScaleDirectiveSyntax>().timePrecision);
                }
            }
        }
    };

    PrecisionVisitor visitor;
    for (const auto& tree : comp.getSyntaxTrees()) {
        tree->root().visit(visitor);
    }
    return visitor.min_fs;
}

// True iff a package / `$unit` scope declares anything whose body can carry
// time: a subroutine, or a class (whose methods are subroutines).
bool scope_declares_subroutine(const Scope& scope) {
    for (const Symbol& m : scope.members()) {
        switch (m.kind) {
            case SymbolKind::Subroutine:
            case SymbolKind::GenericClassDef:
                return true;
            case SymbolKind::ClassType:
                if (scope_declares_subroutine(m.as<slang::ast::ClassType>())) {
                    return true;
                }
                break;
            default:
                break;
        }
    }
    return false;
}

// Wheel-tick contribution of a package or `$unit` compilation unit whose time
// scale is `ts` (effective_time_scale). Such a scope sits outside the instance
// tree, so design_tick_fs never sees it -- yet a subroutine declared there scales
// its delays and its $time reads by THIS scope's timescale, not the caller's (LRM
// 3.14.2.3), so the tick has to divide that unit or the delay cannot be
// represented at all. Folds the same two terms a module does: the unit, plus the
// precision when a real delay is present.
//
// Only for a scope that declares a subroutine (the caller checks). A package of
// types, parameters and variables reaches simulation without ever scaling a time
// value, and folding its (possibly much finer) unit would shrink the tick -- and
// with it the default %t unit -- for nothing.
uint64_t global_scope_tick_fs(const Scope& scope, const slang::TimeScale& ts) {
    const uint64_t unit = tsv_to_fs(ts.base);
    const uint64_t prec = tsv_to_fs(ts.precision);
    return scope_has_own_real_delay(scope) && prec < unit ? prec : unit;
}

// The time scale `scope`'s delays and time reads are in. Every design element
// has one or slang reports MissingTimeScale; what can lack one is `$unit`, which
// a `timescale directive does not set (LRM 3.14.2.3: only a `timeunit` there
// does, else "the default time unit shall be used"), and so a subroutine or class
// declared directly in it. In a `timed` design (some scope has a time scale) that
// scope takes the tool default, 1ns/1ns: the value slang's own default and
// --loose-timescale give a module, so the two kinds of unannotated code agree.
// A design with no time scale anywhere stays unitless (nullopt).
std::optional<slang::TimeScale> effective_time_scale(const Scope& scope, bool timed) {
    if (const auto ts = scope.getTimeScale()) {
        return ts;
    }
    if (!timed) {
        return std::nullopt;
    }
    const slang::TimeScaleValue ns{ slang::TimeUnit::Nanoseconds, slang::TimeScaleMagnitude::One };
    return slang::TimeScale{ ns, ns };
}

// Time-unit exponent (10^n seconds) of a power-of-ten femtosecond magnitude. A
// timescale value is always a power of ten, so the base-10 log is exact;
// fs = 10^(n+15) s, so the unit exponent is log10(fs) - 15.
int32_t fs_to_unit_exponent(uint64_t fs) {
    return static_cast<int32_t>(std::lround(std::log10(static_cast<double>(fs)))) - 15;
}

ir::SignalInfo::Direction direction_of(slang::ast::ArgumentDirection d) {
    switch (d) {
        case slang::ast::ArgumentDirection::In:
            return ir::SignalInfo::Direction::Input;
        case slang::ast::ArgumentDirection::Out:
            return ir::SignalInfo::Direction::Output;
        case slang::ast::ArgumentDirection::InOut:
            return ir::SignalInfo::Direction::Inout;
        case slang::ast::ArgumentDirection::Ref:
            return ir::SignalInfo::Direction::Internal;
    }

    return ir::SignalInfo::Direction::Internal;
}

// The signal backing a symbol, or nullopt when it has none: a genvar, an enum
// member, a parameter, or a frame-resident local.
std::optional<ir::Signal> SensitivityCollector::lookup(const ValueSymbol& sym) {
    const ValueSymbol& csym = canonical_value_symbol(sym);
    if (const auto it = sigmap.find(&csym); it != sigmap.end()) {
        return it->second;
    }
    if (!declare_static) {
        return std::nullopt;
    }
    const auto* prop = csym.as_if<slang::ast::ClassPropertySymbol>();
    if ((prop != nullptr && prop->lifetime == slang::ast::VariableLifetime::Static) ||
        static_local_method(csym) != nullptr) {
        return declare_static(csym);
    }
    return std::nullopt;
}

void SensitivityCollector::record_read(const ValueSymbol& sym) {
    if (sym.kind == SymbolKind::Parameter || sym.kind == SymbolKind::Specparam) {
        return;
    }
    const std::optional<ir::Signal> sig = lookup(sym);
    if (!sig) {
        return;
    }
    if (seen.insert(static_cast<uint32_t>(*sig)).second) {
        reads.push_back(*sig);
    }
}

void SensitivityCollector::mark_written(const ValueSymbol& sym) {
    if (const std::optional<ir::Signal> sig = lookup(sym)) {
        written.insert(static_cast<uint32_t>(*sig));
    }
}

// Whether a place expression is, or selects inside, a class property read through a
// handle: through struct members, element selects and part selects, down to the
// property itself.
static bool roots_at_class_prop(const Expression& e) {
    const Expression* cur = &e;
    for (;;) {
        if (instance_class_prop(*cur) != nullptr) {
            return true;
        }
        switch (cur->kind) {
            case ExpressionKind::MemberAccess:
                cur = &cur->as<MemberAccessExpression>().value();
                break;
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

// Record the write target(s) of an lvalue: the base name is written, but any
// selector expression on it (an index or a non-constant part-select bound) is
// a read and is descended into.
void SensitivityCollector::record_write(const Expression& lhs) {
    switch (lhs.kind) {
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue: {
            const ValueSymbol& sym = lhs.as<ValueExpressionBase>().symbol;
            if (const std::optional<VifRead> write = scope.bare_member(sym)) {
                written_bare.push_back(*write);
            }
            mark_written(sym);
            break;
        }
        case ExpressionKind::ElementSelect: {
            const ElementSelectExpression& es = lhs.as<ElementSelectExpression>();
            record_write(es.value());
            es.selector().visit(*this);
            break;
        }
        case ExpressionKind::RangeSelect: {
            const RangeSelectExpression& rs = lhs.as<RangeSelectExpression>();
            record_write(rs.value());
            rs.left().visit(*this);
            rs.right().visit(*this);
            break;
        }
        case ExpressionKind::Concatenation:
            for (const Expression* op : lhs.as<ConcatenationExpression>().operands()) {
                record_write(*op);
            }
            break;
        case ExpressionKind::SimpleAssignmentPattern:
        case ExpressionKind::StructuredAssignmentPattern:
        case ExpressionKind::ReplicatedAssignmentPattern: {
            // `'{a, b} = rhs` (LRM 10.9): each pattern member is a write
            // target, same shape as a concatenation lvalue. Keyed/replicated
            // are illegal as an lvalue (rejected at lowering) but are walked
            // the same way here — sensitivity analysis is best-effort ahead
            // of that guard.
            const auto& pat = static_cast<const slang::ast::AssignmentPatternExpressionBase&>(lhs);
            for (const Expression* op : pat.elements()) {
                record_write(*op);
            }
            break;
        }
        case ExpressionKind::MemberAccess: {
            // The member written is not read; the handle it goes through is.
            const auto& ma = lhs.as<MemberAccessExpression>();
            written_members.insert(&ma.member);
            if (ma.value().type->getCanonicalType().isVirtualInterface() || instance_class_prop(ma) != nullptr) {
                read_object(ma.value());
                break;
            }
            // A member of a class property (`obj.s.f = ...`) is a write of that property,
            // which the statement does not read; the handle it goes through is.
            if (ma.member.kind == SymbolKind::Field && roots_at_class_prop(ma.value())) {
                record_write(ma.value());
                break;
            }
            lhs.visit(*this);
            break;
        }
        case ExpressionKind::Conversion:
            record_write(lhs.as<ConversionExpression>().operand());
            break;
        default:
            // An unrecognized lvalue shape: descend conservatively so any
            // reads inside it are still picked up.
            lhs.visit(*this);
            break;
    }
}

// A variable named by itself. In a function of an interface called through a handle it
// is a member of the instance the handle holds. A property named by itself in a method is
// read through `this` by `@*`, and adds nothing to an `always_comb` (9.2.2.2.1).
void SensitivityCollector::read_value(const Expression& e, const ValueSymbol& sym) {
    if (const std::optional<VifRead> read = scope.bare_member(sym)) {
        add_vif_read(handles.vif, *read);
        return;
    }
    if (mode == SensitivityMode::ImplicitEvent && level_waited_prop(e) != nullptr) {
        if (std::ranges::none_of(handles.props, [&](const Expression* p) {
                return is_variable(*p) && &p->as<ValueExpressionBase>().symbol == &sym;
            })) {
            handles.props.push_back(&e);
        }
        return;
    }
    record_read(sym);
}

void SensitivityCollector::handle(const NamedValueExpression& nv) {
    if (!stands_for_argument(nv)) {
        read_value(nv, nv.symbol);
    }
}

// A hierarchical read (`@* … = top.u1.sig`, LRM 23.6) makes the process
// sensitive to the target instance's signal, same as a local read.
void SensitivityCollector::handle(const HierarchicalValueExpression& hv) {
    read_value(hv, hv.symbol);
}

void SensitivityCollector::handle(const AssignmentExpression& a) {
    note_vif_writes(a.left(), scope, written_vif);
    a.right().visit(*this); // RHS: pure reads
    if (a.isCompound()) {
        // `a += b` reads its target too. In Comb mode the write below
        // subtracts it back out; in ImplicitEvent mode it stays sensitive.
        a.left().visit(*this);
    }
    record_write(a.left());
}

// Identifiers that appear only in a timing-control (wait / event / delay)
// expression carry no sensitivity (9.2.2.2.1 (c), 9.4.2.2): skip the timing
// control and walk only the controlled statement. Reachable only from
// `always @*` (Comb procedures reject timing controls at elaboration).
void SensitivityCollector::handle(const TimedStatement& t) {
    t.stmt.visit(*this);
}

// A `fork` block's children are independent concurrent processes (LRM 9.3.2)
// with their own sensitivity — their reads never wake the parent process, so
// do not descend into them. A plain sequential block descends as usual.
void SensitivityCollector::handle(const BlockStatement& blk) {
    if (blk.blockKind == slang::ast::StatementBlockKind::Sequential) {
        visitDefault(blk);
        return;
    }
    // The process that forks initializes the block's variables, before it spawns any child
    // (LRM 9.3.2).
    if (const auto* list = blk.body.as_if<slang::ast::StatementList>()) {
        for (const Statement* s : list->list) {
            if (s->kind == StatementKind::VariableDeclaration) {
                s->visit(*this);
            }
        }
    }
}

void SensitivityCollector::handle(const UnaryExpression& u) {
    switch (u.op) {
        case UnaryOperator::Preincrement:
        case UnaryOperator::Postincrement:
        case UnaryOperator::Predecrement:
        case UnaryOperator::Postdecrement:
            // A ++/-- target is both read and written, so it drops out.
            note_vif_writes(u.operand(), scope, written_vif);
            record_write(u.operand());
            break;
        default:
            break;
    }
    visitDefault(u);
}

void SensitivityCollector::handle(const VariableDeclStatement& d) {
    mark_written(d.symbol); // a block-local temporary, not an input
    const bool outer    = in_inner_expression;
    in_inner_expression = true;
    visit_run_initializer(d.symbol, *this);
    in_inner_expression = outer;
}

void SensitivityCollector::handle(const ForLoopStatement& f) {
    for (const VariableSymbol* v : f.loopVars) {
        mark_written(*v);
    }
    visitDefault(f);
}

// Whether the default argument value `def` can read more than values: a property or interface
// member, an event's state, or whatever a subroutine that it calls reads. A virtual interface
// that it picks counts, as the callee reads members through it.
static bool reads_object_state(const Expression& def) {
    const Expression& value = def.kind == ExpressionKind::Conversion ? def.as<ConversionExpression>().operand() : def;
    bool found = value.type->getCanonicalType().isVirtualInterface() &&
                 !(value.kind == ExpressionKind::NamedValue && stands_for_argument(value.as<NamedValueExpression>()));
    auto scan  = slang::ast::makeVisitor(
      [&](auto& self, const MemberAccessExpression& ma) {
          const slang::ast::Type& object = ma.value().type->getCanonicalType();
          found |= object.isClass() || object.isVirtualInterface();
          self.visitDefault(ma);
      },
      [&](auto&, const NamedValueExpression& nv) {
          found |= nv.symbol.kind == SymbolKind::ClassProperty || (stands_for_argument(nv) && nv.type->isEvent());
      },
      [&](auto& self, const CallExpression& call) {
          found |= !call.isSystemCall() || call.getSubroutineName() == "triggered";
          if (call.isSystemCall()) {
              if (const Expression* clause = std::get<1>(call.subroutine).getIteratorInfo().first) {
                  clause->visit(self);
              }
          }
          self.visitDefault(call);
      });
    def.visit(scan);
    return found;
}

// TODO: #1182. A wait finds what a default reads by the default's expression, which every call
// that takes it shares, and the formal it reads is the callee's.
static void refuse_unwatched_default(const CallExpression& call) {
    if (call.isSystemCall()) {
        return;
    }
    const auto formals = std::get<0>(call.subroutine)->getArguments();
    for (size_t i = 0; i < formals.size(); ++i) {
        const Expression&                                                     arg = *call.arguments()[i];
        slang::SmallVector<std::pair<const FormalArgumentSymbol*, size_t>, 2> read;
        if (&arg == formals[i]->getDefaultValue()) {
            FormalArgumentSymbol::findEarlierReferences(formals, i, read);
        }
        if (!read.empty() && reads_object_state(arg)) {
            throw LowerError{ ErrorReason::Unsupported,
                              E(227),
                              "argument '" + std::string(formals[i]->name) +
                                "' has to be written out in this call: its default value depends on an earlier "
                                "argument and reads an object, which a wait or sensitivity list cannot follow",
                              to_source_span(call.sourceRange) };
        }
    }
}

// A called subroutine's argument expressions are always sensitive. So is the object a
// method is called on under `@*`, `wait` and `@(expr)`, which read it as they read an
// argument (`wait (w.get() == null)` is tested again when `w` is pointed at another
// object, 9.4.2.2). An always_comb is different: "References to class objects and
// method calls of class objects do not add anything to the sensitivity list of an
// always_comb, except for any contributions from argument expressions passed to these
// method calls" (9.2.2.2.1), so neither the handle nor the method's body adds anything
// there and what selects the object (`objs[i].get()`) does. Any other function's body
// contributes only for a *function* under Comb rules (9.2.2.2.1): a function may
// reference module signals directly, not only through its arguments, so descend once
// into the callee body — the callee's formals / locals are not module signals (not in
// sigmap), so they are ignored, while module signals it reads / writes are recorded
// as usual. Task bodies never contribute (9.2.2.2.1: "the contents of the tasks do not
// add anything"), and under ImplicitEvent (@*) rules no callee body does (9.2.2.2.2).
void SensitivityCollector::handle(const CallExpression& c) {
    note_call_writes(c);
    // A query of a block's mode is not a read this walk lists, so a process that waits on the mode would
    // not wake when it changes (E0085). A static block's mode is a signal, but this walk lists no signal
    // for it. An object's mode is a sensitivity only where this walk lists an object's property, which is
    // ImplicitEvent (@*, see handle(MemberAccessExpression)); always_comb does not (LRM 9.2.2.2.1, note 57).
    if (mode_read == nullptr) {
        const ConstraintBlockSymbol* block = queried_block(c);
        if (block != nullptr &&
            (block->flags.has(slang::ast::ConstraintBlockFlags::Static) || mode != SensitivityMode::Comb)) {
            mode_read = &c;
        }
    }
    const Expression* receiver = c.thisClass();
    // A virtual interface is no class object: a method called through one is a
    // hierarchical call, analyzed as a normal function (9.2.2.2.1).
    const bool object_call = receiver != nullptr && receiver->type->getCanonicalType().isClass();
    if (object_call) {
        read_object(*receiver);
    } else if (receiver != nullptr) {
        receiver->visit(*this);
    }
    // In a callee's body the reads are not found by expression.
    if (!scope.in_callee) {
        refuse_unwatched_default(c);
    }
    for (const Expression* arg : c.arguments()) {
        arg->visit(*this);
    }
    if (c.isSystemCall()) {
        // An array method's `with` clause (LRM 7.12) is read by the call. Its iterator is
        // no signal, so it adds nothing.
        const bool outer = in_inner_expression;
        if (const Expression* clause = std::get<1>(c.subroutine).getIteratorInfo().first) {
            in_inner_expression = true;
            clause->visit(*this);
        }
        // What the inline block of a randomize call reads through a handle (18.7) is read
        // as by a statement, also where the call is in a clause or an initializer: a park
        // that cannot evaluate a handle is an error, and no wait is left out.
        const auto* info =
          std::get_if<slang::ast::CallExpression::RandomizeCallInfo>(&std::get<1>(c.subroutine).extraInfo);
        if (info != nullptr && info->inlineConstraints != nullptr) {
            if (info->objectVar != nullptr) { // std::randomize has none
                inline_objects.emplace(info->objectVar, inline_call_receiver(c));
            }
            in_inner_expression = false;
            info->inlineConstraints->visit(*this);
        }
        in_inner_expression = outer;
        return;
    }
    if (mode != SensitivityMode::Comb || object_call) {
        return;
    }
    const SubroutineSymbol& sub = called_subroutine(c);
    if (sub.subroutineKind != SubroutineKind::Function) {
        return;
    }
    CalleeScope inner = scope.enter(c, sub);
    // A body reached only from an initializer or a clause keeps their rule for its handles,
    // so one also called elsewhere is walked again.
    const bool        walked = std::ranges::any_of(
      entered, [&](const auto& b) { return b.first == &sub && b.second.same_reads(inner); });
    if (!walked && enter_body(in_inner_expression ? entered_inner : entered, sub, inner)) {
        const CalleeScope outer = scope;
        scope                   = inner;
        sub.getBody().visit(*this);
        scope = outer;
    }
}

void SensitivityCollector::read_object(const Expression& obj) {
    if (mode != SensitivityMode::Comb) {
        obj.visit(*this);
        return;
    }
    switch (obj.kind) {
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue:
            return;
        case ExpressionKind::ElementSelect: {
            const auto& es = obj.as<ElementSelectExpression>();
            read_object(es.value());
            es.selector().visit(*this);
            return;
        }
        case ExpressionKind::MemberAccess:
            read_object(obj.as<MemberAccessExpression>().value());
            return;
        default:
            obj.visit(*this);
            return;
    }
}

void SensitivityCollector::note_call_writes(const CallExpression& c) {
    const auto note = [this](const Expression& e) {
        if (const slang::ast::Symbol* sym = e.getSymbolReference()) {
            call_written.insert(sym);
        }
    };
    if (c.isSystemCall()) {
        if (!c.arguments().empty() && method_access(c.getSubroutineName()) == Access::Write) {
            note(*c.arguments()[0]);
        }
        return;
    }
    const SubroutineSymbol& sub = called_subroutine(c);
    calls_task                  = calls_task || sub.subroutineKind == SubroutineKind::Task;
    const auto formals          = sub.getArguments();
    for (size_t i = 0; i < formals.size() && i < c.arguments().size(); ++i) {
        if (formals[i]->direction == slang::ast::ArgumentDirection::Ref) {
            note(*c.arguments()[i]);
        }
    }
}

// The receiver of a randomize call with an inline block, null for `this` (LRM 18.7).
static const Expression* inline_call_receiver(const CallExpression& call) {
    const auto args = call.arguments();
    return !args.empty() && args[0]->type->isClass() ? args[0] : nullptr;
}

static bool names_iterator(const Expression& e) {
    struct Scan : slang::ast::ASTVisitor<Scan, slang::ast::VisitFlags::AllGood> {
        bool found = false;
        void handle(const NamedValueExpression& nv) {
            found = found || nv.symbol.kind == SymbolKind::Iterator;
        }
    };
    Scan scan;
    e.visit(scan);
    return scan.found;
}

// Whether `e` names something that lives only inside part of a process: an automatic
// variable or formal, or the variable of a `foreach` or of a `with` clause.
static bool names_local(const Expression& e) {
    return names_iterator(e) || names_automatic_variable(e);
}

// The instance body `sym` is declared in, or null when it is local to a subroutine or a
// block of statements, or declared outside every instance.
const slang::ast::InstanceBodySymbol* declaring_body(const slang::ast::Symbol& sym) {
    for (const Scope* s = sym.getParentScope(); s != nullptr; s = s->asSymbol().getParentScope()) {
        const SymbolKind kind = s->asSymbol().kind;
        if (kind == SymbolKind::InstanceBody) {
            return &s->asSymbol().as<slang::ast::InstanceBodySymbol>();
        }
        if (kind == SymbolKind::Subroutine || kind == SymbolKind::StatementBlock || kind == SymbolKind::ClassType) {
            break;
        }
    }
    return nullptr;
}

const Expression* CalleeScope::evaluable(const Expression& h) const {
    // Variables of a module, an interface or a package only, and none of the placeholder
    // instance whose members stand for those of whichever instance a handle holds.
    struct Scan : slang::ast::ASTVisitor<Scan, slang::ast::VisitFlags::AllGood> {
        const slang::ast::InstanceBodySymbol* iface  = nullptr;
        bool                                  design = true;
        void                                  take(const ValueSymbol& sym) {
            const Scope* s = sym.getParentScope();
            while (s->asSymbol().kind == SymbolKind::GenerateBlock) {
                s = s->asSymbol().getParentScope();
            }
            const SymbolKind kind = s->asSymbol().kind;
            design = design && (kind == SymbolKind::Package || kind == SymbolKind::CompilationUnit ||
                                (kind == SymbolKind::InstanceBody &&
                                 (iface == nullptr ||
                                  !s->asSymbol().as<slang::ast::InstanceBodySymbol>().hasSameType(*iface))));
        }
        void handle(const NamedValueExpression& nv) {
            take(nv.symbol);
        }
        void handle(const HierarchicalValueExpression& hv) {
            take(hv.symbol);
        }
    };
    Scan scan;
    scan.iface = iface;
    h.visit(scan);
    return scan.design && is_speculation_safe(h) ? &h : nullptr;
}

// Whether class `type`, or a class it extends, declares `prop`.
static bool class_has(const slang::ast::Type& type, const slang::ast::ClassPropertySymbol& prop) {
    const slang::ast::Scope* owner = prop.getParentScope();
    for (const ClassType* k = type.getCanonicalType().as_if<ClassType>(); k != nullptr;) {
        if (static_cast<const slang::ast::Scope*>(k) == owner) {
            return true;
        }
        const slang::ast::Type* base = k->getBaseClass();
        k                            = base != nullptr ? base->getCanonicalType().as_if<ClassType>() : nullptr;
    }
    return false;
}

HandleRef CalleeScope::resolve(const Expression& e) const {
    const Expression& h =
      e.kind == ExpressionKind::Conversion ? e.as<ConversionExpression>().operand() : e;
    // In the waiting code's own frame an inferred wait, which parks outside its locals
    // and after a body that may not have evaluated the handle, takes only what cannot
    // fail; a `wait` takes any expression from its test.
    const bool own_frame = !in_callee && !inferred;
    // The iterator of a `with` clause holds an element only while the clause runs.
    if (names_iterator(h)) {
        return {};
    }
    // A handle that a default passes on as it is.
    if (!in_callee && h.kind == ExpressionKind::NamedValue && stands_for_argument(h.as<NamedValueExpression>())) {
        return {};
    }
    // The park evaluates the base of a path again, so only one that can be.
    const auto extends = [&](const HandleRef& object) {
        return object.known() &&
               (object.base == nullptr || is_variable(*object.base) || evaluable(*object.base) != nullptr);
    };
    if (h.kind == ExpressionKind::NamedValue) {
        const ValueSymbol& sym = h.as<NamedValueExpression>().symbol;
        if (in_callee) {
            if (sym.name == "this" || sym.name == "super") {
                return self;
            }
            for (const auto& [formal, actual] : bound) {
                if (formal == &sym) {
                    return actual;
                }
            }
        }
    }
    if (const slang::ast::ClassPropertySymbol* prop = instance_class_prop(h)) {
        if (h.kind == ExpressionKind::MemberAccess) {
            const auto& ma     = h.as<MemberAccessExpression>();
            HandleRef   object = resolve(ma.value());
            if (!extends(object)) {
                return {};
            }
            object.path.push_back({ .prop = prop, .object = ma.value().type });
            object.type = nullptr;
            return object;
        }
        if (in_callee) {
            // A property named by itself, of the object the method runs on. An
            // override's own are not in the class that object is known by.
            HandleRef object = self;
            const slang::ast::Type* type =
              object.type != nullptr ? object.type : (object.base != nullptr ? object.base->type : nullptr);
            if (!extends(object) || type == nullptr || !class_has(*type, *prop)) {
                return {};
            }
            object.path.push_back({ .prop = prop, .object = type });
            object.type = nullptr;
            return object;
        }
    }
    if (own_frame || (!in_callee && h.kind == ExpressionKind::NamedValue && !names_local(h))) {
        return { .base = &h };
    }
    return { .base = evaluable(h) };
}

// Whether `sub` assigns its formal `formal`, or passes it where it can be assigned.
static bool assigns(const SubroutineSymbol& sub, const slang::ast::Symbol& formal) {
    struct Scan : slang::ast::ASTVisitor<Scan, slang::ast::VisitFlags::AllGood> {
        const slang::ast::Symbol* formal = nullptr;
        bool                      found  = false;
        void handle(const AssignmentExpression& a) {
            found = found || a.left().getSymbolReference() == formal;
            visitDefault(a);
        }
        void handle(const CallExpression& c) {
            if (!c.isSystemCall()) {
                const auto formals = std::get<0>(c.subroutine)->getArguments();
                for (size_t i = 0; i < formals.size() && i < c.arguments().size(); ++i) {
                    found = found || (formals[i]->direction == slang::ast::ArgumentDirection::Ref &&
                                      c.arguments()[i]->getSymbolReference() == formal);
                }
            }
            visitDefault(c);
        }
    };
    Scan scan;
    scan.formal = &formal;
    sub.getBody().visit(scan);
    return scan.found;
}

CalleeScope CalleeScope::enter(const CallExpression& call, const SubroutineSymbol& sub) const {
    CalleeScope inner{ .inferred = inferred, .in_callee = true, .active = active };
    inner.active.push_back(&sub);
    const Expression* receiver = call.thisClass();
    const bool        vif = receiver != nullptr && receiver->type->getCanonicalType().isVirtualInterface();
    // Recursion passes other objects and handles at every depth.
    const bool recursive = std::ranges::find(active, &sub) != active.end();
    if (vif) {
        inner.iface = &receiver->type->getCanonicalType().as<slang::ast::VirtualInterfaceType>().iface.body;
        if (!recursive) {
            inner.handle = resolve(*receiver);
        }
    } else if (iface != nullptr) {
        if (const slang::ast::InstanceBodySymbol* body = declaring_body(sub);
            body != nullptr && body->hasSameType(*iface)) {
            inner.iface  = iface;
            inner.handle = handle;
        }
    }
    if (recursive) {
        return inner;
    }
    const Scope* owner = sub.getParentScope();
    if (sub.thisVar != nullptr && owner != nullptr && owner->asSymbol().kind == SymbolKind::ClassType) {
        const slang::ast::Type& declaring = owner->asSymbol().as<ClassType>();
        if (receiver == nullptr) {
            inner.self = in_callee ? self : HandleRef{ .from_this = true, .type = &declaring };
        } else if (!vif) {
            inner.self = resolve(*receiver);
            if (inner.self.known() && inner.self.type == nullptr) {
                inner.self.type = receiver->type;
            }
        }
    }
    const auto formals = sub.getArguments();
    for (size_t i = 0; i < formals.size() && i < call.arguments().size(); ++i) {
        const slang::ast::Type& type = formals[i]->getType().getCanonicalType();
        if (formals[i]->direction != slang::ast::ArgumentDirection::In ||
            (!type.isVirtualInterface() && !type.isClass()) || assigns(sub, *formals[i])) {
            continue;
        }
        if (HandleRef actual = resolve(*call.arguments()[i]); actual.known()) {
            inner.bound.emplace_back(formals[i], std::move(actual));
        }
    }
    return inner;
}

bool enter_body(EnteredBodies& entered, const SubroutineSymbol& sub, CalleeScope& scope) {
    // A chain of calls with different arguments at each level has exponentially many
    // scopes. Past a few, a body is walked with no handle known, which covers them all.
    constexpr auto kScopesPerBody = 8;
    if (std::ranges::count_if(entered, [&](const auto& b) { return b.first == &sub; }) >= kScopesPerBody) {
        scope.handle = {};
        scope.self   = {};
        scope.bound.clear();
    }
    if (std::ranges::any_of(entered,
                            [&](const auto& b) { return b.first == &sub && b.second.same_reads(scope); })) {
        return false;
    }
    entered.emplace_back(&sub, scope);
    return true;
}

std::optional<VifRead> CalleeScope::member(const MemberAccessExpression& ma) const {
    const SymbolKind kind = ma.member.kind;
    if (!ma.value().type->getCanonicalType().isVirtualInterface() || kind == SymbolKind::Parameter ||
        kind == SymbolKind::Specparam || kind == SymbolKind::EnumValue || (inferred && ma.type->isEvent())) {
        return std::nullopt;
    }
    return VifRead{ .handle    = in_callee ? resolve(ma.value()) : HandleRef{ .base = &ma.value() },
                    .member    = &ma.member,
                    .in_callee = in_callee };
}

std::optional<VifRead> CalleeScope::bare_member(const slang::ast::Symbol& sym) const {
    if (iface == nullptr || (sym.kind != SymbolKind::Variable && sym.kind != SymbolKind::Net &&
                             sym.kind != SymbolKind::ClockVar)) {
        return std::nullopt;
    }
    const slang::ast::InstanceBodySymbol* body = declaring_body(sym);
    if (body == nullptr || !body->hasSameType(*iface) || (inferred && sym.as<ValueSymbol>().getType().isEvent())) {
        return std::nullopt;
    }
    return VifRead{ .handle = handle, .member = &sym, .in_callee = true, .bare = true };
}

void SensitivityCollector::mark_stable_handles() {
    // Whether a handle expression reads only what the process leaves alone, and gives the
    // same again. A call can read anything or have an effect, so it does not count as that,
    // and neither does an assignment.
    struct Scan : slang::ast::ASTVisitor<Scan, slang::ast::VisitFlags::AllGood> {
        SensitivityCollector* c      = nullptr;
        bool                  stable = true;

        void take(const ValueSymbol& sym) {
            if (sym.kind == SymbolKind::Parameter || sym.kind == SymbolKind::Specparam ||
                sym.kind == SymbolKind::EnumValue) {
                return;
            }
            // The object of an inline block is what the receiver of its call holds.
            if (const auto it = c->inline_objects.find(&sym); it != c->inline_objects.end()) {
                if (it->second != nullptr) {
                    it->second->visit(*this);
                }
                return;
            }
            const std::optional<ir::Signal> sig = c->lookup(sym);
            // A `foreach` loop variable is written by the loop, which is no assignment.
            stable = stable && sym.kind != SymbolKind::Iterator && !c->call_written.contains(&sym) && sig &&
                     !c->written.contains(static_cast<uint32_t>(*sig));
        }
        void handle(const NamedValueExpression& nv) {
            take(nv.symbol);
        }
        void handle(const HierarchicalValueExpression& hv) {
            take(hv.symbol);
        }
        void handle(const MemberAccessExpression& ma) {
            stable = stable && !c->written_members.contains(&ma.member);
            visitDefault(ma);
        }
        void handle(const CallExpression&) {
            stable = false;
        }
        void handle(const AssignmentExpression&) {
            stable = false;
        }
        void handle(const UnaryExpression& u) {
            stable = stable && u.op != UnaryOperator::Preincrement && u.op != UnaryOperator::Postincrement &&
                     u.op != UnaryOperator::Predecrement && u.op != UnaryOperator::Postdecrement;
            visitDefault(u);
        }
    };
    const auto stable = [this](const Expression& handle) {
        Scan scan;
        scan.c = this;
        handle.visit(scan);
        return scan.stable && !calls_task;
    };
    // A callee may have read under a test of the handle, which the park then finds null.
    for (VifRead& r : handles.vif) {
        r.stable_handle = r.in_callee || stable(*r.handle.base);
    }
    // A wait on a handle the process changes would evaluate it to something the initializer
    // or clause did not read through, so none is made. A member an interface function
    // writes is no input of the block that calls it (9.2.2.2.1).
    std::erase_if(handles.vif, [this](const VifRead& r) {
        return (r.inner && !r.stable_handle) ||
               (r.bare && r.handle.known() && std::ranges::any_of(written_bare, [&](const VifRead& w) {
                    return w.handle.known() && same_place(w, r);
                }));
    });
    drop_written_reads(handles.vif, written_vif);
    for (const Expression* pe : inner_props) {
        if (stable(pe->as<MemberAccessExpression>().value())) {
            handles.props.push_back(pe);
        }
    }
}

// A member reached through a handle. A virtual-interface member is a signal of the
// instance the handle names (LRM 25.9): it joins the sensitivity beside the handle
// itself, in `always @*` (9.4.2.2: every variable the statement reads) and in
// `always_comb` (9.2.2.2.1's exemption is for class objects only). A non-static class
// property joins it in `always @*` the same way, and adds nothing at all to an
// `always_comb`, handle included. In an initializer or a `with` clause, a handle is named
// only if the park can evaluate it: it holds nothing local to the process, whose scope the
// park is outside, and evaluating it has no effect and cannot fail (is_speculation_safe),
// since the body may never have evaluated it. A parameter or an enum value never changes,
// so only the handle it is reached through is read.
void SensitivityCollector::handle(const MemberAccessExpression& ma) {
    const auto unnameable = [this](const Expression& h) {
        return in_inner_expression && (names_local(h) || !is_speculation_safe(h));
    };
    if (ma.value().type->getCanonicalType().isVirtualInterface()) {
        if (std::optional<VifRead> read = scope.member(ma); read && (read->in_callee || !unnameable(ma.value()))) {
            read->inner = in_inner_expression && !read->in_callee;
            add_vif_read(handles.vif, *read);
        }
        visitDefault(ma);
        return;
    }
    if (instance_class_prop(ma) != nullptr) {
        if (mode == SensitivityMode::Comb) {
            read_object(ma.value());
            return;
        }
        if (level_waited_prop(ma) != nullptr && !unnameable(ma.value())) {
            (in_inner_expression ? inner_props : handles.props).push_back(&ma);
        }
    }
    visitDefault(ma);
}

// Whether this node, ignoring its children, is safe to evaluate eagerly.
bool SpeculationScan::node_safe(const slang::ast::Expression& e) {
    switch (e.kind) {
        // Literals: no storage read, nothing to trap on.
        case ExpressionKind::IntegerLiteral:
        case ExpressionKind::RealLiteral:
        case ExpressionKind::TimeLiteral:
        case ExpressionKind::UnbasedUnsizedIntegerLiteral:
        case ExpressionKind::NullLiteral:
        case ExpressionKind::UnboundedLiteral:
        case ExpressionKind::StringLiteral:
        // Pure value construction over the operands.
        case ExpressionKind::BinaryOp:
        case ExpressionKind::ConditionalOp:
        case ExpressionKind::Inside:
        case ExpressionKind::ValueRange:
        case ExpressionKind::Concatenation:
        case ExpressionKind::Streaming:
        case ExpressionKind::Conversion:
        case ExpressionKind::TaggedUnion:
        case ExpressionKind::SimpleAssignmentPattern:
        case ExpressionKind::StructuredAssignmentPattern:
        case ExpressionKind::ReplicatedAssignmentPattern:
        // Indexing: out of range is a defined default, never a trap.
        case ExpressionKind::ElementSelect:
        case ExpressionKind::RangeSelect:
        // A named interface instance where a virtual interface is expected
        // (LRM 25.9); unlike a virtual-interface handle it cannot be null.
        case ExpressionKind::ArbitrarySymbol:
            return true;
        case ExpressionKind::Replication:
            // A packed replication's multiplier is an elaboration-time
            // constant: pure value construction, no trap. A STRING
            // replication may carry a RUNTIME multiplier (the deliberate
            // LRM 11.4.12.1 deviation, see lower_expr's Replication case),
            // and a negative or x/z value there is a located fatal — a
            // trap, so it must not run unless its arm is chosen.
            return !e.type->getCanonicalType().isString();
        case ExpressionKind::UnaryOp:
            switch (e.as<UnaryExpression>().op) {
                case UnaryOperator::Preincrement:
                case UnaryOperator::Postincrement:
                case UnaryOperator::Predecrement:
                case UnaryOperator::Postdecrement:
                    return false;
                default:
                    return true;
            }
        case ExpressionKind::NamedValue:
            return !is_ref_formal(e.as<NamedValueExpression>().symbol);
        case ExpressionKind::HierarchicalValue:
            return !is_ref_formal(e.as<HierarchicalValueExpression>().symbol);
        case ExpressionKind::MemberAccess:
            return member_base_safe(e.as<MemberAccessExpression>());
        default:
            // Call; Assignment; NewClass / NewArray / NewCovergroup (a heap
            // allocation and a GC safepoint -- and a constructor-less `new` has
            // no call inside it for a blacklist to have caught); CopyClass (a
            // virtual dispatch through a possibly-null source); Dist; MinTypMax;
            // ClockingEvent; AssertionInstance; DataType; TypeReference;
            // LValueReference; EmptyArgument; Invalid.
            return false;
    }
}

// A read of a `ref` formal emits a relocation-epoch check that is a located
// fatal by default (docs/design/data-model.md), so it
// is not speculatable even though it is spelled as a bare name.
bool SpeculationScan::is_ref_formal(const slang::ast::Symbol& sym) {
    const auto* fa = sym.as_if<slang::ast::FormalArgumentSymbol>();
    return fa != nullptr && fa->direction == slang::ast::ArgumentDirection::Ref;
}

// `obj.m` traps whenever the base has to be dereferenced or tag-checked. A
// BARE property inside a method is not this case: it arrives as a NamedValue on
// the ClassPropertySymbol and derefs `this`, which cannot be null.
bool SpeculationScan::member_base_safe(const MemberAccessExpression& ma) {
    const slang::ast::Type& bt = ma.value().type->getCanonicalType();
    return !bt.isClass() && !bt.isVirtualInterface() && !bt.isTaggedUnion();
}

bool is_speculation_safe(const slang::ast::Expression& e) {
    SpeculationScan s;
    e.visit(s);
    return !s.unsafe;
}

bool has_user_call(const slang::ast::Expression& e) {
    UserCallScan s;
    e.visit(s);
    return s.found;
}

// The module instance a scope depends on, or null when it depends on none: a
// package or `$unit` scope. A class specialization depends on every type it is
// specialized with, so a `$unit` generic named with a module's own class
// (`Factory#(Packet)`) belongs to that module, not to the package scope it is
// declared in, and so does a class nested in one. Returns the instance's body, or
// the root for a scope outside every instance and package.
const Scope* enclosing_instance_scope(const Scope* s);

static const Scope* enclosing_instance_scope_impl(const Scope* s, std::vector<const Scope*>& seen);

// The same for a type: the instance body of the first type it is built from that
// a module declares (a class, an enum, a struct, a union, through any array or
// queue of them), else null. Packed integer types depend on no instance: a
// `logic [W-1:0]` is the same type wherever the same width comes from.
static const Scope* instance_scope_of_type(const slang::ast::Type& t, std::vector<const Scope*>& seen) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (const auto* cls = ct.as_if<ClassType>()) {
        return enclosing_instance_scope_impl(cls, seen);
    }
    if (ct.isEnum() || ct.isStruct() || ct.isUnion()) {
        return enclosing_instance_scope_impl(ct.getParentScope(), seen);
    }
    if (const auto* aa = ct.as_if<slang::ast::AssociativeArrayType>()) {
        if (const Scope* s = instance_scope_of_type(*aa->indexType, seen)) {
            return s;
        }
    }
    if (ct.isUnpackedArray() || ct.isPackedArray()) {
        return instance_scope_of_type(*ct.getArrayElementType(), seen);
    }
    return nullptr;
}

static const Scope* enclosing_instance_scope_impl(const Scope* s, std::vector<const Scope*>& seen) {
    while (s != nullptr) {
        for (const Scope* prev : seen) {
            if (prev == s) {
                return nullptr;
            }
        }
        seen.push_back(s);
        const Symbol& sym = s->asSymbol();
        switch (sym.kind) {
            case SymbolKind::Package:
            case SymbolKind::CompilationUnit:
                return nullptr;
            case SymbolKind::InstanceBody:
            case SymbolKind::Root:
                return s;
            case SymbolKind::ClassType:
                if (sym.as<ClassType>().genericClass != nullptr) {
                    for (const auto& tp : sym.as<ClassType>().membersOfType<TypeParameterSymbol>()) {
                        // A type parameter's default anonymous struct, union, or enum has
                        // this ClassType as its parent scope; `seen` breaks that cycle.
                        if (const Scope* local = instance_scope_of_type(tp.targetType.getType(), seen)) {
                            return local;
                        }
                    }
                }
                s = sym.getParentScope();
                break;
            default:
                s = sym.getParentScope();
                break;
        }
    }
    return nullptr;
}

const Scope* enclosing_instance_scope(const Scope* s) {
    std::vector<const Scope*> seen;
    return enclosing_instance_scope_impl(s, seen);
}

// The root (top-level) instance whose hierarchy ultimately contains `scope`, or
// null when it sits in no elaborated instance. A module's members hang off an
// InstanceBodySymbol whose own parent scope is the *declaration* site, so
// climbing a level steps across the body/InstanceSymbol pair through
// parentInstance — the same walk control_depth uses.
const InstanceSymbol* owning_top(const Scope* scope) {
    const InstanceSymbol* top = nullptr;
    while (scope != nullptr) {
        const Symbol& sym = scope->asSymbol();
        if (sym.kind != SymbolKind::InstanceBody) {
            scope = sym.getParentScope();
            continue;
        }
        const InstanceSymbol* parent = sym.as<InstanceBodySymbol>().parentInstance;
        if (parent == nullptr) {
            return nullptr; // a body slang elaborated without an instance
        }
        top   = parent;
        scope = parent->getParentScope();
    }
    return top;
}

const InstanceSymbol* owning_top(const SubroutineSymbol& sub) {
    return owning_top(sub.getParentScope());
}

namespace {

// Every call, in any top or outside them all, of a task or function that a
// different top-level module's instances declare (`a.f()` in `top`).
struct ForeignCallScan : ScopeConditionVisitor<ForeignCallScan> {
    using ScopeConditionVisitor<ForeignCallScan>::handle;
    ForeignCalls& out;
    // The top-level instance being walked; null in a package or `$unit`.
    const InstanceSymbol* top = nullptr;

    explicit ForeignCallScan(ForeignCalls& o)
      : out(o) {}

    void handle(const InstanceSymbol& inst) {
        if (top == nullptr && inst.getParentScope()->asSymbol().kind == SymbolKind::Root) {
            top = &inst;
            visitDefault(inst);
            top = nullptr;
            return;
        }
        visitDefault(inst);
    }

    void handle(const CallExpression& call) {
        // A call through a virtual interface runs each instance's own body
        // (Module::vif_methods), never the placeholder subroutine whose parent
        // slang set to whichever top first declared the virtual type (LRM 25.9).
        const bool vif_call =
          call.thisClass() != nullptr && call.thisClass()->type->getCanonicalType().isVirtualInterface();
        if (!call.isSystemCall() && !vif_call) {
            const SubroutineSymbol& sub = called_subroutine(call);
            if (const InstanceSymbol* callee = owning_top(sub);
                callee != nullptr && callee != top && is_instance_subroutine(sub)) {
                if (out.fns.try_emplace(&sub).second) {
                    out.order.push_back(&sub);
                }
            }
        }
        visitDefault(call);
    }

    // Whether `sub` is a subroutine of an instance's own scope, which is what a
    // hierarchical call names: not a method (an object carries its own class) and
    // not a DPI import (a declaration of a C function, with no state).
    static bool is_instance_subroutine(const SubroutineSymbol& sub) {
        if (sub.flags.has(slang::ast::MethodFlags::DPIImport)) {
            return false;
        }
        for (const Scope* s = sub.getParentScope(); s != nullptr; s = s->asSymbol().getParentScope()) {
            if (s->asSymbol().kind == SymbolKind::ClassType) {
                return false;
            }
            if (s->asSymbol().kind == SymbolKind::InstanceBody) {
                return true;
            }
        }
        return false;
    }
};

} // namespace

void collect_foreign_calls(const slang::ast::RootSymbol& root, ForeignCalls& out) {
    ForeignCallScan scan(out);
    root.visit(scan);
}

const Scope* unit_frame(const Scope* scope) {
    if (const Scope* body = enclosing_instance_scope(scope);
        body != nullptr && body->asSymbol().kind == SymbolKind::InstanceBody) {
        return body;
    }
    for (const Scope* s = scope; s != nullptr; s = s->asSymbol().getParentScope()) {
        const SymbolKind kind = s->asSymbol().kind;
        if (kind == SymbolKind::Package || kind == SymbolKind::CompilationUnit) {
            return s;
        }
    }
    return nullptr;
}

namespace {

// A name as slang writes it in a path: escaped when it is not a plain identifier.
std::string path_name(std::string_view name) {
    const auto escaped = [&] {
        if (name.empty()) {
            return false;
        }
        if (!slang::isValidCIdChar(name[0]) || slang::isDecimalDigit(name[0])) {
            return true;
        }
        return std::ranges::any_of(name.substr(1), [](char c) { return !slang::isValidCIdChar(c) && c != '$'; });
    };

    return escaped() ? "\\" + std::string(name) + " " : std::string(name);
}

// The typedef that declares an anonymous struct, union or enum type: the alias in its
// scope that names it directly (an alias of that alias names the same type again).
const Symbol* declaring_typedef(const slang::ast::Type& t) {
    const Scope* scope = t.getParentScope();
    if (scope == nullptr) {
        return nullptr;
    }
    for (const Symbol& m : scope->members()) {
        if (const auto* alias = m.as_if<slang::ast::TypeAliasType>();
            alias != nullptr && &alias->targetType.getType() == &t) {
            return alias;
        }
    }

    return nullptr;
}

// A type as an argument of a specialization writes it. Types are matched by their
// canonical form (the key slang caches a specialization under), so a typedef is
// followed to what it names: one type has one spelling, whichever alias reached it.
// A class is written by its path and the types an array holds by theirs, since those
// are the types that two scopes can each declare under one name; a struct, union or
// enum by the typedef that declares it, in the scope that holds it.
std::string type_path(const slang::ast::Type& type, const Scope* frame) {
    const slang::ast::Type& t = type.getCanonicalType();
    switch (t.kind) {
        case SymbolKind::ClassType:
            return unit_path(t, frame);
        case SymbolKind::FixedSizeUnpackedArrayType: {
            const auto& a = t.as<slang::ast::FixedSizeUnpackedArrayType>();
            return type_path(a.elementType, frame) + "$[" + std::to_string(a.range.left) + ":" +
                   std::to_string(a.range.right) + "]";
        }
        case SymbolKind::DynamicArrayType:
            return type_path(t.as<slang::ast::DynamicArrayType>().elementType, frame) + "$[]";
        case SymbolKind::QueueType: {
            const auto& q = t.as<slang::ast::QueueType>();
            return type_path(q.elementType, frame) + "$[$" +
                   (q.maxBound != 0 ? ":" + std::to_string(q.maxBound) : std::string()) + "]";
        }
        case SymbolKind::AssociativeArrayType: {
            const auto& a = t.as<slang::ast::AssociativeArrayType>();
            return type_path(a.elementType, frame) + "$[" +
                   (a.indexType != nullptr ? type_path(*a.indexType, frame) : std::string("*")) + "]";
        }
        case SymbolKind::EnumType:
        case SymbolKind::PackedStructType:
        case SymbolKind::UnpackedStructType:
        case SymbolKind::PackedUnionType:
        case SymbolKind::UnpackedUnionType:
            if (const Symbol* alias = declaring_typedef(t)) {
                return unit_path(*alias, frame);
            }
            // Declared where no typedef names it: it names itself with a number of its
            // own (`s$12`), which no other type shares.
            return t.toString();
        default:
            return t.toString();
    }
}

// The arguments of a specialization (LRM 8.25), `#(a,b)`: a type parameter as
// type_path writes it and a value parameter as the whole of its value, which
// slang's own rendering shortens past 128 bits.
std::string class_arguments(const ClassType& cls, const Scope* frame) {
    std::string out   = "#(";
    bool        first = true;
    for (const Symbol* param : cls.genericParameters) {
        if (!first) {
            out += ',';
        }
        first = false;
        if (const auto* type_param = param->as_if<TypeParameterSymbol>()) {
            out += type_path(type_param->targetType.getType(), frame);
        } else {
            out += param->as<ParameterSymbol>().getValue().toString(slang::SVInt::MAX_BITS, /*exactUnknowns=*/true);
        }
    }
    out += ')';

    return out;
}

// One symbol's own segment of a path.
std::string own_segment(const Symbol& sym, const Scope* frame) {
    switch (sym.kind) {
        case SymbolKind::GenerateBlockArray:
            return sym.name.empty() ? sym.as<GenerateBlockArraySymbol>().getExternalName() : path_name(sym.name);
        case SymbolKind::GenerateBlock: {
            const auto& block = sym.as<GenerateBlockSymbol>();
            if (const slang::SVInt* index = block.getArrayIndex()) {
                return "[" + index->toString(slang::LiteralBase::Decimal, false) + "]";
            }
            return sym.name.empty() ? block.getExternalName() : path_name(sym.name);
        }
        case SymbolKind::ClassType: {
            const auto& cls = sym.as<ClassType>();
            return path_name(sym.name) + (cls.genericClass != nullptr ? class_arguments(cls, frame) : std::string());
        }
        default:
            return path_name(sym.name);
    }
}

} // namespace

std::string unit_path(const Symbol& sym, const Scope* frame) {
    std::string  own    = own_segment(sym, frame);
    const Scope* parent = sym.getParentScope();
    if (parent == nullptr || parent == frame) {
        return own;
    }
    const Symbol& ps = parent->asSymbol();
    std::string   up;
    switch (ps.kind) {
        case SymbolKind::Root:
            return own;
        case SymbolKind::CompilationUnit:
            // slang leaves `$unit` out of a path, which is only unambiguous while the
            // path is absolute: from a frame, a name of `$unit` has to differ from one
            // the frame declares. A package is a member of `$unit` and named alone.
            return frame == nullptr || sym.kind == SymbolKind::Package ? own : "$unit::" + own;
        case SymbolKind::InstanceBody: {
            // The body is not the frame, so this is another instance's member: named
            // by where that instance is.
            const InstanceSymbol* inst = ps.as<InstanceBodySymbol>().parentInstance;
            up                         = inst != nullptr ? inst->getHierarchicalPath() : path_name(ps.name);
            break;
        }
        default:
            up = unit_path(ps, frame);
            break;
    }
    if (own.empty()) {
        return up;
    }
    if (up.empty()) {
        return own;
    }
    if (own.front() == '[') {
        return up + own;
    }
    const bool scoped =
      ps.kind == SymbolKind::Package || ps.kind == SymbolKind::ClassType || ps.kind == SymbolKind::CovergroupType;

    return up + (scoped ? "::" : ".") + own;
}

namespace {

// Whether an expression names the variable other than as the whole target of a
// plain assignment. A compound assignment, a select or member of it, and an
// increment all read it first, so they count.
struct VarMention : ASTVisitor<VarMention, VisitFlags::Expressions> {
    const ValueSymbol& var;
    bool               found = false;

    explicit VarMention(const ValueSymbol& v)
      : var(v) {}

    static bool is_whole(const ValueSymbol& var, const Expression& e) {
        return e.kind == ExpressionKind::NamedValue && &e.as<NamedValueExpression>().symbol == &var;
    }

    void handle(const NamedValueExpression& nv) {
        if (&nv.symbol == &var) {
            found = true;
        }
    }

    void handle(const AssignmentExpression& a) {
        a.right().visit(*this);
        if (a.isCompound() || !is_whole(var, a.left())) {
            a.left().visit(*this);
        }
    }
};

// Flow analysis of one function body for its implicit return variable: whether
// the value the variable holds on entry can be observed. `written` is true when
// every path reaching a statement has overwritten the whole variable, and each
// visit returns the same for the paths that leave the statement by falling off
// its end. A path that does not fall through (`return`, `break`) carries no value
// to what follows, so it counts as written. A loop body may run zero times, so
// nothing it writes counts afterwards. A pattern, a nested assignment, a fork and
// every statement kind not modeled count as observed: wrongly persisting only
// costs time, wrongly resetting changes the result.
struct EntryValueFlow {
    const ValueSymbol& var;
    bool               observed = false;

    explicit EntryValueFlow(const ValueSymbol& v)
      : var(v) {}

    void reads(const Expression& e, bool written) {
        if (written || observed) {
            return;
        }
        VarMention m(var);
        e.visit(m);
        observed = m.found;
    }

    bool expr_stmt(const Expression& e, bool written) {
        if (e.kind != ExpressionKind::Assignment) {
            reads(e, written);
            return written;
        }
        const auto& a = e.as<AssignmentExpression>();
        reads(a.right(), written);
        if (!a.isCompound() && VarMention::is_whole(var, a.left())) {
            return true;
        }
        reads(a.left(), written);
        return written;
    }

    bool stmt(const Statement& s, bool written) {
        switch (s.kind) {
            case StatementKind::Empty:
                return written;
            case StatementKind::List:
                for (const Statement* c : s.as<StatementList>().list) {
                    written = stmt(*c, written);
                }
                return written;
            case StatementKind::Block:
                // A fork's branches run concurrently, so no order of writes and reads is known.
                if (s.as<BlockStatement>().blockKind != StatementBlockKind::Sequential) {
                    observed = true;
                    return true;
                }
                return stmt(s.as<BlockStatement>().body, written);
            case StatementKind::VariableDeclaration:
                if (const Expression* init = s.as<VariableDeclStatement>().symbol.getInitializer()) {
                    reads(*init, written);
                }
                return written;
            case StatementKind::ExpressionStatement:
                return expr_stmt(s.as<ExpressionStatement>().expr, written);
            case StatementKind::Return: {
                const Expression* value = s.as<ReturnStatement>().expr;
                if (value != nullptr) {
                    // LRM 13.4.1: the returned expression overrides the variable.
                    reads(*value, written);
                } else if (!written) {
                    observed = true; // `return;` hands the caller the variable.
                }
                return true;
            }
            case StatementKind::Continue:
            case StatementKind::Break:
                return true;
            case StatementKind::Conditional: {
                const auto& c = s.as<ConditionalStatement>();
                for (const auto& cond : c.conditions) {
                    reads(*cond.expr, written);
                    observed = observed || cond.pattern != nullptr;
                }
                const bool t = stmt(c.ifTrue, written);
                const bool f = c.ifFalse != nullptr ? stmt(*c.ifFalse, written) : written;
                return t && f;
            }
            case StatementKind::Case: {
                const auto& c = s.as<CaseStatement>();
                reads(c.expr, written);
                bool all = true;
                for (const auto& item : c.items) {
                    for (const Expression* label : item.expressions) {
                        reads(*label, written);
                    }
                    all = stmt(*item.stmt, written) && all;
                }
                // No item taken: the default, or nothing at all.
                const bool rest = c.defaultCase != nullptr ? stmt(*c.defaultCase, written) : written;
                return all && rest;
            }
            case StatementKind::ForLoop: {
                const auto& f = s.as<ForLoopStatement>();
                for (const Expression* init : f.initializers) {
                    written = expr_stmt(*init, written);
                }
                for (const VariableSymbol* v : f.loopVars) {
                    if (const Expression* init = v->getInitializer()) {
                        reads(*init, written);
                    }
                }
                if (f.stopExpr != nullptr) {
                    reads(*f.stopExpr, written);
                }
                stmt(f.body, written);
                for (const Expression* step : f.steps) {
                    reads(*step, written);
                }
                return written;
            }
            case StatementKind::RepeatLoop:
                reads(s.as<RepeatLoopStatement>().count, written);
                stmt(s.as<RepeatLoopStatement>().body, written);
                return written;
            case StatementKind::ForeachLoop:
                reads(s.as<ForeachLoopStatement>().arrayRef, written);
                stmt(s.as<ForeachLoopStatement>().body, written);
                return written;
            case StatementKind::WhileLoop:
                reads(s.as<WhileLoopStatement>().cond, written);
                stmt(s.as<WhileLoopStatement>().body, written);
                return written;
            case StatementKind::DoWhileLoop: {
                const bool after = stmt(s.as<DoWhileLoopStatement>().body, written);
                reads(s.as<DoWhileLoopStatement>().cond, after);
                return after;
            }
            case StatementKind::ForeverLoop:
                stmt(s.as<ForeverLoopStatement>().body, written);
                return written;
            case StatementKind::ImmediateAssertion: {
                const auto& a = s.as<ImmediateAssertionStatement>();
                reads(a.cond, written);
                const bool t = a.ifTrue != nullptr ? stmt(*a.ifTrue, written) : written;
                const bool f = a.ifFalse != nullptr ? stmt(*a.ifFalse, written) : written;
                return t && f;
            }
            case StatementKind::Invalid:
            case StatementKind::Disable:
            case StatementKind::PatternCase:
            case StatementKind::Timed:
            case StatementKind::ConcurrentAssertion:
            case StatementKind::DisableFork:
            case StatementKind::Wait:
            case StatementKind::WaitFork:
            case StatementKind::WaitOrder:
            case StatementKind::EventTrigger:
            case StatementKind::ProceduralAssign:
            case StatementKind::ProceduralDeassign:
            case StatementKind::RandCase:
            case StatementKind::RandSequence:
            case StatementKind::ProceduralChecker:
                observed = true;
                return true;
        }
        observed = true;
        return true;
    }
};

// Every user subroutine a body calls directly, and whether it also does something
// that can run code the call graph does not show: a virtual or imported call, or a
// randomize() that runs the class's pre/post hooks.
struct CalleeScan : ASTVisitor<CalleeScan, VisitFlags::AllGood> {
    std::vector<const SubroutineSymbol*> callees;
    bool                                 opaque = false;

    void handle(const CallExpression& call) {
        if (call.isSystemCall()) {
            opaque = opaque || call.getSubroutineName() == "randomize";
        } else if (call.thisClass() != nullptr && call.thisClass()->type->getCanonicalType().isVirtualInterface()) {
            // A call through a virtual interface resolves to an instance's body at
            // run time rather than the placeholder's, so it may reenter `sub` (LRM 13.4.2).
            opaque = true;
        } else {
            const SubroutineSymbol& callee = called_subroutine(call);
            constexpr auto hidden = MethodFlags::Virtual | MethodFlags::Pure | MethodFlags::DPIImport |
                                    MethodFlags::BuiltIn | MethodFlags::InterfaceExtern | MethodFlags::ModportImport;
            opaque                = opaque || callee.flags.has(hidden);
            callees.push_back(&callee);
        }
        visitDefault(call);
    }
};

// Whether `sub` can be executing again, through its own body, while a call to it
// is still running. A search of the call graph below `sub`, bounded: past the
// bound, or on anything opaque, the answer is yes.
bool function_may_reenter(const SubroutineSymbol& sub) {
    constexpr size_t                            limit = 256;
    std::vector<const SubroutineSymbol*>        work{ &sub };
    ankerl::unordered_dense::set<const Symbol*> seen;
    seen.insert(&sub);
    while (!work.empty()) {
        const SubroutineSymbol* s = work.back();
        work.pop_back();
        CalleeScan scan;
        s->getBody().visit(scan);
        if (scan.opaque) {
            return true;
        }
        for (const SubroutineSymbol* callee : scan.callees) {
            if (callee == &sub) {
                return true;
            }
            if (seen.insert(callee).second) {
                if (seen.size() > limit) {
                    return true;
                }
                work.push_back(callee);
            }
        }
    }
    return false;
}

} // namespace

bool static_return_needs_storage(const SubroutineSymbol& sub) {
    EntryValueFlow flow(*sub.returnValVar);
    const bool     written_at_end = flow.stmt(sub.getBody(), false);
    if (flow.observed || !written_at_end) {
        return true;
    }
    return function_may_reenter(sub);
}

void LocalRefDetector::check(const slang::ast::ValueSymbol& sym) {
    if (locals->contains(&sym)) {
        found = true;
    }
}

void LocalRefDetector::handle(const NamedValueExpression& nv) {
    if (!stands_for_argument(nv)) {
        check(nv.symbol);
    }
}

void LocalRefDetector::handle(const HierarchicalValueExpression& hv) {
    check(hv.symbol);
}

// A declaration's initializer hangs off the SYMBOL, not the statement, so a
// statement walk does not reach it. Without this, `fork begin automatic int k = j;
// ... end join_none` -- LRM 9.3.2's own idiom -- never records the reference to
// `j`, and the child then failed to resolve it as an unknown signal instead of
// capturing it.
void ValueRefScan::handle(const VariableDeclStatement& d) {
    if (const Expression* init = d.symbol.getInitializer()) {
        init->visit(*this);
    }
    visitDefault(d);
}

// A bare in-method CALL is the other way `this` is referenced without being
// written: `exec_task(comp, phase)` inside a method resolves against the enclosing
// `this` (resolve_method_this), and nothing in the expression names it. Without
// this, `this` was not treated as a capture and a fork child calling a sibling
// method failed with "class method call without an object handle" -- which is
// exactly what uvm_task_phase::execute does.
//
// The condition is uses_implicit_object, the one test for a call that needs `this`:
// no explicit receiver, and an instance callee (a pure virtual has a null thisVar in
// slang's degenerate representation, so virtualness counts too), or a bare built-in
// randomization method.
void ValueRefScan::handle(const CallExpression& call) {
    if (implicit_this != nullptr && uses_implicit_object(call)) {
        *implicit_this = true;
    }
    visitDefault(call);
}

void ValueRefScan::handle(const NamedValueExpression& nv) {
    if (!stands_for_argument(nv)) {
        take(nv.symbol);
    }
}

void ValueRefScan::handle(const HierarchicalValueExpression& hv) {
    take(hv.symbol);
}

void ValueRefScan::take(const slang::ast::ValueSymbol& sym) {
    out->insert(&sym);
    if (implicit_this == nullptr) {
        return;
    }
    // A bare `p` inside a method arrives as a NamedValue on the PROPERTY, not as
    // anything rooted at `this` (value_lvalue is what re-roots it), so the `this`
    // reference is implied rather than written and has to be recovered here.
    if (const auto* prop = sym.as_if<slang::ast::ClassPropertySymbol>()) {
        if (prop->lifetime != slang::ast::VariableLifetime::Static) {
            *implicit_this = true;
        }
    }
}

void BoxCandidateScan::handle(const BlockStatement& blk) {
    if (is_fork_block(blk)) {
        ValueRefScan rs;
        rs.out           = &candidates;
        rs.implicit_this = &implicit_this;
        // The INITIALIZER of one of the fork's own declarations is no child's
        // reference: LRM 9.3.2 initializes such a variable "before any processes are
        // spawned", so lower_fork evaluates it in the parent. That is what makes the
        // clause's own carve-out implementable -- referring to a formal passed by
        // reference is legal there even under join_any / join_none, precisely
        // because no child-side access is involved.
        //
        // A `begin ... end` nested inside the fork is a DIFFERENT block, a child,
        // and its declarations are the child's own: the clause's example says the
        // nested `automatic int m = j` "is 4".
        for_each_fork_stmt(blk, [&](const Statement& s) {
            if (s.kind != StatementKind::VariableDeclaration) {
                s.visit(rs);
            }
        });
    }
    visitDefault(blk);
}

void ForkCaptureDetector::check(const slang::ast::ValueSymbol& sym) {
    if (const auto* prop = sym.as_if<slang::ast::ClassPropertySymbol>()) {
        if (prop->lifetime != slang::ast::VariableLifetime::Static) {
            // The property itself is heap storage the child reaches through the
            // handle; what has to travel is the handle.
            if (this_var != nullptr) {
                check(*this_var);
            }
            return;
        }
    }
    if (!locals->contains(&sym) && !(boxed != nullptr && boxed->contains(&sym))) {
        return; // a module signal or a static local: shared storage already
    }
    if (std::find(captured.begin(), captured.end(), &sym) == captured.end()) {
        captured.push_back(&sym);
    }
}

void ForkCaptureDetector::handle(const NamedValueExpression& nv) {
    if (!stands_for_argument(nv)) {
        check(nv.symbol);
    }
}

void ForkCaptureDetector::handle(const HierarchicalValueExpression& hv) {
    check(hv.symbol);
}

// A declaration's initializer hangs off the SYMBOL, not the statement, so a
// statement walk does not reach it. Without this, `fork begin automatic int k = j;
// ... end join_none` -- LRM 9.3.2's own idiom -- never records the reference to
// `j`, and the child then failed to resolve it as an unknown signal instead of
// capturing it.
void ForkCaptureDetector::handle(const VariableDeclStatement& d) {
    if (const Expression* init = d.symbol.getInitializer()) {
        init->visit(*this);
    }
    visitDefault(d);
}

// A bare in-method CALL references `this` without naming it, exactly as a bare
// property reference does: resolve_method_this resolves it against the enclosing
// method's handle, so that handle is what has to travel. Without this a child
// calling a sibling method compiled to a call with no receiver and was refused
// ("class method call without an object handle") -- which is what
// uvm_task_phase::execute does with `exec_task(comp, phase)`.
//
// Same condition as ValueRefScan (uses_implicit_object).
void ForkCaptureDetector::handle(const CallExpression& call) {
    if (this_var != nullptr && uses_implicit_object(call)) {
        check(*this_var);
    }
    visitDefault(call);
}

void ReactiveSafetyChecker::reject(Code rule, std::string_view what, std::string_view why) {
    if (reason.empty()) {
        code   = rule;
        reason = std::string(what)
                   .append(copy == Copy::Pended ? " in an assertion action block is not supported: "
                                                : " in the action block of a strong assertion is not supported: ")
                   .append(why);
    }
}

// A construct that suspends and nothing more. Legal in the pended copy, where
// the wake carries the handle's home region -- and a delay is now one of them:
// a wheel timer records its target as a parked handle, so it fires into the
// reactive ring of the slot it matures in and that slot's drain resumes it
// there (emit_delay_timer / emit_wake_push in ir/llvm/sched/Scheduler.cpp). Never legal in
// the inlined copy, which has no second resume at all.
//
// So `#0`, `#5` and a run-time `#d` are one case here rather than three. They
// used to be told apart by constant-folding the amount, because only `#0` had
// a region to come back through; the fold is gone with the distinction.
void ReactiveSafetyChecker::suspends(std::string_view what) {
    if (copy == Copy::Inlined) {
        reject(E(40), what, kFinalCopy);
    }
}

void ReactiveSafetyChecker::handle(const AssignmentExpression& a) {
    // A plain `x <= y` is fine: LRM 4.4.2.8 gives the reactive region set its
    // own update region, and the backend commits it there (re_nba.commit).
    //
    // A DELAYED or event-controlled one is not, and the reason is the commit
    // and not the wake -- none of the three forms suspends the process that
    // issues it, so the parked handle has nothing to say about them. The update
    // lands in a LATER time slot, where the backend performs it in that slot's
    // ordinary NBA region rather than its Re-NBA one, and 4.4.2.8 scopes Re-NBA
    // to updates issued from the reactive region set without saying which
    // slot's region a delayed one belongs to. The LRM does not settle it, so it
    // is refused rather than guessed; check_backend
    // (ir/BackendCheck.cpp) refuses the same three tags.
    if (a.timingControl != nullptr) {
        reject(E(2),
               "an intra-assignment delay",
               "the update commits in a later time slot's ordinary NBA region rather than that "
               "slot's Re-NBA region, and which of the two LRM 4.4.2.8 means for an assignment "
               "issued from reactive code is not settled");
    }
    visitDefault(a);
}

void ReactiveSafetyChecker::handle(const CallExpression& c) {
    // A system task ($display / $error / ...) is zero-time by construction. A
    // user task is not, and clotho does not trace the body -- so it cannot rule
    // out a construct this walk would have refused had the user written it in
    // the action block itself: a `forever`, an intra-assignment delay, a
    // deferred immediate assertion. Suspending is no longer among them.
    //
    // Sharing the task with ordinary code is no longer among them either. That
    // used to be a second, independent reason -- a body records one home region
    // and is lowered once -- and the backend refused it separately; LRM 24.3.1
    // now puts the home on the THREAD, so a shared body reads its caller's
    // (build_shared_home_fns in ir/DesignQueries.cpp) and the question is settled.
    // What remains is only the untraced-body one.
    //
    // A user *function* needs no check at all: LRM 13.4.4 forbids a timing
    // control in one, so calling it cannot suspend, and a function that cannot
    // suspend is safe to share between reactive and ordinary callers.
    if (c.subroutine.index() == 0 && std::get<0>(c.subroutine)->subroutineKind == SubroutineKind::Task) {
        reject(E(72),
               "a task call",
               "clotho does not trace the body, so it cannot rule out a construct there that "
               "would be refused if it were written here");
    }
    // Arguments only, rather than visitDefault: a call's other child nodes are
    // the `with` constraint block of a randomize(), which is declarative and
    // holds no statement this walk has anything to say about.
    for (const Expression* arg : c.arguments()) {
        arg->visit(*this);
    }
}

} // namespace clotho::lower
