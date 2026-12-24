// 10.9: in a pattern on the left-hand side "each member expression shall have a bit-stream data
// type", which a real does not have.
module t;
  typedef struct { real a; int b; } s_t;
  s_t s = '{2.5, 4};
  real r;
  int i;
  initial begin
    '{r, i} = s;
    $display("%g %0d", r, i);
  end
endmodule
