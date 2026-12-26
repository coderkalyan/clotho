// randomize() is virtual. With an inline block, a call through a base class handle still
// uses the constraint that replaces the one of the base class (18.5.2, 18.7).
module t;
  class Base;
    rand bit [7:0] x;
    constraint range { x < 100; }
  endclass

  class Derived extends Base;
    constraint range { x > 200; }
  endclass

  Base b;
  Derived d;
  int ret;
  bit seen[256];
  bit ok;

  initial begin
    d = new;
    b = d;
    ok = 1;
    repeat (1000) begin
      ret = b.randomize() with { x < 203; };
      if (ret != 1) ok = 0;
      seen[b.x] = 1;
    end
    $write("returned 1: %0d, x:", ok);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
