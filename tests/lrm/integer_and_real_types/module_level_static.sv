// 6.8: a declaration outside procedural code may carry the lifetime static.
module top;
  static int v = 4;
  initial $display("%0d", v);
endmodule
