// After `undef a macro has no value, as if it had never been defined (22.5.2).
`define A 1
`undef A
module t;
  initial $display("%0d", `A);
endmodule
