// A skew must evaluate to a non-negative integer, which x is not.
module top;
  bit clk = 0;
  int v = 0;

  clocking cb @(posedge clk);
    input #(4'bx) v;
  endclocking

  initial #10 clk = 1;
endmodule
