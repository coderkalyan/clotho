// 4'b1 is a number, so the formal argument "b1" is not in it (22.5.1).
`define ADD(b1) (4'b1 + b1)
module t;
  initial $display("%0d", `ADD(2));
endmodule
