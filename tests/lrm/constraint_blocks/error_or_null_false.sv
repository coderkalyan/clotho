// A null handle that is an evaluation error on one side of `||` is not discarded when the other
// side is false: the error is the constraint's, so randomize() fails with a report and changes
// nothing (18.5.12, Figure 18-3). The reads are `h.v == 0`: a null read as 0 would make the
// constraint hold, and the call would return 1.
class H;
  int v = 1;
endclass

class LeftFalse;
  rand bit [3:0] y; H h; bit t = 0;
  constraint c { (h.v == 0) || t; }
endclass

class RightFalse;
  rand bit [3:0] y; H h; bit t = 0;
  constraint c { t || (h.v == 0); }
endclass

module t;
  LeftFalse  c = new;
  RightFalse d = new;
  int ok;

  initial begin
    c.y = 7;
    ok = c.randomize();
    $display("left false %0d y=%0d", ok, c.y);
    d.y = 7;
    ok = d.randomize();
    $display("right false %0d y=%0d", ok, d.y);
  end
endmodule
