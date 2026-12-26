// 8.12: a copy has every property of the object, also where the class has a property whose
// type is a class derived from it.
typedef class Derived;

class Base;
  int x;
  Derived d;
  string s;
endclass

class Derived extends Base;
  int y;
endclass

module top;
  Base a, c;
  Derived e, f;

  initial begin
    a = new;
    a.x = 5;
    a.d = new;
    a.s = "a";
    c = new a;
    $display("copy %0d %s, same handle %0d", c.x, c.s, c.d == a.d);
    e = new;
    e.x = 6;
    e.y = 7;
    a = e;
    c = new a;
    if ($cast(f, c)) $display("derived copy %0d %0d", f.x, f.y);
  end
endmodule
