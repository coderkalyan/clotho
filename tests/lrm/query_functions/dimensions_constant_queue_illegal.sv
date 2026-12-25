// 20.7: $dimensions of a queue is not a constant expression either, since the
// type of its argument is not of a fixed size.
module top;
  int q[$];
  localparam int N = $dimensions(q);
endmodule
