// The arguments decide what is random, and the identifier list decides what refers to the
// object. The two lists are independent (18.7, 18.11).
module t;
  class C;
    rand bit [15:0] x, y;
    int lim = 100;
  endclass

  C c;
  int y = 6;
  int lim = 200;
  int ret;

  initial begin
    c = new;
    c.x = 10;
    ret = c.randomize(y) with (x, y) { y == x + lim; };
    $display("random y, listed x and y: %0d, %0d %0d", ret, c.x, c.y);
    ret = c.randomize(x) with (y) { y == 210; };
    $display("random x, listed y: %0d, y %0d", ret, c.y);
    ret = c.randomize(x, y) with (x) { x == y; };
    $display("random x and y, listed x: %0d, x %0d", ret, c.x);
  end
endmodule
