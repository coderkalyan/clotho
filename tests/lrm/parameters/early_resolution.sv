// 23.10.4.2: a module's defparam may reach its own parameter through its parent and steer a generate.
module m;
  m1 n();
  initial $display("%0d %0d", n.p, n.b.n.p);
endmodule
module m1;
  parameter int p = 2;
  defparam m.n.p = 1;
  if (p == 1) begin : b
    m2 n();
  end
endmodule
module m2;
  parameter int p = 3;
endmodule
