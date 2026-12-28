// After a.rand_mode(0) the size is state as well as the elements. The array keeps
// 1, 2 and 3, so n has to be 3 and m can be 4 to 15. An element of 15 leaves no
// value for m. Switched on again, the array is resized.
module top;
  class C;
    rand bit [7:0] a[];
    rand bit [3:0] n, m;
    constraint c1 { a.size() == n; }
    constraint c2 { foreach (a[i]) a[i] < m; }
    constraint c3 { n < m; }
  endclass

  C c;
  bit [15:0] seen_n, seen_m;
  int ok, fails, changes, resized;

  initial begin
    c = new;
    c.a = '{1, 2, 3};
    c.a.rand_mode(0);
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      if (c.a.size() != 3 || c.a[0] != 1 || c.a[1] != 2 || c.a[2] != 3) changes++;
      seen_n[c.n] = 1;
      seen_m[c.m] = 1;
    end
    $display("off: fails=%0d changes=%0d", fails, changes);
    $display("  n=%b", seen_n);
    $display("  m=%b", seen_m);

    c.a[1] = 15;
    ok = c.randomize();
    $display("off, element 15: ok=%0d size=%0d a=%0d %0d %0d", ok, c.a.size(),
             c.a[0], c.a[1], c.a[2]);

    c.a.rand_mode(1);
    fails = 0;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      if (c.a.size() != 3) resized++;
    end
    $display("on: fails=%0d resized=%0d", fails, resized > 0);
  end
endmodule
