#include "ir/BackendCheck.h"

#include <string_view>

#include "ir/CallGraph.h"
#include "ir/DesignQueries.h"
#include "ir/TypeModel.h"
#include "ir/plan/VcdPlan.h"

namespace clotho::ir {

namespace {

// Mirrors ReactiveSafetyChecker (lower/Scans.cpp) on the IR.
std::optional<std::string> reactive_body_refusal(const std::string& where, const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        switch (ir.tag(static_cast<Index>(k))) {
            case Inst::Tag::StoreNbDelay:
            case Inst::Tag::StoreNbEvent:
            case Inst::Tag::StoreInertialDelay:
                // TODO: delayed/event NBA in Reactive (LRM 4.4.2.8 does not settle which slot's region commits it).
                return "a delayed or event-controlled nonblocking assignment in "
                       "reactive code (the action block of a concurrent assertion, "
                       "here in '" +
                       where + "') is not supported";
            case Inst::Tag::ExpectWait:
                return "an `expect` inside reactive code (the action block of a "
                       "concurrent assertion) is not supported: it blocks the "
                       "executing process until its property completes, and an "
                       "action block is a zero-time thunk the reactive drain "
                       "resumes exactly once";
            default:
                break;
        }
    }
    return std::nullopt;
}

// LRM 4.4.2.8. Resume-once processes may not suspend or stage NBAs.
std::optional<std::string> resume_once_refusal(const Ir& ir, std::string_view region, std::string_view what) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        switch (ir.tag(static_cast<Index>(k))) {
            case Inst::Tag::Delay:
            case Inst::Tag::Wait:
                // TODO: suspendable Observed/Re-NBA bodies.
                return "a timing control in a " + std::string(region) + "-region process (" + std::string(what) +
                       ") is not supported";
            case Inst::Tag::StoreNb:
            case Inst::Tag::StoreNbGated:
            case Inst::Tag::StoreNbDelay:
            case Inst::Tag::StoreNbEvent:
            case Inst::Tag::StoreInertialDelay:
            case Inst::Tag::EventTriggerNb:
            case Inst::Tag::EventTriggerNbDelayed:
                // LRM 4.4.2.8, 14.16.
                return "a nonblocking assignment in a " + std::string(region) + "-region process (" +
                       std::string(what) + ") is not supported";
            default:
                break;
        }
    }
    return std::nullopt;
}

// Why code the reactive regions run cannot be scheduled.
std::optional<std::string> reactive_refusal(const Module& m, const CallGraph& calls) {
    const std::vector<bool> reactive = DesignQueries::find_reactive_fns(m, calls);
    for (size_t k = 0; k < m.function_count(); ++k) {
        if (reactive[k]) {
            const Function& f = m.function(static_cast<FunctionId>(k));
            if (auto refusal = reactive_body_refusal(f.name, f.ir)) {
                return refusal;
            }
        }
    }
    for (const Process& p : m.processes()) {
        std::optional<std::string> refusal;
        if (p.activation == Activation::Observed) {
            refusal = resume_once_refusal(p.ir, "Observed", "property evaluation, LRM 4.4.2.5");
        } else if (p.activation == Activation::ReNba) {
            refusal = resume_once_refusal(p.ir, "Re-NBA", "clocking block drives, LRM 4.4.2.8");
        }
        if (refusal) {
            return refusal;
        }
    }
    return std::nullopt;
}

// Whether the storage of the place `lv` is aggregate storage, for a place that is an unpacked
// array. `fn` is the function `ir` belongs to, or null.
bool place_in_agg_storage(const Module& m, const Function* fn, const Ir& ir, Index lv) {
    const auto of_signal = [&](Signal sig) {
        const SignalInfo& info = m.signal(sig);
        return types::signal_in_agg_storage(m.pool, info.type, info.force_agg);
    };
    while (true) {
        const Inst::Payload& p = ir.payload(lv);
        switch (ir.tag(lv)) {
            case Inst::Tag::Signal:
                return of_signal(p.signal);
            case Inst::Tag::IfaceSignal:
                return of_signal(ir.extra_data<IfaceMember>(p.op_extra.extra).signal);
            case Inst::Tag::Local:
                return types::local_in_agg_storage(m.pool, fn->local_types[p.local.index]);
            case Inst::Tag::ArrSlice:
                lv = p.op_extra.op;
                continue;
            case Inst::Tag::ElemSelect:
                // An element of a fixed array lies in the array's storage.
                if (types::type_of(m.pool, place_type(m, fn, ir, p.op_extra.op)).kind == Type::Kind::UnpackedArray) {
                    lv = p.op_extra.op;
                    continue;
                }
                return true;
            default:
                // A member of a struct, an element of a container, a property of an object and
                // the result of a call are all in aggregate storage.
                return true;
        }
    }
}

// Whether walking the path of the place `lv` reaches an unpacked-array slice of aggregate
// storage, which the backend cannot address. False for a value.
bool walks_agg_slice(const Module& m, const Function* fn, const Ir& ir, Index lv) {
    switch (ir.tag(lv)) {
        case Inst::Tag::ArrSlice:
            if (place_in_agg_storage(m, fn, ir, ir.payload(lv).op_extra.op)) {
                return true;
            }
            break;
        case Inst::Tag::BitSelect:
        case Inst::Tag::PartSelect:
        case Inst::Tag::DynPartSelect:
        case Inst::Tag::ElemSelect:
        case Inst::Tag::MemberSelect:
        case Inst::Tag::AssocSelect:
        case Inst::Tag::AssocDefault:
            break;
        default:
            return false;
    }
    // The key of an associative array can be a place too.
    bool found = false;
    ir.for_each_operand(lv, [&](Index o) { found = found || walks_agg_slice(m, fn, ir, o); });
    return found;
}

// Whether `i` only extends the path of a place, which the operation that uses the place walks.
bool is_path_step(Inst::Tag t) {
    switch (t) {
        case Inst::Tag::BitSelect:
        case Inst::Tag::PartSelect:
        case Inst::Tag::DynPartSelect:
        case Inst::Tag::ElemSelect:
        case Inst::Tag::ArrSlice:
        case Inst::Tag::MemberSelect:
        case Inst::Tag::AssocSelect:
        case Inst::Tag::AssocDefault:
            return true;
        default:
            return false;
    }
}

// The DPI import the call `i` runs and the actuals it passes, or a null function.
std::pair<const Function*, ExtraSlice> dpi_call(const Module& m, const Ir& ir, Index i) {
    if (ir.tag(i) == Inst::Tag::Call) {
        const auto      ci = ir.extra_data<CallInfo>(ir.payload(i).extra);
        const Function& f  = m.function(ci.func);
        if (f.is_dpi) {
            return { &f, ci.args };
        }
    } else if (ir.tag(i) == Inst::Tag::CallVirtual) {
        const auto vci = ir.extra_data<VirtualCallInfo>(ir.payload(i).extra);
        if (vci.via_handle() && !m.vif_methods[vci.slot].empty()) {
            const Function& f = m.function(m.vif_methods[vci.slot].front());
            if (f.is_dpi) {
                return { &f, vci.actuals() };
            }
        }
    }
    return { nullptr, {} };
}

// Why the instruction `i` cannot be lowered. The dump of the whole design is refused at its
// first `$dumpvars`, so `vcd` is the answer for it.
std::optional<std::string> inst_refusal(const Module&                     m,
                                        const Function*                   fn,
                                        const Ir&                         ir,
                                        Index                             i,
                                        bool                              ambiguous_exit,
                                        const std::optional<std::string>& vcd) {
    bool slice = false;
    ir.for_each_operand(i, [&](Index o) { slice = slice || walks_agg_slice(m, fn, ir, o); });
    if (slice) {
        return "aggregate-element unpacked-array slice not supported";
    }
    if (const auto [callee, actuals] = dpi_call(m, ir, i); callee != nullptr) {
        const std::span<const Index> args = ir.region(actuals);
        for (size_t k = 0; k < args.size() && k < callee->dpi_arg_ctypes.size(); ++k) {
            if (callee->dpi_arg_ctypes[k] != DpiCType::OpenArray) {
                continue;
            }
            if (auto refusal =
                  dpi_open_array_refusal(m.pool, place_type(m, fn, ir, args[k]), callee->dpi_arg_elem_ctypes[k])) {
                return refusal;
            }
        }
        return std::nullopt;
    }
    const auto mem = [&](const char* task, Index target, Ref loaded, Ref base_type, uint32_t slice_kind) {
        return mem_target_refusal(m.pool,
                                  task,
                                  slice_kind != kMemSliceNone ? base_type : loaded,
                                  loaded,
                                  place_in_agg_storage(m, fn, ir, target));
    };
    switch (ir.tag(i)) {
        case Inst::Tag::ReadMem:
        case Inst::Tag::WriteMem: {
            const auto info = ir.extra_data<ReadMemInfo>(ir.payload(i).op_extra.extra);
            return mem(ir.tag(i) == Inst::Tag::WriteMem ? "$writemem" : "$readmem",
                       info.target,
                       info.type,
                       info.base_type,
                       info.slice);
        }
        case Inst::Tag::FreadMem: {
            const auto info = ir.extra_data<FreadMemInfo>(ir.payload(i).op_extra.extra);
            return mem("$fread", info.target, info.type, info.base_type, info.slice);
        }
        case Inst::Tag::DumpVars:
            return vcd;
        case Inst::Tag::ProgramExit:
            if (ambiguous_exit) {
                // TODO: `$exit` in a subroutine reached by multiple thread origins (LRM 24.7).
                return "`$exit` in a subroutine reachable from more than one program "
                       "instance's `initial` procedures, or from an `initial` and from "
                       "code that is not one, is not supported: LRM 24.7 answers by "
                       "where the calling thread originates and this body is lowered "
                       "once for every caller";
            }
            return std::nullopt;
        default:
            return std::nullopt;
    }
}

} // namespace

std::optional<std::string> mem_target_refusal(const InternPool& pool,
                                              const char*       task,
                                              Ref               named,
                                              Ref               loaded,
                                              bool              in_agg) {
    const Type& named_ty = types::type_of(pool, named);
    const bool  container =
      named_ty.kind == Type::Kind::Queue || named_ty.kind == Type::Kind::Assoc || named_ty.kind == Type::Kind::DynArray;
    // A memory in a signal's flat storage is one of integral or real values, or of strings.
    if (!container && !in_agg) {
        if (types::is_string_leaf_array(pool, loaded)) {
            return std::string(task) + " target is an array of strings, which is not supported";
        }
        return std::nullopt;
    }
    const Type& leaf = types::type_of(pool, types::leaf_type(pool, container ? named_ty.element : loaded));
    if (leaf.kind == Type::Kind::DynArray || leaf.kind == Type::Kind::Queue || leaf.kind == Type::Kind::Assoc) {
        return std::string(task) + " target is an array of dynamic arrays, queues or associative "
                                   "arrays, which is not supported";
    }
    const bool plain = leaf.kind == Type::Kind::Logic || leaf.kind == Type::Kind::LogicNeverZ ||
                       leaf.kind == Type::Kind::Bit || leaf.kind == Type::Kind::PackedArray ||
                       leaf.kind == Type::Kind::Real || leaf.kind == Type::Kind::ShortReal ||
                       (leaf.kind == Type::Kind::Struct && leaf.is_packed);
    if (!plain) {
        return std::string(task) + " target's elements are not integral or real values";
    }
    return std::nullopt;
}

std::optional<std::string> dpi_open_array_refusal(const InternPool& pool, Ref actual, DpiCType elem) {
    const Type& at = types::type_of(pool, actual);
    if (at.kind == Type::Kind::DynArray) {
        // LRM 7.5. Packed dynamic arrays are not yet supported.
        const bool named_scalar =
          elem == DpiCType::Byte || elem == DpiCType::Shortint || elem == DpiCType::Int || elem == DpiCType::Longint;
        const Type& et       = types::type_of(pool, at.element);
        const bool  integral = et.kind != Type::Kind::String && et.kind != Type::Kind::DynArray &&
                               et.kind != Type::Kind::Queue && et.kind != Type::Kind::Assoc &&
                               !types::is_aggregate(pool, at.element);
        if (!named_scalar || (integral && pool.layout(at.element).domain == Domain::Four)) {
            return "DPI open-array over a dynamic array supports only "
                   "byte/shortint/int/longint (zero-copy) elements so far";
        }
        return std::nullopt;
    }
    if (at.kind != Type::Kind::UnpackedArray) {
        // TODO: queue open-array actuals.
        return "DPI open-array actual must be a fixed-size unpacked "
               "array or dynamic array (queue deferred)";
    }
    return std::nullopt;
}

std::optional<std::string> vcd_var_refusal(const Module& m, Signal sig) {
    const SignalInfo& info = m.signal(sig);
    if (info.name.empty() || info.is_event) {
        return std::nullopt;
    }
    const types::VcdForm form = types::vcd_form(m.pool, info.type, info.vcd.var_type);
    if (const char* what = types::vcd_element_refusal(form); what != nullptr) {
        // Compiler-synthesized temporaries (SourceLoc{0}) are skipped.
        if (info.loc == SourceLoc{ 0 }) {
            return std::nullopt;
        }
        return std::string("VCD dump of ") + what + " signal '" + info.name + "' is not supported";
    }
    // TODO: multidimensional arrays need per-dimension index naming.
    if (form == types::VcdForm::Multidimensional && !types::signal_in_agg_storage(m.pool, info.type, info.force_agg)) {
        return "VCD dump of multidimensional array '" + info.name + "' is not supported";
    }
    return std::nullopt;
}

std::optional<BackendError> check_backend(const Module& m) {
    const CallGraph calls{ m };
    if (auto refusal = reactive_refusal(m, calls)) {
        return BackendError{ ErrorReason::Unsupported, std::move(*refusal) };
    }
    const DesignQueries::ProgramExits         exits = DesignQueries::find_program_exits(m, calls);
    std::optional<std::optional<std::string>> vcd; // computed at the first `$dumpvars`
    const auto check_body = [&](const Function* fn, const Ir& ir, bool ambiguous_exit) -> std::optional<BackendError> {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto i = static_cast<Index>(k);
            if (is_path_step(ir.tag(i))) {
                continue;
            }
            if (ir.tag(i) == Inst::Tag::DumpVars && !vcd) {
                vcd.emplace();
                for (const VcdStep& step : plan_vcd(m).steps) {
                    if (step.kind == VcdStep::Kind::Var && (*vcd = vcd_var_refusal(m, step.sig))) {
                        break;
                    }
                }
            }
            if (auto refusal = inst_refusal(m, fn, ir, i, ambiguous_exit, vcd ? *vcd : std::optional<std::string>{})) {
                return BackendError{ ErrorReason::Unsupported,
                                     std::move(*refusal),
                                     SourceSpan{ ir.loc(i), ir.end(i) } };
            }
        }
        return std::nullopt;
    };
    // Subroutines first, as the emitter lowers them.
    for (size_t k = 0; k < m.function_count(); ++k) {
        const Function& f    = m.function(static_cast<FunctionId>(k));
        const bool ambiguous = !exits.fn_owner.empty() && exits.fn_owner[k] == DesignQueries::kAmbiguousProgramInst;
        if (auto refusal = check_body(&f, f.ir, ambiguous)) {
            return refusal;
        }
    }
    for (const Process& p : m.processes()) {
        if (auto refusal = check_body(nullptr, p.ir, false)) {
            return refusal;
        }
    }
    return std::nullopt;
}

} // namespace clotho::ir
