#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"

using namespace clotho;
using test::check_rejected;
using test::run_capture;

// $display formatting per LRM §21.2.1: automatic sizing, field widths, x/z
// casing, %m, empty arguments, radix task variants. Expectations are
// cross-checked against Icarus Verilog except where noted. iverilog deviates
// from the LRM's own examples on explicit widths for h/o/b; Clotho follows the
// LRM (docs/LRM_NOTES.md, note 31).

// `-` left-justifies with trailing spaces, an extension beyond the LRM's format
// list (docs/LRM_NOTES.md, note 30).
TEST_CASE("left justification") {
    CHECK(run_capture(R"(
        module m;
            initial begin
                $display(":%-5d:", 8'd7);
                $display(":%-5s:", "ab");
                $display(":%5s:", "ab");
            end
        endmodule
    )") == ":7    :\n:ab   :\n:   ab:\n");
}

// LRM 21.2.1.1, 21.2.1.7: an unpacked array of byte is text, from its left bound. A zero byte
// prints nothing before the first character or after the last one; between two characters it
// prints as in a packed value (docs/LRM_NOTES.md, note 33).
TEST_CASE("an unpacked array of byte prints as a string") {
    CHECK(run_capture(R"(
        module m;
            byte          fixed [6:0] = '{0, "a", 0, " ", "b", 0, 0};
            byte          zeros [0:2];
            byte unsigned queue [$]   = '{"q"};
            byte          dyn []      = '{0, "d", "y", 0};
            byte          empty [];
            initial begin
                $display("[%s][%4s][%s][%s][%s][%3s]", fixed, queue, dyn[1:1], empty, zeros, zeros);
                $display(queue, "|", dyn);
                $strobe("strobe %s", queue);
                queue[0] = "s";
                #1 $monitor("monitor %s", queue);
                #1 queue.push_back("r");
                #1 queue[0] = "z";
                #1 $display($sformatf("<%s>", queue));
            end
        endmodule
    )") == std::string("[a\0 b][   q][d][][][   ]\nq|dy\nstrobe s\nmonitor s\nmonitor sr\nmonitor zr\n<zr>\n", 76));
}

// A named fork is a named block (LRM 9.3.4; 9.3.5 for a label before `fork`), so it
// is a scope %m names, for each of its children, its declarations and the deferred
// prints and action blocks inside them; an unnamed fork adds nothing. Nested forks
// and begin blocks stack, and every instance of the module prints its own path.
// Expected output is Icarus Verilog 13's, verified byte for byte with the delays
// ordering what a scheduler leaves free.
TEST_CASE("%m inside a named fork names the fork") {
    CHECK(run_capture(R"(
        module leaf #(parameter int D = 0);
            logic x = 0;
            initial begin : outer
                #D;
                fork : FJ $display("join %m"); join
                fork : FA $display("join_any %m"); join_any
                #1 fork : FN $display("join_none %m"); join_none
                #1 fork $display("unnamed %m"); join
                #1 fork : F1
                    fork : F2
                        begin : B
                            $display("nested %m");
                            #1 fork : F3 $display("deep %m"); join
                        end
                        #2 $display("in F2 %m");
                    join
                join
                #1 fork : D1
                    begin
                        $display("sformatf %s", $sformatf("%m"));
                        assert (x) else $display("assert %m");
                    end
                join
                #1 fork : S $strobe("strobe %m"); join
                #1 fork : M $monitor("monitor %m"); join
            end
            for (genvar i = 0; i < 2; i++) begin : g
                initial #(D + 20 + i) fork : F begin : B $display("gen %m"); end join
            end
        endmodule
        module top;
            leaf #(0)   a();
            leaf #(100) b();
        endmodule
    )") == "join top.a.outer.FJ\njoin_any top.a.outer.FA\njoin_none top.a.outer.FN\n"
           "unnamed top.a.outer\nnested top.a.outer.F1.F2.B\ndeep top.a.outer.F1.F2.B.F3\n"
           "in F2 top.a.outer.F1.F2\nsformatf top.a.outer.D1\nassert top.a.outer.D1\n"
           "strobe top.a.outer.S\nmonitor top.a.outer.M\ngen top.a.g[0].F.B\ngen top.a.g[1].F.B\n"
           "join top.b.outer.FJ\njoin_any top.b.outer.FA\njoin_none top.b.outer.FN\n"
           "unnamed top.b.outer\nnested top.b.outer.F1.F2.B\ndeep top.b.outer.F1.F2.B.F3\n"
           "in F2 top.b.outer.F1.F2\nsformatf top.b.outer.D1\nassert top.b.outer.D1\n"
           "strobe top.b.outer.S\nmonitor top.b.outer.M\ngen top.b.g[0].F.B\ngen top.b.g[1].F.B\n");
}

// The same inside a task, a function and a class method: the fork's name follows the
// subroutine's (LRM 21.2.1.5), and a task a child calls still names itself. Icarus
// Verilog 13 is no oracle here (it drops the fork's name inside a task), so the LRM
// decides.
TEST_CASE("%m inside a named fork in a subroutine names the subroutine then the fork") {
    CHECK(run_capture(R"(
        module t;
            task automatic tk; $display("tk %m"); endtask
            task automatic tsk;
                fork : TF
                    $display("task fork %m");
                    #1 tk();
                join
            endtask
            task automatic tsk2;
                fork : TF begin : B $display("task fork block %m"); end join
            endtask
            function automatic void fn;
                fork : FF $display("function fork %m"); join_none
            endfunction
            class C;
                task run;
                    fork : CF
                        $display("method fork %m");
                    join
                endtask
            endclass
            initial begin
                C c;
                c = new();
                fork : F tk(); join
                tsk();
                tsk2();
                fn();
                #1;
                c.run();
            end
        endmodule
    )") == "tk t.tk\ntask fork t.tsk.TF\ntk t.tk\ntask fork block t.tsk2.TF.B\n"
           "function fork t.fn.FF\nmethod fork t.C::run.CF\n");
}

// A method is a scope of its class (LRM 21.2.1.5 names the subroutine invoking %m;
// 8.3 makes the class a scope; 37.10 joins package, $unit and class scopes with
// "::"): `t.C::run`. The defining class names a virtual method called through a base
// handle. Covers static, constructor-adjacent randomize callbacks, a parameterized
// class, an extern method, a nested class, a package class, a $unit class, and
// constant `$sformatf("%m")` evaluated by slang.
TEST_CASE("%m inside a class method names the class") {
    CHECK(run_capture(R"(
        package pk;
            function automatic void f();
                localparam string S = $sformatf("%m");
                $display("pkg_fn %m %s", S);
            endfunction
            class P;
                function void run();
                    localparam string S = $sformatf("%m");
                    $display("pkg %m %s", S);
                endfunction
            endclass
        endpackage
        function automatic void uf();
            localparam string S = $sformatf("%m");
            $display("unit_fn %m %s", S);
        endfunction
        class U;
            function void run();
                localparam string S = $sformatf("%m");
                $display("unit %m %s", S);
            endfunction
        endclass
        module t;
            class B; virtual function void v(); $display("base %m"); endfunction endclass
            class C extends B;
                rand int x;
                function void run();
                    localparam string S = $sformatf("%m");
                    $display("run %m %s", S);
                    begin : NB $display("block %m"); end
                    $display("sformatf %s", $sformatf("%m"));
                endfunction
                task tr; fork : F $display("fork %m"); join endtask
                static function void s(); $display("static %m"); endfunction
                virtual function void v(); $display("derived %m"); endfunction
                extern function void e();
                function void pre_randomize(); $display("pre %m"); endfunction
                function void post_randomize(); $display("post %m"); endfunction
                class N; function void run(); $display("nested %m"); endfunction endclass
            endclass
            function void C::e(); $display("extern %m"); endfunction
            class Q #(int W = 1); function void run(); $display("param %m"); endfunction endclass
            initial begin
                C c = new;
                B b = c;
                C::N n = new;
                Q#(8) q = new;
                pk::P p = new;
                U u = new;
                c.run(); c.tr(); C::s(); b.v(); c.e(); void'(c.randomize());
                n.run(); q.run(); pk::f(); p.run(); uf(); u.run();
            end
        endmodule
    )") == "run t.C::run t.C::run\nblock t.C::run.NB\nsformatf t.C::run\nfork t.C::tr.F\n"
           "static t.C::s\nderived t.C::v\nextern t.C::e\npre t.C::pre_randomize\n"
           "post t.C::post_randomize\nnested t.C::N::run\nparam t.Q::run\n"
           "pkg_fn pk::f pk::f\npkg pk::P::run pk::P::run\n"
           "unit_fn $unit::uf $unit::uf\nunit $unit::U::run $unit::U::run\n");
}

// `%m` keeps the backslash and trailing space of escaped identifiers (including
// keywords) and leaves valid simple identifiers bare (LRM 5.6.1, 23.6). Constant
// `$sformatf("%m")` evaluated by slang must match. A `%` in an escaped name is
// text, not a conversion.
TEST_CASE("%m prints escaped names with backslash and space and keeps % literal") {
    CHECK(run_capture(R"(
        module leaf;
            localparam string S = $sformatf("%m|");
            initial $display("in %m|%s", S);
        endmodule
        module mid;
            leaf u ();
        endmodule
        module top;
            leaf \u%d ();
            leaf \v%s ();
            leaf \a+b ();
            leaf \wire ();
            leaf \cpu3 ();
            mid \c*d ();
        endmodule
    )") == "in top.\\u%d |top.\\u%d |\nin top.\\v%s |top.\\v%s |\n"
           "in top.\\a+b |top.\\a+b |\nin top.\\wire |top.\\wire |\n"
           "in top.cpu3|top.cpu3|\nin top.\\c*d .u|top.\\c*d .u|\n");
}

TEST_CASE("%m escapes generate blocks, subroutines, classes, packages and named blocks") {
    CHECK(run_capture(R"(
        package \p+k ;
            function automatic void \f+n ();
                $display("pk %m");
            endfunction
        endpackage
        module leaf;
            initial $display("arr %m");
        endmodule
        module top;
            leaf \m+a [0:1] ();
            if (1) begin : \g+1
                initial begin : \b+1
                    $display("blk %m");
                end
            end
            for (genvar i = 0; i < 1; i++) begin : \wire
                initial $display("gen %m");
            end
            class \c+1 ;
                static function void \s+1 ();
                    $display("cls %m");
                endfunction
            endclass
            initial begin
                \p+k ::\f+n ();
                \c+1 ::\s+1 ();
            end
        endmodule
    )") == "arr top.\\m+a [0]\narr top.\\m+a [1]\nblk top.\\g+1 .\\b+1 \n"
           "gen top.\\wire [0]\npk \\p+k ::\\f+n \ncls top.\\c+1 ::\\s+1 \n");
}

// -- Rejections: everything unimplemented fails loudly at lower time --

TEST_CASE("unsupported or invalid format specifiers are rejected") {
    SUBCASE("undefined letter") {
        // slang diagnoses this at elaboration, before Clotho's own guard.
        check_rejected(R"(
            module m;
                initial $display("%q", 1);
            endmodule
        )", "unknown format specifier '%q'");
    }
    SUBCASE("%v strength") {
        check_rejected(R"(
            module m;
                wire w;
                initial $display("%v", w);
            endmodule
        )", "%v (net signal strength) is not supported");
    }
    SUBCASE("%p of a scalar renders its decimal value") {
        CHECK(run_capture(R"(
            module m;
                initial $display("%p", 1);
            endmodule
        )") == "1\n");
    }
    SUBCASE("integral under a real specifier converts (LRM 6.12.1)") {
        CHECK(run_capture(R"(
            module m;
                initial $display("%f", 1);
            endmodule
        )") == "1.000000\n");
    }
    SUBCASE("precision on an integer conversion") {
        // slang diagnoses this at elaboration, before Clotho's own guard.
        check_rejected(R"(
            module m;
                initial $display("%5.2d", 1);
            endmodule
        )", "floating point format specifier options used on non-floating point field");
    }
    SUBCASE("specifier without an argument") {
        // slang diagnoses this at elaboration; Clotho's own count check backs
        // it up for the $swrite-style interleaved forms slang cannot see.
        check_rejected(R"(
            module m;
                initial $display("%d %d", 1);
            endmodule
        )", "no argument provided for '%d'");
    }
    SUBCASE("width on %u") {
        // slang diagnoses this at elaboration, before Clotho's own guard.
        check_rejected(R"(
            module m;
                initial $display("%8u", 32'h1);
            endmodule
        )", "field width not allowed on '%u'");
    }
}

TEST_CASE("%p renders unpacked aggregates as assignment patterns (LRM 21.2.1.6)") {
    // `'{...}` with struct member names and decimal leaves: the clause prints a
    // singular element "as [it] would unformatted", which 21.2.1.1 makes decimal
    // (docs/LRM_NOTES.md, note 32). Verilator instead tags leaves `'h`.
    SUBCASE("fixed unpacked array") {
        CHECK(run_capture(R"(
            module m;
                int arr [0:3];
                int i;
                initial begin
                    for (i = 0; i < 4; i++) arr[i] = i * 10;
                    $display("%p", arr);
                end
            endmodule
        )") == "'{0, 10, 20, 30}\n");
    }
    SUBCASE("nested array of struct, and interleaved specs") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { logic [7:0] a; int b; } s_t;
                s_t sarr [0:1];
                initial begin
                    sarr[0].a = 8'h1; sarr[0].b = 1;
                    sarr[1].a = 8'h2; sarr[1].b = 2;
                    $display("x=%0d v=%p y=%0d", 7, sarr, 9);
                end
            endmodule
        )") == "x=7 v='{'{a:1, b:1}, '{a:2, b:2}} y=9\n");
    }
    SUBCASE("real, string, and string-literal leaves") {
        // The clause's remaining per-element rules: a string "enclosed in quotes",
        // a real as it would print unformatted. A bare string literal is an
        // integral packed value (LRM 5.9), so it needs the literal's own text, not
        // its decimal value.
        CHECK(run_capture(R"(
            module m;
                typedef struct { real r; string s; int n; } s_t;
                s_t v;
                string t;
                initial begin
                    v = '{1.5, "hi", -3};
                    t = "top";
                    $display("%p %p %p %p", v, t, "lit", 1.0/3.0);
                end
            endmodule
        )") == "'{r:1.5, s:\"hi\", n:-3} \"top\" \"lit\" 0.333333\n");
    }
}

// `%0p` is a SEPARATE specifier in 21.2.1.6, not a width applied to `%p`: it "shall
// print aggregate expressions ... in a shorter, implementation specific form". slang
// enforces the distinction ("Pattern args allow the zero-pad specifier"; every other
// width and left-justify is rejected for %p).
//
// The 0 reads as it does elsewhere -- drop the %d-width padding on integral leaves --
// and clotho's `%p` already renders every leaf minimally, so the two forms coincide.
// Pinned because the equality is a decision, not an accident: were `%p` ever to adopt
// padded leaves, `%0p` would have to keep the minimal ones. Verilator agrees the two
// are identical; iverilog cannot `%p` an aggregate at all, so it is no oracle here.
TEST_CASE("%0p is the shorter form of %p (LRM 21.2.1.6)") {
    // A scalar operand is the case the padding question actually bites: a bare %d of
    // an int pads to 11 columns, and neither %p nor %0p may.
    SUBCASE("scalar, struct and array agree with %p") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; byte b; } s_t;
                s_t s; int arr [0:1]; int i;
                initial begin
                    s.a = 7; s.b = -3; arr[0] = 1; arr[1] = -2; i = 42;
                    $display("%p|%p|%p", s, arr, i);
                    $display("%0p|%0p|%0p", s, arr, i);
                end
            endmodule
        )") == "'{a:7, b:-3}|'{1, -2}|42\n"
               "'{a:7, b:-3}|'{1, -2}|42\n");
    }
    // The token is 3 characters, so the splice has to use the spec's real length: a
    // fixed 2 leaves a stray `p`. Mixed with `%p` it also pins that the FIFO order
    // survives, and the `%%p` escape is not mistaken for a conversion to splice over.
    SUBCASE("token length: mixed with %p and after a %%p escape") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; } s_t;
                s_t s; int arr [0:1];
                initial begin
                    s.a = 5; arr[0] = 1; arr[1] = 2;
                    $display("%0p-%p-%0d", s, arr, 9);
                    $display("%%p=%0p", s);
                end
            endmodule
        )") == "'{a:5}-'{1, 2}-9\n"
               "%p='{a:5}\n");
    }
}

// `%p` of a class handle. 21.2.1.6 describes %p over aggregate VALUES and a handle is
// not one, so the form is implementation-defined; clotho prints `null` for a null
// handle and the class name otherwise, at every depth. That uniformity is what makes
// it cycle-safe -- UVM's graphs are cyclic (uvm_component holds m_parent and
// m_children), so expanding properties would not terminate. Verilator 5.050 expands a
// direct operand (`'{x:'h5}`) but prints the type name inside a container
// (`'{t::C}`), so there is no consistent reference behaviour to match.
TEST_CASE("%p of a class handle prints null or the class name") {
    const std::string out = run_capture(R"(
        module m;
            class Inner;
                int y = 9;
            endclass
            class Outer;
                int   x = 5;
                Inner i;
            endclass
            typedef struct { int a; Outer h; } st;
            Outer o, nul;
            st    s;
            initial begin
                o = new;
                o.i = new;
                $display("null:   %p", nul);
                $display("live:   %p", o);
                s.a = 3;
                s.h = o;
                $display("member: %p", s);
                s.h = null;
                $display("mnull:  %p", s);
            end
        endmodule
    )");
    CHECK(out == "null:   null\nlive:   Outer\nmember: '{a:3, h:Outer}\nmnull:  '{a:3, h:null}\n");
}

// A class handle under an integral conversion, and an event as a bare argument
// (slang accepts no conversion but %p for an event). The form is ours to choose,
// and it is the object's identity number: 1 for the first object anything asked
// the number of, 2 for the next, 0 for null. The address is not printed because it
// differs from run to run. The same number orders an associative array keyed by
// the handle, so `b`, formatted first, is also the first key.
TEST_CASE("a handle under an integral conversion prints its identity number") {
    const std::string out = run_capture(R"(
        module m;
            class C; int x; endclass
            C     a, b, n;
            event e;
            int   by_obj [C];
            initial begin
                a = new;
                b = new;
                $display("%0d %0d %0d", b, a, b);
                $display("%0d", n);
                $display(e);
                by_obj[a] = 10;
                by_obj[b] = 20;
                foreach (by_obj[k]) $write("%0d ", by_obj[k]);
                $display;
            end
        endmodule
    )");
    CHECK(out == "1 2 1\n0\n                   3\n20 10 \n");
}

// `%p` of a chandle, an event and a virtual-interface handle. This used to be
// refused loud, which was a refusal of an LRM `shall`: 21.2.1.6 says "a chandle,
// class handle, interface class handle, event, or virtual interface shall print its
// value in an implementation-dependent format, except that a null handle value shall
// print the word null". Only the non-null form is ours to choose, and it is chosen
// the same way the class-handle case above was -- the NAME of what the handle points
// at, at every depth, which is cycle-safe by construction:
//
//   a chandle -> `chandle`, an event -> `event` (LRM 6.14 / 15.5 give these types no
//   other name), a virtual interface -> the interface DEFINITION's name.
//
// The instance's hierarchical path was weighed for the virtual interface and rejected:
// it is instance identity where the class arm prints a type, and the handle is a
// context-record address with no runtime path table behind it. A raw pointer value
// was rejected because it is unstable across runs.
//
// libc malloc is the no-.so probe for a NON-NULL chandle: without DPI every chandle
// in a design is null (LRM 6.14 admits assignment only from another chandle or null),
// so it is the only way to exercise the non-null arm at run time.
TEST_CASE("%p of a chandle / event / virtual-interface handle (LRM 21.2.1.6)") {
    SUBCASE("direct operand, struct member and fixed-array element") {
        const std::string out = run_capture(R"(
            interface some_if;
                logic [7:0] d;
            endinterface
            module m;
                import "DPI-C" function chandle malloc(input longint size);
                import "DPI-C" function void    free(input chandle p);
                typedef struct { int a; chandle c; event e; virtual some_if v; } st;
                some_if bus();
                chandle         ch, chnul;
                event           ev, evnul;
                virtual some_if vif, vifnul;
                st              s;
                chandle         ca [0:1];
                event           ea [0:1];
                virtual some_if va [0:1];
                initial begin
                    ch    = malloc(64);
                    vif   = bus;
                    evnul = null;
                    $display("cnull: %p", chnul);
                    $display("clive: %p", ch);
                    $display("enull: %p", evnul);
                    $display("elive: %p", ev);
                    $display("vnull: %p", vifnul);
                    $display("vlive: %p", vif);
                    s = '{7, ch, ev, vif};
                    $display("mem:   %p", s);
                    s = '{7, null, null, null};
                    $display("mnul:  %p", s);
                    ca[1] = ch;
                    ea[0] = null;
                    va[1] = bus;
                    $display("arr:   %p %p %p", ca, ea, va);
                    $display("arr0:  %0p %0p %0p", ca, ea, va);
                    free(ch);
                end
            endmodule
        )");
        // An `event` declared without an initializer is bound to a NEW object (LRM
        // Table 6-7), so `ev` and `ea[1]` are non-null while an explicit `null` is not.
        CHECK(out == "cnull: null\n"
                     "clive: chandle\n"
                     "enull: null\n"
                     "elive: event\n"
                     "vnull: null\n"
                     "vlive: some_if\n"
                     "mem:   '{a:7, c:chandle, e:event, v:some_if}\n"
                     "mnul:  '{a:7, c:null, e:null, v:null}\n"
                     "arr:   '{null, chandle} '{null, event} '{null, some_if}\n"
                     "arr0:  '{null, chandle} '{null, event} '{null, some_if}\n");
    }
    // A handle in a container prints as one anywhere does, `null` or what its type
    // refers to, never the handle word.
    SUBCASE("an event container element renders its name, not the handle word") {
        const std::string out = run_capture(R"(
            module m;
                event e0, e1;
                event q [$];
                event da [];
                event aa [int];
                initial begin
                    q.push_back(e0);
                    q.push_back(null);
                    da = new[2];
                    aa[3] = e1;
                    aa[9] = null;
                    $display("q:   %p", q);
                    $display("da:  %p", da);
                    $display("aa:  %p", aa);
                    $display("q0:  %0p", q);
                end
            endmodule
        )");
        // A dynamic array's elements are constructed, not defaulted to null (LRM
        // Table 6-7 again, via rt_elem_event), so `new[2]` yields two live events.
        CHECK(out == "q:   '{event, null}\n"
                     "da:  '{event, event}\n"
                     "aa:  '{3:event, 9:null}\n"
                     "q0:  '{event, null}\n");
    }
    // A queue / dynamic / associative array of chandles now lowers (the
    // container-element-type entry in docs/TODO.md); a virtual-interface handle is
    // the one still refused at TYPE lowering rather than by `%p`, tracked by the
    // same entry. `elem_is_handle` needed no change to print the chandle case --
    // it was already built chandle-aware, ahead of guard_container_element
    // catching up (the comment above this SUBCASE). libc malloc is the no-.so
    // probe for a non-null chandle.
    SUBCASE("a queue of chandles renders its element, no longer refused by the container") {
        const std::string out = run_capture(R"(
            module m;
                import "DPI-C" function chandle malloc(input longint size);
                import "DPI-C" function void    free(input chandle p);
                chandle q[$];
                chandle ch;
                initial begin
                    ch = malloc(8);
                    q.push_back(ch);
                    q.push_back(null);
                    $display("q: %p", q);
                    free(ch);
                end
            endmodule
        )");
        CHECK(out == "q: '{chandle, null}\n");
    }
    // A queue of virtual-interface handles renders each element as a direct
    // operand does: the interface name, or null.
    SUBCASE("a queue of virtual-interface handles renders its elements") {
        const std::string out = run_capture(R"(
            interface some_if; logic d; endinterface
            module m;
                some_if bus();
                virtual some_if q [$];
                initial begin
                    q.push_back(bus);
                    q.push_back(null);
                    $display("q: %p", q);
                end
            endmodule
        )");
        CHECK(out == "q: '{some_if, null}\n");
    }
    // A RUNTIME format string marshals its arguments through `rt_arg`, which carries
    // one integral / real / string value, and the frontend cannot know which specifier
    // an argument will meet -- so it cannot pre-render the handle either. That is not
    // hypothetical: `$display("%d", ch)` is accepted and prints the handle word, so a
    // handle genuinely may meet a numeric conversion and a pre-rendered name would be
    // wrong text. The refusal stays, and this pins that it names the type precisely.
    SUBCASE("a runtime format string refuses a handle argument, accurately") {
        check_rejected(R"(
            interface some_if; logic [7:0] d; endinterface
            module m;
                some_if bus();
                virtual some_if vif;
                string f, s;
                initial begin
                    vif = bus;
                    f   = "%p";
                    s   = $sformatf(f, vif);
                end
            endmodule
        )", "argument 2 is a virtual interface handle, which a runtime format string cannot render");
    }
}

// The uvm_resource#(T) shape (uvm-core/src/base/uvm_resource.svh:93): a parameterized
// class whose only view of T is `$sformatf("%p", val)`, specialized at
// T = virtual some_if by every `uvm_config_db#(virtual X)` in every UVM testbench.
// This exact site was the refusal that motivated the work, so it is pinned end to end
// rather than only through the pieces above.
TEST_CASE("%p of a virtual interface through a class parameter (uvm_resource shape)") {
    const std::string out = run_capture(R"(
        interface some_if;
            logic [7:0] d;
        endinterface
        class res #(type T = int);
            T val;
            virtual function string m_value_as_string();
                return $sformatf("%p", val);
            endfunction
        endclass
        module top;
            some_if bus();
            res #(virtual some_if) r;
            res #(int)             ri;
            initial begin
                r = new;
                ri = new;
                $display("unset: %s", r.m_value_as_string());
                r.val = bus;
                $display("bound: %s", r.m_value_as_string());
                ri.val = 42;
                $display("int:   %s", ri.m_value_as_string());
            end
        endmodule
    )");
    CHECK(out == "unset: null\nbound: some_if\nint:   42\n");
}

TEST_CASE("%p prints an element of any type the same way in every container (LRM 21.2.1.6)") {
    // "An unpacked data type is traversed until reaching a singular data type."
    constexpr std::string_view src = R"(
        module m;
            typedef enum {X, Y} e_t;
            typedef struct packed { logic [3:0] a; logic b; } p_t;
            typedef union packed { struct packed {bit [3:0] a, b;} s; bit [7:0] r; } u_pt;
            class C; endclass
            typedef union tagged { p_t p; e_t e; void v; } u_t;
            e_t q[$] = '{Y, X}, d[] = '{Y, e_t'(-1)}, f[2] = '{Y, X};
            p_t s[$] = '{5'b10101};
            p_t [1:0] w[$] = '{10'b1010100001};
            union packed { struct packed {bit [3:0] a, b;} s; bit [7:0] r; } pu[$] = '{8'h12};
            struct { e_t e[$]; p_t p; u_t u[2]; } st[1];
            typedef int int2_t[2];
            int m[e_t], by_array[int2_t];
            typedef struct { int a; C h; } h_t;
            h_t hq[$] = '{'{1, null}};
            C cq[$][$];
            struct packed { u_pt u; bit [3:0] n; } in_packed = 12'h123;
            p_t a[int];
            initial begin
                st[0].e = '{Y};
                st[0].p = 5'b00011;
                st[0].u[0] = tagged p 5'b10101;
                st[0].u[1] = tagged e Y;
                m[Y] = 3;
                by_array['{1, 2}] = 5;
                cq.push_back('{null});
                a[4] = 5'b10101;
                $display("%p %p %p", q, d, f);
                $display("%p %p %p", s, w, pu);
                $display("%p", st);
                $display("%p %p %p", m, a, by_array);
                $display("%p %p %p", hq, cq, in_packed);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "'{Y, X} '{Y, -1} '{Y, X}\n"
                              "'{'{a:10, b:1}} '{673} '{18}\n"
                              "'{'{e:'{Y}, p:'{a:1, b:1}, u:'{'{p:'{a:10, b:1}}, '{e:Y}}}}\n"
                              "'{Y:3} '{4:'{a:10, b:1}} '{'{1, 2}:5}\n"
                              "'{'{a:1, h:null}} '{'{null}} '{u:18, n:3}\n");
}

TEST_CASE("%p prints a string as a literal that holds it (LRM 21.2.1.6, 5.9)") {
    constexpr std::string_view src = R"(
        module m;
            string s = "a\"b\\c\n1";
            string ctl = "\t\v\f\a\0011";
            string q[$], f[1], k[string];
            struct { string s; } st;
            initial begin
                q = '{s};
                f[0] = s;
                st.s = s;
                k["k\"1"] = s;
                $display("%p %p %p", s, q, f);
                $display("%p %p", st, k);
                $display("%p|%p|%0d", "50%d", "x\"y", 7);
                $display("%p", ctl);
            end
        endmodule
    )";
    CHECK(run_capture(src) == R"("a\"b\\c\n1" '{"a\"b\\c\n1"} '{"a\"b\\c\n1"}
'{s:"a\"b\\c\n1"} '{"k\"1":"a\"b\\c\n1"}
"50%d"|"x\"y"|7
"\t\v\f\a\0011"
)");
}

TEST_CASE("%P is %p (LRM 21.2.1.1, Table 21-1)") {
    constexpr std::string_view src = R"(
        module m;
            typedef enum {ON, OFF} sw_t;
            struct { int a, b; } st = '{1, 2};
            sw_t e = OFF;
            initial $display("%P|%0P|%P|%%P|%0d", "abc", e, st, 7);
        endmodule
    )";
    CHECK(run_capture(src) == "\"abc\"|OFF|'{a:1, b:2}|%P|7\n");
}

TEST_CASE("$strobe and $monitor print a %p argument when the value changes (LRM 21.2.2, 21.2.3)") {
    // 4'b1x00 and 4'b1x01 both print X in decimal, and both changes are changes.
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] f[1];
            logic [3:0] q[$];
            int n[$][$] = '{'{1}};
            class C; endclass
            C a = new, b = new, h;
            initial begin
                f[0] = 4'b1x00;
                h = a;
                $monitor("%p %p %p %p", f, q, n, h);
                #1 f[0] = 4'b1x01;
                #1 q.push_back(4'b1x00);
                #1 q[0] = 4'b1x01;
                #1 q[0] = 2;
                #1 n[0].push_back(2);
                // another object of the same class prints alike and is a change
                #1 h = b;
                #1 $strobe("strobe %p", q);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "'{X} {} '{'{1}} C\n'{X} {} '{'{1}} C\n'{X} '{X} '{'{1}} C\n"
                              "'{X} '{X} '{'{1}} C\n'{X} '{2} '{'{1}} C\n'{X} '{2} '{'{1, 2}} C\n"
                              "'{X} '{2} '{'{1, 2}} C\nstrobe '{2}\n");
}

// LRM 21.2.1.6: "a null handle value shall print the word null".
TEST_CASE("%p of null prints null") {
    const std::string out = run_capture(R"(
        module m;
            bit c = 1;
            chandle ch = null;
            initial $display("%p %0p %p %p", null, null, c ? null : null, ch);
        endmodule
    )");
    CHECK(out == "null null null null\n");
}

// LRM 6.24.1, 6.24.3, 21.2.1.6: %p prints the cast's type and value, not the operand's.
TEST_CASE("%p honors explicit and bit-stream casts") {
    const std::string out = run_capture(R"(
        module m;
            typedef bit [7:0] b8_t;
            typedef byte ba_t[4];
            typedef byte ba2_t[4];
            typedef struct { byte a; byte b; } pair_t;
            typedef struct { shortint x; } one_t;
            typedef struct { byte a; byte b; byte c; byte d; } quad_t;
            int iv[1] = '{32'h01020304};
            pair_t p = '{8'h01, 8'h02};
            ba_t b = '{1, 2, 3, 4};
            initial begin
                $display("%p %p %p %p %p", int'("a"), b8_t'("a"), "a", string'("a"), ba_t'(iv));
                $display("%p %p %p %p", pair_t'(16'h0102), one_t'(p), ba_t'(quad_t'(32'h01020304)), ba2_t'(b));
            end
        endmodule
    )");
    CHECK(out == "97 97 \"a\" \"a\" '{1, 2, 3, 4}\n"
                 "'{a:1, b:2} '{x:258} '{1, 2, 3, 4} '{1, 2, 3, 4}\n");
}

// LRM 21.2.1.7, 21.3.3, 21.2.1.1: constant %s and default formatting accept unpacked byte arrays.
TEST_CASE("constant $sformatf formats unpacked byte arrays under %s") {
    const std::string out = run_capture(R"(
        module m;
            localparam byte P[2] = '{"a", "c"};
            localparam byte D[] = '{"x", "y"};
            localparam byte Q[$] = '{"h", "i"};
            localparam byte E[$] = {};
            localparam byte Z[3] = '{0, "a", "c"};
            localparam byte R[1:0] = '{"o", "k"};
            localparam string L = "lit";
            function automatic string fmt();
                byte a[2] = '{"f", "n"};
                return $sformatf("%s", a);
            endfunction
            localparam string SP = $sformatf("%s", P);
            localparam string SD = $sformatf("%s", D);
            localparam string SQ = $sformatf("%s", Q);
            localparam string SE = $sformatf("%s", E);
            localparam string SZ = $sformatf("%5s", Z);
            localparam string SR = $sformatf("%s", R);
            localparam string SF = fmt();
            localparam string SL = $sformatf("%s", L);
            initial begin
                $display("[%s][%s][%s][%s][%s][%s][%s][%s]", SP, SD, SQ, SE, SZ, SR, SF, SL);
                if ($sformatf("%s", P) == "ac")
                    $display("eq");
            end
        endmodule
    )");
    CHECK(out == "[ac][xy][hi][][   ac][ok][fn][lit]\neq\n");
}

// LRM 6.16, 21.2.1.7: %s keeps non-leading NUL bytes (for width padding and raw targets),
// and string destinations drop them so constant and run-time $sformatf agree.
TEST_CASE("%s handles interior NUL bytes identically in constant and run-time $sformatf") {
    const std::string out = run_capture(R"(
        module m;
            localparam byte B[5] = '{0, "A", 0, "B", 0};
            localparam byte PAD[5] = '{"h", "i", 0, 0, 0};
            localparam string C = $sformatf("%s", 32'h00410042);
            localparam string C5 = $sformatf("%5s", 32'h00410042);
            localparam string CT = $sformatf("%5s", 32'h41420000);
            localparam string CB = $sformatf("%s", B);
            localparam string CB5 = $sformatf("%5s", B);
            localparam string CP4 = $sformatf("%4s", PAD);
            localparam string CX = $sformatf("%5s", 32'h41xx_4243);
            localparam string CZ = $sformatf("%5s", 32'h41zz_4243);
            localparam string CL = $sformatf("%-5s", "ab");
            string r, r5, rt, rb, rb5, rp4, rx, rz, rl, sf;
            reg [31:0] rv;
            byte ba[5] = '{0, "A", 0, "B", 0};
            byte pa[5] = '{"h", "i", 0, 0, 0};
            initial begin
                r = $sformatf("%s", 32'h00410042);
                r5 = $sformatf("%5s", 32'h00410042);
                rt = $sformatf("%5s", 32'h41420000);
                rb = $sformatf("%s", ba);
                rb5 = $sformatf("%5s", ba);
                rp4 = $sformatf("%4s", pa);
                rx = $sformatf("%5s", 32'h41xx_4243);
                rz = $sformatf("%5s", 32'h41zz_4243);
                rl = $sformatf("%-5s", "ab");
                $sformat(sf, "%s", 32'h00410042);
                $sformat(rv, "%s", 32'h00410042);
                $display("%0d %0d %0d", C.len(), r.len(), sf.len());
                $display("[%s][%s]", C, r);
                $display("%0d %0d [%s][%s]", C5.len(), r5.len(), C5, r5);
                $display("%0d %0d [%s][%s]", CT.len(), rt.len(), CT, rt);
                $display("%0d %0d [%s][%s]", CB.len(), rb.len(), CB, rb);
                $display("%0d %0d [%s][%s]", CB5.len(), rb5.len(), CB5, rb5);
                $display("%0d %0d [%s][%s]", CP4.len(), rp4.len(), CP4, rp4);
                $display("%0d %0d [%s][%s]", CX.len(), rx.len(), CX, rx);
                $display("%0d %0d [%s][%s]", CZ.len(), rz.len(), CZ, rz);
                $display("[%s][%s]", CL, rl);
                $display("%08h", rv);
                $display("%0d", $sformatf("%s", 32'h00410042).len());
            end
        endmodule
    )");
    CHECK(out == "2 2 2\n"
                 "[AB][AB]\n"
                 "4 4 [  AB][  AB]\n"
                 "3 3 [ AB][ AB]\n"
                 "2 2 [AB][AB]\n"
                 "4 4 [  AB][  AB]\n"
                 "4 4 [  hi][  hi]\n"
                 "4 4 [ ABC][ ABC]\n"
                 "4 4 [ ABC][ ABC]\n"
                 "[ab   ][ab   ]\n"
                 "00410042\n"
                 "2\n");
}

// LRM 21.2.1.6, 5.9, 10.10: constant %p matches run-time %p for strings, packed unions, and empty arrays.
TEST_CASE("constant $sformatf %p escapes strings, prints packed unions as numbers, and prints empty arrays as {}") {
    const std::string out = run_capture(R"(
        module m;
            typedef union packed { struct packed { bit [3:0] a, b; } s; bit [7:0] r; } u_t;
            typedef int amap_t[string];
            function automatic amap_t empty_map();
                amap_t m;
                return m;
            endfunction
            localparam string P = "a\"b\\c\n\t";
            localparam u_t U = 8'h12;
            localparam int Q[$] = {};
            localparam int D[] = {};
            localparam amap_t M = empty_map();
            localparam int NQ[$] = '{1, 2};
            localparam int A[string] = '{"k\"1": 5};
            localparam string F1 = $sformatf("%p %p %p %p %p", P, U, Q, D, M);
            localparam string F2 = $sformatf("%p %p %p", "x\"y", NQ, A);
            initial begin
                $display("%s", F1);
                $display("%p %p %p %p %p", P, U, Q, D, M);
                $display("%s", F2);
                $display("%p %p %p", "x\"y", NQ, A);
            end
        endmodule
    )");
    CHECK(out == R"("a\"b\\c\n\t" 18 {} {} {}
"a\"b\\c\n\t" 18 {} {} {}
"x\"y" '{1, 2} '{"k\"1":5}
"x\"y" '{1, 2} '{"k\"1":5}
)");
}
