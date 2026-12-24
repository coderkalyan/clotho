// A block has at most one default skew for each direction.
module top;
  bit clk = 0;
  int v = 0;

  clocking cb @(posedge clk);
    default input #1;
    default input #2;
    input v;
  endclocking

  initial #10 clk = 1;
endmodule
