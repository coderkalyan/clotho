// 5.7.1: an unbased unsized literal is unsigned, so the comparison is unsigned
// and '1 is 255 here, not -1.
module t;
  initial $display("%b", 8'sh01 > '1);
endmodule
