// An evaluation error that a connective discards does not stop the block: the inputs after it
// keep their values (18.5.12). Each class has a masked failing input first, then an input that
// the solution must match exactly.
class H;
  int v = 1;
endclass

class NullFirst;
  rand bit [3:0] y; H h; bit t = 1; int s = 5;
  constraint c { ((h.v == 1) || t) == 1; y == s + 2; }
endclass

class IndexFirst;
  rand bit [3:0] y; bit a[2] = '{1, 1}; int k = 5; int s = 5;
  constraint c { (k >= 2 || a[k]) == 1; y == s + 2; }
endclass

module t;
  NullFirst  n = new;
  IndexFirst x = new;
  int ok;

  initial begin
    ok = n.randomize();
    $display("null %0d y=%0d", ok, n.y);
    ok = x.randomize();
    $display("index %0d y=%0d", ok, x.y);
  end
endmodule
