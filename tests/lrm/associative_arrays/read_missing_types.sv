// 7.8.6, Table 7-1: the value of a nonexistent entry depends on the element type,
// and reading it allocates nothing.
module top;
  class C;
    int v;
  endclass
  logic [3:0] l[int];
  string s[int];
  C c[int];
  real r[int];
  initial begin
    $display("logic %b", l[1]);
    $display("string [%s]", s[1]);
    $display("class is null %0d", c[1] == null);
    $display("real %.1f", r[1]);
    $display("num %0d %0d %0d %0d", l.num(), s.num(), c.num(), r.num());
  end
endmodule
