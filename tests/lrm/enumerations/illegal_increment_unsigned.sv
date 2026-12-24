// 6.19: incrementing the maximum value is an error, though the wrapped value would be unused.
module top;
  enum bit [1:0] {A = 3, B} v;
  initial $display("done");
endmodule
