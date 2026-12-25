// 6.19: one name may not be given two values.
module top;
  enum {A, B, A = 5} v;
  initial $display("done");
endmodule
