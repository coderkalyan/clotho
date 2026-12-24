// 18.8: rand_mode() without a variable name acts on the random variables of the
// object, also when the class of the handle declares none.
class Base;
  int x;
endclass

class Derived extends Base;
  rand int y;
endclass

module top;
  Derived d = new;
  Base b;
  int ok;

  initial begin
    b = d;
    d.y = 5;
    b.rand_mode(0);
    $display("off: mode=%0d", d.y.rand_mode());
    ok = d.randomize();
    $display("value kept: ok=%0d y=%0d", ok, d.y);
    b.rand_mode(1);
    $display("on: mode=%0d", d.y.rand_mode());
  end
endmodule
