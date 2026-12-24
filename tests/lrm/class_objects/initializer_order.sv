// 8.7, 8.9, 10.5: the properties of one class are initialized in the order of
// their declarations, and so are its static properties.
class Inner;
  int x = 4;
endclass

class C;
  int a = 1;
  int b = a + 1;
  int c = a + b;
  Inner h = new;
  int from_h = (h == null) ? -1 : h.x + 1;
  static int sa = 10;
  static int sb = sa + 1;
  static int sc = sa + sb;
  static Inner sh = new;
  static int from_sh = (sh == null) ? -1 : sh.x + 2;
endclass

module top;
  C p;
  initial begin
    $display("static integers %0d %0d %0d", C::sa, C::sb, C::sc);
    $display("static object, then its member %0d", C::from_sh);
    p = new;
    $display("integers %0d %0d %0d", p.a, p.b, p.c);
    $display("object, then its member %0d", p.from_h);
  end
endmodule
