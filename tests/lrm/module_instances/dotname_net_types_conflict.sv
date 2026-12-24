// 23.3.2.3: where Table 23-1 asks for a warning, as for an internal wand and an external
// wor, a .name connection is an error.
module top;
  wor w;
  assign w = 1'b1;
  sub u(.w);
endmodule

module sub(input wand w);
endmodule
