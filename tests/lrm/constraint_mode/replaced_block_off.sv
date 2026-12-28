// Derived::c replaces Base::c, so a Derived object has no x == 1 constraint, even
// while c is off. Block e sets x to n, which is never 1, so both calls would fail
// if Base::c applied.
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  int n;
  constraint c { x == 2; }
  constraint e { x == n; }
endclass

module top;
  Derived d;
  int ok;
  initial begin
    d = new;
    d.n = 2;
    ok = d.randomize();
    $display("on: ok=%0d x=%0d", ok, d.x);
    d.c.constraint_mode(0);
    d.n = 5;
    ok = d.randomize();
    $display("off: ok=%0d x=%0d", ok, d.x);
    $finish;
  end
endmodule
