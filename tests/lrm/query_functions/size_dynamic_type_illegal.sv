// 20.7: $size of a dynamically sized type identifier is an error.
module top;
  typedef int q_t[$];
  initial $display("%0d", $size(q_t));
endmodule
