// 18.8: without a variable name, rand_mode() acts on all random variables of
// the object, whatever the type of the handle.
class Base;
  rand int x;
endclass

class Derived extends Base;
  rand int y;
endclass

module top;
  Derived d = new;
  Base b;
  int ok;

  task show(string tag);
    $display("%s: x=%0d y=%0d", tag, d.x.rand_mode(), d.y.rand_mode());
  endtask

  initial begin
    b = d;
    d.x = 1;
    d.y = 2;
    b.rand_mode(0);
    show("off");
    ok = d.randomize();
    $display("values kept: ok=%0d x=%0d y=%0d", ok, d.x, d.y);
    b.x.rand_mode(1);
    show("x on");
    b.rand_mode(1);
    show("on");
  end
endmodule
