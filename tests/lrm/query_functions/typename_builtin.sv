// 20.6.1: the name of a built-in type.
module top;
  bit       a;
  logic     b;
  byte      c;
  shortint  d;
  int       e;
  longint   f;
  integer   g;
  time      h;
  real      i;
  shortreal j;
  string    k;
  initial begin
    $display("%s", $typename(a));
    $display("%s", $typename(b));
    $display("%s", $typename(c));
    $display("%s", $typename(d));
    $display("%s", $typename(e));
    $display("%s", $typename(f));
    $display("%s", $typename(g));
    $display("%s", $typename(h));
    $display("%s", $typename(i));
    $display("%s", $typename(j));
    $display("%s", $typename(k));
  end
endmodule
