// A backslash and newline in macro text become a newline in the expansion
// (22.5.1). That newline ends the text of the first inner definition.
`define BOTH `define A 1 \
  `define B 2
module t;
  `BOTH
  initial $display("%0d %0d", `A, `B);
endmodule
