// local:: can qualify a class scope. Without it, a class nested in the object's class is
// found first (18.7.1).
module t;
  class Limits;
    localparam int MAX = 200;
  endclass

  class C;
    class Limits;
      localparam int MAX = 100;
    endclass

    rand bit [15:0] x, y;
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { x == Limits::MAX; y == local::Limits::MAX; };
    $display("returned %0d: %0d %0d", ret, c.x, c.y);
  end
endmodule
