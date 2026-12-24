// 7.2.2: a default member value can depend on a parameter, and then differs
// between instances.
module sub #(parameter int P = 1) ();
  typedef struct {
    int a = P * 2;
    int b;
  } st;
  st v;
endmodule

module t;
  sub #(.P(3)) u1 ();
  sub #(.P(5)) u2 ();
  sub u3 ();

  initial $display("%0d %0d %0d", u1.v.a, u2.v.a, u3.v.a);
endmodule
