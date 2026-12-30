// super refers to the same object as this, so the unnamed form also turns off
// block d, which Base does not have.
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  rand int y;
  constraint d { y == 2; }

  function void all_off();
    super.constraint_mode(0);
  endfunction
endclass

module top;
  Derived a;
  initial begin
    a = new;
    a.all_off();
    $display("%0d %0d", a.c.constraint_mode(), a.d.constraint_mode());
    $finish;
  end
endmodule
