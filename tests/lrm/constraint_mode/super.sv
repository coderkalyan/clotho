// Derived does not replace c, so super.c is the block that Derived inherits.
// Blocks c and e contradict each other.
class Base;
  rand int x;
  constraint c { x == 1; }
  constraint e { x == 5; }
endclass

class Derived extends Base;
  rand int y;
  constraint d { y == 2; }

  function void inherited_off();
    super.c.constraint_mode(0);
  endfunction
endclass

module top;
  Derived a;
  int ok;
  initial begin
    a = new;
    a.inherited_off();
    $display("%0d %0d", a.c.constraint_mode(), a.d.constraint_mode());
    ok = a.randomize();
    $display("ok=%0d x=%0d y=%0d", ok, a.x, a.y);
    $finish;
  end
endmodule
