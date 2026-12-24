// 23.10.4.2: m.n.p names the parameter of m1 now, but that of m2 once block m exists.
module m;
  m1 n();
endmodule
module m1;
  parameter int p = 2;
  defparam m.n.p = 1;
  if (p == 1) begin : m
    m2 n();
  end
endmodule
module m2;
  parameter int p = 3;
endmodule
