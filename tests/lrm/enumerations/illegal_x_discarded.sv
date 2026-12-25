// 6.19: with an unsigned base the cast may discard only zeros, and x is not zero.
module top;
  enum logic [1:0] {ZERO, XX = 'hx} v;
  initial $display("done");
endmodule
