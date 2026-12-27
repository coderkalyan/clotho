// The same error on the right of `||`, with the left side false: randomize() fails with a report
// (18.5.12, Figure 18-3).
class H;
  int v = 1;
endclass

class RightFalse;
  rand bit [3:0] y; H h; bit t = 0;
  constraint c { t || (h.v == 0); }
endclass

module t;
  RightFalse d = new;
  int ok;

  initial begin
    d.y = 7;
    ok = d.randomize();
    $display("right false %0d y=%0d", ok, d.y);
  end
endmodule
