// An inline loop over the random array reads a state array of the calling scope.
// It is added to the loop in the class and applies to that call only.
module top;
  class C;
    rand bit [2:0] a[3];
    constraint c { foreach (a[i]) a[i] < 5; }
  endclass

  C c;
  int low[3] = '{1, 2, 3};
  bit [7:0] seen_inline[3], seen_plain[3];
  int ok, fails;

  initial begin
    c = new;
    repeat (400) begin
      ok = c.randomize() with { foreach (a[i]) a[i] > low[i]; };
      if (ok != 1) fails++;
      foreach (seen_inline[i]) seen_inline[i][c.a[i]] = 1;
      ok = c.randomize();
      if (ok != 1) fails++;
      foreach (seen_plain[i]) seen_plain[i][c.a[i]] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen_inline[i])
      $display("a[%0d] inline=%b plain=%b", i, seen_inline[i], seen_plain[i]);
  end
endmodule
