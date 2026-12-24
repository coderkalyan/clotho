// A net that is either driven or at high impedance prints H or L with a
// mnemonic (Figures 28-6 and 28-9).
module top;
  logic ctl = 1'bx;
  logic one = 1'b1;
  logic nil = 1'b0;
  wire hi, lo;
  bufif1 (pull0, pull1) g1 (hi, one, ctl);
  bufif0 (weak0, weak1) g2 (lo, nil, ctl);
  initial #1 $display("%v %v", hi, lo);
endmodule
