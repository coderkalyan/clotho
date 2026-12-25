// 7.2.2, Table 6-7: a member without a default member value starts at the
// default value of its own type.
module t;
  struct {
    int         i;
    logic [3:0] l;
    string      s;
    real        r;
    byte        a[2];
    struct {
      logic q;
      bit   b;
    } n;
  } v;

  initial begin
    $display("%0d %b [%s] %0.1f", v.i, v.l, v.s, v.r);
    $display("%0d %b %b", v.a[1], v.n.q, v.n.b);
  end
endmodule
