// Questions the LLVM backend asks about a frozen Module: which subroutines
// program and reactive code reach, whether and how far the design forks, which
// bodies can reach a $finish, which bodies draw from the RNG, and which types
// can reach a collected object.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/CallGraph.h"
#include "ir/Ir.h"
#include "ir/Module.h"

namespace clotho::ir {

// Every whole-design answer is computed by the constructor and does not change afterwards. The
// one lookup filled on demand is the per-type reaches_class_handle().
class DesignQueries {
public:
    // `process_randstate` is DesignUses::process_randstate: it gives every thread its own
    // generator state (LRM 9.7, 18.14).
    DesignQueries(const Module& mod, bool process_randstate);

    const CallGraph& call_graph() const {
        return calls_;
    }

    // Ceiling for fork-child ring slots. The two unbounded shapes (recursion and virtual dispatch)
    // saturate to this value.
    static constexpr size_t kMaxForkRingSlots = 1024;

    // Peak live activations of each function body, over the static call and spawn graph.
    //
    //     mult(process) = 1
    //     mult(f)       = Σ over call / spawn edges (b -> f) of mult(b)
    //
    // The sum is over edges, not distinct sources: `fork t(); t(); join` gives t mult 2.
    //
    // Two shapes make no finite bound possible; both set exact = false with mult saturated to
    // kMaxForkRingSlots: recursion, and virtual task calls followed only to their static target.
    // A join_any / join_none site accumulates children with no static limit; its subtree saturates.
    struct BodyActivations {
        std::vector<size_t> mult;
        // Reachable from a fork child through call or spawn edges. A capacity with a chain term
        // adds only these.
        std::vector<uint8_t> from_fork;
        // False when no finite bound exists and `mult` is saturated throughout.
        bool exact = false;
    };

    bool design_uses_home_arg() const {
        return design_uses_home_arg_;
    }

    uint32_t program_proc_count() const {
        return program_proc_count_;
    }

    bool reactive_has_delay() const {
        return reactive_has_delay_;
    }

    bool reaches_class_handle(Ref type);

    // A container whose elements can reach a class handle, and so one the collector reads.
    bool is_gc_container(Ref type);

    bool has_preponed() const;

    // Whether the design files a `cover` site's counts (ir::Severity::Cover).
    bool has_cover_sites() const;

    bool has_observed() const;

    bool has_program() const;

    bool has_program_initial() const;

    bool has_reactive_continuous() const;

    bool has_renba() const;

    bool is_reactive_home_fn(FunctionId id) const;

    bool is_shared_home_fn(FunctionId id) const;

    // Functions reachable from an action block (ReactivePend).
    static std::vector<bool> find_reactive_fns(const Module& mod, const CallGraph& calls);

    // No program instance owns the exit a body reaches, or more than one thread origin does.
    static constexpr uint32_t kNoProgramInst        = ~0u;
    static constexpr uint32_t kAmbiguousProgramInst = ~1u;

    // The program instances (LRM 24.3) and whose exit (LRM 24.7) each subroutine's code takes.
    struct ProgramExits {
        // By instance, its `initial` processes, as indices into Module::processes().
        std::vector<std::vector<uint32_t>> inst_procs;
        // By process, its instance or kNoProgramInst. Empty in a design with no program `initial`.
        std::vector<uint32_t> inst_of_proc;
        // By function, the one instance that reaches it, kNoProgramInst or kAmbiguousProgramInst.
        // Empty likewise.
        std::vector<uint32_t> fn_owner;
    };
    static ProgramExits find_program_exits(const Module& mod, const CallGraph& calls);

    // Whether the function draws from a generator state of its own (LRM 18.14).
    bool fn_owns_rng(FunctionId id) const;

    // What runs a function's body.
    enum class BodyRun : uint8_t {
        Called,    // the thread that calls it
        Forked,    // a thread of its own (LRM 9.3.2)
        Postponed, // $strobe or $monitor: the Postponed region (LRM 4.4.2.9)
        Reactive,  // an assertion action block: the Reactive region (LRM 4.4.2.5)
    };
    BodyRun body_run(FunctionId id) const;

    // Whether the process (an index into Module::processes()) reaches a draw.
    bool proc_draws_rng(size_t proc) const;

    bool any_proc_draws_rng() const;

    // Whether `ir` itself contains a Finish ($finish, $stop, or a fatal $fatal).
    static bool ir_finishes(const Ir& ir);

    // Whether the subroutine can reach a $finish.
    bool may_finish(FunctionId id) const {
        return may_finish_[static_cast<uint32_t>(id)];
    }

    bool any_fn_may_finish() const {
        return any_fn_may_finish_;
    }

    // Whether the subroutine can reach a `kill` or `$exit`, which may end the thread
    // that called it.
    bool may_kill(FunctionId id) const {
        return may_kill_[static_cast<uint32_t>(id)];
    }

    bool any_fn_may_kill() const {
        return any_fn_may_kill_;
    }

    // Whether the process calls a subroutine that acts on the thread running it
    // (`process::self`, `disable fork`), so it must be one.
    bool proc_needs_thread(const Process& p) const;

    // What a call may do to the thread that makes it: end the simulation, or mark the thread itself
    // for abort by `kill` or `$exit`.
    struct Stops {
        bool finish = false;
        bool kill   = false;

        bool any() const {
            return finish || kill;
        }
    };

    Stops stops_of(FunctionId id) const {
        return { .finish = may_finish(id), .kill = may_kill(id) };
    }

    // The same for instruction `i`, which does neither if it is no call. A virtual method call can
    // reach any override, a call through a virtual interface the body of any instance.
    Stops call_stops(const Ir& ir, Index i) const {
        switch (ir.tag(i)) {
            case Inst::Tag::Call:
                return stops_of(ir.extra_data<CallInfo>(ir.payload(i).extra).func);
            case Inst::Tag::TaskCall:
                return stops_of(ir.extra_data<TaskCallInfo>(ir.payload(i).extra).func);
            case Inst::Tag::CallVirtual:
            case Inst::Tag::TaskCallVirtual: {
                const VirtualCallInfo vci = ir.extra_data<VirtualCallInfo>(ir.payload(i).extra);
                if (!vci.via_handle()) {
                    return { .finish = any_fn_may_finish(), .kill = any_fn_may_kill() };
                }
                Stops any_body;
                for (const FunctionId f : mod_.vif_methods[vci.slot]) {
                    any_body.finish |= may_finish(f);
                    any_body.kill |= may_kill(f);
                }
                return any_body;
            }
            default:
                return {};
        }
    }

    size_t fork_child_count() const;

    bool design_forks() const {
        return design_forks_;
    }

    BodyActivations body_activations() const;

    size_t fork_ring_slots() const;

    static bool ir_has_expect_wait(const Ir& ir);

    static bool ir_has_delay(const Ir& ir);

    bool frame_may_hold_gc_ref(const Function& f);

    bool frame_may_hold_gc_ref(const Process& p);

    bool ir_may_hold_gc_ref(const Ir& ir);

    // Whether the design can finish: some body contains a Finish, or the design has a program
    // `initial`, which ends the simulation implicitly (LRM 24.3).
    bool design_has_finish() const {
        return design_has_finish_;
    }

private:
    // The constructor's steps.
    void build_shared_home_fns();
    void build_body_runs();
    void build_rng_fns(bool process_randstate);
    void build_may_stop();

    static bool ir_draws_rng(const Ir& ir);

    const Module&   mod_;
    const CallGraph calls_;

    std::vector<BodyRun> body_runs_;
    std::vector<bool> rng_own_fns_;
    std::vector<bool> rng_procs_;

    // Whether any reactive body contains a #delay; lower_finish must empty the re-inactive batch
    // if true, whatever order the bodies lower in.
    bool reactive_has_delay_ = false;

    // Whether reactive-home code reaches the body (reactive_home_fns_) and whether ordinary code
    // reaches it too (shared_home_fns_). A body both reach reads the calling thread's home (LRM 24.3.1).
    std::vector<bool> reactive_home_fns_;
    std::vector<bool> shared_home_fns_;

    // Whether any body reads the `home` ramp parameter. The parameter is in every signature;
    // this says whether any body uses it.
    bool design_uses_home_arg_ = false;

    // Number of program `initial` processes for the LRM 24.3 implicit-finish countdown.
    // Zero elides the mechanism.
    uint32_t program_proc_count_ = 0;

    std::vector<bool> may_finish_;
    bool              any_fn_may_finish_ = false;
    std::vector<bool> may_kill_;
    bool              any_fn_may_kill_ = false;
    std::vector<bool> needs_thread_;
    bool              design_has_finish_ = false;
    bool              design_forks_      = false;

    // Memoized reaches_class_handle() per type Ref; design-wide because the answer depends only
    // on the intern pool.
    ankerl::unordered_dense::map<uint32_t, bool> reaches_class_handle_;
};

} // namespace clotho::ir
