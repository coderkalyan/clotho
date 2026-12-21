// Questions the LLVM backend asks about a frozen Module: which subroutines
// program and reactive code reach, whether and how far the design forks, which
// bodies can reach a $finish, and which types can reach a collected object.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/Ir.h"
#include "ir/Module.h"

namespace clotho::ir {

class DesignQueries {
public:
    explicit DesignQueries(const Module& mod)
      : mod_(mod) {}

    // Ceiling on the fork-child slots the ring reserves. Two shapes have no static
    // bound at all (below), and a slot is one pointer, so saturating here spends
    // 8 KiB per ring in exchange for never sizing the ring by guesswork.
    static constexpr size_t kMaxForkRingSlots = 1024;

    // Peak number of simultaneously live activations of each function body,
    // relaxed over the static call / spawn graph. Shared by the two bounds that
    // have to stop assuming "one process is one call chain": the active ring's
    // fork-child slots (fork_ring_slots) and the dynamic wait bucket's capacity
    // (wait_counts).
    //
    // A ring entry is the head of one blocked call chain. A process that called a
    // task, or a fork child that called one, has at most ONE resumable coroutine
    // at a time (the caller suspends until the callee completes), so the peak
    // number of live entries is the number of live CHAINS -- and a chain is rooted
    // either at a process (one activation each; a process is ramped once) or at a
    // fork-child activation.
    //
    // A fork-child body belongs to exactly one fork site in exactly one enclosing
    // body, and `join` blocks that body until every child of the site is done, so
    // a site contributes one live child activation per child per live activation
    // of the body containing it -- never accumulating across loop iterations.
    // Hence
    //
    //     mult(process) = 1
    //     mult(f)       = Σ over call / spawn edges (b -> f) of mult(b)
    //
    // where a spawn edge is a Fork naming child f and a call edge is any
    // Call / TaskCall of f. The sum over edges (not over distinct sources) is what
    // makes this survive a shared task body: `fork t(); t(); join` gives t two
    // edges from the same process and so mult(t) = 2, and a width-2 fork inside t
    // then needs 4 slots, not 2. A bound of one slot per child body would assume
    // `join` serialized each fork's reuse, which holds for a single-activation
    // process and is false for a task body shared by several live callers.
    //
    // Relaxed to a fixpoint over the static graph; a DAG converges in at most as
    // many rounds as it has functions. Two shapes make no finite bound possible,
    // and both report `exact = false` with every entry saturated to
    // kMaxForkRingSlots, leaning on the runtime overflow checks rather than
    // pretending to a number:
    //   - recursion (a cycle in the graph): unbounded by construction;
    //   - a virtual task call, followed only to its statically named target (the
    //     bound collect_callees already documents), so a forking override reached
    //     through a handle would otherwise go uncounted.
    //
    // A third shape is unbounded in the child rather than in the graph: a
    // `join_any` / `join_none` site leaves siblings live while the parent walks on,
    // so a loop around the fork accumulates children with no static limit at all.
    // Its children (and everything they call) saturate to the ceiling, which is what
    // sizes every buffer they can occupy -- the rings, the `#0` batches and the
    // dynamic wait buckets. Past the ceiling the guards report; nothing corrupts.
    struct BodyActivations {
        // Live activations per FunctionId.
        std::vector<size_t> mult;
        // Reachable from a fork child through call / spawn edges (a fork child
        // itself included). These are exactly the frames the process-chain bound
        // does not already account for, so a capacity that has a chain term adds
        // only these.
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

    bool has_preponed() const;

    // Whether the design files a `cover` site's counts (ir::Severity::Cover), which is what
    // makes a `--coverage` report worth publishing a model for with no covergroup.
    bool has_cover_sites() const;

    bool has_observed() const;

    bool has_program() const;

    bool has_program_initial() const;

    bool has_reactive_continuous() const;

    bool has_renba() const;

    bool is_reactive_fn(FunctionId id) const;

    void build_program_fns();

    bool is_program_fn(FunctionId id) const;

    void collect_home_callees(const Ir&                                   ir,
                              const std::vector<std::vector<FunctionId>>& slot_fns,
                              const std::vector<std::vector<FunctionId>>& iface_fns,
                              std::vector<FunctionId>&                    out) const;

    void build_shared_home_fns();

    bool is_reactive_home_fn(FunctionId id) const;

    bool is_shared_home_fn(FunctionId id) const;

    void build_reactive_fns();

    bool reaches_fork(const Ir& ir);

    static bool is_shuffle(const Ir& ir, Index i);

    static bool ir_draws_rng(const Ir& ir);

    static bool scan_finish(const Ir& ir, std::vector<FunctionId>* out);

    std::vector<uint8_t> compute_may_finish(std::vector<uint8_t>* direct_out = nullptr) const;

    size_t fork_child_count() const;

    bool design_forks();

    BodyActivations body_activations() const;

    size_t fork_ring_slots() const;

    static bool ir_has_expect_wait(const Ir& ir);

    static bool ir_has_delay(const Ir& ir);

    bool frame_may_hold_gc_ref(const Function& f);

    bool frame_may_hold_gc_ref(const Process& p);

    bool ir_may_hold_gc_ref(const Ir& ir);

    bool design_has_finish();

private:
    const Module& mod_;

    // Functions reachable as reactive code, indexed by FunctionId
    // (build_reactive_fns). One of build_shared_home_fns' two seeds.
    std::vector<bool> reactive_fns_;

    // Whether any reactive body contains a #delay, i.e. whether the re-inactive
    // batch can ever be pushed. Decides eagerly, so lower_finish always sees the
    // queue it has to empty, whatever order the bodies lower in.
    bool reactive_has_delay_ = false;

    // Functions reachable from program code -- a program block's `initial` or a
    // program's continuous assign / port copy -- indexed by FunctionId
    // (build_program_fns). The other of build_shared_home_fns' two seeds.
    std::vector<bool> program_fns_;

    // The two answers build_shared_home_fns computes, indexed by FunctionId:
    // whether reactive-home code reaches the body at all, and whether ORDINARY code
    // reaches it too -- in which case it has no lexical home and reads the calling
    // thread's instead (LRM 24.3.1).
    std::vector<bool> reactive_home_fns_;
    std::vector<bool> shared_home_fns_;

    // Whether ANY body is shared, i.e. whether some body reads the `home` ramp
    // parameter instead of folding its lexical home. The parameter itself is in
    // every signature (home_param_index); this only says whether a body reads it.
    bool design_uses_home_arg_ = false;

    // Number of program `initial` processes, i.e. the initial value of the live
    // counter the LRM 24.3 implicit finish counts down. Zero when the design has
    // no program at all, which is what elides the whole mechanism.
    uint32_t program_proc_count_ = 0;

    std::optional<bool> design_has_finish_;

    // Memoized design_forks(); only a forking design pays the ring-overflow check.
    std::optional<bool>                 design_forks_;

    // Memoized reaches_class_handle() per type Ref. Design-wide, not per module: the
    // answer depends only on the intern pool.
    ankerl::unordered_dense::map<uint32_t, bool> reaches_class_handle_;
};

} // namespace clotho::ir
