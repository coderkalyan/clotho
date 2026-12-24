// 18.8: random variables start active. An inactive one keeps its value, and
// rand_mode() without an argument returns the current mode.
class C;
  rand int x, y;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    $display("initial: modes %0d %0d", p.x.rand_mode(), p.y.rand_mode());
    p.y = 1;
    p.y.rand_mode(0);
    $display("y off: modes %0d %0d", p.x.rand_mode(), p.y.rand_mode());
    ok = p.randomize();
    $display("y kept: ok=%0d y=%0d", ok, p.y);
    p.y.rand_mode(1);
    $display("y on: modes %0d %0d", p.x.rand_mode(), p.y.rand_mode());
  end
endmodule
