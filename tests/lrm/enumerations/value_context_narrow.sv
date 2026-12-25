// 6.19: in the context of a cast to 4 bits the 4-bit sum wraps before any range check.
module top;
  enum bit [3:0] {A = 4'd15 + 4'd1, B} v;
  initial $display("%0d %0d", A, B);
endmodule
