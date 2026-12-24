// 18.8: a variable that hides one of the base class is a separate random
// variable with its own mode.
class Base;
  rand int x;
endclass

class Derived extends Base;
  rand int x;
endclass

module top;
  Derived d = new;
  Base b;
  int ok;

  initial begin
    b = d;
    d.x = 77;
    d.x.rand_mode(0);
    $display("modes derived=%0d base=%0d", d.x.rand_mode(), b.x.rand_mode());
    ok = d.randomize();
    $display("ok=%0d derived=%0d", ok, d.x);
  end
endmodule
