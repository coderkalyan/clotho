#pragma once

// Lowering: SystemVerilog source -> clotho process IR. Parses and elaborates
// with slang, then walks the elaborated AST of each top module into an
// ir::Module (one Process per continuous assign / procedural block). Multiple
// top-level modules flatten into the one Module, each prefixed by its name.
//
// Unsupported constructs are reported through `diagnostics` rather than
// crashing; see PRINCIPLES.md on never silently accepting a construct Clotho does
// not implement.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Diagnostic.h"
#include "SourceContext.h"
#include "ir/SimConfig.h"
#include "ir/SourceLoc.h"
#include "ir/Timing.h"

namespace clotho {

namespace ir {
class Module;
}

// Which semantics a run judges the design under.
//
// A different axis from the command. `lint` names the activity -- analyse and
// report, write nothing -- and this names what the analysis is measured against.
// TODO: a synthesis policy (no command or option selects one yet; `Sim` is the
// only value) would let `lint` ask "would a synthesiser object to this?" without
// a synthesiser in the loop. Calling the severity set a "lint policy" would
// conflate the two and leave the interesting question (under which semantics?)
// unanswered.
//
// Only what genuinely differs by semantics belongs here. Clotho's own hard
// limits -- the promotions it makes because its signal model or symbol table
// cannot represent the alternative -- are NOT policy and must hold under every
// value; see apply_severity_policy for the split. A policy able to relax those
// would generate miscompiles, not options.
enum class DiagnosticPolicy : uint8_t {
    // IEEE 1800 simulation semantics. The default, and the only value `run` can
    // meaningfully use: anything it rejects is something Clotho cannot simulate.
    Sim,
};

struct LowerResult {
    // Defined where ir::Module is complete, so that this header need not include it.
    LowerResult();
    LowerResult(LowerResult&&) noexcept;
    LowerResult& operator=(LowerResult&&) noexcept;
    ~LowerResult();

    // The lowered module, or null if lowering failed.
    std::unique_ptr<ir::Module> module;
    // Everything the frontend found, as structured items. Non-empty on success
    // too (warnings). Ordered as produced: slang's elaboration and analysis
    // diagnostics first, then any Clotho lowering diagnostic.
    std::vector<Diagnostic> diagnostics;
    // Keeps the slang SourceManager alive so a `SourceLoc` in `module` or in
    // `diagnostics` can still be resolved to a file position. Shared rather than
    // owned so a diagnostic list may outlive the result it came from. Never null.
    std::shared_ptr<const SourceContext> sources;
    // Whether a usable module was produced.
    bool ok = false;

    // Convenience for CLI output and test failure messages: the diagnostics
    // rendered against `sources`. Equivalent to `render(diagnostics,
    // sources.get())`.
    [[nodiscard]] std::string diagnostic_text() const {
        return render(diagnostics, sources.get());
    }
};

// The $system access tier is threaded through every entry point so the
// compile-time gate can refuse (or constant-check) a shell-exec task. Defaults
// to Off — $system is a hard error unless the caller opts in.

// `allow_port_coercion` (`--allow-port-coercion`) coerces the ports LRM 23.3.3.1 lets a
// tool coerce to inout, where doing so changes what the design observes; by default
// such a port is an error (Lowerer::needs_port_coercion). Every entry point takes it
// last and defaults to refusing, `lower_buffer` (the language server) included.

// Lower several source files compiled together into one design. Paths are
// parsed in order and added to a single Compilation before elaboration. No
// preprocessor options; for command-line defines/include-dirs/library flags use
// `lower_sources`.
LowerResult lower_files(std::span<const std::string_view> paths,
                        Timings*                          timings             = nullptr,
                        ir::SystemAccess                  allow_system        = ir::SystemAccess::Off,
                        bool                              allow_port_coercion = false);

// Lower a design described by slang command-line arguments (source files plus
// `-D`/`+define+`, `-I`/`+incdir+`, `-f` command files, `-y`/`-v` libraries,
// `--top`, `--timescale`, `--std`, ...). Builds a `driver::Driver`, parses the
// args with it, and lowers the result; every file is merged into one compilation
// unit (LRM 3.12, single-unit: `` `define `` macros and `$unit` declarations span
// files). `args` must exclude runtime plusargs, which slang would reject.
LowerResult lower_sources(std::span<const std::string_view> args,
                          Timings*                          timings             = nullptr,
                          ir::SystemAccess                  allow_system        = ir::SystemAccess::Off,
                          bool                              allow_port_coercion = false);

// Lower a design from a Driver the caller built and already parsed with
// `parseCommandLine`. This is the entry the CLI uses: `clotho` registers its own
// options on the Driver's `CommandLine`, so one parser and one `--help` cover
// both tools' options and neither has to forward to the other. Takes ownership —
// the returned `sources` keeps the Driver (hence its SourceManager) alive so a
// `SourceLoc` stays resolvable. `path_prefix_map` changes how the simulation's
// messages show source paths (SourceContext::shown_file). `stats` selects the
// frontend's `--stat` reports (ir::Stat). `as_written` lowers the design as
// written: the processes whose results nothing reads are kept, every input and
// output port keeps storage of its own, and every `always` keeps the whole event
// control it was written with, where otherwise the first are removed, the second
// merged with what they connect to and the third loses the variables only its
// own procedure writes (ir::prune_self_waits); `lint`, `synth` and a debugger
// (`--as-written`) want every signal there is.
// A consumer of a lowered module whose findings belong to the design's diagnostics:
// what it returns is rendered and reported (`--diag-json` included) as Clotho's own
// are. Run once, on a module lowered without error.
using LateCheck = std::function<std::vector<Diagnostic>(const ir::Module&)>;

LowerResult lower_driver(std::unique_ptr<slang::driver::Driver> driver,
                         Timings*                               timings             = nullptr,
                         ir::SystemAccess                       allow_system        = ir::SystemAccess::Off,
                         PathPrefixMap                          path_prefix_map     = {},
                         bool                                   allow_port_coercion = false,
                         uint32_t                               stats               = 0,
                         bool                                   as_written          = false,
                         LateCheck                              late_check          = {});

// Lower a SystemVerilog source fragment held in memory. If `timings` is non-null,
// the front-end and analysis phase durations are accumulated into it.
// `as_written` as for lower_driver: a test that inspects how a construct lowers,
// rather than what a design does, lowers the design as written. `stats` as for
// lower_driver: a test of a compiler report selects it here.
LowerResult lower_text(std::string_view source,
                       Timings*         timings             = nullptr,
                       ir::SystemAccess allow_system        = ir::SystemAccess::Off,
                       bool             allow_port_coercion = false,
                       bool             as_written          = false,
                       uint32_t         stats               = 0);

// Lower an editor's in-memory buffer, named `path` so its diagnostics can be
// attributed back to the file the client has open.
//
// Three things distinguish this from `lower_text`, and all three exist for the
// language server:
//
//   * The buffer is assigned to a SourceManager this call OWNS, not to slang's
//     process-wide static one. `lower_text` borrows the static manager, so every
//     keystroke would leak a buffer for the process lifetime and two concurrent
//     calls would race -- it is the one lowering path that is not reentrant.
//   * The buffer carries `path`, so a diagnostic resolves to the client's file
//     rather than to the literal name "source".
//   * Unknown modules are ignored during elaboration. An open buffer is
//     normally one file of a design whose other files are not present, and
//     without this a file that instantiates anything reports `unknown module`
//     per instance. NOT `CompilationFlags::LintMode`, which sounds like the
//     flag for this and is not: it marks every scope uninstantiated and so
//     deletes the whole unused-signal family. See lower_compilation's
//     `partial` argument for what a partial design does suppress, and why the
//     line falls where it does.
//
// Consequence: findings that need the instantiating context (port width
// mismatches across a boundary, parameter-dependent widths) do not appear, and
// parameters take their declared defaults -- so an answer from this entry point
// describes the module in isolation, not the module as the design instantiates
// it.
LowerResult lower_buffer(std::string_view path,
                         std::string_view text,
                         Timings*         timings      = nullptr,
                         ir::SystemAccess allow_system = ir::SystemAccess::Off);

// Twin mode (tests/Twin.h). The backend shares one lowering
// of a unit's code between its instances, and checks it against each instance's
// own only for units a design instantiates twice, so a bake the taint list misses
// goes unseen by every design that has one instance of the unit. With a twin check
// installed, every design that lowers (the entry points above but `lower_buffer`)
// is lowered a second time with each of its top-level modules instantiated twice
// by a synthetic wrapper module, and the check is handed that second lowering. The
// check throws when the instances do not run the same code; the exception
// propagates out of the lowering entry point, so the test (or run) that compiled the
// design fails. A design whose twin form cannot be built is skipped, and counted
// by why.
enum class TwinVerdict : uint8_t {
    Checked, // the backend lowered the twin design and its shared code matched
    Refused, // the backend refuses the twin design (the refusal is the design's own)
};
using TwinCheck = std::function<TwinVerdict(const LowerResult& twin)>;

// Install `check` for every lowering that follows, or none with an empty one.
void set_twin_check(TwinCheck check);

struct TwinStats {
    uint64_t                        twinned = 0; // designs whose twin form the check ran on
    std::map<std::string, uint64_t> skipped;     // designs not checked, by reason
};
const TwinStats& twin_stats();

// Config-matrix mode (tests/ConfigMatrix.h). With a design check
// installed, `lower_text`, `lower_files` and `lower_sources` hand it every design
// they lower, refused ones included, together with the inputs that lowered it, so
// the check can lower and run the same design again in another process
// (tests/ConfigMatrix.h does, under each backend gate). A throw propagates out of
// the entry point, so the test that lowered the design fails. `lower_driver` (its
// Driver cannot be replayed) and `lower_buffer` (a partial design) do not call it,
// and neither does twin mode's second lowering.
struct LowerInputs {
    enum class Entry : uint8_t {
        Text,    // lower_text: `text` is the source
        Files,   // lower_files: `args` are the paths
        Sources, // lower_sources: `args` are the slang arguments
    };
    Entry                             entry = Entry::Text;
    std::string_view                  text;
    std::span<const std::string_view> args;
    ir::SystemAccess                  allow_system        = ir::SystemAccess::Off;
    bool                              allow_port_coercion = false;
};
using DesignCheck = std::function<void(const LowerResult& result, const LowerInputs& inputs)>;

// Install `check` for every lowering that follows, or none with an empty one.
void set_design_check(DesignCheck check);

// Decode a source extent for whoever needs one: the IR dump's headers, and the
// snippet a runtime diagnostic bakes into its report. Everything comes from the
// SourceManager lowering handed back, so the returned resolver borrows `result`
// and stays valid for exactly as long as it does.
ir::LocResolver loc_resolver(const LowerResult& result);

} // namespace clotho
