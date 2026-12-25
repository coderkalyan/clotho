// 20.7.1: the restriction holds for $left too, though the left bound of a
// dynamic dimension is always 0.
module top;
  int a[3][][5];
  initial $display("%0d", $left(a, 2));
endmodule
