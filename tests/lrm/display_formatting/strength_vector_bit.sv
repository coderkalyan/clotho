// %v of one bit of a vector net shows the strength of that bit.
module top;
  logic one = 1'b1;
  logic nil = 1'b0;
  wire [1:0] w;
  buf (pull0, pull1)     g0 (w[0], one);
  buf (supply0, supply1) g1 (w[1], nil);
  initial #1 $display("%v %v", w[0], w[1]);
endmodule
