// Derived::s replaces Base::s and is a different constraint, so turning off
// Base::s leaves it on.
class Base;
  rand int x;
  static constraint s { x == 1; }
endclass

class Derived extends Base;
  static constraint s { x == 2; }
endclass

module top;
  Base b;
  Derived d;
  int ok;
  initial begin
    b = new;
    d = new;
    b.s.constraint_mode(0);
    $display("%0d %0d", b.s.constraint_mode(), d.s.constraint_mode());
    ok = d.randomize();
    $display("ok=%0d x=%0d", ok, d.x);
    $finish;
  end
endmodule
