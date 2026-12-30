// Procedural blocks and statements: control flow, loops, case and declarations.

#include "lower/Lowerer.h"

namespace clotho::lower {

// The statement inside any sequential-block / single-statement-list wrappers.
// A labelled statement (`ap: assert property ...`) is a StatementBlockSymbol,
// so its statement arrives one or two layers down rather than bare.
const Statement& Lowerer::unwrap_blocks(const Statement& stmt) {
    const Statement* inner = &stmt;
    for (;;) {
        if (inner->kind == StatementKind::Block &&
            inner->as<BlockStatement>().blockKind == StatementBlockKind::Sequential) {
            inner = &inner->as<BlockStatement>().body;
        } else if (inner->kind == StatementKind::List && inner->as<StatementList>().list.size() == 1) {
            inner = inner->as<StatementList>().list[0];
        } else {
            return *inner;
        }
    }
}

// The procedure's outermost scope, when that scope is a NAMED block:
// `always @clk begin : blk ... end` has blk, `initial begin begin : blk … end
// end` has none (blk is nested inside the unnamed body). Only disabling this
// block flushes the procedure's deferred reports and pending assertion
// attempts (LRM 16.4.4 / 16.14.6.4); disabling a block nested any deeper, or a
// task, never flushes. A timing control is peeled because it is not a scope.
const Symbol* Lowerer::outermost_named_block(const Statement& body) {
    const Statement* s = &body;
    for (;;) {
        if (s->kind == StatementKind::List && s->as<StatementList>().list.size() == 1) {
            s = s->as<StatementList>().list[0];
        } else if (s->kind == StatementKind::Timed) {
            s = &s->as<slang::ast::TimedStatement>().stmt;
        } else {
            break;
        }
    }
    if (s->kind != StatementKind::Block || s->as<BlockStatement>().blockKind != StatementBlockKind::Sequential) {
        return nullptr;
    }

    return s->as<BlockStatement>().blockSymbol;
}

namespace {

// What `body` itself queues reports of: a deferred statement anywhere in it, or a
// unique/priority if or case, but not in a subroutine it calls (a deferred assertion there
// is refused, lower_immediate_assertion; the reports of a called subroutine are tagged with
// the caller's generation by the backend).
struct DeferredAssertionScan : ASTVisitor<DeferredAssertionScan, VisitFlags::AllGood> {
    bool found   = false; // a deferred assertion
    bool flushes = false; // a deferred assertion or a unique/priority statement

    void handle(const ImmediateAssertionStatement& s) {
        found   = found || s.isDeferred;
        flushes = flushes || s.isDeferred;
        visitDefault(s);
    }
    void handle(const ConditionalStatement& s) {
        flushes = flushes || s.check != slang::ast::UniquePriorityCheck::None;
        visitDefault(s);
    }
    void handle(const CaseStatement& s) {
        flushes = flushes || s.check != slang::ast::UniquePriorityCheck::None;
        visitDefault(s);
    }
    void handle(const slang::ast::PatternCaseStatement& s) {
        flushes = flushes || s.check != slang::ast::UniquePriorityCheck::None;
        visitDefault(s);
    }
};

bool holds_deferred_assertion(const Statement& body) {
    DeferredAssertionScan scan;
    body.visit(scan);

    return scan.found;
}

bool holds_flushable_reports(const Statement& body) {
    DeferredAssertionScan scan;
    body.visit(scan);

    return scan.flushes;
}

// The implicit block a label gives a deferred assertion (`a1: assert #0 (...) ...;`, LRM 9.3.5).
// slang builds it from the statement's own syntax, where `begin : a1 ... end` builds a block
// from the block's, so a block that merely holds one assertion is not mistaken for it.
bool is_deferred_assertion_label(const Symbol& sym) {
    if (sym.kind != SymbolKind::StatementBlock) {
        return false;
    }
    const slang::syntax::SyntaxNode* syntax = sym.getSyntax();
    const auto*                      assertion =
      syntax != nullptr ? syntax->as_if<slang::syntax::ImmediateAssertionStatementSyntax>() : nullptr;

    return assertion != nullptr && assertion->delay != nullptr;
}

} // namespace

void Lowerer::lower_procedural_block(const ProceduralBlockSymbol& sym) {
    // A concurrent assertion in this body may need the procedure's own event
    // control as its inferred clock (LRM 16.14.6), so publish it for
    // lower_concurrent_assertion. Cleared first, and set below only where the
    // control is actually peeled: a module-item assertion (the early return
    // just below) and an `initial` have no enclosing event control to inherit.
    // Procedural blocks do not nest, so this needs no save/restore -- the next
    // block clears it on entry.
    proc_timing_ = nullptr;

    // Which named block (if any) a `disable` of the procedure's outermost scope
    // would name; see outermost_named_block and lower_disable.
    proc_root_block_ = outermost_named_block(sym.getBody());

    // Whether its own body queues deferred assertion reports, which makes each event control and
    // wait statement in it a flush point (LRM 16.4.2); see flush_deferred_on_resume.
    proc_defers_  = holds_deferred_assertion(sym.getBody());
    proc_flushes_ = holds_flushable_reports(sym.getBody()) || body_may_report(sym.getBody());

    // A module-item concurrent assertion is not a process of its own. slang
    // wraps it in ProceduralBlockSymbol(Always, isFromAssertion) purely to
    // give it somewhere to live (BlockSymbols.cpp), and lowering the statement
    // emits the monitor's clocked process instead. This wrapper must not also
    // become one: an `always` with no sensitivity is a forever loop, and one
    // whose body emitted nothing spins at time zero. A module-item IMMEDIATE
    // assertion gets the same wrapper and genuinely needs the process, so this
    // keys on the statement rather than on isFromAssertion alone.
    const Statement& item = unwrap_blocks(sym.getBody());
    if (sym.isFromAssertion && item.kind == StatementKind::ConcurrentAssertion) {
        const auto& directive = item.as<slang::ast::ConcurrentAssertionStatement>();
        if (directive.assertionKind == slang::ast::AssertionKind::Expect) {
            // An `expect` is procedural: LRM 16.17 puts it "anywhere a wait
            // statement can appear", which a module item is not, and slang
            // rejects one here. The builder below is a throwaway -- a module-item
            // directive emits only its monitor's own process -- so an `expect`
            // arriving here would have its request store and its wait DROPPED
            // with the builder and block its process forever. Checked rather than
            // trusted, because the cost of being wrong is silence.
            internal_error("internal: an `expect` as a module item");
        }
        hir::Builder b(module_, this);
        // `ap: assert property (...)` is the statement wrapped in a block named
        // for its label, which unwrap_blocks stepped through, so lower_stmt never
        // opened it. Open it here: the label is part of the scope the assertion's
        // report names (LRM 20.10, severity_banner).
        const Symbol* const label = proc_root_block_;
        const bool          named = label != nullptr && !label->name.empty();
        if (named) {
            named_blocks_.push_back({ &label->as<slang::ast::StatementBlockSymbol>(), kNoBlockLabel });
        }
        lower_concurrent_assertion(directive, b);
        if (named) {
            named_blocks_.pop_back();
        }
        return;
    }

    // What the body's fork children reference: an automatic of the body among them
    // is boxed at its declaration (box_if_captured).
    BoxCandidateScan forks;
    sym.getBody().visit(forks);
    proc_fork_refs_ = std::move(forks.candidates);

    ir::Activation             activation = ir::Activation::Always;
    std::vector<ir::WaitEvent> wait_events;
    const Expression*          iff_guard = nullptr;

    if (sym.procedureKind == ProceduralBlockKind::Initial) {
        // LRM 24.3: a program's `initial` procedures execute in the Reactive
        // region, so every print they make lands after the Active-region work
        // of the same time slot. Same one-shot process either way -- only the
        // ring the backend seeds it onto differs.
        activation = in_program_ ? ir::Activation::Reactive : ir::Activation::Initial;
    } else if (sym.procedureKind == ProceduralBlockKind::Final) {
        // A `final` block runs once at simulation end (LRM 9.2.3). The backend
        // runs it, sensitivity-less, on both exit paths after every other
        // process settles. Lowered like an `initial` body; the zero-time
        // requirement (no timing controls) is checked after lowering below.
        activation = ir::Activation::Final;
    }

    // TODO: no non-sequential-behavior warning for `always_ff`. LRM 9.2.2.4
    // says tools should warn when the body does not represent sequential
    // logic, but slang's analysis library has no such diagnostic (unlike
    // inferred-latch / inferred-comb for the other two kinds), so nothing
    // surfaces it today. slang does enforce the hard 9.2.2.4 rules (exactly
    // one event control, no blocking timing controls).

    const Statement* body = &sym.getBody();

    // A deferred assertion outside any procedure is "treated as if it were contained in
    // an always_comb procedure" (LRM 16.4.3). slang wraps it in a plain `always`, and
    // rejects a simple immediate assertion there (Syntax 16-1).
    // `always_comb` / `always_latch` infer sensitivity from the body's reads
    // minus its writes (9.2.2.2.1, legal because of the single-writer rule).
    // `always @*` carries an ImplicitEvent timing wrapping the body, inferred
    // under the subtly different 9.4.2.2 rules (see SensitivityMode).
    const bool comb  = sym.procedureKind == ProceduralBlockKind::AlwaysComb ||
                       sym.procedureKind == ProceduralBlockKind::AlwaysLatch ||
                       (sym.isFromAssertion && item.kind == StatementKind::ImmediateAssertion);
    bool infer = comb;

    // A top-level event control on an `always` is the process's sensitivity
    // list: collect its wait events here and lower the statement underneath.
    // On an `initial` the same syntax is a one-shot blocking wait (LRM 9.4):
    // hoisting it as sensitivity would run the statement unblocked at time
    // zero, so it is left in the body and lowers to a Wait through
    // lower_stmt's Timed case, exactly like a begin/end-wrapped body.
    if (activation == ir::Activation::Always && body->kind == StatementKind::Timed) {
        const TimedStatement& timed = body->as<TimedStatement>();
        if (timed.timing.kind == TimingControlKind::ImplicitEvent) {
            infer = true;
            body  = &timed.stmt;
        } else if (is_event_control(timed.timing) && !sensitivity_needs_handle(timed.timing) &&
                   classify_event_control(timed.timing) == EventWait::Static) {
            iff_guard    = collect_wait_events(timed.timing, wait_events);
            body         = &timed.stmt;
            proc_timing_ = &timed.timing;
        }
        // Otherwise the list names an event with no signal of its own
        // (`always @(ev[i])`). A static subscription cannot carry a runtime
        // handle, so the control is LEFT IN THE BODY: `looping` below wraps the
        // block in a forever loop and the `@(...)` lowers as an ordinary
        // intra-body wait, which re-evaluates the handle on every pass. That is
        // also the more correct reading of a re-triggering sensitivity list.
    }

    // An `always` is semantically a forever loop around its body (LRM 9.2.2).
    // Clotho models that loop implicitly when the body re-triggers on a
    // sensitivity list (event control above) or the block is combinational
    // (always_comb / always_latch / @*, inferred below). Any other `always` —
    // driven by a `#delay` or an internal `@`, or with no timing at all — has
    // no sensitivity to re-trigger it, so the forever loop must live in its
    // own body. A body with no internal timing control is a legal but
    // pathological zero-delay infinite loop (it hangs at time zero);
    // we lower it faithfully rather than reject it.
    // An inferred sensitivity that reads a virtual-interface member or a class
    // property cannot be a static subscription (it would have to name the instance or
    // object a handle names at each wake), so such a body waits in its own loop; see
    // lower_inferred_loop. A design that reads none keeps the static list.
    bool handle_loop = false;
    if (infer) {
        HandleReads                handles;
        std::vector<ir::WaitEvent> unused;
        collect_inferred_sensitivity(*body, comb ? SensitivityMode::Comb : SensitivityMode::ImplicitEvent, unused, &handles);
        handle_loop = handles.any();
        infer       = infer && !handle_loop;
    }
    const bool looping = activation == ir::Activation::Always && !infer && wait_events.empty();

    hir::Builder b(module_, this);
    if (handle_loop) {
        lower_inferred_loop(*body, comb, b, to_source_loc(sym.location));
    } else if (looping) {
        lower_forever(*body, b);
    } else if (iff_guard != nullptr) {
        // `always @(ev iff C) BODY` — wake on `ev`, run the body only when the
        // guard holds at event time (LRM 9.4.2.3). Gating the already-lowered
        // body with `if (C)` is observably identical: the body is
        // side-effect-free when skipped and the block re-subscribes each pass.
        emit_guarded_body(*body, *iff_guard, b, to_source_loc(sym.location));
    } else {
        lower_stmt(*body, b);
    }
    // Inferred sensitivity is read from the body after lowering, so any
    // block-local declarations it touched are already registered in sigmap_.
    if (infer) {
        collect_inferred_sensitivity(
          *body, comb ? SensitivityMode::Comb : SensitivityMode::ImplicitEvent, wait_events);
    }
    // always_comb / always_latch evaluate once at time zero (LRM 9.2.2.2), so
    // they settle from declaration-initialized values. An `always @*` or an
    // explicit `@(...)` list is a plain sensitivity list that runs only when a
    // listed signal changes, matching Verilog, so it is left non-self-starting.
    const bool self_start = comb;
    ir::Ir body_ir = b.finish();
    // A `final` block is zero-time (LRM 9.2.3): it must not suspend. slang
    // rejects a time-consuming statement in a `final` at elaboration, so this
    // guard is defense in depth — reached only if that check ever regresses.
    if (activation == ir::Activation::Final) {
        for (size_t i = 0; i < body_ir.inst_count(); ++i) {
            const ir::Inst::Tag t = body_ir.tag(static_cast<ir::Index>(i));
            if (t == ir::Inst::Tag::Delay || t == ir::Inst::Tag::Wait) {
                internal_error("internal: a final block holds a timing control, which slang rejects (LRM 9.2.3)");
            }
        }
    }
    // LRM 16.4.4: a REMOTE `disable` of this procedure's outermost scope has to
    // bump THIS procedure's deferred generation, so the target has to be able to
    // name the process it belongs to.
    if (proc_root_block_ != nullptr && disable_flushes_.contains(proc_root_block_) &&
        disable_roots_.contains(proc_root_block_)) {
        const auto id = disable_targets_.find(proc_root_block_);
        if (id != disable_targets_.end()) {
            if (module_.disable_flush_proc.size() < module_.disable_targets) {
                module_.disable_flush_proc.resize(module_.disable_targets, ir::Module::no_flush_proc);
            }
            module_.disable_flush_proc[id->second] = static_cast<uint32_t>(module_.processes().size());
        }
    }
    add_process(
      ir::Process{ .activation  = activation,
                   .wait_events = std::move(wait_events),
                   .self_start  = self_start,
                   // LRM 9.2.2.2: the time-zero run of always_comb /
                   // always_latch follows every initial / always start.
                   .starts_after_procedures = self_start,
                   // LRM 13.4.4: an `initial` / `always` procedure is a thread
                   // whose calls may schedule events. A `final` block is not
                   // one of the two, and what it scheduled could never run
                   // anyway (the drain has ended by then).
                   .caller_kind = activation == ir::Activation::Final ? ir::CallerKind::Final : ir::CallerKind::Allowed,
                   .span        = span_of(sym),
                   .ir          = std::move(body_ir),
                   .scope       = cur_scope_id() });
}

void Lowerer::lower_stmt(const Statement& stmt, hir::Builder& b) {
    cur_range_ = stmt.sourceRange;
    // A task parks in the middle of its body, and a dump samples at the end of the
    // instant, when the formals hold what the statements before the park wrote. A
    // list or block only holds statements, and a return syncs before it returns.
    if (fn_ctx_ != nullptr && fn_ctx_->is_task && !fn_ctx_->formal_mirrors.empty() &&
        stmt.kind != StatementKind::List && stmt.kind != StatementKind::Block && stmt.kind != StatementKind::Return) {
        sync_formal_mirrors(b, loc(stmt));
    }
    switch (stmt.kind) {
        case StatementKind::List:
            for (const Statement* s : stmt.as<StatementList>().list) {
                lower_stmt(*s, b);
            }
            break;
        case StatementKind::Block: {
            const BlockStatement& blk = stmt.as<BlockStatement>();
            if (blk.blockKind != StatementBlockKind::Sequential) {
                lower_fork(blk, b);
                break;
            }
            if (blk.blockSymbol == nullptr || blk.blockSymbol->name.empty()) {
                lower_stmt(blk.body, b);
                break;
            }
            // A block some `disable` names becomes a NamedBlock region, so the
            // backend has an end block to branch to; every other named block
            // stays flattened, its name reaching only %m. A block named from
            // OUTSIDE additionally carries the occupant bookkeeping the remote
            // form's force-wake needs.
            const auto     targeted = disable_targets_.find(blk.blockSymbol);
            const uint32_t label    = targeted != disable_targets_.end() ? targeted->second : kNoBlockLabel;
            named_blocks_.push_back({ blk.blockSymbol, label });
            if (label == kNoBlockLabel) {
                lower_stmt(blk.body, b);
            } else {
                b.open_region();
                lower_stmt(blk.body, b);
                const ir::ExtraSlice body = b.close_region();
                b.named_block(body, label, disable_remote_.contains(blk.blockSymbol), loc(stmt));
            }
            named_blocks_.pop_back();
            break;
        }
        case StatementKind::Timed: {
            // A timing control nested inside a process body. A delay (#n) lowers
            // to a Delay instruction (suspend + reschedule on the timing wheel);
            // an event wait (@(edge sig)) lowers to a Wait instruction (suspend
            // on the signal's wait queue). Either way the body underneath runs
            // once the process resumes. (A process's top-level @(edge)
            // sensitivity is consumed in lower_procedural_block, not here.)
            const TimedStatement& timed = stmt.as<TimedStatement>();
            if (timed.timing.kind == TimingControlKind::Delay) {
                const Expression& amount = timed.timing.as<DelayControl>().expr;
                b.unary(hir::Inst::Tag::Delay, scaled_delay(amount, b), loc(stmt));
            } else if (timed.timing.kind == TimingControlKind::ImplicitEvent) {
                // `@*` waits on what the statement under it reads, so it needs the
                // statement as well as the control.
                lower_implicit_event_wait(timed.stmt, b, loc(stmt));
            } else if (is_event_control(timed.timing)) {
                lower_event_wait(timed.timing, b, loc(stmt));
            } else if (timed.timing.kind == TimingControlKind::CycleDelay) {
                lower_cycle_delay(timed.timing.as<CycleDelayControl>(), b, loc(stmt));
            } else {
                // `#1step`, which the delay grammar derives (A.2.2.3).
                unsupported(E(228), "this timing control on a statement is not supported");
            }
            lower_stmt(timed.stmt, b);
            break;
        }
        case StatementKind::ExpressionStatement: {
            const Expression& e = stmt.as<ExpressionStatement>().expr;
            if (e.kind == ExpressionKind::Assignment) {
                lower_assign(e.as<AssignmentExpression>(), b);
            } else if (e.kind == ExpressionKind::Call) {
                const CallExpression& call = e.as<CallExpression>();
                // `void'($cast(...))` is the function form (LRM 13.4.1, 6.24.2): it answers 0 and
                // never reports. slang binds it as this statement's call, so the statement's syntax
                // tells it from a bare `$cast(...);`, the task form.
                if (call.isSystemCall() && call.getSubroutineName() == "$cast" && stmt.syntax != nullptr &&
                    stmt.syntax->kind == slang::syntax::SyntaxKind::VoidCastedCallStatement) {
                    (void)lower_cast(call, b, /*task_form=*/false);
                } else {
                    lower_call(call, b);
                }
            } else if (e.kind == ExpressionKind::UnaryOp) {
                // A bare `i++;` / `--i;` statement: bump and discard the value.
                lower_unary(e.as<UnaryExpression>(), b);
            } else if (e.kind == ExpressionKind::NewClass) {
                // A bare `super.new(...)` statement (LRM 8.15). The constructor's
                // entry has made the call (build_function).
                if (!e.as<slang::ast::NewClassExpression>().isSuperClass) {
                    illegal(E(229),
                            "a constructor call is a statement only as super.new(...); no statement_item derives a "
                            "bare `new` (LRM 12.3, Syntax 12-1)");
                }
            } else {
                illegal(E(230),
                        "an expression is a statement only as an assignment, an increment or decrement, or a "
                        "subroutine call (LRM 12.3, Syntax 12-1: no statement_item derives any other expression)");
            }
            break;
        }
        case StatementKind::Conditional:
            lower_conditional(stmt.as<ConditionalStatement>(), b);
            break;
        case StatementKind::Empty:
            break;
        case StatementKind::VariableDeclaration:
            lower_var_decl(stmt.as<VariableDeclStatement>().symbol, b);
            break;
        case StatementKind::Case:
            lower_case(stmt.as<CaseStatement>(), b);
            break;
        case StatementKind::PatternCase:
            lower_pattern_case(stmt.as<slang::ast::PatternCaseStatement>(), b);
            break;
        case StatementKind::RandCase:
            lower_randcase(stmt.as<slang::ast::RandCaseStatement>(), b);
            break;
        case StatementKind::RandSequence:
            lower_randsequence(stmt.as<RandSequenceStatement>(), b);
            break;
        case StatementKind::ForLoop:
            lower_for(stmt.as<ForLoopStatement>(), b);
            break;
        case StatementKind::WhileLoop:
            lower_while(stmt.as<WhileLoopStatement>(), b);
            break;
        case StatementKind::ForeverLoop:
            lower_forever(stmt.as<ForeverLoopStatement>().body, b);
            break;
        case StatementKind::RepeatLoop:
            lower_repeat(stmt.as<RepeatLoopStatement>(), b);
            break;
        case StatementKind::DoWhileLoop:
            lower_do_while(stmt.as<DoWhileLoopStatement>(), b);
            break;
        case StatementKind::ForeachLoop:
            lower_foreach(stmt.as<ForeachLoopStatement>(), b);
            break;
        case StatementKind::ImmediateAssertion:
            lower_immediate_assertion(stmt.as<ImmediateAssertionStatement>(), b);
            break;
        case StatementKind::Break:
            lower_break(stmt, b);
            break;
        case StatementKind::Continue:
            b.continue_(loc(stmt));
            break;
        case StatementKind::Return:
            lower_return(stmt.as<ReturnStatement>(), b);
            break;
        case StatementKind::EventTrigger:
            lower_event_trigger(stmt.as<EventTriggerStatement>(), b);
            break;
        case StatementKind::Wait:
            lower_wait_stmt(stmt.as<WaitStatement>(), b);
            break;
        case StatementKind::ProceduralAssign:
            lower_proc_assign(stmt.as<ProceduralAssignStatement>(), b);
            break;
        case StatementKind::ProceduralDeassign:
            lower_proc_deassign(stmt.as<ProceduralDeassignStatement>(), b);
            break;
        case StatementKind::ConcurrentAssertion:
            lower_concurrent_assertion(stmt.as<slang::ast::ConcurrentAssertionStatement>(), b);
            break;
        case StatementKind::Disable:
            lower_disable(stmt.as<slang::ast::DisableStatement>(), b);
            break;
        case StatementKind::DisableFork:
            // LRM 9.6.3: end every descendant of the calling process, "not just
            // immediate children", including descendants of children that have
            // already terminated (docs/design/processes.md). Exactly `kill` over
            // the subtree, with the caller itself spared.
            b.proc_ctl(ir::ProcOp::DisableFork, {}, loc(stmt));
            break;
        case StatementKind::WaitFork:
            if (proc_defers_) {
                // TODO: A process that resumes from `wait fork` after being suspended reaches a flush
                // point, which discards its pending reports (docs/lrm/18.md). Until #1347 is fixed,
                // `wait fork` is refused in a process that holds a deferred assertion, and until
                // #704 is fixed, `unique` and `priority` violation reports are kept across it.
                // Flushing needs the resume to be known (a `wait fork` with no live child never
                // suspends), which the frontend cannot tell.
                unsupported(E(231),
                            "wait fork in a process that holds a deferred assertion is not supported yet "
                            "(whether resuming from it flushes the process's pending reports is not settled)");
            }
            // LRM 9.6.1: block until every immediate child has completed
            // (docs/design/processes.md).
            b.proc_wait(ir::ProcOp::WaitFork, {}, loc(stmt));
            break;
        case StatementKind::WaitOrder:
            lower_wait_order(stmt.as<slang::ast::WaitOrderStatement>(), b);
            break;
        case StatementKind::ProceduralChecker:
            unsupported(E(232), "a checker instantiated in procedural code is not supported (LRM 17.3)");
        default:
            unsupported(E(233), "unsupported statement");
    }
}

// `disable <named block>` / `disable <task>` (LRM 9.6.2). slang has already
// refused every other target shape (diag::InvalidDisableTarget), so the symbol
// here is either a StatementBlockSymbol or a task.
//
// Two forms lower. The LEXICAL one — a block that encloses this statement,
// inside a single-activation process body — is a structured multi-level exit,
// a generalized `break`, and is what LRM examples 1, 2 and 5 are. The REMOTE
// one — a sibling block, or a block in another process — marks whatever
// activation is inside the target region and force-wakes it, so the abort runs
// in that activation's own frame at its own poll point. See
// docs/design/processes.md.
void Lowerer::lower_disable(const slang::ast::DisableStatement& s, hir::Builder& b) {
    const Symbol& target = *s.target.as<slang::ast::ArbitrarySymbolExpression>().symbol;

    const auto it = disable_targets_.find(&target);
    if (it == disable_targets_.end()) {
        internal_error("internal: disable target was not labelled in the Collect pass");
    }

    if (is_deferred_assertion_label(target)) {
        // TODO: LRM 16.4.4 cancels "any pending assertion reports for that assertion". A pending
        // report carries only its process's generation, which is the whole queue's identity, so
        // one assertion's reports cannot be told from the rest; it needs a tag per assertion
        // on each report. Until then `disable a1;` would compile, do nothing, and leave the
        // reports to mature, so it is refused. Disabling a block that holds the assertion is not
        // this: that follows the outermost-scope rule further down.
        unsupported(E(234),
                    "disable of a deferred assertion is not supported yet (its pending reports cannot "
                    "be cancelled one assertion at a time)");
    }

    if (target.kind != SymbolKind::StatementBlock) {
        // A task target (LRM 9.6.2): every activation ends, including ones this
        // process never started, so the abort walks the task's activation list
        // rather than a single occupant slot.
        if (disable_hard_.contains(&target)) {
            // TODO: a task whose body can park where the abort cannot claim the
            // park -- a time-consuming call it makes (one that forks included), an
            // `expect`. A fork in the task's own body is not one: its children are
            // activations of the target (build_fork_child) and release the join. The
            // nested-call case additionally needs the callee's activation ended too
            // (9.6.2 disables downward along the enable chain), which is a second
            // list walk this does not have.
            unsupported(E(235),
                        "disable of a task whose body can park on a time-consuming call (one "
                        "that forks included) or an expect is not supported yet (the abort cannot "
                        "claim that park)");
        }
        b.disable_remote(it->second, loc(s));
        // LRM 9.6.2 example 4: a task disabling ITSELF. The activation running
        // this statement is one of the ones that has to end, and it is the only
        // one the force-wake above cannot reach -- it is running, not parked. A
        // child the task forked is one of those activations too, and its own body
        // has no subroutine symbol, so the target id is what names the task.
        if (fn_ctx_ != nullptr && fn_ctx_->disable_target == it->second) {
            b.disable_abort(loc(s));
        }
        return;
    }
    if (disable_fork_via_call_.contains(&target)) {
        // TODO: a block whose body calls a subroutine that forks. LRM 9.6.2 ends "all
        // activities enabled within the named block", those children included
        // (docs/LRM_NOTES.md, note 93), but they are built in the callee, so no
        // activation list names them and the disable would leave them running.
        unsupported(E(236),
                    "disable of a block whose body calls a subroutine that forks is not supported "
                    "yet (the forked processes are not tracked as part of the block)");
    }
    bool     found     = false;
    bool     inherited = false;
    uint32_t label     = kNoBlockLabel;
    for (size_t n = named_blocks_.size(); n > 0 && !found; --n) {
        if (named_blocks_[n - 1].sym == &target) {
            found     = true;
            label     = named_blocks_[n - 1].label;
            inherited = named_blocks_[n - 1].inherited;
        }
    }

    if (found && (inherited || disable_forked_.contains(&target)) && disable_hard_.contains(&target)) {
        // TODO: a block with forked children whose body can park behind a
        // time-consuming task call or an `expect`. A child is woken by a `disable`
        // exactly as a block occupant is, and the abort cannot claim those parks (the
        // call's completion would resume it a second time).
        unsupported(E(237),
                    "disable of a block with forked children whose body can park on a "
                    "time-consuming task call or an expect is not supported yet (the abort cannot "
                    "claim that park)");
    }
    if (found && (fn_ctx_ != nullptr || disable_forked_.contains(&target))) {
        // A block that encloses this statement inside a body that can have
        // several activations, or that has a fork in it, whose children are
        // activations of it too. A bare branch would end only the one running it,
        // and LRM 9.6.2 ends them all — so mark every activation on the list
        // first (the walk skips this one, which is running, not parked) and then
        // take the ordinary structured exit out of our own copy.
        b.disable_remote(it->second, loc(s));
    }
    if (!found) {
        // The remote form. It does not care where the DISABLER runs — it marks an
        // occupant and pushes a handle — so a task, function or action block may
        // carry one. What has to hold is on the target side.
        if (disable_hard_.contains(&target)) {
            // TODO: a remote target whose region can park behind something the
            // abort cannot claim -- a time-consuming task call or a fork in a
            // callee (the process would be resumed a second time by that
            // activation's completion), or an `expect`. A `#delay`, an `@event` wait,
            // a `#0` and a task call that consumes no time are supported.
            unsupported(E(238),
                        "disable of a block whose body can park on a time-consuming task call "
                        "(one that forks included) or an expect is not supported yet from outside "
                        "the block (the abort cannot claim that park)");
        }
        if (disable_roots_.contains(&target) && disable_flushes_.contains(&target)) {
            // LRM 16.4.4: this is the target procedure's OUTERMOST scope, so its
            // pending deferred reports are dropped. The bump names the target,
            // because the counter to move is the target procedure's, not ours.
            b.defer_flush(it->second, loc(s));
        }
        b.disable_remote(it->second, loc(s));
        return;
    }
    if (label == kNoBlockLabel) {
        internal_error("internal: disable target was not labelled in the Collect pass");
    }
    if (inherited) {
        // This body is a fork child of the target's, an activation of it with no
        // region of its own to leave: it ends itself, after the walk above marked
        // every other activation (LRM 9.6.2 example 4's shape, for a block).
        if (disable_roots_.contains(&target) && disable_flushes_.contains(&target)) {
            // LRM 16.4.4: the target is a procedure's OUTERMOST scope, so its pending
            // deferred reports are dropped, as in the lexical and remote forms. This body
            // is a fork child, so the bump names the target's procedure, not ours.
            b.defer_flush(it->second, loc(s));
        }
        b.disable_abort(loc(s));
        return;
    }
    if (&target == proc_root_block_ && disable_flushes_.contains(&target)) {
        // LRM 16.4.4 / 16.14.6.4: disabling the OUTERMOST scope of a procedure
        // drops its pending deferred reports. Lexically that procedure IS this
        // one, so the generation counter to bump is this group's own — one
        // instruction, immediately before the exit.
        b.defer_flush(ir::kDisableOwnTarget, loc(s));
    }

    b.disable(label, loc(s));
}

void Lowerer::lower_fork(const BlockStatement& blk, hir::Builder& b) {
    const ir::ForkKind kind = blk.blockKind == StatementBlockKind::JoinAny  ? ir::ForkKind::JoinAny
                            : blk.blockKind == StatementBlockKind::JoinNone ? ir::ForkKind::JoinNone
                                                                           : ir::ForkKind::Join;
    const char* kind_name = kind == ir::ForkKind::JoinAny    ? "fork..join_any"
                          : kind == ir::ForkKind::JoinNone   ? "fork..join_none"
                                                             : "fork..join";

    // The fork body's top-level statements split into TWO different things, and LRM
    // 9.3.2 is what separates them: the fork's own block_item_declarations, which
    // are initialized in the parent "before any processes are spawned", and the
    // remaining statements, each of which is one child process.
    //
    // A flat walk that made every top-level statement a child was wrong twice over.
    // The declared variable landed in that declaration-child's own frame, where its
    // siblings could not see it -- reported as `reference to unknown signal 'k'` for
    // the clause's own example -- and under join_any the declaration child completes
    // immediately, satisfying the join before any real child has run.
    std::vector<const Statement*>           children;
    std::vector<const VariableDeclStatement*> decls;
    for_each_fork_stmt(blk, [&](const Statement& s) {
        if (const auto* d = s.as_if<VariableDeclStatement>()) {
            decls.push_back(d);
            return;
        }
        children.push_back(&s);
    });
    if (children.empty() && decls.empty()) {
        return; // `fork join` with no children: a no-op.
    }

    // A child body gets its OWN frame, and may outlive both the activation that
    // forked it and the next entry to the block it was forked in. So an automatic
    // or a formal of the enclosing body that a child references lives in a GC box,
    // and the child receives the box HANDLE by value:
    // of the formal's one box in a subroutine, of the box made at the
    // variable's declaration otherwise (box_if_captured).
    //
    // One rule for all three join kinds. The predecessor passed a fat
    // `ArgDir::Ref` -- a raw pointer into the enclosing frame -- under `join`
    // only, and that had two independent limits, neither of them about the join
    // kind: the ref ABI could carry only a packed integral or a dynamic array, so
    // a string / real / unpacked / queue / handle capture was refused outright;
    // and a `kill` on a joining parent frees the frame under children that abort
    // later (docs/design/processes.md), so even `join` did not really
    // guarantee the lifetime the pointer needed. The box has reference semantics,
    // and a live coroutine frame is a conservative GC root, so it outlives the
    // parent activation with no refcount and no ownership surgery.
    const ir::SourceLoc             l = loc(blk);
    std::vector<const ValueSymbol*> captures;

    // A named fork is a named block (LRM 9.3.4, and 9.3.5 for a label before
    // `fork`): a hierarchy scope of its own, which %m names (LRM 21.2.1.5) in its
    // declarations' initializers and in every child, and a `disable` target. It is
    // open in the parent's stack for the whole fork, so each child's invoking scope
    // (build_fork_child, from hier_name) ends in it and each child inherits it as
    // an enclosing targeted block when a `disable` names it.
    const bool named = blk.blockSymbol != nullptr && !blk.blockSymbol->name.empty();
    if (named) {
        const auto targeted = disable_targets_.find(blk.blockSymbol);
        named_blocks_.push_back(
          { blk.blockSymbol, targeted != disable_targets_.end() ? targeted->second : kNoBlockLabel });
    }

    // The fork's own block_item_declarations, materialized IN THE PARENT before any
    // child is built or spawned, in declaration order (LRM 9.3.2: "initialized to
    // their initialization value expression whenever execution enters their scope
    // and before any processes are spawned").
    //
    // Declaration order is load-bearing rather than incidental: each declaration
    // is lowered, and boxed if a child references it, before the next is reached,
    // so `automatic int a = j; automatic int b = a + 1;` resolves `a` through the
    // box just written. Once the variable is parent-side storage a child
    // referencing it is an ORDINARY CAPTURE, which is why the rest of this
    // function needs nothing new for it.
    for (const VariableDeclStatement* d : decls) {
        if (d->symbol.lifetime != slang::ast::VariableLifetime::Automatic) {
            // A STATIC declaration is precisely the one that opts OUT of the
            // per-entry initialization above, so 9.3.2 and 6.21 do not disagree
            // here. 6.21 is explicit: the `static` keyword "shall be required when
            // an initialization value is specified as part of a static variable's
            // declaration to indicate the user's intent of executing that
            // initialization only once at the beginning of simulation". 9.3.2's
            // "whenever execution enters their scope" is the per-entry rule that
            // `automatic` selects -- which is what makes the clause's own example
            // spell it `automatic int k = j` -- while its "before any processes are
            // spawned" is a rule about WHERE, and lowering in the parent at the fork
            // satisfies that for either lifetime.
            //
            // So this is ordinary static storage in the block's own scope: a module
            // signal in a process body, a persistent signal in a subroutine
            // (declare_storage), with the initializer run once in PreInit. No box
            // and no capture -- shared storage already outlives every child, which
            // is why ForkCaptureDetector skips it -- and a named fork is a
            // hierarchical scope, so `blk.decl` stays reachable by name.
            lower_var_decl(d->symbol, b);
            continue;
        }
        // Ordinary declaration lowering: a fresh box on every entry to the fork if
        // a child references the variable (LRM 9.3.2's "local copy, k, for each
        // value of j"), and the initializer, a field default or the type default
        // (LRM Table 6-7) stored exactly as anywhere else.
        lower_var_decl(d->symbol, b);
    }

    // What the children take: the boxed symbols of this body they reference, in
    // first-reference order, which IS a child's formal order.
    ForkCaptureDetector                                              d;
    ankerl::unordered_dense::set<const ValueSymbol*>                 boxed_syms;
    const ankerl::unordered_dense::map<const ValueSymbol*, uint32_t> no_locals;
    if (fn_ctx_ != nullptr) {
        d.locals = &fn_ctx_->localmap;
        for (const auto& [sym, bx] : fn_ctx_->boxed) {
            boxed_syms.insert(sym);
        }
        d.this_var = fn_ctx_->this_var;
    } else {
        // A process body's other variables are module signals, which a child
        // reaches as the body does.
        d.locals = &no_locals;
    }
    // A process body's captured automatics are in boxes of the process, which a
    // fork in one of its randsequence productions takes as the body's own do.
    for (const ValueSymbol* sym : proc_fork_refs_) {
        if (proc_fork_boxes_.contains(sym)) {
            boxed_syms.insert(sym);
        }
    }
    d.boxed = &boxed_syms;
    for (const Statement* c : children) {
        c->visit(d);
    }
    captures = std::move(d.captured);

    if (fn_ctx_ != nullptr) {
        // LRM 13.4.4 allows `fork … join_none` in a function -- it schedules
        // processes and returns, consuming no time -- and slang enforces the rest
        // (`join` / `join_any` there are rejected as time-consuming, and inside a
        // join_none block it clears its own function flag so the children may hold
        // anything a task may). The other two kinds cannot reach here through the
        // front end; `is_task` is the real discriminator, so the fail stays.
        //
        // Which CALLERS may reach a function that schedules an event is a whole-call-graph
        // question and is checked once, after lowering (ir/Schedules.h).
        if (!fn_ctx_->is_task && kind != ir::ForkKind::JoinNone) {
            internal_error("internal: " + std::string(kind_name) +
                           " inside a function, which slang rejects as "
                           "time-consuming (LRM 13.4.4)");
        }
        // "the enclosing task's" would be wrong in a function, where the captures
        // that matter are its own formals -- which is exactly the shape of LRM
        // 13.4.4's own `watch_for_zero` example.
        const char* enclosing = fn_ctx_->is_task ? "task" : "function";
        // Every capture rides a GC box: made at body entry for a formal or the
        // return variable, at its declaration for an automatic the body declares,
        // in the driver for a `rand join` operand's formal, or, seen from a
        // randsequence production, at the declaration in the process body. A
        // symbol with none is one nothing boxes.
        for (const ValueSymbol* sym : captures) {
            if (!fn_ctx_->boxed.contains(sym) && !proc_fork_boxes_.contains(sym)) {
                internal_error("internal: " + std::string(kind_name) + " child that reads the enclosing " + enclosing +
                               "'s '" + std::string(sym->name) + "' has no capture box");
            }
        }
    }

    if (children.empty()) {
        // Declarations but no child statement, e.g. `fork automatic int k = f(); join`.
        // Their initializers have run above -- LRM 9.3.2 initializes them on entry to
        // the scope, so a side-effecting initializer still happens -- and there is
        // nothing to spawn and nothing to join.
        if (named) {
            named_blocks_.pop_back();
        }
        return;
    }

    std::vector<ir::FunctionId> ids;
    ids.reserve(children.size());
    // The targeted blocks every child is activity within (LRM 9.6.2: "all activities
    // enabled within the named block ... shall be terminated as well"): the ones
    // open around this fork, the fork block itself among them when a `disable`
    // names it. Each child becomes an activation of them (build_fork_child).
    std::vector<OpenBlock> enclosing;
    for (const OpenBlock& ob : named_blocks_) {
        if (ob.label != kNoBlockLabel) {
            enclosing.push_back({ ob.sym, ob.label, true });
        }
    }
    for (const Statement* c : children) {
        ids.push_back(build_fork_child(*c, captures, kind, enclosing));
    }
    if (named) {
        named_blocks_.pop_back();
    }

    // The capture actuals, in the order the children took their formals: each is
    // the box HANDLE by value, an rvalue rather than the box's own home, so nothing
    // the child holds points into this activation. Evaluated here, in the ENCLOSING
    // frame (build_fork_child's FnScope is already unwound).
    std::vector<ir::Index> args;
    args.reserve(captures.size());
    for (const ValueSymbol* sym : captures) {
        args.push_back(capture_handle(*sym, b, l));
    }
    b.fork(ids, args, kind, l);
}

// Reduce a condition expression to its 1-bit truth value for `if`/`?:`.
// LRM §12.4: the condition is true if any bit is 1, false if all bits are 0,
// and ambiguous (X) otherwise. That is exactly reduction-OR: must = any bit
// definitely 1, may = any bit could be 1 (Z bits read as X via `may`). This
// also normalizes a multi-bit predicate to the 1-bit value `b.cond`/`b.select`
// require; without it the backend emits a mismatched-width icmp.
// A string condition is illegal (docs/lrm/17.md). Until it is rejected (#504) it
// is true iff non-empty, as slang's const-eval takes it.
// RedOr of the non-negative 2-state length is exactly len != 0, definite
// 0/1, so it also satisfies the backend's definite-1 loop rule.
ir::Index Lowerer::lower_predicate(const Expression& cond, hir::Builder& b) {
    const ir::SourceLoc l = loc(cond);
    if (is_string_expr(cond)) {
        const ir::Index len = b.unary(hir::Inst::Tag::StrLen, lower_expr(cond, b), l);
        return b.unary(hir::Inst::Tag::RedOr, len, l);
    }
    const ir::Index pred = lower_expr(cond, b);
    if (cond.type->isFloating()) {
        // A real condition is true iff nonzero — a definite 1-bit result
        // (reals carry no x/z).
        return b.binary(hir::Inst::Tag::FNe, pred, real_zero(cond, b, l), l);
    }
    return b.unary(hir::Inst::Tag::RedOr, pred, l);
}

// A loop condition (12.7) has the same truth value as an `if` condition
// (12.4): true iff any bit is definitely 1. Reduce to a 1-bit predicate with
// lower_predicate so a multi-bit or real condition is normalized here, not
// left to the backend (which would emit a width-mismatched compare on the
// native-width must plane, or route a real plane through must_of).
ir::Index Lowerer::lower_loop_cond(const Expression& cond, hir::Builder& b) {
    return lower_predicate(cond, b);
}

// Whether the if/else-if chain rooted at `c` ends in an explicit `else`
// (a non-`ConditionalStatement` at the bottom of the ifFalse spine). Used to
// decide the priority-if no-match report: an explicit else always matches, so
// a chain with one can never no-match. A `begin ... end`-nested inner `if` is
// a BlockStatement, so it correctly counts as a final else (LRM 12.4.2).
bool Lowerer::chain_has_final_else(const ConditionalStatement& c) const {
    const ConditionalStatement* cur = &c;
    while (cur->ifFalse != nullptr) {
        const auto* nested = cur->ifFalse->as_if<ConditionalStatement>();
        if (nested == nullptr) {
            return true;
        }
        cur = nested;
    }
    return false;
}

void Lowerer::lower_conditional(const ConditionalStatement& c, hir::Builder& b) {
    // unique / unique0 / priority on `if` add the LRM 12.4.2 violation checks;
    // execution (ordered first-match) is identical to a plain if.
    //   - priority / unique: no-match report when no condition is true and the
    //     chain has no explicit final else (kind 0). unique0 stays silent.
    //   - unique / unique0: overlap report when >1 condition is true (kind 1).
    using Check = slang::ast::UniquePriorityCheck;
    if (c.check == Check::Unique || c.check == Check::Unique0) {
        lower_unique_if(c, b);
        return;
    }
    // priority (or the plain None case, which sets no flag): the lazy chain
    // with a no-match report threaded to its terminal.
    const bool report_no_match = c.check == Check::Priority && !chain_has_final_else(c);
    lower_if_chain(
      c, report_no_match, report_no_match ? banner_at(c.sourceRange.start()) : std::string{}, loc(c), b);
}

// Eager lowering for unique / unique0 `if` (LRM 12.4.2). The else-if spine is
// collected into arms, every arm predicate is evaluated once up front (the
// LRM permits any-order eager evaluation for unique/unique0 and requires
// continuing past the first true condition to detect overlap), and the temps
// are reused for the overlap check and the first-match dispatch. Mirrors the
// case path (lower_case_unique) over if arms instead of case items.
void Lowerer::lower_unique_if(const ConditionalStatement& c, hir::Builder& b) {
    using Check = slang::ast::UniquePriorityCheck;

    // Walk the ifFalse spine, collecting each same-series arm. The spine ends
    // at a null ifFalse (no final else) or a non-continuation statement (a
    // plain else body, a begin-end block, or a nested new-series if) — that
    // trailing statement becomes the final else.
    std::vector<IfArm>          arms;
    const Statement*            final_else = nullptr;
    const ConditionalStatement* cur        = &c;
    for (;;) {
        arms.push_back({ cur->conditions, &cur->ifTrue });
        if (cur->ifFalse == nullptr) {
            break;
        }
        const auto* nested = cur->ifFalse->as_if<ConditionalStatement>();
        if (nested == nullptr || nested->check != Check::None) {
            final_else = cur->ifFalse;
            break;
        }
        cur = nested;
    }

    // unique reports a no-match (no arm true, no final else); unique0 does not.
    const bool          no_match_report = c.check == Check::Unique && final_else == nullptr;
    const std::string   banner          = banner_at(c.sourceRange.start());
    const ir::SourceLoc rloc            = loc(c);

    std::vector<ir::Index> preds;
    preds.reserve(arms.size());
    for (const IfArm& arm : arms) {
        // Every arm's cond_predicate is evaluated once, up front — including any
        // pattern bindings and `&&&` filters. LRM 12.4.2 permits any-order eager
        // evaluation for unique/unique0 (overlap detection requires continuing
        // past the first true condition), and binding a non-selected arm's
        // pattern variables is harmless: each is a pure sub-value extraction read
        // only inside the arm its own predicate guards. Same discipline as
        // lower_pattern_case_checked.
        preds.push_back(lower_conditions(arm.conds, b, loc(*arm.conds.front().expr)));
    }

    emit_overlap_check(preds, banner, rloc, b);
    dispatch_if_arms(arms, 0, preds, final_else, no_match_report, banner, rloc, b);
}

// First-match dispatch for a unique/unique0 if, reusing the precomputed
// predicate temps: arm k's body runs when preds[k] is the first true one. The
// terminal (no arm true) runs the final else, else emits the no-match report
// when requested (unique, no final else).
void Lowerer::dispatch_if_arms(const std::vector<IfArm>&     arms,
                               size_t                        k,
                               const std::vector<ir::Index>& preds,
                               const Statement*              final_else,
                               bool                          no_match_report,
                               const std::string&            banner,
                               ir::SourceLoc                 rloc,
                               hir::Builder&                 b) {
    if (k == arms.size()) {
        if (final_else != nullptr) {
            lower_stmt(*final_else, b);
        } else if (no_match_report) {
            b.case_violation(banner, 0, rloc);
        }
        return;
    }
    b.open_region();
    lower_stmt(*arms[k].body, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    dispatch_if_arms(arms, k + 1, preds, final_else, no_match_report, banner, rloc, b);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(preds[k], then_region, else_region, loc(*arms[k].body));
}

// Lower an if / else-if chain. When `report_no_match` is set (a default-less
// priority chain), the flag is threaded down the ifFalse spine and the
// terminal else (reached only when no condition was true) emits a no-match
// report at the chain's `rloc`. With the flag clear this is exactly the plain
// nested-cond lowering (the nested ifFalse re-enters lower_conditional, which
// handles its own check), so non-priority ifs are unaffected.
void Lowerer::lower_if_chain(const ConditionalStatement& c,
                             bool                        report_no_match,
                             const std::string&          banner,
                             ir::SourceLoc               rloc,
                             hir::Builder&               b) {
    // `if (expr matches pattern)` (LRM 12.6.2), including `&&&` filters, which
    // slang models as additional conditions AND-ed together. The pattern's
    // bound variables are emitted into this region so the then-body sees them.
    const ir::Index pred = lower_conditions(c.conditions, b, loc(c));

    b.open_region();
    lower_stmt(c.ifTrue, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    if (c.ifFalse != nullptr) {
        const auto* nested = c.ifFalse->as_if<ConditionalStatement>();
        if (report_no_match && nested != nullptr && nested->check == slang::ast::UniquePriorityCheck::None) {
            // Continue the same priority series, carrying the flag to its end.
            lower_if_chain(*nested, report_no_match, banner, rloc, b);
        } else {
            lower_stmt(*c.ifFalse, b);
        }
    } else if (report_no_match) {
        b.case_violation(banner, 0, rloc);
    }
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(pred, then_region, else_region, loc(c));
}

// A local declaration statement: register the variable's storage (a static
// local's persistent Signal, a per-call frame Local, or a module Signal in a
// process) and, if it has an initializer, store it. `force_frame` marks a loop
// control variable, which is per-call regardless of the function's lifetime.
void Lowerer::lower_var_decl(const VariableSymbol& vs, hir::Builder& b, bool force_frame) {
    box_if_captured(vs, force_frame, b);
    declare_storage(vs, force_frame);
    if (is_static_local(vs, force_frame) &&
        (vs.getInitializer() != nullptr || aggregate_has_field_defaults(vs.getType()))) {
        // A static local's initializer (or struct field-level default) is
        // evaluated ONCE before time zero (LRM 13.4.2), not on each call —
        // register it in the run-once PreInit process, exactly like a
        // module-level static variable (its storage is likewise a persistent
        // signal, declare_static_local). A static initializer is a constant
        // expression, so it needs no function frame; clear fn_ctx_ so a stray
        // non-constant reference fails loudly rather than mis-resolving to a
        // frame local.
        if (static_init_done_.contains(&vs)) {
            return; // lowered ahead of the body (declare_interface_statics, declare_method_static)
        }
        const Restore<FnCtx*>     no_frame(fn_ctx_, nullptr);
        const std::optional<Home> home = home_of(vs.getParentScope());
        HomePreInit               init(*this, home);
        lower_var_initializer(vs);
        init.commit();
        return;
    }
    // An AUTOMATIC declaration is initialized on every entry to its block (LRM
    // 6.21), which is exactly where this store lands: lower_var_decl runs at the
    // declaration's own position in the statement list. With no initializer of its
    // own that means the type's default (Table 6-7) -- without it the storage kept
    // the previous entry's value, so a re-entered block behaved as if the variable
    // were static.
    const bool automatic = vs.lifetime == slang::ast::VariableLifetime::Automatic || force_frame;
    if (const Expression* init = vs.getInitializer()) {
        const ir::SourceLoc l = loc(*init);
        if (is_aggregate(vs.getType()) || is_unpacked_container(vs.getType())) {
            emit_agg_store(Dest::New, value_lvalue(vs, b, l), lower_type(vs.getType()), *init, b, l);
        } else {
            const ir::Place dst = value_lvalue(vs, b, l);
            const ir::Index rhs = lower_expr(*init, b);
            b.assign(dst, rhs, l);
        }
        return;
    }
    const ir::SourceLoc l = to_source_loc(vs.location);
    // An event is not a value: its trigger state is separate static per-event
    // state, and its 1-bit placeholder slot is never read, so there is nothing
    // to reset.
    if (automatic) {
        emit_default_init(value_lvalue(vs, b, l), lower_type(vs.getType()), b, l);
    }
    if (aggregate_has_field_defaults(vs.getType())) {
        // The struct type declares field-level defaults (LRM 7.2 / 8.8), which
        // override the type defaults just written.
        emit_field_defaults(value_lvalue(vs, b, l), vs.getType(), b, l);
    }
}

// Write a variable's TYPE default (LRM 6.8, Table 6-7): x for a 4-state integral
// leaf, 0 for a 2-state one, 0.0 for a real, `""` for a string, `null` for a
// handle, an EMPTY container, and per member / element for an aggregate.
//
// Only an automatic declaration with no initializer needs it (LRM 6.21): static
// storage already powers on at the default, once, in the backend's init_state.
void Lowerer::emit_default_init(ir::Place lv, ir::Ref ty, hir::Builder& b, ir::SourceLoc l) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
    switch (t.kind) {
        case ir::Type::Kind::Queue:
        case ir::Type::Kind::DynArray:
        case ir::Type::Kind::Assoc:
            b.container_delete(lv, l);
            return;
        case ir::Type::Kind::Event:
            // LRM Table 6-7: "New event". Every entry to the declaration binds a
            // FRESH synchronization object, so two concurrent activations of the
            // same task do not share one -- which is the whole reason an
            // automatic event cannot take a baked constant handle the way a
            // static one does.
            b.assign(lv, b.event_new(l), l);
            return;
        case ir::Type::Kind::String:
            b.assign(lv, b.constant(string_value_ref(""), l), l);
            return;
        case ir::Type::Kind::UnpackedArray: {
            // Unrolled per element, in declared-address order, like every other
            // fixed-array walk in the frontend.
            const uint32_t n = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
            for (uint32_t k = 0; k < n; ++k) {
                const int32_t coord =
                  t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
                const ir::Index idx = b.constant(
                  module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(static_cast<int64_t>(coord))),
                  l);
                emit_default_init(b.elem_select(lv, idx, ty, l), t.element, b, l);
            }
            return;
        }
        case ir::Type::Kind::Struct:
            if (!t.is_packed) {
                const auto fields = module_.pool.struct_fields(t.fields_id);
                for (uint32_t i = 0; i < fields.size(); ++i) {
                    emit_default_init(b.member_select(lv, i, ty, l), fields[i].type, b, l);
                }
                return;
            }
            break;
        default:
            break;
    }
    // A singular leaf: a packed value (a packed struct / union included), a real,
    // or a handle word (a class handle / chandle powers on null == 0).
    if (module_.pool.is_float(ty)) {
        b.assign(lv, b.constant(module_.pool.put_real(ty, 0.0), l), l);
        return;
    }
    const ir::Layout lay = module_.pool.layout(ty);
    const uint32_t   w   = lay.width == 0 ? 1 : lay.width;
    const ir::Ref    dv  = lay.domain == ir::Domain::Four ? svint_to_ref(slang::SVInt::createFillX(w, false), ty)
                                                          : module_.pool.put_int(ty, 0);
    b.assign(lv, b.constant(dv, l), l);
}

// The initializer a variable's declaration carries (LRM 6.8). The variable a
// variable output port declares (`output logic x = 1`, ANSI or non-ANSI, LRM
// 23.2.2.2) is initialized by that port declaration, and slang keeps the
// initializer on the port rather than on the variable. slang binds it to the
// port's own type, which for a select port (`module m(x[3:2])`, LRM 23.2.2.1) is
// the select's, so that one is bound again to the variable's type, from the
// syntax of the declarator that carries it: the variable's own, or the port
// declaration's when the variable is declared apart (`output x = 1;` and
// `reg [3:0] x;`). The initializer assigns the variable, so it is sized by it.
const Expression* Lowerer::declaration_initializer(const VariableSymbol& vs) {
    if (const Expression* init = vs.getInitializer()) {
        return init;
    }
    const auto it = port_initializers_.find(&vs);
    if (it == port_initializers_.end()) {
        return nullptr;
    }
    const PortSymbol& p = *it->second;
    if (p.getInternalExpr() == nullptr) {
        return p.getInitializer();
    }
    const slang::syntax::ExpressionSyntax* init_syntax = nullptr;
    slang::SourceRange                     assign_range;
    const slang::syntax::SyntaxNode*       syn = vs.getSyntax();
    if (syn != nullptr && syn->kind == slang::syntax::SyntaxKind::Declarator &&
        syn->as<slang::syntax::DeclaratorSyntax>().initializer != nullptr) {
        const slang::syntax::EqualsValueClauseSyntax& eq = *syn->as<slang::syntax::DeclaratorSyntax>().initializer;
        init_syntax                                      = eq.expr;
        assign_range                                     = { eq.equals.location(), eq.equals.location() + 1 };
    } else {
        // slang's own expression carries the syntax it was bound from, under the
        // implicit conversion to the select's type.
        const Expression* e = p.getInitializer();
        while (e != nullptr && e->syntax == nullptr && e->kind == ExpressionKind::Conversion &&
               e->as<ConversionExpression>().isImplicit()) {
            e = &e->as<ConversionExpression>().operand();
        }
        if (e == nullptr || e->syntax == nullptr) {
            internal_error("internal: the initializer of a select port has no syntax to bind again");
        }
        init_syntax  = e->syntax;
        assign_range = e->sourceRange;
    }
    const slang::ast::ASTContext ctx(*p.getParentScope(),
                                     slang::ast::LookupLocation::after(vs),
                                     slang::ast::ASTFlags::NonProcedural | slang::ast::ASTFlags::StaticInitializer);
    return &Expression::bindRValue(vs.getType(), *init_syntax, assign_range, ctx);
}

// Apply a module-level (static) variable's declaration initializer (LRM 6.8)
// as a store in the run-once pre-init process. The store services no wait queue
// (the backend suppresses servicing for a PreInit process), so initialization
// generates no events and every Initial / Always process starts from the
// settled value, before any of them run. A variable with no initializer of
// its own, and whose struct type has no field-level defaults either, keeps
// its power-on default (X / 0), set by the backend's init_state.
void Lowerer::lower_var_initializer(const VariableSymbol& vs) {
    const Expression* init = declaration_initializer(vs);
    if (init == nullptr) {
        if (aggregate_has_field_defaults(vs.getType())) {
            if (!preinit_) {
                preinit_.emplace(module_, this);
            }
            hir::Builder&       b = *preinit_;
            const ir::SourceLoc l = to_source_loc(vs.location);
            emit_field_defaults(value_lvalue(vs, b, l), vs.getType(), b, l);
        }
        return;
    }
    if (!preinit_) {
        preinit_.emplace(module_, this);
    }
    hir::Builder&       b = *preinit_;
    const ir::SourceLoc l = loc(*init);
    if (is_aggregate(vs.getType()) || is_unpacked_container(vs.getType())) {
        emit_agg_store(Dest::New, value_lvalue(vs, b, l), lower_type(vs.getType()), *init, b, l);
    } else {
        const ir::Place dst = value_lvalue(vs, b, l);
        const ir::Index rhs = lower_expr(*init, b);
        b.assign(dst, rhs, l);
    }
}

// Close the open declaration initializers into a run-once PreInit process of
// `scope` (Process::no_scope for the package / `$unit` Lowerer, whose process
// belongs to no instance); a no-op when none is open.
void Lowerer::finalize_preinit(uint32_t scope) {
    if (!preinit_) {
        return;
    }
    // The body is `scope`'s, whatever was open while it was filled: storage that finish()
    // adds goes there.
    ir::InstanceScope* node = nullptr;
    if (scope != ir::Process::no_scope && (scope_stack_.empty() || scope_stack_.back()->id != scope)) {
        node = find_node(scope);
    }
    if (node != nullptr) {
        scope_stack_.push_back(node);
    }
    ir::Ir body = preinit_->finish();
    if (node != nullptr) {
        scope_stack_.pop_back();
    }
    add_process(ir::Process{ .activation  = ir::Activation::PreInit,
                             .caller_kind = ir::CallerKind::StaticInit,
                             .ir          = std::move(body),
                             .scope       = scope });
    preinit_.reset();
}

Lowerer::HomePreInit::HomePreInit(Lowerer& l, const std::optional<Home>& home)
  : l_(l) {
    if (!home || home->node->id == l.cur_scope_id()) {
        return;
    }
    home_   = home->node->id;
    active_ = true;
    if (l.preinit_) {
        saved_.emplace(std::move(*l.preinit_));
        l.preinit_.reset();
    }
}

// The home's segment becomes its process, and the caller's segment is back before
// anything else runs.
void Lowerer::HomePreInit::commit() {
    if (active_) {
        l_.finalize_preinit(home_);
    }
}

Lowerer::HomePreInit::~HomePreInit() {
    if (!active_) {
        return;
    }
    l_.preinit_.reset();
    if (saved_) {
        l_.preinit_.emplace(std::move(*saved_));
    }
}

// for-loop. The initialization runs once in the enclosing region; the
// condition, body, and step become the loop's three regions. An omitted
// condition is a constant true (12.7.1); an X/Z condition exits (handled in
// the backend via the definite-1 rule).
void Lowerer::lower_for(const ForLoopStatement& f, hir::Builder& b) {
    // A `break` anywhere below binds to this loop (LRM 12.8), not to an
    // enclosing randsequence (18.17.6). Same note at every other loop.
    const Restore<LoopState> loop(loop_, loop_.enter());
    // Init: declared loop vars and assignment initializers are mutually
    // exclusive. Either is lowered in source order so a later init may read
    // an earlier one (12.7.1).
    for (const VariableSymbol* vs : f.loopVars) {
        lower_var_decl(*vs, b, true);
    }
    for (const Expression* init : f.initializers) {
        lower_for_step(*init, b);
    }

    b.open_region();
    const ir::Index      pred = f.stopExpr != nullptr ? lower_loop_cond(*f.stopExpr, b) : true_const(b, loc(f));
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    lower_stmt(f.body, b);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    for (const Expression* s : f.steps) {
        lower_for_step(*s, b);
    }
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, pred, body, step, /*bottom_test*/ false, loc(f));
}

// while-loop: a for-loop with no init and no step.
void Lowerer::lower_while(const WhileLoopStatement& w, hir::Builder& b) {
    const Restore<LoopState> loop(loop_, loop_.enter());
    b.open_region();
    const ir::Index      pred = lower_loop_cond(w.cond, b);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    lower_stmt(w.body, b);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::ExtraSlice step = b.close_region(); // empty

    b.loop(cond, pred, body, step, /*bottom_test*/ false, loc(w));
}

// do-while (12.7.1): like while, but the body runs once before the first
// predicate test. The bottom_test flag makes the backend branch entry ->
// body; `continue` still lands on the step block, which re-evaluates the
// condition (empty step -> header).
void Lowerer::lower_do_while(const DoWhileLoopStatement& d, hir::Builder& b) {
    const Restore<LoopState> loop(loop_, loop_.enter());
    b.open_region();
    const ir::Index      pred = lower_loop_cond(d.cond, b);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    lower_stmt(d.body, b);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::ExtraSlice step = b.close_region(); // empty

    b.loop(cond, pred, body, step, /*bottom_test*/ true, loc(d));
}

// A forever loop around `body`: a constant-true Loop. Lowers both an
// explicit `forever` statement's body and the implicit forever wrapping a
// sensitivity-less `always` body (LRM 9.2.2), which has no separate AST
// node. The body's own timing control (`#`/`@`) suspends each iteration;
// without one this is the legal zero-delay infinite loop noted in
// lower_procedural_block.
void Lowerer::lower_forever(const Statement& body, hir::Builder& b) {
    const Restore<LoopState> loop(loop_, loop_.enter());
    b.open_region();
    const ir::Index      pred = true_const(b, loc(body));
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    lower_stmt(body, b);
    const ir::ExtraSlice body_region = b.close_region();

    b.open_region();
    const ir::ExtraSlice step = b.close_region(); // empty

    b.loop(cond, pred, body_region, step, /*bottom_test*/ false, loc(body));
}

// repeat-loop (12.7.2): runs the body N times, where N is the count
// expression evaluated EXACTLY ONCE on entry. Lowers to the generic Loop with
// a hidden counter and a hidden bound: `for (counter = 0; counter < bound;
// counter++) body`. The count's own type (width + signedness) carries through
// so a negative signed count yields zero iterations (0 < negative is false),
// and an X/Z count yields zero iterations (the Lt predicate is non-definite-1,
// which the backend's definite-1 loop rule treats as exit).
//
// A real count is counted in a signed 64-bit type instead, rounded into it
// half away from zero (LRM 6.12.1's real -> integral conversion, which coerce
// ends in an FtoI): signed keeps 12.7.2's negative-is-zero rule (`repeat
// (-0.6)` rounds to -1 and runs the body zero times), and 64 bits is where
// FtoI saturates, so a huge real cannot wrap into a small positive count.
void Lowerer::lower_repeat(const RepeatLoopStatement& r, hir::Builder& b) {
    const Restore<LoopState> loop(loop_, loop_.enter());
    const ir::SourceLoc l = loc(r);
    const ir::Ref           ty = r.count.type->isFloating() ? make_int_type(64, false) : lower_type(*r.count.type);

    // Hidden bound holds the once-evaluated count; hidden counter starts at 0.
    // Both live in the enclosing region, like a for-loop's init, and both are
    // per-activation cells (a frame Local inside a subroutine) so a recursive
    // or concurrently-invoked task keeps its own count.
    const TempCell  bound     = make_temp_cell(ty, "repeat_bound");
    const TempCell  counter   = make_temp_cell(ty, "repeat_count");
    const ir::Place bound_lv  = bound.lv(b, l);
    const ir::Index bound_val = coerce(lower_expr(r.count, b), *r.count.type, ty, b, l);
    b.assign(bound_lv, bound_val, l);
    const ir::Place counter_lv = counter.lv(b, l);
    const ir::Index zero       = b.constant(module_.pool.put_int(ty, 0), l);
    b.assign(counter_lv, zero, l);

    b.open_region();
    const ir::Index      cur  = b.load(counter.lv(b, l), l);
    const ir::Index      lim  = b.load(bound.lv(b, l), l);
    const ir::Index      pred = b.binary(
      r.count.type->isFloating() || r.count.type->isSigned() ? hir::Inst::Tag::SLt : hir::Inst::Tag::ULt, cur, lim, l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    lower_stmt(r.body, b);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Index step_cur = b.load(counter.lv(b, l), l);
    const ir::Index one      = b.constant(module_.pool.put_int(ty, 1), l);
    const ir::Index next     = b.binary(hir::Inst::Tag::Add, step_cur, one, l);
    b.assign(counter.lv(b, l), next, l);
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
}

namespace {

// Finds a `break` that binds to the loop around the statement visited (LRM 12.8).
struct LoopBreakScan : slang::ast::ASTVisitor<LoopBreakScan, slang::ast::VisitFlags::AllGood> {
    bool found = false;

    template<std::derived_from<Statement> T>
    void handle(const T& s) {
        switch (s.kind) {
            case StatementKind::Break:
                found = true;
                break;
            case StatementKind::ForLoop:
            case StatementKind::RepeatLoop:
            case StatementKind::ForeachLoop:
            case StatementKind::WhileLoop:
            case StatementKind::DoWhileLoop:
            case StatementKind::ForeverLoop:
            case StatementKind::RandSequence:
                break;
            default:
                visitDefault(s);
        }
    }
};

bool holds_loop_break(const Statement& body) {
    LoopBreakScan scan;
    body.visit(scan);
    return scan.found;
}

} // namespace

// foreach-loop (12.7.3): nested loops over an array's declared dimensions.
// `loopDims` has one entry per bracketed slot the user wrote, in array-
// dimension order (leftmost = outermost, matching "outer loops correspond
// to lower cardinality indices"); a skipped slot (empty loop var) means
// "no iteration over that dimension" per the LRM -- not a loop that runs
// once, no loop at all, so it just advances to the next slot in the same
// region. Dimension bounds come straight from slang (`LoopDim::range`),
// valid for both packed and unpacked fixed-range dimensions alike, so no
// separate walk of Clotho's own (unpacked-only) array Type is needed --
// whatever indexing the body performs on the result is ordinary,
// pre-existing ElemSelect/BitSelect lowering, untouched by this loop nest.
void Lowerer::lower_foreach(const ForeachLoopStatement& f, hir::Builder& b) {
    lower_foreach({ .array     = f.arrayRef,
                    .dims      = f.loopDims,
                    .range     = f.sourceRange,
                    .loc       = loc(f),
                    .may_break = holds_loop_break(f.body),
                    .body      = [&](hir::Builder& out) { lower_stmt(f.body, out); } },
                  b);
}

void Lowerer::lower_foreach(const Foreach& f, hir::Builder& b) {
    // NOTE: With every loop variable omitted, 12.7.3's skipped-dimension rule
    // would run the body once, even over an empty array. The LRM never states the
    // case; iverilog and Verilator both run it zero times, and so does Clotho
    // (docs/LRM_NOTES.md note 47).
    if (std::ranges::none_of(f.dims, [](const ForeachLoopStatement::LoopDim& d) { return d.loopVar != nullptr; })) {
        report(Severity::Warning,
               W(1),
               "foreach with no loop variables iterates no dimension; the LRM does not define it (12.7.3), "
               "and its body never runs",
               to_source_span(f.range));
        return;
    }
    // A `break` leaves the whole statement, and the loop instructions leave one
    // dimension, so the outer dimensions test a flag the `break` sets (12.8).
    std::optional<TempCell> exit_flag;
    const auto              iterated =
      std::ranges::count_if(f.dims, [](const ForeachLoopStatement::LoopDim& d) { return d.loopVar != nullptr; });
    if (iterated > 1 && f.may_break) {
        const ir::SourceLoc l    = f.loc;
        const ir::Ref       bit1 = make_int_type(1, false);
        exit_flag                = make_temp_cell(bit1, "foreach_break");
        b.assign(exit_flag->lv(b, l), b.constant(module_.pool.put_int(bit1, 0), l), l);
    }
    const Restore<LoopState> loop(loop_, { loop_.depth + 1, exit_flag });
    // The loop variables are one set for this execution of the statement, whichever
    // dimension's loop declares each one's storage.
    for (const ForeachLoopStatement::LoopDim& d : f.dims) {
        if (d.loopVar != nullptr) {
            box_if_captured(*d.loopVar, /*force_frame=*/true, b);
        }
    }
    lower_foreach_dim(f, 0, b);
}

// The body of dimension `dim`'s loop: the loops of the later dimensions, or the
// statement. A `break` in the statement left only the innermost of those loops.
void Lowerer::lower_foreach_body(const Foreach& f, size_t dim, hir::Builder& b, ir::SourceLoc l) {
    lower_foreach_dim(f, dim + 1, b);
    if (!loop_.exit_flag.has_value() ||
        std::ranges::none_of(f.dims.subspan(dim + 1),
                             [](const ForeachLoopStatement::LoopDim& d) { return d.loopVar != nullptr; })) {
        return;
    }
    const ir::Index broke = b.load(loop_.exit_flag->lv(b, l), l);
    b.open_region();
    b.break_(l);
    const ir::ExtraSlice leave = b.close_region();
    b.open_region();
    const ir::ExtraSlice stay = b.close_region();
    b.cond(broke, leave, stay, l);
}

// The container dimension `dim` iterates: the array the `foreach` names, with one
// dimension peeled per preceding slot. Peeled through the interned IR type, whose
// kinds are exact — slang answers isDynamicallySizedArray() for an associative
// array too, so peeling by slang predicate measured a map as a dynamic array. A
// skipped slot (`a[,j]`) peels as well: it names a dimension without iterating it.
ir::Ref Lowerer::foreach_dim_ref(const Foreach& f, size_t dim) {
    ir::Ref t = lower_type(*f.array.type);
    for (size_t k = 0; k < dim; ++k) {
        const ir::Type& ty = std::get<ir::Type>(module_.pool.get(t));
        if (ty.element == ir::Ref::Invalid) {
            return t;
        }
        t = ty.element;
    }
    return t;
}

// An lvalue for dimension `dim`'s container: the array the `foreach` names, with
// one element select per already-iterated dimension, each keyed by that
// dimension's live loop variable. `a[k, i]` over an assoc of queues therefore
// measures and indexes `a[k]`, not `a`.
//
// Re-emitted on demand rather than cached, because a loop's cond / body / step are
// three separate instruction regions and each needs its own leaf — the same reason
// TempCell::lv re-emits. Read-only: measuring a container never creates an entry
// (LRM 7.8.6), and the body's own accesses carry their own direction.
ir::Place Lowerer::foreach_base_lv(const Foreach& f, size_t dim, hir::Builder& b, ir::SourceLoc l) {
    ir::Place base = lower_lvalue(f.array, b, Access::Read);
    for (size_t k = 0; k < dim; ++k) {
        const ir::Ref   cref = foreach_dim_ref(f, k);
        // Read now: lowering the loop variable below can grow the pool.
        const bool      is_assoc = std::get<ir::Type>(module_.pool.get(cref)).kind == ir::Type::Kind::Assoc;
        const ForeachLoopStatement::LoopDim& d = f.dims[k];
        if (d.loopVar == nullptr) {
            // `foreach (a[, i])` where dimension k is runtime-sized: there is no
            // loop variable, so no entry to descend into and no per-entry bound to
            // read. A fixed dimension needs no descent (its range is declared),
            // which is why only the nested runtime case reaches this.
            // TODO: iterate every entry of a skipped runtime dimension implicitly.
            unsupported(E(239),
                        "foreach over a runtime-sized dimension whose outer dimension is "
                        "skipped is not supported");
        }
        const ir::Place iter = value_lvalue(*d.loopVar, b, l);
        base = is_assoc ? b.assoc_select(base, read(iter, lower_type(d.loopVar->getType()), b, l), cref, l)
                        : b.elem_select(base, b.load(iter, l), cref, l);
    }
    return base;
}

void Lowerer::lower_foreach_dim(const Foreach& f, size_t dim, hir::Builder& b) {
    if (dim == f.dims.size()) {
        f.body(b);
        return;
    }
    const ForeachLoopStatement::LoopDim& d = f.dims[dim];
    if (d.loopVar == nullptr) {
        lower_foreach_dim(f, dim + 1, b);
        return;
    }

    const ir::SourceLoc l = f.loc;
    declare_storage(*d.loopVar, /*force_frame*/ true);
    const ir::Ref   ty      = lower_type(d.loopVar->getType());
    const ir::Place iter_lv = value_lvalue(*d.loopVar, b, l);

    if (!d.range.has_value()) {
        // A runtime-sized dimension: snapshot the length once and iterate
        // 0..len-1 (0-based, matching StrGetc and element addressing), or walk the
        // keys for an assoc.
        //
        // The container measured is THIS dimension's, not `f.array`: for a
        // nested runtime dimension (`foreach (a[k, i])` over an assoc of queues)
        // the bound is the length of the entry the outer dimension is currently
        // sitting on. Measuring `f.array` for every dimension re-walked the
        // OUTER container with the inner loop variable, which for an assoc of
        // queues bound the inner index to a key.
        const ir::Ref cref = foreach_dim_ref(f, dim);
        if (ir::types::is_string(module_.pool, cref)) {
            const ir::Index len = b.unary(hir::Inst::Tag::StrLen, b.load(foreach_base_lv(f, dim, b, l), l), l);
            lower_foreach_runtime_dim(f, dim, ty, iter_lv, len, b, l);
            return;
        }
        if (ir::types::is_assoc(module_.pool, cref)) {
            lower_foreach_assoc_dim(f, dim, ty, iter_lv, b, l);
            return;
        }
        if (ir::types::is_queue(module_.pool, cref) || ir::types::is_dynarr(module_.pool, cref)) {
            const ir::Index len = dim == 0 && f.length ? *f.length : b.container_size(foreach_base_lv(f, dim, b, l), l);
            lower_foreach_runtime_dim(f, dim, ty, iter_lv, len, b, l);
            return;
        }
        internal_error("internal: a foreach dimension without a range that is neither a string, queue, "
                       "dynamic array nor associative array");
    }

    // Fixed-range dimension (packed or unpacked): iterate the declared
    // range directly, ascending or descending as declared (LRM's own
    // example iterates a `[5:1]` dimension 5 down to 1). The range is an
    // elaboration-time constant, so unlike a runtime count there is
    // nothing to snapshot.
    const slang::ConstantRange r         = *d.range;
    const bool                 ascending = r.left <= r.right;
    b.assign(iter_lv, b.constant(module_.pool.put_int(ty, static_cast<uint64_t>(static_cast<uint32_t>(r.left))), l), l);

    // The step goes one past the last index, which wraps where no `int` lies
    // there, so the loop ends on reaching that value instead of on passing the
    // bound. The loop variable is read-only (12.7.3), so it cannot skip it.
    const auto end = static_cast<uint32_t>(r.right) + (ascending ? 1u : ~0u);

    b.open_region();
    const ir::Index      cur  = b.load(iter_lv, l);
    const ir::Index      lim  = b.constant(module_.pool.put_int(ty, static_cast<uint64_t>(end)), l);
    const ir::Index      pred = b.binary(hir::Inst::Tag::Ne, cur, lim, l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    lower_foreach_body(f, dim, b, l);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Index step_cur = b.load(iter_lv, l);
    const ir::Index one      = b.constant(module_.pool.put_int(ty, 1), l);
    const ir::Index next     = b.binary(ascending ? hir::Inst::Tag::Add : hir::Inst::Tag::Sub, step_cur, one, l);
    b.assign(iter_lv, next, l);
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
}

// A runtime-sized foreach dimension (LRM 12.7.3: a `string` "is treated as a
// dynamic array of bytes indexed from 0 to N-1"; a dynamic array likewise).
// The bound `len` is snapshotted once on entry like a repeat-loop's count --
// resizing the container mid-loop is undefined behavior per the LRM (same
// clause), so one read is enough. 0-based, matching StrGetc / element
// addressing.
void Lowerer::lower_foreach_runtime_dim(const Foreach& f,
                                        size_t         dim,
                                        ir::Ref        ty,
                                        ir::Place      iter_lv,
                                        ir::Index      len,
                                        hir::Builder&  b,
                                        ir::SourceLoc  l) {
    const ForeachLoopStatement::LoopDim& d         = f.dims[dim];
    const TempCell  bound     = make_temp_cell(ty, "foreach_bound");
    const ir::Place                      bound_lv  = bound.lv(b, l);
    const ir::Index                      bound_val = b.convert(len, ty, d.loopVar->getType().isSigned(), l);
    b.assign(bound_lv, bound_val, l);
    b.assign(iter_lv, b.constant(module_.pool.put_int(ty, 0), l), l);

    b.open_region();
    const ir::Index      cur         = b.load(iter_lv, l);
    const ir::Index      lim         = b.load(bound.lv(b, l), l);
    const bool           loop_signed = d.loopVar->getType().isSigned();
    const ir::Index      pred        = b.binary(loop_signed ? hir::Inst::Tag::SLt : hir::Inst::Tag::ULt, cur, lim, l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    lower_foreach_body(f, dim, b, l);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Index step_cur = b.load(iter_lv, l);
    const ir::Index one      = b.constant(module_.pool.put_int(ty, 1), l);
    b.assign(iter_lv, b.binary(hir::Inst::Tag::Add, step_cur, one, l), l);
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
}

// foreach over an associative-array dimension (LRM 7.9.3/12.7.3): iterate the
// keys in ascending order, assigning each to the loop variable `iter_lv` at the
// top of the body. A cell of the loop's own walks the array: `first` seeds the
// min key and `next` advances to the successor. Each returns 1 while a key
// remains, 0 at the end.
void Lowerer::lower_foreach_assoc_dim(const Foreach& f,
                                      size_t         dim,
                                      ir::Ref        ty,
                                      ir::Place      iter_lv,
                                      hir::Builder&  b,
                                      ir::SourceLoc  l) {
    const ir::Ref  bit1        = make_int_type(1, false);
    const ir::Ref  aty         = foreach_dim_ref(f, dim);
    const TempCell ok          = make_temp_cell(bit1, "foreach_ok");
    const TempCell key         = make_temp_cell(ty, "foreach_key");
    using Step                 = hir::Builder::AssocStep;
    const ir::Place first_lv   = ok.lv(b, l);
    const ir::Place first_base = foreach_base_lv(f, dim, b, l);
    const ir::Index first_hit  = b.assoc_traverse(first_base, key.lv(b, l), Step::First, aty, l);
    const ir::Index first_ok   = b.convert(first_hit, bit1, false, l);
    b.assign(first_lv, first_ok, l);

    b.open_region();
    const ir::Index      pred = b.load(ok.lv(b, l), l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    emit_agg_copy(iter_lv, key.lv(b, l), ty, b, l);
    lower_foreach_body(f, dim, b, l);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Place next_lv   = ok.lv(b, l);
    const ir::Place next_base = foreach_base_lv(f, dim, b, l);
    const ir::Index next_hit  = b.assoc_traverse(next_base, key.lv(b, l), Step::Next, aty, l);
    const ir::Index next_ok   = b.convert(next_hit, bit1, false, l);
    b.assign(next_lv, next_ok, l);
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
}

// A for_initialization assignment or a for_step (12.7.1, A.6.8): an assignment
// (simple or compound), a pre/post increment/decrement, or a subroutine call.
void Lowerer::lower_for_step(const Expression& e, hir::Builder& b) {
    if (e.kind == ExpressionKind::Assignment) {
        lower_assign(e.as<AssignmentExpression>(), b);
        return;
    }
    if (e.kind == ExpressionKind::UnaryOp) {
        // A step discards the result; ++/-- lower via lower_unary (which
        // rejects any other unary operator, none of which are legal steps).
        lower_unary(e.as<UnaryExpression>(), b);
        return;
    }
    if (e.kind == ExpressionKind::Call) {
        // `function_subroutine_call` in the step list (12.7.1): called as an
        // expression statement is, its value, if any, discarded. A task here may
        // suspend, which the step region carries like any other.
        lower_call(e.as<CallExpression>(), b);
        return;
    }
    // slang binds a step only as one of the three forms above.
    internal_error("internal: unhandled for-step expression");
}

// `(* full_case *)` / `(* parallel_case *)`: a designer claim about the case
// that Clotho can test, because it has the item values and the LRM's matching
// rules in hand.
//
// These pragmas exist only to tell a synthesiser something the simulator
// cannot see, which is exactly why they cause RTL-vs-netlist mismatch, and
// Cummings' sharpest observation about them is that the divergence tracks the
// optimisation benefit: "The full_case and parallel_case directives are
// always most dangerous when they work!" So a lie here is a real defect, not
// a style opinion, and it is silent in simulation, this simulator included.
//
// Deliberately checked against a 2-state fullness rule rather than the
// simulation one: a full_case claim speaks about the hardware, where x and z are
// not values, so only 2-state values count toward covering the selector and an
// item's x/z bits count for nothing. So an item carrying x/z
// contributes NOTHING to coverage under `case`, which is what makes an
// all-x default no help to fullness.
//
// Only ever reports what it can prove. A non-constant item, an
// undecidably-wide selector or `case ... inside` all yield silence, never a
// guess -- the whole value of this check is that a finding is trustworthy.
// The case pragmas as bits, for the IR: bit 0 full_case, bit 1 parallel_case.
// An attribute with no value means 1 (LRM 5.12), and `= 0` withdraws the claim.
uint32_t Lowerer::case_pragma_bits(const CaseStatement& c) const {
    if (scope_ == nullptr) {
        return 0;
    }
    // `unique` / `priority` / `unique0` are the same two claims spelled as
    // keywords, and yosys's parser and sv2v map them this way.
    using Check   = slang::ast::UniquePriorityCheck;
    uint32_t bits = 0;
    if (c.check == Check::Priority || c.check == Check::Unique) {
        bits |= 1u; // full_case
    }
    if (c.check == Check::Unique0 || c.check == Check::Unique) {
        bits |= 2u; // parallel_case
    }
    for (const slang::ast::AttributeSymbol* a : scope_->getCompilation().getAttributes(c)) {
        if (!a->getValue().isTrue()) {
            continue;
        }
        if (a->name == "full_case") {
            bits |= 1u;
        } else if (a->name == "parallel_case") {
            bits |= 2u;
        }
    }

    return bits;
}

void Lowerer::check_case_pragmas(const CaseStatement& c) {
    if (scope_ == nullptr) {
        return;
    }
    // Attribute lookup first: almost no case carries these, and bailing here
    // keeps the coverage expansion off the common path entirely.
    bool want_full     = false;
    bool want_parallel = false;
    for (const slang::ast::AttributeSymbol* a : scope_->getCompilation().getAttributes(c)) {
        // An attribute with no value means 1 (LRM 5.12), so `(* full_case *)`
        // and `(* full_case = 1 *)` are the same claim -- and `= 0` withdraws
        // it, which must not be reported against.
        if (!a->getValue().isTrue()) {
            continue;
        }
        if (a->name == "full_case") {
            want_full = true;
        } else if (a->name == "parallel_case") {
            want_parallel = true;
        }
    }
    if (!want_full && !want_parallel) {
        return;
    }
    // `inside` matching admits ranges and set membership, whose coverage is a
    // different computation; not attempted rather than approximated.
    if (c.condition == CaseStatementCondition::Inside) {
        return;
    }
    if (!c.expr.type->isIntegral()) {
        return;
    }
    uint32_t width = c.expr.type->getBitWidth();
    for (const CaseStatement::ItemGroup& item : c.items) {
        for (const Expression* e : item.expressions) {
            if (!e->type->isIntegral()) {
                return;
            }
            width = std::max(width, e->type->getBitWidth());
        }
    }
    // The value space is enumerated directly, so cap it. 16 bits is 65536
    // patterns, which covers the selectors these pragmas actually appear on
    // (state registers, one-hot vectors, opcode fields); a wider one is
    // reported on by nothing rather than approximated.
    constexpr uint32_t max_width = 16;
    if (width == 0 || width > max_width) {
        return;
    }
    const size_t space = size_t{ 1 } << width;

    // Per value: how many items match it. Saturated at 2 -- the only
    // questions are "none" (not full) and "more than one" (not parallel).
    std::vector<uint8_t>    hits(space, 0);
    const slang::ast::ASTContext actx(*scope_, slang::ast::LookupLocation::max);

    for (const CaseStatement::ItemGroup& item : c.items) {
        for (const Expression* e : item.expressions) {
            const slang::ConstantValue cv = fold_const(*e, Fold::Runtime, actx);
            if (cv.bad() || !cv.isInteger()) {
                return; // Not decidable; say nothing.
            }
            const slang::SVInt v = cv.integer().resize(width);
            // Which bit positions this label leaves free. casez treats z (and
            // `?`) as don't-care, casex treats x as well; plain case treats
            // neither -- and an x/z bit there makes the label unmatchable by
            // the 2-state rule, so it covers nothing.
            std::vector<uint32_t> wild;
            bool                  dead = false;
            for (uint32_t bit = 0; bit < width; ++bit) {
                const slang::logic_t l = v[static_cast<int32_t>(bit)];
                if (!l.isUnknown()) {
                    continue;
                }
                const bool is_z = l.value == slang::logic_t::z.value;
                switch (c.condition) {
                    case CaseStatementCondition::WildcardXOrZ:
                        wild.push_back(bit);
                        break;
                    case CaseStatementCondition::WildcardJustZ:
                        if (is_z) {
                            wild.push_back(bit);
                        } else {
                            dead = true;
                        }
                        break;
                    default:
                        dead = true;
                        break;
                }
            }
            if (dead) {
                continue;
            }
            // Base pattern with every wildcard bit cleared, then every
            // assignment of the wildcards enumerated over it.
            size_t base = 0;
            for (uint32_t bit = 0; bit < width; ++bit) {
                const slang::logic_t l = v[static_cast<int32_t>(bit)];
                if (!l.isUnknown() && l.value != 0) {
                    base |= size_t{ 1 } << bit;
                }
            }
            const size_t combos = size_t{ 1 } << wild.size();
            for (size_t k = 0; k < combos; ++k) {
                size_t value = base;
                for (size_t w = 0; w < wild.size(); ++w) {
                    if ((k >> w) & 1U) {
                        value |= size_t{ 1 } << wild[w];
                    }
                }
                if (hits[value] < 2) {
                    ++hits[value];
                }
            }
        }
    }

    size_t uncovered  = 0;
    size_t overlapped = 0;
    for (const uint8_t h : hits) {
        uncovered += h == 0 ? 1 : 0;
        overlapped += h > 1 ? 1 : 0;
    }

    // A default arm makes the case full by construction, so `full_case` is
    // merely redundant there rather than untrue -- nothing to report.
    if (want_full && c.defaultCase == nullptr && uncovered != 0) {
        report(Severity::Warning,
               W(8),
               "(* full_case *) on a case that is not full: " + std::to_string(uncovered) + " of " +
                 std::to_string(space) +
                 " selector values match no item, so synthesis may implement them as don't-care while "
                 "simulation holds the previous value",
               to_source_span(c.sourceRange));
    }
    if (want_parallel && overlapped != 0) {
        report(Severity::Warning,
               W(9),
               "(* parallel_case *) on a case with overlapping items: " + std::to_string(overlapped) +
                 " selector values match more than one item, so synthesis may drop the priority "
                 "simulation gives them",
               to_source_span(c.sourceRange));
    }
}

// The width/state/signedness all case_expressions are compared at: the
// longest of the selector and every item label, four-state if any operand is,
// signed only if all are (IEEE 1800-2023 12.5).
Lowerer::CaseCompareType Lowerer::common_case_type(const CaseStatement& c) {
    // A real operand never reaches here: lower_case routes the whole
    // statement to lower_case_real, which compares without a common width.
    uint32_t width = c.expr.type->getBitWidth();
    bool     four  = c.expr.type->isFourState();
    bool     signd = c.expr.type->isSigned();
    for (const CaseStatement::ItemGroup& item : c.items) {
        for (const Expression* e : item.expressions) {
            width = std::max(width, e->type->getBitWidth());
            four  = four || e->type->isFourState();
            signd = signd && e->type->isSigned();
        }
    }

    return { make_int_type(width, four), width, four, signd };
}

// Whether a range bound is (possibly conversion-wrapped) the `$` literal.
// slang's binder wraps an UnboundedLiteral operand in an implicit Conversion
// to the range's common type, so the literal survives only as the
// innermost operand -- peel every Conversion layer to find it.
bool Lowerer::is_unbounded_bound(const Expression& e) {
    const Expression* cur = &e;
    while (cur->kind == ExpressionKind::Conversion) {
        cur = &cur->as<ConversionExpression>().operand();
    }
    return cur->kind == ExpressionKind::UnboundedLiteral;
}

// Common compare type for `case ... inside` (12.5.4). As common_case_type,
// but a range_list member may be a [lo:hi] ValueRangeExpression (itself
// typed void) instead of a plain expression, so its bound types fold in
// place of the range's own type. A `$` bound has no type of its own (it stands
// for the lowest or highest value of the common type, LRM 11.4.13), and a
// tolerance range `[a +/- b]` contributes only `a`: slang binds the tolerance
// self-determined and takes the common type from the bounds alone
// (bindMembershipExpressions).
Lowerer::CaseCompareType Lowerer::common_inside_type(const CaseStatement& c) {
    uint32_t width = c.expr.type->getBitWidth();
    bool     four  = c.expr.type->isFourState();
    bool     signd = c.expr.type->isSigned();
    auto     fold  = [&](const Expression& e) {
        // Real operands are routed away in lower_case (lower_case_real).
        width = std::max(width, e.type->getBitWidth());
        four  = four || e.type->isFourState();
        signd = signd && e.type->isSigned();
    };
    for (const CaseStatement::ItemGroup& item : c.items) {
        for (const Expression* e : item.expressions) {
            if (e->kind != ExpressionKind::ValueRange) {
                fold(*e);
                continue;
            }
            const auto& vr = e->as<ValueRangeExpression>();
            if (!is_unbounded_bound(vr.left())) {
                fold(vr.left());
            }
            if (vr.rangeKind == ValueRangeKind::Simple && !is_unbounded_bound(vr.right())) {
                fold(vr.right());
            }
        }
    }
    return { make_int_type(width, four), width, four, signd };
}

// Predicate for one case-inside range_list member (LRM 11.4.13 / 12.5.4).
// A plain expression uses wildcard equality (`==?`): the case_expression is
// the inside operator's definite left operand, so only the label's own x/z
// bits are wildcards (WildEq already matches this exactly). A [lo:hi] range
// tests inclusive membership with Ge/Le, ANDed -- an x/z bound or selector
// makes the comparison ambiguous, which Land propagates as x rather than a
// match, and b.cond already branches to else on anything but a definite 1.
ir::Index Lowerer::lower_inside_label_pred(const Expression& label,
                                           ir::Index         sel,
                                           ir::Ref           ty,
                                           bool              is_signed,
                                           hir::Builder&     b) {
    if (label.kind == ExpressionKind::ValueRange) {
        const auto&        vr     = label.as<ValueRangeExpression>();
        const InsideBounds bounds = inside_range_bounds(vr, vr.left(), ty, is_signed, b);
        const ir::Index    ge =
          b.binary(is_signed ? hir::Inst::Tag::SGe : hir::Inst::Tag::UGe, sel, bounds.lo, loc(label));
        const ir::Index le =
          b.binary(is_signed ? hir::Inst::Tag::SLe : hir::Inst::Tag::ULe, sel, bounds.hi, loc(label));
        return b.binary(hir::Inst::Tag::Land, ge, le, loc(label));
    }
    const ir::Index val = b.convert(lower_expr(label, b), ty, is_signed, loc(label));
    return b.binary(hir::Inst::Tag::WildEq, sel, val, loc(label));
}

// Whether any of an item's labels matches. The linear search ends at the first
// match (LRM 12.5), inside a label list too, so with `stop_at_match` a label
// whose evaluation can be observed is evaluated only if none before it matched.
// unique and unique0 "shall continue the evaluations" (12.5.3). For `inside`,
// 12.5.4 evaluates the range_list members "in the order specified by a normal
// case, unique-case, or priority-case statement", read here as the same rule.
ir::Index Lowerer::match_any(std::span<const Expression* const>                labels,
                             slang::function_ref<ir::Index(const Expression&)> label_pred,
                             bool                                              stop_at_match,
                             hir::Builder&                                     b) {
    ir::Index pred = label_pred(*labels[0]);
    for (const Expression* e : labels.subspan(1)) {
        const ir::SourceLoc l = loc(*e);
        if (!stop_at_match || is_speculation_safe(*e)) {
            pred = b.binary(hir::Inst::Tag::Lor, pred, label_pred(*e), l);
            continue;
        }
        // Only a definite 1 is a match, and select_lazy branches on a 2-state value.
        const auto pred_ty = b.type_of(pred);
        if (pred_ty.four_state) {
            const ir::Index one = b.constant(module_.pool.put_int(make_int_type(1, true), 1), l);
            pred                = b.binary(hir::Inst::Tag::CaseEq, pred, one, l);
        }
        b.open_region();
        const ir::Index      next        = label_pred(*e);
        const ir::ExtraSlice else_region = b.close_region();

        b.open_region();
        const ir::Ref        next_ty     = make_int_type(1, b.type_of(next).four_state);
        const ir::Index      matched     = b.constant(module_.pool.put_int(next_ty, 1), l);
        const ir::ExtraSlice then_region = b.close_region();

        pred = b.select_lazy(pred, then_region, matched, else_region, next, l);
    }
    return pred;
}

// No dedup: 11.4.13 allows repeated and overlapping members, so unlike
// case_dedup nothing is ever dropped here.
ir::Index Lowerer::lower_inside_item_pred(const CaseStatement::ItemGroup& item,
                                          ir::Index                       sel,
                                          ir::Ref                         ty,
                                          bool                            is_signed,
                                          bool                            stop_at_match,
                                          hir::Builder&                   b) {
    return match_any(
      item.expressions,
      [&](const Expression& e) { return lower_inside_label_pred(e, sel, ty, is_signed, b); },
      stop_at_match,
      b);
}

// Lazy first-match chain for `case ... inside`, mirroring lower_case_item:
// item k's range_list predicate guards its body, with the rest of the chain
// (eventually the default) as the else branch, so labels not yet reached
// are evaluated lazily.
// Lazy first-match chain for `case ... inside`'s residual (range/wildcard)
// items, mirroring lower_case_item -- but first tries find_switch_run at
// every step, so a run of plain clean-constant singular labels between
// range items still jump-tables instead of chaining one at a time.
void Lowerer::lower_case_inside_item(const CaseStatement&                  c,
                                     size_t                                k,
                                     ir::Index                             sel,
                                     ir::Ref                               ty,
                                     bool                                  is_signed,
                                     uint32_t                              width,
                                     uint32_t                              key_width,
                                     const std::vector<std::vector<char>>& keep,
                                     const slang::ast::ASTContext&         astCtx,
                                     bool                                  report_viol,
                                     hir::Builder&                         b) {
    if (k == c.items.size()) {
        if (c.defaultCase != nullptr) {
            lower_stmt(*c.defaultCase, b);
        } else if (report_viol) {
            b.case_violation(case_banner(c), 0, loc(c));
        }
        return;
    }

    if (std::optional<SwitchRun> run = find_switch_run(c, k, width, key_width, &keep, astCtx)) {
        if (run->arms.empty()) {
            lower_case_inside_item(c, k + run->len, sel, ty, is_signed, width, key_width, keep, astCtx, report_viol, b);
            return;
        }
        const std::vector<hir::Builder::SwitchArmBuild> arms = lower_switch_arm_bodies(run->arms, b);
        b.open_region();
        lower_case_inside_item(c, k + run->len, sel, ty, is_signed, width, key_width, keep, astCtx, report_viol, b);
        const ir::ExtraSlice default_region = b.close_region();
        // four-state is exactly `key_width != width`: the key encoding doubles
        // only for a 4-state selector.
        b.switch_(sel, arms, default_region, width, key_width != width ? 1u : 0u, case_pragma_bits(c), loc(c.expr));
        return;
    }

    const ir::Index pred = lower_inside_item_pred(c.items[k], sel, ty, is_signed, /*stop_at_match=*/true, b);

    b.open_region();
    lower_stmt(*c.items[k].stmt, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    lower_case_inside_item(c, k + 1, sel, ty, is_signed, width, key_width, keep, astCtx, report_viol, b);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(pred, then_region, else_region, loc(*c.items[k].stmt));
}

// Eager overlap-checked lowering for unique/unique0 `case ... inside`
// (mirrors lower_case_unique): every item's predicate is computed once up
// front and shared by emit_overlap_check and dispatch_preds.
void Lowerer::lower_case_inside_unique(const CaseStatement&          c,
                                       ir::Index                     sel,
                                       ir::Ref                       ty,
                                       bool                          is_signed,
                                       uint32_t                      width,
                                       uint32_t                      key_width,
                                       const slang::ast::ASTContext& astCtx,
                                       bool                          no_match_report,
                                       hir::Builder&                 b) {
    std::vector<ir::Index> preds;
    preds.reserve(c.items.size());
    for (const CaseStatement::ItemGroup& item : c.items) {
        preds.push_back(lower_inside_item_pred(item, sel, ty, is_signed, /*stop_at_match=*/false, b));
    }
    emit_overlap_check(preds, case_banner(c), loc(c), b);
    dispatch_preds(c, 0, sel, width, key_width, astCtx, preds, no_match_report, b);
}

// `case ... inside` (12.5.4): set-membership matching via the inside
// operator (11.4.13). A run of clean-constant singular labels jump-tables
// via find_switch_run (shared with plain/casex/casez case); a range_list
// member or the one-hot idiom's ElementSelect labels never form a run, so
// those keep the existing predicate chain unchanged.
void Lowerer::lower_case_inside(const CaseStatement& c, hir::Builder& b) {
    using Check = slang::ast::UniquePriorityCheck;
    const bool no_match_report =
      (c.check == Check::Priority || c.check == Check::Unique) && c.defaultCase == nullptr;
    const bool needs_overlap = c.check == Check::Unique || c.check == Check::Unique0;

    const CaseCompareType  ct        = common_inside_type(c);
    const ir::Ref          ty        = ct.ty;
    const uint32_t         key_width = ct.four ? 2 * ct.width : ct.width;
    const ir::Index        sel       = b.convert(lower_expr(c.expr, b), ty, ct.is_signed, loc(c.expr));
    slang::ast::ASTContext astCtx(*scope_, slang::ast::LookupLocation::max);

    if (needs_overlap) {
        lower_case_inside_unique(c, sel, ty, ct.is_signed, ct.width, key_width, astCtx, no_match_report, b);
        return;
    }
    const std::vector<std::vector<char>> keep = case_dedup(c, ct.width, astCtx);
    lower_case_inside_item(c, 0, sel, ty, ct.is_signed, ct.width, key_width, keep, astCtx, no_match_report, b);
}

// Whether any operand of a case statement -- the selector, an item label, or
// a `case ... inside` range bound -- is real or shortreal.
bool Lowerer::has_real_case_operand(const CaseStatement& c) {
    if (c.expr.type->isFloating()) {
        return true;
    }
    for (const CaseStatement::ItemGroup& item : c.items) {
        for (const Expression* e : item.expressions) {
            if (e->kind == ExpressionKind::ValueRange) {
                const auto& vr = e->as<ValueRangeExpression>();
                // A tolerance range's own type is its left bound's: the tolerance
                // is self-determined and takes no part in the comparison type.
                if (vr.left().type->isFloating() ||
                    (vr.rangeKind == ValueRangeKind::Simple && vr.right().type->isFloating())) {
                    return true;
                }
                continue;
            }
            if (e->type->isFloating()) {
                return true;
            }
        }
    }
    return false;
}

// One case_item label against a real selector, both already at `real`.
//
// LRM 12.5 words case matching as a bit-for-bit `===` over a common width,
// and Table 11-1 bars `===` on a real operand -- so the standard defines the
// comparison only for integral operands. A real carries no x or z, which is
// the whole content of the 4-state matching rule, so `===` degenerates to
// `==` exactly as it does for a string (6.16.9, the same call clotho's string
// comparison lowering already makes). Clotho therefore matches with IEEE-754
// equality: `-0.0` matches `0.0`, and a NaN selector matches nothing and
// falls to `default` (docs/lrm/19.md). iverilog 13 agrees. casez / casex
// are the same comparison: their do-not-care bits are a property of a
// 4-state vector, and iverilog treats a real casez / casex exactly as a
// plain case. Until #383 is fixed, Clotho rejects a real in casez / casex.
//
// An integral operand on either side converts to real first (`coerce`, i.e.
// ItoF), the ordinary mixed-operand rule of 11.8.1.
ir::Index Lowerer::real_case_label_pred(const Expression& label, ir::Index sel, ir::Ref rty, hir::Builder& b) {
    if (label.kind == ExpressionKind::ValueRange) {
        // `case ... inside` range member (12.5.4 / 11.4.13): membership is the
        // pair of relational comparisons, which Table 11-1 DOES define for
        // reals, so this arm needs no interpretation beyond 11.4.13's own.
        return inside_real_range_pred(label.as<ValueRangeExpression>(), sel, rty, b);
    }
    const ir::Index val = coerce(lower_expr(label, b), *label.type, rty, b, loc(label));
    return b.binary(hir::Inst::Tag::FEq, sel, val, loc(label));
}

ir::Index Lowerer::real_case_item_pred(const CaseStatement::ItemGroup& item,
                                       ir::Index                       sel,
                                       ir::Ref                         rty,
                                       bool                            stop_at_match,
                                       hir::Builder&                   b) {
    return match_any(
      item.expressions, [&](const Expression& e) { return real_case_label_pred(e, sel, rty, b); }, stop_at_match, b);
}

// -- `case` over a string selector --
//
// LRM AMBIGUITY, decided here. 12.5 words a `case` match as a bit-for-bit `===`
// between selector and label, over operands zero-extended to the widest. Neither
// half of that is defined for `string`: Table 11-1 bars `===` on a string exactly
// as it does on a real, and 6.16 makes `string` a dynamic-length type with no bits
// and no width to extend to. 6.16.9 defines `==` / `!=` (and the relational
// operators) over string content, and defines no `===`. So a string `case` is not
// *sanctioned* by 12.5 -- and it is not prohibited either: 12.5 puts no type
// restriction on the case expression, and slang binds it.
//
// Read as content equality (`==`, 6.16.9). It is the only reading that is both
// well defined and degenerates correctly: a string carries no x/z, which is the
// whole content of the 4-state rule, so `===` collapses onto `==` -- the same call
// the real path already makes (lower_case_real, TODO.md "case on a real
// selector"). The zero-extension half is dropped rather than reinterpreted: there
// is no width to extend to, and padding one side would contradict 6.16.9's
// content comparison. A string literal's NUL bytes are already dropped where the
// literal becomes a string (6.16), so `"\000A"` and `"A"` are one value here and
// match -- Verilator 5.050 agrees.
//
// No oracle: iverilog 13 does not compile a string `case` at all (it dies
// in `draw_eval_vec4` on an assertion), so per PRINCIPLES.md this is pinned to the
// LRM text above rather than to a simulator. Verilator 5.050 does accept it and
// agrees with content equality, which is corroboration and not authority.
//
// UVM is why this exists: `uvm_string_to_verbosity` and `uvm_string_to_action`
// (uvm_globals.svh) dispatch `+UVM_VERBOSITY=` and `+uvm_set_action` this way,
// and there are nine such statements in the parts of uvm-core a testbench reaches.
ir::Index Lowerer::string_case_label_pred(const Expression& label, ir::Index sel, hir::Builder& b) {
    if (label.kind == ExpressionKind::ValueRange) {
        // `case (s) inside ["a":"z"]` (12.5.4 over 11.4.13): membership in a range
        // is the pair of relational comparisons, which 6.16.9 defines for strings
        // (lexicographic) and the backend's Ge / Le over strings already are.
        const auto& vr = label.as<ValueRangeExpression>();
        if (vr.rangeKind != ValueRangeKind::Simple) {
            // slang binds a tolerance range only over numeric bounds, which
            // 11.4.13 defines the arithmetic of, so no string reaches one.
            internal_error("internal: a tolerance range over strings");
        }
        // A `$` side bounds nothing, as for a number (inside_real_range_pred).
        std::optional<ir::Index> above;
        std::optional<ir::Index> below;
        if (!is_unbounded_bound(vr.left())) {
            above = b.binary(hir::Inst::Tag::UGe, sel, lower_expr(vr.left(), b), loc(label));
        }
        if (!is_unbounded_bound(vr.right())) {
            below = b.binary(hir::Inst::Tag::ULe, sel, lower_expr(vr.right(), b), loc(label));
        }
        if (!above && !below) {
            internal_error("internal: an inside range with no bound");
        }
        return above && below ? b.binary(hir::Inst::Tag::Land, *above, *below, loc(label)) : (above ? *above : *below);
    }
    if (!is_string_expr(label)) {
        // Unreachable from source: slang rejects a mixed string case itself
        // ("case expression of type 'bit[7:0]' is not comparable to common type
        // 'string'"), because 12.5 needs one common type across selector and
        // labels. Kept because the reading below assumes both sides are strings,
        // and 6.16 does define string/packed conversion, so a future slang could
        // start admitting it.
        internal_error("internal: a non-string label in a case statement over strings, which slang rejects");
    }
    return b.binary(hir::Inst::Tag::Eq, sel, lower_expr(label, b), loc(label));
}

ir::Index Lowerer::string_case_item_pred(const CaseStatement::ItemGroup& item,
                                         ir::Index                       sel,
                                         bool                            stop_at_match,
                                         hir::Builder&                   b) {
    return match_any(
      item.expressions, [&](const Expression& e) { return string_case_label_pred(e, sel, b); }, stop_at_match, b);
}

// Lazy first-match chain, the shape lower_case_real_item uses and for the same
// reason: item k's predicate is built in the enclosing else region, so a later
// label -- and any side effect in it -- is evaluated only if every earlier item
// missed (12.5).
void Lowerer::lower_case_string_item(const CaseStatement& c,
                                     size_t               k,
                                     ir::Index            sel,
                                     bool                 report_viol,
                                     hir::Builder&        b) {
    if (k == c.items.size()) {
        if (c.defaultCase != nullptr) {
            lower_stmt(*c.defaultCase, b);
        } else if (report_viol) {
            b.case_violation(case_banner(c), 0, loc(c));
        }
        return;
    }
    const ir::Index pred = string_case_item_pred(c.items[k], sel, /*stop_at_match=*/true, b);

    b.open_region();
    lower_stmt(*c.items[k].stmt, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    lower_case_string_item(c, k + 1, sel, report_viol, b);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(pred, then_region, else_region, loc(*c.items[k].stmt));
}

// `case` with a string selector. The selector is lowered ONCE (12.5: the case
// expression is evaluated once, before any label), and every label compares
// against that value.
//
// `(* full_case *)` / `(* parallel_case *)` are skipped for the reason the real
// path skips them: both enumerate the selector's integral value space, and a
// string does not have one. unique / unique0 / priority keep their 12.5.3 checks.
void Lowerer::lower_case_string(const CaseStatement& c, hir::Builder& b) {
    using Check = slang::ast::UniquePriorityCheck;
    if (c.condition == CaseStatementCondition::WildcardJustZ ||
        c.condition == CaseStatementCondition::WildcardXOrZ) {
        // Unreachable from source: slang rejects it itself ("invalid type 'string'
        // for casez expression"). Kept because the do-not-care positions of
        // `casez` / `casex` are bits of a 4-state vector (12.5.1) and a string has
        // none, so if it ever did arrive there would be nothing for the wildcard
        // to mean -- and silently demoting it to `case` would be a wrong answer
        // rather than a refusal.
        internal_error("internal: casez / casex over strings, which slang rejects");
    }
    const bool no_match_report =
      (c.check == Check::Priority || c.check == Check::Unique) && c.defaultCase == nullptr;
    const bool needs_overlap = c.check == Check::Unique || c.check == Check::Unique0;

    ir::Index sel = lower_expr(c.expr, b);
    // The value of a string variable is a pointer to its storage, so an item that can change the
    // variable needs a copy taken before it (LRM 12.5).
    const bool items_are_pure = std::ranges::all_of(c.items, [](const CaseStatement::ItemGroup& item) {
        return std::ranges::all_of(item.expressions, [](const Expression* e) { return is_speculation_safe(*e); });
    });
    if (!items_are_pure) {
        const ir::SourceLoc sl   = loc(c.expr);
        const TempCell      cell = make_temp_cell(module_.pool.string_type, "case_sel");
        b.assign(cell.lv(b, sl), sel, sl);
        sel = b.load(cell.lv(b, sl), sl);
    }
    if (!needs_overlap) {
        lower_case_string_item(c, 0, sel, no_match_report, b);
        return;
    }
    // unique / unique0 evaluate every item's predicate once up front (12.5.3
    // permits it), share them with the overlap check, and dispatch off the same
    // temps -- the real path's arrangement, and `allow_switch=false` for the same
    // reason: there is no integral key to switch on.
    std::vector<ir::Index> preds;
    preds.reserve(c.items.size());
    for (const CaseStatement::ItemGroup& item : c.items) {
        preds.push_back(string_case_item_pred(item, sel, /*stop_at_match=*/false, b));
    }
    emit_overlap_check(preds, case_banner(c), loc(c), b);
    slang::ast::ASTContext astCtx(*scope_, slang::ast::LookupLocation::max);
    dispatch_preds(c,
                   0,
                   sel,
                   /*width=*/0,
                   /*key_width=*/0,
                   astCtx,
                   preds,
                   no_match_report,
                   b,
                   /*allow_switch=*/false);
}

// Lazy first-match chain for a real case, mirroring lower_case_item without
// its jump-table attempt (a real has no integral key) and without case_dedup
// (which compares labels as SVInt constants). Item k's predicate is built in
// the enclosing else region, so a later label -- and any side effect in it --
// is evaluated only if every earlier item missed (12.5).
void Lowerer::lower_case_real_item(const CaseStatement& c,
                                   size_t               k,
                                   ir::Index            sel,
                                   ir::Ref              rty,
                                   bool                 report_viol,
                                   hir::Builder&        b) {
    if (k == c.items.size()) {
        if (c.defaultCase != nullptr) {
            lower_stmt(*c.defaultCase, b);
        } else if (report_viol) {
            b.case_violation(case_banner(c), 0, loc(c));
        }
        return;
    }
    const ir::Index pred = real_case_item_pred(c.items[k], sel, rty, /*stop_at_match=*/true, b);

    b.open_region();
    lower_stmt(*c.items[k].stmt, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    lower_case_real_item(c, k + 1, sel, rty, report_viol, b);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(pred, then_region, else_region, loc(*c.items[k].stmt));
}

// `case` / `casez` / `casex` / `case ... inside` with a real operand. The
// integral machinery above is packed-only end to end -- a common compare
// width, an SVInt dedup, a jump table keyed on the selector -- so a real
// statement takes its own comparison chain instead (see real_case_label_pred
// for the matching rule). A real is legal in casez / casex (docs/lrm/19.md)
// but is rejected until #383 is fixed, so those two do not arrive here.
//
// The `(* full_case *)` / `(* parallel_case *)` analysis is skipped: it
// enumerates the selector's integral value space, which a real does not have.
// unique / unique0 / priority keep their LRM 12.5.3 violation checks, built
// from the same per-item predicates the integral eager path uses.
void Lowerer::lower_case_real(const CaseStatement& c, hir::Builder& b) {
    using Check = slang::ast::UniquePriorityCheck;
    const bool no_match_report =
      (c.check == Check::Priority || c.check == Check::Unique) && c.defaultCase == nullptr;
    const bool needs_overlap = c.check == Check::Unique || c.check == Check::Unique0;

    // Both sides compare at `real`: a shortreal widens exactly (LRM 6.12.2),
    // so the wider type is always the safe common one.
    const ir::Ref   rty = module_.pool.real_type;
    const ir::Index sel = coerce(lower_expr(c.expr, b), *c.expr.type, rty, b, loc(c.expr));

    if (!needs_overlap) {
        lower_case_real_item(c, 0, sel, rty, no_match_report, b);
        return;
    }
    // unique / unique0 evaluate every item's predicate once up front (12.5.3
    // permits it), share them with the overlap check, and dispatch off the
    // same temps.
    std::vector<ir::Index> preds;
    preds.reserve(c.items.size());
    for (const CaseStatement::ItemGroup& item : c.items) {
        preds.push_back(real_case_item_pred(item, sel, rty, /*stop_at_match=*/false, b));
    }
    emit_overlap_check(preds, case_banner(c), loc(c), b);
    slang::ast::ASTContext astCtx(*scope_, slang::ast::LookupLocation::max);
    dispatch_preds(c,
                   0,
                   sel,
                   /*width=*/0,
                   /*key_width=*/0,
                   astCtx,
                   preds,
                   no_match_report,
                   b,
                   /*allow_switch=*/false);
}

// Priority-order case dedup (LRM 12.5). The first matching case_item wins,
// so a later label that always evaluates identically to an earlier one is
// dead -- its body can never run. A constant label's value is fixed, so a
// later exact duplicate (=== at the common compare width) is always dead,
// immune to any intervening side effect. Handles casez/casex too: an
// identical label yields an identical match predicate regardless of its
// wildcard bits.
//
// TODO: dedup non-constant duplicate labels (a repeated `k` / `a+b`). Only
// safe when the label and every label between the two occurrences are
// side-effect-free -- else an intervening f() or ++ could mutate the
// variables it reads, or a conforming sim must still run the dropped label's
// own effect (is_speculation_safe + a pure-label memo cleared at any impure
// label gates it). Dropped for now: rare, and the constant path is what the
// downstream jump-table lowering needs.
//
// Skipped for unique/priority checks: a unique/unique0 overlap is a
// reportable violation, so duplicate labels must survive for
// lower_case_unique's predicate sum to detect them.
//
// `width` is the statement's single common compare width (from
// common_case_type/common_inside_type) -- passed in rather than
// re-derived here so this pass and find_switch_run's per-run key
// extraction always agree on the same width as `sel`. A range_list
// member (`case ... inside`, itself typed void) is skipped before eval:
// it is never treated as a duplicate-constant candidate (a genuinely
// repeated *range* is a missed dead-code opportunity, not a correctness
// gap -- see find_switch_run, which never puts a range in a switch key
// either).
//
// Returns keep[k][j] = whether item k's label j survives.
std::vector<std::vector<char>> Lowerer::case_dedup(const CaseStatement&          c,
                                                   uint32_t                      width,
                                                   const slang::ast::ASTContext& astCtx) {
    std::vector<std::vector<char>> keep(c.items.size());
    for (size_t k = 0; k < c.items.size(); k++) {
        keep[k].assign(c.items[k].expressions.size(), 1);
    }
    if (c.check != slang::ast::UniquePriorityCheck::None) {
        return keep;
    }

    std::vector<slang::SVInt> seen_const;

    for (size_t k = 0; k < c.items.size(); k++) {
        const std::span<const Expression* const> exprs = c.items[k].expressions;
        for (size_t j = 0; j < exprs.size(); j++) {
            const Expression& e = *exprs[j];
            if (e.kind == ExpressionKind::ValueRange) {
                continue;
            }
            const slang::ConstantValue cv = fold_const(e, Fold::Runtime, astCtx);
            if (!cv.isInteger()) {
                continue;
            }
            slang::SVInt v = cv.integer();
            if (v.getBitWidth() < width) {
                v = v.extend(width, e.type->isSigned());
            }
            bool dup = false;
            for (const slang::SVInt& s : seen_const) {
                if (exactlyEqual(s, v)) {
                    dup = true;
                    break;
                }
            }
            if (dup) {
                keep[k][j] = 0;
            } else {
                seen_const.push_back(std::move(v));
            }
        }
    }
    return keep;
}

// Try to consume a maximal run of switch-eligible items starting at index
// k (generalizes the old whole-statement-only build_switch_arms to a
// sub-range, so one range/wildcard/non-constant item no longer disables
// switch dispatch for the rest of the statement -- mirrors how rustc's
// match lowering groups a maximal run of SwitchInt-compatible arms and
// recurses into the "otherwise" branch for the rest).
//
// An item is eligible iff every label is a constant with no x/z bits
// ("clean") -- the backend keys a clean value on its bare bits
// ({may^must, must}), so this needs the packed key to fit 64 bits, checked
// once for the whole statement via `key_width` (not per-run: a statement
// too wide for a switch never forms any run at all, matching the old
// whole-statement gate). The run stops at the first ineligible item; a
// ValueRangeExpression label (`case ... inside`) always disqualifies its
// item, so it always ends a run.
//
// Clean-and-constant is NOT enough on its own: casex/casez (CasexEq/
// CasezEq, see lower_case_compare in ir/llvm/Ops.cpp) wildcard on the
// SELECTOR's own x/z bits too ("dc = a.z | b.z" etc., operand-symmetric),
// which no fixed compile-time switch key can express -- an x/z selector
// must still be able to match a clean casex/casez label, but a switch's
// densified key makes any x/z selector land outside every case value.
// WildEq (`case ... inside`'s singular labels) only wildcards the LABEL
// operand, so a clean Inside label degenerates exactly to plain equality
// and is switch-safe. So this is gated to Normal/Inside; casex/casez never
// form a run (every call returns nullopt immediately), leaving their
// existing chain-only lowering untouched.
//
// `keep`, when non-null (plain/priority dispatch), filters labels the
// single whole-statement case_dedup pass already proved dead -- this
// function never re-derives its own cross-item dedup in that mode, so a
// duplicate straddling two different runs (or a run and a residual item)
// is still resolved consistently by the one shared pass. When null
// (unique/unique0 dispatch, which skips case_dedup so every item's label
// survives for the overlap-check sum), a fresh set scoped to just this
// call dedups keys for THIS run's own switch validity only: a duplicate
// constant in an EARLIER run or residual item needs no cross-run
// tracking, because that earlier item is always reached first by the
// recursion regardless (dispatch skips a claimed key only because it
// dispatches first, not because of any bookkeeping here) -- the overlap
// itself is still reported by the separate, unconditional
// emit_overlap_check pass over every item's own predicate, which this
// function has no bearing on.
//
// Returns nullopt only when the run at k is empty (item k itself isn't
// eligible). A non-nullopt run may still have empty `arms` (every label
// in it deduped away, e.g. a run of items that all repeat an earlier
// item's constant) -- callers must skip switch emission and recurse
// directly at k + len in that case.
std::optional<Lowerer::SwitchRun> Lowerer::find_switch_run(const CaseStatement&                  c,
                                                           size_t                                k,
                                                           uint32_t                              width,
                                                           uint32_t                              key_width,
                                                           const std::vector<std::vector<char>>* keep,
                                                           const slang::ast::ASTContext&         astCtx) {
    if (key_width == 0 || key_width > 64 ||
        (c.condition != CaseStatementCondition::Normal && c.condition != CaseStatementCondition::Inside)) {
        return std::nullopt;
    }

    std::vector<SwitchArmPlan>             arms;
    ankerl::unordered_dense::set<uint64_t> local_seen; // only used when keep == nullptr.
    size_t                                 i = k;
    for (; i < c.items.size(); i++) {
        const CaseStatement::ItemGroup& item = c.items[i];
        std::vector<uint64_t>           keys;
        bool                            eligible = true;
        for (size_t j = 0; j < item.expressions.size(); j++) {
            const Expression* e = item.expressions[j];
            if (e->kind == ExpressionKind::ValueRange) {
                eligible = false;
                break;
            }
            if (keep != nullptr && !(*keep)[i][j]) {
                continue; // already proven dead by the whole-statement case_dedup.
            }
            const slang::ConstantValue cv = fold_const(*e, Fold::Runtime, astCtx);
            if (!cv.isInteger() || cv.integer().hasUnknown()) {
                eligible = false;
                break;
            }
            slang::SVInt v = cv.integer();
            if (v.getBitWidth() < width) {
                v = v.extend(width, e->type->isSigned());
            }
            // The key is the label's `width` bits as the selector's plane holds
            // them, not its numeric value: SVInt::as would sign-extend a negative
            // signed label to 64 bits, which the backend truncates to the key
            // width (2 * width for a 4-state selector), so the label's sign bits
            // would land in the unknown half of the key and never match.
            // key_width <= 64 bounds `width` to one word, which SVInt keeps with
            // its unused high bits clear.
            const uint64_t key = v.getRawPtr()[0];
            if (keep != nullptr) {
                // case_dedup already guarantees this key is unique statement-wide.
                keys.push_back(key);
            } else if (local_seen.insert(key).second) {
                keys.push_back(key);
            }
        }
        if (!eligible) {
            break;
        }
        if (!keys.empty()) {
            arms.push_back({ std::move(keys), item.stmt });
        }
    }
    if (i == k) {
        return std::nullopt;
    }
    return SwitchRun{ i - k, std::move(arms) };
}

// Lower a switch run's surviving arms to region-backed SwitchArmBuilds,
// shared by every chain flavor (Normal/casex/casez, case-inside,
// unique/unique0 dispatch) that consumes a find_switch_run result.
std::vector<hir::Builder::SwitchArmBuild> Lowerer::lower_switch_arm_bodies(const std::vector<SwitchArmPlan>& plan,
                                                                           hir::Builder&                     b) {
    std::vector<hir::Builder::SwitchArmBuild> arms;
    arms.reserve(plan.size());
    for (const SwitchArmPlan& ap : plan) {
        b.open_region();
        lower_stmt(*ap.body, b);
        const ir::ExtraSlice body = b.close_region();
        arms.push_back({ std::span<const uint64_t>(ap.keys), body });
    }
    return arms;
}

// Detect the one-hot reverse-case idiom `case (1'b1)` where every arm is a
// single-bit select `base[i]` of a common packed base with a constant index.
// First arm in source order whose bit is a definite 1 wins (LRM 12.5). When
// the arms' IR bit positions run monotonically -- ascending (lower Ctz) or
// descending (Clz) -- source-order priority equals lowest/highest-set-bit
// priority for ANY set-bit pattern, so it lowers to
// `switch (ctz/clz(base)) { i_k -> arm_k }`: a jump table keyed on the
// winning bit index (LLVM owns the table and permutes the arbitrary case
// values). x/z bits are not definite 1, so they never match, matching `===`.
//
// TODO(unique): `unique`/`unique0 case (1'b1)` asserts one-hot (<= 1 bit
// set), which makes ANY arm order safe (order is unobservable with one bit)
// -- accept non-monotonic orders there once the unique/unique0 overlap
// violation report lands (a TODO shared with the plain switch path).
// TODO(repack): a non-monotonic plain case is not handled -- source-order
// priority then differs from bit order under multiple simultaneous set bits.
// A cheap gather re-packing the selected bits into source order (bit k =
// base[i_k]) before Ctz would restore it; deferred (O(N) ops/eval, rare).
std::optional<Lowerer::OneHotPlan> Lowerer::build_onehot_plan(const CaseStatement& c) {
    if (c.condition != CaseStatementCondition::Normal || c.check != slang::ast::UniquePriorityCheck::None) {
        return std::nullopt;
    }
    // Selector must be exactly the 1-bit constant 1.
    {
        const slang::ConstantValue cv = fold_const(c.expr, Fold::Runtime);
        if (!cv.isInteger() || cv.integer().getBitWidth() != 1 || cv.integer().hasUnknown() ||
            cv.integer().as<uint64_t>().value_or(0) != 1) {
            return std::nullopt;
        }
    }

    const slang::ast::ValueSymbol*                     base_sym   = nullptr;
    const Expression*                                  base_expr  = nullptr;
    uint32_t                                           base_width = 0;
    std::vector<std::pair<uint64_t, const Statement*>> arms;
    for (const CaseStatement::ItemGroup& item : c.items) {
        if (item.expressions.size() != 1) {
            return std::nullopt; // grouped labels: fallback (see TODO(repack)).
        }
        const Expression& e = *item.expressions[0];
        if (e.kind != ExpressionKind::ElementSelect) {
            return std::nullopt;
        }
        const ElementSelectExpression& es = e.as<ElementSelectExpression>();
        if (es.value().kind != ExpressionKind::NamedValue) {
            return std::nullopt;
        }
        const slang::ast::ValueSymbol& sym = es.value().as<NamedValueExpression>().symbol;
        if (base_sym == nullptr) {
            base_sym   = &sym;
            base_expr  = &es.value();
            base_width = es.value().type->getBitWidth();
            if (base_width == 0 || !es.value().type->isIntegral()) {
                return std::nullopt;
            }
        } else if (&sym != base_sym) {
            return std::nullopt; // arms must share one base signal.
        }
        if (!e.type->isIntegral() || e.type->getBitWidth() != 1) {
            return std::nullopt;
        }
        const std::optional<int32_t> decl = try_const_int(es.selector());
        if (!decl) {
            return std::nullopt;
        }
        const slang::ConstantRange range = packed_range_of(es.value());
        if (!range.containsPoint(*decl)) {
            return std::nullopt;
        }
        arms.push_back({ static_cast<uint64_t>(range.translateIndex(*decl)), item.stmt });
    }
    if (arms.size() < 2) {
        return std::nullopt;
    }

    // Monotonic in IR bit position: ascending -> Ctz, descending -> Clz.
    bool ascending = true, descending = true;
    for (size_t k = 1; k < arms.size(); k++) {
        ascending  = ascending && arms[k].first > arms[k - 1].first;
        descending = descending && arms[k].first < arms[k - 1].first;
    }
    if (!ascending && !descending) {
        return std::nullopt; // see TODO(unique) / TODO(repack).
    }
    return OneHotPlan{ base_expr, std::move(arms), !ascending, base_width };
}

void Lowerer::emit_onehot(const CaseStatement& c, const OneHotPlan& plan, hir::Builder& b) {
    const ir::Index base_val = lower_expr(*plan.base, b);
    ir::Index       selector = base_val;
    // Mask to the selected bits so a set base bit with no arm can't shadow a
    // higher-priority selected bit. Skipped when every base bit is an arm.
    if (plan.arms.size() != plan.base_width) {
        slang::SVInt       mask(plan.base_width, 0, false);
        const slang::SVInt one(plan.base_width, 1, false);
        for (const std::pair<uint64_t, const Statement*>& arm : plan.arms) {
            mask |= one.shl(static_cast<uint32_t>(arm.first));
        }
        const ir::Index mcst = b.constant(svint_to_ref(mask, lower_type(*plan.base->type)), loc(*plan.base));
        selector             = b.binary(hir::Inst::Tag::Band, base_val, mcst, loc(*plan.base));
    }
    const ir::Index key = b.unary(plan.descending ? hir::Inst::Tag::Clz : hir::Inst::Tag::Ctz, selector, loc(c.expr));

    std::vector<std::vector<uint64_t>>       keystore;
    std::vector<hir::Builder::SwitchArmBuild> arms;
    keystore.reserve(plan.arms.size());
    arms.reserve(plan.arms.size());
    for (const std::pair<uint64_t, const Statement*>& arm : plan.arms) {
        b.open_region();
        lower_stmt(*arm.second, b);
        const ir::ExtraSlice reg = b.close_region();
        keystore.push_back({ arm.first });
        arms.push_back({ std::span<const uint64_t>(keystore.back()), reg });
    }
    b.open_region();
    if (c.defaultCase != nullptr) {
        lower_stmt(*c.defaultCase, b);
    }
    const ir::ExtraSlice default_region = b.close_region();
    // key_width 0: the key here is a bit INDEX from ctz/clz, not the selector,
    // so its value space is not the thing fullness is asking about. A one-hot
    // case is full only if the selector is provably one-hot, which the switch
    // alone cannot say. Decline rather than answer the wrong question.
    b.switch_(key, arms, default_region, /*sel_width=*/0, /*sel_four=*/0, case_pragma_bits(c), loc(c.expr));
}

void Lowerer::lower_case(const CaseStatement& c, hir::Builder& b) {
    if (unwrap_conversion(c.expr).kind == ExpressionKind::TypeReference) {
        // type() case selector (LRM 6.23): a type reference is a compile-time
        // marker with no runtime value, so this resolves entirely at lowering
        // time via Type::isMatching, rather than through the packed-comparison
        // machinery below (which cannot represent a type-ref key). Not routed
        // through slang's own CaseStatement::getKnownBranch: that fold keys off
        // `c.expr`'s own (possibly Conversion-wrapped) ExpressionKind directly,
        // so a plain `case (type(x))` selector -- wrapped here just like any
        // other case selector -- would silently fail its TypeReference check.
        const slang::ast::Type& sel_ty = unwrap_conversion(c.expr).as<TypeReferenceExpression>().targetType;
        for (const auto& group : c.items) {
            for (const Expression* item : group.expressions) {
                const Expression& ue = unwrap_conversion(*item);
                if (ue.kind != ExpressionKind::TypeReference) {
                    illegal(E(240),
                            "a case statement over type() has an item that is not a type reference (LRM 6.23: "
                            "\"When a type reference is used in an equality/inequality or case equality/inequality "
                            "comparison, it shall only be compared with another type reference.\")");
                }
                if (ue.as<TypeReferenceExpression>().targetType.isMatching(sel_ty)) {
                    lower_stmt(*group.stmt, b);
                    return;
                }
            }
        }
        if (c.defaultCase != nullptr) {
            lower_stmt(*c.defaultCase, b);
        }
        return;
    }
    if (is_string_expr(c.expr)) {
        // String selector: its own comparison chain, because everything below is
        // packed-only (a common compare width, an SVInt label dedup, a jump table
        // keyed on the selector). See lower_case_string for the LRM reading.
        lower_case_string(c, b);
        return;
    }
    if (has_real_case_operand(c)) {
        // Real selector or real label, `inside` included: its own comparison
        // chain (lower_case_real), because everything below is packed-only.
        lower_case_real(c, b);
        return;
    }
    if (c.condition == CaseStatementCondition::Inside) {
        lower_case_inside(c, b);
        return;
    }
    check_case_pragmas(c);
    hir::Inst::Tag cmp;
    switch (c.condition) {
        case CaseStatementCondition::Normal:
            cmp = hir::Inst::Tag::CaseEq;
            break;
        case CaseStatementCondition::WildcardJustZ:
            cmp = hir::Inst::Tag::CasezEq;
            break;
        case CaseStatementCondition::WildcardXOrZ:
            cmp = hir::Inst::Tag::CasexEq;
            break;
        default:
            internal_error("internal: unhandled case condition"); // Inside is handled above.
    }
    // unique / unique0 / priority (c.check) add the LRM 12.5.3 violation
    // checks; first-match execution is conforming for all of them.
    //   - no-match (priority or unique, no default): kind-0 report. unique0
    //     does NOT report no-match; a default can never no-match.
    //   - overlap (unique / unique0, >1 item matches): kind-1 report,
    //     detected by emit_overlap_check summing every item's own predicate
    //     unconditionally -- independent of how dispatch is structured, so
    //     a switch run's own key dedup (see find_switch_run) never needs to
    //     abandon the switch just because a duplicate constant exists
    //     somewhere in the statement.
    using Check = slang::ast::UniquePriorityCheck;
    const bool no_match_report =
      (c.check == Check::Priority || c.check == Check::Unique) && c.defaultCase == nullptr;
    const bool needs_overlap = c.check == Check::Unique || c.check == Check::Unique0;

    // The one-hot reverse-case idiom `case (1'b1)` over base[i] selects lowers
    // to ctz/clz + jump table (check==None only; unique/priority keep the
    // chain, see build_onehot_plan's TODO(unique)).
    if (std::optional<OneHotPlan> oh = build_onehot_plan(c)) {
        emit_onehot(c, *oh, b);
        return;
    }

    const CaseCompareType ct        = common_case_type(c);
    const ir::Ref         ty        = ct.ty;
    const uint32_t        key_width = ct.four ? 2 * ct.width : ct.width;
    // The selector is evaluated exactly once, up front (12.5 / 12.5.3).
    const ir::Index        sel = b.convert(lower_expr(c.expr, b), ty, ct.is_signed, loc(c.expr));
    slang::ast::ASTContext astCtx(*scope_, slang::ast::LookupLocation::max);

    // unique / unique0 need the eager overlap check; priority / plain use the
    // lazy first-match chain. Both segment switch-eligible runs internally
    // (find_switch_run), so a whole-statement all-clean-constant case still
    // reproduces one jump table as the degenerate single-run case.
    if (needs_overlap) {
        lower_case_unique(c, sel, cmp, ty, ct.is_signed, ct.width, key_width, astCtx, no_match_report, b);
        return;
    }
    const std::vector<std::vector<char>> keep = case_dedup(c, ct.width, astCtx);
    lower_case_item(c, 0, sel, cmp, ty, ct.is_signed, ct.width, key_width, keep, astCtx, no_match_report, b);
}

// Eager lowering for unique / unique0 (LRM 12.5.3). Unlike the lazy
// first-match chain, every case_item predicate is evaluated once up front
// (the LRM permits any-order eager evaluation for unique/unique0: the
// case_expression is evaluated once before the items, items may be compared
// in any order, and side effects "may cause nondeterministic results"). The
// predicates are held in temps and reused for both the overlap check and the
// first-match dispatch, so labels are never re-evaluated.
//
// Overlap: sum the 1-bit predicates; > 1 match is a uniqueness violation
// (kind 1). The check is marked unlikely so the report stays off the hot
// path. First-match dispatch and the no-match report (unique only) reuse the
// temps and match the plain-case semantics exactly.
void Lowerer::lower_case_unique(const CaseStatement&          c,
                                ir::Index                     sel,
                                hir::Inst::Tag                cmp,
                                ir::Ref                       ty,
                                bool                          is_signed,
                                uint32_t                      width,
                                uint32_t                      key_width,
                                const slang::ast::ASTContext& astCtx,
                                bool                          no_match_report,
                                hir::Builder&                 b) {
    const size_t           n = c.items.size();
    std::vector<ir::Index> preds;
    preds.reserve(n);
    for (const CaseStatement::ItemGroup& item : c.items) {
        // A case_item's predicate is the OR of (selector <cmp> label) over its
        // labels; every item has at least one label. No dedup (a duplicate is
        // a reportable overlap, not a dead label).
        preds.push_back(match_any(
          item.expressions,
          [&](const Expression& e) {
              return b.binary(cmp, sel, b.convert(lower_expr(e, b), ty, is_signed, loc(e)), loc(e));
          },
          /*stop_at_match=*/false,
          b));
    }

    emit_overlap_check(preds, case_banner(c), loc(c), b);
    dispatch_preds(c, 0, sel, width, key_width, astCtx, preds, no_match_report, b);
}

// Emit the unique/unique0 overlap check (LRM 12.5.3 / 12.4.2) from precomputed
// 1-bit predicate temps: sum them and, on an unlikely branch, report a kind-1
// violation when more than one matched. The predicates are definite 2-state
// (=== / a reduced if-condition never yields x), so the zero-extended 32-bit
// sum is exact for any realistic arm count. Shared by the case and if paths.
void Lowerer::emit_overlap_check(const std::vector<ir::Index>& preds,
                                 const std::string&            banner,
                                 ir::SourceLoc                 rloc,
                                 hir::Builder&                 b) {
    const ir::Ref sumty = make_int_type(32, false);
    ir::Index     sum   = b.convert(preds[0], sumty, false, rloc);
    for (size_t k = 1; k < preds.size(); k++) {
        sum = b.binary(hir::Inst::Tag::Add, sum, b.convert(preds[k], sumty, false, rloc), rloc);
    }
    const ir::Index one_c   = b.constant(module_.pool.put_int(sumty, 1), rloc);
    const ir::Index overlap = b.binary(hir::Inst::Tag::UGt, sum, one_c, rloc);

    b.open_region();
    b.case_violation(banner, 1, rloc);
    const ir::ExtraSlice report_region = b.close_region();
    b.open_region();
    const ir::ExtraSlice empty_region = b.close_region();
    b.cond(overlap, report_region, empty_region, rloc, /*unlikely=*/true);
}

// First-match dispatch for a unique/unique0 case, reusing the precomputed
// predicate temps: item k's body runs when preds[k] is the first true one.
// The terminal else (no item matched) runs the default, else emits the
// no-match report when the caller requested it (unique, no default).
//
// Tries find_switch_run first, same as the plain/priority chain -- but
// its switch is built fresh from `sel` (a switch case value has to be the
// raw selector, not an equality-result boolean), never from `preds[k]`.
// `preds` remains used only by the caller's emit_overlap_check; passing
// `keep = nullptr` here means find_switch_run dedups a run's own keys
// locally (unique/unique0 skip the whole-statement case_dedup, since a
// dropped duplicate there would be a swallowed overlap violation) -- the
// overlap itself is still reported by the separate, already-computed
// `preds` sum regardless of which items a run's switch absorbs.
//
// `allow_switch` is false for a real selector, whose predicates are IEEE-754
// comparisons: there is no integral key for find_switch_run to build a jump
// table from, and `width` / `key_width` carry no meaning there.
void Lowerer::dispatch_preds(const CaseStatement&          c,
                             size_t                        k,
                             ir::Index                     sel,
                             uint32_t                      width,
                             uint32_t                      key_width,
                             const slang::ast::ASTContext& astCtx,
                             const std::vector<ir::Index>& preds,
                             bool                          no_match_report,
                             hir::Builder&                 b,
                             bool                          allow_switch) {
    if (k == c.items.size()) {
        if (c.defaultCase != nullptr) {
            lower_stmt(*c.defaultCase, b);
        } else if (no_match_report) {
            b.case_violation(case_banner(c), 0, loc(c));
        }
        return;
    }

    if (std::optional<SwitchRun> run =
          allow_switch ? find_switch_run(c, k, width, key_width, /*keep=*/nullptr, astCtx) : std::nullopt) {
        if (run->arms.empty()) {
            dispatch_preds(c, k + run->len, sel, width, key_width, astCtx, preds, no_match_report, b, allow_switch);
            return;
        }
        const std::vector<hir::Builder::SwitchArmBuild> arms = lower_switch_arm_bodies(run->arms, b);
        b.open_region();
        dispatch_preds(c, k + run->len, sel, width, key_width, astCtx, preds, no_match_report, b, allow_switch);
        const ir::ExtraSlice default_region = b.close_region();
        // four-state is exactly `key_width != width`: the key encoding doubles
        // only for a 4-state selector.
        b.switch_(sel, arms, default_region, width, key_width != width ? 1u : 0u, case_pragma_bits(c), loc(c.expr));
        return;
    }

    b.open_region();
    lower_stmt(*c.items[k].stmt, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    dispatch_preds(c, k + 1, sel, width, key_width, astCtx, preds, no_match_report, b, allow_switch);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(preds[k], then_region, else_region, loc(*c.items[k].stmt));
}

// Emit the if-else chain for items[k..] into the current region: item k's
// match test guards its body, with the rest of the chain (eventually the
// default) as the else branch. Items are tested in textual order and the
// first match wins; labels for items not yet reached are evaluated lazily,
// inside the else regions, so they run only until a match is found.
//
// `report_viol` is set for a default-less priority/unique case: the terminal
// else (reached only when no item matched) emits a no-match violation report
// (LRM 12.5.3, kind 0). It is mutually exclusive with a default (a
// default-less case has no default branch here). This is the lazy chain used
// for priority / plain checks; unique/unique0 use the eager lower_case_unique.
//
// Tries find_switch_run at every step first: a run of clean-constant labels
// jump-tables (generalizing the old whole-statement-only fast path to a
// sub-range), with a non-constant/x-z-bearing item (or, for casex/casez,
// any item at all -- see find_switch_run) falling through to the predicate
// test below and recursing at k+1 as before.
void Lowerer::lower_case_item(const CaseStatement&                  c,
                              size_t                                k,
                              ir::Index                             sel,
                              hir::Inst::Tag                        cmp,
                              ir::Ref                               ty,
                              bool                                  is_signed,
                              uint32_t                              width,
                              uint32_t                              key_width,
                              const std::vector<std::vector<char>>& keep,
                              const slang::ast::ASTContext&         astCtx,
                              bool                                  report_viol,
                              hir::Builder&                         b) {
    if (k == c.items.size()) {
        if (c.defaultCase != nullptr) {
            lower_stmt(*c.defaultCase, b);
        } else if (report_viol) {
            b.case_violation(case_banner(c), 0, loc(c));
        }
        return;
    }

    if (std::optional<SwitchRun> run = find_switch_run(c, k, width, key_width, &keep, astCtx)) {
        if (run->arms.empty()) {
            lower_case_item(c, k + run->len, sel, cmp, ty, is_signed, width, key_width, keep, astCtx, report_viol, b);
            return;
        }
        const std::vector<hir::Builder::SwitchArmBuild> arms = lower_switch_arm_bodies(run->arms, b);
        b.open_region();
        lower_case_item(c, k + run->len, sel, cmp, ty, is_signed, width, key_width, keep, astCtx, report_viol, b);
        const ir::ExtraSlice default_region = b.close_region();
        // four-state is exactly `key_width != width`: the key encoding doubles
        // only for a 4-state selector.
        b.switch_(sel, arms, default_region, width, key_width != width ? 1u : 0u, case_pragma_bits(c), loc(c.expr));
        return;
    }

    const CaseStatement::ItemGroup& item = c.items[k];

    // The labels case_dedup left.
    std::vector<const Expression*> labels;
    labels.reserve(item.expressions.size());
    for (size_t j = 0; j < item.expressions.size(); j++) {
        if (keep[k][j]) {
            labels.push_back(item.expressions[j]);
        }
    }
    if (labels.empty()) {
        // No surviving label (empty group, or every label deduped away): the
        // body is unreachable, so continue the chain in the current region.
        lower_case_item(c, k + 1, sel, cmp, ty, is_signed, width, key_width, keep, astCtx, report_viol, b);
        return;
    }

    const ir::Index pred = match_any(
      labels,
      [&](const Expression& e) {
          return b.binary(cmp, sel, b.convert(lower_expr(e, b), ty, is_signed, loc(e)), loc(e));
      },
      /*stop_at_match=*/true,
      b);

    b.open_region();
    lower_stmt(*item.stmt, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    lower_case_item(c, k + 1, sel, cmp, ty, is_signed, width, key_width, keep, astCtx, report_viol, b);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(pred, then_region, else_region, loc(*item.stmt));
}

// `break` terminates the innermost enclosing loop (LRM 12.8). Inside a
// randsequence production code block with no loop around it, 18.17.6 makes it
// terminate the whole randsequence instead: raise the production's abort flag
// and return, which the caller observes after its call and repeats, all the
// way out of the block. The backend's Break arm assumes an enclosing loop and
// indexes loop_targets_.back() unconditionally, so this must never reach it.
void Lowerer::lower_break(const Statement& stmt, hir::Builder& b) {
    const ir::SourceLoc l = loc(stmt);
    if (loop_.depth == 0 && fn_ctx_ != nullptr && fn_ctx_->in_randseq) {
        const ir::Ref   bit1 = make_int_type(1, false);
        const ir::Place dst  = b.local(fn_ctx_->randseq_abort, bit1, l);
        const ir::Index yes  = b.constant(module_.pool.put_int(bit1, 1), l);
        b.assign(dst, yes, l);
        sync_capture_boxes(b, l, false);
        b.ret_void(l);
        return;
    }
    if (loop_.exit_flag.has_value()) {
        const ir::Ref bit1 = make_int_type(1, false);
        b.assign(loop_.exit_flag->lv(b, l), b.constant(module_.pool.put_int(bit1, 1), l), l);
    }
    b.break_(l);
}

void Lowerer::lower_return(const ReturnStatement& r, hir::Builder& b) {
    if (fn_ctx_ == nullptr) {
        illegal(E(241),
                "a return statement is used outside a subroutine (LRM 12.8: \"The return statement can only be "
                "used in a subroutine.\")");
    }
    const ir::SourceLoc l = loc(r);
    if (fn_ctx_->in_randseq) {
        // Inside a production, `return` aborts THIS production and generation
        // continues with the next (LRM 18.17.6) -- which is exactly returning
        // from the production's own function. `return expr` first stores the
        // value into the result output formal (18.17.7); slang bound the
        // expression against the production's declared return type, so no
        // further conversion is implied beyond the width coercion below.
        if (r.expr != nullptr) {
            if (!fn_ctx_->randseq_has_result) {
                // slang emits MissingReturnValueProd for the converse; this
                // direction it leaves to the return type, which is void here.
                illegal(E(242),
                        "a return with a value in a void randsequence production (LRM 13.2: \"a task or void "
                        "function shall not return a value\")");
            }
            const ir::Place slot = b.local(fn_ctx_->randseq_result, fn_ctx_->randseq_result_ty, l);
            if (is_handle_ref(fn_ctx_->randseq_result_ty)) {
                // A queue / dynamic array / associative array result: the same
                // deep-copy rules a whole-container assignment applies, reached
                // without an AssignmentExpression.
                static_cast<void>(emit_container_store(Dest::New, slot, fn_ctx_->randseq_result_ty, *r.expr, b, l));
            } else if (is_agg_abi_ref(fn_ctx_->randseq_result_ty)) {
                emit_agg_store(Dest::New, slot, fn_ctx_->randseq_result_ty, unwrap_conversion(*r.expr), b, l);
            } else if (is_string_ref(fn_ctx_->randseq_result_ty)) {
                b.assign(slot, lower_expr(*r.expr, b), l);
            } else {
                b.assign(slot, coerce(lower_expr(*r.expr, b), *r.expr->type, fn_ctx_->randseq_result_ty, b, l), l);
            }
        }
        if (fn_ctx_->randseq_has_stop) {
            // In a `rand join` operand's step body the function IS one unit, so
            // returning from it only ends that unit. Tell the driver the whole
            // production aborted, so it stops advancing this sequence.
            const ir::Ref   bit1 = make_int_type(1, false);
            const ir::Place dst  = b.local(fn_ctx_->randseq_stop, bit1, l);
            const ir::Index yes  = b.constant(module_.pool.put_int(bit1, 1), l);
            b.assign(dst, yes, l);
        }
        sync_capture_boxes(b, l, false);
        b.ret_void(l);
        return;
    }
    if (r.expr != nullptr) {
        if (!fn_ctx_->has_ret_local) {
            illegal(E(242),
                    "a return with a value in a void function or a task (LRM 13.2: \"a task or void function "
                    "shall not return a value\")");
        }
        // An aggregate / whole-array result's Ret operand is the returned
        // object's lvalue (the backend copies its storage out through the
        // return out-param).
        if (is_agg_abi_ref(fn_ctx_->ret_type)) {
            const ir::Place operand = agg_return_operand(unwrap_conversion(*r.expr), b, l);
            sync_capture_boxes(b, l, false);
            sync_formal_mirrors(b, l);
            b.ret(operand, l);
            return;
        }
        // A dynamic-array result is returned as its handle lvalue; the backend
        // copies it, or moves it where nothing reads it again, into the caller's
        // result handle (LRM 13.4 value return).
        if (is_handle_ref(fn_ctx_->ret_type)) {
            const ir::Place operand = lower_lvalue(*r.expr, b, Access::Read);
            sync_capture_boxes(b, l, false);
            sync_formal_mirrors(b, l);
            b.ret(operand, l);
            return;
        }
        // A string result needs no width resize (slang already converted).
        const ir::Index v = lower_expr(*r.expr, b);
        const ir::Index operand =
          is_string_ref(fn_ctx_->ret_type) ? v : coerce(v, *r.expr->type, fn_ctx_->ret_type, b, l);
        sync_capture_boxes(b, l, false);
        sync_formal_mirrors(b, l);
        b.ret(operand, l);
    } else if (fn_ctx_->has_ret_local) {
        // `return;` in a non-void function yields the current function-var value.
        sync_capture_boxes(b, l, true);
        const ir::Place   rv      = implicit_return_ref(*fn_ctx_, l, b);
        const ir::Operand operand = read(rv, fn_ctx_->ret_type, b, l);
        sync_formal_mirrors(b, l);
        b.ret(operand, l);
    } else {
        sync_capture_boxes(b, l, false);
        sync_formal_mirrors(b, l);
        b.ret_void(l);
    }
}

} // namespace clotho::lower
