// A null handle that is an evaluation error on one side of `||` is discarded when the other side
// is true: the constraint holds and the others hold with it (18.5.12, the `||` rule). With the
// other side false, the error is not discarded and randomize() fails with a report.
class H;
  int v = 1;
endclass

class Left;
  rand bit [3:0] y, z; H h; bit t = 1;
  constraint c { (h.v == 1) || t; y == 3; z == y + 1; }
endclass

class Right;
  rand bit [3:0] y, z; H h; bit t = 1;
  constraint c { t || (h.v == 1); y == 3; z == y + 1; }
endclass

class LeftFalse;
  rand bit [3:0] y; H h; bit t = 0;
  constraint c { (h.v == 1) || t; }
endclass

class RightFalse;
  rand bit [3:0] y; H h; bit t = 0;
  constraint c { t || (h.v == 1); }
endclass

module t;
  Left       a = new;
  Right      b = new;
  LeftFalse  c = new;
  RightFalse d = new;
  int ok;

  initial begin
    ok = a.randomize();
    $display("left %0d y=%0d z=%0d", ok, a.y, a.z);
    ok = b.randomize();
    $display("right %0d y=%0d z=%0d", ok, b.y, b.z);
    c.y = 7;
    ok = c.randomize();
    $display("left false %0d y=%0d", ok, c.y);
    d.y = 7;
    ok = d.randomize();
    $display("right false %0d y=%0d", ok, d.y);
  end
endmodule
