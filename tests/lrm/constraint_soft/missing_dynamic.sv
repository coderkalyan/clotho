// An element that a dynamic array does not have, or an associative array without a default, is
// missing: the soft constraint is discarded, and applies again once the element is there
// (18.5.13; docs/lrm/989.md).
module t;
  class C;
    rand bit [7:0] x;
    bit [7:0] a[] = '{1, 2};
    bit [7:0] m[int];
    int i = 5;
    constraint fallback { soft x == 2; }
    constraint element { soft x == a[i]; }
    constraint entry { soft x == m[i]; }
  endclass

  C c;
  initial begin
    c = new;
    c.entry.constraint_mode(0);
    $display("%0d %0d", c.randomize(), c.x);
    c.a = new[6];
    c.a[5] = 9;
    $display("%0d %0d", c.randomize(), c.x);
    c.entry.constraint_mode(1);
    c.element.constraint_mode(0);
    $display("%0d %0d", c.randomize(), c.x);
    c.m[5] = 8;
    $display("%0d %0d", c.randomize(), c.x);
  end
endmodule
