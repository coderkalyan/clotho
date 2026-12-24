// A final procedure may not write a variable that an always_comb procedure
// writes. Both are on one line, whichever is reported.
module top;
  logic u = 1'b1;
  logic v;

  always_comb v = u; final v = 1'b0;

  initial #1 $finish;
endmodule
