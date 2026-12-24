// 28.7: nmos has one control input, unlike cmos.
module top;
  wire o;
  logic d, n, p;
  nmos s1 (o, d, n, p);
endmodule
