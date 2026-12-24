// 18.6.1: randomize() is virtual, so a call through a base class handle uses
// the variables and constraints of the object's own class.
class Base;
  rand bit [7:0] x;
endclass

class Derived extends Base;
  rand bit [7:0] y;
  constraint k { x == 21; y == 22; }
endclass

module top;
  Derived d = new;
  Base b;
  int ok;

  initial begin
    b = d;
    ok = b.randomize();
    $display("ok=%0d x=%0d y=%0d", ok, d.x, d.y);
  end
endmodule
