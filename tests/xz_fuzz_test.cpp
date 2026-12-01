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
// Each design also enables, at random, further constructs that route x and z:
// force/release and assign/deassign of variables and nets across delays, gate
// primitives on bits of signals that may hold x or z, a second interface instance
// whose function and task write the interface variable through a virtual interface
// handle that points at either instance, automatic subroutines whose inout and ref
// formals stay untouched or take x, z or clean values, fork blocks (join and
// join_none) that write signals, a fixed unpacked array (some initialized whole by
// its declaration) read with constant and runtime indices, a queue read in and out
// of range, a child module instantiated twice with different inputs, a clocked
// register and a hierarchical write into it, and $sscanf of hex digit, x, z and ?
// text into 4-state and 2-state targets.
//
// Deterministic: design k comes from seed k. CLOTHO_XZ_FUZZ_DESIGNS sets how many
// run (default 24), CLOTHO_XZ_FUZZ_FIRST the first seed, so a longer campaign or a
// replay of one seed needs no rebuild. In a build without the audit the designs
// still run and must still end cleanly, which then checks nothing about the sweep.

#include <doctest/doctest.h>

#include <array>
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
        // Optional constructs, each enabled for about half of the designs:
        //   1 force/release and assign/deassign   2 gate primitives
        //   3 second interface instance with subroutines   4 inout and ref formals
        //   5 fork   6 unpacked array   7 queue   8 child module and clock
        //   9 $sscanf
        for (uint32_t f = 1; f <= 9; ++f) {
            on_[f] = pick(0, 1) == 1;
        }
        for (const uint32_t f : { 1u, 3u, 4u, 5u, 6u, 7u, 8u, 9u }) {
            if (on_[f]) {
                stmt_feats_.push_back(f);
            }
        }
        for (const uint32_t f : { 3u, 6u, 7u }) {
            if (on_[f]) {
                leaf_feats_.push_back(f);
            }
        }

        // Signals: some initialized whole by their declaration (clean candidates),
        // some not (power-on x), some 2-state (never x by type).
        const uint32_t nsig = pick(6, 12);
        for (uint32_t k = 0; k < nsig; ++k) {
            Sig s{ std::format("s{}", k), widths_[pick(0, static_cast<uint32_t>(widths_.size()) - 1)], 0 };
            s.kind = pick(0, 9);
            sigs_.push_back(s);
        }
        // The signals above are the ones force and assign may target; the signals
        // below are bound to formals or ports, so nothing overrides them.
        nbase_ = static_cast<uint32_t>(sigs_.size());
        if (on_[4]) {
            sigs_.push_back(Sig{ "ra", 8, pick(0, 7) });
            sigs_.push_back(Sig{ "rb", 8, pick(0, 7) });
        }
        if (on_[8]) {
            sigs_.push_back(Sig{ "ci0", 8, pick(0, 7) });
            sigs_.push_back(Sig{ "ci1", 8, pick(0, 7) });
        }
        if (on_[9]) {
            sigs_.push_back(Sig{ "sf", widths_[pick(0, static_cast<uint32_t>(widths_.size()) - 1)], pick(4, 7) });
            sigs_.push_back(Sig{ "sb", widths_[pick(0, static_cast<uint32_t>(widths_.size()) - 1)], pick(8, 9) });
        }

        std::string out = "typedef struct { logic [3:0] a = 4'd1; logic [3:0] b; } st_t;\n";
        out += interface_text();
        out += "module top;\n";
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
        out += "  st_t st;\n  ifc inst();\n";
        if (on_[3]) {
            out += "  ifc inst2();\n";
        }
        out += "  virtual ifc vi;\n";
        out += "  int i0 = " + std::to_string(pick(0, 20)) + ";\n";
        if (on_[9]) {
            out += "  int rc;\n";
        }
        if (on_[6]) {
            if (pick(0, 1) == 0) {
                out += std::format("  logic [7:0] mem [0:3] = '{{{}, {}, {}, {}}};\n", lit8(), lit8(), lit8(), lit8());
            } else {
                out += "  logic [7:0] mem [0:3];\n";
            }
        }
        if (on_[7]) {
            out += "  logic [7:0] q[$];\n";
        }
        if (on_[8]) {
            // Both instances run the one compiled body. Their inputs are variables
            // only: a port connection is a continuous assignment, so it reads no net
            // and no virtual interface member.
            out += "  logic clk = 0;\n  wire [7:0] co0, co1;\n";
            out += "  child #(.W(8)) c0(.clk(clk), .i(ci0), .o(co0));\n";
            out += std::format("  child #(.W(8)) c1(.clk(clk), .i(ci1 ^ 8'd{}), .o(co1));\n", pick(0, 255));
        }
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
        if (on_[2]) {
            // Gates read bits of variables only, so no gate reads a net.
            out += "  wire g0, g1, g2, g3;\n";
            const uint32_t ngate = pick(3, 8);
            for (uint32_t k = 0; k < ngate; ++k) {
                out += "  " + gate() + "\n";
            }
        }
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
        if (on_[4]) {
            // The formals may stay as passed in, take x or z, or take a clean value.
            out += "  task automatic t1(inout logic [7:0] a, ref logic [7:0] r);\n";
            out += io_write("a") + io_write("r");
            out += "  endtask\n";
            out += "  function automatic logic [7:0] f2(inout logic [7:0] a, ref logic [7:0] r);\n";
            out += io_write("a") + io_write("r");
            switch (pick(0, 2)) {
                case 0:
                    break;
                case 1:
                    out += "    f2 = a ^ r;\n";
                    break;
                default:
                    out += "    if (r[0]) f2 = a;\n";
                    break;
            }
            out += "  endfunction\n";
        }
        out += "  initial begin\n    vi = inst;\n";
        // Statements: random ones, and one of each enabled construct at a random
        // position so every enabled construct appears.
        std::vector<std::string> body;
        const uint32_t           nstmt = pick(8, 20);
        for (uint32_t k = 0; k < nstmt; ++k) {
            if (!stmt_feats_.empty() && pick(0, 2) == 0) {
                body.push_back(extra_stmt(stmt_feats_[pick(0, static_cast<uint32_t>(stmt_feats_.size()) - 1)]));
            } else {
                body.push_back(stmt());
            }
        }
        for (const uint32_t f : stmt_feats_) {
            body.insert(body.begin() + pick(0, static_cast<uint32_t>(body.size())), extra_stmt(f));
        }
        for (const std::string& b : body) {
            out += "    " + b + "\n";
        }
        out += "    #1;\n";
        for (const Sig& s : sigs_) {
            out += std::format("    $display(\"{} %b\", {});\n", s.name, s.name);
        }
        out += "    $display(\"n %b %b %b %b\", n0, n1, n2, n3);\n";
        out += "    $display(\"st %b %b iv %b\", st.a, st.b, inst.v);\n";
        if (on_[3]) {
            out += "    $display(\"iv2 %b %b\", inst.v, inst2.v);\n";
        }
        if (on_[2]) {
            out += "    $display(\"g %b %b %b %b\", g0, g1, g2, g3);\n";
        }
        if (on_[6]) {
            out += "    $display(\"mem %b %b %b %b\", mem[0], mem[1], mem[2], mem[3]);\n";
        }
        if (on_[7]) {
            out += "    $display(\"q size %0d oob %b %b\", q.size(), q[i0], q[100]);\n";
            out += "    for (int qk = 0; qk < q.size(); qk++) $display(\"q[%0d] %b\", qk, q[qk]);\n";
        }
        if (on_[8]) {
            out += "    $display(\"co %b %b r %b %b\", co0, co1, c0.r, c1.r);\n";
        }
        if (on_[9]) {
            out += "    $display(\"rc %0d\", rc);\n";
        }
        out += "  end\nendmodule\n";
        if (on_[8]) {
            out += "module child #(parameter W = 8) (input logic clk, input logic [W-1:0] i,"
                   " output logic [W-1:0] o);\n"
                   "  logic [W-1:0] r;\n"
                   "  assign o = i ^ r;\n"
                   "  always @(posedge clk) r <= i;\n"
                   "endmodule\n";
        }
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

    // A signal force and assign may target (see design()).
    const Sig& base_sig() {
        return sigs_[pick(0, nbase_ - 1)];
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

    // An 8-bit literal that is x, z, partly unknown or clean.
    std::string lit8() {
        switch (pick(0, 4)) {
            case 0:
                return "8'bx";
            case 1:
                return "8'bz";
            case 2:
                return "8'b1x0z1x0z";
            default:
                return std::format("8'd{}", pick(0, 255));
        }
    }

    // An expression a continuous driver or a procedural continuous assignment may
    // hold: no net, no virtual interface member.
    std::string net_expr(uint32_t depth) {
        const bool saved = in_net_;
        in_net_          = true;
        std::string e    = expr(depth);
        in_net_          = saved;
        return e;
    }

    // A statement in an inout or ref formal's body: leave it, write x or z, write a
    // clean value, or write on some path only.
    std::string io_write(const char* name) {
        switch (pick(0, 3)) {
            case 0:
                return "";
            case 1:
                return std::format("    {} = {};\n", name, lit8());
            case 2:
                return std::format("    {} = 8'd{};\n", name, pick(0, 255));
            default:
                return std::format("    if ({}[0]) {} = {};\n", name, name, lit8());
        }
    }

    // A write of the interface variable from the interface's own subroutines.
    std::string v_write() {
        switch (pick(0, 3)) {
            case 0:
                return "    v = a;\n";
            case 1:
                return pick(0, 1) == 0 ? "    v = 8'bx;\n" : "    v = 8'bz;\n";
            case 2:
                return std::format("    v = 8'd{};\n", pick(0, 255));
            default:
                return "    if (a[0]) v = a;\n";
        }
    }

    std::string interface_text() {
        std::string s = "interface ifc;\n  logic [7:0] v = 8'd0;\n";
        if (on_[3]) {
            s += "  function automatic logic [7:0] get();\n    return v;\n  endfunction\n";
            s += "  function automatic void set(input logic [7:0] a);\n" + v_write() + "  endfunction\n";
            s += "  task automatic t(input logic [7:0] a);\n" + v_write() + "  endtask\n";
        }
        s += "endinterface\n";
        return s;
    }

    // One input of a gate: a bit of a 4-state variable, selected by a constant or by
    // i0, or a constant x, z or clean bit. Never a 2-state variable: a gate input of
    // type `bit` fails the IR verifier (operand-domain), a frontend bug outside what
    // this test checks.
    std::string gate_in() {
        std::vector<const Sig*> four;
        for (const Sig& s : sigs_) {
            if (s.kind <= 7) {
                four.push_back(&s);
            }
        }
        const uint32_t c = pick(0, 5);
        if (c <= 2 || four.empty()) {
            switch (c % 3) {
                case 0:
                    return "1'bx";
                case 1:
                    return "1'bz";
                default:
                    return pick(0, 1) == 0 ? "1'b0" : "1'b1";
            }
        }
        const Sig& s = *four[pick(0, static_cast<uint32_t>(four.size()) - 1)];
        return c == 3 ? std::format("{}[i0]", s.name) : std::format("{}[{}]", s.name, pick(0, s.width - 1));
    }

    std::string gate() {
        static constexpr const char* multi[]  = { "and", "nand", "nor", "xnor", "or", "xor" };
        static constexpr const char* single[] = { "buf", "not" };
        static constexpr const char* tri[]    = { "bufif0", "bufif1", "notif0", "notif1" };
        const uint32_t               out      = pick(0, 3);
        switch (pick(0, 2)) {
            case 0: {
                std::string ins;
                const uint32_t n = pick(2, 3);
                for (uint32_t k = 0; k < n; ++k) {
                    ins += ", " + gate_in();
                }
                return std::format("{} (g{}{});", multi[pick(0, std::size(multi) - 1)], out, ins);
            }
            case 1:
                return std::format("{} (g{}, {});", single[pick(0, std::size(single) - 1)], out, gate_in());
            default:
                return std::format("{} (g{}, {}, {});", tri[pick(0, std::size(tri) - 1)], out, gate_in(), gate_in());
        }
    }

    // Hex digits, x, z and ? for $sscanf's %h.
    std::string hex_text() {
        static constexpr char digits[] = "0123456789abcdefABCDEFxXzZ?";
        std::string           s;
        const uint32_t        n = pick(1, 6);
        for (uint32_t k = 0; k < n; ++k) {
            s += digits[pick(0, sizeof(digits) - 2)];
        }
        return s;
    }

    std::string leaf() {
        if (!in_net_ && !leaf_feats_.empty() && pick(0, 4) == 0) {
            return extra_leaf(leaf_feats_[pick(0, static_cast<uint32_t>(leaf_feats_.size()) - 1)]);
        }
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

    // A leaf of an enabled construct; never reached while in_net_ is set.
    std::string extra_leaf(uint32_t feat) {
        switch (feat) {
            case 3:
                switch (pick(0, 3)) {
                    case 0:
                        return "vi.get()";
                    case 1:
                        return "inst.get()";
                    case 2:
                        return "inst2.get()";
                    default:
                        return "inst2.v";
                }
            case 6:
                // In range, out of range at run time, or x-indexed.
                switch (pick(0, 3)) {
                    case 0:
                        return std::format("mem[{}]", pick(0, 3));
                    case 1:
                        return "mem[i0]";
                    case 2:
                        return std::format("mem[{}]", any_sig().name);
                    default:
                        return "mem[i0 % 4]";
                }
            default:
                // Queue: past the end of an empty or short queue reads x.
                switch (pick(0, 3)) {
                    case 0:
                        return std::format("q[{}]", pick(0, 3));
                    case 1:
                        return "q[i0]";
                    case 2:
                        return std::format("q[{}]", any_sig().name);
                    default:
                        return "q[$]";
                }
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

    // A force or a procedural continuous assignment of x, z or a clean value, a
    // statement or two while it holds, a delay, and its release.
    std::string force_block() {
        std::string hold, release;
        switch (pick(0, 3)) {
            case 0: {
                const std::string& t   = base_sig().name;
                const uint32_t     val = pick(0, 2);
                hold = std::format("force {} = {};",
                                   t,
                                   val == 0   ? literal()
                                   : val == 1 ? std::format("8'd{}", pick(0, 255))
                                              : net_expr(1));
                release = "release " + t + ";";
                break;
            }
            case 1: {
                const std::string& t = base_sig().name;
                hold                 = std::format("assign {} = {};", t, net_expr(1));
                release              = "deassign " + t + ";";
                break;
            }
            default: {
                // A net: the undriven or driven 8-bit ones, or a 1-bit gate output.
                std::string t, val;
                if (on_[2] && pick(0, 1) == 0) {
                    t   = std::format("g{}", pick(0, 3));
                    val = std::format("1'b{}", pick(0, 1) == 0 ? "x" : (pick(0, 1) == 0 ? "z" : "1"));
                } else {
                    t   = std::format("n{}", pick(0, 3));
                    val = pick(0, 1) == 0 ? literal() : std::format("8'd{}", pick(0, 255));
                }
                hold    = std::format("force {} = {};", t, val);
                release = "release " + t + ";";
                break;
            }
        }
        std::string s = hold + "\n    " + stmt() + "\n    #1;\n    " + stmt() + "\n    " + release;
        if (pick(0, 1) == 0) {
            s += "\n    #1;";
        }
        return s;
    }

    std::string fork_block() {
        const bool     none = pick(0, 1) == 0;
        const uint32_t n    = pick(2, 3);
        std::string    s    = "fork";
        for (uint32_t k = 0; k < n; ++k) {
            // No delay inside: a join_none thread must be done before the displays.
            if (pick(0, 1) == 0) {
                s += "\n      " + stmt();
            } else {
                s += "\n      begin " + stmt() + " " + stmt() + " end";
            }
        }
        s += none ? "\n    join_none" : "\n    join";
        if (none && pick(0, 1) == 0) {
            s += "\n    #1;";
        }
        return s;
    }

    // A statement of an enabled construct.
    std::string extra_stmt(uint32_t feat) {
        const Sig& dst = any_sig();
        switch (feat) {
            case 1:
                return force_block();
            case 3:
                switch (pick(0, 5)) {
                    case 0:
                        return pick(0, 1) == 0 ? "vi = inst;" : "vi = inst2;";
                    case 1:
                        return std::format("vi.set({});", expr(1));
                    case 2:
                        return std::format("vi.t({});", expr(1));
                    case 3:
                        return std::format("{} = vi.get();", dst.name);
                    case 4:
                        return std::format("inst2.v = {};", expr(1));
                    default:
                        return std::format("vi = inst{};", pick(0, 1) == 0 ? "" : "2");
                }
            case 4:
                switch (pick(0, 3)) {
                    case 0:
                        return "t1(ra, rb);";
                    case 1:
                        return "t1(rb, ra);";
                    case 2:
                        return std::format("{} = f2(ra, rb);", dst.name);
                    default:
                        return std::format("{} = f2(rb, ra);", dst.name);
                }
            case 5:
                return fork_block();
            case 6:
                switch (pick(0, 2)) {
                    case 0:
                        return std::format("mem[{}] = {};", pick(0, 3), expr(1));
                    case 1:
                        return std::format("mem[i0] = {};", expr(1));
                    default:
                        return std::format("mem[{}] = {};", any_sig().name, expr(1));
                }
            case 7:
                return std::format("q.push_back({});", expr(2));
            case 8:
                switch (pick(0, 4)) {
                    case 0:
                    case 1:
                        return "clk = 1'b1; #1; clk = 1'b0; #1;";
                    case 2:
                        // 0 to x is a rising edge.
                        return "clk = 1'bx; #1; clk = 1'b0; #1;";
                    case 3:
                        return std::format("c{}.r = {};", pick(0, 1), lit8());
                    default:
                        return std::format("c{}.r = {};", pick(0, 1), expr(1));
                }
            default:
                return std::format("rc = $sscanf(\"{}\", \"%h\", {});", hex_text(), pick(0, 1) == 0 ? "sf" : "sb");
        }
    }

    std::mt19937          rng_;
    std::vector<Sig>      sigs_;
    std::vector<uint32_t> widths_{ 1, 3, 4, 8, 13, 32, 65 };
    std::vector<uint32_t> stmt_feats_;
    std::vector<uint32_t> leaf_feats_;
    std::array<bool, 10>  on_{};
    uint32_t              nbase_  = 0;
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
