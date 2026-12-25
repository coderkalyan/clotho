// 18.8, 18.5.8: rand_mode(0) on a handle removes the object, its variables and
// its constraints from the call. The modes inside the object do not change.
class Child;
  rand bit [7:0] v;
  constraint small_v { v < 100; }
endclass

class Parent;
  rand Child c = new;
  rand bit [7:0] x;
endclass

module top;
  Parent p = new;
  int ok;

  initial begin
    p.c.v = 200;
    p.c.rand_mode(0);
    $display("modes c=%0d c.v=%0d", p.c.rand_mode(), p.c.v.rand_mode());
    ok = p.randomize() with { x == c.v; };
    $display("parent: ok=%0d x=%0d c.v=%0d", ok, p.x, p.c.v);
    ok = p.c.randomize() with { v > 98; };
    $display("child: ok=%0d c.v=%0d", ok, p.c.v);
  end
endmodule
