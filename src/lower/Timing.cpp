// Timing controls: event and wait controls, triggers, and clocking blocks.

#include "lower/Lowerer.h"
#include "lower/RandNames.h"

namespace clotho::lower {

// True if `tc` is an @-style event control (the kinds usable as a process's
// sensitivity), as opposed to a delay (#) or other timing. Only these are
// consumed as sensitivity; everything else reaches lower_stmt's Timed case.
bool Lowerer::is_event_control(const TimingControl& tc) {
    switch (tc.kind) {
        case TimingControlKind::SignalEvent:
        case TimingControlKind::EventList:
        case TimingControlKind::ImplicitEvent:
            return true;
        default:
            return false;
    }
}

// Collect the signal events of a timing control into `out`, descending into
// event lists (@(posedge clk or a or negedge rst)). Each SignalEventControl
// contributes one wait event; an implicit (@*) or other control adds nothing.
// Returns the `iff` guard expression (LRM 9.4.2.3) when the control carries
// one, else null; the caller gates the wake on it. A guard is representable
// only on a single-event control: on a multi-event list the woken process
// cannot tell which event fired, so it cannot select the matching per-event
// guard (the shared-wake engine carries no waking-source id).
const Expression* Lowerer::collect_wait_events(const TimingControl& tc, std::vector<ir::WaitEvent>& out) {
    const Expression* iff      = nullptr;
    uint32_t          n_events = 0;
    collect_wait_events_impl(tc, out, iff, n_events);
    if (iff != nullptr && n_events > 1) {
        // TODO: per-event `iff` in a multi-event list needs waking-source
        // identification to pick the matching guard (or a synthesized
        // edge-and-guard net per event). Rare in practice.
        unsupported(E(330), "iff qualifier on a multi-event control is not supported");
    }
    return iff;
}

// Recursive worker for collect_wait_events. Accumulates the single `iff`
// guard seen (last wins; the multi-event validity check is on n_events) and
// counts source SignalEvents so the caller can reject an unrepresentable
// guarded list.
void Lowerer::collect_wait_events_impl(const TimingControl&        tc,
                                       std::vector<ir::WaitEvent>& out,
                                       const Expression*&          iff,
                                       uint32_t&                   n_events) {
    switch (tc.kind) {
        case TimingControlKind::SignalEvent: {
            const SignalEventControl& ev = tc.as<SignalEventControl>();
            ++n_events;
            if (ev.iffCondition != nullptr) {
                iff = ev.iffCondition;
            }
            // An EVENT member reached through a handle is excluded here on
            // purpose: an event is woken through its own object's intrusive
            // list, not through the member's signal wait buckets, and the
            // object lives in the instance the handle names. Falling through to
            // the handle path below parks on exactly that object -- the same
            // mechanism `@(ev[i])` uses. Parking it on the vif waiter list
            // instead would never wake: `-> vif.e` fires the object.
            if (wait_builder_ != nullptr && ev.expr.kind == ExpressionKind::MemberAccess &&
                !ev.expr.type->isEvent() &&
                ev.expr.as<MemberAccessExpression>().value().type->getCanonicalType().isVirtualInterface()) {
                // `@(edge vif.sig)` (LRM 25.9): park on the member of whichever
                // instance the handle names right now. The handle is evaluated
                // here, immediately before the wait, for the same reason an
                // event array element's is.
                const auto&                     ma = ev.expr.as<MemberAccessExpression>();
                const std::optional<VifRef>     rep =
                  vif_member_signal(ma.member, vif_named_body(ma.value()), "'" + std::string(ma.member.name) + "'");
                const ir::Index inst = lower_expr(ma.value(), *wait_builder_);
                if (!rep) {
                    // Null for the whole run (the never-bound analysis warning
                    // is already reported). LRM 25.9 makes USING a null virtual
                    // interface a run-time error, and reaching this wait is the
                    // use -- so emit the same located fatal the access paths
                    // emit (vif_null_place) instead of silently dropping the
                    // event from the list.
                    (void)vif_null_place(*ev.expr.type, *wait_builder_, loc(ev.expr));
                    wait_dead_ = true;
                    break;
                }
                // The wait uses the interface, so a null handle is the fatal here (LRM 25.9).
                (void)wait_builder_->iface_signal(inst, rep->rep, rep->slot, loc(ev.expr));
                if (ev.edge == slang::ast::EdgeKind::BothEdges) {
                    out.push_back(
                      ir::WaitEvent{ .signal = rep->rep, .edge = ir::Edge::Positive, .inst = inst, .slot = rep->slot });
                    out.push_back(
                      ir::WaitEvent{ .signal = rep->rep, .edge = ir::Edge::Negative, .inst = inst, .slot = rep->slot });
                } else {
                    out.push_back(
                      ir::WaitEvent{ .signal = rep->rep, .edge = to_edge(ev.edge), .inst = inst, .slot = rep->slot });
                }
                break;
            }
            if (wait_builder_ != nullptr && event_wait_needs_handle(ev.expr)) {
                // An event with no signal of its own: park on the handle the
                // expression evaluates to, right here, so `@(ev[i])` uses the
                // index's value at the moment the wait executes (LRM 15.5.5's
                // "the assignment only affects subsequent event control").
                out.push_back(ir::WaitEvent{ .signal = ir::Signal{ 0 },
                                             .edge   = ir::Edge::Any,
                                             .handle = lower_expr(ev.expr, *wait_builder_) });
                break;
            }
            if (const auto* prop = waited_class_prop(ev.expr); prop != nullptr) {
                // A class property (LRM 9.4.2 on a heap value). Park on its hidden
                // change notifier for this edge, resolving the OBJECT here, right
                // before the wait -- which is the whole point: resolving it when
                // the process was created instead dereferenced a handle that
                // `new` had not yet filled in.
                push_prop_wait_events(ev, *prop, out);
                break;
            }
            if (const CallExpression* get = weak_get_call(ev.expr); get != nullptr) {
                // `@(w.get())` (LRM 8.30.3 over 9.4.2): the value changes when the
                // weak reference is cleared, by clear() or by the collector, and
                // both fire the referent's change notifier. Resolved here, right
                // before the wait, as a property's is. A class handle has no edges,
                // and slang refuses an edge control on one.
                if (wait_builder_ == nullptr) {
                    internal_error("internal: a weak_reference::get() event control with no body builder");
                }
                out.push_back(ir::WaitEvent{ .signal = ir::Signal{ 0 },
                                             .edge   = ir::Edge::Any,
                                             .handle = weak_notifier_handle(*get, *wait_builder_) });
                break;
            }
            refuse_container_event_control(ev);
            const ir::Signal sig = event_signal(ev.expr);
            if (ev.edge == slang::ast::EdgeKind::BothEdges) {
                // `edge` means posedge-or-negedge (LRM 9.4.2), not any change:
                // an x<->z transition is neither and must not wake. Subscribe
                // both edge buckets; the scheduled flag dedups a double wake.
                out.push_back(ir::WaitEvent{ .signal = sig, .edge = ir::Edge::Positive });
                out.push_back(ir::WaitEvent{ .signal = sig, .edge = ir::Edge::Negative });
            } else {
                out.push_back(ir::WaitEvent{ .signal = sig, .edge = to_edge(ev.edge) });
            }
            break;
        }
        case TimingControlKind::EventList:
            for (const TimingControl* e : tc.as<EventListControl>().events) {
                collect_wait_events_impl(*e, out, iff, n_events);
            }
            break;
        default:
            // ImplicitEvent (@*) and the like: no explicit signals to collect.
            break;
    }
}

// Build the inferred sensitivity of a combinational process body and append
// it to `out`, each signal as a level-sensitive (any-change) wait. Under
// Comb rules (always_comb / always_latch) signals the body writes are
// subtracted (9.2.2.2.1 (b)); under ImplicitEvent (@*) rules a signal read
// anywhere stays sensitive even if also written — LRM 9.4.2.2's example
// makes `tmp1 = a & b; y = tmp1;` sensitive to tmp1, which another process
// may legally write (@* permits multiple drivers).
void Lowerer::collect_inferred_sensitivity(const Statement&            body,
                                           SensitivityMode             mode,
                                           std::vector<ir::WaitEvent>& out,
                                           HandleReads*                handles) {
    const auto           declare_static = [this](const ValueSymbol& v) { return signal_of(v); };
    SensitivityCollector c(sigmap_, mode, declare_static);
    body.visit(c);
    if (c.mode_read != nullptr) {
        refuse_mode_read(*c.mode_read);
    }
    if (handles != nullptr) {
        c.mark_stable_handles();
        *handles = std::move(c.handles);
    }
    for (const ir::Signal s : c.reads) {
        if (mode == SensitivityMode::Comb && c.written.contains(static_cast<uint32_t>(s))) {
            continue;
        }
        out.push_back(ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any });
    }
}

// Map a slang edge kind to the IR edge. Only None (a level wait) reaches the
// default; BothEdges is expanded to two wait events by collect_wait_events.
ir::Edge Lowerer::to_edge(slang::ast::EdgeKind edge) {
    switch (edge) {
        case slang::ast::EdgeKind::PosEdge:
            return ir::Edge::Positive;
        case slang::ast::EdgeKind::NegEdge:
            return ir::Edge::Negative;
        default:
            return ir::Edge::Any;
    }
}

// The wait events for `@[edge] <class property>` (LRM 9.4.2). One per edge the
// control asks for, each parking on that edge's hidden change notifier.
//
// The WaitEvent's own edge is Any for all of them, and that is the point of the
// design: the old -> new classification happens at the STORE, which then fires
// only the notifiers whose edge the transition actually produced. So which
// notifier a waiter picks IS its edge test, and a fire is never spurious --
// a write that does not change the value fires nothing at all.
void Lowerer::push_prop_wait_events(const SignalEventControl&              ev,
                                    const slang::ast::ClassPropertySymbol& prop,
                                    std::vector<ir::WaitEvent>&            out) {
    if (wait_builder_ == nullptr) {
        // A process's static sensitivity cannot carry a handle, so a property
        // control must have been left in the body (sensitivity_needs_handle).
        internal_error("internal: a class-property event control with no body builder");
    }
    if (ev.edge != slang::ast::EdgeKind::None &&
        !prop_has_edges(prop.getType().getCanonicalType())) {
        // Unreachable through slang, and kept as the backstop that keeps the
        // MESSAGE accurate if it ever becomes reachable. An edge on any of these
        // types is meaningless and the LANGUAGE already says so: LRM 9.4.2 with
        // Table 9-2 defines posedge and negedge as the least significant bit of
        // the expression moving through the 0 < x/z < 1 lattice, so an
        // edge-qualified event expression must be integral -- and slang enforces
        // exactly that, rejecting `@(posedge p)` on a real, shortreal, string,
        // chandle, class handle or virtual interface with "expression type 'T' is
        // not integral" before lowering runs at all. Bit 0 of a heap pointer, of
        // an IEEE-754 significand or of the first character is not a logic level,
        // so there is nothing to classify; without this guard the design would
        // reach prop_notifier_handle and report a missing notifier instead.
        internal_error("internal: an edge event control on a class property of type '" +
                       std::string(prop.getType().toString()) +
                       "': LRM 9.4.2 and Table 9-2 define posedge and negedge on the least "
                       "significant bit of the expression, which this type does not have");
    }
    const auto park = [&](ir::Edge edge) {
        out.push_back(ir::WaitEvent{ .signal = ir::Signal{ 0 },
                                     .edge   = ir::Edge::Any,
                                     .handle = prop_notifier_handle(ev.expr, prop, edge, *wait_builder_) });
    };
    if (ev.edge == slang::ast::EdgeKind::BothEdges) {
        // `edge` is posedge-or-negedge, not any change (LRM 9.4.2): an x <-> z
        // transition is neither, so this takes the two edge notifiers rather than
        // the any-change one. The scheduled flag dedups a double wake.
        park(ir::Edge::Positive);
        park(ir::Edge::Negative);
        return;
    }
    park(to_edge(ev.edge));
}

// Refuse an event control that reads a CONTAINER class property where it cannot be
// sampled, loudly.
//
// LRM 9.4.2: "a non-edge implicit event shall be detected on any CHANGE in the
// value of the expression". A container property's notifier fires on MUTATION,
// and the two are different predicates -- `q.push_back(x); q.pop_back();`
// mutates twice and leaves `q.size()` exactly where it started -- so handing
// the control the mutation notifier as its event would be an observable wrong
// wake. A procedural `@` samples the expression and compares on each wake
// (lower_sampled_event_wait) and never comes here.
//
// TODO: what is left is a control no process can sample for: one in a list with
// events that are not sampled (the woken process cannot tell which member woke
// it), and the control of `<= @(...)` or `->> @(...)`, which is a record.
void Lowerer::refuse_container_event_control(const SignalEventControl& ev) {
    ClassPropReadScan scan;
    ev.expr.visit(scan);
    if (!scan.any_container) {
        return;
    }
    unsupported(E(331),
                "an event control on a container class property (queue / dynamic array / "
                "associative array) is not supported in a list with other events, nor as the "
                "control of a nonblocking assignment or trigger; alone in a procedural `@` it is");
}

// Whether the event expression `e` reads heap state: a property, a weak reference,
// a fork-captured automatic, a method called on an object, or anything a subroutine
// it calls reads from one. A lone property or weak reference counts, unlike in
// event_expr_reads_heap, whose question is what a sampling wait has to sample: this
// one is asked where nothing can sample at all (event_signal).
bool Lowerer::event_expr_on_heap(const Expression& e) {
    ClassPropReadScan props;
    e.visit(props);
    if (props.any_prop || !props.weak_gets.empty()) {
        return true;
    }
    if (waited_props_ != nullptr && e.kind != ExpressionKind::NamedValue &&
        e.kind != ExpressionKind::HierarchicalValue) {
        const CalleeReads called = callee_reads(e, waited_props_->overrides);
        if (called.method_call || called.objects || !called.props.empty() || !called.builtins.empty()) {
            return true;
        }
    }
    ankerl::unordered_dense::set<const slang::ast::ValueSymbol*> named;
    WaitLocalScan                                                scan;
    scan.out = &named;
    e.visit(scan);
    return std::ranges::any_of(named, [&](const ValueSymbol* vs) { return is_boxed_symbol(*vs); });
}

// An event control that cannot host a wait of its own: the intra-assignment `lhs <= @(...) rhs`
// and the nonblocking trigger `->> @(...) e` wait for an edge of a signal, which a class property or a
// virtual-interface member does not have.
//
// TODO: these over a member term need a watcher that runs the sampling loop of
// lower_sampled_event_wait, or a per-registration fired marker in the wait node. They never
// woke, silently.
void Lowerer::refuse_detached_member_event(const TimingControl& tc) {
    std::vector<const SignalEventControl*> terms;
    event_terms(tc, terms);
    if (std::ranges::any_of(terms, [](const SignalEventControl* t) { return event_term_reads_member(t->expr); })) {
        unsupported(E(332),
                    "an event control on an intra-assignment or nonblocking trigger over a class-property or "
                    "virtual-interface member is not supported yet");
    }
}

// Load the handle of one change notifier of a class property, dereferencing the
// object the reference names AT THIS POINT in the body. That timing is the fix
// for `@(c.p)` in a forked process: the handle used to be resolved while the
// process was being built, which read `c` before `c = new` had run and aborted on
// a null dereference at 0 s.
ir::Index Lowerer::prop_notifier_handle(const Expression&                      e,
                                        const slang::ast::ClassPropertySymbol& prop,
                                        ir::Edge                               edge,
                                        hir::Builder&                          b,
                                        bool                                   null_ok) {
    const ir::SourceLoc l    = to_source_loc(e.sourceRange.start());
    const auto          slot = prop_notify_.find(&prop);
    if (slot == prop_notify_.end() || slot->second[static_cast<uint32_t>(edge)] == ir::kNoNotify) {
        // The design-wide pre-pass decides which notifiers exist and this decides
        // which are used; they read the same resolver, so a gap is a bug here, not
        // an unsupported design.
        internal_error("internal: no change notifier for class property '" + std::string(prop.name) + "'");
    }
    ir::Index      handle{};
    ir::Ref        cls{};
    ir::SourceSpan span{};
    if (e.kind == ExpressionKind::MemberAccess) {
        const auto& ma = e.as<MemberAccessExpression>();
        handle         = lower_expr(ma.value(), b);
        cls            = lower_type(*ma.value().type);
        span           = to_source_span(ma.value().sourceRange);
    } else if (const std::optional<ThisObject> object = current_object(b, l)) {
        handle = object->handle;
        cls    = object->cls;
    } else {
        unsupported(E(333), "a bare class property in an event control needs an enclosing method");
    }
    const auto notifier = [&] {
        const ir::Place body = b.handle_deref(handle, cls, span.valid() ? span.start : l);
        if (span.end != ir::SourceLoc{ 0 }) {
            b.set_end(body, span.end);
        }
        return b.load(b.member_select(body, slot->second[static_cast<uint32_t>(edge)], cls, l), l);
    };
    if (!null_ok) {
        return notifier();
    }
    // An inferred `@*` waits before its body runs (LRM 9.4.2.2), and only the body
    // dereferences the object (8.4): with a null handle the wait parks on the handle
    // alone, through an event nothing triggers, and the park that follows the handle's
    // change names the object. The handle is among the signals read, so it wakes the wait.
    const ir::Ref    evt  = module_.pool.event_type;
    const TempCell   cell = make_temp_cell(evt, "notifier");
    const ir::Signal idle = declare_temp(evt, "null_notifier");
    b.assign(cell.lv(b, l), b.load(b.signal(idle, l), l), l);
    const ir::Index live =
      b.binary(hir::Inst::Tag::Ne, handle, b.constant(module_.pool.put_int(make_int_type(64, false), 0), l), l);
    b.open_region();
    b.assign(cell.lv(b, l), notifier(), l);
    const ir::ExtraSlice present = b.close_region();
    b.open_region();
    const ir::ExtraSlice absent = b.close_region();
    b.cond(live, present, absent, l);
    return b.load(cell.lv(b, l), l);
}

bool Lowerer::event_wait_needs_handle(const Expression& e) {
    if (!e.type->isEvent()) {
        return false;
    }
    // Forms event_signal resolves to a synthetic signal of their own rather
    // than to an event object: a clocking block's hidden toggle (`@(cb)`) and
    // the global clocking event (`@($global_clock)`). Both are event-typed but
    // neither is an event VARIABLE, and neither has a handle to evaluate.
    if (e.kind == ExpressionKind::ArbitrarySymbol || global_clock_call(e) != nullptr) {
        return false;
    }
    if (e.kind != ExpressionKind::NamedValue && e.kind != ExpressionKind::HierarchicalValue) {
        return true; // an element select, a member access, ...
    }
    // A frame-resident or boxed event (a formal or an automatic local) has no signal.
    if (const ValueSymbol& vs = e.as<ValueExpressionBase>().symbol;
        (fn_ctx_ != nullptr && fn_ctx_->localmap.contains(&vs)) || is_boxed_symbol(vs)) {
        return true;
    }
    // A bare `@e` in a method, `e` an event-typed INSTANCE property (LRM 9.4.2
    // over 15.5.1): the property is the handle slot of the very object `-> e`
    // fires, so park on the handle it holds when the wait executes -- the same
    // object `@(this.e)` (a MemberAccess, admitted above) parks on. A STATIC
    // event property stays on the signal path (signal_of ->
    // declare_static_prop); instance_class_prop already excludes it.
    if (instance_class_prop(e) != nullptr) {
        return true;
    }
    // With merging anywhere in the design, even a plain `@(e)` has to re-read
    // the handle on each pass, which only the body-resident wait can do.
    return events_merge_;
}

// Whether any event in a sensitivity list would need a handle, which a process's
// static subscription cannot carry. build_process leaves such a list in the body.
bool Lowerer::sensitivity_needs_handle(const TimingControl& tc) {
    switch (tc.kind) {
        case TimingControlKind::SignalEvent: {
            const Expression& e = tc.as<SignalEventControl>().expr;
            // A class property's notifier is reached through the object handle, so
            // `always @(c.p)` has to stay in the body too -- the seed loop that
            // issues a static subscription cannot evaluate `c`. So is the notifier
            // of the weak reference `@(w.get())` names. A member of a virtual
            // interface names an instance only once its handle is read, so the same goes
            // for it. What a sampling loop serves stays in the body as well
            // (lower_procedural_block asks classify_event_control).
            return event_wait_needs_handle(e) || waited_class_prop(e) != nullptr || weak_get_call(e) != nullptr ||
                   reads_vif(e);
        }
        case TimingControlKind::EventList:
            for (const TimingControl* e : tc.as<EventListControl>().events) {
                if (sensitivity_needs_handle(*e)) {
                    return true;
                }
            }
            return false;
        default:
            return false;
    }
}

ir::Signal Lowerer::event_signal(const Expression& e) {
    if (reads_vif(e)) {
        // An event control in a body or in a process's sensitivity list never reaches here
        // with one: a member by itself parks on the member's waiter list in the instance
        // the handle names (collect_wait_events), and a compound waits in a loop that
        // re-reads the handle (lower_sampled_event_wait). What does is the clock of a clocking block,
        // a covergroup or a concurrent assertion, and the control of an event-controlled
        // nonblocking trigger. The temp-net path would answer them by dereferencing the
        // handle from a continuous process -- before it is assigned, and then frozen onto
        // whichever instance was bound at time zero.
        //
        // TODO: an expression through a virtual interface as the clock of a clocking block,
        // covergroup or concurrent assertion, or in an event-controlled nonblocking trigger
        // (LRM 14.3, 19.4, 16.5, 15.5.1, 25.9) -- needs the synthesized net to re-read the
        // handle.
        unsupported(E(334), "an event control on an expression through a virtual interface is not supported");
    }
    // A string variable is a signal whose stores wake its any-change bucket when
    // the characters change (BodyEmitter::str_chg_after), so it takes the path of any
    // named signal below. Any other string expression has no net to be put on (the
    // one synthesized at the end of this function carries a vector) and is sampled
    // by the process that waits, like one over heap state.
    const bool named = e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue;
    if (e.kind == ExpressionKind::ArbitrarySymbol) {
        // `@(cb)`: waiting on a clocking block (LRM 14.15) waits on the event
        // the block triggers at its clocking event, NOT on the clock itself --
        // that is what puts the waiter after the block's samples are updated
        // (LRM 14.13). slang binds the reference as a void-typed
        // ArbitrarySymbolExpression, so it would otherwise reach the integral
        // check below.
        const Symbol& sym = *e.as<ArbitrarySymbolExpression>().symbol;
        if (sym.kind == SymbolKind::ClockingBlock) {
            return clocking_state(sym.as<ClockingBlockSymbol>()).event;
        }
    }
    if (const ClockingBlockSymbol* gc = global_clock_call(e)) {
        // `@($global_clock)` (LRM 14.14): the global clocking event, which is the
        // event of the block that declares it -- the same wait as `@(cb)` on it.
        return clocking_state(*gc).event;
    }
    // An event expression over heap state, or a string expression, has to be
    // sampled by the process that waits on it (lower_sampled_event_wait), and what
    // reaches here is one no process samples. The temp net at the end of this
    // function would be driven by a continuous process that evaluates the handles
    // when it is built, before anything has assigned them, and never runs again
    // when the object changes: a wait that never wakes.
    //
    // TODO: such an expression in a list with a signal or a named event (the woken
    // process cannot tell which member woke it, so it cannot tell that member's
    // event from a wake that left its own sample unchanged), and as the control of
    // `<= @(...)` or `->> @(...)` or as a clocking event of a clocking block or a
    // covergroup, none of which is a process that could sample.
    if ((!e.type->isEvent() && event_expr_on_heap(e)) || (is_string_expr(e) && !named)) {
        unsupported(E(335),
                    "an event control on a method call, on an expression of class properties or on a "
                    "string expression is supported only as a procedural `@`, alone or beside others "
                    "of its kind: not in a list with a signal or a named event, and not as the control "
                    "of a nonblocking assignment, a nonblocking trigger or a clocking event");
    }
    if (named) {
        // Waiting on a hierarchical signal (`@(posedge top.dut.clk)`, LRM 23.6)
        // subscribes to the target instance's signal directly. A clockvar
        // (`@(posedge cb.sig)`, LRM 14.15) resolves the same way and lands on
        // its sampled storage, so the edge seen is the edge of the sampled
        // value stream, which is what 14.15 specifies.
        const ValueSymbol& vs = e.as<ValueExpressionBase>().symbol;
        if (e.type->isEvent() && fn_ctx_ != nullptr && fn_ctx_->localmap.contains(&vs) &&
            wait_builder_ == nullptr) {
            // An event whose handle lives in a call frame -- a formal, or an
            // automatic local -- has no signal for the wait list to name. The
            // trigger forms take the handle as a value and work; the wait does
            // not, because a WaitEdge names a signal.
            // TODO: carry the handle value on a WaitEdge so `@(<any event
            // expression>)` works; see docs/design/events.md.
            unsupported(E(336),
                        "waiting on an event held in a subroutine argument or an "
                        "automatic local is not supported (triggering one is)");
        }
        return signal_of(vs);
    }
    // A non-simple event expression (struct/union member, array element,
    // bit/part-select, arithmetic): the wait engine subscribes by whole-signal
    // id and detects edges on the whole signal's LSB, so a sub-expression at a
    // nonzero bit offset cannot be watched directly. Synthesize a temp net
    // continuously assigned from the expression and subscribe to it: the net's
    // bit 0 is the expression's LSB (exact for edge detection) and its whole
    // word feeds the level `changed` compare. It changes with the operand, unlike
    // a hand-written `assign` (ir::Process::event_net).
    if (!e.type->isIntegral()) {
        // A real / aggregate / other non-integral event expression has no flat
        // packed net to extract onto; the temp-net store expects a scalar.
        unsupported(E(337), "unsupported event expression (non-integral)");
    }
    return synth_event_net(e);
}

// Synthesize the temp net an expression event control subscribes to: a fresh
// internal signal of the expression's type, driven by a process sensitive to the
// expression's reads.
ir::Signal Lowerer::synth_event_net(const Expression& e) {
    // A synthesized event net is a module-level continuous process with no
    // frame. If the operand references a frame-local (a task/function formal
    // or automatic var, e.g. `@(posedge ack[p])` with `p` a task argument),
    // the lowered IR would embed a Tag::Local into a frameless process and
    // SIGSEGV in the backend. Reject loudly until frame-local event operands
    // are supported (would need the index value captured at wait time).
    if (fn_ctx_ != nullptr) {
        LocalRefDetector d;
        d.locals = &fn_ctx_->localmap;
        e.visit(d);
        if (d.found) {
            unsupported(E(338),
                        "event control on an expression that reads a local variable / "
                        "formal argument (e.g. a variable bit-select `@(posedge ack[p])` "
                        "inside a task) is not supported");
        }
    }
    const ir::Ref       ty  = lower_type(*e.type);
    const ir::Signal    tmp = declare_temp(ty, "event");
    const ir::SourceLoc l   = loc(e);

    hir::Builder    b(module_, this);
    const ir::Place dst = b.signal(tmp, l);
    ir::Index       val{};
    {
        // The temporaries of the expression belong to that process too, not to the frame around
        // the wait.
        const Restore<FnCtx*> frameless(fn_ctx_, nullptr);
        val = lower_expr(e, b);
    }
    b.assign(dst, b.convert(val, ty, e.type->isSigned(), l), l);
    // What the functions the expression calls read re-evaluates it too (LRM 9.4.2),
    // which a continuous assignment's own rule leaves out (continuous_events).
    std::vector<ir::WaitEvent> events = continuous_events(e);
    add_callee_wait_events(e, events);
    add_process(ir::Process{ .activation    = ir::Activation::Always,
                             .caller_kind   = ir::CallerKind::EventControl,
                             .wait_events   = std::move(events),
                             .self_start    = true,
                             .reactive_home = in_program_,
                             .event_net     = true,
                             .span          = ir::SourceSpan{ l, l },
                             .ir            = b.finish(),
                             .scope         = cur_scope_id() });
    return tmp;
}

// A frame Local with no symbol behind it, for a compiler-synthesized value that
// must be per-activation rather than per-design.
uint32_t Lowerer::anon_local(ir::Ref type) {
    const auto idx = static_cast<uint32_t>(fn_ctx_->local_types.size());
    fn_ctx_->local_types.push_back(type);
    return idx;
}

// `vif.cb.d <= expr` (LRM 14.16 reached through LRM 25.9). Identical to the
// ordinary synchronous drive -- two stores into the block's per-clockvar
// pending state, applied by that block's Re-NBA process at the clocking event
// -- except that the handle picks which INSTANCE's pending slot is written.
// There is no aliasing hazard the way there is for an NBA: the slot is
// selected at run time, and two drives landing in one slot in a cycle
// overwriting each other is exactly LRM 14.16.2.
void Lowerer::lower_vif_clocking_drive(const MemberAccessExpression& ma,
                                       const AssignmentExpression&   a,
                                       hir::Builder&                 b) {
    const auto& cv = ma.member.as<slang::ast::ClockVarSymbol>();
    if (!a.isNonBlocking()) {
        // slang refuses it (diag::ClockVarSyncDrive).
        internal_error("internal: a clocking block drive that does not use `<=` (LRM 14.16)");
    }
    if (a.timingControl != nullptr) {
        unsupported(E(339), "a cycle delay on a synchronous drive is not supported");
    }
    const std::optional<VifClockVar> rec =
      vif_clockvar(cv, vif_named_body(ma.value()), "'" + std::string(cv.name) + "'");
    const ir::SourceLoc l = loc(a);
    if (!rec) {
        (void)vif_null_place(*ma.type, b, l);
        return;
    }
    if (!rec->drives) {
        // slang refuses it (diag::WriteToInputClockVar).
        internal_error("internal: a drive of a clocking block input (LRM 14.3)");
    }
    const ir::Index handle = lower_expr(ma.value(), b);
    const auto&     body =
      cv.getParentScope()->asSymbol().getParentScope()->asSymbol().as<slang::ast::InstanceBodySymbol>();
    const VifRef    drive_val  = *vif_slot(cv, body, VifPart::DriveValue);
    const VifRef    drive_pend = *vif_slot(cv, body, VifPart::DrivePending);
    const ir::Place val        = b.iface_signal(handle, drive_val.rep, drive_val.slot, l);
    b.assign(
      val, b.convert(lower_expr(a.right(), b), module_.signal(drive_val.rep).type, a.right().type->isSigned(), l), l);
    const ir::Place pend = b.iface_signal(handle, drive_pend.rep, drive_pend.slot, l);
    const ir::Index yes  = true_const(b, l);
    b.assign(pend, yes, l);
}

// LRM 16.4.2: a process that resumes from an event control or a wait statement has reached a
// flush point, so the reports it queued before it suspended are dropped and never mature: its
// deferred assertion reports and, by the same rule (12.4.2.1, 12.5.3.1), its unique/priority
// violation reports. Only a procedure that holds one emits this, so any other design is
// unchanged. A subroutine body that waits resumes the thread that CALLED it, so a task emits
// it in a design that has such reports, and the backend bumps the generation the calling
// thread published (a function cannot wait).
//
// A delay (`#n`, `#0`) and a cycle delay (`##n`) are not flush points: the clause names event
// controls and wait statements, and a report queued ahead of a delay matures in the Observed
// region the delay lets pass (the LRM's own a3 / a4 example under 16.4.2). That holds for `##n`
// too, although it waits for clocking events (docs/lrm/18.md).
void Lowerer::flush_deferred_on_resume(hir::Builder& b, ir::SourceLoc l) {
    if ((proc_flushes_ && fn_ctx_ == nullptr) || task_flushes_reports()) {
        b.defer_flush(ir::kNoDisableTarget, l);
    }
}

// Lower an intra-body event control `@(...)` to a Wait instruction. A
// multi-signal list (@(a or posedge b)) registers the process on every listed
// (signal, edge) queue at once; it wakes when any of them fires. A control some
// of whose terms read heap state is a sampled wait instead (classify_event_control).
void Lowerer::lower_event_wait(const TimingControl& tc, hir::Builder& b, ir::SourceLoc l) {
    std::vector<const SignalEventControl*> sampled;
    switch (classify_event_control(tc, &sampled)) {
        case EventWait::Sampled:
            lower_sampled_event_wait(sampled, b, l);
            flush_deferred_on_resume(b, l);
            return;
        case EventWait::Mixed:
            // TODO: a list that mixes such a term with a signal or an event. The loop
            // tests every term by comparing it with a sample, which loses what a signal's
            // or an event's own wait catches (a pulse that reverts before the waiter runs,
            // a second trigger in the step the wait began in). Keeping those needs a
            // per-registration fired marker in the wait node, so the loop can tell which
            // registration woke it.
            unsupported(E(340),
                        "an event list mixing a class-property or virtual-interface member with a signal or an "
                        "event is not supported yet");
        case EventWait::Static:
            break;
    }
    std::vector<ir::WaitEvent> events;
    // Handle expressions in this list lower into `b`, immediately before the
    // Wait, so an `@(ev[i])` parks on the object `ev[i]` names right now.
    hir::Builder* const saved = wait_builder_;
    wait_builder_            = &b;
    const Expression* iff    = collect_wait_events(tc, events);
    wait_builder_            = saved;
    const bool dead          = wait_dead_;
    wait_dead_               = false;
    if (events.empty()) {
        if (dead) {
            // Every listed event was a never-bound virtual interface member;
            // the located fatal above replaces the wait, and execution cannot
            // pass it.
            return;
        }
        // An implicit `@*` never gets here (lower_implicit_event_wait infers its
        // own list), and an event class property no longer lands here: it parks
        // on its object through the handle path (event_wait_needs_handle).
        internal_error("internal: an event control that names no signal or event object");
    }
    std::vector<ir::WaitEdge> edges;
    edges.reserve(events.size());
    for (const ir::WaitEvent& e : events) {
        edges.push_back(ir::WaitEdge{ e.signal, static_cast<uint32_t>(e.edge), e.handle, { e.inst }, 0, e.slot });
    }
    if (iff != nullptr) {
        emit_guarded_wait(edges, *iff, b, l);
    } else {
        b.wait(edges, l);
    }
    flush_deferred_on_resume(b, l);
}

// An implicit event control `@*` before a statement of a procedural body (LRM
// 9.4.2.2): wait for a change in any net or variable the statement reads, leaving
// out an identifier that only names an assignment target or appears in a timing
// control. That is the inference `always @*` makes over its body, here over the
// statement it controls (the LRM's example 4: the inner `@*` of `always @* begin
// x = a ^ b; @* x = c ^ d; end` is `@(c or d)`).
//
// A statement that reads no signal gives an empty list, and an event control with
// no event never triggers: the process parks for the rest of the run, as `always
// @*` over such a body never runs and `wait (0)` parks (iverilog 13 agrees: "@*
// found no sensitivities so it will never trigger").
void Lowerer::lower_implicit_event_wait(const Statement& body, hir::Builder& b, ir::SourceLoc l) {
    emit_inferred_park(body, SensitivityMode::ImplicitEvent, b, l);
    flush_deferred_on_resume(b, l);
}

// The wait of an inferred sensitivity: the signals the statement reads, then each
// virtual-interface member and class property it reads through a handle, parked on
// where the handle points right now (the handle is evaluated here, so a re-pointed
// one is re-read on every pass, as for `wait`). The handle itself is among the
// signals, so re-pointing it wakes the wait too.
void Lowerer::emit_inferred_park(const Statement& body, SensitivityMode mode, hir::Builder& b, ir::SourceLoc l) {
    std::vector<ir::WaitEvent> events;
    HandleReads                handles;
    collect_inferred_sensitivity(body, mode, events, &handles);
    std::vector<ir::WaitEdge> edges;
    edges.reserve(events.size() + handles.vif.size() + handles.props.size());
    for (const ir::WaitEvent& e : events) {
        edges.push_back(ir::WaitEdge{ e.signal, static_cast<uint32_t>(e.edge) });
    }
    // A null handle names no member to wait on: the handle's own change wakes the process.
    // `always_comb` evaluates the handle here after its body, so where the body wrote what
    // the handle reads, the null need not be what the body saw and is not passed over.
    // `@*` waits before its body, which alone dereferences the handle.
    for (const VifRead& read : handles.vif) {
        push_vif_edges(
          read, std::nullopt, read.stable_handle || mode == SensitivityMode::ImplicitEvent, b, l, edges);
    }
    for (const Expression* pe : handles.props) {
        edges.push_back(
          ir::WaitEdge{ ir::Signal{ 0 },
                        static_cast<uint32_t>(ir::Edge::Any),
                        prop_notifier_handle(*pe, *level_waited_prop(*pe), ir::Edge::Any, b, /*null_ok=*/true) });
    }
    b.wait(edges, l);
}

// The body of an `always @*` or `always_comb` that reads through a handle, as a loop
// that does its own waiting, because the process's static subscription cannot name a
// member of whichever instance or object a handle names. `@*` waits first and runs
// the body on each wake (LRM 9.4.2.2); `always_comb` runs it once at time zero and
// then after each wake (9.2.2.2). The process is self-starting and starts late, so the
// time-zero run is the one note 44 fixes: after every other process has started.
void Lowerer::lower_inferred_loop(const Statement& body, bool comb, hir::Builder& b, ir::SourceLoc l) {
    b.open_region();
    const ir::Index      lpred = true_const(b, l);
    const ir::ExtraSlice lcond = b.close_region();

    b.open_region();
    if (comb) {
        lower_stmt(body, b);
        emit_inferred_park(body, SensitivityMode::Comb, b, l);
    } else {
        emit_inferred_park(body, SensitivityMode::ImplicitEvent, b, l);
        flush_deferred_on_resume(b, l);
        lower_stmt(body, b);
    }
    const ir::ExtraSlice loop_body = b.close_region();

    b.open_region();
    const ir::ExtraSlice step = b.close_region();

    b.loop(lcond, lpred, loop_body, step, /*bottom_test*/ false, l);
}

// Lower `wait_order(a, b, c) pass; else fail;` (LRM 15.5.4): suspend until every
// listed event has triggered left to right, failing the moment a not-yet-reached
// event triggers out of turn.
//
// Desugared over the existing IR -- no new op. The list length is a compile-time
// constant, so the stages are UNROLLED, which is what lets each stage wait on a
// different set (the events still ahead of it):
//
//   failed = 0;
//   stage k:  if (!failed) forever { @(e_k or e_k+1 or ... or e_N-1);
//                                    if (e_k.triggered) break;
//                                    failed = 1; break; }
//   if (failed) <fail> else <pass>
//
// Waiting on the whole remaining tail is what detects an out-of-order trigger:
// any later event wakes the stage, and `e_k.triggered` is then 0. An event
// already passed is not in any later stage's list, so re-triggering it is
// ignored -- LRM: "preceding events are not limited to occur only once".
//
// Stage 0 additionally accepts the PERSISTENT triggered state before waiting,
// which the LRM allows for the first event only ("only the first event in the
// list can wait for the persistent triggered event").
void Lowerer::lower_wait_order(const slang::ast::WaitOrderStatement& s, hir::Builder& b) {
    const ir::SourceLoc l = loc(s);
    if (proc_defers_ && fn_ctx_ == nullptr) {
        // TODO: A process that resumes from `wait_order` after being suspended reaches a flush
        // point, which discards its pending reports (docs/lrm/18.md). Until #1347 is fixed,
        // `wait_order` is refused in a process that holds a deferred assertion, and until #704
        // is fixed, `unique` and `priority` violation reports are kept across it.
        unsupported(E(341),
                    "wait_order in a process that holds a deferred assertion is not supported yet "
                    "(whether resuming from it flushes the process's pending reports is not settled)");
    }
    const auto          n = s.events.size();

    const TempCell  failed = make_temp_cell(module_.pool.bit_type, "wait_order");
    const ir::Index zero   = b.constant(module_.pool.put_int(module_.pool.bit_type, 0), l);
    b.assign(failed.lv(b, l), zero, l);

    for (size_t k = 0; k < n; ++k) {
        // if (!failed) { ...stage k... }
        const ir::Index not_failed = b.unary(hir::Inst::Tag::Bnot, b.load(failed.lv(b, l), l), l);
        b.open_region();
        {
            // Stage 0 may be satisfied by the persistent triggered state.
            b.open_region();
            const ir::Index lpred =
              k == 0 ? b.unary(hir::Inst::Tag::Bnot, b.event_triggered(event_handle(*s.events[0], b), l), l)
                     : true_const(b, l);
            const ir::ExtraSlice lcond = b.close_region();

            b.open_region();
            {
                // Wait on every event still ahead, this one included.
                std::vector<ir::WaitEdge> edges;
                edges.reserve(n - k);
                for (size_t j = k; j < n; ++j) {
                    edges.push_back(ir::WaitEdge{ ir::Signal{ 0 },
                                                  static_cast<uint32_t>(ir::Edge::Any),
                                                  event_handle(*s.events[j], b) });
                }
                b.wait(edges, l);

                const ir::Index hit = b.event_triggered(event_handle(*s.events[k], b), l);
                b.open_region();
                b.break_(l);
                const ir::ExtraSlice then_r = b.close_region();
                b.open_region();
                {
                    const ir::Place dst = failed.lv(b, l);
                    const ir::Index yes = true_const(b, l);
                    b.assign(dst, yes, l);
                    b.break_(l);
                }
                const ir::ExtraSlice else_r = b.close_region();
                b.cond(hit, then_r, else_r, l);
            }
            const ir::ExtraSlice body = b.close_region();
            b.open_region();
            const ir::ExtraSlice step = b.close_region();
            b.loop(lcond, lpred, body, step, /*bottom_test*/ false, l);
        }
        const ir::ExtraSlice stage = b.close_region();
        b.open_region();
        const ir::ExtraSlice skip = b.close_region();
        b.cond(not_failed, stage, skip, l);
    }

    // The action block. With no `else`, LRM 15.5.4 makes a failure a run-time
    // error rather than a silent skip.
    const ir::Index fail_now = b.load(failed.lv(b, l), l);
    b.open_region();
    if (s.ifFalse != nullptr) {
        lower_stmt(*s.ifFalse, b);
    } else {
        // LRM 15.5.4: "If the fail statement is not specified, a failure
        // generates a run-time error." $error is the located, non-fatal
        // severity the LRM's wording matches.
        emit_report(b, static_cast<uint32_t>(ir::Severity::Error),
                    banner_at(s.sourceRange.start()),
                   "wait_order: events triggered out of order", {}, l);
    }
    const ir::ExtraSlice on_fail = b.close_region();
    b.open_region();
    if (s.ifTrue != nullptr) {
        lower_stmt(*s.ifTrue, b);
    }
    const ir::ExtraSlice on_pass = b.close_region();
    b.cond(fail_now, on_fail, on_pass, l);
}

// Lower `if (guard) body` as an entire process body: the `iff` qualifier on a
// top-level sensitivity list (LRM 9.4.2.3). The guard predicate is evaluated
// in the body's own scope, so it sees the event-time values.
void Lowerer::emit_guarded_body(const Statement& body, const Expression& guard, hir::Builder& b, ir::SourceLoc l) {
    const ir::Index c = lower_predicate(guard, b);
    b.open_region();
    lower_stmt(body, b);
    const ir::ExtraSlice then_r = b.close_region();
    b.open_region();
    const ir::ExtraSlice else_r = b.close_region(); // empty
    b.cond(c, then_r, else_r, l);
}

// Lower an intra-body `@(ev iff C)` (LRM 9.4.2.3): re-wait until the edge
// fires with the guard true at event time, `forever { @(ev); if (C) break; }`.
// The guard is re-tested on every wake, so a fire with C false parks again.
void Lowerer::emit_guarded_wait(const std::vector<ir::WaitEdge>& edges,
                                const Expression&                guard,
                                hir::Builder&                    b,
                                ir::SourceLoc                    l) {
    b.open_region();
    const ir::Index      lpred = true_const(b, l);
    const ir::ExtraSlice lcond = b.close_region();

    b.open_region();
    {
        b.wait(edges, l);
        const ir::Index c = lower_predicate(guard, b);
        b.open_region();
        b.break_(l);
        const ir::ExtraSlice then_r = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_r = b.close_region(); // empty
        b.cond(c, then_r, else_r, l);
    }
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::ExtraSlice step = b.close_region(); // empty

    b.loop(lcond, lpred, body, step, /*bottom_test*/ false, l);
}

// Emit the suspend for a blocking intra-assignment timing control
// (`lhs = #d rhs` / `lhs = @e rhs` / `lhs = repeat(N) @e rhs`, LRM 9.4.5).
// The caller has already sampled the RHS; this blocks the process on the
// delay/event, after which the caller stores the sampled value. A repeat
// event control waits for its child event N times (count evaluated once,
// N <= 0 falls through with no wait). The nonblocking form is not routed
// here — its update waits on its own (see lower_assign).
void Lowerer::lower_intra_timing(const TimingControl& tc, hir::Builder& b, ir::SourceLoc l) {
    switch (tc.kind) {
        case TimingControlKind::Delay:
            b.unary(hir::Inst::Tag::Delay, scaled_delay(tc.as<DelayControl>().expr, b), l);
            return;
        case TimingControlKind::SignalEvent:
        case TimingControlKind::EventList:
            lower_event_wait(tc, b, l);
            return;
        case TimingControlKind::RepeatedEvent: {
            const RepeatedEventControl& rec = tc.as<RepeatedEventControl>();
            if (!is_event_control(rec.event)) {
                illegal(E(342),
                        "repeat intra-assignment timing requires an event control: LRM 9.4.5 allows "
                        "`repeat (expression)` only before an event control");
            }
            // A real count is counted in a signed 64-bit type, rounded into it
            // half away from zero (LRM 6.12.1's real -> integral conversion, the
            // FtoI coerce ends in) -- signed and 64-bit for the same reasons as
            // the repeat statement (lower_repeat). 9.4.5's "the assignment occurs
            // as if there is no repeat construct" for a count <= 0 then falls out
            // of the Lt below unchanged: a negative bound waits zero times, so
            // the caller's store happens immediately.
            const ir::Ref   ty = rec.expr.type->isFloating() ? make_int_type(64, false) : lower_type(*rec.expr.type);
            const TempCell  bound     = make_temp_cell(ty, "repeat_bound");
            const TempCell  counter   = make_temp_cell(ty, "repeat_count");
            const ir::Place bound_lv  = bound.lv(b, l);
            const ir::Index bound_val = coerce(lower_expr(rec.expr, b), *rec.expr.type, ty, b, l);
            b.assign(bound_lv, bound_val, l);
            const ir::Place counter_lv = counter.lv(b, l);
            const ir::Index zero       = b.constant(module_.pool.put_int(ty, 0), l);
            b.assign(counter_lv, zero, l);

            b.open_region();
            const ir::Index      cur  = b.load(counter.lv(b, l), l);
            const ir::Index      lim  = b.load(bound.lv(b, l), l);
            const ir::Index      pred = b.binary(
              rec.expr.type->isFloating() || rec.expr.type->isSigned() ? hir::Inst::Tag::SLt : hir::Inst::Tag::ULt,
              cur,
              lim,
              l);
            const ir::ExtraSlice cond = b.close_region();

            b.open_region();
            lower_event_wait(rec.event, b, l);
            const ir::ExtraSlice body = b.close_region();

            b.open_region();
            const ir::Index sc   = b.load(counter.lv(b, l), l);
            const ir::Index one  = b.constant(module_.pool.put_int(ty, 1), l);
            const ir::Place slot = counter.lv(b, l);
            const ir::Index next = b.binary(hir::Inst::Tag::Add, sc, one, l);
            b.assign(slot, next, l);
            const ir::ExtraSlice step = b.close_region();

            b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
            return;
        }
        default:
            unsupported(E(343), "unsupported intra-assignment timing control");
    }
}

// Resolve the target of `-> e` to the event's synthetic signal, verifying it
// is an event (defensive — slang types the target as an event already).
//
// A hierarchical target (`-> u.e`, `-> i.e` through an interface port or a
// modport) resolves like any other cross-instance reference: slang binds the
// name to the SAME ValueSymbol a local `e` would, so signal_of lands on the
// one shared signal and the trigger reaches the instance that owns it. This
// matches event_signal, which has always accepted HierarchicalValue for
// `@(u.e)` / `u.e.triggered` — the two paths bottom out in the same
// signal_of, and only accepting the narrower kind here is what made a
// submodule's event waitable but not triggerable.
ir::Signal Lowerer::trigger_target(const Expression& target) {
    const bool named = target.kind == ExpressionKind::NamedValue ||
                       target.kind == ExpressionKind::HierarchicalValue;
    if (!named || !target.type->isEvent()) {
        // TODO: triggering an event element of an array / struct member, or an
        // event through a handle expression (docs/design/events.md).
        unsupported(E(344), "unsupported event trigger target");
    }
    return signal_of(target.as<ValueExpressionBase>().symbol);
}

// Resolve any event expression to its 64-bit handle value. Because an event is
// now an ordinary plane-typed value, this is just the generic rvalue path -- a
// declared event reads its signal, an array element reads its element, a class
// property reads its field, a formal reads its frame slot -- so no event-shaped
// resolver is needed and every target form works the same way.
ir::Index Lowerer::event_handle(const Expression& e, hir::Builder& b) {
    if (!e.type->isEvent()) {
        // Defensive: slang types a trigger target and a `.triggered` receiver as
        // an event already.
        internal_error("internal: expected an event expression");
    }
    return lower_expr(e, b);
}

// LRM 9.4.5: a repeat count that "is less than or equal to zero, unknown, or high
// impedance at the time of evaluation" leaves no repeat construct, so no event is waited
// for. The count keeps its own signedness, and a real one is counted after rounding
// (LRM 6.12.1). The number of occurrences to wait for, 0 for no repeat construct, or
// empty for a count only known at run time.
std::optional<uint64_t> Lowerer::const_repeat_count(const Expression& e) {
    const slang::ConstantValue cv = fold_const(e, Fold::Runtime);
    if (cv.isInteger()) {
        const slang::SVInt& n = cv.integer();
        if (n.hasUnknown() || (e.type->isSigned() && n.isNegative())) {
            return 0;
        }
        return n.as<uint64_t>().value_or(std::numeric_limits<uint64_t>::max());
    }
    if (cv.isReal() || cv.isShortReal()) {
        const double n = std::round(cv.isReal() ? static_cast<double>(cv.real()) : static_cast<double>(cv.shortReal()));
        if (n >= 0x1p64) {
            return std::numeric_limits<uint64_t>::max();
        }
        return n > 0 ? static_cast<uint64_t>(n) : 0;
    }
    return std::nullopt;
}

// Lower `-> e` / `->> e` / `->> #d e` (LRM 15.5.1).
void Lowerer::lower_event_trigger(const EventTriggerStatement& ev, hir::Builder& b) {
    if (ev.timing != nullptr) {
        // Only `->>` carries a timing control (grammar), so a delayed trigger
        // is always nonblocking.
        if (ev.timing->kind == slang::ast::TimingControlKind::Delay) {
            const Expression& amount = ev.timing->as<slang::ast::DelayControl>().expr;
            // Evaluate the delay first, then the target: the LRM leaves the order
            // unspecified, and this keeps the handle load adjacent to its use.
            const ir::Index ticks = scaled_delay(amount, b);
            b.event_trigger_nb_delayed(event_handle(ev.target, b), ticks, loc(ev));
            return;
        }
        // `->> @(x) e` / `->> repeat(n) @(x) e` (LRM 15.5.1): the update that
        // triggers the event waits for the edge, and the process goes on.
        const TimingControl* inner = &*ev.timing;
        uint32_t             count = 1;
        if (inner->kind == slang::ast::TimingControlKind::RepeatedEvent) {
            const auto& rec = inner->as<slang::ast::RepeatedEventControl>();
            inner           = &rec.event;
            // Without a `repeat` the control is an event control: a lone delay is handled
            // above and slang refuses a cycle delay (diag::EventTriggerCycleDelay).
            if (!is_event_control(*inner)) {
                illegal(E(342),
                        "event-controlled nonblocking trigger requires an event control: LRM 15.5.1 "
                        "allows `repeat (expression)` only before an event control");
            }
            const std::optional<uint64_t> n = const_repeat_count(rec.expr);
            if (!n) {
                // TODO: a runtime repeat count on `->> repeat(n) @(x) e`.
                unsupported(E(345),
                            "a non-constant repeat count on an event-controlled nonblocking "
                            "trigger is not supported");
            }
            if (*n == 0) {
                // No repeat construct, so `->> e`: the event control is not executed.
                b.event_trigger_nb(event_handle(ev.target, b), loc(ev));
                return;
            }
            // The record's countdown is 32 bits (#906).
            count = static_cast<uint32_t>(std::min<uint64_t>(*n, std::numeric_limits<uint32_t>::max()));
        }
        refuse_detached_member_event(*inner);
        std::vector<ir::WaitEvent> evs;
        if (collect_wait_events(*inner, evs) != nullptr) {
            // TODO: `iff` on the control of a nonblocking trigger.
            unsupported(E(346),
                        "an iff qualifier on an event-controlled nonblocking trigger is "
                        "not supported");
        }
        if (evs.size() != 1) {
            // TODO: a multi-edge control (`->> @(a or b) e`): the instruction names one edge.
            unsupported(E(347),
                        "an event-controlled nonblocking trigger on a multi-event "
                        "control is not supported");
        }
        b.event_trigger_nb_event(event_handle(ev.target, b), evs[0].signal,
                                 static_cast<uint32_t>(evs[0].edge), count, loc(ev));
        return;
    }
    const ir::Index h = event_handle(ev.target, b);
    if (ev.isNonBlocking) {
        b.event_trigger_nb(h, loc(ev)); // `->> e`: wake in the NBA region
    } else {
        b.event_trigger(h, loc(ev)); // `-> e`: wake now
    }
}

// If `e` is an `<event>.triggered` system-method call (LRM 15.5.3), return the
// event operand; else nullptr. slang models the property as a system method
// whose receiver is arguments()[0].
const Expression* Lowerer::triggered_event(const Expression& e) {
    if (e.kind != ExpressionKind::Call) {
        return nullptr;
    }
    const CallExpression& call = e.as<CallExpression>();
    if (!call.isSystemCall() || call.getSubroutineName() != "triggered") {
        return nullptr;
    }
    if (call.arguments().empty() || !call.arguments()[0]->type->isEvent()) {
        return nullptr;
    }
    return call.arguments()[0];
}

// The OTHER `.triggered`. On a named sequence rather than an event, slang
// models `s.triggered` and `s.matched` the same way -- a system method with
// the sequence instance as arguments()[0] -- but they are a different feature
// entirely: each reports on the attempts of THAT sequence, which would have to
// be compiled to an automaton of its own and stepped beside the property
// reading it. Returns the method name, or empty when the call is neither.
//
// Kept as one predicate because both refusal sites want the name in the
// message: an assertion expression reaches reject_unsampled_call, and
// everywhere else reaches lower_sysfunc.
std::string_view Lowerer::sequence_method(const CallExpression& call) {
    const std::string_view name = call.getSubroutineName();
    if (!call.isSystemCall() || (name != "triggered" && name != "matched")) {
        return {};
    }
    if (call.arguments().empty() || !call.arguments()[0]->type->isSequenceType()) {
        return {};
    }
    return name;
}

// The (clock, edge) a clocking block steps on. LRM 14.3 allows any event
// expression; supported here is one posedge or negedge of one signal -- the
// same subset an assertion clock is held to, for the same reason: the Observed
// body detects its own edge from a one-slot history, which a level-sensitive
// clock, an `edge` clock, an `iff` guard or a multi-signal list has no single
// answer for.
const SignalEventControl& Lowerer::clocking_event(const ClockingBlockSymbol& cb) {
    const TimingControl& tc = cb.getEvent();
    if (tc.kind != TimingControlKind::SignalEvent) {
        // TODO: a multi-signal clocking event, or one naming another clocking
        // block (LRM 14.3 / 14.6), which shares its synchronization event.
        unsupported(E(33), "only a single-signal clocking event is supported");
    }
    const SignalEventControl& ev = tc.as<SignalEventControl>();
    if (ev.iffCondition != nullptr) {
        unsupported(E(34), "an `iff` qualifier on a clocking event is not supported");
    }
    if (ev.edge != slang::ast::EdgeKind::PosEdge && ev.edge != slang::ast::EdgeKind::NegEdge) {
        // TODO: a level-sensitive (`@(clk)`) or `edge` clocking event. Both step
        // the block on more than one kind of transition, and 14.4's edge-based
        // skews are defined against them.
        unsupported(E(35), "a clocking event must be a posedge or a negedge");
    }
    return ev;
}

// Whether a signal is a PROGRAM signal, which LRM 24.3 defines by declaring
// scope and nothing else:
//
//   Variables declared within the scope of a program, including variables
//   declared as ports, are called program variables. Similarly, nets declared
//   within the scope of a program are called program nets. Program variables
//   and nets are collectively termed program signals.
//
// and whose dual the same subclause fixes just as tightly: "Any net or
// variable declared within a module, interface, package, or $unit is
// considered to be a design signal." So the test is the first enclosing
// instance body, and a program PORT is deliberately included however the
// design drives the other side of it.
//
// Canonicalized first, which is what keeps the recommended shape legal: a
// signal reached through an interface port or a modport collapses onto the
// INTERFACE instance's own storage (docs/design/classes.md), and the clause
// above calls that a design signal.
//
// The walk stops at the first InstanceBody because climbing past one reaches
// the DECLARATION site rather than the enclosing instance (see owning_top), so
// a program instantiated in a module must not read as a module signal's scope
// and a module instantiated -- illegally, but slang decides that -- in a
// program must not read as a program's.
bool Lowerer::is_program_signal(const ValueSymbol& raw) {
    const ValueSymbol& sym = canonical_value_symbol(raw);
    for (const Scope* s = sym.getParentScope(); s != nullptr;) {
        const Symbol& owner = s->asSymbol();
        if (owner.kind == SymbolKind::InstanceBody) {
            return owner.as<InstanceBodySymbol>().getDefinition().definitionKind ==
                   slang::ast::DefinitionKind::Program;
        }
        s = owner.getParentScope();
    }
    return false;
}

// The first program signal an event expression references, or null. Shared by
// the clocking-block and concurrent-assertion clocks, which have one and the
// same defect for one and the same reason -- both are Observed-region bodies
// detecting their own edge -- and it is a silent wrong answer, not a crash, so
// it is refused at both sites.
//
// LRM 24.3.1:
//
//   If an assertion is clocked by activity on a program object (not
//   recommended), the scheduler will iterate from the reactive region set back
//   around the outer loop in Figure 4-1, through the Observed region, where the
//   assertion is evaluated.
//
// Clotho's loop does not close that way. In emit_active_run: `wheel.check` runs
// the Observed groups (emit_run_once) and then re-settles to the active drain (`check`) when the
// ACTIVE ring is non-empty; the reactive drain's `reactive.done` re-settle
// branches to `check` on the same test and otherwise falls through to
// `reactive.settled` -> Postponed -> the wheel. Observed <-> Active is a closed
// loop, but nothing ever re-enters Observed from the reactive region set. So a
// clock written only in Reactive -- a program `initial`, a program's continuous
// assign, or an input port copy, all reactive-home per 24.3.1 -- is not seen
// until the NEXT time slot's Observed pass, one whole slot late. It bites only
// when no Active-region process reads the same signal, because any Active
// reader's wake leaves the ring non-empty at `reactive.done` and Observed is
// then re-entered by accident.
//
// TODO: two candidate fixes, both larger than clause 24, so neither is taken
// here. Recorded in full so the next person does not re-derive them
// (docs/design/program-blocks.md):
//   1. Point `reactive.done`'s else-edge at `wheel.check`. Rejected: it HANGS.
//      `wheel.check`'s own re-settle leaves only via `check`, and the
//      reactive->Observed edge pops no ring entry, so it bumps no oscillation
//      counter and would spin without ever tripping the guard that aborts a
//      non-converging slot. A hang is a worse failure than a refusal.
//   2. Re-enter Observed conditionally -- "did reactive code write something an
//      Observed process samples". Rejected for now: it re-runs every Observed
//      body a second time in the slot. A clocking block survives that (it
//      detects its edge against `clocking_clk`, a one-slot latch, and
//      finalize_preponed clears `clocking_fired` per step), but an SVA monitor
//      detects its clock edge from the Preponed shadow, which does not change
//      within a step, so it would step its automaton twice for one clocking
//      event. Making that safe needs a per-monitor per-step latch, which is
//      clause 16 work, plus a termination argument for the extra pass.
//
// Deliberately conservative in one place, and it is cheaper to over-refuse a
// construct LRM 24.4 tells a testbench not to write than to decide it: an
// `inout` / `ref` program port collapses onto the design's own storage
// (build_inout_aliases), so clocking off one is safe as long as no program code
// writes it -- which needs a driver analysis this site does not run. 24.3 calls
// it a program signal, so it is refused with the rest.
const ValueSymbol* Lowerer::program_clock_signal(const Expression& e) {
    struct Scan : slang::ast::ASTVisitor<Scan, slang::ast::VisitFlags::AllGood> {
        const ValueSymbol* hit = nullptr;
        void               take(const ValueSymbol& vs) {
            if (hit == nullptr && is_program_signal(vs)) {
                hit = &vs;
            }
        }
        void handle(const NamedValueExpression& nv) {
            take(nv.symbol);
        }
        void handle(const HierarchicalValueExpression& hv) {
            take(hv.symbol);
        }
    };
    // A composite clock (`@(posedge (a & b))`) is refused when ANY operand is a
    // program signal: every operand drives the synthesized event net
    // (synth_event_net), so one reactive-home operand puts the whole edge one
    // slot late.
    Scan scan;
    e.visit(scan);
    return scan.hit;
}

// Whether a skew's delay is an explicit `#0` (LRM 14.3: "either a time literal or a constant
// expression that evaluates to a non-negative integer value"). A time literal is zero when its
// value is; the value slang gives it is in the scope's time units, and it is real, so `#1.5`
// without a unit is not a time literal and is refused. An integer constant is zero when all its
// bits are known and 0; an x or z bit or a negative value is not a non-negative integer, so it is
// refused as illegal. A nonzero delay returns false and the caller refuses it as unsupported.
bool Lowerer::skew_delay_is_zero(const Expression& delay) {
    if (delay.kind == ExpressionKind::TimeLiteral) {
        return delay.as<TimeLiteral>().getValue() == 0;
    }
    const slang::ConstantValue cv = fold_const(delay, Fold::Required);
    if (!cv.isInteger() || cv.integer().hasUnknown() || (cv.integer().isSigned() && cv.integer().isNegative())) {
        cur_range_ = delay.sourceRange;
        illegal(E(350),
                "a clocking skew delay must be a time literal or a constant that evaluates to a non-negative "
                "integer (LRM 14.3)");
    }
    return cv.integer().as<uint64_t>() == 0u;
}

// Whether this input clockvar's effective skew is an explicit `#0`. LRM 14.4's
// built-in default is `#1step`, a block-level `default input` item overrides
// that, and the item's own skew overrides both; slang folds neither fallback
// into ClockVarSymbol, which carries only what its own item wrote.
bool Lowerer::zero_input_skew(const ClockingBlockSymbol& cb, const ClockVarSymbol& cv) {
    const ClockingSkew skew = cv.inputSkew.hasValue() ? cv.inputSkew : cb.getDefaultInputSkew();
    if (!skew.hasValue()) {
        return false;
    }
    if (skew.edge != slang::ast::EdgeKind::None) {
        // TODO: an edge-based skew (`input posedge`, LRM 14.4): the sample is
        // taken on the named edge of the clocking signal, a second event for the
        // block to step on.
        unsupported(E(351), "an edge-based clocking skew is not supported");
    }
    if (skew.delay->kind == TimingControlKind::OneStepDelay) {
        return false;
    }
    if (skew.delay->kind == TimingControlKind::Delay && skew_delay_is_zero(skew.delay->as<DelayControl>().expr)) {
        return true;
    }
    // TODO: a nonzero input skew other than `#1step`. The value sampled is the
    // one the signal held `skew` time units before the clocking event (LRM
    // 14.13), which is not knowable when the edge arrives: it needs a
    // per-clockvar history keyed by time, not a one-step Preponed shadow.
    unsupported(E(352), "an input skew other than `#1step` or `#0` is not supported");
}

// Whether this clockvar's effective output skew is the LRM 14.4 default of
// `#0`, which drives in the Re-NBA region of the clocking event's own time
// step. Anything else is refused.
void Lowerer::check_output_skew(const ClockingBlockSymbol& cb, const ClockVarSymbol& cv) {
    const ClockingSkew skew = cv.outputSkew.hasValue() ? cv.outputSkew : cb.getDefaultOutputSkew();
    if (!skew.hasValue()) {
        return;
    }
    if (skew.edge != slang::ast::EdgeKind::None) {
        // TODO: an edge-based output skew (`output negedge`, LRM 14.4), which
        // drives on the named edge of the clocking signal instead.
        unsupported(E(351), "an edge-based clocking skew is not supported");
    }
    if (skew.delay->kind == TimingControlKind::Delay && skew_delay_is_zero(skew.delay->as<DelayControl>().expr)) {
        return;
    }
    // TODO: a nonzero output skew, which drives in the Re-NBA region of a FUTURE
    // time step (LRM 14.16) and so needs a scheduled maturation rather than this
    // block's own event.
    unsupported(E(353), "an output skew other than `#0` is not supported");
}

// Collect: the block's own state, and storage for each clockvar. Registered here
// rather than in Emit for the reason collect_signals registers ordinary
// variables there -- the InstanceScope tree is frozen after Collect, and a
// reader in another scope (`@(bus.cb)`, `bus.cb.sig`) resolves against storage
// that must already exist.
//
// A `global clocking` block (LRM 14.14) lowers exactly like any other: its
// grammar admits no clocking items, so it is an event and nothing else, and
// `$global_clock` names that event.
void Lowerer::collect_clocking_block(const ClockingBlockSymbol& cb) {
    // Checked in Collect so an unsupported clock is reported before any reader
    // resolves a clockvar of this block. The signal itself resolves in Emit,
    // once every scope has been collected.
    const SignalEventControl& cev = clocking_event(cb);
    // Same defect as the assertion clock above, same region, same reason: the
    // block's sampling process is an Observed body (LRM 14.13), and a clock
    // written only in the reactive region set is not seen until the next slot's
    // Observed pass. Checked here in Collect, with the event shape, so no reader
    // of a clockvar of this block ever resolves against storage that is about to
    // be refused. Full analysis, and the two candidate fixes, on
    // program_clock_signal.
    if (const ValueSymbol* psig = program_clock_signal(cev.expr)) {
        unsupported(E(36),
                    "a clocking block clocked by the program signal `" + std::string(psig->name) +
                      "` is not supported: the block samples in the Observed region, which Clotho does "
                      "not re-enter after the reactive region set drains (LRM 24.3.1 requires the "
                      "scheduler to iterate back around the outer loop through Observed), so it would "
                      "sample a full time slot late -- clock it from a design signal, which is what LRM "
                      "24.4 asks for anyway");
    }

    // A block's `default` skews are checked whether or not a clockvar takes them: LRM 14.3 gives
    // their delay the same rule, and zero_input_skew and check_output_skew reach a default only
    // through a clockvar. The value is not needed here; the call refuses an illegal delay.
    for (const ClockingSkew& skew : { cb.getDefaultInputSkew(), cb.getDefaultOutputSkew() }) {
        if (skew.hasValue() && skew.edge == slang::ast::EdgeKind::None &&
            skew.delay->kind == TimingControlKind::Delay) {
            skew_delay_is_zero(skew.delay->as<DelayControl>().expr);
        }
    }

    ClockingBlockState st;
    st.event   = declare_temp(mask_type(1), "clocking_ev");
    st.clkprev = declare_temp(mask_type(1), "clocking_clk");
    // Only a `default` block may be unnamed, and an unnamed block's members
    // cannot be referenced (LRM 14.3), so this name reaches nothing but the
    // state field.
    const std::string base =
      cb.name.empty() ? "__clocking" + std::to_string(next_temp_id()) : std::string(cb.name);
    for (const Symbol& m : cb.members()) {
        if (m.kind != SymbolKind::ClockVar) {
            // TODO: an `assertion_item_declaration` inside a clocking block
            // (LRM 14.3), which takes the block's event as its leading clocking
            // event under the restrictions of LRM 16.16(b).
            unsupported(E(355),
                        "a " + std::string(toString(m.kind)) + " declared inside a clocking block is not supported");
        }
        const ClockVarSymbol& cv = m.as<ClockVarSymbol>();
        const bool is_input  = cv.direction != slang::ast::ArgumentDirection::Out;
        const bool is_output = cv.direction != slang::ast::ArgumentDirection::In;
        const Expression* init = cv.getInitializer();
        if (init == nullptr ||
            (init->kind != ExpressionKind::NamedValue && init->kind != ExpressionKind::HierarchicalValue)) {
            // TODO: a hierarchical expression, slice or concatenation as a
            // clocking item (LRM 14.5). slang binds the plain `input a;` form to
            // the enclosing scope's `a` as a value reference, so anything else is
            // an explicit `= expression` binding.
            unsupported(E(356), "a clocking item bound to an expression rather than to a signal is not supported");
        }
        const ir::Ref type = lower_type(cv.getType());
        if (storage_class(type) != StorageClass::Plane) {
            // TODO: a clockvar of string / unpacked aggregate / container type.
            // The sample is one whole-signal Load feeding one whole-signal Store,
            // so the type must have a flat plane value.
            unsupported(E(357), "a clocking item must have a packed value");
        }
        ClockVarState var{ .sym = &cv };
        if (is_input) {
            // An `inout` is two clockvars sharing one name and one signal (LRM
            // 14.3), and reading it yields the sample, never the driven value --
            // which is why the two never share storage (LRM 14.16.1).
            //
            // The sample is not dumped. 21.7.1.2 dumps "the variables in the
            // model" and 21.7.2.1's scope types have no clocking block, so a
            // clockvar, which is a clocking item rather than a variable (14.3),
            // has neither a dump entry nor a scope to put one in.
            ir::SignalInfo info;
            info.name    = prefix_ + base + "." + std::string(cv.name);
            info.loc     = to_source_loc(cv.location);
            info.type    = type;
            info.dir     = ir::SignalInfo::Direction::Internal;
            var.sampled   = register_hidden_signal(std::move(info));
            var.zero_skew = zero_input_skew(cb, cv);
            // Reads resolve through the ordinary signal path; an `output`-only
            // clockvar is never read (slang rejects one with ClockVarOutputRead),
            // so it deliberately gets no sigmap_ entry.
            sigmap_[&cv] = var.sampled;
        }
        if (is_output) {
            check_output_skew(cb, cv);
            var.drives     = true;
            var.drive_val  = declare_temp(type, "clocking_drv");
            var.drive_pend = declare_temp(mask_type(1), "clocking_pend");
            module_.mark_clocking_pend(var.drive_pend);
            st.has_drives  = true;
        }
        st.vars.push_back(var);
    }
    // Always allocated, not just for a block with drives: `##0` (LRM 14.11) asks
    // whether this block's event has already occurred in the current time step,
    // and that is the same latch.
    st.fired = declare_temp(mask_type(1), "clocking_fired");
    preponed_clears_.push_back(st.fired);
    clocking_.emplace(&cb, std::move(st));
}

// Emit: the block's process. One per instance of the enclosing module, in the
// Observed region.
void Lowerer::lower_clocking_block(const ClockingBlockSymbol& cb) {
    const auto it = clocking_.find(&cb);
    if (it == clocking_.end()) {
        // Collect refused this block and recorded the diagnostic; emitting a
        // process against storage that does not exist would crash on top of it.
        return;
    }
    const ClockingBlockState& st = it->second;
    const SignalEventControl&  ev = clocking_event(cb);
    const ir::SourceLoc        l  = to_source_loc(cb.location);
    const ir::Signal           clock = event_signal(ev.expr);
    const ir::Edge             edge  = to_edge(ev.edge);

    hir::Builder b(module_, this);
    // This slot's clocking signal against the value it held at the previous
    // slot's Observed point -- the detection a monitor uses, for the same
    // reason. Taking it at the settled point is what makes the block step once
    // per cycle however many deltas the clock's own driver needed.
    const ir::Index clk_now = b.convert(load_signal(clock, b, l), module_.pool.bit_type, false, l);
    const ir::Index clk_was = load_signal(st.clkprev, b, l);
    const ir::Index fired   = edge == ir::Edge::Positive
                                ? b.binary(hir::Inst::Tag::Band, clk_now, bit_not(clk_was, b, l), l)
                                : b.binary(hir::Inst::Tag::Band, clk_was, bit_not(clk_now, b, l), l);
    b.assign(b.signal(st.clkprev, l), clk_now, l);

    // "This block's clocking event occurred in the current time step": sticky
    // across a second Observed pass of the same slot, which sees no edge, and
    // cleared from the top of the next step by the Preponed process. It is what
    // makes a drive mature at a clocking event rather than at every settled
    // point (LRM 14.16), and what `##0` tests (LRM 14.11).
    const ir::Place fired_lv  = b.signal(st.fired, l);
    const ir::Index fired_val = b.binary(hir::Inst::Tag::Bor, load_signal(st.fired, b, l), fired, l);
    b.assign(fired_lv, fired_val, l);

    b.open_region();
    for (const ClockVarState& cv : st.vars) {
        if (cv.sampled == ir::Signal{ 0 }) {
            continue; // output-only: nothing to sample
        }
        const ir::Signal live = signal_of(cv.sym->getInitializer()->as<ValueExpressionBase>().symbol);
        // #1step reads the shadow of the step before; an explicit #0 reads the
        // live signal, here in Observed (LRM 14.4, 14.13).
        const ir::Signal src = cv.zero_skew ? live : sampled_shadow_of(live, "a clocking block");
        const ir::Place  dst = b.signal(cv.sampled, l);
        const ir::Index  val = load_signal(src, b, l);
        b.assign(dst, val, l);
    }
    // Last, after every sample above: LRM 14.13 guarantees a process that waits
    // for the clocking block reads the updated values.
    const ir::Place event_lv  = b.signal(st.event, l);
    const ir::Index event_val = bit_not(load_signal(st.event, b, l), b, l);
    b.assign(event_lv, event_val, l);
    const ir::ExtraSlice then_r = b.close_region();
    b.open_region();
    const ir::ExtraSlice else_r = b.close_region(); // empty
    b.cond(fired, then_r, else_r, l);

    add_process(ir::Process{ .activation  = ir::Activation::Observed,
                             .caller_kind = ir::CallerKind::Observed,
                             // Not a subscription: an Observed process is resumed once per
                             // time slot, never woken by a net event. Kept as the record of
                             // which event steps this block, which is what the edge
                             // detection above is derived from.
                             .wait_events = { ir::WaitEvent{ .signal = clock, .edge = edge } },
                             .self_start  = false,
                             .span        = ir::SourceSpan{ l, l },
                             .ir          = b.finish(),
                             .scope       = cur_scope_id() });
}

// Emit: the block's Re-NBA process, which performs the synchronous drives that
// matured at this time slot's clocking event (LRM 14.16).
//
// Why a process in that region rather than a deferred nonblocking record: LRM
// 14.16 puts the value change in "the Re-NBA region of the time step
// corresponding to the clocking event", and a drive may be issued by code that
// runs at that very event -- an Active-region process woken by the clocking
// block event, or a program's Reactive code -- so the maturation cannot be
// decided any earlier than this. Everything the drive needs was already
// evaluated at drive time (the RHS is sampled immediately, LRM 14.16), so the
// body is a per-clockvar `if (pending) drive`.
//
// Idempotent: it clears each pending flag and the block's `fired` flag, so a
// second trip through the region in one time slot (LRM 4.4.2.8's loop) drives
// nothing more. LRM 14.16.2 describes exactly that as the glitch case.
void Lowerer::lower_clocking_drives(const ClockingBlockSymbol& cb) {
    const auto it = clocking_.find(&cb);
    if (it == clocking_.end() || !it->second.has_drives) {
        return;
    }
    const ClockingBlockState& st = it->second;
    const ir::SourceLoc       l  = to_source_loc(cb.location);

    hir::Builder    b(module_, this);
    const ir::Index fired = load_signal(st.fired, b, l);
    b.open_region();
    for (const ClockVarState& cv : st.vars) {
        if (!cv.drives) {
            continue;
        }
        const ir::Signal live = signal_of(cv.sym->getInitializer()->as<ValueExpressionBase>().symbol);
        if (module_.signal(live).is_net) {
            // TODO: a net-typed clocking block output (LRM 14.16). The block owns
            // a `'z`-initialized (strong1, strong0) driver on the net, resolved
            // against the net's other drivers, rather than writing it directly --
            // which is a driver-registration question, not a scheduling one.
            unsupported(E(358), "a clocking block output on a net is not supported");
        }
        const ir::Index pend = load_signal(cv.drive_pend, b, l);
        b.open_region();
        const ir::Place live_lv   = b.signal(live, l);
        const ir::Index drive_val = load_signal(cv.drive_val, b, l);
        b.assign(live_lv, drive_val, l);
        const ir::Place pend_lv = b.signal(cv.drive_pend, l);
        const ir::Index zero    = zero_mask(1, b, l);
        b.assign(pend_lv, zero, l);
        const ir::ExtraSlice drive_r = b.close_region();
        b.open_region();
        const ir::ExtraSlice skip_r = b.close_region(); // empty
        b.cond(pend, drive_r, skip_r, l);
    }
    const ir::ExtraSlice then_r = b.close_region();
    b.open_region();
    const ir::ExtraSlice else_r = b.close_region(); // empty
    b.cond(fired, then_r, else_r, l);

    add_process(ir::Process{ .activation  = ir::Activation::ReNba,
                             .caller_kind = ir::CallerKind::ClockDrive,
                             .self_start  = false,
                             .span        = ir::SourceSpan{ l, l },
                             .ir          = b.finish(),
                             .scope       = cur_scope_id() });
}

// The `default clocking` in scope (LRM 14.12), which is what a cycle delay
// counts the events of (LRM 14.11). slang resolves 14.12's scope rule -- the
// containing instance or checker, never an instantiated one -- and has already
// reported a `##n` with no default clocking in scope (diag::NoDefaultClocking),
// so a null here would be a clotho bug rather than a source error.
const Lowerer::ClockingBlockState& Lowerer::default_clocking_state() {
    const Symbol* cb = scope_->getCompilation().getDefaultClocking(*scope_);
    if (cb == nullptr) {
        internal_error("internal: a cycle delay with no `default clocking` in scope (LRM 14.11)");
    }
    return clocking_state(cb->as<ClockingBlockSymbol>());
}

// `##n` as a statement (LRM 14.11): "wait for the specified number of clocking
// block events" of the default clocking. The count is evaluated once, and
// because it is the block's EVENT that is waited on rather than the clock, a
// `##1` executed away from the edge delays a fraction of a cycle, exactly as
// 14.11 describes.
//
// `##0` is the special case: it suspends only if the clocking event has not
// already occurred in this time step, and falls through if it has. The count is
// tested at run time rather than folded, so a non-constant one behaves the same.
//
// Unlike a repeat count, the count here can only be integral: 14.11 says it
// "can be any SystemVerilog expression that evaluates to a non-negative integer
// value", and slang enforces that at bind time (CycleDelayControl::fromSyntax
// calls requireIntegral, so `##(2.5)` is diag::ExprMustBeIntegral and never
// reaches lowering). A real here would be a clotho bug, not a source error,
// and would silently intern a float type into the counter cells below.
void Lowerer::lower_cycle_delay(const CycleDelayControl& cd, hir::Builder& b, ir::SourceLoc l) {
    const ClockingBlockState& st = default_clocking_state();
    if (cd.expr.type->isFloating()) {
        internal_error("internal: a real cycle delay count reached lowering");
    }
    const std::vector<ir::WaitEdge> edges{ ir::WaitEdge{ st.event, static_cast<uint32_t>(ir::Edge::Any) } };
    const ir::Ref                   ty         = lower_type(*cd.expr.type);
    const TempCell                  bound      = make_temp_cell(ty, "cycle_bound");
    const TempCell                  counter    = make_temp_cell(ty, "cycle_count");
    const ir::Place                 bound_lv   = bound.lv(b, l);
    const ir::Index                 bound_init = b.convert(lower_expr(cd.expr, b), ty, cd.expr.type->isSigned(), l);
    b.assign(bound_lv, bound_init, l);
    const ir::Place counter_lv   = counter.lv(b, l);
    const ir::Index counter_init = b.constant(module_.pool.put_int(ty, 0), l);
    b.assign(counter_lv, counter_init, l);

    const ir::Index bound_val = b.load(bound.lv(b, l), l);
    const ir::Index zero      = b.constant(module_.pool.put_int(ty, 0), l);
    const ir::Index n_is_zero = b.binary(hir::Inst::Tag::Eq, bound_val, zero, l);

    // ##0: synchronise to this cycle's event, or continue if it already happened.
    b.open_region();
    {
        const ir::Index seen = load_signal(st.fired, b, l);
        b.open_region();
        b.wait(edges, l);
        const ir::ExtraSlice wait_r = b.close_region();
        b.open_region();
        const ir::ExtraSlice done_r = b.close_region(); // empty
        b.cond(bit_not(seen, b, l), wait_r, done_r, l);
    }
    const ir::ExtraSlice zero_r = b.close_region();

    // ##n, n > 0: wait for the event n times. Same shape as a `repeat (N) @e`
    // intra-assignment control, and for the same reason.
    b.open_region();
    {
        b.open_region();
        const ir::Index      cur = b.load(counter.lv(b, l), l);
        const ir::Index      lim = b.load(bound.lv(b, l), l);
        const ir::Index      pred =
          b.binary(cd.expr.type->isSigned() ? hir::Inst::Tag::SLt : hir::Inst::Tag::ULt, cur, lim, l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        b.wait(edges, l);
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::Index sc   = b.load(counter.lv(b, l), l);
        const ir::Index one  = b.constant(module_.pool.put_int(ty, 1), l);
        const ir::Place slot = counter.lv(b, l);
        const ir::Index next = b.binary(hir::Inst::Tag::Add, sc, one, l);
        b.assign(slot, next, l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
    }
    const ir::ExtraSlice many_r = b.close_region();

    b.cond(n_is_zero, zero_r, many_r, l);
}

// The `global clocking` block `$global_clock` names, resolved from `scope_` (LRM
// 14.14: the enclosing instance scope, then upward through parent instance
// scopes). slang implements that walk and has already reported the absence of one
// (diag::NoGlobalClocking), so a null here would be a clotho bug.
const ClockingBlockSymbol& Lowerer::global_clocking() {
    const Symbol* gc = scope_->getCompilation().getGlobalClockingAndNoteUse(*scope_);
    if (gc == nullptr) {
        internal_error("internal: `$global_clock` with no `global clocking` declaration (LRM 14.14)");
    }
    return gc->as<ClockingBlockSymbol>();
}

// The clocking block a `$global_clock` call names, or null for any other
// expression. slang binds `$global_clock` as an event-typed system call, so there
// is no symbol on it to follow -- the block comes from the scope instead.
const ClockingBlockSymbol* Lowerer::global_clock_call(const Expression& e) {
    if (e.kind != ExpressionKind::Call) {
        return nullptr;
    }
    const CallExpression& call = e.as<CallExpression>();
    if (!call.isSystemCall() || call.getSubroutineName() != "$global_clock") {
        return nullptr;
    }
    return &global_clocking();
}

// The event of the clocking block an event control NAMES, for the two forms that
// name one instead of writing a signal edge: `@(cb)` (LRM 14.15, and 16.14.6's
// inferable "event expression consisting solely of a clocking block identifier")
// and `@($global_clock)` (LRM 14.14). Both stand for the block's own clocking
// event, which is the same substitution LRM 16.16(a) makes for a default
// clocking. Any other control is returned unchanged.
const TimingControl& Lowerer::clocking_event_of(const TimingControl& tc) {
    if (tc.kind != TimingControlKind::SignalEvent) {
        return tc;
    }
    const Expression& e = tc.as<SignalEventControl>().expr;
    if (e.kind == ExpressionKind::ArbitrarySymbol) {
        const Symbol& sym = *e.as<ArbitrarySymbolExpression>().symbol;
        if (sym.kind == SymbolKind::ClockingBlock) {
            return clocking_event(sym.as<ClockingBlockSymbol>());
        }
    }
    if (const ClockingBlockSymbol* gc = global_clock_call(e)) {
        return clocking_event(*gc);
    }
    return tc;
}

// `cb.sig <= expr` (LRM 14.16): a synchronous drive. It does not block, and it
// does not write the target now -- the RHS is evaluated immediately and the
// drive is performed at the clocking event, by the block's Re-NBA process. So
// this is two ordinary stores into that block's per-clockvar state, and a
// second drive in the same cycle simply overwrites them, which is LRM 14.16.2's
// "the last value is the only value driven".
void Lowerer::lower_clocking_drive(const ClockVarSymbol& cv, const AssignmentExpression& a, hir::Builder& b) {
    const auto& cb = cv.getParentScope()->asSymbol().as<ClockingBlockSymbol>();
    const ClockingBlockState& st = clocking_state(cb);
    const ClockVarState*      var = nullptr;
    for (const ClockVarState& c : st.vars) {
        if (c.sym == &cv) {
            var = &c;
        }
    }
    if (var == nullptr || !var->drives) {
        // slang refuses a drive of an input (diag::WriteToInputClockVar).
        internal_error("internal: a drive of a clocking block input (LRM 14.3)");
    }
    if (a.timingControl != nullptr) {
        // TODO: `cb.sig <= ##n expr` (LRM 14.16), which postpones the drive by n
        // cycles of this clockvar's clocking block. slang has already rejected
        // every other intra-assignment delay form here (ClockVarBadTiming).
        unsupported(E(339), "a cycle delay on a synchronous drive is not supported");
    }
    if (a.left().kind != ExpressionKind::NamedValue && a.left().kind != ExpressionKind::HierarchicalValue) {
        // TODO: a bit-select or slice of a clockvar as the drive target (LRM
        // 14.16 allows both). The pending value is one whole-signal store, so a
        // partial drive needs a per-bit pending mask.
        unsupported(E(359), "a synchronous drive of a bit-select or slice of a clockvar is not supported");
    }
    const ir::SourceLoc l        = loc(a);
    const ir::Place     drive_lv = b.signal(var->drive_val, l);
    const ir::Index     drive =
      b.convert(lower_expr(a.right(), b), module_.signal(var->drive_val).type, a.right().type->isSigned(), l);
    b.assign(drive_lv, drive, l);
    const ir::Place pend_lv = b.signal(var->drive_pend, l);
    const ir::Index yes     = true_const(b, l);
    b.assign(pend_lv, yes, l);
}

// The lowered state of a clocking block, for a reader outside it (`@(cb)`).
// Collect fills the table for the whole design before Emit begins, so a
// missing entry means the block was refused and this reader is unreachable.
const Lowerer::ClockingBlockState& Lowerer::clocking_state(const ClockingBlockSymbol& cb) {
    const auto it = clocking_.find(&cb);
    if (it == clocking_.end()) {
        unsupported(E(360), "a reference to a clocking block that is itself refused is not supported");
    }
    return it->second;
}

// Everything a process waiting on `e` has to be woken by (LRM 9.4.2, 9.4.3).
//
// The signals `e` reads, each as an any-change (level) event.
//
// A member read through a virtual interface is not one of those signals: the
// collector sees the handle variable, not the member. They are gathered apart, those of
// the callees with them, and each is parked on in the instance its handle names
// (LRM 25.9).
//
// Class properties are not signals either -- a property is heap storage inside an
// object -- so each one parks on its own hidden any-change notifier, whose object
// handle is lowered at the park like a virtual interface's, so a reassigned handle
// is re-read on every pass.
//
// Fork-captured automatics each live in a GC box (a one-field synthetic class,
// docs/design/processes.md), not a signal, so the signal collector sees none of
// them; each parks on its box's hidden change notifier instead, minted by
// box_class_for because the design-wide pre-pass (WaitPropScan) saw this
// expression.
//
// What the subroutines `e` calls read is the last part (LRM 9.4.2: a change of
// what "a method or function" references re-evaluates the expression). A callee
// can reach a property through any object, so a property it reads is waited on
// through the notifier the whole design shares for it (ir::ChangeNotify::shared),
// which a change of that property on any object fires; the clause allows the
// extra re-evaluations by name. The module, package and static variables a callee
// reads are signals like any other.
Lowerer::ExprWaitDeps Lowerer::expr_wait_deps(const Expression& e) {
    ExprWaitDeps deps;
    collect_expr_reads(e, deps.reads);
    e.visit(deps.props);
    {
        ankerl::unordered_dense::set<const slang::ast::ValueSymbol*> named;
        WaitLocalScan                                                scan;
        scan.out = &named;
        e.visit(scan);
        for (const ValueSymbol* vs : named) {
            // A captured `event` is waited on as an event property is, below: on the
            // object it holds, which is what a trigger fires.
            if (is_boxed_symbol(*vs) && !vs->getType().isEvent()) {
                deps.boxed.push_back(vs);
            }
        }
        // Set iteration order is hash-dependent; sort by name then location so
        // the emitted IR is deterministic.
        std::ranges::sort(deps.boxed, [](const ValueSymbol* a, const ValueSymbol* c) {
            if (a->name != c->name) {
                return a->name < c->name;
            }
            return a->location < c->location;
        });
        for (const ValueSymbol* vs : deps.boxed) {
            if (!box_can_notify(vs->getType().getCanonicalType())) {
                deps.unnotified_box = vs;
                break;
            }
        }
        struct BoxedEvents : slang::ast::ASTVisitor<BoxedEvents, slang::ast::VisitFlags::AllGood> {
            const Lowerer*                                               self;
            ankerl::unordered_dense::set<const slang::ast::ValueSymbol*> seen;
            std::vector<const Expression*>*                              out;
            void handle(const slang::ast::NamedValueExpression& nv) {
                if (!stands_for_argument(nv) && nv.type->isEvent() && self->is_boxed_symbol(nv.symbol) &&
                    seen.insert(&nv.symbol).second) {
                    out->push_back(&nv);
                }
            }
        };
        BoxedEvents events;
        events.self = this;
        events.out  = &deps.props.event_props;
        e.visit(events);
    }
    add_callee_wait_events(e, deps.reads, &deps.vif_reads);
    deps.unwakeable = deps.reads.empty() && deps.vif_reads.empty() && deps.props.notifiable.empty() &&
                      deps.props.event_props.empty() && deps.boxed.empty() && deps.props.any_prop;
    return deps;
}

// A constraint_mode() that a process is sensitive to is refused, not lowered: its mode is not a change
// event, so the process would never wake (LRM 9.4.2, 18.9). rand_mode() has the same gap and is not
// refused (#1253).
void Lowerer::refuse_mode_read(const CallExpression& call) {
    cur_range_ = call.sourceRange;
    unsupported(E(85),
                "constraint_mode() in a wait, @, always_comb, always @*, or continuous assignment, or in a "
                "function one of these calls, is not supported: a change of the mode does not wake the process "
                "(#1253)");
}

const MethodOverrides& Lowerer::method_overrides() const {
    static const MethodOverrides none;
    return waited_props_ != nullptr ? waited_props_->overrides : none;
}

// Append to `reads` what the subroutines `e` calls depend on: the design-wide
// notifier of each instance property and built-in class a callee reads, and each
// signal a callee names (expr_wait_deps says why).
void Lowerer::add_callee_wait_events(const Expression&           e,
                                     std::vector<ir::WaitEvent>& reads,
                                     std::vector<VifRead>*       vif) {
    const CalleeReads called = callee_reads(e, method_overrides());
    if (!called.mode_calls.empty()) {
        refuse_mode_read(*called.mode_calls.front());
    }
    for (const VifRead& read : called.vif) {
        if (vif != nullptr) {
            add_vif_read(*vif, read);
        } else {
            add_vif_signals(read, reads);
        }
    }
    if (waited_props_ == nullptr) {
        return;
    }
    ankerl::unordered_dense::set<uint32_t> have;
    for (const ir::WaitEvent& r : reads) {
        have.insert(static_cast<uint32_t>(r.signal));
    }
    const auto add = [&](ir::Signal sig) {
        if (have.insert(static_cast<uint32_t>(sig)).second) {
            reads.push_back(ir::WaitEvent{ .signal = sig, .edge = ir::Edge::Any });
        }
    };
    const auto shared = [&](const slang::ast::Symbol& sym) {
        const SharedNotifiers::Entry* entry = shared_notifier(sym);
        if (entry == nullptr) {
            // The pre-pass decides which design-wide notifiers exist and this
            // decides which are used; both run callee_reads on the expression.
            internal_error("internal: no design-wide change notifier for '" + std::string(sym.name) + "'");
        }
        add(entry->signal);
    };
    for (const slang::ast::ClassPropertySymbol* prop : called.props) {
        // As the pre-pass (WaitPropScan::note_callees): an `event` property has its
        // own notifier and the one every trigger fires, and a property of a type
        // that has no notifier has no design-wide one.
        if (prop->getType().getCanonicalType().isEvent()) {
            shared(*prop);
            shared(prop->getParentScope()->getCompilation().getRoot());
        } else if (prop_can_notify(prop->getType())) {
            shared(*prop);
        }
    }
    for (const ClassType* cls : called.builtins) {
        shared(*cls);
    }
    if (called.objects) {
        add(shared_notifiers_->any_prop->signal);
    }
    const auto           declare_static = [this](const ValueSymbol& v) { return signal_of(v); };
    SensitivityCollector signals(sigmap_, SensitivityMode::ImplicitEvent, declare_static);
    for (const ValueSymbol* vs : called.values) {
        signals.record_read(*vs);
    }
    for (const ir::Signal sig : signals.reads) {
        add(sig);
    }
}

static bool is_variable(const Expression& e) {
    return e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue;
}

// The expression a test evaluates for the handle `e` of a member that a wait reads: in an
// inline block the object stands for the receiver of the call.
const Expression& Lowerer::waited_handle(const Expression& e) const {
    if (e.kind == ExpressionKind::NamedValue) {
        if (const std::optional<const Expression*> object = block_object(e.as<NamedValueExpression>().symbol);
            object && *object != nullptr) {
            return **object;
        }
    }
    return e;
}

// Where the park of `deps` cannot evaluate a handle again: any handle but a variable. A
// test need not have evaluated it (LRM 11.3.5), and evaluating it can fail, has effects
// and can name another object, so lowering it in the test keeps what the park waits on.
// That is the handle of a virtual interface, or the change notifier itself, which does
// not keep the object alive.
Lowerer::ParkReads Lowerer::plan_park_reads(const ExprWaitDeps& deps) {
    ParkReads  plan;
    const auto take = [&](const Expression& at, ir::Ref cls = ir::Ref::Invalid, uint32_t field = 0) {
        const ir::Ref type = cls == ir::Ref::Invalid ? lower_type(*at.type) : module_.pool.event_type;
        plan.reads.push_back(
          ParkRead{ .at = &at, .cls = cls, .field = field, .cell = make_temp_cell(type, "park_read") });
    };
    for (const VifRead& read : deps.vif_reads) {
        // A callee's own handle is not lowered here; its receiver is.
        if (read.handle.base != nullptr && read.handle.path.empty() && !is_variable(*read.handle.base)) {
            take(*read.handle.base);
        }
    }
    for (const Expression* pe : deps.props.notifiable) {
        if (pe->kind != ExpressionKind::MemberAccess) {
            continue;
        }
        const Expression& handle = waited_handle(pe->as<MemberAccessExpression>().value());
        if (is_variable(handle)) {
            continue;
        }
        const ir::Ref cls  = lower_type(*handle.type);
        const auto    slot = prop_notify_.find(level_waited_prop(*pe));
        if (slot != prop_notify_.end() && slot->second[static_cast<uint32_t>(ir::Edge::Any)] != ir::kNoNotify) {
            take(handle, cls, slot->second[static_cast<uint32_t>(ir::Edge::Any)]);
        }
    }
    for (const CallExpression* get : deps.props.weak_gets) {
        const Expression* receiver = get->thisClass();
        if (receiver == nullptr) {
            continue;
        }
        const ir::Ref           cls = lower_type(*receiver->type);
        const ir::ChangeNotify* cn  = module_.change_notify(cls, kWeakReferent);
        if (cn != nullptr && cn->field[static_cast<uint32_t>(ir::Edge::Any)] != ir::kNoNotify) {
            take(*receiver, cls, cn->field[static_cast<uint32_t>(ir::Edge::Any)]);
        }
    }
    for (const Expression* pe : deps.props.event_props) {
        if (!is_variable(*pe)) {
            take(*pe);
        }
    }
    return plan;
}

// Before a test, so that what it skips is parked on nothing, and after the wait, so that
// nothing stays held.
void Lowerer::clear_park_reads(const ParkReads& park, hir::Builder& b, ir::SourceLoc l) {
    for (const ParkRead& r : park.reads) {
        b.assign(r.cell.lv(b, l), b.constant(module_.pool.put_int(make_int_type(64, false), 0), l), l);
    }
}

// `e`, a non-integral expression of the test being lowered, has the value `value`. A
// function the test calls can be lowered in the middle of it, into a body of its own.
void Lowerer::record_park_read(const Expression& e, ir::Index value, hir::Builder& b) {
    if (&b != park_reads_->body) {
        return;
    }
    for (ParkRead& r : park_reads_->reads) {
        if (r.at != &e) {
            continue;
        }
        r.taken               = true;
        const ir::SourceLoc l = loc(e);
        if (r.cls == ir::Ref::Invalid) {
            b.assign(r.cell.lv(b, l), value, l);
            continue;
        }
        const ir::Index live =
          b.binary(hir::Inst::Tag::Ne, value, b.constant(module_.pool.put_int(make_int_type(64, false), 0), l), l);
        b.open_region();
        b.assign(r.cell.lv(b, l), b.load(b.member_select(b.handle_deref(value, r.cls, l), r.field, r.cls, l), l), l);
        const ir::ExtraSlice present = b.close_region();
        b.open_region();
        const ir::ExtraSlice absent = b.close_region();
        b.cond(live, present, absent, l);
    }
}

std::optional<ir::Index> Lowerer::parked_read(const ParkReads&        park,
                                              const Expression*       at,
                                              hir::Builder&           b,
                                              ir::SourceLoc           l,
                                              std::optional<uint32_t> field) {
    for (const ParkRead& r : park.reads) {
        if (r.at == at && r.taken && (!field || r.field == *field)) {
            return b.load(r.cell.lv(b, l), l);
        }
    }
    return std::nullopt;
}

// The edges of `deps`, lowered where the caller has its region open: a handle is taken
// from the test (plan_park_reads) or evaluated at the park, so a reassigned one is
// re-read on every pass, and a null one parks on nothing.
void Lowerer::push_wait_edges(const ExprWaitDeps&        deps,
                              const ParkReads&           park,
                              hir::Builder&              b,
                              ir::SourceLoc              l,
                              std::vector<ir::WaitEdge>& edges) {
    for (const ir::WaitEvent& e : deps.reads) {
        edges.push_back(ir::WaitEdge{ e.signal, static_cast<uint32_t>(e.edge) });
    }
    for (const VifRead& read : deps.vif_reads) {
        push_vif_edges(read, parked_read(park, read.handle.base, b, l), /*nullable=*/true, b, l, edges);
    }
    const auto on_object = [&](ir::Index handle) {
        edges.push_back(ir::WaitEdge{ ir::Signal{ 0 }, static_cast<uint32_t>(ir::Edge::Any), handle });
    };
    for (const Expression* pe : deps.props.notifiable) {
        const Expression* handle =
          pe->kind == ExpressionKind::MemberAccess ? &waited_handle(pe->as<MemberAccessExpression>().value()) : nullptr;
        const auto                     slot = prop_notify_.find(level_waited_prop(*pe));
        const std::optional<ir::Index> taken =
          slot != prop_notify_.end()
            ? parked_read(park, handle, b, l, slot->second[static_cast<uint32_t>(ir::Edge::Any)])
            : std::nullopt;
        on_object(taken ? *taken
                        : prop_notifier_handle(
                            *pe, *level_waited_prop(*pe), ir::Edge::Any, b, /*null_ok=*/handle != nullptr));
    }
    for (const CallExpression* get : deps.props.weak_gets) {
        // `w.get()` (LRM 8.30.3) reads w's referent, which clear() and the
        // collector change; park on that referent's notifier.
        const std::optional<ir::Index> taken = parked_read(park, get->thisClass(), b, l);
        on_object(taken ? *taken : weak_notifier_handle(*get, b));
    }
    for (const Expression* pe : deps.props.event_props) {
        // Park on the event OBJECT the property holds, exactly what `-> e` fires (LRM
        // 9.4.3 re-tests the condition on wake, so a trigger that leaves it false
        // costs one re-test).
        const std::optional<ir::Index> taken = parked_read(park, pe, b, l);
        on_object(taken ? *taken : lower_expr(*pe, b));
    }
    for (const ValueSymbol* vs : deps.boxed) {
        // Park on the box's notifier event, dereferencing the box handle AT
        // THIS POINT in the body: a fresh iteration of an enclosing loop can
        // re-box (emit_decl_box allocates per entry), so the handle
        // is re-read on every pass, like a vif handle above.
        on_object(boxed_notifier_handle(*vs, b, l));
    }
}

// The design-wide change notifier of `sym`, an instance class property or a
// built-in class, or null when no `@` or `wait` reaches it through a subroutine.
const SharedNotifiers::Entry* Lowerer::shared_notifier(const slang::ast::Symbol& sym) const {
    if (shared_notifiers_ == nullptr) {
        return nullptr;
    }
    if (const auto* prop = sym.as_if<slang::ast::ClassPropertySymbol>();
        prop != nullptr && shared_notifiers_->any_prop) {
        const bool notifies = prop->getType().getCanonicalType().isEvent() || prop_can_notify(prop->getType());
        return notifies ? &*shared_notifiers_->any_prop : nullptr;
    }
    const auto it = shared_notifiers_->of.find(&sym);
    return it != shared_notifiers_->of.end() ? &it->second : nullptr;
}

// Give field `field` of class `class_ref` the design-wide notifier of `sym`, if
// `sym` has one. Called wherever a class is laid out, for each class Ref the field
// belongs to, as its own notifiers are registered (reserve_change_notifiers).
void Lowerer::register_shared_notifier(const slang::ast::Symbol& sym,
                                       ir::Ref                   class_ref,
                                       uint32_t                  field,
                                       bool                      container) {
    if (const SharedNotifiers::Entry* entry = shared_notifier(sym); entry != nullptr) {
        module_.set_change_notify_shared(class_ref, field, entry->index, container);
    }
}

// Declare the design-wide change notifiers: one hidden event for each property and
// built-in class the pre-pass found a subroutine reading on behalf of an `@` or a
// `wait` (WaitedProps::shared_order). Run by the globals Lowerer before anything is
// laid out. The events are state of the first compilation unit's static unit: they
// belong to the design, and a design is at least one compilation unit.
void Lowerer::declare_shared_notifiers(const RootSymbol& root) {
    if (waited_props_ == nullptr || shared_notifiers_ == nullptr ||
        (waited_props_->shared_order.empty() && !waited_props_->objects)) {
        return;
    }
    if (root.compilationUnits.empty()) {
        internal_error("internal: a wait in a design with no compilation unit");
    }
    const Restore<const Scope*> scope(scope_, root.compilationUnits.front());
    uint32_t                    next = 0;
    const auto                  declare = [&](std::string_view name) {
        ir::SignalInfo info;
        info.name          = "$chg." + std::to_string(next) + "." + std::string(name);
        info.type          = module_.pool.event_type;
        info.is_event      = true;
        info.dir           = ir::SignalInfo::Direction::Internal;
        info.shared_notify = next;
        return SharedNotifiers::Entry{ .index = next, .signal = register_signal(std::move(info)) };
    };
    if (waited_props_->objects) {
        shared_notifiers_->any_prop = declare("property");
        ++next;
    }
    for (const slang::ast::Symbol* sym : waited_props_->shared_order) {
        if (waited_props_->objects && sym->kind == SymbolKind::ClassProperty) {
            continue;
        }
        shared_notifiers_->of.emplace(sym, declare(sym->name));
        if (sym->kind == SymbolKind::Root) {
            // The notifier every event trigger fires (WaitPropScan::note_callees),
            // hung on the event type for the backend to find: no store has a field
            // of that type to select, so nothing else can resolve it.
            module_.set_change_notify_shared(module_.pool.event_type, 0, next, /*container=*/false);
        }
        ++next;
    }
}

// Whether the event expression `e` has to be sampled by the process that waits on
// it (lower_sampled_event_wait): it reads heap state (event_expr_reads_heap, or a
// fork-captured automatic) and something can wake the process. Such an expression
// cannot be handed to a continuous process to drive a net the wait could subscribe to
// (synth_event_net): that process would evaluate the handles when it is built, before
// anything has assigned them, and nothing would run it again when the object changes.
// One whose dependencies cannot wake anything stays on the path it was on. A lone class
// property, weak reference or virtual-interface member is not sampled either, whatever it
// is reached through: it has a source of its own that fires on exactly the change the
// control names (push_prop_wait_events, weak_get_call, collect_wait_events), and
// classify_event_control brings it into a list that is.
//
// A string that is not a variable of its own (`{s, "/"}`, `names[i]`, `f()`) is
// sampled as well: a net carries a vector, and a string variable's own any-change
// bucket serves only the variable.
bool Lowerer::event_expr_sampled(const Expression& e) {
    if (e.type->isEvent() || lone_member_term(e)) {
        return false;
    }
    static const MethodOverrides no_overrides;
    const bool named  = e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue;
    bool       sample = is_string_expr(e) && !named;
    if (!sample) {
        sample = event_expr_reads_heap(e, waited_props_ != nullptr ? waited_props_->overrides : no_overrides);
    }
    if (!sample) {
        ankerl::unordered_dense::set<const slang::ast::ValueSymbol*> named_syms;
        WaitLocalScan                                                scan;
        scan.out = &named_syms;
        e.visit(scan);
        sample = std::ranges::any_of(named_syms, [&](const ValueSymbol* vs) { return is_boxed_symbol(*vs); });
    }
    if (!sample) {
        return false;
    }
    const ExprWaitDeps deps = expr_wait_deps(e);
    return !deps.unwakeable && deps.unnotified_box == nullptr;
}

// How the event control `tc` is waited on (LRM 9.4.2, 9.4.2.1). A control none of whose
// terms is sampled keeps the wait sources its terms have (collect_wait_events). One with
// a sampled term is sampled whole, when every other term reads heap state too: the lone
// property, weak reference or virtual-interface member that has a source of its own
// alone is compared with a sample here, like the rest, and a plain signal or an event is
// not. A woken process cannot tell which term woke it, so it cannot tell an event of a
// plain term from a wake that left every sample unchanged: such a list is Mixed.
//
// Only a sampled term that itself reads a class property or a virtual-interface member
// makes a list Mixed. A sampled term that only calls a method keeps the path it was on
// (docs/TODO.md).
Lowerer::EventWait Lowerer::classify_event_control(const TimingControl&                      tc,
                                                   std::vector<const SignalEventControl*>* out) {
    std::vector<const SignalEventControl*> terms;
    event_terms(tc, terms);
    const auto sampled = [&](const SignalEventControl* t) { return event_expr_sampled(t->expr); };
    if (!std::ranges::any_of(terms, sampled)) {
        return EventWait::Static;
    }
    if (std::ranges::all_of(terms, [&](const SignalEventControl* t) {
            return sampled(t) || lone_member_term(t->expr);
        })) {
        if (out != nullptr) {
            *out = std::move(terms);
        }
        return EventWait::Sampled;
    }
    const bool member = std::ranges::any_of(
      terms, [&](const SignalEventControl* t) { return sampled(t) && event_term_reads_member(t->expr); });
    return member ? EventWait::Mixed : EventWait::Static;
}

// Whether the change from `old` to `cur`, both of type `ty`, is the event `edge`
// names (LRM 9.4.2). With no edge that is any change in the value; with one it is
// Table 9-2 on the least significant bit, which only an integral type has (slang
// refuses an edge on any other).
ir::Index Lowerer::sampled_event_hit(ir::Index            old,
                                     ir::Index            cur,
                                     ir::Ref              ty,
                                     slang::ast::EdgeKind edge,
                                     hir::Builder&        b,
                                     ir::SourceLoc        l) {
    using T = hir::Inst::Tag;
    if (edge == slang::ast::EdgeKind::None) {
        if (module_.pool.is_float(ty)) {
            // The bit patterns, as a real signal's store compares them: a NaN is the
            // value it was, and +0.0 is not -0.0 (docs/LRM_NOTES.md, note 75; provisional).
            const ir::Ref   bits     = make_int_type(module_.pool.layout(ty).width, false);
            const ir::Index now_bits = b.float_cvt(T::FBitcast, cur, bits, l);
            const ir::Index was_bits = b.float_cvt(T::FBitcast, old, bits, l);
            return b.binary(T::Ne, now_bits, was_bits, l);
        }
        // A string compares by its characters; everything else, a 4-state vector
        // included, bit for bit.
        const T same = is_string_ref(ty) ? T::Eq : T::CaseEq;
        return b.unary(T::Lnot, b.binary(same, cur, old, l), l);
    }
    const ir::Ref   bit  = make_int_type(1, module_.pool.layout(ty).domain == ir::Domain::Four);
    const ir::Index was  = b.convert(old, bit, false, l);
    const ir::Index now  = b.convert(cur, bit, false, l);
    const ir::Index one  = b.constant(module_.pool.put_int(bit, 1), l);
    const ir::Index zero = b.constant(module_.pool.put_int(bit, 0), l);
    const auto      is   = [&](ir::Index v, ir::Index k) { return b.binary(T::CaseEq, v, k, l); };
    const auto      isnt = [&](ir::Index v, ir::Index k) { return b.unary(T::Lnot, b.binary(T::CaseEq, v, k, l), l); };
    // Table 9-2. posedge: 0 to anything else, or anything but 1 to 1. negedge: 1 to
    // anything else, or anything but 0 to 0. Neither holds between x and z.
    const auto posedge = [&] {
        return b.binary(T::Bor,
                        b.binary(T::Band, is(was, zero), isnt(now, zero), l),
                        b.binary(T::Band, isnt(was, one), is(now, one), l),
                        l);
    };
    const auto negedge = [&] {
        return b.binary(T::Bor,
                        b.binary(T::Band, is(was, one), isnt(now, one), l),
                        b.binary(T::Band, isnt(was, zero), is(now, zero), l),
                        l);
    };
    switch (edge) {
        case slang::ast::EdgeKind::PosEdge:
            return posedge();
        case slang::ast::EdgeKind::NegEdge:
            return negedge();
        default:
            return b.binary(T::Bor, posedge(), negedge(), l);
    }
}

// `@(...)` some of whose terms read heap state (classify_event_control): a class property
// or a virtual-interface member inside a larger expression, a method call, a fork-captured
// automatic, and any lone property or member that shares the list with one. LRM 9.4.2:
// the event of a term is a change in the value of its expression, or the named edge of its
// least significant bit, and "a change of value in any operand of the expression without
// a change in the result of the expression shall not be detected as an event". 9.4.2.3: its
// `iff` is tested when the event occurs. So each term's value is sampled, the process parks
// on everything any term depends on (expr_wait_deps), and each wake compares:
//
//   forever begin
//     s1 = e1; s2 = e2;
//     @(what e1 and e2 depend on);
//     if (e1 changed from s1 [and its iff holds]) break;
//     if (e2 changed from s2 [and its iff holds]) break;
//   end
//
// A wake that changed no term's value parks again, which is what makes the design-wide
// notifiers of expr_wait_deps sound here: they fire for objects the expression never
// reads. A property wakes it through its any-change notifier, whatever edge the term
// names: the edge is the comparison's. A handle or an index a term goes through is a
// signal it depends on, so a re-pointed handle is a change of the term (LRM 9.4.2's
// `@(p.status)` example).
//
// The samples are values of the loop body, not variables: each pass takes its own before
// it parks, and nothing runs between a failed compare and the next sample. A value held
// across a park is the waiting thread's, so several threads forked at one `@` each compare
// against their own. A string is the exception: reading a string place yields the place,
// not a copy, so its sample is copied into a cell (a frame local in a subroutine and in a
// fork child, module storage in a process body, which is a single coroutine).
//
// The value compared is the one the expression has when the woken process runs, which is
// after the process that changed it has suspended. A change that is undone before then is
// not seen, unlike one of an expression over signals (synth_event_net).
//
// An explicit control evaluates its expression where the wait begins, so a null class
// handle in a term is the located fatal of LRM 8.4 and a null virtual interface the one
// of 25.9. An inferred `@*` is different: it reads nothing until its body runs
// (LRM_NOTES 57).
void Lowerer::lower_sampled_event_wait(std::span<const SignalEventControl* const> members,
                                       hir::Builder&                              b,
                                       ir::SourceLoc                              l) {
    struct Member {
        const SignalEventControl* ev;
        ir::Ref                   ty;
        ExprWaitDeps              deps;
        // The cell a string sample is copied into.
        std::optional<TempCell> cell;
    };
    std::vector<Member> ms;
    ms.reserve(members.size());
    for (const SignalEventControl* ev : members) {
        Member m{ .ev = ev, .ty = lower_type(*ev->expr.type), .deps = expr_wait_deps(ev->expr), .cell = std::nullopt };
        if (is_string_ref(m.ty)) {
            m.cell = make_temp_cell(m.ty, "event_sample");
        }
        ms.push_back(std::move(m));
    }
    // One wait over what every term depends on, each source named once: a signal's bucket
    // holds one entry per waiting process, and a member read through the same handle
    // variable is one place.
    ExprWaitDeps all;
    {
        ankerl::unordered_dense::set<uint32_t> signals;
        for (const Member& m : ms) {
            for (const ir::WaitEvent& r : m.deps.reads) {
                if (signals.insert(static_cast<uint32_t>(r.signal)).second) {
                    all.reads.push_back(r);
                }
            }
            for (const VifRead& read : m.deps.vif_reads) {
                add_vif_read(all.vif_reads, read);
            }
            all.props.notifiable.insert(
              all.props.notifiable.end(), m.deps.props.notifiable.begin(), m.deps.props.notifiable.end());
            all.props.weak_gets.insert(
              all.props.weak_gets.end(), m.deps.props.weak_gets.begin(), m.deps.props.weak_gets.end());
            all.props.event_props.insert(
              all.props.event_props.end(), m.deps.props.event_props.begin(), m.deps.props.event_props.end());
            for (const ValueSymbol* vs : m.deps.boxed) {
                if (std::ranges::find(all.boxed, vs) == all.boxed.end()) {
                    all.boxed.push_back(vs);
                }
            }
        }
    }
    // A string and a real are not vectors for convert to resize; an integral value
    // is brought to the expression's own type, as synth_event_net brings it.
    const auto value = [&](const Member& m) {
        const ir::Index v = lower_expr(m.ev->expr, b);
        return is_string_ref(m.ty) || module_.pool.is_float(m.ty) ? v
                                                                  : b.convert(v, m.ty, m.ev->expr.type->isSigned(), l);
    };

    ParkReads park = plan_park_reads(all);

    b.open_region();
    const ir::Index      lpred = true_const(b, l);
    const ir::ExtraSlice lcond = b.close_region();

    b.open_region();
    {
        std::vector<ir::Index> samples;
        samples.reserve(ms.size());
        clear_park_reads(park, b, l);
        {
            // The samples are the test whose handles the park takes.
            park.body = &b;
            const Restore<ParkReads*> recording(park_reads_, &park);
            for (const Member& m : ms) {
                if (m.cell) {
                    b.assign(m.cell->lv(b, l), value(m), l);
                    samples.push_back(ir::Index{});
                } else {
                    samples.push_back(value(m));
                }
            }
        }
        std::vector<ir::WaitEdge> edges;
        push_wait_edges(all, park, b, l, edges);
        b.wait(edges, l);
        for (size_t k = 0; k < ms.size(); ++k) {
            const Member&   m = ms[k];
            // Compared before anything overwrites the cell: a string `old` names the
            // sample's storage, it does not hold a copy of what the sample was.
            const ir::Index old = m.cell ? b.load(m.cell->lv(b, l), l) : samples[k];
            const ir::Index hit = sampled_event_hit(old, value(m), m.ty, m.ev->edge, b, l);
            b.open_region();
            if (m.ev->iffCondition != nullptr) {
                // LRM 9.4.2.3: the event is detected only if the condition holds
                // when it occurs.
                const ir::Index guard = lower_predicate(*m.ev->iffCondition, b);
                b.open_region();
                b.break_(l);
                const ir::ExtraSlice pass = b.close_region();
                b.open_region();
                const ir::ExtraSlice skip = b.close_region();
                b.cond(guard, pass, skip, l);
            } else {
                b.break_(l);
            }
            const ir::ExtraSlice then_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice else_r = b.close_region();
            b.cond(hit, then_r, else_r, l);
        }
    }
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::ExtraSlice step = b.close_region();

    b.loop(lcond, lpred, body, step, /*bottom_test*/ false, l);
    clear_park_reads(park, b, l);
}

// Level-sensitive wait (LRM 9.4.3): suspend until `cond` is true, then run
// the body. Lowered as `forever begin if (cond) break; @(any-change on cond's
// reads); end` followed by the body. An already-true cond breaks on the first
// iteration and falls straight through in zero time (LRM: no suspend); a
// false cond parks on an any-change wait of every signal cond reads and
// re-tests on wake. The break uses `if`'s truth (definite 1 iff any bit is
// definitely 1), so an X cond takes the else path and keeps waiting until a
// definite 1 — matching iverilog. (A top-tested `while (!cond)` is
// wrong here: RedOr of a 4-state cond yields X, not a must-plane 0, so the
// negated loop predicate is non-definite and the loop exits on X.)
//
// A constant-false or read-less cond (`wait(0)`) yields an empty wait event
// list: a suspend with no waker, so the process parks permanently while the
// rest of the simulation proceeds. iverilog does the same (and additionally
// warns at elaboration). Verified against iverilog 13: zero-time
// passthrough, false->true resume, X-blocks, and const-false permanent park
// all match.
void Lowerer::lower_wait_stmt(const WaitStatement& w, hir::Builder& b) {
    const ir::SourceLoc l = loc(w);
    const ExprWaitDeps  deps = expr_wait_deps(w.cond);
    if (deps.unnotified_box != nullptr) {
        // TODO: a covergroup handle, the one type a capture box holds that has no
        // change notifier. A captured event is waited on through its own object.
        unsupported(E(361),
                    "wait on the fork-captured automatic '" + std::string(deps.unnotified_box->name) + "' of type " +
                      deps.unnotified_box->getType().toString() +
                      " is not supported: a capture box of this type has no change notifier");
    }
    if (deps.unwakeable) {
        // The condition reads a class property of a type with no notifier and nothing else
        // that can wake this process: a suspend with an EMPTY event list, a permanent park
        // with no diagnostic. Every property type carries a notifier (prop_can_notify), so
        // this is a disagreement between the pre-pass and the lowering, not a user error.
        // `wait(0)` still parks silently, because that one reads nothing at all and is
        // the documented LRM 9.4.3 behaviour.
        internal_error("internal: wait on a class property of a type with no change notifier");
    }

    ParkReads  reads = plan_park_reads(deps);
    const auto test  = [&] {
        clear_park_reads(reads, b, l);
        reads.body = &b;
        const Restore<ParkReads*> recording(park_reads_, &reads);
        return lower_predicate(w.cond, b);
    };
    const auto park = [&] {
        std::vector<ir::WaitEdge> edges;
        push_wait_edges(deps, reads, b, l, edges);
        // An empty list is legal and meaningful: `wait(0)` reads nothing and
        // parks the process for the rest of the run.
        b.wait(edges, l);
    };
    // `if (cond) break;` for the loop below.
    const auto test_and_break = [&] {
        const ir::Index c = test();
        b.open_region();
        b.break_(l);
        const ir::ExtraSlice then_r = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_r = b.close_region(); // empty
        b.cond(c, then_r, else_r, l);
    };
    // forever { if (cond) break; @(reads); }, or with the park first when the caller
    // has already tested the condition.
    const auto wait_loop = [&](bool park_first) {
        b.open_region();
        const ir::Index      lpred = true_const(b, l);
        const ir::ExtraSlice lcond = b.close_region();

        b.open_region();
        if (park_first) {
            park();
            test_and_break();
        } else {
            test_and_break();
            park();
        }
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::ExtraSlice step = b.close_region(); // empty

        b.loop(lcond, lpred, body, step, /*bottom_test*/ false, l);
    };

    if ((proc_flushes_ && fn_ctx_ == nullptr) || task_flushes_reports()) {
        // LRM 16.4.2: resuming from a wait statement flushes the reports the process queued, but
        // a condition that is already true never suspends it, and a wake that finds the condition
        // still false does not resume it. So the flush follows the loop, on the path that
        // suspended: `if (cond) {} else { forever { @(reads); if (cond) break; } flush }`.
        // The entry test runs once and each wake tests once, exactly as in the plain loop, and an
        // X condition still takes the else path (see above).
        const ir::Index c = test();
        b.open_region();
        const ir::ExtraSlice then_r = b.close_region(); // true already: no suspension, no flush
        b.open_region();
        wait_loop(/*park_first*/ true);
        flush_deferred_on_resume(b, l);
        const ir::ExtraSlice else_r = b.close_region();
        b.cond(c, then_r, else_r, l);
    } else {
        wait_loop(/*park_first*/ false);
    }
    clear_park_reads(reads, b, l);

    lower_stmt(w.stmt, b);
}

} // namespace clotho::lower
