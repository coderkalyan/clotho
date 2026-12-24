// Each instance of a module has its own past values. At tick n of an instance v is
// STEP * n. The ticks of the two instances alternate.
module watch;
  parameter STEP = 1;
  parameter START = 0;
  bit clk;
  int v;
  int n = 1;

  cover property (@(posedge clk) $past(v) == STEP * (n - 1))
    $display("step %0d, tick %0d: holds", STEP, n);

  initial begin
    #START;
    repeat (3) begin
      v = STEP * n;
      #4 clk = 1;
      #4 clk = 0;
      n = n + 1;
    end
  end
endmodule

module top;
  watch #(.STEP(1), .START(1)) wx();
  watch #(.STEP(10), .START(3)) wy();
endmodule
