// Block d is new in Derived, so it is hidden from a Base handle (8.14).
class Base;
  rand int x;
  constraint c { x > 0; }
endclass

class Derived extends Base;
  constraint d { x < 10; }
endclass

module top;
  Base b;
  Derived a;
  initial begin
    a = new;
    b = a;
    b.d.constraint_mode(0);
    $display("%0d %0d", a.c.constraint_mode(), a.d.constraint_mode());
    $finish;
  end
endmodule
