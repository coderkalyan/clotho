// The unnamed form applies to all constraints of the object, including block d,
// which the type of the handle does not have. Neither block can be satisfied, so
// randomize() succeeds only if both are off.
class Base;
  rand int x;
  constraint c { x == 1; x == 2; }
endclass

class Derived extends Base;
  rand int y;
  constraint d { y == 3; y == 4; }
endclass

module top;
  Base b;
  Derived a;
  int ok;
  initial begin
    a = new;
    b = a;
    b.constraint_mode(0);
    $display("%0d %0d", a.c.constraint_mode(), a.d.constraint_mode());
    ok = a.randomize();
    $display("ok=%0d", ok);
    $finish;
  end
endmodule
