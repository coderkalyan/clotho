// 6.7.1: reg may name the data type of a net when something stands between it and the net
// type keyword.
module top;
  tri (weak1, weak0) reg r = 1'b1;
  initial #1 $display("%b", r);
endmodule
