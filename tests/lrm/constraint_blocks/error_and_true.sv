// A null handle that is an evaluation error on one side of `&&` is not discarded when the other
// side is true: the conjunction is an error, so randomize() fails with a report (18.5.12). Under
// `!`, the error stays an error.
class H;
  int v = 1;
endclass

class LeftAnd;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { (h.v == 0) && t; y == 3; }
endclass

class RightAnd;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { t && (h.v == 0); y == 3; }
endclass

class Negated;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { !((h.v == 0) && t); y == 3; }
endclass

module t;
  LeftAnd  a = new;
  RightAnd b = new;
  Negated  c = new;
  int ok;

  initial begin
    a.y = 7;
    ok = a.randomize();
    $display("left %0d y=%0d", ok, a.y);
    b.y = 7;
    ok = b.randomize();
    $display("right %0d y=%0d", ok, b.y);
    c.y = 7;
    ok = c.randomize();
    $display("negated %0d y=%0d", ok, c.y);
  end
endmodule
