// An inout already declares the name as an input.
module top;
  bit clk = 0;
  int v = 0;

  clocking cb @(posedge clk);
    inout v;
    input v;
  endclocking

  initial #10 clk = 1;
endmodule
