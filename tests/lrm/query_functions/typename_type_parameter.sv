// 20.6.1: a type parameter resolves to the type of each instance.
module sub #(parameter type T = int);
  string s;
  initial s = $typename(T);
endmodule

module top;
  typedef byte b_t;
  sub         u0();
  sub #(real) u1();
  sub #(b_t)  u2();
  initial begin
    #1;
    $display("default %s", u0.s);
    $display("real %s", u1.s);
    $display("typedef %s", u2.s);
  end
endmodule
