// Progress markers for the benchmark harness (tests/perf/bench).
//
// Instantiate once with the testbench's clock, guarded so the case still runs outside
// the harness (the harness defines BENCH_MARKS for a case that declares [milestones]):
//
//   `ifdef BENCH_MARKS
//     bench_marker bench_marker_i (.clk(clk));
//   `endif
//
// It counts rising clock edges from time 0 and, at every power of ten, prints
//   BENCH_MARK <count>
// and flushes stdout, so the harness can timestamp the line as it arrives. With
// +BENCH_STOP=<count> it ends the simulation, after the marker, at that edge: the harness
// compares separately stopped runs with the marker timestamps of one long run.
//
// A milestone on the edge where the testbench itself finishes races with that $finish,
// so a case's milestones stay below its natural end.
module bench_marker (
    input clk
);
  reg [63:0] n = 64'd0;
  reg [63:0] next = 64'd10;
  reg [63:0] stop = 64'd0;  // 0: no early stop

  initial if (!$value$plusargs("BENCH_STOP=%d", stop)) stop = 64'd0;

  // n, next and stop are private to this block, so blocking assignments cannot race.
  always @(posedge clk) begin
    n = n + 64'd1;
    if (n == next) begin
      $display("BENCH_MARK %0d", n);
      $fflush;
      next = next * 64'd10;
    end
    if (n == stop) $finish;
  end
endmodule
