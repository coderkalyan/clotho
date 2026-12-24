// 23.10: a real defparam value is rounded and then cut to the declared range of its target.
module m1;
  real r1;
  parameter [2:0] A = 3'h2;
  initial begin
    r1 = A;
    $display("%f", r1);
  end
endmodule
module m2;
  defparam f1.A = 9.6;
  m1 f1();
endmodule
