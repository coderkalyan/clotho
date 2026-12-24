// 7.2.2: a structure that contains a union gives no default member values
// itself, but a member's own type can have them if it contains no union.
module t;
  typedef struct {
    int a = 1;
  } d_t;
  struct {
    d_t d;
    union {
      int       i;
      shortreal f;
    } u;
  } s;

  initial begin
    s.u.i = 2;
    $display("%0d %0d", s.d.a, s.u.i);
  end
endmodule
