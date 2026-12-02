// Unconstrained randomization, no constraint blocks and no randomize-with. Per iteration
// (one transaction; `tick` flipped, then #1):
//   - $urandom, $urandom_range(99, 10), $urandom_range(5) (max only, min 0),
//     $urandom_range(7, 7) (degenerate range), and the reversed-argument form
//     $urandom_range(10, 99) (LRM 18.9: the arguments are swapped, so it is also in 10..99)
//   - pkt.randomize() on a class with rand bit [7:0], rand bit [15:0] and rand bit
//     [0:0] members, whose return value must be 1 (no constraints can fail)
// Every value is range checked; `bad` counts violations. The checked line contains only
// distribution independent facts: call counts, `bad`, and flags saying the sums lie inside
// the interval implied by the ranges (sum of n values in [lo,hi] is in [n*lo, n*hi]).
// Expected values: ref.py derives them from the ranges and the iteration count alone.
`timescale 1ns / 1ps

`ifndef RN_ITERS
`define RN_ITERS 50000000
`endif

class Pkt;
  rand bit [7:0] a;
  rand bit [15:0] b;
  rand bit [0:0] c;
endclass

module tb_rand;
  localparam int N = `RN_ITERS;

  reg tick = 1'b0;
  Pkt pkt = new;
  int bad = 0;
  longint calls = 0;
  longint ok_rand = 0;
  longint s_range = 0, s_max = 0, s_deg = 0, s_rev = 0, s_a = 0, s_b = 0, s_c = 0;
  bit [31:0] u;

`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick));
`endif

  task automatic step();
    int r, m, d, v;
    u = $urandom;
    r = $urandom_range(99, 10);
    m = $urandom_range(5);
    d = $urandom_range(7, 7);
    v = $urandom_range(10, 99);
    calls += 5;
    if (r < 10 || r > 99) bad++;
    if (m < 0 || m > 5) bad++;
    if (d != 7) bad++;
    if (v < 10 || v > 99) bad++;
    s_range += r;
    s_max += m;
    s_deg += d;
    s_rev += v;
    if (pkt.randomize()) ok_rand++;
    calls++;
    s_a += pkt.a;
    s_b += pkt.b;
    s_c += pkt.c;
  endtask

  initial begin
    for (int i = 0; i < N; i++) begin
      step();
      tick = ~tick;
      #1;
    end
    $display("m_rand done iters=%0d calls=%0d randomize_ok=%0d bad=%0d range_sum_ok=%0d max_sum_ok=%0d deg_sum=%0d rev_sum_ok=%0d a_sum_ok=%0d b_sum_ok=%0d c_sum_ok=%0d",
             N, calls, ok_rand, bad,
             (s_range >= 10 * N && s_range <= longint'(99) * N), (s_max >= 0 && s_max <= 5 * N),
             s_deg, (s_rev >= 10 * N && s_rev <= longint'(99) * N),
             (s_a >= 0 && s_a <= longint'(255) * N), (s_b >= 0 && s_b <= longint'(65535) * N),
             (s_c >= 0 && s_c <= N));
    $finish;
  end
endmodule
