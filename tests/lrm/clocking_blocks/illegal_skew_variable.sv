// A skew must be a constant expression.
module top;
  bit clk = 0;
  int v = 0;
  int n = 2;

  clocking cb @(posedge clk);
    input #n v;
  endclocking

  initial #10 clk = 1;
endmodule
