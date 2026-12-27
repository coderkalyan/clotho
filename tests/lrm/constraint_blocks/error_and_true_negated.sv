// Under `!`, the error of the conjunction stays an error, so randomize() fails with a report
// (18.5.12).
class H;
  int v = 1;
endclass

class Negated;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { !((h.v == 0) && t); y == 3; }
endclass

module t;
  Negated c = new;
  int ok;

  initial begin
    c.y = 7;
    ok = c.randomize();
    $display("negated %0d y=%0d", ok, c.y);
  end
endmodule
