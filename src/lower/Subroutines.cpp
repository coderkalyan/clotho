// Subroutines: calls, argument passing, capture boxes, task and function bodies, and DPI.

#include "lower/Lowerer.h"

#include <algorithm>

namespace clotho::lower {

namespace {
// The functions of svdpi.h (LRM Annex I) but for its deprecated ones, whether or not
// Clotho provides them.
constexpr std::string_view kSvdpiFunctions[] = {
    "svDpiVersion",
    "svGetBitselBit",
    "svGetBitselLogic",
    "svPutBitselBit",
    "svPutBitselLogic",
    "svGetPartselBit",
    "svGetPartselLogic",
    "svPutPartselBit",
    "svPutPartselLogic",
    "svLeft",
    "svRight",
    "svLow",
    "svHigh",
    "svIncrement",
    "svSize",
    "svDimensions",
    "svGetArrayPtr",
    "svSizeOfArray",
    "svGetArrElemPtr",
    "svGetArrElemPtr1",
    "svGetArrElemPtr2",
    "svGetArrElemPtr3",
    "svPutBitArrElemVecVal",
    "svPutBitArrElem1VecVal",
    "svPutBitArrElem2VecVal",
    "svPutBitArrElem3VecVal",
    "svPutLogicArrElemVecVal",
    "svPutLogicArrElem1VecVal",
    "svPutLogicArrElem2VecVal",
    "svPutLogicArrElem3VecVal",
    "svGetBitArrElemVecVal",
    "svGetBitArrElem1VecVal",
    "svGetBitArrElem2VecVal",
    "svGetBitArrElem3VecVal",
    "svGetLogicArrElemVecVal",
    "svGetLogicArrElem1VecVal",
    "svGetLogicArrElem2VecVal",
    "svGetLogicArrElem3VecVal",
    "svGetBitArrElem",
    "svGetBitArrElem1",
    "svGetBitArrElem2",
    "svGetBitArrElem3",
    "svGetLogicArrElem",
    "svGetLogicArrElem1",
    "svGetLogicArrElem2",
    "svGetLogicArrElem3",
    "svPutLogicArrElem",
    "svPutLogicArrElem1",
    "svPutLogicArrElem2",
    "svPutLogicArrElem3",
    "svPutBitArrElem",
    "svPutBitArrElem1",
    "svPutBitArrElem2",
    "svPutBitArrElem3",
    "svGetScope",
    "svSetScope",
    "svGetNameFromScope",
    "svGetScopeFromName",
    "svPutUserData",
    "svGetUserData",
    "svGetCallerInfo",
    "svIsDisabledState",
    "svAckDisabledState",
    "svGetTime",
    "svGetTimeUnit",
    "svGetTimePrecision",
};

// The functions of the runtime's C API (src/runtime/CApi.def).
constexpr std::string_view kCApi[] = {
#define CLOTHO_C_API(name) #name,
#include "runtime/CApi.def"
#undef CLOTHO_C_API
};
} // namespace

void Lowerer::lower_call(const CallExpression& call, hir::Builder& b) {
    if (!call.isSystemCall()) {
        // A user subroutine invoked as a statement: a function (void, or a
        // non-void whose result is discarded) or a task enable. Lower for side
        // effects; lower_user_call routes a task to lower_task_call.
        lower_user_call(call, b);
        return;
    }
    const std::string_view name = call.getSubroutineName();
    // A randomization system call as a statement: `obj.randomize();` with the
    // result discarded, and the task forms of rand_mode / constraint_mode. Asked
    // first, as lower_sysfunc asks it, since its receiver may be a container.
    if (name == "randomize" || name == "rand_mode" || name == "constraint_mode") {
        lower_sysfunc(call, b);
        return;
    }
    // A string method used as a statement (s.putc(i, c); the others are
    // legal-but-pointless): lower for its effect, discard the value.
    if (!name.empty() && name[0] != '$' && !call.arguments().empty() && is_string_expr(*call.arguments()[0])) {
        lower_string_method(name, call, b);
        return;
    }
    // A container method as a statement (arr.delete(), push/pop/insert, a
    // manipulation method whose result is unused): lower for effect, discard
    // the value.
    if (lower_container_method(call, b, loc(call))) {
        return;
    }
    if (const char rx = display_radix(name, "$display")) {
        lower_display(call, /*newline=*/true, b, rx);
        return;
    }
    if (const char rx = display_radix(name, "$write")) {
        lower_display(call, /*newline=*/false, b, rx);
        return;
    }
    if (const char rx = display_radix(name, "$strobe")) {
        lower_strobe(call, b, rx, /*fd_arg=*/false);
        return;
    }
    if (const char rx = display_radix(name, "$fstrobe")) {
        lower_strobe(call, b, rx, /*fd_arg=*/true);
        return;
    }
    if (const char rx = display_radix(name, "$monitor")) {
        lower_monitor(call, b, rx, /*fd_arg=*/false);
        return;
    }
    if (const char rx = display_radix(name, "$fmonitor")) {
        lower_monitor(call, b, rx, /*fd_arg=*/true);
        return;
    }
    if (name == "$monitoron" || name == "$monitoroff") {
        b.monitor_enable(name == "$monitoron", loc(call));
        return;
    }
    if (const char rx = display_radix(name, "$fdisplay")) {
        lower_fdisplay(call, /*newline=*/true, b, rx);
        return;
    }
    if (const char rx = display_radix(name, "$fwrite")) {
        lower_fdisplay(call, /*newline=*/false, b, rx);
        return;
    }
    if (const char rx = display_radix(name, "$swrite")) {
        lower_sformat(call, /*is_sformat=*/false, b, rx);
        return;
    }
    if (name == "$sformat") {
        lower_sformat(call, /*is_sformat=*/true, b);
        return;
    }
    if (name == "$fclose") {
        if (call.arguments().size() != 1) {
            illegal(E(243), "$fclose requires a single file-descriptor argument (LRM 21.3.1, Syntax 21-4)");
        }
        b.fclose(lower_expr(*call.arguments()[0], b), loc(call));
        return;
    }
    if (name == "$fgets" || name == "$fgetc" || name == "$ungetc" || name == "$feof" || name == "$ftell" ||
        name == "$fseek" || name == "$rewind" || name == "$ferror" || name == "$fscanf" || name == "$sscanf" ||
        name == "$fread" || name == "$test$plusargs" || name == "$value$plusargs") {
        // File read / positioning / error / scan functions, and plusargs,
        // used in statement position: lower for the side effect (file
        // position, write-back) and drop the result.
        lower_sysfunc(call, b);
        return;
    }
    if (name == "$system") {
        // Task form: run the command, discard the return value.
        lower_system_call(call, b);
        return;
    }
    if (name == "$finish" || name == "$stop") {
        // Both end the simulation and exit. LRM §20.2 defines $stop as
        // suspending the run (vs $finish exiting to the OS) and mandates no
        // interactive mode; Clotho cannot resume a suspended run, so a
        // suspend-forever equals exit. The two differ in the banner's task name
        // and in a final procedure, where only $finish ends the simulation at
        // once (9.2.3) and keeps the other final procedures from running.
        //
        // The optional 0/1/2 argument selects the exit-message verbosity
        // (LRM Table 20-1). The runtime prints the banner (time + location) for
        // level >= 1. A constant is folded. Any other argument is read at run
        // time: 0 and 2 select their levels, and every other value, x included,
        // selects 1 (docs/LRM_NOTES.md, note 248).
        const std::string banner = finish_banner(call, name);
        const bool        stop   = name == "$stop";
        if (call.arguments().empty()) {
            b.finish(banner, 1, loc(call), stop);
            return;
        }
        const Expression&          arg = *call.arguments()[0];
        const slang::ConstantValue cv  = fold_const(arg, Fold::Required);
        if (cv.isInteger()) {
            b.finish(banner, cv.integer().as<uint32_t>().value_or(1), loc(call), stop);
            return;
        }
        const ir::SourceLoc l = loc(call);
        if (!arg.type->isIntegral()) {
            b.finish(banner, 1, l, stop);
            return;
        }
        // Compared at 64 bits or wider, so no value truncates onto 0 or 2. A 4-state level
        // keeps its x bits, and a branch on an x result takes the else path.
        const ir::Ref wide = make_int_type(std::max<uint32_t>(64, arg.type->getBitWidth()), arg.type->isFourState());
        const ir::Index level = coerce(lower_expr(arg, b), *arg.type, wide, b, l);
        const auto      is = [&](uint64_t k) { return b.binary(hir::Inst::Tag::Eq, level, iconst(wide, k, b, l), l); };
        b.open_region();
        b.finish(banner, 0, l, stop);
        const ir::ExtraSlice zero = b.close_region();
        b.open_region();
        b.open_region();
        b.finish(banner, 2, l, stop);
        const ir::ExtraSlice two = b.close_region();
        b.open_region();
        b.finish(banner, 1, l, stop);
        const ir::ExtraSlice one = b.close_region();
        b.cond(is(2), two, one, l);
        const ir::ExtraSlice other = b.close_region();
        b.cond(is(0), zero, other, l);
        return;
    }
    if (name == "$info" || name == "$warning" || name == "$error" || name == "$fatal") {
        lower_severity_task(call, name, b);
        return;
    }
    if (name == "$fflush") {
        // No-argument form flushes every open stream; descriptor 0 names none (LRM 21.3.6).
        if (call.arguments().empty()) {
            const ir::Ref u32 = make_int_type(32, false);
            b.fflush(b.constant(module_.pool.put_int(u32, 0), loc(call)), /*has_arg=*/0, loc(call));
        } else {
            b.fflush(lower_expr(*call.arguments()[0], b), /*has_arg=*/1, loc(call));
        }
        return;
    }
    if (name == "$printtimescale") {
        lower_printtimescale(call, b);
        return;
    }
    if (name == "$timeformat") {
        lower_timeformat(call, b);
        return;
    }
    if (name == "$readmemh" || name == "$readmemb") {
        lower_readmem(call, name == "$readmemh", /*write=*/false, b);
        return;
    }
    if (name == "$writememh" || name == "$writememb") {
        lower_readmem(call, name == "$writememh", /*write=*/true, b);
        return;
    }
    if (name == "$dumpfile") {
        // $dumpfile(name) (LRM §21.7.1.1): set the output path. Without one, the
        // path is "dump.vcd", the default the clause gives. Record the call text
        // as written for the $version section (LRM §21.7.2.3).
        if (call.arguments().size() > 1) {
            illegal(E(244), "$dumpfile takes at most one filename argument (LRM 21.7.1.1, Syntax 21-14)");
        }
        std::string call_text = "$dumpfile";
        if (call.syntax != nullptr) {
            call_text        = call.syntax->toString();
            const auto first = call_text.find_first_not_of(" \t\r\n");
            if (first != std::string::npos) {
                call_text.erase(0, first);
            }
            const auto last = call_text.find_last_not_of(" \t\r\n");
            if (last != std::string::npos) {
                call_text.erase(last + 1);
            }
            // `$end` would end the section in the middle of the text (LRM 21.7.2.3).
            if (call_text.find("$end") != std::string::npos) {
                call_text.clear();
            }
        }
        const ir::SourceLoc l    = loc(call);
        const ir::Index     text = b.constant(string_value_ref(call_text), l);
        if (call.arguments().empty()) {
            b.dump_file(b.constant(string_value_ref("dump.vcd"), l), text, l);
            return;
        }
        b.dump_file(lower_expr(*call.arguments()[0], b), text, l);
        return;
    }
    if (name == "$dumpvars") {
        lower_dumpvars(call, b);
        return;
    }
    if (name == "$dumpoff") {
        b.dump_control(ir::DumpCtl::Off, loc(call));
        return;
    }
    if (name == "$dumpon") {
        b.dump_control(ir::DumpCtl::On, loc(call));
        return;
    }
    if (name == "$dumpall") {
        b.dump_control(ir::DumpCtl::All, loc(call));
        return;
    }
    if (name == "$dumpflush") {
        b.dump_control(ir::DumpCtl::Flush, loc(call));
        return;
    }
    if (name == "$dumplimit") {
        // $dumplimit(n) (LRM §21.7.1.5): cap the dump file at n bytes.
        if (call.arguments().size() != 1) {
            illegal(E(245), "$dumplimit requires one byte-count argument (LRM 21.7.1.5, Syntax 21-18)");
        }
        b.dump_limit(lower_expr(*call.arguments()[0], b), loc(call));
        return;
    }
    if (name == "$cast") {
        // Task form (LRM 6.24.2): the same conditional assignment, but a failed
        // cast is a run-time error rather than a 0 the caller reads.
        (void)lower_cast(call, b, /*task_form=*/true);
        return;
    }
    if (is_assert_control_task(name)) {
        // LRM 20.12. slang registers all ten names on one AssertControlTask,
        // so the arity and the shape of every argument are already checked.
        lower_assert_control(name, call, b);
        return;
    }
    if (name == "$exit") {
        // LRM 24.7: "Calling $exit from a thread or its descendent thread
        // originating in an initial procedure of a program block shall terminate
        // all initial procedures and their descendent threads within that
        // originating program block. Calling $exit from a thread or its
        // descendent thread that does not originate in an initial procedure in a
        // program shall be ignored, and a warning may be issued to indicate that
        // the call to $exit has been ignored."
        //
        // The clause scopes the effect by the THREAD, not by the lexical site, so
        // only one case is decidable here: a call lexically in a design PROCESS
        // (not inside a program, not inside a subroutine) can only ever be
        // reached by a design thread, so it is the "shall be ignored" arm and
        // nothing is emitted. Every other site emits the op and the backend names
        // the owning program instance from the body the op lands in -- which is
        // what a fork child of a program `initial`, and a subroutine, need.
        if (!in_program_ && fn_ctx_ == nullptr) {
            report(Severity::Warning,
                   W(7),
                   "$exit outside a program block is ignored (LRM 24.7): it terminates the "
                   "`initial` procedures of the program the calling thread originates in, and "
                   "this thread originates in design code",
                   to_source_span(call.sourceRange));
            return;
        }
        b.program_exit(loc(call));
        return;
    }
    if (!call.type->isVoid()) {
        // A system function whose result is discarded (`void'($clog2(n))`, or a
        // bare `$urandom;`, LRM 13.4.1): evaluate it for its side effects and drop
        // the value.
        (void)lower_sysfunc(call, b);
        return;
    }
    unsupported(E(246), "unsupported system task '" + std::string(name) + "'");
}

// The synthetic one-field class a captured automatic of type `inner` lives in
// (docs/design/processes.md). Interned per inner type.
//
// A class and not a new kind of heap cell because a class already is everything a
// box needs: ClassNew allocates it on the GC fast path, its trace map falls out of
// the field table (so a boxed handle is traced precisely and a boxed `int` is
// traced not at all), a handle has reference semantics -- which IS the sharing
// 9.3.2 asks for -- and the place is HandleDeref + MemberSelect 0. It is the shape
// lower_process_class already uses for the PCB handle.
//
// Nothing here is keyed on a slang type: add_class_desc takes a bare Ref, and the
// id is minted straight off the counter without joining the symbol map. A box has
// no methods, is never a base and is never `$cast` to, so its slot table is empty.
ir::Ref Lowerer::box_class_type(ir::Ref inner) {
    return box_class_impl(inner, /*notified=*/false, /*container=*/false);
}

// The notified variant: field 1 is the box's change-notifier event, registered
// with the backend's store path (set_change_notify) exactly like a waited class
// property's notifier, so every store / mutation of the boxed value fires it.
// `container` selects the mutation-fired flavour (a queue / dynamic / assoc
// array's value is its contents, so there is no old -> new word to classify).
ir::Ref Lowerer::box_class_type_notified(ir::Ref inner, bool container) {
    return box_class_impl(inner, /*notified=*/true, container);
}

ir::Ref Lowerer::box_class_impl(ir::Ref inner, bool notified, bool container) {
    auto& interned = notified ? box_class_notified_ : box_class_;
    if (const auto it = interned.find(inner); it != interned.end()) {
        return it->second;
    }
    const uint32_t fid = module_.pool.reserve_struct_fields();
    ir::Type       t;
    t.kind      = ir::Type::Kind::Class;
    t.fields_id = fid;
    t.element   = ir::Ref::Invalid;
    const ir::Ref ref = module_.pool.put(ir::Item{ t });
    // Named, like the `$capture` field it holds, so the IR dump reads
    // `class $capture` rather than a bare Ref. A design that boxes two different
    // types mints two of these, and the printer then qualifies both labels with
    // their Ref (see InternPool::class_label).
    module_.pool.set_class_name(ref, kCaptureBoxField);
    std::vector<ir::FieldRow> fields;
    fields.push_back({ kCaptureBoxField, inner, 0 });
    if (notified) {
        fields.push_back({ kCaptureBoxChg, module_.pool.event_type, 1 });
        // Any-change only: `wait` re-tests its condition on every wake (LRM
        // 9.4.3), and `@` on a captured automatic is not routed here.
        module_.set_change_notify(ref, 0, ir::Edge::Any, 1, container);
        notified_box_refs_.insert(static_cast<uint32_t>(ref));
    }
    module_.pool.set_struct_fields(fid, std::move(fields));
    module_.add_class_desc({ .class_ref = ref,
                             .slots     = {},
                             .type_id   = class_ids_->next++,
                             .name      = {},
                             .decl_id   = class_ids_->next_decl++,
                             .ifaces    = {} });
    interned.emplace(inner, ref);
    return ref;
}

// The box class for one captured symbol: the notified variant iff some `wait`
// condition in the design reads the symbol AND its type can carry a notifier.
// The design-wide pre-pass and the wait lowering MUST agree on notifiability,
// so both go through box_can_notify; a waited symbol of a type that cannot
// notify gets the plain box here and lower_wait_stmt refuses it by name.
ir::Ref Lowerer::box_class_for(const ValueSymbol& vs, ir::Ref inner) {
    if (waited_props_ == nullptr || !waited_props_->waits_local(vs)) {
        return box_class_type(inner);
    }
    const slang::ast::Type& ct = vs.getType().getCanonicalType();
    if (!box_can_notify(ct)) {
        return box_class_type(inner);
    }
    return box_class_type_notified(inner, is_notified_container(ct));
}

// Whether `cls` is a notified box class, i.e. carries the `$chg.$capture`
// field at index 1. Read by the wait lowering to build the park edge.
bool Lowerer::box_is_notified(ir::Ref cls) const {
    return notified_box_refs_.contains(static_cast<uint32_t>(cls));
}

// The lvalue of a box's single field, given the box HANDLE as a value. Split out
// because a box's home is a frame slot for a captured automatic and a design-state
// signal for a fork-scope declaration in a process body (proc_fork_boxes_).
ir::Place Lowerer::box_field_lvalue(ir::Index handle, ir::Ref cls, hir::Builder& b, ir::SourceLoc l) {
    return b.member_select(b.handle_deref(handle, cls, l), 0, cls, l);
}

// The lvalue of a boxed local: dereference the handle in its frame slot and select
// the single field. Re-emitted per access, like every other place.
ir::Place Lowerer::boxed_lvalue(const FnCtx::Boxed& bx, hir::Builder& b, ir::SourceLoc l) {
    return box_field_lvalue(b.load(b.local(bx.local, bx.cls, l), l), bx.cls, b, l);
}

// Whether `vs` resolves through a capture box at this point in lowering: a
// boxed automatic of the current frame (a fork child's capture formal included)
// or a fork-scope declaration of a fork in a PROCESS body. Same precedence as
// value_lvalue's, so the wait lowering and the access path answer identically.
bool Lowerer::is_boxed_symbol(const ValueSymbol& vs) const {
    if (fn_ctx_ != nullptr && fn_ctx_->boxed.contains(&vs)) {
        return true;
    }
    return proc_fork_boxes_.contains(&vs);
}

// The loaded event handle of a boxed local's change notifier (box field 1),
// for a `wait` edge. The box handle is loaded HERE, inside the wait loop's
// body, so a re-entered fork that re-boxes is re-read on every pass.
ir::Index Lowerer::boxed_notifier_handle(const ValueSymbol& vs, hir::Builder& b, ir::SourceLoc l) {
    ir::Index handle{};
    ir::Ref   cls = ir::Ref::Invalid;
    if (fn_ctx_ != nullptr) {
        if (const auto bx = fn_ctx_->boxed.find(&vs); bx != fn_ctx_->boxed.end()) {
            handle = b.load(b.local(bx->second.local, bx->second.cls, l), l);
            cls    = bx->second.cls;
        }
    }
    if (cls == ir::Ref::Invalid) {
        const auto fb = proc_fork_boxes_.find(&vs);
        if (fb == proc_fork_boxes_.end()) {
            internal_error("internal: no capture box for waited automatic '" + std::string(vs.name) + "'");
        }
        handle = b.load(b.signal(fb->second.sig, l), l);
        cls    = fb->second.cls;
    }
    if (!box_is_notified(cls)) {
        // The pre-pass and box_class_for read the same resolver, so a plain box
        // here means the two disagreed -- a lowering bug, not a design refusal.
        internal_error("internal: waited automatic '" + std::string(vs.name) + "' was boxed without a change notifier");
    }
    return b.load(b.member_select(b.handle_deref(handle, cls, l), 1, cls, l), l);
}

// The enclosing method's `this` handle, as a value. One helper rather than four
// copies of the load, because `this` is now a capturable automatic like any other:
// when a fork child reads a class property of the enclosing method, `this` is boxed
// and the handle has to be read out of the box.
ir::Index Lowerer::this_handle(hir::Builder& b, ir::SourceLoc l) {
    if (fn_ctx_->this_var != nullptr) {
        if (const auto bx = fn_ctx_->boxed.find(fn_ctx_->this_var); bx != fn_ctx_->boxed.end()) {
            return b.load(boxed_lvalue(bx->second, b, l), l);
        }
    }
    return b.load(b.local(fn_ctx_->this_local, fn_ctx_->this_class, l), l);
}

// Find what the body's fork children reference, and box the formals among it, before
// the body is lowered (docs/design/processes.md).
//
// A formal and `this` are one variable for the activation, so each gets its box
// here, at entry: one ClassNew per boxed formal per activation, paid only by a body
// that spawns a child touching it. A boxed formal keeps its localmap entry, the
// ABI's copy-in slot (formal k == Local k); value_lvalue consults `boxed` first, so
// that slot is read once, below. An automatic the body declares is boxed where it is
// declared instead (box_if_captured). The implicit return variable (LRM 13.4.1) is
// one variable for the activation too, and is boxed here when it lives in the frame.
void Lowerer::install_capture_boxes(const SubroutineSymbol& sub, const Statement& body, hir::Builder& b) {
    BoxCandidateScan scan;
    body.visit(scan);
    if (scan.candidates.empty() && !scan.implicit_this) {
        // `implicit_this` on its own is enough: a child whose only reference to the
        // enclosing activation is a BARE METHOD CALL (`bump();`) names no value
        // symbol at all, so `candidates` is empty while `this` still has to travel.
        return;
    }
    const ir::SourceLoc l = to_source_loc(sub.location);
    // In declaration order: a stable order keeps the emitted IR deterministic.
    // TODO(#175): a static subroutine's formals are statically
    // allocated and shared by every use (LRM 13.3.1, 13.4.2), which a per-activation
    // box contradicts; main does not keep them between calls either. Refused, as
    // before, until they have static storage.
    const bool is_static = sub.defaultLifetime == slang::ast::VariableLifetime::Static;
    for (const FormalArgumentSymbol* fa : sub.getArguments()) {
        if (scan.candidates.contains(fa)) {
            if (is_static && fa->direction != slang::ast::ArgumentDirection::In &&
                fa->direction != slang::ast::ArgumentDirection::Ref) {
                unsupported(E(247),
                            "a fork child that uses the output or inout formal '" + std::string(fa->name) +
                              "' of a static subroutine is not supported: static formals are not yet statically "
                              "allocated");
            }
            box_formal_capture(*fa, b, l);
        }
    }
    if (sub.returnValVar != nullptr && scan.candidates.contains(sub.returnValVar) &&
        fn_ctx_->localmap.contains(sub.returnValVar)) {
        box_one_capture(*sub.returnValVar, b, l);
        fn_ctx_->boxed_return_var = sub.returnValVar;
    }
    // `this` last, and only if a child needs it. It is an ordinary automatic of
    // this frame -- slang makes it a VariableSymbol with Automatic lifetime -- but
    // it is not in getArguments(). splice_this already gave it Local 0 and the
    // backend's prologue fills that slot from argument 0, as for a formal. It is
    // also `const`, so the box's only job is lifetime -- but uniformity is worth
    // more here than saving one indirection in a method that spawns.
    if (sub.thisVar != nullptr && (scan.implicit_this || scan.candidates.contains(sub.thisVar))) {
        box_one_capture(*sub.thisVar, b, l);
    }
    fn_ctx_->fork_refs = std::move(scan.candidates);
}

// The box of a formal: a frame slot holding the handle, a ClassNew into it, and the
// one store that moves the incoming argument into the box.
void Lowerer::box_one_capture(const ValueSymbol& vs, hir::Builder& b, ir::SourceLoc l) {
    if (fn_ctx_->boxed.contains(&vs)) {
        return;
    }
    const ir::Ref  inner = lower_type(vs.getType());
    const ir::Ref  cls   = box_class_for(vs, inner);
    const uint32_t slot  = static_cast<uint32_t>(fn_ctx_->local_types.size());
    fn_ctx_->local_types.push_back(cls);
    const ir::Place dst = b.local(slot, cls, l);
    const ir::Index obj = b.class_new(cls, l);
    b.assign(dst, obj, l);
    // The formal's own Local, which the backend's prologue has filled.
    emit_place_copy(boxed_lvalue({ slot, cls }, b, l), b.local(fn_local(vs), inner, l), inner, b, l);
    fn_ctx_->boxed[&vs] = { slot, cls };
}

// Box a captured formal. An `output` / `inout` formal's copy-out (LRM 13.5) reads its
// frame Local, which does not see writes made through the box, so it is also listed
// for the copy-back every exit runs (sync_capture_boxes). A write a detached child
// makes after the return lands only in the box and is lost: the copy-out happened at
// the return.
void Lowerer::box_formal_capture(const FormalArgumentSymbol& fa, hir::Builder& b, ir::SourceLoc l) {
    if (fa.direction == slang::ast::ArgumentDirection::Ref) {
        refuse_ref_capture(fa);
    }
    box_one_capture(fa, b, l);
    if (fa.direction != slang::ast::ArgumentDirection::In) {
        fn_ctx_->box_copy_back.push_back(&fa);
    }
}

// TODO: capture of a `ref` formal (LRM 9.3.2 allows a `join` child, and any child of a
// `ref static` one, to use it). It aliases the actual, so a box holding a copy would
// lose the writes; it needs a by-reference capture ABI (issue #141). Raised where the
// fork's join kind is not in scope, so the wording names the construct, not a kind.
void Lowerer::refuse_ref_capture(const FormalArgumentSymbol& fa) {
    unsupported(E(248),
                "a fork child that reads the enclosing subroutine's ref argument '" + std::string(fa.name) +
                  "' is not supported");
}

// Copy each boxed `output` / `inout` formal back into the frame Local the backend's
// copy-out reads, and with `with_return_var` the boxed return variable into the Local
// a bare `return;` and the end of the body return. Run before every exit that returns
// to the caller; an exit that returns an expression leaves the return variable alone,
// since that Local may already hold the staged result (agg_return_operand).
void Lowerer::sync_capture_boxes(hir::Builder& b, ir::SourceLoc l, bool with_return_var) {
    if (fn_ctx_ == nullptr) {
        return;
    }
    const auto copy_back = [&](const ValueSymbol& vs) {
        const ir::Ref inner = lower_type(vs.getType());
        emit_place_copy(b.local(fn_local(vs), inner, l), boxed_lvalue(fn_ctx_->boxed.at(&vs), b, l), inner, b, l);
    };
    for (const ValueSymbol* vs : fn_ctx_->box_copy_back) {
        copy_back(*vs);
    }
    if (with_return_var && fn_ctx_->boxed_return_var != nullptr) {
        copy_back(*fn_ctx_->boxed_return_var);
    }
}

// Box an automatic at its declaration if a fork child of the body references it.
// Called wherever execution enters the variable's scope (a declaration statement, a
// `for` or `foreach` header, a pattern that binds it), before its storage is
// declared and its initial value stored.
//
// LRM 6.21: an automatic variable has "the lifetime of the call or block" and is
// "initialized on each entry to the call or block", and "the lifetime of a scope
// enclosing any fork-join block includes the lifetime of the fork-join block". So a
// block entered again while children of its last entry still run has two instances
// of the variable at once, and each child keeps the one it was forked beside:
//
//   for (int i = 0; i < 3; i++) begin
//     automatic int id = i;
//     fork #1 $display(id); join_none
//   end
//
// prints 0, 1 and 2. A static variable is one for the whole run and is not boxed.
void Lowerer::box_if_captured(const VariableSymbol& vs, bool force_frame, hir::Builder& b) {
    if (is_static_local(vs, force_frame)) {
        return;
    }
    const auto& refs = fn_ctx_ != nullptr ? fn_ctx_->fork_refs : proc_fork_refs_;
    if (refs.contains(&vs)) {
        emit_decl_box(vs, b, to_source_loc(vs.location));
    }
}

// Make the box of a captured automatic and store its handle in the variable's home.
// The ClassNew runs on every EXECUTION of the declaration while the home is
// allocated once, at lower time: that split is what gives each entry to the scope
// its own variable, and each fork child the one of the entry that spawned it, since
// a child takes the handle by value when it is spawned (capture_handle).
//
// The handle is stored into its home immediately, before any initializer can
// allocate, so the box is reachable from a GC root for its whole life: a frame slot
// in a subroutine (a conservative pinned frame root) or a design-state signal in a
// process body, where there is no frame (a precise root -- an `initial` block's
// storage is design state, docs/design/garbage-collection.md 5.4).
void Lowerer::emit_decl_box(const VariableSymbol& vs, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref cls = box_class_for(vs, lower_type(vs.getType()));
    if (fn_ctx_ != nullptr) {
        const auto     it   = fn_ctx_->boxed.find(&vs);
        const uint32_t slot = it != fn_ctx_->boxed.end() ? it->second.local
                                                         : static_cast<uint32_t>(fn_ctx_->local_types.size());
        if (it == fn_ctx_->boxed.end()) {
            fn_ctx_->local_types.push_back(cls);
            fn_ctx_->boxed[&vs] = { slot, cls };
        }
        const ir::Place dst = b.local(slot, cls, l);
        const ir::Index obj = b.class_new(cls, l);
        b.assign(dst, obj, l);
        return;
    }
    const auto it = proc_fork_boxes_.find(&vs);
    if (it == proc_fork_boxes_.end()) {
        ir::SignalInfo info;
        info.name = prefix_ + std::string(vs.name) + ".$forkbox";
        info.loc  = to_source_loc(vs.location);
        info.type = cls;
        info.dir  = ir::SignalInfo::Direction::Internal;
        proc_fork_boxes_[&vs] = { register_hidden_signal(std::move(info)), cls };
    }
    const ProcForkBox& pb  = proc_fork_boxes_.at(&vs);
    const ir::Place    dst = b.signal(pb.sig, l);
    const ir::Index    obj = b.class_new(cls, l);
    b.assign(dst, obj, l);
}

// The box handle a fork child's formal takes, by value: an rvalue, so nothing the
// child holds points into the parent's activation (docs/design/processes.md).
ir::Index Lowerer::capture_handle(const ValueSymbol& vs, hir::Builder& b, ir::SourceLoc l) {
    if (fn_ctx_ != nullptr) {
        if (const auto bx = fn_ctx_->boxed.find(&vs); bx != fn_ctx_->boxed.end()) {
            return b.load(b.local(bx->second.local, bx->second.cls, l), l);
        }
    }
    if (const auto fb = proc_fork_boxes_.find(&vs); fb != proc_fork_boxes_.end()) {
        return b.load(b.signal(fb->second.sig, l), l);
    }
    // The two walks that decide captures disagreed, which is a lowering bug rather
    // than a source-level refusal.
    internal_error("internal: a fork child that reads '" + std::string(vs.name) + "' has no capture box");
}

std::vector<const VariableSymbol*> Lowerer::static_locals_of(const SubroutineSymbol& sub) {
    struct Scan : ASTVisitor<Scan, VisitFlags::AllGood> {
        std::vector<const VariableSymbol*> out;
        void handle(const VariableDeclStatement& d) {
            if (d.symbol.lifetime == slang::ast::VariableLifetime::Static) {
                out.push_back(&d.symbol);
            }
            visitDefault(d);
        }
    };
    Scan sc;
    sub.getBody().visit(sc);
    return std::move(sc.out);
}

// An interface instance declares the statics of its subroutines with its other
// signals, in member order, and runs their initializers in its own PreInit
// segment, so the instances of one interface agree on their layout and on their
// start values, also for a subroutine that is called on some of them only. The
// body, when it is built, finds them already declared.
void Lowerer::declare_interface_statics(const SubroutineSymbol& sub, bool collect) {
    const std::vector<const VariableSymbol*> statics = static_locals_of(sub);
    if (collect) {
        FnCtx ctx;
        ctx.name_prefix = std::string(sub.name) + ".";
        const FnScope fn_scope(*this, &ctx);
        for (const FormalArgumentSymbol* fa : sub.getArguments()) {
            (void)declare_static_formal(sub, *fa);
        }
        for (const VariableSymbol* vs : statics) {
            (void)declare_static_local(*vs);
        }
        if (sub.returnValVar != nullptr && sub.defaultLifetime == slang::ast::VariableLifetime::Static &&
            (static_return_dumped(sub) || static_return_needs_storage(sub))) {
            (void)declare_static_return(sub);
        }
        return;
    }
    for (const VariableSymbol* vs : statics) {
        ensure_static_init(*vs, sigmap_.at(vs));
    }
}

// A static local of a class method is a variable of the class, one per class and
// specialization, not per object (LRM 6.21, 8.25), and reachable by hierarchical
// name from a sibling method (13.4.1: `visit.cr`). So it is declared wherever it is
// first needed, not at its declaration statement: by such a name, which may be
// lowered before the method's body or with no call of the method at all, and for an
// initialized one by its class's time-zero pass (init_static_props_of), so its
// initializer runs once before any process (6.8) whether or not anything calls the
// method (ensure_static_init).
//
// Deliberate reading: 23.6 says objects declared in automatic tasks and functions
// cannot be reached by hierarchical name, and class methods are automatic (6.21);
// 6.21 says "It is permissible to hierarchically reference any static variable
// unless the variable is declared inside an unnamed block. This includes static
// variables declared inside automatic tasks and functions." This follows the
// specific sentence of 6.21, as slang does; slang itself rejects a hierarchical
// name of an automatic local.
ir::Signal Lowerer::declare_method_static(const SubroutineSymbol& sub, const VariableSymbol& vs) {
    if (const auto it = sigmap_.find(&vs); it != sigmap_.end()) {
        return it->second;
    }
    if (globals_ != nullptr && this != globals_ && is_global_subroutine(sub)) {
        // The globals Lowerer builds the method's body (function_id), so the static is
        // its signal.
        const Restore<const Scope*> scope(globals_->scope_, sub.getParentScope());
        const ir::Signal            sig = globals_->declare_method_static(sub, vs);
        sigmap_.emplace(&vs, sig);
        return sig;
    }
    const Restore<const Scope*> scope(scope_, sub.getParentScope());
    FnCtx                       ctx;
    ctx.name_prefix = std::string(sub.name) + ".";
    const FnScope fn_scope(*this, &ctx);
    return declare_static_local(vs);
}

// True for a scope that depends on no module instance: inside a package or
// `$unit`, so it has no instance multiplicity (LRM 8.9, 6.21: one static property,
// one set of function statics). A class declared in a module is not, and neither
// is a `$unit` or package generic specialized with one (enclosing_instance_scope).
bool Lowerer::is_global_scope(const Scope* s) {
    return s != nullptr && enclosing_instance_scope(s) == nullptr;
}

// True for a subroutine declared directly in a package or `$unit` scope, or in a
// class declared there that is not specialized with a module's own type: its
// static storage has no instance multiplicity (LRM 8.9, 6.21), as for a variable.
bool Lowerer::is_global_subroutine(const SubroutineSymbol& sub) {
    return is_global_scope(sub.getParentScope());
}

// Resolve a subroutine (function or task) to a FunctionId, lowering its body
// on first reference. The id is reserved before the body is built so a
// recursive call resolves it. A package/$unit-scope subroutine has no
// instance multiplicity (LRM 6.8): delegate its whole lowering to the
// shared globals_ Lowerer instead of duplicating it (and any static
// local's storage) per top instance.
// The DPI-C C type of a formal / return type (LRM 35.5.6): a by-value scalar
// for the small named types, else the by-pointer chunk-array form (BitVec /
// LogicVec) for a packed vector. nullopt for a type Clotho does not marshal
// (string, chandle, open array, unpacked aggregate) — the caller loud-fails
// those. Never returns Void.
std::optional<ir::DpiCType> Lowerer::dpi_ctype(const slang::ast::Type& type) {
    const slang::ast::Type& ct = type.getCanonicalType();
    if (ct.isFloating()) {
        return ct.as<slang::ast::FloatingType>().floatKind == slang::ast::FloatingType::ShortReal
                 ? ir::DpiCType::Shortreal
                 : ir::DpiCType::Real;
    }
    if (ct.isPredefinedInteger()) {
        switch (ct.as<slang::ast::PredefinedIntegerType>().integerKind) {
            case slang::ast::PredefinedIntegerType::Byte:
                return ir::DpiCType::Byte;
            case slang::ast::PredefinedIntegerType::ShortInt:
                return ir::DpiCType::Shortint;
            case slang::ast::PredefinedIntegerType::Int:
                return ir::DpiCType::Int;
            case slang::ast::PredefinedIntegerType::LongInt:
                return ir::DpiCType::Longint;
            default:
                // `integer` (4-state 32) / `time` (2-state 64): the vec form.
                return ct.isFourState() ? ir::DpiCType::LogicVec : ir::DpiCType::BitVec;
        }
    }
    if (ct.isScalar()) {
        return ct.isFourState() ? ir::DpiCType::LogicScalar : ir::DpiCType::BitScalar;
    }
    if (ct.isCHandle()) {
        return ir::DpiCType::Chandle; // opaque void*
    }
    if (ct.isString()) {
        return ir::DpiCType::String; // char*
    }
    if (ct.isIntegral()) {
        // A packed vector / packed struct / enum: the svBitVecVal /
        // svLogicVecVal chunk-array form (slang has already checked it is a
        // legal DPI arg type via isValidForDPIArg).
        return ct.isFourState() ? ir::DpiCType::LogicVec : ir::DpiCType::BitVec;
    }
    return std::nullopt; // chandle, string, unpacked array / struct, ...
}

// Whether LRM 35.5.5 allows `type` as the result of an imported or exported function,
// an enumeration counting as its base type (35.5.6).
bool Lowerer::is_dpi_result_type(const slang::ast::Type& type) {
    const slang::ast::Type* ct = &type.getCanonicalType();
    if (ct->kind == SymbolKind::EnumType) {
        ct = &ct->as<slang::ast::EnumType>().baseType.getCanonicalType();
    }
    const auto c = dpi_ctype(*ct);
    return c.has_value() && *c != ir::DpiCType::BitVec && *c != ir::DpiCType::LogicVec;
}

// Whether `type` is an unpacked struct or fixed-size unpacked array built from types
// LRM 35.5.6 permits for a DPI formal.
bool Lowerer::is_dpi_aggregate_type(const slang::ast::Type& type) {
    const auto permitted = [](const slang::ast::Type& t) {
        return dpi_ctype(t).has_value() || is_dpi_aggregate_type(t);
    };
    const slang::ast::Type& ct = type.getCanonicalType();
    if (ct.kind == SymbolKind::FixedSizeUnpackedArrayType) {
        return permitted(ct.as<slang::ast::FixedSizeUnpackedArrayType>().elementType);
    }
    if (ct.kind == SymbolKind::UnpackedStructType) {
        return std::ranges::all_of(ct.as<slang::ast::UnpackedStructType>().fields,
                                   [&](const auto* f) { return permitted(f->getType()); });
    }
    return false;
}

// Lower a DPI-C import (LRM 35) into the reserved slot. There is no IR body:
// the backend emits an external C declaration keyed on the linkage name and
// marshals each scalar argument at the call site (lower_dpi_call). Functions
// and tasks; scalar / packed-vector / chandle / string / 1-D open-array
// formals in every direction -- everything else loud-fails with a TODO (see
// docs/design/dpi-c.md).
void Lowerer::build_dpi_import(const SubroutineSymbol& sub, ir::FunctionId id) {
    const bool is_task = sub.subroutineKind == SubroutineKind::Task;
    // TODO: T2 -- an import task whose C calls an exported task that consumes
    // time. The call site below stays an ordinary plain `Call`, which cannot
    // suspend, so the C frame is not suspendable; the export-task thunk reports
    // a located fatal if the task it drives does not complete in zero time
    // (rt_dpi_export_task_suspended). Lifting that needs the baton-pool stack
    // handoff and a task call site here (docs/design/dpi-c.md, "DPI tasks").
    // `context` (LRM 35.5.3): the call sets the current scope to the one declaring the
    // import (dpi_scope, below) for its duration, so the C sees it through svGetScope and
    // an export several scopes share runs in the right instance (docs/design/dpi-c.md,
    // "Scopes").

    // A DPI import has no body, so slang leaves returnValVar null even for a
    // non-void function; decide void-ness from the declared return type.
    ir::DpiCType ret_ct = ir::DpiCType::Void;
    ir::Ref      ret_ty = module_.pool.void_type;
    if (!sub.getReturnType().isVoid()) {
        const auto c = dpi_ctype(sub.getReturnType());
        if (!c.has_value() || *c == ir::DpiCType::BitVec || *c == ir::DpiCType::LogicVec) {
            // An enumeration over a small type is legal and not marshalled yet.
            if (is_dpi_result_type(sub.getReturnType())) {
                unsupported(E(249),
                            "DPI return type is not a supported scalar type (an enumeration result is not "
                            "marshalled)");
            }
            illegal(E(250),
                    "DPI return type is not a supported scalar type: an imported function result is restricted to "
                    "small values (LRM 35.5.5)");
        }
        ret_ct = *c;
        ret_ty = lower_type(sub.getReturnType());
    }

    std::vector<ir::Ref>      param_types;
    std::vector<ir::ArgDir>   arg_dirs;
    std::vector<ir::DpiCType> arg_cts;
    std::vector<ir::DpiCType> arg_elem_cts;
    for (const FormalArgumentSymbol* fa : sub.getArguments()) {
        if (fa->direction == slang::ast::ArgumentDirection::Ref) {
            // slang rejects this itself (DPIRefArg).
            illegal(E(251),
                    "a DPI import argument cannot be `ref` (LRM 35.5.4: \"The qualifier ref cannot be used in "
                    "import declarations.\")");
        }
        // Open array (LRM 35.5.6.2): an unsized `[]` formal arrives as an
        // svOpenArrayHandle. The element's own DpiCType is recorded separately;
        // the bounds/storage come from the actual at each call.
        if (const auto* oa = fa->getType().getCanonicalType().as_if<slang::ast::DPIOpenArrayType>()) {
            // input / output / inout all supported: the C reads (input/inout) and
            // writes (output/inout) elements through svGet/PutArrElem. The backend
            // marshals in before the call and back out after (or, for a named-
            // scalar zero-copy element, the C writes the design array directly).
            build_dpi_open_array_arg(*oa, to_arg_dir(fa->direction), param_types, arg_dirs, arg_cts, arg_elem_cts);
            continue;
        }
        const auto c = dpi_ctype(fa->getType());
        if (!c.has_value()) {
            // multi-dim open array / unpacked aggregate — deferred.
            unsupported(E(252),
                        "DPI argument type is not supported (scalar, packed vector, "
                        "chandle, string, 1-D open array only; not "
                        "multi-dim-open-array/unpacked)");
        }
        if (*c == ir::DpiCType::String && fa->direction != slang::ast::ArgumentDirection::In) {
            // TODO: output / inout string. The C writes an unbounded NUL-
            // terminated char* back and DPI gives no size contract, so there is
            // no safe fixed buffer.
            unsupported(E(253), "DPI output/inout string arguments are not supported");
        }
        // input / output / inout: the direction drives the C ABI (by value vs
        // by pointer) in declare_dpi_import / lower_dpi_call. build_call_args
        // already makes the caller temp + CopyOutArg for a non-In direction.
        param_types.push_back(lower_type(fa->getType()));
        arg_dirs.push_back(to_arg_dir(fa->direction));
        arg_cts.push_back(*c);
        arg_elem_cts.push_back(ir::DpiCType::Void);
    }

    // The C linkage name is the import's c_identifier, or the SV name when
    // omitted (LRM 35.5.4). slang does not store it on the symbol — read it
    // off the syntax node.
    std::string cid(sub.name);
    if (const auto* syn = sub.getSyntax()) {
        if (const auto* d = syn->as_if<slang::syntax::DPIImportSyntax>()) {
            if (d->c_identifier) {
                cid = std::string(d->c_identifier.valueText());
            }
        }
    }

    // Emit a trivial void Ret so the (never-lowered) Ir is well-formed for the
    // whole-function scans in the backend (nba shadow, ptr-arg signals).
    hir::Builder        b(module_, this);
    const ir::SourceLoc el = to_source_loc(sub.location);
    b.ret_void(el);

    // Mirror param_types into local_types (formal k == Local k), the invariant
    // every whole-function analysis assumes (e.g. compute_may_z joins param_z
    // into local_z). The backend never materializes these — lower_function
    // early-returns for a DPI import — so they are phantom slots.
    std::vector<ir::Ref> local_types = param_types;

    module_.set_function(id,
                         ir::Function{ .name                = std::string(sub.name),
                                       .return_type         = ret_ty,
                                       .param_types         = std::move(param_types),
                                       .arg_dirs            = std::move(arg_dirs),
                                       .is_dpi              = true,
                                       .is_pure             = sub.flags.has(MethodFlags::Pure),
                                       .is_dpi_task         = is_task,
                                       .extern_name         = std::move(cid),
                                       .dpi_arg_ctypes      = std::move(arg_cts),
                                       .dpi_ret_ctype       = ret_ct,
                                       .dpi_arg_elem_ctypes = std::move(arg_elem_cts),
                                       .dpi_context         = sub.flags.has(MethodFlags::DPIContext),
                                       .dpi_scope           = sub.flags.has(MethodFlags::DPIContext)
                                                                ? dpi_scope_text(*sub.getParentScope())
                                                                : std::string(),
                                       .span                = span_of(sub),
                                       .ir                  = b.finish(),
                                       .local_types         = std::move(local_types) });
}

// Classify a 1-D DPI open-array formal (LRM 35.5.6.2). Records DpiCType::OpenArray
// in arg_cts and the element's own DpiCType in arg_elem_cts; param_types gets the
// element's lowered type (a phantom slot — the backend reads the actual's array
// type at each call, but the whole-function scans want a benign non-handle Ref).
// 1-D, with a marshalable element (named scalar / packed bit / packed logic), in
// any direction; everything else loud-fails.
void Lowerer::build_dpi_open_array_arg(const slang::ast::DPIOpenArrayType& oa,
                                       ir::ArgDir                          dir,
                                       std::vector<ir::Ref>&               param_types,
                                       std::vector<ir::ArgDir>&            arg_dirs,
                                       std::vector<ir::DpiCType>&          arg_cts,
                                       std::vector<ir::DpiCType>&          arg_elem_cts) {
    const slang::ast::Type& elem = oa.elementType.getCanonicalType();
    if (elem.isUnpackedArray() || elem.getCanonicalType().as_if<slang::ast::DPIOpenArrayType>()) {
        // TODO: multi-dimensional open array (element itself an array). Deferred —
        // the descriptor + marshal are 1-D only.
        unsupported(E(254), "DPI multi-dimensional open-array arguments are not supported");
    }
    const auto ec = dpi_ctype(elem);
    // V1 elements: the named integers (Byte/Shortint/Int/Longint — zero-copy,
    // Clotho's narrow element storage is already a contiguous C array) and packed
    // bit/logic vectors (marshalled via rt_dpi_pack_arr_*). Scalar bit/logic, real,
    // string, chandle elements are deferred (docs/design/dpi-c.md).
    const bool ok = ec.has_value() &&
                    (*ec == ir::DpiCType::Byte || *ec == ir::DpiCType::Shortint || *ec == ir::DpiCType::Int ||
                     *ec == ir::DpiCType::Longint || *ec == ir::DpiCType::BitVec || *ec == ir::DpiCType::LogicVec);
    if (!ok) {
        unsupported(E(255),
                    "DPI open-array element type is not supported (byte/shortint/int/"
                    "longint or packed bit/logic vector only)");
    }
    // Any element width is supported: <= 64 bits marshals through the
    // autovectorized C runtime (1 word for <= 32, 2 for 33..64), wider elements
    // through inline LLVM IR (native iW/i2W ops) at the call site.
    param_types.push_back(lower_type(elem));
    arg_dirs.push_back(dir);
    arg_cts.push_back(ir::DpiCType::OpenArray);
    arg_elem_cts.push_back(*ec);
}

std::string Lowerer::dpi_scope_text(const Scope& scope) {
    for (const Scope* s = &scope; s != nullptr; s = s->asSymbol().getParentScope()) {
        const Symbol& sym = s->asSymbol();
        switch (sym.kind) {
            case SymbolKind::InstanceBody:
                return plain_generate_path(&scope);
            case SymbolKind::Package:
                return std::string(sym.name);
            case SymbolKind::CompilationUnit:
                return "$unit";
            default:
                break;
        }
    }
    return "$unit";
}

void Lowerer::scan_dpi_exports(const Scope& scope, std::vector<DpiExportDecl>& out) {
    using namespace slang::syntax;
    const SyntaxNode* const syntax = scope.asSymbol().getSyntax();
    if (syntax == nullptr) {
        return;
    }
    // A directive is a member of the scope's syntax, or of a `generate` region in it
    // (a region is transparent). A directive slang rejected names nothing and is skipped:
    // slang has reported it.
    const auto member = [&](const auto& self, const SyntaxNode& node) -> void {
        if (node.kind == SyntaxKind::GenerateRegion) {
            for (const MemberSyntax* m : node.as<GenerateRegionSyntax>().members) {
                self(self, *m);
            }
        } else if (node.kind == SyntaxKind::DPIExport) {
            const auto&            d    = node.as<DPIExportSyntax>();
            const std::string_view name = d.name.valueText();
            const Symbol* const    sym  = name.empty() ? nullptr : scope.find(name);
            if (sym == nullptr || sym->kind != SymbolKind::Subroutine) {
                return;
            }
            const slang::parsing::Token cid = d.c_identifier ? d.c_identifier : d.name;
            out.push_back(DpiExportDecl{ &sym->as<SubroutineSymbol>(), std::string(cid.valueText()), cid.range() });
        }
    };
    switch (syntax->kind) {
        case SyntaxKind::ModuleDeclaration:
        case SyntaxKind::InterfaceDeclaration:
        case SyntaxKind::ProgramDeclaration:
        case SyntaxKind::PackageDeclaration:
            for (const MemberSyntax* m : syntax->as<ModuleDeclarationSyntax>().members) {
                member(member, *m);
            }
            break;
        case SyntaxKind::CompilationUnit:
            for (const MemberSyntax* m : syntax->as<CompilationUnitSyntax>().members) {
                member(member, *m);
            }
            break;
        case SyntaxKind::GenerateBlock:
            for (const MemberSyntax* m : syntax->as<GenerateBlockSyntax>().members) {
                member(member, *m);
            }
            break;
        default:
            member(member, *syntax); // a generate block of one member, not wrapped in begin/end
            break;
    }
}

void Lowerer::collect_dpi_exports(const slang::ast::Compilation& comp, bool collect_globals) {
    std::vector<DpiExportDecl> decls = std::move(dpi_export_decls_);
    dpi_export_decls_.clear();
    if (collect_globals) {
        const auto declare_context_imports = [&](const Scope& s) {
            for (const Symbol& m : s.members()) {
                if (m.kind == SymbolKind::Subroutine) {
                    const auto& sub = m.as<SubroutineSymbol>();
                    if (sub.flags.has(MethodFlags::DPIImport) && sub.flags.has(MethodFlags::DPIContext)) {
                        (void)function_id(sub);
                    }
                }
            }
        };
        for (const slang::ast::PackageSymbol* pkg : comp.getPackages()) {
            scan_dpi_exports(*pkg, decls);
            declare_context_imports(*pkg);
        }
        for (const slang::ast::CompilationUnitSymbol* unit : comp.getCompilationUnits()) {
            scan_dpi_exports(*unit, decls);
            declare_context_imports(*unit);
        }
    }
    // The first export of each c_identifier so far (earlier tops included): every other
    // export of it must agree with it in C signature (LRM 35.5.4), and no scope may
    // export one c_identifier twice (LRM 35.4).
    ankerl::unordered_dense::map<std::string, size_t> first_of;
    for (size_t i = 0; i < module_.dpi_exports.size(); ++i) {
        first_of.try_emplace(module_.dpi_exports[i].extern_name, i);
    }
    std::set<std::pair<std::string, const Scope*>> in_scope;
    for (const DpiExportDecl& d : decls) {
        const SubroutineSymbol& sub     = *d.sub;
        const bool              is_task = sub.subroutineKind == SubroutineKind::Task;
        // The names of svdpi.h and of the C API are the simulator's functions (docs/lrm/1016.md).
        if (std::ranges::find(kSvdpiFunctions, d.cid) != std::end(kSvdpiFunctions) ||
            std::ranges::find(kCApi, d.cid) != std::end(kCApi)) {
            cur_range_ = d.range;
            illegal(E(423),
                    "DPI export c_identifier '" + d.cid +
                      "' is a function of the simulator's C interface, such as one of svdpi.h; export the "
                      "subroutine under another C name (LRM 35.4)");
        }
        // An exported TASK (LRM 35.8) is admitted here and lowers as an ordinary
        // task coroutine; the backend thunk drives it (emit_dpi_export). Only the
        // ZERO-TIME case works: a task that actually suspends is a located
        // runtime fatal, since the C frame that called it cannot be parked.
        // TODO: T2 -- suspension across the C frame (docs/design/dpi-c.md).
        ir::DpiCType ret_ct = ir::DpiCType::Void;
        if (!sub.getReturnType().isVoid()) {
            const auto c = dpi_ctype(sub.getReturnType());
            if (!c.has_value() || *c == ir::DpiCType::BitVec || *c == ir::DpiCType::LogicVec ||
                *c == ir::DpiCType::String) {
                // A string return is deferred (the returned char* would dangle past
                // the thunk).
                if (is_dpi_result_type(sub.getReturnType())) {
                    unsupported(E(256),
                                "DPI export return type is not supported "
                                "(scalar/chandle/real; string return is deferred)");
                }
                illegal(E(257),
                        "DPI export return type is not a small value, to which a function result is restricted "
                        "(LRM 35.5.5)");
            }
            ret_ct = *c;
        }
        std::vector<ir::DpiCType> arg_cts;
        std::vector<ir::ArgDir>   arg_dirs;
        for (const FormalArgumentSymbol* fa : sub.getArguments()) {
            if (fa->direction == slang::ast::ArgumentDirection::Ref) {
                // TODO: LRM 35.5.4 forbids `ref` in import declarations and says
                // nothing about an exported subroutine's formals.
                unsupported(E(258), "a DPI export argument cannot be `ref` (LRM 35.5.6)");
            }
            const auto c = dpi_ctype(fa->getType());
            if (!c.has_value()) {
                if (is_dpi_aggregate_type(fa->getType())) {
                    unsupported(E(259), "DPI export argument type is not supported (unpacked aggregate)");
                }
                illegal(E(260),
                        "DPI export argument type is not a permitted DPI formal type (LRM 35.5.6; an exported "
                        "function cannot have open array or dynamic array formals, LRM 35.5.6.1)");
            }
            if (*c == ir::DpiCType::String && fa->direction != slang::ast::ArgumentDirection::In) {
                // TODO: output / inout string (unbounded C-written char*).
                unsupported(E(253), "DPI export output/inout string arguments are not supported");
            }
            arg_cts.push_back(*c);
            arg_dirs.push_back(to_arg_dir(fa->direction));
        }
        if (!in_scope.emplace(d.cid, sub.getParentScope()).second) {
            illegal(E(261), "DPI export c_identifier '" + d.cid + "' is exported twice from one scope (LRM 35.4)");
        }
        if (const auto it = first_of.find(d.cid); it != first_of.end()) {
            const ir::DpiExport& first = module_.dpi_exports[it->second];
            if (first.is_task != is_task || first.ret_ctype != ret_ct || first.arg_ctypes != arg_cts ||
                first.arg_dirs != arg_dirs) {
                illegal(E(262),
                        "DPI exports of c_identifier '" + d.cid +
                          "' differ in C signature (LRM 35.5.4: all declarations of one c_identifier have "
                          "exactly the same type signature)");
            }
        }
        // function_id force-lowers the SV subroutine: a task takes build_task,
        // so the thunk has a real coroutine ramp to drive.
        const ir::FunctionId id = function_id(sub);
        first_of.try_emplace(d.cid, module_.dpi_exports.size());
        module_.dpi_exports.push_back(ir::DpiExport{ id, d.cid, std::move(arg_cts), std::move(arg_dirs), ret_ct,
                                                     is_task, dpi_scope_text(*sub.getParentScope()) });
    }
    // An exported body built above can lay out a class first, and this runs after
    // the top's own drain.
    drain_pending_bodies();
}

// Point the delay / $time multipliers at `scope`'s effective timescale
// (effective_time_scale, which gives a `$unit` subroutine or class the tool
// default). A `#5` written there means 5 of that scope's time units (LRM
// 3.14.2), so the unit multiplier is unit/tick; a real delay first rounds to
// the scope's precision, hence precision/tick. Both ratios are exact integers:
// the tick is the design-wide GCD of every unit and of every precision that a
// real delay rounds to (design_tick_fs / global_scope_tick_fs), and every
// timescale value is a power of ten. Callers guard on tick_fs_ != 0; unitless
// mode leaves both at 1 and scales nothing.
void Lowerer::apply_time_scale(const Scope& scope) {
    const auto ts   = effective_time_scale(scope, tick_fs_ != 0);
    time_mul_       = ts ? tsv_to_fs(ts->base) / tick_fs_ : 1;
    prec_over_tick_ = ts ? tsv_to_fs(ts->precision) / tick_fs_ : 1;
}

// LRM 25.9. The call names a subroutine of the handle's interface type; which body it runs
// is up to the handle, so the call gets the types of the subroutine here and the bodies
// later (build_vif_targets).
uint32_t Lowerer::vif_method(const CallExpression& call, const SubroutineSymbol& sub) {
    const slang::ast::InstanceBodySymbol* iface = interface_of(sub);
    if (iface == nullptr) {
        internal_error("internal: a subroutine called through a virtual interface is outside an interface body");
    }
    const auto& body = *iface;
    // The handle's record is that of its own instance, which a nested instance's subroutine
    // would be run on (vif_member_signal refuses a member of one for the same reason).
    if (const slang::ast::InstanceBodySymbol* named = vif_named_body(*call.thisClass());
        named != nullptr && !named->hasSameType(body)) {
        unsupported(E(176),
                    "a call of '" + std::string(sub.name) +
                      "' through a virtual interface is not supported: it is a subroutine of interface '" +
                      std::string(body.getDefinition().name) + "' instantiated inside '" +
                      std::string(named->getDefinition().name) + "', a separate instance the handle does not name");
    }
    std::vector<uint32_t> path = member_ordinal_path(sub, body);
    for (uint32_t m = 0; m < vif_defs_->methods.size(); ++m) {
        const VifMethod& known = vif_defs_->methods[m];
        if (known.path == path && known.body->hasSameType(body)) {
            vif_defs_->methods[m].required |= vif_defs_->stub_frames == 0;
            return m;
        }
    }
    const ir::FunctionId id = module_.reserve_function(subroutine_return_type(sub));
    const ir::Owner      glue{ .kind = ir::Owner::Kind::Glue };
    record_function(id, glue, unique_import_name(glue, sub.getHierarchicalPath() + ".vif", ""));
    build_signature_stub(id,
                         sub,
                         std::string(sub.name) + ".vif",
                         std::nullopt,
                         sub.getArguments(),
                         sub.getReturnType(),
                         sub.subroutineKind == SubroutineKind::Task && !sub.flags.has(MethodFlags::DPIImport));
    const auto m = static_cast<uint32_t>(vif_defs_->methods.size());
    vif_defs_->methods.push_back(
      VifMethod{ .body = &body, .path = std::move(path), .signature = id, .required = vif_defs_->stub_frames == 0 });
    module_.vif_methods.emplace_back();
    return m;
}

bool Lowerer::build_vif_target(uint32_t method, const VifInstance& inst) {
    const slang::ast::Symbol* sym  = symbol_at_path(*inst.body, vif_defs_->methods[method].path);
    const std::optional<Home> home = home_of(inst.body);
    if (sym == nullptr || sym->kind != SymbolKind::Subroutine || !home) {
        internal_error("internal: an interface instance lacks a subroutine of its type");
    }
    const Restore<std::string> prefix(prefix_, home->prefix);
    scope_stack_.push_back(home->node);
    bool built = false;
    recover([&] {
        const ir::FunctionId id = function_id(sym->as<SubroutineSymbol>());
        module_.vif_methods[method].push_back(id);
        built = true;
    });
    scope_stack_.pop_back();
    drain_pending_bodies();
    return built;
}

void Lowerer::build_vif_targets(VifDefs& defs) {
    // A body still queued may call through a handle too.
    for (const VifInstance& inst : defs.instances.all()) {
        inst.lowerer->drain_pending_bodies();
    }
    const auto build = [&](uint32_t m) {
        defs.methods[m].built = true;
        for (const VifInstance& inst : defs.instances.all()) {
            // One instance's diagnostic is every instance's.
            if (inst.body->hasSameType(*defs.methods[m].body) && !inst.lowerer->build_vif_target(m, inst)) {
                break;
            }
        }
    };
    // The required targets first: a body is lowered once, by whatever reaches it first,
    // and one that a required target calls must not be stubbed. A body lowered here can
    // call further methods, which append to the list or become required.
    for (bool again = true; again;) {
        again = false;
        for (uint32_t m = 0; m < defs.methods.size(); ++m) {
            if (defs.methods[m].required && !defs.methods[m].built) {
                build(m);
                again = true;
            }
        }
    }
    const Restore<bool> stub(defs.stub_all, true);
    for (uint32_t m = 0; m < defs.methods.size(); ++m) {
        if (!defs.methods[m].built) {
            build(m);
        }
    }
}

// The return type a subroutine's function is reserved with, which is the one its
// body declares: the lowered type of its return variable, void when it has none (a
// task, a void function, a constructor). A DPI import has no return variable, so
// its declared return type decides.
ir::Ref Lowerer::subroutine_return_type(const SubroutineSymbol& sub) {
    if (sub.flags.has(MethodFlags::DPIImport)) {
        return sub.getReturnType().isVoid() ? module_.pool.void_type : lower_type(sub.getReturnType());
    }

    return sub.returnValVar == nullptr ? module_.pool.void_type : lower_type(sub.returnValVar->getType());
}

ir::FunctionId Lowerer::function_id(const SubroutineSymbol& sub) {
    if (globals_ != nullptr && this != globals_ && is_global_subroutine(sub)) {
        const Restore<const Scope*> scope(globals_->scope_, sub.getParentScope());
        // A body this Lowerer may not build yet, because it is laying out a type, the
        // globals Lowerer may not either.
        const Restore<bool> defer(globals_->defer_bodies_, globals_->defer_bodies_ || defer_bodies_);
        return globals_->function_id(sub);
    }

    if (const auto foreign = foreign_->fns.find(&sub); foreign != foreign_->fns.end()) {
        return foreign_function_id(sub, foreign->second);
    }
    const auto cached = fnmap_.find(&sub);
    if (cached != fnmap_.end()) {
        return cached->second;
    }
    if (sub.flags.has(MethodFlags::DPIImport)) {
        const ir::FunctionId id = module_.reserve_function(subroutine_return_type(sub));
        fnmap_[&sub]            = id;
        own_function(id, sub);
        build_dpi_import(sub, id);
        return id;
    }
    // A subroutine of another top that nothing here was told to share would be
    // lowered a second time under this top, with a second copy of its statics
    // (LRM 13.4.2): the call comes from where collect_foreign_calls does not look
    // (a package, a class, a design with one top).
    // TODO: share these too (`$unit` code calling `top.f()`, a method of another
    // top's class).
    if (const InstanceSymbol* owner = owning_top(sub); owner != nullptr && owner != top_inst_) {
        unsupported(E(263),
                    "a call of '" + std::string(sub.name) + "' in top-level module '" + std::string(owner->name) +
                      "' from outside that module is not supported here");
    }
    // No per-formal type guard here: every storage class now passes in every
    // direction. `ref` aliases the actual's live storage through a fat pointer
    // (docs/design/data-model.md); a string or container passes as one handle
    // pointer with a deep copy in and a move / deep copy back; an aggregate passes as one storage pointer.
    // The residual restrictions are per-ACTUAL and live at the call site
    // (build_call_args) or on the formal's own type in build_function.

    const ir::FunctionId id = module_.reserve_function(subroutine_return_type(sub));
    fnmap_[&sub]            = id;
    own_function(id, sub);
    if (defer_bodies_) {
        // Reserved, not built: we are inside lowering a TYPE (compute_vtable), and
        // a body reaches arbitrary code -- another class still laying itself out,
        // a global not yet registered. The id is all the caller needs; the body is
        // built by drain_pending_bodies at the next phase boundary.
        body_pending_.emplace_back(&sub, id);
        return id;
    }
    build_reserved_body(sub, id);
    return id;
}

// Lower one reserved body. The time scale comes from the scope that DECLARES the
// subroutine, not the one that calls it (LRM 3.14.2.3) -- and the same for a
// `$time` read in its body. The body is lowered once and shared by every call
// site (fnmap_), so this is not merely more correct but the only self-consistent
// choice: scaled by the caller, at most one caller could ever be right.
// Scope::getTimeScale walks out to the enclosing module / package / compilation
// unit, so a class method picks up its declaring unit's scale too.
//
// `scope_` follows the declaring scope for the same reason function_id's globals
// delegation sets it: a constant fold inside the body resolves against it, and at
// drain time the scope we were lowering when the body was reserved is long gone.
void Lowerer::build_reserved_body(const SubroutineSymbol& sub, ir::FunctionId id) {
    const DeclScope decl(*this, sub.getParentScope());
    if (sub.subroutineKind == SubroutineKind::Task) {
        build_task(sub, id);
    } else {
        build_function(sub, id);
    }
}

// A subroutine other tops call (ForeignCalls) has one id for every Lowerer. A caller
// lowered before the top that declares it reserves the id and that top fills it; the
// declaring top builds it the first time it needs it, under its own scope, so the
// statics are its instance's whoever calls first.
ir::FunctionId Lowerer::foreign_function_id(const SubroutineSymbol& sub, ForeignCalls::Fn& fn) {
    const bool owner = owning_top(sub) == top_inst_;
    if (!fn.reserved) {
        if (!owner && sub.getReturnType().getCanonicalType().isClass()) {
            // TODO: the reserved type is this Lowerer's class Ref, the body's is the owner's.
            unsupported(E(263),
                        "a call of '" + std::string(sub.name) +
                          "' in a later top-level module, which returns a class handle, is not supported");
        }
        fn.id       = module_.reserve_function(subroutine_return_type(sub));
        fn.reserved = true;
    }
    fnmap_[&sub] = fn.id;
    if (owner && !fn.built) {
        fn.built = true;
        own_function(fn.id, sub);
        build_reserved_body(sub, fn.id);
    }
    return fn.id;
}

void Lowerer::build_foreign_subroutines(const InstanceSymbol& top) {
    for (const SubroutineSymbol* sub : foreign_->order) {
        if (owning_top(*sub) == &top && !foreign_->fns.at(sub).built) {
            (void)function_id(*sub);
        }
    }
}

bool Lowerer::has_pending_bodies() const {
    return !body_pending_.empty() || !rand_pending_.empty() || !copy_pending_.empty();
}

// Build every body reserved but not yet built, until none is left: a body reaches
// classes of its own, whose vtables reserve more. Runs at a phase boundary -- the
// end of each top, and finalize_globals -- which is the whole point, because
// that is where the state a body reads is complete.
//
// The shared globals Lowerer owns package/$unit bodies (function_id delegates
// them), so a top's drain has to reach into it too, and either drain can feed the
// other: a global body lowers a class, whose vtable reserves a method this
// Lowerer owns. Hence the loop rather than two calls.
void Lowerer::drain_pending_bodies() {
    const Restore<bool> immediate(defer_bodies_, false);
    // A body built from here was forced into existence by vtable completeness,
    // not by a call the design executes -- so an unsupported construct inside
    // one becomes a warning plus a run-time fatal stub (build_function /
    // build_task) instead of a whole-design refusal. Eager static class
    // property initialization (LRM 6.21) is what makes this reachable at
    // scale: every factory-registered UVM class now lowers, register layer
    // included, whether or not the design ever calls into it.
    const Restore<bool> stub(stub_unsupported_bodies_, true);
    while (true) {
        if (!body_pending_.empty()) {
            const auto [sub, id] = body_pending_.back();
            body_pending_.pop_back();
            build_reserved_body(*sub, id);
            continue;
        }
        if (!rand_pending_.empty() || !copy_pending_.empty()) {
            drain_class_bodies();
            continue;
        }
        if (globals_ != nullptr && globals_ != this && globals_->has_pending_bodies()) {
            globals_->drain_pending_bodies();
            continue;
        }
        return;
    }
}

// Whether a call's receiver is a virtual interface handle, so the handle picks the instance
// whose body runs.
bool Lowerer::is_vif_call(const CallExpression& call) {
    return call.thisClass() != nullptr &&
           call.thisClass()->type->getCanonicalType().isVirtualInterface();
}

// Map a slang argument direction to the IR direction.
ir::ArgDir Lowerer::to_arg_dir(slang::ast::ArgumentDirection dir) {
    switch (dir) {
        case slang::ast::ArgumentDirection::In:
            return ir::ArgDir::In;
        case slang::ast::ArgumentDirection::Out:
            return ir::ArgDir::Out;
        case slang::ast::ArgumentDirection::InOut:
            return ir::ArgDir::Inout;
        case slang::ast::ArgumentDirection::Ref:
            return ir::ArgDir::Ref;
        default:
            return ir::ArgDir::In;
    }
}

const slang::ast::InstanceBodySymbol* Lowerer::interface_of(const SubroutineSymbol& sub) {
    const Scope* scope = sub.getParentScope();
    while (scope != nullptr && (scope->asSymbol().kind == SymbolKind::GenerateBlock ||
                                scope->asSymbol().kind == SymbolKind::GenerateBlockArray)) {
        scope = scope->asSymbol().getParentScope();
    }
    if (scope == nullptr || scope->asSymbol().kind != SymbolKind::InstanceBody) {
        return nullptr;
    }
    const auto& body = scope->asSymbol().as<slang::ast::InstanceBodySymbol>();

    return body.getDefinition().definitionKind == slang::ast::DefinitionKind::Interface ? &body : nullptr;
}

// Splice the implicit `this` handle of a class method (LRM 8.11) as frame Local
// 0. Called at the start of build_function / build_task before the real formals,
// so `this` occupies Local 0 and every real formal / return var shifts up. A
// free subroutine (thisVar == nullptr) is a no-op. `this` is an In pointer passed
// by value (reference semantics): it must NOT take the aggregate copy-in, and
// does not — a class handle is a scalar i64, routed through the scalar-arg ABI.
void Lowerer::splice_this(const SubroutineSymbol&  sub,
                          std::vector<ir::Ref>&    param_types,
                          std::vector<ir::ArgDir>& arg_dirs) {
    if (sub.thisVar == nullptr) {
        return;
    }
    const ir::Ref hty = lower_type(sub.thisVar->getType());
    param_types.push_back(hty);
    arg_dirs.push_back(ir::ArgDir::In);
    fn_ctx_->this_local = fn_local(*sub.thisVar);
    fn_ctx_->has_this   = true;
    fn_ctx_->this_class = hty;
    fn_ctx_->this_var   = sub.thisVar;
}

// The lvalue of a class property `prop` reached through an object handle value
// `handle_val` (the loaded i64 pointer bits of a class of type `class_ref`):
// dereference the handle to the object body, then a MemberSelect on the
// property's field index. Shared by member access (`obj.prop`) and a bare
// property reference inside a method (rooted at `this`).
//
// `handle_span` locates the object expression itself when the source spells
// one out. The backend's null-handle guard underlines it, so pointing at
// `obj` rather than at the whole `obj.prop` is what makes the fatal name the
// handle that was null. An implicit `this` has no such span; the diagnostic
// then falls back to `l` (the property reference).
ir::Place Lowerer::class_member_lvalue(ir::Index                 handle_val,
                                       const slang::ast::Symbol& prop,
                                       ir::Ref                   class_ref,
                                       hir::Builder&             b,
                                       ir::SourceLoc             l,
                                       ir::SourceSpan            handle_span) {
    const ir::Place body = b.handle_deref(handle_val, class_ref, handle_span.valid() ? handle_span.start : l);
    if (handle_span.end != ir::SourceLoc{ 0 }) {
        b.set_end(body, handle_span.end);
    }
    // Every non-static property of a lowered class is indexed by lower_class_type,
    // so a miss is a lowering bug, not an unsupported construct. Reported instead
    // of `at()`-throwing so it arrives as a located diagnostic naming the property
    // rather than an uncaught std::out_of_range with no source at all.
    const auto it = class_prop_index_.find(&prop);
    if (it == class_prop_index_.end()) {
        const slang::ast::Scope* sc = prop.getParentScope();
        internal_error("internal: class property '" + std::string(prop.name) + "' of '" +
                       std::string(sc != nullptr ? sc->asSymbol().name : "?") + "' has no field index");
    }
    return b.member_select(body, it->second, class_ref, l);
}

// Whether a body-build failure in `sub` may compile to a run-time fatal stub:
// a CLASS METHOD built on the vtable-forced path (drain_pending_bodies), or
// anything built for a handle call that only such methods make (build_vif_targets).
// Any other subroutine reaches lowering from a real call site, so its compile
// diagnostic stands.
bool Lowerer::may_stub(const SubroutineSymbol& sub) const {
    return vif_defs_->stub_all || (stub_unsupported_bodies_ && sub.getParentScope() != nullptr &&
                                   sub.getParentScope()->asSymbol().kind == SymbolKind::ClassType);
}

// Illegal code that lowering reaches is an error wherever it is: only Clotho's own
// shortcomings can wait for the run.
bool Lowerer::stub_eligible(const SubroutineSymbol& sub, ErrorReason reason) const {
    return reason != ErrorReason::Illegal && may_stub(sub);
}

// Turn an abandoned body into the stub: roll the half-emitted statements back
// to the (empty) pre-body mark, record a compile-time warning naming the
// construct, and emit report + terminate so an EXECUTION of the body dies
// loudly with the same message. The caller's fall-through return and
// set_function tail then complete the record with the real signature, which is
// what keeps every call site ABI-correct without rebuilding it here.
void Lowerer::emit_unsupported_body_stub(const SubroutineSymbol& sub,
                                         const LowerError&       e,
                                         hir::Builder&           b,
                                         hir::Builder::Mark      body_mark) {
    b.rollback(body_mark);
    Diagnostic warning = e.diagnostic(Severity::Warning);
    warning.message += "; '" + std::string(sub.name) + "' compiles to a run-time fatal stub";
    // Each instance of an interface has a body of its own, which says the same.
    if (std::ranges::none_of(diags_, [&](const Diagnostic& d) {
            return d.message == warning.message && d.span.start == warning.span.start;
        })) {
        diags_.push_back(std::move(warning));
    }
    const ir::SourceLoc el     = to_source_loc(sub.location);
    const std::string   banner = banner_at(sub.location);
    // The report's text is a format string, and a message may name a specifier.
    std::string text = e.message + " [" + e.code.str() + "]";
    for (size_t at = text.find('%'); at != std::string::npos; at = text.find('%', at + 2)) {
        text.insert(at, 1, '%');
    }
    emit_report(b, static_cast<uint32_t>(ir::Severity::Fatal), banner, text, {}, el);
    b.finish(banner + "$fatal", 1, el);
}

namespace {
// Formals read on the right-hand side of a `force` or procedural `assign` in `body`,
// which add_override_reeval evaluates in a separate continuous process without frame locals.
ankerl::unordered_dense::set<const FormalArgumentSymbol*> pca_rhs_formals(const Statement& body) {
    struct Scan : ASTVisitor<Scan, VisitFlags::AllGood> {
        ankerl::unordered_dense::set<const FormalArgumentSymbol*> out;
        bool                                                      in_rhs = false;

        void handle(const ProceduralAssignStatement& s) {
            if (s.assignment.kind == ExpressionKind::Assignment) {
                const bool prev = in_rhs;
                in_rhs          = true;
                s.assignment.as<AssignmentExpression>().right().visit(*this);
                in_rhs = prev;
            }
        }
        void handle(const NamedValueExpression& nv) {
            if (in_rhs && nv.symbol.kind == SymbolKind::FormalArgument) {
                out.insert(&nv.symbol.as<FormalArgumentSymbol>());
            }
        }
    };
    Scan scan;
    body.visit(scan);
    return scan.out;
}
} // namespace

// Lower one task body into the reserved slot. Like build_function, but the task
// is void and becomes a coroutine: the backend emits the parameter copy-in /
// copy-out (output / inout pass by pointer) and the completion handshake, so
// here we only allocate a frame Local per formal (index k == formal position)
// and lower the body. Every path ends in a void Ret, which the backend turns
// into the copy-out + caller-resume epilogue.
void Lowerer::build_task(const SubroutineSymbol& sub, ir::FunctionId id) {
    FnCtx ctx;
    ctx.name_prefix = std::string(sub.name) + ".";
    ctx.is_task     = true;
    ctx.sym         = &sub;
    // A `disable` naming this task ends every activation, so each links itself onto the
    // target's list (LRM 9.6.2), and so does each child it forks (build_fork_child).
    if (const auto tgt = disable_targets_.find(&sub); tgt != disable_targets_.end()) {
        ctx.disable_target = tgt->second;
    }
    // A body may be lowered lazily from inside a property initializer or a
    // default-argument expression, where `default_scope_` names an object as an
    // ir::Index of the CALLER's builder. Inside this body that Index belongs to
    // another builder entirely, and the body's own `this` formal is the correct
    // handle, so the scope stops at the call boundary.
    const Restore<DefaultScope>            no_default(default_scope_, {});
    const FnScope fn_scope(*this, &ctx);
    hir::Builder                             b(module_, this);
    std::vector<ir::Ref>    param_types;
    std::vector<ir::ArgDir> arg_dirs;

    // A class method (LRM 8.11): splice the implicit `this` handle as formal 0,
    // before the real formals, so they (and the return var) keep formal k ==
    // Local k with `this` at Local 0.
    splice_this(sub, param_types, arg_dirs);

    // Allocate the formals' frame Locals first so formal k maps to Local k (the
    // backend's prologue / epilogue rely on this). No Arg copy is emitted: the
    // backend copies parameters in (and output / inout back out) per direction.
    const auto pca_formals = sub.defaultLifetime == slang::ast::VariableLifetime::Static
                               ? pca_rhs_formals(sub.getBody())
                               : ankerl::unordered_dense::set<const FormalArgumentSymbol*>{};
    for (const FormalArgumentSymbol* fa : sub.getArguments()) {
        param_types.push_back(lower_type(fa->getType()));
        arg_dirs.push_back(to_arg_dir(fa->direction));
        fn_local(*fa);
        if (const std::optional<ir::Signal> mirror =
              declare_static_formal(sub, *fa, /*force_mirror=*/pca_formals.contains(fa))) {
            ctx.formal_mirrors.emplace_back(fa, *mirror);
        }
    }

    const hir::Builder::Mark body_mark = b.mark();
    const Restore<uint32_t>  stubbable(vif_defs_->stub_frames, vif_defs_->stub_frames + (may_stub(sub) ? 1 : 0));
    try {
        install_capture_boxes(sub, sub.getBody(), b);
        sync_formal_mirrors(b, to_source_loc(sub.location));
        lower_stmt(sub.getBody(), b);
    } catch (const LowerError& e) {
        if (!stub_eligible(sub, e.reason)) {
            throw;
        }
        emit_unsupported_body_stub(sub, e, b, body_mark);
    }

    // Fall-through return: the void Ret drives the backend's copy-out epilogue.
    const ir::SourceLoc el = to_source_loc(sub.location);
    sync_capture_boxes(b, el, true);
    sync_formal_mirrors(b, el);
    b.ret_void(el);

    const uint32_t disable_target = ctx.disable_target;
    module_.set_function(id,
                         ir::Function{ .name        = std::string(sub.name),
                                       .return_type = module_.pool.void_type,
                                       .param_types = std::move(param_types),
                                       .arg_dirs    = std::move(arg_dirs),
                                       .is_task     = true,
                                       // The activation links itself onto the target's list
                                       // on entry (LRM 9.6.2).
                                       .disable_target = disable_target,
                                       .span           = span_of(sub),
                                       .ir             = b.finish(),
                                       .local_types    = std::move(ctx.local_types) });
}

// Lower one `fork` child statement (LRM 9.3.2) into a synthetic fork-child
// task: a coroutine spawned at the fork, whose completion decrements the shared
// join record. Mirrors build_task, but takes a bare Statement and runs in the
// *parent's* scope context (scope_ / prefix_ / time_mul_ unchanged) so the
// child's references to parent variables resolve to the parent's signals, while
// the child's own declared locals get per-spawn frame slots (value_lvalue:
// localmap first, then signal_of).
//
// `captures` are the enclosing subroutine's frame symbols the fork's children
// touch (lower_fork collected them). Each becomes an ArgDir::In formal carrying
// the variable's GC box handle, registered in this child's `boxed` map under the
// SAME ValueSymbol -- which is what makes the child's reference to it resolve
// through the box instead of falling through to signal_of. Every child of one fork
// takes the same list, so an unused capture costs one dead scalar parameter.
// Returns the reserved FunctionId.
ir::FunctionId Lowerer::build_fork_child(const Statement&                    body,
                                         std::span<const ValueSymbol* const> captures,
                                         ir::ForkKind                        kind,
                                         const std::vector<OpenBlock>&       enclosing) {
    const ir::FunctionId id = module_.reserve_function(module_.pool.void_type);

    // The enclosing task's target, read before the child's own context replaces the
    // parent's. A fork directly in a task body, and any fork nested in a child of
    // one, spawns activity enabled within the task, which a `disable` of the task ends
    // along with it (LRM 9.6.2).
    const uint32_t task_target = fn_ctx_ != nullptr ? fn_ctx_->disable_target : ir::kNoDisableTarget;

    FnCtx ctx;
    ctx.name_prefix = "fork.child.";
    ctx.invoking_scope = hier_name();
    ctx.is_task     = true;
    ctx.disable_target = task_target;
    const FnScope fn_scope(*this, &ctx);
    // The child is an activation of every targeted block it was forked inside (LRM
    // 9.6.2), so a `disable` of one can find and end it, and its own `disable` of one
    // can still resolve the target. FnScope emptied the stack above; the frames are
    // marked inherited, so they do not repeat the parent's names in %m.
    named_blocks_ = enclosing;
    std::vector<uint32_t> fork_targets;
    fork_targets.reserve(enclosing.size() + 1);
    if (task_target != ir::kNoDisableTarget) {
        fork_targets.push_back(task_target);
    }
    for (const OpenBlock& ob : enclosing) {
        fork_targets.push_back(ob.label);
    }

    // Formals first, so formal k == Local k (the invariant build_task maintains
    // and the backend's prologue / ref binding rely on).
    std::vector<ir::Ref>    param_types;
    std::vector<ir::ArgDir> arg_dirs;
    param_types.reserve(captures.size());
    arg_dirs.reserve(captures.size());
    for (const ValueSymbol* sym : captures) {
        // The box handle, by value. Reference semantics come from the box, not
        // from the ABI, so nothing points into the parent's frame and the child
        // may outlive it (docs/design/processes.md). box_class_for, not
        // box_class_type: the parent minted the NOTIFIED variant for a symbol
        // some `wait` reads, and the child's stores must resolve the same
        // (class, field) change-notify entry or they would fire nothing.
        const ir::Ref cls = box_class_for(*sym, lower_type(sym->getType()));
        param_types.push_back(cls);
        arg_dirs.push_back(ir::ArgDir::In);
        const uint32_t k   = fn_local(*sym);
        ctx.local_types[k] = cls;
        ctx.boxed[sym]     = { k, cls };
        // A captured `this` makes this child a method body for lookup purposes: a
        // bare property reference inside it re-roots at the handle exactly as it
        // did in the enclosing method (value_lvalue -> this_handle), which reads
        // the box rather than a frame slot.
        if (sym->name == "this") {
            ctx.has_this   = true;
            ctx.this_var   = sym;
            ctx.this_class = lower_type(sym->getType());
        }
    }
    // What the child's own fork children reference: an automatic the child declares
    // among them is boxed at its declaration, as in any body.
    BoxCandidateScan nested;
    body.visit(nested);
    ctx.fork_refs = std::move(nested.candidates);

    hir::Builder               b(module_, this);
    const hir::Builder::Mark   body_mark = b.mark();
    std::optional<LowerError>  failure;
    try {
        lower_stmt(body, b);
    } catch (const LowerError& e) {
        // `id` is already committed to module_'s function table --
        // reserve_function has no rollback -- and the caller (lower_fork,
        // which built `ids` from this call's return value) never gets `id`
        // back once this throws: nothing downstream will ever call
        // module_.set_function(id, ...) for it. Left unset, the backend's
        // unconditional declare_function pass over every reserved id
        // segfaults on this one's Ref::Invalid return type the first time
        // codegen reaches it, regardless of whether an OUTER stub_eligible
        // catch later downgrades the enclosing method to a stub of its own
        // (that stub never references this dead id either). The body is
        // unreachable either way -- rethrowing after completing the
        // reservation preserves the existing "whole enclosing method becomes
        // a fatal stub" behavior the sibling capture-box check above already
        // gets for the same construct.
        b.rollback(body_mark);
        failure = e;
    }
    const ir::SourceLoc el = loc(body);
    b.ret_void(el);

    module_.set_function(id,
                         ir::Function{ .name          = "fork.child",
                                       .return_type   = module_.pool.void_type,
                                       .param_types   = std::move(param_types),
                                       .arg_dirs      = std::move(arg_dirs),
                                       .is_task       = true,
                                       .is_fork_child = true,
                                       .fork_kind     = kind,
                                       .fork_targets  = std::move(fork_targets),
                                       .ir            = b.finish(),
                                       .local_types   = std::move(ctx.local_types) });
    if (failure) {
        throw *failure;
    }
    return id;
}

// Lower a `$strobe` argument list (LRM 21.2.2) into a synthetic zero-formal
// deferred-print task: same shape as build_fork_child (a fresh, empty
// FnCtx; runs in the *parent's* scope context — scope_ / prefix_ /
// time_mul_ unchanged — so a reference to the caller's own module signals
// still resolves), but the body is a $display built from `args`, not a
// statement. The fresh, never-populated localmap is what makes this safe
// without a separate eligibility check: any argument referencing the
// caller's own automatic local, formal, or `this` misses that lookup
// (value_lvalue) and falls through to signal_of, which fails loudly on a
// symbol never registered as a persistent signal — storage the deferred
// body, resumed after the caller's own activation may have ended, cannot
// reach anyway. Returns the reserved FunctionId; the call site pends it.
// Synthesize the deferred-print body task for $strobe / $fstrobe / $monitor /
// $fmonitor. The task is zero-formal: it evaluates the argument list at the
// Postponed region and prints it. `fd_arg` (for $f* forms) makes args[0] the
// destination descriptor and args[1..] the message; `monitor` routes the print
// through the change-detecting monitor emit (else a plain display/fdisplay).
ir::FunctionId Lowerer::build_deferred_body(std::span<const Expression* const> args,
                                            char                               default_conv,
                                            ir::SourceLoc                      l,
                                            bool                               fd_arg,
                                            bool                               monitor) {
    // `$strobe` and `$monitor` take the reads of their arguments only to be sensitive to them; the
    // walk's refusals of sensitivity are not theirs, since a monitor prints on any change of an argument.
    std::vector<ir::WaitEvent> unused;
    for (const Expression* arg : args) {
        collect_expr_reads(*arg, unused);
    }
    const ir::FunctionId id = module_.reserve_function(module_.pool.void_type);

    FnCtx ctx;
    ctx.name_prefix = monitor ? "monitor." : "strobe.";
    ctx.invoking_scope = hier_name();
    ctx.is_task     = true;
    const FnScope fn_scope(*this, &ctx);

    hir::Builder               b(module_, this);
    const hir::Builder::Mark   body_mark = b.mark();
    std::optional<LowerError>  failure;
    try {
        // $display / $strobe target the standard-output MCD (descriptor 1); the
        // $f* forms carry an explicit descriptor as the first argument.
        ir::Index desc = b.constant(svint_to_ref(slang::SVInt(32, 1, true), make_int_type(32, false)), l);
        if (fd_arg) {
            if (args.empty()) {
                illegal(
                  E(264),
                  "$fstrobe / $fmonitor requires a file-descriptor argument (LRM 21.3.2: \"The first argument shall be "
                  "either a multichannel descriptor or a file descriptor\")");
            }
            desc = lower_expr(*args[0], b);
            args = args.subspan(1);
        }
        std::string            fmt;
        std::vector<ir::FmtArg> fargs;
        build_format(args, fmt, fargs, b, default_conv, {}, monitor);
        if (monitor) {
            b.monitor_emit(desc, fmt, fargs, l);
        } else if (fd_arg) {
            b.fdisplay(desc, fmt, /*newline=*/true, fargs, l);
        } else {
            b.display(fmt, /*newline=*/true, fargs, l);
        }
    } catch (const LowerError& e) {
        // See build_fork_child: `id` is already committed with no rollback, and
        // this call's return value is what the pending-print call site would
        // have used to reference it -- once this throws, nothing else ever
        // will. Complete the reservation with a dead body before propagating.
        b.rollback(body_mark);
        failure = e;
    }
    b.ret_void(l);

    module_.set_function(id,
                         ir::Function{ .name        = monitor ? "monitor" : "strobe",
                                       .return_type = module_.pool.void_type,
                                       .param_types = {},
                                       .arg_dirs    = {},
                                       .is_task     = true,
                                       // It runs in Postponed, with no thread of its own.
                                       .caller_kind = ir::CallerKind::Postponed,
                                       .ir          = b.finish(),
                                       .local_types = std::move(ctx.local_types) });
    if (failure) {
        throw *failure;
    }
    return id;
}

// The frame cell a `return` hands the caller its value through. For an
// automatic function that cell is the implicit return variable and exists from
// entry. For a static one the implicit variable is the persistent signal and
// this cell only stages an aggregate `return expr` that has no storage of its
// own (agg_return_operand), so it is made when first asked for and a function
// that never stages pays nothing for it.
ir::Place Lowerer::ret_var_ref(FnCtx& ctx, ir::SourceLoc l, hir::Builder& b) {
    if (!ctx.ret_local_ready) {
        ctx.ret_local       = anon_local(ctx.ret_type);
        ctx.ret_local_ready = true;
    }
    return b.local(ctx.ret_local, ctx.ret_type, l);
}

ir::Place Lowerer::implicit_return_ref(FnCtx& ctx, ir::SourceLoc l, hir::Builder& b) {
    return ctx.ret_static ? b.signal(*ctx.ret_static, l) : ret_var_ref(ctx, l, b);
}

// The implicit return variable of a static function (LRM 13.4.1, 13.4.2).
//
// NOTE: "The function definition shall implicitly declare a variable, internal
// to the function, with the same name as the function" (13.4.1), and "Functions
// defined within a module, interface, program, or package default to being
// static, with all declared items being statically allocated. These items shall
// be shared across all uses of the function executing concurrently" (13.4.2).
// A static variable "exist[s] for the whole simulation" (6.21) and "shall store a
// value from one assignment to the next" (6.8); only an automatic variable is
// "initialized on each entry to the call" (6.21). So the implicit variable of a
// static function starts at its type's default and keeps its value from call
// to call: `function int g(int x); g = g + x; endfunction` returns 5 and then 10
// for two calls with 5. A class method is always automatic (8.6), so its
// implicit variable is too and is fresh on every call.
//
// The LRM never says that `return expr;` writes the implicit variable, only that
// it "shall override any value assigned to the function name" (13.4.1), so it
// does not: it hands `expr` to the caller and leaves the variable alone. The
// variable is what a bare `return;` and the end of the body return. This
// differs from iverilog and Verilator, which reset the variable on every call.
//
// The variable only needs storage that outlives the call when some call can see
// what an earlier one left (static_return_needs_storage): a function that
// overwrites it on every path before it reads it, and cannot re-enter itself, is
// indistinguishable with a fresh cell per call, and that cell is free where a
// design-state signal costs a store and a load per call (3.5% more instructions
// on a write-only 2-state function called 16 times per cycle).
//
// It is compiler-generated, so it carries no source location: a whole-design
// $dumpvars neither refuses it for an unrepresentable type (a queue) nor is
// it asked to explain it.
ir::Signal Lowerer::declare_static_return(const SubroutineSymbol& sub) {
    const ValueSymbol& rv = *sub.returnValVar;
    const auto         it = sigmap_.find(&rv);
    if (it != sigmap_.end()) {
        return it->second;
    }
    const std::optional<Home> home = home_of(sub.getParentScope());
    ir::SignalInfo            info;
    info.name            = subroutine_static_prefix(home, &sub) + std::string(rv.name);
    describe_declaration(info, rv, &sub);
    info.type            = lower_type(rv.getType());
    info.dir             = ir::SignalInfo::Direction::Internal;
    const ir::Signal sig = register_declared_signal(home, rv, std::move(info));
    sigmap_[&rv]         = sig;

    return sig;
}

// A formal of a static subroutine is a static variable (LRM 13.3.2, 13.4.2), so a
// whole-design dump shows it (21.7.1.2), in the subroutine's own scope (21.7.2.1),
// and a `force` or procedural `assign` re-eval process can read it (10.6.2).
// An automatic subroutine's formals live and die with one call, and a class
// method's would land in the instance's scope, where its name collides with the
// instance's own. A `ref` formal is the caller's variable. Integral, floating,
// and 1-D fixed-size unpacked arrays of those are mirrored.
bool Lowerer::static_formal_mirrorable(const SubroutineSymbol& sub, const FormalArgumentSymbol& fa) {
    if (sub.defaultLifetime != slang::ast::VariableLifetime::Static ||
        fa.direction == slang::ast::ArgumentDirection::Ref) {
        return false;
    }
    const slang::ast::Type& type = fa.getType().getCanonicalType();
    if (type.kind == SymbolKind::FixedSizeUnpackedArrayType) {
        const slang::ast::Type& elem = type.getArrayElementType()->getCanonicalType();
        if (!elem.isIntegral() && !elem.isFloating()) {
            return false;
        }
    } else if (!type.isIntegral() && !type.isFloating()) {
        return false;
    }
    const Scope* owner = sub.getParentScope();

    if (owner == nullptr) {
        return false;
    }
    const SymbolKind kind = owner->asSymbol().kind;

    return kind == SymbolKind::Package || kind == SymbolKind::CompilationUnit || home_of(owner).has_value();
}

bool Lowerer::static_formal_dumped(const SubroutineSymbol& sub, const FormalArgumentSymbol& fa) {
    if (!design_dumps_vcd_ || !static_formal_mirrorable(sub, fa)) {
        return false;
    }
    const SymbolKind kind = sub.getParentScope()->asSymbol().kind;

    return kind == SymbolKind::Package || kind == SymbolKind::CompilationUnit ? design_dumps_packages_ : true;
}

// A static function's implicit return variable is a static variable (LRM 13.4.1,
// 13.4.2), so when the design dumps it needs static storage even if every path
// overwrites it before reading it. Package functions stay excluded because
// dump_package_tree skips signals without a source location (declared_static),
// and non-dumping designs keep the frame-local path (static_return_needs_storage).
bool Lowerer::static_return_dumped(const SubroutineSymbol& sub) {
    if (!design_dumps_vcd_ || sub.returnValVar == nullptr ||
        sub.defaultLifetime != slang::ast::VariableLifetime::Static || !home_of(sub.getParentScope()).has_value()) {
        return false;
    }
    const slang::ast::Type& type = sub.returnValVar->getType().getCanonicalType();
    if (type.kind == SymbolKind::FixedSizeUnpackedArrayType) {
        const slang::ast::Type& elem = type.getArrayElementType()->getCanonicalType();
        return elem.isIntegral() || elem.isFloating();
    }
    return type.isIntegral() || type.isFloating() || type.isEvent();
}

std::optional<ir::Signal> Lowerer::declare_static_formal(const SubroutineSymbol&     sub,
                                                         const FormalArgumentSymbol& fa,
                                                         bool                        force_mirror) {
    if (!(static_formal_dumped(sub, fa) || (force_mirror && static_formal_mirrorable(sub, fa)))) {
        return std::nullopt;
    }
    if (const auto it = formal_mirror_sigs_.find(&fa); it != formal_mirror_sigs_.end()) {
        return it->second;
    }
    const std::optional<Home> home = home_of(sub.getParentScope());
    ir::SignalInfo            info;
    info.name            = subroutine_static_prefix(home, &sub) + std::string(fa.name);
    info.loc             = to_source_loc(fa.location);
    describe_declaration(info, fa, &sub);
    info.type            = lower_type(fa.getType());
    info.dir             = ir::SignalInfo::Direction::Internal;
    const ir::Signal sig = register_declared_signal(home, fa, std::move(info));
    // Not sigmap_[&fa]: that maps a variable to the storage the body reads and
    // writes, and a formal's is its frame Local. This signal only mirrors it.
    formal_mirror_sigs_[&fa] = sig;

    return sig;
}

void Lowerer::sync_formal_mirrors(hir::Builder& b, ir::SourceLoc l) {
    if (fn_ctx_ == nullptr) {
        return;
    }
    for (const auto& [fa, sig] : fn_ctx_->formal_mirrors) {
        if (fa->getType().getCanonicalType().isUnpackedArray()) {
            b.agg_copy(b.signal(sig, l), value_lvalue(*fa, b, l), lower_type(fa->getType()), l);
        } else {
            const ir::Index value = b.load(value_lvalue(*fa, b, l), l);
            b.assign(b.signal(sig, l), value, l);
        }
    }
}

// Lower one function body into the reserved slot. (Ir has no default ctor and
// is not assignable, so every field is built locally and the Function is
// constructed once, at the end.)
void Lowerer::build_function(const SubroutineSymbol& sub, ir::FunctionId id) {
    const bool    is_void     = sub.returnValVar == nullptr;
    const ir::Ref return_type = is_void ? module_.pool.void_type : lower_type(sub.returnValVar->getType());

    FnCtx ctx;
    ctx.name_prefix = std::string(sub.name) + ".";
    ctx.sym         = &sub; // names the class a method's %m passes through
    const FnScope fn_scope(*this, &ctx);
    // Stops the enclosing construction's / default-argument's `this` at the
    // call boundary, as build_task does and for the same reason (each handle is
    // another builder's Index; this body's own `this` formal is the right one).
    const Restore<DefaultScope>            no_default(default_scope_, {});
    hir::Builder                           b(module_, this);
    std::vector<ir::Ref>    param_types;
    std::vector<ir::ArgDir> arg_dirs;

    // A class method (LRM 8.11): splice the implicit `this` handle as formal 0.
    splice_this(sub, param_types, arg_dirs);

    // Allocate a frame Local per formal (formal k == Local k), like build_task.
    // The backend copies parameters into these Locals at entry (emit_copyin) and
    // copies output / inout formals back at each return (emit_copyout); a ref
    // formal's Local is redirected to the passed actual pointer. No IR-level Arg
    // copy is emitted for any direction. An aggregate formal is passed by pointer
    // and copied into its Local by the backend's aggregate copy-in.
    const auto pca_formals = sub.defaultLifetime == slang::ast::VariableLifetime::Static
                               ? pca_rhs_formals(sub.getBody())
                               : ankerl::unordered_dense::set<const FormalArgumentSymbol*>{};
    for (const FormalArgumentSymbol* fa : sub.getArguments()) {
        if (is_agg_abi_type(fa->getType()) && fa->direction != slang::ast::ArgumentDirection::Ref) {
            // An aggregate output / inout formal (LRM 13.5): the backend copies
            // the frame Local back through the passed pointer at each return. A
            // struct-bearing actual passes its own storage pointer directly; a
            // plain array actual passes a canonical caller temp that
            // build_call_args copies back into the actual after the call. A
            // managed leaf (string / container) rides the same pointers, and is moved
            // back leaf by leaf (BodyEmitter::move_value).
        }
        param_types.push_back(lower_type(fa->getType()));
        arg_dirs.push_back(to_arg_dir(fa->direction));
        fn_local(*fa);
        if (const std::optional<ir::Signal> mirror =
              declare_static_formal(sub, *fa, /*force_mirror=*/pca_formals.contains(fa))) {
            ctx.formal_mirrors.emplace_back(fa, *mirror);
        }
    }

    if (!is_void) {
        ctx.has_ret_local = true;
        ctx.ret_type      = return_type;
        if (sub.defaultLifetime == slang::ast::VariableLifetime::Static &&
            (static_return_dumped(sub) || static_return_needs_storage(sub))) {
            ctx.ret_static = declare_static_return(sub);
        } else {
            ctx.ret_local       = fn_local(*sub.returnValVar);
            ctx.ret_local_ready = true;
        }
    }

    const hir::Builder::Mark body_mark = b.mark();
    const Restore<uint32_t>  stubbable(vif_defs_->stub_frames, vif_defs_->stub_frames + (may_stub(sub) ? 1 : 0));
    try {
        install_capture_boxes(sub, sub.getBody(), b);
        sync_formal_mirrors(b, to_source_loc(sub.location));

        // A constructor starts the construction of its class before the rest of its
        // body (LRM 8.7): the base constructor (8.15), then the properties. That
        // covers `extends B(args)`, a written `super.new` and the implicit call, all
        // of which getBaseConstructorCall() answers; slang accepts `super.new` only
        // as the first statement, so the body's is a no-op.
        if (sub.flags.has(slang::ast::MethodFlags::Constructor) && sub.thisVar != nullptr) {
            const auto&         clt = sub.thisVar->getType().getCanonicalType().as<slang::ast::ClassType>();
            const ir::SourceLoc bl  = to_source_loc(sub.location);
            emit_construction_start(clt, this_handle(b, bl), b, bl);
        }

        lower_stmt(sub.getBody(), b);
    } catch (const LowerError& e) {
        if (!stub_eligible(sub, e.reason)) {
            throw;
        }
        emit_unsupported_body_stub(sub, e, b, body_mark);
    }

    // Fall-through return: yields the function variable (X if never assigned).
    const ir::SourceLoc el = to_source_loc(sub.location);
    sync_capture_boxes(b, el, true);
    if (is_void) {
        sync_formal_mirrors(b, el);
        b.ret_void(el);
    } else {
        const ir::Place   rv  = implicit_return_ref(ctx, el, b);
        const ir::Operand ret = read(rv, ctx.ret_type, b, el);
        sync_formal_mirrors(b, el);
        b.ret(ret, el);
    }

    module_.set_function(id,
                         ir::Function{ .name        = std::string(sub.name),
                                       .return_type = return_type,
                                       .param_types = std::move(param_types),
                                       .arg_dirs    = std::move(arg_dirs),
                                       .span        = span_of(sub),
                                       .ir          = b.finish(),
                                       .local_types = std::move(ctx.local_types) });
}

// Lower a user function call: the actuals (resized to the parameter types)
// become a `call`. Returns the result value, or nullopt for a void function.
std::optional<ir::Operand> Lowerer::lower_user_call(const CallExpression& call, hir::Builder& b) {
    if (call.subroutine.index() != 0) {
        unsupported(E(265), "system call used where a user subroutine was expected");
    }
    const SubroutineSymbol& sub = called_subroutine(call);
    if (is_process_method(sub)) {
        // The nine `process` methods (LRM 9.7) have no lowerable body -- slang
        // synthesizes signatures only -- so they never reach the call path
        // below. Their receiver is resolved here rather than through
        // resolve_method_this, because `self()` is static and the rest take the
        // control block out of the receiver's object.
        return lower_process_method(call, sub, b);
    }
    if (is_sync_method(sub)) {
        // The `semaphore` methods (LRM 15.3) are the same shape of bodyless
        // built-in: each expands into ordinary IR over the object's synthetic
        // body, so none of the call path below applies.
        return lower_sync_method(call, sub, b);
    }
    if (is_weak_reference_method(sub)) {
        // `weak_reference`'s methods (LRM 8.30), bodyless built-ins as well.
        return lower_weak_method(call, sub, b);
    }
    // A covergroup / coverpoint built-in method (LRM 19.8). Intercepted here for
    // the same reason the `std` classes are: slang gives these a signature and
    // no body, and a covergroup is not a class, so nothing below applies.
    if (is_cover_method(sub)) {
        const ir::Index v = lower_cover_method(call, sub, b);
        // A query that is the first instruction of its body has index 0, so ask the type.
        return sub.getReturnType().isVoid() ? std::nullopt : std::optional<ir::Index>(v);
    }
    // A class built-in slang synthesizes with an empty body (srandom, rand_mode,
    // the randstate pair, the default randomization hooks). Intercepted before
    // anything else: lowering slang's degenerate body is silently wrong.
    if (sub.flags.has(slang::ast::MethodFlags::BuiltIn) && sub.getParentScope() != nullptr
        && sub.getParentScope()->asSymbol().kind == SymbolKind::ClassType) {
        return lower_builtin_class_method(call, sub, b);
    }
    // A class method (LRM 8.11): resolve the `this` object handle, spliced as
    // arg 0 (the callee splices it as formal 0). An explicit receiver
    // (`obj.method()`) is call.thisClass(); a bare in-method call uses `this`.
    std::optional<ir::Index> this_val = resolve_method_this(call, sub, b);
    // A DPI import task is a task to SystemVerilog (a statement, no result, and
    // slang already refuses it inside a function) but NOT a coroutine: it has no
    // IR body to ramp, only a native C symbol. In T1 nothing on this path can
    // consume time -- an exported task the C reaches must complete in zero time
    // or the thunk reports a located fatal -- so the call site stays the ordinary
    // plain `Call` that lower_dpi_call marshals, and never grows a task ramp,
    // record slot or suspend arm it could not use.
    // TODO: T2 makes this a real task call site, so the caller can be parked
    // while the C frame waits (docs/design/dpi-c.md, "DPI tasks").
    if (sub.subroutineKind == SubroutineKind::Task && !sub.flags.has(MethodFlags::DPIImport)) {
        // A task is a statement, never a value; it blocks the caller until done.
        lower_task_call(call, sub, b, this_val);
        return std::nullopt;
    }
    const bool is_virtual = this_val && is_user_virtual(sub) && !names_class_version(call);
    // Resolve (and lazily lower) a direct callee up front — this also surfaces
    // formal-side guards (e.g. ref-arg restrictions) before arg marshaling. A
    // virtual call instead sources its callee from the vtable below, never
    // function_id(sub), which would lower slang's degenerate pure subroutine.
    const std::optional<uint32_t> method    = is_vif_call(call) ? std::optional{ vif_method(call, sub) } : std::nullopt;
    if (method) {
        // A method is a component of the interface as a signal is (LRM 25.9).
        check_assertion_handle_read(b);
    }
    const ir::FunctionId          direct_id = is_virtual || method ? ir::FunctionId{} : function_id(sub);

    const auto formals = sub.getArguments();
    const auto actuals = call.arguments();
    if (formals.size() != actuals.size()) {
        internal_error("internal: function argument count mismatch");
    }
    const ir::SourceLoc      l = loc(call);
    std::vector<CopyOutArg>  outs;
    std::vector<ir::Operand> args = build_call_args(formals, actuals, outs, b, l, default_arg_recv(sub, this_val));
    if (this_val) {
        args.insert(args.begin(), *this_val);
    }
    // A virtual method invoked through an object handle dispatches dynamically
    // (LRM 8.20), except a `super.method()` call, which binds statically to the
    // base method. The receiver's static class type selects the vtable layout.
    //
    // Through an INTERFACE-class handle (LRM 8.26) the same call dispatches on
    // the method's position in that interface instead of a vtable slot: slot
    // numbers are per single-inheritance hierarchy, so two unrelated implementers
    // of one interface do not agree on one (docs/design/classes.md).
    ir::Operand c;
    if (is_virtual) {
        const ir::Ref        recv  = virtual_recv_class(call);
        const uint32_t       iface = iface_dispatch_index(recv, sub);
        const uint32_t       slot  = iface == ir::kNoIface ? virtual_slot_of(sub) : 0;
        const ir::FunctionId sig   = virtual_sig_id(sub);
        c                          = b.call_virtual(sig, slot, recv, args, l, iface);
    } else if (method) {
        c = b.call_virtual(
          vif_defs_->methods[*method].signature, *method, module_.pool.viface_type, args, l, ir::kViaHandle);
    } else {
        c = b.call(direct_id, args, l);
    }
    // Output / inout formals copy back to their actuals after the call (a
    // function is zero-time, so this is the same instant as the call).
    emit_call_copyouts(outs, b, l);

    // A DPI import has no returnValVar even when non-void, so key the result
    // on the declared return type (void == no value). Uses the slang type, not
    // the lowered Function record, which is not yet set during a recursive
    // call (build_function sets the slot only after lowering its body).
    return sub.getReturnType().isVoid() ? std::nullopt : std::optional<ir::Operand>(c);
}

// Lower a task enable (LRM 13.3). The backend drives the task coroutine and
// blocks the caller until it completes. Argument passing (13.5) is shared with
// function calls: build_call_args prepares each operand and records output /
// inout copy-backs, emit_call_copyouts applies them after the call. An unpacked
// struct / whole-array formal passes one storage pointer, exactly as it does for
// a function: the task's prologue copies it into the frame Local and its
// completion epilogue copies an output / inout Local back through it, so the
// copy-out lands when the task returns even if it consumed time.
void Lowerer::lower_task_call(const CallExpression&    call,
                              const SubroutineSymbol&  sub,
                              hir::Builder&            b,
                              std::optional<ir::Index> this_val) {
    // A virtual task invoked through a handle dispatches dynamically (LRM 8.20),
    // like a virtual function but over the task (coroutine) ABI. Skipping
    // function_id(sub) is load-bearing, exactly as on the function path: a PURE
    // virtual task's callee is slang's degenerate associated subroutine, which has
    // no body to lower — its prototype stub supplies the signature instead
    // (virtual_sig_id).
    const bool is_virtual = this_val && is_user_virtual(sub) && !names_class_version(call);
    // LRM 16.4.2: a wait inside the task is a flush point of the PROCESS that called it. The
    // backend threads the calling thread's report generation through the call (a published
    // global, read at the task's entry), and a task that waits flushes it where it resumes
    // (flush_deferred_on_resume).
    const std::optional<uint32_t> method = is_vif_call(call) ? std::optional{ vif_method(call, sub) } : std::nullopt;
    const ir::FunctionId          id         = is_virtual || method ? ir::FunctionId{} : function_id(sub);
    const auto           formals    = sub.getArguments();
    const auto           actuals    = call.arguments();
    if (formals.size() != actuals.size()) {
        internal_error("internal: task argument count mismatch");
    }
    const ir::SourceLoc      l = loc(call);
    std::vector<CopyOutArg>  outs;
    std::vector<ir::Operand> args = build_call_args(formals, actuals, outs, b, l, default_arg_recv(sub, this_val));
    if (this_val) {
        args.insert(args.begin(), *this_val);
    }
    if (is_virtual) {
        const ir::Ref  recv  = virtual_recv_class(call);
        const uint32_t iface = iface_dispatch_index(recv, sub);
        const uint32_t slot  = iface == ir::kNoIface ? virtual_slot_of(sub) : 0;
        b.task_call_virtual(virtual_sig_id(sub), slot, recv, args, l, iface);
    } else if (method) {
        b.task_call_virtual(
          vif_defs_->methods[*method].signature, *method, module_.pool.viface_type, args, l, ir::kViaHandle);
    } else {
        b.task_call(id, args, l);
    }
    emit_call_copyouts(outs, b, l);
}

// The receiver class type that selects a virtual call's vtable layout (LRM 8.20).
// Mirrors resolve_method_this' receiver shapes IN THE SAME PRECEDENCE, so the
// handle it returns and the layout chosen here always describe one object: an
// explicit `obj.f()`, else the receiver a default-argument expression evaluates
// against, else the object under construction in a property initializer, else
// the enclosing method's own `this`. Only reached when resolve_method_this
// produced a handle, so one of the four holds — which is what makes the final
// fn_ctx_ deref safe.
ir::Ref Lowerer::virtual_recv_class(const CallExpression& call) {
    if (call.thisClass() != nullptr) {
        return lower_type(*call.thisClass()->type);
    }
    return default_scope_.this_object ? default_scope_.this_object->cls : fn_ctx_->this_class;
}

// The position in the handle's interface class of the method a call through such a
// handle dispatches to (LRM 8.26), or kNoIface for an ordinary virtual call.
//
// slang hands a call through an interface handle the PROTOTYPE's fabricated stub
// subroutine -- bodyless, flagged Pure|Virtual, parented by the interface class
// (SubroutineSymbols.cpp:1177, Lookup.cpp:1988-1992) -- so the declaring class
// is what distinguishes the two dispatch kinds. It is a parent of the receiver's
// interface `recv` if the method is inherited, and the position is that in `recv`.
uint32_t Lowerer::iface_dispatch_index(ir::Ref recv, const slang::ast::SubroutineSymbol& sub) {
    if (!declaring_class(sub).isInterface) {
        return ir::kNoIface;
    }
    return iface_method_index(*class_of_ref(recv), sub.name);
}

// Resolve the `this` object handle for a possible method call (LRM 8.11). An
// explicit receiver (`obj.method()`) is call.thisClass(); a bare call uses the
// enclosing `this` — a method's own `this` Local, or the object under
// construction when the call sits in a property declaration initializer.
// Returns nullopt for a free subroutine (no thisVar) and for a static method.
std::optional<ir::Index> Lowerer::resolve_method_this(const CallExpression&   call,
                                                      const SubroutineSymbol& sub,
                                                      hir::Builder&           b) {
    // A static method has no `this` (LRM 8.10), and slang gives it no thisVar, so
    // build_function splices no receiver formal -- whichever way the call was
    // written. Written with an object handle (`p.f()`, which LRM 8.9 allows for
    // any static member: its own example reads `p.fileID` through a handle that
    // was never assigned), slang still reports the receiver as thisClass(), and
    // splicing it shifts every actual one formal to the left. The backend then
    // reads the handle under the NEXT formal's direction, so a `ref` formal asked
    // a value operand for its lvalue -- a segfault with no diagnostic.
    if (sub.flags.has(slang::ast::MethodFlags::Static)) {
        if (call.thisClass() != nullptr) {
            // Evaluated for its side effects, then dropped: the receiver can be any
            // expression (`make_pool().f()`), and the static-PROPERTY path
            // (value_lvalue) evaluates its prefix the same way before resolving to
            // the shared slot.
            lower_expr(*call.thisClass(), b);
        }
        return std::nullopt;
    }
    if (call.thisClass() != nullptr) {
        // For a virtual interface receiver this is the handle, which picks the body
        // that runs and is the record it gets (kViaHandle).
        return lower_expr(*call.thisClass(), b);
    }
    // A bare in-method call to an instance method uses the enclosing `this`. A
    // pure virtual has a null thisVar (slang's degenerate rep) yet is still an
    // instance method, so a virtual callee also takes this path (a free function
    // has neither a thisVar nor virtualness).
    if (sub.thisVar == nullptr && !is_user_virtual(sub)) {
        return std::nullopt;
    }
    const std::optional<ThisObject> object = current_object(b, loc(call));
    if (!object) {
        unsupported(E(266), "class method call without an object handle is not supported");
    }
    return object->handle;
}

std::optional<Lowerer::ThisObject> Lowerer::current_object(hir::Builder& b, ir::SourceLoc l) {
    // Ahead of the frame: a default argument value or a property initializer is
    // lowered inside the caller's body, whose own `this` is another object.
    if (default_scope_.this_object) {
        return default_scope_.this_object;
    }
    if (fn_ctx_ == nullptr || !fn_ctx_->has_this) {
        return std::nullopt;
    }
    return ThisObject{ .handle = this_handle(b, l), .cls = fn_ctx_->this_class };
}

// The receiver context a default-argument expression of a call to `sub`
// evaluates against (LRM 13.5.3), threaded into build_call_args: the resolved
// receiver handle plus the callee's DECLARING class, which types a bare
// property select and selects the vtable layout of a bare virtual call inside
// the default — the static type `this` has in the callee's own body. Nullopt
// for a free subroutine and for a virtual-interface receiver (an interface
// subroutine has no ClassType scope), whose defaults reference no class state.
std::optional<Lowerer::ThisObject> Lowerer::default_arg_recv(const SubroutineSymbol&  sub,
                                                             std::optional<ir::Index> this_val) {
    if (!this_val.has_value()) {
        return std::nullopt;
    }
    const slang::ast::Scope* sc = sub.getParentScope();
    while (sc != nullptr && sc->asSymbol().kind != SymbolKind::ClassType) {
        sc = sc->asSymbol().getParentScope();
    }
    if (sc == nullptr) {
        return std::nullopt;
    }
    return ThisObject{ .handle     = *this_val,
                       .cls        = lower_type(sc->asSymbol().as<slang::ast::ClassType>()),
                       .names_this = true };
}

// The enclosing `this` handle and its class, for a built-in randomization call
// written without a receiver (`randomize()`, `x.rand_mode(0)` inside a method).
std::pair<ir::Index, const slang::ast::ClassType*> Lowerer::implicit_this(hir::Builder& b, ir::SourceLoc l) {
    const std::optional<ThisObject> object = current_object(b, l);
    if (!object) {
        unsupported(E(267), "a randomization method call outside a class method needs an object handle");
    }
    return { object->handle, class_of_ref(object->cls) };
}

// The ClassType a lowered Kind::Class Ref came from (class_type_cache_ inverted).
const slang::ast::ClassType* Lowerer::class_of_ref(ir::Ref ref) {
    for (const auto& [clt, r] : class_type_cache_) {
        if (r == ref) {
            return clt;
        }
    }
    internal_error("internal: class ref without a symbol");
}

// Build the call-argument operands for a user function / task (LRM 13.5): an
// input passes a value resized to the formal; a ref passes the actual's lvalue;
// an output / inout uses a fresh caller temp (copied in from the actual for
// inout) the backend passes by pointer. Each output / inout is recorded in
// `outs` for copy-out after the call. Shared by function and task calls — the
// copy-in / copy-out semantics are identical and delicate to correctness.
//
// `recv` is the receiver context of a class-method call, or nullopt for a free
// subroutine. An actual that IS the formal's default expression (pointer
// identity: slang binds an omitted argument as the formal's cached default,
// CallExpression.cpp bindArgs) lowers under that context (default_scope_),
// because LRM 13.5.3 evaluates the default in the callee's declaration scope —
// its implicit `this` is the receiver, not whatever object encloses the call.
// A written actual keeps the enclosing context, even when this call is itself
// nested inside another call's default expression.
std::vector<ir::Operand> Lowerer::build_call_args(std::span<const FormalArgumentSymbol* const> formals,
                                                  std::span<const Expression* const>           actuals,
                                                  std::vector<CopyOutArg>&                     outs,
                                                  hir::Builder&                                b,
                                                  ir::SourceLoc                                l,
                                                  const std::optional<ThisObject>&             recv) {
    std::vector<ir::Operand> args;
    args.reserve(formals.size());
    EarlierArgs bound; // one copy of each serves every default of this call
    for (size_t i = 0; i < formals.size(); ++i) {
        std::optional<Restore<DefaultScope>> dflt;
        if (actuals[i] == formals[i]->getDefaultValue()) {
            bind_earlier_args(formals, actuals, args, i, b, l, bound);
            dflt.emplace(default_scope_,
                         DefaultScope{ .this_object  = recv ? recv : default_scope_.this_object,
                                       .earlier_args = bound,
                                       .range        = default_scope_.range });
        }
        const auto dir = formals[i]->direction;
        const slang::ast::Type* formal_ty = &formals[i]->getType();
        // A DPI open-array formal is an ordinary formal of its actual's type (LRM 35.6.1.1):
        // the backend describes the storage it is handed to C.
        // An SV subroutine copies its formals in and out itself; for a DPI import the
        // caller does (LRM 35.6.1).
        const bool caller_copies = is_dpi_import(*formals[i]);
        if (formal_ty->getCanonicalType().as_if<slang::ast::DPIOpenArrayType>()) {
            const Expression& src = argument_source(*actuals[i]);
            if (src.kind == ExpressionKind::Conversion) {
                // TODO: #976. The formal takes the type of the cast, whose value no path here
                // builds for every pair of array types.
                cur_range_ = src.sourceRange;
                unsupported(E(268), "a cast as a DPI open-array actual is not supported (#976)");
            }
            // An inout takes its size from the actual on the way in, so only `output`
            // is an output direction mode here.
            if (dir == slang::ast::ArgumentDirection::Out && (is_dyn_array(src) || is_queue(src))) {
                cur_range_ = src.sourceRange;
                illegal(E(269),
                        "a dynamic array or queue cannot be passed to an `output` DPI open-array formal (LRM 7.7: "
                        "\"A dynamic array or queue shall not be passed as an actual argument if the DPI formal "
                        "argument has unsized dimensions and an output direction mode.\")");
            }
            if (is_indexed_array_slice(src) &&
                (is_dynarr_slice(src) || !try_const_int(src.as<RangeSelectExpression>().left()))) {
                // TODO: #583. C is given the actual's range (LRM 35.6.1.1). The type of
                // `a[i +: n]` does not have it where `i` is a variable or `a` is dynamic.
                cur_range_ = src.sourceRange;
                unsupported(E(270),
                            "an indexed slice of a dynamic array, or one with a run-time base, is not "
                            "supported as a DPI open-array actual (#583)");
            }
            formal_ty = src.type;
        }
        // A `ref` actual is decided by DIRECTION, not by type: every storage
        // class aliases through the same fat ref, so this must precede the
        // by-value aggregate and handle paths below (which would otherwise
        // capture a ref aggregate / container formal and copy it).
        if (dir == slang::ast::ArgumentDirection::Ref) {
            args.push_back(lower_ref_actual(*actuals[i], b));
            continue;
        }
        const ir::Ref pty = lower_type(*formal_ty);
        if (const auto* sc = argument_source(*actuals[i]).as_if<StreamingConcatenationExpression>()) {
            // An output or inout: packed on the way in, and unpacked at the return.
            const ir::Place temp =
              is_agg_abi_ref(pty) ? make_canonical_agg_temp(pty, b, l) : make_arg_temp(without_bound(pty), b, l);
            if (dir == slang::ast::ArgumentDirection::InOut) {
                if (formal_ty->isIntegral()) {
                    b.assign(temp, lower_streaming_concat(*sc, pty, b, l), l);
                } else {
                    store_stream(temp, pty, *formal_ty, *sc, b, l);
                }
            }
            args.push_back(temp);
            outs.push_back(CopyOutArg{ temp, sc, formal_ty, default_scope_ });
            continue;
        }
        if (is_agg_abi_ref(pty)) {
            // An unpacked aggregate actual passes by pointer (LRM 13.5.1 copies at
            // the boundary; the callee copies the pointee into its frame Local).
            // slang wraps an output / inout actual in an AssignmentExpression;
            // unwrap to the bound lvalue.
            //
            // A struct-bearing type has canonical aggregate storage already, so an
            // `input` hands over the actual's own storage. Everything else goes
            // through a canonical temp:
            //   - a flat (scalar-element) array's module storage may have no z
            //     plane (mark_never_z), which the callee's formal has; and
            //   - an `output` / `inout` write must reach the actual through the
            //     ordinary store path (emit_call_copyouts), or the callee's raw
            //     memcpy through the actual's pointer would leave the signal's
            //     wait queue unserviced -- `always @(s.a)` would not wake.
            const bool        flat = !contains_struct_ref(pty);
            // TODO: #976, an SV subroutine's argument ignores a cast that is written.
            const Expression& src  = unwrap_conversion(argument_source(*actuals[i]));
            if (is_handle_expr(src)) {
                // A dynamic array or queue actual for a fixed-size formal: only an
                // output has no size to check, the formal being what the actual is
                // assigned from (LRM 7.5.1, 7.10.2). The temp is the canonical
                // aggregate the callee copies out through, and the caller assigns
                // the actual from it after the call.
                if (dir != slang::ast::ArgumentDirection::Out) {
                    throw LowerError{ ErrorReason::Unsupported,
                                      E(80),
                                      std::string(kMixedArrayArgument),
                                      to_source_span(src.sourceRange) };
                }
                const ir::Place temp = make_canonical_agg_temp(pty, b, l);
                args.push_back(temp);
                outs.push_back(CopyOutArg{ temp, &src, formal_ty, default_scope_ });
                continue;
            }
            // A slice is a legal whole-array actual (LRM 7.4.5): same element
            // count, so it copies element-wise into the temp like any array.
            const bool lvalue_shape =
              is_struct_lvalue_shape(src) ||
              (flat && src.kind == ExpressionKind::RangeSelect && is_unpacked_array(src));
            if (!lvalue_shape) {
                if (dir != slang::ast::ArgumentDirection::In) {
                    // An output / inout actual must be valid on the left-hand
                    // side of a procedural assignment (LRM 13.5), and slang
                    // enforces that upstream ("expression is not assignable"),
                    // so what reaches here is an assignable form this path
                    // cannot decompose into a copy-back home.
                    unsupported(E(271),
                                flat ? "whole-array argument must be a variable or slice"
                                     : "aggregate argument must be a variable");
                }
                // A formal takes the type's default where the value does not fit.
                args.push_back(agg_input_actual(src, pty, b, l).value);
                continue;
            }
            // A DPI open-array actual is copied to the heap by Dpi.cpp when needed,
            // so pass a variable or its simple slice directly instead of a stack temp.
            const auto is_named = [](const Expression& e) {
                return e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue;
            };
            const bool direct_dpi_oa =
              caller_copies && !is_positional_array_slice(src) && !is_dyn_array(src) &&
              (is_named(src) || (src.kind == ExpressionKind::RangeSelect &&
                                 is_unpacked_array(src.as<RangeSelectExpression>().value()) &&
                                 is_named(src.as<RangeSelectExpression>().value())));
            if (passes_own_storage(formals, actuals, i, pty) || direct_dpi_oa) {
                args.push_back(lower_lvalue(
                  src, b, dir == slang::ast::ArgumentDirection::In ? Access::Read : Access::Write));
                continue;
            }
            const ir::Place temp = make_canonical_agg_temp(pty, b, l);
            if (dir != slang::ast::ArgumentDirection::Out) {
                // An indexed slice fills the temp position-wise (it has no
                // anchored lvalue to copy from); anything else copies whole.
                if (is_positional_array_slice(src)) {
                    emit_indexed_slice_copy(src.as<RangeSelectExpression>(),
                                            temp,
                                            /*into_slice=*/false,
                                            b,
                                            l);
                } else {
                    emit_agg_copy(temp, lower_lvalue(src, b, Access::Read), pty, b, l);
                }
            }
            if (dir != slang::ast::ArgumentDirection::In) {
                outs.push_back(CopyOutArg{ temp, &src, formal_ty, default_scope_ });
            }
            args.push_back(temp);
            continue;
        }
        // A container actual passes one handle lvalue: the callee deep-copies it in
        // (input / inout) and copies its frame handle back out through it (output /
        // inout). slang wraps an output / inout actual in an AssignmentExpression;
        // unwrap to the bound lvalue.
        if (is_handle_ref(pty)) {
            const Expression* actual = actuals[i];
            if (actual->kind == ExpressionKind::Assignment) {
                actual = &actual->as<AssignmentExpression>().left();
            }
            // An input actual of another kind arrives under the conversion slang
            // puts on it; an output or inout actual is the bare lvalue.
            const Expression& src = unwrap_conversion(argument_source(*actuals[i]));
            if (src.type->getCanonicalType().kind == SymbolKind::FixedSizeUnpackedArrayType) {
                // A fixed-size array for a dynamic array or queue formal: the copy
                // in is the assignment `formal = actual` (LRM 7.5.1, 7.10.2), which
                // has no size to check. An output or inout would assign the other
                // way round.
                if (dir != slang::ast::ArgumentDirection::In) {
                    throw LowerError{ ErrorReason::Unsupported,
                                      E(80),
                                      std::string(kMixedArrayArgument),
                                      to_source_span(src.sourceRange) };
                }
                const ir::Place temp = make_arg_temp(pty, b, l);
                const Fits      fits = emit_fixed_array_into_container(temp, pty, src, b, l);
                if (fits) {
                    emit_unless(*fits, b, l, [&] { b.container_delete(temp, l); });
                }
                args.push_back(temp);
                continue;
            }
            if (dir == slang::ast::ArgumentDirection::In) {
                if (is_handle_expr(src) && !passes_own_storage(formals, actuals, i, pty)) {
                    const ir::Place temp = make_arg_temp(pty, b, l);
                    b.container_copy(temp, lower_lvalue(src, b, Access::Read), l);
                    args.push_back(temp);
                    continue;
                }
                // C is handed the variable under any conversion: its type is the formal's.
                args.push_back(lower_lvalue(caller_copies ? src : *actual, b, Access::Read));
                continue;
            }
            if (!passes_own_storage(formals, actuals, i, pty)) {
                // Hand the callee a temp of its formal's type and assign the temp to
                // the actual after the call (LRM 13.5: copy-out is an assignment). The
                // temp of a queue has no bound: the callee applies its formal's, and
                // reports what that cuts off.
                const ir::Place temp = make_arg_temp(without_bound(pty), b, l);
                if (dir == slang::ast::ArgumentDirection::InOut) {
                    b.container_copy(temp, lower_lvalue(src, b, Access::Read), l);
                }
                args.push_back(temp);
                // LRM 35.6.2: C's array is assigned on return, and waiters see a change. An
                // assignment that could also create an associative entry is always made.
                // TODO: #448, an assignment of an equal array wakes them.
                outs.push_back(
                  CopyOutArg{ temp, &src, formal_ty, default_scope_, caller_copies && !selects_entry(src) });
                continue;
            }
            args.push_back(lower_lvalue(src, b, Access::Write));
            continue;
        }
        if (dir == slang::ast::ArgumentDirection::In) {
            // A string actual passes as-is (no width to resize to); the callee's
            // copy-in gives value semantics.
            args.push_back(is_string_ref(pty) ? lower_expr(*actuals[i], b)
                                              : coerce(lower_expr(*actuals[i], b), *actuals[i]->type, pty, b, l));
            continue;
        }
        // slang models an output / inout actual as an AssignmentExpression whose
        // left side is the caller lvalue; unwrap it to the bound expression.
        const Expression* actual = actuals[i];
        if (actual->kind == ExpressionKind::Assignment) {
            actual = &actual->as<AssignmentExpression>().left();
        }
        if (is_string_ref(pty) != is_string_expr(*actual)) {
            // Backstop, not a gap: the copy-out is an assignment from the formal
            // to the actual, and neither direction of string <-> packed is
            // assignment compatible (LRM 6.16 wants an explicit cast), so slang
            // already rejects the mismatch at the call ("value of type 'string'
            // cannot be assigned to ..."). If one ever reached here the caller
            // temp would carry the FORMAL's type and both hops would need a
            // conversion -- StrFromPacked in, StrToPacked back -- which neither
            // `coerce` (a plane resize) nor a plain `assign` performs.
            illegal(E(272), "an output/inout string argument requires a string actual (LRM 6.16)");
        }
        const ir::Place temp = make_arg_temp(pty, b, l);
        if (dir == slang::ast::ArgumentDirection::InOut) {
            // Copy-in: temp = (parameter type) actual. A string handle passes with
            // no resize (the write deep-copies it), like the In case above.
            const ir::Index in = is_string_ref(pty) ? lower_expr(*actual, b)
                                                    : coerce(lower_expr(*actual, b), *actual->type, pty, b, l);
            b.assign(temp, in, l);
        }
        args.push_back(temp);
        outs.push_back(CopyOutArg{ temp, actual, &formals[i]->getType(), default_scope_ });
    }
    return args;
}

// A default argument value that reads an earlier formal is illegal (LRM 13.5.3), and
// accepted with a warning: it reads the value of that argument in this call, in the type of
// the formal, and the actual is not evaluated again. A `ref` formal stands for the variable
// that was passed, and a value that is passed as it is stands for itself. What is passed by
// pointer, and a string, is copied to a temp, so that the default reads the value as passed
// (a bounded queue formal truncates, 7.10.5) whatever is written in between. An `input` formal
// is then passed the copy, so that it and the default agree.
void Lowerer::bind_earlier_args(std::span<const FormalArgumentSymbol* const> formals,
                                std::span<const Expression* const>           actuals,
                                std::span<ir::Operand>                       args,
                                size_t                                       i,
                                hir::Builder&                                b,
                                ir::SourceLoc                                l,
                                EarlierArgs&                                 bound) {
    slang::SmallVector<std::pair<const FormalArgumentSymbol*, size_t>, 2> read;
    FormalArgumentSymbol::findEarlierReferences(formals, i, read);
    for (const auto& [formal, j] : read) {
        if (std::ranges::contains(bound, formal, [](const auto& e) { return e.first; })) {
            continue;
        }
        if (formals[j]->direction == slang::ast::ArgumentDirection::Ref) {
            bound.emplace_back(formal, args[j]);
            continue;
        }
        // A DPI open-array formal has its actual's type (build_call_args).
        const slang::ast::Type& type = formals[j]->getType();
        const ir::Ref           ty   = lower_type(
          type.getCanonicalType().kind == SymbolKind::DPIOpenArrayType ? *argument_source(*actuals[j]).type : type);
        const auto* value = std::get_if<ir::Index>(&args[j]);
        if (value != nullptr && !is_string_ref(ty)) {
            bound.emplace_back(formal, *value);
            continue;
        }
        const ir::Place temp = is_agg_abi_ref(ty) ? make_canonical_agg_temp(ty, b, l) : make_arg_temp(ty, b, l);
        if (value != nullptr) {
            b.assign(temp, *value, l);
        } else {
            emit_place_copy(temp, std::get<ir::Place>(args[j]), ty, b, l);
        }
        bound.emplace_back(formal, temp);
        if (formals[j]->direction == slang::ast::ArgumentDirection::In) {
            args[j] = value != nullptr ? ir::Operand{ b.load(temp, l) } : ir::Operand{ temp };
        }
    }
}

const ir::Operand* Lowerer::earlier_arg(const ValueSymbol& vs) const {
    const auto it = std::ranges::find(default_scope_.earlier_args, &vs, [](const auto& e) { return e.first; });
    return it == default_scope_.earlier_args.end() ? nullptr : &it->second;
}

// A non-lvalue aggregate actual bound to an `input` formal, as the pointer
// operand the by-value ABI wants. LRM 13.5 allows ANY expression as an input
// actual, and 13.5.1 copies it into the subroutine area, so the value only
// needs a home the callee's copy-in can read.
//
// A call result already has one: the callee wrote it through the caller-side
// out-param temp that is the call's lvalue (the fact agg_return_operand also
// relies on), so it passes directly, evaluated once, and the callee's copy-in
// is the only copy. Everything else — a `'{...}` pattern, an aggregate `?:`,
// a bare concatenation literal — is built into a fresh canonical temp by the
// ordinary aggregate store path, which also owns the diagnostic for any form
// assignment cannot lower either. Each call site gets its own temp
// (make_canonical_agg_temp): a frame Local inside a subroutine, fresh per
// frame, so recursion and two actuals in one expression cannot alias; or a
// module signal in a process, safe to reuse across calls because the callee
// copies the pointee into its own frame before the caller can refill it.
Lowerer::Checked<ir::Place> Lowerer::agg_input_actual(const Expression& src,
                                                      ir::Ref           pty,
                                                      hir::Builder&     b,
                                                      ir::SourceLoc     l) {
    if (src.kind == ExpressionKind::Call) {
        return { lower_lvalue(src, b, Access::Read), {} };
    }
    if (src.kind == ExpressionKind::RangeSelect) {
        // TODO: a slice of a struct-bearing array as a whole-array actual
        // (LRM 7.4.5). The backend has no aggregate-element slice copy
        // (agg_return_operand hits the same wall), so staging it here would
        // only move the failure later. A flat array's slice never arrives:
        // it is an lvalue shape at the call site.
        unsupported(E(273), "a slice of a struct-bearing array argument is not supported");
    }
    const ir::Place temp = make_canonical_agg_temp(pty, b, l);
    const Fits      fits = emit_checked_store(Dest::New, temp, pty, src, b, l);
    return { temp, fits };
}

// The expression that names an argument's storage: slang wraps an output / inout actual in
// an assignment, and converts an actual implicitly. A cast that is written is a value of its
// own type (LRM 6.24), so it stays unless that type matches the operand's (6.22.1) and the
// cast changes nothing.
const Expression& Lowerer::argument_source(const Expression& actual) {
    const Expression* e = &actual;
    // An input actual can be an assignment too, whose right side is a value (LRM 11.3.6).
    if (const auto* bound = actual.as_if<AssignmentExpression>();
        bound != nullptr && bound->right().kind == ExpressionKind::EmptyArgument) {
        e = &bound->left();
    }
    while (e->kind == ExpressionKind::Conversion) {
        const auto& conversion = e->as<ConversionExpression>();
        if (regroups_bits(conversion) || ((conversion.conversionKind == ConversionKind::Explicit ||
                                           conversion.conversionKind == ConversionKind::BitstreamCast) &&
                                          !conversion.type->isMatching(*conversion.operand().type))) {
            break;
        }
        e = &conversion.operand();
    }
    return *e;
}

// Whether the place `e` names lies in an element of an associative array, which an assignment
// creates where it is missing (LRM 7.8.7).
bool Lowerer::selects_entry(const Expression& e) {
    switch (e.kind) {
        case ExpressionKind::ElementSelect: {
            const Expression& value = e.as<ElementSelectExpression>().value();
            return is_assoc(value) || selects_entry(value);
        }
        case ExpressionKind::RangeSelect:
            return selects_entry(e.as<RangeSelectExpression>().value());
        case ExpressionKind::MemberAccess:
            return selects_entry(e.as<MemberAccessExpression>().value());
        default:
            return false;
    }
}

bool Lowerer::is_dpi_import(const FormalArgumentSymbol& formal) {
    const auto* sub = formal.getParentScope()->asSymbol().as_if<slang::ast::SubroutineSymbol>();
    return sub != nullptr && sub->flags.has(MethodFlags::DPIImport);
}

// Whether C may be handed actual `i` itself, where the caller would otherwise copy it: only
// if nothing can tell the two apart. The import cannot call back into the design (LRM
// 35.5.3), the actual is a whole variable that is no `ref` formal, and no other argument can
// share its storage while one of the two is written.
bool Lowerer::import_may_take_storage(std::span<const FormalArgumentSymbol* const> formals,
                                      std::span<const Expression* const>           actuals,
                                      size_t                                       i) {
    const auto& sub = formals[i]->getParentScope()->asSymbol().as<slang::ast::SubroutineSymbol>();
    if (sub.flags.has(MethodFlags::DPIContext)) {
        return false;
    }
    const Expression& src = argument_source(*actuals[i]);
    if (src.kind != ExpressionKind::NamedValue && src.kind != ExpressionKind::HierarchicalValue) {
        return false;
    }
    const ValueSymbol& variable = src.as<ValueExpressionBase>().symbol;
    if (variable.kind == SymbolKind::ClassProperty || SpeculationScan::is_ref_formal(variable)) {
        return false;
    }
    const bool writes = formals[i]->direction != slang::ast::ArgumentDirection::In;
    for (size_t j = 0; j < formals.size(); ++j) {
        const slang::ast::Type& other = formals[j]->getType().getCanonicalType();
        const bool other_by_address   = other.isUnpackedArray() || other.isUnpackedStruct() ||
                                      other.isUnpackedUnion() || other.as_if<slang::ast::DPIOpenArrayType>();
        const bool other_writes = formals[j]->direction != slang::ast::ArgumentDirection::In;
        if (j != i && ((writes && (other_writes || other_by_address)) || (other_by_address && other_writes)) &&
            may_overlap(src, argument_source(*actuals[j]), Sharing::OneStorage)) {
            return false;
        }
    }
    return true;
}

// Assign each output / inout temp to the variable its actual names at the return (LRM 13.5,
// 4.9.7), so an `inout` actual's indices are evaluated at the call and again here.
void Lowerer::emit_call_copyouts(const std::vector<CopyOutArg>& outs, hir::Builder& b, ir::SourceLoc l) {
    for (const CopyOutArg& oc : outs) {
        const Restore<DefaultScope>              scope(default_scope_, oc.scope);
        const AssignTarget                       target = bind_target(*oc.actual, b);
        if (!oc.only_if_changed) {
            write_target_from(target, oc.temp, *oc.formal_ty, b, l, {}, /*last_use=*/true);
            continue;
        }
        const ir::Index same = b.agg_eq(oc.temp,
                                        std::get<ir::Place>(target.storage),
                                        lower_type(*oc.formal_ty),
                                        ir::AggEqMode::Case,
                                        l);
        b.open_region();
        const ir::ExtraSlice nothing = b.close_region();
        b.open_region();
        write_target_from(target, oc.temp, *oc.formal_ty, b, l, {}, /*last_use=*/true);
        const ir::ExtraSlice assign = b.close_region();
        b.cond(same, nothing, assign, l);
    }
}

// The type of an unbounded queue in place of a bounded one; any other type as it is.
ir::Ref Lowerer::without_bound(ir::Ref type) {
    ir::Type t = std::get<ir::Type>(module_.pool.get(type));
    if (t.kind != ir::Type::Kind::Queue || t.left == 0) {
        return type;
    }
    t.left = 0;
    return module_.pool.put(ir::Item{ t });
}

// Whether a subroutine is handed the storage of aggregate or container actual `i` itself,
// rather than a temporary of its formal's type. A DPI import copies nothing in or out, so C
// is handed an actual only where a copy could not be told apart from it
// (import_may_take_storage).
//
// An aggregate callee copies its formal in from the pointer it is given, so an `input` of
// canonical aggregate storage (a type that holds a struct) goes by its own pointer. A flat
// array's module storage may lack the z plane the formal has (mark_never_z), and an `output`
// or `inout` write has to reach the actual as an assignment, or its waiters do not wake.
//
// A container callee copies its `input` formal in from the handle it is given, as a
// container of its formal's type, so the actual has to be one of that kind. An `output` or
// `inout` always has a temporary: the actual is assigned when the subroutine returns, like
// one of any other type (LRM 13.5).
bool Lowerer::passes_own_storage(std::span<const FormalArgumentSymbol* const> formals,
                                 std::span<const Expression* const>           actuals,
                                 size_t                                       i,
                                 ir::Ref                                      formal_ty) {
    if (is_dpi_import(*formals[i])) {
        return import_may_take_storage(formals, actuals, i);
    }
    const bool in = formals[i]->direction == slang::ast::ArgumentDirection::In;
    if (!is_handle_ref(formal_ty)) {
        return in && contains_struct_ref(formal_ty);
    }
    const Expression& actual    = unwrap_conversion(argument_source(*actuals[i]));
    const ir::Ref     actual_ty = lower_type(*actual.type);
    return in &&
           std::get<ir::Type>(module_.pool.get(actual_ty)).kind == std::get<ir::Type>(module_.pool.get(formal_ty)).kind;
}

// Copy the value at place `src` into place `dst`, both of `type`, with assignment's
// value semantics: a container or an unpacked aggregate deep-copies, anything else (a string included) is one Load and
// Store.
void Lowerer::emit_place_copy(ir::Place dst, ir::Place src, ir::Ref type, hir::Builder& b, ir::SourceLoc l) {
    if (is_handle_ref(type)) {
        b.container_copy(dst, src, l);
    } else if (is_agg_abi_ref(type)) {
        emit_agg_copy(dst, src, type, b, l);
    } else {
        b.assign(dst, b.load(src, l), l);
    }
}

// Whether an expression names a whole PLACE a `ref` can alias (LRM 13.5.2), as
// opposed to a partial selection of one. A place is a named variable, an
// element of an unpacked array / dynamic array / queue / associative array, a
// member of an unpacked struct, or a class property — composed to any depth.
//
// The exclusion is a bit or part select of a packed value: that is a sub-slot
// bit range, not an addressable object, so no pointer can name it. slang
// already rejects it ("only variables, class properties, and members of
// unpacked structs and arrays are allowed"); this is the backstop.
bool Lowerer::is_whole_ref_actual(const Expression& a) {
    switch (a.kind) {
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue:
            return true;
        case ExpressionKind::ElementSelect: {
            // An element of any unpacked collection is a whole place; a select of
            // a PACKED value is a bit select, which is not.
            const auto& es = a.as<ElementSelectExpression>();
            return is_unpacked_container(*es.value().type) && is_whole_ref_actual(es.value());
        }
        case ExpressionKind::MemberAccess: {
            // An unpacked-struct member or a class property is a whole place. A
            // PACKED struct / union member is a part select of the flat value, so
            // it is not.
            const auto& ma = a.as<MemberAccessExpression>();
            if (ma.member.kind == SymbolKind::ClassProperty) {
                // The object body is reached through the handle, so the handle
                // expression itself need not be a place.
                return true;
            }
            return is_unpacked_struct(*ma.value().type) && is_whole_ref_actual(ma.value());
        }
        default:
            return false;
    }
}

// Lower a ref actual (LRM 13.5.2) to its lvalue: the backend turns that lvalue
// into the fat ref the callee aliases live (ref_actual_arg), including the
// relocation epoch when the place is rooted inside a container's heap storage.
ir::Place Lowerer::lower_ref_actual(const Expression& actual, hir::Builder& b) {
    const Expression* a = &actual;
    // slang may wrap a ref actual in an AssignmentExpression (as for out/inout);
    // unwrap to the bound lvalue.
    if (a->kind == ExpressionKind::Assignment) {
        a = &a->as<AssignmentExpression>().left();
    }
    if (!is_whole_ref_actual(*a)) {
        // A select of a packed value or a slice is not in LRM 13.5.2's list of
        // what may be passed by reference.
        const bool select = a->kind == ExpressionKind::RangeSelect ||
                            (a->kind == ExpressionKind::ElementSelect &&
                             !is_unpacked_container(*a->as<ElementSelectExpression>().value().type)) ||
                            (a->kind == ExpressionKind::MemberAccess &&
                             a->as<slang::ast::MemberAccessExpression>().value().type->isIntegral());
        if (select) {
            illegal(E(274),
                    "ref argument actual must be a whole variable, element, member or "
                    "class property, not a bit or part select (LRM 13.5.2: \"Only the following shall be legal "
                    "to pass by reference\")");
        }
        unsupported(E(275),
                    "ref argument actual of this form is not supported (only a variable, element, unpacked "
                    "struct member or class property)");
    }
    return lower_lvalue(*a, b, Access::Write);
}

// A fresh, anonymous storage cell for an output / inout call argument, returned
// as a place. Inside a function / task caller it is a per-call frame
// Local; in a process it is a module Signal (a process has no frame). The same
// place is reused for copy-in, the call operand, and copy-out.
ir::Place Lowerer::make_arg_temp(ir::Ref type, hir::Builder& b, ir::SourceLoc l) {
    return make_temp_cell(type, "taskarg").lv(b, l);
}

// A fresh canonical-aggregate array temp for a by-value whole-array actual: a
// per-call frame Local inside a function / task (which build_frame_layout gives
// canonical aggregate storage), or a force_agg module Signal in a process
// (whose flat storage would otherwise be may-z-narrowed). Either way its layout
// is memcpy-compatible with the callee's canonical aggregate formal.
ir::Place Lowerer::make_canonical_agg_temp(ir::Ref type, hir::Builder& b, ir::SourceLoc l) {
    return make_temp_cell(type, "aggarg", /*force_agg=*/true).lv(b, l);
}

ir::Place Lowerer::temporary(ir::Ref type, ir::Builder& mir, ir::SourceLoc loc) {
    // Only copies reach it, which give it the layout of what is copied (ir::mark_never_z).
    return make_temp_cell(type, "copy").lv(mir, loc);
}

} // namespace clotho::lower
