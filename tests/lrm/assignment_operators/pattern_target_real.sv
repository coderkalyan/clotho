// 10.9: each target of a pattern is assigned as by an assignment, so a real one takes a real
// value, and 6.12.1 rounds a real value that an integer takes.
module t;
  typedef struct { real a; int b; } s_t;
  s_t s = '{2.5, 4};
  real r;
  int i;
  initial begin
    '{r, i} = s;
    $display("%g %0d", r, i);
    '{i, r} = s;
    $display("%0d %g", i, r);
  end
endmodule
