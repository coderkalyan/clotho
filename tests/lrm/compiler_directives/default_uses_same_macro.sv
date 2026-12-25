// The default of a formal may use the macro itself (22.5.1).
`define M(a=`M(1)) a
module t;
  initial $display("%0d", `M());
endmodule
