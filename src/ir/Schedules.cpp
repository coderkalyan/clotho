// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ir/Schedules.h"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "ir/CallGraph.h"

namespace clotho::ir {

namespace {

// Which functions reach a statement matching a predicate on every path, a call of one being
// certain to when every body it can run is.
class Certain {
public:
    using Direct = std::function<bool(const Ir&, Index)>;

    Certain(const Module&            m,
            const CallGraph&         calls,
            EdgeKind                 followed,
            const Direct&            direct,
            const std::vector<bool>& may)
      : followed_(followed)
      , direct_(direct)
      , function_(m.function_count(), SourceLoc{ 0 })
      , set_(calls.set_count(), SourceLoc{ 0 }) {
        // Per set a body calls, how many of its members are yet to be certain, and the
        // functions that call it; per function, the sets it is in.
        const auto                         nfn = static_cast<uint32_t>(m.function_count());
        std::vector<uint32_t>              waiting(calls.set_count(), 0);
        std::vector<std::vector<uint32_t>> callers(calls.set_count());
        std::vector<std::vector<uint32_t>> member_of(nfn);
        std::vector<bool>                  met(calls.set_count(), false);
        const auto                         meet = [&](const CallSite& s) {
            if (!intersects(s.kind, followed) || met[s.set]) {
                return;
            }
            met[s.set]                           = true;
            const std::span<const FunctionId> to = calls.targets(s);
            waiting[s.set]                       = static_cast<uint32_t>(to.size());
            for (const FunctionId t : to) {
                member_of[static_cast<uint32_t>(t)].push_back(s.set);
            }
        };
        for (uint32_t f = 0; f < nfn; ++f) {
            for (const CallSite& s : calls.sites(static_cast<FunctionId>(f))) {
                meet(s);
                if (intersects(s.kind, followed)) {
                    callers[s.set].push_back(f);
                }
            }
        }
        for (const Process& p : m.processes()) {
            std::ranges::for_each(calls.sites(p), meet);
        }
        // Only a function that may reach one is walked, and again when a set it calls
        // becomes certain. Each becomes certain once, so this ends.
        std::vector<uint32_t> work;
        std::vector<bool>     queued(nfn, false);
        for (uint32_t f = 0; f < nfn; ++f) {
            if (may[f]) {
                work.push_back(f);
                queued[f] = true;
            }
        }
        for (size_t k = 0; k < work.size(); ++k) {
            const uint32_t f = work[k];
            queued[f]        = false;
            if (function_[f] != SourceLoc{ 0 }) {
                continue;
            }
            const Ir&  ir = m.function(static_cast<FunctionId>(f)).ir;
            const Walk w  = walk(ir, calls.sites(static_cast<FunctionId>(f)), ir.root());
            if (!w.certain) {
                continue;
            }
            function_[f] = w.site;
            for (const uint32_t s : member_of[f]) {
                if (--waiting[s] != 0) {
                    continue;
                }
                set_[s] = w.site;
                for (const uint32_t c : callers[s]) {
                    if (!queued[c] && function_[c] == SourceLoc{ 0 }) {
                        queued[c] = true;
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

    // The statement `ir`, whose call sites are `sites`, is certain to reach itself, without
    // a call, or SourceLoc{0}.
    SourceLoc own(const Ir& ir) const {
        const Walk w = walk(ir, {}, ir.root());
        return w.certain ? w.site : SourceLoc{ 0 };
    }

private:
    struct Walk {
        bool      certain     = false; // every path reaches one before it leaves
        bool      leaves      = false; // some path may leave the body first
        bool      leaves_loop = false; // some path may `break` or `continue` first
        SourceLoc site        = SourceLoc{ 0 };

        void take_exits(const Walk& other) {
            leaves      = leaves || other.leaves;
            leaves_loop = leaves_loop || other.leaves_loop;
        }
    };

    // Two regions of which one runs.
    static Walk both(Walk a, const Walk& b) {
        a.certain = a.certain && b.certain;
        a.take_exits(b);
        return a;
    }

    Walk walk(const Ir& ir, std::span<const CallSite> sites, std::span<const Index> region) const {
        Walk out;
        for (const Index i : region) {
            // Reached on every path through the region so far.
            const bool sure  = !out.leaves && !out.leaves_loop;
            const auto reach = [&](SourceLoc site) {
                out.certain = true;
                out.site    = site;
                return out;
            };
            if (sure && direct_(ir, i)) {
                return reach(ir.loc(i));
            }
            const Inst::Payload& p = ir.payload(i);
            switch (ir.tag(i)) {
                case Inst::Tag::Call:
                case Inst::Tag::TaskCall:
                case Inst::Tag::CallVirtual:
                case Inst::Tag::TaskCallVirtual:
                    for (auto s = std::ranges::lower_bound(sites, i, {}, &CallSite::at); s != sites.end() && s->at == i;
                         ++s) {
                        if (sure && intersects(s->kind, followed_) && call(*s) != SourceLoc{ 0 }) {
                            return reach(call(*s));
                        }
                    }
                    break;
                case Inst::Tag::Ret:
                case Inst::Tag::Finish:
                case Inst::Tag::Disable:
                case Inst::Tag::DisableRemote:
                case Inst::Tag::DisableAbort:
                    out.leaves = true;
                    break;
                case Inst::Tag::Break:
                case Inst::Tag::Continue:
                    out.leaves_loop = true;
                    break;
                case Inst::Tag::Cond: {
                    const auto r   = ir.extra_data<Regions>(p.op_extra.extra);
                    const Walk arm = both(walk(ir, sites, ir.region(r.then_)), walk(ir, sites, ir.region(r.else_)));
                    if (sure && arm.certain) {
                        return reach(arm.site);
                    }
                    out.take_exits(arm);
                    break;
                }
                case Inst::Tag::SelectLazy: {
                    const auto r   = ir.extra_data<SelectLazy>(p.op_extra.extra);
                    const Walk arm = both(walk(ir, sites, ir.region(r.then_)), walk(ir, sites, ir.region(r.else_)));
                    if (sure && arm.certain) {
                        return reach(arm.site);
                    }
                    out.take_exits(arm);
                    break;
                }
                case Inst::Tag::Switch: {
                    // The default counts as an arm, and an empty one reaches nothing.
                    const auto     info      = ir.extra_data<SwitchInfo>(p.op_extra.extra);
                    Walk           arms      = walk(ir, sites, ir.region(info.default_));
                    constexpr auto kArmWords = sizeof(SwitchArm) / sizeof(uint32_t);
                    for (size_t k = 0; k < ir.region(info.arms).size(); k += kArmWords) {
                        const auto at = static_cast<ExtraIndex>(static_cast<size_t>(info.arms.start) + k);
                        arms          = both(arms, walk(ir, sites, ir.region(ir.extra_data<SwitchArm>(at).body)));
                    }
                    if (sure && arms.certain) {
                        return reach(arms.site);
                    }
                    out.take_exits(arms);
                    break;
                }
                case Inst::Tag::NamedBlock: {
                    const Walk body = walk(ir, sites, ir.region(ir.extra_data<BlockInfo>(p.extra).body));
                    if (sure && body.certain) {
                        return reach(body.site);
                    }
                    out.take_exits(body);
                    break;
                }
                case Inst::Tag::Loop: {
                    const auto info = ir.extra_data<LoopInfo>(p.extra);
                    // The test runs at least once, or first the body does (`do`); the
                    // body of any other loop may never run.
                    const Walk first = walk(ir, sites, ir.region(info.bottom_test != 0 ? info.body : info.cond));
                    if (sure && first.certain) {
                        return reach(first.site);
                    }
                    out.leaves = out.leaves || first.leaves || walk(ir, sites, ir.region(info.body)).leaves ||
                                 walk(ir, sites, ir.region(info.step)).leaves;
                    break;
                }
                default:
                    break;
            }
        }
        return out;
    }

    EdgeKind               followed_;
    Direct                 direct_;
    std::vector<SourceLoc> function_;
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
// here, once, over the whole lowered call graph. A call that reaches a scheduling statement
// whatever path it takes is a compile-time error at the call. One that only may is accepted,
// and marked for the backend to stop the run at the statement if it is reached.

// The one pass over LRM 13.4.4: report every certain violation, and mark in `m` every body
// that the run must check.
//
// Exporting through DPI a subroutine that forks is refused whatever calls it: LRM 13.4.4
// judges the thread that makes a call, and C called from an initial procedure carries that
// thread into an export, while Clotho enters an export with no thread to fork from (#336).
//
// A module whose lowering failed may have classes without descriptors, and no virtual call
// in it is judged.
std::vector<ScheduleViolation> check_schedules(Module& m) {
    std::vector<ScheduleViolation> out;
    const bool                     classes_complete = !m.incomplete();
    const EdgeKind followed = classes_complete ? EdgeKind::Direct | EdgeKind::VirtualAll : EdgeKind::Direct;
    // A call of any kind, and what C code entered from one can call.
    const EdgeKind reaching  = followed | EdgeKind::ForkChild | EdgeKind::DpiExport;
    const auto     is_fork   = [](const Ir& ir, Index i) { return ir.tag(i) == Inst::Tag::Fork; };
    const auto     schedules = [&](const Ir& ir, Index i) { return schedules_event(m, ir, i); };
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
    for (uint32_t f = 0; f < m.function_count(); ++f) {
        const Ir& ir = m.function(static_cast<FunctionId>(f)).ir;
        if (first_at(ir, schedules)) {
            events.push_back(static_cast<FunctionId>(f));
            if (first_at(ir, is_fork)) {
                forks.push_back(static_cast<FunctionId>(f));
            }
        }
    }
    const bool forking_process = std::ranges::any_of(m.processes(), [&](const Process& p) {
        return p.caller_kind != CallerKind::Allowed && first_at(p.ir, is_fork).has_value();
    });
    if (events.empty() && !forking_process) {
        return out;
    }

    const CallGraph         calls{ m };
    const std::vector<bool> may_event = calls.reached_by(events, reaching);
    const std::vector<bool> may_fork  = calls.reached_by(forks, reaching);
    const Certain           certain_event(m, calls, followed, schedules, may_event);
    const Certain           certain_fork(m, calls, followed, is_fork, may_fork);
    // Forbidden bodies' callees, from which the statements to check are reached.
    std::vector<FunctionId> entered;

    // Judges the calls of one forbidden body: reports the first that is certain to
    // schedule, else says whether one may, and notes what it enters.
    const auto judge = [&](std::span<const CallSite> sites, CallerKind kind, bool& refused) {
        const bool               forks_only = describe(kind).forks_only;
        const Certain&           certain    = forks_only ? certain_fork : certain_event;
        const std::vector<bool>& may        = forks_only ? may_fork : may_event;
        bool                     any        = false;
        for (const CallSite& s : sites) {
            if (!intersects(s.kind, followed)) {
                continue;
            }
            if (certain.call(s) != SourceLoc{ 0 }) {
                out.push_back({ kind, s.loc, certain.call(s) });
                refused = true;
                return false;
            }
            for (const FunctionId t : calls.targets(s)) {
                if (may[static_cast<uint32_t>(t)]) {
                    any = true;
                    entered.push_back(t);
                }
            }
        }
        return any;
    };

    for (size_t k = 0; k < m.processes().size(); ++k) {
        const Process&   p    = m.processes()[k];
        const CallerKind kind = p.caller_kind;
        if (kind == CallerKind::Allowed) {
            continue;
        }
        // A `final` block can hold a `fork` of its own. Its other statements are not
        // calls, and the synthesized processes store nonblocking.
        const bool writes_fork = first_at(p.ir, is_fork).has_value();
        if (writes_fork) {
            if (const SourceLoc site = certain_fork.own(p.ir); site != SourceLoc{ 0 }) {
                out.push_back({ kind, site, site });
                continue;
            }
        }
        bool       refused = false;
        const bool may     = judge(calls.sites(p), kind, refused);
        if (!refused && (may || writes_fork)) {
            m.set_process_names_caller(k);
            if (writes_fork) {
                m.set_process_checks_schedule(k);
            }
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
            bool refused                        = false;
            if (judge(calls.sites(body), CallerKind::Postponed, refused)) {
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

    const std::vector<bool> run = calls.reach(std::move(entered), reaching);
    for (const FunctionId f : events) {
        if (run[static_cast<uint32_t>(f)]) {
            m.set_function_checks_schedule(f);
        }
    }

    const std::vector<FunctionId> export_forks = calls.reaching(forks, EdgeKind::Direct | EdgeKind::VirtualHead);
    for (const DpiExport& ex : m.dpi_exports) {
        const FunctionId seed = export_forks[static_cast<uint32_t>(ex.func)];
        if (seed != kNoFunction) {
            const Ir&       ir   = m.function(seed).ir;
            const SourceLoc site = ir.loc(*first_at(ir, is_fork));
            out.push_back({ CallerKind::Unset, site, site });
        }
    }
    return out;
}

} // namespace clotho::ir
