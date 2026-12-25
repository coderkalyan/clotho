module t;
  typedef struct { int v; } s_t;
  typedef struct { int v; } u_t;
  s_t s, s2;
  u_t u;
  initial begin
    $display("%b", s == s2);
    $display("%b", u == u);
  end
endmodule
