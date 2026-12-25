// Variables outside the randomized object are state variables, also a rand variable of an
// object whose handle is not rand (18.5.8 c).
module t;
  int outer = 50;

  class D;
    rand bit [7:0] v;
  endclass

  class C;
    rand bit [7:0] x, y;
    D d;
    constraint c { x == d.v + 1; y == outer; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.d = new;
    c.d.v = 100;
    ret = c.randomize();
    $display("returned %0d: x=%0d y=%0d d.v=%0d", ret, c.x, c.y, c.d.v);
  end
endmodule
