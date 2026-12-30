// Derived replaces the inherited constraint c (18.5.2), so the base's c is not in the object.
// Base::c names that base block in a method of Derived: illegal (8.23).
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  constraint c { x == 2; }

  function void scoped_off();
    Base::c.constraint_mode(0);
  endfunction
endclass

module top;
  Derived a;
  initial begin
    a = new;
    a.scoped_off();
    $finish;
  end
endmodule
