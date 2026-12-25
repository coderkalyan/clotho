// A skew must not be negative.
module top;
  bit clk = 0;
  int v = 0;

  clocking cb @(posedge clk);
    input #(-1) v;
  endclocking

  initial #10 clk = 1;
endmodule
