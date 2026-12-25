// Macros are expanded within a compiler directive (22.2): here the net type of
// `default_nettype.
`define KIND wand
`default_nettype `KIND
module t;
  assign w = 1'b1, w = 1'b0;
  initial #1 $display("%b", w);
endmodule
