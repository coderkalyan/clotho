// A constraint on a[0] waits until the size is chosen, and the size in its
// condition is then state. The condition is a guard: size 0 is legal, and as
// probable as the other sizes.
module top;
  class C;
    rand int a[];
    constraint sizes { a.size() inside {[0:3]}; }
    constraint first { if (a.size() > 0) a[0] == 5; }
  endclass

  // Each size is expected 1000 times with a standard deviation of 27, so 800 to
  // 1200 is more than 7 standard deviations on each side.
  C c;
  int count[4];
  int fails, violations;

  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) fails++;
      if (c.a.size() > 3) violations++;
      else count[c.a.size()]++;
      if (c.a.size() > 0) if (c.a[0] != 5) violations++;
    end
    $display("fails=%0d violations=%0d", fails, violations);
    foreach (count[k])
      if (count[k] > 800 && count[k] < 1200) $display("size %0d: ok", k);
      else $display("size %0d: %0d times, not about 1000", k, count[k]);
  end
endmodule
