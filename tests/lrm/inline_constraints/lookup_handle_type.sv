// Names are looked up in the class of the handle. A member that only the derived class of
// the object has is not found, so the variable of the caller is used (18.7).
module t;
  class Base;
    rand bit [15:0] x;
  endclass

  class Derived extends Base;
    int lim = 100;
  endclass

  Base b;
  Derived d;
  int lim = 200;
  int ret;

  initial begin
    d = new;
    b = d;
    ret = b.randomize() with { x == lim; };
    $display("base handle: %0d, %0d", ret, b.x);
    ret = d.randomize() with { x == lim; };
    $display("derived handle: %0d, %0d", ret, d.x);
  end
endmodule
