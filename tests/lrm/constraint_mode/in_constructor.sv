// The base constructor turns off its own block c. Construction of the Derived
// part comes after that and does not turn c on again. Blocks c and e contradict
// each other.
class Base;
  rand int x;
  constraint c { x == 1; }
  constraint e { x == 5; }

  function new();
    this.c.constraint_mode(0);
  endfunction
endclass

class Derived extends Base;
  rand int y = 7;
  constraint d { y == 2; }

  function new();
    super.new();
  endfunction
endclass

module top;
  Derived a;
  int ok;
  initial begin
    a = new;
    $display("%0d %0d", a.c.constraint_mode(), a.d.constraint_mode());
    ok = a.randomize();
    $display("ok=%0d x=%0d y=%0d", ok, a.x, a.y);
    $finish;
  end
endmodule
