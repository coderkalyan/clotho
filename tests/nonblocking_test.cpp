// Nonblocking updates that wait in records: elements, struct members, writes through a handle and
// timed assignments. The rules of the language are in tests/lrm; here each kind of target has to
// follow them.

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "Capture.h"
#include "runtime/Runtime.h"

using clotho::test::run_capture;

// LRM 9.4.2 and Table 9-2. The value of the target goes 0, 0, x, x, z, 1, 1, z, x, 0 from x.
TEST_CASE("a nonblocking update is an event exactly when it changes the value, by Table 9-2") {
    const auto counts = [](std::string watch, std::string target, std::string control) {
        return run_capture(R"(
            typedef struct { logic [7:0] f; int g; } st_t;
            interface ifc; logic [7:0] d; logic [7:0] m [2]; st_t s; endinterface
            module top;
              logic [7:0] x, y; logic [7:0] m [2]; st_t s, r [2];
              ifc b(); virtual ifc v = b;
              event e; int i = 1, k = 9, na, np, nn, nc;
              always @()" + watch +
                           R"() na++;
              always @(posedge )" +
                           watch + R"() np++;
              always @(negedge )" +
                           watch + R"() nn++;
              always @* begin y = )" +
                           watch + R"(; nc++; end
              task put(input logic val);
                )" + target +
                           " <= " + control + R"( val; #1 -> e; #1;
              endtask
              initial begin
                #1 put(0); put(0); put('x); put('x); put('z);
                put(1); put(1); put('z); put('x); put(0);
                $display("%0d %0d %0d %0d", na, np, nn, nc);
              end
            endmodule)");
    };
    const std::pair<const char*, const char*> targets[] = {
        { "x", "x" },           { "m[0]", "m[0]" },         { "m[i]", "m[i]" },
        { "m[0]", "m[0][0]" },  { "m[i]", "m[i][0 +: 1]" }, { "s.f", "s.f" },
        { "r[0].f", "r[0].f" }, { "r[i].f", "r[i].f" },     { "b.d", "v.d" },
        { "b.m[0]", "v.m[0]" }, { "b.s.f", "v.s.f" },
    };
    for (const char* control : { "", "#1", "@e" }) {
        for (const auto& [watch, target] : targets) {
            INFO(std::string(target), " <= ", std::string(control));
            CHECK(counts(watch, target, control) == "7 2 3 7\n");
        }
        CHECK(counts("m[0]", "m[k]", control) == "0 0 0 0\n"); // k = 9: LRM 7.4.5
    }
}

// LRM 9.4.2. A string's value is its characters (6.16), a class handle's the object it names (8.4).
TEST_CASE("a nonblocking update to an equal value is no event, for whole objects and other types") {
    struct Row {
        const char *y, *read, *same, *diff;
    };
    const Row rows[] = {
        { "string y;", "t", "t <= txt;", "t <= other;" },
        { "string y;", "ta[i]", "ta[i] <= txt;", "ta[i] <= other;" },
        { "string y;", "b.t", "v.t <= txt;", "v.t <= other;" },
        { "C y;", "h", "h <= p;", "h <= o;" },
        { "C y;", "ha[i]", "ha[i] <= p;", "ha[i] <= o;" },
        { "C y;", "b.h", "v.h <= p;", "v.h <= o;" },
        { "real y;", "ra[i]", "ra[i] <= 1.5;", "ra[i] <= 2.5;" },
        { "logic [2:0] y;", "s.a", "s <= c;", "c.a = 2; s <= c;" },
        { "logic [2:0] y;", "s.a", "s <= #1 c;", "c.a = 2; s <= #1 c;" },
        { "logic [2:0] y;", "s.a", "s <= @e c; #1 -> e;", "c.a = 2; s <= @e c; #1 -> e;" },
        { "logic [2:0] y;", "r[i].a", "r[i] <= c;", "c.a = 2; r[i] <= c;" },
        { "logic [2:0] y;", "b.s.a", "v.s <= c;", "c.a = 2; v.s <= c;" },
        { "real y;", "ra[i]", "ra[i] <= #1 1.5;", "ra[i] <= #1 2.5;" },
        { "C y;", "hs.h", "hs <= #1 hc;", "hc.h = o; hs <= #1 hc;" },
        { "logic [2:0] y;", "r[i].a", "r[i] <= #1 c;", "c.a = 2; r[i] <= #1 c;" },
        // Beyond the first word of the value.
        { "wide_t y;", "wm[i]", "wm[i] <= 0;", "wm[i][100] <= 1;" },
        { "wide_t y;", "wm[i]", "wm[i] <= #1 0;", "wm[i][100] <= #1 1;" },
        { "wide_t y;", "wr[i].w", "wr[i].w <= 'x;", "wr[i].w[100] <= 'z;" },
        { "wide_t y;", "wr[i].w", "wr[i].w <= #1 'x;", "wr[i].w[100] <= #1 'z;" },
        // The last update of the step changes nothing.
        { "logic [7:0] y;", "m[0]", "m[0] <= 1; m[1] <= 2;", "m[0] <= 9; m[1] <= 2;" },
        { "logic [7:0] y;", "m[0]", "m[0] <= #1 1; m[1] <= #1 2;", "m[0] <= #1 9; m[1] <= #1 2;" },
        { "logic [2:0] y;", "r[i].a", "r[i].a <= 1; r[i].b <= 7;", "r[i].a <= 2; r[i].b <= 7;" },
        { "logic [2:0] y;", "r[i].a", "r[i].a <= #1 1; r[i].b <= #1 7;", "r[i].a <= #1 2; r[i].b <= #1 7;" },
        { "string y;", "ms.t", "ms <= mc;", "mc.t = \"y\"; ms <= mc;" },
        { "C y;", "ms.h", "ms <= mc;", "mc.h = o; ms <= mc;" },
        { "logic [7:0] y;", "m[0]", "m <= mm;", "mm[0] = 9; m <= mm;" },
        { "logic [7:0] y;", "m[0]", "m <= #1 mm;", "mm[0] = 9; m <= #1 mm;" },
        { "logic [7:0] y;", "m[0]", "{m[0], m[1]} <= 16'h0102;", "{m[0], m[1]} <= 16'h0902;" },
        { "logic [7:0] y;", "b.m[0]", "v.m <= mm;", "mm[0] = 9; v.m <= mm;" },
    };
    for (const Row& row : rows) {
        const std::string out = run_capture(std::string(R"(
            class C; int x; endclass
            typedef struct { logic [2:0] a; int b; logic [7:0] w [2]; } st_t;
            typedef struct { int n; string t; C h; } mt_t;
            typedef struct { bit [2:0] a; C h; } ht_t;
            typedef logic [127:0] wide_t;
            typedef struct { bit [2:0] a; wide_t w; } wt_t;
            interface ifc; logic [7:0] m [2]; st_t s; string t; C h; endinterface
            module top;
              ifc b(); virtual ifc v = b;
              string t, txt, other, ta [2];
              C h, p, o, ha [2];
              real ra [2];
              st_t s, c, r [2];
              mt_t ms, mc;
              ht_t hs, hc;
              wide_t wm [2]; wt_t wr [2];
              logic [7:0] m [2], mm [2];
              event e; int i = 1, n, n0;
              )") + row.y + R"(
              always @* begin y = )" + row.read +
                                            R"(; n++; end
              initial begin
                p = new; o = new;
                t = "the same text, too long to be stored inline: A";
                txt = {"the same text, too long ", "to be stored inline: A"};
                other = {"the same text, too long ", "to be stored inline: B"};
                ta[1] = t; b.t = t;
                h = p; ha[1] = p; b.h = p;
                ra[1] = 1.5; wm[1] = 0; hs = '{1, p}; hc = '{1, p};
                s = '{1, 7, '{1, 2}}; c = '{1, 7, '{1, 2}}; r[1] = s; b.s = s;
                ms = '{1, "x", p}; mc = '{1, "x", p};
                m = '{1, 2}; mm = '{1, 2}; b.m = m;
                #1 n0 = n;
                )" + row.same + R"(
                #2 $write("%0d ", n - n0);
                n0 = n;
                )" + row.diff + R"(
                #2 $display("%0d", n - n0);
              end
            endmodule)");
        CHECK_MESSAGE(out == "0 1\n", row.same << " gave " << out);
    }
}

// LRM 4.5, 4.6 b), 10.4.2: each update is an event of its own, compared with the value the target
// has when it is performed.
TEST_CASE("whether a nonblocking update is a change is decided when it is performed") {
    for (const std::string t : { "x", "m[0]", "r[i].f" }) {
        const std::string out = run_capture(R"(
            typedef struct { logic [7:0] f; int g; } st_t;
            module top;
              logic [7:0] x, y, m [2]; st_t r [2];
              int i = 1, n, n0;
              always @* begin y = )" + t + R"(; n++; end
              initial begin
                )" + t + R"( = 0;
                #1 n0 = n; )" + t + " <= 0; " +
                                            t + R"( = 6;
                #1 $write("%0d", n - n0);
                n0 = n; )" + t + " <= #2 0; #1 " +
                                            t + R"( = 6;
                #2 $write(" %0d", n - n0);
                n0 = n; )" + t + " <= 6; " + t +
                                            R"( = 6;
                #1 $display(" %0d", n - n0);
              end
            endmodule)");
        CHECK_MESSAGE(out == "2 2 1\n", t << " gave " << out);
    }
}

TEST_CASE("an array element that nonblocking updates change and change back wakes its readers") {
    for (const std::string t : { "m[0]", "r[i].f" }) {
        for (const std::string control : { "", "#1" }) {
            const std::string out = run_capture(R"(
                typedef struct { logic [7:0] f; int g; } st_t;
                module top;
                  logic [7:0] y, m [2]; st_t r [2];
                  int i = 1, n, n0;
                  always @* begin y = )" + t + R"(; n++; end
                  initial begin
                    )" + t + R"( = 0;
                    #1 n0 = n; )" + t + " <= " + control +
                                                " 1; " + t + " <= " + control + R"( 0;
                    #2 $display("%b", n > n0);
                  end
                endmodule)");
            CHECK_MESSAGE(out == "1\n", t << " <= " << control << " gave " << out);
        }
    }
}

// LRM 9.4.2, 10.4.2, 11.5.1. The plain vector `v` takes the same writes; `n` counts the reader's runs.
TEST_CASE("a nonblocking write to a very wide element or member does what one to a vector does") {
    for (const std::string type : { "logic", "bit" }) {
        for (const std::string t : { "m[i]", "r[i].w" }) {
            for (const std::string control : { "", "#1" }) {
                const std::string out = run_capture(
                  "module top; typedef " + type + R"( [5000:0] w_t;
                      typedef struct { logic [2:0] a; w_t w; } s_t;
                      w_t v, y, m [2]; s_t r [2]; int i = 1, k = 4990, n, n0, bad;
                      always @* begin y = )" +
                  t + R"(; n++; end
                      task check(int runs);
                        #2 if ()" +
                  t + R"( !== v || n - n0 != runs) begin bad++; $display("runs %0d, want %0d", n - n0, runs); end
                        n0 = n;
                      endtask
                      initial begin
                        v = '0; )" +
                  t + R"( = '0;
                        #1 n0 = n;
                        v <= '1;              )" +
                  t + " <= " + control + R"( '1;              check(1);
                        v <= '1;              )" +
                  t + " <= " + control + R"( '1;              check(0);
                        v[5000] <= 0;         )" +
                  t + "[5000] <= " + control + R"( 0;         check(1);
                        v[5000] <= 0;         )" +
                  t + "[5000] <= " + control + R"( 0;         check(0);
                        v[4095:4000] <= 'h5a; )" +
                  t + "[4095:4000] <= " + control + R"( 'h5a; check(1);
                        v[4096] <= 'z;        )" +
                  t + "[4096] <= " + control + R"( 'z;        check(1);
                        v[4096] <= 'z;        )" +
                  t + "[4096] <= " + control + R"( 'z;        check(0);
                        v[70:60] <= 'x;       )" +
                  t + "[70:60] <= " + control + R"( 'x;       check(1);
                        $display("bad %0d", bad);
                      end
                    endmodule)");
                CHECK_MESSAGE(out == "bad 0\n", type << " " << t << " <= " << control << " gave " << out);
            }
        }
    }
}

TEST_CASE("the wide update kernel writes the selected bits and tells whether one changed") {
    uint64_t   seed = 88172645463325252ull;
    const auto rnd  = [&seed] {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    };
    for (const uint32_t width : { 1u, 63u, 64u, 65u, 200u, 4097u }) {
        for (const uint32_t planes : { 1u, 2u }) {
            const size_t bits  = static_cast<size_t>(width) * planes;
            const size_t bytes = (bits + 7) / 8;
            // 0: no mask. 1: random. 2: one bit. 3: none.
            for (const int kind : { 0, 1, 2, 3 }) {
                for (const bool equal : { false, true }) {
                    // The bits above each integer are random too, and one byte before makes both
                    // inputs unaligned.
                    std::vector<uint64_t> live(bits / 64 + 2);
                    std::vector<uint8_t>  staged(bytes + 1), mask((width + 7) / 8 + 1);
                    for (uint64_t& w : live) {
                        w = rnd();
                    }
                    for (uint8_t& b : staged) {
                        b = static_cast<uint8_t>(rnd());
                    }
                    for (uint8_t& b : mask) {
                        b = kind == 1 ? static_cast<uint8_t>(rnd()) : uint8_t{ 0 };
                    }
                    if (kind == 2) {
                        mask[1 + (width - 1) / 8] = static_cast<uint8_t>(1u << ((width - 1) % 8));
                    }
                    const auto live_bit = [](const std::vector<uint64_t>& v, size_t k) {
                        return (v[k / 64] >> (k % 64)) & 1;
                    };
                    const auto byte_bit = [](const std::vector<uint8_t>& v, size_t k) {
                        return uint64_t{ v[1 + k / 8] } >> (k % 8) & 1;
                    };
                    if (equal) {
                        for (size_t k = 0; k < bits; ++k) {
                            const auto bit    = static_cast<uint8_t>(1u << (k % 8));
                            staged[1 + k / 8] = static_cast<uint8_t>(live_bit(live, k) != 0 ? staged[1 + k / 8] | bit
                                                                                            : staged[1 + k / 8] & ~bit);
                        }
                    }
                    std::vector<uint64_t> want    = live;
                    bool                  changed = false;
                    for (size_t k = 0; k < bits; ++k) {
                        if ((kind == 0 || byte_bit(mask, k % width) != 0) && live_bit(want, k) != byte_bit(staged, k)) {
                            want[k / 64] ^= uint64_t{ 1 } << (k % 64);
                            changed = true;
                        }
                    }
                    CAPTURE(width);
                    CAPTURE(planes);
                    CAPTURE(kind);
                    CHECK(rt_wide_update(
                            live.data(), staged.data() + 1, kind == 0 ? nullptr : mask.data() + 1, width, planes) ==
                          (changed ? 1u : 0u));
                    CHECK(live == want);
                }
            }
        }
    }
}

// LRM 25.9, 10.4.2. A handle names one specialization of the interface, whose members can have
// other types than those of the next.
TEST_CASE("nonblocking writes through handles to two specializations of an interface are kept apart") {
    CHECK(run_capture(R"(
        interface bus #(int W = 8);
          struct { logic [31:0] addr; logic [W-1:0] data; longint stamp; int id; } s;
          logic [W-1:0] m [2];
        endinterface
        class driver #(int W = 8);
          virtual bus #(W) vif;
          task send(logic [W-1:0] d, int i);
            vif.s.data <= d; vif.s.stamp <= 64'h1122334455667788; vif.s.id <= i; vif.m[i] <= ~d;
          endtask
        endclass
        module top;
          bus #(8) a(); bus #(32) b0(); bus #(32) b1();
          driver #(8) da = new; driver #(32) d0 = new, d1 = new;
          initial begin
            da.vif = a; d0.vif = b0; d1.vif = b1;
            da.send(8'h5a, 0); d0.send(32'h12345678, 1); d1.send(32'h89abcdef, 0);
            #1;
            $display("%h %h %0d %h", a.s.data, a.s.stamp, a.s.id, a.m[0]);
            $display("%h %h %0d %h", b0.s.data, b0.s.stamp, b0.s.id, b0.m[1]);
            $display("%h %h %0d %h", b1.s.data, b1.s.stamp, b1.s.id, b1.m[0]);
            d1.send(32'h0, 1); #1 $display("%h %h", b1.s.data, b1.m[1]);
          end
        endmodule
    )") == "5a 1122334455667788 0 a5\n12345678 1122334455667788 1 edcba987\n"
           "89abcdef 1122334455667788 0 76543210\n00000000 ffffffff\n");
}

// LRM 25.9: what a design connects to an instance is no part of the interface's type.
TEST_CASE("a handle's nonblocking write reaches an instance whether or not its net has a pullup") {
    CHECK(run_capture(R"(
        interface i2c; wire sda; logic oe; logic [3:0] m [2]; string s; assign sda = oe ? 1'b0 : 1'bz; endinterface
        module top;
          i2c bus0(); i2c bus1(); virtual i2c v;
          pullup (bus0.sda);
          initial begin
            v = bus0; v.oe <= 1; v.m[1] <= 3; v.s <= "a";
            #1 v = bus1; v.oe <= 1; v.m[1] <= 5; v.s <= "b"; v.m[0] <= #1 7;
            #2 $display("%b %0d %s, %b %0d %s %0d", bus0.sda, bus0.m[1], bus0.s, bus1.sda, bus1.m[1], bus1.s, bus1.m[0]);
          end
        endmodule
    )") == "0 3 a, 0 5 b 7\n");
}

// LRM 6.22: a type declared in the interface is another one in each instance. The handle's type is
// still the same (25.9).
TEST_CASE("a handle's nonblocking write reaches an instance whose signals have types local to it") {
    for (const std::string local : { "class K; int y; endclass K k;", "typedef struct { int a; } t_t; t_t k [$];" }) {
        const std::string out = run_capture(R"(
            interface ifc;
              )" + local + R"(
              string n; logic [7:0] m [2]; struct { logic [7:0] f; int g; } s;
            endinterface
            module top;
              ifc b0(); ifc b1(); virtual ifc v;
              initial begin
                v = b0; v.n <= "5"; v.s.f <= 6; v.m[1] <= 7;
                #1 v = b1; v.n <= "9"; v.s.f <= 10; v.m[1] <= 11;
                #1 $display("%s %0d %0d, %s %0d %0d", b0.n, b0.s.f, b0.m[1], b1.n, b1.s.f, b1.m[1]);
              end
            endmodule)");
        CHECK_MESSAGE(out == "5 6 7, 9 10 11\n", local << " gave " << out);
    }
}

// LRM 9.4.5, 10.4.2, 25.9.
TEST_CASE("a write to some bits through a handle goes with a timed write to another instance") {
    CHECK(run_capture(R"(
        interface bus; struct { logic [7:0] d; int id; } s; logic [7:0] m [2]; logic [7:0] x; endinterface
        module top;
          bus a(); bus b(); virtual bus v = a;
          initial begin
            v.s.d[3:0] <= 5; v.m[1][3:0] <= 5; v.x[3:0] <= 5;
            b.s.d <= #1 7; b.s.id <= #1 8; b.m[1] <= #1 9; b.x <= #1 10;
            #2 $display("%h %h %h, %h %0d %h %h", a.s.d, a.m[1], a.x, b.s.d, b.s.id, b.m[1], b.x);
          end
        endmodule
    )") == "x5 x5 x5, 07 8 09 0a\n");
}

// LRM 9.4.2, 25.9.
TEST_CASE("a write to one specialization of an interface wakes only the readers of its instance") {
    CHECK(run_capture(R"(
        interface bus #(int W = 8); logic [W-1:0] data; logic en; int n = 0; always @(posedge en) n++; endinterface
        module top;
          bus #(8) a(); bus #(40) b0(); bus #(40) b1(); int na, n0, n1;
          virtual bus #(8) va = a; virtual bus #(40) v = b1;
          always @(a.en) na++;
          always @(b0.en) n0++;
          always @(b1.en) n1++;
          initial begin
            a.en = 0; b0.en = 0; b1.en = 0;
            #1 na = 0; n0 = 0; n1 = 0;
            va.en <= 1;
            #1 $display("%0d %0d %0d, %0d %0d %0d", na, n0, n1, a.n, b0.n, b1.n);
            v.en <= 1;
            #1 $display("%0d %0d %0d, %0d %0d %0d", na, n0, n1, a.n, b0.n, b1.n);
          end
        endmodule
    )") == "1 0 0, 1 0 0\n1 0 1, 1 0 1\n");
}

// LRM 9.4.5, 10.4.2, 25.9. Two instances of one module each write their own interface instance
// through a handle: the two run one code, and each update reaches the instance its handle names.
TEST_CASE("timed nonblocking writes through handles from two instances of a module") {
    CHECK(run_capture(R"(
        interface bus;
          logic [7:0] d = 0, q = 0, m [2] = '{0, 0};
          struct { logic [7:0] f; int g; } s = '{0, 0};
        endinterface
        module drv(bus p, input int k);
          virtual bus v;
          event e;
          int n;
          always @(p.d) n++;
          initial begin
            v = p;
            #1;
            v.d <= #1 k; v.m[0] <= #1 k + 1; v.s.f <= #1 k + 2; v.q <= @e k + 3;
            #k -> e;
          end
        endmodule
        module top;
          bus a(); bus b();
          drv da(a, 10); drv db(b, 20);
          virtual bus x = a, y = b;
          initial begin
            #1 $display("%0d %0d", x.d, y.d);
            #2 $display("%0d %0d %0d %0d, %0d %0d %0d %0d",
                        x.d, x.m[0], x.s.f, x.q, y.d, y.m[0], y.s.f, y.q);
            #9 $display("%0d %0d", x.q, y.q);
            #10 $display("%0d %0d", x.q, y.q);
            $display("%0d %0d", da.n, db.n);
          end
        endmodule
    )") == "0 0\n10 11 12 0, 20 21 22 0\n13 0\n13 23\n1 1\n");
}

// A delayed update through a handle wakes a process that waits by name, when it is made.
TEST_CASE("a delayed nonblocking write through a handle wakes a wait on the instance's name") {
    CHECK(run_capture(R"(
        interface bus; int x = 0; endinterface
        module top;
          bus a(); bus b();
          virtual bus w = a, v = b;
          string ta, tb;
          initial forever @(a.x) ta = {ta, $sformatf(" %0d", $time)};
          initial forever @(b.x) tb = {tb, $sformatf(" %0d", $time)};
          initial begin
            #1 v.x <= #1 7;
            #1 w.x <= #1 1;
            #1 w.x <= #1 2;
            #2;
            $display("a%s value %0d", ta, a.x);
            $display("b%s value %0d", tb, b.x);
          end
        endmodule
    )") == "a 3 4 value 2\nb 2 value 7\n");
}

// LRM 4.6 b), 10.4.2, 25.9. Delayed updates of one variable take effect in the order their
// statements executed, whether each writes it by name, through a port or through a handle.
TEST_CASE("delayed nonblocking writes by name and through a handle keep their order") {
    CHECK(run_capture(R"(
        interface bus;
          int d = 0, e = 0;
          bit clk = 0;
          task put(int k); d <= #1 k; endtask
          task put_at(int k); e <= @(posedge clk) k; endtask
        endinterface
        module drv(bus p); initial #5 p.d <= #2 7; endmodule
        module top;
          bus a(); bus b();
          drv u(b);
          virtual bus v = b;
          int t;
          always @(b.d) t = $time;
          initial begin
            v.put(1); v.d <= #1 2;
            #2 $display("%0d %0d %0d", a.d, b.d, t);
            b.d <= #1 3; v.d <= #1 4;
            #2 $display("%0d %0d %0d", a.d, b.d, t);
            #2; v.d <= #1 8;
            #2 $display("%0d %0d %0d", a.d, b.d, t);
            v.put_at(5); v.e <= @(posedge b.clk) 6;
            #1 b.clk = 1;
            #1 $display("%0d %0d", a.e, b.e);
          end
        endmodule
    )") == "0 2 1\n0 4 3\n0 8 7\n0 6\n");
}

// The same for an array element, a struct member and a whole struct, which also wake the
// processes that wait by name, from whichever side they are written.
TEST_CASE("delayed nonblocking writes of members by name and through a handle keep their order") {
    CHECK(run_capture(R"(
        typedef struct { int f; int g; } pair_t;
        interface bus;
          int m [2];
          pair_t s, q;
          event e;
          task put(int k); m[0] <= #1 k; s.f <= #1 k; q <= #1 '{k, k}; endtask
          task put_at(int k); m[1] <= @(e) k; s.g <= @(e) k; endtask
        endinterface
        module top;
          bus a(); bus b();
          virtual bus v = b;
          int y;
          always_comb y = b.m[0] + b.s.f;
          initial forever @(b.m[0]) $display("m0 %0d", b.m[0]);
          initial forever @(b.s.f) $display("f %0d", b.s.f);
          initial begin
            v.put(1); v.m[0] <= #1 2; v.s.f <= #1 2; v.q <= #1 '{2, 2};
            #2 $display("%0d %0d %0d %0d, %0d", b.m[0], b.s.f, b.q.f, y, a.m[0] + a.s.f);
            b.put(3); b.m[0] <= #1 4; v.s.f <= #1 4;
            #2 $display("%0d %0d %0d %0d", b.m[0], b.s.f, b.q.f, y);
            v.put_at(5); v.m[1] <= @(b.e) 6; b.s.g <= @(b.e) 6;
            #1 -> b.e;
            #1 $display("%0d %0d, %0d %0d", b.m[1], b.s.g, a.m[1], a.s.g);
          end
        endmodule
    )") == "m0 2\nf 2\n2 2 2 4, 0\nm0 4\nf 4\n4 4 3 8\n6 6, 0 0\n");
}

// LRM 10.3.3, 25.9. A delayed continuous assignment in one instance is unaffected by delayed
// writes of another instance through a handle.
TEST_CASE("a delayed continuous assignment beside delayed writes through a handle") {
    CHECK(run_capture(R"(
        interface bus; logic [7:0] x; endinterface
        module drv(bus p, input logic [7:0] k); assign #2 p.x = k; endmodule
        module top;
          bus a(); bus c(); bus d();
          virtual bus v = a;
          logic [7:0] k1 = 0, k2 = 0;
          drv u(c, k1); drv w(d, k2);
          initial begin
            v.x <= #1 9;
            #5 k1 = 3;
            #1 k2 = 4;
            #5 $display("%0d %0d %0d", a.x, c.x, d.x);
          end
        endmodule
    )") == "9 3 4\n");
}

// LRM 9.4.5, 10.4.2. Delayed updates that wait on different numbers of events, in different
// instances of an interface a handle writes, all take effect.
TEST_CASE("delayed writes with event lists in instances that a handle also writes") {
    CHECK(run_capture(R"(
        interface ifc;
          int p = 0, m [2] = '{0, 0};
          event e, g;
        endinterface
        module top;
          ifc a(); ifc b();
          virtual ifc v = a;
          initial begin
            b.p <= @(b.e or b.g) 11; b.m[1] <= @(b.g or b.e) 13;
            v.p <= #3 12; v.m[1] <= @(a.e) 14;
            #1 -> b.g;
            #4 -> a.e;
            #1 $display("%0d %0d %0d %0d", a.p, b.p, a.m[1], b.m[1]);
          end
        endmodule
    )") == "12 11 14 13\n");
}

// LRM 4.4.2.4, 9.4.5. A handle that writes a member changes nothing about the updates by
// name: an event control on another instance's member sees its changes, and an update is made
// in the NBA region, beside an instance whose member is continuously assigned.
TEST_CASE("updates by name of a member that a handle also writes") {
    CHECK(run_capture(R"(
        interface bus; int p = 0, x; endinterface
        module top;
          bus a(); bus b(); bus c();
          virtual bus v = b, w = c;
          int n = 0;
          assign #2 a.x = 5;
          initial begin
            c.x = 1; a.p <= #9 0; n <= @(b.p) 6; b.p <= #1 1; c.x <= #3 9;
            #2 $display("%0d", n);
            v.p <= 3;
            #1 $display("%0d", c.x);
            #1 w.x <= 4;
          end
        endmodule
    )") == "6\n1\n");
}
