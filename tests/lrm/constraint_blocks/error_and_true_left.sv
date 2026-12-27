// A null handle that is an evaluation error on the left of `&&`, with the other side true, is not
// discarded: the conjunction is an error, so randomize() fails with a report (18.5.12). Here the
// error is on the left.
class H;
  int v = 1;
endclass

class LeftAnd;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { (h.v == 0) && t; y == 3; }
endclass

module t;
  LeftAnd a = new;
  int ok;

  initial begin
    a.y = 7;
    ok = a.randomize();
    $display("left %0d y=%0d", ok, a.y);
  end
endmodule
