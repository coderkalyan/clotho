// 28.12.2: a known value with several strength levels is an ambiguous signal too, and
// combines as one (Figure 28-14). The nmos switches pass strengths unchanged.
module top;
  wire hi, lo, a, b;
  assign (strong1, weak0) hi = 1'bx;  // with Pu1: 651
  assign (pull1, pull0) hi = 1'b1;
  assign (highz1, pull0) lo = 1'bx;   // with We0: 530
  assign (weak1, weak0) lo = 1'b0;
  nmos n1 (a, hi, 1'b1);
  nmos n2 (a, lo, 1'b1);
  nmos n3 (b, hi, 1'b1);
  assign (highz1, weak0) b = 1'bx;    // WeL
  initial #1 $display("%b %b", a, b);
endmodule
