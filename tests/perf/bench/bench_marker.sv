// Progress markers for the benchmark harness (tests/perf/bench).
//
// Instantiate once, guarded so the case still runs outside the harness (the harness
// defines BENCH_MARKS for a case that declares [milestones]):
//
//   `ifdef BENCH_MARKS
//     bench_marker bench_marker_i (.clk(clk));                  // unit = rising clock edges
//     bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick)); // unit = changes of tick
//   `endif
//
// With ANY_CHANGE=0 it counts rising edges of `clk` from time 0. With ANY_CHANGE=1 it
// counts every change of its input: a testbench whose unit is a transaction flips
// `tick = ~tick` once per transaction, each flip in its own time step (a zero-time
// loop that flips twice without waiting can coalesce flips, so wait between them).
//
// At every power of ten it prints
//   BENCH_MARK <count>
// and flushes stdout, so the harness can timestamp the line as it arrives. With
// +BENCH_STOP=<count> it ends the simulation, after the marker, at that count: the harness
// compares separately stopped runs with the marker timestamps of one long run.
//
// A milestone at the count where the testbench itself finishes races with that $finish,
// so a case's milestones stay below its natural end.
module bench_marker #(
    parameter bit ANY_CHANGE = 1'b0
) (
    input clk
);
  reg [63:0] n = 64'd0;
  reg [63:0] next = 64'd10;
  reg [63:0] stop = 64'd0;  // 0: no early stop

  initial if (!$value$plusargs("BENCH_STOP=%d", stop)) stop = 64'd0;

  // n, next and stop are private to this block, so blocking assignments cannot race.
  always @(clk) begin
    if (ANY_CHANGE || clk === 1'b1) begin
      n = n + 64'd1;
      if (n == next) begin
        $display("BENCH_MARK %0d", n);
        $fflush;
        next = next * 64'd10;
      end
      if (n == stop) $finish;
    end
  end
endmodule
