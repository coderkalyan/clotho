// 6.19: a value is an integer expression; a real needs a cast to an integer type.
module top;
  enum {A, B = 2.6} v;
  initial $display("done");
endmodule
