// Derived replaces the inherited constraint c (18.5.2), so the base's c is not in the object.
// The query super.c.constraint_mode, without parentheses, in a method of Derived names that base
// block: illegal (8.15).
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  constraint c { x == 2; }

  function bit super_on();
    return super.c.constraint_mode;
  endfunction
endclass

module top;
  Derived a;
  bit ok;
  initial begin
    a = new;
    ok = a.super_on();
    $finish;
  end
endmodule
