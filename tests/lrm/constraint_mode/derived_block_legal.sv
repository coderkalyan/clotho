// The legal counterpart of derived_block_by_base: the call uses the Derived
// handle, which has block d.
class Base;
  rand int x;
  constraint c { x > 0; }
endclass

class Derived extends Base;
  constraint d { x < 10; }
endclass

module top;
  Derived a;
  initial begin
    a = new;
    a.d.constraint_mode(0);
    $display("%0d %0d", a.c.constraint_mode(), a.d.constraint_mode());
    $finish;
  end
endmodule
