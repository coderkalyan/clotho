// 11.4.12.1: a replication repeats the whole inner concatenation, not each
// operand in turn.
module t;
  logic [1:0] a = 2'b10;
  logic       b = 1'b1;
  initial $display("%b", {b, {3{a, b}}});
endmodule
