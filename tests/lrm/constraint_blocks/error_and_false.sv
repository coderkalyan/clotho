// A null handle that is an evaluation error on one side of `&&` is discarded when the other side
// is false: the conjunction is false, so the constraint fails and randomize() returns 0 without a
// report. Under `!`, the same false conjunction is true, so the call succeeds (18.5.12).
class H;
  int v = 1;
endclass

class And;
  rand bit [3:0] y; H h; bit t = 0;
  constraint c { (h.v == 1) && t; y == 3; }
endclass

class Negated;
  rand bit [3:0] y; H h; bit t = 0;
  constraint c { !((h.v == 1) && t); y == 3; }
endclass

module t;
  And     a = new;
  Negated b = new;
  int ok;

  initial begin
    a.y = 7;
    ok = a.randomize();
    $display("and %0d y=%0d", ok, a.y);
    b.y = 7;
    ok = b.randomize();
    $display("negated %0d y=%0d", ok, b.y);
  end
endmodule
