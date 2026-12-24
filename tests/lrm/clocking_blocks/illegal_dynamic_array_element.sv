// An element of a dynamic array cannot be a clocking signal.
module top;
  bit clk = 0;
  int d[] = '{1, 2};

  clocking cb @(posedge clk);
    input v = d[0];
  endclocking

  initial #10 clk = 1;
endmodule
