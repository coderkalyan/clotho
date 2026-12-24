// 11.10: string literals compare as numbers, not in dictionary order: 'h62 is less
// than 'h6161.
module t;
  initial $display("%b", "b" < "aa");
endmodule
