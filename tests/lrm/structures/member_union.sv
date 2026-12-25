// 7.2: an unpacked structure can contain a union, as long as its members have
// no default member values (7.2.2).
module t;
  struct {
    int a;
    union {
      int       i;
      shortreal f;
    } n;
    int b;
  } s;

  initial begin
    s.a = 1;
    s.b = 2;
    s.n.i = 77;
    $display("%0d %0d %0d", s.a, s.n.i, s.b);
  end
endmodule
