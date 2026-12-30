// A constraint discards an error beside a deciding operand in either order (18.5.12), also in
// a random index, and a reduction in the bound of a tolerance range is that of a constraint.
module t;
  class Item;
    bit n;
  endclass

  class C;
    Item h;
    bit one = 1;
    rand bit [1:0] a[2];
    constraint c { a[(h.n == 1) || one] == 2; a[one || (h.n == 1)] == 2; }
  endclass

  class D;
    int q[$];
    rand int x, y;
    constraint c { x inside {[q.product() +/- 1]}; y == q.product(); }
  endclass

  C c = new;
  D d = new;
  bit failed, wrong;
  bit seen[4];

  initial begin
    repeat (200) begin
      if (!c.randomize() || !d.randomize()) failed = 1;
      if (c.a[1] != 2) wrong = 1;
      if (d.y != 1) wrong = 1;
      if (d.x >= 0 && d.x < 4) seen[d.x] = 1;
      else wrong = 1;
    end
    $display("failed: %0d, wrong: %0d, x: %0d%0d%0d%0d", failed, wrong, seen[0], seen[1], seen[2], seen[3]);
  end
endmodule
