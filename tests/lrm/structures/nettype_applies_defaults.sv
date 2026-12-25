// 7.2.2, 6.7.3: default member values are applied to a net of a user-defined
// nettype; a member without one has the default value of its type, not z.
module t;
  typedef struct {
    int   a = 5;
    real  r = 1.5;
    logic b;
  } st;
  nettype st nt;
  nt w;

  initial #1 $display("%0d %0.1f %b", w.a, w.r, w.b);
endmodule
