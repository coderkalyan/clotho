// Derived replaces the inherited constraint c (18.5.2). A default argument of a method of Derived is written in
// Derived, so super.c.constraint_mode() in it names Base's block, which Derived replaces: illegal (8.15).
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  constraint c { x == 2; }

  function int get(int on = super.c.constraint_mode());
    return on;
  endfunction
endclass

module top;
  Derived a;
  int v;
  initial begin
    a = new;
    v = a.get();
    $finish;
  end
endmodule
