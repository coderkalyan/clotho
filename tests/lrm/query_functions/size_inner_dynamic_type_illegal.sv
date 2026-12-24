// 20.7: a type with a dynamic dimension is dynamically sized, wherever that is.
module top;
  typedef int t[3][];
  initial $display("%0d", $size(t, 1));
endmodule
