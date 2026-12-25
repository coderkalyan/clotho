// 6.20.2: an element of an array parameter may not be overridden separately.
module m;
  parameter int P [2] = '{1, 2};
endmodule
module top;
  m u();
  defparam u.P[0] = 6;
endmodule
