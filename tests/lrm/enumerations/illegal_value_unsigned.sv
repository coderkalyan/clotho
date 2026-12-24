// 6.19: for an unsigned base a value is an error if the cast discards a nonzero bit.
module top;
  enum bit [1:0] {A, B = 4} v;
  initial $display("done");
endmodule
