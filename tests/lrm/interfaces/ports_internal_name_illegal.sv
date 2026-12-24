// 25.4: only names in the interface's port list can be connected externally.
interface tick(input logic clk);
  wire d;
endinterface

module top;
  logic clk;
  logic x;
  tick i(.clk(clk), .d(x));
endmodule
