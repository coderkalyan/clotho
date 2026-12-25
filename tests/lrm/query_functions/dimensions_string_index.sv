// 20.7: $dimensions names no dimension, so the restriction on index types does
// not reach it.
module top;
  int a[string];
  initial $display("%0d %0d", $dimensions(a), $unpacked_dimensions(a));
endmodule
