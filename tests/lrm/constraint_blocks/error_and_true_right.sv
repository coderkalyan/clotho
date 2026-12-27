// The same error on the right of `&&`, with the left side true: the conjunction is an error, so
// randomize() fails with a report (18.5.12).
class H;
  int v = 1;
endclass

class RightAnd;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { t && (h.v == 0); y == 3; }
endclass

module t;
  RightAnd b = new;
  int ok;

  initial begin
    b.y = 7;
    ok = b.randomize();
    $display("right %0d y=%0d", ok, b.y);
  end
endmodule
