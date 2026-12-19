// The differential corpus (tests/corpus/README.md): whole designs whose expected
// output is Icarus Verilog's, committed beside them. Each case is simulated by the
// real `clotho` under `run` and as a `build` executable, in a copy of its directory,
// and both must print, exit and dump a waveform as Icarus did. Oracle: Icarus
// Verilog (docs/VERIFICATION.md).

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <toml++/toml.hpp>

#include "Subprocess.h"
#include "Vcd.h"

#if !defined(_WIN32)
#include <sys/wait.h>
#endif

namespace corpus_test {

namespace fs  = std::filesystem;
namespace vcd = clotho::test::vcd;

// A case.toml. The keys are those regenerate.py knows; any other is an error, so a
// misspelt setting cannot silently go missing from one tool's run.
struct Case {
    fs::path                 dir;
    std::string              name;
    std::vector<std::string> files;
    std::vector<std::string> top;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::vector<std::string> plusargs;
    // Options only clotho takes, such as an opt-in a design needs.
    std::vector<std::string> clotho_args;
    std::string              fetch;
    std::string              probe;
    // The VCD file the design writes, compared with Icarus's (Vcd.h); empty when the
    // case dumps none. `unmatched` names signals only one simulator dumps, and
    // `scheduling_dependent` signals whose values an order the LRM leaves open
    // decides (4.7), each kept with its reason.
    std::string                        vcd;
    std::map<std::string, std::string> unmatched;
    std::map<std::string, std::string> scheduling_dependent;
};

std::vector<std::string> strings(const toml::table& t, std::string_view key, const fs::path& file) {
    std::vector<std::string> out;
    const toml::node*        node = t.get(key);
    if (node == nullptr) {
        return out;
    }
    const toml::array* array = node->as_array();
    if (array == nullptr) {
        FAIL(file.string(), ": `", key, "` must be an array of strings");
    }
    for (const toml::node& item : *array) {
        const auto value = item.value<std::string>();
        if (!value) {
            FAIL(file.string(), ": `", key, "` must be an array of strings");
        }
        out.push_back(*value);
    }
    return out;
}

std::string string(const toml::table& t, std::string_view key, const fs::path& file) {
    const toml::node* node = t.get(key);
    if (node == nullptr) {
        return {};
    }
    const auto value = node->value<std::string>();
    if (!value) {
        FAIL(file.string(), ": `", key, "` must be a string");
    }
    return *value;
}

Case load(const fs::path& dir) {
    const fs::path file = dir / "case.toml";
    toml::table    t;
    try {
        t = toml::parse_file(file.string());
    } catch (const toml::parse_error& e) {
        FAIL(file.string(), ": ", e.description());
    }
    constexpr std::string_view known[] = { "description", "files", "top",   "include_dirs", "defines",
                                           "plusargs",    "fetch", "probe", "vcd",          "clotho_args" };
    for (const auto& [key, value] : t) {
        if (std::find(std::begin(known), std::end(known), key.str()) == std::end(known)) {
            FAIL(file.string(), ": unknown key `", key.str(), "`");
        }
    }
    Case c;
    c.dir          = dir;
    c.name         = dir.parent_path().filename().string() + "/" + dir.filename().string();
    c.files        = strings(t, "files", file);
    c.top          = strings(t, "top", file);
    c.include_dirs = strings(t, "include_dirs", file);
    c.defines      = strings(t, "defines", file);
    c.plusargs     = strings(t, "plusargs", file);
    c.clotho_args  = strings(t, "clotho_args", file);
    c.fetch        = string(t, "fetch", file);
    c.probe        = string(t, "probe", file);
    if (c.files.empty()) {
        FAIL(file.string(), ": `files` is required");
    }
    if (const toml::node* vcd = t.get("vcd"); vcd != nullptr) {
        const toml::table* v = vcd->as_table();
        if (v == nullptr) {
            FAIL(file.string(), ": `vcd` must be a table");
        }
        for (const auto& [key, value] : *v) {
            if (key.str() != "file" && key.str() != "unmatched" && key.str() != "scheduling_dependent") {
                FAIL(file.string(), ": unknown key `vcd.", key.str(), "`");
            }
        }
        c.vcd = string(*v, "file", file);
        if (c.vcd.empty()) {
            FAIL(file.string(), ": `vcd.file` is required");
        }
        for (const auto& [key, into] :
             { std::pair{ "unmatched", &c.unmatched }, std::pair{ "scheduling_dependent", &c.scheduling_dependent } }) {
            const toml::node* u = v->get(key);
            if (u == nullptr) {
                continue;
            }
            const toml::table* table = u->as_table();
            if (table == nullptr) {
                FAIL(file.string(), ": `vcd.", std::string(key), "` must be a table of signal = reason");
            }
            for (const auto& [signal, reason] : *table) {
                const auto why = reason.value<std::string>();
                if (!why || why->empty()) {
                    FAIL(file.string(), ": `vcd.", std::string(key), "` entry `", signal.str(), "` needs a reason");
                }
                into->emplace(std::string(signal.str()), *why);
            }
        }
    }
    return c;
}

// The corpus roots: tests/corpus and the CLOTHO_CORPUS_DIRS list, joined by `|` at
// configure time.
std::vector<fs::path> roots() {
    std::vector<fs::path>  out;
    const std::string_view all = CLOTHO_CORPUS_ROOTS;
    for (size_t at = 0; at <= all.size();) {
        const size_t end = std::min(all.find('|', at), all.size());
        if (end > at) {
            out.emplace_back(all.substr(at, end - at));
        }
        at = end + 1;
    }
    return out;
}

std::vector<fs::path> case_dirs() {
    if (const char* only = std::getenv("CLOTHO_CORPUS_CASE"); only != nullptr && *only != '\0') {
        return { fs::path(only) };
    }
    std::vector<fs::path> out;
    for (const fs::path& root : roots()) {
        std::vector<fs::path> here;
        for (const fs::directory_entry& entry : fs::directory_iterator(root)) {
            if (entry.is_directory() && fs::exists(entry.path() / "case.toml")) {
                here.push_back(entry.path());
            }
        }
        std::sort(here.begin(), here.end());
        out.insert(out.end(), here.begin(), here.end());
    }
    return out;
}

std::string quote(const std::string& s) {
    return "\"" + s + "\"";
}

// The design's sources and options, as `clotho run` and `clotho build` take them.
// Source files and include directories resolve against the case directory itself,
// not the copy the design runs in, so a case may use sources another case or a
// benchmark fetched (`../../perf/cases/picorv32/src/picorv32.v`).
std::string source_args(const Case& c) {
    std::string args;
    for (const std::string& arg : c.clotho_args) {
        args += " " + quote(arg);
    }
    for (const std::string& top : c.top) {
        args += " --top " + quote(top);
    }
    for (const std::string& dir : c.include_dirs) {
        args += " -I " + quote((c.dir / dir).lexically_normal().string());
    }
    for (const std::string& define : c.defines) {
        args += " -D " + quote(define);
    }
    for (const std::string& file : c.files) {
        args += " " + quote((c.dir / file).lexically_normal().string());
    }
    return args;
}

std::string plusarg_args(const Case& c) {
    std::string args;
    for (const std::string& plusarg : c.plusargs) {
        args += " " + quote(plusarg);
    }
    return args;
}

struct Outcome {
    std::string stdout_text;
    std::string stderr_text;
    int         status = -1;
};

// Runs `command` with `dir` as the working directory, capturing both streams.
Outcome run_in(const fs::path& dir, const std::string& command, const fs::path& scratch, std::string_view tag) {
    const fs::path out = scratch / (std::string(tag) + ".out");
    const fs::path err = scratch / (std::string(tag) + ".err");
#if defined(_WIN32)
    // cmd.exe: `cd /d` changes the drive too, and a command line that starts and ends
    // with a quote loses that pair, hence the outer one.
    const std::string line = "\"cd /d " + quote(dir.string()) + " && " + command + " > " + quote(out.string()) +
                             " 2> " + quote(err.string()) + "\"";
#else
    const std::string line =
      "cd " + quote(dir.string()) + " && " + command + " > " + quote(out.string()) + " 2> " + quote(err.string());
#endif
    std::fflush(stdout);
    const int raw = std::system(line.c_str());
    Outcome   o;
#if defined(_WIN32)
    o.status = raw;
#else
    o.status = WIFEXITED(raw) ? WEXITSTATUS(raw) : -1;
#endif
    o.stdout_text = clotho::test::detail::read_file(out);
    o.stderr_text = clotho::test::detail::read_file(err);
#if defined(_WIN32)
    // A redirected stdout is in text mode on Windows, which writes each \n as \r\n;
    // the expected output is Icarus's on Linux.
    std::string unix;
    unix.reserve(o.stdout_text.size());
    for (size_t i = 0; i < o.stdout_text.size(); ++i) {
        if (!(o.stdout_text[i] == '\r' && i + 1 < o.stdout_text.size() && o.stdout_text[i + 1] == '\n')) {
            unix += o.stdout_text[i];
        }
    }
    o.stdout_text = std::move(unix);
#endif
    return o;
}

// A copy of the case directory to run in, so what the design writes stays out of the
// source tree and the two runs cannot see each other's files.
fs::path copy_case(const Case& c, const fs::path& scratch, std::string_view tag) {
    const fs::path to = scratch / tag;
    fs::create_directories(to);
    for (auto it = fs::recursive_directory_iterator(c.dir); it != fs::recursive_directory_iterator(); ++it) {
        const fs::path name = it->path().filename();
        if (it.depth() == 0 && name == "expected") {
            it.disable_recursion_pending();
            continue;
        }
        if (name == ".git") {
            it.disable_recursion_pending();
            continue;
        }
        const fs::path target = to / fs::relative(it->path(), c.dir);
        if (it->is_directory()) {
            fs::create_directories(target);
        } else {
            fs::copy_file(it->path(), target);
        }
    }
    return to;
}

// The first line where `got` and `want` differ, both lines shown, or empty when equal.
std::string first_difference(std::string_view got, std::string_view want) {
    if (got == want) {
        return {};
    }
    size_t line = 1;
    size_t at   = 0;
    for (;;) {
        const size_t           got_end  = std::min(got.find('\n', at), got.size());
        const size_t           want_end = std::min(want.find('\n', at), want.size());
        const std::string_view g        = at <= got.size() ? got.substr(at, got_end - at) : std::string_view{};
        const std::string_view w        = at <= want.size() ? want.substr(at, want_end - at) : std::string_view{};
        if (g != w || got_end != want_end) {
            return std::format("line {}:\n  clotho: {}\n  icarus: {}",
                               line,
                               at < got.size() ? g : "<end of output>",
                               at < want.size() ? w : "<end of output>");
        }
        at = got_end + 1;
        ++line;
    }
}

struct Expected {
    std::string                  stdout_text;
    int                          status = 0;
    std::optional<vcd::Waveform> wave;
};

// Checks one simulation of `c`, which ran in `ran_in`, against Icarus's results.
void check_outcome(const Case&        c,
                   std::string_view   how,
                   const Outcome&     got,
                   const fs::path&    ran_in,
                   const Expected&    want,
                   const std::string& replay) {
    INFO("case ", c.name, ", ", how, "; replay: ", replay);
    INFO("stderr:\n", got.stderr_text);
    CHECK_MESSAGE(got.status == want.status, "exit status ", got.status, ", expected ", want.status);
    const std::string diff = first_difference(got.stdout_text, want.stdout_text);
    CHECK_MESSAGE(diff.empty(), "stdout differs at ", diff);
    if (!want.wave) {
        return;
    }
    const fs::path dumped = ran_in / c.vcd;
    if (!fs::exists(dumped)) {
        FAIL_CHECK(c.vcd, " was not written");
        return;
    }
    std::set<std::string> unmatched;
    for (const auto& [signal, reason] : c.unmatched) {
        unmatched.insert(signal);
    }
    std::set<std::string> scheduling_dependent;
    for (const auto& [signal, reason] : c.scheduling_dependent) {
        scheduling_dependent.insert(signal);
    }
    try {
        const std::string waves = vcd::compare(
          vcd::parse(clotho::test::detail::read_file(dumped)), *want.wave, unmatched, scheduling_dependent);
        CHECK_MESSAGE(waves.empty(), c.vcd, " differs: ", waves);
    } catch (const std::exception& e) {
        FAIL_CHECK("cannot read clotho's ", c.vcd, ": ", std::string(e.what()));
    }
}

void run_case(const fs::path& dir) {
    const Case c = load(dir);
    if (!c.probe.empty() && !fs::exists(c.dir / c.probe)) {
        const bool        required = std::getenv("CLOTHO_CORPUS_REQUIRE_SOURCES") != nullptr;
        const std::string why      = std::format("{}: {} is missing; run {} first",
                                                 c.name,
                                                 c.probe,
                                                 c.fetch.empty() ? "its fetch script" : (c.dir / c.fetch).string());
        if (required) {
            FAIL(why);
        }
        MESSAGE("skipped ", why);
        return;
    }

    const fs::path expected = c.dir / "expected";
    REQUIRE_MESSAGE(fs::exists(expected / "stdout"), c.name, ": no expected/stdout; run tests/corpus/regenerate.py");
    Expected want;
    want.stdout_text = clotho::test::detail::read_file(expected / "stdout");
    want.status      = std::stoi(clotho::test::detail::read_file(expected / "status"));
    if (!c.vcd.empty()) {
        const fs::path wave = expected / fs::path(c.vcd).filename();
        REQUIRE_MESSAGE(
          fs::exists(wave), c.name, ": no expected/", wave.filename().string(), "; run tests/corpus/regenerate.py");
        want.wave = vcd::parse(clotho::test::detail::read_file(wave));
    }

    const fs::path scratch = fs::temp_directory_path() / clotho::test::detail::unique_stem();
    fs::create_directories(scratch);

    const std::string sources = source_args(c);
    const fs::path    run_dir = copy_case(c, scratch, "run");
    check_outcome(c,
                  "clotho run",
                  run_in(run_dir, quote(CLOTHO_EXE) + " run" + sources + plusarg_args(c), scratch, "run"),
                  run_dir,
                  want,
                  "cd " + c.dir.string() + " && clotho run" + sources + plusarg_args(c));

    const fs::path    build_dir = copy_case(c, scratch, "build");
    const fs::path    exe       = scratch / ("design" + std::string(CLOTHO_EXE_SUFFIX));
    const std::string build_cmd = quote(CLOTHO_EXE) + " build -o " + quote(exe.string()) + sources;
    const Outcome     built     = run_in(build_dir, build_cmd, scratch, "build");
    if (built.status != 0) {
        FAIL_CHECK("case ", c.name, ": clotho build failed (status ", built.status, "):\n", built.stderr_text);
    } else {
        check_outcome(c,
                      "clotho build",
                      run_in(build_dir, quote(exe.string()) + plusarg_args(c), scratch, "exe"),
                      build_dir,
                      want,
                      "cd " + c.dir.string() + " && clotho build -o design" + sources + " && ./design" +
                        plusarg_args(c));
    }

    std::error_code ec;
    fs::remove_all(scratch, ec);
}

TEST_CASE("corpus: each case simulates as Icarus Verilog does") {
    const std::vector<fs::path> dirs = case_dirs();
    REQUIRE_FALSE(dirs.empty());
    for (const fs::path& dir : dirs) {
        run_case(dir);
    }
}

} // namespace corpus_test
