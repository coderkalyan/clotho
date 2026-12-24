// 11.4.12: the first operand supplies the most significant bits.
module t;
  logic [7:0] a = 8'hC5;
  logic [7:0] b = 8'h3A;
  logic       w = 1'b1;
  initial $display("%b", {a, b[3:0], w, 3'b101});
endmodule
