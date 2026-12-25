// 10.9.2, 5.10: members are given in declaration order; nested braces follow the nested structure.
module top;
  typedef struct { int a; struct { byte b; int c; } in; int d; } s_t;
  s_t s;
  initial begin
    s = '{1, '{2, 3}, 4};
    $display("%0d %0d %0d %0d", s.a, s.in.b, s.in.c, s.d);
  end
endmodule
