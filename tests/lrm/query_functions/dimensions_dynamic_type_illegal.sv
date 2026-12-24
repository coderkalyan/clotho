// 20.7: $dimensions of a dynamically sized type identifier is an error, though
// the number would not depend on the size.
module top;
  typedef int q_t[$];
  initial $display("%0d", $dimensions(q_t));
endmodule
