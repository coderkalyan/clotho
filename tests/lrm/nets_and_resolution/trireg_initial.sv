// 6.7.1: an undriven trireg starts as x, with the strength in its declaration.
module top;
  trireg (small) s;
  trireg (medium) m;
  trireg (large) l;
  initial #1 $display("%v %v %v", s, m, l);
endmodule
