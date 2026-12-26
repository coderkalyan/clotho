// A constraint that needs a variable of a null handle without a guard is an error. The call returns
// 0 and changes nothing (18.5.12, 18.6.3; principle 2 of constraint-errors-2).
module t;
  class Inner;
    rand bit [3:0] v;
  endclass

  class Outer;
    rand Inner inner;
    rand bit [3:0] x, y;
    constraint c { x <= inner.v; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.x = 5;
    o.y = 6;
    ret = o.randomize();
    $display("returned %0d: x=%0d y=%0d", ret, o.x, o.y);
  end
endmodule
