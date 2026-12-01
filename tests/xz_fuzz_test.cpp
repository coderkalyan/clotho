// Generated designs that put x and z where the value sweep has to see them, run with
// the x/z audit on (SimulationConfig::xz_audit; docs/design/never-x-inference.md).
// The audit is the oracle: a value the sweep claims free of x or z that holds one
// ends the run as an internal error, so a design that ends any other way than
// cleanly fails the case and prints the design.
//
// Every design mixes the sources of x and z the sweep seeds (x and z literals,
// uninitialized variables and frame locals, a return variable or an output formal
// some path leaves unassigned, out-of-range and x-indexed selects, divide by zero,
// $clog2, a struct whose member default initializes only its member, a write through
// a virtual interface, nets with no driver, contending drivers and tri-state
// drivers) with the operators that carry, absorb and convert them, into signals some
// of which a declaration initializes (the only ones the sweep can prove clean).
//
// Deterministic: design k comes from seed k. CLOTHO_XZ_FUZZ_DESIGNS sets how many
// run (default 24), CLOTHO_XZ_FUZZ_FIRST the first seed, so a longer campaign or a
// replay of one seed needs no rebuild. In a build without the audit the designs
// still run and must still end cleanly, which then checks nothing about the sweep.

#include <doctest/doctest.h>

#include <cstdlib>
#include <format>
#include <random>
#include <string>
#include <vector>

#include "Subprocess.h"

using namespace clotho;

namespace {

uint32_t env_count(const char* name, uint32_t fallback) {
    const char* v = std::getenv(name);
    return v != nullptr && *v != '\0' ? static_cast<uint32_t>(std::strtoul(v, nullptr, 10)) : fallback;
}

class Gen {
public:
    explicit Gen(uint32_t seed)
      : rng_(seed) {}

    std::string design() {
        // Signals: some initialized whole by their declaration (clean candidates),
        // some not (power-on x), some 2-state (never x by type).
        const uint32_t nsig = pick(6, 12);
        for (uint32_t k = 0; k < nsig; ++k) {
            Sig s{ std::format("s{}", k), widths_[pick(0, static_cast<uint32_t>(widths_.size()) - 1)], 0 };
            s.kind = pick(0, 9);
            sigs_.push_back(s);
        }
        std::string out = "typedef struct { logic [3:0] a = 4'd1; logic [3:0] b; } st_t;\n"
                          "interface ifc;\n  logic [7:0] v = 8'd0;\nendinterface\n"
                          "module top;\n";
        for (const Sig& s : sigs_) {
            const uint32_t init = pick(0, 200) & (s.width >= 8 ? 0xffu : (1u << s.width) - 1);
            if (s.kind <= 5) {
                out += std::format("  logic [{}:0] {} = {}'d{};\n", s.width - 1, s.name, s.width, init);
            } else if (s.kind <= 7) {
                out += std::format("  logic [{}:0] {};\n", s.width - 1, s.name);
            } else {
                out += std::format("  bit [{}:0] {} = {}'d{};\n", s.width - 1, s.name, s.width, init);
            }
        }
        out += "  st_t st;\n  ifc inst();\n  virtual ifc vi;\n";
        out += "  int i0 = " + std::to_string(pick(0, 20)) + ";\n";
        // Nets: one driven by an expression, one with no driver (z), one with two
        // drivers (contention), one tri-state driver. A net's driver reads no net
        // (no combinational loop) and no virtual interface (LRM 25.9 bans it in a
        // continuous assignment).
        in_net_ = true;
        out += std::format("  wire [7:0] n0 = {};\n", expr(2));
        out += "  wire [7:0] n1;\n";
        out += std::format("  wire [7:0] n2;\n  assign n2 = {};\n  assign n2 = {};\n", expr(1), expr(1));
        out += std::format("  wire [7:0] n3 = {} ? {} : 8'bz;\n", expr(1), expr(1));
        in_net_ = false;
        // Subroutines whose result or output may stay at its power-on x.
        out += std::format("  function automatic logic [7:0] f0(input logic [7:0] a, input bit c);\n"
                           "    logic [7:0] t;\n"
                           "    if (c) f0 = a {} t;\n"
                           "    else if (a[{}]) f0 = a;\n"
                           "  endfunction\n",
                           binop(),
                           pick(0, 7));
        out += std::format("  function automatic logic [7:0] f1(input logic [7:0] a);\n"
                           "    logic [7:0] t = a {} 8'd{};\n"
                           "    f1 = t;\n"
                           "  endfunction\n",
                           binop(),
                           pick(0, 255));
        out += "  task automatic t0(input logic [7:0] a, output logic [7:0] o);\n"
               "    if (a[0]) o = a;\n"
               "  endtask\n";
        out += "  initial begin\n    vi = inst;\n";
        const uint32_t nstmt = pick(8, 20);
        for (uint32_t k = 0; k < nstmt; ++k) {
            out += "    " + stmt() + "\n";
        }
        out += "    #1;\n";
        for (const Sig& s : sigs_) {
            out += std::format("    $display(\"{} %b\", {});\n", s.name, s.name);
        }
        out += "    $display(\"n %b %b %b %b\", n0, n1, n2, n3);\n";
        out += "    $display(\"st %b %b iv %b\", st.a, st.b, inst.v);\n";
        out += "  end\nendmodule\n";
        return out;
    }

private:
    struct Sig {
        std::string name;
        uint32_t    width = 1;
        uint32_t    kind  = 0;
    };

    uint32_t pick(uint32_t lo, uint32_t hi) {
        return std::uniform_int_distribution<uint32_t>(lo, hi)(rng_);
    }

    const Sig& any_sig() {
        return sigs_[pick(0, static_cast<uint32_t>(sigs_.size()) - 1)];
    }

    const char* binop() {
        static constexpr const char* ops[] = { "+", "-", "*", "/", "%", "&", "|", "^", "~^", "<<", ">>", ">>>" };
        return ops[pick(0, std::size(ops) - 1)];
    }

    std::string literal() {
        switch (pick(0, 5)) {
            case 0:
                return "8'bx";
            case 1:
                return "8'bz";
            case 2:
                return "4'b1x0z";
            default:
                return std::format("8'd{}", pick(0, 255));
        }
    }

    std::string leaf() {
        const Sig& s = any_sig();
        switch (pick(0, in_net_ ? 7 : 13)) {
            case 0:
                return literal();
            case 1:
                // Out of range whenever i0 reaches past the vector.
                return std::format("{}[i0]", s.name);
            case 2:
                return std::format("{}[{}]", s.name, any_sig().name);
            case 3:
                return std::format("{}[i0 +: 2]", s.name);
            case 4:
                return std::format("f0({}, {})", s.name, pick(0, 1));
            case 5:
                return std::format("f1({})", s.name);
            case 6:
                return std::format("$clog2({})", s.name);
            case 7:
                return pick(0, 1) == 0 ? "st.b" : "st.a";
            case 8:
                return pick(0, 1) == 0 ? "inst.v" : "vi.v";
            case 9:
                return std::format("n{}", pick(0, 3));
            default:
                return s.name;
        }
    }

    std::string expr(uint32_t depth) {
        if (depth == 0) {
            return leaf();
        }
        switch (pick(0, 9)) {
            case 0:
                return std::format("({} ? {} : {})", expr(depth - 1), expr(depth - 1), expr(depth - 1));
            case 1:
                return std::format("{{{}, {}}}", expr(depth - 1), expr(depth - 1));
            case 2:
                return std::format("{{2{{{}}}}}", expr(depth - 1));
            case 3: {
                static constexpr const char* un[] = { "~", "!", "&", "|", "^", "-" };
                return std::format("({}{})", un[pick(0, std::size(un) - 1)], expr(depth - 1));
            }
            case 4: {
                static constexpr const char* cmp[] = { "==", "!=", "<", ">=", "===", "!==", "==?", "&&", "||" };
                return std::format("({} {} {})", expr(depth - 1), cmp[pick(0, std::size(cmp) - 1)], expr(depth - 1));
            }
            case 5:
                return std::format("$countones({})", expr(depth - 1));
            case 6:
                return std::format("$isunknown({})", expr(depth - 1));
            default:
                return std::format("({} {} {})", expr(depth - 1), binop(), expr(depth - 1));
        }
    }

    std::string stmt() {
        const Sig& dst = any_sig();
        switch (pick(0, 11)) {
            case 0:
                return std::format("t0({}, {});", expr(1), dst.name);
            case 1:
                return std::format("vi.v = {};", expr(1));
            case 2:
                return std::format("if ({}) {} = {}; else {} = {};", expr(1), dst.name, expr(2), dst.name, expr(1));
            case 3:
                return std::format("{}[{}] = {};", dst.name, pick(0, dst.width - 1), expr(1));
            case 4:
                return std::format("{} = {} / {};", dst.name, expr(1), any_sig().name);
            case 5:
                return std::format("i0 = {};", expr(1));
            default:
                return std::format("{} = {};", dst.name, expr(pick(0, 3)));
        }
    }

    std::mt19937          rng_;
    std::vector<Sig>      sigs_;
    std::vector<uint32_t> widths_{ 1, 3, 4, 8, 13, 32, 65 };
    bool                  in_net_ = false;
};

} // namespace

TEST_CASE("x/z fuzz: generated designs keep every claim of the value sweep") {
    const uint32_t first = env_count("CLOTHO_XZ_FUZZ_FIRST", 0);
    const uint32_t count = env_count("CLOTHO_XZ_FUZZ_DESIGNS", 24);
    for (uint32_t seed = first; seed < first + count; ++seed) {
        const std::string     src = Gen(seed).design();
        const test::DesignRun run = test::run_design_captured(src);
        INFO("seed ", seed, "\n", src, "\nstderr:\n", run.err);
        CHECK(test::design_exit_code(run) == 0);
    }
}
