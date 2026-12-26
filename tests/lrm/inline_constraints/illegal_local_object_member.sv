// local:: skips the object's class, so it cannot reach a member that only the object has.
module t;
  class C;
    rand bit [15:0] x;
    int lim = 100;
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize() with { x == local::lim; });
  end
endmodule
