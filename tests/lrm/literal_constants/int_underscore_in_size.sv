// 5.7.1, Syntax 5-2: the size is an unsigned_number, so it may hold underscores.
module t;
  initial $display("%b", 1_6'h00ff);
endmodule
