// A skew that is not a time literal must have an integer value.
module top;
  bit clk = 0;
  int v = 0;

  clocking cb @(posedge clk);
    input #1.5 v;
  endclocking

  initial #10 clk = 1;
endmodule
