// 20.6.1 b, h: default signing is removed, other signing stays, set apart by
// one space.
module top;
  int   signed     a;
  byte  signed     b;
  bit   unsigned   c;
  time  unsigned   d;
  int   unsigned   e;
  byte  unsigned   f;
  bit   signed     g;
  logic signed     h;
  initial begin
    $display("%s", $typename(a));
    $display("%s", $typename(b));
    $display("%s", $typename(c));
    $display("%s", $typename(d));
    $display("%s", $typename(e));
    $display("%s", $typename(f));
    $display("%s", $typename(g));
    $display("%s", $typename(h));
  end
endmodule
