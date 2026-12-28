// Derived::c replaced the inherited block (18.5.2), so it is the only block c of
// the object and super.c.constraint_mode() acts on it. Block e contradicts both
// versions of c.
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  constraint c { x == 2; }
  constraint e { x == 5; }

  function void super_off();
    super.c.constraint_mode(0);
  endfunction
endclass

module top;
  Derived a;
  int ok;
  initial begin
    a = new;
    a.super_off();
    $display("%0d %0d", a.c.constraint_mode(), a.e.constraint_mode());
    ok = a.randomize();
    $display("ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
