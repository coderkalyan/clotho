// 20.7: an associative dimension can be queried only if its index is integral.
module top;
  int a[string];
  initial $display("%0d", $size(a));
endmodule
