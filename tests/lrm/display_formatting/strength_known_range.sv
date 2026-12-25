// A 0 or 1 with a range of strengths prints the maximum and the minimum level
// as digits before the value (Figure 28-11).
module top;
  logic ctl = 1'bx;
  logic one = 1'b1;
  logic nil = 1'b0;
  wire upper, ground, lower;
  nmos n1 (upper, one, ctl);
  pullup (upper);
  pulldown (ground);
  pmos p1 (lower, ground, ctl);
  and (strong1, weak0) a1 (lower, nil, nil);
  initial #1 $display("%v %v", upper, lower);
endmodule
