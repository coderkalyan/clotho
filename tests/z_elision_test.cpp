#include <doctest/doctest.h>

#include <cstdio>
#include <map>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Analysis.h"
#include "ir/Jit.h"
#include "ir/NeverZ.h"

using namespace clotho;

namespace {

// Lowered module plus its may-z result, addressable by signal name.
struct Analyzed {
    LowerResult       lowered;
    std::vector<bool> may_z;

    // May-z of the signal whose (possibly hierarchical) name is `name` or ends
    // with ".name". A copy alias (InstanceScope::aliases) answers for the
    // storage it names. Fails the test if no such signal exists.
    bool z(std::string_view name) const {
        const auto matches = [&](const std::string& n) {
            return n == name || (n.size() > name.size() && n.compare(n.size() - name.size(), name.size(), name) == 0 &&
                                 n[n.size() - name.size() - 1] == '.');
        };
        const auto signals = lowered.module->signals();
        for (size_t i = 0; i < signals.size(); ++i) {
            if (matches(signals[i].name)) {
                return may_z[i];
            }
        }
        std::vector<const ir::InstanceScope*> scopes;
        for (const ir::InstanceScope& top : lowered.module->tops()) {
            scopes.push_back(&top);
        }
        while (!scopes.empty()) {
            const ir::InstanceScope* sc = scopes.back();
            scopes.pop_back();
            for (const ir::InstanceScope::Alias& a : sc->aliases) {
                if (matches(a.info.name)) {
                    return may_z[static_cast<uint32_t>(a.target)];
                }
            }
            for (const ir::InstanceScope& c : sc->children) {
                scopes.push_back(&c);
            }
        }
        FAIL("no signal named ", name);
        return true;
    }
};

// May-z of every signal of the design as written (Lower.h, lower_text).
Analyzed analyze(std::string_view source) {
    Analyzed a{ .lowered = lower_text(source, nullptr, ir::SystemAccess::Off, false, /*as_written=*/true),
                .may_z   = {} };
    REQUIRE_MESSAGE(a.lowered.ok, a.lowered.diagnostic_text());
    REQUIRE(a.lowered.module != nullptr);
    a.may_z = ir::analyze(*a.lowered.module).may_z;

    return a;
}

ir::Ref signal_type(const ir::Module& m, std::string_view name) {
    for (const ir::SignalInfo& s : m.signals()) {
        if (s.name == name) {
            return s.type;
        }
    }
    FAIL("no signal named ", name);
    return ir::Ref::Invalid;
}

// Whether the signal's storage has room for z, once the module's types say so.
bool stored_with_z(ir::Module& m, std::string_view name) {
    ir::mark_never_z(m, ir::analyze(m), /*elide=*/true);
    return m.pool.layout(signal_type(m, name)).may_z;
}

// The same for each local of a function, formals first, and last its result: a letter per
// type, 'z' with room for z and '-' without.
std::string function_z(const ir::Module& m, std::string_view name) {
    const auto letter = [&](ir::Ref type) { return m.pool.layout(type).may_z ? 'z' : '-'; };
    for (uint32_t k = 0; k < m.function_count(); ++k) {
        const ir::Function& f = m.function(static_cast<ir::FunctionId>(k));
        if (f.name == name) {
            std::string out;
            for (const ir::Ref type : f.local_types) {
                out += letter(type);
            }
            return out + letter(f.return_type);
        }
    }
    FAIL("no function named ", name);
    return {};
}

// A letter per member of the struct `type`, or of the elements of a queue, and of the structs in it: 'z' with room for
// z and
// '-' without.
std::string members_with_z(const ir::Module& m, ir::Ref type) {
    const ir::Type& t = std::get<ir::Type>(m.pool.get(type));
    if (t.kind == ir::Type::Kind::Queue) {
        return members_with_z(m, t.element);
    }
    if (t.kind != ir::Type::Kind::Struct || t.is_packed) {
        return m.pool.layout(type).may_z ? "z" : "-";
    }
    std::string out;
    for (const ir::Field& f : m.pool.struct_fields(t.fields_id)) {
        out += members_with_z(m, f.type);
    }
    return out;
}

std::string members_with_z(const ir::Module& m, std::string_view name) {
    return members_with_z(m, signal_type(m, name));
}

// JIT-run a module and return what it wrote to stdout.
std::string run_capture(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    ir::run_jit(*r.module);

    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);

    std::rewind(tmp);
    std::string out;
    char        buf[256];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);

    return out;
}

} // namespace

TEST_CASE("a fully-driven design without z literals proves every signal never-z") {
    // Testbench-shaped: no ports, every net driven. Top-level input ports would
    // be undriven nets and thus z (see the undriven-net seed test below).
    const Analyzed a = analyze(R"(
        module top;
            reg clk = 0;
            reg [7:0] d = 8'h3c;
            reg [7:0] q;
            wire [7:0] n = d ^ 8'hff;
            always #5 clk = ~clk;
            always @(posedge clk) q <= n + 1;
        endmodule
    )");
    for (const bool z : a.may_z) {
        CHECK(!z);
    }
}

TEST_CASE("an undriven 4-state net defaults to z and seeds the analysis (LRM 6.6)") {
    const Analyzed a = analyze(R"(
        module top(input [3:0] in);
            wire [3:0] w;
            wire [3:0] driven = 4'b1010;
            logic [3:0] v;
            bit  [3:0] w2;
            logic [3:0] copy;
            assign copy = w;
        endmodule
    )");
    // Undriven nets (including undriven top-level input ports) hold z.
    CHECK(a.z("w"));
    CHECK(a.z("in"));
    CHECK(a.z("copy"));
    // A driven net, an undriven variable (defaults x), and a 2-state signal
    // cannot hold z.
    CHECK(!a.z("driven"));
    CHECK(!a.z("v"));
    CHECK(!a.z("w2"));
}

// The per-bit counterpart of the seed above: the undriven bits of a partially
// driven net power on z, so the net and everything that copies it may hold z.
TEST_CASE("a partially-driven net holds z in its undriven bits and seeds the analysis (LRM 6.6)") {
    const Analyzed a = analyze(R"(
        module top;
            wire [7:0] part;
            assign part[3:0] = 4'd2;
            wire [7:0] copy = part;
            logic [7:0] var_copy;
            always @* var_copy = part;
            wire [3:0] covered;
            assign covered[1:0] = 2'd1;
            assign covered[3:2] = 2'd2;
            wire [3:0] covered_copy = covered;
        endmodule
    )");
    CHECK(a.z("part"));
    CHECK(a.z("copy"));
    CHECK(a.z("var_copy"));
    // Disjoint drivers that together cover every bit leave nothing at z.
    CHECK(!a.z("covered"));
    CHECK(!a.z("covered_copy"));
}

// The same for an unpacked net array: an element no driver reaches holds z, so
// the array and everything that copies an element may hold z; an array whose
// every element is driven holds none.
TEST_CASE("an unpacked net array with an undriven element seeds the analysis (LRM 6.6)") {
    const Analyzed a = analyze(R"(
        module top;
            wire [3:0] part [0:2];
            assign part[0] = 4'd2;
            wire [3:0] copy = part[1];
            wire [3:0] inner [0:1];
            assign inner[0][1:0] = 2'd1;
            assign inner[0][3:2] = 2'd2;
            assign inner[1]      = 4'd3;
            wire [3:0] inner_copy = inner[1];
        endmodule
    )");
    CHECK(a.z("part"));
    CHECK(a.z("copy"));
    CHECK(!a.z("inner"));
    CHECK(!a.z("inner_copy"));
}

TEST_CASE("a z literal marks its target and transitive copies") {
    const Analyzed a = analyze(R"(
        module top;
            logic [3:0] w = 4'bz01x;
            logic [3:0] y;
            logic [3:0] clean = 4'b1010;
            assign y = w;
        endmodule
    )");
    CHECK(a.z("w"));
    CHECK(a.z("y"));
    CHECK(!a.z("clean"));
}

// A whole-array copy is a copy of bytes, so both arrays need one layout.
TEST_CASE("arrays copied whole into each other agree on whether they are stored with z") {
    constexpr std::string_view source = R"(
module t;
  logic [7:0] from[2], mid[2], to[2];
  logic [7:0] alone[2], twin[2];
  logic [7:0] grid[2][2];
  logic [7:0] row[2];
  logic [7:0] kept[2];
  function automatic void keep(); logic [7:0] l[2]; l = kept; $display("%h", l[1]); endfunction
  initial begin
    from = '{8'h11, 8'h22};
    mid  = from;
    to   = mid;
    to[0] = 8'bz;
    alone = '{8'h33, 8'h44};
    twin  = alone;
    row   = '{8'h55, 8'h66};
    grid[1] = row;
    grid[0][0] = 8'hzz;
    kept = '{8'h77, 8'h88};
    keep();
    $display("%h %h %h %h %h %h", from[1], to[0], to[1], twin[1], grid[1][0], grid[0][0]);
  end
endmodule
)";
    const LowerResult          r      = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    ir::Module& m = *r.module;
    // `to` is assigned a z, and `from` reaches it through `mid`.
    CHECK(stored_with_z(m, "from"));
    CHECK(stored_with_z(m, "mid"));
    CHECK(stored_with_z(m, "to"));
    CHECK_FALSE(stored_with_z(m, "alone"));
    CHECK_FALSE(stored_with_z(m, "twin"));
    // A copy into one row decides for the whole array, and the other way around.
    CHECK(stored_with_z(m, "row"));
    CHECK(stored_with_z(m, "grid"));
    // A copy into a subroutine's local that never holds z needs no room for it.
    CHECK_FALSE(stored_with_z(m, "kept"));
    CHECK(run_capture(source) == "88\n22 zz 22 44 55 zz\n");
}

// The formals, the locals and the result of a subroutine follow the values that reach them. An
// actual passed by address has one layout with its formal.
TEST_CASE("the locals of a subroutine are stored with z only where a z can reach") {
    constexpr std::string_view source = R"(
module t;
  logic [7:0] r, by_ref, by_ref_z;
  function automatic logic [7:0] clean(input logic [7:0] v);
    logic [7:0] l[2];
    logic [7:0] m[2];
    l = '{v, 8'h0f};
    m = l;
    clean = m[0] ^ m[1];
  endfunction
  function automatic logic [7:0] pass(input logic [7:0] v); pass = v; endfunction
  function automatic void bump(ref logic [7:0] v); v = v + 1; endfunction
  function automatic void release_bus(ref logic [7:0] v); v = 'z; endfunction
  initial begin
    r = clean(8'h31);
    by_ref = 8'h41;
    bump(by_ref);
    release_bus(by_ref_z);
    $display("%h %h %h %h", r, pass(8'bz), by_ref, by_ref_z);
  end
endmodule
)";
    const LowerResult          r      = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    ir::Module& m = *r.module;
    CHECK_FALSE(stored_with_z(m, "r"));
    CHECK_FALSE(stored_with_z(m, "by_ref"));
    CHECK(stored_with_z(m, "by_ref_z"));
    CHECK(function_z(m, "clean").find('z') == std::string::npos);
    CHECK(function_z(m, "pass").find('-') == std::string::npos);
    CHECK(function_z(m, "bump").front() == '-');
    CHECK(function_z(m, "release_bus").front() == 'z');
    CHECK(run_capture(source) == "3e zz 42 zz\n");
}

// Each member has its own answer, and variables of one struct type can differ. A whole copy, or
// an argument passed by address, makes two variables agree member by member.
TEST_CASE("a struct member is stored with z only where a z can reach it") {
    constexpr std::string_view source = R"(
module t;
  // The member that holds z comes first, so that its z word moves the other member.
  typedef struct { logic [7:0] bus; logic [7:0] data; } pkt_t;
  typedef struct { logic [7:0] tag; pkt_t p; logic [7:0] last; } env_t;
  pkt_t a, b, from, mid, to, dst, one, r;
  pkt_t arr[2];
  env_t e;
  pkt_t q[$];
  int   i = 1;
  function automatic pkt_t pass(input pkt_t v); return v; endfunction
  function automatic void drop(ref env_t v); v.p.bus = 8'bz; v.last = 8'h33; endfunction
  function automatic void release_bus(ref logic [7:0] v); v = 8'bz; endfunction
  initial begin
    a = '{8'h11, 8'h12};
    b = a;
    from = '{8'h51, 8'h52};
    mid = from;
    to = mid;
    to.bus = 8'bz;
    e = '{8'h30, '{8'h31, 8'h32}, 8'h00};
    drop(e);
    q.push_back(a);
    arr[0] = pass('{8'bz, 8'h82});
    arr[1] = q[0];
    one = arr[i];
    r = '{8'h01, 8'h62};
    release_bus(r.bus);
    dst <= from;
    #1 dst.bus <= 8'bz;
    #1 $display("%h %h %h %h %h %h", b.bus, b.data, from.bus, from.data, to.bus, to.data);
    $display("%h %h %h %h", e.tag, e.p.bus, e.p.data, e.last);
    $display("%h %h %h %h %h %h", arr[0].bus, arr[0].data, one.bus, one.data, r.bus, r.data);
    $display("%h %h %b %b", dst.bus, dst.data, from === mid, to === from);
  end
endmodule
)";
    const LowerResult          r      = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    ir::Module& m = *r.module;
    ir::mark_never_z(m, ir::analyze(m), /*elide=*/true);
    // `to` is assigned a z in one member, and `from` reaches it through `mid`.
    CHECK(members_with_z(m, "from") == "z-");
    CHECK(members_with_z(m, "mid") == "z-");
    CHECK(members_with_z(m, "to") == "z-");
    CHECK(members_with_z(m, "r") == "z-");
    CHECK(members_with_z(m, "e") == "-z--");
    CHECK(run_capture(source) == "11 12 51 52 zz 52\n30 zz 32 33\nzz 82 11 12 zz 62\nzz 52 1 0\n");
}

// LRM 25.9: a write through a handle lands in the instance it names. Instances of one interface
// with other parameters may give the member another type, or have other members.
TEST_CASE("z written through a virtual interface reaches every instance the handle may name") {
    const auto design = [](std::string_view interface_decl, std::string_view instances, std::string_view handle) {
        return std::string(interface_decl) + "\nmodule t;\n  " + std::string(instances) + "\n  virtual " +
               std::string(handle) + R"( v;
  wire w; assign w = c.d; assign w = 1'b1; // LRM 6.6.1, Table 6-2: z and 1 resolve to 1
  initial begin v = b; v.d = 1'bz; v = c; v.d = 1'bz; #1 $display("%b", w); end
endmodule
)";
    };
    constexpr std::string_view typed = "interface ifc #(parameter type T = logic); T d; endinterface";
    CHECK(run_capture(design(typed, "ifc #(logic) b(), c(); ifc #(bit) a();", "ifc #(logic)")) == "1\n");
    CHECK(run_capture(design(typed, "ifc #(bit) a(); ifc #(logic) b(), c();", "ifc #(logic)")) == "1\n");
    constexpr std::string_view sized = "interface ifc #(parameter int N = 1); bit clk; logic d; "
                                       "if (N > 1) begin : g logic extra; end endinterface";
    CHECK(run_capture(design(sized, "ifc #(1) b(), c(); ifc #(2) a();", "ifc #(1)")) == "1\n");
}

TEST_CASE("z rides through transparent ops") {
    const Analyzed a = analyze(R"(
        module top(input sel);
            logic [3:0] w = 4'bz01x;
            logic [3:0] m, c, r, sh, ps;
            logic [7:0] sx;
            logic       b;
            assign m  = sel ? w : 4'b0;
            assign c  = { w[1:0], 2'b00 };
            assign r  = { 2{ w[1:0] } };
            assign sh = w << 1;
            assign ps = { 2'b0, w[3:2] };
            assign sx = $signed(w);
            assign b  = w[0];
        endmodule
    )");
    CHECK(a.z("m"));
    CHECK(a.z("c"));
    CHECK(a.z("r"));
    CHECK(a.z("sh"));
    CHECK(a.z("ps"));
    CHECK(a.z("sx"));
    CHECK(a.z("b"));
}

TEST_CASE("z is absorbed by arithmetic, comparisons, reductions, and case-equality") {
    const Analyzed a = analyze(R"(
        module top;
            logic [3:0] w = 4'bz01x;
            logic [3:0] sum, andv;
            logic       eq, ceq, red, lnot;
            assign sum  = w + 1;
            assign andv = w & 4'hf;
            assign eq   = w == 4'h3;
            assign ceq  = w === 4'bz01x;
            assign red  = &w;
            assign lnot = !w;
        endmodule
    )");
    CHECK(a.z("w"));
    CHECK(!a.z("sum"));
    CHECK(!a.z("andv"));
    CHECK(!a.z("eq"));
    CHECK(!a.z("ceq"));
    CHECK(!a.z("red"));
    CHECK(!a.z("lnot"));
}

TEST_CASE("an unknown select condition or shift count does not launder z away") {
    // The z operand still rides through even when the selector itself is clean;
    // conversely a z-free datapath stays clean under a 4-state selector.
    const Analyzed a = analyze(R"(
        module top(input s);
            logic [3:0] w = 4'bzzzz;
            logic [3:0] viaz, clean;
            assign viaz  = s ? w : w >> 1;
            assign clean = s ? 4'h1 : 4'h2;
        endmodule
    )");
    CHECK(a.z("viaz"));
    CHECK(!a.z("clean"));
}

TEST_CASE("$readmem seeds a 4-state memory but not a 2-state one") {
    const Analyzed a = analyze(R"(
        module top;
            logic [7:0] mem4 [0:3];
            bit   [7:0] mem2 [0:3];
            logic [7:0] out4;
            bit   [7:0] out2;
            initial begin
                $readmemh("f.hex", mem4);
                $readmemh("f.hex", mem2);
                out4 = mem4[0];
                out2 = mem2[0];
            end
        endmodule
    )");
    CHECK(a.z("mem4"));
    CHECK(!a.z("mem2"));
    CHECK(a.z("out4"));
    CHECK(!a.z("out2"));
}

TEST_CASE("z crosses instance boundaries through port copies") {
    const Analyzed a = analyze(R"(
        module child(input [3:0] i, output [3:0] o);
            assign o = i;
        endmodule
        module top;
            logic [3:0] src = 4'bz0z0;
            logic [3:0] dst;
            child c(.i(src), .o(dst));
        endmodule
    )");
    CHECK(a.z("src"));
    CHECK(a.z("dst"));
    CHECK(a.z("i"));
    CHECK(a.z("o"));
}

TEST_CASE("function results carry may-z only when the body can produce z") {
    const Analyzed a = analyze(R"(
        module top;
            function automatic logic [3:0] zfn(input logic [3:0] x);
                return 4'bz000;
            endfunction
            function automatic logic [3:0] addfn(input logic [3:0] x);
                return x + 1;
            endfunction
            function automatic logic [3:0] passfn(input logic [3:0] x);
                return x;
            endfunction
            logic [3:0] a1, a2, a3, a4;
            initial begin
                a1 = zfn(4'h0);
                a2 = addfn(4'bzzzz);
                a3 = passfn(4'bz000);
                a4 = passfn(4'h5);
            end
        endmodule
    )");
    CHECK(a.z("a1"));
    CHECK(!a.z("a2"));
    // passfn joins over call sites: one z actual poisons the shared summary.
    CHECK(a.z("a3"));
    CHECK(a.z("a4"));
}

TEST_CASE("task output formals propagate z to the caller") {
    const Analyzed a = analyze(R"(
        module top;
            task automatic zt(output logic [3:0] o);
                o = 4'bz111;
            endtask
            task automatic ct(output logic [3:0] o);
                o = 4'b0111;
            endtask
            logic [3:0] zdst, cdst;
            initial begin
                zt(zdst);
                ct(cdst);
            end
        endmodule
    )");
    CHECK(a.z("zdst"));
    CHECK(!a.z("cdst"));
}

TEST_CASE("z flows around loop back-edges to fixpoint") {
    // dst picks up z only via the feedback signal written later in the process.
    const Analyzed a = analyze(R"(
        module top(input clk);
            logic [3:0] fb = 4'h0;
            logic [3:0] dst;
            always @(posedge clk) begin
                dst <= fb;
                fb  <= 4'bz000;
            end
        endmodule
    )");
    CHECK(a.z("fb"));
    CHECK(a.z("dst"));
}

TEST_CASE("$sscanf / $fscanf seed 4-state output targets but not 2-state ones") {
    // %h / %b / %o accept z and ? digits (LRM Table 21-7); a 2-state target
    // drops x/z to 0 (LRM 6.3.1) and stays clean. The z must also flow onward
    // through an ordinary assignment.
    const Analyzed a = analyze(R"(
        module top;
            logic [31:0] r4;
            bit   [31:0] r2;
            logic [31:0] fwd;
            int n;
            initial begin
                n = $sscanf("zz", "%h", r4);
                n = $sscanf("zz", "%h", r2);
                fwd = r4;
            end
        endmodule
    )");
    CHECK(a.z("r4"));
    CHECK(!a.z("r2"));
    CHECK(a.z("fwd"));
}

TEST_CASE("a scanf z reaching a signal through a function local is seeded") {
    // The scan target is a 4-state frame local; the z must propagate through
    // the return value into the module signal.
    const Analyzed a = analyze(R"(
        module top;
            function automatic logic [31:0] scan1();
                logic [31:0] t;
                int n;
                n = $sscanf("z", "%h", t);
                return t;
            endfunction
            logic [31:0] s;
            initial s = scan1();
        endmodule
    )");
    CHECK(a.z("s"));
}

TEST_CASE("a 2-state target takes the must plane alone, so a conversion clears z") {
    const Analyzed a = analyze(R"(
        module top;
            logic [3:0] w = 4'bz01x;
            bit   [3:0] b;
            bit   [3:0] arr [0:1];
            logic [3:0] widened;
            initial begin
                b       = w;
                arr[1]  = w;
                widened = b;
            end
        endmodule
    )");
    CHECK(a.z("w"));
    // LRM 6.3.1: x and z become 0, so what a 2-state signal holds has no z plane,
    // and neither has anything it is widened back to.
    CHECK(!a.z("b"));
    CHECK(!a.z("arr"));
    CHECK(!a.z("widened"));
}

TEST_CASE("a constant table's image seeds z for every signal read from it") {
    const Analyzed a = analyze(R"(
        typedef struct { int n; logic [3:0] f; } s_t;
        module top;
            localparam logic [3:0] ZT[0:1] = '{4'bzzzz, 4'h5};
            localparam logic [3:0] CT[0:1] = '{4'h1, 4'h5};
            localparam s_t         ZS[0:1] = '{'{1, 4'bx01z}, '{3, 4'hF}};
            localparam s_t         CS[0:1] = '{'{1, 4'h2}, '{3, 4'hF}};
            logic [3:0] from_zt, from_ct, from_zs, from_cs;
            int i;
            initial begin
                i       = 0;
                from_zt = ZT[i];
                from_ct = CT[i];
                from_zs = ZS[i].f;
                from_cs = CS[i].f;
            end
        endmodule
    )");
    // The table is never stored to, so the fixpoint cannot see its image: the
    // analysis reads the image itself, through a flat table and a struct table.
    CHECK(a.z("from_zt"));
    CHECK(!a.z("from_ct"));
    CHECK(a.z("from_zs"));
    CHECK(!a.z("from_cs"));
}

TEST_CASE("a container element carries z only if one was put into the container") {
    const Analyzed a = analyze(R"(
        typedef struct { logic [3:0] f; } fs_t;
        typedef struct { int n; } ns_t;
        module top;
            fs_t fq[$], clean[$], popped[$];
            fs_t fd[];
            fs_t fa[int];
            ns_t nq[$];
            logic [3:0]  from_q, from_d, from_a, from_clean, from_pop;
            logic [31:0] from_n;
            initial begin
                clean.push_back('{4'h5});
                fq        = clean;
                fq.push_back('{4'bz});
                popped    = fq;
                fd        = new[1];
                fd[0].f   = 4'bz;
                fa[1].f   = 4'bz;
                from_clean = clean[0].f;
                from_pop   = popped.pop_front().f;
                from_q     = fq[0].f;
                from_d     = fd[0].f;
                from_a     = fa[1].f;
                from_n     = nq[0].n;
            end
        endmodule
    )");
    // An unpacked struct has no plane layout of its own, so the element's domain
    // is read off its leaves, not off Layout.
    CHECK(a.z("from_q"));
    CHECK(a.z("from_d"));
    CHECK(a.z("from_a"));
    CHECK(a.z("from_pop"));
    CHECK(!a.z("from_n"));
    // `clean` is copied into `fq`, which gets its z elsewhere.
    CHECK(!a.z("from_clean"));
}

// The elements of a container are stored alike. Containers copied whole into each other, and an
// aggregate that becomes an element, agree with it; containers that are only compared need not.
TEST_CASE("container elements are stored with z only where a z can reach them") {
    constexpr std::string_view source = R"(
module t;
  typedef struct { logic [7:0] bus; logic [7:0] data; } pkt_t;
  typedef logic [7:0] bytes_t [$];
  bytes_t clean, dirty, copy;
  logic [7:0] from_copy [];
  pkt_t pkts [$], pkt;
  bytes_t nested [string];
  function automatic void add(ref bytes_t v); v.push_back(8'hz6); endfunction
  initial begin
    clean = '{8'h12, 8'h34};
    dirty = '{8'h12, 8'h34};
    $write("%b ", clean === dirty);
    add(dirty);
    clean.push_back(8'hx6);
    $display("%b %h", clean === dirty, dirty[2]);
    copy = dirty;
    from_copy = copy;
    $display("%h %h", from_copy[1], from_copy[2]);
    pkt = '{8'h01, 8'h02};
    pkts.push_back(pkt);
    pkts[0].bus = 8'bz;
    pkts.push_back(pkts[0]);
    $display("%h %h %h", pkts[1].bus, pkts[1].data, pkt.bus);
    nested["a"] = clean;
    $display("%h %h", nested["a"][1], nested["a"][2]);
  end
endmodule
)";
    const LowerResult          r      = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    ir::Module& m = *r.module;
    ir::mark_never_z(m, ir::analyze(m), /*elide=*/true);
    const auto element_z = [&](std::string_view name) {
        return m.pool.layout(std::get<ir::Type>(m.pool.get(signal_type(m, name))).element).may_z;
    };
    CHECK_FALSE(element_z("clean"));
    CHECK(element_z("dirty"));
    CHECK(element_z("copy"));
    CHECK(element_z("from_copy"));
    CHECK(members_with_z(m, "pkt") == "z-");
    CHECK(run_capture(source) == "1 0 z6\n34 z6\nzz 02 01\n34 x6\n");
}

// A property has one answer for all objects, because any handle may name any of them. Code of the
// base class runs on objects of a derived one, and two tops see one package class.
TEST_CASE("a class property is stored with z only where a z can reach it in some object") {
    constexpr std::string_view source = R"(
package p;
  typedef struct { logic [7:0] bus; logic [7:0] data; } pkt_t;
  class base;
    logic [7:0] clean = 8'h11, by_base, by_derived, by_ref, init = 8'hz7;
    pkt_t pkt;
    logic [7:0] q [$], clean_q [$];
    function void release_bus(); by_base = 8'hz1; endfunction
  endclass
  class derived extends base;
    logic [7:0] own;
    function void write(); by_derived = 8'hz2; own = by_base; pkt.data = 8'h33; q.push_back(own); endfunction
  endclass
  class sibling extends base;
    logic [7:0] tail = 8'h55;
  endclass
  derived shared;
endpackage
module t;
  import p::*;
  base b;
  derived d, copy;
  sibling s;
  pkt_t pkt;
  function automatic void drop(ref logic [7:0] v); v = 8'hz6; endfunction
  initial begin
    d = new;
    b = d;
    b.release_bus();
    d.write();
    b.pkt.bus = 8'h44;
    copy = new d;
    pkt = copy.pkt;
    $display("%h %h %h %h %h", b.clean, b.by_base, b.by_derived, d.own, copy.q[0]);
    $display("%h %h %h", pkt.bus, pkt.data, copy.by_base);
    drop(d.by_ref);
    d.clean_q.push_back(8'h66);
    s = new;
    b = s;
    b.by_derived = 8'h22;
    $display("%h %h %h %h %h %h", d.by_ref, d.init, d.clean_q[0], s.by_derived, s.clean, s.tail);
    shared = d;
  end
endmodule
module other;
  import p::*;
  initial begin
    wait (shared != null);
    shared.pkt.bus = 8'hz5;
    $display("%h %h %h %h", shared.clean, shared.own, shared.pkt.bus, shared.pkt.data);
  end
endmodule
)";
    const LowerResult          r      = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    ir::Module& m = *r.module;
    ir::mark_never_z(m, ir::analyze(m), /*elide=*/true);
    const std::map<std::string_view, std::string_view> want = {
        { "clean", "-" },   { "by_base", "z" }, { "by_derived", "z" }, { "by_ref", "z" }, { "init", "z" },
        { "clean_q", "-" }, { "q", "z" },       { "pkt", "z-" },       { "own", "z" },    { "tail", "-" },
    };
    size_t classes = 0;
    for (const ir::ClassDesc& c : m.class_descs()) {
        for (const ir::Field& f : m.pool.struct_fields(std::get<ir::Type>(m.pool.get(c.class_ref)).fields_id)) {
            const std::string_view name = m.pool.field_name(f);
            classes += name == "clean" ? 1 : 0;
            if (const auto it = want.find(name); it != want.end()) {
                CHECK_MESSAGE(members_with_z(m, f.type) == it->second, name);
            }
        }
    }
    // The tops have types of their own for the classes.
    CHECK(classes > 3);
    CHECK(run_capture(source) == "11 z1 z2 z1 z1\n44 33 z1\nz6 z7 66 22 11 55\n11 z1 z5 33\n");
}

// LRM 25.9: code that goes through a handle runs on the objects of the instance it names, and each
// instance has a class of its own. `s`, which follows `w`, shows whether they are laid out alike.
TEST_CASE("the classes an interface declares have one layout in all its instances") {
    CHECK(run_capture(R"(
interface ifc;
  class C; logic [255:0] w; string s = "ok"; endclass
  C c = new;
  function void put(logic [255:0] v); c.w = v; endfunction
  function void show(); $write("%0h %s ", c.w, c.s); endfunction
endinterface
module t;
  ifc a(), b();
  virtual ifc v;
  initial begin
    // Gives the class of `a` alone the hidden fields for randomization.
    a.c.srandom(1);
    a.c.w = 256'h1;
    b.c.w = 'z;
    v = a;
    v.show();
    v.put(256'h5);
    $write("%0h %s ", a.c.w, a.c.s);
    v = b;
    $display("%b %b %s", v.c.w === 'z, b.c.w === 'z, v.c.s);
  end
endmodule
)") == "1 ok 5 ok 1 1 ok\n");
}

// An object of a derived class starts with the properties of the base (LRM 8.13), but not with
// the hidden fields the base has for randomization. An escaped name can look like one of them.
TEST_CASE("a base and a derived class agree on an inherited property next to hidden fields") {
    CHECK(run_capture(R"(
module t;
  class base;
    rand bit [3:0] r;
    logic [7:0] \$rand.a , b;
    function void show(); $write("%h %h ", \$rand.a , b); endfunction
  endclass
  class derived extends base;
    randc bit [3:0] c;
    logic [7:0] own = 8'h77;
  endclass
  base h;
  derived d;
  initial begin
    d = new;
    h = d;
    d.\$rand.a = 8'hz1;
    h.b = 8'hz2;
    h.show();
    $display("%h %h %h", d.\$rand.a , d.b, d.own);
  end
endmodule
)") == "z1 z2 z1 z2 77\n");
}

// The commit of a nonblocking assignment releases the old elements, and it does so for all the
// containers of a signal in one layout.
TEST_CASE("containers of one struct that are assigned nonblocking are stored alike") {
    constexpr std::string_view source = R"(
module t;
  typedef struct { logic [63:0] v; string s; } elem_t;
  typedef struct { elem_t a [$]; elem_t b [$]; } pair_t;
  pair_t p;
  elem_t x [$], y [$];
  initial begin
    x.push_back('{64'h1, "a string that is too long to be stored inline"});
    y.push_back('{64'hz, "another string that is too long to be stored inline"});
    repeat (3) begin
      p.a <= x;
      p.b <= y;
      #1;
    end
    $display("%h %h %s", p.a[0].v, p.b[0].v, p.b[0].s);
  end
endmodule
)";
    const LowerResult          r      = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    ir::Module& m = *r.module;
    ir::mark_never_z(m, ir::analyze(m), /*elide=*/true);
    const auto fields = m.pool.struct_fields(std::get<ir::Type>(m.pool.get(signal_type(m, "p"))).fields_id);
    CHECK(std::get<ir::Type>(m.pool.get(fields[0].type)).element ==
          std::get<ir::Type>(m.pool.get(fields[1].type)).element);
    CHECK(run_capture(source) ==
          "0000000000000001 zzzzzzzzzzzzzzzz another string that is too long to be stored inline\n");
}

TEST_CASE("$sscanf seeds a 4-state member of an unpacked struct") {
    const Analyzed a = analyze(R"(
        typedef struct { logic [3:0] f; bit [3:0] g; } s_t;
        module top;
            s_t         st;
            logic [3:0] fwd;
            int         n;
            initial begin
                n   = $sscanf("zzzz", "%b", st.f);
                fwd = st.f;
            end
        endmodule
    )");
    CHECK(a.z("fwd"));
}

TEST_CASE("an exported subroutine's 4-state input and inout formals are seeded: C can pass z") {
    const Analyzed a = analyze(R"(
        module top;
            logic [7:0] s4, io4, o4;
            bit   [7:0] s2;
            export "DPI-C" function set4;
            export "DPI-C" function set2;
            function void set4(input logic [7:0] v, inout logic [7:0] x, output logic [7:0] y);
                s4  = v;
                io4 = x;
                y   = 8'h01;
            endfunction
            function void set2(input bit [7:0] v);
                s2 = v;
            endfunction
            initial o4 = 8'h00;
        endmodule
    )");
    CHECK(a.z("s4"));
    CHECK(a.z("io4"));
    CHECK(!a.z("s2"));
}

// The facts above decide a slot's layout, and a wrong "never z" is a silent wrong
// value. These run the designs, so a lost z shows up as the x it decays to.
TEST_CASE("z read out of a constant table, a container element or a scanf target survives") {
    constexpr std::string_view src = R"(
        typedef struct { int n; logic [3:0] f; } t_t;
        typedef struct { logic [3:0] f; } s_t;
        module top;
            localparam logic [3:0] X[0:3] = '{4'b10x1, 4'bzzzz, 4'h5, 4'bx0z1};
            localparam t_t         P[0:1] = '{'{1, 4'bx01z}, '{3, 4'hF}};
            s_t   q[$];
            s_t   d[];
            s_t   a[int];
            s_t   st;
            logic [3:0] v, vq, vd, va, vs;
            integer i, n;
            initial begin
                for (i = 0; i < 4; i = i + 1) begin
                    v = X[i];
                    $write("%b ", v);
                end
                $write("\n");
                for (i = 0; i < 2; i = i + 1) begin
                    v = P[i].f;
                    $write("%b ", v);
                end
                $write("\n");
                q.push_back('{f: 4'bz1x0});
                d = new[1];
                d[0].f = 4'b1zx0;
                a[3].f = 4'bzz01;
                n = $sscanf("1z0x", "%b", st.f);
                vq = q[0].f;
                vd = d[0].f;
                va = a[3].f;
                vs = st.f;
                $display("%b %b %b %b", vq, vd, va, vs);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "10x1 zzzz 0101 x0z1 \n"
          "x01z 1111 \n"
          "z1x0 1zx0 zz01 1z0x\n");
}
