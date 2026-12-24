// 6.20.1, 23.3.2, A.2.4: a value may be a min:typ:max expression in all four places that set one.
module m;
  parameter P = 5:5:5;
endmodule
module top;
  m u0();
  m #(6:6:6) u1();
  m #(.P(7:7:7)) u2();
  m u3();
  defparam u3.P = 8:8:8;
  initial $display("%0d %0d %0d %0d", u0.P, u1.P, u2.P, u3.P);
endmodule
