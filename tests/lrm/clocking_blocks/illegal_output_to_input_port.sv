// A variable that is an input port cannot be a clocking output.
module dut(input logic clk, input var int v);
  clocking cb @(posedge clk);
    output v;
  endclocking
endmodule

module top;
  bit clk = 0;
  int v = 0;

  dut d(clk, v);

  initial #10 clk = 1;
endmodule
