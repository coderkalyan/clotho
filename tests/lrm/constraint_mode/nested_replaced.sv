// A nested class is its own class: Inner extends Base and replaces c (18.5.2), so super.c.constraint_mode() in its
// property initializer names Base's block, which Inner replaces: illegal (8.15).
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Outer;
  class Inner extends Base;
    constraint c { x == 3; }
    int mode = super.c.constraint_mode();
  endclass
endclass

module top;
  initial begin
    $finish;
  end
endmodule
