// new[] is not an expression, and its own form of assignment takes no timing control.
module t;
  int d [];
  initial d = #5 new[3];
endmodule
