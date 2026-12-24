// An inout declaration takes no skew.
module top;
  bit clk = 0;
  int v = 0;

  clocking cb @(posedge clk);
    inout #2 v;
  endclocking

  initial #10 clk = 1;
endmodule
