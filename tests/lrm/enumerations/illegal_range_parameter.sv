// 6.19, Syntax 6-5: the N of name[N] is a number, not a constant expression.
module top;
  localparam int N = 3;
  enum {A[N]} v;
  initial $display("done");
endmodule
