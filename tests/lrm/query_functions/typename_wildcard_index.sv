// 20.6.1 d: the dimension of an array with a wildcard index is [*].
module top;
  int w[*];
  initial $display("%s", $typename(w));
endmodule
