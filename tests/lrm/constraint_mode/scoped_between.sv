// Derived replaces c, and Further extends Derived. In a method of Further, Base::c names Base's block, which
// Derived replaces: illegal, although Further does not replace c itself (8.23, 18.5.2).
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  constraint c { x == 2; }
endclass

class Further extends Derived;
  function void scoped_off();
    Base::c.constraint_mode(0);
  endfunction
endclass

module top;
  Further a;
  initial begin
    a = new;
    a.scoped_off();
    $finish;
  end
endmodule
