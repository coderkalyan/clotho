// 6.7.1: an undriven trireg starts as x.
module top;
  trireg (small) s;
  trireg (medium) m;
  trireg (large) l;
  initial #1 $display("%b %b %b", s, m, l);
endmodule
