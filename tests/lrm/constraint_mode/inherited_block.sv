// Block e contradicts the inherited block c, so randomize() succeeds only while c
// is off.
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  rand int y;
  constraint d { y == 2; }
  constraint e { x == 5; }
endclass

module top;
  Derived a, other;
  int ok;
  initial begin
    a = new;
    other = new;
    a.c.constraint_mode(0);
    $display("%0d %0d", a.c.constraint_mode(), a.d.constraint_mode());
    $display("%0d %0d", other.c.constraint_mode(), other.d.constraint_mode());
    ok = a.randomize();
    $display("ok=%0d x=%0d y=%0d", ok, a.x, a.y);
    $finish;
  end
endmodule
