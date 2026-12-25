// A macro can be used only after its definition (22.5.1).
module t;
  initial $display("%0d", `A);
endmodule
`define A 1
