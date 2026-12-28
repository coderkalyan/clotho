// A rand variable that rand_mode(0) made inactive is a state variable in the block. Naming
// it there does not make it random (18.7, 18.8).
module t;
  class C;
    rand bit [15:0] x, y;
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    c.x.rand_mode(0);
    ret = c.randomize() with { x == 6; };
    $display("x == 6: %0d, x %0d", ret, c.x);
    ret = c.randomize() with { y == x + 1; };
    $display("y == x + 1: %0d, %0d %0d", ret, c.x, c.y);
  end
endmodule
