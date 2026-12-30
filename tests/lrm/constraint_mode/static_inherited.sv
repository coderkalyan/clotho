// Derived inherits s, so the call affects the same constraint in Base objects.
// Blocks s and e contradict each other.
class Base;
  rand int x;
  static constraint s { x == 1; }
  constraint e { x == 5; }
endclass

class Derived extends Base;
endclass

module top;
  Base b;
  Derived d;
  int ok;
  initial begin
    b = new;
    d = new;
    d.s.constraint_mode(0);
    $display("%0d %0d", b.s.constraint_mode(), d.s.constraint_mode());
    ok = b.randomize();
    $display("ok=%0d x=%0d", ok, b.x);
    $finish;
  end
endmodule
