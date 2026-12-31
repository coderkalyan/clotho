// In a random index, `$` is the last index of the queue selected from, at the size it has in
// the call (7.10, 6.20.7, 18.5.7.1): of a state queue and a random one, in a `with` clause,
// in the bound of a range, and where the call chooses the size.
module t;
  class State;
    bit [7:0] q[$] = '{3, 5, 9};
    rand bit [1:0] i;
    rand int j;
    constraint c { q[$ - i] == 9; q[$ - j] == 3; }
  endclass

  class Random;
    rand bit [3:0] q[$];
    rand bit i;
    constraint c { q.size() == 2; q[$ - i] == 4; }
  endclass

  class With;
    bit [3:0] s[$] = '{1, 2, 3, 4};
    rand bit [1:0] a[3];
    rand bit [7:0] n;
    constraint c { foreach (a[k]) a[k] == 2 - k; n == a.sum() with (8'(s[$ - item])); }
  endclass

  class Bound;
    bit [3:0] q[$] = '{1, 6};
    rand bit i;
    rand bit [3:0] x;
    constraint c { x inside {[0:q[$ - i]]}; i == 1; }
  endclass

  class Sized;
    rand bit [3:0] q[$];
    rand bit [1:0] i;
    constraint c { q.size() inside {[1:3]}; q[$ - i] == 7; }
  endclass

  State a = new;
  Random b = new;
  With w = new;
  Bound d = new;
  Sized e = new;
  bit failed, wrong;
  bit seen_i[2], seen_x[16];

  initial begin
    repeat (200) begin
      if (!a.randomize() || !b.randomize() || !w.randomize() || !d.randomize() || !e.randomize())
        failed = 1;
      if (a.i != 0 || a.j != 2) wrong = 1;
      if (b.q[1 - b.i] != 4) wrong = 1;
      if (w.n != 9) wrong = 1;
      if (e.q[e.q.size() - 1 - e.i] != 7) wrong = 1;
      seen_i[b.i] = 1;
      seen_x[d.x] = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
    $display("random queue, i: %0d%0d", seen_i[0], seen_i[1]);
    $write("range bound, x:");
    foreach (seen_x[k]) if (seen_x[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
