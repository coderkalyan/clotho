// Elements of a 4-state type start as x. The old value of a random element does
// not matter, and the new values have no x or z. a[2] is in no constraint.
module top;
  class C;
    rand logic [1:0] a[3];
    constraint c { foreach (a[i]) i < 2 -> a[i] != i; }
  endclass

  C c;
  bit [3:0] seen[3];
  int fails, unknown;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i])
        if ($isunknown(c.a[i])) unknown++;
        else seen[i][c.a[i]] = 1;
    end
    $display("fails=%0d unknown=%0d", fails, unknown);
    foreach (seen[i]) $display("a[%0d] seen=%b", i, seen[i]);
  end
endmodule
