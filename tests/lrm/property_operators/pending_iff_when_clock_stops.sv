// 16.12.8 with 16.12.21: the clock stops after tick 2, when the last attempt of the
// iff waits for a tick that never comes. Such an attempt is undecided, and neither
// the stopped clock nor $finish runs an action for it.
// The attempt from tick 0 fails at tick 1. Passes are printed only after the clock
// has stopped.
module pending_iff_when_clock_stops;
  bit clk;
  int n;  // the current tick
  bit stopped;
  logic [0:2] A = 3'b101;
  wire a = A[n];
  logic t = 1, f = 0;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) strong(a ##1 t) iff f)
    begin if (stopped) $display("pass: iff"); end
    else $display("tick %0d: iff", n);

  initial begin
    repeat (6) #5 clk = ~clk;
    stopped = 1;
    #20 $display("clock stopped");
    #20 $finish;
  end
endmodule
