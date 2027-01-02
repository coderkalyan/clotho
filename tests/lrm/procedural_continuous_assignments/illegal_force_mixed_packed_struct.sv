// 6.4, 10.6.2: a packed structure is one singular variable, whatever its members.
module top;
  struct packed { logic hi; logic lo; } p;
  assign p.lo = 1'b0;
  initial p.hi = 1'b1;
  initial force p = 2'b01; // illegal
endmodule
