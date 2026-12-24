// 28.13: tran passes strengths across its terminals, except supply, which becomes strong.
// The driven side keeps its own strength.
module top;
  wire a, b, c, d;
  assign (supply1, supply0) a = 1'b1;
  assign (pull1, pull0) c = 1'b0;
  tran t1 (a, b);
  tran t2 (c, d);
  initial #1 $display("%v %v %v %v", a, b, c, d);
endmodule
