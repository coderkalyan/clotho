// Derived replaces the inherited constraint c (18.5.2). A property initializer is a context of its class, so
// super.c.constraint_mode() in it names Base's block, which Derived replaces: illegal (8.15).
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  constraint c { x == 2; }
  int mode = super.c.constraint_mode();
endclass

module top;
  Derived a;
  initial begin
    a = new;
    $finish;
  end
endmodule
