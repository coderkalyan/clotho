// 6.19: the maximum value of an int is 2147483647, and incrementing it is an error.
module top;
  enum {A = 2147483647, B} v;
  initial $display("done");
endmodule
