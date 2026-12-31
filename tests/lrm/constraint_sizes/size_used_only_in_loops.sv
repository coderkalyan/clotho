// The size of an array may be set only inside a foreach, whose body is a set of constraints
// for each element of another array. The array is resized to that size and every element is
// then constrained, whether the array grows or shrinks (18.4, 18.5.7.1).
module t;
  // The loop that sets the size is written first.
  class SizeFirst;
    int k[1];
    rand bit [7:0] a[];
    constraint s { foreach (k[i]) a.size() == k[i]; }
    constraint e { foreach (a[i]) a[i] < 9; }
  endclass

  // The loop over the sized array is written first, on a bounded queue.
  class LoopFirst;
    int k[1];
    rand bit [7:0] q[$:7];
    constraint e { foreach (q[i]) q[i] < 9; }
    constraint s { foreach (k[i]) q.size() == k[i]; }
  endclass

  // The size of b comes from an element of a, whose size is set in a loop as well.
  class Chain;
    int k[1];
    rand bit [3:0] a[], b[];
    constraint sa { foreach (k[i]) a.size() == k[i]; }
    constraint ea { foreach (a[i]) a[i] == 2; }
    constraint sb { foreach (k[i]) b.size() == int'(a[0]) + k[i]; }
    constraint eb { foreach (b[i]) b[i] == 1; }
  endclass

  // The class sets the size, and the inline block has the loop.
  class Sized;
    int k[1];
    rand bit [7:0] a[];
    constraint s { foreach (k[i]) a.size() == k[i]; }
  endclass

  // The inline block sets the size, and the class has the loop.
  class Looped;
    rand bit [7:0] a[];
    constraint e { foreach (a[i]) a[i] < 5; }
  endclass

  // A false guard removes the size constraint: the array keeps its size, and the loop over it
  // still constrains every element.
  class Guarded;
    bit flag;
    int lim[2] = '{3, 3};
    rand bit [7:0] a[];
    constraint s { foreach (lim[i]) if (flag) a.size() == lim[i]; }
    constraint e { foreach (a[i]) a[i] < 4; }
  endclass

  SizeFirst first = new;
  LoopFirst l = new;
  Chain     c = new;
  Sized     d = new;
  Looped    f = new;
  Guarded   guarded = new;
  int       cap[1];
  int       steps[5] = '{5, 2, 4, 0, 3};
  int       ok;
  int       want;
  int       bad;

  initial begin
    foreach (steps[n]) begin
      want = steps[n];
      first.k[0] = want;
      ok = first.randomize();
      bad = 0;
      foreach (first.a[i]) bad += int'(!(first.a[i] < 9));
      $display("size first %0d %0d %0d", ok, first.a.size(), bad);

      l.k[0] = want;
      ok = l.randomize();
      bad = 0;
      foreach (l.q[i]) bad += int'(!(l.q[i] < 9));
      $display("loop first %0d %0d %0d", ok, l.q.size(), bad);

      d.k[0] = want;
      ok = d.randomize() with { foreach (a[i]) a[i] < 5; };
      bad = 0;
      foreach (d.a[i]) bad += int'(!(d.a[i] < 5));
      $display("class sizes %0d %0d %0d", ok, d.a.size(), bad);

      cap[0] = want;
      ok = f.randomize() with { foreach (cap[i]) a.size() == cap[i]; };
      bad = 0;
      foreach (f.a[i]) bad += int'(!(f.a[i] < 5));
      $display("block sizes %0d %0d %0d", ok, f.a.size(), bad);
    end

    for (int n = 3; n >= 1; n -= 2) begin
      c.k[0] = n;
      ok = c.randomize();
      bad = 0;
      foreach (c.a[i]) bad += int'(c.a[i] != 2);
      foreach (c.b[i]) bad += int'(c.b[i] != 1);
      $display("chain %0d %0d %0d %0d", ok, c.a.size(), c.b.size(), bad);
    end

    guarded.a = new[5];
    for (int n = 0; n < 2; n++) begin
      guarded.flag = n[0];
      ok = guarded.randomize();
      bad = 0;
      foreach (guarded.a[i]) bad += int'(!(guarded.a[i] < 4));
      $display("guarded %0d %0d %0d", ok, guarded.a.size(), bad);
    end
  end
endmodule
