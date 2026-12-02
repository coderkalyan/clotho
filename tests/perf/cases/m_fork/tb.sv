// fork/join churn. Each iteration (one transaction; `tick` is flipped at its end, in its
// own time step) runs three short-lived fork groups:
//   1. fork ... join: three children finishing at #1, #2, #3.
//   2. fork ... join_any + disable fork, wrapped in an isolating fork/join begin-end
//      (LRM 9.6.3): a fast child (#1) and a slow child (#5). join_any resumes after the
//      fast one, disable fork kills the slow one, which therefore never runs its body
//      (`slow` stays 0).
//   3. fork ... join_none with children finishing at #1 and #2, then wait fork.
// Completion order inside each group is fixed by distinct delays, and each child mixes
// into a non-commutative hash, so the checksum pins the order. Expected value: ref.py.
`timescale 1ns / 1ps

`ifndef FK_ITERS
`define FK_ITERS 5000000
`endif

module tb_fork;
  localparam int N = `FK_ITERS;

  reg tick = 1'b0;
  bit [31:0] acc = 32'd2166136261;
  int slow = 0;

`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick));
`endif

  task automatic iter(int i);
    bit [31:0] ii = 32'(i);
    fork
      begin
        #1;
        acc = acc * 32'd5 + 32'd1 + (ii & 32'd7);
      end
      begin
        #2;
        acc = acc * 32'd5 + 32'd2 + (ii & 32'd7);
      end
      begin
        #3;
        acc = acc * 32'd5 + 32'd3 + (ii & 32'd7);
      end
    join

    fork
      begin
        fork
          begin
            #1;
            acc = acc * 32'd7 + 32'd100 + (ii & 32'd3);
          end
          begin
            #5;
            acc = acc * 32'd11 + 32'd7;
            slow++;
          end
        join_any
        disable fork;
      end
    join

    fork
      begin
        #1;
        acc = acc * 32'd13 + 32'd3;
      end
      begin
        #2;
        acc = acc * 32'd17 + 32'd5;
      end
    join_none
    wait fork;

    tick = ~tick;
    #1;
  endtask

  initial begin
    for (int i = 0; i < N; i++) iter(i);
    $display("m_fork done iters=%0d acc=%h slow=%0d", N, acc, slow);
    $finish;
  end
endmodule
