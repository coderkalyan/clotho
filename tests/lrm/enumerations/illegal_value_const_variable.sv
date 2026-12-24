// 6.19: a const variable is not allowed in the value of a name.
module top;
  const int K = 3;
  enum {A = K, B} v;
  initial $display("done");
endmodule
