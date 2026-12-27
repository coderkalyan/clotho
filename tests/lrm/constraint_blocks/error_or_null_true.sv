// A null handle that is an evaluation error on one side of `||` is discarded when the other side
// is true: the constraint holds and the others hold with it (18.5.12, the `||` rule). The reads
// are `h.v == 0`, so a null read as 0 would hold too; error_or_null_false tells that apart.
class H;
  int v = 1;
endclass

class Left;
  rand bit [3:0] y, z; H h; bit t = 1;
  constraint c { (h.v == 0) || t; y == 3; z == y + 1; }
endclass

class Right;
  rand bit [3:0] y, z; H h; bit t = 1;
  constraint c { t || (h.v == 0); y == 3; z == y + 1; }
endclass

module t;
  Left  a = new;
  Right b = new;
  int ok;

  initial begin
    ok = a.randomize();
    $display("left %0d y=%0d z=%0d", ok, a.y, a.z);
    ok = b.randomize();
    $display("right %0d y=%0d z=%0d", ok, b.y, b.z);
  end
endmodule
