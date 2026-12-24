// 18.7, 18.6.1: names in an inline block are looked up in the class of the
// handle, while the variables and constraints are those of the object. Base has
// no y, so y is the variable at the call.
class Base;
  rand int x;
endclass

class Derived extends Base;
  rand int y;
  constraint ky { y == 20; }
endclass

module top;
  Derived d = new;
  Base b;
  int y = 7;
  int ok;

  initial begin
    b = d;
    ok = b.randomize() with { x == y; };
    $display("ok=%0d x=%0d d.y=%0d", ok, d.x, d.y);
  end
endmodule
