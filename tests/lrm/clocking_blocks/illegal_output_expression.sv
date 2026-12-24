// An output must be an expression that can be connected to an output port.
module top;
  bit clk = 0;
  logic [3:0] a = 0;
  logic [3:0] b = 0;

  clocking cb @(posedge clk);
    output o = a + b;
  endclocking

  initial #10 clk = 1;
endmodule
