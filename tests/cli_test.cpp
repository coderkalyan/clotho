// The `clotho` command line, driven as a process: usage errors, which commands
// accept which options, and the slang options the tool exposes (`-G`, `--libmap`).
//
// Exit status and stderr are the contract here, and only a real process shows
// them. A scope violation is reported before any source is read, so those cases
// pass a design that is never opened.

#include <doctest/doctest.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "Subprocess.h"
#include "ir/SimConfig.h"

#if !defined(_WIN32)

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace cli_test {

namespace fs = std::filesystem;

struct Result {
    int         code = -1;
    std::string out;
    std::string err;
};

// A temp directory that holds the design files and the captured streams of one
// test, and is removed with it.
class Scratch {
public:
    Scratch()
      : dir_(fs::temp_directory_path() / clotho::test::detail::unique_stem()) {
        fs::create_directories(dir_);
    }
    ~Scratch() {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }
    Scratch(const Scratch&)            = delete;
    Scratch& operator=(const Scratch&) = delete;

    const fs::path& dir() const {
        return dir_;
    }

    fs::path path(std::string_view name) const {
        return dir_ / name;
    }

    fs::path write(std::string_view name, std::string_view text) const {
        const fs::path p = path(name);
        fs::create_directories(p.parent_path());
        std::ofstream f(p, std::ios::binary);
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        return p;
    }

    // Runs `clotho <args>` with `args` already shell-quoted.
    Result run(std::string_view args) const {
        const fs::path    out = path("stdout.txt");
        const fs::path    err = path("stderr.txt");
        const std::string cmd =
          std::format("\"{}\" {} > \"{}\" 2> \"{}\"", CLOTHO_EXE, args, out.string(), err.string());
        const int status = std::system(cmd.c_str());
        Result    r;
        r.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        r.out  = clotho::test::detail::read_file(out);
        r.err  = clotho::test::detail::read_file(err);
        return r;
    }

    // Like run, from inside the scratch directory, for output written beside it.
    Result run_in(std::string_view args) const {
        const fs::path    out = path("stdout.txt");
        const fs::path    err = path("stderr.txt");
        const std::string cmd = std::format(
          "cd \"{}\" && \"{}\" {} > \"{}\" 2> \"{}\"", dir_.string(), CLOTHO_EXE, args, out.string(), err.string());
        const int status = std::system(cmd.c_str());
        Result    r;
        r.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        r.out  = clotho::test::detail::read_file(out);
        r.err  = clotho::test::detail::read_file(err);
        return r;
    }

    // Like run, but stdout is a pseudo-terminal, so the process sees what it
    // sees when a person runs it in a shell, and `out` is what it wrote there
    // (with the terminal's CR LF line endings). stderr is still a file.
    Result run_on_terminal(std::string_view args) const {
        const int master = posix_openpt(O_RDWR | O_NOCTTY);
        REQUIRE(master >= 0);
        REQUIRE(grantpt(master) == 0);
        REQUIRE(unlockpt(master) == 0);
        const char* slave_name = ptsname(master);
        REQUIRE(slave_name != nullptr);
        const int slave = open(slave_name, O_RDWR | O_NOCTTY);
        REQUIRE(slave >= 0);

        const fs::path             err    = path("stderr-terminal.txt");
        const std::string          cmd    = std::format("\"{}\" {} 2> \"{}\"", CLOTHO_EXE, args, err.string());
        const char*                argv[] = { "sh", "-c", cmd.c_str(), nullptr };
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, slave, STDOUT_FILENO);
        posix_spawn_file_actions_addclose(&actions, slave);
        posix_spawn_file_actions_addclose(&actions, master);
        pid_t pid = 0;
        REQUIRE(posix_spawn(&pid, "/bin/sh", &actions, nullptr, const_cast<char* const*>(argv), environ) == 0);
        posix_spawn_file_actions_destroy(&actions);
        // With this process's copy closed, the master reads end-of-file (EIO on
        // Linux) when the child exits, after everything it wrote.
        close(slave);

        Result r;
        char   buffer[4096];
        for (;;) {
            const ssize_t n = read(master, buffer, sizeof buffer);
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n <= 0) {
                break;
            }
            r.out.append(buffer, static_cast<size_t>(n));
        }
        close(master);
        int status = 0;
        REQUIRE(waitpid(pid, &status, 0) == pid);
        r.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        r.err  = clotho::test::detail::read_file(err);
        return r;
    }

private:
    fs::path dir_;
};

constexpr std::string_view kParamDesign = R"(
module top #(parameter int W = 4, parameter string S = "dflt");
    initial $display("W=%0d S=%s", W, S);
endmodule
)";

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

// The first line of `--version` without its "clotho " prefix: the release and
// the commit, which is also what the servers report.
std::string version_string(const Scratch& s) {
    const Result r = s.run("--version");
    REQUIRE(r.code == 0);
    REQUIRE(r.out.starts_with("clotho "));
    return r.out.substr(7, r.out.find('\n') - 7);
}

// The first spelling of every option a help text lists. A row starts two columns
// in with its spellings; a description's continuation line is indented further.
std::vector<std::string> listed_options(const std::string& help) {
    std::vector<std::string> names;
    std::istringstream       in(help);
    for (std::string line; std::getline(in, line);) {
        if (line.size() > 2 && line.starts_with("  ") && (line[2] == '-' || line[2] == '+')) {
            names.push_back(line.substr(2, line.find_first_of(" ,", 2) - 2));
        }
    }
    return names;
}

bool lists(const std::string& help, std::string_view name) {
    const std::vector<std::string> names = listed_options(help);
    return std::ranges::find(names, name) != names.end();
}

// Terminal columns of the widest line: one per UTF-8 code point.
size_t widest_line(const std::string& text) {
    size_t widest = 0;
    size_t width  = 0;
    for (const char c : text) {
        if (c == '\n') {
            widest = std::max(widest, width);
            width  = 0;
        } else if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++width;
        }
    }
    return std::max(widest, width);
}

// The slang options a command's help lists beside Clotho's own.
const std::vector<std::string> kCommonSource = {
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

// slang options a design can do without: only `--help-all` lists them.
const std::vector<std::string> kUncommonSource = {
    "--depfile-trim", "--max-case-analysis-steps", "--isystem", "-v"
};

// The commands this build has. A command a build leaves out (`synth`, `lsp` and
// `dap` are opt-in) is an unknown command, which exits 2 whatever follows it.
std::vector<std::string_view> built_commands(const Scratch& s) {
    std::vector<std::string_view> commands;
    for (const std::string_view command : { "build", "run", "lint", "synth", "lsp", "dap" }) {
        if (s.run(std::format("{} --help", command)).code == 0) {
            commands.push_back(command);
        }
    }
    return commands;
}

bool has_command(const Scratch& s, std::string_view command) {
    return s.run(std::format("{} --help", command)).code == 0;
}

} // namespace cli_test

using namespace cli_test;

TEST_CASE("cli: --help lists the commands and the options most designs need") {
    const Scratch s;
    const Result  r = s.run("--help");
    CHECK(r.code == 0);
    CHECK(contains(r.out, "Usage: clotho <command> [options] <files>..."));
    for (const std::string_view command : built_commands(s)) {
        CAPTURE(command);
        CHECK(contains(r.out, std::format("\n  {} ", command)));
    }
    for (const std::string& name : kCommonSource) {
        CAPTURE(name);
        CHECK(lists(r.out, name));
    }
    for (const std::string_view name :
         { "--time", "--allow-system", "--loose-timescale", "-h", "--help-all", "--version" }) {
        CAPTURE(name);
        CHECK(lists(r.out, name));
    }
    // Command-specific options are one `clotho <command> --help` away, and the
    // rest of slang's `--help-all`.
    for (const std::string_view name : { "--emit", "-o", "-O", "--dpi-lib", "--gc-nursery", "--stat" }) {
        CAPTURE(name);
        CHECK_FALSE(lists(r.out, name));
    }
    for (const std::string& name : kUncommonSource) {
        CAPTURE(name);
        CHECK_FALSE(lists(r.out, name));
    }
    CHECK(contains(r.out, "clotho --help-all"));
}

// Sets an environment variable, or removes it, until this goes out of scope.
struct Variable {
    std::string                name;
    std::optional<std::string> old;
    Variable(const char* variable, const char* value)
      : name(variable) {
        if (const char* const v = std::getenv(variable); v != nullptr) {
            old = v;
        }
        value != nullptr ? setenv(variable, value, 1) : unsetenv(variable);
    }
    ~Variable() {
        old ? setenv(name.c_str(), old->c_str(), 1) : unsetenv(name.c_str());
    }
};

TEST_CASE("cli: CLOTHO_CACHE_DIR says where compiled code is kept") {
    const Scratch     s;
    // What a second process must find has to hold nothing of the first one, such as an address.
    const std::string design = s.write("d.sv", R"(
package p;
  class c;
    int n = 4;
    function int twice(); return 2 * n; endfunction
  endclass
  function automatic int one(); return 1; endfunction
endpackage
module d;
  logic clk = 0; logic [1:0] v = 1;
  covergroup g @(posedge clk); coverpoint v; endgroup
  g cov = new;
  p::c o = new;
  assert property (@(posedge clk) v != 0) else $error("v");
  initial begin #1 clk = 1; #1 if (o.twice() == 8 && p::one() == 1) $display("hi"); end
endmodule
)")
                                 .string();
    // "N of N modules found", for one or more.
    const auto all_found = [](const std::string& err) {
        std::smatch m;
        return std::regex_search(err, m, std::regex("cache: ([1-9][0-9]*) of ([0-9]+) modules")) && m[1] == m[2];
    };
    const auto run = [&](std::string_view options) {
        const Result r = s.run_in(std::format("run --stat parallel {} \"{}\"", options, design));
        CHECK(r.code == 0);
        CHECK(r.out == "hi\n");
        return r.err;
    };
    const auto build = [&](std::string_view options) {
        const Result r =
          s.run(std::format("build --stat parallel {} -o \"{}\" \"{}\"", options, s.path("exe").string(), design));
        CHECK(r.code == 0);
        CHECK(std::system(s.path("exe").c_str()) == 0);
        return r.err;
    };
    const auto nothing = "cache: 0 of ";

    SUBCASE("a directory, for run and build") {
        const Variable v("CLOTHO_CACHE_DIR", s.path("a").c_str());
        CHECK(contains(run(""), nothing));
        CHECK(all_found(run("")));
        // An executable is compiled for another processor and linker.
        CHECK(contains(build(""), nothing));
        CHECK(all_found(build("")));
        CHECK(contains(build("--cpu native"), nothing));
        CHECK(fs::is_directory(s.path("a")));
    }
    SUBCASE("--no-cache neither uses it nor adds to it") {
        const Variable v("CLOTHO_CACHE_DIR", s.path("a").c_str());
        CHECK_FALSE(contains(run("--no-cache"), "cache: "));
        CHECK_FALSE(contains(build("--no-cache"), "cache: "));
        CHECK_FALSE(fs::exists(s.path("a")));
    }
#if !defined(__APPLE__)
    SUBCASE("the user's cache directory if it is empty or not set") {
        const Variable x("XDG_CACHE_HOME", s.path("user").c_str());
        const Variable v("CLOTHO_CACHE_DIR", nullptr);
        CHECK(contains(run(""), nothing));
        CHECK(fs::is_directory(s.path("user") / "clotho"));
        const Variable e("CLOTHO_CACHE_DIR", "");
        CHECK(all_found(run("")));
    }
    SUBCASE("one in the home directory if XDG_CACHE_HOME is empty or relative") {
        const Variable v("CLOTHO_CACHE_DIR", nullptr);
        const Variable h("HOME", s.path("home").c_str());
        const Variable x("XDG_CACHE_HOME", "");
        CHECK(contains(run(""), nothing));
        const Variable y("XDG_CACHE_HOME", "relative");
        CHECK(all_found(run("")));
        CHECK(fs::is_directory(s.path("home") / ".cache" / "clotho"));
        CHECK_FALSE(fs::exists(s.path("clotho")));
        CHECK_FALSE(fs::exists(s.path("relative")));
    }
#endif
    SUBCASE("one that cannot be used is reported, and the design runs") {
        const std::string file = s.write("file", "x").string();
        const Variable    v("CLOTHO_CACHE_DIR", file.c_str());
        CHECK(contains(run(""), "warning: compiled code is not kept: '" + file + "'"));
        CHECK(contains(build(""), "warning: compiled code is not kept: '" + file + "'"));
    }
}

// The constraint code of a unit must not depend on what else the design holds: not on how many
// lists the units lowered before it share, nor on the macros they use.
TEST_CASE("cli: an edit of one module leaves the compiled constraints of another to be found") {
    const Scratch  s;
    const Variable v("CLOTHO_CACHE_DIR", s.path("cache").c_str());
    const auto     a = [&](std::string_view more) {
        return s.write("a.sv",
                       std::format(R"(
`define ODD(v) v % 2 == 1
module a;
  class A;
    bit [7:0] s[4] = '{{1, 2, 3, 4}};
    rand bit [7:0] x[3];
    constraint c {{ foreach (x[i]) x[i] < s.sum(); {} }}
  endclass
  A o = new;
  initial if (o.randomize()) $display("a");
endmodule
)",
                                   more));
    };
    const fs::path b   = s.write("b.sv", R"(
`define IN(v, set) v inside {set}
module b;
  class B;
    bit [7:0] s[4] = '{1, 2, 3, 4};
    rand bit [7:0] x[3];
    constraint c { foreach (x[i]) `IN(x[i], s); }
  endclass
  B o = new;
  initial if (o.randomize()) $display("b");
endmodule
)");
    const auto     run = [&](const fs::path& edited) {
        const Result r = s.run(std::format("run --stat parallel \"{}\" \"{}\"", edited.string(), b.string()));
        CHECK(r.code == 0);
        CHECK(r.out == "a\nb\n");
        return r.err;
    };
    CHECK(contains(run(a("")), "cache: 0 of 3 modules"));
    // Another shared list and a use of a macro in `a`: its unit is compiled again, and no other.
    CHECK(contains(run(a("foreach (x[i]) `ODD(x[i]); foreach (x[i]) x[i] != s.xor();")), "cache: 2 of 3 modules"));
}

TEST_CASE("cli: <command> --help lists only the options that command takes") {
    const Scratch s;
    struct Case {
        std::string_view              command;
        std::string_view              usage;
        std::vector<std::string_view> takes;
        std::vector<std::string_view> refuses;
    };
    const Case cases[] = {
        { "build",
          "Usage: clotho build [options] <files>...\n",
          { "--emit",
            "--cpu",
            "-o",
            "-O",
            "--no-cache",
            "--sanitize",
            "--coverage",
            "--gc-stats",
            "--dpi-lib",
            "--time",
            "--allow-system",
            "--loose-timescale",
            "-h",
            "--help-all",
            "--version" },
          { "--stop-time",
            "--loose-stale-ref",
            "--perf-jitdump",
            "--stat",
            "--gc-stress",
            "--gc-nursery",
            "--gc-heap-max",
            "--gc-full-every" } },
        { "run",
          "Usage: clotho run [options] <files>... [+plusarg...]\n",
          { "-O",
            "--no-cache",
            "--sanitize",
            "--coverage",
            "--gc-stats",
            "--time",
            "--allow-system",
            "--loose-timescale",
            "--stop-time",
            "--dpi-lib",
            "-h",
            "--help-all",
            "--version" },
          { "--emit",
            "-o",
            "--stat",
            "--gc-stress",
            "--gc-nursery",
            "--gc-heap-max",
            "--gc-full-every",
            "--loose-stale-ref",
            "--perf-jitdump" } },
        { "lint",
          "Usage: clotho lint [options] <files>...\n",
          { "--time", "--allow-system", "--loose-timescale", "-h", "--help-all", "--version" },
          { "--emit",
            "-o",
            "-O",
            "--stat",
            "--sanitize",
            "--coverage",
            "--gc-stress",
            "--gc-stats",
            "--gc-nursery",
            "--gc-heap-max",
            "--gc-full-every",
            "--stop-time",
            "--dpi-lib",
            "--loose-stale-ref",
            "--perf-jitdump" } },
    };
    for (const Case& c : cases) {
        CAPTURE(c.command);
        if (!has_command(s, c.command)) {
            continue;
        }
        const Result r = s.run(std::format("{} --help", c.command));
        CHECK(r.code == 0);
        CHECK(contains(r.out, c.usage));
        for (const std::string_view name : c.takes) {
            CAPTURE(name);
            CHECK(lists(r.out, name));
        }
        for (const std::string_view name : c.refuses) {
            CAPTURE(name);
            CHECK_FALSE(lists(r.out, name));
        }
        for (const std::string& name : kCommonSource) {
            CAPTURE(name);
            CHECK(lists(r.out, name));
        }
        for (const std::string& name : kUncommonSource) {
            CAPTURE(name);
            CHECK_FALSE(lists(r.out, name));
        }
        CHECK(contains(r.out, "clotho --help-all"));
    }
    // Only `run` takes plusargs, so only its usage line and help say so.
    CHECK(contains(s.run("run --help").out, "LRM 21.6"));
    CHECK_FALSE(contains(s.run("lint --help").out, "plusarg"));
}

TEST_CASE("cli: the servers' help lists no source options") {
    const Scratch s;
    for (const std::string_view command : built_commands(s)) {
        if (command != "lsp" && command != "dap") {
            continue;
        }
        CAPTURE(command);
        const Result r = s.run(std::format("{} --help", command));
        CHECK(r.code == 0);
        CHECK(contains(r.out, std::format("Usage: clotho {}\n", command)));
        CHECK(listed_options(r.out) == std::vector<std::string>{ "-h", "--help-all", "--version" });
    }
}

TEST_CASE("cli: --help-all lists every option, tagged with the commands that take it") {
    const Scratch s;
    const Result  all = s.run("--help-all");
    CHECK(all.code == 0);
    for (const std::string& name : kCommonSource) {
        CAPTURE(name);
        CHECK(lists(all.out, name));
    }
    for (const std::string& name : kUncommonSource) {
        CAPTURE(name);
        CHECK(lists(all.out, name));
    }
    // The Verilog-style spellings are listed with the option they alias.
    CHECK(contains(all.out, "-I, --include-directory, +incdir <dir-pattern>[,...]"));
    CHECK(contains(all.out, "[build] What to write"));
    CHECK(contains(all.out, "[build|run] Compile the design more thoroughly"));
    CHECK(contains(all.out, "[build|run] Library holding the C functions"));
    // Options for working on clotho are listed only here, under their own heading,
    // after Clotho's other options and before slang's.
    const size_t dev_at = all.out.find("Developer options (for working on clotho):\n");
    REQUIRE(dev_at != std::string::npos);
    const size_t source_at = all.out.find("Source options:\n", dev_at);
    REQUIRE(source_at != std::string::npos);
    const std::vector<std::string> developer = listed_options(all.out.substr(dev_at, source_at - dev_at));
    CHECK(developer == std::vector<std::string>{ "--stat",
                                                 "--gc-stress",
                                                 "--gc-nursery",
                                                 "--gc-heap-max",
                                                 "--gc-full-every",
                                                 "--loose-stale-ref",
                                                 "--as-written",
                                                 "--perf-jitdump",
                                                 "--feedback",
                                                 "--feedback-save",
                                                 "--feedback-use",
                                                 "--tier-up",
                                                 "--stability",
                                                 "--stability-period" });
    // Whatever a command's own help lists, `--help-all` lists too, and
    // `--help-all` after a command is the same list.
    const std::vector<std::string> everything = listed_options(all.out);
    for (const std::string_view command : built_commands(s)) {
        CAPTURE(command);
        for (const std::string& name : listed_options(s.run(std::format("{} --help", command)).out)) {
            CAPTURE(name);
            CHECK(std::ranges::find(everything, name) != everything.end());
        }
        CHECK(s.run(std::format("{} --help-all", command)).out == all.out);
    }
}

TEST_CASE("cli: help is laid out in 100 columns") {
    const Scratch            s;
    std::vector<std::string> invocations = { "--help", "--help-all" };
    for (const std::string_view command : built_commands(s)) {
        invocations.push_back(std::format("{} --help", command));
    }
    for (const std::string& args : invocations) {
        CAPTURE(args);
        const Result r = s.run(args);
        CHECK(r.code == 0);
        CHECK(widest_line(r.out) <= 100);
    }
}

TEST_CASE("cli: --version names the release and the commit it was built from") {
    const Scratch s;
    const Result  r = s.run("--version");
    CHECK(r.code == 0);
    const std::string first = r.out.substr(0, r.out.find('\n'));
    // `clotho <major>.<minor>.<patch>[-<pre-release>] (<git hash>)`; a tree
    // without git reports the hash as "unknown".
    const std::regex format(R"(clotho \d+\.\d+\.\d+(-[0-9A-Za-z.]+)? \(([0-9a-f]+|unknown)\))");
    CHECK_MESSAGE(std::regex_match(first, format), first);
    CHECK(contains(r.out, "\nLLVM "));
    CHECK(contains(r.out, "\nslang "));
}

TEST_CASE("cli: lsp reports the version --version prints") {
    const Scratch s;
    // `lsp` exists only in a build with CLOTHO_LSP.
    if (s.run("lsp --help").code != 0) {
        MESSAGE("this build has no lsp command");
        return;
    }
    const std::string version = version_string(s);
    std::string       input;
    for (const std::string_view body : { R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})",
                                         R"({"jsonrpc":"2.0","id":2,"method":"shutdown"})",
                                         R"({"jsonrpc":"2.0","method":"exit"})" }) {
        input += std::format("Content-Length: {}\r\n\r\n{}", body.size(), body);
    }
    const fs::path in = s.write("session.lsp", input);
    const Result   r  = s.run(std::format("lsp < \"{}\"", in.string()));
    CHECK(r.code == 0);
    CHECK_MESSAGE(contains(r.out, std::format("\"version\":\"{}\"", version)), r.out);
}

TEST_CASE("cli: lint refuses every option that steers code generation") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    struct Case {
        std::string_view flag;
        std::string_view name;
    };
    const Case cases[] = {
        { "-O", "-O" },
        { "--stat=dedup", "--stat" },
        { "--sanitize=bounds", "--sanitize" },
        { "--gc-stats", "--gc-stats" },
        { "--gc-full-every=3", "--gc-full-every" },
        { "--coverage=cov.txt", "--coverage" },
    };
    for (const Case& c : cases) {
        CAPTURE(c.flag);
        const Result r = s.run(std::format("lint {} \"{}\"", c.flag, design.string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, std::format("{} applies to 'build' or 'run', not 'lint'", c.name)));
    }
}

TEST_CASE("cli: synth refuses every option that steers code generation") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    // `synth` exists only in a Debug build (CLOTHO_SYNTH); a build without it
    // rejects the command word, which is its own, earlier, usage error.
    const Result probe = s.run(std::format("synth \"{}\"", design.string()));
    if (contains(probe.err, "unknown command 'synth'")) {
        MESSAGE("this build has no synth command");
        return;
    }
    for (const std::string_view flag : { "-O", "--stat=dedup", "--sanitize=bounds" }) {
        CAPTURE(flag);
        const Result r = s.run(std::format("synth {} \"{}\"", flag, design.string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, "applies to 'build' or 'run', not 'synth'"));
    }
}

TEST_CASE("cli: build refuses the options that only mean something while simulating") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    for (const std::string_view flag : { "--perf-jitdump", "--loose-stale-ref", "--stop-time=1ns" }) {
        CAPTURE(flag);
        const Result r = s.run(std::format("build {} \"{}\"", flag, design.string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, "applies to 'run', not 'build'"));
    }
}

TEST_CASE("cli: build refuses the options its output cannot carry") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    SUBCASE("an executable has no stdout form") {
        const Result r = s.run(std::format("build -o - \"{}\"", design.string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, "an executable cannot be written to stdout"));
    }
    SUBCASE("only an executable links DPI libraries in") {
        const Result r = s.run(std::format("build --emit llvm --dpi-lib x.o -o - \"{}\"", design.string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, "--dpi-lib applies to an executable"));
    }
    SUBCASE("only machine code has a processor") {
        const Result r = s.run(std::format("build --emit llvm --cpu native -o - \"{}\"", design.string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, "--cpu applies to an executable"));
    }
    SUBCASE("a processor LLVM does not know") {
        const Result r = s.run(std::format("build --cpu not-a-cpu -o x \"{}\"", design.string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, "unknown --cpu 'not-a-cpu'"));
    }
}

TEST_CASE("cli: build writes nothing for a design only the backend refuses") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", "module m; int a[4][]; initial $readmemh(\"n\", a); endmodule\n");
    SUBCASE("no executable") {
        const fs::path sim = s.path("sim");
        const Result   r   = s.run(std::format("build -o \"{}\" \"{}\"", sim.string(), design.string()));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "$readmem target"));
        CHECK_FALSE(fs::exists(sim));
    }
    SUBCASE("no module text") {
        const Result r = s.run(std::format("build --emit=llvm -o - \"{}\"", design.string()));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "$readmem target"));
        CHECK(r.out.empty());
    }
}

TEST_CASE("cli: build and run accept the code-generation options") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    SUBCASE("build") {
        const Result r = s.run(std::format(
          "build -O --sanitize=bounds --stat=dedup -o \"{}\" \"{}\"", s.path("sim").string(), design.string()));
        CHECK(r.code == 0);
    }
    SUBCASE("build --emit=ir stops before code generation and takes them without effect") {
        const Result r = s.run(std::format("build --emit=ir -O --sanitize=bounds \"{}\"", design.string()));
        CHECK(r.code == 0);
    }
    SUBCASE("run") {
        const Result r = s.run(std::format("run -O --sanitize=bounds --gc-full-every=3 \"{}\"", design.string()));
        CHECK(r.code == 0);
        CHECK(r.out == "W=4 S=dflt\n");
    }
}

TEST_CASE("cli: --stat=unit-code counts the functions emitted for the groups of a unit") {
    // Three instances of one block wait on the clock of one interface: their
    // groups are rows of one schedule group sharing one subscription, and each
    // of the unit's groups (that one and the instance's own PreInit) is one
    // function that all three instances run with their own record.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        interface bus_if; logic clk = 0; endinterface
        module leaf(bus_if b);
            reg [7:0] n = 0;
            always @(posedge b.clk) n <= n + 8'd1;
        endmodule
        module top;
            bus_if bus();
            leaf u0(bus);
            leaf u1(bus);
            leaf u2(bus);
            initial #1 bus.clk = 1;
        endmodule
    )");
    // Nothing reads `n`, so the design is simulated as written for there to be
    // groups to count.
    const Result r =
      s.run(std::format("build --emit=llvm --stat=unit-code --as-written -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "2 groups of multi-instance units over 6 instances' groups, 2 functions emitted (3 of the groups are coroutines"));
    CHECK(contains(r.err, "1 schedule groups run several groups (3 rows)"));
    // Where a build verifies shared code (CLOTHO_EXTRA_ASSERTS), the line says what
    // it lowered again to compare: u1 and u2 each run both groups of the unit.
    if (clotho::ir::SimulationConfig{}.verify_shared_code) {
        CHECK(contains(r.err, "4 shared groups lowered again for their own instance and compared with the code they share"));
    }
}

TEST_CASE("cli: --stat=unit-code shows the groups of twin instances that use events shared") {
    // Each instance of leaf declares events, triggers them (`->`, `->>`), waits
    // on them (`@e`, `always @(e)`) and takes event ports bound to different
    // events of the parent: the unit's four groups (three processes and the
    // instance's own PreInit) are one function each, run by both instances.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module leaf(input event go, output event done);
            event e, f;
            int n = 0;
            always @(e) n++;
            initial forever begin @(f); n++; end
            initial forever begin @(go); -> e; ->> f; #1 -> done; end
        endmodule
        module top;
            event g0, g1, d0, d1;
            leaf u0(g0, d0);
            leaf u1(g1, d1);
            initial begin #1 -> g0; #1 -> g1; end
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "4 groups of multi-instance units over 8 instances' groups, 4 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code counts the functions and tasks twin instances share") {
    // Two interface instances and two modules driving them, one body each: the
    // interface's task and function are two functions however many instances
    // there are, and so is the driver's code, which calls them into the
    // record of the interface instance its port names.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        interface bus_if;
            int last;
            task automatic put(input int v);
                static int n = 100;
                n++;
                last = v + n;
            endtask
            function int get();
                return last;
            endfunction
        endinterface
        module drv (bus_if b, input int k);
            initial begin
                #1; #(k);
                b.put(10 * k);
                b.put(20 * k);
                $display("drv %0d last %0d get %0d", k, b.last, b.get());
            end
        endmodule
        module top;
            bus_if b0 ();
            bus_if b1 ();
            drv d0 (b0, 1);
            drv d1 (b1, 2);
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "2 groups of multi-instance units over 4 instances' groups, 2 functions emitted"));
    CHECK(contains(r.err, "2 subroutines of multi-instance units over 4 instances' subroutines, 2 functions emitted "
                          "(2 of the subroutines are tasks)"));
    CHECK(!contains(r.err, "lowered per instance"));
    if (clotho::ir::SimulationConfig{}.verify_shared_code) {
        CHECK(contains(r.err, "2 shared subroutines lowered again for their own instance and compared with the code "
                              "they share"));
    }
}

TEST_CASE("cli: --stat=unit-code shows twins calling into one instance sharing their groups") {
    // The driver's body names the monitor instance's task and function: a call
    // into another instance is its record, held in the driver's own, so the
    // callee being a function of one instance does not keep the twin drivers
    // apart.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module mon;
            int log_n;
            task automatic log(input int who);
                log_n += who;
                #1;
            endtask
            function int total();
                return log_n;
            endfunction
        endmodule
        module drv (input int id);
            initial begin
                #1;
                top.m.log(id);
                $display("drv %0d sees %0d", id, top.m.total());
            end
        endmodule
        module top;
            mon m ();
            drv d0 (.id(1));
            drv d1 (.id(2));
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "1 groups of multi-instance units over 2 instances' groups, 1 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows the fold of a forceable net shared by twin instances") {
    // A forceable net folds its drivers in a function of its instance, which
    // twin instances used to keep their groups apart by.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module m (input logic [3:0] a, input logic [3:0] b, input logic [3:0] f);
            wire [3:0] w;
            assign w = a;
            assign w = b;
            initial begin
                #1 force w = f;
                #1 release w;
            end
        endmodule
        module top;
            m x (.a(4'd3), .b(4'bzzzz), .f(4'd9));
            m y (.a(4'd5), .b(4'd6), .f(4'd2));
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "1 subroutines of multi-instance units over 2 instances' subroutines, 1 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows subroutines that read their instance's name shared") {
    // `hello` reads its instance's name (`%m`) from the instance's record, so it
    // is one function for both instances, and so is the code that calls it.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module leaf (input int k);
            int n;
            task automatic hello();
                $display("hello from %m %0d", n);
                n++;
            endtask
            function int twice(int x);
                return 2 * x + k;
            endfunction
            initial begin
                #1;
                hello();
                $display("%0d", twice(3));
            end
        endmodule
        module top;
            leaf u0 (.k(1));
            leaf u1 (.k(2));
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "2 subroutines of multi-instance units over 4 instances' subroutines, 2 functions emitted "
                          "(2 of the subroutines are tasks)"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows the groups of twin instances with deferred assertions shared") {
    // The generation counter that drops a pending report is a field of the
    // instance's record, so the unit's two coroutine groups are one function each.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module chk(input int k);
            int x;
            initial begin : whole
                #1;
                x = 0;
                assert #0 (x == 1) else $error("k=%0d", k);
                if (k == 2) disable whole;
            end
            always @(k) assert #0 (x == 7) else $warning("w k=%0d", k);
        endmodule
        module top;
            chk c1(.k(1)); chk c2(.k(2)); chk c3(.k(3));
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "2 groups of multi-instance units over 6 instances' groups, 2 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows twin instances with process control and random streams shared") {
    // A body names its process's control block and seeds its random stream from
    // the process index its instance's record holds, so twins share the group.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module m(input int k, output int unsigned a);
            process p;
            initial begin
                p = process::self();
                #k;
                a = $urandom;
                if (k == 1) p.kill();
            end
        endmodule
        module top;
            int unsigned x0, x1;
            m m0(.k(1), .a(x0));
            m m1(.k(2), .a(x1));
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "1 groups of multi-instance units over 2 instances' groups, 1 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows twin program instances and their $exit task shared") {
    // The program instance an `initial` or a task ends is read from the instance's
    // record, so two instances of one program are one function each.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module top;
            p p0(.d(5));
            p p1(.d(20));
        endmodule
        program p(input int d);
            task automatic bail();
                $exit;
            endtask
            initial begin
                #d;
                bail();
            end
        endprogram
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "1 subroutines of multi-instance units over 2 instances' subroutines, 1 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows twin instances with remote disables and covergroups shared") {
    // The flat id of a disable target or a covergroup type the instance declares is
    // a field of its record, so the code that names one is the same in every instance.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module m(input int k);
            bit [1:0] v = 0;
            covergroup cg;
                cp: coverpoint v { bins b[] = {0,1,2,3}; }
            endgroup
            cg a = new;
            initial begin : P
                #10 a.sample();
            end
            initial begin #5 if (k == 1) disable m.P; end
            task automatic tk();
                #20 $display("%m task done");
            endtask
            initial begin
                fork tk(); join_none
                #6;
                if (k == 2) disable m.tk;
            end
        endmodule
        module top;
            m m0(.k(1));
            m m1(.k(2));
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "4 groups of multi-instance units over 8 instances' groups, 4 functions emitted"));
    CHECK(contains(r.err, "3 subroutines of multi-instance units over 6 instances' subroutines, 3 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows twin instances that run $dumpvars sharing their code") {
    // `$dumpvars` registers the whole design from one function of root, so the body
    // that calls it names no instance's signals, events included.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module leaf(input int k);
            event e, f;
            initial begin
                #1;
                f = e;
                $dumpfile("OUT.vcd");
                if (k == 1) $dumpvars;
                #k -> e;
                #1 -> f;
            end
        endmodule
        module top;
            leaf u0(.k(1));
            leaf u1(.k(4));
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "1 groups of multi-instance units over 2 instances' groups, 1 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows twin instances with mutually recursive functions sharing them") {
    // `even` and `odd` call each other: the cycle is one family, lowered once and
    // run by both instances with their own records.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module m(input int k);
            function automatic int even(int n);
                if (n == 0) return 1;
                return odd(n - 1);
            endfunction
            function automatic int odd(int n);
                if (n == 0) return 0;
                return even(n - 1);
            endfunction
            initial begin
                #1;
                $display("%m %0d %0d", even(k), odd(k));
            end
        endmodule
        module top;
            m a(.k(4));
            m b(.k(7));
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "2 subroutines of multi-instance units over 4 instances' subroutines, 2 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows twins that stage nonblocking writes into other instances sharing") {
    // Each driver writes the interface instance its port names: the staged blocks of
    // the second instance name its own interface's signal, though the code is one.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        interface bus;
            logic [7:0] d;
        endinterface
        module drv(bus b, input int k);
            initial begin
                #k;
                b.d <= 8'd10 + k[7:0];
            end
        endmodule
        module top;
            bus b0();
            bus b1();
            drv u0(b0, 1);
            drv u1(b1, 2);
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "1 groups of multi-instance units over 2 instances' groups, 1 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: --stat=unit-code shows twins whose subroutines stage nonblocking writes sharing them") {
    // The first block id of a subroutine's NBA writes is a field of the instance's
    // record at the subroutine's ordinal, so the task and the function are one
    // function each however many instances call them.
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module drv(input int k);
            int n = 0;
            task automatic put(input int v);
                n <= v;
                #1;
                n <= n + v;
            endtask
            function void set(input int v);
                n <= v * 2;
            endfunction
            initial begin
                #k;
                put(10 * k);
                #3 set(k);
            end
        endmodule
        module top;
            drv u0(1);
            drv u1(5);
        endmodule
    )");
    const Result r = s.run(std::format("build --emit=llvm --stat=unit-code -o /dev/null \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(contains(r.err, "2 subroutines of multi-instance units over 4 instances' subroutines, 2 functions emitted"));
    CHECK(!contains(r.err, "lowered per instance"));
}

TEST_CASE("cli: -G overrides a parameter of the top-level module") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    SUBCASE("an integer") {
        const Result r = s.run(std::format("run -GW=7 \"{}\"", design.string()));
        CHECK(r.code == 0);
        CHECK(r.out == "W=7 S=dflt\n");
    }
    SUBCASE("a string, with the separate-argument spelling") {
        const Result r = s.run(std::format("run -G W=9 '-GS=\"hi\"' \"{}\"", design.string()));
        CHECK(r.code == 0);
        CHECK(r.out == "W=9 S=hi\n");
    }
    SUBCASE("an override with no value is a command-line error") {
        const Result r = s.run(std::format("run -GW \"{}\"", design.string()));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "is not a valid form of parameter override"));
    }
    // slang drops an override that names no top parameter, silently. iverilog's
    // `-P` reports the same case as an error.
    SUBCASE("an override naming no parameter of any top is an error") {
        const Result r = s.run(std::format("run -GNOPE=5 \"{}\"", design.string()));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "-G NOPE: no top-level module has a parameter named 'NOPE'"));
        CHECK(r.out.empty());
    }
    // slang applies a simple-name override to a localparam, which LRM 6.20.4 does
    // not let a command line change; `-G top.L=9` (the defparam form) is already
    // refused by slang.
    SUBCASE("an override of a localparam is an error") {
        const fs::path local = s.write("local.sv", R"(
module top;
    localparam int L = 7;
    initial $display("L=%0d", L);
endmodule
)");
        const Result r = s.run(std::format("run -GL=9 \"{}\"", local.string()));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "'L' is a localparam of top 'top'"));
        CHECK(r.out.empty());
    }
}

// A top-level TYPE parameter takes a data type (LRM 6.20.3, 23.10.2). It was ignored
// silently: slang skipped type parameters when it applied -G and parsed every value as
// an expression. No oracle: iverilog -P takes values only, so these follow the LRM.
TEST_CASE("cli: -G overrides a type parameter of the top-level module") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module top #(parameter type T = int, parameter int W = 3);
            T v;
            initial $display("bits=%0d W=%0d", $bits(v), W);
        endmodule
    )");
    const auto run = [&](std::string_view args) { return s.run(std::format("run {} \"{}\"", args, design.string())); };
    SUBCASE("the default stands without an override") {
        CHECK(run("").out == "bits=32 W=3\n");
    }
    SUBCASE("a packed type replaces the default") {
        const Result r = run("'-GT=logic[7:0]'");
        CHECK(r.code == 0);
        CHECK(r.out == "bits=8 W=3\n");
    }
    SUBCASE("a built-in type name, beside a value override") {
        const Result r = run("-GT=longint -GW=9");
        CHECK(r.code == 0);
        CHECK(r.out == "bits=64 W=9\n");
    }
    SUBCASE("a value for a type parameter is an error") {
        const Result r = run("-GT=5");
        CHECK(r.code == 1);
        CHECK(contains(r.err, "error"));
    }
    SUBCASE("a type for a value parameter is an error") {
        const Result r = run("'-GW=logic[7:0]'");
        CHECK(r.code == 1);
        CHECK(contains(r.err, "error"));
    }
    SUBCASE("a type that does not parse is an error") {
        const Result r = run("'-GT=logic[7:'");
        CHECK(r.code == 1);
        CHECK(contains(r.err, "is not a valid form of parameter override"));
    }
    SUBCASE("a name that is no type is an error") {
        const Result r = run("-GT=nosuchtype");
        CHECK(r.code == 1);
        CHECK(contains(r.err, "error"));
    }
}

TEST_CASE("cli: a library file does not rename the variables of the design's own `$unit`") {
    // LRM 3.12.1: a -v file is a compilation unit of its own, and both units'
    // variables are dumped. The one the design's own files make keeps the name.
    const Scratch s;
    s.write("top.sv",
            "int g = 1;\n"
            "module top; m a(); initial begin $dumpfile(\"d.vcd\"); $dumpvars; end endmodule\n");
    s.write("lib.v", "int h = 2;\nmodule m; endmodule\n");
    const Result r = s.run_in("run -Wno-unused top.sv -v lib.v");
    REQUIRE_MESSAGE(r.code == 0, r.err);
    const std::string vcd = clotho::test::detail::read_file(s.path("d.vcd"));
    CHECK(std::regex_search(vcd, std::regex(R"(scope module \$unit \$end\n\$var integer 32 \S+ g \$end)")));
    CHECK(std::regex_search(vcd, std::regex(R"(scope module \$unit_1 \$end\n\$var integer 32 \S+ h \$end)")));
}

// The shape of uvm_report's `verbosity` in a package function and in a class method, through
// the driver, which makes errors of some warnings.
TEST_CASE("cli: a default that reads an earlier formal runs, with a warning on stderr") {
    const Scratch  s;
    const fs::path top =
      s.write("t.sv",
              "package p;\n"
              "  typedef enum bit [1:0] { INFO, ERROR } sev_t;\n"
              "  function automatic int f(sev_t severity, int verbosity = (severity == sev_t'(ERROR)) ? 10 : 20);\n"
              "    return verbosity;\n"
              "  endfunction\n"
              "  class C;\n"
              "    function int m(sev_t severity, int verbosity = (severity == sev_t'(ERROR)) ? 10 : 20);\n"
              "      return verbosity;\n"
              "    endfunction\n"
              "  endclass\n"
              "endpackage\n"
              "module t;\n"
              "  import p::*;\n"
              "  C c = new;\n"
              "  initial $display(\"%0d %0d %0d %0d\", f(ERROR), f(INFO), c.m(ERROR), c.m(INFO));\n"
              "endmodule\n");
    const Result r = s.run(std::format("run \"{}\"", top.string()));
    CHECK_MESSAGE(r.code == 0, r.err);
    CHECK(r.out == "10 20 10 20\n");
    CHECK(contains(r.err, "warning: a default argument cannot see the earlier formal 'severity'"));
}

TEST_CASE("cli: --libmap assigns sources to libraries and -L orders the lookup") {
    const Scratch s;
    s.write("la/leaf.sv", "module leaf; initial $display(\"leaf from la\"); endmodule\n");
    s.write("lb/leaf.sv", "module leaf; initial $display(\"leaf from lb\"); endmodule\n");
    const fs::path top = s.write("t.sv", "module t; leaf u(); endmodule\n");
    const fs::path map =
      s.write("lib.map", std::format("library la {0}/la/*.sv;\nlibrary lb {0}/lb/*.sv;\n", s.dir().string()));
    SUBCASE("the first library listed wins by default") {
        const Result r = s.run(std::format("run --libmap \"{}\" \"{}\"", map.string(), top.string()));
        CHECK(r.code == 0);
        CHECK(r.out == "leaf from la\n");
    }
    SUBCASE("-L puts another library first") {
        const Result r = s.run(std::format("run --libmap \"{}\" -L lb \"{}\"", map.string(), top.string()));
        CHECK(r.code == 0);
        CHECK(r.out == "leaf from lb\n");
    }
}

// A legal construct Clotho refuses (a nonblocking assignment to a class property),
// reported at 5:5 as error E0064 and by nothing else.
constexpr std::string_view kRefusedDesign = R"(module top;
  class C; int v; endclass
  C c = new;
  initial begin
    c.v <= 1;
    #1 $display(c.v);
  end
endmodule
)";

constexpr std::string_view kEsc = "\x1b[";

TEST_CASE("cli: a refusal shows its source line and a caret, like a slang error") {
    const Scratch  s;
    const fs::path design = s.write("refused.sv", kRefusedDesign);
    const Result   r      = s.run(std::format("run \"{}\"", design.string()));
    CHECK(r.code == 1);
    CHECK(contains(r.err, "refused.sv:5:5: error: nonblocking assignment to a class property"));
    CHECK(contains(r.err, "[E0064]\n    c.v <= 1;\n    ^"));

    SUBCASE("--diag-source=false leaves the headline alone") {
        const Result q = s.run(std::format("run --diag-source=false \"{}\"", design.string()));
        CHECK(q.code == 1);
        CHECK(contains(q.err, "refused.sv:5:5: error: "));
        CHECK_FALSE(contains(q.err, "c.v <= 1;"));
    }
    SUBCASE("--diag-column=false drops the column from the location") {
        const Result q = s.run(std::format("run --diag-column=false \"{}\"", design.string()));
        CHECK(q.code == 1);
        CHECK(contains(q.err, "refused.sv:5: error: "));
        CHECK(contains(q.err, "c.v <= 1;"));
    }
}

TEST_CASE("cli: design diagnostics are coloured only when asked for, on a pipe") {
    const Scratch  s;
    const fs::path refused = s.write("refused.sv", kRefusedDesign);
    const fs::path unused  = s.write("unused.sv", "module top;\n  int unused_var;\nendmodule\n");

    SUBCASE("a slang warning") {
        const Result plain = s.run(std::format("lint \"{}\"", unused.string()));
        CHECK(plain.code == 0);
        CHECK(contains(plain.err, "unused variable 'unused_var'"));
        CHECK_FALSE(contains(plain.err, kEsc));

        const Result colour = s.run(std::format("lint --color-diagnostics \"{}\"", unused.string()));
        CHECK(colour.code == 0);
        CHECK(contains(colour.err, "unused variable 'unused_var'"));
        CHECK(contains(colour.err, kEsc));
    }
    SUBCASE("a refusal, which Clotho raises itself") {
        const Result plain = s.run(std::format("lint \"{}\"", refused.string()));
        CHECK(plain.code == 1);
        CHECK_FALSE(contains(plain.err, kEsc));

        const Result colour = s.run(std::format("lint --color-diagnostics \"{}\"", refused.string()));
        CHECK(colour.code == 1);
        CHECK(contains(colour.err, kEsc));
        // The text under the colour is the plain text, nothing added or lost.
        CHECK(contains(colour.err, "nonblocking assignment to a class property"));
        CHECK(contains(colour.err, "c.v <= 1;"));
    }
    SUBCASE("--color-diagnostics=false is not colour either") {
        const Result off = s.run(std::format("lint --color-diagnostics=false \"{}\"", unused.string()));
        CHECK_FALSE(contains(off.err, kEsc));
    }
}

// What `clotho run` makes of a constant select outside its vector, which takes its
// diagnostics' severities from the Driver's engine and slang's defaults there
// (lower_text uses neither). LRM 11.5.1 defines the result, so the design runs with a
// warning: an out-of-bounds bit-select reads x (4-state) or 0 (2-state); a part-select
// reads x for each bit out of range and a write changes only the bits in range. A
// part-select whose first bound is the less significant breaks a "shall" of the same
// clause and is refused. Oracle: the clause; x[4:3] = 2'b01 writes 1 to bit 3 only,
// so x is 1000, x[2 +: 4] is bits 5..2.
TEST_CASE("cli: run warns about a constant select out of range and runs it as LRM 11.5.1 says") {
    const Scratch s;
    SUBCASE("out of range: a warning, and the clause's values") {
        const fs::path design = s.write("oob.sv", R"(module top;
  logic [3:0] x = 4'b0000;
  bit   [3:0] y = 4'b0101;
  initial begin
    x[5] = 1'b1;
    x[4:3] = 2'b01;
    $display("x=%b a=%b b=%b c=%b d=%b e=%b", x, x[6:5], x[4:3], x[7], y[9], x[2 +: 4]);
  end
endmodule
)");
        const Result   r      = s.run(std::format("run \"{}\"", design.string()));
        CHECK(r.code == 0);
        CHECK(r.out == "x=1000 a=xx b=x1 c=x d=0 e=xx10\n");
        CHECK(contains(r.err, "warning: cannot refer to element 5"));
        CHECK(contains(r.err, "warning: cannot select range of [4:3]"));
        CHECK_FALSE(contains(r.err, "error:"));

        // A stricter run asks for it: the warning is the default, not a ceiling.
        const Result strict = s.run(std::format("run -Werror=range-oob \"{}\"", design.string()));
        CHECK(strict.code == 1);
        CHECK(contains(strict.err, "error: cannot select range of [4:3]"));
    }
    SUBCASE("reversed: refused") {
        const fs::path design = s.write("rev.sv", "module top;\n  logic [3:0] x = 4'b0101;\n"
                                                  "  initial $display(\"%b\", x[0:3]);\nendmodule\n");
        const Result   r      = s.run(std::format("run \"{}\"", design.string()));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "error: range of selection [0:3]"));
    }
}

// A run-time report underlines the index it names, also after a write that takes more than one
// instruction, as that of a forced variable does.
TEST_CASE("cli: --sanitize=bounds underlines an index that follows a write of a forced variable") {
    const Scratch  s;
    const fs::path design = s.write("under.sv", R"(module top;
  int x, i = 9;
  int a[4];
  initial begin
    force x = 1;
    x = 2;
    a[i + 0] = 3;
    $finish;
  end
endmodule
)");
    const Result   r      = s.run(std::format("run --sanitize=bounds \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK_MESSAGE(contains(r.err, "a[i + 0] = 3;\n  |     - ^^^^^\n"), r.err);
}

// LRM 20.7: a run-time dimension number that selects an associative dimension without an
// integral index gives x, which --sanitize=bounds reports where the call is.
TEST_CASE("cli: --sanitize=bounds reports an array query on a non-integral associative dimension") {
    const Scratch  s;
    const fs::path design = s.write("query.sv", R"(module top;
  int aw[*];
  integer n;
  initial begin
    n = 2;
    $display("%0d", $size(aw, n));
    n = 1;
    $display("%0d", $size(aw, n));
  end
endmodule
)");
    const Result   on     = s.run(std::format("run --sanitize=bounds \"{}\"", design.string()));
    CHECK(on.code == 0);
    CHECK(on.out == "32\nx\n");
    CHECK_MESSAGE(contains(on.err, "query.sv:8:"), on.err);
    CHECK_FALSE(contains(on.err, "query.sv:6:"));
    const Result off = s.run(std::format("run \"{}\"", design.string()));
    CHECK(off.out == "32\nx\n");
    CHECK_FALSE(contains(off.err, "array query"));
}

// LRM 21.3.3, 5.9: text shorter than the array is left-justified, so nothing is out of bounds.
TEST_CASE("cli: --sanitize=bounds says nothing of text shorter than its array of byte") {
    const Scratch  s;
    const fs::path design = s.write("text.sv", R"(module top;
  byte up [-1:2];
  byte down [2:-1];
  initial begin
    $sformat(up, "ab");    $display("%p", up);
    $sformat(down, "abcde"); $display("%0d %0d", down[2], down[-1]);
  end
endmodule
)");
    const Result   r      = s.run(std::format("run --sanitize=bounds \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(r.out == "'{97, 98, 0, 0}\n97 100\n");
    CHECK_FALSE(contains(r.err, "out of bounds"));
}

// docs/LRM_NOTES.md note 77: an argument after the format string that no specification
// consumes is shown in the default format, as 21.2.1.1 has $display do, so the two
// strings below are equal. Oracle: that equality, not Clotho's spelling of either.
TEST_CASE("cli: leftover arguments of $sformatf are a warning and print as $display prints them") {
    const Scratch  s;
    const fs::path design = s.write("fmt.sv", R"(module top;
  int a = 1, b = 2;
  initial begin
    string left, spelled;
    left    = $sformatf("%0d", a, b);
    spelled = $sformatf("%0d%d", a, b);
    $display("%0d", left == spelled);
  end
endmodule
)");
    const Result   r      = s.run(std::format("run \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(r.out == "1\n");
    CHECK(contains(r.err, "warning: too many arguments provided for format string"));

    const Result strict = s.run(std::format("run -Werror=format-too-many-args \"{}\"", design.string()));
    CHECK(strict.code == 1);
    CHECK(contains(strict.err, "error: too many arguments provided for format string"));
}

// The one warning for what 6.16 does not allow is slang's to the user's options, like any other.
TEST_CASE("cli: -Wno-string-byte-concat silences the warning for a byte beside a string") {
    const Scratch  s;
    const fs::path design = s.write("byte.sv", R"(module top;
  string s = "a";
  byte c = "b";
  initial $display("%s", string'({s, c}));
endmodule
)");
    const Result r = s.run(std::format("run \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(r.out == "ab\n");
    CHECK(contains(r.err, "warning: an 8-bit 2-state operand in a string concatenation"));
    CHECK(contains(r.err, "string-byte-concat"));

    const Result quiet = s.run(std::format("run -Wno-string-byte-concat \"{}\"", design.string()));
    CHECK(quiet.code == 0);
    CHECK(quiet.out == "ab\n");
    CHECK_FALSE(contains(quiet.err, "string concatenation"));
}

// What a design's diagnostics honour of slang's diagnostic options: `-W`, `-Werror`,
// `--error-limit`, `--suppress-warnings` and `--waiver-file` used to configure only the
// Driver's own engine, which reports nothing of the design. Oracle: slang's own
// driver (`slang -Wno-unused-variable` etc.) gives the same effects; the defaults are
// what clotho printed before the options reached the engine.
TEST_CASE("cli: -W, -Werror, --error-limit, --suppress-warnings and --waiver-file reach design diagnostics") {
    const Scratch  s;
    const fs::path unused = s.write("unused.sv", "module top;\n  int unused_var;\nendmodule\n");
    const std::string path = unused.string();

    SUBCASE("by default every warning shows and the exit status is clean") {
        const Result r = s.run(std::format("lint \"{}\"", path));
        CHECK(r.code == 0);
        CHECK(contains(r.err, "warning: unused variable 'unused_var'"));
    }
    SUBCASE("-Wno-<name> silences that warning") {
        const Result r = s.run(std::format("lint -Wno-unused-variable \"{}\"", path));
        CHECK(r.code == 0);
        CHECK_FALSE(contains(r.err, "unused variable"));
    }
    SUBCASE("-Werror makes a warning an error and the exit status nonzero") {
        const Result r = s.run(std::format("lint -Werror \"{}\"", path));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "error: unused variable 'unused_var'"));
        const Result run = s.run(std::format("run -Werror \"{}\"", path));
        CHECK(run.code == 1);
    }
    SUBCASE("-Werror=<name> promotes one warning") {
        const Result r = s.run(std::format("lint -Werror=unused-variable \"{}\"", path));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "error: unused variable 'unused_var'"));
    }
    SUBCASE("an unknown warning name is reported") {
        const Result r = s.run(std::format("lint -Wno-no-such-warning \"{}\"", path));
        CHECK(contains(r.err, "no-such-warning"));
    }
    SUBCASE("--suppress-warnings silences a path") {
        const Result r = s.run(std::format("lint --suppress-warnings \"{}\" \"{}\"", path, path));
        CHECK(r.code == 0);
        CHECK_FALSE(contains(r.err, "unused variable"));
    }
    SUBCASE("--waiver-file waives by diagnostic name") {
        const fs::path waiver = s.write("waive.toml", "[[waivers]]\nfile = \"**/unused.sv\"\ndiagnostic = \"unused-variable\"\n");
        const Result   r = s.run(std::format("lint --waiver-file \"{}\" \"{}\"", waiver.string(), path));
        CHECK(r.code == 0);
        CHECK_FALSE(contains(r.err, "unused variable"));
    }
    SUBCASE("--error-limit stops reporting errors after that many") {
        const fs::path many = s.write("many.sv", "module top;\n  initial begin\n    a = 1;\n    b = 2;\n    c = 3;\n  end\nendmodule\n");
        const auto     errors = [](const Result& r) {
            size_t n = 0;
            for (size_t p = r.err.find("error:"); p != std::string::npos; p = r.err.find("error:", p + 1)) {
                ++n;
            }
            return n;
        };
        CHECK(errors(s.run(std::format("lint \"{}\"", many.string()))) >= 3);
        const Result limited = s.run(std::format("lint --error-limit 1 \"{}\"", many.string()));
        CHECK(limited.code == 1);
        CHECK(errors(limited) < 3);
    }
    SUBCASE("a promotion clotho makes itself holds against -W") {
        // slang keeps the first of two defparams on one parameter; LRM 23.10.1 keeps the last, so
        // clotho turns slang's warning into an error and no -W option can take it back.
        const fs::path dp = s.write("dp.sv",
                                    "module m #(parameter P = 1);\nendmodule\n"
                                    "module top;\n  m u();\n  defparam u.P = 2;\n  defparam u.P = 3;\nendmodule\n");
        const Result   r  = s.run(std::format("lint -Wno-duplicate-defparam \"{}\"", dp.string()));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "error: parameter already has a defparam override"));
        CHECK(contains(r.err, "[unsupported-construct]\n"));
        CHECK_FALSE(contains(r.err, "[-Wduplicate-defparam]"));
    }
}

// `--diag-json` carries every diagnostic the design drew, slang's own and clotho's, to
// the file (the text still goes to stderr), or to stdout for `-`, where it replaces the text.
TEST_CASE("cli: --diag-json carries a design's diagnostics") {
    const Scratch  s;
    const fs::path unused  = s.write("unused.sv", "module top;\n  int unused_var;\nendmodule\n");
    const fs::path refused = s.write("refused.sv", kRefusedDesign);

    SUBCASE("to a file, slang's items") {
        const fs::path json = s.path("diag.json");
        const Result   r    = s.run(std::format("lint --diag-json \"{}\" \"{}\"", json.string(), unused.string()));
        CHECK(r.code == 0);
        CHECK(contains(r.err, "unused variable 'unused_var'"));
        const std::string text = clotho::test::detail::read_file(json);
        CHECK(contains(text, "\"severity\": \"warning\""));
        CHECK(contains(text, "unused variable 'unused_var'"));
        CHECK(contains(text, "unused.sv:2:"));
    }
    SUBCASE("to a file, clotho's own items") {
        const fs::path json = s.path("diag.json");
        const Result   r    = s.run(std::format("lint --diag-json \"{}\" \"{}\"", json.string(), refused.string()));
        CHECK(r.code == 1);
        CHECK(contains(r.err, "nonblocking assignment to a class property"));
        const std::string text = clotho::test::detail::read_file(json);
        CHECK(contains(text, "\"severity\": \"error\""));
        CHECK(contains(text, "nonblocking assignment to a class property"));
    }
    SUBCASE("to stdout with -, instead of the text") {
        const Result r = s.run(std::format("lint --diag-json - \"{}\"", unused.string()));
        CHECK(r.code == 0);
        CHECK(contains(r.out, "unused variable 'unused_var'"));
        CHECK(contains(r.out, "\"severity\": \"warning\""));
        CHECK_FALSE(contains(r.err, "unused variable"));
    }
    SUBCASE("-Werror shows in the JSON as an error") {
        const fs::path json = s.path("diag.json");
        const Result   r = s.run(std::format("lint -Werror --diag-json \"{}\" \"{}\"", json.string(), unused.string()));
        CHECK(r.code == 1);
        CHECK(contains(clotho::test::detail::read_file(json), "\"severity\": \"error\""));
    }
}

TEST_CASE("cli: a missing source file is reported once") {
    const Scratch s;
    const Result  r = s.run("run missing.sv");
    CHECK(r.code == 1);
    CHECK(contains(r.err, "error: 'missing.sv': No such file or directory"));
    CHECK_FALSE(contains(r.err, "E0015"));
    CHECK_FALSE(contains(r.err, "command-line or source-loading error"));

    SUBCASE("lint keeps the exit status too") {
        const Result l = s.run("lint missing.sv");
        CHECK(l.code == 1);
        CHECK_FALSE(contains(l.err, "E0015"));
    }
}

TEST_CASE("cli: an invalid --top is not followed by a missing-top warning") {
    const Scratch  s;
    const fs::path design = s.write("two.sv", "module a; endmodule\nmodule b; endmodule\n");
    const Result   r      = s.run(std::format("run \"{}\" --top c", design.string()));
    CHECK(r.code == 1);
    CHECK(contains(r.err, "error: 'c' is not a valid top-level module"));
    CHECK_FALSE(contains(r.err, "missing-top"));
    CHECK_FALSE(contains(r.err, "no top-level modules found"));
}

TEST_CASE("cli: every message names the commands this build has and no others") {
    const Scratch                       s;
    const std::vector<std::string_view> built = built_commands(s);
    const Result                        none  = s.run("");
    CHECK(none.code == 2);
    const Result unknown = s.run("frobnicate");
    CHECK(unknown.code == 2);
    const Result help = s.run("--help");
    // `synth`, `lsp` and `dap` are opt-in; a build without one rejects it as an
    // unknown command and must not mention it anywhere.
    for (const std::string_view command : { "build", "run", "lint", "synth", "lsp", "dap" }) {
        CAPTURE(command);
        const bool has = std::ranges::find(built, command) != built.end();
        CHECK(contains(none.err, std::format("'{}'", command)) == has);
        CHECK(contains(unknown.err, std::format("'{}'", command)) == has);
        CHECK(contains(help.out, std::format("\n  {} ", command)) == has);
        if (!has) {
            const Result r = s.run(std::format("{} --help", command));
            CHECK(r.code == 2);
            CHECK(contains(r.err, std::format("unknown command '{}'", command)));
        }
    }
}

TEST_CASE("cli: an unknown command suggests the command it is closest to") {
    const Scratch s;
    struct Case {
        std::string_view typed;
        std::string_view suggested;
    };
    const Case cases[] = {
        { "rnu", "run" },  { "rn", "run" },  { "biuld", "build" },  { "bild", "build" },
        { "lnt", "lint" }, { "Run", "run" }, { "buildd", "build" },
    };
    for (const Case& c : cases) {
        CAPTURE(c.typed);
        const Result r = s.run(c.typed);
        CHECK(r.code == 2);
        CHECK(contains(r.err, std::format("unknown command '{}'; did you mean '{}'?", c.typed, c.suggested)));
        CHECK(contains(r.err, "try 'clotho --help'"));
    }
    SUBCASE("a word near no command gets the list instead") {
        const Result r = s.run("frobnicate");
        CHECK(r.code == 2);
        CHECK(contains(r.err, "unknown command 'frobnicate'; expected 'build', 'run'"));
        CHECK_FALSE(contains(r.err, "did you mean"));
    }
    SUBCASE("a command this build lacks is never suggested") {
        // `lsp` and `dap` are a keystroke from each other and from `lint` or `run`
        // only if the build has them.
        const std::vector<std::string_view> built = built_commands(s);
        for (const std::string_view command : { "synth", "lsp", "dap" }) {
            CAPTURE(command);
            if (std::ranges::find(built, command) == built.end()) {
                CHECK_FALSE(contains(s.run("synt").err, std::format("'{}'", command)));
                CHECK_FALSE(contains(s.run("lps").err, std::format("did you mean '{}'", command)));
                CHECK_FALSE(contains(s.run("dpa").err, std::format("did you mean '{}'", command)));
            }
        }
    }
}

TEST_CASE("cli: a source file given where the command goes suggests run") {
    const Scratch  s;
    const fs::path file = s.write("design.txt", kParamDesign);
    SUBCASE("a file that exists, whatever it is called") {
        const Result r = s.run(std::format("\"{}\"", file.string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, std::format("unknown command '{0}'; did you mean 'clotho run {0}'?", file.string())));
    }
    SUBCASE("a name that looks like source, existing or not") {
        for (const std::string_view name : { "missing.sv", "missing.v", "missing.svh", "missing.vh" }) {
            CAPTURE(name);
            const Result r = s.run(name);
            CHECK(r.code == 2);
            CHECK(contains(r.err, std::format("unknown command '{0}'; did you mean 'clotho run {0}'?", name)));
        }
    }
    SUBCASE("a file and the options after it are not run") {
        const Result r = s.run(std::format("\"{}\" --time", file.string()));
        CHECK(r.code == 2);
        CHECK(r.out.empty());
    }
}

// Channel 0 and the STDOUT descriptor write the same stream, and stderr shares its
// file under `2>&1`: each must add to the file (LRM 21.3.1).
TEST_CASE("cli: output to the standard streams of one file does not overwrite") {
    const Scratch s;
    s.write("t.sv",
            "module m;\n"
            "  initial begin\n"
            "    $fdisplay(1, \"one\");\n"
            "    $fdisplay(32'h8000_0002, \"stderr text\");\n"
            "    $fdisplay(32'h8000_0001, \"two\");\n"
            "  end\n"
            "endmodule\n");
    const std::string cmd =
      std::format("\"{}\" run \"{}\" > \"{}\" 2>&1", CLOTHO_EXE, s.path("t.sv").string(), s.path("log").string());
    CHECK(std::system(cmd.c_str()) == 0);
    CHECK(clotho::test::detail::read_file(s.path("log")) == "stderr text\none\ntwo\n");
}

TEST_CASE("cli: build writes an executable named after the top module by default") {
    const Scratch s;
    s.write("design.sv", kParamDesign);
    const Result built = s.run_in("build design.sv");
    CHECK(built.code == 0);
    CHECK(built.out.empty());
    REQUIRE(fs::exists(s.path("top")));
    const Result simulated = s.run_in("build -o sim design.sv");
    CHECK(simulated.code == 0);
    const std::string cmd = std::format("\"{}\" > \"{}\"", s.path("sim").string(), s.path("sim.txt").string());
    CHECK(std::system(cmd.c_str()) == 0);
    CHECK(clotho::test::detail::read_file(s.path("sim.txt")) == "W=4 S=dflt\n");
}

// The modules of a design are compiled to one object each, on as many threads as
// -j allows; the executable linked from them must not depend on that number.
// Both builds write a file of the same name, in different directories: lld's
// Mach-O writer hashes the output file name into LC_UUID (and arm64's ad-hoc
// code signature names it), so differently named outputs differ on macOS.
TEST_CASE("cli: build writes the same executable whatever the number of compile threads") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module child(input logic clk, output logic [7:0] q);
            always_ff @(posedge clk) q <= q + 1;
        endmodule
        module top;
            logic clk = 0;
            logic [7:0] q;
            child c(.clk(clk), .q(q));
            initial begin #1 clk = 1; #1 $display("%0d", q); end
        endmodule
    )");
    std::string first;
    for (const std::string_view jobs : { "1", "3" }) {
        CAPTURE(jobs);
        const fs::path exe = s.path(std::format("j{}", jobs)) / "sim";
        fs::create_directories(exe.parent_path());
        const Result   r   = s.run(std::format("build -j {} -o \"{}\" \"{}\"", jobs, exe.string(), design.string()));
        REQUIRE(r.code == 0);
        const std::string bytes = clotho::test::detail::read_file(exe);
        REQUIRE(bytes.size() > 20);
        if (first.empty()) {
            first = bytes;
        } else {
            CHECK(bytes == first);
        }
    }
}

TEST_CASE("cli: build will not write text to a terminal by default") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    SUBCASE("without -o it is a usage error that says how to get the output") {
        for (const std::string_view emit : { "llvm", "llvm-raw", "ir" }) {
            CAPTURE(emit);
            const Result r = s.run_on_terminal(std::format("build --emit={} \"{}\"", emit, design.string()));
            CHECK(r.code == 2);
            CHECK(r.out.empty());
            CHECK(contains(r.err, "'build' writes this to stdout by default, and stdout is a terminal"));
            CHECK(contains(r.err, "-o <file>"));
            CHECK(contains(r.err, "-o -"));
        }
    }
    SUBCASE("-o - asks for the terminal by name") {
        const Result r = s.run_on_terminal(std::format("build --emit=llvm -o - \"{}\"", design.string()));
        CHECK(r.code == 0);
        CHECK(contains(r.out, "ModuleID"));
    }
    SUBCASE("-o <file> writes the file and leaves the terminal alone") {
        const fs::path out = s.path("design.ll");
        const Result   r =
          s.run_on_terminal(std::format("build --emit=llvm -o \"{}\" \"{}\"", out.string(), design.string()));
        CHECK(r.code == 0);
        CHECK(r.out.empty());
        CHECK(contains(clotho::test::detail::read_file(out), "ModuleID"));
    }
    SUBCASE("only build is refused: run and lint still use the terminal") {
        const Result run = s.run_on_terminal(std::format("run \"{}\"", design.string()));
        CHECK(run.code == 0);
        CHECK(contains(run.out, "W=4 S=dflt"));
        CHECK(s.run_on_terminal(std::format("lint \"{}\"", design.string())).code == 0);
    }
}

TEST_CASE("cli: build still writes text to a pipe or a file without -o") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    SUBCASE("a pipe") {
        const Result r = s.run(std::format("build --emit=llvm \"{}\" | cat", design.string()));
        CHECK(r.code == 0);
        CHECK(contains(r.out, "ModuleID"));
    }
    SUBCASE("a file") {
        const Result r = s.run(std::format("build --emit=llvm \"{}\"", design.string()));
        CHECK(r.code == 0);
        CHECK(contains(r.out, "ModuleID"));
    }
    SUBCASE("an explicit -o - into a file") {
        const Result r = s.run(std::format("build --emit=llvm -o - \"{}\"", design.string()));
        CHECK(r.code == 0);
        CHECK(contains(r.out, "ModuleID"));
    }
}

TEST_CASE("cli: build --help explains where its output goes") {
    const Scratch s;
    Result r = s.run("build --help");
    // The note is wrapped; compare it as one line.
    std::ranges::replace(r.out, '\n', ' ');
    CHECK(contains(r.out, "named after the design's first top-level module"));
    CHECK(contains(r.out, "unless that is a terminal; pass -o - to print it there anyway"));
}

TEST_CASE("cli: --path-prefix-map changes the source paths a simulation prints") {
    const Scratch s;
    s.write("rtl/t.sv", "module top;\n  initial begin\n    $error(\"boom\");\n    $finish;\n  end\nendmodule\n");
    const std::string dir = s.path("rtl").string();
    SUBCASE("run, and the longest matching directory wins") {
        const Result r = s.run(std::format("run --path-prefix-map \"{}=wide\" --path-prefix-map \"{}=narrow\" \"{}\"",
                                           s.dir().string(),
                                           dir,
                                           s.path("rtl/t.sv").string()));
        CHECK(r.code == 0);
        CHECK(contains(r.err, "ERROR: narrow/t.sv:3: top at 0 s: boom"));
        CHECK(contains(r.err, "narrow/t.sv:4: $finish called at 0 s"));
    }
    SUBCASE("an executable keeps the paths build was told to show") {
        CHECK(s.run_in(std::format("build --path-prefix-map \"{}=proj\" -o sim rtl/t.sv", s.dir().string())).code == 0);
        const std::string cmd =
          std::format("cd / && \"{}\" 2> \"{}\"", s.path("sim").string(), s.path("e.txt").string());
        CHECK(std::system(cmd.c_str()) == 0);
        CHECK(contains(clotho::test::detail::read_file(s.path("e.txt")), "ERROR: proj/rtl/t.sv:3: top at 0 s: boom"));
    }
    SUBCASE("a value without = is a usage error") {
        const Result r = s.run(std::format("run --path-prefix-map nothing \"{}\"", s.path("rtl/t.sv").string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, "invalid --path-prefix-map 'nothing'"));
    }
}

TEST_CASE("cli: --stop-time takes an integer and a unit") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    SUBCASE("every unit, in either spelling of a valued option") {
        for (const std::string_view time : { "1fs", "1ps", "100ns", "5us", "7ms", "2s", "18446s" }) {
            CAPTURE(time);
            const Result r = s.run(std::format("run --stop-time={} \"{}\"", time, design.string()));
            CHECK(r.code == 0);
            CHECK(r.out == "W=4 S=dflt\n");
        }
        const Result r = s.run(std::format("run --stop-time 100ns \"{}\"", design.string()));
        CHECK(r.code == 0);
    }
    SUBCASE("a malformed time is a usage error before any source is read") {
        struct Case {
            std::string_view time;
            std::string_view message;
        };
        const Case cases[] = {
            { "100", "invalid --stop-time '100': the unit is missing; write e.g. 100ns" },
            { "100xs", "unknown unit 'xs' (units: fs, ps, ns, us, ms or s)" },
            { "100NS", "unknown unit 'NS'" },
            { "1.5ns", "unknown unit '.5ns'" },
            { "'100 ns'", "unknown unit ' ns'" },
            { "ns", "write an integer and a unit, e.g. 100ns or 5us" },
            { "-5ns", "write an integer and a unit" },
            { "+5ns", "write an integer and a unit" },
            { "0ns", "invalid --stop-time '0ns': must be greater than zero" },
            { "0s", "must be greater than zero" },
            { "18447s", "too large; the longest time is about 18446 s" },
            { "18446744073709551ns", "too large" },
            { "99999999999999999999999ns", "too large" },
        };
        for (const Case& c : cases) {
            CAPTURE(c.time);
            // A design that does not exist: the error must come first.
            const Result r = s.run(std::format("run --stop-time={} missing.sv", c.time));
            CHECK(r.code == 2);
            CHECK(contains(r.err, c.message));
            CHECK(r.out.empty());
        }
    }
}

TEST_CASE("cli: --stop-time is refused where nothing simulates") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", kParamDesign);
    for (const std::string_view command : built_commands(s)) {
        if (command == "run" || command == "lsp" || command == "dap") {
            continue;
        }
        CAPTURE(command);
        const Result r = s.run(std::format("{} --stop-time=100ns \"{}\"", command, design.string()));
        CHECK(r.code == 2);
        CHECK(contains(r.err, std::format("--stop-time applies to 'run', not '{}'", command)));
    }
}

// How many specializations `--stat=units` reports as still lowering differently in
// their instances (docs/design/modular-compilation.md, step 2c), or -1 when the
// report is missing.
long split_specializations(const std::string& report) {
    const std::string tail = " specializations still split across instances";
    const size_t      end  = report.find(tail);
    if (end == std::string::npos) {
        return -1;
    }
    const size_t start = report.rfind(' ', end - 1) + 1;
    return std::strtol(report.c_str() + start, nullptr, 10);
}

// The instances of one module differ only in where they sit, so they are one unit:
// the hidden storage a process body needs (a repeat's bound, a task call's output
// argument) is numbered within its instance, never across the design.
TEST_CASE("cli: instances of one module share a unit whatever hidden temporaries their bodies need") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module leaf;
          int n = 0;
          task automatic bump(output int o);
            o = n + 1;
          endtask
          initial begin
            int r;
            repeat (3) n++;
            bump(r);
            $display("%m n=%0d r=%0d", n, r);
          end
        endmodule
        module top;
          leaf u1();
          leaf u2();
        endmodule
    )");
    const Result   r      = s.run(std::format("run --stat=units \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(r.out == "top.u1 n=3 r=4\ntop.u2 n=3 r=4\n");
    CHECK(split_specializations(r.err) == 0);
}

// An instance's name is data the body reads, not text in it: %m prints the path, a
// report names its instance by it, and the instances of a module that does both,
// with an assertion of each kind in it, still lower alike.
TEST_CASE("cli: instances of one module share a unit whatever names they print or report") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        module leaf(input logic clk);
          logic a = 0, b = 0;
          initial begin
            $display("%m");
            $error("plain");
            assert (a) else $error("checked");
          end
          ap: assert property (@(posedge clk) a |=> b);
        endmodule
        module top;
          logic clk = 0;
          leaf u1(clk);
          leaf u2(clk);
        endmodule
    )");
    const Result   r      = s.run(std::format("run --stat=units \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(r.out == "top.u1\ntop.u2\n");
    CHECK(contains(r.err, "top.u1 at 0 s: plain"));
    CHECK(contains(r.err, "top.u2 at 0 s: plain"));
    CHECK(contains(r.err, "top.u1 at 0 s: checked"));
    CHECK(contains(r.err, "top.u2 at 0 s: checked"));
    CHECK(split_specializations(r.err) == 0);
}

// A covergroup is built per instance, but its type says nothing of the instance:
// the prefix the report names the instance by is read when the group is built, so
// the instances of a module that builds one still share a unit.
TEST_CASE("cli: instances of one module share a unit when each builds a covergroup") {
    const Scratch  s;
    const fs::path report = s.path("coverage.txt");
    const auto     run    = [&](std::string_view module_body) {
        const fs::path design = s.write("design.sv", std::format(R"(
            module leaf;
              bit [1:0] v = 0;
              covergroup cg; option.per_instance = 1; coverpoint v; endgroup
              {}
            endmodule
            module top;
              leaf u1();
              leaf u2();
            endmodule
        )",
                                                                 module_body));
        return s.run(std::format("run --stat=units --coverage \"{}\" \"{}\"", report.string(), design.string()));
    };
    const auto named = [&](std::string_view instance) {
        return contains(clotho::test::detail::read_file(report), std::format("instance {} ", instance));
    };
    SUBCASE("built by a procedure") {
        const Result r = run("cg c; initial begin c = new; c.sample(); end");
        CHECK(r.code == 0);
        CHECK(split_specializations(r.err) == 0);
        CHECK(named("top.u1.cg"));
        CHECK(named("top.u2.cg"));
    }
    SUBCASE("built by a declaration initializer") {
        const Result r = run("cg c = new; initial c.sample();");
        CHECK(r.code == 0);
        CHECK(split_specializations(r.err) == 0);
        CHECK(named("top.u1.cg"));
        CHECK(named("top.u2.cg"));
    }
}

// A declaration initializer is part of its own instance, so a covergroup it builds
// (with a coverage event, whose process lives in that instance too) and the
// instance's %m, assertion banner and covergroup name all read that instance's own
// path, with the instances still sharing one unit. Expected output is main's.
TEST_CASE("cli: per-instance initializers keep %m, assertion banners and covergroup names per instance") {
    const Scratch  s;
    const fs::path report = s.path("coverage.txt");
    const fs::path design = s.write("design.sv", R"(
        module leaf(input bit clk);
          bit [1:0] v = 0;
          covergroup cg @(posedge clk); option.per_instance = 1; coverpoint v; endgroup
          cg c = new;
          always @(negedge clk) v <= v + 1;
          a: assert property (@(posedge clk) v != 2'd3) else $error("v hit 3");
          initial $display("%m up");
        endmodule
        module top;
          bit clk = 0;
          leaf u1(clk);
          leaf u2(clk);
          initial begin repeat (10) #1 clk = ~clk; $finish; end
        endmodule
    )");
    const Result   r = s.run(
      std::format("run --stat=units --coverage \"{}\" \"{}\"", report.string(), design.string()));
    CHECK(r.code == 0);
    CHECK(split_specializations(r.err) == 0);
    CHECK(contains(r.out, "top.u1 up\n"));
    CHECK(contains(r.out, "top.u2 up\n"));
    CHECK(contains(r.err, "ERROR: "));
    CHECK(contains(r.err, ": top.u1.a at 7 s: v hit 3\n"));
    CHECK(contains(r.err, ": top.u2.a at 7 s: v hit 3\n"));
    const std::string cov = clotho::test::detail::read_file(report);
    CHECK(contains(cov, "instance top.u1.cg  coverage 100.00%"));
    CHECK(contains(cov, "instance top.u2.cg  coverage 100.00%"));
}

// Declaration initializers run in the order the elaboration walks the hierarchy
// (LRM 6.8 leaves it open; this is the order designs have always seen): a parent's
// initializers declared before a child instance first, the child's next, the
// parent's later ones after, whichever instance an initializer reads. Each
// instance's initializers are part of that instance, so the two `mid` instances
// still share one unit.
TEST_CASE("cli: declaration initializers run in elaboration order across instances") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(
        package p;
          int n = 0;
          function int next(string who); $display("init %s n=%0d", who, n); n++; return n; endfunction
        endpackage
        module leaf; int id = p::next($sformatf("%m")); endmodule
        module mid; int x = p::next("mid.x"); leaf l1(); int y = p::next("mid.y"); leaf l2(); endmodule
        module top;
          int t0 = p::next("top.t0"); mid m1(); int t1 = p::next("top.t1"); mid m2();
          int early = m1.l1.id + 100;
          int late  = m2.l2.id + 100;
          initial $display("early=%0d late=%0d", early, late);
        endmodule
    )");
    const Result   r = s.run(std::format("run --stat=units \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(split_specializations(r.err) == 0);
    CHECK(r.out == "init top.t0 n=0\ninit mid.x n=1\ninit top.m1.l1 n=2\ninit mid.y n=3\ninit top.m1.l2 n=4\n"
                   "init top.t1 n=5\ninit mid.x n=6\ninit top.m2.l1 n=7\ninit mid.y n=8\ninit top.m2.l2 n=9\n"
                   "early=103 late=110\n");
}

// A covergroup type a package declares belongs to no instance: every instance that
// builds it refers to the package's type, so the instances of a module that does
// still share one unit, and the report names each by the instance that built it.
TEST_CASE("cli: instances of one module share a unit when each builds a package's covergroup") {
    const Scratch  s;
    const fs::path report = s.path("coverage.txt");
    const fs::path design = s.write("design.sv", R"(
        package p;
          bit [1:0] pv = 0;
          covergroup pcg; option.per_instance = 1; coverpoint pv; endgroup
        endpackage
        module leaf(input bit [1:0] hit);
          import p::*;
          pcg lc = new;
          initial begin #1 pv = hit; lc.sample(); end
        endmodule
        module top;
          leaf u1(2'd1);
          leaf u2(2'd2);
        endmodule
    )");
    const Result   r = s.run(std::format("run --stat=units --coverage \"{}\" \"{}\"", report.string(), design.string()));
    CHECK(r.code == 0);
    CHECK(split_specializations(r.err) == 0);
    const std::string cov = clotho::test::detail::read_file(report);
    CHECK(contains(cov, "instance top.u1.pcg "));
    CHECK(contains(cov, "instance top.u2.pcg_1 "));
}

TEST_CASE("cli: --sanitize=divzero reports a 2-state divide by zero and leaves the result alone") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(module m;
  int a, b, q, r;
  integer ia, ib;
  initial begin
    a = 7; b = 0;
    q = a / b;
    r = a % b;
    $display("%0d %0d", q, r);
    ia = 7; ib = 0;
    $display("%0d", ia / ib);
    b = 2;
    $display("%0d", a / b);
  end
endmodule
)");
    SUBCASE("on: a located report for each of the two operations, the same output") {
        const Result r = s.run(std::format("run --sanitize=divzero \"{}\"", design.string()));
        CHECK(r.code == 0);
        CHECK(r.out == "0 0\nx\n3\n");
        CHECK(contains(r.err, "warning: division by zero in a 2-state operation"));
        CHECK(contains(r.err, "design.sv:6:"));
        CHECK(contains(r.err, "design.sv:7:"));
        // The 4-state divide shows its x in the result; it is not reported.
        CHECK_FALSE(contains(r.err, "design.sv:10:"));
        CHECK_FALSE(contains(r.err, "design.sv:12:"));
    }
    SUBCASE("off: the same output and no report") {
        const Result r = s.run(std::format("run \"{}\"", design.string()));
        CHECK(r.code == 0);
        CHECK(r.out == "0 0\nx\n3\n");
        CHECK_FALSE(contains(r.err, "division by zero"));
    }
    SUBCASE("off: no code for it; on: a call to the report") {
        const Result off = s.run(std::format("build --emit=llvm -o - \"{}\"", design.string()));
        const Result on  = s.run(std::format("build --emit=llvm --sanitize=divzero -o - \"{}\"", design.string()));
        CHECK(off.code == 0);
        CHECK(on.code == 0);
        CHECK_FALSE(contains(off.out, "rt_divzero_report"));
        CHECK(contains(on.out, "rt_divzero_report"));
    }
}

// LRM 7.10.1: writing to Q[$+1] is legal and an index beyond it is invalid, so
// `--sanitize=bounds` reports the second and not the first.
TEST_CASE("cli: --sanitize=bounds reports a queue write past $+1 and not the write at $+1") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(module m;
  int q[$];
  initial begin
    q[$+1] = 1;
    q[q.size()+1] = 2;
    $display("%0d", q.size());
  end
endmodule
)");
    const Result   r      = s.run(std::format("run --sanitize=bounds \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(r.out == "1\n");
    CHECK(contains(r.err, "warning: index out of bounds"));
    CHECK(contains(r.err, "design.sv:5:"));
    CHECK_FALSE(contains(r.err, "design.sv:4:"));
}

// --gc-heap-max is a ceiling the run enforces: objects the design still holds after
// an emergency collection stop it at the allocation that does not fit, and the report
// names that statement. The same design without the ceiling completes.
TEST_CASE("cli: --gc-heap-max stops a design whose live objects do not fit, at the allocation") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(module top;
  class C; int a; int b; endclass
  C q[$];
  initial begin
    for (int i = 0; i < 1000000; i++) begin
      automatic C x = new();
      q.push_back(x);
    end
    $display("done %0d", q.size());
  end
endmodule
)");
    const Result   capped = s.run(std::format("run --gc-heap-max=8388608 \"{}\"", design.string()));
    CHECK(capped.code == 1);
    CHECK(capped.out.empty());
    CHECK(contains(capped.err, "fatal: the class heap would pass --gc-heap-max (8388608 bytes)"));
    CHECK(contains(capped.err, "design.sv:6"));
    const Result free_run = s.run(std::format("run \"{}\"", design.string()));
    CHECK(free_run.code == 0);
    CHECK(free_run.out == "done 1000000\n");
}

// Function f_i calls the two before it, so about 1.6^i paths lead from it to the functions that
// write `x`. The work and the memory must follow the functions, not the paths: with 36 functions,
// a list of writes with one entry per path takes hundreds of megabytes.
TEST_CASE("cli: compiling takes no more memory for more paths through the same calls") {
    const Scratch s;
    const auto    peak_kb = [&](int functions) {
        std::string src = "module t;\n int x;\n function void f0(); x++; endfunction\n"
                          " function void f1(); x++; endfunction\n";
        for (int i = 2; i < functions; ++i) {
            src +=
              std::format(" function void f{}(); if (x < 0) f{}(); if (x < 0) f{}(); endfunction\n", i, i - 1, i - 2);
        }
        src += std::format(" initial begin f{}(); $finish(2); end\n initial #1 x = 2;\nendmodule\n", functions - 1);
        const fs::path design = s.write("t.sv", src);
        const Result   r      = s.run(std::format("run \"{}\"", design.string()));
        CAPTURE(r.err);
        const size_t at = r.err.find("Memory: ");
        REQUIRE(at != std::string::npos);
        return std::stoull(r.err.substr(at + 8));
    };
    CHECK(peak_kb(36) < peak_kb(4) + 100 * 1024);
}

// uvm_pkg is the design the specialization names came from: a registry class per
// registered class, each naming the next with the enclosing generic's parameters.
// The sources are not in this tree; CLOTHO_UVM_SRC names a directory holding
// `uvm_pkg.sv` and `uvm_macros.svh` (sv-tests' third_party/tests/uvm/src), and the
// case is skipped without it.
TEST_CASE("cli: uvm_pkg flattens" * doctest::skip(std::getenv("CLOTHO_UVM_SRC") == nullptr)) {
    const Scratch  s;
    const fs::path src(std::getenv("CLOTHO_UVM_SRC"));
    const fs::path design = s.write("top.sv", R"(`include "uvm_macros.svh"
import uvm_pkg::*;
module top;
  initial $display("hi");
endmodule
)");
    const Result   r = s.run(std::format("lint -I\"{0}\" \"{0}/uvm_pkg.sv\" \"{1}\"", src.string(), design.string()));
    CHECK(r.code == 0);
    CHECK_FALSE(contains(r.err, "flatten:"));
}
// LRM 11.11: the member `-T min|typ|max` selects (default typ) replaces each
// min:typ:max expression, operand by operand, in a delay and in a plain expression.
TEST_CASE("cli: -T selects the member of a min:typ:max expression") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(`timescale 1ns/1ns
module t;
  int y;
  initial begin
    y = (1:2:3) + (10:20:30);
    $display("y=%0d", y);
    #(10:20:30) $display("A t=%0d", $time);
    #(1:2:3) $display("B t=%0d", $time);
    #((4:5:6) + 1) $display("C t=%0d", $time);
  end
endmodule
)");
    const std::pair<std::string_view, std::string_view> want[] = {
        { "", "y=22\nA t=20\nB t=22\nC t=28\n" },
        { "-T typ ", "y=22\nA t=20\nB t=22\nC t=28\n" },
        { "-T min ", "y=11\nA t=10\nB t=11\nC t=16\n" },
        { "-T max ", "y=33\nA t=30\nB t=33\nC t=40\n" },
    };
    for (const auto& [flag, out] : want) {
        CAPTURE(flag);
        const Result r = s.run(std::format("run {}\"{}\"", flag, design.string()));
        CHECK(r.code == 0);
        CHECK(r.out == out);
    }
}

// LRM 3.14.3: a `timescale that no element follows is in the design all the same, and sets the global
// precision. This one is the last text of the file, so only the end-of-file trivia holds it. The
// process reads the file; an in-memory source does not show that directive.
TEST_CASE("cli: a timescale after the last element sets the global precision (LRM 3.14.3)") {
    const Scratch  s;
    const fs::path design = s.write("design.sv", R"(`timescale 1ns / 1ns
module t;
  initial #1 $display("%0t", $time);
endmodule
`timescale 1ns / 1ps
)");
    const Result   r      = s.run(std::format("run \"{}\"", design.string()));
    CHECK(r.code == 0);
    CHECK(r.out == "1000\n");
}
#endif // !defined(_WIN32)
