// 18.9, 18.5.2: a constraint of the same name in a derived class replaces the
// inherited one, so the object has one constraint k and one mode for it, also
// when it is named through a base class handle.
class Base;
  rand bit [7:0] x;
  constraint k { x == 1; }
endclass

class Derived extends Base;
  constraint k { x == 2; }
endclass

module top;
  Derived d = new;
  Base b;
  int ok;

  initial begin
    b = d;
    b.k.constraint_mode(0);
    $display("base=%0d derived=%0d", b.k.constraint_mode(),
             d.k.constraint_mode());
    ok = d.randomize() with { x == 7; };
    $display("off ok=%0d x=%0d", ok, d.x);
    b.k.constraint_mode(1);
    ok = d.randomize();
    $display("on ok=%0d x=%0d", ok, d.x);
  end
endmodule
