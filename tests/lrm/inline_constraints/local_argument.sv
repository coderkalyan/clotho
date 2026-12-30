// local:: skips the object's class, so local::x is the argument and x is the random
// variable (18.7.1).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  function automatic int run(C c, int x);
    return c.randomize() with { x == local::x + 1; };
  endfunction

  C c;
  int ret;

  initial begin
    c = new;
    ret = run(c, 100);
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
