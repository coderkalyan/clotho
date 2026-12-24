// An inout must meet the requirements of an output as well as those of an input.
module top;
  bit clk = 0;
  logic [3:0] a = 0;
  logic [3:0] b = 0;

  clocking cb @(posedge clk);
    inout x = a + b;
  endclocking

  initial #10 clk = 1;
endmodule
