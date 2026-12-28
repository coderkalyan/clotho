// The object has one block named c, the one from Derived, which replaced the
// inherited block (18.5.2). The call through the base handle turns it off. Block
// e contradicts both versions of c, so randomize() succeeds only if neither
// applies.
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  constraint c { x == 2; }
  constraint e { x == 5; }
endclass

module top;
  Base b;
  Derived d;
  int ok;
  initial begin
    d = new;
    b = d;
    b.c.constraint_mode(0);
    $display("%0d %0d", b.c.constraint_mode(), d.c.constraint_mode());
    ok = d.randomize();
    $display("ok=%0d x=%0d", ok, d.x);
    $finish;
  end
endmodule
