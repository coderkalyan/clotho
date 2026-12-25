// 20.7: a wildcard index is not an integral index type.
module top;
  int w[*];
  initial $display("%0d", $size(w));
endmodule
