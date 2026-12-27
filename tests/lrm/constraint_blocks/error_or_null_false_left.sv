// A null handle that is an evaluation error on the left of `||`, with the other side false, is not
// discarded: the error is the constraint's, so randomize() fails with a report (18.5.12, Figure 18-3).
class H;
  int v = 1;
endclass

class LeftFalse;
  rand bit [3:0] y; H h; bit t = 0;
  constraint c { (h.v == 0) || t; }
endclass

module t;
  LeftFalse c = new;
  int ok;

  initial begin
    c.y = 7;
    ok = c.randomize();
    $display("left false %0d y=%0d", ok, c.y);
  end
endmodule
