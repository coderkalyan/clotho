// 18.11: an argument is random for the call even if rand_mode() has made it
// inactive, and the modes are as before once the call returns.
class C;
  rand bit [7:0] x, y;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.x.rand_mode(0);
    p.y = 50;
    ok = p.randomize(x) with { x == 7; };
    $display("(x) ok=%0d x=%0d y=%0d", ok, p.x, p.y);
    $display("modes x=%0d y=%0d", p.x.rand_mode(), p.y.rand_mode());
    ok = p.randomize() with { y == 51; };
    $display("() ok=%0d x=%0d y=%0d", ok, p.x, p.y);
    ok = p.randomize() with { x == 8; };
    $display("() for x ok=%0d x=%0d", ok, p.x);
  end
endmodule
