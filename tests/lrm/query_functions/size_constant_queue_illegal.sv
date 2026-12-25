// 20.7: $size of a queue is not a constant expression.
module top;
  int q[$];
  localparam int N = $size(q);
endmodule
