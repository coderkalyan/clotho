#include <algorithm>
#include <cctype>
#include <charconv>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <print>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include <llvm/ADT/SmallString.h>
#include <llvm/MC/MCSubtargetInfo.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/Path.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/TargetParser/SubtargetFeature.h>

#include <slang/driver/Driver.h>
#include <slang/util/String.h>
#include <slang/util/VersionInfo.h>

#include "Lower.h"
#ifdef CLOTHO_DAP
#include "dap/Dap.h"
#endif
#include "ir/BuildId.h"
#include "ir/Codegen.h"
#include "ir/Jit.h"
#include "ir/ObjectCache.h"
#include "ir/Printer.h"
#include "link/Link.h"
#include "runtime/Runtime.h"
#ifdef CLOTHO_LSP
#include "lsp/Lsp.h"
#endif
#ifdef CLOTHO_SYNTH
#include "legalize/Legalize.h"
#include "legalize/Materialize.h"
#endif

// Thin driver over libclotho / libclotho_ir: take SystemVerilog sources, run
// them through the lowering pipeline, then write the compiled artifact
// (`build`), JIT-compile and simulate it (`run`), or report only what the
// frontend found (`lint`). Every compiler decision lives in the libraries; this
// file is argument handling and reporting.
//
//   clotho build [options] <source>...             write an executable that simulates, or generated code
//   clotho run   [options] <source>... [+arg...]   compile, then simulate
//   clotho lint  [options] <source>...             diagnostics only
//   clotho lsp                                     serve an editor over stdio (CLOTHO_LSP)
//   clotho dap                                     debug a design for an editor (CLOTHO_DAP)
//
// One parser, one namespace, one --help: Clotho's options are registered on the
// slang Driver's own CommandLine (register_options below, before
// addStandardArgs so they head the help text), and the Driver parses the whole
// line. So `-D`, `-I`, `-y`, `-v`, `-f`, `--top`, `-G`, `--timescale`, `--std`,
// `-W`, `--error-limit` and `-j` are not "forwarded" to anything — they are
// simply options this tool has, listed by --help alongside --emit and -o, and a
// typo in either set gets slang's "did you mean" instead of silent passthrough.
//
// Two things argv still needs before slang sees it: the leading command word,
// and runtime plusargs (LRM 21.6, `run` only, read by $test$plusargs /
// $value$plusargs), which slang would reject as unknown `+` options. A `+arg`
// that is not one of the `+` forms slang registers is taken as a plusarg; `--`
// ends plusarg interpretation and passes everything after it to slang as given.
//
// Sources always share one compilation unit (LRM 3.12): `` `define `` macros
// and `$unit` declarations span files, parsed in the order given.
//
// Exit status: 0 success; 1 compile / emission / JIT failure (or, for `lint`, a
// diagnostic that reached Error); 2 usage error; under `run`, otherwise the
// simulated design's own status. An internal error prints kInternalError and
// ends the process by its signal.

namespace {

using clotho::ir::Sanitizer;
using clotho::ir::SimulationConfig;
using clotho::ir::Stat;
using clotho::ir::SystemAccess;

// What `--version` prints after "clotho", and what the language and debug
// servers report to their clients: the release, then the commit it was built from.
constexpr std::string_view kVersion = CLOTHO_VERSION " (" CLOTHO_GIT_HASH ")";

// A failed assertion, an uncaught exception or a crash anywhere in the process
// (the compiler, the runtime, or generated code) is a bug in Clotho, never in the
// design. The user is told so, and where to report it, instead of seeing a bare
// abort or segfault.
constexpr std::string_view kInternalError =
  "\nclotho " CLOTHO_VERSION " (" CLOTHO_GIT_HASH "): internal error.\n"
  "This is a bug in Clotho, not in your design. Please report it, with the\n"
  "design that triggered it, at https://github.com/clotho-sim/clotho/issues\n";

// Runs in signal context, so it only finishes an open VCD dump and writes a fixed
// string. The handler is installed one-shot, so re-raising ends the process with
// the original signal and the exit status still names it.
void print_internal_error(int sig) {
    rt_vcd_crash_flush();
#ifdef _WIN32
    _write(2, kInternalError.data(), static_cast<unsigned>(kInternalError.size()));
    std::signal(sig, SIG_DFL);
#else
    (void)!write(STDERR_FILENO, kInternalError.data(), kInternalError.size());
#endif
    std::raise(sig);
}

enum class Command : uint8_t { Build, Run, Lint, Synth, Lsp, Dap };

// A set of commands, one bit per Command.
using Commands = uint32_t;

constexpr Commands bit(Command command) {
    return Commands{ 1 } << static_cast<uint32_t>(command);
}

// The commands that read source. An option about reading it (`--time`,
// `--allow-system`) is scoped to all of them, `lint` included.
constexpr Commands kSource = bit(Command::Build) | bit(Command::Run) | bit(Command::Lint)
#ifdef CLOTHO_SYNTH
                             | bit(Command::Synth)
#endif
  ;
constexpr Commands kAny = kSource
#ifdef CLOTHO_LSP
                          | bit(Command::Lsp)
#endif
#ifdef CLOTHO_DAP
                          | bit(Command::Dap)
#endif
  ;

// The options the design is compiled with, which `build` is told exactly as
// `run` is: the --gc-* group (the backend bakes an rt_gc_config into the emitted
// module and calls rt_gc_init from its main), `--coverage` (the coverage model
// the backend emits names its own destination, so the report file is compiled
// in, not something an executable can be told when it runs), `--dpi-lib`, and
// `-O`, `--stat` and `--sanitize`, which steer code generation. `lint` and
// `synth` never reach code generation, so they refuse all of these.
constexpr Commands kBuildRun = bit(Command::Build) | bit(Command::Run);

// `-o` names the artifact, and two commands produce one.
constexpr Commands kArtifact = bit(Command::Build)
#ifdef CLOTHO_SYNTH
                               | bit(Command::Synth)
#endif
  ;

// A command as the user types it.
struct CommandInfo {
    Command          command;
    std::string_view name;
    // One line, lowercase and unpunctuated: the command list in `--help`.
    std::string_view summary;
    // What follows the name on its usage line.
    std::string_view usage;
    // A paragraph for the command's own help, after its usage line.
    std::string_view notes = {};
};

// Runtime plusargs (LRM 21.6) are `run`'s alone. See is_slang_plusarg.
constexpr std::string_view kPlusargNote =
  "An argument starting with '+' that is not an option goes to the design itself, for $test$plusargs "
  "and $value$plusargs to read while it runs (LRM 21.6). Use '--' to stop that and pass everything "
  "after it through as written.";

// Where `build` writes without `-o`. See refuses_terminal_artifact.
constexpr std::string_view kBuildNote =
  "Without -o an executable is written to the current directory, named after the design's first "
  "top-level module, and any other output goes to stdout unless that is a terminal; pass -o - to "
  "print it there anyway.";

// The commands this build has, in the order `--help` lists them. `synth`, `lsp`
// and `dap` are compiled out of a Release build, and a usage message that offers
// a command the binary will then reject is worse than one that never mentions it.
constexpr CommandInfo kCommands[] = {
    { Command::Build,
      "build",
      "compile the design into an executable that simulates it without clotho",
      "[options] <files>...",
      kBuildNote },
    { Command::Run, "run", "compile the design and simulate it", "[options] <files>... [+plusarg...]", kPlusargNote },
    { Command::Lint,
      "lint",
      "check the design and report problems, without compiling or running it",
      "[options] <files>..." },
#ifdef CLOTHO_SYNTH
    { Command::Synth, "synth", "write the design back out as synthesizable SystemVerilog", "[options] <files>..." },
#endif
#ifdef CLOTHO_LSP
    { Command::Lsp, "lsp", "serve the Language Server Protocol over stdin/stdout, for an editor", "" },
#endif
#ifdef CLOTHO_DAP
    { Command::Dap, "dap", "serve the Debug Adapter Protocol over stdin/stdout, to debug a design", "" },
#endif
};

const CommandInfo* find_command(std::string_view name) {
    for (const CommandInfo& c : kCommands) {
        if (c.name == name) {
            return &c;
        }
    }
    return nullptr;
}

const CommandInfo& command_info(Command command) {
    for (const CommandInfo& c : kCommands) {
        if (c.command == command) {
            return c;
        }
    }
    // Every Command a user can select has a row, and the dispatch only selects those.
    std::println(stderr, "clotho: internal error: no command table row");
    std::abort();
}

std::string_view command_name(Command command) {
    return command_info(command).name;
}

// The names of the commands in `set`, in listing order, as a sentence lists
// them: 'a', then 'a' or 'b', then 'a', 'b' or 'c'.
std::string command_list(Commands set) {
    std::vector<std::string_view> names;
    for (const CommandInfo& c : kCommands) {
        if ((set & bit(c.command)) != 0) {
            names.push_back(c.name);
        }
    }
    std::string text;
    for (size_t i = 0; i < names.size(); ++i) {
        if (i > 0) {
            text += i + 1 == names.size() ? " or " : ", ";
        }
        text += std::format("'{}'", names[i]);
    }
    return text;
}

template<typename T>
bool is_given(const std::optional<T>& value) {
    return value.has_value();
}

template<typename T>
bool is_given(const std::vector<T>& value) {
    return !value.empty();
}

// "[build|run] ": the commands that take an option, as `--help-all` prints them in
// front of its description. Empty when every command that reads source takes it.
std::string scope_tag(Commands commands) {
    if ((commands & kSource) == kSource) {
        return {};
    }
    std::string tag = "[";
    for (const CommandInfo& c : kCommands) {
        if ((commands & bit(c.command)) != 0) {
            tag += tag.size() > 1 ? "|" : "";
            tag += c.name;
        }
    }
    return tag + "] ";
}

// The options Clotho registers on the Driver's CommandLine, each with the
// commands that take it. One registration feeds the parser, the check that an
// option is not used under a command that ignores it (check_scope), and which
// commands' help lists it, so the three cannot disagree.
class Registry {
public:
    struct Entry {
        // The first spelling, which is how diagnostics name the option.
        std::string           name;
        Commands              commands;
        std::function<bool()> given;
        // For working on clotho or tuning its internals: only `--help-all` lists it.
        bool developer = false;
    };

    explicit Registry(slang::CommandLine& cl)
      : cl_(cl) {}

    // `names`, `value`, `desc` and what follows are slang's CommandLine::add.
    // The value's variable is also how the entry knows whether the command line
    // gave the option.
    template<typename T, typename... Rest>
    void add(Commands commands, std::string_view names, T& value, std::string_view desc, Rest&&... rest) {
        cl_.add(names, value, desc, std::forward<Rest>(rest)...);
        entries_.push_back(
          { std::string(names.substr(0, names.find(','))), commands, [&value] { return is_given(value); } });
    }

    // An option for working on clotho or tuning its internals rather than for
    // simulating a design. It parses and is scope-checked like any other; only
    // `--help-all` lists it, under its own heading.
    template<typename T, typename... Rest>
    void add_developer(Commands commands, std::string_view names, T& value, std::string_view desc, Rest&&... rest) {
        add(commands, names, value, desc, std::forward<Rest>(rest)...);
        entries_.back().developer = true;
    }

    std::span<const Entry> entries() const {
        return entries_;
    }

    const Entry* find(std::string_view name) const {
        for (const Entry& e : entries_) {
            if (e.name == name) {
                return &e;
            }
        }
        return nullptr;
    }

private:
    slang::CommandLine& cl_;
    std::vector<Entry>  entries_;
};

// What `build` writes.
enum class Emit : uint8_t {
    Exe,     // an executable for this machine (the default)
    Ir,      // Clotho process IR
    Llvm,    // LLVM IR after the coroutine-lowering pipeline
    LlvmUnits, // one file of LLVM IR per module (post-pipeline), into the directory of -o
    LlvmRaw, // LLVM IR straight from the backend, llvm.coro.* intact
};

// Clotho's own options, as slang CommandLine targets: unset optional means "not
// given", which is what the command-scope checks below key on.
struct Options {
    std::optional<bool>        help;
    std::optional<bool>        help_all;
    std::optional<bool>        version;
    std::optional<std::string> emit;
    std::optional<std::string> out;
    std::optional<std::string> cpu;
    std::optional<bool>        time;
    std::optional<bool>        o3;
    std::optional<bool>        no_cache;
    std::vector<std::string>   stats;
    std::vector<std::string>   sanitizers;
    std::optional<std::string> coverage;
    std::optional<bool>        gc_stress;
    std::optional<bool>        gc_stats;
    std::optional<uint64_t>    gc_nursery_bytes;
    std::optional<uint64_t>    gc_heap_bytes_max;
    std::optional<uint32_t>    gc_full_every;
    std::optional<std::string> allow_system;
    std::optional<bool>        allow_port_coercion;
    std::optional<bool>        loose_timescale;
    std::optional<bool>        loose_stale_ref;
    std::optional<bool>        as_written;
    std::optional<std::string> stop_time;
    std::vector<std::string>   dpi_libs;
    std::vector<std::string>   path_prefix_maps;
    std::optional<bool>        perf_jitdump;
    std::optional<std::string> feedback;
    std::optional<std::string> feedback_save;
    std::optional<std::string> feedback_use;
    std::optional<std::string> tier_up;
    std::optional<std::string> stability;
    std::optional<uint64_t>    stability_period;
    std::optional<std::string> sidecar;
    std::optional<std::string> target;
    std::optional<std::string> hierarchy;
    std::optional<bool>        no_legalize;
    std::optional<bool>        full_case;
    std::optional<bool>        parallel_case;
};

// The `--sanitize` checks this build actually has. `xprov` is compiled out of a
// Release build (CMakeLists CLOTHO_XSAN): it is parsed and carried in
// SimulationConfig but no backend pass reads the bit yet, and a check that
// silently reports nothing is worse than one the binary says it does not know.
constexpr std::string_view kSanitizeList =
#ifdef CLOTHO_XSAN
  "bounds, divzero or xprov";
#else
  "bounds or divzero";
#endif

// Every option is registered here, except those slang already has. What a new one should be:
//
// - A switch that leaves results unchanged, used to compare two code paths, is a
//   SimulationConfig field and not an option.
// - A counter or report is a `--stat` value, not its own option or an environment variable.
// - A runtime check is a `--sanitize` value, and must leave results identical.
// - A mode that changes results is an option with a value, not a `--no-` flag.
//
// One that affects only a run belongs to `run`. One compiled into the executable belongs to
// both `build` and `run`.
//
// Wording rule for everything a user reads: say what the option does for the
// design being simulated, not how Clotho implements it. An option that exists
// only for working on Clotho itself says so ("for working on clotho"), which is
// the one place implementation vocabulary belongs.
//
// Registered before Driver::addStandardArgs so these head the --help listing.
// The first argument of each registration is the commands that take the option;
// check_scope refuses it under any other, and the description needs no tag of
// its own for that.
void register_options(Registry& r, Options& o) {
    r.add(bit(Command::Build),
          "--emit",
          o.emit,
          "What to write: exe (an executable that runs the simulation without clotho, the default), "
          "llvm (LLVM IR for the design), llvm-units (the LLVM IR of each unit's module and of the "
          "link glue, one file each, in the directory -o names), ir (Clotho's own intermediate form), "
          "llvm-raw (LLVM IR before the coroutine passes; for working on clotho)",
          "<target>");
    r.add(bit(Command::Build),
          "--cpu",
          o.cpu,
          "The processor an executable is compiled for: a baseline every machine of this "
          "kind has (x86-64-v2 on x86-64, Apple M1 on Apple Silicon, generic Armv8-A on other "
          "AArch64) by default, `native` for exactly this one, or an LLVM processor name",
          "<name>");
    r.add(kArtifact,
          "-o,--output",
          o.out,
          "Write the output to this file. Without it an executable is named after the design's first "
          "top-level module, and other output goes to stdout",
          "<file>",
          slang::CommandLineFlags::FilePath);
    r.add(kSource, "--time", o.time, "Print how long each stage took: reading the source, compiling, simulating");
    r.add(kBuildRun, "-O", o.o3, "Compile the design more thoroughly: slower to start up, faster to simulate");
    r.add(kBuildRun,
          "--no-cache",
          o.no_cache,
          "Compile all of the design, and do not keep the compiled code. By default clotho keeps it in "
          "your cache directory, or in the one the environment variable CLOTHO_CACHE_DIR names, and "
          "does not compile again what has not changed. The directory is cut to 5 GB once a day");
    r.add_developer(kBuildRun,
                    "--stat",
                    o.stats,
                    "Print a compiler statistic while building, for working on clotho: dedup, "
                    "dedup-sets, comb-fuse, finish, parallel, units, unit-code, never-x, tier-up, eager or "
                    "process-plan (repeatable, comma-separated)",
                    "<name>",
                    slang::CommandLineFlags::CommaList);
    r.add(kBuildRun,
          "--sanitize",
          o.sanitizers,
          "Check the design for a class of bug while it runs, reporting when one "
          "happens: bounds (an array index outside the array), divzero (a 2-state divide or modulo by zero, which gives 0)"
#ifdef CLOTHO_XSAN
          ", xprov (where an x value decided something, and what made it x)"
#endif
          ". Costs simulation time (repeatable, comma-separated)",
          "<check>",
          slang::CommandLineFlags::CommaList);
    r.add(kBuildRun,
          "--coverage",
          o.coverage,
          "Write the design's functional-coverage report here: which of the bins its "
          "covergroups declare the run reached, and which it never did (LRM 19). No report by "
          "default. An executable writes its report to the file `build` was given",
          "<file>",
          slang::CommandLineFlags::FilePath);
    r.add_developer(kBuildRun,
                    "--gc-stress",
                    o.gc_stress,
                    "Reclaim unused class objects at every opportunity instead of when the "
                    "design has created enough of them. Slow by design: it turns an object Clotho failed "
                    "to keep into an immediate wrong answer rather than a rare one, so it is for working "
                    "on clotho itself. An executable keeps the setting `build` was given");
    r.add(kBuildRun,
          "--gc-stats",
          o.gc_stats,
          "Print what reclaiming class objects did when the design exits: how many "
          "times it ran, how much it reclaimed, and how long the design was paused for it");
    r.add_developer(kBuildRun,
                    "--gc-nursery",
                    o.gc_nursery_bytes,
                    "How many bytes of class objects the design may create between one reclaim "
                    "and the next (default 8388608). A plain number of bytes",
                    "<bytes>");
    r.add_developer(kBuildRun,
                    "--gc-heap-max",
                    o.gc_heap_bytes_max,
                    "Size in bytes the design's class objects may occupy. An object that would pass "
                    "it first makes the design reclaim everything it can no longer reach, and if the "
                    "objects still do not fit the run stops with an error at that statement. The "
                    "heap grows in 4 MiB steps, so the limit is the largest whole number of them "
                    "that fits, and it does not count the strings and containers objects own. 0, the "
                    "default, sets no limit",
                    "<bytes>");
    r.add_developer(kBuildRun,
                    "--gc-full-every",
                    o.gc_full_every,
                    "Reclaim the whole heap on every Nth reclaim instead of only the objects "
                    "created since the last one. Only a whole-heap pass frees objects that have already "
                    "survived a reclaim, so this trades cheap frequent passes against how long those "
                    "linger. 0, the default, lets the runtime decide from how fast the heap is growing",
                    "<n>");
    r.add(kSource,
          "--allow-system",
          o.allow_system,
          "Let the design run shell commands through $system, refused by default: 'const' allows "
          "only commands written literally in the source, 'full' allows any command the design "
          "builds while it runs",
          "<tier>");
    r.add(kSource,
          "--allow-port-coercion",
          o.allow_port_coercion,
          "Coerce an input port the module drives, or an output port whose net has other drivers while the "
          "module reads it, to inout (LRM 23.3.3.1), refused by default: the inner and outer nets become one "
          "net. Only a port connected to a whole net of its own width can be coerced");
    r.add(kSource,
          "--loose-timescale",
          o.loose_timescale,
          "Accept a design where some parts declare a time scale and others do not, refused by "
          "default: the parts that do not take --timescale's value, or 1ns/1ns when it is not given");
    r.add(bit(Command::Run),
          "--stop-time",
          o.stop_time,
          "Stop the simulation at this simulation time, an integer and a unit with no space between "
          "(fs, ps, ns, us, ms or s), e.g. 100ns or 5us. Everything at or before that time runs, then the "
          "run ends as if the design had called $finish there: final blocks run and dump files are "
          "flushed. A time finer than the design's time precision is rounded up to the next tick",
          "<time>");
    r.add_developer(bit(Command::Run),
                    "--loose-stale-ref",
                    o.loose_stale_ref,
                    "Report and keep simulating when a ref argument no longer refers to the variable it "
                    "was bound to, which stops the run by default: growing or reordering an array or queue "
                    "while a ref refers to an element of it leaves that ref on something else entirely, so "
                    "nothing after the first one means anything. For naming every such ref in one run");
    r.add_developer(kBuildRun,
                    "--as-written",
                    o.as_written,
                    "Simulate the design as written: keep the logic whose results nothing reads, and give every "
                    "input and output port storage of its own, where otherwise the first is left out and the "
                    "second shares its connection's, so a debugger can show every signal. The debug adapter "
                    "passes it to the design it runs");
    r.add(kBuildRun,
          "--dpi-lib",
          o.dpi_libs,
          "Library holding the C functions this design imports through DPI-C. Give a .o or .a "
          "if C also calls back into the design; a .so is enough for imports alone. A "
          "Windows DLL that calls svdpi.h functions links libclotho_api.a, from Clotho's lib/",
          "<path>",
          slang::CommandLineFlags::FilePath);
    r.add(kBuildRun,
          "--path-prefix-map",
          o.path_prefix_maps,
          "Show source files under <dir> in the simulation's messages as <new> followed by the rest "
          "of their path, instead of relative to the directory clotho runs in, which an executable "
          "keeps. Repeatable; the longest matching <dir> wins. An empty <new> shows paths relative "
          "to <dir>",
          "<dir>=<new>");
#ifdef CLOTHO_SYNTH
    r.add(bit(Command::Synth),
          "--sidecar",
          o.sidecar,
          "Also write the JSON sidecar here: what the SystemVerilog cannot carry -- the "
          "original-to-emitted name map every constraint file depends on, and each signal's inferred "
          "storage, clock and reset",
          "<path>",
          slang::CommandLineFlags::FilePath);
    r.add(bit(Command::Synth),
          "--target",
          o.target,
          "Which language to write: '2005' for IEEE 1364-2005, 'sv' for IEEE 1800 (default)",
          "<lang>");
    r.add(bit(Command::Synth),
          "--hierarchy",
          o.hierarchy,
          "How much of the instance tree to keep: 'instances' writes one module per instance "
          "with names as written (default), 'flat' writes one module with paths mangled into names",
          "<mode>");
    r.add(bit(Command::Synth),
          "--no-legalize",
          o.no_legalize,
          "Translate the design as written instead of writing out the hardware it implies: no "
          "mux trees rebuilt, no implicit branch filled in");
    r.add(bit(Command::Synth),
          "--full-case",
          o.full_case,
          "Believe `full_case` and `unique`: a case the design says is complete stops inferring "
          "a latch. Reported wherever the claim is what removed the latch, since simulation will still "
          "hold the old value");
    r.add(bit(Command::Synth),
          "--parallel-case",
          o.parallel_case,
          "Believe `parallel_case` and `unique0`: the arms are treated as mutually exclusive");
#endif
    r.add_developer(bit(Command::Run),
                    "--perf-jitdump",
                    o.perf_jitdump,
                    "Let `perf` see names for the design's compiled code (writes a jitdump under "
                    "$JITDUMPDIR); for profiling clotho");
    r.add_developer(bit(Command::Run),
                    "--feedback",
                    o.feedback,
                    "Count which way each branch of the design goes and write the counts here, by "
                    "source location, when the run ends; for working on clotho's optimizer",
                    "<file>",
                    slang::CommandLineFlags::FilePath);
    r.add_developer(bit(Command::Run),
                    "--feedback-save",
                    o.feedback_save,
                    "Save the run's branch counts here for a later --feedback-use; for working on "
                    "clotho's optimizer",
                    "<file>",
                    slang::CommandLineFlags::FilePath);
    r.add_developer(kBuildRun,
                    "--feedback-use",
                    o.feedback_use,
                    "Lay the compiled code out from branch counts a run saved with --feedback-save; "
                    "for working on clotho's optimizer",
                    "<file>",
                    slang::CommandLineFlags::FilePath);
    r.add_developer(bit(Command::Run),
                    "--tier-up",
                    o.tier_up,
                    "Recompile the design's thunks as optimized code from the run's branch "
                    "counts, once this many time steps have ended, and swap them in; `stress` swaps "
                    "at the first step and then alternates baseline and optimized code at every step. For working on "
                    "clotho's optimizer",
                    "<steps|stress>");
    r.add_developer(bit(Command::Run),
                    "--stability",
                    o.stability,
                    "Sample the design's state at time steps and write here, when the run ends, how "
                    "often each signal changed between samples; for working on clotho's optimizer",
                    "<file>",
                    slang::CommandLineFlags::FilePath);
    r.add_developer(bit(Command::Run),
                    "--stability-period",
                    o.stability_period,
                    "With --stability: sample about every this many time steps, each interval drawn "
                    "from half to one and a half times it, in place of the interval the overhead "
                    "budget gives; 1 samples every step",
                    "<steps>");
    r.add(kAny, "-h,--help", o.help, "Show this help and exit");
    r.add(kAny, "--help-all", o.help_all, "Show every option, slang's included, and exit");
    r.add(kAny, "--version", o.version, "Show version information and exit");
}

int usage_error(std::string_view message) {
    std::println(stderr, "clotho: {}", message);
    std::println(stderr, "try 'clotho --help'");
    return 2;
}

// A `+` token slang owns: it registers `+define`, `+incdir` and `+libext`
// (Driver::addStandardArgs). Anything else starting with `+` is a runtime
// plusarg — `--` is the escape for a `+` command slang gained some other way
// (`--cmd-rename`).
bool is_slang_plusarg(std::string_view arg) {
    return arg.starts_with("+define+") || arg.starts_with("+incdir+") || arg.starts_with("+libext+");
}

// What to offer in place of a first argument that is not a command, or "". The
// likeliest mistake is leaving out `run` (`clotho design.sv`), so a file that
// exists, or one that looks like source, gets `clotho run <file>`. Otherwise a
// command within two edits, the way slang suggests an option: always shorter
// than the command itself, so a short command is not offered for noise.
std::string suggest_command(std::string_view word) {
    constexpr std::string_view source_extensions[] = { ".sv", ".v", ".svh", ".vh" };
    constexpr int              max_distance        = 2;

    std::error_code ec;
    const bool      is_file = std::filesystem::is_regular_file(std::filesystem::path(std::string(word)), ec);
    const bool      looks_like_source =
      std::ranges::any_of(source_extensions, [&](std::string_view ext) { return word.ends_with(ext); });
    if (is_file || looks_like_source) {
        return std::format("clotho run {}", word);
    }

    std::string lowered(word);
    std::ranges::transform(
      lowered, lowered.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string_view best          = "";
    int              best_distance = max_distance + 1;
    for (const CommandInfo& c : kCommands) {
        const int distance = slang::editDistance(c.name, lowered, max_distance);
        if (distance < best_distance && distance < static_cast<int>(c.name.size())) {
            best          = c.name;
            best_distance = distance;
        }
    }
    return std::string(best);
}

bool stdout_is_terminal() {
#ifdef _WIN32
    return _isatty(_fileno(stdout)) != 0;
#else
    return isatty(STDOUT_FILENO) != 0;
#endif
}

// `build` writes anything but an executable to stdout unless given `-o`, and a
// terminal is where that is almost always a forgotten `-o`: the generated code
// is pages of text nobody reads there. So the default is refused on
// a terminal; an explicit `-o -` still asks for it by name, and a pipe or a file
// is not a terminal.
bool refuses_terminal_artifact(Command command, Emit emit, bool out_given, bool stdout_terminal) {
    return command == Command::Build && emit != Emit::Exe && !out_given && stdout_terminal;
}

// The target `build` compiles an object or executable for: this kind of
// machine, at the processor --cpu names. The default is a baseline every machine
// of the kind has, so what is built on a new machine still runs on an older one;
// `native` is exactly this machine. Empty, with the reason in `error` and
// `usage` set when it is the user's to fix, if there is none.
std::optional<llvm::orc::JITTargetMachineBuilder> build_target(const std::optional<std::string>& cpu,
                                                               std::string&                      error,
                                                               bool&                             usage) {
    auto host = clotho::ir::host_target();
    if (!host) {
        error = std::format("cannot detect this machine's target: {}", llvm::toString(host.takeError()));
        usage = false;
        return std::nullopt;
    }
    if (cpu == "native") {
        return std::move(*host);
    }
    const llvm::Triple& triple = host->getTargetTriple();
    std::string         name;
    if (cpu.has_value()) {
        name = *cpu;
    } else if (triple.getArch() == llvm::Triple::x86_64) {
        name = "x86-64-v2";
    } else if (triple.isAArch64()) {
        name = triple.isOSDarwin() ? "apple-m1" : "generic";
    } else {
        error =
          std::format("no baseline processor is known for {}; pass --cpu native or a processor name", triple.str());
        usage = true;
        return std::nullopt;
    }
    // Asked of a subtarget made for no processor: one made for an unknown name
    // prints LLVM's own warning and carries on.
    std::string                                  lookup_error;
    const llvm::Target*                          llvm_target = llvm::TargetRegistry::lookupTarget(triple, lookup_error);
    const std::unique_ptr<llvm::MCSubtargetInfo> subtarget(
      llvm_target != nullptr ? llvm_target->createMCSubtargetInfo(triple, "", "") : nullptr);
    if (subtarget == nullptr || !subtarget->isCPUStringValid(name)) {
        error = std::format("unknown --cpu '{}': not a processor LLVM knows for {}", name, triple.str());
        usage = true;
        return std::nullopt;
    }
    host->setCPU(name);
    host->getFeatures() = llvm::SubtargetFeatures();
    return std::move(*host);
}

// Where compiled code is kept: the directory that the environment variable CLOTHO_CACHE_DIR
// names, else `clotho` in the user's cache directory. Null if it cannot be used, which is
// reported unless the default does not exist and cannot be created: a machine may have no
// home directory.
std::shared_ptr<const clotho::ir::ObjectCache> open_object_cache() {
    std::string       dir;
    const char* const variable = std::getenv("CLOTHO_CACHE_DIR");
    const bool        given    = variable != nullptr && variable[0] != '\0';
    if (given) {
        dir = variable;
    } else {
        llvm::SmallString<256> user;
        const bool             found = llvm::sys::path::cache_directory(user);
        if (found && !llvm::sys::path::is_absolute(user)) {
            // XDG_CACHE_HOME is empty or relative, which its specification says to ignore.
            user.clear();
            if (llvm::sys::path::home_directory(user)) {
                llvm::sys::path::append(user, ".cache");
            }
        }
        if (!found || user.empty()) {
            return nullptr;
        }
        llvm::sys::path::append(user, "clotho");
        dir = std::string(user);
    }
    if (clotho::ir::build_id().empty()) {
        std::println(stderr,
                     "clotho: warning: compiled code is not kept: this build of clotho or its LLVM has no build ID");
        return nullptr;
    }
    auto cache = clotho::ir::ObjectCache::open(dir);
    if (!cache) {
        const std::string why = llvm::toString(cache.takeError());
        if (given || llvm::sys::fs::exists(dir)) {
            std::println(stderr, "clotho: warning: compiled code is not kept: {}", why);
        }
        return nullptr;
    }
    return std::make_shared<const clotho::ir::ObjectCache>(std::move(*cache));
}

// A command-specific option used under another command is an error, not a
// silently ignored no-op.
bool check_scope(const Registry& registry, Command command, int& status) {
    for (const Registry::Entry& e : registry.entries()) {
        if (e.given() && (e.commands & bit(command)) == 0) {
            status = usage_error(
              std::format("{} applies to {}, not '{}'", e.name, command_list(e.commands), command_name(command)));
            return false;
        }
    }
    return true;
}

// Help is laid out for this many columns. An option's spelling gets at most
// kHelpKeyMax of them; a longer one puts its description on the line below.
constexpr size_t kHelpWidth  = 100;
constexpr size_t kHelpIndent = 2;
constexpr size_t kHelpGap    = 2;
constexpr size_t kHelpKeyMax = 32;

// The slang options a command's help lists beside Clotho's own: the ones most
// designs need, in the order they are listed. `--help-all` lists the rest. This
// only names options; slang's registration stays the one record of what each
// takes and says.
constexpr std::string_view kCommonSourceOptions[] = {
    "-f",
    "-F",
    "-I",
    "-D",
    "-U",
    "-y",
    "-Y",
    "--libmap",
    "-L",
    "--top",
    "-G",
    "--timescale",
    "-T",
    "--std",
    "-j",
    "--error-limit",
    "--color-diagnostics",
    "-W",
    "--diag-json",
};

// An option as slang's help text prints it.
struct HelpOption {
    std::vector<std::string> names; // "-I", "--include-directory", "+incdir"
    std::string              value; // "<dir-pattern>[,...]"; empty for a flag
    std::string              desc;

    bool has_name(std::string_view name) const {
        return std::ranges::find(names, name) != names.end();
    }
};

// One line of a listing: an option's spellings, then what it does.
struct HelpRow {
    std::string key;
    std::string desc;
};

struct HelpSection {
    std::string_view     title;
    std::vector<HelpRow> rows;
};

std::string_view trim(std::string_view text) {
    while (!text.empty() && text.front() == ' ') {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ') {
        text.remove_suffix(1);
    }
    return text;
}

// CommandLine prints its options but cannot enumerate them, so they are read back
// out of getHelpText: one entry per option, `  <names> <value>`, at least two
// spaces, then the description, with continuation lines indented to the same
// column. Option names and value placeholders never hold two spaces in a row.
std::vector<HelpOption> read_help_options(std::string_view text) {
    std::vector<HelpOption> options;
    bool                    listing = false;
    for (size_t pos = 0; pos < text.size();) {
        const size_t           end  = std::min(text.find('\n', pos), text.size());
        const std::string_view line = text.substr(pos, end - pos);
        pos                         = end + 1;
        if (!listing) {
            listing = line == "OPTIONS:";
        } else if (line.size() > 2 && line.starts_with("  ") && line[2] != ' ') {
            const std::string_view body  = line.substr(2);
            const size_t           gap   = body.find("  ");
            const std::string_view key   = trim(body.substr(0, gap));
            const size_t           space = key.find(' ');
            const std::string_view names = key.substr(0, space);
            HelpOption             option;
            for (size_t at = 0; at <= names.size();) {
                const size_t comma = std::min(names.find(',', at), names.size());
                option.names.emplace_back(names.substr(at, comma - at));
                at = comma + 1;
            }
            option.value = space == std::string_view::npos ? "" : trim(key.substr(space));
            option.desc  = gap == std::string_view::npos ? "" : trim(body.substr(gap));
            options.push_back(std::move(option));
        } else if (!trim(line).empty() && !options.empty()) {
            std::string& desc = options.back().desc;
            desc += desc.empty() ? "" : " ";
            desc += trim(line);
        }
    }
    return options;
}

// Greedy word wrap. A word longer than `width` gets a line of its own.
std::vector<std::string> wrap(std::string_view text, size_t width) {
    std::vector<std::string> lines;
    std::string              line;
    for (size_t pos = 0; pos < text.size();) {
        const size_t           end  = std::min(text.find(' ', pos), text.size());
        const std::string_view word = text.substr(pos, end - pos);
        pos                         = end + 1;
        if (word.empty()) {
            continue;
        }
        if (!line.empty() && line.size() + 1 + word.size() > width) {
            lines.push_back(std::move(line));
            line.clear();
        }
        line += line.empty() ? "" : " ";
        line += word;
    }
    if (!line.empty()) {
        lines.push_back(std::move(line));
    }
    return lines;
}

void append_paragraph(std::string& out, std::string_view text) {
    for (const std::string& line : wrap(text, kHelpWidth)) {
        out += line;
        out += '\n';
    }
    out += '\n';
}

// Lists the sections' rows with one description column, as wide as the widest
// spelling that fits in kHelpKeyMax.
void append_sections(std::string& out, const std::vector<HelpSection>& sections) {
    size_t widest = 0;
    for (const HelpSection& section : sections) {
        for (const HelpRow& row : section.rows) {
            if (row.key.size() <= kHelpKeyMax) {
                widest = std::max(widest, row.key.size());
            }
        }
    }
    const size_t desc_col   = kHelpIndent + widest + kHelpGap;
    const size_t desc_width = kHelpWidth - desc_col;
    for (const HelpSection& section : sections) {
        if (section.rows.empty()) {
            continue;
        }
        out += std::format("{}:\n", section.title);
        for (const HelpRow& row : section.rows) {
            const std::vector<std::string> lines = wrap(row.desc, desc_width);
            std::string                    head(kHelpIndent, ' ');
            head += row.key;
            size_t next = 0;
            if (row.key.size() <= widest && !lines.empty()) {
                head.resize(desc_col, ' ');
                head += lines[next++];
            }
            out += head;
            out += '\n';
            for (; next < lines.size(); ++next) {
                out += std::string(desc_col, ' ') + lines[next] + '\n';
            }
        }
        out += '\n';
    }
}

// An option's spellings and value placeholder as one listing key. The `+` forms
// (`+incdir`, `+define`, `+libext`) are Verilog-tool spellings of the same
// options, listed only when everything is.
std::string help_key(const HelpOption& option, bool with_plus_forms) {
    std::string key;
    for (const std::string& name : option.names) {
        if (with_plus_forms || !name.starts_with('+')) {
            key += key.empty() ? "" : ", ";
            key += name;
        }
    }
    if (!option.value.empty()) {
        key += ' ';
        key += option.value;
    }
    return key;
}

// The help for one command, for the command list and the options most designs
// need (`command` unset), or for every option (`all`).
std::string render_help(const Registry&           registry,
                        const slang::CommandLine& cmd_line,
                        std::optional<Command>    command,
                        bool                      all) {
    // `--help-all` after a command lists everything too.
    const bool scoped = command.has_value() && !all;

    std::string out;
    if (scoped) {
        const CommandInfo& info = command_info(*command);
        out += std::format("clotho {} — {}\n\nUsage: clotho {}", info.name, info.summary, info.name);
        out += info.usage.empty() ? "" : " ";
        out += info.usage;
        out += "\n\n";
        if (!info.notes.empty()) {
            append_paragraph(out, info.notes);
        }
    } else {
        out += "clotho — a SystemVerilog simulator\n\nUsage: clotho <command> [options] <files>...\n\n";
        HelpSection commands{ "Commands", {} };
        for (const CommandInfo& c : kCommands) {
            commands.rows.push_back({ std::string(c.name), std::string(c.summary) });
        }
        append_sections(out, { commands });
        if (all) {
            append_paragraph(out,
                             "A tag such as [build|run] names the commands that take an option; an option "
                             "with no tag is taken by every command that reads source.");
        }
    }

    const std::vector<HelpOption> options = read_help_options(cmd_line.getHelpText({}));
    HelpSection                   own{ "Options", {} };
    HelpSection                   developer{ "Developer options (for working on clotho)", {} };
    HelpSection                   source{ "Source options", {} };
    for (const HelpOption& option : options) {
        const Registry::Entry* entry = registry.find(option.names.front());
        if (entry != nullptr) {
            if (entry->developer && !all) {
                continue;
            }
            const bool listed =
              all || (scoped ? (entry->commands & bit(*command)) != 0 : (entry->commands & kSource) == kSource);
            if (listed) {
                HelpSection& section = entry->developer ? developer : own;
                section.rows.push_back(
                  { help_key(option, all), (all ? scope_tag(entry->commands) : "") + option.desc });
            }
        } else if (all) {
            source.rows.push_back({ help_key(option, true), option.desc });
        }
    }
    const bool reads_source = !scoped || (bit(*command) & kSource) != 0;
    if (!all && reads_source) {
        for (const std::string_view name : kCommonSourceOptions) {
            const auto found = std::ranges::find_if(options, [&](const HelpOption& o) { return o.has_name(name); });
            if (found != options.end()) {
                source.rows.push_back({ help_key(*found, false), found->desc });
            }
        }
    }
    append_sections(out, { own, developer, source });

    if (all) {
        append_paragraph(out, kPlusargNote);
    } else if (scoped && reads_source) {
        append_paragraph(out,
                         "Run 'clotho --help-all' for every option, including options for working on clotho and "
                         "the rest of the source options.");
    } else if (!scoped) {
        append_paragraph(out,
                         "Run 'clotho <command> --help' for the options of one command, and 'clotho --help-all' for "
                         "every option.");
    }
    return out;
}

// Phase timings go to stderr so stdout stays exactly the design's own output.
// Labels name what the stage does for the user's design, not the component that
// does it: "read source" is slang parse + elaborate, "analyze" is the lowering to
// Clotho's own form, "compile" is LLVM code generation. tests/perf/perf.py
// scrapes these, so a rename lands there too.
void report_timings(const clotho::Timings& t, Command command) {
    std::println(stderr, "timings (ms):");
    std::println(stderr, "  {:<12}{:>12.3f}", "read source", t.frontend_ms);
    std::println(stderr, "  {:<12}{:>12.3f}", "analyze", t.analysis_ms);
    if (t.llvm_ms > 0.0) {
        std::println(stderr, "  {:<12}{:>12.3f}", "compile", t.llvm_ms);
    }
    if (command == Command::Run) {
        std::println(stderr, "  {:<12}{:>12.3f}", "simulate", t.sim_ms);
    }
    const double total = t.frontend_ms + t.analysis_ms + t.llvm_ms + t.sim_ms;
    std::println(stderr, "  {:<12}{:>12.3f}", "total", total);
}

#ifdef CLOTHO_SYNTH
// What `synth` says of something its output leaves out.
std::string describe(const clotho::legalize::Omission& o) {
    using Kind = clotho::legalize::Omission::Kind;
    using clotho::legalize::Finding;
    const std::string name      = o.symbol.empty() ? std::string() : " '" + o.symbol + "'";
    const std::string unwritten = "this cannot be written as SystemVerilog; ";
    switch (o.kind) {
        case Kind::RejectedProcess: {
            const char* what = o.finding == Finding::Suspends         ? "a timing control here"
                               : o.finding == Finding::Call           ? "this subroutine call"
                               : o.finding == Finding::Fork           ? "a fork"
                               : o.finding == Finding::UnmodelledJump ? "a break or continue in this position"
                                                                      : "this construct";
            return std::string(what) + " is not synthesizable; the process is left out";
        }
        case Kind::Process:
            return unwritten + "the process is left out";
        case Kind::Assignment:
            return unwritten + (name.empty() ? "an assignment" : "the assignment to" + name) + " is left out";
        case Kind::LoopIteration:
            return "the iteration of a loop" + (name.empty() ? std::string() : " that assigns" + name) + " is left out";
        case Kind::Declaration:
            return (name.empty() ? std::string("a value the design needs") : "'" + o.symbol + "'") +
                   " has no synthesizable type (" + o.detail + "); it is left out";
        case Kind::Connection:
            return unwritten + "the connection of port" + name + " is left out";
        case Kind::Subroutine:
            return "subroutine" + name + " cannot be written as SystemVerilog; its declaration is left out";
        case Kind::OutsideInstance:
            return (name.empty() ? std::string("a process") : "'" + o.symbol + "'") +
                   " is outside every module instance; it is left out";
    }

    return "something is left out";
}

// Write `text` to `out`, or to stdout for "-".
bool write_text(std::string_view out, const std::string& text) {
    if (out == "-") {
        std::cout << text;
        return true;
    }
    std::ofstream os{ std::string(out) };
    if (!os) {
        std::println(stderr, "clotho: cannot open '{}'", out);
        return false;
    }
    os << text;
    return true;
}
#endif

// A fresh temporary directory for the objects of a build and the files embedded
// for its link, removed with this object. `path` is empty, with the reason on
// stderr, if there is none.
struct ScratchDir {
    std::string path;

    ScratchDir() {
        llvm::SmallString<128> dir;
        if (const std::error_code ec = llvm::sys::fs::createUniqueDirectory("clotho-build", dir)) {
            std::println(stderr, "clotho: cannot create a temporary directory: {}", ec.message());
            return;
        }
        path = std::string(dir);
    }
    ScratchDir(const ScratchDir&)            = delete;
    ScratchDir& operator=(const ScratchDir&) = delete;
    ~ScratchDir() {
        if (!path.empty()) {
            llvm::sys::fs::remove_directories(path);
        }
    }
};

// `build`: write the requested artifact. `-o -` means stdout. `target` is the
// build_target for an object or executable, null for anything else.
bool write_artifact(const clotho::LowerResult&                result,
                    Emit                                      emit,
                    std::string_view                          out,
                    const llvm::orc::JITTargetMachineBuilder* target,
                    const SimulationConfig&                   config,
                    clotho::Timings*                          timings) {
    const bool to_stdout = out == "-";
    // Locations are resolvable because lowering hands back the SourceManager. An
    // IR dump you cannot map to source is much less useful when debugging a
    // lowering problem, and a sanitizer report with no file:line is barely a
    // report at all.
    const auto resolve = clotho::loc_resolver(result);
    if (emit == Emit::Ir) {
        if (to_stdout) {
            clotho::ir::print_module(*result.module, std::cout, resolve);
            return true;
        }
        std::ofstream os{ std::string(out) };
        if (!os) {
            std::println(stderr, "clotho: cannot open '{}'", out);
            return false;
        }
        clotho::ir::print_module(*result.module, os, resolve);
        return true;
    }
    if (emit == Emit::Exe) {
        // One object per module, generated in parallel, and the embedded link
        // files, in a directory of their own removed once the executable is
        // written.
        const ScratchDir scratch;
        if (scratch.path.empty()) {
            return false;
        }
        std::vector<std::string> objects;
        if (!clotho::ir::emit_objects(*result.module, scratch.path, objects, *target, config, timings, resolve)) {
            return false;
        }
        return clotho::link::link_executable(
          objects, config.dpi_libs, !result.module->dpi_exports.empty(), std::string(out), scratch.path);
    }
    if (emit == Emit::LlvmUnits) {
        if (to_stdout) {
            std::println(stderr, "clotho: --emit llvm-units writes a directory; pass -o <dir>");
            return false;
        }
        std::vector<clotho::ir::ModuleIr> modules;
        if (!clotho::ir::emit_llvm_modules(*result.module, modules, config, resolve)) {
            return false;
        }
        if (const std::error_code ec = llvm::sys::fs::create_directories(out)) {
            std::println(stderr, "clotho: cannot create '{}': {}", out, ec.message());
            return false;
        }
        for (const clotho::ir::ModuleIr& m : modules) {
            llvm::SmallString<128> path(out);
            llvm::sys::path::append(path, m.name + ".ll");
            std::error_code      ec;
            llvm::raw_fd_ostream os(path, ec);
            if (ec) {
                std::println(stderr, "clotho: cannot open '{}': {}", std::string_view(path), ec.message());
                return false;
            }
            os << m.ir;
        }
        return true;
    }
    if (to_stdout) {
        return clotho::ir::emit_llvm(*result.module, llvm::outs(), config, timings, resolve);
    }
    std::error_code      ec;
    llvm::raw_fd_ostream os(out, ec);
    if (ec) {
        std::println(stderr, "clotho: cannot open '{}': {}", out, ec.message());
        return false;
    }
    return clotho::ir::emit_llvm(*result.module, os, config, timings, resolve);
}

} // namespace

int main(int argc, char** argv) {
    rt_catch_fatal_signals(print_internal_error);

    // Build the option set first: Clotho's, then slang's, on one CommandLine.
    auto                driver = std::make_unique<slang::driver::Driver>();
    Options             options;
    slang::CommandLine& cmd_line = driver->cmdLine;
    Registry            registry(cmd_line);
    register_options(registry, options);
    driver->addStandardArgs();
    cmd_line.setProgramName("clotho <command>");

    const auto print_help = [&](std::optional<Command> command, bool all = false) {
        std::print("{}", render_help(registry, cmd_line, command, all));
    };
    const auto print_version = [] {
        std::println("clotho {}", kVersion);
        std::println("LLVM {}", CLOTHO_LLVM_VERSION);
        std::println("slang {}", slang::VersionInfo::getVersionString());
        std::println("Copyright (C) 2026 Kalyan Sriram");
        std::println("License GPL-3.0-only <https://www.gnu.org/licenses/gpl-3.0.html>.");
        std::println("The runtime linked into simulations is MPL-2.0.");
        std::println("This is free software: you are free to change and redistribute it.");
        std::println("There is NO WARRANTY, to the extent permitted by law.");
    };

    if (argc < 2) {
        return usage_error(std::format("no command; expected {}", command_list(kAny)));
    }
    Command command = Command::Run;
    {
        const std::string_view first = argv[1];
        if (const CommandInfo* info = find_command(first)) {
            command = info->command;
        } else if (first == "-h" || first == "--help" || first == "--help-all") {
            // Help and version stand alone, with no command.
            print_help(std::nullopt, first == "--help-all");
            return 0;
        } else if (first == "--version") {
            print_version();
            return 0;
        } else {
            const std::string suggestion = suggest_command(first);
            if (!suggestion.empty()) {
                return usage_error(std::format("unknown command '{}'; did you mean '{}'?", first, suggestion));
            }
            return usage_error(std::format("unknown command '{}'; expected {}", first, command_list(kAny)));
        }
    }

    // Neither server takes a design on the command line. For `lsp` an editor
    // supplies the file set and this build has no workspace configuration to
    // express it with; for `dap` the design arrives in the launch request's
    // `args`, which are this command line's own `run` arguments passed through
    // to the design process verbatim. Accepting
    // -D / -y / -f here and ignoring them would mislead the user, so they are
    // refused until they mean something.
#if defined(CLOTHO_LSP) || defined(CLOTHO_DAP)
    if (command == Command::Lsp || command == Command::Dap) {
        for (int i = 2; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "-h" || arg == "--help" || arg == "--help-all") {
                print_help(command, arg == "--help-all");
                return 0;
            }
            if (arg == "--version") {
                print_version();
                return 0;
            }
            return usage_error(std::format("'{}' takes no arguments, got '{}'", command_name(command), arg));
        }
#ifdef CLOTHO_DAP
        if (command == Command::Dap) {
            clotho::dap::serve(kVersion, argv[0]);
        }
#endif
#ifdef CLOTHO_LSP
        clotho::lsp::serve(kVersion);
#endif
    }
#endif

    // Peel runtime plusargs and hand everything else to the Driver verbatim. argv
    // entries are already null-terminated, so they can be handed over directly.
    std::vector<const char*>      driver_argv{ "clotho" };
    std::vector<std::string_view> plusargs;
    bool                          verbatim = false;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (!verbatim && arg == "--") {
            verbatim = true;
            continue;
        }
        if (!verbatim && arg.starts_with("+") && !is_slang_plusarg(arg)) {
            if (command != Command::Run) {
                return usage_error(std::format("plusarg '{}' applies to 'run', not '{}'", arg, command_name(command)));
            }
            plusargs.emplace_back(arg.substr(1));
            continue;
        }
        driver_argv.push_back(argv[i]);
    }

    // The Driver reports unknown options, bad values and "did you mean" hints.
    if (!driver->parseCommandLine(static_cast<int>(driver_argv.size()), driver_argv.data())) {
        return 2;
    }
    if (options.help_all == true || options.help == true) {
        print_help(command, options.help_all == true);
        return 0;
    }
    if (options.version == true) {
        print_version();
        return 0;
    }
    if (driver_argv.size() == 1) {
        return usage_error(std::format("'{}' needs at least one source file", command_name(command)));
    }

    int status = 0;
    if (!check_scope(registry, command, status)) {
        return status;
    }

    Emit emit = Emit::Exe;
    if (options.emit.has_value()) {
        const std::string& target = *options.emit;
        if (target == "exe") {
            emit = Emit::Exe;
        } else if (target == "llvm") {
            emit = Emit::Llvm;
        } else if (target == "llvm-units") {
            emit = Emit::LlvmUnits;
        } else if (target == "llvm-raw") {
            emit = Emit::LlvmRaw;
        } else if (target == "ir") {
            emit = Emit::Ir;
        } else {
            return usage_error(
              std::format("unknown --emit target '{}'; expected exe, llvm, llvm-units, ir or llvm-raw", target));
        }
    }
    if (refuses_terminal_artifact(command, emit, options.out.has_value(), stdout_is_terminal())) {
        return usage_error("'build' writes this to stdout by default, and stdout is a terminal; pass -o <file> to "
                           "write a file, or -o - to print it here anyway");
    }
    if (command == Command::Build && emit == Emit::Exe && options.out == "-") {
        return usage_error("an executable cannot be written to stdout; pass -o <file>");
    }
    // Linked into an executable, or loaded by `run`; nothing else carries them.
    if (command == Command::Build && emit != Emit::Exe && !options.dpi_libs.empty()) {
        return usage_error("--dpi-lib applies to an executable (--emit exe), which links the libraries in");
    }
    std::optional<llvm::orc::JITTargetMachineBuilder> target;
    if (command == Command::Build && emit == Emit::Exe) {
        std::string error;
        bool        usage = false;
        target            = build_target(options.cpu, error, usage);
        if (!target.has_value()) {
            if (usage) {
                return usage_error(error);
            }
            std::println(stderr, "clotho: {}", error);
            return 1;
        }
    } else if (options.cpu.has_value()) {
        return usage_error("--cpu applies to an executable (--emit exe)");
    }

    SimulationConfig config;
    config.o3 = options.o3 == true;
    // llvm-raw is the pre-pipeline dump; every other path needs runnable shape.
    config.lower_coro   = emit != Emit::LlvmRaw;
    config.perf_jitdump = options.perf_jitdump == true;
    config.dpi_libs     = options.dpi_libs;
    if (command == Command::Run || (command == Command::Build && emit == Emit::Exe)) {
        clotho::link::warn_c_api_definitions(config.dpi_libs);
    }
    if (options.no_cache != true && (command == Command::Run || (command == Command::Build && emit == Emit::Exe))) {
        config.object_cache = open_object_cache();
    }
    // slang's -j/--threads sizes its parser; the same count sizes the LLVM
    // compile pool, so the tool has one thread knob rather than two.
    config.compile_jobs = driver->options.numThreads.value_or(0);
    if (options.stop_time.has_value()) {
        uint64_t femtoseconds = 0;
        char     error[512];
        if (rt_parse_stop_time(
              options.stop_time->data(), options.stop_time->size(), &femtoseconds, error, sizeof(error)) == 0) {
            return usage_error(error);
        }
        config.stop_time_fs = femtoseconds;
    }
    for (const std::string& name : options.stats) {
        if (name == "dedup") {
            config.stats |= static_cast<uint32_t>(Stat::Dedup);
        } else if (name == "dedup-sets") {
            config.stats |= static_cast<uint32_t>(Stat::DedupSets);
        } else if (name == "comb-fuse") {
            config.stats |= static_cast<uint32_t>(Stat::CombFuse);
        } else if (name == "finish") {
            config.stats |= static_cast<uint32_t>(Stat::Finish);
        } else if (name == "parallel") {
            config.stats |= static_cast<uint32_t>(Stat::Parallel);
        } else if (name == "units") {
            config.stats |= static_cast<uint32_t>(Stat::Units);
        } else if (name == "unit-code") {
            config.stats |= static_cast<uint32_t>(Stat::UnitCode);
        } else if (name == "never-x") {
            config.stats |= static_cast<uint32_t>(Stat::NeverX);
        } else if (name == "tier-up") {
            config.stats |= static_cast<uint32_t>(Stat::TierUp);
        } else if (name == "eager") {
            config.stats |= static_cast<uint32_t>(Stat::Eager);
        } else if (name == "process-plan") {
            config.stats |= static_cast<uint32_t>(Stat::ProcessPlan);
        } else {
            return usage_error(std::format("unknown --stat '{}'; expected dedup, dedup-sets, comb-fuse, "
                                           "finish, parallel, units, unit-code, never-x, tier-up, eager or "
                                           "process-plan",
                                           name));
        }
    }
    // TODO(xsan): `xprov` is parsed and carried in SimulationConfig, but no
    // backend pass reads that bit yet, so it instruments nothing. That is
    // acceptable only where the operator cannot mistake a silent check for a
    // clean design -- so a Debug build offers it (CLOTHO_XSAN) and the shipped
    // ones reject the name outright. Both the gate and this TODO disappear when
    // the instrumentation lands. `bounds` is live (SimConfig.h names what it does
    // and does not cover yet).
    for (const std::string& name : options.sanitizers) {
        if (name == "bounds") {
            config.sanitizers |= static_cast<uint32_t>(Sanitizer::Bounds);
        } else if (name == "divzero") {
            config.sanitizers |= static_cast<uint32_t>(Sanitizer::DivZero);
#ifdef CLOTHO_XSAN
        } else if (name == "xprov") {
            config.sanitizers |= static_cast<uint32_t>(Sanitizer::XProv);
#endif
        } else {
            return usage_error(std::format("unknown --sanitize check '{}'; expected {}", name, kSanitizeList));
        }
    }
    // Where the functional-coverage report goes (LRM 19). Compiled in rather
    // than looked up at startup, for the reason check_scope records: the emitted
    // coverage model carries its own destination.
    config.coverage_report = options.coverage.value_or(config.coverage_report);
    config.feedback_report = options.feedback.value_or(config.feedback_report);
    config.feedback_save   = options.feedback_save.value_or(config.feedback_save);
    config.feedback_use    = options.feedback_use.value_or(config.feedback_use);
    config.stability_report = options.stability.value_or(config.stability_report);
    config.stability_period = options.stability_period;
    if (options.tier_up.has_value()) {
        if (*options.tier_up == "stress") {
            config.tier_up_after  = 0;
            config.tier_up_stress = true;
        } else {
            uint64_t   steps   = 0;
            const auto end     = options.tier_up->data() + options.tier_up->size();
            const auto [p, ec] = std::from_chars(options.tier_up->data(), end, steps);
            if (ec != std::errc{} || p != end || options.tier_up->empty()) {
                return usage_error(
                  std::format("invalid --tier-up '{}': expected a number of time steps or 'stress'", *options.tier_up));
            }
            config.tier_up_after = steps;
        }
    }
    // Class objects are always collected (LRM 8.4 makes reclamation unobservable,
    // and docs/design/garbage-collection.md records the measurements that made
    // an uncollected mode not worth keeping). What is left on the CLI only tunes
    // the collector, and every one of these is compiled into the artifact, so a
    // `build` and the `run` of what it built must be given the same values.
    config.gc_stress = options.gc_stress == true;
    config.gc_stats  = options.gc_stats == true;
    // A zero nursery would make a collection due at every safepoint, which is
    // --gc-stress spelled obscurely; and 0 means "no limit" for --gc-heap-max, so
    // two adjacent byte options would read the same value opposite ways.
    if (options.gc_nursery_bytes.has_value() && *options.gc_nursery_bytes == 0) {
        return usage_error("--gc-nursery=0 would collect at every opportunity; write --gc-stress");
    }
    config.gc_nursery_bytes  = options.gc_nursery_bytes.value_or(config.gc_nursery_bytes);
    config.gc_heap_bytes_max = options.gc_heap_bytes_max.value_or(config.gc_heap_bytes_max);
    config.gc_full_every     = options.gc_full_every.value_or(config.gc_full_every);
    if (options.allow_system.has_value()) {
        // $system runs a shell command: arbitrary code execution, so the tier is an
        // explicit operator grant, never a default (LRM 20.17.1).
        const std::string& tier = *options.allow_system;
        if (tier == "const") {
            config.allow_system = SystemAccess::Const;
        } else if (tier == "full") {
            config.allow_system = SystemAccess::Full;
        } else {
            return usage_error(
              std::format("unknown --allow-system tier '{}'; write --allow-system=const or --allow-system=full", tier));
        }
        std::println(stderr,
                     "clotho: warning: this design may run shell commands ($system enabled with "
                     "--allow-system={})",
                     tier);
    }
    // A design element with no time scale, in a design where another element has
    // one, is an error: its `#5` would otherwise be five of whatever the design's
    // finest unit happened to be, so the delay a file means depends on which other
    // files are compiled with it (LRM 3.14.2.2). Loosening that has to supply the
    // missing unit rather than just mute the complaint, so this flag gives the
    // un-annotated elements a real default -- --timescale's value if the operator
    // named one, else 1ns/1ns, which is what slang assumes.
    // With every element carrying a time scale, the mixed-design check has nothing
    // left to report.
    if (options.loose_timescale == true) {
        if (!driver->options.timeScale.has_value()) {
            driver->options.timeScale = "1ns/1ns";
        }
        std::println(stderr,
                     "clotho: warning: parts of this design with no time scale of their own are "
                     "being read as {} (--loose-timescale)",
                     *driver->options.timeScale);
    }
    // The other two loosenings above announce themselves at startup, because
    // nothing else would ever say the design was read permissively. This one
    // needs no banner: it changes only what happens when a ref does go stale,
    // and that case reports itself, with a location, every time it happens
    // (rt_ref_stale). A run that never has one is unaffected, so a banner would
    // only be noise. The mode is armed on the runtime at simulation start
    // (run_jit in src/ir/Jit.cpp).
    config.loose_stale_ref = options.loose_stale_ref == true;

    const bool             want_time = options.time == true;
    clotho::Timings        timings;
    clotho::Timings* const tp = want_time ? &timings : nullptr;

    // `--path-prefix-map`: directories absolute and without a trailing separator,
    // so a prefix match is a match on whole path components.
    clotho::PathPrefixMap path_prefix_map;
    for (const std::string& entry : options.path_prefix_maps) {
        const size_t eq = entry.find('=');
        if (eq == std::string::npos || eq == 0) {
            return usage_error(std::format("invalid --path-prefix-map '{}': write <dir>=<new>", entry));
        }
        // Resolved the way slang resolves a source's full path, symbolic links
        // included (macOS's temporary directory is one).
        std::error_code ec;
        std::string     dir =
          std::filesystem::weakly_canonical(std::filesystem::absolute(entry.substr(0, eq)), ec).string();
        if (ec) {
            dir = std::filesystem::absolute(entry.substr(0, eq)).lexically_normal().string();
        }
        while (dir.size() > 1 && (dir.back() == '/' || dir.back() == '\\')) {
            dir.pop_back();
        }
        path_prefix_map.emplace_back(std::move(dir), entry.substr(eq + 1));
    }

    // Only what is simulated drops the logic nothing reads and merges ports: `lint`
    // and `synth` report on and translate the design as written.
    const bool as_written = options.as_written == true || (command != Command::Build && command != Command::Run);
    config.as_written     = as_written;
    // `--diag-json -` puts the diagnostics on stdout as JSON, and then they are not also text.
    const bool json_to_stdout = driver->options.diagJson.has_value() && *driver->options.diagJson == "-";
    clotho::LateCheck late_check;
#ifdef CLOTHO_SYNTH
    // What `synth` writes. It is made while the design's diagnostics are still open,
    // so that what it leaves out is reported with them.
    std::string synth_text;
    std::string synth_sidecar;
    if (command == Command::Synth) {
        clotho::legalize::SynthConfig cfg;
        if (options.target.has_value()) {
            if (*options.target == "2005") {
                cfg.target = clotho::legalize::Target::V2005;
            } else if (*options.target != "sv") {
                return usage_error(std::format("unknown --target '{}'; expected 2005 or sv", *options.target));
            }
        }
        if (options.hierarchy.has_value()) {
            if (*options.hierarchy == "flat") {
                cfg.hierarchy = clotho::legalize::Hierarchy::Flat;
            } else if (*options.hierarchy != "instances") {
                return usage_error(
                  std::format("unknown --hierarchy '{}'; expected flat or instances", *options.hierarchy));
            }
        }

        late_check = [&, cfg](const clotho::ir::Module& module) {
            // Without legalization this is a straight translation of what the design
            // says. With it, each written signal is rebuilt from its guarded list and
            // the branches the source left implicit are written out.
            clotho::legalize::Result        res;
            const clotho::legalize::Result* resp = nullptr;
            if (options.no_legalize != true) {
                res  = clotho::legalize::run(module,
                                             nullptr,
                                             { .honour_full_case     = options.full_case == true,
                                               .honour_parallel_case = options.parallel_case == true,
                                               .keep_guards          = true });
                resp = &res;
            }
            std::vector<clotho::legalize::Omission> omissions;
            synth_text = clotho::legalize::materialize(module, resp, cfg, &omissions);
            if (options.sidecar.has_value()) {
                synth_sidecar = clotho::legalize::sidecar(module, resp, cfg);
            }
            std::vector<clotho::Diagnostic> left_out;
            left_out.reserve(omissions.size());
            for (const clotho::legalize::Omission& o : omissions) {
                left_out.push_back({ .severity = clotho::Severity::Error,
                                     .reason   = clotho::ErrorReason::Unsupported,
                                     .code     = clotho::E(18).str(),
                                     .message  = describe(o),
                                     .span     = o.span });
            }
            return left_out;
        };
    }
#endif
    const clotho::LowerResult result = clotho::lower_driver(std::move(driver),
                                                            tp,
                                                            config.allow_system,
                                                            std::move(path_prefix_map),
                                                            options.allow_port_coercion == true,
                                                            config.stats,
                                                            as_written,
                                                            std::move(late_check));
    if (!result.diagnostics.empty() && !json_to_stdout) {
        std::print(stderr, "{}", result.diagnostic_text());
    }
    // `lint`: the diagnostics ARE the artifact, so stop here.
    //
    // Note what this does NOT claim to be. `build` already elaborates, lowers,
    // analyses and reports exactly the same diagnostics before it writes
    // anything, so lint is not a different pipeline -- it is that
    // pipeline with no artifact and its own exit-status rule. Its real reason to
    // exist separately is to be the home of the third severity policy,
    // which does not exist yet: today lint
    // and build report identically and only their outputs differ.
    //
    // Deliberately ahead of the `ok` gate below. A design with a member that
    // failed to lower is exactly what this is for, since an editor buffer is
    // broken most of the time and every other finding in the file is still
    // wanted. Exit status keys on whether anything reached Error, so warnings
    // alone leave it clean.
    if (command == Command::Lint) {
        if (want_time) {
            report_timings(timings, command);
        }
        return clotho::has_error(result.diagnostics) ? 1 : 0;
    }

    // An executable without -o is named after the design's first top-level
    // module, in the current directory; anything else without -o is stdout.
    std::string out = options.out.value_or("-");
    if (command == Command::Build && emit == Emit::Exe && !options.out.has_value() && result.module != nullptr) {
        out = result.module->top_name.empty() ? "simulation" : result.module->top_name;
#if defined(_WIN32)
        out += ".exe";
#endif
    }
    const llvm::orc::JITTargetMachineBuilder* target_ptr = target.has_value() ? &*target : nullptr;

    // An IR dump is analysis, not execution, so it tolerates a poisoned module:
    // when a lowering guard fires, seeing what DID lower is the whole point. The
    // diagnostics are already on stderr and the exit status still reports the
    // failure, so a partial dump cannot be mistaken for a whole design.
    if (command == Command::Build && emit == Emit::Ir && result.module != nullptr) {
        const bool ok = write_artifact(result, emit, out, target_ptr, config, tp);
        if (want_time) {
            report_timings(timings, command);
        }
        return ok && result.ok ? 0 : 1;
    }
    if (!result.ok) {
        return 1;
    }

#ifdef CLOTHO_SYNTH
    if (command == Command::Synth) {
        if (!write_text(out, synth_text)) {
            return 1;
        }
        if (options.sidecar.has_value() && !write_text(*options.sidecar, synth_sidecar)) {
            return 1;
        }
        if (want_time) {
            report_timings(timings, command);
        }
        return clotho::has_error(result.diagnostics) ? 1 : 0;
    }
#endif

    if (command == Command::Run) {
        const auto resolve = clotho::loc_resolver(result);
        const int  rc      = clotho::ir::run_jit(*result.module, tp, config, plusargs, resolve);
        status = clotho::ir::process_status(rc);
    } else {
        status = write_artifact(result, emit, out, target_ptr, config, tp) ? 0 : 1;
    }
    if (want_time) {
        report_timings(timings, command);
    }
    return status;
}
