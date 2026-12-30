// An x in the tolerance is illegal in a constraint. It is not a tolerance of 0. The center is
// 4-state, so that the cast to its type keeps the x (11.4.13, 18.3).
module t;
  class C;
    rand int x;
    integer a, b;
    constraint c { x inside {[a +/- b]}; }
  endclass

  C c;

  initial begin
    c = new;
    c.a = 5;
    c.b = 'x;
    $display("returned %0d", c.randomize());
  end
endmodule
