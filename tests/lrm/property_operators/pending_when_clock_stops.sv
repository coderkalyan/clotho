// 16.12.3, 16.12.8 and 16.12.9 with 16.12.21: the clock stops after tick 4, when the
// last attempt of each property waits for a tick that never comes. Such an attempt
// is undecided, and neither the stopped clock nor $finish runs an action for it.
// Each property fails once before that, at a tick of its own. Passes are printed
// only after the clock has stopped.
module pending_when_clock_stops;
  bit clk;
  int n;  // the current tick
  bit stopped;
  logic [0:4] A1 = 5'b10001;
  logic [0:4] A2 = 5'b01001;
  logic [0:4] A3 = 5'b00101;
  logic [0:4] G = 5'b01110;
  wire a1 = A1[n], a2 = A2[n], a3 = A3[n], g = G[n];
  logic t = 1, f = 0;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not strong(a1 ##1 t))
    begin if (stopped) $display("pass: not strong"); end
    else $display("tick %0d: not strong", n);
  assert property (@(posedge clk) strong(a2 ##1 t) implies f)
    begin if (stopped) $display("pass: implies"); end
    else $display("tick %0d: implies", n);
  assert property (@(posedge clk) not (a3 ##1 t))
    begin if (stopped) $display("pass: not"); end
    else $display("tick %0d: not", n);
  assert property (@(posedge clk) t #-# (t ##1 g))
    begin if (stopped) $display("pass: followed-by"); end
    else $display("tick %0d: followed-by", n);

  initial begin
    repeat (10) #5 clk = ~clk;
    stopped = 1;
    #20 $display("clock stopped");
    #20 $finish;
  end
endmodule
