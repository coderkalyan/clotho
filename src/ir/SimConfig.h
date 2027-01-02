#pragma once

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Configuration knobs shared by the compile (Codegen.h) and run (Jit.h)
// entry points. Grows as new optimizations and simulation modes land.

namespace clotho::ir {

class ObjectCache;

// Access tier for the $system shell-exec task (LRM §20.17.1). $system runs an
// arbitrary shell command, so it is refused by default and gated behind an
// explicit `--allow-system=<tier>` operator opt-in. The enum values are stable
// (passed to the runtime backstop as rt_run_config::system_access).
enum class SystemAccess : uint8_t {
    // Default: any $system in the source is a hard compile error; no exec code
    // is emitted at all.
    Off = 0,
    // $system allowed only when its command string constant-folds at
    // elaboration (so the command cannot depend on any runtime input). A
    // non-constant command string is a compile error.
    Const = 1,
    // $system allowed with a runtime-computed command string. Full trust in the
    // design and all of its runtime inputs.
    Full = 2,
};

// Backend statistics selected by `--stat=<list>`, as a bitmask in
// `SimulationConfig::stats`. Diagnosis only: each one prints a report to stderr
// and changes nothing about the emitted code.
enum class Stat : uint32_t {
    // Twin-group dedup: how many groups collapsed onto a shared body, and the
    // time the comparison took.
    Dedup = 1u << 0,
    // Dedup, plus the member sets behind each identity key.
    DedupSets = 1u << 1,
    // Comb-fusion eligibility histogram and the groups that formed.
    CombFuse = 1u << 2,
    // Which processes may reach $finish (drives the cooperative-finish path).
    Finish = 1u << 3,
    // Parallel compile: per-module optimize time, the serial sum, and the
    // speedup ceiling. `run` only.
    Parallel = 1u << 4,
    // Frontend units: how many instances each specialization has, and which
    // specializations' instances do not yet lower to identical unit IR.
    Units = 1u << 5,
    // Backend units: which fusion groups of multi-instance units still lower to
    // different code per instance (report_unit_code).
    UnitCode = 1u << 6,
    // The x/z analysis's reach: how many 4-state signals it proves never x, never
    // z, and both (docs/design/x-and-z.md), nets and variables apart.
    NeverX = 1u << 7,
    // Tier-up (`tier_up_after`): what the recompile replaced, how long it took,
    // where it was installed, and under stress how often baseline and optimized
    // code alternated.
    TierUp = 1u << 8,
    // Eager values: which combinational values their readers need only on some
    // paths (docs/design/comb-logic.md). A report on the units, before flatten.
    Eager = 1u << 9,
    // Which processes are thunks and why the others are not (ir/plan/ProcessPlan.h), and where
    // the processes wait (ir::WaitSites).
    ProcessPlan = 1u << 10,
};

[[nodiscard]] inline bool stat_on(uint32_t stats, Stat s) {
    return (stats & static_cast<uint32_t>(s)) != 0;
}

// Dynamic checks selected by `--sanitize=<list>`, as a bitmask in
// `SimulationConfig::sanitizers`. A sanitizer is not a `Stat`: it changes the
// emitted code (instrumentation, and a runtime report when a check trips) but
// never the design's own semantics, so a sanitized run computes exactly what
// an unsanitized one does.
enum class Sanitizer : uint32_t {
    // xsan, the x-provenance sanitizer: flag the point where an x/z value
    // decides something the design cannot recover from, and report the chain
    // of assignments that produced it.
    //
    // No backend pass reads this bit yet. The bit and everything behind it are
    // unconditional, but `--sanitize=xprov` reaches them only in a Debug build
    // (CMakeLists CLOTHO_XSAN) — a shipped binary rejects the name rather than
    // accept a check that silently instruments nothing.
    XProv = 1u << 0,
    // Report an index that misses the bounds of what it indexes. The LRM makes
    // this silent almost everywhere (7.4.5 + Table 7-1: an out-of-range read
    // yields the element default, an out-of-range write performs no operation,
    // and an x/z index is invalid exactly like one past the end; 11.5.1 for a
    // packed select; 6.16.2/6.16.3 for a string character), while explicitly
    // permitting the diagnostic. Wherever the backend already computes the
    // predicate that decides the outcome, the check IS that predicate reported
    // through rt_bounds_report instead of discarded, so it cannot disagree with
    // what the access then does.
    //
    // Covers, for read and write alike: unpacked-array elements of every kind
    // (fixed-size against its declared range, dynamic array and queue against
    // their current size), string elements of an array, packed bit-selects and
    // indexed part-selects (which report separately when only part of the
    // selection fell outside, LRM 11.5.1), string character indices, the index
    // argument of queue insert / delete, and a pop from an empty queue.
    //
    // Deliberately NOT reported: an absent associative-array key. LRM 7.8.6
    // does mandate a warning there, but 7.9.11 suppresses it for an array
    // declared with a `default:`, and 7.8.7 makes a read-modify-write allocate
    // before the read -- neither of which clotho models yet, so reporting now
    // would be a false-positive machine. It wants its own check, not this one.
    Bounds = 1u << 1,
    // Report a 2-state divide or modulo whose divisor is zero. The LRM makes the
    // result x (11.4.3), which a 2-state result turns into 0 (6.3.1), so the
    // design sees a plain 0 where a 4-state one sees x; this reports where that
    // happened. The result is still 0. 4-state operations are not reported: their
    // x is visible in the result.
    DivZero = 1u << 2,
};

[[nodiscard]] inline bool sanitizer_on(uint32_t sanitizers, Sanitizer s) {
    return (sanitizers & static_cast<uint32_t>(s)) != 0;
}

#ifdef CLOTHO_EXTRA_ASSERTS
// Whether a run is checked against the scheduler's rules unless the caller says otherwise:
// it is, unless CLOTHO_NO_TRACE_CHECK is set in the environment, which times a run
// without the checker as CLOTHO_NO_TWIN times one without twin mode.
[[nodiscard]] inline bool trace_check_default() {
    static const bool on = std::getenv("CLOTHO_NO_TRACE_CHECK") == nullptr;
    return on;
}

// Whether a run is audited against the x/z analysis unless the caller says otherwise: it
// is, unless CLOTHO_NO_XZ_AUDIT is set in the environment.
[[nodiscard]] inline bool xz_audit_default() {
    static const bool on = std::getenv("CLOTHO_NO_XZ_AUDIT") == nullptr;
    return on;
}
#endif

// Garbage collection for class objects. A class object's lifetime is exactly its
// reachability: LRM 8.4 gives an object no destructor and no `delete`, so "no
// handle designates it any more" is the only end of life the language defines.
// Reclamation is therefore unobservable, which is why the collector is
// unconditional and only its cadence is on the CLI. See
// docs/design/garbage-collection.md.

struct SimulationConfig {
    // Run the coroutine-lowering pipeline (CoroSplit et al.), required to
    // produce runnable code — run_jit forces it on. False emits the raw
    // pre-split module (llvm.coro.* intrinsics intact) for manual review
    // (`build --emit=llvm-raw`).
    bool lower_coro = true;
    // Drop the z word from the state slot of signals the may-z analysis
    // (Analysis.h) proves never carry z. Semantics are identical either way.
    //
    // This and the feature gates below (`fuse`, `comb_fuse`, `thunk`, `dedup`,
    // `split`, `port_wake_needs`) exist for differential testing:
    // an as-if optimization must produce byte-identical output with the gate
    // off, which is what the tests A/B. They are deliberately NOT on the CLI —
    // an operator has no reason to reach for one.
    bool z_elision = true;
    // LLVM O3 mode (`-O`): replace the baseline coroutine pipeline with LLVM's
    // default<O3> module pipeline (which includes the coro passes) and raise
    // machine codegen from None (FastISel, greedy allocator) to Aggressive. Costs
    // compile time; wins simulation time on long traces. Transitional: outside the
    // tier ladder and to be removed (docs/design/TIERING.md, "Names").
    bool o3 = false;
    // Fuse always-processes with identical canonical sensitivity into one
    // coroutine (see compute_fusion_groups in ir/llvm/Analyses.cpp). Disable for
    // bisection / debugging; semantics are identical either way (the fused
    // member order is one of the LRM-allowed same-instant orders).
    bool fuse = true;
    // Fuse every combinational process of an instance (pure, level-sensitive,
    // read set covered by sensitivity — see comb_fuse_verdict) into one group
    // running producer-before-consumer per activation, subscribed to what its
    // members wait on from outside it (see docs/design/comb-logic.md for the LRM
    // as-if argument). Disable for bisection / debugging. Requires `fuse`.
    bool comb_fuse = true;
    // Lower a suspension-free always-process (no #delay / intra-body wait / task
    // call, and no blocking write to its own sensitivity) to a plain thunk
    // called once per activation instead of an LLVM coroutine — eliding the
    // frame, the suspend state machine, and CoroSplit (see ProcessFacts::simple_always /
    // the thunk path in src/ir/llvm/). Disable for bisection / debugging;
    // semantics are byte-identical (same sched-flag timeline, same FIFO order).
    bool thunk = true;
    // Share one compiled body across twin instances of a reused module
    // definition: thunk groups of one unit whose lowered functions print
    // identically, symbols included, collapse onto ONE function (each instance
    // passes its own record), see the code-once lowering in DesignEmitter::run. The
    // gate is literal post-lowering IR identity, so semantics are byte-identical
    // either way. Disable for bisection / debugging.
    bool dedup = true;
    // Emit a bound port's wake code for the bits its bindings can set, joined over
    // every instance (PortLayout::need / all, docs/design/modular-compilation.md):
    // a bit no binding sets is not tested, and an Any-edge bit every binding sets
    // runs untested. Off, the code tests every bit against the record's mask. A
    // removed test could never pass and a dropped one always did, so semantics are
    // byte-identical either way.
    bool port_wake_needs = true;
    // Check the code a unit's groups share. A group is lowered once, from the
    // first instance of its unit whose imports are alike, and every other
    // instance runs that code with its own record; a lowering that bakes
    // something of its instance is kept off that path by a list of the things
    // known to (DesignEmitter::taint), which can miss one. With this on, each
    // instance that shares a group also lowers it for itself, into a scratch
    // module, and the two must be the same code up to what legitimately differs
    // (the function's name, the numbering of constants and attribute groups); a
    // difference fails the build with the unit, the group, both instances and
    // the first line that differs. The emitted modules are unchanged. It costs
    // compile time, so it is one of the checks too slow to ship: on with
    // CLOTHO_EXTRA_ASSERTS (Debug and CI), off otherwise.
#ifdef CLOTHO_EXTRA_ASSERTS
    bool verify_shared_code = true;
#else
    bool verify_shared_code = false;
#endif
    // Check the scheduler's rules while the design runs: the generated code reports each
    // park, wake, dispatch, resume and end of an activation to a checker in the runtime
    // (runtime/TraceCheck.cpp), which tests the scheduling rules of the LRM over the
    // events and ends the run at its first violation. It costs compile and simulation time, so
    // it is one of the checks too slow to ship: on with CLOTHO_EXTRA_ASSERTS (Debug and CI)
    // unless CLOTHO_NO_TRACE_CHECK is set, off otherwise, and when off the backend emits no
    // call.
#ifdef CLOTHO_EXTRA_ASSERTS
    bool trace_check = trace_check_default();
#else
    bool trace_check = false;
#endif
    // Check the x/z analysis while the design runs (the x/z audit,
    // docs/design/x-and-z.md). The value sweep (ir/Analysis.h, ValueBits)
    // claims of each instruction whether its value can carry x and whether it can
    // carry z; may_x and may_z, and so z elision, rest on those claims. With this on,
    // wherever a 4-state value is computed whose instruction is claimed free of a
    // plane, the generated code tests that plane, and a bit there ends the run with a
    // located internal error naming the instruction. A claim that fails is an unsound
    // analysis, whatever the design. Storage keeps the shape the analysis gives it
    // (z_elision), so a z dropped into an elided slot by the runtime is caught where
    // the runtime writes it instead (Io.cpp, write_word_planes). It costs compile and
    // simulation time: on with CLOTHO_EXTRA_ASSERTS (Debug and CI) unless
    // CLOTHO_NO_XZ_AUDIT is set, off otherwise, and when off the backend emits nothing.
#ifdef CLOTHO_EXTRA_ASSERTS
    bool xz_audit = xz_audit_default();
#else
    bool xz_audit = false;
#endif
    // Process activations at one instant after which the run ends as a zero-delay
    // oscillation (rt_oscillation_abort). Not on the CLI: the tests of designs that
    // never settle lower it.
    uint64_t activation_limit = 10'000'000;
    // Emit one llvm::Module per unit: a specialization of a module, with its processes and
    // subroutines, a package, `$unit`, or a specialization of a class declared in either. A root
    // module holds what connects them (state globals, scheduler machinery, the dispatchers of
    // schedule groups that run the groups of several instances, main). An edit then recompiles
    // only the units it changes. Semantics are identical either way. Disable for bisection and
    // debugging (one module, the same functions).
    bool split = true;
    // Register LLVM's perf JITEventListener on the object-linking layer so the
    // JIT'd design's functions show up in `perf` with real symbols. Emits a
    // jitdump (`$JITDUMPDIR/jit-<pid>.dump`) consumed by `perf inject --jit`.
    // Off by default: the listener adds per-object bookkeeping and writes the
    // dump file. Run-only knob (build_modules ignores it).
    bool perf_jitdump = false;
    // Worker threads that optimize and generate code for the modules, in `run` and
    // in `build` alike (compile_modules); 0 = llvm::hardware_concurrency().
    // Taken from slang's `-j/--threads`, so one option sizes both its parser and
    // this pool; `-j 1` compiles the modules one at a time. Not used by
    // build_modules, which optimizes sequentially.
    unsigned compile_jobs = 0;
    // Where `run` and `build` keep the code they compile, and look for it before compiling;
    // null keeps none. Only the `clotho` command opens one, so a test compiles what it tests.
    std::shared_ptr<const ObjectCache> object_cache;
    // Shared libraries (`--dpi-lib <path>`, repeatable) searched to resolve
    // `import "DPI-C"` symbols at JIT link time. Each is added to the JIT
    // dylib as a DynamicLibrarySearchGenerator (see run_jit).
    std::vector<std::string> dpi_libs;
    // Access tier for the $system shell-exec task (`--allow-system=const|full`).
    // Off by default: $system is refused at compile time and no exec code is
    // emitted. This is a security boundary, not an optimization knob — running a
    // shell command is arbitrary code execution, gated on an explicit opt-in.
    SystemAccess allow_system = SystemAccess::Off;
    // Report a `ref` whose actual storage moved out from under it as a warning
    // and keep simulating, instead of the located fatal
    // (`--loose-stale-ref`). A `ref` formal binds to the actual's storage
    // (LRM 13.5.2), so restructuring the container that storage lives in --
    // pushing onto the queue an element `ref` points into, say -- leaves the
    // formal aimed at bytes that are no longer that element; the epoch check
    // (docs/design/data-model.md) catches exactly that. Fatal by default
    // because every subsequent read and write through the formal is then
    // reading or corrupting an unrelated object, so continuing computes a
    // result no part of the LRM describes. Loosening it is for triage: it
    // reports each such ref once, with its location, so a design with several
    // of them names them all in one run rather than one per rebuild.
    bool loose_stale_ref = false;
    // Statistics to report (`--stat=<list>`): a mask of `Stat` bits, tested
    // with stat_on. Zero reports nothing.
    uint32_t stats = 0;
    // Simulate the design as written (`--as-written`, and what the debugger
    // runs): every declared signal keeps its storage, so a comb group keeps no
    // net of its own in an alloca (classify_local_nets).
    bool as_written = false;
    // Dynamic checks to instrument (`--sanitize=<list>`): a mask of
    // `Sanitizer` bits, tested with sanitizer_on. Zero instruments nothing,
    // which is the default — a sanitizer costs code size and simulation time.
    uint32_t sanitizers = 0;
    // Where to write the functional-coverage report (`--coverage=<file>`);
    // empty, the default, writes none. The path belongs to the coverage model
    // the backend compiles into the artifact rather than to a startup lookup, so
    // a `build` and the `run` of what it built are given the same file (LRM 19,
    // docs/design/functional-coverage.md).
    std::string coverage_report;
    // Where to write the branch-feedback report (`--feedback=<file>`, `run` only);
    // empty, the default, instruments nothing. Each data-dependent branch counts
    // the edges it takes, per definition, and the report lists them by source
    // location (docs/design/feedback.md). The counters cost simulation time and
    // never change what the design computes.
    std::string feedback_report;
    // Where to save the run's raw feedback counters (`--feedback-save=<file>`, `run`
    // only), for a later compilation's `feedback_use`. Instruments like
    // `feedback_report`; either one turns the counters on.
    std::string feedback_save;
    // A profile saved by `feedback_save` to compile with (`--feedback-use=<file>`):
    // each branch it covers gets its counted edge weights, and block placement lays
    // the code out from them (docs/design/feedback.md). A body whose layout no longer
    // matches what was saved gets none. Changes code layout, never semantics.
    std::string feedback_use;
    // Recompile the design's thunks as optimized code during the run, weighted
    // by the run's counters, and swap them in at a time-step boundary (`--tier-up`,
    // `run` only; docs/design/TIERING.md, "Swapping code"). Off when unset; otherwise
    // the compile starts once this many time steps have ended, on its own thread,
    // and is installed at the first boundary after it is done. Turns the counters
    // on, as `feedback_report` does. Changes speed, never what the design computes.
    std::optional<uint64_t> tier_up_after;
    // With `tier_up_after`: the boundary that starts the compile waits for it,
    // and every boundary after alternates the baseline and optimized entries
    // (`--tier-up=stress`), so both run interleaved through the rest of the run.
    bool tier_up_stress = false;
    // Where to write the value stability report (`--stability=<file>`, `run`
    // only): instance state is sampled at time-step boundaries and each signal's
    // changes between samples counted (feedback.md, "Value stability"). Empty:
    // nothing is sampled. Changes speed, never what the design computes.
    std::string stability_report;
    // A fixed sampling interval in time steps, which each interval is drawn
    // around; unset, the interval follows the overhead budget. For tests, whose
    // runs must sample at the same steps whatever the machine's speed.
    std::optional<uint64_t> stability_period;
    // Stop the simulation at this absolute simulation time, in femtoseconds
    // (`--stop-time`); unset runs until $finish or until no event remains.
    std::optional<uint64_t> stop_time_fs;
    // Collect at every safepoint and at every allocation (`--gc-stress`). Not a performance mode: it
    // turns a latent missing root into a deterministic failure on the first
    // collection instead of a rare corruption much later, and it is the
    // differential partner for the ordinary cadence now that there is no
    // uncollected mode to compare against (garbage-collection.md).
    bool gc_stress = false;
    // Print a collection summary when the design exits (`--gc-stats`): counts,
    // bytes, and what the soft ceiling did. rt_gc_config::stats
    // (src/runtime/Gc.h:153).
    bool gc_stats = false;
    // Bytes allocated between collections (`--gc-nursery=<bytes>`): the budget
    // whose exhaustion is what makes a collection due at the next quiescent edge
    // (garbage-collection.md). 8 MiB is a starting point, to be replaced by
    // whatever the measurements argue for, not a derived constant.
    uint64_t gc_nursery_bytes = 8ull << 20;
    // Ceiling on the class heap in bytes (`--gc-heap-max=<bytes>`); 0 = no ceiling, which
    // is the default. An allocation that would pass it first collects everything the
    // design can no longer reach, and ends the run with a located fatal if the objects
    // still do not fit (garbage-collection.md). The heap grows in 4 MiB chunks, so
    // the ceiling is the largest whole number of them that fits, and at least one. It
    // bounds the objects, not the strings and containers they own.
    uint64_t gc_heap_bytes_max = 0;
    // One full collection per N collections (`--gc-full-every=N`); 0 = let the
    // runtime decide from heap growth, which is the default. Only a full
    // collection reclaims garbage that has already been promoted or re-derives
    // which lines hold old survivors, so this is the knob that trades young-
    // collection cheapness against how long dead old objects linger
    // (garbage-collection.md).
    uint32_t gc_full_every = 0;
};

} // namespace clotho::ir
