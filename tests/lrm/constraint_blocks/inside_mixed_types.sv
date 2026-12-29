// Members of another width than the value are accepted when no operand's value depends on its width,
// and a set of constants is folded in the constants' own types (LRM 11.4.13, 11.8.1). Each design
// here has such a set, and its solutions are the values written in the set.
module t;
  class A;
    rand bit [7:0] a;
    constraint c { a inside {[0:3], 5}; }
  endclass

  class H;
    rand int x;
    constraint c { x inside {[-5:5]}; }
  endclass

  class J;
    rand bit [3:0] v;
    constraint c { v inside {8'd3, [1:2]}; }
  endclass

  class I;
    rand bit [7:0] a;
    rand bit [3:0] b;
    constraint c { a inside {b, 16'd300}; }
  endclass

  class L;
    rand bit [7:0] v;
    constraint c { v inside {1 + 2, 8'd9}; }
  endclass

  A a = new;
  H h = new;
  J j = new;
  I i = new;
  L l = new;
  bit seen_a[256], seen_v[256], seen_j[16];
  int hmin, hmax, bad, n;

  initial begin
    hmin = 100;
    hmax = -100;
    repeat (2000) begin
      if (a.randomize() == 1) seen_a[a.a] = 1;
      if (j.randomize() == 1) seen_j[j.v] = 1;
      if (l.randomize() == 1) seen_v[l.v] = 1;
      if (h.randomize() == 1) begin
        if (h.x < hmin) hmin = h.x;
        if (h.x > hmax) hmax = h.x;
      end else bad++;
      if (i.randomize() != 1 || i.a != i.b) bad++;
    end
    $write("a:");
    foreach (seen_a[k]) if (seen_a[k]) $write(" %0d", k);
    $write("\n");
    $display("x: %0d to %0d", hmin, hmax);
    $write("v:");
    foreach (seen_j[k]) if (seen_j[k]) $write(" %0d", k);
    $write("\n");
    $write("l:");
    foreach (seen_v[k]) if (seen_v[k]) $write(" %0d", k);
    $write("\n");
    $display("failed: %0d", bad);
  end
endmodule
