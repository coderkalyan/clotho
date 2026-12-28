// this and super go by the class of the handle, not by that of the object: with a handle of
// type Middle, super.x is the variable of Base (8.14, 18.7).
module t;
  class Base;
    rand bit [15:0] x;
  endclass

  class Middle extends Base;
    rand bit [15:0] x;
  endclass

  class Derived extends Middle;
    rand bit [15:0] x;
    constraint own { x == 300; }
  endclass

  class Caller;
    function int run(Middle m);
      return m.randomize() with { super.x == 100; this.x == 200; };
    endfunction
  endclass

  Base b;
  Middle m;
  Derived d;
  Caller caller;
  int ret;

  initial begin
    d = new;
    m = d;
    b = d;
    caller = new;
    ret = caller.run(d);
    $display("returned %0d: %0d %0d %0d", ret, b.x, m.x, d.x);
  end
endmodule
