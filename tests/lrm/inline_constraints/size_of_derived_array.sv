// Through a base class handle the block cannot name an array that only the derived class
// has, and the derived class's constraints still choose its size in the call (18.4, 18.5.2,
// 18.7).
module t;
  class Base;
    rand bit [7:0] x;
  endclass
  class Derived extends Base;
    rand bit [7:0] q[$];
    constraint c {
      q.size() == 3;
      foreach (q[i]) q[i] == x + i;
    }
  endclass
  Base b;
  Derived d;
  int ret;
  initial begin
    d = new;
    b = d;
    ret = b.randomize() with { x == 4; };
    $display("returned %0d: %0d %0d, %0d %0d %0d", ret, b.x, d.q.size(), d.q[0], d.q[1], d.q[2]);
  end
endmodule
