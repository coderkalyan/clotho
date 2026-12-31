// Sums over arrays whose size the call chooses (18.4, 18.5.7.2): the size set by a
// `foreach` over state, so that the array shrinks, and the sum in the class or in an inline
// block.
module t;
  class C;
    rand bit [3:0] d[];
    constraint c { d.size() inside {[2:4]}; foreach (d[k]) d[k] < 5; }
  endclass

  class E;
    int k[1] = '{3};
    rand bit [3:0] a[];
    constraint s {
      foreach (k[i]) a.size() == k[i];
      a.sum() == 3;
      foreach (a[i]) a[i] < 3;
    }
  endclass

  class F;
    int k[1] = '{1};
    rand bit a[];
    constraint s { foreach (k[i]) a.size() == k[i]; }
  endclass

  C c;
  E e;
  F f;
  int n;
  bit failed, bad_inline, bad_class, bad_shrunk;

  initial begin
    c = new;
    e = new;
    f = new;
    repeat (300) begin
      n = $urandom_range(0, 8);
      if (c.randomize() with { d.sum() with (int'(item)) == local::n; } != 1) failed = 1;
      if (c.d.size() < 2 || c.d.size() > 4) bad_inline = 1;
      if (c.d.sum() with (int'(item)) != n) bad_inline = 1;
      foreach (c.d[k]) if (c.d[k] >= 5) bad_inline = 1;

      e.a = new[7];
      if (e.randomize() != 1) failed = 1;
      if (e.a.size() != 3 || e.a.sum() != 3) bad_class = 1;
      foreach (e.a[k]) if (e.a[k] >= 3) bad_class = 1;

      f.a = new[2];
      if (f.randomize() with { a.sum() == 1'b1; } != 1) failed = 1;
      if (f.a.size() != 1) bad_shrunk = 1;
      else if (f.a[0] != 1) bad_shrunk = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong with the inline sum: %0d", bad_inline);
    $display("wrong with the class's sum: %0d", bad_class);
    $display("wrong with the shrunk array: %0d", bad_shrunk);
  end
endmodule
