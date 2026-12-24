// 20.7.1: a dimension above 1 cannot be a dynamic one.
module top;
  int a[3][][5];
  initial $display("%0d", $size(a, 2));
endmodule
