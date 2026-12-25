// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ir/Schedules.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>

#include "ir/CallGraph.h"

namespace clotho::ir {

namespace {

// Whether `i` itself can keep a caller of its body from going on: it ends the run, ends the
// thread, or disables a block that may be the caller's.
bool stops_caller(const Ir& ir, Index i) {
    switch (ir.tag(i)) {
        case Inst::Tag::Finish:
        case Inst::Tag::ProgramExit:
        case Inst::Tag::DisableRemote:
            return true;
        case Inst::Tag::ProcCtl: {
            const ProcOp op = ir.extra_data<ProcCtlInfo>(ir.payload(i).extra).op;
            return op == ProcOp::Kill || op == ProcOp::Suspend;
        }
        default:
            return false;
    }
}

// What a certain call or statement is decided from: the edges a call is followed over, and
// the functions that stops_caller says may not come back.
struct Reaching {
    const CallGraph&         calls;
    EdgeKind                 followed;
    const std::vector<bool>& may_not_return;

    // The part of a body that runs however the run goes: its top-level statements up to the
    // first that can leave it, suspend it or end the run. Nothing in a nested region is part of it.
    // Calls `site` on each site there, a `$strobe`'s included, and returns the first
    // statement there that `direct` matches.
    template<class Direct, class Site>
    std::optional<Index> sure_part(const Ir&                 ir,
                                   std::span<const CallSite> sites,
                                   const Direct&             direct,
                                   Site                      site) const {
        const auto sites_at = [&](Index i) { return std::ranges::equal_range(sites, i, {}, &CallSite::at); };
        const auto leaves   = [&](Index i) {
            if (tag_info(ir.tag(i)).leaves_body || tag_info(ir.tag(i)).suspends || stops_caller(ir, i)) {
                return true;
            }
            return tag_info(ir.tag(i)).calls && std::ranges::any_of(sites_at(i), [&](const CallSite& s) {
                       return intersects(s.kind, followed) && std::ranges::any_of(calls.targets(s), [&](FunctionId t) {
                                  return may_not_return[static_cast<uint32_t>(t)];
                              });
                   });
        };
        uint32_t next = 0;
        for (const Index i : ir.root()) {
            // The nested regions of a statement come before it.
            for (; next < static_cast<uint32_t>(i); ++next) {
                if (leaves(static_cast<Index>(next))) {
                    return std::nullopt;
                }
            }
            next = static_cast<uint32_t>(i) + 1;
            if (direct(ir, i)) {
                return i;
            }
            for (const CallSite& s : sites_at(i)) {
                site(s);
            }
            if (leaves(i)) {
                return std::nullopt;
            }
        }
        return std::nullopt;
    }
};

// Which calls are certain to reach a statement matching a predicate: a function is when the
// sure part of its body holds one or a call that is, and a call when every body it can run is.
class Certain {
public:
    template<class Direct>
    Certain(const Module& m, const Reaching& reaching, const Direct& direct, const std::vector<bool>& may)
      : set_(reaching.calls.set_count(), SourceLoc{ 0 }) {
        const CallGraph&                   calls = reaching.calls;
        const auto                         nfn   = static_cast<uint32_t>(m.function_count());
        std::vector<SourceLoc>             function(nfn, SourceLoc{ 0 });
        std::vector<std::vector<uint32_t>> callers(calls.set_count()); // by a sure call
        std::vector<uint32_t>              work;
        for (uint32_t f = 0; f < nfn; ++f) {
            if (!may[f]) {
                continue;
            }
            const auto id = static_cast<FunctionId>(f);
            const Ir&  ir = m.function(id).ir;
            const auto sure_call = [&](const CallSite& s) {
                if (intersects(s.kind, reaching.followed)) {
                    callers[s.set].push_back(f);
                }
            };
            if (const std::optional<Index> at = reaching.sure_part(ir, calls.sites(id), direct, sure_call)) {
                function[f] = ir.loc(*at);
                work.push_back(f);
            }
        }
        std::vector<size_t> found(calls.set_count(), 0); // members of a set that are certain
        for (size_t k = 0; k < work.size(); ++k) {
            const SourceLoc site = function[work[k]];
            for (const uint32_t s : calls.sets_of(static_cast<FunctionId>(work[k]))) {
                if (++found[s] != calls.set_size(s)) {
                    continue;
                }
                set_[s] = site;
                for (const uint32_t c : callers[s]) {
                    if (function[c] == SourceLoc{ 0 }) {
                        function[c] = site;
                        work.push_back(c);
                    }
                }
            }
        }
    }

    // The statement a call at `s` is certain to reach, or SourceLoc{0}.
    SourceLoc call(const CallSite& s) const {
        return set_[s.set];
    }

private:
    std::vector<SourceLoc> set_;
};

} // namespace

bool schedules_event(const Module& m, const Ir& ir, Index i) {
    switch (ir.tag(i)) {
        case Inst::Tag::Fork:
        case Inst::Tag::StoreNb:
        case Inst::Tag::StoreNbDelay:
        case Inst::Tag::StoreNbEvent:
        case Inst::Tag::StoreNbGated:
        case Inst::Tag::HandleCopyNb:
        case Inst::Tag::EventTriggerNb:
        case Inst::Tag::EventTriggerNbEvent:
        case Inst::Tag::EventTriggerNbDelayed:
            return true;
        case Inst::Tag::Store: {
            // A clocking drive (LRM 14.16), which stores its pending flag.
            const Index dst = ir.payload(i).binary.l;
            if (ir.tag(dst) == Inst::Tag::Signal) {
                return m.signal(ir.payload(dst).signal).clocking_pend;
            }
            return ir.tag(dst) == Inst::Tag::IfaceSignal &&
                   m.signal(ir.extra_data<IfaceMember>(ir.payload(dst).op_extra.extra).signal.rep).clocking_pend;
        }
        default:
            return false;
    }
}

bool forbidden_in(const Module& m, const Ir& ir, Index i, bool in_function) {
    // A process's other stores are its own, not a function's.
    return in_function ? schedules_event(m, ir, i) : ir.tag(i) == Inst::Tag::Fork;
}

const CallerDesc& describe(CallerKind kind) {
    static constexpr std::array<CallerDesc, 10> kDescs{ {
      { "a body of no process", false },
      { "an initial or always procedure", false },
      { "a static variable initializer", false },
      { "an assertion sampling process", false },
      { "a process that evaluates a property or samples a covergroup", false },
      { "a clocking block drive", false },
      { "a `final` block", false },
      { "a continuous assignment", false },
      { "an event control expression", true },
      { "a $strobe / $monitor body, which runs in the Postponed region", false },
    } };
    return kDescs[static_cast<size_t>(kind)];
}

// LRM 13.4.4: a function may schedule an event that cannot become active until after it has
// returned -- by a nonblocking assignment, `->>`, a clocking drive or `fork … join_none`
// (ir/Schedules.h) -- and calling one is allowed "provided that the thread calling the
// function is created by an initial procedure, always procedure, or fork block from one of
// those procedures and in a context in which a side effect is allowed", with an error at
// compile time or run time otherwise.
//
// The offending pair is (scheduling body, calling context) and neither half can see the
// other -- a function is lowered once and knows nothing of its callers -- so it is answered
// here, once, over the whole lowered call graph. A call that is certain to reach a
// scheduling statement is a compile-time error: it stands in the sure part of its body
// (Reaching::sure_part), and every body it can run has such a statement or such a call in
// the sure part of its own. Any other that may is accepted, and marked for the backend to
// stop the run at the statement if it is reached.
//
// Exporting through DPI a subroutine that forks is refused whatever calls it: LRM 13.4.4
// judges the thread that makes a call, and C called from an initial procedure carries that
// thread into an export, while Clotho enters an export with no thread to fork from (#336).
//
// A module whose lowering failed may have classes without descriptors, and no virtual call
// in it is judged.
std::vector<ScheduleViolation> check_schedules(Module& m) {
    std::vector<ScheduleViolation> out;
    const EdgeKind followed = m.incomplete() ? EdgeKind::Direct : EdgeKind::Direct | EdgeKind::VirtualAll;
    // A call of any kind, and what C code entered from one can call.
    const EdgeKind entering  = followed | EdgeKind::ForkChild | EdgeKind::DpiExport;
    const auto     is_fork   = [](const Ir& ir, Index i) { return ir.tag(i) == Inst::Tag::Fork; };
    const auto     schedules = [&](const Ir& ir, Index i) { return schedules_event(m, ir, i); };
    // A process's own statements that schedule an event. A `final` block holds only what a
    // function may (LRM 9.2.3), so its statements are judged as a function's.
    const auto own_forbidden = [&](const Process& p) {
        return [&m, function_body = p.caller_kind == CallerKind::Final](const Ir& ir, Index i) {
            return forbidden_in(m, ir, i, function_body);
        };
    };
    const auto     first_at  = [](const Ir& ir, const auto& pred) -> std::optional<Index> {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            if (pred(ir, static_cast<Index>(k))) {
                return static_cast<Index>(k);
            }
        }
        return std::nullopt;
    };

    // The functions with a scheduling statement (a fork counts). Without one no call can
    // schedule, and only the `fork` a process writes itself is left.
    std::vector<FunctionId> events;
    std::vector<FunctionId> forks;
    std::vector<FunctionId> stops;
    for (uint32_t f = 0; f < m.function_count(); ++f) {
        const auto id = static_cast<FunctionId>(f);
        const Ir&  ir = m.function(id).ir;
        if (first_at(ir, schedules)) {
            events.push_back(id);
            if (first_at(ir, is_fork)) {
                forks.push_back(id);
            }
        }
        if (first_at(ir, stops_caller)) {
            stops.push_back(id);
        }
    }
    const bool writes_own = std::ranges::any_of(m.processes(), [&](const Process& p) {
        return p.caller_kind != CallerKind::Allowed && first_at(p.ir, own_forbidden(p)).has_value();
    });
    if (events.empty() && !writes_own) {
        return out;
    }

    const CallGraph         calls{ m };
    const std::vector<bool> may_event      = calls.reached_by(events, entering);
    const std::vector<bool> may_fork       = calls.reached_by(forks, entering);
    const std::vector<bool> may_not_return = calls.reached_by(stops, followed | EdgeKind::DpiExport);
    const Reaching          reaching{ calls, followed, may_not_return };
    const Certain           certain_event(m, reaching, schedules, may_event);
    const Certain           certain_fork(m, reaching, is_fork, may_fork);
    // Forbidden bodies' callees, from which the statements to check are reached.
    std::vector<FunctionId> entered;
    // Per target set, whether a body in it may reach one; set at the first call that asks.
    std::vector<std::optional<bool>> event_sets(calls.set_count());
    std::vector<std::optional<bool>> fork_sets(calls.set_count());

    // Judges the calls of one forbidden body: reports the first that is certain to
    // schedule, else says whether one may, and notes what it enters.
    const auto judge = [&](const Ir& ir, std::span<const CallSite> sites, CallerKind kind, bool runs, bool& refused) {
        const bool     forks_only = describe(kind).forks_only;
        const Certain& certain    = forks_only ? certain_fork : certain_event;
        const auto     sure_call  = [&](const CallSite& s) {
            if (!refused && intersects(s.kind, followed) && certain.call(s) != SourceLoc{ 0 }) {
                out.push_back({ ScheduleViolation::CertainCall, kind, s.loc, certain.call(s) });
                refused = true;
            }
        };
        if (runs) {
            reaching.sure_part(ir, sites, [](const Ir&, Index) { return false; }, sure_call);
        }
        bool any = false;
        if (refused) {
            return any;
        }
        for (const CallSite& s : sites) {
            if (!intersects(s.kind, followed)) {
                continue;
            }
            std::optional<bool>& known = (forks_only ? fork_sets : event_sets)[s.set];
            if (!known) {
                known = false;
                for (const FunctionId t : calls.targets(s)) {
                    if ((forks_only ? may_fork : may_event)[static_cast<uint32_t>(t)]) {
                        known = true;
                        entered.push_back(t);
                    }
                }
            }
            any = any || *known;
        }
        return any;
    };

    for (size_t k = 0; k < m.processes().size(); ++k) {
        const Process&   p    = m.processes()[k];
        const CallerKind kind = p.caller_kind;
        if (kind == CallerKind::Allowed) {
            continue;
        }
        // The synthesized processes store nonblocking by design, so only the statements a
        // process's own source holds are judged here.
        const auto own          = own_forbidden(p);
        const bool writes_sched = first_at(p.ir, own).has_value();
        if (writes_sched) {
            if (const std::optional<Index> at = reaching.sure_part(p.ir, calls.sites(p), own, [](const CallSite&) {})) {
                out.push_back({ ScheduleViolation::CertainCall, kind, p.ir.loc(*at), p.ir.loc(*at) });
                continue;
            }
        }
        bool       refused = false;
        const bool may     = judge(p.ir, calls.sites(p), kind, /*runs=*/true, refused);
        if (!refused && (may || writes_sched)) {
            m.set_process_names_caller(k);
            if (writes_sched) {
                m.set_process_checks_schedule(k);
            }
        }
    }
    // The $strobe / $monitor bodies that are certain to be asked for: from the sure part of a
    // procedure that waits for nothing before it starts.
    std::vector<bool> asked(m.function_count(), false);
    for (const Process& p : m.processes()) {
        if (p.caller_kind == CallerKind::Allowed && p.wait_events.empty()) {
            const auto pend = [&](const CallSite& s) {
                if (intersects(s.kind, EdgeKind::Strobe | EdgeKind::Monitor)) {
                    asked[static_cast<uint32_t>(calls.targets(s).front())] = true;
                }
            };
            reaching.sure_part(p.ir, calls.sites(p), [](const Ir&, Index) { return false; }, pend);
        }
    }
    // Bodies that are not processes and have no calling thread at all. A $strobe /
    // $monitor body runs in Postponed, where LRM 4.4.2.9 forbids a value change. An action
    // block (ReactivePend) is NOT here: it is reactive code of the assertion's own thread
    // and may schedule.
    std::vector<bool> judged(m.function_count(), false);
    const auto        deferred_bodies = [&](std::span<const CallSite> sites) {
        for (const CallSite& s : sites) {
            if (!intersects(s.kind, EdgeKind::Strobe | EdgeKind::Monitor)) {
                continue;
            }
            const FunctionId body = calls.targets(s).front();
            if (judged[static_cast<uint32_t>(body)]) {
                continue;
            }
            judged[static_cast<uint32_t>(body)] = true;
            const Function& fn                  = m.function(body);
            bool            refused             = false;
            if (judge(fn.ir, calls.sites(body), fn.caller_kind, asked[static_cast<uint32_t>(body)], refused)) {
                m.set_function_names_caller(body);
            }
        }
    };
    for (const Process& p : m.processes()) {
        deferred_bodies(calls.sites(p));
    }
    for (uint32_t f = 0; f < m.function_count(); ++f) {
        deferred_bodies(calls.sites(static_cast<FunctionId>(f)));
    }

    const std::vector<bool> run = calls.reach(std::move(entered), entering);
    for (const FunctionId f : events) {
        if (run[static_cast<uint32_t>(f)]) {
            m.set_function_checks_schedule(f);
        }
    }

    // Only the static target of a virtual call is followed: a fork in an override runs on
    // its C caller's thread as it should, so following it would refuse designs that run
    // (#336).
    const std::vector<FunctionId> export_forks = calls.reaching(forks, EdgeKind::Direct | EdgeKind::VirtualHead);
    for (const DpiExport& ex : m.dpi_exports) {
        const FunctionId seed = export_forks[static_cast<uint32_t>(ex.func)];
        if (seed != kNoFunction) {
            const Ir&       ir   = m.function(seed).ir;
            const SourceLoc site = ir.loc(*first_at(ir, is_fork));
            out.push_back({ ScheduleViolation::ForkingExport, CallerKind::Unset, site, site });
        }
    }
    return out;
}

} // namespace clotho::ir
