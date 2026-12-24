// 6.19.2: the N of name[N] is a positive number.
module top;
  enum {A, B[0]} v;
  initial $display("done");
endmodule
