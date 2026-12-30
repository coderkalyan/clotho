// A unique group has the element that a random index selects, and not the others (18.5.4).
// Two indexes that select one element reach it twice (docs/lrm/990.md).
module t;
  class One;
    rand bit [3:0] a[3], x;
    rand bit [1:0] y;
    constraint c { unique {x, a[y]}; }
  endclass

  class Two;
    rand bit a[2];
    rand bit i, j;
    constraint c { unique {a[i], a[j]}; }
  endclass

  One o = new;
  Two t = new;
  bit failed, wrong, same;
  bit seen[4];

  initial begin
    repeat (200) begin
      if (!o.randomize() || !t.randomize()) failed = 1;
      if (o.y > 2 || o.x == o.a[o.y]) wrong = 1;
      if (t.i != t.j && t.a[0] == t.a[1]) wrong = 1;
      if (t.i == t.j) same = 1;
      seen[o.y] = 1;
    end
    $display("failed: %0d, wrong: %0d, same: %0d, y: %0d%0d%0d", failed, wrong, same, seen[0], seen[1], seen[2]);
  end
endmodule
