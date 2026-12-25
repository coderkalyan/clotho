// 5.10: replications nest through two array dimensions, a structure and an array member.
module top;
  typedef struct { int a; int b [4]; } ab_t;
  ab_t v [1:0][2:0];
  int a = 1, b = 2, c = 3;
  initial begin
    v = '{2{'{3{'{a, '{2{b, c}}}}}}};
    $display("%0d %0d %0d %0d %0d", v[0][0].a, v[0][0].b[0], v[0][0].b[1], v[0][0].b[2], v[0][0].b[3]);
    $display("%0d %0d %0d %0d %0d", v[1][2].a, v[1][2].b[0], v[1][2].b[1], v[1][2].b[2], v[1][2].b[3]);
  end
endmodule
