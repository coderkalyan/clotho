// 6.19: with a signed base, x bits that the cast discards equal the sign bit, which is x.
module top;
  enum logic signed [1:0] {ZERO, XX = 'hx} v;
  initial $display("%b %b", ZERO, XX);
endmodule
