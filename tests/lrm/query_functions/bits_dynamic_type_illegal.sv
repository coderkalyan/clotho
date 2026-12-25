// 20.6.2: $bits of a dynamically sized data type identifier is an error.
module top;
  typedef int q_t[$];
  initial $display("%0d", $bits(q_t));
endmodule
