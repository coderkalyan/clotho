// Pure redeclares the constraint c of Base as pure, and Impl implements it. Base::c names Base's block, which Pure
// replaces with a pure constraint between Impl and Base: illegal (8.23, 18.5.2).
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

virtual class Pure extends Base;
  pure constraint c;
endclass

class Impl extends Pure;
  constraint c { x == 2; }

  function void scoped_off();
    Base::c.constraint_mode(0);
  endfunction
endclass

module top;
  Impl a;
  initial begin
    a = new;
    a.scoped_off();
    $finish;
  end
endmodule
