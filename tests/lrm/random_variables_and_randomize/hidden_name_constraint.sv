// 18.8, 18.6.1: a hidden base class variable is still random while the variable
// that hides it is inactive, and the base class constraint applies to it.
class Base;
  rand bit [7:0] x;
  constraint kb { x == 5; }
endclass

class Derived extends Base;
  rand bit [7:0] x;
endclass

module top;
  Derived d = new;
  Base b;
  int ok;

  initial begin
    b = d;
    d.x = 77;
    d.x.rand_mode(0);
    ok = d.randomize();
    $display("ok=%0d derived=%0d base=%0d", ok, d.x, b.x);
  end
endmodule
