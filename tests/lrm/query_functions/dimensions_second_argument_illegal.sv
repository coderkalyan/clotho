// 20.7, 20.7.1: $dimensions cannot accept a second argument.
module top;
  int a[3][5];
  initial $display("%0d", $dimensions(a, 1));
endmodule
