#include <doctest/doctest.h>

#include <format>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a design and capture stdout (the process_test.cpp / class_test.cpp
// harness). Oracle policy per case, below.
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

std::string fails(std::string_view source) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    return r.diagnostic_text();
}

} // namespace

// -- semaphore as an ordinary object (LRM 8) -----------------------------------

// LRM 8.4: reaching a method through a null handle is a run-time error, not a
// segfault. Out of process, because it exits.
TEST_CASE("semaphore: a method on a null handle is a located fatal") {
    const char* src = "module t;\n"
                      "  semaphore s;\n"
                      "  initial s.put(1);\n"
                      "endmodule\n";
    const test::DesignRun run = test::run_design_captured(src);
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("dereference of a null class handle") != std::string::npos);
}

// -- mailbox #(T), non-blocking (LRM 15.4.1, 15.4.2, 15.4.4, 15.4.6, 15.4.8) ---

// `put` sends the message as it is then (LRM 15.4.3), and `peek` and `try_peek` copy it into the
// argument and leave the mailbox as it was (15.4.7, 15.4.8), so writing the sender's variable or
// the argument changes no message. 15.4 speaks of singular messages; Clotho also takes unpacked
// structs, arrays and containers, which behave the same.
TEST_CASE("mailbox: peek and try_peek copy a message of every type, and the mailbox keeps its own") {
    struct Message {
        const char* name;
        const char* decl;  // typedef of msg_t
        const char* set1;  // statements giving `x` the first message
        const char* set2;  // and a second, different one
        const char* show;  // a statement printing `x`
        const char* shown; // what it prints for the first message
    };
    constexpr Message messages[] = {
        { "integral", "typedef int msg_t;", "x = 11;", "x = 22;", "$display(\"%0d\", x);", "11\n" },
        { "string", "typedef string msg_t;", "x = \"one\";", "x = \"two\";", "$display(\"%s\", x);", "one\n" },
        { "unpacked struct",
          "typedef struct { int n; string s; int q[$]; } msg_t;",
          "x.n = 1; x.s = \"one\"; x.q = '{3};",
          "x.n = 2; x.s = \"two\"; x.q[0] = 4;",
          "$display(\"%0d %s %0d %0d\", x.n, x.s, x.q.size(), x.q[0]);",
          "1 one 1 3\n" },
        { "fixed array",
          "typedef int msg_t[3];",
          "x = '{1, 2, 3};",
          "x[0] = 4;",
          "$display(\"%0d %0d %0d\", x[0], x[1], x[2]);",
          "1 2 3\n" },
        { "fixed array of strings",
          "typedef string msg_t[2];",
          "x = '{\"a\", \"b\"};",
          "x[0] = \"c\";",
          "$display(\"%s %s\", x[0], x[1]);",
          "a b\n" },
        { "dynamic array",
          "typedef int msg_t[];",
          "x = '{1, 2};",
          "x[0] = 3;",
          "$display(\"%0d %0d\", x.size(), x[0]);",
          "2 1\n" },
        { "queue",
          "typedef int msg_t[$];",
          "x = '{1, 2};",
          "x[0] = 3;",
          "$display(\"%0d %0d\", x.size(), x[0]);",
          "2 1\n" },
    };
    for (const Message& msg : messages) {
        CAPTURE(msg.name);
        const std::string src   = std::string("`define DECL ") + msg.decl + "\n`define SET1(x) " + msg.set1 +
                                  "\n`define SET2(x) " + msg.set2 + "\n`define SHOW(x) " + msg.show + R"(
            module t;
                `DECL
                mailbox #(msg_t) m = new;
                msg_t v, w, u;
                int   r;
                initial begin
                    r = m.try_peek(w);  $display("empty %0d", r);
                    `SET1(v)
                    m.put(v);
                    `SET2(v)
                    m.peek(w);          `SHOW(w)
                    `SET2(w)
                    m.peek(u);          `SHOW(u)
                    `SET2(u)
                    r = m.try_peek(w);  $display("try_peek %0d", r > 0); `SHOW(w)
                    `SET2(w)
                    r = m.try_peek(u);  $display("try_peek %0d", r > 0); `SHOW(u)
                    $display("num %0d", m.num());
                    m.get(u);           `SHOW(u)
                    $display("num %0d", m.num());
                end
            endmodule
        )";
        const std::string first = msg.shown;
        CHECK(run_capture(src) == "empty 0\n" + first + first + "try_peek 1\n" + first + "try_peek 1\n" + first +
                                    "num 1\n" + first + "num 0\n");
    }
}

// `get` and `peek` take a `ref` argument (LRM 15.4.5, 15.4.7), which names the actual as it is at
// the call (13.5.2): an index that changes while the call blocks does not move the destination.
TEST_CASE("mailbox: a blocked get or peek writes the element its index named at the call") {
    CHECK(run_capture(R"(
        module t;
          typedef int q_t[$];
          mailbox #(int) gi = new, pi = new;
          mailbox #(q_t) gq = new, pq = new;
          int a[2], b[2];
          q_t c[2], d[2];
          int i = 0;
          initial gi.get(a[i]);
          initial pi.peek(b[i]);
          initial gq.get(c[i]);
          initial pq.peek(d[i]);
          initial begin
            #1 i = 1;
            #1 gi.put(5); pi.put(6); gq.put('{7}); pq.put('{8});
            #1 $display("%p %p %p %p", a, b, c, d);
          end
        endmodule
    )") == "'{5, 0} '{6, 0} '{'{7}, '{}} '{'{8}, '{}}\n");
}

// -- the payload matrix (LRM 15.4.3's "any singular expression") ----------------

// A mailbox as a class property and in a queue: an ordinary class handle either way.
TEST_CASE("mailbox: a handle in a class property and in a queue") {
    const std::string out = run_capture(R"(
        class agent;
          mailbox #(int) mb;
          function new(); mb = new(); endfunction
          task send(int v); mb.put(v); endtask
        endclass
        module t;
          agent          a;
          mailbox #(int) chans[$];
          initial begin
            int v, r;
            a = new();
            a.send(11);
            a.mb.get(v);
            $display("property v=%0d num=%0d", v, a.mb.num());
            chans.push_back(a.mb);
            r = chans[0].try_put(3);
            r = chans[0].try_get(v);
            $display("through a queue v=%0d", v);
          end
        endmodule
    )");
    CHECK(out == "property v=11 num=0\nthrough a queue v=3\n");
}

// -- what is refused, and why (each loud, each a TODO) --------------------------

// LRM 15.4.1: "The bound shall be positive. Negative bounds are illegal and can
// result in indeterminate behavior, but implementations can issue a warning."
// Clotho never silently accepts, so it reports -- at run time, because the bound
// need not be a constant.
TEST_CASE("mailbox: a negative bound is a located fatal") {
    const char* src = "module t;\n"
                      "  mailbox #(int) m;\n"
                      "  int nb;\n"
                      "  initial begin\n"
                      "    nb = -1;\n"
                      "    $display(\"before\");\n"
                      "    m = new(nb);\n"
                      "    $display(\"after\");\n"
                      "  end\n"
                      "endmodule\n";
    const test::DesignRun run = test::run_design_captured(src);
    CHECK(run.out.find("before") != std::string::npos);
    CHECK(run.out.find("after") == std::string::npos);
    CHECK(run.err.find("mailbox bound is negative") != std::string::npos);
}

// The typeless mailbox (LRM 15.4.9's `dynamic_type`) is legal SystemVerilog and
// slang type-checks it, so it is refused by its own message rather than the generic
// std-package one: it needs a dynamically typed element and a run-time type
// identity for 15.4.5's check and 15.4.6's negative return.
TEST_CASE("mailbox: the typeless mailbox is refused by its own name") {
    CHECK(fails("module t; mailbox m; initial begin int a; m = new(); m.put(1); m.get(a); end endmodule")
            .find("the typeless std::mailbox (LRM 15.4.9) is not supported") != std::string::npos);
}

// -- derivation (LRM 8.13 over 15.3 and 15.4) ------------------------------------

// The bound a derived class hands to `super.new` is checked like any other.
TEST_CASE("mailbox: a negative bound from a derived class's constructor is a located fatal") {
    const char* src = "module t;\n"
                      "  class Box extends mailbox #(int);\n"
                      "    function new(int bound);\n"
                      "      super.new(bound);\n"
                      "    endfunction\n"
                      "  endclass\n"
                      "  Box b;\n"
                      "  initial begin\n"
                      "    $display(\"before\");\n"
                      "    b = new(-2);\n"
                      "    $display(\"after\");\n"
                      "  end\n"
                      "endmodule\n";
    const test::DesignRun run = test::run_design_captured(src);
    CHECK(run.out.find("before") != std::string::npos);
    CHECK(run.out.find("after") == std::string::npos);
    CHECK(run.err.find("mailbox bound is negative") != std::string::npos);
    CHECK(run.err.find(":4:") != std::string::npos);
}

TEST_CASE("a method call that blocks is illegal in always_comb and always_latch (9.2.2.2.2)") {
    for (const char* const body : { "always_comb s.get();",
                                    "always_latch m.get(x);",
                                    "always_latch m.peek(x);",
                                    "always_comb begin x = a; p.await(); end" }) {
        const LowerResult r = lower_text(std::format(
          "module t; bit a; int x; semaphore s = new(1); mailbox #(int) m = new(1); process p; {} endmodule", body));
        INFO(body);
        clotho::test::check_error(r, ErrorReason::Illegal, "a blocking method call is not allowed");
    }
}

// A put of keys and the try_ forms never block.
TEST_CASE("a method call that cannot block is legal in always_comb") {
    const LowerResult r = lower_text(R"(
        module t;
            bit a;
            int x, ok;
            semaphore s = new(1);
            mailbox #(int) m = new;
            always_comb if (a) s.put();
            always_comb ok = m.try_get(x);
        endmodule
    )");
    CHECK_MESSAGE(r.ok, r.diagnostic_text());
}
