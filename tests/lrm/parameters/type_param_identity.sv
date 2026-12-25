// 6.20.3, 6.22.1 b): an overridden type parameter is the overriding type itself, not a copy of it.
module m #(type T = int);
  T v;
endmodule
module top;
  typedef struct {int a; byte b;} st_t;
  m #(st_t) u1();
  m #(st_t) u2();
  st_t x;
  initial begin
    u1.v = '{a: 7, b: 3};
    u2.v = u1.v;
    x = u2.v;
    $display("%0d %0d", x.a, x.b);
  end
endmodule
