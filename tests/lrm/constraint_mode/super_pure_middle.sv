// Pure redeclares the constraint c of Base as pure, and Impl implements it. super.c in Impl names Pure's c, which is
// pure and has no mode of its own: illegal (LRM 18.5.2).
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

virtual class Pure extends Base;
  pure constraint c;
endclass

class Impl extends Pure;
  constraint c { x == 2; }

  function void super_off();
    super.c.constraint_mode(0);
  endfunction
endclass

module top;
  Impl a;
  initial begin
    a = new;
    a.super_off();
    $finish;
  end
endmodule
