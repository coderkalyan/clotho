// 6.19: a value may refer to parameters, so it can differ between instances.
module sub #(parameter int P = 1);
  localparam int L = P * 2;
  enum {A = P, B, C = L + 100} v;
  initial begin
    #P;
    v = B;
    $display("%0d %0d %0d %s", A, v, C, v.name());
  end
endmodule

module top;
  sub           s1();
  sub #(.P(3))  s2();
  sub #(.P(10)) s3();
endmodule
