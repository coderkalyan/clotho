// The reset and resetall pragmas reset pragmas (22.11.1), not the compiler
// directives that `resetall resets.
`default_nettype wand
`pragma reset protect
`pragma resetall
module t;
  assign w = 1'b1, w = 1'b0;
  initial #1 $display("%b", w);
endmodule
