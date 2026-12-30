#pragma once

// JIT simulator: the primary driver behavior. Rather than emitting LLVM IR for
// an external toolchain, build the design's module in-process, hand it to an
// ORC LLJIT, eagerly compile it for the host, and run its `clotho_main` through rt_run. The IR
// emission paths (emit_llvm / print_module, behind `clotho build`) remain for debugging.

#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "SimConfig.h"
#include "SourceLoc.h"
#include "Timing.h"

namespace clotho::ir {

class Module;

// Build, JIT-compile and run `m` on the host through rt_run. Returns the
// process exit code of the run: 0, unless the run ended in a `$fatal` (1, LRM
// 20.10) or was interrupted by SIGINT (130). A `$finish` of any level, `$error`,
// `$warning` and a failed assertion leave it 0. On any setup or compilation
// failure, writes the reason to llvm::errs() and returns a negative sentinel so
// the driver can exit non-zero. If `timings` is non-null, the LLVM compile and
// simulation phase durations are recorded into it. `config` is forwarded to
// build_modules; `config.stop_time_fs` also ends the run at that simulation time
// (see rt_run_config). `plusargs` are the command-line arguments that followed
// a leading `+` (LRM §21.6), in source order, with the `+` itself stripped; made
// available to $test$plusargs / $value$plusargs. `resolve` decodes the source
// locations a sanitizer bakes into its reports and the one a backend refusal
// points at (see build_modules); without it they read "<unknown>".
int run_jit(Module&                           m,
            Timings*                          timings  = nullptr,
            const SimulationConfig&           config   = {},
            std::span<const std::string_view> plusargs = {},
            const LocResolver&                resolve  = {});

// The status a process that made the run exits with: run_jit's `status`, or 1 where
// setup failed.
inline int process_status(int status) {
    return status < 0 ? 1 : status;
}

#ifdef CLOTHO_EXTRA_ASSERTS
// What the scheduler trace's checker found in the run that just ended (docs/design/
// scheduler-trace.md): the rule it broke ("R5.1") and its report.
struct TraceViolation {
    std::string rule;
    std::string report;
};

using TraceHook = std::function<void(const TraceViolation&)>;

// Install `hook` for every run that follows, or none with an empty one. run_jit calls it once
// a run that broke a rule has returned, on the host's side of the JIT, so it may throw: the
// test that ran the design fails. The runtime has already printed the report on stderr, so a
// host with no hook still shows it; the run's exit status is its own.
void set_trace_hook(TraceHook hook);
#endif

} // namespace clotho::ir
