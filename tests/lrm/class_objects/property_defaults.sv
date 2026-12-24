// 8.7, Table 6-7: a property without an initializer gets the default value of
// its type.
class Inner;
  int v;
endclass

class C;
  int i;
  logic [3:0] l;
  bit [3:0] b;
  real r;
  string s;
  Inner h;
  int first = 1, second, third = 3;
endclass

module top;
  C c;
  initial begin
    c = new;
    $display("int %0d", c.i);
    $display("logic %b", c.l);
    $display("bit %b", c.b);
    $display("real is zero %0d", c.r == 0.0);
    $display("string [%s]", c.s);
    $display("handle is null %0d", c.h == null);
    $display("list %0d %0d %0d", c.first, c.second, c.third);
  end
endmodule
